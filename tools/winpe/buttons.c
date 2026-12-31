// Button test in WinPE: asks for one Joy-Con button or stick direction at a time and prints what arrived, once as the
// rail driver sent it to Windows (test build only) and once as a program reads it from the gamepad.
// zig cc -target aarch64-windows-gnu -Os buttons.c -lcfgmgr32 -luser32 -lgdi32 -ladvapi32 -s -o buttons.exe
#include <windows.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "buttons.h"

#define HID_CLASS "{745a17a0-74d3-11d0-b6fe-00a0c90f57da}"
#define LAST_SECOND 170 // since the reset. The test firmware restarts 180 s after its own start, which is later than the reset
#define LONGEST 115
static GUID hidInterface = { 0x4d1e55b2, 0xf16f, 0x11cf, { 0x88, 0xcb, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 } };

#pragma pack(push, 1)
typedef struct { BYTE id; WORD buttons; BYTE hat; short axis[4]; } REPORT; // NWCP_GAMEPAD_REPORT
#pragma pack(pop)
typedef struct { HANDLE file; OVERLAPPED io; BYTE data[64]; REPORT now; int count; } PAD;

static HWND window;
static PAD pads[2];
static int npads, current = -1; // -1: get ready, PROMPTS: finished
static double begin, asked, ends, found; // seconds; found: when the current prompt was answered
static int byDriver, byPad;     // did they see it; byPad is the number of the gamepad + 1
static WORD seen;               // all buttons that the driver sent during this prompt
static short farX, farY;        // and where the stick was when it was farthest out
static DWORD firstCount[2];
static double firstCountAt;

// The system counter starts at the reset, before Hekate.
static double seconds(void) {
    ULONGLONG t;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(t));
    return t / 19200000.0;
}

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

static void openPads(void) {
    static char list[16384];
    for (; npads; npads--) { CancelIo(pads[npads - 1].file); CloseHandle(pads[npads - 1].file); CloseHandle(pads[npads - 1].io.hEvent); }
    if (CM_Get_Device_Interface_ListA(&hidInterface, NULL, list, sizeof list, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return;
    for (char *path = list; *path && npads < 2; path += strlen(path) + 1) {
        PAD *p = &pads[npads];
        CharLowerA(path);
        if (!strstr(path, "vid_057e")) continue;
        memset(p, 0, sizeof *p);
        p->file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (p->file == INVALID_HANDLE_VALUE) { printf("buttons: %s: error %lu\n", path, GetLastError()); continue; }
        p->io.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
        ReadFile(p->file, p->data, sizeof p->data, NULL, &p->io);
        npads++;
    }
}

static void readPads(void) {
    DWORD got;
    for (PAD *p = pads; p < pads + npads; p++)
        for (int i = 0; i < 16 && GetOverlappedResult(p->file, &p->io, &got, FALSE); i++) {
            if (got >= sizeof p->now) { memcpy(&p->now, p->data, sizeof p->now); p->count++; }
            ReadFile(p->file, p->data, sizeof p->data, NULL, &p->io);
        }
}

static BOOL fromDriver(const char *side, const char *field, void *value, DWORD bytes) {
    char name[32];
    DWORD got = bytes;
    snprintf(name, sizeof name, "%s%s", side, field);
    return !RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\IowaRails", name, RRF_RT_REG_BINARY | RRF_RT_REG_DWORD, NULL, value, &got) &&
           got == bytes;
}

static void ask(int prompt, double now) {
    current = prompt;
    asked = now;
    found = byDriver = byPad = seen = farX = farY = 0;
    if (prompt < PROMPTS) ends = now + prompt_time(min(begin + LONGEST, LAST_SECOND) - now, PROMPTS - prompt);
    InvalidateRect(window, NULL, FALSE);
}

static void prepare(double now) {
    static double lastTry;
    REPORT r;
    if (now - lastTry >= 1 && npads < 2) { bindVhf(); openPads(); lastTry = now; }
    // At least 3 s to read the screen. Without a gamepad or one side the test still runs after 8 s.
    BOOL all = npads == 2 && fromDriver("Left", "Report", &r, sizeof r) && fromDriver("Right", "Report", &r, sizeof r);
    if (now - begin < (all ? 3 : 8)) return;
    for (int s = 0; s < 2; s++) fromDriver(s ? "Right" : "Left", "Reports", &firstCount[s], 4);
    firstCountAt = now;
    printf("buttons: %d gamepads, first prompt at %.1f s after the reset\n", npads, now);
    ask(0, now);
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
    ask(current + 1, now);
}

static void finish(double now) {
    for (int s = 0; s < 2; s++) {
        DWORD count = 0;
        fromDriver(s ? "Right" : "Left", "Reports", &count, 4);
        printf("rate %s: %.0f reports per second\n", s ? "Right" : "Left", (count - firstCount[s]) / (now - firstCountAt));
    }
    for (int i = 0; i < npads; i++) printf("gamepad %d: %d reports\n", i + 1, pads[i].count);
    printf("buttons: finished at %.1f s after the reset\n", now);
}

static void text(HDC dc, int width, int y, int height, const char *what) {
    HFONT font = CreateFontA(height, 0, 0, 0, FW_BOLD, 0, 0, 0, 0, 0, 0, 0, 0, "Segoe UI");
    HGDIOBJ old = SelectObject(dc, font);
    TextOutA(dc, width / 2, y, what, strlen(what));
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
    SetTextAlign(dc, TA_CENTER | TA_TOP);
    if (current < 0) {
        text(dc, width, 170, 90, "Get ready");
        text(dc, width, 330, 44, "Press what the screen names, then let go.");
        text(dc, width, 400, 44, "Skip nothing. It goes on by itself.");
    } else if (current >= PROMPTS) {
        text(dc, width, 230, 90, "Finished, thank you");
        text(dc, width, 380, 44, "The console restarts by itself. Press nothing.");
    } else {
        snprintf(line, sizeof line, "%s Joy-Con", prompts[current].side);
        text(dc, width, 100, 60, line);
        text(dc, width, 240, 150, prompts[current].name);
        snprintf(line, sizeof line, "%d of %d%s", current + 1, PROMPTS, found ? ": OK, let go" : "");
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
        if (current < 0) prepare(now);
        else if (current < PROMPTS) {
            check(now);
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
    for (MSG m; GetMessageA(&m, NULL, 0, 0) > 0;) DispatchMessageA(&m);
    for (int i = 0; i < npads; i++) { CancelIo(pads[i].file); CloseHandle(pads[i].file); } // or pnputil could not switch them off
    return 0;
}
