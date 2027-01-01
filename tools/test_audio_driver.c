// gcc -x c++ -std=gnu++17 -fshort-wchar -Wall -Wextra -Werror -Wno-unused-parameter -Wno-multichar -Wno-missing-field-initializers -Itools/host-portcls tools/test_audio_driver.c -lstdc++ -o /tmp/test_audio_driver && /tmp/test_audio_driver
// SPDX-License-Identifier: GPL-2.0-only
// Runs the whole audio driver on a pretend PortCls with a simulated codec: the start, a failure at every step of it, and streams
// with pauses, a clock and a DMA that runs in simulated time, and a device that stops or disappears while it plays.
// It also runs the unchanged tools/winpe/play-silence.c on all that. Whether Windows then offers a playback device, and the sound itself, are not tested.
#include <stdarg.h>
#include <initializer_list>
#include "../drivers-iowa/SwitchAudio/SwitchAudio.cpp"

static int step, fail_at, clocks_on = 1, codec_dead;
static u16_t codec[256];
bool host_fails() { return ++step == fail_at; }

// Time in ticks of 1/19200000 s: one byte of sound takes 100.
static LONGLONG now, played; // how long the DMA has run since it was enabled, in its own ticks
static int speed = 1000;     // of the DMA, in 1/1000
static int deaf;             // the DMA ignores a pause
static ULONG xfer_start;
// Registers: one page for each block. The driver must not touch AHUB and ADMA while their clock is off: that hangs the chip.
static ULONG pages[4][0x2000 / 4];
static int mapped[4];
#define DMA(name) pages[3][ADMA_##name / 4]
static int dma_runs() { return (DMA(GLOBAL_CMD) & DMA(CH0_CMD) & 1) && ((DMA(CH0_CTRL) & ADMA_CTRL_PAUSE) == 0 || deaf); }
static int stall, enables, resumed; // the DMA hangs: 1 = in all of the first stream, 2 = in the first stream after its pause
static void pass(LONGLONG ticks) { now += ticks; if (dma_runs() && !(enables == 1 && (stall == 1 || (stall == 2 && resumed)))) played += ticks * speed / 1000; }
LARGE_INTEGER KeQueryPerformanceCounter(LARGE_INTEGER *frequency) {
    LARGE_INTEGER t; t.QuadPart = now;
    if (frequency) frequency->QuadPart = 19200000;
    return t;
}
void KeStallExecutionProcessor(ULONG us) { assert(us <= 50); pass(us * 19); }
volatile UCHAR *host_map(ULONGLONG address, size_t bytes) {
    static const ULONGLONG base[] = { 0x60006000, 0x7000E000, 0x702D0000, 0x702E2000 };
    for (int i = 0; i < 4; i++) if (address >= base[i] && address + bytes <= base[i] + sizeof pages[i]) {
        assert(i < 2 || clocks_on);
        mapped[i]++;
        return (UCHAR *)pages[i] + (address - base[i]);
    }
    assert(!"unknown address");
    return NULL;
}
static int page_of(volatile void *a) { return (int)(((uintptr_t)a - (uintptr_t)pages) / sizeof pages[0]); }
void host_unmap(PVOID a, size_t bytes) { assert(bytes == (page_of(a) < 2 ? 4 : page_of(a) == 2 ? 0x2000 : 0x1000)); mapped[page_of(a)]--; }
ULONG host_read(volatile ULONG *a) {
    assert(mapped[page_of(a)] > 0);
    if (a == &DMA(CH0_XFER_STATUS)) return 0xABC00000u | (xfer_start + (ULONG)(DMA(CH0_TC) ? played / 100 / DMA(CH0_TC) : 0)) % 0x10000;
    if (a == &DMA(CH0_STATUS)) return dma_runs() ? 1 : ADMA_STATUS_PAUSED;
    return *a;
}
void host_write(volatile ULONG *a, ULONG v) {
    assert(page_of(a) == 3 && mapped[3] > 0 && gSwAudHw.Lock == 2);
    if (a == &DMA(CH0_CMD) && v) played = 0, enables++, resumed = 0;
    if (a == &DMA(CH0_CTRL) && DMA(CH0_CMD) && !(v & ADMA_CTRL_PAUSE)) resumed = 1;
    if (dma_runs()) assert(a == &DMA(CH0_CMD) || a == &DMA(CH0_CTRL)); // the rest may not change under a running DMA
    *a = v;
}
static int silent() { return (codec[1] & 0x8080) == 0x8080 && (codec[2] & 0x8080) == 0x8080 && !(codec[0x61] & 1); }
static struct { PCWSTR name; ULONG value; } records[16];
NTSTATUS RtlWriteRegistryValue(ULONG where, PCWSTR, PCWSTR name, ULONG type, PVOID data, ULONG bytes) {
    assert(where == RTL_REGISTRY_DEVICEMAP && type == REG_DWORD && bytes == 4 && gSwAudHw.Lock == 1);
    for (auto &r : records) if (!r.name || r.name == name) { r.name = name; r.value = *(ULONG *)data; return STATUS_SUCCESS; }
    assert(!"too many records");
    return STATUS_SUCCESS;
}
int host_codec(const UCHAR *out, ULONG bytes, UCHAR *in) {
    assert(gSwAudHw.Lock == 1); // waiting is not allowed while holding the lock
    pass(5000);
    if (codec_dead || host_fails()) return 0;
    if (in) { assert(bytes == 1); in[0] = (UCHAR)(codec[out[0]] >> 8); in[1] = (UCHAR)codec[out[0]]; return 1; }
    assert(bytes == 3);
    codec[out[0]] = (u16_t)(out[1] << 8 | out[2]);
    return 1;
}

