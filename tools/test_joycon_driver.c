// gcc -std=gnu11 -fshort-wchar -Wall -Wextra -Werror -Itools/host-wdk tools/test_joycon_driver.c -o /tmp/test_joycon_driver && /tmp/test_joycon_driver
// Runs the whole Joy-Con driver on a pretend Windows with a simulated rail: pulled off while a button is held, put back,
// lost and damaged answers, sleep. The protocol itself is compared with a real capture in test_drivers.c.
#define IOWA_RAIL_TEST
#define HOST_RAIL
#include "host-wdk/ntddk.h"
static int left, wakes;
static double ms, wake_at;
#define LONGLONG int64_t
// Normal Windows timers and waits: the time is only that of the last clock tick, and they end at a tick.
#define TICK 15.625
static double ticks(double t) { return (double)(int64_t)(t / TICK); }
static double timer_end(double wait) {
    double due = ticks(ms) * TICK + wait, n = ticks(due);
    return (n + (n * TICK < due)) * TICK;
}
static void wait_for(double t) { double end = timer_end(t); if (end > ms) ms = end; }
#define KeDelayExecutionThread(mode,alertable,t) wait_for(-(double)(t)->QuadPart / 10000)
#define KeQueryInterruptTime() ((int64_t)(ticks(ms) * TICK * 10000))
// Registers: only the attach check may write, and only the TX pin of its own side, while the port is quiet.
typedef union { int64_t QuadPart; } PHYSICAL_ADDRESS;
#define PAGE_READWRITE 4
#define PAGE_NOCACHE 0x200
#define C_ASSERT(e) _Static_assert(e, #e)
#define MmMapIoSpaceEx(phys, bytes, how) ((void *)(uintptr_t)(phys).QuadPart)
#define MmUnmapIoSpace(p, bytes) ((void)(p))
#define READ_REGISTER_ULONG(p) host_reg((ULONG)(uintptr_t)(p))
#define WRITE_REGISTER_ULONG(p, v) host_reg_write((ULONG)(uintptr_t)(p), v)
#define KeStallExecutionProcessor(us) ((void)(us))
static ULONG host_reg(ULONG address);
static void host_reg_write(ULONG address, ULONG value);
// Several strings, and wcsstr() sees only the first one.
#define WdfDeviceQueryProperty(d,p,size,ids,used) ((void)(used), left ? \
    memcpy(ids, L"ACPI\\VEN_IOWA&DEV_0A01\0ACPI\\IOWA0A01\0", 76) : memcpy(ids, L"ACPI\\VEN_IOWA&DEV_0A02\0ACPI\\IOWA0A02\0", 76), STATUS_SUCCESS)
static WCHAR *host_match(WCHAR *ids, const WCHAR *pattern) {
    size_t n = 0;
    while (pattern[n]) n++;
    for (; *ids; ids++) if (!memcmp(ids, pattern, n * sizeof *ids)) return ids;
    return NULL;
}
#define wcsstr host_match
#include "../drivers-iowa/SwitchJoyConRail/SwitchJoyConRail.c"
#include "winpe/buttons.h"

// The Joy-Con. Without 5 V, off the rail, or after 2 s without a packet (Hekate's joycon.c names that time), it starts over.
// After the change to 3 Mbaud it misses "deaf" packets, or all of them; it takes the HID commands at 1 Mbaud too.
// It answers SET_HIDRATE only after 350 ms. Run 5 showed these four things on the console.
static struct { int side, on_rail, steps, heard, deaf; ULONG baud, buttons; int x, y; } pad;
// The rail: its pins and speed, and what goes wrong with the next answers.
static struct { int power, regulator, loop, loops, may_send; ULONG baud, timeout, interval; UCHAR rx[256]; ULONG count; } rail;
static struct { int lose, damage, cut, late, ioctl, step, no_high; } fault; // with "step": only at this step of the connection
static UCHAR held_back[64];
static ULONG held_bytes;
static double held_until;
static int torn; // reads that ended in the middle of a packet


