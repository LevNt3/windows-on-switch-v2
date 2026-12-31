/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * The part of a pretend Windows that a SerCx2 serial port driver needs, for TegraUartSerCx.c. As in ntddk.h, from the
 * public documentation only. The test has the registers behind host_rd() and host_wr() and plays SerCx2 itself.
 */
#ifndef HOST_SERCX_H
#define HOST_SERCX_H
#include "ntddk.h"

typedef void *WDFINTERRUPT, *WDFSPINLOCK, *WDFREQUEST, *SERCX2PIOTRANSMIT, *SERCX2PIORECEIVE;
typedef uintptr_t SIZE_T;
#define _In_reads_(n)
#define _Out_writes_(n)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000Du)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009Au)
#define STATUS_DEVICE_HARDWARE_ERROR    ((NTSTATUS)0xC0000483u)

/* Registers. The "address" that the driver gets is the physical one. */
static ULONG host_rd(ULONG address);
static void host_wr(ULONG address, ULONG value);
typedef union { struct { ULONG LowPart; LONG HighPart; } u; ULONG LowPart; int64_t QuadPart; } PHYSICAL_ADDRESS;
#define PAGE_READWRITE 4
#define PAGE_NOCACHE 0x200
#define MmMapIoSpaceEx(phys, bytes, how) ((void *)(uintptr_t)(ULONG)(phys).QuadPart)
#define MmUnmapIoSpace(p, bytes) ((void)(p), (void)(bytes))
#define READ_REGISTER_ULONG(p) host_rd((ULONG)(uintptr_t)(p))
#define WRITE_REGISTER_ULONG(p, v) host_wr((ULONG)(uintptr_t)(p), v)
#define KeStallExecutionProcessor(us) ((void)(us))
typedef struct { int Type; union { struct { PHYSICAL_ADDRESS Start; ULONG Length; } Memory; } u; } HOST_MEMORY;
static HOST_MEMORY host_memory;
#define CmResourceTypeMemory 3
#define PCM_PARTIAL_RESOURCE_DESCRIPTOR HOST_MEMORY *
#undef WdfCmResourceListGetCount
#undef WdfCmResourceListGetDescriptor
#define WdfCmResourceListGetCount(list) ((void)(list), 1u)
#define WdfCmResourceListGetDescriptor(list, i) ((void)(i), &host_memory)

/* Two kinds of objects with a context: the device, and both PIO objects with the same contents */
#undef WDF_DECLARE_CONTEXT_TYPE_WITH_NAME
#define WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(T, name) \
    static T host_context_##name; static T *name(WDFOBJECT o) { assert(o == HOST_HANDLE); return &host_context_##name; }
#undef WdfDeviceCreate
#define WdfDeviceCreate(init, attrs, out) (memset(&host_context_TegraUartGetContext, 0, sizeof host_context_TegraUartGetContext), \
                                           *(out) = HOST_HANDLE, STATUS_SUCCESS)

/* Locks: taking one twice hangs a real Windows */
static int host_spin, host_irql;
#define WdfSpinLockCreate(attrs, out) (*(out) = HOST_HANDLE, STATUS_SUCCESS)
#define WdfSpinLockAcquire(l) ((void)(l), assert(!host_spin && !host_irql), (void)(host_spin = 1))
#define WdfSpinLockRelease(l) ((void)(l), assert(host_spin && !host_irql), (void)(host_spin = 0))
#define WdfInterruptAcquireLock(i) ((void)(i), assert(!host_irql), (void)(host_irql = 1))
#define WdfInterruptReleaseLock(i) ((void)(i), assert(host_irql), (void)(host_irql = 0))

typedef BOOLEAN EVT_WDF_INTERRUPT_ISR(WDFINTERRUPT, ULONG);
typedef VOID EVT_WDF_INTERRUPT_DPC(WDFINTERRUPT, WDFOBJECT);
typedef struct { EVT_WDF_INTERRUPT_ISR *Isr; EVT_WDF_INTERRUPT_DPC *Dpc; } WDF_INTERRUPT_CONFIG;
static WDF_INTERRUPT_CONFIG host_interrupt;
static int host_dpc;
#define WDF_INTERRUPT_CONFIG_INIT(c, isr, dpc) ((c)->Isr = (isr), (c)->Dpc = (dpc))
#define WdfInterruptCreate(d, c, attrs, out) (host_interrupt = *(c), *(out) = HOST_HANDLE, STATUS_SUCCESS)
#define WdfInterruptGetDevice(i) (i)
#define WdfInterruptQueueDpcForIsr(i) ((void)(i), host_dpc = 1)

