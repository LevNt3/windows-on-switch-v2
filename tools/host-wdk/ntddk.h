/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * A pretend Windows kernel, just enough to run SwitchTouchFtm4.c, SwitchBattery.c and, with
 * HOST_RAIL, HOST_UART or HOST_BT defined, SwitchJoyConRail.c, TegraUartSerCx.c or SwitchBtHci.c unchanged on this computer.
 * One device, one thread: work items run at once, and a timer fires when the test calls host_poll(). The numbers and
 * names follow the public documentation; nothing here comes from the WDK. It proves the logic of the drivers, not how
 * Windows behaves. The test provides host_i2c() and one host_*() for everything that a driver sends to Windows.
 */
#ifndef HOST_WDK_H
#define HOST_WDK_H
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#ifdef HOST_BT
#define HOST_RAIL /* the same UART and pins */
#endif

typedef void VOID, *PVOID, *WDFDEVICE, *WDFIOTARGET, *WDFTIMER, *WDFWORKITEM, *WDFOBJECT, *WDFCMRESLIST, *WDFDRIVER;
typedef void *VHFHANDLE, *VHFOPERATIONHANDLE, *WDFWAITLOCK, *PWDFDEVICE_INIT, *PDRIVER_OBJECT, *PUNICODE_STRING, *PIRP;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN;
typedef uint16_t USHORT;
typedef uint32_t ULONG, *PULONG, ACCESS_MASK;
typedef int32_t LONG, NTSTATUS;
typedef wchar_t WCHAR;
typedef union { struct { ULONG LowPart; LONG HighPart; }; int64_t QuadPart; } LARGE_INTEGER;
#define TRUE 1
#define FALSE 0
#define __forceinline inline
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define _Out_writes_bytes_(n)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS                      0
#define STATUS_INVALID_DEVICE_REQUEST       ((NTSTATUS)0xC0000010u)
#define STATUS_NO_SUCH_DEVICE               ((NTSTATUS)0xC000000Eu)
#define STATUS_BUFFER_TOO_SMALL             ((NTSTATUS)0xC0000023u)
#define STATUS_DEVICE_NOT_CONNECTED         ((NTSTATUS)0xC000009Du)
#define STATUS_NOT_SUPPORTED                ((NTSTATUS)0xC00000BBu)
#define STATUS_DEVICE_CONFIGURATION_ERROR   ((NTSTATUS)0xC0000182u)
#define STATUS_IO_DEVICE_ERROR              ((NTSTATUS)0xC0000185u)
#define STATUS_DEVICE_DOES_NOT_EXIST        ((NTSTATUS)0xC00000C0u)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlCopyMemory memcpy
#define RtlEqualMemory(a, b, n) (!memcmp(a, b, n))
#define SERIAL_ERROR_BREAK 1u
#define SERIAL_ERROR_FRAMING 2u
#define SERIAL_ERROR_OVERRUN 4u
#define SERIAL_ERROR_PARITY 16u
#define SERIAL_IOC_MCR_LOOP 16u
typedef struct { ULONG Errors, HoldReasons, AmountInInQueue, AmountInOutQueue; UCHAR EofReceived, WaitForImmediate; } SERIAL_STATUS, *PSERIAL_STATUS;
#define min(a, b) ((a) < (b) ? (a) : (b))

/* The registry: only what the driver wrote last. */
static __attribute__((unused)) ULONG host_registry;
#define RTL_REGISTRY_DEVICEMAP 4
#define REG_BINARY 3
#define REG_DWORD 4
#define RtlCreateRegistryKey(where, key) ((void)(key), STATUS_SUCCESS)
#define RtlWriteRegistryValue(where, key, name, type, data, bytes) ((void)(name), (type) == REG_DWORD ? memcpy(&host_registry, data, min(bytes, sizeof host_registry)) : 0, STATUS_SUCCESS)

