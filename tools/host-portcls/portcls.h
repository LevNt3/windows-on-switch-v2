/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * A pretend PortCls and kernel, just enough to run SwitchAudio.cpp unchanged on this computer. Names and layouts follow the
 * public documentation; nothing here comes from the WDK. It proves the logic of the driver, not how Windows behaves.
 * The test provides the host_*() functions.
 */
#pragma once
#define HOST_PORTCLS
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef void VOID, *PVOID, *HANDLE, **PHANDLE, *PDEVICE_OBJECT;
typedef uint8_t UCHAR, BOOLEAN, KIRQL, u8_t;
typedef uint16_t USHORT, u16_t;
typedef uint32_t ULONG, *PULONG, u32_t, KSPIN_LOCK;
typedef int32_t LONG, NTSTATUS;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef wchar_t WCHAR, *PWSTR;
typedef const wchar_t *PCWSTR;
typedef union { struct { ULONG LowPart; LONG HighPart; }; int64_t QuadPart; } LARGE_INTEGER, PHYSICAL_ADDRESS;
typedef struct { uintptr_t Information; } IO_STATUS_BLOCK;
typedef struct { const WCHAR *Buffer; USHORT Length, MaximumLength; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { int unused; } OBJECT_ATTRIBUTES;
typedef struct { int unused; } MDL, *PMDL;
typedef enum { MmNonCached, MmCached, MmWriteCombined } MEMORY_CACHING_TYPE;
typedef enum { NonPagedPoolNx = 512 } POOL_TYPE;
#define TRUE 1
#define FALSE 0
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_NOT_IMPLEMENTED             ((NTSTATUS)0xC0000002u)
#define STATUS_INSUFFICIENT_RESOURCES      ((NTSTATUS)0xC000009Au)
#define STATUS_DEVICE_NOT_READY            ((NTSTATUS)0xC00000A3u)
#define STATUS_DEVICE_BUSY                 ((NTSTATUS)0x80000011u)
#define STATUS_INVALID_DEVICE_STATE        ((NTSTATUS)0xC0000184u)
#define STATUS_NOT_SUPPORTED               ((NTSTATUS)0xC00000BBu)
#define STATUS_DEVICE_CONFIGURATION_ERROR  ((NTSTATUS)0xC0000182u)
#define STATUS_DEVICE_HARDWARE_ERROR       ((NTSTATUS)0xC0000483u)
#define STATUS_NOINTERFACE                 ((NTSTATUS)0xC00002B9u)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define SIZEOF_ARRAY(a) (sizeof(a) / sizeof((a)[0]))
#define KeInitializeSpinLock(l) (*(l) = 1)          /* 1 = free, 2 = taken; 0 was never set up */
#define KeAcquireSpinLock(l, irql) (assert(*(l) == 1), *(l) = 2, *(irql) = 0)
#define KeReleaseSpinLock(l, irql) (assert(*(l) == 2 && (irql) == 0), *(l) = 1)
LARGE_INTEGER KeQueryPerformanceCounter(LARGE_INTEGER *frequency);
void KeStallExecutionProcessor(ULONG microseconds);
#define PAGE_READONLY 2
#define PAGE_READWRITE 4
#define PAGE_NOCACHE 0x200

/* Registers, memory and the codec */
volatile UCHAR *host_map(ULONGLONG address, size_t bytes);
ULONG host_read(volatile ULONG *address);
void host_write(volatile ULONG *address, ULONG value);
void host_unmap(PVOID address, size_t bytes);
int host_codec(const UCHAR *out, ULONG out_bytes, UCHAR *in); /* 0 = no answer */
#define MmMapIoSpaceEx(pa, bytes, protect) ((PVOID)host_map((ULONGLONG)(pa).QuadPart, bytes))
#define MmUnmapIoSpace(va, bytes) host_unmap(va, bytes)
static inline PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID va) { PHYSICAL_ADDRESS pa; pa.QuadPart = va ? 0x80001000 : 0; return pa; }
#define READ_REGISTER_ULONG(a) host_read(a)
#define WRITE_REGISTER_ULONG(a, v) host_write(a, v)

