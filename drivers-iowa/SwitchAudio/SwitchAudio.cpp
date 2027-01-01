/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Clean-room WDK PortCls WaveRT audio miniport for Switch V2 (Iowa / T210b01).
 * Drives ADMA ch0 -> AHUB/ADMAIF1/XBAR/I2S1 and Realtek ALC5639 codec (I2C1 0x1C).
 * The firmware must have set up the APE, ADMAIF1, XBAR, I2S1 and the codec (-D SWITCH_LITE_AUDIO=1), or the
 * device does not start. The speaker stays off unless this is built with SWITCH_AUDIO_SPEAKER, see SPEC.md.
 */

#define INITGUID
#ifdef __clang__
#pragma clang diagnostic ignored "-Wmissing-braces"
#endif

#include <ntddk.h>
#include <portcls.h>
#include <stdunk.h>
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
    LARGE_INTEGER   SpbId;
    KSPIN_LOCK      Lock;    /* for Adma, its registers and Running */
    PVOID           Running; /* the stream that owns ADMA channel 0, also while paused */
    BOOLEAN         ClocksReady;
} SWAUD_HW;

static SWAUD_HW gSwAudHw;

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

int Alc5639Read(void *Context, u8_t Reg, u16_t *Value)
{
    SPB_TRANSFER_LIST_AND_ENTRIES(2) seq;
    IO_STATUS_BLOCK iosb;
    UCHAR rx[2] = { 0, 0 };

    SPB_TRANSFER_LIST_INIT(&seq.List, 2);
    seq.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, &Reg, 1);
    seq.List.Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, rx, 2);
    if (!NT_SUCCESS(ZwDeviceIoControlFile((HANDLE)Context, NULL, NULL, NULL, &iosb, IOCTL_SPB_EXECUTE_SEQUENCE,
                                          &seq, sizeof(seq), NULL, 0)) || iosb.Information != 3) return 0;
    *Value = Alc5639DecodeBe16(rx);
    return 1;
}

int Alc5639Write(void *Context, u8_t Reg, u16_t Value)
{
    IO_STATUS_BLOCK iosb;
    UCHAR tx[3];
    Alc5639EncodeBe16(Reg, Value, tx);
    return NT_SUCCESS(ZwWriteFile((HANDLE)Context, NULL, NULL, NULL, &iosb, tx, sizeof(tx), NULL, NULL)) &&
           iosb.Information == sizeof(tx);
}

