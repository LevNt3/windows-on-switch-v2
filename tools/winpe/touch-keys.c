// Starts the Iowa touch screen in WinPE and shows an on-screen keyboard.
// Build with zig cc -target aarch64-windows-gnu -Os touch-keys.c -lcfgmgr32 -luser32 -lgdi32 -ladvapi32 -s -o touch-keys.exe
// Put it in X:\Windows\iowa next to TegraI2cSpb.sys and SwitchTouchFtm4.sys. Needs testsigning in the BCD.
#include <windows.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include <string.h>

#define COLS 12
#define ROWS 5
#define ROW_PX 110
#define STATUS_PX 28
#define HID_CLASS "{745a17a0-74d3-11d0-b6fe-00a0c90f57da}"

typedef struct { BYTE vk, width; const char *text, *shifted; } KEY;
static const KEY keys[] = {
    { VK_ESCAPE, 1, "Esc" }, { '1', 1, "1", "!" }, { '2', 1, "2", "@" }, { '3', 1, "3", "#" }, { '4', 1, "4", "$" },
    { '5', 1, "5", "%" }, { '6', 1, "6", "^" }, { '7', 1, "7", "&&" }, { '8', 1, "8", "*" }, { '9', 1, "9", "(" },
    { '0', 1, "0", ")" }, { VK_BACK, 1, "<-" },
    { VK_TAB, 1, "Tab" }, { 'Q', 1, "q", "Q" }, { 'W', 1, "w", "W" }, { 'E', 1, "e", "E" }, { 'R', 1, "r", "R" },
    { 'T', 1, "t", "T" }, { 'Y', 1, "y", "Y" }, { 'U', 1, "u", "U" }, { 'I', 1, "i", "I" }, { 'O', 1, "o", "O" },
    { 'P', 1, "p", "P" }, { VK_OEM_5, 1, "\\", "|" },
    { 'A', 1, "a", "A" }, { 'S', 1, "s", "S" }, { 'D', 1, "d", "D" }, { 'F', 1, "f", "F" }, { 'G', 1, "g", "G" },
    { 'H', 1, "h", "H" }, { 'J', 1, "j", "J" }, { 'K', 1, "k", "K" }, { 'L', 1, "l", "L" },
    { VK_OEM_1, 1, ";", ":" }, { VK_OEM_7, 1, "'", "\"" }, { VK_RETURN, 1, "Ent" },
    { VK_SHIFT, 1, "Shf" }, { 'Z', 1, "z", "Z" }, { 'X', 1, "x", "X" }, { 'C', 1, "c", "C" }, { 'V', 1, "v", "V" },
    { 'B', 1, "b", "B" }, { 'N', 1, "n", "N" }, { 'M', 1, "m", "M" }, { VK_OEM_COMMA, 1, ",", "<" },
    { VK_OEM_PERIOD, 1, ".", ">" }, { VK_OEM_2, 1, "/", "?" }, { VK_UP, 1, "Up" },
    { VK_CONTROL, 1, "Ctl" }, { VK_MENU, 1, "Alt" }, { VK_OEM_MINUS, 1, "-", "_" }, { VK_OEM_PLUS, 1, "=", "+" },
    { VK_SPACE, 3, "Space" }, { VK_OEM_4, 1, "[", "{" }, { VK_OEM_6, 1, "]", "}" },
    { VK_LEFT, 1, "Lt" }, { VK_DOWN, 1, "Dn" }, { VK_RIGHT, 1, "Rt" },
};
#define NKEYS (int)(sizeof keys / sizeof *keys)

static const struct { const char *id, *service, *cls, *filter; } drivers[] = {
    { "ACPI\\SWOA0201", "TegraI2cSpb", "{4d36e97d-e325-11ce-bfc1-08002be10318}", NULL },
    { "ACPI\\IOWA0501", "SwitchTouchFtm4", HID_CLASS, "vhf\0" },
    // WinPE has mshidkmdf.sys and its service, but not the MsHidKmdf.inf that hidvhf.inf needs.
    { "VHF\\", NULL, HID_CLASS, NULL },
};

static HWND window;
static BOOL held[256]; // Shift, Ctrl and Alt stay down until the next other key
static int pressed = -1;
static char status[80] = "Starting touch...";

static BOOL isModifier(BYTE vk) { return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU; }

