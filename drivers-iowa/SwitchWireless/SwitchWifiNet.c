/* SPDX-License-Identifier: MIT */
/*
 * Clean-room WDK KMDF + NetAdapterCx 2.x Wi-Fi adapter scaffold for Switch V2 (Iowa / T210b01).
 * Binds ACPI\IOWA0D03 (SDM3 SDMMC3 @ 0x700B0400 + PH0/PH1/PH2 GPIOs); see SPEC.md regarding retail AFI PCIe0.
 */

#include <ntddk.h>
#include <wdf.h>
#include <netadaptercx.h>

#include "Bcm4356Proto.h"

typedef struct _SWWIFI_DEVICE {
    WDFDEVICE       Device;
    NETADAPTER      NetAdapter;
    NETPACKETQUEUE  TxQueue;
    NETPACKETQUEUE  RxQueue;
    volatile UCHAR *Regs;
    ULONG           RegsLength;
    NET_LINK_STATE  LinkState;
} SWWIFI_DEVICE, *PSWWIFI_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(SWWIFI_DEVICE, SwWifiGetContext)

DRIVER_INITIALIZE                   DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD           SwWifiEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE     SwWifiEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE     SwWifiEvtReleaseHardware;
EVT_NET_ADAPTER_CREATE_TXQUEUE      SwWifiEvtCreateTxQueue;
EVT_NET_ADAPTER_CREATE_RXQUEUE      SwWifiEvtCreateRxQueue;
EVT_PACKET_QUEUE_ADVANCE            SwWifiEvtTxAdvance;
EVT_PACKET_QUEUE_ADVANCE            SwWifiEvtRxAdvance;
EVT_PACKET_QUEUE_CANCEL             SwWifiEvtQueueCancel;

VOID SwWifiEvtTxAdvance(_In_ NETPACKETQUEUE Queue)
{
    NET_RING_COLLECTION const *rings = NetTxQueueGetRingCollection(Queue);
    NET_RING *pr = rings->Rings[0];
    while (pr->BeginIndex != pr->EndIndex) {
        /* Scaffold drain: submit 802.3/802.11 frame to SDIO F2 / PCIe msgbuf ring here. */
        pr->BeginIndex = NetRingIncrementIndex(pr, pr->BeginIndex);
    }
}

VOID SwWifiEvtRxAdvance(_In_ NETPACKETQUEUE Queue)
{
    NET_RING_COLLECTION const *rings = NetRxQueueGetRingCollection(Queue);
    NET_RING *pr = rings->Rings[0];
    while (pr->BeginIndex != pr->EndIndex) {
        NET_PACKET *pkt = NetRingGetPacketAtIndex(pr, pr->BeginIndex);
        pkt->Ignore = 1;
        pr->BeginIndex = NetRingIncrementIndex(pr, pr->BeginIndex);
    }
}

VOID SwWifiEvtQueueCancel(_In_ NETPACKETQUEUE Queue)
{
    NET_RING_COLLECTION const *rings = NetTxQueueGetRingCollection(Queue);
    NET_RING *pr = rings->Rings[0];
    pr->BeginIndex = pr->EndIndex;
}

NTSTATUS SwWifiEvtCreateTxQueue(_In_ NETADAPTER Adapter, _Inout_ NETTXQUEUE_INIT *TxQueueInit)
{
    PSWWIFI_DEVICE Dev = SwWifiGetContext(NetAdapterGetWdfDevice(Adapter));
    NET_PACKET_QUEUE_CONFIG qCfg;
    NET_PACKET_QUEUE_CONFIG_INIT(&qCfg, SwWifiEvtTxAdvance, SwWifiEvtQueueCancel);
    return NetTxQueueCreate(TxQueueInit, &qCfg, WDF_NO_OBJECT_ATTRIBUTES, &Dev->TxQueue);
}

