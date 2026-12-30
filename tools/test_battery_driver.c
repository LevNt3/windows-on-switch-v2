// gcc -std=gnu11 -fshort-wchar -Wall -Wextra -Werror -Itools/host-wdk tools/test_battery_driver.c -o /tmp/test_battery_driver && /tmp/test_battery_driver
// Runs the whole battery driver on a pretend Windows with a simulated MAX17050: short faults, lasting faults, sleep.
#include "../drivers-iowa/SwitchBattery/SwitchBattery.c"

static USHORT gauge[256];
static struct { int skip, fail, reads; NTSTATUS how; } bus; // after "skip" good reads the next "fail" fail

static NTSTATUS host_i2c(const UCHAR *tx, ULONG tx_bytes, UCHAR *rx, ULONG rx_bytes) {
    assert(tx_bytes == 1 && rx_bytes == 2); // the driver never writes to the gauge
    bus.reads++;
    if (bus.skip) bus.skip--;
    else if (bus.fail) { bus.fail--; memset(rx, 0, 2); return bus.how; }
    rx[0] = (UCHAR)gauge[tx[0]]; rx[1] = (UCHAR)(gauge[tx[0]] >> 8);
    return STATUS_SUCCESS;
}
static void faults(int skip, int fail, NTSTATUS how) { bus.skip = skip; bus.fail = fail; bus.how = how; bus.reads = 0; }

enum { DESIGN = 17267, FULL = 16705, USUAL = 15947, FOREVER = 1 << 30 };
static const NTSTATUS kinds[] = { STATUS_NO_SUCH_DEVICE, STATUS_IO_DEVICE_ERROR };

static void prepare(void) {
    memset(gauge, 0, sizeof gauge);
    gauge[0x21] = 0xAC; gauge[0x18] = 0x2476; gauge[0x10] = 9030; gauge[0x17] = 12;
    gauge[0x09] = 0xC800; gauge[0x05] = 5000; gauge[0x06] = 0x3700; gauge[0x0A] = (USHORT)-6400; gauge[0x11] = 1000; gauge[0x08] = 30 << 8;
    faults(0, 0, 0);
    host_battery_changes = 0;
    host_add();
}
static void fresh(void) {
    prepare();
    assert(host_start() == STATUS_SUCCESS && host_pnp.EvtDeviceSelfManagedIoInit(HOST_HANDLE) == STATUS_SUCCESS);
}
static NTSTATUS tag(ULONG *t) { return host_battery.QueryTag(host_battery.Context, t); }
static NTSTATUS state(BATTERY_STATUS *s) { return host_battery.QueryStatus(host_battery.Context, 1, s); }
static NTSTATUS query(BATTERY_QUERY_INFORMATION_LEVEL what, void *out, ULONG bytes) {
    ULONG n = 99;
    NTSTATUS status = host_battery.QueryInformation(host_battery.Context, 1, what, 0, out, bytes, &n);
    assert(n == (status == STATUS_SUCCESS ? bytes : 0));
    return status;
}

static int bad;
#define CHECK(what) do { if (!(what)) printf("line %d: %s\n", __LINE__, #what), bad++; } while (0)

static void readings(void) {
    BATTERY_STATUS s; BATTERY_INFORMATION i; ULONG t, n;
    fresh();
    CHECK(tag(&t) == STATUS_SUCCESS && t == 1);
    CHECK(state(&s) == STATUS_SUCCESS && s.PowerState == BATTERY_DISCHARGING && s.Capacity == 9250 && s.Voltage == 4000 && s.Rate == -4000);
    CHECK(query(BatteryInformation, &i, sizeof i) == STATUS_SUCCESS && i.DesignedCapacity == DESIGN && i.FullChargedCapacity == FULL && i.CycleCount == 12);
    CHECK(query(BatteryTemperature, &n, sizeof n) == STATUS_SUCCESS && n == 3031);
    CHECK(query(BatteryEstimatedTime, &n, sizeof n) == STATUS_SUCCESS && n == 5625);
    // Charging, full on the charger, and nearly empty
    gauge[0x0A] = 6400; CHECK(state(&s) == STATUS_SUCCESS && s.PowerState == (BATTERY_POWER_ON_LINE | BATTERY_CHARGING) && s.Rate == 4000);
    gauge[0x0A] = 0; CHECK(state(&s) == STATUS_SUCCESS && s.PowerState == BATTERY_POWER_ON_LINE);
    CHECK(query(BatteryEstimatedTime, &n, sizeof n) == STATUS_SUCCESS && n == BATTERY_UNKNOWN_TIME);
    gauge[0x0A] = (USHORT)-6400; gauge[0x06] = 0x0500; CHECK(state(&s) == STATUS_SUCCESS && s.PowerState == (BATTERY_DISCHARGING | BATTERY_CRITICAL));
    // The gauge can count a little more than "full" (16712 of 16705 mWh on the console). Windows must not see more than 100 %.
    gauge[0x05] = 9040; CHECK(state(&s) == STATUS_SUCCESS && s.Capacity == FULL);
    // An old tag is another battery.
    CHECK(host_battery.QueryStatus(host_battery.Context, 2, &s) == STATUS_NO_SUCH_DEVICE);
}