// drvload refuses an INF without a signed catalog, so register the service and bind it by hand.
static LONG addService(const char *service) {
    char from[MAX_PATH], to[MAX_PATH], key[128];
    HKEY k;
    DWORD one = 1, demand = 3;
    GetModuleFileNameA(NULL, from, sizeof from);
    snprintf(strrchr(from, '\\'), 40, "\\%s.sys", service);
    GetSystemDirectoryA(to, sizeof to);
    snprintf(to + strlen(to), 50, "\\drivers\\%s.sys", service);
    if (!CopyFileA(from, to, FALSE)) return GetLastError();
    snprintf(key, sizeof key, "SYSTEM\\CurrentControlSet\\Services\\%s", service);
    LONG rc = RegCreateKeyA(HKEY_LOCAL_MACHINE, key, &k);
    if (rc) return rc;
    snprintf(to, sizeof to, "System32\\drivers\\%s.sys", service);
    rc = RegSetValueExA(k, "ImagePath", 0, REG_EXPAND_SZ, (BYTE *)to, strlen(to) + 1);
    if (!rc) rc = RegSetValueExA(k, "Type", 0, REG_DWORD, (BYTE *)&one, sizeof one);
    if (!rc) rc = RegSetValueExA(k, "ErrorControl", 0, REG_DWORD, (BYTE *)&one, sizeof one);
    if (!rc) rc = RegSetValueExA(k, "Start", 0, REG_DWORD, (BYTE *)&demand, sizeof demand);
    RegCloseKey(k);
    return rc;
}

