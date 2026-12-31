// Button test in WinPE: asks for one Joy-Con button or stick direction at a time and prints what arrived, once as the
// rail driver sent it to Windows (test build only) and once as a program reads it from the gamepad.
// It must also end well when something goes wrong: a gamepad that never appears, a Joy-Con that never connects, a Windows
// that starts late, a call that hangs. tools/test_buttons.c tries these.
// zig cc -target aarch64-windows-gnu -Os buttons.c -lcfgmgr32 -luser32 -lgdi32 -ladvapi32 -s -o buttons.exe
#include <windows.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "buttons.h"

#define HID_CLASS "{745a17a0-74d3-11d0-b6fe-00a0c90f57da}"
#define LAST_SECOND 170 // since the reset. The test firmware restarts 180 s after its own start, which is later than the reset
#define LONGEST 115 // seconds for everything
static GUID hidInterface = { 0x4d1e55b2, 0xf16f, 0x11cf, { 0x88, 0xcb, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 } };

#pragma pack(push, 1)
typedef struct { BYTE id; WORD buttons; BYTE hat; short axis[4]; } REPORT; // NWCP_GAMEPAD_REPORT
#pragma pack(pop)
typedef struct { HANDLE file; OVERLAPPED io; BYTE data[64]; REPORT now; int count; } PAD;

static HWND window;
static PAD pads[2];
static volatile int npads;     // set once, when opened
static int current = -1, count; // -1: get ready, PROMPTS: finished; count: prompts shown so far
static BOOL handled[PROMPTS];
static int missed[2];          // prompts in a row without an answer, left and right
static double begin, asked, ends, found; // seconds; found: when the current prompt was answered
static int byDriver, byPad;     // did they see it; byPad is the number of the gamepad + 1
static WORD seen;               // all buttons that the driver sent during this prompt
static short farX, farY;        // and where the stick was when it was farthest out
static DWORD firstCount[2];
static double firstCountAt;

// The system counter starts at the reset, before Hekate.
#ifndef TEST_SECONDS
static double seconds(void) {
    ULONGLONG t;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(t));
    return t / 19200000.0;
}
#else
static double seconds(void) { return TEST_SECONDS; }
#endif