/* Opened for each use: an open handle would keep the codec busy after the driver is gone. */
static NTSTATUS SwAudOpenSpb(PHANDLE OutSpb)
{
    DECLARE_UNICODE_STRING_SIZE(path, RESOURCE_HUB_PATH_CHARS);
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;
    NTSTATUS status = RESOURCE_HUB_CREATE_PATH_FROM_ID(&path, gSwAudHw.SpbId.LowPart, (ULONG)gSwAudHw.SpbId.HighPart);
    if (!NT_SUCCESS(status)) return status;
    InitializeObjectAttributes(&oa, &path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    return ZwCreateFile(OutSpb, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &oa, &iosb, NULL, 0, 0,
                        FILE_OPEN, FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
}

static NTSTATUS SwAudSpeaker(BOOLEAN On)
{
    HANDLE spb;
    NTSTATUS status = SwAudOpenSpb(&spb);
    if (!NT_SUCCESS(status)) return status;
#ifndef SWITCH_AUDIO_SPEAKER
    On = FALSE; /* the normal build never makes a sound */
#endif
    if (!(On ? Alc5639SpeakerOn(spb) : Alc5639Silence(spb))) status = STATUS_DEVICE_HARDWARE_ERROR;
    ZwClose(spb);
    return status;
}

#define ADMA_REG(Offset) ((PULONG)(gSwAudHw.Adma + (Offset)))

#ifdef IOWA_AUDIO_TEST
/* For the log of a test on the console: what the hardware did while the stream ran, and that the codec was muted. */
static ULONG gSwAudStops;
static VOID SwAudRecord(VOID)
{
    /* The periods of the first two streams on their own: every stop overwrites the other values. */
    static const PCWSTR streams[] = { L"Stop1Periods", L"Stop2Periods" };
    static const struct { PCWSTR name; BOOLEAN ahub; ULONG offset; } registers[] = {
        { L"DmaGlobal", FALSE, ADMA_GLOBAL_CMD }, { L"DmaCommand", FALSE, ADMA_CH0_CMD }, { L"DmaStatus", FALSE, ADMA_CH0_STATUS },
        { L"DmaPeriods", FALSE, ADMA_CH0_XFER_STATUS }, { L"AdmaifStatus", TRUE, AHUB_ADMAIF_TX1_STATUS },
        { L"I2sStatus", TRUE, AHUB_I2S1_RX_STATUS } };
    static const struct { PCWSTR name; u8_t reg; } codec[] = {
        { L"SpeakerVolume", ALC5639_REG_SPK_VOL }, { L"HeadphoneVolume", ALC5639_REG_HP_VOL }, { L"Power", ALC5639_REG_PWR_DIG1 } };
    ULONG values[SIZEOF_ARRAY(registers)] = { 0 }, value;
    HANDLE spb;
    KIRQL irql;
    KeAcquireSpinLock(&gSwAudHw.Lock, &irql);
    for (ULONG i = 0; i < SIZEOF_ARRAY(registers) && gSwAudHw.Adma != NULL; ++i)
        values[i] = READ_REGISTER_ULONG((PULONG)((registers[i].ahub ? gSwAudHw.Ahub : gSwAudHw.Adma) + registers[i].offset));
    KeReleaseSpinLock(&gSwAudHw.Lock, irql);
    for (ULONG i = 0; i < SIZEOF_ARRAY(registers); ++i)
        (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"IowaAudio", registers[i].name, REG_DWORD, &values[i], sizeof(ULONG));
    if (gSwAudStops < SIZEOF_ARRAY(streams))
        (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"IowaAudio", streams[gSwAudStops], REG_DWORD, &values[3], sizeof(ULONG)); /* DmaPeriods */
    if (NT_SUCCESS(SwAudOpenSpb(&spb))) {
        for (ULONG i = 0; i < SIZEOF_ARRAY(codec); ++i) {
            u16_t word;
            value = Alc5639Read(spb, codec[i].reg, &word) ? word : 0xFFFFFFFFu;
            (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"IowaAudio", codec[i].name, REG_DWORD, &value, sizeof(value));
        }
        ZwClose(spb);
    }
    value = ++gSwAudStops;
    (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"IowaAudio", L"Stops", REG_DWORD, &value, sizeof(value));
}
#endif

/* The speaker first, while the DMA still runs. Without a stream the codec is already silent. */
static VOID SwAudStop(PVOID Stream)
{
    KIRQL irql;
    if (Stream == NULL || gSwAudHw.Running != Stream) return;
#ifdef IOWA_AUDIO_TEST
    SwAudRecord();
#endif
    (VOID)SwAudSpeaker(FALSE);
    KeAcquireSpinLock(&gSwAudHw.Lock, &irql);
    if (gSwAudHw.Running == Stream) {
        WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_CMD), 0);
        gSwAudHw.Running = NULL;
    }
    KeReleaseSpinLock(&gSwAudHw.Lock, irql);
}

/* The device stops or goes away. Streams may still exist; without Running and Adma they touch nothing. */
static VOID SwAudStopDevice(VOID)
{
    volatile UCHAR *ahub, *adma;
    KIRQL irql;
    SwAudStop(gSwAudHw.Running);
    KeAcquireSpinLock(&gSwAudHw.Lock, &irql);
    ahub = gSwAudHw.Ahub;
    adma = gSwAudHw.Adma;
    if (gSwAudHw.Running != NULL) WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_CMD), 0);
    gSwAudHw.Running = NULL;
    gSwAudHw.Ahub = gSwAudHw.Adma = NULL;
    KeReleaseSpinLock(&gSwAudHw.Lock, irql);
    if (ahub != NULL) MmUnmapIoSpace((PVOID)ahub, gSwAudHw.AhubLen);
    if (adma != NULL) MmUnmapIoSpace((PVOID)adma, gSwAudHw.AdmaLen);
}

