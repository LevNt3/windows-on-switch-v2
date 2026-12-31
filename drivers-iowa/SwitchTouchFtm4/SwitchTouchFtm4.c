/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Clean-room WDK KMDF + Virtual HID Framework (vhf.sys) multitouch driver
 * for Switch V2 (Iowa / T210b01) STMicroelectronics FTM4 on I2C3 (0x49).
 */

#include <ntddk.h>
#include <wdf.h>
#include <hidport.h>
#include <vhf.h>
#include <spb.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>

#include "Ftm4Protocol.h"

#define FTM4_POLL_MS    10
#define FTM4_RESTART_POLLS 10   /* 0.1 s from the chip's own restart to the new start */
#define FTM4_RETRY_POLLS 100    /* 1 s between starts that fail */
#define FTM4_QUIET_POLLS 50     /* 0.5 s, longer than FTM4_DOUBT_POLLS, so no finger is down any more */
#define FTM4_KEY        L"IowaTouch" /* HKLM\HARDWARE\DEVICEMAP\IowaTouch, kept in memory only */

typedef struct _FTM4_DEVICE {
    WDFDEVICE               Device;
    WDFIOTARGET             I2cTarget;
    WDFTIMER                PollTimer; /* the GPIO driver refuses PX1, so it cannot interrupt */
    WDFWORKITEM             EventWorkItem;
    VHFHANDLE               VhfHandle;
    LARGE_INTEGER           I2cConnId;
    BOOLEAN                 HasConnId;
    BOOLEAN                 Started;    /* once since the hardware was given to the driver */
    ULONG                   StartIn;    /* polls until the chip is started again, 0 = it runs */
    ULONG                   QuietIn;    /* quiet polls until the chip is started again, 0 = no doubt that it scans */
    FTM4_SLOT               Slots[FTM4_MAX_CONTACTS];
    FTM4_HID_TOUCH_REPORT   Report;
} FTM4_DEVICE, *PFTM4_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(FTM4_DEVICE, Ftm4GetContext)

DRIVER_INITIALIZE                   DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD           Ftm4EvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE     Ftm4EvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE     Ftm4EvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY             Ftm4EvtD0Entry;
EVT_WDF_DEVICE_D0_EXIT              Ftm4EvtD0Exit;
EVT_WDF_TIMER                       Ftm4EvtTimer;
EVT_WDF_WORKITEM                    Ftm4EvtWorkItem;
EVT_VHF_ASYNC_OPERATION             Ftm4EvtVhfGetFeature;

static NTSTATUS Ftm4SpbWrite(WDFIOTARGET Target, const UCHAR *Data, ULONG Len)
{
    WDF_MEMORY_DESCRIPTOR memDesc;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&memDesc, (PVOID)Data, Len);
    return WdfIoTargetSendWriteSynchronously(Target, NULL, &memDesc, NULL, NULL, NULL);
}

static NTSTATUS Ftm4SpbWriteRead(
    WDFIOTARGET Target, const UCHAR *Tx, ULONG TxLen, UCHAR *Rx, ULONG RxLen)
{
    SPB_TRANSFER_LIST_AND_ENTRIES(2) seq;
    WDF_MEMORY_DESCRIPTOR memDesc;

    SPB_TRANSFER_LIST_INIT(&seq.List, 2);
    seq.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, (PVOID)Tx, TxLen);
    seq.List.Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, Rx, RxLen);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&memDesc, &seq, sizeof(seq));
    return WdfIoTargetSendIoctlSynchronously(Target, NULL, IOCTL_SPB_EXECUTE_SEQUENCE, &memDesc, NULL, NULL, NULL);
}

int Ftm4Transfer(void *Ctx, const u8_t *Tx, u32_t TxLen, u8_t *Rx, u32_t RxLen)
{
    WDFIOTARGET target = ((PFTM4_DEVICE)Ctx)->I2cTarget;
    return RxLen ? Ftm4SpbWriteRead(target, Tx, TxLen, Rx, RxLen) : Ftm4SpbWrite(target, Tx, TxLen);
}

static NTSTATUS Ftm4OpenI2cTarget(WDFDEVICE Device, LARGE_INTEGER ConnId, WDFIOTARGET *OutTarget)
{
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_IO_TARGET_OPEN_PARAMS openParams;
    DECLARE_UNICODE_STRING_SIZE(path, RESOURCE_HUB_PATH_CHARS);
    WDFIOTARGET target;
    NTSTATUS status;

    status = RESOURCE_HUB_CREATE_PATH_FROM_ID(&path, ConnId.LowPart, ConnId.HighPart);
    if (!NT_SUCCESS(status)) return status;

    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = Device;
    status = WdfIoTargetCreate(Device, &attrs, &target);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&openParams, &path, GENERIC_READ | GENERIC_WRITE);
    openParams.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE;
    openParams.CreateDisposition = FILE_OPEN;
    status = WdfIoTargetOpen(target, &openParams);
    if (!NT_SUCCESS(status)) {
        WdfObjectDelete(target);
        return status;
    }
    *OutTarget = target;
    return STATUS_SUCCESS;
}

