/* SPDX-License-Identifier: MIT */
/*
 * Clean-room WDK PortCls WaveRT audio miniport for Switch V2 (Iowa / T210b01).
 * Drives ADMA ch0 -> AHUB/ADMAIF1/XBAR/I2S1 and Realtek ALC5639 codec (I2C1 0x1C).
 */

#define INITGUID
#ifdef __clang__
#pragma clang diagnostic ignored "-Wmissing-braces"
#endif

#include <ntddk.h>
#include <portcls.h>
#include <ksmedia.h>
#include <ntstrsafe.h>
#include <spb.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>

#include "Alc5639Ahub.h"

#define SWAUD_POOL_TAG 'uAwI'

typedef struct _SWAUD_HW {
    volatile UCHAR *Ahub;
    ULONG           AhubLen;
    volatile UCHAR *Adma;
    ULONG           AdmaLen;
    HANDLE          SpbHandle;
    KSPIN_LOCK      Lock;
    BOOLEAN         ClocksReady;
} SWAUD_HW;

static SWAUD_HW gSwAudHw = { 0 };

static ULONG ReadPhys32(ULONG PhysAddr)
{
    PHYSICAL_ADDRESS pa;
    volatile ULONG *va;
    ULONG v = 0;
    pa.QuadPart = (LONGLONG)PhysAddr;
    va = (volatile ULONG *)MmMapIoSpaceEx(pa, sizeof(ULONG), PAGE_READONLY | PAGE_NOCACHE);
    if (va != NULL) {
        v = READ_REGISTER_ULONG((PULONG)va);
        MmUnmapIoSpace((PVOID)va, sizeof(ULONG));
    }
    return v;
}

static BOOLEAN SwAudVerifyApeClocks(VOID)
{
    if ((ReadPhys32(TEGRA_PMC_PHYS + PMC_PWRGATE_STATUS) & PMC_PG_AUD_BIT) == 0) return FALSE;
    if ((ReadPhys32(TEGRA_CAR_PHYS + CAR_CLK_OUT_ENB_V) & CAR_V_D_AUDIO_BIT) == 0 ||
        (ReadPhys32(TEGRA_CAR_PHYS + CAR_RST_DEVICES_V) & CAR_V_D_AUDIO_BIT) != 0) return FALSE;
    if ((ReadPhys32(TEGRA_CAR_PHYS + CAR_CLK_OUT_ENB_Y) & CAR_Y_APE_BIT) == 0 ||
        (ReadPhys32(TEGRA_CAR_PHYS + CAR_RST_DEVICES_Y) & CAR_Y_APE_BIT) != 0) return FALSE;
    if ((ReadPhys32(TEGRA_CAR_PHYS + CAR_CLK_OUT_ENB_L) & CAR_L_I2S0_BIT) == 0 ||
        (ReadPhys32(TEGRA_CAR_PHYS + CAR_RST_DEVICES_L) & CAR_L_I2S0_BIT) != 0) return FALSE;
    return TRUE;
}

static NTSTATUS SwAudCodecRead16(HANDLE Spb, UCHAR Reg, USHORT *OutVal)
{
    SPB_TRANSFER_LIST_AND_ENTRIES(2) seq;
    IO_STATUS_BLOCK iosb;
    UCHAR rx[2] = { 0, 0 };
    NTSTATUS status;

    if (Spb == NULL) return STATUS_INVALID_HANDLE;
    SPB_TRANSFER_LIST_INIT(&seq.List, 2);
    seq.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, &Reg, 1);
    seq.List.Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, rx, 2);
    status = ZwDeviceIoControlFile(Spb, NULL, NULL, NULL, &iosb, IOCTL_SPB_EXECUTE_SEQUENCE,
                                   &seq, sizeof(seq), NULL, 0);
    if (NT_SUCCESS(status)) {
        *OutVal = Alc5639DecodeBe16(rx);
    }
    return status;
}

static NTSTATUS SwAudCodecWrite16(HANDLE Spb, UCHAR Reg, USHORT Val)
{
    IO_STATUS_BLOCK iosb;
    UCHAR tx[3];
    if (Spb == NULL) return STATUS_INVALID_HANDLE;
    Alc5639EncodeBe16(Reg, Val, tx);
    return ZwWriteFile(Spb, NULL, NULL, NULL, &iosb, tx, sizeof(tx), NULL, NULL);
}

