/* SPDX-License-Identifier: MIT */
// Test tool: puts test output and the drivers behind a Windows crash into the RAM log that the
// unattended-test firmware saves on restart. It writes only to that reserved RAM.
// Build with drivers-iowa/build_drivers_linux.sh IowaCrashLog, start it with "log start" (log.c).
#include <ntddk.h>
#include "crash-log.h"
#ifdef IOWA_SENSOR_LOG
typedef struct { volatile UCHAR *Regs; } TEGRA_I2C_CONTROLLER, *PTEGRA_I2C_CONTROLLER;
#include "../../drivers-iowa/TegraI2cSpb/TegraI2cXfer.h"
#include "sensor-log.h"
#endif

// Keep in step with test_capture.c and PortCapture.c of the test firmware.
#define SHARED        0xF6600000ull
#define SH_STATE      0x00
#define SH_LOG_BYTES  0x14
#define SH_LOG        0x10000
#define STATE_READY   0x4452584Eu // "NXRD"
#define MAX_FRAMES    200

DRIVER_INITIALIZE DriverEntry;
NTKERNELAPI extern ULONG_PTR KiBugCheckData[5];
NTSYSAPI NTSTATUS NTAPI ZwQuerySystemInformation(ULONG Class, PVOID Buffer, ULONG Length, PULONG Needed);

// SystemModuleInformation
typedef struct {
    ULONG Count;
    struct {
        PVOID Section, MappedBase, ImageBase;
        ULONG ImageSize, Flags;
        USHORT LoadOrder, InitOrder, LoadCount, NameOffset;
        CHAR Path[256];
    } Modules[1];
} MODULE_LIST;

static CRASH_LOG Log;
static CRASH_MODULE Modules[CRASH_MODULES];
static volatile LONG ModuleCount;
static KSPIN_LOCK LogLock;
static KBUGCHECK_CALLBACK_RECORD CrashRecord;
static UCHAR CrashBuffer[8];

static int Known(void)
{
    LONG count = ModuleCount;
    return count < CRASH_MODULES ? count : CRASH_MODULES;
}

// Every kernel address on the stack that lies in a driver: a superset of the call stack, newest first.
static VOID OnCrash(PVOID Buffer, ULONG Length)
{
    ULONG_PTR low, high, at = (ULONG_PTR)&low & ~(ULONG_PTR)7;
    int i, frames = 0;
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(Length);

    Log.Limit = CRASH_LOG_MAX;
    CrashLogText(&Log, "\n*** WINDOWS CRASH");
    for (i = 0; i < 5; i++) {
        CrashLogText(&Log, " ");
        CrashLogHex(&Log, KiBugCheckData[i]);
        (void)CrashLogAddress(&Log, Modules, Known(), KiBugCheckData[i]);
    }
    IoGetStackLimits(&low, &high);
    if (at < low || at >= high) high = at + 0x6000;
    for (; at < high && frames < MAX_FRAMES; at += sizeof(ULONG_PTR)) {
        unsigned int before = *Log.Bytes;
        if (!MmIsAddressValid((PVOID)at)) break;
        CrashLogText(&Log, "\n ");
        if (CrashLogAddress(&Log, Modules, Known(), *(ULONG_PTR *)at)) frames++;
        else *Log.Bytes = before;
    }
    CrashLogText(&Log, "\n*** END\n");
    KeMemoryBarrier();
}

static VOID AddModule(ULONG_PTR Base, ULONG Size, const char *Path, ULONG Length)
{
    LONG i = InterlockedIncrement(&ModuleCount) - 1;
    if (i < CRASH_MODULES) CrashModuleSet(&Modules[i], Base, Size, Path, Length);
}

