/* SPDX-License-Identifier: MIT */
/*
 * Clean-room WDK KMDF + Virtual HID Framework (vhf.sys) Joy-Con Rail NWCP driver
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
#define JC_RETRY_MS                     500     /* no Joy-Con on this rail */
#define JC_MAX_MISSES                   20

typedef struct _JC_RAIL_DEVICE {
    WDFDEVICE           Device;
    WDFIOTARGET         UartTarget;
    WDFIOTARGET         PinTargets[JC_PINS];
    WDFTIMER            PollTimer;
    VHFHANDLE           VhfHandle;
    BOOLEAN             Handshaked;
    BOOLEAN             Polling;
    ULONG               Misses;         /* polls in a row without an answer */
    UCHAR               Side;           /* NWCP_SIDE_LEFT or NWCP_SIDE_RIGHT */
    UCHAR               PktId;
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

static NTSTATUS JcUartSetBaud(WDFIOTARGET Target, ULONG Baud)
{
    SERIAL_BAUD_RATE br;
    WDF_MEMORY_DESCRIPTOR desc;
    br.BaudRate = Baud;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &br, sizeof(br));
    return WdfIoTargetSendIoctlSynchronously(Target, NULL, IOCTL_SERIAL_SET_BAUD_RATE, &desc, NULL, NULL, NULL);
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

static NTSTATUS JcRunHandshake(PJC_RAIL_DEVICE Dev)
{
    static const UCHAR wake[4]      = { 0xA1u, 0xA2u, 0xA3u, 0xA4u };
    static const UCHAR handshake[12] = { 0x19u, 0x01u, 0x03u, 0x07u, 0x00u, 0xA5u, 0x02u, 0x01u, 0x7Eu, 0x00u, 0x00u, 0x00u };
    UCHAR pkt[32], rx[64];
    ULONG brateLe = NWCP_BAUD_HIGHSPEED;
    UCHAR hidRate[4] = { 15u, 0u, 0u, 0u };
    const UCHAR *info;
    ULONG got = 0;
    USHORT len;
    NTSTATUS status;

    status = JcUartSetTimeouts(Dev->UartTarget);
    if (!NT_SUCCESS(status)) return status;
    (VOID)JcUartSetBaud(Dev->UartTarget, NWCP_BAUD_INITIAL);
    status = JcUartWrite(Dev->UartTarget, wake, sizeof(wake));
    if (!NT_SUCCESS(status)) return status;

    status = JcUartWrite(Dev->UartTarget, handshake, sizeof(handshake));
    if (!NT_SUCCESS(status)) return status;
    (VOID)JcUartRead(Dev->UartTarget, rx, sizeof(rx), &got);

    len = NwcpBuildPacket(pkt, NWCP_CMD_WIRED, NWCP_SUBCMD_GET_INFO, NULL, 0);
    status = JcUartWrite(Dev->UartTarget, pkt, len);
    if (!NT_SUCCESS(status)) return status;
    status = JcUartRead(Dev->UartTarget, rx, sizeof(rx), &got);
    if (!NT_SUCCESS(status)) return status;
    info = NwcpGetPayload(rx, got, 1);
    if (info == NULL || (info[0] != NWCP_SIDE_LEFT && info[0] != NWCP_SIDE_RIGHT)) {
        return STATUS_DEVICE_NOT_CONNECTED;
    }
    Dev->Side = info[0];

    len = NwcpBuildPacket(pkt, NWCP_CMD_WIRED, NWCP_SUBCMD_SET_BRATE, (const UCHAR *)&brateLe, sizeof(brateLe));
    if (NT_SUCCESS(JcUartWrite(Dev->UartTarget, pkt, len))) {
        (VOID)JcUartRead(Dev->UartTarget, rx, sizeof(rx), &got);
        (VOID)JcUartSetBaud(Dev->UartTarget, NWCP_BAUD_HIGHSPEED);
    }

    len = NwcpBuildPacket(pkt, NWCP_CMD_WIRED, NWCP_SUBCMD_HID_CONN, NULL, 0);
    (VOID)JcUartWrite(Dev->UartTarget, pkt, len);
    (VOID)JcUartRead(Dev->UartTarget, rx, sizeof(rx), &got);

    len = NwcpBuildPacket(pkt, NWCP_CMD_WIRED, NWCP_SUBCMD_SET_HIDRATE, hidRate, sizeof(hidRate));
    (VOID)JcUartWrite(Dev->UartTarget, pkt, len);
    (VOID)JcUartRead(Dev->UartTarget, rx, sizeof(rx), &got);

    Dev->Misses = 0;
    Dev->Handshaked = TRUE;
    return STATUS_SUCCESS;
}

static VOID JcPollOnce(PJC_RAIL_DEVICE Dev)
{
    const UCHAR reqByte = 0x1Fu;
    UCHAR pkt[32], rx[64];
    const UCHAR *hid;
    ULONG got = 0;
    USHORT len;

    if (++Dev->Misses > JC_MAX_MISSES) {
        Dev->Handshaked = FALSE; /* pulled off the rail; start over */
        return;
    }

    len = NwcpBuildPacket(pkt, NWCP_CMD_HID, (UCHAR)(Dev->PktId++ & 0x0Fu), &reqByte, 1u);
    if (!NT_SUCCESS(JcUartWrite(Dev->UartTarget, pkt, len))) return;
    if (!NT_SUCCESS(JcUartRead(Dev->UartTarget, rx, sizeof(rx), &got))) return;
    hid = NwcpGetPayload(rx, got, 12);
    if (hid == NULL) return;
    Dev->Misses = 0;

    {
        if (hid[0] == NWCP_HID_IN_STANDARD || hid[0] == NWCP_HID_IN_SUBCMD) {
            ULONG btns = (ULONG)hid[3] | ((ULONG)hid[4] << 8) | ((ULONG)hid[5] << 16);
            u16_t rx12 = 2048, ry12 = 2048;
            HID_XFER_PACKET xfer;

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

            xfer.reportBuffer    = (PUCHAR)&Dev->Report;
            xfer.reportBufferLen = sizeof(Dev->Report);
            xfer.reportId        = NWCP_GAMEPAD_REPORT_ID;
            (VOID)VhfReadReportSubmit(Dev->VhfHandle, &xfer);
        }
    }
}

VOID JcRailEvtPollTimer(_In_ WDFTIMER Timer)
{
    PJC_RAIL_DEVICE Dev = JcRailGetContext(WdfTimerGetParentObject(Timer));

    if (Dev->Handshaked) {
        JcPollOnce(Dev);
    } else {
        (VOID)JcRunHandshake(Dev);
    }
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
    if (!JcRailPower(Dev, 1)) return STATUS_IO_DEVICE_ERROR;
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

    Dev = JcRailGetContext(device);
    Dev->Device = device;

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