static void broken_reads(void) {
    BATTERY_STATUS s, good; BATTERY_INFORMATION i; ULONG t, n;
    for (int k = 0; k < 2; k++) {
        fresh();
        assert(state(&good) == STATUS_SUCCESS);
        for (int at = 0; at < 4; at++) {
            for (int count = 1; count <= 2; count++) { // short: nobody notices
                faults(at, count, kinds[k]);
                CHECK(state(&s) == STATUS_SUCCESS && !memcmp(&s, &good, sizeof s) && bus.reads == 4 + count);
            }
            // Lasting: an error and an untouched answer. Never "no battery", never 0 %, and only three tries.
            faults(at, FOREVER, kinds[k]);
            memset(&s, 0x55, sizeof s);
            CHECK(state(&s) == STATUS_IO_DEVICE_ERROR && s.PowerState == 0x55555555 && s.Capacity == 0x55555555 && bus.reads == at + 3);
        }
        // It lasts for many queries. The battery stays, and is right at the first query after it.
        faults(0, FOREVER, kinds[k]);
        for (int q = 0; q < 50; q++) CHECK(state(&s) == STATUS_IO_DEVICE_ERROR);
        CHECK(query(BatteryTemperature, &n, sizeof n) == STATUS_IO_DEVICE_ERROR);
        CHECK(query(BatteryEstimatedTime, &n, sizeof n) == STATUS_SUCCESS && n == BATTERY_UNKNOWN_TIME);
        CHECK(query(BatteryInformation, &i, sizeof i) == STATUS_SUCCESS && i.DesignedCapacity == DESIGN && i.FullChargedCapacity == FULL);
        CHECK(tag(&t) == STATUS_SUCCESS && t == 1);
        faults(0, 0, 0);
        CHECK(state(&s) == STATUS_SUCCESS && !memcmp(&s, &good, sizeof s));
    }
}

static void capacities(void) {
    BATTERY_INFORMATION i; BATTERY_STATUS s;
    // Neither capacity can be read at the start: the usual ones, but only until the gauge answers again.
    for (int k = 0; k < 2; k++) {
        prepare(); faults(1, FOREVER, kinds[k]);
        assert(host_start() == STATUS_SUCCESS && host_pnp.EvtDeviceSelfManagedIoInit(HOST_HANDLE) == STATUS_SUCCESS);
        CHECK(query(BatteryInformation, &i, sizeof i) == STATUS_SUCCESS && i.DesignedCapacity == USUAL && i.FullChargedCapacity == USUAL);
        faults(0, 0, 0);
        CHECK(query(BatteryInformation, &i, sizeof i) == STATUS_SUCCESS && i.DesignedCapacity == DESIGN && i.FullChargedCapacity == FULL);
        CHECK(i.DefaultAlert1 == DESIGN / 10 && i.DefaultAlert2 == DESIGN / 20);
        // Once known they are not read again: Windows compares the charge with them.
        gauge[0x10] = 9000; faults(0, 0, 0);
        CHECK(query(BatteryInformation, &i, sizeof i) == STATUS_SUCCESS && i.FullChargedCapacity == FULL && bus.reads == 1);
    }
    // A gauge that says 0 is not believed.
    prepare(); gauge[0x10] = 0; assert(host_start() == STATUS_SUCCESS && host_pnp.EvtDeviceSelfManagedIoInit(HOST_HANDLE) == STATUS_SUCCESS);
    CHECK(query(BatteryInformation, &i, sizeof i) == STATUS_SUCCESS && i.FullChargedCapacity == USUAL);
    gauge[0x05] = 8700; CHECK(state(&s) == STATUS_SUCCESS && s.Capacity == USUAL);
}

static void sleep_and_resume(void) {
    BATTERY_INFORMATION i; BATTERY_STATUS s; ULONG t;
    for (int k = 0; k < 2; k++) {
        fresh();
        host_sleep(); gauge[0x10] = 9000; // learned a new value meanwhile
        CHECK(host_resume() == STATUS_SUCCESS && host_battery_changes == 1);
        CHECK(query(BatteryInformation, &i, sizeof i) == STATUS_SUCCESS && i.FullChargedCapacity == 16650);
        // Only the capacities fail: the known ones stay.
        host_sleep(); faults(1, 6, kinds[k]);
        CHECK(host_resume() == STATUS_SUCCESS);
        CHECK(query(BatteryInformation, &i, sizeof i) == STATUS_SUCCESS && i.DesignedCapacity == DESIGN && i.FullChargedCapacity == 16650);
        // Nor is a full charge of 0 believed then.
        host_sleep(); faults(0, 0, 0); gauge[0x10] = 0;
        CHECK(host_resume() == STATUS_SUCCESS);
        CHECK(query(BatteryInformation, &i, sizeof i) == STATUS_SUCCESS && i.FullChargedCapacity == 16650);
        gauge[0x10] = 9000;
        // The bus needs longer than three tries: errors, then readings. An error here would remove the battery for good.
        host_sleep(); faults(0, 6, kinds[k]);
        CHECK(host_resume() == STATUS_SUCCESS);
        CHECK(tag(&t) == STATUS_SUCCESS && t == 1);
        CHECK(state(&s) == STATUS_IO_DEVICE_ERROR);
        CHECK(state(&s) == STATUS_SUCCESS && s.Capacity == 9250);
        // Another chip answers: that is not our battery.
        host_sleep(); faults(0, 0, 0); gauge[0x21] = 0xAD;
        CHECK(host_resume() == STATUS_DEVICE_DOES_NOT_EXIST && tag(&t) == STATUS_NO_SUCH_DEVICE && t == BATTERY_TAG_INVALID);
        // The first start does fail without an answer, also after the hardware was taken away.
        fresh(); host_sleep(); host_release(); faults(0, FOREVER, kinds[k]);
        CHECK(host_start() == kinds[k] && tag(&t) == STATUS_NO_SUCH_DEVICE && host_battery.QueryStatus(host_battery.Context, 1, &s) == STATUS_NO_SUCH_DEVICE);
    }
}

int main(void) {
    readings(); broken_reads(); capacities(); sleep_and_resume();
    puts(bad ? "Battery driver: FAILED" : "Battery driver: PASS");
    return bad != 0;
}
