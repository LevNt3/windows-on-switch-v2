/* SPDX-License-Identifier: MIT */
/*
 * Clean-room WDK KMDF + SerCx2 controller driver for NVIDIA Tegra210b01 (Iowa)
 * APB/HSUART controllers: UART-B (0x70006040), UART-C (0x70006200), UART-D (0x70006300).
 */

#include <ntddk.h>
#include <wdf.h>
#include <ntddser.h>
#include <sercx.h>

#include "TegraUartHw.h"

typedef struct _TEGRA_UART_DEVICE {
    WDFDEVICE       Device;
    WDFINTERRUPT    Interrupt;
    WDFSPINLOCK     RegLock;
    volatile UCHAR *Regs;
    ULONG           RegsLength;
    ULONG           PhysLow;
    volatile UCHAR *CarReg;
    ULONG           BaudRate;
    UCHAR           LineControl;
    UCHAR           ModemControl;
    ULONG           IerShadow;
    SERCX2PIOTRANSMIT PioTransmit;
    SERCX2PIORECEIVE  PioReceive;
    ULONG           LineErrors;
} TEGRA_UART_DEVICE, *PTEGRA_UART_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TEGRA_UART_DEVICE, TegraUartGetContext)

DRIVER_INITIALIZE                       DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD               TegraUartEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE         TegraUartEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE         TegraUartEvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY                 TegraUartEvtD0Entry;
EVT_WDF_DEVICE_D0_EXIT                  TegraUartEvtD0Exit;
EVT_WDF_INTERRUPT_ISR                   TegraUartEvtIsr;
EVT_WDF_INTERRUPT_DPC                   TegraUartEvtDpc;
EVT_SERCX2_APPLY_CONFIG                 TegraUartEvtApplyConfig;
EVT_SERCX2_CONTROL                      TegraUartEvtControl;
EVT_SERCX2_PURGE_FIFOS                  TegraUartEvtPurgeFifos;
EVT_SERCX2_PIO_TRANSMIT_WRITE_BUFFER    TegraUartEvtPioTransmitWriteBuffer;
EVT_SERCX2_PIO_TRANSMIT_ENABLE_READY_NOTIFICATION  TegraUartEvtPioTxEnableNotify;
EVT_SERCX2_PIO_TRANSMIT_CANCEL_READY_NOTIFICATION  TegraUartEvtPioTxCancelNotify;
EVT_SERCX2_PIO_RECEIVE_READ_BUFFER      TegraUartEvtPioReceiveReadBuffer;
EVT_SERCX2_PIO_RECEIVE_ENABLE_READY_NOTIFICATION   TegraUartEvtPioRxEnableNotify;
EVT_SERCX2_PIO_RECEIVE_CANCEL_READY_NOTIFICATION   TegraUartEvtPioRxCancelNotify;

static __forceinline ULONG UartRd(PTEGRA_UART_DEVICE Dev, ULONG Off)
{
    return READ_REGISTER_ULONG((PULONG)(Dev->Regs + Off));
}

static __forceinline VOID UartWr(PTEGRA_UART_DEVICE Dev, ULONG Off, ULONG Val)
{
    WRITE_REGISTER_ULONG((PULONG)(Dev->Regs + Off), Val);
}

static VOID TegraUartProgramHwLocked(PTEGRA_UART_DEVICE Dev, ULONG Baud, UCHAR LcrBase, UCHAR Mcr)
{
    USHORT div;
    ULONG carVal = 0;

    if (Dev->CarReg != NULL) {
        if (Baud >= 3000000u) {
            carVal = TEGRA_UART_CAR_3M_OVR;
            div = 1u;
        } else {
            carVal = 0u; /* PLLP 408 MHz */
            div = TegraUartCalcDivisor(TEGRA_PLLP_HZ, Baud);
        }
        WRITE_REGISTER_ULONG((PULONG)Dev->CarReg, carVal);
        KeStallExecutionProcessor(10);
    } else {
        div = TegraUartCalcDivisor(TEGRA_PLLP_HZ, Baud);
    }

    /* Above 1 Mbaud Tegra/Joy-Con/BCM high-speed mode requires 2 stop bits */
    if (Baud > 1000000u) {
        LcrBase |= UART_LCR_STOP2;
    }

    UartWr(Dev, TEGRA_UART_IER, 0);
    UartWr(Dev, TEGRA_UART_LCR, LcrBase | UART_LCR_DLAB);
    UartWr(Dev, TEGRA_UART_DLL, (UCHAR)(div & 0xFFu));
    UartWr(Dev, TEGRA_UART_DLM, (UCHAR)(div >> 8));
    UartWr(Dev, TEGRA_UART_LCR, LcrBase);
    (VOID)UartRd(Dev, TEGRA_UART_SPR);

    UartWr(Dev, TEGRA_UART_RX_FIFO_CFG, TEGRA_UART_RX_TRIGGER_BYTES);
    UartWr(Dev, TEGRA_UART_FCR,
           UART_FCR_EN_FIFO | UART_FCR_RX_TRIG_8B | UART_FCR_TX_TRIG_16B |
           UART_FCR_RX_CLR | UART_FCR_TX_CLR);
    UartWr(Dev, TEGRA_UART_MCR, Mcr);
    (VOID)UartRd(Dev, TEGRA_UART_SPR);

    Dev->BaudRate     = Baud;
    Dev->LineControl  = LcrBase;
    Dev->ModemControl = Mcr;
}

