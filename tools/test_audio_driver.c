// gcc -x c++ -std=gnu++17 -fshort-wchar -Wall -Wextra -Werror -Wno-unused-parameter -Wno-multichar -Wno-missing-field-initializers -Itools/host-portcls tools/test_audio_driver.c -lstdc++ -o /tmp/test_audio_driver && /tmp/test_audio_driver
// SPDX-License-Identifier: GPL-2.0-only
// Runs the whole audio driver on a pretend PortCls with a simulated codec: the start, a failure at every step of it, and a stream.
// Whether Windows then offers a playback device, and the sound itself, are not tested.
#include "../drivers-iowa/SwitchAudio/SwitchAudio.cpp"

static int step, fail_at, clocks_on = 1, codec_dead;
static u16_t codec[256];
bool host_fails() { return ++step == fail_at; }

// Registers: one page for each block. The driver must not touch AHUB and ADMA while their clock is off: that hangs the chip.
static ULONG pages[4][0x2000 / 4];
volatile UCHAR *host_map(ULONGLONG address, size_t bytes) {
    static const ULONGLONG base[] = { 0x60006000, 0x7000E000, 0x702D0000, 0x702E2000 };
    for (int i = 0; i < 4; i++) if (address >= base[i] && address + bytes <= base[i] + sizeof pages[i]) {
        assert(i < 2 || clocks_on);
        return (UCHAR *)pages[i] + (address - base[i]);
    }
    assert(!"unknown address");
    return NULL;
}
ULONG host_read(volatile ULONG *a) { return *a; }
void host_write(volatile ULONG *a, ULONG v) { assert(a >= pages[2]); *a = v; }
static int silent() { return (codec[1] & 0x8080) == 0x8080 && (codec[2] & 0x8080) == 0x8080 && !(codec[0x61] & 1); }
int host_codec(const UCHAR *out, ULONG bytes, UCHAR *in) {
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
NTSTATUS PcInitializeAdapterDriver(PDRIVER_OBJECT, PUNICODE_STRING, PDRIVER_ADD_DEVICE add) { return add(NULL, NULL); }

static void remove_device() {
    while (filter_count) filters[--filter_count].port->Release();
    assert(host_objects == 0 && host_open_handles == 0);
    memset(&gSwAudHw, 0, sizeof gSwAudHw);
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
    VOID FreePagesFromMdl(PMDL) override { pages--; }
};

static void stream(int fail) {
    static PortStream port;
    PMINIPORTWAVERTSTREAM s;
    PMDL mdl; ULONG bytes, offset; MEMORY_CACHING_TYPE type; KSAUDIO_POSITION position;
    assert(begin(0) == STATUS_SUCCESS);
    IMiniportWaveRT *wave = (IMiniportWaveRT *)filters[0].port->miniport;
    step = 0; fail_at = fail;
    if (NT_SUCCESS(wave->NewStream(&s, &port, 0, FALSE, NULL))) {
        if (NT_SUCCESS(s->AllocateAudioBuffer(19200, &mdl, &bytes, &offset, &type))) {
            assert(bytes == 18944 && type == MmWriteCombined); // 8 periods of whole 64 byte blocks
            volatile ULONG *command = pages[3];
            NTSTATUS status = s->SetState(KSSTATE_RUN);
            assert((*command & 1) == (ULONG)NT_SUCCESS(status));
            if (!fail) assert(NT_SUCCESS(status));
            pages[3][ADMA_CH0_XFER_STATUS / 4] += 3;
            if (NT_SUCCESS(status)) assert(s->GetPosition(&position) == STATUS_SUCCESS && position.PlayOffset == 3 * 18944 / 8);
#ifndef SWITCH_AUDIO_SPEAKER
            assert(fail || silent()); // the normal build never makes a sound
#endif
            s->SetState(KSSTATE_STOP);
            assert(!*command);
        }
        s->Release();
    }
    if (!fail) assert(silent());
    assert(!port.references && !port.pages && !port.mapped);
    remove_device();
}

int main() {
    int steps;
    pages[0][CAR_CLK_OUT_ENB_L / 4] = CAR_L_I2S0_BIT; pages[0][CAR_CLK_OUT_ENB_V / 4] = CAR_V_D_AUDIO_BIT;
    pages[0][CAR_CLK_OUT_ENB_Y / 4] = CAR_Y_APE_BIT; pages[1][0x438 / 4] = PMC_PG_AUD_BIT;
    assert(DriverEntry(NULL, NULL) == STATUS_SUCCESS && start);
    assert(begin(0) == STATUS_SUCCESS && filter_count == 2 && max_objects == 2 && connections == 1 && silent());
    names();
    steps = step;
    remove_device();
    for (int i = 1; i <= steps; i++) { // whatever Windows or the codec refuses: the start fails, and nothing is left behind
        assert(!NT_SUCCESS(begin(i)) && !connections);
        remove_device();
    }
    for (int i = 0; i < 30; i++) stream(i);
    clocks_on = 0; pages[0][CAR_CLK_OUT_ENB_Y / 4] = 0;
    assert(begin(0) == STATUS_DEVICE_NOT_READY && !step); // asks nobody, touches nothing
    remove_device();
    printf("audio driver: PASS, %d steps of the start refused one by one\n", steps);
}
