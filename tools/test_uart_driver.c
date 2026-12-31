// gcc -std=gnu11 -fshort-wchar -Wall -Wextra -Werror -Itools/host-wdk tools/test_uart_driver.c -o /tmp/test_uart_driver && /tmp/test_uart_driver
// Runs the whole serial port driver on a pretend Windows with a simulated port and its clock: reads and writes of all sizes,
// cancelled waits, speed changes while a read waits, sleep. How a real SerCx2 and T210b01 behave is not tested.
#define HOST_UART
#include "../drivers-iowa/TegraUartSerCx/TegraUartSerCx.c"

// The port: a 16550 with 32 byte FIFOs. Any access while its clock is off hangs the real CPU.
static struct {
    ULONG base, ier, lcr, mcr, spr, dll, dlm, invert, source;
    int enabled, in_reset;
    UCHAR rx[32], tx[32];
    int rx_count, tx_count, idle; // idle: nothing arrived for a while
    ULONG errors, modem;
} port;
static UCHAR sent[1 << 16]; // on the wire
static ULONG sent_bytes;
static int other_clocks; // writes to clock registers that belong to somebody else

static const TEGRA_UART_CAR *car(void) { return TegraUartCarFromPhys(port.base); }

static ULONG iir(void) {
    if (port.ier & UART_IER_RDR && port.rx_count >= 8) return UART_IIR_RDI;
    if (port.ier & UART_IER_RX_TIMEOUT && port.rx_count && port.idle) return UART_IIR_RX_TIMEOUT;
    if (port.ier & UART_IER_THRE && !port.tx_count) return UART_IIR_THRI;
    return UART_IIR_NO_INT;
}

static ULONG host_rd(ULONG a) {
    if (a >> 12 == TEGRA_CAR_PHYS_BASE >> 12) {
        a &= 0xFFF;
        if (a == car()->Enabled) return port.enabled ? car()->Bit : 0;
        if (a == car()->Reset) return port.in_reset ? car()->Bit : 0;
        assert(!"unknown clock register");
    }
    assert(port.enabled && !port.in_reset);
    switch (a - port.base) {
    case TEGRA_UART_RBR: {
        assert(!(port.lcr & UART_LCR_DLAB) && port.rx_count);
        UCHAR b = port.rx[0];
        memmove(port.rx, port.rx + 1, (size_t)--port.rx_count);
        return b;
    }
    case TEGRA_UART_IIR: return iir();
    case TEGRA_UART_LSR: {
        ULONG lsr = (port.rx_count ? UART_LSR_RDR : 0) | (port.tx_count ? 0 : UART_LSR_THRE | UART_LSR_TEMT) | port.errors;
        port.errors = 0; // reading clears them
        return lsr;
    }
    case TEGRA_UART_MSR: return port.modem;
    case TEGRA_UART_SPR: return port.spr;
    }
    assert(!"unknown register");
}

static void host_wr(ULONG a, ULONG v) {
    if (a >> 12 == TEGRA_CAR_PHYS_BASE >> 12) {
        const TEGRA_UART_CAR *c = car();
        a &= 0xFFF;
        if (a == c->Source) { port.source = v; return; }
        other_clocks += v != c->Bit;
        if (a == c->ResetSet) port.in_reset = 1;
        else if (a == c->ResetClear) { assert(port.enabled); port.in_reset = 0; }
        else if (a == c->EnableSet) port.enabled = 1;
        else assert(!"unknown clock register");
        return;
    }
    assert(port.enabled && !port.in_reset);
    int latch = (port.lcr & UART_LCR_DLAB) != 0;
    switch (a - port.base) {
    case TEGRA_UART_THR:
        if (latch) { port.dll = v; return; }
        assert(port.tx_count < 32 && v < 256); // a full FIFO drops bytes
        port.tx[port.tx_count++] = (UCHAR)v;
        return;
    case TEGRA_UART_IER: if (latch) port.dlm = v; else port.ier = v; return;
    case TEGRA_UART_FCR:
        assert(v & UART_FCR_EN_FIFO);
        if (v & UART_FCR_RX_CLR) port.rx_count = 0;
        if (v & UART_FCR_TX_CLR) port.tx_count = 0;
        return;
    case TEGRA_UART_LCR: port.lcr = v; return;
    case TEGRA_UART_MCR: port.mcr = v; return;
    case TEGRA_UART_SPR: port.spr = v; return;
    case TEGRA_UART_IRDA_CSR: port.invert = v; return;
    case TEGRA_UART_RX_FIFO_CFG: return;
    }
    assert(!"unknown register");
}

static double baud(void) {
    double clock = port.source >> 24 & 1 ? 2 * 408e6 / ((port.source & 0xFF) + 2) : 408e6;
    assert(port.source >> 29 == 0);
    return clock / 16 / (port.dll | port.dlm << 8);
}