static ULONG tx_pin, tx_writes;
static ULONG host_reg(ULONG address) {
    if (address == (left ? 0x70003104 : 0x700030F4)) return tx_pin;
    // PE6 or PH6: the Joy-Con pulls it low, but only while the port has let go of the line.
    if (address == (left ? 0x6000D130 : 0x6000D13C)) return tx_pin == 0x50 && !pad.on_rail ? 0x40 : 0;
    return address; // recognizable
}
static void host_reg_write(ULONG address, ULONG value) {
    assert(address == (left ? 0x70003104 : 0x700030F4) && !host_timer_on);
    tx_pin = value; tx_writes++;
}

static int bad;
#define CHECK(what) do { if (!(what)) printf("line %d: %s\n", __LINE__, #what), bad++; } while (0)

static void start_over(void) { pad.steps = 0; pad.baud = 1000000; }

static void answer(UCHAR cmd, UCHAR sub, const UCHAR *payload, u16_t bytes) {
    UCHAR p[64];
    ULONG n = NwcpBuildPacket(p, cmd, sub, payload, bytes);
    p[1] = 0x81;
    if (!fault.step || fault.step == pad.steps) {
        if (fault.lose) { fault.lose--; return; }
        if (fault.damage) { p[(ULONG)rand() % n] ^= (UCHAR)(1 << rand() % 8); fault.damage--; }
        if (fault.cut) { n = (ULONG)rand() % n; fault.cut--; }
        if (fault.late) { memcpy(held_back, p, n); held_bytes = n; held_until = ms; fault.late--; return; }
    }
    if (sub == NWCP_SUBCMD_SET_HIDRATE) { memcpy(held_back, p, n); held_bytes = n; held_until = ms + 350; return; }
    if (!rail.may_send) return; // RTS holds it back
    assert(rail.count + n <= sizeof rail.rx);
    memcpy(rail.rx + rail.count, p, n);
    rail.count += n;
}

