// Build with zig cc -target aarch64-windows-gnu -Os iowa-info.c -lcfgmgr32 -luser32 -s -o iowa-info.exe
#include <windows.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void property(DEVINST dev, ULONG key, char *out, ULONG size) {
    if (CM_Get_DevNode_Registry_PropertyA(dev, key, NULL, out, &size, 0) != CR_SUCCESS)
        out[0] = 0;
}

static void summary(void) {
    SYSTEM_INFO cpu;
    GetNativeSystemInfo(&cpu);
    MEMORYSTATUSEX ram = { .dwLength = sizeof(ram) };
    system("cls");
    puts("IOWA v2 /   WinPE diagnostics");
    system("ver");
    printf("%s   %lu logical CPUs   %d x %d pixels\n",
           cpu.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64 ? "ARM64" : "Other",
           cpu.dwNumberOfProcessors, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    if (GlobalMemoryStatusEx(&ram))
        printf("RAM  %llu MiB usable   %llu MiB available\n",
           ram.ullTotalPhys >> 20, ram.ullAvailPhys >> 20);
    else puts("RAM unavailable");
    fflush(stdout);
}

static int report(void) {
    summary();
    puts("Reading Plug and Play devices...");
    fflush(stdout);
    ULONG len, flags = CM_GETIDLIST_FILTER_PRESENT;
    CONFIGRET rc = CM_Get_Device_ID_List_SizeA(&len, NULL, flags);
    if (rc != CR_SUCCESS) return (int)rc;
    char *ids = calloc(len, 1);
    if (!ids) return CR_OUT_OF_MEMORY;
    rc = CM_Get_Device_ID_ListA(NULL, ids, len, flags);
    if (rc != CR_SUCCESS) {
        free(ids);
        return (int)rc;
    }

    unsigned total = 0, issues = 0, missing = 0, usb = 0, display = 0, unknown = 0, count = 0;
    char (*rows)[64] = calloc(len / 2 + 1, sizeof(*rows));
    if (!rows) { free(ids); return CR_OUT_OF_MEMORY; }
    for (char *id = ids; *id; id += strlen(id) + 1) {
        DEVINST dev;
        ULONG status, code;
        char cls[128], service[128];
        total++;
        if (CM_Locate_DevNodeA(&dev, id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
            CM_Get_DevNode_Status(&status, &code, dev, 0) != CR_SUCCESS) {
            unknown++;
            continue;
        }
        property(dev, CM_DRP_CLASS, cls, sizeof(cls));
        property(dev, CM_DRP_SERVICE, service, sizeof(service));
        int isUSB = !_stricmp(cls, "USB") || !_strnicmp(id, "USB\\", 4);
        int isDisplay = !_stricmp(cls, "Display");
        usb += isUSB;
        display += isDisplay;
        if (!(status & DN_HAS_PROBLEM)) code = 0;
        issues += code != 0;
        missing += code == CM_PROB_FAILED_INSTALL;
        if (!code && !isUSB && !isDisplay && _strnicmp(id, "ACPI\\", 5)) continue;
        snprintf(rows[count++], sizeof(*rows), "%3lu  %-26.26s %.15s", code, id,
                 service[0] ? service : "-");
    }

    const unsigned perPage = 8, pages = count ? (count + perPage - 1) / perPage : 1;
    for (unsigned page = 0; page < pages; ++page) {
        summary();
        printf("%u devices   USB %u   Display %u   Unknown %u\n", total, usb, display, unknown);
        printf("%u problems   %u missing drivers (code 28)\n\n", issues, missing);
        printf("ACPI, USB, display and problems    %u/%u\n", page + 1, pages);
        puts("Code Device ID                  Service");
        for (unsigned i = page * perPage; i < count && i < (page + 1) * perPage; ++i)
            puts(rows[i]);
        puts("\n0 = no PnP problem. Next page in 12 seconds.");
        fflush(stdout);
        Sleep(12000);
    }
    free(rows);
    free(ids);
    return 0;
}

int main(void) {
    for (;;) {
        int error = report();
        if (error) {
            printf("PnP query failed: %d. Retrying in 12 seconds.\n", error);
            fflush(stdout);
            Sleep(12000);
        }
    }
}
