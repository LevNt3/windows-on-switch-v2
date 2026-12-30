// gcc -std=gnu11 -fshort-wchar -Wall -Wextra -Werror -Itools/host-wdk tools/test_touch_driver.c -o /tmp/test_touch_driver && /tmp/test_touch_driver
// Runs the whole touch driver on a pretend Windows with a simulated FTM4: lost lifts, held fingers, sleep, a restarting chip.
#include "../drivers-iowa/SwitchTouchFtm4/SwitchTouchFtm4.c"

// The chip. It keeps up to 128 events, scans only after 0x93, and hears nothing but 0x91 while it sleeps.
static struct {
    UCHAR fifo[128][8];
    int count, sensing, asleep, down[10];
    int starts;
} chip;
// The bus: the next "fail" transfers fail. With "eaten", a failed read still takes the event out of the chip.
static struct { int fail, eaten; NTSTATUS how; int transfers; } bus;

static void chip_event(int id, int slot, int x, int y) {
    if (!chip.sensing || chip.asleep || chip.count == 128) return;
    // x and y as on the portrait screen
    int lx = 1279 - y, ly = x;
    UCHAR raw[8] = { (UCHAR)(slot << 4 | id), (UCHAR)(lx >> 4), (UCHAR)(ly >> 4), (UCHAR)((lx & 15) << 4 | (ly & 15)) };
    memcpy(chip.fifo[chip.count++], raw, 8);
}
static void down(int slot, int x, int y) { chip.down[slot] = 1; chip_event(3, slot, x, y); }
static void move(int slot, int x, int y) { chip_event(5, slot, x, y); }
static void up(int slot) { chip.down[slot] = 0; chip_event(4, slot, 0, 0); }
static void chip_reset(void) { // after a glitch: nothing is scanned until it is started again
    memset(&chip, 0, sizeof chip);
    chip.fifo[chip.count++][0] = 0x10;
}

static NTSTATUS host_i2c(const UCHAR *tx, ULONG tx_bytes, UCHAR *rx, ULONG rx_bytes) {
    int failed = bus.fail > 0;
    bus.transfers++;
    if (failed) bus.fail--;
    if (failed && !bus.eaten) return bus.how;
    if (chip.asleep && tx[0] != 0x91) return STATUS_NO_SUCH_DEVICE;
    switch (tx[0]) {
    case 0x85:
        assert(tx_bytes == 1 && rx_bytes == 8);
        memset(rx, 0, 8);
        if (chip.count) { memcpy(rx, chip.fifo[0], 8); memmove(chip.fifo[0], chip.fifo[1], 8 * (size_t)--chip.count); }
        break;
    case 0xB6: assert(tx_bytes == 3 && rx_bytes == 7 && tx[2] == 4); memcpy(rx, "\0\x36\x70\0\0\0\0", 7); break;
    case 0xA1: chip.count = 0; break;
    case 0xC3: assert(tx_bytes == 2 && tx[1] == 1); break;
    case 0x93: chip.sensing = 1; chip.starts++; break;
    case 0x92: chip.sensing = 0; break;
    case 0x90: chip.asleep = 1; chip.sensing = 0; break;
    case 0x91: chip.asleep = 0; break;
    default: assert(!"unknown command");
    }
    if (failed) { if (rx_bytes) memset(rx, 0xFF, rx_bytes); return bus.how; }
    return STATUS_SUCCESS;
}

// What Windows sees. A finger must never vanish without a report that lifts it.
static struct { int reports, downs, ups, drags, vanished, fingers, on[10], x[10], y[10]; } win;