struct Resources final : IResourceList {
    CM_PARTIAL_RESOURCE_DESCRIPTOR list[3] = {};
    Resources() {
        list[0].Type = list[1].Type = CmResourceTypeMemory; list[2].Type = CmResourceTypeConnection;
        list[0].u.Memory.Start.QuadPart = 0x702D0000; list[0].u.Memory.Length = 0x2000;
        list[1].u.Memory.Start.QuadPart = 0x702E2000; list[1].u.Memory.Length = 0x1000;
        list[2].u.Connection = { 2, 1, 7, 0 };
    }
    NTSTATUS QueryInterface(REFIID, PVOID *) override { return STATUS_NOINTERFACE; }
    ULONG AddRef() override { return 1; }
    ULONG Release() override { return 1; }
    ULONG NumberOfEntries() override { return 3; }
    PCM_PARTIAL_RESOURCE_DESCRIPTOR FindTranslatedEntry(int type, ULONG index) override {
        for (auto &entry : list) if (entry.Type == type && index-- == 0) return &entry;
        return NULL;
    }
} resources;

// A port keeps its miniport and asks it for the filter, like the real one.
struct Port final : IPort, CUnknown {
    int type; IUnknown *miniport = NULL; PPCFILTER_DESCRIPTOR filter = NULL;
    LONG inner = 0; bool closing = false; // the wave miniport refers back to its port; assumed here: that alone does not keep the port
    Port(int t) : CUnknown(NULL), type(t) { References = 1; }
    NTSTATUS NonDelegatingQueryInterface(REFIID, PVOID *) { return STATUS_NOINTERFACE; }
    NTSTATUS QueryInterface(REFIID, PVOID *) override { return STATUS_NOINTERFACE; }
    ULONG AddRef() override { return (ULONG)++References; }
    ULONG Release() override {
        assert(References > 0);
        if (--References != inner || closing) return (ULONG)References;
        closing = true;
        if (miniport) miniport->Release();
        delete this;
        return 0;
    }
    NTSTATUS Init(PDEVICE_OBJECT, PIRP, PUNKNOWN mini, PUNKNOWN, PRESOURCELIST list) override {
        bool wave = type == ID_CLSID_PortWaveRT;
        PVOID object;
        if (host_fails()) return STATUS_INSUFFICIENT_RESOURCES;
        assert(mini->QueryInterface(wave ? IID_IMiniportTopology : IID_IMiniportWaveRT, &object) == STATUS_NOINTERFACE && !object);
        assert(mini->QueryInterface(wave ? IID_IMiniportWaveRT : IID_IMiniportTopology, &object) == STATUS_SUCCESS);
        miniport = (IUnknown *)object;
        NTSTATUS status = wave ? ((IMiniportWaveRT *)object)->Init(NULL, list, this) : ((IMiniportTopology *)object)->Init(NULL, list, this);
        inner = wave;
        assert(NT_SUCCESS(status) && ((IMiniport *)object)->GetDescription(&filter) == STATUS_SUCCESS);
        assert(filter->PinSize == sizeof(PCPIN_DESCRIPTOR) && filter->PinCount == 2);
        for (ULONG i = 0; i < filter->PinCount; i++) { // the real one refuses such a pin with 0xC000028C
            const KSPIN_DESCRIPTOR &pin = filter->Pins[i].KsPinDescriptor;
            assert(pin.DataRangesCount && pin.DataRanges[0]->FormatSize >= sizeof(KSDATARANGE) && pin.Category);
        }
        for (ULONG i = 0; i < filter->ConnectionCount; i++) { // from an input pin to an output pin
            const PCCONNECTION_DESCRIPTOR &c = filter->Connections[i];
            assert(filter->Pins[c.FromNodePin].KsPinDescriptor.DataFlow == KSPIN_DATAFLOW_IN);
            assert(filter->Pins[c.ToNodePin].KsPinDescriptor.DataFlow == KSPIN_DATAFLOW_OUT);
        }
        return STATUS_SUCCESS;
    }
};

