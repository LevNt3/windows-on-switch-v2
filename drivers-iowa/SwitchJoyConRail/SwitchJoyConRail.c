/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Rail sequencing adapted 2026-12-31 from Hekate (see NOTICE.md).
 * Copyright (c) 2019-2026 CTCaer
 * Copyright (c) 2018 naehrwert
 * Copyright (c) 2019-2022 CTCaer
 * WDK KMDF + Virtual HID Framework (vhf.sys) Joy-Con Rail NWCP driver
 * for Switch V2 (Iowa / T210b01). Supports Left rail (UART-C) & Right rail (UART-B).
 */

#include <ntddk.h>
#include <wdf.h>
#include <ntddser.h>
#include <gpio.h>
#include <hidport.h>
#include <vhf.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>

#include "JoyConNwcp.h"

#define JC_POLL_INTERVAL_MS             15
#define JC_REPLY_TIMEOUT_MS             50
#define JC_IO_TIMEOUT_MS                200     /* only if the UART driver itself hangs */
#define JC_RETRY_MS                     100     /* no Joy-Con on this rail; the console uses the same interval */
#define JC_MAX_MISSES                   20

typedef struct _JC_RAIL_DEVICE {
    WDFDEVICE           Device;
    WDFIOTARGET         UartTarget;
    WDFIOTARGET         PinTargets[JC_PINS];
    WDFTIMER            PollTimer;
    VHFHANDLE           VhfHandle;
    BOOLEAN             Handshaked;
    BOOLEAN             Polling;
#ifdef IOWA_RAIL_TEST
    ULONG               Reports, Attempts, Bytes, Rejected, Baud, Step, Operation, LineErrors;
    NTSTATUS            LastStatus;
    BOOLEAN             Left;
#endif
    ULONG               Misses;         /* polls in a row without an answer */
    UCHAR               Side;           /* NWCP_SIDE_LEFT or NWCP_SIDE_RIGHT */
    NWCP_CALIB_AXIS     CalX;
    NWCP_CALIB_AXIS     CalY;
    NWCP_GAMEPAD_REPORT Report;
} JC_RAIL_DEVICE, *PJC_RAIL_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(JC_RAIL_DEVICE, JcRailGetContext)

DRIVER_INITIALIZE               DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD       JcRailEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE JcRailEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE JcRailEvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY         JcRailEvtD0Entry;
EVT_WDF_DEVICE_D0_EXIT          JcRailEvtD0Exit;
EVT_WDF_TIMER                   JcRailEvtPollTimer;

#ifdef IOWA_RAIL_TEST
#define JC_LOG(d, field, value) do { \
    ULONG v = (ULONG)(value); \
    (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"IowaRails", \
        (d)->Left ? L"Left" field : L"Right" field, REG_DWORD, &v, sizeof(v)); \
} while (0)
#define JC_IO(d, op, call) ((d)->Operation = (op), (d)->LastStatus = (call))
#else
#define JC_IO(d, op, call) (call)
#endif

int JcSetPin(void *Ctx, int Pin, int High)
{
    PJC_RAIL_DEVICE Dev = Ctx;
    UCHAR level = High ? 1 : 0;
    WDF_MEMORY_DESCRIPTOR desc;
    WDF_REQUEST_SEND_OPTIONS opts;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &level, sizeof(level));
    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opts, WDF_REL_TIMEOUT_IN_MS(JC_IO_TIMEOUT_MS));
    /* GpioClx wants the output buffer too; it returns the same data. */
    return NT_SUCCESS(WdfIoTargetSendIoctlSynchronously(Dev->PinTargets[Pin], NULL, IOCTL_GPIO_WRITE_PINS,
                                                        &desc, &desc, &opts, NULL));
}

static NTSTATUS JcUartWrite(WDFIOTARGET Target, const UCHAR *Buf, ULONG Len)
{
    WDF_MEMORY_DESCRIPTOR desc;
    WDF_REQUEST_SEND_OPTIONS opts;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, (PVOID)Buf, Len);
    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opts, WDF_REL_TIMEOUT_IN_MS(JC_IO_TIMEOUT_MS));
    return WdfIoTargetSendWriteSynchronously(Target, NULL, &desc, NULL, &opts, NULL);
}

