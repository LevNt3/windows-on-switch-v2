// gcc -std=gnu11 -Wall -Wextra -Werror -Itools/host-win tools/test_buttons.c -o /tmp/test_buttons && /tmp/test_buttons
// Runs the unchanged button test program on a pretend Windows with a pretend person, once for everything that may go wrong
// on the console: a late start, no gamepad, a Joy-Con that is missing, late or lost, slow people, calls that never return.
#include <windows.h>
#include <setjmp.h>
#include <stdarg.h>
#include <unistd.h>

static double t; // seconds since the reset
#define TEST_SECONDS t
static int host_printf(const char *format, ...);
#define printf host_printf
#define main buttons_main
#include "winpe/buttons.c"
#undef main
#undef printf

// What happens in this run. Times in seconds; a side that never connects has 999.
static struct { double start, connect[2], lost[2], pads_after, reads, hang_at; int bind_hangs, npads, no_gamepad_data, swapped; } now;
static char out[20000];
static size_t used;
static jmp_buf ended;
static int invalid, quit, killed, shown; // shown: the prompt on the screen
static char big_text[80];
static double shown_at;
static THREAD finder;
static double finder_at;
static WNDPROC window_proc;

static int host_printf(const char *format, ...) {
    va_list a;
    va_start(a, format);
    used += (size_t)vsnprintf(out + used, sizeof out - used, format, a);
    va_end(a);
    assert(used < sizeof out);
    return 0;
}

// The person reads the big text and presses it after "reads" seconds, for 0.3 s.
static void report(int right, REPORT *r) {
    memset(r, 0, sizeof *r);
    r->id = 1;
    if (current < 0 || current >= PROMPTS || shown != current || (prompts[current].side[0] == 'R') != right || t - shown_at < now.reads || t - shown_at > now.reads + 0.3) return;
    assert(!strcmp(big_text, prompts[current].name)); // this is what was on the screen
    r->buttons = prompts[current].buttons;
    if (now.swapped && r->buttons == 1) r->buttons = 2;
    r->axis[2 * right] = (short)(prompts[current].x * 30000);
    r->axis[2 * right + 1] = (short)(prompts[current].y * 30000);
}
static int up(int right) { return t - now.start >= now.connect[right]; }

LONG RegGetValueA(int key, const char *path, const char *name, DWORD flags, DWORD *type, void *value, DWORD *bytes) {
    int right = name[0] == 'R';
    (void)key; (void)type;
    if (flags == (RRF_RT_REG_BINARY | RRF_RT_REG_DWORD) && *bytes != 4) return 13; // as Windows does
    assert(!strcmp(path, "HARDWARE\\DEVICEMAP\\IowaRails"));
    if (!up(right)) return 2;
    if (now.hang_at && t >= now.hang_at) { t = LAST_SECOND + 3.4; killed = 1; longjmp(ended, 1); } // only the watchdog still runs
    if (!strcmp(name + 4 + right, "Reports")) { DWORD n = (DWORD)((t - now.start) * 62); memcpy(value, &n, 4); *bytes = 4; return 0; }
    assert(!strcmp(name + 4 + right, "Report") && *bytes == sizeof(REPORT));
    if (t - now.start >= now.lost[right]) memset(value, 0, sizeof(REPORT)); else report(right, value);
    return 0;
}

