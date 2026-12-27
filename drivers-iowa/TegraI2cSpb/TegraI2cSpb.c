/* SPDX-License-Identifier: MIT */
/*
 * Clean-room WDK KMDF + SpbCx controller driver for NVIDIA Tegra X1+ (T210b01 / Iowa)
 * Target ACPI instances: I2C1 (0x7000C000), I2C3 (0x7000C500), I2C5 (0x7000D000).
 */

#include <ntddk.h>
#include <wdf.h>
#include <spbcx.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>

#include "TegraI2cHw.h"

#define TEGRA_I2C_POOL_TAG              '2ITw'
#define TEGRA_I2C_MAX_FIFO_CHUNK        32u
#define TEGRA_I2C_POLL_TIMEOUT_US       50000u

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

static __forceinline ULONG RegRead(PTEGRA_I2C_CONTROLLER Ctl, ULONG Off)
{
    return READ_REGISTER_ULONG((PULONG)(Ctl->Regs + Off));
}

static __forceinline VOID RegWrite(PTEGRA_I2C_CONTROLLER Ctl, ULONG Off, ULONG Val)
{
    WRITE_REGISTER_ULONG((PULONG)(Ctl->Regs + Off), Val);
}

static BOOLEAN TegraI2cWaitConfigLoad(PTEGRA_I2C_CONTROLLER Ctl)
{
    ULONG i;
    RegWrite(Ctl, TEGRA_I2C_CONFIG_LOAD,
             I2C_CONFIG_LOAD_RESERVED_BIT5 | I2C_CONFIG_LOAD_TIMEOUT | I2C_CONFIG_LOAD_MSTR);
    for (i = 0; i < 100; ++i) {
        if ((RegRead(Ctl, TEGRA_I2C_CONFIG_LOAD) & I2C_CONFIG_LOAD_MSTR) == 0) {
            return TRUE;
        }
        KeStallExecutionProcessor(1);
    }
    return FALSE;
}

static VOID TegraI2cFlushFifos(PTEGRA_I2C_CONTROLLER Ctl)
{
    ULONG i;
    RegWrite(Ctl, TEGRA_I2C_FIFO_CONTROL, I2C_FIFO_CTRL_RX_FLUSH | I2C_FIFO_CTRL_TX_FLUSH);
    for (i = 0; i < 100; ++i) {
        if ((RegRead(Ctl, TEGRA_I2C_FIFO_CONTROL) & (I2C_FIFO_CTRL_RX_FLUSH | I2C_FIFO_CTRL_TX_FLUSH)) == 0) {
            break;
        }
        KeStallExecutionProcessor(1);
    }
}

static VOID TegraI2cBusClear(PTEGRA_I2C_CONTROLLER Ctl)
{
    ULONG i;
    RegWrite(Ctl, TEGRA_I2C_BUS_CLEAR_CONFIG,
             I2C_BUS_CLEAR_SCLK_THRESH(9) | I2C_BUS_CLEAR_TERMINATE | I2C_BUS_CLEAR_ENABLE);
    (VOID)TegraI2cWaitConfigLoad(Ctl);
    for (i = 0; i < 50; ++i) {
        if (RegRead(Ctl, TEGRA_I2C_INT_STATUS) & I2C_INT_BUS_CLEAR_DONE) {
            break;
        }
        KeStallExecutionProcessor(25);
    }
    (VOID)RegRead(Ctl, TEGRA_I2C_BUS_CLEAR_STATUS);
    RegWrite(Ctl, TEGRA_I2C_INT_STATUS, I2C_INT_BUS_CLEAR_DONE);
}

/* The TX FIFO holds 8 words, less than the headers plus a full chunk. */
static BOOLEAN TegraI2cPushWord(PTEGRA_I2C_CONTROLLER Ctl, ULONG Word, ULONG *ElapsedUs)
{
    while (((RegRead(Ctl, TEGRA_I2C_FIFO_STATUS) >> I2C_FIFO_STAT_TX_EMPTY_SHIFT) & I2C_FIFO_STAT_TX_EMPTY_MASK) == 0) {
        if ((RegRead(Ctl, TEGRA_I2C_INT_STATUS) & I2C_INT_ERR_MASK) || *ElapsedUs >= TEGRA_I2C_POLL_TIMEOUT_US) {
            return FALSE;
        }
        KeStallExecutionProcessor(5);
        *ElapsedUs += 5;
    }
    RegWrite(Ctl, TEGRA_I2C_TX_FIFO, Word);
    return TRUE;
}

static BOOLEAN TegraI2cPushHeader(PTEGRA_I2C_CONTROLLER Ctl, ULONG Len, ULONG Header2, ULONG *ElapsedUs)
{
    return TegraI2cPushWord(Ctl, I2C_PKT_HDR0_PROTO_I2C, ElapsedUs) &&
           TegraI2cPushWord(Ctl, Len - 1u, ElapsedUs) &&
           TegraI2cPushWord(Ctl, Header2, ElapsedUs);
}

