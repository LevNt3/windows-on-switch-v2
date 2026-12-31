/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * The part of a pretend Windows that SwitchBtHci.c needs. As in ntddk.h, from the public documentation only. The list
 * of children does what Microsoft's published framework source does (MIT licence, fxchildlist.cpp): adding a child that
 * is there changes nothing, and one that was reported missing comes back as a new device when Windows asks again.
 */
#ifndef HOST_BTHXDDI_H
#define HOST_BTHXDDI_H
#include "ntddk.h"
#include <stddef.h>
#include <ucontext.h>
#pragma GCC diagnostic ignored "-Wmultichar"

typedef struct HOST_QUEUE *WDFQUEUE;
typedef struct HOST_REQUEST *WDFREQUEST;
typedef void *PETHREAD, *HANDLE;
typedef int KEVENT, WDFCHILDLIST;
#define FIELD_OFFSET(T, f) offsetof(T, f)
#define MAXULONG 0xFFFFFFFFu
#define MAXUSHORT 0xFFFFu
#define STATUS_TIMEOUT                  ((NTSTATUS)0x102)
#define STATUS_OBJECT_NAME_EXISTS       ((NTSTATUS)0x40000000)
#define STATUS_NO_MORE_ENTRIES          ((NTSTATUS)0x8000001Au)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000Du)
#define STATUS_OBJECT_NAME_NOT_FOUND    ((NTSTATUS)0xC0000034u)
#define STATUS_INVALID_IMAGE_FORMAT     ((NTSTATUS)0xC000007Bu)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009Au)
#define STATUS_CANCELLED                ((NTSTATUS)0xC0000120u)

enum { IOCTL_SERIAL_SET_HANDFLOW = 100 };
typedef struct { ULONG ControlHandShake, FlowReplace; LONG XonLimit, XoffLimit; } SERIAL_HANDFLOW;
#define SERIAL_CTS_HANDSHAKE 8u
#define SERIAL_RTS_CONTROL 0x40u
#define SERIAL_RTS_HANDSHAKE 0x80u

/* One thread besides the test. It runs until it waits, then the test goes on: host_thread_run(). */
typedef VOID KSTART_ROUTINE(PVOID);
static ucontext_t host_main, host_thread;
static char host_stack[1 << 16];
static KSTART_ROUTINE *host_thread_fn;
static PVOID host_thread_arg;
static int host_thread_alive, host_in_thread;
static void host_thread_start(void) { host_thread_fn(host_thread_arg); assert(!"a system thread must end itself"); }
static void host_thread_run(void)
{
    if (!host_thread_alive || host_in_thread) return;
    host_in_thread = 1;
    swapcontext(&host_main, &host_thread);
    host_in_thread = 0;
}
static void host_wait(void) { if (host_in_thread) swapcontext(&host_thread, &host_main); }
static NTSTATUS PsCreateSystemThread(HANDLE *out, ULONG access, PVOID oa, PVOID process, PVOID id, KSTART_ROUTINE *fn, PVOID arg)
{
    (void)access; (void)oa; (void)process; (void)id;
    assert(!host_thread_alive); /* a second reader would steal bytes from the first */
    getcontext(&host_thread);
    host_thread.uc_stack.ss_sp = host_stack; host_thread.uc_stack.ss_size = sizeof host_stack;
    host_thread_fn = fn; host_thread_arg = arg; host_thread_alive = 1;
    makecontext(&host_thread, host_thread_start, 0);
    *out = HOST_HANDLE;
    return STATUS_SUCCESS;
}
#define PsTerminateSystemThread(s) (host_thread_alive = 0, host_wait())
#define THREAD_ALL_ACCESS 0
#define PsThreadType (&host_object)
#define ObReferenceObjectByHandle(h, access, type, mode, out, info) ((void)(type), *(out) = (h), STATUS_SUCCESS)
#define ObDereferenceObject(o) ((void)(o))
enum { KernelMode, Executive, SynchronizationEvent, IO_NO_INCREMENT };
#define KeInitializeEvent(e, type, state) ((void)(*(e) = (state)))
#define KeSetEvent(e, inc, wait) ((void)(*(e) = 1))
static int64_t host_ms; /* time that passed */
#define KeDelayExecutionThread(mode, alertable, t) (host_ms -= (t)->QuadPart / 10000, host_wait())
static void KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, LARGE_INTEGER *timeout)
{
    (void)reason; (void)mode; (void)alertable;
    if (o != HOST_HANDLE) { assert(host_in_thread && timeout); host_wait(); *(KEVENT *)o = 0; return; }
    for (int n = 0; host_thread_alive; n++) { assert(n < 100); host_thread_run(); } /* more would hang the sleep */
}

/* One file, or none. */
static struct { const UCHAR *data; ULONG bytes; int open, short_read; } host_file;
typedef const WCHAR *UNICODE_STRING;
typedef int OBJECT_ATTRIBUTES;
typedef struct { uintptr_t Information; } IO_STATUS_BLOCK;
typedef struct { LARGE_INTEGER EndOfFile; } FILE_STANDARD_INFORMATION;
enum { OBJ_KERNEL_HANDLE = 1, OBJ_CASE_INSENSITIVE = 2, FILE_ATTRIBUTE_NORMAL = 0, FILE_SYNCHRONOUS_IO_NONALERT = 1,
       FILE_NON_DIRECTORY_FILE = 2, FileStandardInformation = 5, SYNCHRONIZE = 0 };