static VOID Ftm4SubmitHidReport(PFTM4_DEVICE Dev)
{
    HID_XFER_PACKET pkt;

    if (Dev->VhfHandle == NULL) return;

    Ftm4BuildReport(Dev->Slots, &Dev->Report);

    pkt.reportBuffer    = (PUCHAR)&Dev->Report;
    pkt.reportBufferLen = sizeof(Dev->Report);
    pkt.reportId        = FTM4_REPORT_ID_TOUCH;
    (VOID)VhfReadReportSubmit(Dev->VhfHandle, &pkt);
}

static int Ftm4StartAndLog(PFTM4_DEVICE Dev)
{
    int modeStatus, status = Ftm4Start(Dev, &modeStatus);
    Dev->QuietIn = 0;
    (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, FTM4_KEY, L"ModeStatus", REG_DWORD, &modeStatus,
                                sizeof(modeStatus));
    return status;
}

VOID Ftm4EvtWorkItem(_In_ WDFWORKITEM WorkItem)
{
    PFTM4_DEVICE dev = Ftm4GetContext(WdfWorkItemGetParentObject(WorkItem));
    UCHAR evCmd = FTM4_CMD_READ_ONE_EVENT;
    UCHAR raw[FTM4_EVENT_SIZE];
    ULONG i;
    int reported = Ftm4LiftDoubtful(dev->Slots);

    if (reported) {
        Ftm4SubmitHidReport(dev);
    }
    if (dev->StartIn != 0) {
        if (--dev->StartIn == 0 && Ftm4StartAndLog(dev) != 0) {
            dev->StartIn = FTM4_RETRY_POLLS;
        }
        return;
    }
    for (i = 0; i < FTM4_MAX_BATCH_EVENTS; ++i) {
        FTM4_DECODED_EVENT ev;
        if (!NT_SUCCESS(Ftm4SpbWriteRead(dev->I2cTarget, &evCmd, 1, raw, sizeof(raw)))) {
            Ftm4EventsLost(dev->Slots);
            /* The lost event may be the one that says that the chip has restarted. Only a touch proves that it scans. */
            if (dev->QuietIn == 0) dev->QuietIn = FTM4_QUIET_POLLS;
            break;
        }
        if (Ftm4ChipRestarted(raw)) {
            Ftm4EventsLost(dev->Slots);
            dev->StartIn = FTM4_RESTART_POLLS;
            break;
        }
        Ftm4DecodeEvent(raw, &ev);
        if (ev.EventId == FTM4_EV_NO_EVENT) {
            if (dev->QuietIn != 0 && --dev->QuietIn == 0) dev->StartIn = 1;
            break;
        }
        /* One report per event, or a tap inside one poll would be lost. */
        if (Ftm4LiftReplaced(dev->Slots, &ev)) {
            Ftm4SubmitHidReport(dev);
        }
        if (Ftm4ApplyEvent(dev->Slots, &ev)) {
            Ftm4SubmitHidReport(dev);
            dev->QuietIn = 0;
            reported = 1;
        }
    }
    /* A finger that rests may send no events, but Windows wants steady reports as long as one is down. */
    if (!reported && Ftm4AnyActive(dev->Slots)) {
        Ftm4SubmitHidReport(dev);
    }
}

VOID Ftm4EvtTimer(_In_ WDFTIMER Timer)
{
    /* I2C needs PASSIVE_LEVEL. A work item that is still queued is not queued twice. */
    WdfWorkItemEnqueue(Ftm4GetContext(WdfTimerGetParentObject(Timer))->EventWorkItem);
}

VOID Ftm4EvtVhfGetFeature(
    _In_ PVOID           VhfClientContext,
    _In_ VHFOPERATIONHANDLE VhfOperationHandle,
    _In_ PVOID           VhfOperationContext,
    _In_ PHID_XFER_PACKET HidTransferPacket)
{
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    UNREFERENCED_PARAMETER(VhfClientContext);
    UNREFERENCED_PARAMETER(VhfOperationContext);

    if (HidTransferPacket->reportId == FTM4_REPORT_ID_MAX_COUNT &&
        HidTransferPacket->reportBufferLen >= 2) {
        HidTransferPacket->reportBuffer[0] = FTM4_REPORT_ID_MAX_COUNT;
        HidTransferPacket->reportBuffer[1] = FTM4_MAX_CONTACTS;
        status = STATUS_SUCCESS;
    } else if (HidTransferPacket->reportId == FTM4_REPORT_ID_THQA &&
               HidTransferPacket->reportBufferLen >= 257) {
        RtlZeroMemory(HidTransferPacket->reportBuffer, 257);
        HidTransferPacket->reportBuffer[0] = FTM4_REPORT_ID_THQA;
        status = STATUS_SUCCESS;
    }
    VhfAsyncOperationComplete(VhfOperationHandle, status);
}