static NTSTATUS SwAudOpenSpb(PRESOURCELIST ResourceList, PHANDLE OutSpb)
{
    ULONG i, count = ResourceList->NumberOfEntries();
    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = ResourceList->FindTranslatedEntry(CmResourceTypeConnection, i);
        if (desc != NULL &&
            desc->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
            desc->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C) {
            WCHAR pathBuf[RESOURCE_HUB_PATH_CHARS];
            UNICODE_STRING path;
            OBJECT_ATTRIBUTES oa;
            IO_STATUS_BLOCK iosb;
            NTSTATUS status;

            RtlZeroMemory(pathBuf, sizeof(pathBuf));
            path.Buffer        = pathBuf;
            path.Length        = 0;
            path.MaximumLength = sizeof(pathBuf);
            status = RESOURCE_HUB_CREATE_PATH_FROM_ID(&path, desc->u.Connection.IdLowPart, desc->u.Connection.IdHighPart);
            if (!NT_SUCCESS(status)) return status;

            InitializeObjectAttributes(&oa, &path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
            return ZwCreateFile(OutSpb, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &oa, &iosb, NULL, 0, 0,
                                FILE_OPEN, FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
        }
    }
    return STATUS_DEVICE_CONFIGURATION_ERROR;
}

/* WaveRT Stream Descriptor & Minimal Render Stream Class */
class CIowaWaveStream : public IMiniportWaveRTStreamNotification, public CUnknown {
private:
    PPORTWAVERTSTREAM   m_PortStream;
    PMDL                m_Mdl;
    PVOID               m_DmaVa;
    PHYSICAL_ADDRESS    m_DmaPa;
    ULONG               m_BufBytes;
    ULONG               m_PeriodBytes;
    ULONG               m_BaseXferPeriods;
    KSSTATE             m_State;

public:
    DECLARE_STD_UNKNOWN();
    CIowaWaveStream(PUNKNOWN Outer) : CUnknown(Outer),
        m_PortStream(NULL), m_Mdl(NULL), m_DmaVa(NULL), m_BufBytes(0), m_PeriodBytes(0),
        m_BaseXferPeriods(0), m_State(KSSTATE_STOP) {
        m_DmaPa.QuadPart = 0;
    }
    ~CIowaWaveStream() {
        FreeAudioBuffer(m_Mdl, m_BufBytes);
        if (m_PortStream != NULL) m_PortStream->Release();
    }

    NTSTATUS Init(PPORTWAVERTSTREAM PortStream) {
        m_PortStream = PortStream;
        m_PortStream->AddRef();
        return STATUS_SUCCESS;
    }

    STDMETHODIMP AllocateAudioBuffer(ULONG RequestedSize, PMDL *AudioBufferMdl, ULONG *ActualSize,
                                     ULONG *OffsetFromFirstPage, MEMORY_CACHING_TYPE *CacheType) {
        PHYSICAL_ADDRESS low = { 0 }, high;
        high.QuadPart = 0xFFFFFFFFLL; /* <= 4 GiB for ADMA 32-bit LOWER_SRC */
        m_PeriodBytes = AdmaCalcPeriodBytes(RequestedSize);
        m_BufBytes    = m_PeriodBytes * IOWA_AUDIO_PERIODS;
        m_Mdl = m_PortStream->AllocatePagesForMdl(high, m_BufBytes);
        if (m_Mdl == NULL) return STATUS_INSUFFICIENT_RESOURCES;
        (VOID)low;

        /* Mandatory on ARM64: Normal WriteCombined memory (never Device/MmNonCached) */
        m_DmaVa = m_PortStream->MapAllocatedPages(m_Mdl, MmWriteCombined);
        if (m_DmaVa == NULL) {
            m_PortStream->FreePagesFromMdl(m_Mdl);
            m_Mdl = NULL;
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        RtlZeroMemory(m_DmaVa, m_BufBytes);
        m_DmaPa = MmGetPhysicalAddress(m_DmaVa);
        *AudioBufferMdl       = m_Mdl;
        *ActualSize           = m_BufBytes;
        *OffsetFromFirstPage  = 0;
        *CacheType            = MmWriteCombined;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(VOID) FreeAudioBuffer(PMDL AudioBufferMdl, ULONG BufferSize) {
        UNREFERENCED_PARAMETER(BufferSize);
        if (m_DmaVa != NULL && m_Mdl != NULL && m_PortStream != NULL) {
            m_PortStream->UnmapAllocatedPages(m_DmaVa, m_Mdl);
            m_DmaVa = NULL;
        }
        if (AudioBufferMdl != NULL && m_PortStream != NULL) {
            m_PortStream->FreePagesFromMdl(AudioBufferMdl);
            if (AudioBufferMdl == m_Mdl) m_Mdl = NULL;
        }
    }

    STDMETHODIMP_(VOID) GetHWLatency(PKSRTAUDIO_HWLATENCY HwLatency) {
        HwLatency->FifoSize     = m_PeriodBytes;
        HwLatency->ChipsetDelay = 0;
        HwLatency->CodecDelay   = 0;
    }

    STDMETHODIMP GetPositionRegister(PKSRTAUDIO_HWREGISTER Register) {
        UNREFERENCED_PARAMETER(Register);
        return STATUS_NOT_SUPPORTED;
    }
    STDMETHODIMP GetClockRegister(PKSRTAUDIO_HWREGISTER Register) {
        UNREFERENCED_PARAMETER(Register);
        return STATUS_NOT_SUPPORTED;
    }

    STDMETHODIMP GetPosition(PKSAUDIO_POSITION Position) {
        ULONG periods = 0;
        if (gSwAudHw.Adma != NULL && m_State == KSSTATE_RUN) {
            ULONG rawXfer = READ_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_XFER_STATUS)) & 0xFFFFu;
            periods = (rawXfer - m_BaseXferPeriods) % IOWA_AUDIO_PERIODS;
        }
        Position->PlayOffset  = (ULONGLONG)periods * m_PeriodBytes;
        Position->WriteOffset = Position->PlayOffset + m_PeriodBytes;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP SetFormat(PKSDATAFORMAT DataFormat) {
        UNREFERENCED_PARAMETER(DataFormat);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP SetState(KSSTATE State) {
        if (State == KSSTATE_RUN && m_State != KSSTATE_RUN && gSwAudHw.Adma != NULL && m_DmaPa.LowPart != 0) {
            WRITE_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_CMD), 0);
            WRITE_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_LOWER_SRC), m_DmaPa.LowPart);
            WRITE_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_LOWER_TRG), 0);
            WRITE_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_TC), m_PeriodBytes);
            WRITE_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_CTRL), ADMA_CTRL_TX1_CONT);
            WRITE_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_CONFIG), ADMA_CONFIG_PERIODS(IOWA_AUDIO_PERIODS));
            WRITE_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_FIFO_CTRL), ADMA_FIFO_TX3);
            WRITE_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_CMD), 1);
            m_BaseXferPeriods = READ_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_XFER_STATUS)) & 0xFFFFu;
        } else if (State != KSSTATE_RUN && m_State == KSSTATE_RUN && gSwAudHw.Adma != NULL) {
            WRITE_REGISTER_ULONG((PULONG)(gSwAudHw.Adma + ADMA_CH0_CMD), 0);
        }
        m_State = State;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP AllocateBufferWithNotification(ULONG NotificationCount, ULONG RequestedSize, PMDL *AudioBufferMdl,
                                                ULONG *ActualSize, ULONG *OffsetFromFirstPage, MEMORY_CACHING_TYPE *CacheType) {
        UNREFERENCED_PARAMETER(NotificationCount);
        return AllocateAudioBuffer(RequestedSize, AudioBufferMdl, ActualSize, OffsetFromFirstPage, CacheType);
    }
    STDMETHODIMP_(VOID) FreeBufferWithNotification(PMDL AudioBufferMdl, ULONG BufferSize) {
        FreeAudioBuffer(AudioBufferMdl, BufferSize);
    }
    STDMETHODIMP RegisterNotificationEvent(PKEVENT NotificationEvent) {
        UNREFERENCED_PARAMETER(NotificationEvent);
        return STATUS_SUCCESS;
    }
    STDMETHODIMP UnregisterNotificationEvent(PKEVENT NotificationEvent) {
        UNREFERENCED_PARAMETER(NotificationEvent);
        return STATUS_SUCCESS;
    }
};