static NTSTATUS JcUartRead(WDFIOTARGET Target, UCHAR *Buf, ULONG Len, PULONG BytesRead)
{
    WDF_MEMORY_DESCRIPTOR desc;
    WDF_REQUEST_SEND_OPTIONS opts;
    ULONG_PTR info = 0;
    NTSTATUS status;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, Buf, Len);
    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opts, WDF_REL_TIMEOUT_IN_MS(JC_IO_TIMEOUT_MS));
    status = WdfIoTargetSendReadSynchronously(Target, NULL, &desc, NULL, &opts, &info);
    *BytesRead = (ULONG)info;
    return status;
}

int JcSetBaud(void *Ctx, u32_t Baud)
{
    PJC_RAIL_DEVICE Dev = Ctx;
    SERIAL_BAUD_RATE br;
    WDF_MEMORY_DESCRIPTOR desc;
    br.BaudRate = Baud;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &br, sizeof(br));
#ifdef IOWA_RAIL_TEST
    Dev->Baud = Baud;
#endif
    return NT_SUCCESS(JC_IO(Dev, 2, WdfIoTargetSendIoctlSynchronously(Dev->UartTarget, NULL, IOCTL_SERIAL_SET_BAUD_RATE,
                                                        &desc, NULL, NULL, NULL)));
}

static VOID JcDelay(ULONG milliseconds)
{
    LARGE_INTEGER delay;
    delay.QuadPart = -(LONGLONG)milliseconds * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &delay);
}

/* The Joy-Con sends only while SET_RTS holds. Same pin levels as Hekate, which inverts RTS and uses the opposite bit. */
static NTSTATUS JcRts(PJC_RAIL_DEVICE Dev, BOOLEAN receive)
{
    return WdfIoTargetSendIoctlSynchronously(Dev->UartTarget, NULL,
        receive ? IOCTL_SERIAL_SET_RTS : IOCTL_SERIAL_CLR_RTS, NULL, NULL, NULL, NULL);
}

/* A write is complete when its last bytes are in the FIFO. RTS may only change once they are on the wire. */
static NTSTATUS JcSend(PJC_RAIL_DEVICE Dev, const UCHAR *Tx, ULONG TxLen)
{
    NTSTATUS status = JcUartWrite(Dev->UartTarget, Tx, TxLen);
    KeStallExecutionProcessor(TxLen * 11); /* us, at the slowest speed used here, 1 Mbaud */
    return status;
}

#ifdef IOWA_RAIL_TEST
static NTSTATUS JcUartGet(PJC_RAIL_DEVICE Dev, ULONG Code, PVOID Out, ULONG Size)
{
    WDF_MEMORY_DESCRIPTOR desc;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, Out, Size);
    return WdfIoTargetSendIoctlSynchronously(Dev->UartTarget, NULL, Code, NULL, &desc, NULL, NULL);
}

/* What the line itself says, also when no valid byte arrives. */
static VOID JcLogLine(PJC_RAIL_DEVICE Dev)
{
    SERIAL_STATUS line;
    ULONG modem;
    if (NT_SUCCESS(JcUartGet(Dev, IOCTL_SERIAL_GET_COMMSTATUS, &line, sizeof(line)))) Dev->LineErrors |= line.Errors;
    JC_LOG(Dev, L"LineErrors", Dev->LineErrors);
    if (NT_SUCCESS(JcUartGet(Dev, IOCTL_SERIAL_GET_MODEMSTATUS, &modem, sizeof(modem)))) JC_LOG(Dev, L"Modem", modem);
}

/* Once, before the first packet: the port sends to itself, with its TX pin idle. Tells a broken serial driver from a
 * silent Joy-Con. 24 bytes need the transmit interrupt and still fit into the receive FIFO. */