NTSTATUS TegraUartEvtApplyConfig(
    _In_ WDFDEVICE Device, _In_ PVOID ConnectionParameters, _In_ size_t ConnectionParametersLength)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(Device);

    /* ACPI UartSerialBusV2 initial defaults; SerCx2 CONTROL IOCTLs tune exact baud/flow dynamically. */
    if (ConnectionParametersLength == 0 || ConnectionParameters == NULL) {
        return STATUS_INVALID_PARAMETER;
    }

    WdfSpinLockAcquire(Dev->RegLock);
    TegraUartProgramHwLocked(Dev, Dev->BaudRate, Dev->LineControl, Dev->ModemControl);
    WdfSpinLockRelease(Dev->RegLock);
    return STATUS_SUCCESS;
}

NTSTATUS TegraUartEvtControl(
    _In_ WDFDEVICE Device, _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength, _In_ ULONG IoControlCode)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(Device);
    NTSTATUS status = STATUS_SUCCESS;
    PVOID buf = NULL;
    size_t info = 0;

    switch (IoControlCode) {
    case IOCTL_SERIAL_SET_BAUD_RATE: {
        PSERIAL_BAUD_RATE br;
        if (InputBufferLength < sizeof(SERIAL_BAUD_RATE)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_BAUD_RATE), &buf, NULL);
        if (!NT_SUCCESS(status)) break;
        br = (PSERIAL_BAUD_RATE)buf;
        if (br->BaudRate == 0) { status = STATUS_INVALID_PARAMETER; break; }
        WdfSpinLockAcquire(Dev->RegLock);
        TegraUartProgramHwLocked(Dev, br->BaudRate, Dev->LineControl & (UCHAR)~UART_LCR_STOP2, Dev->ModemControl);
        WdfSpinLockRelease(Dev->RegLock);
        break;
    }
    case IOCTL_SERIAL_GET_BAUD_RATE: {
        PSERIAL_BAUD_RATE br;
        if (OutputBufferLength < sizeof(SERIAL_BAUD_RATE)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_BAUD_RATE), &buf, NULL);
        if (!NT_SUCCESS(status)) break;
        br = (PSERIAL_BAUD_RATE)buf;
        br->BaudRate = Dev->BaudRate;
        info = sizeof(SERIAL_BAUD_RATE);
        break;
    }
    case IOCTL_SERIAL_SET_LINE_CONTROL: {
        PSERIAL_LINE_CONTROL lc;
        UCHAR newLcr = 0;
        if (InputBufferLength < sizeof(SERIAL_LINE_CONTROL)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_LINE_CONTROL), &buf, NULL);
        if (!NT_SUCCESS(status)) break;
        lc = (PSERIAL_LINE_CONTROL)buf;
        newLcr = (lc->WordLength >= 5 && lc->WordLength <= 8) ? (UCHAR)(lc->WordLength - 5u) : UART_LCR_WLS_8;
        if (lc->StopBits == STOP_BITS_2) newLcr |= UART_LCR_STOP2;
        if (lc->Parity == ODD_PARITY) newLcr |= UART_LCR_PARITY_EN;
        else if (lc->Parity == EVEN_PARITY) newLcr |= (UART_LCR_PARITY_EN | UART_LCR_EVEN_PARITY);
        WdfSpinLockAcquire(Dev->RegLock);
        TegraUartProgramHwLocked(Dev, Dev->BaudRate, newLcr, Dev->ModemControl);
        WdfSpinLockRelease(Dev->RegLock);
        break;
    }
    case IOCTL_SERIAL_SET_HANDFLOW: {
        PSERIAL_HANDFLOW hf;
        UCHAR newMcr = UART_MCR_RTS;
        if (InputBufferLength < sizeof(SERIAL_HANDFLOW)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_HANDFLOW), &buf, NULL);
        if (!NT_SUCCESS(status)) break;
        hf = (PSERIAL_HANDFLOW)buf;
        if ((hf->ControlHandShake & SERIAL_CTS_HANDSHAKE) &&
            ((hf->FlowReplace & SERIAL_RTS_MASK) == SERIAL_RTS_HANDSHAKE)) {
            newMcr = UART_MCR_HW_FLOW;
        }
        WdfSpinLockAcquire(Dev->RegLock);
        Dev->ModemControl = newMcr;
        UartWr(Dev, TEGRA_UART_MCR, newMcr);
        (VOID)UartRd(Dev, TEGRA_UART_SPR);
        WdfSpinLockRelease(Dev->RegLock);
        break;
    }
    case IOCTL_SERIAL_SET_RTS:
        WdfSpinLockAcquire(Dev->RegLock);
        Dev->ModemControl |= UART_MCR_RTS;
        UartWr(Dev, TEGRA_UART_MCR, Dev->ModemControl);
        WdfSpinLockRelease(Dev->RegLock);
        break;
    case IOCTL_SERIAL_CLR_RTS:
        WdfSpinLockAcquire(Dev->RegLock);
        Dev->ModemControl &= (UCHAR)~UART_MCR_RTS;
        UartWr(Dev, TEGRA_UART_MCR, Dev->ModemControl);
        WdfSpinLockRelease(Dev->RegLock);
        break;
    default:
        status = STATUS_NOT_SUPPORTED;
        break;
    }

    WdfRequestCompleteWithInformation(Request, status, info);
    return status;
}

