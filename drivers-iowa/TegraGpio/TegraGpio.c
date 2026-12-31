/* SPDX-License-Identifier: GPL-2.0-only
 * TegraGpio.c - GpioClx driver for the Tegra210b01 GPIO controller (Iowa).
 * It refuses every pin that is not listed in TegraGpioHw.h. */
#include <ntddk.h>
#include <wdf.h>
#include <gpioclx.h>
#include "TegraGpioHw.h"

typedef struct _TEGRA_GPIO_CONTEXT {
    PVOID Regs;
    SIZE_T Length;
} TEGRA_GPIO_CONTEXT, *PTEGRA_GPIO_CONTEXT;

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_DEVICE_ADD GpioEvtDeviceAdd;
static EVT_WDF_DRIVER_UNLOAD GpioEvtUnload;

u32_t TegraGpioRd(void *Regs, u32_t Offset)
{
    return READ_REGISTER_ULONG((PULONG)((PUCHAR)Regs + Offset));
}

void TegraGpioWr(void *Regs, u32_t Offset, u32_t Value)
{
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)Regs + Offset), Value);
}

static NTSTATUS GpioPrepare(WDFDEVICE Device, PVOID Context, WDFCMRESLIST Raw, WDFCMRESLIST Translated)
{
    PTEGRA_GPIO_CONTEXT gpio = Context;

    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Raw);
    for (ULONG i = 0; i < WdfCmResourceListGetCount(Translated); i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR res = WdfCmResourceListGetDescriptor(Translated, i);
        if (res->Type != CmResourceTypeMemory || res->u.Memory.Length < TEGRA_GPIO_MMIO_SIZE) continue;
        gpio->Length = res->u.Memory.Length;
        gpio->Regs = MmMapIoSpaceEx(res->u.Memory.Start, gpio->Length, PAGE_READWRITE | PAGE_NOCACHE);
        return gpio->Regs ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
    }
    return STATUS_DEVICE_CONFIGURATION_ERROR;
}

static NTSTATUS GpioRelease(WDFDEVICE Device, PVOID Context)
{
    PTEGRA_GPIO_CONTEXT gpio = Context;

    UNREFERENCED_PARAMETER(Device);
    if (gpio->Regs) MmUnmapIoSpace(gpio->Regs, gpio->Length);
    gpio->Regs = NULL;
    return STATUS_SUCCESS;
}

