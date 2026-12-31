/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Clean-room WDK KMDF SerialHCI / BTHX transport driver for BCM4356A3 Bluetooth
 * over Tegra UART-D (UAR4 SerCx2) + .hcd firmware loader (Switch V2 / Iowa).
 */

#include <ntddk.h>
#include <wdf.h>
#include <ntddser.h>
#include <gpio.h>
#include <initguid.h>
#include <bthxddi.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>

#include "Bcm4356Proto.h"

#define SWBT_HCD_PATH       L"\\SystemRoot\\System32\\drivers\\SwitchWOA\\BCM4356A3.hcd"
#define SWBT_HCD_MAX_BYTES  (256u * 1024u)
#define SWBT_POOL_TAG       'tBwI'
#define SWBT_READ_WAIT_MS   100u
#define SWBT_REPLY_TRIES    10u     /* times SWBT_READ_WAIT_MS */

typedef struct _SWBT_DEVICE {
    WDFDEVICE       Device;
    WDFIOTARGET     UartTarget;
    WDFIOTARGET     PowerTarget;    /* PH4 (chip power) and PH3 (wake), in the order of _CRS */
    WDFCHILDLIST    ChildList;
    BOOLEAN         PatchLoaded;
    WDFQUEUE        EventReads;     /* BthMini reads that wait for an event or for ACL data */
    WDFQUEUE        AclReads;
    KEVENT          ReadQueued;
    PETHREAD        Reader;
    volatile BOOLEAN StopReader;
    BCM_H4_RX       Rx;             /* used by D0Entry, then only by the reader thread */
    UCHAR           Chunk[64];
    ULONG           ChunkLen;
    ULONG           ChunkPos;
} SWBT_DEVICE, *PSWBT_DEVICE;

typedef struct _SWBT_CHILD_PDO_ID {
    WDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER Header;
    ULONG SerialNumber;
} SWBT_CHILD_PDO_ID, *PSWBT_CHILD_PDO_ID;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(SWBT_DEVICE, SwBtGetContext)

DRIVER_INITIALIZE                       DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD               SwBtEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE         SwBtEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE         SwBtEvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY                 SwBtEvtD0Entry;
EVT_WDF_DEVICE_D0_EXIT                  SwBtEvtD0Exit;
EVT_WDF_CHILD_LIST_CREATE_DEVICE        SwBtEvtCreateChildPdo;
EVT_WDF_IO_QUEUE_IO_INTERNAL_DEVICE_CONTROL SwBtEvtChildIoctl;
KSTART_ROUTINE                          SwBtReaderThread;

static NTSTATUS BtSetUartBaud(WDFIOTARGET Target, ULONG Baud, BOOLEAN HwFlow)
{
    SERIAL_BAUD_RATE br;
    SERIAL_HANDFLOW hf;
    SERIAL_TIMEOUTS to = { 0 };
    WDF_MEMORY_DESCRIPTOR desc;
    NTSTATUS status;

    /* A read returns what has arrived, or waits up to SWBT_READ_WAIT_MS for the first byte. */
    to.ReadIntervalTimeout        = MAXULONG;
    to.ReadTotalTimeoutMultiplier = MAXULONG;
    to.ReadTotalTimeoutConstant   = SWBT_READ_WAIT_MS;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &to, sizeof(to));
    status = WdfIoTargetSendIoctlSynchronously(Target, NULL, IOCTL_SERIAL_SET_TIMEOUTS, &desc, NULL, NULL, NULL);
    if (!NT_SUCCESS(status)) return status;

    br.BaudRate = Baud;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &br, sizeof(br));
    status = WdfIoTargetSendIoctlSynchronously(Target, NULL, IOCTL_SERIAL_SET_BAUD_RATE, &desc, NULL, NULL, NULL);
    if (!NT_SUCCESS(status)) return status;

    RtlZeroMemory(&hf, sizeof(hf));
    if (HwFlow) {
        hf.ControlHandShake = SERIAL_CTS_HANDSHAKE;
        hf.FlowReplace      = SERIAL_RTS_HANDSHAKE;
    } else {
        hf.FlowReplace      = SERIAL_RTS_CONTROL;
    }
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &hf, sizeof(hf));
    return WdfIoTargetSendIoctlSynchronously(Target, NULL, IOCTL_SERIAL_SET_HANDFLOW, &desc, NULL, NULL, NULL);
}