static struct { Port *port; WCHAR name[32]; } filters[4];
static ULONG filter_count, max_objects, connections;
static PCPFNSTARTDEVICE start;
NTSTATUS PcNewPort(PPORT *port, REFCLSID type) {
    if (host_fails()) return STATUS_INSUFFICIENT_RESOURCES;
    *port = new(NonPagedPoolNx, 0) Port(type.id);
    return *port ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}
NTSTATUS PcRegisterSubdevice(PDEVICE_OBJECT, PWSTR name, PUNKNOWN port) {
    if (host_fails()) return STATUS_INSUFFICIENT_RESOURCES;
    assert(filter_count < max_objects);
    int i = 0;
    do filters[filter_count].name[i] = name[i]; while (name[i++]);
    filters[filter_count].port = static_cast<Port *>(static_cast<IPort *>(port));
    filters[filter_count++].port->AddRef();
    return STATUS_SUCCESS;
}
NTSTATUS PcRegisterPhysicalConnection(PDEVICE_OBJECT, PUNKNOWN from, ULONG from_pin, PUNKNOWN to, ULONG to_pin) {
    if (host_fails()) return STATUS_INSUFFICIENT_RESOURCES;
    assert(filter_count == 2 && from == static_cast<IPort *>(filters[0].port) && to == static_cast<IPort *>(filters[1].port));
    const KSPIN_DESCRIPTOR &out = filters[0].port->filter->Pins[from_pin].KsPinDescriptor, &in = filters[1].port->filter->Pins[to_pin].KsPinDescriptor;
    assert(out.DataFlow == KSPIN_DATAFLOW_OUT && in.DataFlow == KSPIN_DATAFLOW_IN);
    assert(out.Communication == KSPIN_COMMUNICATION_NONE && in.Communication == KSPIN_COMMUNICATION_NONE);
    // What is left at the far end is the speaker, and nothing else claims to be one.
    assert(filters[1].port->filter->Pins[!to_pin].KsPinDescriptor.Category->id == ID_KSNODETYPE_SPEAKER);
    assert(out.Category->id != ID_KSNODETYPE_SPEAKER && in.Category->id != ID_KSNODETYPE_SPEAKER);
    connections++;
    return STATUS_SUCCESS;
}
NTSTATUS PcAddAdapterDevice(PDRIVER_OBJECT, PDEVICE_OBJECT, PCPFNSTARTDEVICE fn, ULONG max, ULONG) { start = fn; max_objects = max; return STATUS_SUCCESS; }
NTSTATUS PcInitializeAdapterDriver(PDRIVER_OBJECT, PUNICODE_STRING, PDRIVER_ADD_DEVICE add) {
    return add(NULL, NULL);
}

static DRIVER_OBJECT driver;
static int passed_on;
static NTSTATUS port_pnp(PDEVICE_OBJECT, PIRP) { passed_on++; return STATUS_SUCCESS; }
static void pnp(int minor) {
    IRP irp = { { (UCHAR)minor } };
    int before = passed_on;
    assert(driver.MajorFunction[IRP_MJ_PNP](NULL, &irp) == STATUS_SUCCESS && passed_on == before + 1);
}
static void remove_device() {
    pnp(IRP_MN_REMOVE_DEVICE);
    for (int i = 0; i < 4; i++) assert(!mapped[i]);
    assert(!(DMA(CH0_CMD) & 1));
    while (filter_count) filters[--filter_count].port->Release();
    assert(host_objects == 0 && host_open_handles == 0);
    assert(gSwAudHw.Lock == 1 && !gSwAudHw.Running);
}
static NTSTATUS begin(int fail) {
    memset(codec, 0, sizeof codec);
    codec[0xFE] = 0x10EC; codec[0xFF] = 0x6231; codec[0x61] = 0x9801; codec[0x74] = 0x0800; codec[0x8C] = 0x0228;
    step = 0; fail_at = fail; connections = 0;
    return start(NULL, NULL, &resources);
}

// The INF must name the same filters, or Windows never creates their interfaces.
static void names() {
    char text[8192] = {}, line[128];
    FILE *inf = fopen("drivers-iowa/SwitchAudio/SwitchAudio.inf", "rb");
    assert(inf && fread(text, 1, sizeof text - 1, inf));
    fclose(inf);
    for (ULONG i = 0; i < filter_count; i++) {
        const char *key = i ? "KSNAME_Topology" : "KSNAME_Wave";
        char name[32] = {}, *found = strstr(text, "[Strings]");
        for (int c = 0; filters[i].name[c]; c++) name[c] = (char)filters[i].name[c];
        assert(found && (found = strstr(found, key)) && sscanf(found, "%*s = \"%31[^\"]", line) == 1 && !strcmp(line, name));
        snprintf(line, sizeof line, "AddInterface = %%KSCATEGORY_%s%%, %%%s%%", i ? "TOPOLOGY" : "RENDER", key);
        assert(strstr(text, line));
    }
}