/* Anything but 48 kHz, 16 bit, stereo would come out as noise. */
static BOOLEAN SwAudFormatOk(PKSDATAFORMAT Format)
{
    PWAVEFORMATEX wave;
    PWAVEFORMATEXTENSIBLE extended;
    if (Format == NULL || Format->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEX) ||
        !IsEqualGUIDAligned(Format->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) ||
        !IsEqualGUIDAligned(Format->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)) return FALSE;
    wave = &((PKSDATAFORMAT_WAVEFORMATEX)Format)->WaveFormatEx;
    if (wave->nChannels != IOWA_AUDIO_CHANNELS || wave->nSamplesPerSec != IOWA_AUDIO_SAMPLE_RATE ||
        wave->wBitsPerSample != IOWA_AUDIO_BITS) return FALSE;
    if (wave->wFormatTag == WAVE_FORMAT_PCM) return TRUE;
    extended = (PWAVEFORMATEXTENSIBLE)wave;
    return wave->wFormatTag == WAVE_FORMAT_EXTENSIBLE && Format->FormatSize >= sizeof(KSDATAFORMAT) + sizeof(*extended) &&
           IsEqualGUIDAligned(extended->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) &&
           extended->Samples.wValidBitsPerSample == IOWA_AUDIO_BITS;
}

/* WaveRT Stream Descriptor & Minimal Render Stream Class */
/* No IMiniportWaveRTStreamNotification: there is no interrupt that could signal its events */
class CIowaWaveStream : public IMiniportWaveRTStream, public CUnknown {
private:
    PPORTWAVERTSTREAM   m_PortStream;
    PMDL                m_Mdl;
    PVOID               m_DmaVa;
    PHYSICAL_ADDRESS    m_DmaPa;
    ULONG               m_BufBytes;
    ULONG               m_PeriodBytes;
    ULONG               m_LastXfer;
    ULONG               m_Periods;    /* finished since the start */
    LONGLONG            m_PeriodAt;   /* performance counter at the start of the current period */
    LONGLONG            m_LookedAt;   /* and when XFER_STATUS was last read */
    ULONG               m_Offset;     /* where it was paused */
    KSSTATE             m_State;

    /* Both are called with the lock held. */
    VOID StartDma(VOID) {
        LARGE_INTEGER freq;
        WRITE_REGISTER_ULONG(ADMA_REG(ADMA_GLOBAL_CMD), 1); /* on Iowa the firmware leaves it off */
        WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_CMD), 0);
        WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_LOWER_SRC), m_DmaPa.LowPart);
        WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_LOWER_TRG), 0);
        WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_TC), m_PeriodBytes);
        WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_CTRL), ADMA_CTRL_TX1_CONT);
        WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_CONFIG), ADMA_CONFIG_PERIODS(IOWA_AUDIO_PERIODS));
        WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_FIFO_CTRL), ADMA_FIFO_TX3);
        WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_CMD), 1);
        m_LastXfer = READ_REGISTER_ULONG(ADMA_REG(ADMA_CH0_XFER_STATUS)) & 0xFFFFu; /* it restarts from 0 on the enable */
        m_Periods = 0;
        m_PeriodAt = m_LookedAt = KeQueryPerformanceCounter(&freq).QuadPart;
    }

    /* The hardware only counts whole periods. Where inside one it is comes from the clock: a new period began where the
       nominal rate puts it, but not before the last look. Returns the offset in the buffer. */
    ULONG Update(VOID) {
        LARGE_INTEGER freq;
        LONGLONG now = KeQueryPerformanceCounter(&freq).QuadPart;
        ULONG xfer = READ_REGISTER_ULONG(ADMA_REG(ADMA_CH0_XFER_STATUS)) & 0xFFFFu;
        ULONG finished = (xfer - m_LastXfer) & 0xFFFFu;
        ULONGLONG inside;
        if (finished != 0) {
            m_PeriodAt += (LONGLONG)((ULONGLONG)finished * m_PeriodBytes * freq.QuadPart / IOWA_AUDIO_BYTES_PER_SEC);
            if (m_PeriodAt > now) m_PeriodAt = now;
            if (m_PeriodAt < m_LookedAt) m_PeriodAt = m_LookedAt;
            m_Periods += finished;
            m_LastXfer = xfer;
        }
        m_LookedAt = now;
        inside = (ULONGLONG)(now - m_PeriodAt) * IOWA_AUDIO_BYTES_PER_SEC / freq.QuadPart;
        inside -= inside % IOWA_AUDIO_FRAME_BYTES;
        if (inside > m_PeriodBytes - IOWA_AUDIO_FRAME_BYTES) inside = m_PeriodBytes - IOWA_AUDIO_FRAME_BYTES;
        return m_Periods % IOWA_AUDIO_PERIODS * m_PeriodBytes + (ULONG)inside;
    }