static VOID BtSleep(LONG Ms)
{
    LARGE_INTEGER delay;
    delay.QuadPart = -10000LL * Ms;
    KeDelayExecutionThread(KernelMode, FALSE, &delay);
}

int BtSetPins(void *Ctx, u8_t Pins)
{
    PSWBT_DEVICE Dev = Ctx;
    WDF_MEMORY_DESCRIPTOR desc;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &Pins, sizeof(Pins));
    /* GpioClx wants the output buffer too; it returns the same data. */
    return NT_SUCCESS(WdfIoTargetSendIoctlSynchronously(Dev->PowerTarget, NULL, IOCTL_GPIO_WRITE_PINS,
                                                        &desc, &desc, NULL, NULL));
}

void BtWaitMs(void *Ctx, u32_t Ms)
{
    UNREFERENCED_PARAMETER(Ctx);
    BtSleep((LONG)Ms);
}

static NTSTATUS BtWrite(PSWBT_DEVICE Dev, PVOID Data, ULONG Len)
{
    WDF_MEMORY_DESCRIPTOR mem;
    WDF_REQUEST_SEND_OPTIONS opts;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&mem, Data, Len);
    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opts, WDF_REL_TIMEOUT_IN_MS(1000));
    return WdfIoTargetSendWriteSynchronously(Dev->UartTarget, NULL, &mem, NULL, &opts, NULL);
}

/* Fills Dev->Rx with the next packet. STATUS_TIMEOUT: nothing came for SWBT_READ_WAIT_MS, call again. */
static NTSTATUS BtReadPacket(PSWBT_DEVICE Dev)
{
    for (;;) {
        WDF_MEMORY_DESCRIPTOR mem;
        ULONG_PTR got = 0;
        NTSTATUS status;

        while (Dev->ChunkPos < Dev->ChunkLen) {
            if (BcmH4Feed(&Dev->Rx, Dev->Chunk[Dev->ChunkPos++])) return STATUS_SUCCESS;
        }
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&mem, Dev->Chunk, sizeof(Dev->Chunk));
        status = WdfIoTargetSendReadSynchronously(Dev->UartTarget, NULL, &mem, NULL, NULL, &got);
        if (!NT_SUCCESS(status)) return status;
        Dev->ChunkPos = 0;
        Dev->ChunkLen = (ULONG)got;
        if (got == 0) return STATUS_TIMEOUT;
    }
}

/* Only while the reader thread is not running */
static NTSTATUS BtSendHciCmdSync(PSWBT_DEVICE Dev, UCHAR *H4Cmd, ULONG CmdLen)
{
    USHORT opcode = (USHORT)(H4Cmd[1] | (H4Cmd[2] << 8));
    ULONG tries = 0;
    NTSTATUS status = BtWrite(Dev, H4Cmd, CmdLen);

    while (NT_SUCCESS(status) && tries++ < SWBT_REPLY_TRIES) {
        BOOLEAN ok;
        status = BtReadPacket(Dev);
        if (status != STATUS_SUCCESS) continue;
        ok = (BOOLEAN)BcmIsCommandOk(&Dev->Rx, opcode);
        Dev->Rx.Type = 0;
        if (ok) return STATUS_SUCCESS;
    }
    return NT_SUCCESS(status) ? STATUS_IO_DEVICE_ERROR : status;
}

