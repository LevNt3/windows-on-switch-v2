// Shows what the Joy-Con rail driver reports in WinPE, for the given number of seconds.
// zig cc -target aarch64-windows-gnu -Os joycon-info.c -lcfgmgr32 -s -o joycon-info.exe
#include <windows.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HID_CLASS "{745a17a0-74d3-11d0-b6fe-00a0c90f57da}"
static GUID hidInterface = { 0x4d1e55b2, 0xf16f, 0x11cf, { 0x88, 0xcb, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 } };

// WinPE has mshidkmdf.sys but no INF for it, so bind it by hand (see touch-keys.c).
static void bindVhf(void) {
    static char ids[65536];
    if (CM_Get_Device_ID_ListA(NULL, ids, sizeof ids, CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS) return;
    for (char *id = ids; *id; id += strlen(id) + 1) {
        DEVINST dev;
        ULONG state, code, none = 0;
        if (_strnicmp(id, "VHF\\", 4) || CM_Locate_DevNodeA(&dev, id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
            CM_Get_DevNode_Status(&state, &code, dev, 0) != CR_SUCCESS || !(state & DN_HAS_PROBLEM)) continue;
        CM_Set_DevNode_Registry_PropertyA(dev, CM_DRP_CLASSGUID, HID_CLASS, sizeof HID_CLASS, 0);
        CM_Set_DevNode_Registry_PropertyA(dev, CM_DRP_SERVICE, "mshidkmdf", sizeof "mshidkmdf", 0);
        CM_Set_DevNode_Registry_PropertyA(dev, CM_DRP_CONFIGFLAGS, &none, sizeof none, 0);
        CM_Setup_DevNode(dev, CM_SETUP_DEVNODE_RESET);
        CM_Setup_DevNode(dev, CM_SETUP_DEVNODE_READY);
    }
}

typedef struct { HANDLE file; OVERLAPPED io; BYTE data[64]; WORD buttons; int count; } PAD;

static void show(PAD *p, int n) {
    short axis[4];
    memcpy(axis, p->data + 4, sizeof axis); // NWCP_GAMEPAD_REPORT: id, 16 buttons, hat, 4 axes
    printf("pad %d: buttons %04x, left %d %d, right %d %d\n", n, p->buttons, axis[0], axis[1], axis[2], axis[3]);
}

int main(int argc, char **argv) {
    static char list[16384];
    static PAD pads[4];
    int n = 0;
    ULONGLONG end = GetTickCount64() + 1000ull * (argc > 1 ? atoi(argv[1]) : 20);
    setvbuf(stdout, NULL, _IONBF, 0);
    bindVhf();
    Sleep(2000); // the HID devices appear a moment later
    if (CM_Get_Device_Interface_ListA(&hidInterface, NULL, list, sizeof list, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS)
        list[0] = 0;
    for (char *path = list; *path && n < 4; path += strlen(path) + 1) {
        CharLowerA(path);
        if (!strstr(path, "vid_057e")) continue;
        PAD *p = &pads[n];
        p->file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (p->file == INVALID_HANDLE_VALUE) { printf("%s: error %lu\n", path, GetLastError()); continue; }
        p->io.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
        ReadFile(p->file, p->data, sizeof p->data, NULL, &p->io);
        n++;
    }
    printf("%d Joy-Con devices, press buttons now\n", n);
    while (GetTickCount64() < end) {
        for (int i = 0; i < n; i++) {
            DWORD got;
            WORD buttons;
            if (!GetOverlappedResult(pads[i].file, &pads[i].io, &got, FALSE)) continue;
            memcpy(&buttons, pads[i].data + 1, sizeof buttons);
            if (got >= 12 && (!pads[i].count++ || buttons != pads[i].buttons)) { pads[i].buttons = buttons; show(&pads[i], i); }
            ReadFile(pads[i].file, pads[i].data, sizeof pads[i].data, NULL, &pads[i].io);
        }
        Sleep(5);
    }
    for (int i = 0; i < n; i++) {
        printf("pad %d: %d reports\n", i, pads[i].count);
        CancelIo(pads[i].file);
        CloseHandle(pads[i].file); // an open handle would stop pnputil from switching the device off
    }
    return 0;
}