static int busy; // now and then something else gets the CPU first
static NTSTATUS host_write(const UCHAR *tx, ULONG bytes) {
    static const UCHAR order[] = { NWCP_SUBCMD_GET_INFO, NWCP_SUBCMD_SET_BRATE, NWCP_SUBCMD_HID_DISC, NWCP_SUBCMD_HID_CONN, NWCP_SUBCMD_SET_HIDRATE };
    UCHAR status[49] = { 0x30 }, side[8] = { (UCHAR)pad.side };
    ms += busy && rand() % 10 == 0 ? rand() % 160 / 10.0 : 0.1;
    if (rail.loop) { // nothing leaves the port
        assert(bytes <= 32 && rail.baud == (rail.loops ? 3000000 : 1000000));
        memcpy(rail.rx, tx, bytes); rail.count = bytes; rail.loops++;
        return STATUS_SUCCESS;
    }
    if (!rail.power || !rail.regulator || !pad.on_rail) { start_over(); return STATUS_SUCCESS; }
    if (ms - pad.heard > 2000) start_over();
    if (rail.baud != pad.baud) return STATUS_SUCCESS; // it hears only noise
    if (pad.baud == 3000000 && (fault.no_high || pad.deaf)) { pad.deaf -= pad.deaf > 0; return STATUS_SUCCESS; }
    pad.heard = ms;
    if (bytes == 4) {
        assert(!memcmp(tx, "\xa1\xa2\xa3\xa4", 4));
        wakes++; wake_at = ms;
        rail.rx[0] = 0xff; rail.count = 1;
        return STATUS_SUCCESS;
    }
    if (bytes == 12 && tx[5] == NWCP_CMD_HANDSHAKE) {
        if (wake_at < 0) return STATUS_SUCCESS; // it started over after the wake bytes and did not hear them
        assert(ms > wake_at && !rail.count);
        wake_at = -1; pad.steps = 1; answer(NWCP_CMD_HANDSHAKE, 2, NULL, 0); return STATUS_SUCCESS; }
    assert(bytes >= 12 && tx[0] == 0x19 && tx[1] == 1);
    if (tx[5] == NWCP_CMD_WIRED && pad.steps >= 1 && pad.steps <= 5) {
        if (pad.steps == 2 && tx[6] == NWCP_SUBCMD_HID_DISC) pad.steps = 3; // stays at 1 Mbaud
        if (pad.steps == 4 && tx[6] == NWCP_SUBCMD_HID_DISC) pad.steps = 3; // asked again, the answer was lost
        if (tx[6] != order[pad.steps - 1]) return STATUS_SUCCESS;
        pad.steps++;
        answer(NWCP_CMD_REPLY, tx[6], side, pad.steps == 2 ? sizeof side : 0);
        if (pad.steps == 3) { pad.baud = 3000000; pad.deaf = 1; }
    } else if (tx[5] == NWCP_CMD_HID && pad.steps == 6) {
        status[3] = (UCHAR)pad.buttons; status[4] = (UCHAR)(pad.buttons >> 8); status[5] = (UCHAR)(pad.buttons >> 16);
        UCHAR *stick = status + (pad.side == NWCP_SIDE_LEFT ? 6 : 9);
        stick[0] = (UCHAR)pad.x; stick[1] = (UCHAR)(pad.x >> 8 | (pad.y & 15) << 4); stick[2] = (UCHAR)(pad.y >> 4);
        answer(NWCP_CMD_HID, 0, status, sizeof status);
    }
    return STATUS_SUCCESS;
}
static NTSTATUS host_read(UCHAR *rx, ULONG bytes, uintptr_t *done) {
    assert(rail.timeout); // or a short answer would never arrive
    // All bytes are there after their time on the line. Fewer than wanted: the read ends when no more came for the interval.
    double byte = rail.baud ? 11000.0 / rail.baud : 0, tick = (ticks(ms) + 1) * TICK;
    *done = min(bytes, rail.count);
    ULONG left_over = 0;
    if (!rail.count) wait_for(rail.timeout);
    else if (tick < ms + (double)*done * byte && timer_end(rail.interval) <= tick) { // the timer ends in the middle
        ULONG before = (ULONG)((tick - ms) / byte);
        left_over = rail.count - before; *done = before; ms = tick; torn++;
    } else {
        ms += (double)*done * byte;
        if (*done < bytes) wait_for(rail.interval);
        else left_over = rail.count - (ULONG)*done;
    }
    memcpy(rx, rail.rx, *done);
    memmove(rail.rx, rail.rx + *done, left_over);
    rail.count = left_over;
    if (held_bytes && ms >= held_until) { // after the time was up; at the wrong speed it is only noise
        memcpy(rail.rx, held_back, held_bytes); rail.count = rail.baud == pad.baud ? held_bytes : 0; held_bytes = 0;
    }
    return STATUS_SUCCESS;
}
static NTSTATUS host_ioctl(int target, ULONG code, PVOID in, ULONG bytes) {
    if (target != 7) {
        int level = *(UCHAR *)in;
        assert(code == IOCTL_GPIO_WRITE_PINS && bytes == 1);
        assert(target == 8 || level); // PA5 also feeds the fan
        if (target == 9) rail.regulator = level;
        else { assert(!level || rail.regulator); rail.power = level; }
        return STATUS_SUCCESS;
    }
    if (fault.ioctl) { fault.ioctl--; return STATUS_IO_DEVICE_ERROR; }
    if (code == IOCTL_SERIAL_SET_BAUD_RATE) rail.baud = ((SERIAL_BAUD_RATE *)in)->BaudRate;
    else if (code == IOCTL_SERIAL_SET_HANDFLOW) rail.may_send = ((SERIAL_HANDFLOW *)in)->FlowReplace == SERIAL_RTS_HANDSHAKE;
    else if (code == IOCTL_SERIAL_SET_MODEM_CONTROL) { rail.loop = *(ULONG *)in != 0; rail.may_send = rail.count = 0; }
    else if (code == IOCTL_SERIAL_GET_COMMSTATUS) memset(in, 0, bytes);
    else if (code == IOCTL_SERIAL_GET_MODEMSTATUS) *(ULONG *)in = 0x10;
    else if (code == IOCTL_SERIAL_PURGE) { // only the FIFO: the Joy-Con still holds what RTS stopped
        ULONG fifo = min(rail.count, 32);
        memmove(rail.rx, rail.rx + fifo, rail.count -= fifo);
    } else {
        assert(code == IOCTL_SERIAL_SET_TIMEOUTS);
        rail.timeout = ((SERIAL_TIMEOUTS *)in)->ReadTotalTimeoutConstant;
        rail.interval = ((SERIAL_TIMEOUTS *)in)->ReadIntervalTimeout;
    }
    return STATUS_SUCCESS;
}