static NTSTATUS BtLoadAndFlashHcd(PSWBT_DEVICE Dev)
{
    UNICODE_STRING path;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;
    FILE_STANDARD_INFORMATION fsi;
    HANDLE file = NULL;
    UCHAR *buf = NULL;
    ULONG size = 0, off = 0;
    u32_t recCount = 0;
    UCHAR h4[260];
    NTSTATUS status;

    RtlInitUnicodeString(&path, SWBT_HCD_PATH);
    InitializeObjectAttributes(&oa, &path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    status = ZwCreateFile(&file, GENERIC_READ | SYNCHRONIZE, &oa, &iosb, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
    if (!NT_SUCCESS(status)) {
        return STATUS_SUCCESS; /* Fallback cleanly to ROM if external BCM4356A3.hcd is absent */
    }

    status = ZwQueryInformationFile(file, &iosb, &fsi, sizeof(fsi), FileStandardInformation);
    if (NT_SUCCESS(status) && fsi.EndOfFile.QuadPart > 0 && fsi.EndOfFile.QuadPart <= SWBT_HCD_MAX_BYTES) {
        size = (ULONG)fsi.EndOfFile.QuadPart;
        buf = (UCHAR *)ExAllocatePool2(POOL_FLAG_PAGED, size, SWBT_POOL_TAG);
        if (buf != NULL) {
            status = ZwReadFile(file, NULL, NULL, NULL, &iosb, buf, size, NULL, NULL);
            if (!NT_SUCCESS(status) || iosb.Information != size) {
                ExFreePoolWithTag(buf, SWBT_POOL_TAG);
                buf = NULL;
            }
        }
    }
    ZwClose(file);

    if (buf == NULL || !BcmValidateHcdStream(buf, size, &recCount)) {
        if (buf != NULL) ExFreePoolWithTag(buf, SWBT_POOL_TAG);
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    {
        USHORT len = BcmBuildHciCommand(h4, BCM_OP_DOWNLOAD_MINIDRIVER, NULL, 0);
        status = BtSendHciCmdSync(Dev, h4, len);
        BtSleep(50);
    }

    while (NT_SUCCESS(status) && off + 3u <= size) {
        USHORT op   = (USHORT)(buf[off] | ((USHORT)buf[off + 1u] << 8));
        UCHAR  plen = buf[off + 2u];
        USHORT len  = BcmBuildHciCommand(h4, op, &buf[off + 3u], plen);
        status = BtSendHciCmdSync(Dev, h4, len);
        off += 3u + plen;
    }

    ExFreePoolWithTag(buf, SWBT_POOL_TAG);
    if (NT_SUCCESS(status)) {
        USHORT len = BcmBuildHciCommand(h4, HCI_OP_RESET, NULL, 0);
        BtSleep(250); /* the new firmware boots */
        status = BtSendHciCmdSync(Dev, h4, len);
        Dev->PatchLoaded = NT_SUCCESS(status);
    }
    return status;
}

/* Hands Dev->Rx to a waiting BthMini read. While none waits, the UART's flow control holds the chip back. */
static VOID BtDeliverPacket(PSWBT_DEVICE Dev)
{
    WDFQUEUE queue = (Dev->Rx.Type == BCM_H4_EVT_PKT) ? Dev->EventReads : Dev->AclReads;
    size_t need = FIELD_OFFSET(BTHX_HCI_READ_WRITE_CONTEXT, Data) + Dev->Rx.Len;
    PBTHX_HCI_READ_WRITE_CONTEXT ctx;
    WDFREQUEST request;
    NTSTATUS status;

    while (!NT_SUCCESS(WdfIoQueueRetrieveNextRequest(queue, &request))) {
        LARGE_INTEGER wait;
        wait.QuadPart = -10000LL * SWBT_READ_WAIT_MS;
        if (Dev->StopReader) return;
        (VOID)KeWaitForSingleObject(&Dev->ReadQueued, Executive, KernelMode, FALSE, &wait);
    }
    status = WdfRequestRetrieveOutputBuffer(request, need, (PVOID *)&ctx, NULL);
    if (NT_SUCCESS(status)) {
        ctx->DataLen = Dev->Rx.Len;
        ctx->Type    = Dev->Rx.Type;
        RtlCopyMemory(ctx->Data, Dev->Rx.Data, Dev->Rx.Len);
    }
    WdfRequestCompleteWithInformation(request, status, NT_SUCCESS(status) ? need : 0);
}

VOID SwBtReaderThread(_In_ PVOID Context)
{
    PSWBT_DEVICE Dev = (PSWBT_DEVICE)Context;

    while (!Dev->StopReader) {
        NTSTATUS status = BtReadPacket(Dev);
        if (status == STATUS_SUCCESS) {
            BtDeliverPacket(Dev);
            Dev->Rx.Type = 0;
        } else if (!NT_SUCCESS(status)) {
            BtSleep(SWBT_READ_WAIT_MS); /* do not spin on a broken UART */
        }
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* BthMini uses internal IOCTLs. The queue runs this at PASSIVE_LEVEL. */
VOID SwBtEvtChildIoctl(
    _In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength, _In_ ULONG IoControlCode)
{
    PSWBT_DEVICE Dev = SwBtGetContext(WdfPdoGetParent(WdfIoQueueGetDevice(Queue)));
    PVOID outBuf = NULL, inBuf = NULL;
    size_t info = 0;
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    switch (IoControlCode) {
    case IOCTL_BTHX_GET_VERSION:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(BTHX_VERSION), &outBuf, NULL);
        if (NT_SUCCESS(status)) {
            ((PBTHX_VERSION)outBuf)->Version = BTHX_DDI_VERSION_1;
            info = sizeof(BTHX_VERSION);
        }
        break;
    case IOCTL_BTHX_SET_VERSION:
        status = STATUS_SUCCESS;
        break;
    case IOCTL_BTHX_QUERY_CAPABILITIES: {
        PBTHX_CAPABILITIES caps;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(BTHX_CAPABILITIES), &outBuf, NULL);
        if (NT_SUCCESS(status)) {
            caps = (PBTHX_CAPABILITIES)outBuf;
            RtlZeroMemory(caps, sizeof(*caps)); /* no idle or wake support */
            caps->MaxAclTransferInSize = BCM_ACL_MAX_BYTES;
            caps->ScoSupport           = ScoSupportHCIBypass;
            caps->MaxScoChannels       = 1u;
            info = sizeof(BTHX_CAPABILITIES);
        }
        break;
    }
    case IOCTL_BTHX_WRITE_HCI: {
        const size_t head = FIELD_OFFSET(BTHX_HCI_READ_WRITE_CONTEXT, Data);
        PBTHX_HCI_READ_WRITE_CONTEXT ctx;
        UCHAR *h4;
        size_t inLen = 0;
        status = WdfRequestRetrieveInputBuffer(Request, head, &inBuf, &inLen);
        if (!NT_SUCCESS(status)) break;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &outBuf, NULL);
        if (!NT_SUCCESS(status)) break;
        ctx = (PBTHX_HCI_READ_WRITE_CONTEXT)inBuf;
        if (ctx->DataLen > inLen - head || ctx->DataLen > MAXUSHORT ||
            (ctx->Type != HciPacketCommand && ctx->Type != HciPacketAclData)) {
            status = STATUS_INVALID_PARAMETER;
            break;
        }
        h4 = (UCHAR *)ExAllocatePool2(POOL_FLAG_NON_PAGED, ctx->DataLen + 1u, SWBT_POOL_TAG);
        if (h4 == NULL) {
            status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        h4[0] = ctx->Type; /* BTHX packet types are the H4 type bytes */
        RtlCopyMemory(&h4[1], ctx->Data, ctx->DataLen);
        status = BtWrite(Dev, h4, ctx->DataLen + 1u);
        if (NT_SUCCESS(status)) {
            *(PULONG)outBuf = ctx->DataLen;
            info = sizeof(ULONG);
        }
        ExFreePoolWithTag(h4, SWBT_POOL_TAG);
        break;
    }
    case IOCTL_BTHX_READ_HCI: {
        WDF_REQUEST_FORWARD_OPTIONS fwd;
        UCHAR type;
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(UCHAR), &inBuf, NULL);
        if (!NT_SUCCESS(status)) break;
        type = *(UCHAR *)inBuf;
        if (type != HciPacketEvent && type != HciPacketAclData) {
            status = STATUS_INVALID_PARAMETER;
            break;
        }
        WDF_REQUEST_FORWARD_OPTIONS_INIT(&fwd);
        status = WdfRequestForwardToParentDeviceIoQueue(
            Request, type == HciPacketEvent ? Dev->EventReads : Dev->AclReads, &fwd);
        if (NT_SUCCESS(status)) {
            KeSetEvent(&Dev->ReadQueued, IO_NO_INCREMENT, FALSE);
            return;
        }
        break;
    }
    default:
        break;
    }

    WdfRequestCompleteWithInformation(Request, status, info);
}

NTSTATUS SwBtEvtCreateChildPdo(
    _In_ WDFCHILDLIST ChildList, _In_ PWDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER IdentificationDescription,
    _In_ PWDFDEVICE_INIT ChildInit)
{
    WDF_IO_QUEUE_CONFIG qCfg;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDFDEVICE child;
    DECLARE_CONST_UNICODE_STRING(devId, L"SwitchBtHci\\BthMini");
    DECLARE_CONST_UNICODE_STRING(hwId, L"MS_BTHX_BTHMINI");
    DECLARE_CONST_UNICODE_STRING(instId, L"SwitchV2IowaBthMini");
    NTSTATUS status;
    UNREFERENCED_PARAMETER(ChildList);
    UNREFERENCED_PARAMETER(IdentificationDescription);

    status = WdfPdoInitAssignDeviceID(ChildInit, &devId);
    if (!NT_SUCCESS(status)) return status;
    status = WdfPdoInitAddHardwareID(ChildInit, &hwId);
    if (!NT_SUCCESS(status)) return status;
    status = WdfPdoInitAddCompatibleID(ChildInit, &hwId);
    if (!NT_SUCCESS(status)) return status;
    status = WdfPdoInitAssignInstanceID(ChildInit, &instId);
    if (!NT_SUCCESS(status)) return status;
    WdfPdoInitAllowForwardingRequestToParent(ChildInit);

    status = WdfDeviceCreate(&ChildInit, WDF_NO_OBJECT_ATTRIBUTES, &child);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qCfg, WdfIoQueueDispatchParallel);
    qCfg.PowerManaged = WdfFalse;
    qCfg.EvtIoInternalDeviceControl = SwBtEvtChildIoctl;
    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ExecutionLevel = WdfExecutionLevelPassive;
    return WdfIoQueueCreate(child, &qCfg, &attrs, WDF_NO_HANDLE);
}

static NTSTATUS BtOpenConnection(WDFDEVICE Device, PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc, ACCESS_MASK Access,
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

NTSTATUS SwBtEvtPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PSWBT_DEVICE Dev = SwBtGetContext(Device);
    ULONG i, count = WdfCmResourceListGetCount(ResourcesTranslated);
    NTSTATUS status;
    UNREFERENCED_PARAMETER(ResourcesRaw);

    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type != CmResourceTypeConnection) continue;
        if (Dev->UartTarget == NULL && desc->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
            desc->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_UART) {
            status = BtOpenConnection(Device, desc, GENERIC_READ | GENERIC_WRITE, &Dev->UartTarget);
        } else if (Dev->PowerTarget == NULL && desc->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_GPIO &&
                   desc->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_GPIO_IO) {
            status = BtOpenConnection(Device, desc, GENERIC_WRITE, &Dev->PowerTarget);
        } else {
            continue;
        }
        if (!NT_SUCCESS(status)) return status;
    }
    return Dev->UartTarget != NULL && Dev->PowerTarget != NULL ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