STDMETHODIMP CIowaWaveStream::NonDelegatingQueryInterface(REFIID Interface, PVOID *Object) {
    if (IsEqualGUIDAligned(Interface, IID_IUnknown) ||
        IsEqualGUIDAligned(Interface, IID_IMiniportWaveRTStream) ||
        IsEqualGUIDAligned(Interface, IID_IMiniportWaveRTStreamNotification)) {
        *Object = PVOID(PMINIPORTWAVERTSTREAMNOTIFICATION(this));
        PUNKNOWN(*Object)->AddRef();
        return STATUS_SUCCESS;
    }
    *Object = NULL;
    return STATUS_NOINTERFACE;
}

static KSDATARANGE_AUDIO gSwAudDataRanges[] = {
    {
        { sizeof(KSDATARANGE_AUDIO), 0, 0, 0,
          STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
          STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM),
          STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) },
        IOWA_AUDIO_CHANNELS, IOWA_AUDIO_BITS, IOWA_AUDIO_BITS, IOWA_AUDIO_SAMPLE_RATE, IOWA_AUDIO_SAMPLE_RATE
    }
};

static PKSDATARANGE gSwAudPinRanges[] = { PKSDATARANGE(&gSwAudDataRanges[0]) };

static PCPIN_DESCRIPTOR gSwAudWavePins[] = {
    { 1, 1, 0, NULL,
      { 0, NULL, 0, NULL, SIZEOF_ARRAY(gSwAudPinRanges), gSwAudPinRanges, KSPIN_DATAFLOW_IN,
        KSPIN_COMMUNICATION_SINK, &KSCATEGORY_AUDIO, NULL, 0 } },
    { 0, 0, 0, NULL,
      { 0, NULL, 0, NULL, 0, NULL, KSPIN_DATAFLOW_OUT,
        KSPIN_COMMUNICATION_NONE, &KSDATAFORMAT_TYPE_AUDIO, NULL, 0 } }
};