void host_vhf_new(void) { memset(&win, 0, sizeof win); }
void host_report(const UCHAR *p, ULONG bytes) {
    const FTM4_HID_TOUCH_REPORT *r = (const void *)p;
    int seen[10] = { 0 };
    assert(bytes == 62 && r->ReportId == 1 && r->ContactCount <= 10);
    win.reports++;
    for (int i = 0; i < r->ContactCount; i++) {
        const FTM4_HID_CONTACT *c = &r->Contacts[i];
        int id = c->ContactId, tip = c->Flags & 1;
        assert(id < 10 && !seen[id] && c->X <= 719 && c->Y <= 1279 && (c->Flags == 3 || c->Flags == 0));
        seen[id] = 1;
        if (tip && !win.on[id]) win.downs++;
        if (!tip && win.on[id]) win.ups++;
        if (tip && win.on[id] && abs(c->X - win.x[id]) + abs(c->Y - win.y[id]) > 200) win.drags++; // no finger is that fast
        win.on[id] = tip; win.x[id] = c->X; win.y[id] = c->Y;
    }
    win.fingers = 0;
    for (int id = 0; id < 10; id++) { win.vanished += win.on[id] && !seen[id]; win.fingers += win.on[id]; }
}

static void polls(int n) { while (n--) host_poll(); }
static void fresh(void) {
    memset(&chip, 0, sizeof chip); memset(&bus, 0, sizeof bus); memset(&win, 0, sizeof win);
    bus.how = STATUS_NO_SUCH_DEVICE;
    host_timer_on = 0;
    host_add();
    assert(host_start() == STATUS_SUCCESS && chip.sensing && chip.starts == 1 && host_registry == 0);
}

static int bad;
#define CHECK(what) do { if (!(what)) printf("line %d: %s\n", __LINE__, #what), bad++; } while (0)

static void taps(void) {
    fresh();
    down(0, 100, 200); up(0); // a whole tap between two polls
    polls(1); CHECK(win.downs == 1 && win.ups == 1 && win.fingers == 0);
    int quiet = win.reports;
    polls(500); CHECK(win.reports == quiet && !win.vanished); // nobody touches: silence

    // Ten fingers, all moving, in any order; the one that is lifted first is not the last one.
    for (int i = 0; i < 10; i++) down(i, 60 * i, 100 * i);
    polls(1); CHECK(win.fingers == 10);
    for (int n = 1; n < 40; n++) { for (int i = 0; i < 10; i++) move(i, 60 * i + n, 100 * i + n); polls(1); }
    CHECK(win.fingers == 10 && win.x[9] == 540 + 39 && win.y[9] == 900 + 39 && !win.drags);
    for (int i = 0; i < 10; i += 2) up(i);
    polls(1); CHECK(win.fingers == 5 && win.on[1] && win.on[9] && !win.on[0]);
    for (int i = 1; i < 10; i += 2) up(i);
    polls(1); CHECK(win.fingers == 0 && win.downs == 11 && win.ups == 11 && !win.vanished);
    // More events than one poll reads are only late.
    for (int i = 0; i < 40; i++) { down(i % 10, 50, 60); up(i % 10); }
    polls(5); CHECK(win.downs == 51 && win.ups == 51 && chip.count == 0);
}

static void held(void) {
    // A finger that rests sends no events, but Windows needs a steady stream of reports to see it held.
    fresh();
    down(3, 300, 400); down(4, 500, 600);
    polls(1);
    int before = win.reports;
    polls(1000); // 10 s
    CHECK(win.reports - before == 1000 && win.fingers == 2 && win.downs == 2 && win.ups == 0 && win.x[3] == 300 && win.y[4] == 600);
    move(4, 501, 600); before = win.reports;
    polls(1); CHECK(win.reports - before == 1); // no second one in a poll that already had one
    up(3); polls(10); CHECK(win.fingers == 1);
    up(4); polls(1); before = win.reports;
    polls(100); CHECK(win.reports == before && win.fingers == 0 && win.downs == 2 && !win.vanished);
}