// SerCx2: one read and one write at a time. It asks for a notification when a callback did not finish the buffer.
static struct { UCHAR *p; ULONG size, done; int waiting, ready; } r, w;
static void go_on_read(void) {
    ULONG got;
    while (r.done < r.size && (got = host_rx.Read(HOST_HANDLE, r.p + r.done, r.size - r.done))) r.done += got;
    if (r.done < r.size) { r.waiting = 1; host_rx.Enable(HOST_HANDLE); }
}
static void go_on_write(void) {
    ULONG got;
    while (w.done < w.size && (got = host_tx.Write(HOST_HANDLE, w.p + w.done, w.size - w.done))) w.done += got;
    if (w.done < w.size) { w.waiting = 1; host_tx.Enable(HOST_HANDLE); }
}
// Exactly one call for each notification
static void host_rx_ready(void) { assert(r.waiting); r.waiting = 0; r.ready++; go_on_read(); }
static void host_tx_ready(void) { assert(w.waiting); w.waiting = 0; w.ready++; go_on_write(); }
static void start_read(UCHAR *p, ULONG n) { r.p = p; r.size = n; r.done = 0; go_on_read(); }
static void start_write(UCHAR *p, ULONG n) { w.p = p; w.size = n; w.done = 0; go_on_write(); }

static int isr(void) {
    assert(!host_irql);
    host_irql = 1;
    int mine = host_interrupt.Isr(HOST_HANDLE, 0);
    host_irql = 0;
    return mine;
}
static void dpc(void) { if (host_dpc) { host_dpc = 0; host_interrupt.Dpc(HOST_HANDLE, HOST_HANDLE); } }
static void interrupts(void) {
    for (int n = 0; !(iir() & UART_IIR_NO_INT); n++) { assert(n < 8); assert(isr()); dpc(); } // more would be a storm
}
static void arrive(const UCHAR *p, int n) {
    port.idle = 0;
    while (n--) { assert(port.rx_count < 32); port.rx[port.rx_count++] = *p++; interrupts(); }
}
static void quiet(void) { port.idle = 1; interrupts(); }
static void drain(void) {
    while (port.mcr & UART_MCR_LOOP && port.tx_count) { // to itself, nothing on the wire
        UCHAR b[32]; int n = port.tx_count;
        memcpy(b, port.tx, sizeof b); port.tx_count = 0; arrive(b, n);
    }
    while (port.tx_count) { memcpy(sent + sent_bytes, port.tx, (size_t)port.tx_count); sent_bytes += (ULONG)port.tx_count; port.tx_count = 0; interrupts(); }
}

static int bad;
#define CHECK(what) do { if (!(what)) printf("line %d: %s\n", __LINE__, #what), bad++; } while (0)

static NTSTATUS control(ULONG code, const void *in, size_t n) {
    memset(&host_request, 0, sizeof host_request);
    if (in) memcpy(host_request.data, in, n);
    (void)host_serial.Control(HOST_HANDLE, HOST_HANDLE, sizeof host_request.data, n, code);
    CHECK(host_request.done == 1);
    return host_request.status;
}
static NTSTATUS speed(ULONG rate) { return control(IOCTL_SERIAL_SET_BAUD_RATE, &rate, sizeof rate); }

static void fresh(ULONG base, int on) {
    memset(&port, 0, sizeof port); memset(&r, 0, sizeof r); memset(&w, 0, sizeof w);
    port.base = base; port.enabled = on; port.in_reset = !on; sent_bytes = 0; host_dpc = 0;
    host_memory.Type = CmResourceTypeMemory; host_memory.u.Memory.Start.QuadPart = base; host_memory.u.Memory.Length = 0x40;
    host_add();
    assert(host_start() == STATUS_SUCCESS);
    CHECK(port.enabled && !port.in_reset && !port.ier && !other_clocks);
}