static PCCONNECTION_DESCRIPTOR gSwAudConnections[] = {
    { PCFILTER_NODE, 0, PCFILTER_NODE, 1 }
};

static PCFILTER_DESCRIPTOR gSwAudFilterDesc = {
    0, NULL, sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(gSwAudWavePins), gSwAudWavePins,
    0, 0, NULL, SIZEOF_ARRAY(gSwAudConnections), gSwAudConnections, 0, NULL
};

class CIowaMiniportWaveRT : public IMiniportWaveRT, public CUnknown {
private:
    PPORTWAVERT m_Port;
public:
    DECLARE_STD_UNKNOWN();
    CIowaMiniportWaveRT(PUNKNOWN Outer) : CUnknown(Outer), m_Port(NULL) {}
    ~CIowaMiniportWaveRT() { if (m_Port != NULL) m_Port->Release(); }

    STDMETHODIMP Init(PUNKNOWN UnknownAdapter, PRESOURCELIST ResourceList, PPORTWAVERT Port) {
        UNREFERENCED_PARAMETER(UnknownAdapter);
        UNREFERENCED_PARAMETER(ResourceList);
        m_Port = Port;
        m_Port->AddRef();
        return gSwAudHw.ClocksReady ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY;
    }
    STDMETHODIMP GetDescription(PPCFILTER_DESCRIPTOR *Description) {
        *Description = &gSwAudFilterDesc;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP DataRangeIntersection(ULONG PinId, PKSDATARANGE ClientDataRange, PKSDATARANGE MyDataRange,
                                       ULONG OutputBufferLength, PVOID ResultantFormat, PULONG ResultantFormatLength) {
        UNREFERENCED_PARAMETER(PinId); UNREFERENCED_PARAMETER(ClientDataRange);
        UNREFERENCED_PARAMETER(MyDataRange); UNREFERENCED_PARAMETER(OutputBufferLength);
        UNREFERENCED_PARAMETER(ResultantFormat); UNREFERENCED_PARAMETER(ResultantFormatLength);
        return STATUS_NOT_IMPLEMENTED;
    }
    STDMETHODIMP NewStream(PMINIPORTWAVERTSTREAM *OutStream, PPORTWAVERTSTREAM PortStream, ULONG Pin,
                           BOOLEAN Capture, PKSDATAFORMAT DataFormat) {
        CIowaWaveStream *stream;
        NTSTATUS status;
        UNREFERENCED_PARAMETER(Pin); UNREFERENCED_PARAMETER(DataFormat);
        if (Capture) return STATUS_NOT_SUPPORTED;
        stream = new(NonPagedPoolNx, SWAUD_POOL_TAG) CIowaWaveStream(NULL);
        if (stream == NULL) return STATUS_INSUFFICIENT_RESOURCES;
        stream->AddRef();
        status = stream->Init(PortStream);
        if (NT_SUCCESS(status)) {
            *OutStream = PMINIPORTWAVERTSTREAM(stream);
        } else {
            stream->Release();
        }
        return status;
    }
    STDMETHODIMP GetDeviceDescription(PDEVICE_DESCRIPTION DeviceDescription) {
        RtlZeroMemory(DeviceDescription, sizeof(*DeviceDescription));
        DeviceDescription->Master            = TRUE;
        DeviceDescription->ScatterGather     = FALSE;
        DeviceDescription->Dma32BitAddresses = TRUE;
        DeviceDescription->DmaWidth          = Width32Bits;
        DeviceDescription->DmaSpeed          = Compatible;
        DeviceDescription->MaximumLength     = 0x100000;
        return STATUS_SUCCESS;
    }
};

STDMETHODIMP CIowaMiniportWaveRT::NonDelegatingQueryInterface(REFIID Interface, PVOID *Object) {
    if (IsEqualGUIDAligned(Interface, IID_IUnknown) || IsEqualGUIDAligned(Interface, IID_IMiniport) ||
        IsEqualGUIDAligned(Interface, IID_IMiniportWaveRT)) {
        *Object = PVOID(PMINIPORTWAVERT(this));
        PUNKNOWN(*Object)->AddRef();
        return STATUS_SUCCESS;
    }
    *Object = NULL;
    return STATUS_NOINTERFACE;
}

static NTSTATUS SwAudStartDevice(PDEVICE_OBJECT DeviceObject, PIRP Irp, PRESOURCELIST ResourceList)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR mem0, mem1;
    PPORT wavePort = NULL;
    CIowaMiniportWaveRT *wave = NULL;
    USHORT id1 = 0, id2 = 0;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Irp);

    KeInitializeSpinLock(&gSwAudHw.Lock);
    gSwAudHw.ClocksReady = SwAudVerifyApeClocks();
    if (!gSwAudHw.ClocksReady) return STATUS_DEVICE_NOT_READY;

    mem0 = ResourceList->FindTranslatedEntry(CmResourceTypeMemory, 0);
    mem1 = ResourceList->FindTranslatedEntry(CmResourceTypeMemory, 1);
    if (mem0 == NULL || mem1 == NULL) return STATUS_DEVICE_CONFIGURATION_ERROR;

    gSwAudHw.AhubLen = mem0->u.Memory.Length;
    gSwAudHw.AdmaLen = mem1->u.Memory.Length;
    gSwAudHw.Ahub = (volatile UCHAR *)MmMapIoSpaceEx(mem0->u.Memory.Start, gSwAudHw.AhubLen, PAGE_READWRITE | PAGE_NOCACHE);
    gSwAudHw.Adma = (volatile UCHAR *)MmMapIoSpaceEx(mem1->u.Memory.Start, gSwAudHw.AdmaLen, PAGE_READWRITE | PAGE_NOCACHE);
    if (gSwAudHw.Ahub == NULL || gSwAudHw.Adma == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    if (NT_SUCCESS(SwAudOpenSpb(ResourceList, &gSwAudHw.SpbHandle))) {
        if (NT_SUCCESS(SwAudCodecRead16(gSwAudHw.SpbHandle, ALC5639_REG_VENDOR_ID1, &id1)) &&
            NT_SUCCESS(SwAudCodecRead16(gSwAudHw.SpbHandle, ALC5639_REG_VENDOR_ID2, &id2)) &&
            id1 == ALC5639_VENDOR_ID1_EXPECTED && id2 == ALC5639_VENDOR_ID2_EXPECTED) {
            (VOID)SwAudCodecWrite16(gSwAudHw.SpbHandle, ALC5639_REG_SPK_VOL, ALC5639_SPK_VOL_18DB);
            (VOID)SwAudCodecWrite16(gSwAudHw.SpbHandle, ALC5639_REG_HP_VOL, ALC5639_HP_VOL_24DB | ALC5639_VOL_MUTE);
        }
    }

    status = PcNewPort(&wavePort, CLSID_PortWaveRT);
    if (!NT_SUCCESS(status)) return status;

    wave = new(NonPagedPoolNx, SWAUD_POOL_TAG) CIowaMiniportWaveRT(NULL);
    if (wave == NULL) { wavePort->Release(); return STATUS_INSUFFICIENT_RESOURCES; }
    wave->AddRef();

    status = wavePort->Init(DeviceObject, NULL, PUNKNOWN(wave), NULL, ResourceList);
    if (NT_SUCCESS(status)) {
        status = PcRegisterSubdevice(DeviceObject, L"WaveSpeaker", wavePort);
    }
    wave->Release();
    wavePort->Release();
    return status;
}

static NTSTATUS SwAudAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT PhysicalDeviceObject)
{
    return PcAddAdapterDevice(DriverObject, PhysicalDeviceObject, PFNSTARTDEVICE(SwAudStartDevice), 1, 0);
}

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    return PcInitializeAdapterDriver(DriverObject, RegistryPath, PDRIVER_ADD_DEVICE(SwAudAddDevice));
}
