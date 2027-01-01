// Plays silence through SwitchAudio.sys and prints whether the position moves as it should: a start, a pause, a second stream.
// WinPE has neither the audio service nor ksuser.dll, so this talks to the driver directly. The codec stays muted, and the
// buffer holds only zeros. tools/test_audio_driver.c runs this file with the simulated driver; it has not run on a console.
// zig cc -target aarch64-windows-gnu -Os play-silence.c -lcfgmgr32 -lntdll -s -o play-silence.exe
#ifndef HOST_PORTCLS // the test brings its own
#include <windows.h>
#include <winternl.h>
#include <winioctl.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#endif
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define RATE 192000 // bytes per second
enum { RTAUDIO_BUFFER = 1 }; // KSPROPERTY_RTAUDIO_BUFFER and its structures are not in the headers of zig
typedef struct { KSPROPERTY property; void *address; ULONG bytes; } BUFFER_REQUEST;
typedef struct { void *address; ULONG bytes; BOOL barrier; } BUFFER;

static BUFFER buffer;

static double seconds(void) {
    LARGE_INTEGER now, frequency;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart / (double)frequency.QuadPart;
}

static int failed(const char *step, unsigned long error) {
    printf("audio: %s failed, error %lx\n", step, error);
    return 0;
}

static int set_state(HANDLE pin, KSSTATE state) {
    KSPROPERTY p;
    DWORD n;
    p.Set = KSPROPSETID_Connection;
    p.Id = KSPROPERTY_CONNECTION_STATE;
    p.Flags = KSPROPERTY_TYPE_SET;
    return DeviceIoControl(pin, IOCTL_KS_PROPERTY, &p, sizeof p, &state, sizeof state, &n, NULL) ||
           failed(state == KSSTATE_RUN ? "run" : state == KSSTATE_PAUSE ? "pause" : state == KSSTATE_ACQUIRE ? "acquire" : "stop", GetLastError());
}

static int position(HANDLE pin, ULONG *at) {
    KSPROPERTY p;
    KSAUDIO_POSITION now;
    DWORD n;
    p.Set = KSPROPSETID_Audio;
    p.Id = KSPROPERTY_AUDIO_POSITION;
    p.Flags = KSPROPERTY_TYPE_GET;
    if (!DeviceIoControl(pin, IOCTL_KS_PROPERTY, &p, sizeof p, &now, sizeof now, &n, NULL)) return failed("position", GetLastError());
    *at = (ULONG)(now.PlayOffset % buffer.bytes);
    return 1;
}

// Like KsCreatePin: the name of a pin is a fixed text and then the bytes of the request.
static HANDLE create_pin(HANDLE filter) {
    struct { KSPIN_CONNECT pin; KSDATAFORMAT_WAVEFORMATEX format; } want;
    static const WCHAR kind[] = KSSTRING_Pin L"\\";
    WCHAR text[(sizeof kind + sizeof want) / sizeof(WCHAR)];
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io;
    HANDLE pin = NULL;
    NTSTATUS status;
    WAVEFORMATEX wave = { WAVE_FORMAT_PCM, 2, 48000, RATE, 4, 16, 0 };

    memset(&want, 0, sizeof want);
    want.pin.Interface.Set = KSINTERFACESETID_Standard;
    want.pin.Interface.Id = KSINTERFACE_STANDARD_LOOPED_STREAMING;
    want.pin.Medium.Set = KSMEDIUMSETID_Standard;
    want.pin.Medium.Id = KSMEDIUM_TYPE_ANYINSTANCE;
    want.pin.Priority.PriorityClass = KSPRIORITY_NORMAL;
    want.pin.Priority.PrioritySubClass = 1;
    want.format.DataFormat.FormatSize = sizeof want.format;
    want.format.DataFormat.SampleSize = 4;
    want.format.DataFormat.MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
    want.format.DataFormat.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    want.format.DataFormat.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
    want.format.WaveFormatEx = wave;
    memcpy(text, kind, sizeof kind - sizeof(WCHAR));
    memcpy((char *)text + sizeof kind - sizeof(WCHAR), &want, sizeof want);
    name.Buffer = text;
    name.Length = name.MaximumLength = (USHORT)(sizeof kind - sizeof(WCHAR) + sizeof want);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, filter, NULL);
    status = NtCreateFile(&pin, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes, &io, NULL, FILE_ATTRIBUTE_NORMAL, 0,
                          FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    return status >= 0 ? pin : (failed("opening the stream", (unsigned long)status), (HANDLE)NULL);
}