/* SerCx2 */
typedef NTSTATUS EVT_SERCX2_APPLY_CONFIG(WDFDEVICE, PVOID);
typedef NTSTATUS EVT_SERCX2_CONTROL(WDFDEVICE, WDFREQUEST, size_t, size_t, ULONG);
typedef VOID EVT_SERCX2_PURGE_FIFOS(WDFDEVICE, BOOLEAN, BOOLEAN);
typedef ULONG EVT_SERCX2_PIO_TRANSMIT_WRITE_BUFFER(SERCX2PIOTRANSMIT, PUCHAR, ULONG);
typedef VOID EVT_SERCX2_PIO_TRANSMIT_ENABLE_READY_NOTIFICATION(SERCX2PIOTRANSMIT);
typedef BOOLEAN EVT_SERCX2_PIO_TRANSMIT_CANCEL_READY_NOTIFICATION(SERCX2PIOTRANSMIT);
typedef ULONG EVT_SERCX2_PIO_RECEIVE_READ_BUFFER(SERCX2PIORECEIVE, PUCHAR, ULONG);
typedef VOID EVT_SERCX2_PIO_RECEIVE_ENABLE_READY_NOTIFICATION(SERCX2PIORECEIVE);
typedef BOOLEAN EVT_SERCX2_PIO_RECEIVE_CANCEL_READY_NOTIFICATION(SERCX2PIORECEIVE);
typedef struct { EVT_SERCX2_APPLY_CONFIG *Apply; EVT_SERCX2_CONTROL *Control; EVT_SERCX2_PURGE_FIFOS *Purge; } SERCX2_CONFIG;
typedef struct {
    EVT_SERCX2_PIO_TRANSMIT_WRITE_BUFFER *Write;
    EVT_SERCX2_PIO_TRANSMIT_ENABLE_READY_NOTIFICATION *Enable;
    EVT_SERCX2_PIO_TRANSMIT_CANCEL_READY_NOTIFICATION *Cancel;
} SERCX2_PIO_TRANSMIT_CONFIG;
typedef struct {
    EVT_SERCX2_PIO_RECEIVE_READ_BUFFER *Read;
    EVT_SERCX2_PIO_RECEIVE_ENABLE_READY_NOTIFICATION *Enable;
    EVT_SERCX2_PIO_RECEIVE_CANCEL_READY_NOTIFICATION *Cancel;
} SERCX2_PIO_RECEIVE_CONFIG;
static SERCX2_CONFIG host_serial;
static SERCX2_PIO_TRANSMIT_CONFIG host_tx;
static SERCX2_PIO_RECEIVE_CONFIG host_rx;
#define SerCx2InitializeDeviceInit(init) ((void)(init), STATUS_SUCCESS)
#define SERCX2_CONFIG_INIT(c, a, b, p) ((c)->Apply = (a), (c)->Control = (b), (c)->Purge = (p))
#define SerCx2InitializeDevice(d, c) (host_serial = *(c), STATUS_SUCCESS)
#define SERCX2_PIO_TRANSMIT_CONFIG_INIT(c, w, e, x) ((c)->Write = (w), (c)->Enable = (e), (c)->Cancel = (x))
#define SERCX2_PIO_RECEIVE_CONFIG_INIT(c, w, e, x) ((c)->Read = (w), (c)->Enable = (e), (c)->Cancel = (x))
#define SerCx2PioTransmitCreate(d, c, attrs, out) (host_tx = *(c), *(out) = HOST_HANDLE, STATUS_SUCCESS)
#define SerCx2PioReceiveCreate(d, c, attrs, out) (host_rx = *(c), *(out) = HOST_HANDLE, STATUS_SUCCESS)
static void host_rx_ready(void);
static void host_tx_ready(void);
#define SerCx2PioReceiveReady(p) ((void)(p), host_rx_ready())
#define SerCx2PioTransmitReady(p) ((void)(p), host_tx_ready())

/* Requests: one buffer for input and output */
static struct { UCHAR data[32]; NTSTATUS status; size_t info; int done; } host_request;
#define WdfRequestRetrieveInputBuffer(r, n, out, got) ((void)(r), *(out) = host_request.data, STATUS_SUCCESS)
#define WdfRequestRetrieveOutputBuffer WdfRequestRetrieveInputBuffer
#define WdfRequestCompleteWithInformation(r, s, n) ((void)(r), host_request.status = (s), host_request.info = (n), (void)host_request.done++)
enum { IOCTL_SERIAL_SET_BAUD_RATE = 1, IOCTL_SERIAL_GET_BAUD_RATE, IOCTL_SERIAL_SET_LINE_CONTROL, IOCTL_SERIAL_SET_HANDFLOW,
       IOCTL_SERIAL_SET_RTS, IOCTL_SERIAL_CLR_RTS, IOCTL_SERIAL_GET_COMMSTATUS, IOCTL_SERIAL_GET_MODEMSTATUS, IOCTL_SERIAL_SET_MODEM_CONTROL };
typedef struct { ULONG BaudRate; } SERIAL_BAUD_RATE, *PSERIAL_BAUD_RATE;
typedef struct { UCHAR StopBits, Parity, WordLength; } SERIAL_LINE_CONTROL, *PSERIAL_LINE_CONTROL;
typedef struct { ULONG ControlHandShake, FlowReplace; LONG XonLimit, XoffLimit; } SERIAL_HANDFLOW, *PSERIAL_HANDFLOW;
#define STOP_BITS_2 2
#define ODD_PARITY 1
#define EVEN_PARITY 2
#define SERIAL_CTS_HANDSHAKE 8u
#define SERIAL_RTS_MASK 0xC0u
#define SERIAL_RTS_CONTROL 0x40u
#define SERIAL_RTS_HANDSHAKE 0x80u
#endif
