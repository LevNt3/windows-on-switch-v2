/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Clean-room WDK KMDF Battery Class (battc.sys) miniport for Switch V2 (Iowa / T210b01).
 * Reads Maxim MAX17050 fuel gauge on I2C1 (0x36).
 */

#include <ntddk.h>
#include <wdf.h>
#include <batclass.h>
#include <spb.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>

#include "Max17050Regs.h"

#define SWBAT_MAX_CONNECTIONS           3u

typedef struct _SWBAT_DEVICE {
    WDFDEVICE       Device;
    PVOID           ClassHandle;
    WDFIOTARGET     GaugeTarget;
    WDFWAITLOCK     ClassLock; /* no IOCTL may be inside battc.sys while it unloads */
    LARGE_INTEGER   ConnIds[SWBAT_MAX_CONNECTIONS];
    ULONG           ConnCount;
    ULONG           BatteryTag;
    u32_t           FullChargeMwh; /* 0 = not known yet, like DesignCapMwh */
    u32_t           DesignCapMwh;
    BOOLEAN         GaugeReady;
} SWBAT_DEVICE, *PSWBAT_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(SWBAT_DEVICE, SwBatGetContext)

DRIVER_INITIALIZE                   DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD           SwBatEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE     SwBatEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE     SwBatEvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY             SwBatEvtD0Entry;
EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT     SwBatEvtSelfManagedIoInit;
EVT_WDF_DEVICE_SELF_MANAGED_IO_CLEANUP  SwBatEvtSelfManagedIoCleanup;
EVT_WDFDEVICE_WDM_IRP_PREPROCESS    SwBatEvtDeviceControlIrp;

BCLASS_QUERY_TAG_CALLBACK SwBatQueryTag;
BCLASS_QUERY_INFORMATION_CALLBACK SwBatQueryInformation;
BCLASS_QUERY_STATUS_CALLBACK SwBatQueryStatus;
BCLASS_SET_STATUS_NOTIFY_CALLBACK SwBatSetStatusNotify;
BCLASS_DISABLE_STATUS_NOTIFY_CALLBACK SwBatDisableStatusNotify;
BCLASS_SET_INFORMATION_CALLBACK SwBatSetInformation;

static NTSTATUS SwBatReadReg16(WDFIOTARGET Target, UCHAR Reg, USHORT *OutVal)
{
    SPB_TRANSFER_LIST_AND_ENTRIES(2) seq;
    WDF_MEMORY_DESCRIPTOR memDesc;
    UCHAR rx[2] = { 0, 0 };
    NTSTATUS status;

    if (Target == NULL) {
        return STATUS_DEVICE_NOT_CONNECTED;
    }

    SPB_TRANSFER_LIST_INIT(&seq.List, 2);
    seq.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, &Reg, sizeof(Reg));
    seq.List.Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, rx, sizeof(rx));

    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&memDesc, &seq, sizeof(seq));
    status = WdfIoTargetSendIoctlSynchronously(Target, NULL, IOCTL_SPB_EXECUTE_SEQUENCE, &memDesc, NULL, NULL, NULL);
    if (NT_SUCCESS(status)) {
        *OutVal = (USHORT)rx[0] | ((USHORT)rx[1] << 8);
    }
    return status;
}

int Max17050Read(void *Ctx, u8_t Reg, u16_t *Value)
{
    return SwBatReadReg16(((PSWBAT_DEVICE)Ctx)->GaugeTarget, Reg, Value);
}

static NTSTATUS SwBatRead(PSWBAT_DEVICE Dev, UCHAR Reg, USHORT *Value)
{
    NTSTATUS status = Max17050ReadRetry(Dev, Reg, Value);
    /* I2C says this when the chip does not answer. For battc.sys it means that the battery was taken out. */
    return status == STATUS_NO_SUCH_DEVICE ? STATUS_IO_DEVICE_ERROR : status;
}

static NTSTATUS OpenResHubTarget(WDFDEVICE Device, LARGE_INTEGER ConnId, WDFIOTARGET *OutTarget)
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
    openParams.CreateDisposition = FILE_OPEN;
    status = WdfIoTargetOpen(target, &openParams);
    if (!NT_SUCCESS(status)) {
        WdfObjectDelete(target);
        return status;
    }
    *OutTarget = target;
    return STATUS_SUCCESS;
}

NTSTATUS SwBatQueryTag(_In_ PVOID Context, _Out_ PULONG BatteryTag)
{
    PSWBAT_DEVICE dev = (PSWBAT_DEVICE)Context;
    if (!dev->GaugeReady) {
        *BatteryTag = BATTERY_TAG_INVALID;
        return STATUS_NO_SUCH_DEVICE;
    }
    *BatteryTag = dev->BatteryTag;
    return STATUS_SUCCESS;
}