// Follow the position for two seconds.
static int follow(HANDLE pin, const char *name) {
    double begin = seconds(), last_look = begin, moved = begin, longest = 0, now;
    ULONG last, at;
    double bytes = 0;
    int looks = 0, backwards = 0, late = 0;
    if (!position(pin, &last)) return 0;
    do {
        Sleep(1);
        now = seconds();
        if (!position(pin, &at)) return 0;
        ULONG step = (at + buffer.bytes - last) % buffer.bytes;
        if (now - last_look > 0.4 * buffer.bytes / RATE) late++; // it could have gone half round: says nothing
        else if (step > buffer.bytes / 2) backwards++;
        if (step) moved = now;
        if (now - moved > longest) longest = now - moved;
        bytes += step <= buffer.bytes / 2 ? step : -(double)(buffer.bytes - step);
        last = at;
        last_look = now;
        looks++;
    } while (now - begin < 2);
    printf("audio: %s: %.0f bytes per second, %d looks, %d backwards, %d late, longest stop %.0f ms\n", name, bytes / (now - begin),
           looks, backwards, late, longest * 1000);
    return 1;
}

static HANDLE start(HANDLE filter) {
    BUFFER_REQUEST request;
    DWORD n;
    HANDLE pin = create_pin(filter);
    if (!pin) return NULL;
    memset(&request, 0, sizeof request);
    request.property.Set = KSPROPSETID_RtAudio;
    request.property.Id = RTAUDIO_BUFFER;
    request.property.Flags = KSPROPERTY_TYPE_GET;
    request.bytes = 19200; // 100 ms
    if (!DeviceIoControl(pin, IOCTL_KS_PROPERTY, &request, sizeof request, &buffer, sizeof buffer, &n, NULL))
        failed("buffer", GetLastError());
    else if (!buffer.address || buffer.bytes < 8192)
        failed("buffer size", buffer.bytes);
    else {
        printf("audio: buffer of %lu bytes\n", (unsigned long)buffer.bytes);
        memset((char *)buffer.address + 1, 0, buffer.bytes - 1); // from an odd address: faults if the memory is mapped as a device
        if (set_state(pin, KSSTATE_ACQUIRE) && set_state(pin, KSSTATE_PAUSE) && set_state(pin, KSSTATE_RUN)) return pin;
    }
    CloseHandle(pin);
    return NULL;
}

int main(void) {
    static WCHAR paths[8192];
    const WCHAR *path = paths, *end;
    GUID audio = KSCATEGORY_AUDIO;
    HANDLE filter, pin;
    ULONG before, after;

    setvbuf(stdout, NULL, _IONBF, 0); // a crash must not lose the last lines
    if (CM_Get_Device_Interface_ListW(&audio, NULL, paths, 8192, CM_GET_DEVICE_INTERFACE_LIST_PRESENT)) return !failed("list of devices", 0);
    while (*path && !((end = wcsrchr(path, L'\\')) && !_wcsicmp(end + 1, L"WaveSpeaker"))) path += wcslen(path) + 1;
    if (!*path) return !failed("looking for WaveSpeaker", 0);
    filter = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (filter == INVALID_HANDLE_VALUE) return !failed("opening the device", GetLastError());

    if (!(pin = start(filter)) || !follow(pin, "first run")) return 1;
    if (!set_state(pin, KSSTATE_PAUSE) || !position(pin, &before)) return 1;
    Sleep(300);
    if (!position(pin, &after)) return 1;
    printf("audio: paused at %lu, %ld bytes further after 300 ms\n", (unsigned long)before, (long)after - (long)before);
    if (!set_state(pin, KSSTATE_RUN) || !position(pin, &after)) return 1;
    printf("audio: went on %lu bytes later\n", (unsigned long)((after + buffer.bytes - before) % buffer.bytes));
    if (!follow(pin, "after the pause")) return 1;
    if (!set_state(pin, KSSTATE_PAUSE) || !set_state(pin, KSSTATE_ACQUIRE) || !set_state(pin, KSSTATE_STOP)) return 1;
    CloseHandle(pin);

    if (!(pin = start(filter)) || !follow(pin, "second stream")) return 1;
    CloseHandle(pin); // without a stop: the driver must end it
    CloseHandle(filter);
    printf("audio: finished\n");
    return 0;
}