struct PortStream final : IPortWaveRTStream {
    int references = 0, pages = 0, mapped = 0; MDL mdl; UCHAR memory[65536];
    NTSTATUS QueryInterface(REFIID, PVOID *) override { return STATUS_NOINTERFACE; }
    ULONG AddRef() override { return (ULONG)++references; }
    ULONG Release() override { return (ULONG)--references; }
    PMDL AllocateContiguousPagesForMdl(PHYSICAL_ADDRESS, PHYSICAL_ADDRESS high, size_t bytes) override {
        assert(high.QuadPart == 0xFFFFFFFF && bytes <= sizeof memory);
        return host_fails() ? NULL : (pages++, &mdl);
    }
    PVOID MapAllocatedPages(PMDL, MEMORY_CACHING_TYPE type) override { assert(type == MmWriteCombined); return host_fails() ? NULL : (mapped++, memory); }
    VOID UnmapAllocatedPages(PVOID, PMDL) override { mapped--; }
    VOID FreePagesFromMdl(PMDL) override { if (freeing) freeing(); pages--; }
    void (*freeing)() = NULL;
};

static KSDATAFORMAT_WAVEFORMATEX format() {
    KSDATAFORMAT_WAVEFORMATEX f = {};
    f.DataFormat.FormatSize = sizeof f;
    f.DataFormat.MajorFormat = KSDATAFORMAT_TYPE_AUDIO; f.DataFormat.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    f.DataFormat.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
    f.WaveFormatEx = { WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0 };
    return f;
}
static KSDATAFORMAT_WAVEFORMATEX good = format();
static IMiniportWaveRT *wave() { return (IMiniportWaveRT *)filters[0].port->miniport; }
static NTSTATUS open(PMINIPORTWAVERTSTREAM *s, PortStream *port) { return wave()->NewStream(s, port, 0, FALSE, &good.DataFormat); }
static NTSTATUS buffer(PMINIPORTWAVERTSTREAM s, PMDL *mdl) {
    ULONG bytes, offset; MEMORY_CACHING_TYPE type;
    NTSTATUS status = s->AllocateAudioBuffer(19200, mdl, &bytes, &offset, &type);
    if (NT_SUCCESS(status)) assert(bytes == 18944 && !offset && type == MmWriteCombined); // 8 periods of whole 64 byte blocks
    return status;
}
enum { PERIOD = 18944 / 8 };
static ULONG position(PMINIPORTWAVERTSTREAM s) {
    KSAUDIO_POSITION p;
    assert(s->GetPosition(&p) == STATUS_SUCCESS && p.PlayOffset < 18944 && p.PlayOffset % 4 == 0);
    assert(p.WriteOffset == (p.PlayOffset + PERIOD) % 18944);
    return (ULONG)p.PlayOffset;
}
static ULONG truth() { return (ULONG)(played / 100 % 18944); }
static int ahead(ULONG of, ULONG than) { return ((int)(of + 18944 + 18944 / 2 - than) % 18944) - 18944 / 2; } // around the ring

static PortStream port;
static void stream(int fail) { // whatever Windows or the codec refuses
    PMINIPORTWAVERTSTREAM s;
    PMDL mdl;
    assert(begin(0) == STATUS_SUCCESS);
    step = 0; fail_at = fail;
    if (NT_SUCCESS(open(&s, &port))) {
        assert(s->SetState(KSSTATE_RUN) == STATUS_INVALID_DEVICE_STATE && !dma_runs()); // nothing to play from yet
        if (NT_SUCCESS(buffer(s, &mdl))) {
            static const KSSTATE states[] = { KSSTATE_ACQUIRE, KSSTATE_PAUSE, KSSTATE_RUN, KSSTATE_PAUSE, KSSTATE_RUN, KSSTATE_STOP };
            for (KSSTATE state : states) {
                NTSTATUS status = s->SetState(state);
                assert(dma_runs() == (state == KSSTATE_RUN && NT_SUCCESS(status)));
                if (!fail) assert(NT_SUCCESS(status));
#ifndef SWITCH_AUDIO_SPEAKER
                assert(fail || silent()); // the normal build never makes a sound
#endif
                pass(3000000);
                position(s);
            }
        }
        s->Release();
    }
    if (!fail) assert(silent());
    assert(!port.references && !port.pages && !port.mapped);
    remove_device();
}