// What Windows sees
static struct { int reports, wrong; NWCP_GAMEPAD_REPORT r; } win;
void host_vhf_new(void) { memset(&win, 0, sizeof win); }
void host_report(const UCHAR *p, ULONG bytes) {
    assert(bytes == sizeof win.r && p[0] == NWCP_GAMEPAD_REPORT_ID);
    memcpy(&win.r, p, bytes);
    win.reports++;
    USHORT now = (USHORT)(pad.side == NWCP_SIDE_LEFT ? (pad.buttons & NWCP_BTN_LEFT_MASK) >> 8 : pad.buttons & NWCP_BTN_RIGHT_MASK);
    win.wrong += win.r.Buttons && win.r.Buttons != now; // nobody pressed that
}
static int untouched(void) { return !win.r.Buttons && !win.r.HatSwitch && !win.r.LeftX && !win.r.LeftY && !win.r.RightX && !win.r.RightY; }

static void polls(int n) { while (n--) { assert(host_timer_on); if (host_timer.UseHighResolutionTimer) ms += host_timer_due; else wait_for(host_timer_due); host_poll(); } }
static void hold(void) { pad.buttons = pad.side == NWCP_SIDE_LEFT ? 0x020100 : 0x000008; pad.x = 3000; pad.y = 1000; }
static int held(void) {
    int left = pad.side == NWCP_SIDE_LEFT, x = left ? win.r.LeftX : win.r.RightX, y = left ? win.r.LeftY : win.r.RightY;
    return win.r.Buttons == (left ? 0x0201 : 8) && x == 952 * 32767 / 1200 && y == 1048 * 32767 / 1200 &&
           !(left ? win.r.RightX | win.r.RightY : win.r.LeftX | win.r.LeftY);
}
static void fresh(int side) {
    if (host_target_open) { host_sleep(); host_release(); }
    memset(&pad, 0, sizeof pad); memset(&rail, 0, sizeof rail); memset(&fault, 0, sizeof fault); held_bytes = 0;
    pad.side = side; pad.on_rail = 1; start_over(); pad.x = pad.y = 2048;
    host_timer_on = 0; tx_pin = 0x80; tx_writes = 0;
    left = side == NWCP_SIDE_LEFT;
    host_add();
    assert(host_context.Left == left);
    assert(host_start() == STATUS_SUCCESS && rail.power && rail.regulator);
}