NTSTATUS SwBatQueryInformation(
    _In_ PVOID                           Context,
    _In_ ULONG                           BatteryTag,
    _In_ BATTERY_QUERY_INFORMATION_LEVEL Level,
    _In_ LONG                            AtRate,
    _Out_writes_bytes_(BufferLength) PVOID Buffer,
    _In_ ULONG                           BufferLength,
    _Out_ PULONG                         ReturnedLength)
{
    PSWBAT_DEVICE dev = (PSWBAT_DEVICE)Context;
    USHORT raw = 0;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(AtRate);

    *ReturnedLength = 0;
    if (!dev->GaugeReady || BatteryTag != dev->BatteryTag) {
        return STATUS_NO_SUCH_DEVICE;
    }

    switch (Level) {
    case BatteryInformation: {
        BATTERY_INFORMATION info;
        if (BufferLength < sizeof(info)) return STATUS_BUFFER_TOO_SMALL;
        if (dev->DesignCapMwh == 0) Max17050ReadCapacity(dev, MAX17050_REG_DESIGNCAP, &dev->DesignCapMwh);
        if (dev->FullChargeMwh == 0) Max17050ReadCapacity(dev, MAX17050_REG_FULLCAP, &dev->FullChargeMwh);
        RtlZeroMemory(&info, sizeof(info));
        info.Capabilities = BATTERY_SYSTEM_BATTERY;
        info.Technology   = 1;
        RtlCopyMemory(info.Chemistry, "LION", 4);
        info.DesignedCapacity     = Max17050KnownOrUsual(dev->DesignCapMwh);
        info.FullChargedCapacity  = Max17050KnownOrUsual(dev->FullChargeMwh);
        info.DefaultAlert1        = info.DesignedCapacity / 10u; /* 10% */
        info.DefaultAlert2        = info.DesignedCapacity / 20u; /* 5% */
        info.CriticalBias         = 0;
        if (NT_SUCCESS(SwBatRead(dev, MAX17050_REG_CYCLES, &raw))) {
            info.CycleCount = raw;
        }
        RtlCopyMemory(Buffer, &info, sizeof(info));
        *ReturnedLength = sizeof(info);
        return STATUS_SUCCESS;
    }
    case BatteryTemperature: {
        ULONG tenthsK;
        if (BufferLength < sizeof(ULONG)) return STATUS_BUFFER_TOO_SMALL;
        status = SwBatRead(dev, MAX17050_REG_TEMP, &raw);
        if (!NT_SUCCESS(status)) return status;
        tenthsK = (ULONG)Max17050RawToTenthsKelvin((s16_t)raw);
        RtlCopyMemory(Buffer, &tenthsK, sizeof(tenthsK));
        *ReturnedLength = sizeof(tenthsK);
        return STATUS_SUCCESS;
    }
    case BatteryEstimatedTime: {
        ULONG seconds = BATTERY_UNKNOWN_TIME;
        USHORT tte = 0;
        if (BufferLength < sizeof(ULONG)) return STATUS_BUFFER_TOO_SMALL;
        if (NT_SUCCESS(SwBatRead(dev, MAX17050_REG_CURRENT, &raw)) && ((s16_t)raw) < 0 &&
            NT_SUCCESS(SwBatRead(dev, MAX17050_REG_TTE, &tte)) && tte != 0xFFFFu) {
            seconds = ((ULONG)tte * 5625u) / 1000u;
        }
        RtlCopyMemory(Buffer, &seconds, sizeof(seconds));
        *ReturnedLength = sizeof(seconds);
        return STATUS_SUCCESS;
    }
    case BatteryDeviceName: {
        static const WCHAR devName[] = L"HAC-003";
        ULONG bytes = sizeof(devName);
        if (BufferLength < bytes) return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(Buffer, devName, bytes);
        *ReturnedLength = bytes;
        return STATUS_SUCCESS;
    }
    case BatteryManufactureName: {
        static const WCHAR mfgName[] = L"Nintendo";
        ULONG bytes = sizeof(mfgName);
        if (BufferLength < bytes) return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(Buffer, mfgName, bytes);
        *ReturnedLength = bytes;
        return STATUS_SUCCESS;
    }
    case BatteryUniqueID: {
        static const WCHAR uid[] = L"Nintendo-HAC003-IOWA";
        ULONG bytes = sizeof(uid);
        if (BufferLength < bytes) return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(Buffer, uid, bytes);
        *ReturnedLength = bytes;
        return STATUS_SUCCESS;
    }
    default:
        return STATUS_INVALID_DEVICE_REQUEST;
    }
}

