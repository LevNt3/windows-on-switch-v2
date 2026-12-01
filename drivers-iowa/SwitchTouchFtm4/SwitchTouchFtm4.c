/* SPDX-License-Identifier: MIT */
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

typedef struct _TOUCH_SLOT {
    BOOLEAN Active;
    USHORT  X;
    USHORT  Y;
} TOUCH_SLOT;

typedef struct _FTM4_DEVICE {
    WDFDEVICE               Device;
    WDFIOTARGET             I2cTarget;
    WDFINTERRUPT            GpioInterrupt;
    WDFWORKITEM             EventWorkItem;
    WDFSPINLOCK             SlotLock;
    VHFHANDLE               VhfHandle;
    LARGE_INTEGER           I2cConnId;
    BOOLEAN                 HasConnId;
    TOUCH_SLOT              Slots[FTM4_MAX_CONTACTS];
    FTM4_HID_TOUCH_REPORT   Report;
} FTM4_DEVICE, *PFTM4_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(FTM4_DEVICE, Ftm4GetContext)

DRIVER_INITIALIZE                   DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD           Ftm4EvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE     Ftm4EvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE     Ftm4EvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY             Ftm4EvtD0Entry;
EVT_WDF_DEVICE_D0_EXIT              Ftm4EvtD0Exit;
EVT_WDF_INTERRUPT_ISR               Ftm4EvtIsr;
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
    ULONG id, count = 0;

    if (Dev->VhfHandle == NULL) return;

    WdfSpinLockAcquire(Dev->SlotLock);
    RtlZeroMemory(&Dev->Report, sizeof(Dev->Report));
    Dev->Report.ReportId = FTM4_REPORT_ID_TOUCH;
    for (id = 0; id < FTM4_MAX_CONTACTS; ++id) {
        if (!Dev->Slots[id].Active) continue;
        Dev->Report.Contacts[count].Flags     = 0x03u; /* TipSwitch | InRange */
        Dev->Report.Contacts[count].ContactId = (UCHAR)id;
        Dev->Report.Contacts[count].X         = Dev->Slots[id].X;
        Dev->Report.Contacts[count].Y         = Dev->Slots[id].Y;
        count++;
    }
    Dev->Report.ContactCount = (UCHAR)count;
    WdfSpinLockRelease(Dev->SlotLock);

    pkt.reportBuffer    = (PUCHAR)&Dev->Report;
    pkt.reportBufferLen = sizeof(Dev->Report);
    pkt.reportId        = FTM4_REPORT_ID_TOUCH;
    (VOID)VhfReadReportSubmit(Dev->VhfHandle, &pkt);
}

VOID Ftm4EvtWorkItem(_In_ WDFWORKITEM WorkItem)
{
    PFTM4_DEVICE dev = Ftm4GetContext(WdfWorkItemGetParentObject(WorkItem));
    UCHAR evCmd = FTM4_CMD_READ_ONE_EVENT;
    UCHAR raw[FTM4_EVENT_SIZE];
    ULONG i;
    BOOLEAN changed = FALSE;

    for (i = 0; i < FTM4_MAX_BATCH_EVENTS; ++i) {
        FTM4_DECODED_EVENT ev;
        if (!NT_SUCCESS(Ftm4SpbWriteRead(dev->I2cTarget, &evCmd, 1, raw, sizeof(raw)))) {
            break;
        }
        Ftm4DecodeEvent(raw, &ev);
        if (ev.EventId == FTM4_EV_NO_EVENT) {
            break;
        }
        if (ev.Slot >= FTM4_MAX_CONTACTS) {
            continue;
        }

        WdfSpinLockAcquire(dev->SlotLock);
        if (ev.EventId == FTM4_EV_MULTI_TOUCH_ENTER || ev.EventId == FTM4_EV_MULTI_TOUCH_MOTION) {
            dev->Slots[ev.Slot].Active = TRUE;
            dev->Slots[ev.Slot].X      = ev.PortraitX;
            dev->Slots[ev.Slot].Y      = ev.PortraitY;
            changed = TRUE;
        } else if (ev.EventId == FTM4_EV_MULTI_TOUCH_LEAVE) {
            dev->Slots[ev.Slot].Active = FALSE;
            changed = TRUE;
        }
        WdfSpinLockRelease(dev->SlotLock);
    }

    if (changed) {
        Ftm4SubmitHidReport(dev);
    }
}

