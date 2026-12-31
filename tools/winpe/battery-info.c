// Prints what Windows gets from SwitchBattery.sys.
// zig cc -target aarch64-windows-gnu -Os battery-info.c -lcfgmgr32 -ladvapi32 -s -o battery-info.exe
// With the voltage from before a change (1 for the first time) it also reads the fan. The exit code is then
// the lowest voltage in mV, or 0 if something could not be read, the battery dropped sharply or the fan stopped.
#define UNICODE
#include <windows.h>
#include <winioctl.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <poclass.h>
#include <stdio.h>
#include <stdlib.h>

#define POWER_OK(before, lowest, rpm) ((lowest) + 200 >= (before) && (lowest) >= 3500 && (rpm) >= 500)
_Static_assert(POWER_OK(1, 4200, 6500) && POWER_OK(4200, 4000, 500) && !POWER_OK(4200, 3999, 6500) &&
               !POWER_OK(1, 3499, 6500) && !POWER_OK(4200, 4200, 0), "power check");

static DWORD fan(const WCHAR *name) {
    DWORD value = 0, size = sizeof value;
    RegGetValue(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\IowaFan", name, RRF_RT_REG_DWORD, NULL, &value, &size);
    return value;
}

int main(int argc, char **argv) {
    const int failed = argc < 2; // the exit code for "could not read"
    DWORD lowest = ~0u, fastest = 0;
    static WCHAR path[1024];
    BATTERY_QUERY_INFORMATION query = {0};
    BATTERY_WAIT_STATUS wait = {0};
    BATTERY_INFORMATION info;
    BATTERY_STATUS st;
    ULONG tenthsK, none = 0;
    DWORD n;

    setvbuf(stdout, NULL, _IONBF, 0); // a crash must not lose the last lines
    if (CM_Get_Device_Interface_List((GUID *)&GUID_DEVICE_BATTERY, NULL, path, 1024, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) || !path[0])
        return printf("battery: no device\n"), failed;
    HANDLE h = CreateFile(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return printf("battery: open error %lu\n", GetLastError()), failed;
    if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_TAG, &none, sizeof none, &query.BatteryTag, sizeof query.BatteryTag, &n, NULL))
        return printf("battery: tag error %lu\n", GetLastError()), failed;
    query.InformationLevel = BatteryInformation;
    if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_INFORMATION, &query, sizeof query, &info, sizeof info, &n, NULL))
        return printf("battery: info error %lu\n", GetLastError()), failed;
    printf("battery: design %lu mWh, full %lu mWh, %lu cycles\n", info.DesignedCapacity, info.FullChargedCapacity, info.CycleCount);
    query.InformationLevel = BatteryTemperature;
    if (DeviceIoControl(h, IOCTL_BATTERY_QUERY_INFORMATION, &query, sizeof query, &tenthsK, sizeof tenthsK, &n, NULL))
        printf("battery: %.1f C\n", tenthsK / 10.0 - 273.1);
    wait.BatteryTag = query.BatteryTag;
    for (int i = 0; i < 3; i++) {
        if (i) Sleep(2000);
        if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_STATUS, &wait, sizeof wait, &st, sizeof st, &n, NULL))
            return printf("battery: status error %lu\n", GetLastError()), failed;
        printf("battery: %lu mWh, %lu mV, %ld mW, state %lx\n", st.Capacity, st.Voltage, (long)st.Rate, st.PowerState);
        if (failed) continue;
        DWORD rpm = fan(L"RPM"); // one 0 can be a bad sample, and the first one can be from before the change
        printf("fan: %lu RPM, duty %lu, SoC %lu C, board %lu C\n", rpm, fan(L"Duty"), fan(L"SocC"), fan(L"BoardC"));
        if (i && rpm > fastest) fastest = rpm;
        if (st.Voltage < lowest) lowest = st.Voltage;
    }
    if (!failed && POWER_OK(strtoul(argv[1], NULL, 10), lowest, fastest)) return lowest;
    return 0;
}