static VOID JcLoopback(PJC_RAIL_DEVICE Dev)
{
    ULONG mcr = SERIAL_IOC_MCR_LOOP, got = 0, i;
    UCHAR tx[24], rx[sizeof(tx)] = { 0 };
    WDF_MEMORY_DESCRIPTOR desc;
    NTSTATUS status, off;

    for (i = 0; i < sizeof(tx); ++i) tx[i] = (UCHAR)(i * 37 + 1);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &mcr, sizeof(mcr));
    status = WdfIoTargetSendIoctlSynchronously(Dev->UartTarget, NULL, IOCTL_SERIAL_SET_MODEM_CONTROL, &desc, NULL, NULL, NULL);
    if (NT_SUCCESS(status)) {
        if (!JcSetBaud(Dev, NWCP_BAUD_INITIAL)) status = Dev->LastStatus; /* empties the FIFOs too */
        if (NT_SUCCESS(status)) status = JcSend(Dev, tx, sizeof(tx));
        if (NT_SUCCESS(status)) status = JcUartRead(Dev->UartTarget, rx, sizeof(rx), &got);
    }
    mcr = 0;
    off = WdfIoTargetSendIoctlSynchronously(Dev->UartTarget, NULL, IOCTL_SERIAL_SET_MODEM_CONTROL, &desc, NULL, NULL, NULL);
    JC_LOG(Dev, L"LoopStatus", NT_SUCCESS(status) ? off : status);
    JC_LOG(Dev, L"LoopBytes", got);
    JC_LOG(Dev, L"LoopSame", got == sizeof(tx) && RtlEqualMemory(tx, rx, sizeof(tx)));
}
#endif

static ULONG JcTransfer(PJC_RAIL_DEVICE Dev, const UCHAR *Tx, ULONG TxLen, UCHAR *Rx, ULONG RxSize)
{
    static const UCHAR wake[] = { 0xA1, 0xA2, 0xA3, 0xA4 };
    ULONG got = 0, purge = SERIAL_PURGE_RXCLEAR;
    WDF_MEMORY_DESCRIPTOR desc;
    NTSTATUS read, idle;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &purge, sizeof(purge));
    if (!NT_SUCCESS(JC_IO(Dev, 3, JcRts(Dev, FALSE)))) return 0;
    if (Tx[5] == NWCP_CMD_HANDSHAKE) {
        if (!NT_SUCCESS(JC_IO(Dev, 4, JcSend(Dev, wake, sizeof(wake))))) return 0;
        if (!NT_SUCCESS(JC_IO(Dev, 5, JcRts(Dev, TRUE)))) return 0;
        JcDelay(1);
        if (!NT_SUCCESS(JC_IO(Dev, 6, JcRts(Dev, FALSE)))) return 0;
    }
    /* Purge drains stale bytes, including any wake response. */
    if (!NT_SUCCESS(JC_IO(Dev, 7, WdfIoTargetSendIoctlSynchronously(Dev->UartTarget, NULL,
            IOCTL_SERIAL_PURGE, &desc, NULL, NULL, NULL)))) return 0;
    if (!NT_SUCCESS(JC_IO(Dev, 8, JcSend(Dev, Tx, TxLen)))) return 0;
    if (Tx[5] == NWCP_CMD_HANDSHAKE) JcDelay(4);
    if (!NT_SUCCESS(JC_IO(Dev, 9, JcRts(Dev, TRUE)))) return 0;
    read = JC_IO(Dev, 10, JcUartRead(Dev->UartTarget, Rx, RxSize, &got));
    idle = JcRts(Dev, FALSE);
    if (!NT_SUCCESS(idle)) { (VOID)JC_IO(Dev, 11, idle); return 0; }
#ifdef IOWA_RAIL_TEST
    Dev->Bytes += got;
#endif
    return NT_SUCCESS(read) ? got : 0;
}

u32_t JcExchange(void *Ctx, const u8_t *Tx, u32_t TxLen, u8_t *Rx, u32_t RxSize)
{
    PJC_RAIL_DEVICE Dev = Ctx;
    ULONG tries = Tx[5] == NWCP_CMD_HANDSHAKE ? 10 : 1;
#ifdef IOWA_RAIL_TEST
    Dev->Step = (Tx[5] << 8) | Tx[6];
#endif
    while (tries--) {
        ULONG n = JcTransfer(Dev, Tx, TxLen, Rx, RxSize);
        if (Tx[5] != NWCP_CMD_HANDSHAKE) {
#ifdef IOWA_RAIL_TEST
            if (n && !NwcpGetPayload(Rx, n, 0)) Dev->Rejected++;
#endif
            return n;
        }
        if (n >= sizeof(NWCP_WIRED_HDR) && Rx[0] == 0x19 && Rx[1] == 0x81 &&
            Rx[2] == 3 && Rx[5] == NWCP_CMD_HANDSHAKE) return n;
#ifdef IOWA_RAIL_TEST
        if (n) Dev->Rejected++;
#endif
        if (!Dev->Polling) break;
    }
    return 0;
}