public:
    DECLARE_STD_UNKNOWN();
    CIowaWaveStream(PUNKNOWN Outer) : CUnknown(Outer),
        m_PortStream(NULL), m_Mdl(NULL), m_DmaVa(NULL), m_BufBytes(0), m_PeriodBytes(0),
        m_LastXfer(0), m_Periods(0), m_PeriodAt(0), m_LookedAt(0), m_Offset(0), m_State(KSSTATE_STOP) {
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
        PHYSICAL_ADDRESS low, high;
        if (m_Mdl != NULL) return STATUS_DEVICE_BUSY;
        low.QuadPart = 0;
        high.QuadPart = 0xFFFFFFFFLL; /* <= 4 GiB for ADMA 32-bit LOWER_SRC */
        m_PeriodBytes = AdmaCalcPeriodBytes(RequestedSize);
        m_BufBytes    = m_PeriodBytes * IOWA_AUDIO_PERIODS;
        m_Mdl = m_PortStream->AllocateContiguousPagesForMdl(low, high, m_BufBytes); /* ADMA takes one address */
        if (m_Mdl == NULL) return STATUS_INSUFFICIENT_RESOURCES;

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
        (VOID)SetState(KSSTATE_STOP); /* or the DMA would go on reading memory that belongs to somebody else */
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
        ULONG offset = 0;
        KIRQL irql;
        KeAcquireSpinLock(&gSwAudHw.Lock, &irql);
        if (gSwAudHw.Running == this) offset = m_State == KSSTATE_RUN ? Update() : m_Offset;
        KeReleaseSpinLock(&gSwAudHw.Lock, irql);
        Position->PlayOffset  = offset;
        Position->WriteOffset = m_BufBytes != 0 ? (offset + m_PeriodBytes) % m_BufBytes : 0;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP SetFormat(PKSDATAFORMAT DataFormat) {
        return SwAudFormatOk(DataFormat) ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
    }

    STDMETHODIMP SetState(KSSTATE State) {
        NTSTATUS status = STATUS_SUCCESS;
        KIRQL irql;
        if (State == KSSTATE_RUN && m_State != KSSTATE_RUN) {
            if (m_Mdl == NULL) return STATUS_INVALID_DEVICE_STATE;
            KeAcquireSpinLock(&gSwAudHw.Lock, &irql);
            if (gSwAudHw.Adma == NULL) {
                status = STATUS_DEVICE_NOT_READY;
            } else if (gSwAudHw.Running == this) { /* paused: go on where it was */
                LARGE_INTEGER now = KeQueryPerformanceCounter(NULL);
                m_PeriodAt += now.QuadPart - m_LookedAt;
                m_LookedAt = now.QuadPart;
                WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_CTRL), ADMA_CTRL_TX1_CONT);
            } else if (gSwAudHw.Running != NULL) {
                status = STATUS_DEVICE_BUSY;
            } else {
                StartDma();
                gSwAudHw.Running = this;
            }
            if (NT_SUCCESS(status)) m_State = State;
            KeReleaseSpinLock(&gSwAudHw.Lock, irql);
            if (!NT_SUCCESS(status)) return status;
            status = SwAudSpeaker(TRUE);
            if (!NT_SUCCESS(status)) {
                SwAudStop(this);
                m_State = KSSTATE_STOP;
            }
            return status;
        }
        if (State == KSSTATE_PAUSE && m_State == KSSTATE_RUN) {
            BOOLEAN paused = FALSE;
            if (gSwAudHw.Running == this) (VOID)SwAudSpeaker(FALSE);
            KeAcquireSpinLock(&gSwAudHw.Lock, &irql);
            if (gSwAudHw.Running == this) {
                WRITE_REGISTER_ULONG(ADMA_REG(ADMA_CH0_CTRL), ADMA_CTRL_TX1_CONT | ADMA_CTRL_PAUSE);
                for (ULONG i = 0; i < 100 && !paused; ++i) {
                    paused = (READ_REGISTER_ULONG(ADMA_REG(ADMA_CH0_STATUS)) & ADMA_STATUS_PAUSED) != 0;
                    if (!paused) KeStallExecutionProcessor(10);
                }
                m_Offset = Update();
            }
            m_State = State;
            KeReleaseSpinLock(&gSwAudHw.Lock, irql);
            if (!paused) SwAudStop(this); /* it did not listen; the next start begins at 0 */
        } else if (State != KSSTATE_RUN && State != KSSTATE_PAUSE) {
            SwAudStop(this);
        }
        m_State = State;
        return status;
    }
};

