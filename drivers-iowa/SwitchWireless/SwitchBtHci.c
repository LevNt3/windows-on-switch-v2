/* SPDX-License-Identifier: MIT */
/*
 * Clean-room WDK KMDF SerialHCI / BTHX transport driver for BCM4356A3 Bluetooth
 * over Tegra UART-D (UAR4 SerCx2) + .hcd firmware loader (Switch V2 / Iowa).
 */

#include <ntddk.h>
#include <wdf.h>
#include <ntddser.h>
#include <initguid.h>
#include <bthxddi.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>

#include "Bcm4356Proto.h"

#define SWBT_HCD_PATH       L"\\SystemRoot\\System32\\drivers\\SwitchWOA\\BCM4356A3.hcd"
#define SWBT_HCD_MAX_BYTES  (256u * 1024u)
#define SWBT_POOL_TAG       'tBwI'

typedef struct _SWBT_DEVICE {
    WDFDEVICE       Device;
    WDFIOTARGET     UartTarget;
    WDFCHILDLIST    ChildList;
    LARGE_INTEGER   UartConnId;
    BOOLEAN         HasUartConn;
    BOOLEAN         PatchLoaded;
    ULONG           ActiveBaud;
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
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL      SwBtEvtChildIoDeviceControl;

static NTSTATUS BtSetUartBaud(WDFIOTARGET Target, ULONG Baud, BOOLEAN HwFlow)
{
    SERIAL_BAUD_RATE br;
    SERIAL_HANDFLOW hf;
    WDF_MEMORY_DESCRIPTOR desc;
    NTSTATUS status;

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

static NTSTATUS BtSendHciCmdSync(
    WDFIOTARGET Target, const UCHAR *H4Cmd, ULONG CmdLen, UCHAR *EvtBuf, ULONG EvtCap, PULONG EvtLen)
{
    WDF_MEMORY_DESCRIPTOR mem;
    WDF_REQUEST_SEND_OPTIONS opts;
    ULONG_PTR got = 0;
    NTSTATUS status;

    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&mem, (PVOID)H4Cmd, CmdLen);
    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opts, WDF_REL_TIMEOUT_IN_MS(1000));
    status = WdfIoTargetSendWriteSynchronously(Target, NULL, &mem, NULL, &opts, NULL);
    if (!NT_SUCCESS(status)) return status;

    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&mem, EvtBuf, EvtCap);
    status = WdfIoTargetSendReadSynchronously(Target, NULL, &mem, NULL, &opts, &got);
    *EvtLen = (ULONG)got;
    if (NT_SUCCESS(status) && got >= 7 && EvtBuf[0] == BCM_H4_EVT_PKT &&
        EvtBuf[1] == HCI_EVT_COMMAND_COMPLETE && EvtBuf[6] == 0) {
        return STATUS_SUCCESS;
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
    ULONG size = 0, recCount = 0, off = 0;
    UCHAR h4[260], evt[260];
    ULONG evtLen = 0;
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
        status = BtSendHciCmdSync(Dev->UartTarget, h4, len, evt, sizeof(evt), &evtLen);
    }

    while (NT_SUCCESS(status) && off + 3u <= size) {
        USHORT op   = (USHORT)(buf[off] | ((USHORT)buf[off + 1u] << 8));
        UCHAR  plen = buf[off + 2u];
        USHORT len  = BcmBuildHciCommand(h4, op, &buf[off + 3u], plen);
        status = BtSendHciCmdSync(Dev->UartTarget, h4, len, evt, sizeof(evt), &evtLen);
        off += 3u + plen;
    }

    ExFreePoolWithTag(buf, SWBT_POOL_TAG);
    if (NT_SUCCESS(status)) {
        LARGE_INTEGER delay;
        delay.QuadPart = -250LL * 10000LL;
        KeDelayExecutionThread(KernelMode, FALSE, &delay);
        Dev->PatchLoaded = TRUE;
    }
    return status;
}

