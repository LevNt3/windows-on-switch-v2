/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Clean-room WDK KMDF fan driver for Switch V2 (Iowa / T210b01): TMP451 on I2C1 and PWM1.
 * The fan itself is switched on by the firmware (FanDxe). Firmware without fan support gives this driver
 * no PWM register, and then it only measures.
 */

#include <ntddk.h>
#include <wdf.h>
#include <spb.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>

#include "FanControl.h"

#define FAN_POLL_MS         2000
#define FAN_I2C_TIMEOUT_MS  500
#define FAN_KEY             L"IowaFan"  /* HKLM\HARDWARE\DEVICEMAP\IowaFan, kept in memory only */

typedef struct _FAN_DEVICE {
    WDFIOTARGET     Sensor;
    WDFTIMER        PollTimer;
    volatile ULONG *Pwm;            /* NULL: measure only */
    BOOLEAN         Polling;
    WDFINTERRUPT    Tach;
    volatile LONG   Edges;
    ULONGLONG       Started;
    BOOLEAN         FirstSample;
    FAN_STATE       State;
} FAN_DEVICE, *PFAN_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(FAN_DEVICE, FanGetContext)

DRIVER_INITIALIZE                   DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD           FanEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE     FanEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE     FanEvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY             FanEvtD0Entry;
EVT_WDF_DEVICE_D0_EXIT              FanEvtD0Exit;
EVT_WDF_TIMER                       FanEvtTimer;

int FanSensorRead(void *Ctx, u8_t Reg, u8_t *Value)
{
    PFAN_DEVICE Dev = Ctx;
    SPB_TRANSFER_LIST_AND_ENTRIES(2) seq;
    WDF_MEMORY_DESCRIPTOR desc;
    WDF_REQUEST_SEND_OPTIONS opts;

    SPB_TRANSFER_LIST_INIT(&seq.List, 2);
    seq.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, &Reg, 1);
    seq.List.Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, Value, 1);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &seq, sizeof(seq));
    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opts, WDF_REL_TIMEOUT_IN_MS(FAN_I2C_TIMEOUT_MS));
    return NT_SUCCESS(WdfIoTargetSendIoctlSynchronously(Dev->Sensor, NULL, IOCTL_SPB_EXECUTE_SEQUENCE, &desc, NULL,
                                                        &opts, NULL));
}

int FanSensorWrite(void *Ctx, u8_t Reg, u8_t Value)
{
    PFAN_DEVICE Dev = Ctx;
    UCHAR data[2] = { Reg, Value };
    WDF_MEMORY_DESCRIPTOR desc;
    WDF_REQUEST_SEND_OPTIONS opts;

    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, data, sizeof(data));
    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opts, WDF_REL_TIMEOUT_IN_MS(FAN_I2C_TIMEOUT_MS));
    return NT_SUCCESS(WdfIoTargetSendWriteSynchronously(Dev->Sensor, NULL, &desc, NULL, &opts, NULL));
}

static VOID FanSetDuty(PFAN_DEVICE Dev, UCHAR Duty)
{
    if (Dev->Pwm != NULL) WRITE_REGISTER_ULONG((PULONG)Dev->Pwm, FanPwmValue(Duty));
}

static VOID FanPublish(PCWSTR Name, ULONG Value)
{
    (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, FAN_KEY, Name, REG_DWORD, &Value, sizeof(Value));
}

static EVT_WDF_INTERRUPT_ISR FanTachEdge;
static BOOLEAN FanTachEdge(WDFINTERRUPT Interrupt, ULONG MessageID)
{
    UNREFERENCED_PARAMETER(MessageID);
    InterlockedIncrement(&FanGetContext(WdfInterruptGetDevice(Interrupt))->Edges);
    return TRUE;
}

VOID FanEvtTimer(_In_ WDFTIMER Timer)
{
    PFAN_DEVICE Dev = FanGetContext(WdfTimerGetParentObject(Timer));
    UCHAR soc, board;

    ULONG rpm = 0;
    if (Dev->Tach) {
        ULONG edges = (ULONG)InterlockedExchange(&Dev->Edges, 0);
        ULONGLONG now = KeQueryInterruptTime();
        rpm = FanRpm(edges, (ULONG)((now - Dev->Started) / 10000));
        Dev->Started = now;
        FanPublish(L"RPM", rpm);
    }
    UCHAR requested = Dev->State.Duty;
    UCHAR duty = FanPoll(Dev, &Dev->State, &soc, &board);
#ifdef IOWA_RAIL_TEST
    /* A stopped fan would not show whether the Joy-Con rails pull its supply down. Never slower than normal. */
    if (duty < FAN_DUTY_UNWATCHED) duty = FAN_DUTY_UNWATCHED;
#endif
    FanSetDuty(Dev, duty);
    if (Dev->FirstSample) {
        /* Preserve the fixed-duty interval even when the first cool reading stops the fan. */
        static const WCHAR missing[] = L"not measured";
        FanPublish(L"StartupDuty", Dev->Pwm ? requested : 0);
        FanPublish(L"StartupSocC", soc);
        if (rpm && Dev->Pwm) FanPublish(L"StartupRPM", rpm);
        else (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, FAN_KEY, L"StartupRPM",
                                         REG_SZ, (PVOID)missing, sizeof(missing));
        Dev->FirstSample = FALSE;
    }

    FanPublish(L"SocC", soc);
    FanPublish(L"BoardC", board);
    FanPublish(L"Duty", Dev->Pwm != NULL ? duty : 0);

    if (Dev->Polling) WdfTimerStart(Timer, WDF_REL_TIMEOUT_IN_MS(FAN_POLL_MS));
}