STDMETHODIMP CIowaWaveStream::NonDelegatingQueryInterface(REFIID Interface, PVOID *Object) {
    if (IsEqualGUIDAligned(Interface, IID_IUnknown) ||
        IsEqualGUIDAligned(Interface, IID_IMiniportWaveRTStream)) {
        *Object = PVOID(PMINIPORTWAVERTSTREAM(this));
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

/* portcls refuses a pin without data ranges, also the one to the speaker (STATUS_RANGE_NOT_FOUND, code 10) */
static KSDATARANGE gSwAudBridgeRange = {
    { sizeof(KSDATARANGE), 0, 0, 0,
      STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
      STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),
      STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) }
};

static PKSDATARANGE gSwAudBridgeRanges[] = { &gSwAudBridgeRange };

static PCPIN_DESCRIPTOR gSwAudWavePins[] = {
    { 1, 1, 0, NULL,
      { 0, NULL, 0, NULL, SIZEOF_ARRAY(gSwAudPinRanges), gSwAudPinRanges, KSPIN_DATAFLOW_IN,
        KSPIN_COMMUNICATION_SINK, &KSCATEGORY_AUDIO, NULL, 0 } },
    { 0, 0, 0, NULL,
      { 0, NULL, 0, NULL, SIZEOF_ARRAY(gSwAudBridgeRanges), gSwAudBridgeRanges, KSPIN_DATAFLOW_OUT,
        KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO, NULL, 0 } }
};

static PCCONNECTION_DESCRIPTOR gSwAudConnections[] = {
    { PCFILTER_NODE, 0, PCFILTER_NODE, 1 }
};

static PCFILTER_DESCRIPTOR gSwAudFilterDesc = {
    0, NULL, sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(gSwAudWavePins), gSwAudWavePins,
    0, 0, NULL, SIZEOF_ARRAY(gSwAudConnections), gSwAudConnections, 0, NULL
};

/* The way from the wave filter to the speaker. Windows looks for a playback device at the far end of a topology filter. */
static PCPIN_DESCRIPTOR gSwAudTopoPins[] = {
    { 0, 0, 0, NULL,
      { 0, NULL, 0, NULL, SIZEOF_ARRAY(gSwAudBridgeRanges), gSwAudBridgeRanges, KSPIN_DATAFLOW_IN,
        KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO, NULL, 0 } },
    { 0, 0, 0, NULL,
      { 0, NULL, 0, NULL, SIZEOF_ARRAY(gSwAudBridgeRanges), gSwAudBridgeRanges, KSPIN_DATAFLOW_OUT,
        KSPIN_COMMUNICATION_NONE, &KSNODETYPE_SPEAKER, NULL, 0 } }
};

static PCFILTER_DESCRIPTOR gSwAudTopoDesc = {
    0, NULL, sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(gSwAudTopoPins), gSwAudTopoPins,
    0, 0, NULL, SIZEOF_ARRAY(gSwAudConnections), gSwAudConnections, 0, NULL
};