VOID SwBtEvtChildIoDeviceControl(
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
    case IOCTL_BTHX_GET_VERSION: {
        PBTHX_VERSION ver;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(BTHX_VERSION), &outBuf, NULL);
        if (NT_SUCCESS(status)) {
            ver = (PBTHX_VERSION)outBuf;
            ver->Version = BTHX_DDI_VERSION_1;
            info = sizeof(BTHX_VERSION);
        }
        break;
    }
    case IOCTL_BTHX_SET_VERSION:
        status = STATUS_SUCCESS;
        break;
    case IOCTL_BTHX_QUERY_CAPABILITIES: {
        PBTHX_CAPABILITIES caps;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(BTHX_CAPABILITIES), &outBuf, NULL);
        if (NT_SUCCESS(status)) {
            caps = (PBTHX_CAPABILITIES)outBuf;
            RtlZeroMemory(caps, sizeof(*caps));
            caps->MaxAclTransferInSize = 1021u;
            caps->ScoSupport           = BthxScoSupportHciBypass;
            caps->MaxScoChannels       = 1u;
            caps->IsDeviceIdleCapable  = TRUE;
            caps->IsDeviceWakeCapable  = TRUE;
            info = sizeof(BTHX_CAPABILITIES);
        }
        break;
    }
    case IOCTL_BTHX_WRITE_HCI: {
        PBTHX_HCI_READ_WRITE_CONTEXT ctx;
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(BTHX_HCI_READ_WRITE_CONTEXT), &inBuf, NULL);
        if (NT_SUCCESS(status)) {
            WDF_MEMORY_DESCRIPTOR mem;
            ctx = (PBTHX_HCI_READ_WRITE_CONTEXT)inBuf;
            WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&mem, ctx->Data, ctx->DataLen);
            status = WdfIoTargetSendWriteSynchronously(Dev->UartTarget, NULL, &mem, NULL, NULL, NULL);
            if (NT_SUCCESS(status)) info = ctx->DataLen;
        }
        break;
    }
    case IOCTL_BTHX_READ_HCI: {
        PBTHX_HCI_READ_WRITE_CONTEXT ctx;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(BTHX_HCI_READ_WRITE_CONTEXT), &outBuf, NULL);
        if (NT_SUCCESS(status)) {
            WDF_MEMORY_DESCRIPTOR mem;
            ULONG_PTR read = 0;
            ctx = (PBTHX_HCI_READ_WRITE_CONTEXT)outBuf;
            WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&mem, ctx->Data, ctx->DataLen);
            status = WdfIoTargetSendReadSynchronously(Dev->UartTarget, NULL, &mem, NULL, NULL, &read);
            if (NT_SUCCESS(status)) {
                ctx->DataLen = (ULONG)read;
                info = sizeof(BTHX_HCI_READ_WRITE_CONTEXT) + (size_t)read;
            }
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
    WDFDEVICE child;
    DECLARE_CONST_UNICODE_STRING(hwId, L"MS_BTHX_BTHMINI");
    DECLARE_CONST_UNICODE_STRING(instId, L"SwitchV2IowaBthMini");
    NTSTATUS status;
    UNREFERENCED_PARAMETER(ChildList);
    UNREFERENCED_PARAMETER(IdentificationDescription);

    status = WdfPdoInitAssignDeviceID(ChildInit, &hwId);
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
    qCfg.EvtIoDeviceControl = SwBtEvtChildIoDeviceControl;
    return WdfIoQueueCreate(child, &qCfg, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
}