static void run(int side) {
    fresh(side);
    host_registry = 0;
    pad.on_rail = 0; polls(4); CHECK(!host_context.Reports && host_context.Attempts == 4 && rail.loops == 2 && !rail.loop);
    CHECK(host_context.Traces == 1 && host_context.Trace[0].Count == 40 && host_context.Trace[0].Cmd == NWCP_CMD_HANDSHAKE && !host_context.Trace[0].Got);
    pad.on_rail = 1; polls(33); CHECK(host_registry == 32);
    fresh(side); wakes = 0; fault.lose = 2; polls(1);
    CHECK(wakes == 3 && host_context.Handshaked);
    fresh(side); hold(); polls(2);
    CHECK(held());
    pad.buttons = 0; pad.x = pad.y = 2048; polls(1);
    CHECK(untouched());

    // What the log says about a normal connection: the first packet at 3 Mbaud was missed. No serial number in it.
    fresh(side); polls(1);
    static const UCHAR sent[] = { NWCP_CMD_HANDSHAKE, NWCP_SUBCMD_GET_INFO, NWCP_SUBCMD_SET_BRATE, NWCP_SUBCMD_HID_DISC, NWCP_SUBCMD_HID_DISC,
                                  NWCP_SUBCMD_HID_CONN, NWCP_SUBCMD_SET_HIDRATE };
    CHECK(host_context.Traces == 7 && tx_writes == 4 && tx_pin == 0x80);
    for (int i = 0; i < 7; i++) {
        JC_TRACE *t = &host_context.Trace[i];
        CHECK((i ? t->SubCmd : t->Cmd) == sent[i] && t->Mbaud == (i < 3 ? 1 : 3) && t->Got == (i == 1 ? 20 : i == 3 ? 0 : 12) && t->Modem == 0x10);
    }
    CHECK(host_context.Trace[1].Rx[12] == side && !host_context.Trace[1].Spare);
    host_timer_on = 0; pad.on_rail = 0; CHECK(JcAttachLevel(&host_context) == 1); pad.on_rail = 1; CHECK(JcAttachLevel(&host_context) == 0); host_timer_on = 1;

    // It never answers at 3 Mbaud: the test build then stays at 1 Mbaud.
    fresh(side); fault.no_high = 1; hold();
    int start = ms;
    while (!win.reports && ms - start < 15000) polls(1);
    CHECK(held() && host_context.HighFails == JC_HIGH_TRIES && rail.baud == 1000000 && ms - start < 12000);
    printf("connected at 1 Mbaud after %.0f ms\n", ms - start);

    // Pulled off with a button held: Windows must see it released, once, within 1.5 s.
    hold(); polls(1); CHECK(held());
    pad.on_rail = 0; start_over();
    int before = win.reports, pulled = ms;
    while (!untouched() && ms - pulled < 5000) polls(1);
    CHECK(untouched() && ms - pulled <= 1500);
    polls(20); CHECK(untouched() && win.reports == before + 1);
    pad.on_rail = 1; polls(3); CHECK(held()); // and put back

    // Fewer lost answers than that change nothing.
    for (int n = 1; n < JC_MAX_MISSES; n++) {
        fault.lose = n; before = win.reports;
        polls(n); CHECK(held() && win.reports == before);
        polls(1); CHECK(held() && win.reports == before + 1);
    }
    // An answer that comes too late is not taken for the next one.
    fault.late = 1; polls(1); pad.buttons = 0; polls(2); // the FIFO holds only half of it, so the first read gets the rest
    CHECK(!win.r.Buttons && !win.wrong);

    // Sleep: 5 V off, then the same Joy-Con or none.
    hold(); polls(1); CHECK(held());
    host_sleep(); CHECK(!rail.power && rail.regulator);
    start_over();
    CHECK(host_resume() == STATUS_SUCCESS && rail.power); polls(3); CHECK(held());
    host_sleep(); pad.on_rail = 0; CHECK(host_resume() == STATUS_SUCCESS); polls(3); CHECK(untouched());
    CHECK(!win.wrong);

    // The answer to each step of the connection fails once, in every way: it starts over and gets there.
    for (int step = 1; step <= 6; step++) for (int kind = 0; kind < 4; kind++) {
        fresh(side); hold();
        int *left = (int *[]){ &fault.lose, &fault.damage, &fault.cut, &fault.late }[kind], start = ms;
        *left = 1; fault.step = step;
        polls(1); CHECK(!*left && !win.reports);
        while (!held() && ms - start < 5000) polls(1);
        CHECK(held() && ms - start < 3000); // 2 s of silence, and the late answer
    }
}

// How many reports arrive. Hekate asks 15 ms after its last question, which gives at most 66.
static void rate(int side) {
    srand(1); fresh(side); polls(1); CHECK(host_context.Handshaked);
    double start = ms; ULONG rejected = host_context.Rejected;
    busy = 1; win.reports = torn = 0; polls(3000); busy = 0;
    double rate = win.reports * 1000 / (ms - start);
    printf("%.0f reports per second, %d reads torn, %u answers rejected\n", rate, torn, (unsigned)(host_context.Rejected - rejected));
    CHECK(rate > 60 && !torn && host_context.Rejected == rejected);
}