/* The registry: only what the test build of the driver records */
enum { RTL_REGISTRY_DEVICEMAP = 4, REG_DWORD = 4 };
NTSTATUS RtlWriteRegistryValue(ULONG where, PCWSTR path, PCWSTR name, ULONG type, PVOID data, ULONG bytes);

/* The I2C connection to the codec */
#define RESOURCE_HUB_PATH_CHARS 8
#define DECLARE_UNICODE_STRING_SIZE(name, chars) UNICODE_STRING name = { L"" }
#define RESOURCE_HUB_CREATE_PATH_FROM_ID(path, low, high) ((void)(path), (low) == 7 && (high) == 0 ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED)
#define OBJ_KERNEL_HANDLE 1
#define OBJ_CASE_INSENSITIVE 2
#define InitializeObjectAttributes(o, path, flags, root, security) ((void)(o), (void)(path))
#define GENERIC_READ 1
#define GENERIC_WRITE 2
#define SYNCHRONIZE 4
#define FILE_OPEN 1
#define FILE_NON_DIRECTORY_FILE 1
#define FILE_SYNCHRONOUS_IO_NONALERT 2
static int host_open_handles;
static inline NTSTATUS ZwCreateFile(PHANDLE h, int, OBJECT_ATTRIBUTES *, IO_STATUS_BLOCK *, void *, int, int, int, int, void *, int) {
    *h = &host_open_handles; host_open_handles++; return STATUS_SUCCESS;
}
static inline void ZwClose(HANDLE h) { assert(h == &host_open_handles); host_open_handles--; }
static inline NTSTATUS ZwWriteFile(HANDLE, void *, void *, void *, IO_STATUS_BLOCK *io, const UCHAR *data, ULONG bytes, void *, void *) {
    io->Information = bytes; return host_codec(data, bytes, NULL) ? STATUS_SUCCESS : STATUS_DEVICE_HARDWARE_ERROR;
}
enum { SpbTransferDirectionToDevice, SpbTransferDirectionFromDevice };
typedef struct { UCHAR *Data; ULONG Bytes; } HOST_TRANSFER;
#define SPB_TRANSFER_LIST_AND_ENTRIES(n) struct { struct { HOST_TRANSFER Transfers[n]; } List; }
#define SPB_TRANSFER_LIST_INIT(list, n) ((void)(list))
static inline HOST_TRANSFER SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(int, int, UCHAR *data, ULONG bytes) { HOST_TRANSFER t = { data, bytes }; return t; }
#define IOCTL_SPB_EXECUTE_SEQUENCE 1
static inline NTSTATUS ZwDeviceIoControlFile(HANDLE, void *, void *, void *, IO_STATUS_BLOCK *io, int, void *list, size_t, void *, int) {
    HOST_TRANSFER *t = (HOST_TRANSFER *)list;
    io->Information = t[0].Bytes + t[1].Bytes;
    return host_codec(t[0].Data, t[0].Bytes, t[1].Data) ? STATUS_SUCCESS : STATUS_DEVICE_HARDWARE_ERROR;
}
enum { CmResourceTypeMemory = 3, CmResourceTypeConnection = 132 };
#define CM_RESOURCE_CONNECTION_CLASS_SERIAL 2
#define CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C 1
typedef struct {
    int Type;
    struct { struct { PHYSICAL_ADDRESS Start; ULONG Length; } Memory; struct { int Class, Type; ULONG IdLowPart, IdHighPart; } Connection; } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;

/* Requests from Windows to the device */
enum { IRP_MN_START_DEVICE, IRP_MN_REMOVE_DEVICE = 2, IRP_MN_STOP_DEVICE = 4, IRP_MN_SURPRISE_REMOVAL = 0x17, IRP_MJ_PNP = 0x1B };
typedef struct { UCHAR MinorFunction; } IO_STACK_LOCATION;
typedef struct IRP { IO_STACK_LOCATION Stack; } *PIRP;
#define IoGetCurrentIrpStackLocation(irp) (&(irp)->Stack)
typedef NTSTATUS (*PDRIVER_DISPATCH)(PDEVICE_OBJECT, PIRP);
typedef struct DRIVER_OBJECT { PDRIVER_DISPATCH MajorFunction[IRP_MJ_PNP + 1]; } *PDRIVER_OBJECT;

/* GUIDs are only numbers here */
typedef struct { int id; } GUID;
typedef const GUID &REFIID, &REFCLSID;
#define HOST_GUID(name, number) enum { ID_##name = number }; static const __attribute__((unused)) GUID name = { number };
#define STATICGUIDOF(name) { ID_##name }
#define IsEqualGUIDAligned(a, b) ((a).id == (b).id)
HOST_GUID(IID_IUnknown, 1) HOST_GUID(IID_IMiniport, 2) HOST_GUID(IID_IMiniportWaveRT, 3) HOST_GUID(IID_IMiniportTopology, 4)
HOST_GUID(IID_IMiniportWaveRTStream, 5) HOST_GUID(CLSID_PortWaveRT, 6) HOST_GUID(CLSID_PortTopology, 7)
HOST_GUID(KSCATEGORY_AUDIO, 8) HOST_GUID(KSNODETYPE_SPEAKER, 9) HOST_GUID(KSDATAFORMAT_TYPE_AUDIO, 10) HOST_GUID(KSDATAFORMAT_SUBTYPE_PCM, 11)
HOST_GUID(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX, 12) HOST_GUID(KSDATAFORMAT_SUBTYPE_ANALOG, 13) HOST_GUID(KSDATAFORMAT_SPECIFIER_NONE, 14)

/* What a program uses to play through the driver */
HOST_GUID(KSPROPSETID_Connection, 20) HOST_GUID(KSPROPSETID_Audio, 21) HOST_GUID(KSPROPSETID_RtAudio, 22)
HOST_GUID(KSINTERFACESETID_Standard, 23) HOST_GUID(KSMEDIUMSETID_Standard, 24)
typedef struct { GUID Set; ULONG Id, Flags; } KSPROPERTY, KSIDENTIFIER;
typedef struct { KSIDENTIFIER Interface, Medium; ULONG PinId; HANDLE PinToHandle; struct { ULONG PriorityClass, PrioritySubClass; } Priority; } KSPIN_CONNECT;
enum { KSPROPERTY_CONNECTION_STATE, KSPROPERTY_AUDIO_POSITION = 5, KSPROPERTY_TYPE_GET = 1, KSPROPERTY_TYPE_SET, KSINTERFACE_STANDARD_LOOPED_STREAMING = 1,
    KSMEDIUM_TYPE_ANYINSTANCE = 0, KSPRIORITY_NORMAL = 0x40000000 };
#define KSSTRING_Pin L"{146F1A80-4791-11D0-A5D6-28DB04C10000}"

/* Descriptions of filters and pins */
typedef union { struct { ULONG FormatSize, Flags, SampleSize, Reserved; GUID MajorFormat, SubFormat, Specifier; }; LONGLONG Alignment; } KSDATAFORMAT, KSDATARANGE, *PKSDATAFORMAT, *PKSDATARANGE;
typedef struct { KSDATARANGE DataRange; ULONG MaximumChannels, MinimumBitsPerSample, MaximumBitsPerSample, MinimumSampleFrequency, MaximumSampleFrequency; } KSDATARANGE_AUDIO;
typedef struct __attribute__((packed)) { USHORT wFormatTag, nChannels; ULONG nSamplesPerSec, nAvgBytesPerSec; USHORT nBlockAlign, wBitsPerSample, cbSize; } WAVEFORMATEX, *PWAVEFORMATEX;
typedef struct __attribute__((packed)) { WAVEFORMATEX Format; union { USHORT wValidBitsPerSample; } Samples; ULONG dwChannelMask; GUID SubFormat; } WAVEFORMATEXTENSIBLE, *PWAVEFORMATEXTENSIBLE;
typedef struct { KSDATAFORMAT DataFormat; WAVEFORMATEX WaveFormatEx; } KSDATAFORMAT_WAVEFORMATEX, *PKSDATAFORMAT_WAVEFORMATEX;
enum { WAVE_FORMAT_PCM = 1, WAVE_FORMAT_EXTENSIBLE = 0xFFFE };
enum KSPIN_DATAFLOW { KSPIN_DATAFLOW_IN = 1, KSPIN_DATAFLOW_OUT };
enum KSPIN_COMMUNICATION { KSPIN_COMMUNICATION_NONE, KSPIN_COMMUNICATION_SINK };
enum KSSTATE { KSSTATE_STOP, KSSTATE_ACQUIRE, KSSTATE_PAUSE, KSSTATE_RUN };
typedef struct {
    ULONG InterfacesCount; const void *Interfaces; ULONG MediumsCount; const void *Mediums; ULONG DataRangesCount; PKSDATARANGE *DataRanges;
    KSPIN_DATAFLOW DataFlow; KSPIN_COMMUNICATION Communication; const GUID *Category, *Name; LONGLONG Reserved;
} KSPIN_DESCRIPTOR;
typedef struct { ULONG MaxGlobalInstanceCount, MaxFilterInstanceCount, MinFilterInstanceCount; const void *AutomationTable; KSPIN_DESCRIPTOR KsPinDescriptor; } PCPIN_DESCRIPTOR;
typedef struct { ULONG FromNode, FromNodePin, ToNode, ToNodePin; } PCCONNECTION_DESCRIPTOR;
#define PCFILTER_NODE 0xFFFFFFFFu
typedef struct {
    ULONG Version; const void *AutomationTable; ULONG PinSize, PinCount; const PCPIN_DESCRIPTOR *Pins; ULONG NodeSize, NodeCount; const void *Nodes;
    ULONG ConnectionCount; const PCCONNECTION_DESCRIPTOR *Connections; ULONG CategoryCount; const GUID *Categories;
} PCFILTER_DESCRIPTOR, *PPCFILTER_DESCRIPTOR;
typedef struct { ULONG FifoSize, ChipsetDelay, CodecDelay; } *PKSRTAUDIO_HWLATENCY;
typedef struct { int unused; } *PKSRTAUDIO_HWREGISTER;
typedef struct { ULONGLONG PlayOffset, WriteOffset; } KSAUDIO_POSITION, *PKSAUDIO_POSITION;
enum { Width32Bits = 2, Compatible = 0 };
typedef struct { BOOLEAN Master, ScatterGather, Dma32BitAddresses; int DmaWidth, DmaSpeed; ULONG MaximumLength; } DEVICE_DESCRIPTION, *PDEVICE_DESCRIPTION;

/* Interfaces */
#define STDMETHODIMP NTSTATUS
#define STDMETHODIMP_(type) type
struct IUnknown { virtual NTSTATUS QueryInterface(REFIID, PVOID *) = 0; virtual ULONG AddRef() = 0; virtual ULONG Release() = 0; };
typedef IUnknown *PUNKNOWN;
struct IResourceList : IUnknown { virtual ULONG NumberOfEntries() = 0; virtual PCM_PARTIAL_RESOURCE_DESCRIPTOR FindTranslatedEntry(int type, ULONG index) = 0; };
typedef IResourceList *PRESOURCELIST;
struct IPort : IUnknown { virtual NTSTATUS Init(PDEVICE_OBJECT, PIRP, PUNKNOWN miniport, PUNKNOWN adapter, PRESOURCELIST) = 0; };
typedef IPort *PPORT, *PPORTWAVERT, *PPORTTOPOLOGY;
struct IPortWaveRTStream : IUnknown {
    virtual PMDL AllocateContiguousPagesForMdl(PHYSICAL_ADDRESS, PHYSICAL_ADDRESS, size_t) = 0;
    virtual PVOID MapAllocatedPages(PMDL, MEMORY_CACHING_TYPE) = 0;
    virtual VOID UnmapAllocatedPages(PVOID, PMDL) = 0;
    virtual VOID FreePagesFromMdl(PMDL) = 0;
};
typedef IPortWaveRTStream *PPORTWAVERTSTREAM;
struct IMiniport : IUnknown {
    virtual NTSTATUS GetDescription(PPCFILTER_DESCRIPTOR *) = 0;
    virtual NTSTATUS DataRangeIntersection(ULONG, PKSDATARANGE, PKSDATARANGE, ULONG, PVOID, PULONG) = 0;
};
struct IMiniportTopology : IMiniport { virtual NTSTATUS Init(PUNKNOWN, PRESOURCELIST, PPORTTOPOLOGY) = 0; };
struct IMiniportWaveRTStream : IUnknown {
    virtual NTSTATUS SetFormat(PKSDATAFORMAT) = 0;
    virtual NTSTATUS SetState(KSSTATE) = 0;
    virtual NTSTATUS GetPosition(PKSAUDIO_POSITION) = 0;
    virtual NTSTATUS AllocateAudioBuffer(ULONG, PMDL *, ULONG *, ULONG *, MEMORY_CACHING_TYPE *) = 0;
    virtual VOID FreeAudioBuffer(PMDL, ULONG) = 0;
    virtual VOID GetHWLatency(PKSRTAUDIO_HWLATENCY) = 0;
    virtual NTSTATUS GetPositionRegister(PKSRTAUDIO_HWREGISTER) = 0;
    virtual NTSTATUS GetClockRegister(PKSRTAUDIO_HWREGISTER) = 0;
};
typedef IMiniportWaveRTStream *PMINIPORTWAVERTSTREAM;
struct IMiniportWaveRT : IMiniport {
    virtual NTSTATUS Init(PUNKNOWN, PRESOURCELIST, PPORTWAVERT) = 0;
    virtual NTSTATUS NewStream(PMINIPORTWAVERTSTREAM *, PPORTWAVERTSTREAM, ULONG, BOOLEAN, PKSDATAFORMAT) = 0;
    virtual NTSTATUS GetDeviceDescription(PDEVICE_DESCRIPTION) = 0;
};
typedef IMiniportWaveRT *PMINIPORTWAVERT;
typedef IMiniportTopology *PMINIPORTTOPOLOGY;

/* Objects with a reference count. host_objects: how many exist */
static int host_objects;
struct CUnknown {
    LONG References;
    CUnknown(PUNKNOWN outer) : References(0) { assert(outer == NULL); host_objects++; }
    virtual ~CUnknown() { assert(References == 0); host_objects--; }
};
#define DECLARE_STD_UNKNOWN() \
    NTSTATUS NonDelegatingQueryInterface(REFIID, PVOID *); \
    NTSTATUS QueryInterface(REFIID i, PVOID *o) override { return NonDelegatingQueryInterface(i, o); } \
    ULONG AddRef() override { return (ULONG)++References; } \
    ULONG Release() override { assert(References > 0); ULONG left = (ULONG)--References; if (left == 0) delete this; return left; }
bool host_fails(); /* called at every step that Windows may refuse */
inline void *operator new(size_t bytes, POOL_TYPE, ULONG) noexcept { return host_fails() ? NULL : malloc(bytes); }
inline void operator delete(void *p) noexcept { free(p); }
inline void operator delete(void *p, size_t) noexcept { free(p); }

NTSTATUS PcNewPort(PPORT *port, REFCLSID type);
NTSTATUS PcRegisterSubdevice(PDEVICE_OBJECT, PWSTR name, PUNKNOWN port);
NTSTATUS PcRegisterPhysicalConnection(PDEVICE_OBJECT, PUNKNOWN from, ULONG from_pin, PUNKNOWN to, ULONG to_pin);
typedef NTSTATUS (*PCPFNSTARTDEVICE)(PDEVICE_OBJECT, PIRP, PRESOURCELIST);
typedef NTSTATUS (*PDRIVER_ADD_DEVICE)(PDRIVER_OBJECT, PDEVICE_OBJECT);
NTSTATUS PcAddAdapterDevice(PDRIVER_OBJECT, PDEVICE_OBJECT, PCPFNSTARTDEVICE, ULONG max_objects, ULONG);
NTSTATUS PcInitializeAdapterDriver(PDRIVER_OBJECT, PUNICODE_STRING, PDRIVER_ADD_DEVICE);
