// gcc -std=gnu11 -fshort-wchar -Wall -Wextra -Werror -Itools/host-wdk tools/test_bt_driver.c -o /tmp/test_bt_driver && /tmp/test_bt_driver
// Runs the whole Bluetooth driver on a pretend Windows with a simulated chip behind the serial port: start, firmware
// file, packets, sleep, dead chips. How a real BCM4356A3, BthPort and SerCx2 behave is not tested.
#define HOST_BT
#include "../drivers-iowa/SwitchWireless/SwitchBtHci.c"

// The chip. Without power it forgets everything. It hears nothing while it boots or at another speed.
static struct {
    int power, patching, patched, dead, no_fast;
    int64_t ready, off_since; // ms
    ULONG speed, ram;
    int set_up; // Windows has told it its settings since the last reset
    UCHAR out[4096];
    int out_count;
} chip;
static struct { ULONG speed, flow; int garbage, writes_off; } line; // our side of the serial port

static void say(const UCHAR *p, int n) {
    if (line.speed != chip.speed) { line.garbage++; return; }
    assert(chip.out_count + n <= (int)sizeof chip.out);
    memcpy(chip.out + chip.out_count, p, (size_t)n); chip.out_count += n;
}
static void complete(ULONG op, int status) { UCHAR e[] = { 4, 0x0E, 4, 1, (UCHAR)op, (UCHAR)(op >> 8), (UCHAR)status }; say(e, 7); }
static void boot(int ms) { chip.speed = 115200; chip.patching = chip.set_up = 0; chip.ready = host_ms + ms; }

static NTSTATUS host_ioctl(int target, ULONG code, PVOID in, ULONG bytes) {
    if (target == 8) {
        int on = *(UCHAR *)in & 1;
        assert(code == IOCTL_GPIO_WRITE_PINS && bytes == 1 && *(UCHAR *)in < 4);
        assert(!on || !(*(UCHAR *)in & 2)); // PH3 low: awake
        if (on && !chip.power) { assert(host_ms - chip.off_since >= 20); boot(150); chip.patched = 0; chip.ram = 0; }
        if (!on) { if (chip.power) chip.off_since = host_ms; chip.out_count = 0; chip.set_up = 0; }
        chip.power = on;
        return STATUS_SUCCESS;
    }
    if (code == IOCTL_SERIAL_SET_BAUD_RATE) line.speed = *(ULONG *)in;
    else if (code == IOCTL_SERIAL_SET_HANDFLOW) line.flow = ((SERIAL_HANDFLOW *)in)->ControlHandShake;
    else assert(code == IOCTL_SERIAL_SET_TIMEOUTS && ((SERIAL_TIMEOUTS *)in)->ReadTotalTimeoutConstant == 100);
    return STATUS_SUCCESS;
}

static NTSTATUS host_write(const UCHAR *p, ULONG n) {
    if (!chip.power) { line.writes_off++; return STATUS_TIMEOUT; }
    if (chip.dead || host_ms < chip.ready || line.speed != chip.speed) return STATUS_SUCCESS;
    if (p[0] == 2) { say(p, (int)n); return STATUS_SUCCESS; } // data comes back
    assert(p[0] == 1 && n >= 4 && n == 4u + p[3]);
    ULONG op = p[1] | (ULONG)p[2] << 8;
    if (op == 0x0C03) { complete(op, 0); chip.set_up = 0; }
    else if (op == 0xFC2E) { complete(op, 0); chip.patching = 1; }
    else if (op == 0xFC4C) { complete(op, !chip.patching); chip.ram += p[3]; }
    else if (op == 0xFC4E) { complete(op, !chip.patching); boot(200); chip.patched = 1; }
    else if (op == 0xFC18) {
        ULONG to = p[6] | (ULONG)p[7] << 8 | (ULONG)p[8] << 16 | (ULONG)p[9] << 24;
        complete(op, chip.no_fast);
        if (!chip.no_fast) chip.speed = to;
    }
    else if (op == 0x0C01) { complete(op, 0); chip.set_up = 1; }
    else complete(op, 1);
    return STATUS_SUCCESS;
}
static NTSTATUS host_read(UCHAR *p, ULONG n, uintptr_t *done) {
    if (!chip.out_count) { host_ms += 100; host_wait(); }
    ULONG got = min(n, (ULONG)chip.out_count);
    if (got > 7) got -= got % 7 ? 0 : 3; // packets are cut anywhere
    memcpy(p, chip.out, got); memmove(chip.out, chip.out + got, (size_t)chip.out_count - got);
    chip.out_count -= (int)got; *done = got;
    return STATUS_SUCCESS;
}