// Gamepads: 1 is the right one, 2 the left one.
int CM_Get_Device_ID_ListA(const char *f, char *ids, ULONG bytes, ULONG how) { (void)f; (void)how; memset(ids, 0, bytes); strcpy(ids, "VHF\\HID_DEVICE\\1"); return CR_SUCCESS; }
int CM_Get_Device_Interface_ListA(GUID *g, const char *id, char *list, ULONG bytes, ULONG how) {
    (void)g; (void)id; (void)how;
    memset(list, 0, bytes);
    if (!host_bound || t - now.start < now.pads_after) return CR_SUCCESS;
    for (int i = 0; i < now.npads; i++, list += strlen(list) + 1) sprintf(list, "\\\\?\\HID#VID_057E&PID_200E#%d", i + 1);
    return CR_SUCCESS;
}
char *CharLowerA(char *s) { for (char *c = s; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32; return s; }
HANDLE CreateFileA(const char *path, DWORD a, DWORD s, void *p, DWORD c, DWORD f, HANDLE h) { (void)a; (void)s; (void)p; (void)c; (void)f; (void)h; return (HANDLE)(uintptr_t)(path[strlen(path) - 1] - '0'); }
static int queued[3];
static BYTE *target[3];
BOOL ReadFile(HANDLE f, void *data, DWORD bytes, DWORD *got, OVERLAPPED *io) {
    int pad = (int)(uintptr_t)f;
    assert(bytes == 64 && !got && io->hEvent && !queued[pad]); // one read at a time, and not from the thread that ends
    queued[pad] = 1; target[pad] = data;
    return FALSE;
}
static double pad_time[3];
BOOL GetOverlappedResult(HANDLE f, OVERLAPPED *io, DWORD *got, BOOL wait) {
    int pad = (int)(uintptr_t)f;
    (void)io;
    assert(!wait && queued[pad]);
    if (now.no_gamepad_data || !up(pad == 1) || pad_time[pad] == t || t - now.start >= now.lost[pad == 1]) return FALSE;
    pad_time[pad] = t; queued[pad] = 0; *got = 12;
    report(pad == 1, (REPORT *)target[pad]);
    return TRUE;
}

// Threads: the watchdog only acts when the program hangs. The other one runs at its own pace between two timer ticks.
static jmp_buf finder_waits;
HANDLE CreateThread(void *a, size_t s, THREAD f, void *p, DWORD c, DWORD *id) {
    (void)a; (void)s; (void)p; (void)c; (void)id;
    if (f != watchdog) finder = f, finder_at = t;
    return (HANDLE)1;
}
void Sleep(DWORD ms) { finder_at = t + ms / 1000.0; longjmp(finder_waits, 1); } // starts again, which only costs it its tries
BOOL TerminateProcess(HANDLE p, UINT code) { (void)p; (void)code; return TRUE; }

void RegisterClassA(const WNDCLASSA *c) { window_proc = c->lpfnWndProc; }
int GetSystemMetrics(int what) { return what == SM_CXSCREEN ? 720 : 1280; }
BOOL GetClientRect(HWND w, RECT *r) { (void)w; *r = (RECT){ 0, 0, 720, 1280 }; return TRUE; }
BOOL InvalidateRect(HWND w, const RECT *r, BOOL e) { (void)w; (void)r; (void)e; invalid = 1; return TRUE; }
void PostQuitMessage(int code) { (void)code; quit = 1; }
static int height;
HFONT CreateFontA(int h, int w, int e, int o, int weight, DWORD i, DWORD u, DWORD s, DWORD c, DWORD op, DWORD cp, DWORD q, DWORD pf, const char *face) {
    (void)w; (void)e; (void)o; (void)weight; (void)i; (void)u; (void)s; (void)c; (void)op; (void)cp; (void)q; (void)pf; (void)face;
    height = h;
    return (HFONT)1;
}
static XFORM turn;
BOOL SetWorldTransform(HDC dc, const XFORM *x) { (void)dc; turn = *x; return TRUE; }
// Bold Segoe UI is about half as wide as high.
BOOL GetTextExtentPoint32A(HDC dc, const char *what, int n, SIZE *size) { (void)dc; (void)what; size->cx = height * n / 2; return TRUE; }
BOOL TextOutA(HDC dc, int x, int y, const char *what, int n) {
    (void)dc;
    // Both ends of the line on the panel. Touch gives the same directions: landscape (x, y) is panel (y, 1279 - x).
    for (int end = 0; end < 2; end++) {
        double lx = x + end * (height * n / 2), px = turn.eM11 * lx + turn.eM21 * y + turn.eDx, py = turn.eM12 * lx + turn.eM22 * y + turn.eDy;
        assert(px == y && py == 1280 - lx && py > 0 && py < 1280 && y + height < 720);
    }
    assert(abs(2 * x + height * n / 2 - 1280) < 2); // in the middle
    if (height == 150) { if (shown != current) shown = current, shown_at = t; snprintf(big_text, sizeof big_text, "%s", what); }
    return TRUE;
}
BOOL GetMessageA(MSG *m, HWND w, UINT a, UINT b) {
    (void)w; (void)a; (void)b;
    if (quit) return 0;
    if (invalid) { invalid = 0; m->message = WM_PAINT; return 1; }
    t += 0.015625;
    assert(t < 180); // the restart would come first
    m->message = WM_TIMER;
    return 1;
}
LRESULT DispatchMessageA(const MSG *m) {
    if (m->message == WM_TIMER && finder && t >= finder_at && !now.bind_hangs) {
        if (!setjmp(finder_waits)) { finder(NULL); finder = NULL; }
    }
    return window_proc((HWND)1, m->message, 0, 0);
}

static int bad;
static int lines(const char *what) { int n = 0; for (char *p = out; (p = strstr(p, what)); p++) n++; return n; }
#define CHECK(what) do { if (!(what)) printf("%s: %s\n%s\n", name, #what, out), bad++; } while (0)

// Returns the time at the end.
static double run(const char *name, int want_yes, int want_pads) {
    current = -1; count = npads = quit = killed = invalid = host_bound = 0; shown = -1; used = 0; out[0] = 0; shown_at = 0; finder = NULL;
    memset(handled, 0, sizeof handled); memset(missed, 0, sizeof missed); memset(pads, 0, sizeof pads);
    memset(queued, 0, sizeof queued); memset(pad_time, 0, sizeof pad_time); memset(firstCount, 0, sizeof firstCount);
    t = now.start; invalid = 1;
    if (!setjmp(ended)) buttons_main();
    int yes = lines(": driver yes"), with_pad = lines("gamepad 1,") + lines("gamepad 2,");
    printf("%-45s %2d of %d arrived, %2d in a gamepad, ends at %5.1f s%s\n", name, yes, PROMPTS, with_pad, t, killed ? " (watchdog)" : "");
    CHECK(yes == want_yes && with_pad == want_pads);
    CHECK(killed || (lines("\nbutton ") == PROMPTS && lines("buttons: finished") == 1 && lines("\nrate ") == 2));
    CHECK(t < LAST_SECOND + 4 || now.start > LAST_SECOND);
    return t;
}
#define RUN(name, yes, with_pad, ...) (now = (typeof(now)){ .start = 95, .connect = { 1, 1 }, .lost = { 999, 999 }, .npads = 2, .reads = 1.5 }, \
                                       (void)(__VA_ARGS__), run(name, yes, with_pad))