#define RtlInitUnicodeString(out, text) ((void)(*(out) = (text)))
#define InitializeObjectAttributes(oa, path, flags, root, sd) ((void)(path), (void)(*(oa) = (flags)))
#define ZwCreateFile(out, access, oa, io, size, attrs, share, how, options, ea, n) \
    ((void)(oa), (void)(io), host_file.data ? (host_file.open++, *(out) = &host_file, STATUS_SUCCESS) : STATUS_OBJECT_NAME_NOT_FOUND)
#define ZwQueryInformationFile(f, io, out, n, what) ((void)(f), (out)->EndOfFile.QuadPart = host_file.bytes, STATUS_SUCCESS)
#define ZwReadFile(f, event, fn, ctx, io, p, n, offset, key) \
    ((void)(f), memcpy(p, host_file.data, n), (io)->Information = (n) - (unsigned)host_file.short_read, STATUS_SUCCESS)
#define ZwClose(h) ((void)((h) == (HANDLE)&host_file ? host_file.open-- : 0))
static int host_pool;
#define POOL_FLAG_PAGED 0
#define POOL_FLAG_NON_PAGED 1
#define ExAllocatePool2(flags, n, tag) (host_pool++, calloc(1, n))
#define ExFreePoolWithTag(p, tag) (host_pool--, free(p))

/* Requests and queues. The two manual queues belong to the parent, the third to the child. */
struct HOST_REQUEST { const void *in; size_t in_bytes; void *out; size_t out_bytes, info; NTSTATUS status; int done, waiting, owner; };
struct HOST_QUEUE { WDFREQUEST list[16]; int count, manual; };
static struct HOST_QUEUE host_queues[3];
static int host_queue_count;
typedef VOID EVT_WDF_IO_QUEUE_IO_INTERNAL_DEVICE_CONTROL(WDFQUEUE, WDFREQUEST, size_t, size_t, ULONG);
typedef struct { int Manual, PowerManaged; EVT_WDF_IO_QUEUE_IO_INTERNAL_DEVICE_CONTROL *EvtIoInternalDeviceControl; } WDF_IO_QUEUE_CONFIG;
static WDF_IO_QUEUE_CONFIG host_child_io;
enum { WdfFalse, WdfTrue, WdfIoQueueDispatchParallel, WdfIoQueueDispatchManual };
#define WDF_IO_QUEUE_CONFIG_INIT(c, how) (memset(c, 0, sizeof *(c)), (c)->Manual = (how) == WdfIoQueueDispatchManual)
#define WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE WDF_IO_QUEUE_CONFIG_INIT
static int host_child_object;
#define HOST_CHILD ((void *)&host_child_object)
static NTSTATUS WdfIoQueueCreate(WDFDEVICE d, WDF_IO_QUEUE_CONFIG *c, WDF_OBJECT_ATTRIBUTES *attrs, WDFQUEUE *out)
{
    assert(!c->PowerManaged);
    if (d == HOST_CHILD) { assert(!c->Manual && attrs->ExecutionLevel == WdfExecutionLevelPassive); host_child_io = *c; return STATUS_SUCCESS; }
    assert(d == HOST_HANDLE && c->Manual && host_queue_count < 2);
    *out = &host_queues[host_queue_count++];
    return STATUS_SUCCESS;
}
#define WdfIoQueueGetDevice(q) ((void)(q), HOST_CHILD)
#define WdfPdoGetParent(d) (assert((d) == HOST_CHILD), HOST_HANDLE)
static NTSTATUS WdfIoQueueRetrieveNextRequest(WDFQUEUE q, WDFREQUEST *out)
{
    if (!q->count) return STATUS_NO_MORE_ENTRIES;
    *out = q->list[0];
    (*out)->waiting = 0;
    memmove(q->list, q->list + 1, sizeof *q->list * (size_t)--q->count);
    return STATUS_SUCCESS;
}
typedef int WDF_REQUEST_FORWARD_OPTIONS;
#define WDF_REQUEST_FORWARD_OPTIONS_INIT(o) ((void)(*(o) = 0))
static NTSTATUS WdfRequestForwardToParentDeviceIoQueue(WDFREQUEST r, WDFQUEUE q, WDF_REQUEST_FORWARD_OPTIONS *o)
{
    (void)o;
    assert(q->count < 16 && !r->done);
    r->waiting = 1;
    q->list[q->count++] = r;
    return STATUS_SUCCESS;
}
static NTSTATUS host_buffer(void *p, size_t have, size_t need, PVOID *out, size_t *got)
{
    if (!p || have < need) return STATUS_BUFFER_TOO_SMALL;
    *out = p;
    if (got) *got = have;
    return STATUS_SUCCESS;
}
#define WdfRequestRetrieveInputBuffer(r, n, p, got) host_buffer((void *)(uintptr_t)(r)->in, (r)->in_bytes, n, p, got)
#define WdfRequestRetrieveOutputBuffer(r, n, p, got) host_buffer((r)->out, (r)->out_bytes, n, p, got)
#define WdfRequestCompleteWithInformation(r, s, n) (assert(!(r)->done), (r)->status = (s), (r)->info = (n), (void)((r)->done = 1))