static int bad;
#define CHECK(what) do { if (!(what)) printf("line %d: %s\n", __LINE__, #what), bad++; } while (0)

// The Bluetooth stack of Windows: it sets the chip up once, when its device starts, and keeps two reads of each kind waiting.
static struct { int started, removed; } win;
typedef struct { struct HOST_REQUEST r; UCHAR kind, data[2048]; } READ;
static READ reads[4], old_reads[4];

static NTSTATUS send(struct HOST_REQUEST *r, ULONG code) {
    r->done = 0; r->status = STATUS_SUCCESS; r->info = 0;
    host_child_io.EvtIoInternalDeviceControl(HOST_HANDLE, r, r->out_bytes, r->in_bytes, code);
    assert(r->done != r->waiting);
    return r->status;
}
static NTSTATUS write_hci(int type, const UCHAR *p, ULONG n, ULONG claimed) {
    UCHAR in[2048]; ULONG sent = 0;
    BTHX_HCI_READ_WRITE_CONTEXT *c = (void *)in;
    c->DataLen = claimed; c->Type = (UCHAR)type; memcpy(c->Data, p, n);
    struct HOST_REQUEST r = { .in = in, .in_bytes = offsetof(BTHX_HCI_READ_WRITE_CONTEXT, Data) + n, .out = &sent, .out_bytes = 4 };
    NTSTATUS status = send(&r, IOCTL_BTHX_WRITE_HCI);
    CHECK(!NT_SUCCESS(status) || (sent == n && r.info == 4));
    return status;
}
static void post(READ *q) {
    q->r = (struct HOST_REQUEST){ .in = &q->kind, .in_bytes = 1, .out = q->data, .out_bytes = sizeof q->data };
    CHECK(send(&q->r, IOCTL_BTHX_READ_HCI) == STATUS_SUCCESS && q->r.waiting);
}
static void let_it_run(int n) { while (n--) host_thread_run(); }
// The oldest answer of a kind; its read is sent again. Returns the length, or 0.
static ULONG answer(int kind, UCHAR *out) {
    static unsigned order; // the two reads of a kind finish in turn
    let_it_run(20);
    for (int i = 0; i < 4; i++) {
        READ *q = &reads[(order + (unsigned)i) % 4];
        BTHX_HCI_READ_WRITE_CONTEXT *c = (void *)q->data;
        if (q->kind != kind || !q->r.done) continue;
        ULONG n = c->DataLen;
        CHECK(q->r.status == STATUS_SUCCESS && c->Type == kind && q->r.info == n + offsetof(BTHX_HCI_READ_WRITE_CONTEXT, Data));
        memcpy(out, c->Data, n);
        post(q);
        order = (unsigned)(q - reads) + 1;
        return n;
    }
    return 0;
}
static int command(ULONG op) {
    UCHAR c[] = { (UCHAR)op, (UCHAR)(op >> 8), 0 }, e[300];
    if (write_hci(HciPacketCommand, c, 3, 3) != STATUS_SUCCESS) return 0;
    return answer(HciPacketEvent, e) == 6 && e[0] == 0x0E && e[3] == c[0] && e[4] == c[1] && e[5] == 0;
}
static int data_comes_back(void) {
    UCHAR a[1025] = { 1, 0, 0xFD, 3 }, b[2048];
    for (int i = 4; i < 1025; i++) a[i] = (UCHAR)(i * 7);
    return write_hci(HciPacketAclData, a, 1025, 1025) == STATUS_SUCCESS && answer(HciPacketAclData, b) == 1025 && !memcmp(a, b, 1025);
}