static void lost_events(void) {
    // The lift is lost with a failed read. Without another touch the finger is lifted within 0.4 s.
    fresh();
    down(0, 100, 200); polls(1);
    up(0); bus.fail = 1; bus.eaten = 1; polls(1);
    CHECK(win.fingers == 1);
    polls(40); CHECK(win.fingers == 0 && win.ups == 1 && !win.vanished);
    // The next tap comes before that, far away, with the same number: two taps, no line between them.
    down(0, 100, 200); polls(1);
    up(0); bus.fail = 1; polls(1);
    down(0, 600, 1100); polls(1);
    CHECK(win.drags == 0 && win.downs == 3 && win.ups == 2 && win.x[0] == 600);
    up(0); polls(1); CHECK(win.fingers == 0 && win.ups == 3);
    // The lift is lost, and then the chip says something that is not about this finger.
    down(0, 100, 200); polls(1);
    up(0); bus.fail = 1; polls(1);
    chip_event(0x0F, 0, 0, 0); polls(41);
    CHECK(win.fingers == 0);
    // The failed read lost nothing: a moving finger stays down the whole time.
    fresh();
    down(2, 100, 200); polls(1);
    bus.fail = 1; bus.eaten = 0; polls(1);
    for (int i = 0; i < 100; i++) { move(2, 100 + i, 200); polls(1); }
    CHECK(win.downs == 1 && win.ups == 0 && win.fingers == 1);
    // The bus is dead for a long time while two fingers rest: both are lifted once, and work again after it.
    down(5, 300, 300); polls(1);
    bus.fail = 1 << 20; polls(500); CHECK(win.fingers == 0 && win.ups == 2);
    bus.fail = 0; move(5, 300, 310); polls(1); CHECK(win.fingers >= 1 && win.on[5]);
    up(5); up(2); polls(2); CHECK(win.fingers == 0 && !win.vanished);
}

static void sleep_and_resume(void) {
    // The finger is lifted while the device sleeps, so the chip never tells.
    fresh();
    down(1, 100, 200); polls(3); CHECK(win.fingers == 1);
    host_sleep(); chip.down[1] = 0; CHECK(!chip.sensing);
    CHECK(host_resume() == STATUS_SUCCESS && chip.sensing);
    polls(40); CHECK(win.fingers == 0 && win.ups == 1 && !win.vanished);
    down(1, 50, 60); polls(1); up(1); polls(1); CHECK(win.downs == 2 && win.ups == 2);
    // It stays on the glass and the chip reports it as new.
    down(1, 100, 200); polls(1);
    host_sleep(); CHECK(host_resume() == STATUS_SUCCESS);
    down(1, 100, 200); polls(50); CHECK(win.fingers == 1 && !win.vanished);
    up(1); polls(1); CHECK(win.fingers == 0);
    // Another finger takes its number far away.
    down(1, 100, 200); polls(1);
    host_sleep(); CHECK(host_resume() == STATUS_SUCCESS);
    down(1, 700, 1200); polls(1); CHECK(!win.drags && win.fingers == 1);
    up(1); polls(1);

    // The bus needs longer than the three tries to come back: the touch screen must not be gone for good.
    host_sleep(); bus.fail = 12;
    CHECK(host_resume() == STATUS_SUCCESS);
    polls(500); CHECK(chip.sensing && host_registry == 0);
    down(1, 10, 10); polls(1); CHECK(win.on[1]);
    up(1); polls(1); CHECK(win.fingers == 0 && !win.vanished);
    // Dead for good: no error loop that keeps the bus busy.
    host_sleep(); bus.fail = 1 << 30;
    CHECK(host_resume() == STATUS_SUCCESS);
    int before = bus.transfers;
    polls(1000); CHECK(bus.transfers - before < 200);
    if (host_timer_on) host_sleep();
    host_release();
    // The first start still fails if nothing answers, and so does one after the hardware was taken away.
    host_timer_on = 0; bus.fail = 1 << 30; CHECK(host_start() == STATUS_NO_SUCH_DEVICE && !host_timer_on);
}