BOOLEAN Ftm4EvtIsr(_In_ WDFINTERRUPT Interrupt, _In_ ULONG MessageID)
{
    PFTM4_DEVICE dev = Ftm4GetContext(WdfInterruptGetDevice(Interrupt));
    UNREFERENCED_PARAMETER(MessageID);
    WdfWorkItemEnqueue(dev->EventWorkItem);
    return TRUE;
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

    status = VhfCreate(&vhfConfig, &dev->VhfHandle);
    if (!NT_SUCCESS(status)) return status;
    return VhfStart(dev->VhfHandle);
}

NTSTATUS Ftm4EvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PFTM4_DEVICE dev = Ftm4GetContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);

    WdfWorkItemFlush(dev->EventWorkItem);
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
    const UCHAR readChipCmd[3] = { FTM4_CMD_HW_REG_READ, 0x00u, FTM4_HW_REG_CHIP_ID_LO };
    const UCHAR clearCmd       = FTM4_CMD_CLEAR_EVENT_STACK;
    const UCHAR modeCmd[2]     = { FTM4_CMD_SWITCH_SENSE_MODE, FTM4_SENSE_MODE_FINGER };
    const UCHAR senseOnCmd     = FTM4_CMD_MS_MT_SENSE_ON;
    UCHAR chipBuf[7] = { 0 };
    USHORT chipId;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(PreviousState);

    status = Ftm4SpbWriteRead(dev->I2cTarget, readChipCmd, sizeof(readChipCmd), chipBuf, sizeof(chipBuf));
    if (!NT_SUCCESS(status)) return status;

    chipId = ((USHORT)chipBuf[1] << 8) | chipBuf[2];
    if (chipId != FTM4_CHIP_ID_EXPECTED) {
        return STATUS_DEVICE_DOES_NOT_EXIST;
    }

    (VOID)Ftm4SpbWrite(dev->I2cTarget, &clearCmd, 1);
    (VOID)Ftm4SpbWrite(dev->I2cTarget, modeCmd, sizeof(modeCmd));
    return Ftm4SpbWrite(dev->I2cTarget, &senseOnCmd, 1);
}

NTSTATUS Ftm4EvtD0Exit(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PFTM4_DEVICE dev = Ftm4GetContext(Device);
    const UCHAR sleepCmd = FTM4_CMD_SLEEP_IN;
    UNREFERENCED_PARAMETER(TargetState);
    if (dev->I2cTarget != NULL) {
        (VOID)Ftm4SpbWrite(dev->I2cTarget, &sleepCmd, 1);
    }
    return STATUS_SUCCESS;
}

NTSTATUS Ftm4EvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_INTERRUPT_CONFIG irqConfig;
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

    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = device;
    status = WdfSpinLockCreate(&attrs, &dev->SlotLock);
    if (!NT_SUCCESS(status)) return status;

    WDF_WORKITEM_CONFIG_INIT(&workConfig, Ftm4EvtWorkItem);
    status = WdfWorkItemCreate(&workConfig, &attrs, &dev->EventWorkItem);
    if (!NT_SUCCESS(status)) return status;

    WDF_INTERRUPT_CONFIG_INIT(&irqConfig, Ftm4EvtIsr, NULL);
    return WdfInterruptCreate(device, &irqConfig, WDF_NO_OBJECT_ATTRIBUTES, &dev->GpioInterrupt);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, Ftm4EvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
