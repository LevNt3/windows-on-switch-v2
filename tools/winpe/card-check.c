// Reads \iowa-pattern.bin from the SD card past Windows' cache and compares every byte. Exit code 0: all correct.
// Word number i of the file is i * 0x9E3779B1, so data from a wrong place on the card is noticed too.
// It waits up to 30 seconds for the card, because Windows finds the drive some time after the driver starts.
#include <windows.h>
#include <stdio.h>

#define SIZE  (32u << 20)
#define CHUNK (1u << 20)

int main(void) {
    char path[] = "C:\\iowa-pattern.bin";
    HANDLE file = INVALID_HANDLE_VALUE;
    DWORD *data = VirtualAlloc(NULL, CHUNK, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE), got, bad = 0, error = 0;
    if (!data) return printf("no memory\n"), 1;
    for (int tries = 0; tries < 30 && file == INVALID_HANDLE_VALUE; tries++) {
        for (path[0] = 'C'; path[0] <= 'W'; path[0]++) {
            file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
            if (file != INVALID_HANDLE_VALUE) break;
        }
        if (file == INVALID_HANDLE_VALUE) Sleep(1000);
    }
    if (file == INVALID_HANDLE_VALUE) return printf("no drive with iowa-pattern.bin after 30 s\n"), 1;
    ULONGLONG start = GetTickCount64();
    DWORD word = 0;
    for (; word < SIZE / 4; word += CHUNK / 4) {
        if (!ReadFile(file, data, CHUNK, &got, NULL) || got != CHUNK) {
            error = GetLastError();
            break;
        }
        for (DWORD i = 0; i < CHUNK / 4; i++) bad += data[i] != (word + i) * 0x9E3779B1u;
    }
    DWORD ms = (DWORD)(GetTickCount64() - start) + 1;
    printf("%c: %lu of %u MB read in %lu ms, %lu KB/s, %lu wrong words, error %lu\n", path[0], (unsigned long)(word >> 18),
           SIZE >> 20, (unsigned long)ms, (unsigned long)(word / 256 * 1000ull / ms), (unsigned long)bad, (unsigned long)error);
    return bad || word < SIZE / 4;
}