static void stack_start(void) {
    BTHX_VERSION v = { 0 }; BTHX_CAPABILITIES caps;
    struct HOST_REQUEST r = { .out = &v, .out_bytes = sizeof v };
    CHECK(send(&r, IOCTL_BTHX_GET_VERSION) == STATUS_SUCCESS && v.Version == BTHX_DDI_VERSION_1);
    r = (struct HOST_REQUEST){ .in = &v, .in_bytes = sizeof v };
    CHECK(send(&r, IOCTL_BTHX_SET_VERSION) == STATUS_SUCCESS);
    r = (struct HOST_REQUEST){ .out = &caps, .out_bytes = sizeof caps };
    CHECK(send(&r, IOCTL_BTHX_QUERY_CAPABILITIES) == STATUS_SUCCESS && caps.MaxAclTransferInSize == 1025 && !caps.IsDeviceWakeCapable);
    for (int i = 0; i < 4; i++) { reads[i].kind = i < 2 ? HciPacketEvent : HciPacketAclData; post(&reads[i]); }
    CHECK(command(0x0C03) && command(0x0C01) && chip.set_up);
    win.started++;
}
static void stack_remove(void) { // its waiting reads are cancelled first, or the device could not go away
    for (int q = 0; q < 2; q++) {
        for (int i = 0; i < host_queues[q].count; i++) host_queues[q].list[i]->waiting = 0;
        host_queues[q].count = 0;
    }
    memcpy(old_reads, reads, sizeof reads); memset(reads, 0, sizeof reads);
    win.removed++;
}

// Windows asks for the children: at once, or when the test says so.
static int ask_later;
static void ask_now(void) {
    int come = host_child.wanted;
    if (host_child.here && host_child.gone) { host_child.here = host_child.gone = 0; stack_remove(); }
    if (!come) return;
    assert(!host_child.here);
    host_child.wanted = 0; host_child.here = 1;
    memset(&host_pdo, 0, sizeof host_pdo);
    CHECK(host_children.Create(1, (void *)host_child.id, HOST_CHILD) == STATUS_SUCCESS && host_pdo.forward);
    CHECK(!memcmp(host_pdo.hardware, L"MS_BTHX_BTHMINI", sizeof L"MS_BTHX_BTHMINI") && host_pdo.device && host_pdo.instance);
    stack_start();
}
static void host_ask_children(void) { if (!ask_later) ask_now(); }

static void fresh(void) {
    memset(&chip, 0, sizeof chip); memset(&line, 0, sizeof line); memset(&win, 0, sizeof win); memset(reads, 0, sizeof reads);
    memset(&host_child, 0, sizeof host_child); memset(host_queues, 0, sizeof host_queues); memset(&host_file, 0, sizeof host_file);
    memset(host_targets, 0, sizeof host_targets); host_target_open = 0; host_thread_alive = host_pool = 0;
    chip.off_since = -1000; host_ms = 0; ask_later = 0;
    host_add();
}
static void stop(void) { host_sleep(); host_release(); CHECK(!chip.power && !host_thread_alive && !host_pool && !host_file.open); }

static const UCHAR firmware[] = { 0x4C, 0xFC, 6, 0, 0, 0x20, 0, 1, 2, 0x4C, 0xFC, 5, 2, 0, 0x20, 0, 3, 0x4E, 0xFC, 4, 0xFF, 0xFF, 0xFF, 0xFF };

static void starts(void) {
    fresh(); // without a firmware file the one in the chip has to do
    CHECK(host_start() == STATUS_SUCCESS && win.started == 1 && !win.removed && !chip.patched && !line.garbage);
    CHECK(line.speed == 3000000 && chip.speed == 3000000 && line.flow == SERIAL_CTS_HANDSHAKE);
    CHECK(command(0x0C01) && data_comes_back() && !command(0x1234));
    stop();
    fresh(); host_file.data = firmware; host_file.bytes = sizeof firmware;
    CHECK(host_start() == STATUS_SUCCESS && chip.patched && chip.ram == 11 && chip.speed == 3000000 && command(0x0C01) && data_comes_back());
    stop();
    fresh(); chip.no_fast = 1; // it refuses the high speed
    CHECK(host_start() == STATUS_SUCCESS && line.speed == 115200 && command(0x0C01));
    stop();
    // Nothing answers, or the file is broken: an error, no power and no radio for Windows.
    fresh(); chip.dead = 1;
    CHECK(!NT_SUCCESS(host_start()) && !chip.power && !win.started && !host_thread_alive);
    for (ULONG n = 1; n < sizeof firmware; n++) {
        if (n == 9 || n == 17) continue; // whole records, only too few
        fresh(); host_file.data = firmware; host_file.bytes = n;
        CHECK(!NT_SUCCESS(host_start()) && !chip.power && !win.started && !host_pool && !host_file.open);
    }
    fresh(); host_file.data = firmware; host_file.bytes = sizeof firmware; host_file.short_read = 1;
    CHECK(!NT_SUCCESS(host_start()) && !host_pool && !host_file.open);
}