static NTSTATUS GpioStart(PVOID Context, BOOLEAN RestoreContext, WDF_POWER_DEVICE_STATE PreviousState)
{
    PTEGRA_GPIO_CONTEXT gpio = Context;

    UNREFERENCED_PARAMETER(PreviousState);
    /* The registers keep their values while Windows runs, so there is nothing to restore. */
    if (RestoreContext) return STATUS_SUCCESS;
    /* An interrupt that the firmware left on would fire forever, because no driver answers it. */
    for (u32_t bank = 0; bank < TEGRA_GPIO_BANKS; bank++) {
        TegraGpioWriteMasked(gpio->Regs, bank, GPIO_INT_ENB, ~0u, 0);
        TegraGpioClearInterrupts(gpio->Regs, bank, ~0u);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS GpioStop(PVOID Context, BOOLEAN SaveContext, WDF_POWER_DEVICE_STATE TargetState)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(SaveContext);
    UNREFERENCED_PARAMETER(TargetState);
    return STATUS_SUCCESS;
}

static NTSTATUS GpioQueryInfo(PVOID Context, PCLIENT_CONTROLLER_BASIC_INFORMATION Info)
{
    UNREFERENCED_PARAMETER(Context);
    RtlZeroMemory(Info, sizeof(*Info));
    Info->Version = GPIO_CONTROLLER_BASIC_INFORMATION_VERSION;
    Info->Size = sizeof(*Info);
    Info->TotalPins = TEGRA_GPIO_BANKS * TEGRA_GPIO_PINS_PER_BANK;
    Info->NumberOfPinsPerBank = TEGRA_GPIO_PINS_PER_BANK;
    Info->Flags.MemoryMappedController = 1;
    Info->Flags.FormatIoRequestsAsMasks = 1;
    /* The hardware debounce time is shared by 8 pins, so let GpioClx do it. */
    Info->Flags.EmulateDebouncing = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS GpioEnableInterrupt(PVOID Context, PGPIO_ENABLE_INTERRUPT_PARAMETERS P)
{
    PTEGRA_GPIO_CONTEXT gpio = Context;

    if (P->Polarity != InterruptActiveHigh && P->Polarity != InterruptActiveLow && P->Polarity != InterruptActiveBoth)
        return STATUS_NOT_SUPPORTED;
    /* GpioClx runs the passive callbacks of a bank one at a time, and only this one changes INT_LVL. */
    return TegraGpioEnableInterrupt(gpio->Regs, P->BankId, P->PinNumber, P->InterruptMode == Latched,
                                    P->Polarity == InterruptActiveHigh, P->Polarity == InterruptActiveBoth)
               ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
}

/* INT_ENB is both the enable and the mask register. Pins that are not listed are never enabled. */
static void GpioSetInterrupts(PTEGRA_GPIO_CONTEXT Gpio, BANK_ID Bank, ULONG64 Pins, u32_t Value)
{
    TegraGpioWriteMasked(Gpio->Regs, Bank, GPIO_INT_ENB, (u32_t)Pins & TegraGpioAllowed(Bank, GPIO_USE_IN), Value);
}

static NTSTATUS GpioDisableInterrupt(PVOID Context, PGPIO_DISABLE_INTERRUPT_PARAMETERS P)
{
    GpioSetInterrupts(Context, P->BankId, 1ull << P->PinNumber, 0);
    return STATUS_SUCCESS;
}

static NTSTATUS GpioMaskInterrupts(PVOID Context, PGPIO_MASK_INTERRUPT_PARAMETERS P)
{
    GpioSetInterrupts(Context, P->BankId, P->PinMask, 0);
    P->FailedMask = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS GpioUnmaskInterrupt(PVOID Context, PGPIO_ENABLE_INTERRUPT_PARAMETERS P)
{
    GpioSetInterrupts(Context, P->BankId, 1ull << P->PinNumber, ~0u);
    return STATUS_SUCCESS;
}

static NTSTATUS GpioQueryActive(PVOID Context, PGPIO_QUERY_ACTIVE_INTERRUPTS_PARAMETERS P)
{
    PTEGRA_GPIO_CONTEXT gpio = Context;

    P->ActiveMask = TegraGpioReadBank(gpio->Regs, P->BankId, GPIO_INT_STA) &
                    TegraGpioReadBank(gpio->Regs, P->BankId, GPIO_INT_ENB) & P->EnabledMask;
    return STATUS_SUCCESS;
}

static NTSTATUS GpioQueryEnabled(PVOID Context, PGPIO_QUERY_ENABLED_INTERRUPTS_PARAMETERS P)
{
    PTEGRA_GPIO_CONTEXT gpio = Context;

    P->EnabledMask = TegraGpioReadBank(gpio->Regs, P->BankId, GPIO_INT_ENB);
    return STATUS_SUCCESS;
}

static NTSTATUS GpioClearActive(PVOID Context, PGPIO_CLEAR_ACTIVE_INTERRUPTS_PARAMETERS P)
{
    PTEGRA_GPIO_CONTEXT gpio = Context;

    TegraGpioClearInterrupts(gpio->Regs, P->BankId, (u32_t)P->ClearActiveMask);
    P->FailedClearMask = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS GpioConnectPins(PVOID Context, PGPIO_CONNECT_IO_PINS_PARAMETERS P)
{
    PTEGRA_GPIO_CONTEXT gpio = Context;
    u32_t pins = 0;

    if (P->ConnectMode != ConnectModeInput && P->ConnectMode != ConnectModeOutput) return STATUS_NOT_SUPPORTED;
    for (USHORT i = 0; i < P->PinCount; i++) {
        if (P->PinNumberTable[i] >= TEGRA_GPIO_PINS_PER_BANK) return STATUS_INVALID_PARAMETER;
        pins |= 1u << P->PinNumberTable[i];
    }
    return TegraGpioConnect(gpio->Regs, P->BankId, pins, P->ConnectMode == ConnectModeOutput)
               ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
}

/* Pins stay as they are: turning an output off here would cut a regulator that something else still uses. */
static NTSTATUS GpioDisconnectPins(PVOID Context, PGPIO_DISCONNECT_IO_PINS_PARAMETERS P)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(P);
    return STATUS_SUCCESS;
}

static NTSTATUS GpioReadPins(PVOID Context, PGPIO_READ_PINS_MASK_PARAMETERS P)
{
    PTEGRA_GPIO_CONTEXT gpio = Context;

    *P->PinValues = TegraGpioReadBank(gpio->Regs, P->BankId, P->Flags.WriteConfiguredPins ? GPIO_OUT : GPIO_IN) &
                    TegraGpioAllowed(P->BankId, GPIO_USE_IN | GPIO_USE_OUT);
    return STATUS_SUCCESS;
}

static NTSTATUS GpioWritePins(PVOID Context, PGPIO_WRITE_PINS_MASK_PARAMETERS P)
{
    PTEGRA_GPIO_CONTEXT gpio = Context;

    return TegraGpioWritePins(gpio->Regs, P->BankId, (u32_t)P->SetMask, (u32_t)P->ClearMask)
               ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
}

static NTSTATUS GpioEvtDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit)
{
    WDF_OBJECT_ATTRIBUTES attributes;
    WDFDEVICE device;
    NTSTATUS status = GPIO_CLX_ProcessAddDevicePreDeviceCreate(Driver, DeviceInit, &attributes);

    if (NT_SUCCESS(status)) status = WdfDeviceCreate(&DeviceInit, &attributes, &device);
    if (NT_SUCCESS(status)) status = GPIO_CLX_ProcessAddDevicePostDeviceCreate(Driver, device);
    return status;
}

static VOID GpioEvtUnload(WDFDRIVER Driver)
{
    (void)GPIO_CLX_UnregisterClient(Driver);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDFDRIVER driver;
    NTSTATUS status;
    GPIO_CLIENT_REGISTRATION_PACKET packet = {
        .Version = GPIO_CLIENT_VERSION,
        .Size = sizeof(packet),
        .ControllerContextSize = sizeof(TEGRA_GPIO_CONTEXT),
        .CLIENT_PrepareController = GpioPrepare,
        .CLIENT_ReleaseController = GpioRelease,
        .CLIENT_StartController = GpioStart,
        .CLIENT_StopController = GpioStop,
        .CLIENT_QueryControllerBasicInformation = GpioQueryInfo,
        .CLIENT_EnableInterrupt = GpioEnableInterrupt,
        .CLIENT_DisableInterrupt = GpioDisableInterrupt,
        .CLIENT_UnmaskInterrupt = GpioUnmaskInterrupt,
        .CLIENT_MaskInterrupts = GpioMaskInterrupts,
        .CLIENT_QueryActiveInterrupts = GpioQueryActive,
        .CLIENT_ClearActiveInterrupts = GpioClearActive,
        .CLIENT_QueryEnabledInterrupts = GpioQueryEnabled,
        .CLIENT_ConnectIoPins = GpioConnectPins,
        .CLIENT_DisconnectIoPins = GpioDisconnectPins,
        .CLIENT_ReadGpioPinsUsingMask = GpioReadPins,
        .CLIENT_WriteGpioPinsUsingMask = GpioWritePins,
    };

    WDF_DRIVER_CONFIG_INIT(&config, GpioEvtDeviceAdd);
    config.EvtDriverUnload = GpioEvtUnload;
    status = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, &driver);
    if (NT_SUCCESS(status)) status = GPIO_CLX_RegisterClient(driver, &packet, RegistryPath);
    return status;
}