static PMINIPORTWAVERTSTREAM playing(PMDL *mdl) {
    PMINIPORTWAVERTSTREAM s;
    fail_at = 0;
    assert(NT_SUCCESS(open(&s, &port)) && NT_SUCCESS(buffer(s, mdl)) && NT_SUCCESS(s->SetState(KSSTATE_RUN)) && dma_runs());
    return s;
}

// The position against what the DMA really does, looked at in uneven steps. Returns the largest error in bytes.
static int timing(int dma_speed, int longest) {
    PMDL mdl;
    int worst = 0, pauses = 0;
    unsigned random = 1;
    speed = dma_speed;
    xfer_start = 65400; // so that the 16 bit counter wraps on the way
    assert(begin(0) == STATUS_SUCCESS);
    PMINIPORTWAVERTSTREAM s = playing(&mdl);
    ULONG last = position(s);
    for (int i = 0; i < 20000; i++) {
        random = random * 1103515245 + 12345;
        pass((random >> 8) % (unsigned)longest);
        ULONG at = position(s);
        int error = abs(ahead(at, truth()));
        assert(ahead(at, last) >= 0); // never backwards
        if (error > worst) worst = error;
        last = at;
        if (i % 97 == 0) { // a pause of any length keeps the position
            assert(NT_SUCCESS(s->SetState(KSSTATE_PAUSE)) && !dma_runs() && silent());
            last = position(s);
            assert(abs(ahead(last, truth())) <= worst + 8);
            pass(random % 50000000);
            assert(position(s) == last && NT_SUCCESS(s->SetState(KSSTATE_RUN)) && dma_runs());
            pauses++;
        }
    }
    assert(pauses > 200 && played / 100 / PERIOD > 200);
    assert(NT_SUCCESS(s->SetState(KSSTATE_STOP)) && !dma_runs() && position(s) == 0);
    assert(NT_SUCCESS(s->SetState(KSSTATE_RUN)) && abs(ahead(position(s), truth())) <= 8); // from the start again
    s->Release();
    remove_device();
    speed = 1000; xfer_start = 0;
    return worst;
}

static void lifecycle() {
    PMINIPORTWAVERTSTREAM s, other;
    PMDL mdl, mdl2;
    static PortStream port2;
    // The buffer is freed while it plays, or twice asked for; the DMA must be off before the memory goes.
    assert(begin(0) == STATUS_SUCCESS);
    s = playing(&mdl);
    assert(buffer(s, &mdl2) == STATUS_DEVICE_BUSY && port.pages == 1);
    port.freeing = []() { assert(!dma_runs()); };
    s->FreeAudioBuffer(mdl, 18944);
    assert(!port.pages && s->SetState(KSSTATE_RUN) == STATUS_INVALID_DEVICE_STATE && !dma_runs());
    s->Release();
    s = playing(&mdl);
    s->Release(); // without a stop
    assert(!port.pages && !dma_runs());
    // Two streams: the second one does not take the DMA, and its end does not stop the first one.
    s = playing(&mdl);
    assert(NT_SUCCESS(open(&other, &port2)) && NT_SUCCESS(buffer(other, &mdl2)));
    assert(other->SetState(KSSTATE_RUN) == STATUS_DEVICE_BUSY && dma_runs() && position(other) == 0);
    other->Release();
    assert(dma_runs() && !port2.pages);
    // The DMA does not confirm a pause: it is stopped instead, and the next start works.
    deaf = 1;
    assert(NT_SUCCESS(s->SetState(KSSTATE_PAUSE)) && !dma_runs() && position(s) == 0);
    deaf = 0;
    assert(NT_SUCCESS(s->SetState(KSSTATE_RUN)) && dma_runs());
    // The codec stops answering: no start, and a stop still stops the DMA.
    codec_dead = 1;
    assert(NT_SUCCESS(s->SetState(KSSTATE_STOP)) && !dma_runs() && !NT_SUCCESS(s->SetState(KSSTATE_RUN)) && !dma_runs());
    codec_dead = 0;
    s->Release();
    remove_device();
    // The device stops or goes away while a stream plays or is paused. The stream touches nothing any more, and can play after a new start.
    for (int minor : { (int)IRP_MN_STOP_DEVICE, (int)IRP_MN_SURPRISE_REMOVAL, (int)IRP_MN_REMOVE_DEVICE }) for (int paused = 0; paused < 2; paused++) {
        assert(begin(0) == STATUS_SUCCESS);
        s = playing(&mdl);
        if (paused) s->SetState(KSSTATE_PAUSE);
        pnp(minor);
        assert(!(DMA(CH0_CMD) & 1) && silent() && !mapped[2] && !mapped[3] && position(s) == 0);
        step = 0;
        if (!paused) assert(NT_SUCCESS(s->SetState(KSSTATE_PAUSE)));
        assert(s->SetState(KSSTATE_RUN) == STATUS_DEVICE_NOT_READY && NT_SUCCESS(s->SetState(KSSTATE_STOP)) && !step); // no codec either
        if (minor == IRP_MN_STOP_DEVICE) { // the port of the real Windows may register its filters anew here; not tested
            while (filter_count) filters[--filter_count].port->Release();
            assert(begin(0) == STATUS_SUCCESS && NT_SUCCESS(s->SetState(KSSTATE_RUN)) && dma_runs());
        }
        s->Release();
        remove_device();
    }
    port.freeing = NULL;
}