class CIowaMiniportTopology : public IMiniportTopology, public CUnknown {
public:
    DECLARE_STD_UNKNOWN();
    CIowaMiniportTopology(PUNKNOWN Outer) : CUnknown(Outer) {}

    STDMETHODIMP_(NTSTATUS) Init(PUNKNOWN UnknownAdapter, PRESOURCELIST ResourceList, PPORTTOPOLOGY Port) {
        UNREFERENCED_PARAMETER(UnknownAdapter); UNREFERENCED_PARAMETER(ResourceList); UNREFERENCED_PARAMETER(Port);
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(NTSTATUS) GetDescription(PPCFILTER_DESCRIPTOR *Description) {
        *Description = &gSwAudTopoDesc;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(NTSTATUS) DataRangeIntersection(ULONG PinId, PKSDATARANGE ClientDataRange, PKSDATARANGE MyDataRange,
                                                  ULONG OutputBufferLength, PVOID ResultantFormat, PULONG ResultantFormatLength) {
        UNREFERENCED_PARAMETER(PinId); UNREFERENCED_PARAMETER(ClientDataRange);
        UNREFERENCED_PARAMETER(MyDataRange); UNREFERENCED_PARAMETER(OutputBufferLength);
        UNREFERENCED_PARAMETER(ResultantFormat); UNREFERENCED_PARAMETER(ResultantFormatLength);
        return STATUS_NOT_IMPLEMENTED;
    }
};

STDMETHODIMP CIowaMiniportTopology::NonDelegatingQueryInterface(REFIID Interface, PVOID *Object) {
    if (IsEqualGUIDAligned(Interface, IID_IUnknown) || IsEqualGUIDAligned(Interface, IID_IMiniport) ||
        IsEqualGUIDAligned(Interface, IID_IMiniportTopology)) {
        *Object = PVOID(PMINIPORTTOPOLOGY(this));
        PUNKNOWN(*Object)->AddRef();
        return STATUS_SUCCESS;
    }
    *Object = NULL;
    return STATUS_NOINTERFACE;
}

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
        UNREFERENCED_PARAMETER(Pin);
        if (Capture || !SwAudFormatOk(DataFormat)) return STATUS_NOT_SUPPORTED;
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

/* Takes over the miniport's reference. The port is returned only on success. */
static NTSTATUS SwAudAddFilter(PDEVICE_OBJECT DeviceObject, PIRP Irp, PWSTR Name, REFCLSID PortClass,
                               PUNKNOWN Miniport, PRESOURCELIST ResourceList, PPORT *OutPort)
{
    PPORT port = NULL;
    NTSTATUS status;
    *OutPort = NULL;
    if (Miniport == NULL) return STATUS_INSUFFICIENT_RESOURCES;
    status = PcNewPort(&port, PortClass);
    if (NT_SUCCESS(status)) {
        status = port->Init(DeviceObject, Irp, Miniport, NULL, ResourceList);
        if (NT_SUCCESS(status)) status = PcRegisterSubdevice(DeviceObject, Name, port);
    }
    Miniport->Release(); /* before the port, which it refers to */
    if (NT_SUCCESS(status)) *OutPort = port;
    else if (port != NULL) port->Release();
    return status;
}

static NTSTATUS SwAudStartDevice(PDEVICE_OBJECT DeviceObject, PIRP Irp, PRESOURCELIST ResourceList)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR mem0, mem1, spb = NULL;
    HANDLE codec;
    static WCHAR waveName[] = L"WaveSpeaker", topoName[] = L"TopologySpeaker"; /* the same names as in the INF */
    PPORT wavePort, topoPort;
    CIowaMiniportWaveRT *wave;
    CIowaMiniportTopology *topo;
    USHORT id1 = 0, id2 = 0;
    NTSTATUS status;

    gSwAudHw.ClocksReady = SwAudVerifyApeClocks();
    if (!gSwAudHw.ClocksReady) return STATUS_DEVICE_NOT_READY;

    mem0 = ResourceList->FindTranslatedEntry(CmResourceTypeMemory, 0);
    mem1 = ResourceList->FindTranslatedEntry(CmResourceTypeMemory, 1);
    for (ULONG i = 0; i < ResourceList->NumberOfEntries() && spb == NULL; ++i) {
        spb = ResourceList->FindTranslatedEntry(CmResourceTypeConnection, i);
        if (spb != NULL && (spb->u.Connection.Class != CM_RESOURCE_CONNECTION_CLASS_SERIAL ||
                            spb->u.Connection.Type != CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C)) spb = NULL;
    }
    if (mem0 == NULL || mem1 == NULL || spb == NULL) return STATUS_DEVICE_CONFIGURATION_ERROR;
    gSwAudHw.SpbId.LowPart  = spb->u.Connection.IdLowPart;
    gSwAudHw.SpbId.HighPart = (LONG)spb->u.Connection.IdHighPart;

    status = SwAudOpenSpb(&codec);
    if (!NT_SUCCESS(status)) return status;
    if (!Alc5639Read(codec, ALC5639_REG_VENDOR_ID1, &id1) || id1 != ALC5639_VENDOR_ID1_EXPECTED ||
        !Alc5639Read(codec, ALC5639_REG_VENDOR_ID2, &id2) || id2 != ALC5639_VENDOR_ID2_EXPECTED ||
        !Alc5639Silence(codec)) status = STATUS_DEVICE_HARDWARE_ERROR;
    ZwClose(codec);
    if (!NT_SUCCESS(status)) return status;

    gSwAudHw.AhubLen = mem0->u.Memory.Length;
    gSwAudHw.AdmaLen = mem1->u.Memory.Length;
    gSwAudHw.Ahub = (volatile UCHAR *)MmMapIoSpaceEx(mem0->u.Memory.Start, gSwAudHw.AhubLen, PAGE_READWRITE | PAGE_NOCACHE);
    gSwAudHw.Adma = (volatile UCHAR *)MmMapIoSpaceEx(mem1->u.Memory.Start, gSwAudHw.AdmaLen, PAGE_READWRITE | PAGE_NOCACHE);
    if (gSwAudHw.Ahub == NULL || gSwAudHw.Adma == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    wave = new(NonPagedPoolNx, SWAUD_POOL_TAG) CIowaMiniportWaveRT(NULL);
    if (wave != NULL) wave->AddRef();
    status = SwAudAddFilter(DeviceObject, Irp, waveName, CLSID_PortWaveRT, PUNKNOWN(PMINIPORTWAVERT(wave)), ResourceList, &wavePort);
    if (!NT_SUCCESS(status)) return status;

    topo = new(NonPagedPoolNx, SWAUD_POOL_TAG) CIowaMiniportTopology(NULL);
    if (topo != NULL) topo->AddRef();
    status = SwAudAddFilter(DeviceObject, Irp, topoName, CLSID_PortTopology, PUNKNOWN(PMINIPORTTOPOLOGY(topo)), ResourceList, &topoPort);
    if (NT_SUCCESS(status)) {
        status = PcRegisterPhysicalConnection(DeviceObject, wavePort, 1, topoPort, 0);
        topoPort->Release();
    }
    wavePort->Release();
    return status;
}

static NTSTATUS SwAudAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT PhysicalDeviceObject)
{
    return PcAddAdapterDevice(DriverObject, PhysicalDeviceObject, PCPFNSTARTDEVICE(SwAudStartDevice), 2 /* filters */, 0);
}

static PDRIVER_DISPATCH gSwAudPortPnp;

static NTSTATUS SwAudPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UCHAR minor = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;
    if (minor == IRP_MN_STOP_DEVICE || minor == IRP_MN_SURPRISE_REMOVAL || minor == IRP_MN_REMOVE_DEVICE) SwAudStopDevice();
    return gSwAudPortPnp(DeviceObject, Irp);
}

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    NTSTATUS status;
    KeInitializeSpinLock(&gSwAudHw.Lock);
    status = PcInitializeAdapterDriver(DriverObject, RegistryPath, PDRIVER_ADD_DEVICE(SwAudAddDevice));
    if (NT_SUCCESS(status)) {
        gSwAudPortPnp = DriverObject->MajorFunction[IRP_MJ_PNP];
        DriverObject->MajorFunction[IRP_MJ_PNP] = SwAudPnp;
    }
    return status;
}