/* Without these a read waits for all 64 bytes, and a shorter answer would be lost with the timeout. */
static NTSTATUS JcUartSetTimeouts(WDFIOTARGET Target)
{
    SERIAL_TIMEOUTS to = { 0 };
    WDF_MEMORY_DESCRIPTOR desc;
    to.ReadIntervalTimeout      = 2;
    to.ReadTotalTimeoutConstant = JC_REPLY_TIMEOUT_MS;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &to, sizeof(to));
    return WdfIoTargetSendIoctlSynchronously(Target, NULL, IOCTL_SERIAL_SET_TIMEOUTS, &desc, NULL, NULL, NULL);
}

static VOID JcSubmit(PJC_RAIL_DEVICE Dev)
{
    HID_XFER_PACKET xfer;
    xfer.reportBuffer    = (PUCHAR)&Dev->Report;
    xfer.reportBufferLen = sizeof(Dev->Report);
    xfer.reportId        = NWCP_GAMEPAD_REPORT_ID;
    (VOID)VhfReadReportSubmit(Dev->VhfHandle, &xfer);
}

/* Without a Joy-Con nothing is pressed. Windows would keep the last report, with whatever was held when it was pulled off. */
static VOID JcReleaseAll(PJC_RAIL_DEVICE Dev)
{
    if (Dev->Report.ReportId == 0) return; /* already done, or nothing sent yet */
    RtlZeroMemory(&Dev->Report, sizeof(Dev->Report));
    Dev->Report.ReportId = NWCP_GAMEPAD_REPORT_ID;
    JcSubmit(Dev);
    Dev->Report.ReportId = 0;
}

static VOID JcPollOnce(PJC_RAIL_DEVICE Dev)
{
    const UCHAR reqByte = 0x1Fu;
    UCHAR pkt[32], rx[64];
    const UCHAR *hid;
    ULONG got;

    if (++Dev->Misses > JC_MAX_MISSES) {
        Dev->Handshaked = FALSE; /* pulled off the rail; start over */
        return;
    }

    got = JcExchange(Dev, pkt, NwcpBuildPacket(pkt, NWCP_CMD_HID, 0, &reqByte, 1u), rx, sizeof(rx));
    hid = NwcpGetPayload(rx, got, 12);
    if (hid == NULL) return;
    Dev->Misses = 0;

    {
        if (hid[0] == NWCP_HID_IN_STANDARD || hid[0] == NWCP_HID_IN_SUBCMD) {
            ULONG btns = (ULONG)hid[3] | ((ULONG)hid[4] << 8) | ((ULONG)hid[5] << 16);
            u16_t rx12 = 2048, ry12 = 2048;
#ifdef IOWA_RAIL_TEST
            /* Count CRC-checked reports after the handshake. No additional queries on the rail. */
            if (++Dev->Reports == 1 || Dev->Reports % 32 == 0) {
                ULONG battery = hid[2] >> 4;
                BOOLEAN left = Dev->Side == NWCP_SIDE_LEFT;
                (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"IowaRails",
                    left ? L"LeftBatteryRaw" : L"RightBatteryRaw", REG_DWORD, &battery, sizeof(battery));
                (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"IowaRails",
                    left ? L"LeftReports" : L"RightReports", REG_DWORD, &Dev->Reports, sizeof(ULONG));
            }
#endif

            RtlZeroMemory(&Dev->Report, sizeof(Dev->Report));
            Dev->Report.ReportId = NWCP_GAMEPAD_REPORT_ID;

            if (Dev->Side == NWCP_SIDE_LEFT) {
                NwcpUnpackStick12(&hid[6], &rx12, &ry12);
                Dev->Report.LeftX   = NwcpNormalizeAxis(rx12, &Dev->CalX, 0);
                Dev->Report.LeftY   = NwcpNormalizeAxis(ry12, &Dev->CalY, 1);
                Dev->Report.Buttons = (USHORT)((btns & NWCP_BTN_LEFT_MASK) >> 8);
            } else {
                NwcpUnpackStick12(&hid[9], &rx12, &ry12);
                Dev->Report.RightX  = NwcpNormalizeAxis(rx12, &Dev->CalX, 0);
                Dev->Report.RightY  = NwcpNormalizeAxis(ry12, &Dev->CalY, 1);
                Dev->Report.Buttons = (USHORT)(btns & NWCP_BTN_RIGHT_MASK);
            }
            JcSubmit(Dev);
        }
    }
}

