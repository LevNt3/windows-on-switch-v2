/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef FAN_CONTROL_H
#define FAN_CONTROL_H

#ifdef _KERNEL_MODE
#include <ntddk.h>
typedef UINT8  u8_t;
typedef UINT32 u32_t;
#else
#include <stdint.h>
typedef uint8_t  u8_t;
typedef uint32_t u32_t;
#endif

/* PWM1 (0x7000A010): the signal is inverted, so a longer high time is a slower fan. */
#define FAN_PWM_ENABLE                  (1u << 31)
#define FAN_PWM_OFF                     (FAN_PWM_ENABLE | (0x100u << 16)) /* always high */
#define FAN_DUTY_SCALE                  236u
#define FAN_DUTY_MAX                    235u    /* full speed */
#define FAN_DUTY_MIN                    51u     /* slowest speed that is used */
#define FAN_DUTY_UNWATCHED              102u    /* left running when the driver is removed */

/* Fan speed over the SoC temperature in degrees C */
#define FAN_ON_C                        40u
#define FAN_FULL_C                      70u
#define FAN_HYSTERESIS_C                3u
#define FAN_MAX_FAILURES                3u

/* TMP451 on I2C1, 0x4C */
#define TMP451_REG_BOARD                0x00u
#define TMP451_REG_SOC                  0x01u
#define TMP451_REG_STATUS               0x02u
#define TMP451_REG_CONFIG               0x03u   /* written through 0x09 */
#define TMP451_STATUS_OPEN              (1u << 2) /* no connection to the diode in the SoC */

/* Hekate may leave the sensor asleep. T210b01 needs an offset of -12.5 C. Register, value. */
static const u8_t gTmp451Setup[][2] = {
    { 0x11u, 0xF3u }, { 0x12u, 0x80u }, /* -13 + 0.5 C */
    { 0x0Au, 0x04u },                   /* one measurement per second */
    { 0x09u, 0x80u },                   /* run, no alert signal, 0..127 C */
};
#define TMP451_CONFIG_MASK              0xC4u   /* those three */
#define TMP451_CONFIG_WANTED            0x80u

typedef struct _FAN_STATE {
    u8_t Duty;
    u8_t Failures;
    u8_t Ready;     /* the sensor is set up */
} FAN_STATE;

/* Provided by the driver, 0 on failure. */
int FanSensorRead(void *Ctx, u8_t Reg, u8_t *Value);
int FanSensorWrite(void *Ctx, u8_t Reg, u8_t Value);

static __inline u32_t FanPwmValue(u8_t Duty)
{
    if (Duty == 0u) return FAN_PWM_OFF;
    return FAN_PWM_ENABLE | ((FAN_DUTY_SCALE - (Duty > FAN_DUTY_MAX ? FAN_DUTY_MAX : Duty)) << 16);
}

/* Two rising edges per revolution. Zero is an unavailable sample, never proof of a stopped fan. */
static __inline u32_t FanRpm(u32_t Edges, u32_t Milliseconds)
{
    if (Milliseconds < 1000 || Milliseconds > 5000 || Edges < 2 || Edges > 10000) return 0;
    u32_t rpm = Edges * 30000u / Milliseconds;
    return rpm >= 500 && rpm <= 12000 ? rpm : 0;
}

static __inline u8_t FanCurve(u32_t SocC)
{
    if (SocC < FAN_ON_C) return 0u;
    if (SocC >= FAN_FULL_C) return FAN_DUTY_MAX;
    return (u8_t)(FAN_DUTY_MIN + (SocC - FAN_ON_C) * (FAN_DUTY_MAX - FAN_DUTY_MIN) / (FAN_FULL_C - FAN_ON_C));
}

/* 0 when the sensor's answer cannot be the present temperature of a running SoC. Asleep, it keeps giving the
   last one, and after losing power it has lost the offset too. */
static __inline int FanTempValid(u8_t Config, u8_t Status, u8_t SocC)
{
    return (Config & TMP451_CONFIG_MASK) == TMP451_CONFIG_WANTED && !(Status & TMP451_STATUS_OPEN) &&
           SocC > 0u && SocC < 128u;
}

/* Next speed after one measurement. Without a working sensor the fan goes to full speed. */
static __inline u8_t FanUpdate(FAN_STATE *S, int Valid, u8_t SocC)
{
    u8_t up, down;
    if (!Valid) {
        if (S->Failures < FAN_MAX_FAILURES && ++S->Failures == FAN_MAX_FAILURES) S->Duty = FAN_DUTY_MAX;
        return S->Duty;
    }
    S->Failures = 0u;
    up = FanCurve(SocC);
    down = FanCurve((u32_t)SocC + FAN_HYSTERESIS_C);
    if (S->Duty < up) S->Duty = up;
    else if (S->Duty > down) S->Duty = down;
    return S->Duty;
}

static __inline int FanSensorSetup(void *Ctx)
{
    u32_t i;
    for (i = 0; i < sizeof(gTmp451Setup) / sizeof(gTmp451Setup[0]); ++i) {
        if (!FanSensorWrite(Ctx, gTmp451Setup[i][0], gTmp451Setup[i][1])) return 0;
    }
    return 1;
}

/* Measures and returns the next speed. The temperatures are 0 when they are not valid. */
static __inline u8_t FanPoll(void *Ctx, FAN_STATE *S, u8_t *SocC, u8_t *BoardC)
{
    u8_t config = 0u, status = 0u;
    int valid;
    *SocC = *BoardC = 0u;
    valid = S->Ready && FanSensorRead(Ctx, TMP451_REG_CONFIG, &config) &&
            FanSensorRead(Ctx, TMP451_REG_STATUS, &status) && FanSensorRead(Ctx, TMP451_REG_SOC, SocC) &&
            FanSensorRead(Ctx, TMP451_REG_BOARD, BoardC) && FanTempValid(config, status, *SocC);
    if (!valid) {
        *SocC = *BoardC = 0u;
        S->Ready = (u8_t)FanSensorSetup(Ctx);
    }
    return FanUpdate(S, valid, *SocC);
}

#endif /* FAN_CONTROL_H */
