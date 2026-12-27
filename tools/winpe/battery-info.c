// Prints what Windows gets from SwitchBattery.sys.
// zig cc -target aarch64-windows-gnu -Os battery-info.c -lcfgmgr32 -s -o battery-info.exe
#define UNICODE
#include <windows.h>
#include <winioctl.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <poclass.h>
#include <stdio.h>

int main(void) {
    static WCHAR path[1024];
    BATTERY_QUERY_INFORMATION query = {0};
    BATTERY_WAIT_STATUS wait = {0};
    BATTERY_INFORMATION info;
    BATTERY_STATUS st;
    ULONG tenthsK, none = 0;
    DWORD n;

    setvbuf(stdout, NULL, _IONBF, 0); // a crash must not lose the last lines
    if (CM_Get_Device_Interface_List((GUID *)&GUID_DEVICE_BATTERY, NULL, path, 1024, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) || !path[0])
        return printf("battery: no device\n"), 1;
    HANDLE h = CreateFile(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return printf("battery: open error %lu\n", GetLastError()), 1;
    if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_TAG, &none, sizeof none, &query.BatteryTag, sizeof query.BatteryTag, &n, NULL))
        return printf("battery: tag error %lu\n", GetLastError()), 1;
    query.InformationLevel = BatteryInformation;
    if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_INFORMATION, &query, sizeof query, &info, sizeof info, &n, NULL))
        return printf("battery: info error %lu\n", GetLastError()), 1;
    printf("battery: design %lu mWh, full %lu mWh, %lu cycles\n", info.DesignedCapacity, info.FullChargedCapacity, info.CycleCount);
    query.InformationLevel = BatteryTemperature;
    if (DeviceIoControl(h, IOCTL_BATTERY_QUERY_INFORMATION, &query, sizeof query, &tenthsK, sizeof tenthsK, &n, NULL))
        printf("battery: %.1f C\n", tenthsK / 10.0 - 273.1);
    wait.BatteryTag = query.BatteryTag;
    for (int i = 0; i < 3; i++, Sleep(2000)) {
        if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_STATUS, &wait, sizeof wait, &st, sizeof st, &n, NULL))
            return printf("battery: status error %lu\n", GetLastError()), 1;
        printf("battery: %lu mWh, %lu mV, %ld mW, state %lx\n", st.Capacity, st.Voltage, (long)st.Rate, st.PowerState);
    }
    return 0;
}