static void startDrivers(void) {
    static char ids[65536];
    static BOOL added[sizeof drivers / sizeof *drivers];
    if (CM_Get_Device_ID_ListA(NULL, ids, sizeof ids, CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS) return;
    for (char *id = ids; *id; id += strlen(id) + 1) {
        DEVINST dev;
        ULONG state, code, none = 0;
        int d = (int)(sizeof drivers / sizeof *drivers) - 1;
        while (d >= 0 && _strnicmp(id, drivers[d].id, strlen(drivers[d].id))) --d;
        if (d < 0 || CM_Locate_DevNodeA(&dev, id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
            CM_Get_DevNode_Status(&state, &code, dev, 0) != CR_SUCCESS || !(state & DN_HAS_PROBLEM)) continue;
        snprintf(status, sizeof status, "Touch: %.40s code %lu", id, code);
        if (code != CM_PROB_FAILED_INSTALL && code != CM_PROB_NOT_CONFIGURED) continue;
        const char *service = drivers[d].service ? drivers[d].service : "mshidkmdf";
        // Add it once: with three I2C controllers the file is already in use for the second one.
        LONG rc = drivers[d].service && !added[d] ? addService(service) : 0;
        added[d] = !rc;
        if (rc) { snprintf(status, sizeof status, "Touch: cannot add %s, error %ld", service, rc); continue; }
        CM_Set_DevNode_Registry_PropertyA(dev, CM_DRP_CLASSGUID, drivers[d].cls, strlen(drivers[d].cls) + 1, 0);
        CM_Set_DevNode_Registry_PropertyA(dev, CM_DRP_SERVICE, service, strlen(service) + 1, 0);
        if (drivers[d].filter)
            CM_Set_DevNode_Registry_PropertyA(dev, CM_DRP_LOWERFILTERS, drivers[d].filter, strlen(drivers[d].filter) + 2, 0);
        CM_Set_DevNode_Registry_PropertyA(dev, CM_DRP_CONFIGFLAGS, &none, sizeof none, 0);
        CM_Setup_DevNode(dev, CM_SETUP_DEVNODE_RESET);
        CM_Setup_DevNode(dev, CM_SETUP_DEVNODE_READY);
    }
}

static RECT keyRect(int index) {
    RECT area, r;
    int column = 0, row = 0;
    GetClientRect(window, &area);
    for (int i = 0; i < index; ++i)
        if ((column += keys[i].width) == COLS) { column = 0; ++row; }
    r.left = column * area.right / COLS;
    r.right = (column + keys[index].width) * area.right / COLS;
    r.top = STATUS_PX + row * ROW_PX;
    r.bottom = r.top + ROW_PX;
    return r;
}

static void sendKey(BYTE vk, BOOL up) {
    INPUT in = { .type = INPUT_KEYBOARD };
    in.ki.wVk = vk;
    in.ki.wScan = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
    in.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (vk >= VK_LEFT && vk <= VK_DOWN ? KEYEVENTF_EXTENDEDKEY : 0);
    SendInput(1, &in, sizeof in);
}

static void press(POINT p) {
    for (int i = 0; i < NKEYS; ++i) {
        RECT r = keyRect(i);
        if (!PtInRect(&r, p)) continue;
        BYTE vk = keys[i].vk;
        if (isModifier(vk)) {
            held[vk] = !held[vk];
            sendKey(vk, !held[vk]);
        } else {
            sendKey(vk, FALSE);
            sendKey(vk, TRUE);
            for (int m = VK_SHIFT; m <= VK_MENU; ++m)
                if (held[m]) { held[m] = FALSE; sendKey(m, TRUE); }
        }
        pressed = i;
        SetTimer(window, 2, 120, NULL);
        InvalidateRect(window, NULL, FALSE);
        return;
    }
}

static void paint(void) {
    static HFONT font, small;
    PAINTSTRUCT ps;
    RECT area;
    HDC screen = BeginPaint(window, &ps), dc = CreateCompatibleDC(screen);
    GetClientRect(window, &area);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, area.right, area.bottom);
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
    if (!font) {
        font = CreateFontA(34, 0, 0, 0, FW_NORMAL, 0, 0, 0, 0, 0, 0, 0, 0, "Segoe UI");
        small = CreateFontA(22, 0, 0, 0, FW_NORMAL, 0, 0, 0, 0, 0, 0, 0, 0, "Segoe UI");
    }
    FillRect(dc, &area, GetStockObject(BLACK_BRUSH));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    HGDIOBJ oldFont = SelectObject(dc, small);
    TextOutA(dc, 6, 2, status, strlen(status));
    HBRUSH normal = CreateSolidBrush(RGB(60, 60, 60)), lit = CreateSolidBrush(RGB(0, 110, 220));
    for (int i = 0; i < NKEYS; ++i) {
        RECT r = keyRect(i);
        InflateRect(&r, -2, -2);
        FillRect(dc, &r, i == pressed || held[keys[i].vk] ? lit : normal);
        SelectObject(dc, keys[i].shifted ? font : small);
        DrawTextA(dc, held[VK_SHIFT] && keys[i].shifted ? keys[i].shifted : keys[i].text, -1, &r,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    BitBlt(screen, 0, 0, area.right, area.bottom, dc, 0, 0, SRCCOPY);
    DeleteObject(normal);
    DeleteObject(lit);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(window, &ps);
}

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    POINT p = { (short)LOWORD(b), (short)HIWORD(b) };
    switch (m) {
    case WM_POINTERDOWN: // screen coordinates; handling it also stops the extra mouse click
        ScreenToClient(w, &p);
        press(p);
        return 0;
    case WM_LBUTTONDOWN: press(p); return 0;
    case WM_POINTERACTIVATE: return PA_NOACTIVATE;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_PAINT: paint(); return 0;
    case WM_TIMER:
        if (a == 2) {
            KillTimer(w, 2);
            pressed = -1;
        } else if (GetSystemMetrics(SM_DIGITIZER) & NID_READY) {
            KillTimer(w, 1);
            strcpy(status, "Touch ready");
        } else startDrivers();
        InvalidateRect(w, NULL, FALSE);
        return 0;
    }
    return DefWindowProcA(w, m, a, b);
}

int main(void) {
    // With QuickEdit a tap on the console would select text and freeze its output.
    SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE),
                   ENABLE_EXTENDED_FLAGS | ENABLE_PROCESSED_INPUT | ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_INSERT_MODE);
    WNDCLASSA c = { .lpfnWndProc = proc, .lpszClassName = "IowaTouchKeys", .hInstance = GetModuleHandleA(NULL),
                    .hCursor = LoadCursor(NULL, IDC_ARROW) };
    int width = GetSystemMetrics(SM_CXSCREEN), height = STATUS_PX + ROWS * ROW_PX;
    RegisterClassA(&c);
    window = CreateWindowExA(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, c.lpszClassName, "Keyboard", WS_POPUP,
                             0, GetSystemMetrics(SM_CYSCREEN) - height, width, height, NULL, NULL, c.hInstance, NULL);
    if (!window) { printf("touch-keys: no window, error %lu\n", GetLastError()); return 1; }
    ShowWindow(window, SW_SHOWNOACTIVATE);
    SetTimer(window, 1, 1000, NULL);
    for (MSG m; GetMessageA(&m, NULL, 0, 0) > 0;) DispatchMessageA(&m);
    return 0;
}