static void formats() {
    struct { KSDATAFORMAT_WAVEFORMATEX f; UCHAR more[32]; } f;
    PMINIPORTWAVERTSTREAM s;
    auto refused = [&]() { return wave()->NewStream(&s, &port, 0, FALSE, &f.f.DataFormat) == STATUS_NOT_SUPPORTED; };
    assert(begin(0) == STATUS_SUCCESS);
    assert(wave()->NewStream(&s, &port, 0, FALSE, NULL) == STATUS_NOT_SUPPORTED);
    assert(wave()->NewStream(&s, &port, 0, TRUE, &good.DataFormat) == STATUS_NOT_SUPPORTED);
    f.f = good; f.f.DataFormat.FormatSize--; assert(refused());
    f.f = good; f.f.DataFormat.MajorFormat.id = 0; assert(refused());
    f.f = good; f.f.DataFormat.Specifier.id = 0; assert(refused());
    f.f = good; f.f.WaveFormatEx.nChannels = 1; assert(refused());
    f.f = good; f.f.WaveFormatEx.nSamplesPerSec = 44100; assert(refused());
    f.f = good; f.f.WaveFormatEx.wBitsPerSample = 24; assert(refused());
    f.f = good; f.f.WaveFormatEx.wFormatTag = 3; assert(refused()); // floating point
    f.f = good; f.f.WaveFormatEx.wFormatTag = WAVE_FORMAT_EXTENSIBLE; assert(refused()); // and the rest is missing
    PWAVEFORMATEXTENSIBLE e = (PWAVEFORMATEXTENSIBLE)&f.f.WaveFormatEx;
    f.f.DataFormat.FormatSize = sizeof(KSDATAFORMAT) + sizeof *e; e->Samples.wValidBitsPerSample = 16; e->SubFormat = KSDATAFORMAT_SUBTYPE_ANALOG;
    assert(refused());
    e->SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    assert(NT_SUCCESS(wave()->NewStream(&s, &port, 0, FALSE, &f.f.DataFormat)) && NT_SUCCESS(s->SetFormat(&f.f.DataFormat)));
    e->Samples.wValidBitsPerSample = 12;
    assert(s->SetFormat(&f.f.DataFormat) == STATUS_NOT_SUPPORTED);
    s->Release();
    remove_device();
}