NTSTATUS SwBtEvtPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PSWBT_DEVICE Dev = SwBtGetContext(Device);
    WDF_IO_TARGET_OPEN_PARAMS openParams;
    WDF_OBJECT_ATTRIBUTES attrs;
    DECLARE_UNICODE_STRING_SIZE(path, RESOURCE_HUB_PATH_CHARS);
    ULONG i, count = WdfCmResourceListGetCount(ResourcesTranslated);
    NTSTATUS status;
    UNREFERENCED_PARAMETER(ResourcesRaw);

    Dev->HasUartConn = FALSE;
    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeConnection &&
            desc->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
            desc->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_UART) {
            Dev->UartConnId.LowPart  = desc->u.Connection.IdLowPart;
            Dev->UartConnId.HighPart = desc->u.Connection.IdHighPart;
            Dev->HasUartConn = TRUE;
            break;
        }
    }
    if (!Dev->HasUartConn) return STATUS_DEVICE_CONFIGURATION_ERROR;

    status = RESOURCE_HUB_CREATE_PATH_FROM_ID(&path, Dev->UartConnId.LowPart, Dev->UartConnId.HighPart);
    if (!NT_SUCCESS(status)) return status;

    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = Device;
    status = WdfIoTargetCreate(Device, &attrs, &Dev->UartTarget);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&openParams, &path, GENERIC_READ | GENERIC_WRITE);
    return WdfIoTargetOpen(Dev->UartTarget, &openParams);
}

NTSTATUS SwBtEvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PSWBT_DEVICE Dev = SwBtGetContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (Dev->UartTarget != NULL) {
        WdfIoTargetClose(Dev->UartTarget);
        Dev->UartTarget = NULL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS SwBtEvtD0Entry(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PSWBT_DEVICE Dev = SwBtGetContext(Device);
    UCHAR cmd[16], evt[260];
    ULONG evtLen = 0;
    USHORT len;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(PreviousState);

    Dev->ActiveBaud = BCM_BT_BAUD_ROM;
    (VOID)BtSetUartBaud(Dev->UartTarget, BCM_BT_BAUD_ROM, FALSE);

    len = BcmBuildHciCommand(cmd, HCI_OP_RESET, NULL, 0);
    status = BtSendHciCmdSync(Dev->UartTarget, cmd, len, evt, sizeof(evt), &evtLen);
    if (!NT_SUCCESS(status)) return status;

    status = BtLoadAndFlashHcd(Dev);
    if (!NT_SUCCESS(status)) return status;

    len = BcmBuildBaudUpdateCmd(cmd, BCM_BT_BAUD_HS);
    if (NT_SUCCESS(BtSendHciCmdSync(Dev->UartTarget, cmd, len, evt, sizeof(evt), &evtLen))) {
        (VOID)BtSetUartBaud(Dev->UartTarget, BCM_BT_BAUD_HS, TRUE);
        Dev->ActiveBaud = BCM_BT_BAUD_HS;
    }

    {
        SWBT_CHILD_PDO_ID childId;
        WDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER_INIT(&childId.Header, sizeof(childId));
        childId.SerialNumber = 1u;
        (VOID)WdfChildListAddOrUpdateChildDescriptionAsPresent(Dev->ChildList, &childId.Header, NULL);
    }
    return STATUS_SUCCESS;
}

NTSTATUS SwBtEvtD0Exit(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PSWBT_DEVICE Dev = SwBtGetContext(Device);
    UNREFERENCED_PARAMETER(TargetState);
    if (Dev->UartTarget != NULL && Dev->ActiveBaud != BCM_BT_BAUD_ROM) {
        UCHAR cmd[16], evt[64];
        ULONG evtLen = 0;
        USHORT len = BcmBuildBaudUpdateCmd(cmd, BCM_BT_BAUD_ROM);
        (VOID)BtSendHciCmdSync(Dev->UartTarget, cmd, len, evt, sizeof(evt), &evtLen);
        (VOID)BtSetUartBaud(Dev->UartTarget, BCM_BT_BAUD_ROM, FALSE);
        Dev->ActiveBaud = BCM_BT_BAUD_ROM;
    }
    return STATUS_SUCCESS;
}

NTSTATUS SwBtEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_CHILD_LIST_CONFIG childCfg;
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
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, SwBtEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