VOID TegraUartEvtPurgeFifos(_In_ WDFDEVICE Device, _In_ BOOLEAN PurgeRx, _In_ BOOLEAN PurgeTx)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(Device);
    ULONG fcr = UART_FCR_EN_FIFO | UART_FCR_RX_TRIG_8B | UART_FCR_TX_TRIG_16B;
    if (PurgeRx) fcr |= UART_FCR_RX_CLR;
    if (PurgeTx) fcr |= UART_FCR_TX_CLR;

    WdfSpinLockAcquire(Dev->RegLock);
    UartWr(Dev, TEGRA_UART_FCR, fcr);
    if (PurgeRx) {
        ULONG guard = 0;
        while ((UartRd(Dev, TEGRA_UART_LSR) & UART_LSR_RDR) && guard++ < 64) {
            (VOID)UartRd(Dev, TEGRA_UART_RBR);
        }
    }
    WdfSpinLockRelease(Dev->RegLock);
}

ULONG TegraUartEvtPioTransmitWriteBuffer(
    _In_ SERCX2PIOTRANSMIT PioTransmit, _In_reads_(Length) PUCHAR Buffer, _In_ ULONG Length)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(SerCx2PioTransmitGetDevice(PioTransmit));
    ULONG written = 0;

    WdfSpinLockAcquire(Dev->RegLock);
    if (UartRd(Dev, TEGRA_UART_LSR) & UART_LSR_THRE) {
        ULONG cap = min(Length, TEGRA_UART_SAFE_TX_BURST);
        while (written < cap) {
            UartWr(Dev, TEGRA_UART_THR, Buffer[written++]);
        }
    }
    WdfSpinLockRelease(Dev->RegLock);
    return written;
}

VOID TegraUartEvtPioTxEnableNotify(_In_ SERCX2PIOTRANSMIT PioTransmit, _In_ ULONG Length)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(SerCx2PioTransmitGetDevice(PioTransmit));
    UNREFERENCED_PARAMETER(Length);
    WdfInterruptAcquireLock(Dev->Interrupt);
    Dev->IerShadow |= UART_IER_THRE;
    UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
    WdfInterruptReleaseLock(Dev->Interrupt);
}

BOOLEAN TegraUartEvtPioTxCancelNotify(_In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(SerCx2PioTransmitGetDevice(PioTransmit));
    BOOLEAN cleared;
    WdfInterruptAcquireLock(Dev->Interrupt);
    cleared = (Dev->IerShadow & UART_IER_THRE) != 0;
    Dev->IerShadow &= ~UART_IER_THRE;
    UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
    WdfInterruptReleaseLock(Dev->Interrupt);
    return cleared;
}