NTSTATUS SwBatQueryStatus(_In_ PVOID Context, _In_ ULONG BatteryTag, _Out_ PBATTERY_STATUS StatusOut)
{
    PSWBAT_DEVICE dev = (PSWBAT_DEVICE)Context;
    USHORT rawVcell = 0, rawCap = 0, rawCurr = 0, rawSoc = 0;
    ULONG vcellMv, capMwh;
    LONG currMa, rateMw;
    NTSTATUS status;

    if (!dev->GaugeReady || BatteryTag != dev->BatteryTag) {
        return STATUS_NO_SUCH_DEVICE;
    }

    status = SwBatRead(dev, MAX17050_REG_VCELL, &rawVcell);
    if (!NT_SUCCESS(status)) return status;
    status = SwBatRead(dev, MAX17050_REG_REPCAP, &rawCap);
    if (!NT_SUCCESS(status)) return status;
    status = SwBatRead(dev, MAX17050_REG_CURRENT, &rawCurr);
    if (!NT_SUCCESS(status)) return status;
    /* A failed read must not look like 0 %: Windows shuts down on BATTERY_CRITICAL. */
    status = SwBatRead(dev, MAX17050_REG_REPSOC, &rawSoc);
    if (!NT_SUCCESS(status)) return status;

    vcellMv = Max17050RawToMv(rawVcell);
    capMwh  = Max17050MahToMwh(Max17050RawToMah(rawCap));
    /* The gauge can count slightly more than its own full charge, and Windows would show more than 100 %. */
    capMwh  = min(capMwh, Max17050KnownOrUsual(dev->FullChargeMwh));
    currMa  = Max17050RawToUa((s16_t)rawCurr) / 1000;
    rateMw  = (currMa * (LONG)vcellMv) / 1000;

    RtlZeroMemory(StatusOut, sizeof(*StatusOut));
    StatusOut->Capacity = capMwh;
    StatusOut->Voltage  = vcellMv;
    StatusOut->Rate     = rateMw;

    if (currMa > 5) {
        StatusOut->PowerState = BATTERY_POWER_ON_LINE | BATTERY_CHARGING;
    } else if (currMa < -5) {
        StatusOut->PowerState = BATTERY_DISCHARGING;
        if (Max17050RawSocToPercent(rawSoc) <= 5u) {
            StatusOut->PowerState |= BATTERY_CRITICAL;
        }
    } else {
        StatusOut->PowerState = BATTERY_POWER_ON_LINE;
    }
    return STATUS_SUCCESS;
}

NTSTATUS SwBatSetStatusNotify(_In_ PVOID Context, _In_ ULONG BatteryTag, _In_ PBATTERY_NOTIFY Notify)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(BatteryTag);
    UNREFERENCED_PARAMETER(Notify);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS SwBatDisableStatusNotify(_In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    return STATUS_SUCCESS;
}

NTSTATUS SwBatSetInformation(_In_ PVOID Context, _In_ ULONG BatteryTag, _In_ BATTERY_SET_INFORMATION_LEVEL Level, _In_opt_ PVOID Buffer)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(BatteryTag);
    UNREFERENCED_PARAMETER(Level);
    UNREFERENCED_PARAMETER(Buffer);
    return STATUS_NOT_SUPPORTED;
}

/* battc.sys completes the IRPs it accepts by itself, so they must not become framework requests. */
NTSTATUS SwBatEvtDeviceControlIrp(_In_ WDFDEVICE Device, _Inout_ PIRP Irp)
{
    PSWBAT_DEVICE dev = SwBatGetContext(Device);
    NTSTATUS status = STATUS_NOT_SUPPORTED;

    WdfWaitLockAcquire(dev->ClassLock, NULL);
    if (dev->ClassHandle != NULL) {
        status = BatteryClassIoctl(dev->ClassHandle, Irp);
    }
    WdfWaitLockRelease(dev->ClassLock);

    if (status == STATUS_NOT_SUPPORTED) {
        IoSkipCurrentIrpStackLocation(Irp);
        status = WdfDeviceWdmDispatchPreprocessedIrp(Device, Irp);
    }
    return status;
}

NTSTATUS SwBatEvtPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PSWBAT_DEVICE dev = SwBatGetContext(Device);
    ULONG i, count = WdfCmResourceListGetCount(ResourcesTranslated);
    UNREFERENCED_PARAMETER(ResourcesRaw);

    dev->ConnCount = 0;
    for (i = 0; i < count && dev->ConnCount < SWBAT_MAX_CONNECTIONS; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeConnection &&
            desc->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
            desc->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C) {
            dev->ConnIds[dev->ConnCount].LowPart  = desc->u.Connection.IdLowPart;
            dev->ConnIds[dev->ConnCount].HighPart = desc->u.Connection.IdHighPart;
            dev->ConnCount++;
        }
    }
    if (dev->ConnCount == 0) return STATUS_DEVICE_CONFIGURATION_ERROR;

    /* Connection 0 on _SB.BAT0 is MAX17050 (0x36 on I2C1) */
    return OpenResHubTarget(Device, dev->ConnIds[0], &dev->GaugeTarget);
}

