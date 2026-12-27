/* SPDX-License-Identifier: MIT */
// Test tool, part of crash-log.c: logs the temperature sensor (TMP451) and one setting of the power chip.
// It must not change any power, clock or pin setting. The power chip can only be read: SensorRead sends
// nothing but the number of the register, and SensorWrite always talks to the temperature sensor.
#ifndef SENSOR_LOG_H
#define SENSOR_LOG_H

#define I2C1_CAR_BIT    (1u << 12)  // CAR ..._L
#define I2C5_CAR_BIT    (1u << 15)  // CAR ..._H
#define TMP451_ADDR     0x4C        // on I2C1
#define PMIC_ADDR       0x3C        // on I2C5
#define PMIC_AME_GPIO   0x40        // bit 4: GPIO4 gives the Bluetooth chip its 32 kHz clock
#define TICKS           19200000ull // system counter, starts at the reset before Hekate
#define LIMIT           180ull      // the test firmware restarts no earlier than this after the reset

typedef struct { unsigned char Read, Write, Found, Wanted; } SENSOR_SETTING;

static int SensorRead(PTEGRA_I2C_CONTROLLER Bus, unsigned char Address, unsigned char Reg, unsigned char *Value)
{
    SIZE_T done;
    return TegraI2cPacketTransfer(Bus, Address, &Reg, 1, Value, 1, &done) == STATUS_SUCCESS;
}

static int SensorWrite(PTEGRA_I2C_CONTROLLER I2c1, unsigned char Reg, unsigned char Value)
{
    unsigned char data[2];
    SIZE_T done;
    data[0] = Reg;
    data[1] = Value;
    return TegraI2cPacketTransfer(I2c1, TMP451_ADDR, data, 2, NULL, 0, &done) == STATUS_SUCCESS;
}

static void SensorText(CRASH_LOG *Log, const char *Name, unsigned long long Hex)
{
    CrashLogText(Log, Name);
    CrashLogHex(Log, Hex);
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

static void SensorPowerChip(CRASH_LOG *Log, PTEGRA_I2C_CONTROLLER I2c5)
{
    unsigned char value;
    if (!SensorRead(I2c5, PMIC_ADDR, PMIC_AME_GPIO, &value)) {
        CrashLogText(Log, "power chip: no answer\n");
        return;
    }
    SensorText(Log, "power chip: register 40 = ", value);
    CrashLogText(Log, value & 0x10 ? ", 32 kHz clock on\n" : ", 32 kHz clock off\n");
}

static void SensorRestore(CRASH_LOG *Log, PTEGRA_I2C_CONTROLLER I2c1, const SENSOR_SETTING Settings[4])
{
    int i, ok = 1;
    for (i = 0; i < 4; i++) {
        unsigned char value;
        if (Settings[i].Wanted == Settings[i].Found) continue;
        ok &= SensorWrite(I2c1, Settings[i].Write, Settings[i].Found) &&
              SensorRead(I2c1, TMP451_ADDR, Settings[i].Read, &value) && value == Settings[i].Found;
    }
    CrashLogText(Log, ok ? "sensor: settings are as found again\n" : "sensor: could not put the settings back\n");
}

// Logs all settings, then changes only what a measurement needs. Nonzero = the sensor can be used.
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
        if (!SensorRead(I2c1, TMP451_ADDR, show[i], &value)) {
            CrashLogText(Log, " no answer\n");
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
        if (!SensorRead(I2c1, TMP451_ADDR, Settings[i].Read, &Settings[i].Found)) return 0;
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
    if (!ok) SensorRestore(Log, I2c1, Settings);
    return ok;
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
    if (!SensorRead(I2c1, TMP451_ADDR, 0x02, &status) ||
        !SensorRead(I2c1, TMP451_ADDR, 0x01, &soc) || !SensorRead(I2c1, TMP451_ADDR, 0x10, &socPart) ||
        !SensorRead(I2c1, TMP451_ADDR, 0x00, &board) || !SensorRead(I2c1, TMP451_ADDR, 0x15, &boardPart)) {
        CrashLogText(Log, "sensor: no answer\n");
        return;
    }
    SensorDegrees(Log, "SoC ", soc, socPart);
    SensorDegrees(Log, " board ", board, boardPart);
    if (status & 0x7F) SensorText(Log, " status ", status);
    CrashLogText(Log, "\n");
}

// When to put the settings back: shortly before the earliest possible restart, or after 100 s if the
// counter did not start at this boot.
static unsigned long long SensorEnd(unsigned long long Start)
{
    return Start < (LIMIT - 40) * TICKS ? (LIMIT - 4) * TICKS : Start + 100 * TICKS;
}

#endif