VOID JcRailEvtPollTimer(_In_ WDFTIMER Timer)
{
    PJC_RAIL_DEVICE Dev = JcRailGetContext(WdfTimerGetParentObject(Timer));

    if (Dev->Handshaked) {
        JcPollOnce(Dev);
    } else {
        NTSTATUS ready = JC_IO(Dev, 1, JcUartSetTimeouts(Dev->UartTarget));
#ifdef IOWA_RAIL_TEST
        if (NT_SUCCESS(ready) && Dev->Attempts == 0) JcLoopback(Dev);
#endif
        Dev->Side = NT_SUCCESS(ready) ? JcHandshake(Dev) : 0;
#ifdef IOWA_RAIL_TEST
        Dev->Attempts++;
        JC_LOG(Dev, L"Attempts", Dev->Attempts);
        JC_LOG(Dev, L"Side", Dev->Side);
#endif
        Dev->Handshaked = Dev->Side != 0;
        Dev->Misses = 0;
    }
#ifdef IOWA_RAIL_TEST
    if (!Dev->Handshaked || Dev->Misses == 1 || Dev->Reports == 1) {
        JC_LOG(Dev, L"Step", Dev->Step);
        JC_LOG(Dev, L"Operation", Dev->Operation);
        JC_LOG(Dev, L"Status", Dev->LastStatus);
        JC_LOG(Dev, L"Baud", Dev->Baud);
        JC_LOG(Dev, L"RxBytes", Dev->Bytes);
        JC_LOG(Dev, L"Rejected", Dev->Rejected);
        JcLogLine(Dev);
        JC_LOG(Dev, L"PollMs", KeQueryInterruptTime() / 10000);
    }
#endif
    if (!Dev->Handshaked) JcReleaseAll(Dev);
    if (Dev->Polling) {
        WdfTimerStart(Timer, WDF_REL_TIMEOUT_IN_MS(Dev->Handshaked ? JC_POLL_INTERVAL_MS : JC_RETRY_MS));
    }
}

static NTSTATUS JcOpenConnection(WDFDEVICE Device, PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc, ACCESS_MASK Access,
                                 WDFIOTARGET *Target)
{
    WDF_IO_TARGET_OPEN_PARAMS openParams;
    WDF_OBJECT_ATTRIBUTES attrs;
    DECLARE_UNICODE_STRING_SIZE(path, RESOURCE_HUB_PATH_CHARS);
    NTSTATUS status;

    status = RESOURCE_HUB_CREATE_PATH_FROM_ID(&path, Desc->u.Connection.IdLowPart, Desc->u.Connection.IdHighPart);
    if (!NT_SUCCESS(status)) return status;

    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = Device;
    status = WdfIoTargetCreate(Device, &attrs, Target);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&openParams, &path, Access);
    openParams.CreateDisposition = FILE_OPEN;
    return WdfIoTargetOpen(*Target, &openParams);
}

NTSTATUS JcRailEvtPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PJC_RAIL_DEVICE Dev = JcRailGetContext(Device);
    VHF_CONFIG vhfCfg;
    ULONG i, pins = 0, count = WdfCmResourceListGetCount(ResourcesTranslated);
    NTSTATUS status;
    UNREFERENCED_PARAMETER(ResourcesRaw);

    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type != CmResourceTypeConnection) continue;
        if (Dev->UartTarget == NULL && desc->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
            desc->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_UART) {
            status = JcOpenConnection(Device, desc, GENERIC_READ | GENERIC_WRITE, &Dev->UartTarget);
        } else if (pins < JC_PINS && desc->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_GPIO &&
                   desc->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_GPIO_IO) {
            status = JcOpenConnection(Device, desc, GENERIC_WRITE, &Dev->PinTargets[pins++]);
        } else {
            continue;
        }
        if (!NT_SUCCESS(status)) return status;
    }
    if (Dev->UartTarget == NULL || pins != JC_PINS) return STATUS_DEVICE_CONFIGURATION_ERROR;

    VHF_CONFIG_INIT(&vhfCfg, WdfDeviceWdmGetDeviceObject(Device),
                    sizeof(gIowaGamepadHidDescriptor), (PUCHAR)gIowaGamepadHidDescriptor);
    vhfCfg.VendorID      = 0x057Eu; /* Nintendo */
    vhfCfg.ProductID     = 0x200Eu; /* Joy-Con Rail Composite */
    vhfCfg.VersionNumber = 0x0100u;
    status = VhfCreate(&vhfCfg, &Dev->VhfHandle);
    if (!NT_SUCCESS(status)) return status;
    return VhfStart(Dev->VhfHandle);
}