static VOID OnImage(PUNICODE_STRING Path, HANDLE Process, PIMAGE_INFO Image)
{
    char path[64];
    USHORT i, length = Path ? Path->Length / sizeof(WCHAR) : 0, skip = length > sizeof(path) ? length - sizeof(path) : 0;
    UNREFERENCED_PARAMETER(Process);
    if (!Image->SystemModeImage) return;
    for (i = skip; i < length; i++) path[i - skip] = (char)Path->Buffer[i];
    AddModule((ULONG_PTR)Image->ImageBase, (ULONG)Image->ImageSize, path, length - skip);
}

static VOID AddLoadedModules(void)
{
    MODULE_LIST *list;
    ULONG bytes = 0, i;

    (void)ZwQuerySystemInformation(11, NULL, 0, &bytes);
    bytes += 4096; /* a driver may load in between */
    list = ExAllocatePool2(POOL_FLAG_NON_PAGED, bytes, 'awoI');
    if (list == NULL) return;
    if (NT_SUCCESS(ZwQuerySystemInformation(11, list, bytes, &bytes))) {
        for (i = 0; i < list->Count; i++) {
            AddModule((ULONG_PTR)list->Modules[i].ImageBase, list->Modules[i].ImageSize,
                      list->Modules[i].Path, sizeof(list->Modules[i].Path));
        }
    }
    ExFreePoolWithTag(list, 'awoI');
}

#ifdef IOWA_SENSOR_LOG
// Each part is written to a small buffer first, because "command | log" uses the RAM log too.
static VOID Flush(CRASH_LOG *Part)
{
    KIRQL irql;
    KeAcquireSpinLock(&LogLock, &irql);
    CrashLogBytes(&Log, (const char *)Part->Text, *Part->Bytes);
    KeReleaseSpinLock(&LogLock, irql);
    *Part->Bytes = 0;
}

static ULONGLONG Now(void)
{
    return (ULONGLONG)_ReadStatusReg(ARM64_CNTVCT);
}