/* Runs after the first D0Entry, so the gauge answers as soon as Windows sees the battery. */
NTSTATUS SwBatEvtSelfManagedIoInit(_In_ WDFDEVICE Device)
{
    PSWBAT_DEVICE dev = SwBatGetContext(Device);
    BATTERY_MINIPORT_INFO_V1_1 minfo;
    NTSTATUS status;

    RtlZeroMemory(&minfo, sizeof(minfo));
    minfo.MajorVersion          = BATTERY_CLASS_MAJOR_VERSION;
    minfo.MinorVersion          = BATTERY_CLASS_MINOR_VERSION_1;
    minfo.Context               = dev;
    minfo.QueryTag              = SwBatQueryTag;
    minfo.QueryInformation      = SwBatQueryInformation;
    minfo.SetInformation        = SwBatSetInformation;
    minfo.QueryStatus           = SwBatQueryStatus;
    minfo.SetStatusNotify       = SwBatSetStatusNotify;
    minfo.DisableStatusNotify   = SwBatDisableStatusNotify;
    minfo.Pdo                   = WdfDeviceWdmGetPhysicalDevice(Device);
    minfo.DeviceName            = NULL;
    minfo.Fdo                   = WdfDeviceWdmGetDeviceObject(Device); /* battc.sys 1.1 crashes without it */

    WdfWaitLockAcquire(dev->ClassLock, NULL);
    status = BatteryClassInitializeDevice((PBATTERY_MINIPORT_INFO)&minfo, &dev->ClassHandle);
    WdfWaitLockRelease(dev->ClassLock);
    return status;
}

VOID SwBatEvtSelfManagedIoCleanup(_In_ WDFDEVICE Device)
{
    PSWBAT_DEVICE dev = SwBatGetContext(Device);

    WdfWaitLockAcquire(dev->ClassLock, NULL);
    if (dev->ClassHandle != NULL) {
        (VOID)BatteryClassUnload(dev->ClassHandle);
        dev->ClassHandle = NULL;
    }
    WdfWaitLockRelease(dev->ClassLock);
}

NTSTATUS SwBatEvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PSWBAT_DEVICE dev = SwBatGetContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (dev->GaugeTarget != NULL) {
        WdfIoTargetClose(dev->GaugeTarget);
        dev->GaugeTarget = NULL;
    }
    dev->GaugeReady = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS SwBatEvtD0Entry(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PSWBAT_DEVICE dev = SwBatGetContext(Device);
    int status;
    UNREFERENCED_PARAMETER(PreviousState);

    status = Max17050Start(dev, &dev->DesignCapMwh, &dev->FullChargeMwh);
    /* After a sleep the battery was already there. An error here would remove it for good, so let the next reads tell. */
    if (status != 0 && !(status < 0 && dev->GaugeReady)) {
        dev->GaugeReady = FALSE;
        return status < 0 ? status : STATUS_DEVICE_DOES_NOT_EXIST;
    }

    dev->BatteryTag = 1u;
    dev->GaugeReady = TRUE;
    if (dev->ClassHandle != NULL) {
        BatteryClassStatusNotify(dev->ClassHandle);
    }
    return STATUS_SUCCESS;
}

NTSTATUS SwBatEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDFDEVICE device;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);

    WdfDeviceInitSetPowerPageable(DeviceInit);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = SwBatEvtPrepareHardware;
    pnpCallbacks.EvtDeviceReleaseHardware = SwBatEvtReleaseHardware;
    pnpCallbacks.EvtDeviceD0Entry         = SwBatEvtD0Entry;
    pnpCallbacks.EvtDeviceSelfManagedIoInit    = SwBatEvtSelfManagedIoInit;
    pnpCallbacks.EvtDeviceSelfManagedIoCleanup = SwBatEvtSelfManagedIoCleanup;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    status = WdfDeviceInitAssignWdmIrpPreprocessCallback(DeviceInit, SwBatEvtDeviceControlIrp,
                                                         IRP_MJ_DEVICE_CONTROL, NULL, 0);
    if (!NT_SUCCESS(status)) return status;

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, SWBAT_DEVICE);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;

    SwBatGetContext(device)->Device = device;

    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = device;
    return WdfWaitLockCreate(&attrs, &SwBatGetContext(device)->ClassLock);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, SwBatEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