// WinPE has mshidkmdf.sys but no INF for it, so bind it by hand (see touch-keys.c).
static void bindVhf(void) {
    static char ids[65536];
    if (CM_Get_Device_ID_ListA(NULL, ids, sizeof ids, CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS) return;
    for (char *id = ids; *id; id += strlen(id) + 1) {
        DEVINST dev;
        ULONG state, code, none = 0;
        if (_strnicmp(id, "VHF\\", 4) || CM_Locate_DevNodeA(&dev, id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
            CM_Get_DevNode_Status(&state, &code, dev, 0) != CR_SUCCESS || !(state & DN_HAS_PROBLEM)) continue;
        printf("buttons: %s has code %lu, binding mshidkmdf\n", id, code);
        CM_Set_DevNode_Registry_PropertyA(dev, CM_DRP_CLASSGUID, HID_CLASS, sizeof HID_CLASS, 0);
        CM_Set_DevNode_Registry_PropertyA(dev, CM_DRP_SERVICE, "mshidkmdf", sizeof "mshidkmdf", 0);
        CM_Set_DevNode_Registry_PropertyA(dev, CM_DRP_CONFIGFLAGS, &none, sizeof none, 0);
        CM_Setup_DevNode(dev, CM_SETUP_DEVNODE_RESET);
        CM_Setup_DevNode(dev, CM_SETUP_DEVNODE_READY);
    }
}

static int openPads(void) {
    static char list[16384];
    int n = 0;
    if (CM_Get_Device_Interface_ListA(&hidInterface, NULL, list, sizeof list, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return 0;
    for (char *path = list; *path && n < 2; path += strlen(path) + 1) {
        PAD *p = &pads[n];
        CharLowerA(path);
        if (!strstr(path, "vid_057e")) continue;
        memset(p, 0, sizeof *p);
        p->file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (p->file == INVALID_HANDLE_VALUE) { printf("buttons: %s: error %lu\n", path, GetLastError()); continue; }
        n++;
    }
    return n;
}

// Its own thread, because these calls may take long or never return. The test then still has the driver's reports.
static DWORD WINAPI findPads(void *unused) {
    (void)unused;
    for (int tries = 0; tries < 15; tries++, Sleep(1000)) {
        bindVhf();
        int n = openPads();
        if (n == 2 || (n && seconds() - begin > 5)) { npads = n; return 0; }
        while (n--) CloseHandle(pads[n].file);
    }
    printf("buttons: no gamepad found\n");
    return 0;
}

// If the program hangs, the rest of the start script still gets its turn before the restart.
static DWORD WINAPI watchdog(void *unused) {
    (void)unused;
    while (seconds() < LAST_SECOND + 3) Sleep(500);
    TerminateProcess(GetCurrentProcess(), 2);
    return 0;
}

static void readPads(void) {
    DWORD got;
    for (PAD *p = pads; p < pads + npads; p++) {
        if (!p->io.hEvent) { // the first read, from the thread that stays: Windows cancels those of a thread that ends
            p->io.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
            ReadFile(p->file, p->data, sizeof p->data, NULL, &p->io);
        }
        for (int i = 0; i < 16 && GetOverlappedResult(p->file, &p->io, &got, FALSE); i++) {
            if (got >= sizeof p->now) { memcpy(&p->now, p->data, sizeof p->now); p->count++; }
            ReadFile(p->file, p->data, sizeof p->data, NULL, &p->io);
        }
    }
}

static BOOL fromDriver(const char *side, const char *field, void *value, DWORD bytes) {
    char name[32];
    DWORD got = bytes;
    snprintf(name, sizeof name, "%s%s", side, field);
    // Not RRF_RT_REG_BINARY | RRF_RT_REG_DWORD: Windows takes that for "exactly 4 bytes" and refuses the reports.
    return !RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\IowaRails", name, RRF_RT_ANY, NULL, value, &got) &&
           got == bytes;
}

static BOOL connected(const char *side) { REPORT r; return fromDriver(side, "Report", &r, sizeof r); }

// Shows the next prompt of a Joy-Con that is connected. One that connects late still gets its turn, and one that missed
// three in a row has to wait for the other one, so that it cannot use up all the time.
static void next(double now) {
    double last = min(begin + LONGEST, LAST_SECOND);
    current = PROMPTS;
    for (int waiting = 0; waiting < 2 && now < last && current == PROMPTS; waiting++)
        for (int i = PROMPTS; i--;)
            if (!handled[i] && connected(prompts[i].side) && (waiting || missed[prompts[i].side[0] == 'R'] < 3)) current = i;
    asked = now;
    found = byDriver = byPad = seen = farX = farY = 0;
    InvalidateRect(window, NULL, FALSE);
    if (current < PROMPTS) {
        ends = min(now + PROMPT_TIME, last);
        handled[current] = TRUE;
        count++;
        return;
    }
    for (int i = 0; i < PROMPTS; i++) if (!handled[i])
        printf("button %s, %s: not asked, %s\n", prompts[i].side, prompts[i].name, connected(prompts[i].side) ? "no time" : "no Joy-Con");
}

static void prepare(double now) {
    // At least 3 s to read the screen, longer while something is still missing.
    int sides = connected("Left") + connected("Right");
    if (now - begin < (sides == 2 && npads == 2 ? 3 : sides ? 8 : 20) && now < LAST_SECOND) return;
    for (int s = 0; s < 2; s++) fromDriver(s ? "Right" : "Left", "Reports", &firstCount[s], 4);
    firstCountAt = now;
    printf("buttons: %d Joy-Cons, %d gamepads, first prompt at %.1f s after the reset\n", sides, npads, now);
    next(now);
}

static void check(double now) {
    const PROMPT *p = &prompts[current];
    int right = p->side[0] == 'R';
    REPORT r;
    if (fromDriver(p->side, "Report", &r, sizeof r)) {
        short x = r.axis[2 * right], y = r.axis[2 * right + 1];
        if (!found) seen |= r.buttons;
        if (abs(x) + abs(y) > abs(farX) + abs(farY)) { farX = x; farY = y; }
        byDriver |= prompt_done(p, r.buttons, x, y);
    }
    for (int i = 0; i < npads; i++)
        if (!byPad && pads[i].count && prompt_done(p, pads[i].now.buttons, pads[i].now.axis[2 * right], pads[i].now.axis[2 * right + 1])) byPad = i + 1;
    if (!found && (byDriver || byPad)) { found = now; InvalidateRect(window, NULL, FALSE); }
    // The other source may be a little later, and the stick is still on its way out.
    if (found ? now - found < (p->buttons ? 0.2 : 0.5) : now < ends) return;
    printf("button %s, %s: driver %s, gamepad %d, seen %04x, stick %d %d, after %.1f s\n", p->side, p->name,
           byDriver ? "yes" : "no", byPad, seen, farX, farY, (found ? found : now) - asked);
    missed[right] = found ? 0 : missed[right] + 1;
    next(now);
}

static void finish(double now) {
    for (int s = 0; s < 2; s++) {
        DWORD count = 0;
        fromDriver(s ? "Right" : "Left", "Reports", &count, 4);
        printf("rate %s: %.0f reports per second\n", s ? "Right" : "Left", now > firstCountAt ? (count - firstCount[s]) / (now - firstCountAt) : 0);
    }
    for (int i = 0; i < npads; i++) printf("gamepad %d: %d reports\n", i + 1, pads[i].count);
    printf("buttons: finished at %.1f s after the reset\n", now);
}

static void text(HDC dc, int width, int y, int height, const char *what) {
    HFONT font = CreateFontA(height, 0, 0, 0, FW_BOLD, 0, 0, 0, 0, 0, 0, 0, 0, "Segoe UI");
    // Measured on a DC that is not turned. Wine gets it wrong on a turned one, also with TA_CENTER, and long names then
    // leave the screen. Nobody has seen what WinPE does.
    HDC flat = CreateCompatibleDC(dc);
    HGDIOBJ old = SelectObject(flat, font);
    SIZE size = { 0, 0 };
    GetTextExtentPoint32A(flat, what, strlen(what), &size);
    SelectObject(flat, old);
    DeleteDC(flat);
    old = SelectObject(dc, font);
    TextOutA(dc, (width - size.cx) / 2, y, what, strlen(what));
    DeleteObject(SelectObject(dc, old));
}

static void paint(void) {
    PAINTSTRUCT ps;
    RECT area;
    char line[80];
    HDC dc = BeginPaint(window, &ps);
    GetClientRect(window, &area);
    HBRUSH back = CreateSolidBrush(found ? RGB(0, 110, 40) : RGB(0, 0, 0));
    FillRect(dc, &area, back);
    DeleteObject(back);
    int width = area.right;
    if (area.bottom > area.right) { // the panel is mounted upright: turn everything for somebody who holds the console normally
        XFORM turn = { 0, -1, 1, 0, 0, (float)area.bottom };
        SetGraphicsMode(dc, GM_ADVANCED);
        SetWorldTransform(dc, &turn);
        width = area.bottom;
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    if (current < 0) {
        text(dc, width, 170, 90, "Get ready");
        text(dc, width, 330, 44, "Press what the screen names, then let go.");
        text(dc, width, 400, 44, "It goes on by itself after 6 seconds.");
    } else if (current >= PROMPTS) {
        text(dc, width, 230, 90, "Finished, thank you");
        text(dc, width, 380, 44, "The console restarts by itself. Press nothing.");
    } else {
        snprintf(line, sizeof line, "%s Joy-Con", prompts[current].side);
        text(dc, width, 100, 60, line);
        text(dc, width, 240, 150, prompts[current].name);
        snprintf(line, sizeof line, "%d of %d%s", count, PROMPTS, found ? ": OK, let go" : "");
        text(dc, width, 520, 60, line);
    }
    EndPaint(window, &ps);
}

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    double now = seconds();
    switch (m) {
    case WM_PAINT: paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_TIMER:
        readPads();
        if (current < PROMPTS) {
            if (current < 0) prepare(now);
            else check(now);
            if (current == PROMPTS) finish(now);
        } else if (now - asked > 2) PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(w, m, a, b);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    WNDCLASSA c = { .lpfnWndProc = proc, .lpszClassName = "IowaButtons", .hInstance = GetModuleHandleA(NULL) };
    begin = seconds();
    printf("buttons: started at %.1f s after the reset\n", begin);
    RegisterClassA(&c);
    window = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, c.lpszClassName, "Buttons", WS_POPUP, 0, 0,
                             GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, c.hInstance, NULL);
    if (!window) return printf("buttons: no window, error %lu\n", GetLastError()), 1;
    ShowWindow(window, SW_SHOW);
    SetTimer(window, 1, 10, NULL);
    CreateThread(NULL, 0, watchdog, NULL, 0, NULL);
    CreateThread(NULL, 0, findPads, NULL, 0, NULL);
    for (MSG m; GetMessageA(&m, NULL, 0, 0) > 0;) DispatchMessageA(&m);
    for (int i = 0; i < npads; i++) { CancelIo(pads[i].file); CloseHandle(pads[i].file); } // or pnputil could not switch them off
    return 0;
}