// Same start as TegraI2cSpb. A controller without a clock would hang the CPU, so check that first.
static BOOLEAN OpenBus(PUCHAR Car, ULONG Word, ULONG Bit, ULONG Physical, TEGRA_I2C_CONTROLLER *Bus)
{
    PHYSICAL_ADDRESS address;
    if ((READ_REGISTER_ULONG((PULONG)(Car + 0x10 + Word)) & Bit) == 0 ||
        (READ_REGISTER_ULONG((PULONG)(Car + 0x04 + Word)) & Bit) != 0) return FALSE;
    address.QuadPart = Physical;
    Bus->Regs = MmMapIoSpaceEx(address, TEGRA_I2C_MMIO_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    if (Bus->Regs == NULL) return FALSE;
    RegWrite(Bus, TEGRA_I2C_INT_MASK, 0);
    TegraI2cFlushFifos(Bus);
    (VOID)TegraI2cWaitConfigLoad(Bus);
    RegWrite(Bus, TEGRA_I2C_INT_STATUS, RegRead(Bus, TEGRA_I2C_INT_STATUS));
    return TRUE;
}

static VOID SensorThread(PVOID Context)
{
    static UCHAR text[1024];
    static volatile unsigned int bytes;
    CRASH_LOG part = { text, &bytes, sizeof(text) };
    TEGRA_I2C_CONTROLLER i2c1, i2c5;
    SENSOR_SETTING settings[4];
    PHYSICAL_ADDRESS address;
    LARGE_INTEGER wait;
    ULONGLONG end = SensorEnd(Now());
    PUCHAR car;
    UNREFERENCED_PARAMETER(Context);

    address.QuadPart = 0x60006000;
    car = MmMapIoSpaceEx(address, 0x1000, PAGE_READONLY | PAGE_NOCACHE);
    if (car == NULL) return;
    SensorTime(&part, Now());
    CrashLogText(&part, "sensor log starts\n");
    if (OpenBus(car, 0, I2C1_CAR_BIT, TEGRA_I2C1_PHYS_BASE, &i2c1)) {
        if (!SensorStart(&part, &i2c1, settings)) i2c1.Regs = NULL;
    } else {
        i2c1.Regs = NULL;
        CrashLogText(&part, "I2C1 has no clock\n");
    }
    Flush(&part);
    if (OpenBus(car, 4, I2C5_CAR_BIT, TEGRA_I2C5_PHYS_BASE, &i2c5)) SensorPowerChip(&part, &i2c5);
    else CrashLogText(&part, "I2C5 has no clock\n");
    Flush(&part);
    if (i2c1.Regs == NULL) return;

    wait.QuadPart = -2 * 10000000ll;
    for (;;) {
        KeDelayExecutionThread(KernelMode, FALSE, &wait);
        if (Now() >= end) break;
        SensorTime(&part, Now());
        SensorSample(&part, &i2c1);
        Flush(&part);
    }
    SensorTime(&part, Now());
    SensorRestore(&part, &i2c1, settings);
    Flush(&part);
}
#endif

static NTSTATUS OnIrp(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
    KIRQL irql;
    UNREFERENCED_PARAMETER(Device);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    if (stack->MajorFunction == IRP_MJ_WRITE) {
        KeAcquireSpinLock(&LogLock, &irql);
        CrashLogBytes(&Log, Irp->AssociatedIrp.SystemBuffer, stack->Parameters.Write.Length);
        KeReleaseSpinLock(&LogLock, irql);
        Irp->IoStatus.Information = stack->Parameters.Write.Length;
    }
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT Driver, _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING name, link;
    PHYSICAL_ADDRESS shared;
    PDEVICE_OBJECT device;
    PUCHAR map;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(RegistryPath);

    RtlInitUnicodeString(&name, L"\\Device\\IowaLog");
    RtlInitUnicodeString(&link, L"\\DosDevices\\IowaLog");
    shared.QuadPart = SHARED;
    map = MmMapIoSpaceEx(shared, SH_LOG + CRASH_LOG_MAX, PAGE_READWRITE | PAGE_NOCACHE);
    if (map == NULL) return STATUS_INSUFFICIENT_RESOURCES;
    /* Any other firmware uses this memory for something else. */
    if (READ_REGISTER_ULONG((PULONG)(map + SH_STATE)) != STATE_READY) {
        MmUnmapIoSpace(map, SH_LOG + CRASH_LOG_MAX);
        return STATUS_NOT_SUPPORTED;
    }
    Log.Text  = map + SH_LOG;
    Log.Bytes = (volatile unsigned int *)(map + SH_LOG_BYTES);
    Log.Limit = CRASH_LOG_MAX - CRASH_LOG_SPARE;
    KeInitializeSpinLock(&LogLock);

    status = IoCreateDevice(Driver, 0, &name, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &device);
    if (!NT_SUCCESS(status)) goto Unmap;
    device->Flags |= DO_BUFFERED_IO;
    status = IoCreateSymbolicLink(&link, &name);
    if (!NT_SUCCESS(status)) goto Delete;
    /* Without the image list a crash still logs its code, so go on. The driver cannot be unloaded. */
    AddLoadedModules();
    (void)PsSetLoadImageNotifyRoutine(OnImage);
    KeInitializeCallbackRecord(&CrashRecord);
    (void)KeRegisterBugCheckCallback(&CrashRecord, OnCrash, CrashBuffer, sizeof(CrashBuffer), (PUCHAR)"IowaLog");
    Driver->MajorFunction[IRP_MJ_CREATE] = Driver->MajorFunction[IRP_MJ_CLOSE] =
        Driver->MajorFunction[IRP_MJ_WRITE] = OnIrp;
#ifdef IOWA_SENSOR_LOG
    {
        HANDLE thread;
        if (NT_SUCCESS(PsCreateSystemThread(&thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, SensorThread, NULL))) ZwClose(thread);
    }
#endif
    return STATUS_SUCCESS;

Delete:
    IoDeleteDevice(device);
Unmap:
    MmUnmapIoSpace(map, SH_LOG + CRASH_LOG_MAX);
    return status;
}