ULONG TegraUartEvtPioReceiveReadBuffer(
    _In_ SERCX2PIORECEIVE PioReceive, _Out_writes_(Length) PUCHAR Buffer, _In_ ULONG Length)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(SerCx2PioReceiveGetDevice(PioReceive));
    ULONG read = 0;

    WdfSpinLockAcquire(Dev->RegLock);
    while (read < Length) {
        ULONG lsr = UartRd(Dev, TEGRA_UART_LSR);
        if (lsr & UART_LSR_ERRORS) {
            Dev->LineErrors |= (lsr & UART_LSR_ERRORS);
        }
        if ((lsr & UART_LSR_RDR) == 0) {
            break;
        }
        Buffer[read++] = (UCHAR)(UartRd(Dev, TEGRA_UART_RBR) & 0xFFu);
    }
    WdfSpinLockRelease(Dev->RegLock);
    return read;
}

VOID TegraUartEvtPioRxEnableNotify(_In_ SERCX2PIORECEIVE PioReceive, _In_ ULONG Length)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(SerCx2PioReceiveGetDevice(PioReceive));
    UNREFERENCED_PARAMETER(Length);
    WdfInterruptAcquireLock(Dev->Interrupt);
    Dev->IerShadow |= (UART_IER_RDR | UART_IER_RX_TIMEOUT | UART_IER_RLS);
    UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
    WdfInterruptReleaseLock(Dev->Interrupt);
}

BOOLEAN TegraUartEvtPioRxCancelNotify(_In_ SERCX2PIORECEIVE PioReceive)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(SerCx2PioReceiveGetDevice(PioReceive));
    BOOLEAN cleared;
    WdfInterruptAcquireLock(Dev->Interrupt);
    cleared = (Dev->IerShadow & UART_IER_RDR) != 0;
    Dev->IerShadow &= ~(UART_IER_RDR | UART_IER_RX_TIMEOUT | UART_IER_RLS);
    UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
    WdfInterruptReleaseLock(Dev->Interrupt);
    return cleared;
}

BOOLEAN TegraUartEvtIsr(_In_ WDFINTERRUPT Interrupt, _In_ ULONG MessageID)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(WdfInterruptGetDevice(Interrupt));
    ULONG iir = UartRd(Dev, TEGRA_UART_IIR);
    UNREFERENCED_PARAMETER(MessageID);

    if (iir & UART_IIR_NO_INT) {
        return FALSE;
    }

    switch (iir & UART_IIR_ID_MASK) {
    case UART_IIR_RLS:
        Dev->LineErrors |= (UartRd(Dev, TEGRA_UART_LSR) & UART_LSR_ERRORS);
        /* fallthrough */
    case UART_IIR_RDI:
    case UART_IIR_RX_TIMEOUT:
        Dev->IerShadow &= ~(UART_IER_RDR | UART_IER_RX_TIMEOUT);
        UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
        break;
    case UART_IIR_THRI:
        Dev->IerShadow &= ~UART_IER_THRE;
        UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
        break;
    default:
        break;
    }
    WdfInterruptQueueDpcForIsr(Interrupt);
    return TRUE;
}

VOID TegraUartEvtDpc(_In_ WDFINTERRUPT Interrupt, _In_ WDFOBJECT AssociatedObject)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(WdfInterruptGetDevice(Interrupt));
    ULONG lsr;
    UNREFERENCED_PARAMETER(AssociatedObject);

    lsr = UartRd(Dev, TEGRA_UART_LSR);
    if ((lsr & UART_LSR_RDR) && Dev->PioReceive != NULL) {
        SerCx2PioReceiveReady(Dev->PioReceive);
    }
    if ((lsr & UART_LSR_THRE) && Dev->PioTransmit != NULL) {
        SerCx2PioTransmitReady(Dev->PioTransmit);
    }
}