NTSTATUS FanEvtPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PFAN_DEVICE Dev = FanGetContext(Device);
    ULONG i, count = WdfCmResourceListGetCount(ResourcesTranslated);

    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeInterrupt) {
            WDF_INTERRUPT_CONFIG config;
            WDF_INTERRUPT_CONFIG_INIT(&config, FanTachEdge, NULL);
            config.InterruptRaw = WdfCmResourceListGetDescriptor(ResourcesRaw, i);
            config.InterruptTranslated = desc;
            NTSTATUS status = WdfInterruptCreate(Device, &config, WDF_NO_OBJECT_ATTRIBUTES, &Dev->Tach);
            if (!NT_SUCCESS(status)) return status;
        } else if (desc->Type == CmResourceTypeMemory && Dev->Pwm == NULL && desc->u.Memory.Length == sizeof(ULONG)) {
            Dev->Pwm = MmMapIoSpaceEx(desc->u.Memory.Start, sizeof(ULONG), PAGE_READWRITE | PAGE_NOCACHE);
            if (Dev->Pwm == NULL) return STATUS_INSUFFICIENT_RESOURCES;
        } else if (desc->Type == CmResourceTypeConnection && Dev->Sensor == NULL &&
                   desc->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
                   desc->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C) {
            WDF_IO_TARGET_OPEN_PARAMS openParams;
            WDF_OBJECT_ATTRIBUTES attrs;
            DECLARE_UNICODE_STRING_SIZE(path, RESOURCE_HUB_PATH_CHARS);
            NTSTATUS status = RESOURCE_HUB_CREATE_PATH_FROM_ID(&path, desc->u.Connection.IdLowPart,
                                                               desc->u.Connection.IdHighPart);
            if (!NT_SUCCESS(status)) return status;
            WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
            attrs.ParentObject = Device;
            status = WdfIoTargetCreate(Device, &attrs, &Dev->Sensor);
            if (!NT_SUCCESS(status)) return status;
            WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&openParams, &path, GENERIC_READ | GENERIC_WRITE);
            openParams.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE; /* the thermal zone reads the sensor too */
            openParams.CreateDisposition = FILE_OPEN;
            status = WdfIoTargetOpen(Dev->Sensor, &openParams);
            if (!NT_SUCCESS(status)) return status;
        }
    }
    return Dev->Sensor != NULL ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

NTSTATUS FanEvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PFAN_DEVICE Dev = FanGetContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (Dev->Tach != NULL) WdfObjectDelete(Dev->Tach);
    Dev->Tach = NULL;
    if (Dev->Sensor != NULL) WdfObjectDelete(Dev->Sensor); /* closes it too */
    if (Dev->Pwm != NULL) MmUnmapIoSpace((PVOID)Dev->Pwm, sizeof(ULONG));
    Dev->Sensor = NULL;
    Dev->Pwm = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS FanEvtD0Entry(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PFAN_DEVICE Dev = FanGetContext(Device);
    UNREFERENCED_PARAMETER(PreviousState);
    /* Until the first measurement. A broken sensor does not stop the start: the fan must run then. */
    Dev->State.Duty = FAN_DUTY_UNWATCHED;
    Dev->State.Failures = 0;
    FanSetDuty(Dev, Dev->State.Duty);
    Dev->State.Ready = (UCHAR)FanSensorSetup(Dev);
    Dev->FirstSample = TRUE;
    InterlockedExchange(&Dev->Edges, 0);
    Dev->Started = KeQueryInterruptTime();
    Dev->Polling = TRUE;
    WdfTimerStart(Dev->PollTimer, WDF_REL_TIMEOUT_IN_MS(FAN_POLL_MS));
    return STATUS_SUCCESS;
}

NTSTATUS FanEvtD0Exit(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PFAN_DEVICE Dev = FanGetContext(Device);
    Dev->Polling = FALSE;
    WdfTimerStop(Dev->PollTimer, TRUE);
    WdfTimerStop(Dev->PollTimer, TRUE); /* the callback that the first call waited for may have started it again */
    /* Off only for sleep. If the driver is removed, Windows keeps running and nothing watches the heat. */
    FanSetDuty(Dev, TargetState == WdfPowerDeviceD3Final ? FAN_DUTY_UNWATCHED : 0);
    return STATUS_SUCCESS;
}

NTSTATUS FanEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_TIMER_CONFIG timerCfg;
    WDFDEVICE device;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);

    WdfDeviceInitSetPowerPageable(DeviceInit);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = FanEvtPrepareHardware;
    pnpCallbacks.EvtDeviceReleaseHardware = FanEvtReleaseHardware;
    pnpCallbacks.EvtDeviceD0Entry         = FanEvtD0Entry;
    pnpCallbacks.EvtDeviceD0Exit          = FanEvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, FAN_DEVICE);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;
    (VOID)RtlCreateRegistryKey(RTL_REGISTRY_DEVICEMAP, FAN_KEY);

    /* The framework does not allow a period on a PASSIVE_LEVEL timer, so the callback restarts it. */
    WDF_TIMER_CONFIG_INIT(&timerCfg, FanEvtTimer);
    timerCfg.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = device;
    attrs.ExecutionLevel = WdfExecutionLevelPassive;
    return WdfTimerCreate(&timerCfg, &attrs, &FanGetContext(device)->PollTimer);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, FanEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