// Every prompt of the button test: pressed on the Joy-Con, it must be the one that arrives, and no other. The bits here are
// those of Hekate's joycon.h, so this also tests the mapping. A stick that is up gives a higher number there.
static void all_buttons(void) {
    static const struct { const char *name; int left, right; } bits[] = {
        { "Arrow DOWN", 16, 0 }, { "Arrow UP", 17, 0 }, { "Arrow RIGHT", 18, 0 }, { "Arrow LEFT", 19, 0 }, { "L", 22, 0 }, { "ZL", 23, 0 },
        { "MINUS", 8, 0 }, { "CAPTURE", 13, 0 }, { "Click the STICK", 11, 10 }, { "Y", 0, 0 }, { "X", 0, 1 }, { "B", 0, 2 }, { "A", 0, 3 },
        { "R", 0, 6 }, { "ZR", 0, 7 }, { "PLUS", 0, 9 }, { "HOME", 0, 12 },
    };
    for (int i = 0; i < PROMPTS; i++) {
        const PROMPT *p = &prompts[i];
        int left = p->side[0] == 'L', found = !p->buttons;
        fresh(left ? NWCP_SIDE_LEFT : NWCP_SIDE_RIGHT); polls(2);
        for (int k = 0; k < PROMPTS; k++) CHECK(!prompt_done(&prompts[k], win.r.Buttons, 0, 0));
        for (int b = 0; b < (int)(sizeof bits / sizeof *bits); b++) if (!strcmp(bits[b].name, p->name)) {
            pad.buttons = 1u << (left ? bits[b].left : bits[b].right); found = 1;
        }
        CHECK(found);
        if (strstr(p->name, "Stick UP")) pad.y = 3100;
        if (strstr(p->name, "Stick DOWN")) pad.y = 1000;
        if (strstr(p->name, "Stick LEFT")) pad.x = 1000;
        if (strstr(p->name, "Stick RIGHT")) pad.x = 3100;
        polls(1);
        for (int k = 0; k < PROMPTS; k++) if (prompts[k].side[0] == p->side[0])
            CHECK(prompt_done(&prompts[k], win.r.Buttons, left ? win.r.LeftX : win.r.RightX, left ? win.r.LeftY : win.r.RightY) == (k == i));
    }
    // Nobody presses anything: the whole test still ends in time, and no prompt is shorter than its share.
    double left = 60;
    for (int i = 0; i < PROMPTS; i++) { double t = prompt_time(left, PROMPTS - i); CHECK(t > 2.3 && t <= 5); left -= t; }
    CHECK(left > -0.001);
}

// Answers get lost, damaged, cut short and late while buttons change and the Joy-Con is pulled off and put back.
static void random_rounds(void) {
    for (int round = 0; round < 200; round++) {
        srand((unsigned)round);
        fresh(round % 2 + 1); win.wrong = 0;
        for (int i = 0; i < 500; i++) {
            int what = rand() % 40;
            if (what == 0) fault.lose = rand() % 30;
            if (what == 1) fault.damage = rand() % 5;
            if (what == 2) fault.cut = rand() % 5;
            if (what == 3) fault.late = rand() % 3;
            if (what == 4) { pad.on_rail = !pad.on_rail; start_over(); }
            if (what == 5) fault.ioctl = rand() % 3;
            if (what == 6) { host_sleep(); assert(!rail.power); start_over(); assert(host_resume() == STATUS_SUCCESS); }
            if (what < 20) pad.buttons = (ULONG)rand() & 0xFFFFFF;
            polls(1);
        }
        CHECK(!win.wrong);
        memset(&fault, 0, sizeof fault);
        polls(40);
        ULONG now = pad.side == NWCP_SIDE_LEFT ? (pad.buttons & NWCP_BTN_LEFT_MASK) >> 8 : pad.buttons & NWCP_BTN_RIGHT_MASK;
        CHECK(pad.on_rail ? win.r.Buttons == now : untouched());
    }
}

int main(void) {
    run(NWCP_SIDE_LEFT); run(NWCP_SIDE_RIGHT); rate(NWCP_SIDE_LEFT); rate(NWCP_SIDE_RIGHT); all_buttons(); random_rounds();
    printf("Joy-Con driver: %s\n", bad ? "FAILED" : "PASS");
    return bad != 0;
}