NTSTATUS TegraUartEvtPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(Device);
    ULONG i, count = WdfCmResourceListGetCount(ResourcesTranslated);
    ULONG carOff;
    UNREFERENCED_PARAMETER(ResourcesRaw);

    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeMemory && Dev->Regs == NULL) {
            Dev->PhysLow    = desc->u.Memory.Start.LowPart;
            Dev->RegsLength = desc->u.Memory.Length;
            Dev->Regs = (volatile UCHAR *)MmMapIoSpaceEx(
                desc->u.Memory.Start, desc->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
    }
    if (Dev->Regs == NULL) return STATUS_DEVICE_CONFIGURATION_ERROR;

    carOff = TegraUartCarOffsetFromPhys(Dev->PhysLow);
    if (carOff != 0) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = (LONGLONG)(TEGRA_CAR_PHYS_BASE + carOff);
        Dev->CarReg = (volatile UCHAR *)MmMapIoSpaceEx(pa, sizeof(ULONG), PAGE_READWRITE | PAGE_NOCACHE);
    }
    return STATUS_SUCCESS;
}

NTSTATUS TegraUartEvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (Dev->CarReg != NULL) {
        MmUnmapIoSpace((PVOID)Dev->CarReg, sizeof(ULONG));
        Dev->CarReg = NULL;
    }
    if (Dev->Regs != NULL) {
        MmUnmapIoSpace((PVOID)Dev->Regs, Dev->RegsLength);
        Dev->Regs = NULL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS TegraUartEvtD0Entry(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(Device);
    UNREFERENCED_PARAMETER(PreviousState);
    WdfSpinLockAcquire(Dev->RegLock);
    TegraUartProgramHwLocked(Dev, Dev->BaudRate, Dev->LineControl, Dev->ModemControl);
    WdfSpinLockRelease(Dev->RegLock);
    return STATUS_SUCCESS;
}

NTSTATUS TegraUartEvtD0Exit(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(Device);
    UNREFERENCED_PARAMETER(TargetState);
    if (Dev->Regs != NULL) {
        UartWr(Dev, TEGRA_UART_IER, 0);
        Dev->IerShadow = 0;
    }
    return STATUS_SUCCESS;
}

NTSTATUS TegraUartEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_INTERRUPT_CONFIG irqConfig;
    SERCX2_CONFIG serConfig;
    SERCX2_PIO_TRANSMIT_CONFIG txCfg;
    SERCX2_PIO_RECEIVE_CONFIG rxCfg;
    PTEGRA_UART_DEVICE Dev;
    WDFDEVICE device;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);

    status = SerCx2InitializeDeviceInit(DeviceInit);
    if (!NT_SUCCESS(status)) return status;

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = TegraUartEvtPrepareHardware;
    pnpCallbacks.EvtDeviceReleaseHardware = TegraUartEvtReleaseHardware;
    pnpCallbacks.EvtDeviceD0Entry         = TegraUartEvtD0Entry;
    pnpCallbacks.EvtDeviceD0Exit          = TegraUartEvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, TEGRA_UART_DEVICE);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;

    Dev = TegraUartGetContext(device);
    Dev->Device       = device;
    Dev->BaudRate     = 115200u;
    Dev->LineControl  = UART_LCR_WLS_8;
    Dev->ModemControl = UART_MCR_RTS;

    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = device;
    status = WdfSpinLockCreate(&attrs, &Dev->RegLock);
    if (!NT_SUCCESS(status)) return status;

    WDF_INTERRUPT_CONFIG_INIT(&irqConfig, TegraUartEvtIsr, TegraUartEvtDpc);
    status = WdfInterruptCreate(device, &irqConfig, WDF_NO_OBJECT_ATTRIBUTES, &Dev->Interrupt);
    if (!NT_SUCCESS(status)) return status;

    SERCX2_CONFIG_INIT(&serConfig, TegraUartEvtApplyConfig, TegraUartEvtControl, TegraUartEvtPurgeFifos);
    status = SerCx2InitializeDevice(device, &serConfig);
    if (!NT_SUCCESS(status)) return status;

    SERCX2_PIO_TRANSMIT_CONFIG_INIT(&txCfg,
                                    TegraUartEvtPioTransmitWriteBuffer,
                                    TegraUartEvtPioTxEnableNotify,
                                    TegraUartEvtPioTxCancelNotify);
    status = SerCx2PioTransmitCreate(device, &txCfg, WDF_NO_OBJECT_ATTRIBUTES, &Dev->PioTransmit);
    if (!NT_SUCCESS(status)) return status;

    SERCX2_PIO_RECEIVE_CONFIG_INIT(&rxCfg,
                                   TegraUartEvtPioReceiveReadBuffer,
                                   TegraUartEvtPioRxEnableNotify,
                                   TegraUartEvtPioRxCancelNotify);
    return SerCx2PioReceiveCreate(device, &rxCfg, WDF_NO_OBJECT_ATTRIBUTES, &Dev->PioReceive);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, TegraUartEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