static NTSTATUS TegraI2cPacketTransfer(
    PTEGRA_I2C_CONTROLLER Ctl,
    USHORT                Addr7Bit,
    const UCHAR          *TxBuf,
    ULONG                 TxLen,
    UCHAR                *RxBuf,
    ULONG                 RxLen,
    SIZE_T               *BytesTransferred)
{
    ULONG elapsedUs = 0;
    ULONG intStat = 0;
    ULONG word;
    ULONG offset;
    BOOLEAN sent = TRUE;

    *BytesTransferred = 0;
    if ((TxLen > TEGRA_I2C_MAX_FIFO_CHUNK) || (RxLen > TEGRA_I2C_MAX_FIFO_CHUNK) ||
        (TxLen == 0 && RxLen == 0)) {
        return STATUS_INVALID_PARAMETER;
    }

    WdfSpinLockAcquire(Ctl->IoLock);

    RegWrite(Ctl, TEGRA_I2C_INT_STATUS, RegRead(Ctl, TEGRA_I2C_INT_STATUS));
    RegWrite(Ctl, TEGRA_I2C_CMD_ADDR0, ((ULONG)(Addr7Bit & 0x7Fu) << 1) | (RxLen > 0 ? 1u : 0u));
    RegWrite(Ctl, TEGRA_I2C_CNFG, I2C_CNFG_DEBOUNCE_4T | I2C_CNFG_NEW_MASTER_FSM);
    TegraI2cFlushFifos(Ctl);
    (VOID)TegraI2cWaitConfigLoad(Ctl);

    RegWrite(Ctl, TEGRA_I2C_CNFG,
             I2C_CNFG_DEBOUNCE_4T | I2C_CNFG_NEW_MASTER_FSM | I2C_CNFG_PACKET_MODE_GO);

    if (TxLen > 0) {
        sent = TegraI2cPushHeader(Ctl, TxLen,
                 TegraI2cBuildHeader2(Addr7Bit, 0, (RxLen > 0) ? 1 : 0, (RxLen == 0) ? 1 : 0), &elapsedUs);

        for (offset = 0; sent && offset < TxLen; offset += sizeof(ULONG)) {
            ULONG chunk = min((ULONG)sizeof(ULONG), TxLen - offset);
            word = 0;
            RtlCopyMemory(&word, TxBuf + offset, chunk);
            sent = TegraI2cPushWord(Ctl, word, &elapsedUs);
        }
        *BytesTransferred += TxLen;
    }

    if (sent && RxLen > 0) {
        ULONG remaining = RxLen;
        offset = 0;

        (VOID)TegraI2cPushHeader(Ctl, RxLen, TegraI2cBuildHeader2(Addr7Bit, 1, 0, 1), &elapsedUs);

        while (remaining > 0 && elapsedUs < TEGRA_I2C_POLL_TIMEOUT_US) {
            intStat = RegRead(Ctl, TEGRA_I2C_INT_STATUS);
            if (intStat & I2C_INT_ERR_MASK) {
                break;
            }
            if ((RegRead(Ctl, TEGRA_I2C_FIFO_STATUS) & I2C_FIFO_STAT_RX_CNT_MASK) != 0) {
                ULONG chunk = min((ULONG)sizeof(ULONG), remaining);
                word = RegRead(Ctl, TEGRA_I2C_RX_FIFO);
                RtlCopyMemory(RxBuf + offset, &word, chunk);
                offset += chunk;
                remaining -= chunk;
                *BytesTransferred += chunk;
                continue;
            }
            KeStallExecutionProcessor(5);
            elapsedUs += 5;
        }
    }

    while (elapsedUs < TEGRA_I2C_POLL_TIMEOUT_US) {
        intStat = RegRead(Ctl, TEGRA_I2C_INT_STATUS);
        if (intStat & (I2C_INT_ALL_PACKETS_COMPLETE | I2C_INT_PACKET_COMPLETE | I2C_INT_ERR_MASK)) {
            break;
        }
        KeStallExecutionProcessor(5);
        elapsedUs += 5;
    }

    RegWrite(Ctl, TEGRA_I2C_CNFG, I2C_CNFG_DEBOUNCE_4T | I2C_CNFG_NEW_MASTER_FSM);
    RegWrite(Ctl, TEGRA_I2C_INT_STATUS, intStat);

    if (intStat & I2C_INT_NO_ACK) {
        TegraI2cFlushFifos(Ctl);
        WdfSpinLockRelease(Ctl->IoLock);
        return STATUS_NO_SUCH_DEVICE;
    }
    if ((intStat & I2C_INT_ERR_MASK) || (elapsedUs >= TEGRA_I2C_POLL_TIMEOUT_US)) {
        TegraI2cBusClear(Ctl);
        TegraI2cFlushFifos(Ctl);
        WdfSpinLockRelease(Ctl->IoLock);
        return STATUS_IO_DEVICE_ERROR;
    }

    WdfSpinLockRelease(Ctl->IoLock);
    return STATUS_SUCCESS;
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
    status = TegraI2cPacketTransfer(ctl, target->Address7Bit, NULL, 0, rxBuf, (ULONG)Length, &done);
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
        status = TegraI2cPacketTransfer(ctl, target->Address7Bit, txBuf, txLen, NULL, 0, &done);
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
        status = TegraI2cPacketTransfer(ctl, target->Address7Bit, txBuf, txLen, rxBuf, rxLen, &done);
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

    /* Keep firmware CAR/pinmux clock intact; flush FIFOs & recover bus only (never probe 0x1B on T210b01). */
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