static void sleeps(void) {
    // The chip loses its power, so Windows must set it up again. Windows asks for the children at once, or only later.
    for (int later = 0; later < 2; later++) {
        fresh(); host_file.data = firmware; host_file.bytes = sizeof firmware;
        CHECK(host_start() == STATUS_SUCCESS);
        for (int n = 1; n <= 3; n++) {
            ask_later = later;
            say((const UCHAR *)"\4\x13\xFF\1\2\3\4\5\6", 9); let_it_run(5); // asleep in the middle of a packet
            say((const UCHAR *)"\4\x13", 2); let_it_run(1);
            host_sleep(); CHECK(!chip.power && !host_thread_alive);
            CHECK(host_resume() == STATUS_SUCCESS && chip.patched);
            if (later) { let_it_run(20); ask_now(); }
            CHECK(chip.set_up && win.started == n + 1 && win.removed == n && host_child.here && !host_child.gone);
            CHECK(command(0x0C01) && data_comes_back());
        }
        stop();
    }
    // Windows was asleep before it ever asked: one radio, not two.
    fresh(); ask_later = 1;
    CHECK(host_start() == STATUS_SUCCESS); host_sleep(); host_ms += 1000; CHECK(host_resume() == STATUS_SUCCESS);
    ask_now(); CHECK(win.started == 1 && !win.removed && chip.set_up);
    // The chip is dead after the sleep: an error for Windows, which then removes the driver and its radio.
    host_sleep(); host_ms += 1000; chip.dead = 1;
    CHECK(!NT_SUCCESS(host_resume()) && !chip.power && !host_thread_alive);
}

static void packets(void) {
    fresh(); CHECK(host_start() == STATUS_SUCCESS);
    UCHAR p[8] = { 1, 0x0C, 0 }, e[300];
    CHECK(write_hci(HciPacketCommand, p, 3, 4) == STATUS_INVALID_PARAMETER);          // claims more than there is
    CHECK(write_hci(HciPacketCommand, p, 3, 0xFFFFFFFFu) == STATUS_INVALID_PARAMETER);
    CHECK(write_hci(3, p, 3, 3) == STATUS_INVALID_PARAMETER);
    struct HOST_REQUEST r = { .in = p, .in_bytes = 2, .out = e, .out_bytes = 4 };
    CHECK(!NT_SUCCESS(send(&r, IOCTL_BTHX_WRITE_HCI)));
    p[0] = 3; r = (struct HOST_REQUEST){ .in = p, .in_bytes = 1, .out = e, .out_bytes = 300 };
    CHECK(send(&r, IOCTL_BTHX_READ_HCI) == STATUS_INVALID_PARAMETER && !NT_SUCCESS(send(&r, 99)));
    // More events than reads wait: none is lost and the order stays.
    for (int i = 0; i < 40; i++) { UCHAR ev[] = { 4, 0x13, 5, (UCHAR)i, 1, 2, 3, 4 }; say(ev, 8); }
    for (int i = 0; i < 40; i++) CHECK(answer(HciPacketEvent, e) == 7 && e[0] == 0x13 && e[2] == i);
    CHECK(!answer(HciPacketEvent, e));
    // Asleep while an event has no read to go to
    stack_remove(); say((const UCHAR *)"\4\x13\0\2\0\0\xFF", 7); let_it_run(5);
    host_sleep(); CHECK(host_resume() == STATUS_SUCCESS && command(0x0C01));
    stop();
}

int main(void) {
    starts(); sleeps(); packets();
    puts(bad ? "Bluetooth driver: FAILED" : "Bluetooth driver: PASS");
    return bad != 0;
}