NTSTATUS JcRailEvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PJC_RAIL_DEVICE Dev = JcRailGetContext(Device);
    ULONG i;
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (Dev->VhfHandle != NULL) {
        VhfDelete(Dev->VhfHandle, TRUE);
        Dev->VhfHandle = NULL;
    }
    if (Dev->UartTarget != NULL) {
        WdfObjectDelete(Dev->UartTarget); /* closes it too */
        Dev->UartTarget = NULL;
    }
    for (i = 0; i < JC_PINS; ++i) {
        if (Dev->PinTargets[i] != NULL) WdfObjectDelete(Dev->PinTargets[i]);
        Dev->PinTargets[i] = NULL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS JcRailEvtD0Entry(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PJC_RAIL_DEVICE Dev = JcRailGetContext(Device);
    UNREFERENCED_PARAMETER(PreviousState);
    Dev->CalX.Center = 2048u; Dev->CalX.MinDelta = 1200u; Dev->CalX.MaxDelta = 1200u;
    Dev->CalY.Center = 2048u; Dev->CalY.MinDelta = 1200u; Dev->CalY.MaxDelta = 1200u;
    Dev->Handshaked = FALSE;
    BOOLEAN powered = JcRailPower(Dev, 1) != 0;
#ifdef IOWA_RAIL_TEST
    JC_LOG(Dev, L"PowerRequested", powered);
#endif
    if (!powered) return STATUS_IO_DEVICE_ERROR;
    Dev->Polling = TRUE;
    WdfTimerStart(Dev->PollTimer, WDF_REL_TIMEOUT_IN_MS(JC_POLL_INTERVAL_MS));
    return STATUS_SUCCESS;
}

NTSTATUS JcRailEvtD0Exit(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PJC_RAIL_DEVICE Dev = JcRailGetContext(Device);
    UNREFERENCED_PARAMETER(TargetState);
    Dev->Polling = FALSE;
    WdfTimerStop(Dev->PollTimer, TRUE);
    WdfTimerStop(Dev->PollTimer, TRUE); /* the callback that the first call waited for may have started it again */
    Dev->Handshaked = FALSE;
    (VOID)JcRailPower(Dev, 0);
    return STATUS_SUCCESS;
}

NTSTATUS JcRailEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_TIMER_CONFIG timerCfg;
    PJC_RAIL_DEVICE Dev;
    WDFDEVICE device;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);

    WdfDeviceInitSetPowerPageable(DeviceInit);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = JcRailEvtPrepareHardware;
    pnpCallbacks.EvtDeviceReleaseHardware = JcRailEvtReleaseHardware;
    pnpCallbacks.EvtDeviceD0Entry         = JcRailEvtD0Entry;
    pnpCallbacks.EvtDeviceD0Exit          = JcRailEvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, JC_RAIL_DEVICE);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;

#ifdef IOWA_RAIL_TEST
    (VOID)RtlCreateRegistryKey(RTL_REGISTRY_DEVICEMAP, L"IowaRails");
#endif
    Dev = JcRailGetContext(device);
    Dev->Device = device;
#ifdef IOWA_RAIL_TEST
    WCHAR ids[256] = {0};
    ULONG used;
    status = WdfDeviceQueryProperty(device, DevicePropertyHardwareID, sizeof(ids), ids, &used);
    if (!NT_SUCCESS(status)) return status;
    /* The first ID is written ACPI\VEN_IOWA&DEV_0A01, others ACPI\IOWA0A01. */
    Dev->Left = wcsstr(ids, L"0A01") != NULL;
    if (!Dev->Left && !wcsstr(ids, L"0A02")) return STATUS_DEVICE_CONFIGURATION_ERROR;
#endif

    /* The framework does not allow a period on a PASSIVE_LEVEL timer, so the callback restarts it. */
    WDF_TIMER_CONFIG_INIT(&timerCfg, JcRailEvtPollTimer);
    timerCfg.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = device;
    attrs.ExecutionLevel = WdfExecutionLevelPassive;
    return WdfTimerCreate(&timerCfg, &attrs, &Dev->PollTimer);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, JcRailEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
