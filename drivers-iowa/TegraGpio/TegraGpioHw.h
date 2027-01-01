/* SPDX-License-Identifier: GPL-2.0-only
 * TegraGpioHw.h - Tegra210b01 GPIO registers and the pins Windows may use on Iowa. */
#ifndef TEGRA_GPIO_HW_H
#define TEGRA_GPIO_HW_H

typedef unsigned char  u8_t;
typedef unsigned int   u32_t;

#define TEGRA_GPIO_BANKS          8u
#define TEGRA_GPIO_PINS_PER_BANK  32u
#define TEGRA_GPIO_MMIO_SIZE      0x800u

/* One 32-bit register per 8-pin port: bank * 0x100 + register + port * 4. */
#define GPIO_CNF      0x00u /* 1 = GPIO, 0 = the pad's special function */
#define GPIO_OE       0x10u
#define GPIO_OUT      0x20u
#define GPIO_IN       0x30u
#define GPIO_INT_STA  0x40u
#define GPIO_INT_ENB  0x50u
#define GPIO_INT_LVL  0x60u /* 7:0 high or rising, 15:8 edge, 23:16 both edges */
#define GPIO_INT_CLR  0x70u
/* CNF, OE, OUT and INT_ENB again, but bits 15:8 choose which pins a write changes. */
#define GPIO_MASKED   0x80u

#define GPIO_USE_IN      1u /* read and interrupt */
#define GPIO_USE_OUT     2u
#define GPIO_USE_KEEP_ON 4u /* output that is never driven low */

/* The only pins this driver touches (SPEC.md has the sources). Every other pin is refused. */
static const struct { u8_t Pin, Use; } TegraGpioPins[] = {
    {   5, GPIO_USE_OUT | GPIO_USE_KEEP_ON }, /* PA5  5 V regulator: both Joy-Con rails and the fan */
    {  38, GPIO_USE_IN  },                    /* PE6  left Joy-Con attached (low) */
    {  59, GPIO_USE_OUT },                    /* PH3  Bluetooth wake (low = awake) */
    {  60, GPIO_USE_OUT },                    /* PH4  Bluetooth power */
    {  61, GPIO_USE_IN  },                    /* PH5  Bluetooth wakes the CPU */
    {  62, GPIO_USE_IN  },                    /* PH6  right Joy-Con attached (low) */
    {  83, GPIO_USE_OUT },                    /* PK3  right Joy-Con 5 V */
    { 151, GPIO_USE_IN  },                    /* PS7  fan tachometer */
    { 174, GPIO_USE_IN  },                    /* PV6  headphones plugged in (low) */
    { 190, GPIO_USE_IN  },                    /* PX6  volume up (low) */
    { 191, GPIO_USE_IN  },                    /* PX7  volume down (low) */
    { 204, GPIO_USE_OUT },                    /* PZ4  audio codec LDO1 */
    { 227, GPIO_USE_OUT },                    /* PCC3 left Joy-Con 5 V */
};

/* The driver uses the real registers, tools/test_drivers.c a simulated chip. */
u32_t TegraGpioRd(void *Regs, u32_t Offset);
void  TegraGpioWr(void *Regs, u32_t Offset, u32_t Value);

/* The pins of a bank that have this use. */
static inline u32_t TegraGpioAllowed(u32_t Bank, u32_t Use)
{
    u32_t mask = 0;
    for (u32_t i = 0; i < sizeof(TegraGpioPins) / sizeof(TegraGpioPins[0]); i++)
        if (TegraGpioPins[i].Pin / 32u == Bank && (TegraGpioPins[i].Use & Use))
            mask |= 1u << (TegraGpioPins[i].Pin % 32u);
    return mask;
}

static inline u32_t TegraGpioReadBank(void *Regs, u32_t Bank, u32_t Reg)
{
    u32_t value = 0;
    for (u32_t port = 0; port < 4; port++)
        value |= (TegraGpioRd(Regs, Bank * 0x100u + Reg + port * 4u) & 0xFFu) << (port * 8u);
    return value;
}

/* Sets Pins to the matching bits of Values and leaves the other pins alone, without a read-modify-write. */
static inline void TegraGpioWriteMasked(void *Regs, u32_t Bank, u32_t Reg, u32_t Pins, u32_t Values)
{
    for (u32_t port = 0; port < 4; port++) {
        u32_t mask = (Pins >> (port * 8u)) & 0xFFu, off = Bank * 0x100u + Reg + port * 4u;
        if (!mask) continue;
        TegraGpioWr(Regs, off + GPIO_MASKED, mask << 8 | ((Values >> (port * 8u)) & mask));
        (void)TegraGpioRd(Regs, off);
    }
}

/* These return 0, and write nothing, when a pin is not on the list for that use. */
static inline int TegraGpioConnect(void *Regs, u32_t Bank, u32_t Pins, int Output)
{
    if (Pins & ~TegraGpioAllowed(Bank, Output ? GPIO_USE_OUT : GPIO_USE_IN)) return 0;
    /* The output register decides the level, so set it before the pin starts to drive. */
    TegraGpioWriteMasked(Regs, Bank, GPIO_OUT, Pins & TegraGpioAllowed(Bank, GPIO_USE_KEEP_ON), ~0u);
    TegraGpioWriteMasked(Regs, Bank, GPIO_OE, Pins, Output ? ~0u : 0u);
    TegraGpioWriteMasked(Regs, Bank, GPIO_CNF, Pins, ~0u);
    return 1;
}

static inline int TegraGpioWritePins(void *Regs, u32_t Bank, u32_t Set, u32_t Clear)
{
    if (((Set | Clear) & ~TegraGpioAllowed(Bank, GPIO_USE_OUT)) || (Clear & TegraGpioAllowed(Bank, GPIO_USE_KEEP_ON)))
        return 0;
    TegraGpioWriteMasked(Regs, Bank, GPIO_OUT, Set | Clear, Set);
    return 1;
}

static inline void TegraGpioClearInterrupts(void *Regs, u32_t Bank, u32_t Pins)
{
    for (u32_t port = 0; port < 4; port++)
        if ((Pins >> (port * 8u)) & 0xFFu)
            TegraGpioWr(Regs, Bank * 0x100u + GPIO_INT_CLR + port * 4u, (Pins >> (port * 8u)) & 0xFFu);
}

/* Level: Edge = 0 and High picks the level. Edge: High is rising, Both is any change. */
static inline int TegraGpioEnableInterrupt(void *Regs, u32_t Bank, u32_t Pin, int Edge, int High, int Both)
{
    u32_t bit = 1u << (Pin % 8u), off = Bank * 0x100u + GPIO_INT_LVL + Pin / 8u * 4u, level;
    if (Pin >= 32u || (Both && !Edge)) return 0;
    if (!(TegraGpioAllowed(Bank, GPIO_USE_IN) & 1u << Pin)) return 0;
    TegraGpioWriteMasked(Regs, Bank, GPIO_INT_ENB, 1u << Pin, 0);
    (void)TegraGpioConnect(Regs, Bank, 1u << Pin, 0);
    level = TegraGpioRd(Regs, off) & ~(bit * 0x010101u);
    TegraGpioWr(Regs, off, level | (High ? bit : 0u) | (Edge ? bit << 8 : 0u) | (Both ? bit << 16 : 0u));
    TegraGpioClearInterrupts(Regs, Bank, 1u << Pin);
    TegraGpioWriteMasked(Regs, Bank, GPIO_INT_ENB, 1u << Pin, ~0u);
    return 1;
}

#endif
