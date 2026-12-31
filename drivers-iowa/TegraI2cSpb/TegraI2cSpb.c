/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Clean-room WDK KMDF + SpbCx controller driver for NVIDIA Tegra X1+ (T210b01 / Iowa)
 * Target ACPI instances: I2C1 (0x7000C000), I2C3 (0x7000C500), I2C5 (0x7000D000).
 */

#include <ntddk.h>
#include <wdf.h>
#include <spbcx.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>

#define TEGRA_I2C_POOL_TAG              '2ITw'

typedef struct _TEGRA_I2C_CONTROLLER {
    WDFDEVICE       Device;
    WDFSPINLOCK     IoLock;
    volatile UCHAR *Regs;
    ULONG           RegsLength;
    ULONG           PhysLow;
} TEGRA_I2C_CONTROLLER, *PTEGRA_I2C_CONTROLLER;

typedef struct _TEGRA_I2C_TARGET {
    USHORT  Address7Bit;
    ULONG   ClockHz;
} TEGRA_I2C_TARGET, *PTEGRA_I2C_TARGET;

/* reshub.h has only the common part; ACPI 6.x "I2C Serial Bus Connection Resource Descriptor" adds these. */
#pragma pack(push, 1)
typedef struct _TEGRA_I2C_CONNECTION {
    PNP_SERIAL_BUS_DESCRIPTOR Bus;
    ULONG   SpeedHz;
    USHORT  Address;
} TEGRA_I2C_CONNECTION, *PTEGRA_I2C_CONNECTION;
#pragma pack(pop)

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TEGRA_I2C_CONTROLLER, TegraI2cGetController)
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TEGRA_I2C_TARGET,     TegraI2cGetTarget)

DRIVER_INITIALIZE                       DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD               TegraI2cEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE         TegraI2cEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE         TegraI2cEvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY                 TegraI2cEvtD0Entry;
EVT_SPB_TARGET_CONNECT                  TegraI2cEvtTargetConnect;
EVT_SPB_CONTROLLER_READ                 TegraI2cEvtIoRead;
EVT_SPB_CONTROLLER_WRITE                TegraI2cEvtIoWrite;
EVT_SPB_CONTROLLER_SEQUENCE             TegraI2cEvtIoSequence;

#include "TegraI2cXfer.h"

static NTSTATUS TegraI2cTransfer(PTEGRA_I2C_CONTROLLER Ctl, USHORT Addr7Bit, const UCHAR *TxBuf, ULONG TxLen,
                                 UCHAR *RxBuf, ULONG RxLen, SIZE_T *BytesTransferred)
{
    NTSTATUS status;
    WdfSpinLockAcquire(Ctl->IoLock);
    status = TegraI2cPacketTransfer(Ctl, Addr7Bit, TxBuf, TxLen, RxBuf, RxLen, BytesTransferred);
    WdfSpinLockRelease(Ctl->IoLock);
    return status;
}

