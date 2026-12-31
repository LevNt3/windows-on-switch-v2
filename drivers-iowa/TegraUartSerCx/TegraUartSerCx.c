/* SPDX-License-Identifier: GPL-2.0-only */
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
    const TEGRA_UART_CAR *Car;
    volatile UCHAR *CarRegs;
    ULONG           BaudRate;
    UCHAR           LineControl;
    UCHAR           ModemControl;
    ULONG           IerShadow;  /* this and the two flags below: interrupt lock */
    BOOLEAN         RxReady;
    BOOLEAN         TxReady;
    SERCX2PIOTRANSMIT PioTransmit;
    SERCX2PIORECEIVE  PioReceive;
    ULONG           LineErrors;
} TEGRA_UART_DEVICE, *PTEGRA_UART_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TEGRA_UART_DEVICE, TegraUartGetContext)

/* SerCx2 passes only its PIO object to the PIO callbacks */
typedef struct _TEGRA_UART_PIO {
    PTEGRA_UART_DEVICE Dev;
} TEGRA_UART_PIO;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TEGRA_UART_PIO, TegraUartGetPio)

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

static __forceinline ULONG CarRd(PTEGRA_UART_DEVICE Dev, ULONG Off)
{
    return READ_REGISTER_ULONG((PULONG)(Dev->CarRegs + Off));
}

static __forceinline VOID CarWr(PTEGRA_UART_DEVICE Dev, ULONG Off, ULONG Val)
{
    WRITE_REGISTER_ULONG((PULONG)(Dev->CarRegs + Off), Val);
}

/* Hekate gates UART-B and UART-C before the handoff. The CPU hangs on a UART register while its clock is off. */
static VOID TegraUartEnableClock(PTEGRA_UART_DEVICE Dev)
{
    const TEGRA_UART_CAR *car = Dev->Car;

    if ((CarRd(Dev, car->Enabled) & car->Bit) != 0 && (CarRd(Dev, car->Reset) & car->Bit) == 0) {
        return;
    }
    CarWr(Dev, car->ResetSet, car->Bit);
    CarWr(Dev, car->Source, 0);
    CarWr(Dev, car->EnableSet, car->Bit);
    (VOID)CarRd(Dev, car->Enabled);
    KeStallExecutionProcessor(10);
    CarWr(Dev, car->ResetClear, car->Bit);
    (VOID)CarRd(Dev, car->Reset);
    KeStallExecutionProcessor(10);
}

static VOID TegraUartProgramHw(PTEGRA_UART_DEVICE Dev, ULONG Baud, UCHAR LcrBase, UCHAR Mcr)
{
    USHORT div;

    CarWr(Dev, Dev->Car->Source, TegraUartClockSource(Baud, &div));
    KeStallExecutionProcessor(10);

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

    /* The loopback may hand an inverted TXD to a receiver that expects a plain one */
    UartWr(Dev, TEGRA_UART_IRDA_CSR, (Mcr & UART_MCR_LOOP) ? 0 : Dev->Car->Invert);
    UartWr(Dev, TEGRA_UART_RX_FIFO_CFG, TEGRA_UART_RX_TRIGGER_BYTES);
    UartWr(Dev, TEGRA_UART_FCR,
           UART_FCR_EN_FIFO | UART_FCR_RX_TRIG_8B | UART_FCR_TX_TRIG_16B |
           UART_FCR_RX_CLR | UART_FCR_TX_CLR);
    UartWr(Dev, TEGRA_UART_MCR, Mcr);
    (VOID)UartRd(Dev, TEGRA_UART_SPR);

    Dev->BaudRate     = Baud;
    Dev->LineControl  = LcrBase;
    Dev->ModemControl = Mcr;

    /* A read or write that is waiting for its interrupt must survive a baud change */
    UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
}

/* The divisor latch hides the FIFO and IER, so keep the PIO callbacks (RegLock) and the ISR out. */
static VOID TegraUartReconfigure(PTEGRA_UART_DEVICE Dev, ULONG Baud, UCHAR LcrBase, UCHAR Mcr)
{
    WdfSpinLockAcquire(Dev->RegLock);
    WdfInterruptAcquireLock(Dev->Interrupt);
    TegraUartProgramHw(Dev, Baud, LcrBase, Mcr);
    WdfInterruptReleaseLock(Dev->Interrupt);
    WdfSpinLockRelease(Dev->RegLock);
}