/* The child list: at most the old and the new one of the same child. */
typedef struct { ULONG Size; } WDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER, *PWDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER;
typedef NTSTATUS EVT_WDF_CHILD_LIST_CREATE_DEVICE(WDFCHILDLIST, PWDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER, PWDFDEVICE_INIT);
typedef struct { ULONG Bytes; EVT_WDF_CHILD_LIST_CREATE_DEVICE *Create; } WDF_CHILD_LIST_CONFIG;
static WDF_CHILD_LIST_CONFIG host_children;
static struct {
    int wanted;     /* a new child is waiting for Windows to ask */
    int here, gone; /* the child that Windows knows, and that it is reported missing */
    UCHAR id[16];
} host_child;
static void host_ask_children(void); /* the test decides when Windows asks */
#define WDF_CHILD_LIST_CONFIG_INIT(c, n, fn) ((c)->Bytes = (n), (c)->Create = (fn))
#define WdfFdoInitSetDefaultChildListConfig(init, c, attrs) ((void)(init), host_children = *(c))
#define WdfFdoGetDefaultChildList(d) 1
#define WDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER_INIT(h, n) (memset(h, 0, n), (h)->Size = (n))
static __attribute__((unused)) NTSTATUS WdfChildListUpdateChildDescriptionAsMissing(WDFCHILDLIST l, PWDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER id)
{
    assert(l == 1 && id->Size == host_children.Bytes);
    if (!host_child.wanted && !host_child.here) return STATUS_NO_SUCH_DEVICE;
    assert(!memcmp(host_child.id, id, id->Size));
    host_child.wanted = 0;
    host_child.gone = host_child.here;
    host_ask_children();
    return STATUS_SUCCESS;
}
static NTSTATUS WdfChildListAddOrUpdateChildDescriptionAsPresent(WDFCHILDLIST l, PWDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER id, PVOID address)
{
    assert(l == 1 && !address && id->Size == host_children.Bytes && id->Size <= sizeof host_child.id);
    if (host_child.wanted || (host_child.here && !host_child.gone)) {
        assert(!memcmp(host_child.id, id, id->Size)); /* two radios */
        return STATUS_OBJECT_NAME_EXISTS;
    }
    memcpy(host_child.id, id, id->Size);
    host_child.wanted = 1;
    host_ask_children();
    return STATUS_SUCCESS;
}
static struct { const WCHAR *device, *hardware, *instance; int forward; } host_pdo;
#define DECLARE_CONST_UNICODE_STRING(name, text) const WCHAR *name = text
#define WdfPdoInitAssignDeviceID(init, s) ((void)(init), host_pdo.device = *(s), STATUS_SUCCESS)
#define WdfPdoInitAddHardwareID(init, s) ((void)(init), host_pdo.hardware = *(s), STATUS_SUCCESS)
#define WdfPdoInitAddCompatibleID(init, s) ((void)(init), (void)(s), STATUS_SUCCESS)
#define WdfPdoInitAssignInstanceID(init, s) ((void)(init), host_pdo.instance = *(s), STATUS_SUCCESS)
#define WdfPdoInitAllowForwardingRequestToParent(init) ((void)(init), (void)(host_pdo.forward = 1))
#undef WdfDeviceCreate
#define WdfDeviceCreate(init, attrs, out) (*(init) == HOST_CHILD ? (*(out) = HOST_CHILD, STATUS_SUCCESS) : \
    (memset(&host_context, 0, sizeof host_context), host_queue_count = 0, *(out) = HOST_HANDLE, STATUS_SUCCESS))

/* Bluetooth */
enum { IOCTL_BTHX_GET_VERSION = 1, IOCTL_BTHX_SET_VERSION, IOCTL_BTHX_QUERY_CAPABILITIES, IOCTL_BTHX_WRITE_HCI, IOCTL_BTHX_READ_HCI };
enum { HciPacketCommand = 1, HciPacketAclData = 2, HciPacketEvent = 4 };
enum { ScoSupportHCI = 1, ScoSupportHCIBypass = 2 };
#define BTHX_DDI_VERSION_1 0x0101
typedef struct { ULONG Version; } BTHX_VERSION, *PBTHX_VERSION;
typedef struct { ULONG MaxAclTransferInSize; int ScoSupport; ULONG MaxScoChannels; BOOLEAN IsDeviceIdleCapable, IsDeviceWakeCapable; } BTHX_CAPABILITIES, *PBTHX_CAPABILITIES;
typedef struct { ULONG DataLen; UCHAR Type; UCHAR Data[1]; } BTHX_HCI_READ_WRITE_CONTEXT, *PBTHX_HCI_READ_WRITE_CONTEXT;
#endif