static NTSTATUS CopyFromRequestMdl(SPBREQUEST Request, ULONG Index, UCHAR **OutBuf, ULONG *OutLen)
{
    SPB_TRANSFER_DESCRIPTOR desc;
    PMDL mdl = NULL;
    PVOID sysVa;
    UCHAR *buf;

    SPB_TRANSFER_DESCRIPTOR_INIT(&desc);
    SpbRequestGetTransferParameters(Request, Index, &desc, &mdl);
    if (desc.TransferLength == 0 || desc.TransferLength > TEGRA_I2C_MAX_FIFO_CHUNK) {
        return STATUS_INVALID_PARAMETER;
    }
    sysVa = MmGetSystemAddressForMdlSafe(mdl, NormalPagePriority | MdlMappingNoExecute);
    if (sysVa == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    buf = (UCHAR *)ExAllocatePool2(POOL_FLAG_NON_PAGED, desc.TransferLength, TEGRA_I2C_POOL_TAG);
    if (buf == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(buf, sysVa, desc.TransferLength);
    *OutBuf = buf;
    *OutLen = (ULONG)desc.TransferLength;
    return STATUS_SUCCESS;
}

static NTSTATUS CopyToRequestMdl(SPBREQUEST Request, ULONG Index, const UCHAR *InBuf, ULONG Len)
{
    SPB_TRANSFER_DESCRIPTOR desc;
    PMDL mdl = NULL;
    PVOID sysVa;

    SPB_TRANSFER_DESCRIPTOR_INIT(&desc);
    SpbRequestGetTransferParameters(Request, Index, &desc, &mdl);
    sysVa = MmGetSystemAddressForMdlSafe(mdl, NormalPagePriority | MdlMappingNoExecute);
    if (sysVa == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(sysVa, InBuf, min(Len, (ULONG)desc.TransferLength));
    return STATUS_SUCCESS;
}

NTSTATUS TegraI2cEvtTargetConnect(_In_ WDFDEVICE Device, _In_ SPBTARGET Target)
{
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER props;
    PTEGRA_I2C_CONNECTION conn;
    SPB_CONNECTION_PARAMETERS params;
    PTEGRA_I2C_TARGET targetCtx;
    UNREFERENCED_PARAMETER(Device);

    targetCtx = TegraI2cGetTarget(Target);
    SPB_CONNECTION_PARAMETERS_INIT(&params);
    SpbTargetGetConnectionParameters(Target, &params);

    props = (PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER)params.ConnectionParameters;
    if (props == NULL || props->PropertiesLength < sizeof(*conn)) {
        return STATUS_INVALID_PARAMETER;
    }
    conn = (PTEGRA_I2C_CONNECTION)props->ConnectionProperties;
    if (conn->Address > 0x7Fu) {
        return STATUS_NOT_SUPPORTED;
    }
    targetCtx->Address7Bit = conn->Address;
    targetCtx->ClockHz     = conn->SpeedHz;
    return STATUS_SUCCESS;
}

VOID TegraI2cEvtIoRead(_In_ WDFDEVICE Device, _In_ SPBTARGET Target, _In_ SPBREQUEST Request, _In_ size_t Length)
{
    PTEGRA_I2C_CONTROLLER ctl = TegraI2cGetController(Device);
    PTEGRA_I2C_TARGET target = TegraI2cGetTarget(Target);
    UCHAR *rxBuf;
    SIZE_T done = 0;
    NTSTATUS status;

    if (Length == 0 || Length > TEGRA_I2C_MAX_FIFO_CHUNK) {
        SpbRequestComplete(Request, STATUS_INVALID_PARAMETER);
        return;
    }
    rxBuf = (UCHAR *)ExAllocatePool2(POOL_FLAG_NON_PAGED, Length, TEGRA_I2C_POOL_TAG);
    if (rxBuf == NULL) {
        SpbRequestComplete(Request, STATUS_INSUFFICIENT_RESOURCES);
        return;
    }
    status = TegraI2cTransfer(ctl, target->Address7Bit, NULL, 0, rxBuf, (ULONG)Length, &done);
    if (NT_SUCCESS(status)) {
        status = CopyToRequestMdl(Request, 0, rxBuf, (ULONG)Length);
    }
    ExFreePoolWithTag(rxBuf, TEGRA_I2C_POOL_TAG);
    WdfRequestSetInformation((WDFREQUEST)Request, done);
    SpbRequestComplete(Request, status);
}

VOID TegraI2cEvtIoWrite(_In_ WDFDEVICE Device, _In_ SPBTARGET Target, _In_ SPBREQUEST Request, _In_ size_t Length)
{
    PTEGRA_I2C_CONTROLLER ctl = TegraI2cGetController(Device);
    PTEGRA_I2C_TARGET target = TegraI2cGetTarget(Target);
    UCHAR *txBuf = NULL;
    ULONG txLen = 0;
    SIZE_T done = 0;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Length);

    status = CopyFromRequestMdl(Request, 0, &txBuf, &txLen);
    if (NT_SUCCESS(status)) {
        status = TegraI2cTransfer(ctl, target->Address7Bit, txBuf, txLen, NULL, 0, &done);
    }
    if (txBuf != NULL) {
        ExFreePoolWithTag(txBuf, TEGRA_I2C_POOL_TAG);
    }
    WdfRequestSetInformation((WDFREQUEST)Request, done);
    SpbRequestComplete(Request, status);
}

VOID TegraI2cEvtIoSequence(_In_ WDFDEVICE Device, _In_ SPBTARGET Target, _In_ SPBREQUEST Request, _In_ ULONG TransferCount)
{
    PTEGRA_I2C_CONTROLLER ctl = TegraI2cGetController(Device);
    PTEGRA_I2C_TARGET target = TegraI2cGetTarget(Target);
    SPB_TRANSFER_DESCRIPTOR d0, d1;
    PMDL mdl1 = NULL;
    UCHAR *txBuf = NULL, *rxBuf = NULL;
    ULONG txLen = 0, rxLen = 0;
    SIZE_T done = 0;
    NTSTATUS status;

    if (TransferCount != 2) {
        SpbRequestComplete(Request, STATUS_NOT_SUPPORTED);
        return;
    }
    SPB_TRANSFER_DESCRIPTOR_INIT(&d0);
    SPB_TRANSFER_DESCRIPTOR_INIT(&d1);
    SpbRequestGetTransferParameters(Request, 0, &d0, NULL);
    SpbRequestGetTransferParameters(Request, 1, &d1, &mdl1);

    if (d0.Direction != SpbTransferDirectionToDevice || d1.Direction != SpbTransferDirectionFromDevice ||
        d1.TransferLength == 0 || d1.TransferLength > TEGRA_I2C_MAX_FIFO_CHUNK) {
        SpbRequestComplete(Request, STATUS_NOT_SUPPORTED);
        return;
    }

    status = CopyFromRequestMdl(Request, 0, &txBuf, &txLen);
    if (NT_SUCCESS(status)) {
        rxLen = (ULONG)d1.TransferLength;
        rxBuf = (UCHAR *)ExAllocatePool2(POOL_FLAG_NON_PAGED, rxLen, TEGRA_I2C_POOL_TAG);
        if (rxBuf == NULL) {
            status = STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    if (NT_SUCCESS(status)) {
        status = TegraI2cTransfer(ctl, target->Address7Bit, txBuf, txLen, rxBuf, rxLen, &done);
        if (NT_SUCCESS(status)) {
            status = CopyToRequestMdl(Request, 1, rxBuf, rxLen);
        }
    }

    if (txBuf != NULL) ExFreePoolWithTag(txBuf, TEGRA_I2C_POOL_TAG);
    if (rxBuf != NULL) ExFreePoolWithTag(rxBuf, TEGRA_I2C_POOL_TAG);
    WdfRequestSetInformation((WDFREQUEST)Request, done);
    SpbRequestComplete(Request, status);
}

NTSTATUS TegraI2cEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PTEGRA_I2C_CONTROLLER ctl = TegraI2cGetController(Device);
    ULONG i;
    ULONG count = WdfCmResourceListGetCount(ResourcesTranslated);
    UNREFERENCED_PARAMETER(ResourcesRaw);

    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeMemory && ctl->Regs == NULL) {
            ctl->PhysLow    = desc->u.Memory.Start.LowPart;
            ctl->RegsLength = desc->u.Memory.Length;
            ctl->Regs = (volatile UCHAR *)MmMapIoSpaceEx(
                desc->u.Memory.Start, desc->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
    }
    return (ctl->Regs != NULL) ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

NTSTATUS TegraI2cEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PTEGRA_I2C_CONTROLLER ctl = TegraI2cGetController(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (ctl->Regs != NULL) {
        MmUnmapIoSpace((PVOID)ctl->Regs, ctl->RegsLength);
        ctl->Regs = NULL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS TegraI2cEvtD0Entry(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PTEGRA_I2C_CONTROLLER ctl = TegraI2cGetController(Device);
    UNREFERENCED_PARAMETER(PreviousState);

    /* Keep firmware CAR/pinmux clock intact; only flush the FIFOs (never probe 0x1B on T210b01).
       A stuck bus is cleared by the first transfer that fails on it. */
    RegWrite(ctl, TEGRA_I2C_INT_MASK, 0);
    TegraI2cFlushFifos(ctl);
    (VOID)TegraI2cWaitConfigLoad(ctl);
    RegWrite(ctl, TEGRA_I2C_INT_STATUS, RegRead(ctl, TEGRA_I2C_INT_STATUS));
    return STATUS_SUCCESS;
}

NTSTATUS TegraI2cEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_OBJECT_ATTRIBUTES attrs;
    SPB_CONTROLLER_CONFIG spbConfig;
    PTEGRA_I2C_CONTROLLER ctl;
    WDFDEVICE device;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);

    status = SpbDeviceInitConfig(DeviceInit);
    if (!NT_SUCCESS(status)) return status;

    WdfDeviceInitSetPowerPageable(DeviceInit);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = TegraI2cEvtPrepareHardware;
    pnpCallbacks.EvtDeviceReleaseHardware = TegraI2cEvtReleaseHardware;
    pnpCallbacks.EvtDeviceD0Entry         = TegraI2cEvtD0Entry;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, TEGRA_I2C_CONTROLLER);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;

    ctl = TegraI2cGetController(device);
    ctl->Device = device;

    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = device;
    status = WdfSpinLockCreate(&attrs, &ctl->IoLock);
    if (!NT_SUCCESS(status)) return status;

    /* Transfers are polled. Do not connect the interrupt: the line stays asserted during a transfer. */
    SPB_CONTROLLER_CONFIG_INIT(&spbConfig);
    spbConfig.ControllerDispatchType = WdfIoQueueDispatchSequential;
    spbConfig.EvtSpbTargetConnect    = TegraI2cEvtTargetConnect;
    spbConfig.EvtSpbIoRead           = TegraI2cEvtIoRead;
    spbConfig.EvtSpbIoWrite          = TegraI2cEvtIoWrite;
    spbConfig.EvtSpbIoSequence       = TegraI2cEvtIoSequence;

    status = SpbDeviceInitialize(device, &spbConfig);
    if (!NT_SUCCESS(status)) return status;

    /* SpbCx silently ignores this before SpbDeviceInitialize, leaving targets without a context. */
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, TEGRA_I2C_TARGET);
    SpbControllerSetTargetAttributes(device, &attrs);
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, TegraI2cEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