NTSTATUS TegraUartEvtApplyConfig(_In_ WDFDEVICE Device, _In_ PVOID ConnectionParameters)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(Device);

    /* ACPI UartSerialBusV2 initial defaults; SerCx2 CONTROL IOCTLs tune exact baud/flow dynamically. */
    if (ConnectionParameters == NULL) {
        return STATUS_INVALID_PARAMETER;
    }

    TegraUartReconfigure(Dev, Dev->BaudRate, Dev->LineControl, Dev->ModemControl);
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
        TegraUartReconfigure(Dev, br->BaudRate, Dev->LineControl & (UCHAR)~UART_LCR_STOP2, Dev->ModemControl);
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
        TegraUartReconfigure(Dev, Dev->BaudRate, newLcr, Dev->ModemControl);
        break;
    }
    case IOCTL_SERIAL_SET_HANDFLOW: {
        PSERIAL_HANDFLOW hf;
        UCHAR newMcr = UART_MCR_RTS;
        if (InputBufferLength < sizeof(SERIAL_HANDFLOW)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_HANDFLOW), &buf, NULL);
        if (!NT_SUCCESS(status)) break;
        hf = (PSERIAL_HANDFLOW)buf;
        if ((hf->FlowReplace & SERIAL_RTS_MASK) == SERIAL_RTS_HANDSHAKE) {
            newMcr = (hf->ControlHandShake & SERIAL_CTS_HANDSHAKE) ? UART_MCR_HW_FLOW : UART_MCR_RTS_EN;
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
    case IOCTL_SERIAL_GET_COMMSTATUS: {
        PSERIAL_STATUS st;
        ULONG lsr;
        if (OutputBufferLength < sizeof(SERIAL_STATUS)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_STATUS), &buf, NULL);
        if (!NT_SUCCESS(status)) break;
        WdfSpinLockAcquire(Dev->RegLock);
        WdfInterruptAcquireLock(Dev->Interrupt);
        lsr = Dev->LineErrors; /* since the last question */
        Dev->LineErrors = 0;
        WdfInterruptReleaseLock(Dev->Interrupt);
        WdfSpinLockRelease(Dev->RegLock);
        st = (PSERIAL_STATUS)buf;
        RtlZeroMemory(st, sizeof(*st));
        if (lsr & UART_LSR_OE) st->Errors |= SERIAL_ERROR_OVERRUN;
        if (lsr & UART_LSR_PE) st->Errors |= SERIAL_ERROR_PARITY;
        if (lsr & UART_LSR_FE) st->Errors |= SERIAL_ERROR_FRAMING;
        if (lsr & UART_LSR_BI) st->Errors |= SERIAL_ERROR_BREAK;
        info = sizeof(SERIAL_STATUS);
        break;
    }
    case IOCTL_SERIAL_GET_MODEMSTATUS:
        if (OutputBufferLength < sizeof(ULONG)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &buf, NULL);
        if (!NT_SUCCESS(status)) break;
        *(PULONG)buf = UartRd(Dev, TEGRA_UART_MSR) & 0xFFu;
        info = sizeof(ULONG);
        break;
#ifdef IOWA_RAIL_TEST
    case IOCTL_SERIAL_SET_MODEM_CONTROL: /* only to switch the loopback on and off */
        if (InputBufferLength < sizeof(ULONG)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), &buf, NULL);
        if (!NT_SUCCESS(status)) break;
        if (*(PULONG)buf & ~SERIAL_IOC_MCR_LOOP) { status = STATUS_INVALID_PARAMETER; break; }
        WdfSpinLockAcquire(Dev->RegLock);
        Dev->ModemControl = *(PULONG)buf ? UART_MCR_LOOP : 0;
        UartWr(Dev, TEGRA_UART_MCR, Dev->ModemControl);
        UartWr(Dev, TEGRA_UART_IRDA_CSR, Dev->ModemControl ? 0 : Dev->Car->Invert);
        WdfSpinLockRelease(Dev->RegLock);
        break;
#endif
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
    PTEGRA_UART_DEVICE Dev = TegraUartGetPio(PioTransmit)->Dev;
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

VOID TegraUartEvtPioTxEnableNotify(_In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetPio(PioTransmit)->Dev;
    WdfInterruptAcquireLock(Dev->Interrupt);
    Dev->IerShadow |= UART_IER_THRE;
    UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
    WdfInterruptReleaseLock(Dev->Interrupt);
}

BOOLEAN TegraUartEvtPioTxCancelNotify(_In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetPio(PioTransmit)->Dev;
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
    PTEGRA_UART_DEVICE Dev = TegraUartGetPio(PioReceive)->Dev;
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

VOID TegraUartEvtPioRxEnableNotify(_In_ SERCX2PIORECEIVE PioReceive)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetPio(PioReceive)->Dev;
    WdfInterruptAcquireLock(Dev->Interrupt);
    Dev->IerShadow |= (UART_IER_RDR | UART_IER_RX_TIMEOUT | UART_IER_RLS);
    UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
    WdfInterruptReleaseLock(Dev->Interrupt);
}