static void settings(ULONG base) {
    static const ULONG rates[] = { 9600, 115200, 921600, 1000000, 3000000 };
    fresh(base, 0); fresh(base, 1);
    CHECK(port.invert == (base == TEGRA_UARTD_PHYS_BASE ? 0 : TEGRA_UART_INVERT_TXD | TEGRA_UART_INVERT_RTS)); // the Joy-Con rails only
    CHECK(baud() > 115200 * 0.98 && baud() < 115200 * 1.02 && port.lcr == UART_LCR_WLS_8);
    for (int i = 0; i < 5; i++) {
        CHECK(speed(rates[i]) == STATUS_SUCCESS && baud() > rates[i] * 0.98 && baud() < rates[i] * 1.02);
        CHECK(port.lcr == (rates[i] > 1000000 ? UART_LCR_WLS_8 | UART_LCR_STOP2 : UART_LCR_WLS_8));
        CHECK(control(IOCTL_SERIAL_GET_BAUD_RATE, NULL, 0) == STATUS_SUCCESS && host_request.info == 4 && !memcmp(host_request.data, &rates[i], 4));
    }
    CHECK(speed(0) == STATUS_INVALID_PARAMETER && baud() > 2.9e6);
    CHECK(control(99, NULL, 0) == STATUS_NOT_SUPPORTED);
    SERIAL_HANDFLOW on = { SERIAL_CTS_HANDSHAKE, SERIAL_RTS_HANDSHAKE, 0, 0 }, off = { 0, SERIAL_RTS_CONTROL, 0, 0 };
    CHECK(control(IOCTL_SERIAL_SET_HANDFLOW, &on, sizeof on) == STATUS_SUCCESS && port.mcr == UART_MCR_HW_FLOW);
    CHECK(speed(3000000) == STATUS_SUCCESS && port.mcr == UART_MCR_HW_FLOW); // kept
    // After a sleep that switched the clock off, everything is as before.
    host_sleep(); port.enabled = 0; port.in_reset = 1; port.dll = port.lcr = port.mcr = port.source = 0;
    CHECK(host_resume() == STATUS_SUCCESS && baud() > 2.9e6 && port.mcr == UART_MCR_HW_FLOW && port.lcr & UART_LCR_STOP2);
    CHECK(control(IOCTL_SERIAL_SET_HANDFLOW, &off, sizeof off) == STATUS_SUCCESS && port.mcr == UART_MCR_RTS);
    on.ControlHandShake = 0; // the Joy-Con rails: RTS alone, kept when the speed changes
    CHECK(control(IOCTL_SERIAL_SET_HANDFLOW, &on, sizeof on) == STATUS_SUCCESS && speed(3000000) == STATUS_SUCCESS && port.mcr == UART_MCR_RTS_EN);
}

static void data(ULONG base) {
    UCHAR out[300], in[300];
    fresh(base, 0);
    for (int i = 0; i < 300; i++) out[i] = (UCHAR)(i * 7 + 1);
    for (ULONG n = 1; n <= 300; n++) {
        sent_bytes = 0; w.ready = 0;
        start_write(out, n); interrupts(); drain();
        CHECK(w.done == n && !w.waiting && sent_bytes == n && !memcmp(sent, out, n) && !(port.ier & UART_IER_THRE));
    }
    for (ULONG n = 1; n <= 300; n++) {
        memset(in, 0, sizeof in);
        start_read(in, n); arrive(out, (int)n); quiet();
        CHECK(r.done == n && !r.waiting && !memcmp(in, out, n) && !port.rx_count);
    }
    // A wait that is cancelled gets no notification, one that has already fired gets it.
    start_read(in, 4);
    CHECK(r.waiting && host_rx.Cancel(HOST_HANDLE) && !port.ier);
    r.waiting = 0; port.idle = 1; port.rx[port.rx_count++] = 5; interrupts();
    CHECK(port.rx_count == 1);
    start_read(in, 4); CHECK(r.done == 1 && in[0] == 5); port.rx[port.rx_count++] = 6; r.ready = 0; assert(isr());
    CHECK(!host_rx.Cancel(HOST_HANDLE)); dpc(); CHECK(r.ready == 1 && r.done == 2 && in[1] == 6 && r.waiting);
    CHECK(host_rx.Cancel(HOST_HANDLE)); r.waiting = 0;
    start_write(out, 40); CHECK(w.waiting && host_tx.Cancel(HOST_HANDLE)); w.waiting = 0; drain();
    CHECK(!isr()); // not ours
    // A read that waits during a speed change still gets its data. Purging leaves nothing behind.
    start_read(in, 3); CHECK(speed(3000000) == STATUS_SUCCESS); arrive(out, 3); quiet();
    CHECK(r.done == 3 && !memcmp(in, out, 3));
    start_read(in, 3); host_sleep(); r.waiting = 0; // SerCx2 gives up its reads before that
    CHECK(host_resume() == STATUS_SUCCESS && !port.ier);
    memcpy(port.rx, out, 9); port.rx_count = 9;
    host_serial.Purge(HOST_HANDLE, TRUE, FALSE); CHECK(!port.rx_count);
    // Errors on the line are reported once, wherever the driver saw them, and the state of CTS as it is.
    SERIAL_STATUS st;
    CHECK(control(IOCTL_SERIAL_GET_COMMSTATUS, NULL, 0) == STATUS_SUCCESS && host_request.info == sizeof st);
    port.errors = UART_LSR_OE | UART_LSR_BI; start_read(in, 1); arrive(out, 1); quiet();
    port.errors = UART_LSR_FE | UART_LSR_PE; start_read(in, 1); arrive(out, 1); quiet();
    (void)control(IOCTL_SERIAL_GET_COMMSTATUS, NULL, 0); memcpy(&st, host_request.data, sizeof st);
    CHECK(st.Errors == (SERIAL_ERROR_OVERRUN | SERIAL_ERROR_BREAK | SERIAL_ERROR_FRAMING | SERIAL_ERROR_PARITY) && !st.HoldReasons);
    (void)control(IOCTL_SERIAL_GET_COMMSTATUS, NULL, 0); memcpy(&st, host_request.data, sizeof st);
    CHECK(!st.Errors);
    port.modem = 0x10;
    CHECK(control(IOCTL_SERIAL_GET_MODEMSTATUS, NULL, 0) == STATUS_SUCCESS && host_request.info == 4 && host_request.data[0] == 0x10);
    ULONG loop = SERIAL_IOC_MCR_LOOP, off = 0;
#ifdef IOWA_RAIL_TEST
    // The self-test of the Joy-Con driver: on, a speed change, 24 bytes to itself, off.
    CHECK(control(IOCTL_SERIAL_SET_MODEM_CONTROL, &loop, 4) == STATUS_SUCCESS && speed(1000000) == STATUS_SUCCESS && port.mcr == UART_MCR_LOOP && !port.invert);
    sent_bytes = 0; memset(in, 0, sizeof in);
    start_write(out, 24); interrupts(); drain(); start_read(in, 24); quiet();
    CHECK(w.done == 24 && r.done == 24 && !memcmp(in, out, 24) && !sent_bytes);
    CHECK(control(IOCTL_SERIAL_SET_MODEM_CONTROL, &off, 4) == STATUS_SUCCESS && !port.mcr && port.invert == TEGRA_UART_INVERT_RAIL);
    loop = 3; CHECK(control(IOCTL_SERIAL_SET_MODEM_CONTROL, &loop, 4) == STATUS_INVALID_PARAMETER && !port.mcr);
#else
    CHECK(control(IOCTL_SERIAL_SET_MODEM_CONTROL, &loop, 4) == STATUS_NOT_SUPPORTED && !(port.mcr & UART_MCR_LOOP)); (void)off;
#endif
}