NTSTATUS SwBtEvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PSWBT_DEVICE Dev = SwBtGetContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (Dev->UartTarget != NULL) WdfObjectDelete(Dev->UartTarget); /* closes it too */
    if (Dev->PowerTarget != NULL) WdfObjectDelete(Dev->PowerTarget);
    Dev->UartTarget = Dev->PowerTarget = NULL;
    return STATUS_SUCCESS;
}

static NTSTATUS BtStart(PSWBT_DEVICE Dev)
{
    UCHAR cmd[16];
    HANDLE thread;
    USHORT len;
    NTSTATUS status;

    Dev->Rx.Type = 0;
    Dev->ChunkLen = Dev->ChunkPos = 0;
    status = BtSetUartBaud(Dev->UartTarget, BCM_BT_BAUD_ROM, FALSE);
    if (!NT_SUCCESS(status)) return status;
    if (!BtPowerOn(Dev)) return STATUS_IO_DEVICE_ERROR;

    len = BcmBuildHciCommand(cmd, HCI_OP_RESET, NULL, 0);
    status = BtSendHciCmdSync(Dev, cmd, len);
    if (!NT_SUCCESS(status)) return status;

    status = BtLoadAndFlashHcd(Dev);
    if (!NT_SUCCESS(status)) return status;

    len = BcmBuildBaudUpdateCmd(cmd, BCM_BT_BAUD_HS);
    if (NT_SUCCESS(BtSendHciCmdSync(Dev, cmd, len))) {
        status = BtSetUartBaud(Dev->UartTarget, BCM_BT_BAUD_HS, TRUE);
        if (!NT_SUCCESS(status)) return status;
    }

    Dev->StopReader = FALSE;
    status = PsCreateSystemThread(&thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, SwBtReaderThread, Dev);
    if (!NT_SUCCESS(status)) return status;
    (VOID)ObReferenceObjectByHandle(thread, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&Dev->Reader, NULL);
    ZwClose(thread);

    {
        SWBT_CHILD_PDO_ID childId;
        WDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER_INIT(&childId.Header, sizeof(childId));
        childId.SerialNumber = 1u;
        /* After a sleep the chip is new, so Windows gets a new radio to set up. The first time there is none to remove. */
        (VOID)WdfChildListUpdateChildDescriptionAsMissing(Dev->ChildList, &childId.Header);
        (VOID)WdfChildListAddOrUpdateChildDescriptionAsPresent(Dev->ChildList, &childId.Header, NULL);
    }
    return STATUS_SUCCESS;
}

