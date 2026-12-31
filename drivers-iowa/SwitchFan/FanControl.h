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
#define TMP451_STATUS_OPEN              (1u << 2) /* no connection to the diode in the SoC */

/* Hekate may leave the sensor asleep. T210b01 needs an offset of -12.5 C. Register, value. */
static const u8_t gTmp451Setup[][2] = {
    { 0x11u, 0xF3u }, { 0x12u, 0x80u }, /* -13 + 0.5 C */
    { 0x0Au, 0x04u },                   /* one measurement per second */
    { 0x09u, 0x80u },                   /* run, no alert signal, 0..127 C */
};

typedef struct _FAN_STATE {
    u8_t Duty;
    u8_t Failures;
} FAN_STATE;

static __inline u32_t FanPwmValue(u8_t Duty)
{
    if (Duty == 0u) return FAN_PWM_OFF;
    return FAN_PWM_ENABLE | ((FAN_DUTY_SCALE - (Duty > FAN_DUTY_MAX ? FAN_DUTY_MAX : Duty)) << 16);
}

static __inline u8_t FanCurve(u32_t SocC)
{
    if (SocC < FAN_ON_C) return 0u;
    if (SocC >= FAN_FULL_C) return FAN_DUTY_MAX;
    return (u8_t)(FAN_DUTY_MIN + (SocC - FAN_ON_C) * (FAN_DUTY_MAX - FAN_DUTY_MIN) / (FAN_FULL_C - FAN_ON_C));
}

/* 0 when the sensor's answer cannot be a real temperature of a running SoC */
static __inline int FanTempValid(u8_t Status, u8_t SocC)
{
    return !(Status & TMP451_STATUS_OPEN) && SocC > 0u && SocC < 128u;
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

#endif /* FAN_CONTROL_H */