NTSTATUS Ftm4EvtPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PFTM4_DEVICE dev = Ftm4GetContext(Device);
    VHF_CONFIG vhfConfig;
    ULONG i, count = WdfCmResourceListGetCount(ResourcesTranslated);
    NTSTATUS status;
    UNREFERENCED_PARAMETER(ResourcesRaw);

    dev->HasConnId = FALSE;
    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeConnection &&
            desc->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
            desc->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C &&
            !dev->HasConnId) {
            dev->I2cConnId.LowPart  = desc->u.Connection.IdLowPart;
            dev->I2cConnId.HighPart = desc->u.Connection.IdHighPart;
            dev->HasConnId = TRUE;
        }
    }
    if (!dev->HasConnId) return STATUS_DEVICE_CONFIGURATION_ERROR;

    status = Ftm4OpenI2cTarget(Device, dev->I2cConnId, &dev->I2cTarget);
    if (!NT_SUCCESS(status)) return status;

    VHF_CONFIG_INIT(&vhfConfig,
                    WdfDeviceWdmGetDeviceObject(Device),
                    sizeof(gIowaFtm4ReportDescriptor),
                    (PUCHAR)gIowaFtm4ReportDescriptor);
    vhfConfig.VhfClientContext         = dev;
    vhfConfig.EvtVhfAsyncOperationGetFeature = Ftm4EvtVhfGetFeature;
    vhfConfig.VendorID                 = 0x0483; /* STMicroelectronics */
    vhfConfig.ProductID                = 0x3670; /* FTM4CD60DA1BE */
    vhfConfig.VersionNumber            = 0x0100;

    RtlZeroMemory(dev->Slots, sizeof(dev->Slots)); /* a new device for Windows */
    status = VhfCreate(&vhfConfig, &dev->VhfHandle);
    if (!NT_SUCCESS(status)) return status;
    return VhfStart(dev->VhfHandle);
}

NTSTATUS Ftm4EvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PFTM4_DEVICE dev = Ftm4GetContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);

    WdfWorkItemFlush(dev->EventWorkItem);
    dev->Started = FALSE;
    if (dev->VhfHandle != NULL) {
        VhfDelete(dev->VhfHandle, TRUE);
        dev->VhfHandle = NULL;
    }
    if (dev->I2cTarget != NULL) {
        WdfIoTargetClose(dev->I2cTarget);
        dev->I2cTarget = NULL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS Ftm4EvtD0Entry(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PFTM4_DEVICE dev = Ftm4GetContext(Device);
    int status = Ftm4StartAndLog(dev);
    UNREFERENCED_PARAMETER(PreviousState);

    /* After a sleep the chip was already there, so keep trying: an error here would remove the touch screen for good. */
    if (status != 0 && !dev->Started) return status < 0 ? status : STATUS_DEVICE_DOES_NOT_EXIST;
    dev->StartIn = status != 0 ? FTM4_RETRY_POLLS : 0;
    dev->Started = TRUE;
    Ftm4EventsLost(dev->Slots);
    WdfTimerStart(dev->PollTimer, WDF_REL_TIMEOUT_IN_MS(FTM4_POLL_MS));
    return STATUS_SUCCESS;
}

NTSTATUS Ftm4EvtD0Exit(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PFTM4_DEVICE dev = Ftm4GetContext(Device);
    const UCHAR stopCmd = FTM4_CMD_MS_MT_SENSE_OFF; /* the start undoes it; SLEEP_IN would also need SLEEP_OUT */
    UNREFERENCED_PARAMETER(TargetState);
    WdfTimerStop(dev->PollTimer, TRUE);
    WdfWorkItemFlush(dev->EventWorkItem);
    if (dev->I2cTarget != NULL) {
        (VOID)Ftm4SpbWrite(dev->I2cTarget, &stopCmd, 1);
    }
    return STATUS_SUCCESS;
}

NTSTATUS Ftm4EvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_TIMER_CONFIG timerConfig;
    WDF_WORKITEM_CONFIG workConfig;
    PFTM4_DEVICE dev;
    WDFDEVICE device;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);

    WdfDeviceInitSetPowerPageable(DeviceInit);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = Ftm4EvtPrepareHardware;
    pnpCallbacks.EvtDeviceReleaseHardware = Ftm4EvtReleaseHardware;
    pnpCallbacks.EvtDeviceD0Entry         = Ftm4EvtD0Entry;
    pnpCallbacks.EvtDeviceD0Exit          = Ftm4EvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, FTM4_DEVICE);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;

    dev = Ftm4GetContext(device);
    dev->Device = device;
    (VOID)RtlCreateRegistryKey(RTL_REGISTRY_DEVICEMAP, FTM4_KEY);

    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = device;
    WDF_WORKITEM_CONFIG_INIT(&workConfig, Ftm4EvtWorkItem);
    status = WdfWorkItemCreate(&workConfig, &attrs, &dev->EventWorkItem);
    if (!NT_SUCCESS(status)) return status;

    WDF_TIMER_CONFIG_INIT_PERIODIC(&timerConfig, Ftm4EvtTimer, FTM4_POLL_MS);
    return WdfTimerCreate(&timerConfig, &attrs, &dev->PollTimer);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, Ftm4EvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
