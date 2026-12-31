/* SPDX-License-Identifier: GPL-2.0-only */
// Test tool, part of crash-log.c: logs the temperature sensor (TMP451).
// It must not change any power, clock or pin setting: every transfer goes to the sensor.
// Do not load TegraI2cSpb at the same time: both would drive the same I2C controller.
#ifndef SENSOR_LOG_H
#define SENSOR_LOG_H

#define I2C1_CAR_BIT    (1u << 12)  // CAR ..._L
#define TMP451_ADDR     0x4C        // on I2C1
#define TICKS           19200000ull // system counter, starts at the reset before Hekate
#define LIMIT           180ull      // the test firmware restarts no earlier than this after the reset

typedef struct { unsigned char Read, Write, Found, Wanted; } SENSOR_SETTING;

static NTSTATUS SensorError;

// From the includer.
static unsigned long long SensorNow(void);
static void SensorWait(unsigned int Seconds);
static void SensorFlush(CRASH_LOG *Log);

static int SensorTransfer(PTEGRA_I2C_CONTROLLER I2c1, const unsigned char *Out, ULONG OutBytes,
                          unsigned char *In, ULONG InBytes)
{
    SIZE_T done;
    int i;
    for (i = 0; i < 3; i++) {
        SensorError = TegraI2cPacketTransfer(I2c1, TMP451_ADDR, Out, OutBytes, In, InBytes, &done);
        if (SensorError == STATUS_SUCCESS) return 1;
        KeStallExecutionProcessor(1000);
    }
    return 0;
}

static int SensorRead(PTEGRA_I2C_CONTROLLER I2c1, unsigned char Reg, unsigned char *Value)
{
    return SensorTransfer(I2c1, &Reg, 1, Value, 1);
}

static int SensorWrite(PTEGRA_I2C_CONTROLLER I2c1, unsigned char Reg, unsigned char Value)
{
    unsigned char data[2];
    data[0] = Reg;
    data[1] = Value;
    return SensorTransfer(I2c1, data, 2, NULL, 0);
}

static void SensorText(CRASH_LOG *Log, const char *Name, unsigned long long Hex)
{
    CrashLogText(Log, Name);
    CrashLogHex(Log, Hex);
}

static void SensorNoAnswer(CRASH_LOG *Log)
{
    SensorText(Log, " no answer, error ", (unsigned int)SensorError);
    CrashLogText(Log, "\n");
}

static void SensorNumber(CRASH_LOG *Log, unsigned long long Value)
{
    char text[20];
    int i = 20;
    do text[--i] = (char)('0' + Value % 10); while (Value /= 10);
    CrashLogBytes(Log, text + i, 20 - i);
}

static void SensorTime(CRASH_LOG *Log, unsigned long long Ticks)
{
    CrashLogText(Log, "[t=");
    SensorNumber(Log, Ticks / TICKS);
    CrashLogText(Log, ".");
    SensorNumber(Log, Ticks * 10 / TICKS % 10);
    CrashLogText(Log, "] ");
}

static int SensorRestore(CRASH_LOG *Log, PTEGRA_I2C_CONTROLLER I2c1, const SENSOR_SETTING Settings[4])
{
    int i, ok = 1;
    for (i = 0; i < 4; i++) {
        unsigned char value;
        if (Settings[i].Wanted == Settings[i].Found) continue;
        ok &= SensorWrite(I2c1, Settings[i].Write, Settings[i].Found) &&
              SensorRead(I2c1, Settings[i].Read, &value) && value == Settings[i].Found;
    }
    CrashLogText(Log, ok ? "sensor: settings are as found again\n" : "sensor: could not put the settings back\n");
    return ok;
}