// The program that plays silence on the console, unchanged, on the driver above.
static char said[2000];
static int call, call_fails;
static PMINIPORTWAVERTSTREAM pin;
static PMDL pin_mdl;
static int host_printf(const char *text, ...) {
    va_list a;
    va_start(a, text);
    vsnprintf(said + strlen(said), sizeof said - strlen(said), text, a);
    va_end(a);
    return 0;
}
typedef ULONG DWORD;
typedef int BOOL;
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
enum { OPEN_EXISTING = 3, FILE_ATTRIBUTE_NORMAL = 128, IOCTL_KS_PROPERTY = 0x2F0003, CM_GET_DEVICE_INTERFACE_LIST_PRESENT = 0 };
static bool refused() { return ++call == call_fails; }
static ULONG GetLastError() { return 31; }
static void QueryPerformanceFrequency(LARGE_INTEGER *f) { KeQueryPerformanceCounter(f); }
static void QueryPerformanceCounter(LARGE_INTEGER *t) { *t = KeQueryPerformanceCounter(NULL); }
static void Sleep(ULONG ms) { pass(ms * 19200 + now % 7000); }
static size_t wcslen16(const WCHAR *s) { size_t n = 0; while (s[n]) n++; return n; }
static const WCHAR *wcsrchr16(const WCHAR *s, WCHAR c) { const WCHAR *last = NULL; for (; *s; s++) if (*s == c) last = s; return last; }
static int wcscmp16(const WCHAR *a, const WCHAR *b) { while (*a && *a == *b) a++, b++; return *a != *b; }
static ULONG CM_Get_Device_Interface_ListW(const GUID *kind, void *, WCHAR *list, ULONG, ULONG) {
    static const WCHAR devices[] = L"\\\\?\\other#{guid}\\Wave\0\\\\?\\ACPI#IOWA0C01#0#{guid}\\WaveSpeaker\0";
    assert(kind->id == ID_KSCATEGORY_AUDIO);
    if (refused()) return 1;
    memcpy(list, devices, sizeof devices);
    return 0;
}
static HANDLE CreateFileW(const WCHAR *path, ULONG, ULONG, void *, ULONG, ULONG, void *) {
    assert(!wcscmp16(wcsrchr16(path, '\\') + 1, filters[0].name));
    return refused() ? INVALID_HANDLE_VALUE : &filters[0];
}
static void CloseHandle(HANDLE h) { if (h == pin && pin) { pin->Release(); pin = NULL; } }
static NTSTATUS NtCreateFile(PHANDLE h, ULONG, const UNICODE_STRING *const *name, IO_STATUS_BLOCK *, void *, ULONG, ULONG, ULONG, ULONG, void *, ULONG) {
    struct { KSPIN_CONNECT connect; KSDATAFORMAT_WAVEFORMATEX format; } want;
    const size_t text = 39 * sizeof(WCHAR);
    assert((*name)->Length == text + sizeof want && !memcmp((*name)->Buffer, KSSTRING_Pin L"\\", text) && !pin);
    memcpy(&want, (const char *)(*name)->Buffer + text, sizeof want);
    assert(want.connect.PinId == 0 && filters[0].port->filter->Pins[0].KsPinDescriptor.Communication == KSPIN_COMMUNICATION_SINK);
    if (refused()) return STATUS_DEVICE_BUSY;
    NTSTATUS status = wave()->NewStream(&pin, &port, want.connect.PinId, FALSE, &want.format.DataFormat);
    *h = pin;
    return status;
}
static BOOL DeviceIoControl(HANDLE h, ULONG code, void *in, ULONG, void *out, ULONG out_bytes, DWORD *, void *) {
    KSPROPERTY *p = (KSPROPERTY *)in;
    assert(h == pin && code == IOCTL_KS_PROPERTY);
    if (refused()) return 0;
    if (p->Set.id == ID_KSPROPSETID_Connection) return assert(p->Flags == KSPROPERTY_TYPE_SET), NT_SUCCESS(pin->SetState(*(KSSTATE *)out));
    assert(p->Flags == KSPROPERTY_TYPE_GET);
    if (p->Set.id == ID_KSPROPSETID_Audio) return assert(out_bytes == sizeof(KSAUDIO_POSITION)), NT_SUCCESS(pin->GetPosition((KSAUDIO_POSITION *)out));
    struct { PVOID address; ULONG bytes; BOOL barrier; } *buffer = (decltype(buffer))out;
    struct { KSPROPERTY property; PVOID address; ULONG bytes; } *request = (decltype(request))in;
    assert(p->Set.id == ID_KSPROPSETID_RtAudio && p->Id == 1 && out_bytes == sizeof *buffer);
    ULONG offset; MEMORY_CACHING_TYPE type;
    NTSTATUS status = pin->AllocateAudioBuffer(request->bytes, &pin_mdl, &buffer->bytes, &offset, &type);
    buffer->address = port.memory;
    return NT_SUCCESS(status);
}
#undef InitializeObjectAttributes
#define OBJECT_ATTRIBUTES const UNICODE_STRING *
#define InitializeObjectAttributes(o, name, flags, root, security) (assert(root == &filters[0]), *(o) = (name))
#define wcsrchr wcsrchr16
#define wcslen wcslen16
#define _wcsicmp wcscmp16
#define printf host_printf
#define setvbuf(...) ((void)0)
#define main play_main
#define failed play_failed
#define position play_position
#define start play_start
#define buffer play_buffer
#include "winpe/play-silence.c"
#undef printf
#undef main
#undef failed
#undef position
#undef start
#undef buffer