static void restarted_chip(void) {
    // The chip restarts by itself, says so (0x10) and does not scan until it is told to.
    fresh();
    down(6, 100, 200); polls(1);
    chip_reset(); polls(200);
    CHECK(chip.sensing && chip.starts == 1 && win.fingers == 0 && !win.vanished);
    down(6, 100, 200); polls(1); up(6); polls(1); CHECK(win.downs == 2 && win.ups == 2);
    // The one message about it is lost in a failed read: touch works again within a second.
    for (int lost = 1; lost < 40; lost += 6) {
        fresh();
        down(6, 100, 200); polls(1);
        chip_reset(); bus.fail = lost; bus.eaten = 1; polls(lost + 100);
        CHECK(chip.sensing && chip.starts == 1 && win.fingers == 0 && !win.vanished);
        down(6, 100, 200); polls(1); CHECK(win.on[6]);
    }
    // A failed read that lost nothing: a chip that goes on reporting is left alone, a quiet one is started once.
    fresh();
    down(6, 100, 200); polls(1);
    bus.fail = 1; bus.eaten = 0; polls(1);
    for (int i = 0; i < 300; i++) { move(6, 100 + i, 200); polls(1); }
    CHECK(chip.starts == 1 && win.downs == 1 && win.fingers == 1);
    up(6); bus.fail = 1; polls(1000); CHECK(chip.starts == 1 && win.fingers == 0); // the lift proves it too
    bus.fail = 1; polls(1000); CHECK(chip.starts == 2);
    bus.fail = 1; polls(45); down(6, 100, 200); polls(200); CHECK(chip.starts == 2); // in time
    up(6); polls(1);
    for (int i = 0; i < 20; i++) { bus.fail = 1; polls(40); } // more failed reads do not put it off
    CHECK(chip.starts > 5);
    fresh(); // started for another reason, so there is no doubt left
    bus.fail = 1; polls(2); chip_reset(); polls(1000); CHECK(chip.starts == 1);
    host_sleep(); CHECK(host_resume() == STATUS_SUCCESS);
    bus.fail = 1; polls(2); host_sleep(); CHECK(host_resume() == STATUS_SUCCESS); polls(1000); CHECK(chip.starts == 3);
    // It restarts again and again: at most ten starts per second.
    int starts = 0;
    for (int i = 0; i < 1000; i++) { if (chip.sensing) { starts++; chip_reset(); } polls(1); }
    CHECK(starts > 10 && starts <= 100);
    // The new start fails for a while.
    fresh();
    chip_reset(); polls(1); bus.fail = 27; polls(1000); CHECK(chip.sensing); // nine starts, one per second
}

static void new_windows_device(void) {
    // Stopped and started again with new resources: a new touch screen for Windows, without old fingers.
    fresh();
    down(7, 100, 200); polls(1);
    host_sleep(); host_release();
    CHECK(host_start() == STATUS_SUCCESS);
    polls(100); CHECK(win.reports == 0);
}

// Always the same numbers, so a failure can be repeated.
static unsigned dice(unsigned n) { static unsigned s = 1; s = s * 1103515245u + 12345u; return (s >> 16) % n; }

static void anything(void) {
    // Without faults Windows always has exactly the fingers on the glass. With them, never one too many for long.
    for (int faults = 0; faults < 2; faults++) for (int round = 0; round < 300; round++) {
        fresh();
        for (int step = 0; step < 100; step++) {
            int id = (int)dice(10), x = (int)dice(720), y = (int)dice(1280);
            if (!chip.down[id]) down(id, x, y); else if (dice(2)) up(id); else move(id, x, y);
            if (faults && !dice(10)) { bus.fail = 1 + (int)dice(20); bus.eaten = (int)dice(2); }
            if (faults && !dice(40)) { host_sleep(); CHECK(host_resume() == STATUS_SUCCESS); }
            if (faults && !dice(60)) { int was[10]; memcpy(was, chip.down, sizeof was); chip_reset(); memcpy(chip.down, was, sizeof was); }
            polls((int)dice(3));
            if (!faults && !chip.count) for (int i = 0; i < 10; i++) CHECK(win.on[i] == chip.down[i]);
        }
        for (int i = 0; i < 10; i++) if (chip.down[i]) up(i);
        bus.fail = 0; polls(200);
        CHECK(win.fingers == 0 && win.downs == win.ups && !win.vanished && chip.sensing);
    }
}

int main(void) {
    anything(); taps(); held(); lost_events(); sleep_and_resume(); restarted_chip(); new_windows_device();
    puts(bad ? "Touch driver: FAILED" : "Touch driver: PASS");
    return bad != 0;
}