/* Driver and device */
typedef NTSTATUS DRIVER_INITIALIZE(PDRIVER_OBJECT, PUNICODE_STRING);
typedef NTSTATUS EVT_WDF_DRIVER_DEVICE_ADD(WDFDRIVER, PWDFDEVICE_INIT);
typedef enum { WdfPowerDeviceD0 = 1, WdfPowerDeviceD3 = 4, WdfPowerDeviceD3Final = 5 } WDF_POWER_DEVICE_STATE;
typedef NTSTATUS EVT_WDF_DEVICE_PREPARE_HARDWARE(WDFDEVICE, WDFCMRESLIST, WDFCMRESLIST);
typedef NTSTATUS EVT_WDF_DEVICE_RELEASE_HARDWARE(WDFDEVICE, WDFCMRESLIST);
typedef NTSTATUS EVT_WDF_DEVICE_D0_ENTRY(WDFDEVICE, WDF_POWER_DEVICE_STATE);
typedef NTSTATUS EVT_WDF_DEVICE_D0_EXIT(WDFDEVICE, WDF_POWER_DEVICE_STATE);
typedef NTSTATUS EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT(WDFDEVICE);
typedef VOID EVT_WDF_DEVICE_SELF_MANAGED_IO_CLEANUP(WDFDEVICE);
typedef NTSTATUS EVT_WDFDEVICE_WDM_IRP_PREPROCESS(WDFDEVICE, PIRP);
typedef VOID EVT_WDF_TIMER(WDFTIMER);
typedef VOID EVT_WDF_WORKITEM(WDFWORKITEM);
typedef struct {
    EVT_WDF_DEVICE_PREPARE_HARDWARE *EvtDevicePrepareHardware;
    EVT_WDF_DEVICE_RELEASE_HARDWARE *EvtDeviceReleaseHardware;
    EVT_WDF_DEVICE_D0_ENTRY *EvtDeviceD0Entry;
    EVT_WDF_DEVICE_D0_EXIT *EvtDeviceD0Exit;
    EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT *EvtDeviceSelfManagedIoInit;
    EVT_WDF_DEVICE_SELF_MANAGED_IO_CLEANUP *EvtDeviceSelfManagedIoCleanup;
} WDF_PNPPOWER_EVENT_CALLBACKS;
typedef struct { EVT_WDF_DRIVER_DEVICE_ADD *Add; } WDF_DRIVER_CONFIG;
typedef struct { WDFOBJECT ParentObject; int ExecutionLevel; } WDF_OBJECT_ATTRIBUTES;
typedef struct { EVT_WDF_TIMER *Fn; int Periodic; BOOLEAN AutomaticSerialization, UseHighResolutionTimer; } WDF_TIMER_CONFIG;
enum { WdfExecutionLevelPassive = 2 };
typedef struct { EVT_WDF_WORKITEM *Fn; } WDF_WORKITEM_CONFIG;
static __attribute__((unused)) WDF_DRIVER_CONFIG host_driver;
static __attribute__((unused)) WDF_PNPPOWER_EVENT_CALLBACKS host_pnp;
static __attribute__((unused)) WDF_TIMER_CONFIG host_timer;
static __attribute__((unused)) WDF_WORKITEM_CONFIG host_work;
static __attribute__((unused)) int host_timer_on, host_timer_due, host_object;
#define HOST_HANDLE ((void *)&host_object)
#define WDF_NO_OBJECT_ATTRIBUTES NULL
#define WDF_NO_HANDLE NULL
#define WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(T, name) \
    static T host_context; static T *name(WDFOBJECT o) { assert(o == HOST_HANDLE); return &host_context; }
#define WDF_DRIVER_CONFIG_INIT(c, add) ((c)->Add = (add))
#define WdfDriverCreate(o, path, attrs, config, out) ((void)(o), (void)(path), host_driver = *(config), STATUS_SUCCESS)
#define WDF_PNPPOWER_EVENT_CALLBACKS_INIT(c) memset(c, 0, sizeof *(c))
#define WdfDeviceInitSetPnpPowerEventCallbacks(init, c) ((void)(init), host_pnp = *(c))
#define WdfDeviceInitSetPowerPageable(init) ((void)(init))
#define WDF_OBJECT_ATTRIBUTES_INIT(a) memset(a, 0, sizeof *(a))
#define WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(a, T) memset(a, 0, sizeof *(a))
#define WdfDeviceCreate(init, attrs, out) (memset(&host_context, 0, sizeof host_context), *(out) = HOST_HANDLE, STATUS_SUCCESS)
#define WdfDeviceWdmGetDeviceObject(d) (d)
#define WDF_TIMER_CONFIG_INIT_PERIODIC(c, fn, ms) ((c)->Fn = (fn), (c)->Periodic = 1)
#define WDF_TIMER_CONFIG_INIT(c, fn) ((c)->Fn = (fn), (c)->Periodic = 0, (c)->UseHighResolutionTimer = 0)
#define WdfTimerCreate(c, attrs, out) (host_timer = *(c), *(out) = HOST_HANDLE, STATUS_SUCCESS)
#define WDF_REL_TIMEOUT_IN_MS(ms) (ms)
#define WdfTimerStart(t, due) ((void)(t), host_timer_due = (due), host_timer_on = 1)
#define WdfTimerStop(t, wait) ((void)(t), host_timer_on = 0)
#define WdfTimerGetParentObject(t) (t)
#define WDF_WORKITEM_CONFIG_INIT(c, fn) ((c)->Fn = (fn))
#define WdfWorkItemCreate(c, attrs, out) (host_work = *(c), *(out) = HOST_HANDLE, STATUS_SUCCESS)
#define WdfWorkItemEnqueue(w) host_work.Fn(w)
#define WdfWorkItemFlush(w) ((void)(w))
#define WdfWorkItemGetParentObject(w) (w)