// Everything at once, in random order
static void random_rounds(ULONG base) {
    static UCHAR out[1 << 16], in[1 << 16], from[1 << 16];
    for (int i = 0; i < 1 << 16; i++) { out[i] = (UCHAR)rand(); from[i] = (UCHAR)rand(); }
    for (int round = 0; round < 60; round++) {
        srand((unsigned)round);
        fresh(base, round & 1);
        ULONG written = 0, read = 0, arrived = 0;
        for (int i = 0; i < 1500; i++) {
            int what = rand() % 8, n = rand() % 60 + 1;
            if (what == 0 && !w.waiting) { start_write(out + written, (ULONG)n); written += (ULONG)n; }
            if (what == 1 && !r.waiting) { read += r.done; r.done = 0; start_read(in + read, (ULONG)n); }
            if (what == 2) drain();
            if (what <= 4 && port.rx_count < 32) { n = min(n, 32 - port.rx_count); arrive(from + arrived, n); arrived += (ULONG)n; }
            if (what == 5) quiet();
            if (what == 6 && r.waiting && host_rx.Cancel(HOST_HANDLE)) { r.waiting = 0; r.size = r.done; }
            if (what == 7) assert(host_serial.Apply(HOST_HANDLE, NULL) == STATUS_INVALID_PARAMETER);
        }
        drain();
        while (w.waiting) { interrupts(); drain(); }
        if (r.waiting) { assert(host_rx.Cancel(HOST_HANDLE)); r.waiting = 0; }
        read += r.done; r.done = 0;
        start_read(in + read, 64); quiet(); read += r.done;
        CHECK(sent_bytes == written && !memcmp(sent, out, written));
        CHECK(read == arrived && !memcmp(in, from, arrived));
    }
}

int main(void) {
    static const ULONG ports[] = { TEGRA_UARTB_PHYS_BASE, TEGRA_UARTC_PHYS_BASE, TEGRA_UARTD_PHYS_BASE };
    for (int i = 0; i < 3; i++) {
#ifdef IOWA_RAIL_TEST
        if (ports[i] == TEGRA_UARTD_PHYS_BASE) {
            host_memory.u.Memory.Start.QuadPart = ports[i];
            host_add(); CHECK(host_start() == STATUS_NOT_SUPPORTED);
            continue;
        }
#endif
        settings(ports[i]); data(ports[i]); random_rounds(ports[i]);
    }
    // The debug console is never touched.
    host_memory.u.Memory.Start.QuadPart = 0x70006000; memset(&port, 0, sizeof port);
    host_add(); CHECK(host_start() == STATUS_NOT_SUPPORTED);
    printf("Serial port driver: %s\n", bad ? "FAILED" : "PASS");
    return bad != 0;
}