int main(void) {
    const char *name = "all";
    double end = RUN("normal", 22, 22, 0);
    CHECK(end - 95 < 60);
    RUN("quick person", 22, 22, now.reads = 0.7);
    RUN("slow person, 2.7 s", 22, 22, now.reads = 2.7);
    RUN("very slow person, 4 s", 17, 17, now.reads = 4);
    RUN("Windows 20 s late", 22, 22, now.start = 115);
    RUN("Windows 20 s late, slow person", 17, 17, (now.start = 115, now.reads = 2.7));
    RUN("Windows 60 s late", 7, 7, now.start = 155);
    RUN("Windows 80 s late", 0, 0, now.start = 175);
    RUN("no gamepad", 22, 0, now.npads = 0);
    RUN("only one gamepad", 22, 11, now.npads = 1);
    RUN("gamepads without data", 22, 0, now.no_gamepad_data = 1);
    RUN("gamepads after 6 s", 22, 22, now.pads_after = 6);
    RUN("binding the gamepads hangs", 22, 0, now.bind_hangs = 1);
    RUN("no left Joy-Con", 11, 11, now.connect[0] = 999);
    RUN("no right Joy-Con", 11, 11, now.connect[1] = 999);
    RUN("no Joy-Con at all", 0, 0, now.connect[0] = now.connect[1] = 999);
    RUN("left Joy-Con connects after 15 s", 22, 22, now.connect[0] = 15);
    RUN("left Joy-Con goes silent at the start", 11, 11, now.lost[0] = 1);
    RUN("nobody presses anything", 0, 0, now.reads = 99);
    end = RUN("the driver sends another button", 20, 20, now.swapped = 1);
    CHECK(lines("driver no, gamepad 0, seen 0002") == 2);
    RUN("the program hangs", 9, 9, now.hang_at = 114.5);
    CHECK(killed);
    printf("Button program: %s\n", bad ? "FAILED" : "PASS");
    return bad != 0;
}