// Logs all settings, then changes only what a measurement needs.
// 1 = the sensor can be used, 0 = it failed and nothing is changed, -1 = it failed and some settings are changed.
static int SensorStart(CRASH_LOG *Log, PTEGRA_I2C_CONTROLLER I2c1, SENSOR_SETTING Settings[4])
{
    // chip, status, configuration, rate, limits (local high/low, remote high/low, THERM remote/local, hysteresis),
    // offset, temperatures as found
    static const unsigned char show[] = { 0xFE, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x19, 0x20, 0x21,
                                          0x11, 0x12, 0x00, 0x15, 0x01, 0x10 };
    unsigned int i;
    unsigned char value;
    int ok = 1;

    CrashLogText(Log, "sensor as found:");
    for (i = 0; i < sizeof(show); i++) {
        if (!SensorRead(I2c1, show[i], &value)) {
            SensorNoAnswer(Log);
            return 0;
        }
        SensorText(Log, " ", show[i]);
        SensorText(Log, "=", value);
    }
    CrashLogText(Log, "\n");

    Settings[0].Read = 0x11; Settings[0].Write = 0x11; // offset -12.5 C for this SoC, as in Hekate
    Settings[1].Read = 0x12; Settings[1].Write = 0x12;
    Settings[2].Read = 0x04; Settings[2].Write = 0x0A;
    Settings[3].Read = 0x03; Settings[3].Write = 0x09;
    for (i = 0; i < 4; i++) {
        if (!SensorRead(I2c1, Settings[i].Read, &Settings[i].Found)) return 0;
        Settings[i].Wanted = Settings[i].Found;
    }
    Settings[0].Wanted = 0xF3;
    Settings[1].Wanted = 0x80;
    if (Settings[2].Found < 4) Settings[2].Wanted = 4;  // at least one measurement per second
    Settings[3].Wanted &= (unsigned char)~0x44;         // awake, 0..127 C
    for (i = 0; i < 4; i++) {
        if (Settings[i].Wanted == Settings[i].Found) continue;
        SensorText(Log, "sensor: register ", Settings[i].Read);
        SensorText(Log, " set to ", Settings[i].Wanted);
        CrashLogText(Log, "\n");
        ok &= SensorWrite(I2c1, Settings[i].Write, Settings[i].Wanted);
    }
    if (ok) return 1;
    return SensorRestore(Log, I2c1, Settings) ? 0 : -1;
}

static void SensorDegrees(CRASH_LOG *Log, const char *Name, unsigned char Whole, unsigned char Part)
{
    CrashLogText(Log, Name);
    SensorNumber(Log, Whole);
    CrashLogText(Log, ".");
    SensorNumber(Log, (Part >> 4) * 10u / 16u);
}

static void SensorSample(CRASH_LOG *Log, PTEGRA_I2C_CONTROLLER I2c1)
{
    unsigned char status, soc, socPart, board, boardPart;
    // Reading a whole number holds its fraction until that is read too.
    if (!SensorRead(I2c1, 0x02, &status) ||
        !SensorRead(I2c1, 0x01, &soc) || !SensorRead(I2c1, 0x10, &socPart) ||
        !SensorRead(I2c1, 0x00, &board) || !SensorRead(I2c1, 0x15, &boardPart)) {
        SensorNoAnswer(Log);
        return;
    }
    SensorDegrees(Log, "SoC ", soc, socPart);
    SensorDegrees(Log, " board ", board, boardPart);
    if (status & 0x7F) SensorText(Log, " status ", status);
    CrashLogText(Log, "\n");
}

// When to put the settings back: before the earliest possible restart, with time to try again, or after
// 100 s if the counter did not start at this boot.
static unsigned long long SensorEnd(unsigned long long Start)
{
    return Start < (LIMIT - 40) * TICKS ? (LIMIT - 6) * TICKS : Start + 100 * TICKS;
}

static void SensorRun(CRASH_LOG *Log, PTEGRA_I2C_CONTROLLER I2c1)
{
    SENSOR_SETTING settings[4];
    unsigned long long end = SensorEnd(SensorNow());
    int i, ready = 0;

    for (i = 0; i < 5 && ready == 0; i++) {
        if (i) SensorWait(2);
        ready = SensorStart(Log, I2c1, settings);
        SensorFlush(Log);
    }
    if (ready == 0) return;

    for (;;) {
        SensorWait(2);
        if (SensorNow() >= end) break;
        if (ready < 0) continue; // half set up, so the values would be wrong
        SensorTime(Log, SensorNow());
        SensorSample(Log, I2c1);
        SensorFlush(Log);
    }
    for (;;) {
        SensorTime(Log, SensorNow());
        ready = SensorRestore(Log, I2c1, settings);
        SensorFlush(Log);
        if (ready || SensorNow() >= end + 4 * TICKS) break;
        SensorWait(1);
    }
}

#endif
