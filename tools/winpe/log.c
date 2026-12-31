// "log start" loads IowaCrashLog.sys from the current folder. "command | log" shows the output of a
// command and adds it to the RAM log, so that it survives a crash. "log wait 5" waits 5 seconds (ping only waits once
// the network is up, and WinPE has no timeout.exe).
// zig cc -target aarch64-windows-gnu -Os log.c -ladvapi32 -s -o log.exe
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int start(void) {
    char path[MAX_PATH];
    DWORD n = GetFullPathNameA("IowaCrashLog.sys", MAX_PATH, path, NULL);
    SC_HANDLE m = OpenSCManagerA(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    SC_HANDLE s = n && n < MAX_PATH && m ? CreateServiceA(m, "IowaCrashLog", NULL, SERVICE_START, SERVICE_KERNEL_DRIVER,
        SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, path, NULL, NULL, NULL, NULL, NULL) : NULL;
    if (!s && m) s = OpenServiceA(m, "IowaCrashLog", SERVICE_START); // already in the image's registry
    if (!s || (!StartServiceA(s, 0, NULL) && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING)) return printf("crash log: error %lu\n", GetLastError()), 1;
    return printf("crash log: on\n"), 0;
}

int main(int argc, char **argv) {
    char data[512];
    DWORD n, done;
    if (argc > 1 && !strcmp(argv[1], "start")) return start();
    if (argc > 2 && !strcmp(argv[1], "wait")) return Sleep(1000 * (DWORD)atoi(argv[2])), 0;
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE log = CreateFileA("\\\\.\\IowaLog", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    while (ReadFile(in, data, sizeof data, &n, NULL) && n) {
        if (log != INVALID_HANDLE_VALUE) WriteFile(log, data, n, &done, NULL);
        WriteFile(out, data, n, &done, NULL);
    }
    return 0;
}