static int play(int fail, int dma_speed) {
    said[0] = 0; call = 0; call_fails = fail; speed = dma_speed; enables = 0;
#ifdef IOWA_AUDIO_TEST
    gSwAudStops = 0;
#endif
    assert(begin(0) == STATUS_SUCCESS);
    int status = play_main();
    const char *show = getenv("SHOW"); // 1000: tools/winpe/testdata/silence.txt, 0: silence-stuck.txt
    if (show && !fail && atoi(show) == dma_speed) fputs(said, stdout);
    CloseHandle(pin); // Windows does this when the program ends
    assert(!port.pages && !port.mapped && silent());
    remove_device();
    speed = 1000;
    return status;
}
#ifdef IOWA_AUDIO_TEST
static ULONG counted(PCWSTR name = L"DmaPeriods") { for (auto &r : records) if (r.name && !wcscmp16(r.name, name)) return r.value & 0xFFFF; return ~0u; }
static bool near(ULONG periods, ULONG want) { return periods >= want - 7 && periods <= want + 8; } // 162 of 2368 bytes in two seconds
#endif
static void silence() {
    assert(play(0, 1000) == 0 && strstr(said, "audio: finished"));
    const int calls = call;
#ifdef IOWA_AUDIO_TEST
    assert(near(counted(), 162) && near(counted(L"Stop1Periods"), 324) && near(counted(L"Stop2Periods"), 162));
    ULONG found = 0;
    for (auto &r : records) if (r.name) {
        if (!wcscmp16(r.name, L"Stops")) assert(r.value == 2), found++;
        if (!wcscmp16(r.name, L"SpeakerVolume") || !wcscmp16(r.name, L"HeadphoneVolume")) assert((r.value & 0x8080) == 0x8080), found++;
        if (!wcscmp16(r.name, L"DmaGlobal") || !wcscmp16(r.name, L"DmaCommand")) assert(r.value == 1), found++;
    }
    assert(found == 5);
#endif
    // Whatever is refused, it says so, and the driver cleans up. Most calls only ask for the position, so not each of them.
    for (int i = 1; i < calls; i += i < 20 ? 1 : 211) assert(play(i, 1000) == 1 && strstr(said, " failed, error") && !strstr(said, "finished"));
    // A DMA that stands still or is too slow shows up in the speed.
    int rate[2];
    for (int i = 1; i >= 0; i--) assert(play(0, i * 900) == 0 && sscanf(strstr(said, "run: "), "run: %d", &rate[i]) == 1);
#ifdef IOWA_AUDIO_TEST
    assert(counted() == 0 && counted(L"Stop1Periods") == 0 && counted(L"Stop2Periods") == 0); // and in the record of the driver
#endif
    // The first stream hangs and the last one is healthy: the lines of the first one and its own record show it, DmaPeriods does not.
    for (stall = 1; stall <= 2; stall++) {
        int first, resumed_rate, second;
        assert(play(0, 1000) == 0 && sscanf(strstr(said, "first run: "), "first run: %d", &first) == 1);
        assert(sscanf(strstr(said, "after the pause: "), "after the pause: %d", &resumed_rate) == 1);
        assert(sscanf(strstr(said, "second stream: "), "second stream: %d", &second) == 1 && second > 191000);
        assert(resumed_rate < 1300 && (stall == 1 ? first < 1300 : first > 191000));
#ifdef IOWA_AUDIO_TEST
        assert(near(counted(), 162) && near(counted(L"Stop2Periods"), 162) && (stall == 1 ? counted(L"Stop1Periods") == 0 : near(counted(L"Stop1Periods"), 162)));
#endif
    }
    stall = 0;
    assert(rate[0] < 1200 && rate[1] > 171000 && rate[1] < 175000); // 1200: one period in two seconds
}

int main() {
    int steps, exact, drift;
    driver.MajorFunction[IRP_MJ_PNP] = port_pnp;
    pages[0][CAR_CLK_OUT_ENB_L / 4] = CAR_L_I2S0_BIT; pages[0][CAR_CLK_OUT_ENB_V / 4] = CAR_V_D_AUDIO_BIT;
    pages[0][CAR_CLK_OUT_ENB_Y / 4] = CAR_Y_APE_BIT; pages[1][0x438 / 4] = PMC_PG_AUD_BIT;
    assert(DriverEntry(&driver, NULL) == STATUS_SUCCESS && start);
    pnp(IRP_MN_REMOVE_DEVICE); // without ever having started
    assert(begin(0) == STATUS_SUCCESS && filter_count == 2 && max_objects == 2 && connections == 1 && silent());
    names();
    steps = step;
    remove_device();
    for (int i = 1; i <= steps; i++) { // whatever Windows or the codec refuses: the start fails, and nothing is left behind
        assert(!NT_SUCCESS(begin(i)) && !connections);
        remove_device();
    }
    for (int i = 0; i < 60; i++) stream(i);
    formats();
    lifecycle();
    exact = timing(1000, 230000); // at most 12 ms between two looks
    drift = timing(1002, 230000);
    assert(exact <= 4 && drift < 400 && timing(998, 230000) < 400); // 400 bytes are 2 ms
    assert(timing(1010, 600000) < PERIOD && timing(990, 600000) < PERIOD);
    silence();
    clocks_on = 0; pages[0][CAR_CLK_OUT_ENB_Y / 4] = 0;
    assert(begin(0) == STATUS_DEVICE_NOT_READY && !step); // asks nobody, touches nothing
    remove_device();
    printf("audio driver: PASS, %d steps of the start refused one by one, position off by %d bytes (%d with a clock that is off by 0.2 %%)\n",
           steps, exact, drift);
}