BOOLEAN TegraUartEvtPioRxCancelNotify(_In_ SERCX2PIORECEIVE PioReceive)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetPio(PioReceive)->Dev;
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
        Dev->IerShadow &= ~(UART_IER_RDR | UART_IER_RX_TIMEOUT | UART_IER_RLS);
        UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
        Dev->RxReady = TRUE;
        break;
    case UART_IIR_THRI:
        Dev->IerShadow &= ~UART_IER_THRE;
        UartWr(Dev, TEGRA_UART_IER, Dev->IerShadow);
        Dev->TxReady = TRUE;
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
    BOOLEAN rx, tx;
    UNREFERENCED_PARAMETER(AssociatedObject);

    /* SerCx2 expects exactly one call for each notification it enabled */
    WdfInterruptAcquireLock(Interrupt);
    rx = Dev->RxReady;
    tx = Dev->TxReady;
    Dev->RxReady = Dev->TxReady = FALSE;
    WdfInterruptReleaseLock(Interrupt);

    if (rx) {
        SerCx2PioReceiveReady(Dev->PioReceive);
    }
    if (tx) {
        SerCx2PioTransmitReady(Dev->PioTransmit);
    }
}

NTSTATUS TegraUartEvtPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(Device);
    ULONG i, count = WdfCmResourceListGetCount(ResourcesTranslated);
    PHYSICAL_ADDRESS carPhys;
    UNREFERENCED_PARAMETER(ResourcesRaw);

    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeMemory && Dev->Regs == NULL) {
            Dev->PhysLow    = desc->u.Memory.Start.LowPart;
#ifdef IOWA_RAIL_TEST
            /* All three ports match this INF. Do not start UART-D for the rail test. */
            if (Dev->PhysLow != TEGRA_UARTB_PHYS_BASE && Dev->PhysLow != TEGRA_UARTC_PHYS_BASE)
                return STATUS_NOT_SUPPORTED;
#endif
            Dev->RegsLength = desc->u.Memory.Length;
            Dev->Regs = (volatile UCHAR *)MmMapIoSpaceEx(
                desc->u.Memory.Start, desc->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
    }
    if (Dev->Regs == NULL) return STATUS_DEVICE_CONFIGURATION_ERROR;

    Dev->Car = TegraUartCarFromPhys(Dev->PhysLow);
    if (Dev->Car == NULL) return STATUS_NOT_SUPPORTED; /* UART-A is the debug console */

    carPhys.QuadPart = TEGRA_CAR_PHYS_BASE;
    Dev->CarRegs = (volatile UCHAR *)MmMapIoSpaceEx(carPhys, TEGRA_CAR_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    return (Dev->CarRegs != NULL) ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS TegraUartEvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PTEGRA_UART_DEVICE Dev = TegraUartGetContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (Dev->CarRegs != NULL) {
        MmUnmapIoSpace((PVOID)Dev->CarRegs, TEGRA_CAR_SIZE);
        Dev->CarRegs = NULL;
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
    TegraUartEnableClock(Dev);
    UartWr(Dev, TEGRA_UART_SPR, 0xA5u);
    if ((UartRd(Dev, TEGRA_UART_SPR) & 0xFFu) != 0xA5u) return STATUS_DEVICE_HARDWARE_ERROR;
    /* No lock: the interrupt is not connected yet and SerCx2 has no request running */
    TegraUartProgramHw(Dev, Dev->BaudRate, Dev->LineControl, Dev->ModemControl);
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
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, TEGRA_UART_PIO);
    status = SerCx2PioTransmitCreate(device, &txCfg, &attrs, &Dev->PioTransmit);
    if (!NT_SUCCESS(status)) return status;
    TegraUartGetPio(Dev->PioTransmit)->Dev = Dev;

    SERCX2_PIO_RECEIVE_CONFIG_INIT(&rxCfg,
                                   TegraUartEvtPioReceiveReadBuffer,
                                   TegraUartEvtPioRxEnableNotify,
                                   TegraUartEvtPioRxCancelNotify);
    status = SerCx2PioReceiveCreate(device, &rxCfg, &attrs, &Dev->PioReceive);
    if (!NT_SUCCESS(status)) return status;
    TegraUartGetPio(Dev->PioReceive)->Dev = Dev;
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, TegraUartEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