/* Resources: one I2C connection, or for a Joy-Con rail a UART (7) and two pins (8 and 9) */
enum { CmResourceTypeInterrupt = 2, CmResourceTypeConnection = 132 };
#define CM_RESOURCE_CONNECTION_CLASS_GPIO 1
#define CM_RESOURCE_CONNECTION_CLASS_SERIAL 2
#define CM_RESOURCE_CONNECTION_TYPE_GPIO_IO 2
#define CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C 1
#define CM_RESOURCE_CONNECTION_TYPE_SERIAL_UART 3
typedef struct {
    int Type;
    union { struct { int Class, Type; ULONG IdLowPart, IdHighPart; } Connection; } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
static __attribute__((unused)) CM_PARTIAL_RESOURCE_DESCRIPTOR host_resources[] = {
#ifdef HOST_RAIL
    { CmResourceTypeInterrupt, { { 0, 0, 0, 0 } } }, { CmResourceTypeConnection, { { 2, 3, 7, 0 } } },
    { CmResourceTypeConnection, { { 1, 2, 8, 0 } } }, { CmResourceTypeConnection, { { 1, 2, 9, 0 } } },
#else
    { CmResourceTypeConnection, { { 2, 1, 7, 0 } } },
#endif
};
#define WdfCmResourceListGetCount(list) ((void)(list), (ULONG)(sizeof host_resources / sizeof *host_resources))
#define WdfCmResourceListGetDescriptor(list, i) (&host_resources[i])
#define RESOURCE_HUB_PATH_CHARS 64
#define DECLARE_UNICODE_STRING_SIZE(name, n) int name = 0
#define RESOURCE_HUB_CREATE_PATH_FROM_ID(path, lo, hi) (*(path) = (int)(lo), (lo) >= 7 && (hi) == 0 ? STATUS_SUCCESS : STATUS_NO_SUCH_DEVICE)

static __attribute__((unused)) int host_target_open; /* how many */
typedef struct { ULONG ShareAccess, CreateDisposition; int Path; } WDF_IO_TARGET_OPEN_PARAMS;
typedef struct { PVOID Buffer; ULONG Bytes; } WDF_MEMORY_DESCRIPTOR;
#define WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(m, p, n) ((m)->Buffer = (p), (m)->Bytes = (n))
#define WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(p, path, access) ((void)(access), (p)->Path = *(path))
#define GENERIC_READ 0
#define GENERIC_WRITE 0
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define FILE_OPEN 1

#ifdef HOST_UART
/* The driver itself is the serial port: sercx.h */
#elif !defined HOST_RAIL
/* I2C. host_i2c() returns the NTSTATUS that TegraI2cSpb would. */
static NTSTATUS host_i2c(const UCHAR *tx, ULONG tx_bytes, UCHAR *rx, ULONG rx_bytes);
typedef enum { SpbTransferDirectionToDevice = 1, SpbTransferDirectionFromDevice } SPB_TRANSFER_DIRECTION;
typedef struct { SPB_TRANSFER_DIRECTION Direction; PVOID Buffer; ULONG Bytes; } SPB_TRANSFER_LIST_ENTRY;
typedef struct { ULONG Count; SPB_TRANSFER_LIST_ENTRY Transfers[2]; } SPB_TRANSFER_LIST;
#define SPB_TRANSFER_LIST_AND_ENTRIES(n) struct { SPB_TRANSFER_LIST List; }
#define SPB_TRANSFER_LIST_INIT(list, n) ((list)->Count = (n))
#define SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(dir, us, p, n) ((SPB_TRANSFER_LIST_ENTRY){ (dir), (p), (n) })
#define IOCTL_SPB_EXECUTE_SEQUENCE 0
#define WdfIoTargetCreate(d, attrs, out) (*(out) = HOST_HANDLE, STATUS_SUCCESS)
#define WdfIoTargetOpen(t, p) (assert((p)->CreateDisposition == FILE_OPEN), host_target_open = 1, STATUS_SUCCESS)
#define WdfIoTargetClose(t) ((void)(t), host_target_open = 0)
#define WdfObjectDelete(o) ((void)(o))
static inline NTSTATUS WdfIoTargetSendWriteSynchronously(
    WDFIOTARGET t, PVOID r, WDF_MEMORY_DESCRIPTOR *in, PVOID off, PVOID opt, PVOID done)
{
    (void)r; (void)off; (void)opt; (void)done;
    assert(t == HOST_HANDLE && host_target_open);
    return host_i2c(in->Buffer, in->Bytes, NULL, 0);
}
static inline NTSTATUS WdfIoTargetSendIoctlSynchronously(
    WDFIOTARGET t, PVOID r, ULONG code, WDF_MEMORY_DESCRIPTOR *in, PVOID out, PVOID opt, PVOID done)
{
    SPB_TRANSFER_LIST *list = in->Buffer;
    (void)r; (void)code; (void)out; (void)opt; (void)done;
    assert(t == HOST_HANDLE && host_target_open && list->Count == 2);
    return host_i2c(list->Transfers[0].Buffer, list->Transfers[0].Bytes, list->Transfers[1].Buffer, list->Transfers[1].Bytes);
}
#else
/* A UART and two pins. The test has the other end of each: host_ioctl() gets the number of the resource. */
static NTSTATUS host_ioctl(int target, ULONG code, PVOID in, ULONG bytes);
static inline NTSTATUS host_control(int target, ULONG code, WDF_MEMORY_DESCRIPTOR *input, WDF_MEMORY_DESCRIPTOR *output) {
    if (!input) input = output;
    return host_ioctl(target, code, input ? input->Buffer : NULL, input ? input->Bytes : 0);
}
static NTSTATUS host_write(const UCHAR *tx, ULONG bytes);
static NTSTATUS host_read(UCHAR *rx, ULONG bytes, uintptr_t *done);
typedef uintptr_t ULONG_PTR;
typedef struct { LONG Timeout; } WDF_REQUEST_SEND_OPTIONS;
#define WDF_REQUEST_SEND_OPTION_TIMEOUT 1
#define WDF_REQUEST_SEND_OPTIONS_INIT(o, flags) ((o)->Timeout = 0)
#define WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(o, t) ((o)->Timeout = (t))
static struct { int Path; } host_targets[10]; /* by number of the resource; [0] is not open yet */
static inline NTSTATUS host_open(WDFIOTARGET *t, int path)
{
    assert(*t == &host_targets[0] && path < 10 && !host_targets[path].Path);
    host_targets[path].Path = path;
    *t = &host_targets[path];
    host_target_open++;
    return STATUS_SUCCESS;
}
static inline int host_path(WDFIOTARGET t)
{
    int path = *(int *)t;
    assert(path >= 7);
    return path;
}
static inline void WdfObjectDelete(WDFIOTARGET t) { host_path(t); *(int *)t = 0; host_target_open--; }
#define WdfIoTargetCreate(d, attrs, out) ((void)(attrs), *(out) = &host_targets[0], STATUS_SUCCESS)
#define WdfIoTargetOpen(t, p) (assert((p)->CreateDisposition == FILE_OPEN), host_open(&(t), (p)->Path))
#define WdfIoTargetSendIoctlSynchronously(t, r, code, in, out, opt, done) host_control(host_path(t), code, in, out)
#define WdfIoTargetSendWriteSynchronously(t, r, in, off, opt, done) (assert(host_path(t) == 7), host_write((in)->Buffer, (in)->Bytes))
#define WdfIoTargetSendReadSynchronously(t, r, out, off, opt, done) (assert(host_path(t) == 7), host_read((out)->Buffer, (out)->Bytes, done))
enum { IOCTL_GPIO_WRITE_PINS = 1, IOCTL_SERIAL_SET_BAUD_RATE, IOCTL_SERIAL_PURGE, IOCTL_SERIAL_SET_TIMEOUTS, IOCTL_SERIAL_SET_RTS, IOCTL_SERIAL_CLR_RTS,
       IOCTL_SERIAL_GET_COMMSTATUS, IOCTL_SERIAL_GET_MODEMSTATUS, IOCTL_SERIAL_SET_MODEM_CONTROL, IOCTL_SERIAL_SET_HANDFLOW };
typedef struct { ULONG ControlHandShake, FlowReplace; LONG XonLimit, XoffLimit; } SERIAL_HANDFLOW;
#define SERIAL_CTS_HANDSHAKE 8u
#define SERIAL_RTS_HANDSHAKE 0x80u
#define SERIAL_PURGE_RXCLEAR 8u
typedef struct { ULONG BaudRate; } SERIAL_BAUD_RATE;
typedef struct { ULONG ReadIntervalTimeout, ReadTotalTimeoutMultiplier, ReadTotalTimeoutConstant,
                       WriteTotalTimeoutMultiplier, WriteTotalTimeoutConstant; } SERIAL_TIMEOUTS;
#endif

/* Virtual HID (touch and gamepad) */
typedef struct { PUCHAR reportBuffer; ULONG reportBufferLen; UCHAR reportId; } HID_XFER_PACKET, *PHID_XFER_PACKET;
typedef VOID EVT_VHF_ASYNC_OPERATION(PVOID, VHFOPERATIONHANDLE, PVOID, PHID_XFER_PACKET);
typedef struct {
    PVOID VhfClientContext;
    EVT_VHF_ASYNC_OPERATION *EvtVhfAsyncOperationGetFeature;
    USHORT VendorID, ProductID, VersionNumber;
} VHF_CONFIG;
#define VHF_CONFIG_INIT(c, dev, bytes, desc) memset(c, 0, sizeof *(c))
#define VhfCreate(c, out) (host_vhf_new(), *(out) = HOST_HANDLE, STATUS_SUCCESS)
#define VhfStart(h) ((void)(h), STATUS_SUCCESS)
#define VhfDelete(h, wait) ((void)(h))
#define VhfReadReportSubmit(h, p) (host_report((p)->reportBuffer, (p)->reportBufferLen), STATUS_SUCCESS)
#define VhfAsyncOperationComplete(h, s) ((void)(h), (void)(s))
void host_vhf_new(void);
void host_report(const UCHAR *report, ULONG bytes);

/* Battery class */
typedef enum { BatteryInformation, BatteryGranularityInformation, BatteryTemperature, BatteryEstimatedTime, BatteryDeviceName,
               BatteryManufactureDate, BatteryManufactureName, BatteryUniqueID, BatterySerialNumber } BATTERY_QUERY_INFORMATION_LEVEL;
typedef int BATTERY_SET_INFORMATION_LEVEL;
typedef PVOID PBATTERY_NOTIFY;
typedef struct {
    ULONG Capabilities; UCHAR Technology, Reserved[3], Chemistry[4];
    ULONG DesignedCapacity, FullChargedCapacity, DefaultAlert1, DefaultAlert2, CriticalBias, CycleCount;
} BATTERY_INFORMATION;
typedef struct { ULONG PowerState, Capacity, Voltage; LONG Rate; } BATTERY_STATUS, *PBATTERY_STATUS;
typedef NTSTATUS BCLASS_QUERY_TAG_CALLBACK(PVOID, PULONG);
typedef NTSTATUS BCLASS_QUERY_INFORMATION_CALLBACK(PVOID, ULONG, BATTERY_QUERY_INFORMATION_LEVEL, LONG, PVOID, ULONG, PULONG);
typedef NTSTATUS BCLASS_QUERY_STATUS_CALLBACK(PVOID, ULONG, PBATTERY_STATUS);
typedef NTSTATUS BCLASS_SET_STATUS_NOTIFY_CALLBACK(PVOID, ULONG, PBATTERY_NOTIFY);
typedef NTSTATUS BCLASS_DISABLE_STATUS_NOTIFY_CALLBACK(PVOID);
typedef NTSTATUS BCLASS_SET_INFORMATION_CALLBACK(PVOID, ULONG, BATTERY_SET_INFORMATION_LEVEL, PVOID);
typedef struct {
    USHORT MajorVersion, MinorVersion;
    PVOID Context;
    BCLASS_QUERY_TAG_CALLBACK *QueryTag;
    BCLASS_QUERY_INFORMATION_CALLBACK *QueryInformation;
    BCLASS_SET_INFORMATION_CALLBACK *SetInformation;
    BCLASS_QUERY_STATUS_CALLBACK *QueryStatus;
    BCLASS_SET_STATUS_NOTIFY_CALLBACK *SetStatusNotify;
    BCLASS_DISABLE_STATUS_NOTIFY_CALLBACK *DisableStatusNotify;
    PVOID Pdo, DeviceName, Fdo;
} BATTERY_MINIPORT_INFO_V1_1, *PBATTERY_MINIPORT_INFO;
#define BATTERY_CLASS_MAJOR_VERSION 1
#define BATTERY_CLASS_MINOR_VERSION_1 1
#define BATTERY_SYSTEM_BATTERY 0x80000000u
#define BATTERY_TAG_INVALID 0
#define BATTERY_UNKNOWN_TIME 0xFFFFFFFFu
#define BATTERY_POWER_ON_LINE 1u
#define BATTERY_DISCHARGING 2u
#define BATTERY_CHARGING 4u
#define BATTERY_CRITICAL 8u
static __attribute__((unused)) BATTERY_MINIPORT_INFO_V1_1 host_battery;
static __attribute__((unused)) int host_battery_changes;
#define BatteryClassInitializeDevice(info, out) (host_battery = *(info), *(out) = HOST_HANDLE, STATUS_SUCCESS)
#define BatteryClassUnload(h) ((void)(h), STATUS_SUCCESS)
#define BatteryClassStatusNotify(h) ((void)(h), (void)host_battery_changes++)
#define BatteryClassIoctl(h, irp) ((void)(h), (void)(irp), STATUS_NOT_SUPPORTED)
#define WdfDeviceWdmGetPhysicalDevice(d) (d)
#define WdfWaitLockCreate(attrs, out) (*(out) = HOST_HANDLE, STATUS_SUCCESS)
#define WdfWaitLockAcquire(l, t) ((void)(l))
#define WdfWaitLockRelease(l) ((void)(l))
#define IRP_MJ_DEVICE_CONTROL 14
#define WdfDeviceInitAssignWdmIrpPreprocessCallback(init, fn, major, minor, n) ((void)(init), (void)(fn), STATUS_SUCCESS)
#define IoSkipCurrentIrpStackLocation(irp) ((void)(irp))
#define WdfDeviceWdmDispatchPreprocessedIrp(d, irp) ((void)(d), (void)(irp), STATUS_NOT_SUPPORTED)

/* What Windows does with a device */
NTSTATUS DriverEntry(PDRIVER_OBJECT, PUNICODE_STRING);
static inline void host_add(void)
{
    assert(DriverEntry(NULL, NULL) == STATUS_SUCCESS && host_driver.Add(HOST_HANDLE, NULL) == STATUS_SUCCESS);
}
static inline NTSTATUS host_start(void)
{
    NTSTATUS status = host_pnp.EvtDevicePrepareHardware(HOST_HANDLE, NULL, NULL);
    return NT_SUCCESS(status) ? host_pnp.EvtDeviceD0Entry(HOST_HANDLE, WdfPowerDeviceD3Final) : status;
}
static inline void host_sleep(void)
{
    if (host_pnp.EvtDeviceD0Exit) assert(host_pnp.EvtDeviceD0Exit(HOST_HANDLE, WdfPowerDeviceD3) == STATUS_SUCCESS);
    assert(!host_timer_on);
}
static inline NTSTATUS host_resume(void) { return host_pnp.EvtDeviceD0Entry(HOST_HANDLE, WdfPowerDeviceD3); }
static inline void host_release(void) { assert(host_pnp.EvtDeviceReleaseHardware(HOST_HANDLE, NULL) == STATUS_SUCCESS && !host_target_open); }
static inline void host_poll(void)
{
    if (!host_timer_on) return;
    host_timer_on = host_timer.Periodic;
    host_timer.Fn(HOST_HANDLE);
}
#endif