NTSTATUS SwWifiEvtCreateRxQueue(_In_ NETADAPTER Adapter, _Inout_ NETRXQUEUE_INIT *RxQueueInit)
{
    PSWWIFI_DEVICE Dev = SwWifiGetContext(NetAdapterGetWdfDevice(Adapter));
    NET_PACKET_QUEUE_CONFIG qCfg;
    NET_PACKET_QUEUE_CONFIG_INIT(&qCfg, SwWifiEvtRxAdvance, SwWifiEvtQueueCancel);
    return NetRxQueueCreate(RxQueueInit, &qCfg, WDF_NO_OBJECT_ATTRIBUTES, &Dev->RxQueue);
}

NTSTATUS SwWifiEvtPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PSWWIFI_DEVICE Dev = SwWifiGetContext(Device);
    PNETADAPTER_INIT adapterInit;
    NET_ADAPTER_DATAPATH_CALLBACKS dpCallbacks;
    NET_ADAPTER_LINK_LAYER_ADDRESS macAddr;
    NET_ADAPTER_LINK_LAYER_CAPABILITIES linkCaps;
    ULONG i, count = WdfCmResourceListGetCount(ResourcesTranslated);
    NTSTATUS status;
    UNREFERENCED_PARAMETER(ResourcesRaw);

    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeMemory && Dev->Regs == NULL) {
            Dev->RegsLength = desc->u.Memory.Length;
            Dev->Regs = (volatile UCHAR *)MmMapIoSpaceEx(
                desc->u.Memory.Start, desc->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
    }
    if (Dev->Regs == NULL) return STATUS_DEVICE_CONFIGURATION_ERROR;

    adapterInit = NetAdapterInitAllocate(Device);
    if (adapterInit == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    NET_ADAPTER_DATAPATH_CALLBACKS_INIT(&dpCallbacks, SwWifiEvtCreateTxQueue, SwWifiEvtCreateRxQueue);
    NetAdapterInitSetDatapathCallbacks(adapterInit, &dpCallbacks);

    status = NetAdapterCreate(adapterInit, WDF_NO_OBJECT_ATTRIBUTES, &Dev->NetAdapter);
    NetAdapterInitFree(adapterInit);
    if (!NT_SUCCESS(status)) return status;

    NET_ADAPTER_LINK_LAYER_CAPABILITIES_INIT(&linkCaps, 866700000ULL, 866700000ULL);
    NetAdapterSetLinkLayerCapabilities(Dev->NetAdapter, &linkCaps);
    NetAdapterSetLinkLayerMtuSize(Dev->NetAdapter, 1500u);

    /* Locally-administered fallback MAC until BCM4356 OTP / NVRAM readback is hooked */
    {
        static const UCHAR mac[6] = { 0x9Au, 0xB6u, 0xE9u, 0x43u, 0x56u, 0x01u };
        NET_ADAPTER_LINK_LAYER_ADDRESS_INIT(&macAddr, sizeof(mac), mac);
        NetAdapterSetPermanentLinkLayerAddress(Dev->NetAdapter, &macAddr);
        NetAdapterSetCurrentLinkLayerAddress(Dev->NetAdapter, &macAddr);
    }

    NET_ADAPTER_LINK_STATE_INIT(&Dev->LinkState, NDIS_LINK_SPEED_UNKNOWN,
                                MediaConnectStateDisconnected, MediaDuplexStateUnknown,
                                NetAdapterPauseFunctionNone, NetAdapterAutoNegotiationFlagNone);
    NetAdapterSetLinkState(Dev->NetAdapter, &Dev->LinkState);

    return NetAdapterStart(Dev->NetAdapter);
}

NTSTATUS SwWifiEvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PSWWIFI_DEVICE Dev = SwWifiGetContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (Dev->NetAdapter != NULL) {
        NetAdapterStop(Dev->NetAdapter);
        Dev->NetAdapter = NULL;
    }
    if (Dev->Regs != NULL) {
        MmUnmapIoSpace((PVOID)Dev->Regs, Dev->RegsLength);
        Dev->Regs = NULL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS SwWifiEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDFDEVICE device;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);

    status = NetDeviceInitConfig(DeviceInit);
    if (!NT_SUCCESS(status)) return status;

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = SwWifiEvtPrepareHardware;
    pnp.EvtDeviceReleaseHardware = SwWifiEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, SWWIFI_DEVICE);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;

    SwWifiGetContext(device)->Device = device;
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, SwWifiEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
