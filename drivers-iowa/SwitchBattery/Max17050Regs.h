/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MAX17050_REGS_H
#define MAX17050_REGS_H

#ifdef _KERNEL_MODE
#include <ntddk.h>
typedef UINT8  u8_t;
typedef UINT16 u16_t;
typedef UINT32 u32_t;
typedef INT16  s16_t;
typedef INT32  s32_t;
#else
#include <stdint.h>
typedef uint8_t  u8_t;
typedef uint16_t u16_t;
typedef uint32_t u32_t;
typedef int16_t  s16_t;
typedef int32_t  s32_t;
#endif

/* Switch V2 (Iowa / HAD-001 / HAC-003) battery parameters */
#define IOWA_BAT_DESIGN_CAP_MAH         4310u
#define IOWA_BAT_NOMINAL_MV             3700u
#define IOWA_BAT_RSENSE_MOHM            5u
#define IOWA_BAT_CGAIN                  2u
#define IOWA_BAT_ADJ_RSENSE_MOHM        (IOWA_BAT_RSENSE_MOHM * IOWA_BAT_CGAIN) /* 10 mOhm */

/* I2C1 slave addresses on _SB.BAT0 */
#define MAX17050_I2C_ADDR               0x36u
#define BQ24193_I2C_ADDR                0x6Bu
#define BM92T36_I2C_ADDR                0x18u
#define MAX17050_DEVNAME_EXPECTED       0x00ACu

/* MAX17050 Register Map */
#define MAX17050_REG_STATUS             0x00u
#define MAX17050_REG_REPCAP             0x05u
#define MAX17050_REG_REPSOC             0x06u
#define MAX17050_REG_AGE                0x07u
#define MAX17050_REG_TEMP               0x08u
#define MAX17050_REG_VCELL              0x09u
#define MAX17050_REG_CURRENT            0x0Au
#define MAX17050_REG_AVGCURRENT         0x0Bu
#define MAX17050_REG_FULLCAP            0x10u
#define MAX17050_REG_TTE                0x11u
#define MAX17050_REG_CYCLES             0x17u
#define MAX17050_REG_DESIGNCAP          0x18u
#define MAX17050_REG_AVGVCELL           0x19u
#define MAX17050_REG_DEVNAME            0x21u

/* Fixed-point unit conversion helpers */
static __inline u32_t Max17050RawToMv(u16_t RawVcell)
{
    return ((u32_t)(RawVcell >> 3) * 625u) / 1000u;
}

static __inline u32_t Max17050RawToMah(u16_t RawCap)
{
    return ((u32_t)RawCap * 5u) / IOWA_BAT_ADJ_RSENSE_MOHM;
}

static __inline u32_t Max17050MahToMwh(u32_t Mah)
{
    return (Mah * IOWA_BAT_NOMINAL_MV) / 1000u;
}

static __inline s32_t Max17050RawToUa(s16_t RawCurrent)
{
    return ((s32_t)RawCurrent * 15625) / (s32_t)(IOWA_BAT_ADJ_RSENSE_MOHM * 10u);
}

static __inline s32_t Max17050RawToTenthsKelvin(s16_t RawTemp)
{
    s32_t tenthsC = ((s32_t)RawTemp * 10) / 256;
    return tenthsC + 2731;
}

static __inline u32_t Max17050RawSocToPercent(u16_t RawSoc)
{
    u32_t pct = (u32_t)(RawSoc >> 8);
    return (pct > 100u) ? 100u : pct;
}

#define MAX17050_TRIES                  3
#define MAX17050_OTHER_CHIP             1

/* Provided by the driver: negative (its NTSTATUS) on failure. */
int Max17050Read(void *Ctx, u8_t Reg, u16_t *Value);

static __inline int Max17050ReadRetry(void *Ctx, u8_t Reg, u16_t *Value)
{
    int i, status = -1;
    for (i = 0; i < MAX17050_TRIES && status < 0; ++i) status = Max17050Read(Ctx, Reg, Value);
    return status;
}

static __inline void Max17050ReadCapacity(void *Ctx, u8_t Reg, u32_t *Mwh)
{
    u16_t raw = 0u;
    if (Max17050ReadRetry(Ctx, Reg, &raw) >= 0 && raw != 0u) *Mwh = Max17050MahToMwh(Max17050RawToMah(raw));
}

static __inline u32_t Max17050KnownOrUsual(u32_t Mwh)
{
    return Mwh != 0u ? Mwh : Max17050MahToMwh(IOWA_BAT_DESIGN_CAP_MAH);
}

/* 0, MAX17050_OTHER_CHIP, or the last error if the chip does not answer. A capacity that cannot be read keeps its value:
   the one from before a sleep, or 0 = unknown. */
static __inline int Max17050Start(void *Ctx, u32_t *DesignMwh, u32_t *FullMwh)
{
    u16_t raw = 0u;
    int status = Max17050ReadRetry(Ctx, MAX17050_REG_DEVNAME, &raw);
    if (status < 0) return status;
    if (raw != MAX17050_DEVNAME_EXPECTED) return MAX17050_OTHER_CHIP;
    Max17050ReadCapacity(Ctx, MAX17050_REG_DESIGNCAP, DesignMwh);
    Max17050ReadCapacity(Ctx, MAX17050_REG_FULLCAP, FullMwh);
    return 0;
}

#endif /* MAX17050_REGS_H */