NTSTATUS SwBtEvtD0Entry(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PSWBT_DEVICE Dev = SwBtGetContext(Device);
    NTSTATUS status = BtStart(Dev);
    UNREFERENCED_PARAMETER(PreviousState);
    if (!NT_SUCCESS(status)) (VOID)BtSetPins(Dev, 0); /* D0Exit is not called after a failure */
    return status;
}

NTSTATUS SwBtEvtD0Exit(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PSWBT_DEVICE Dev = SwBtGetContext(Device);
    UNREFERENCED_PARAMETER(TargetState);
    if (Dev->Reader != NULL) {
        Dev->StopReader = TRUE;
        (VOID)KeWaitForSingleObject(Dev->Reader, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(Dev->Reader);
        Dev->Reader = NULL;
    }
    (VOID)BtSetPins(Dev, 0); /* the chip forgets its firmware and speed, D0Entry sets both again */
    return STATUS_SUCCESS;
}

NTSTATUS SwBtEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_CHILD_LIST_CONFIG childCfg;
    WDF_IO_QUEUE_CONFIG qCfg;
    WDF_OBJECT_ATTRIBUTES attrs;
    PSWBT_DEVICE Dev;
    WDFDEVICE device;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);

    WdfDeviceInitSetPowerPageable(DeviceInit);

    WDF_CHILD_LIST_CONFIG_INIT(&childCfg, sizeof(SWBT_CHILD_PDO_ID), SwBtEvtCreateChildPdo);
    WdfFdoInitSetDefaultChildListConfig(DeviceInit, &childCfg, WDF_NO_OBJECT_ATTRIBUTES);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = SwBtEvtPrepareHardware;
    pnp.EvtDeviceReleaseHardware = SwBtEvtReleaseHardware;
    pnp.EvtDeviceD0Entry         = SwBtEvtD0Entry;
    pnp.EvtDeviceD0Exit          = SwBtEvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, SWBT_DEVICE);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;

    Dev = SwBtGetContext(device);
    Dev->Device    = device;
    Dev->ChildList = WdfFdoGetDefaultChildList(device);
    KeInitializeEvent(&Dev->ReadQueued, SynchronizationEvent, FALSE);

    WDF_IO_QUEUE_CONFIG_INIT(&qCfg, WdfIoQueueDispatchManual);
    qCfg.PowerManaged = WdfFalse;
    status = WdfIoQueueCreate(device, &qCfg, WDF_NO_OBJECT_ATTRIBUTES, &Dev->EventReads);
    if (!NT_SUCCESS(status)) return status;
    return WdfIoQueueCreate(device, &qCfg, WDF_NO_OBJECT_ATTRIBUTES, &Dev->AclReads);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, SwBtEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
