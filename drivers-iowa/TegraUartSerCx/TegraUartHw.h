/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef TEGRA_UART_HW_H
#define TEGRA_UART_HW_H

#ifdef _KERNEL_MODE
#include <ntddk.h>
typedef UINT8  u8_t;
typedef UINT16 u16_t;
typedef UINT32 u32_t;
#else
#include <stdint.h>
typedef uint8_t  u8_t;
typedef uint16_t u16_t;
typedef uint32_t u32_t;
#endif

/* Tegra210b01 (Iowa) APB/HSUART MMIO addresses & GSIVs */
#define TEGRA_UARTB_PHYS_BASE           0x70006040u
#define TEGRA_UARTC_PHYS_BASE           0x70006200u
#define TEGRA_UARTD_PHYS_BASE           0x70006300u
#define TEGRA_UART_MMIO_SIZE            0x00000040u

/* CAR base & CLK_SOURCE_UART[B,C,D] offsets */
#define TEGRA_CAR_PHYS_BASE             0x60006000u
#define TEGRA_CAR_SIZE                  0x00001000u
#define TEGRA_CAR_SRC_UARTB             0x017Cu
#define TEGRA_CAR_SRC_UARTC             0x01A0u
#define TEGRA_CAR_SRC_UARTD             0x01C0u
#define TEGRA_PLLP_HZ                   408000000u
#define TEGRA_UART_CAR_3M_OVR           ((1u << 24) | 15u) /* 2 * 408 / 17 = 48 MHz = 16 * 3 MHz */
#define TEGRA_UART_CAR_1M_OVR           ((1u << 24) | 49u) /* 2 * 408 / 51 = 16 MHz = 16 * 1 MHz */

/* 4-byte strided 16550 Register Offsets */
#define TEGRA_UART_THR                  0x00u
#define TEGRA_UART_RBR                  0x00u
#define TEGRA_UART_DLL                  0x00u
#define TEGRA_UART_IER                  0x04u
#define TEGRA_UART_DLM                  0x04u
#define TEGRA_UART_IIR                  0x08u
#define TEGRA_UART_FCR                  0x08u
#define TEGRA_UART_LCR                  0x0Cu
#define TEGRA_UART_MCR                  0x10u
#define TEGRA_UART_LSR                  0x14u
#define TEGRA_UART_MSR                  0x18u
#define TEGRA_UART_SPR                  0x1Cu
#define TEGRA_UART_IRDA_CSR             0x20u
#define TEGRA_UART_RX_FIFO_CFG          0x24u
#define TEGRA_UART_MIE                  0x28u
#define TEGRA_UART_ASR                  0x3Cu
#define TEGRA_UART_INVERT_TXD           (1u << 1) /* IRDA_CSR */
#define TEGRA_UART_INVERT_RTS           (1u << 3)
#define TEGRA_UART_INVERT_RAIL          (TEGRA_UART_INVERT_TXD | TEGRA_UART_INVERT_RTS)

/* Bit Definitions */
#define UART_IER_RDR                    (1u << 0)
#define UART_IER_THRE                   (1u << 1)
#define UART_IER_RLS                    (1u << 2)
#define UART_IER_MODEM                  (1u << 3)
#define UART_IER_RX_TIMEOUT             (1u << 4)
#define UART_IER_EORD                   (1u << 5)

#define UART_IIR_NO_INT                 (1u << 0)
#define UART_IIR_ID_MASK                0x0Eu
#define UART_IIR_RLS                    0x06u
#define UART_IIR_RDI                    0x04u
#define UART_IIR_RX_TIMEOUT             0x0Cu
#define UART_IIR_THRI                   0x02u

#define UART_FCR_EN_FIFO                (1u << 0)
#define UART_FCR_RX_CLR                 (1u << 1)
#define UART_FCR_TX_CLR                 (1u << 2)
#define UART_FCR_TX_TRIG_16B            (0u << 4)
#define UART_FCR_RX_TRIG_8B             (2u << 6)

#define UART_LCR_WLS_5                  0x00u
#define UART_LCR_WLS_6                  0x01u
#define UART_LCR_WLS_7                  0x02u
#define UART_LCR_WLS_8                  0x03u
#define UART_LCR_STOP2                  (1u << 2)
#define UART_LCR_PARITY_EN              (1u << 3)
#define UART_LCR_EVEN_PARITY            (1u << 4)
#define UART_LCR_DLAB                   (1u << 7)

#define UART_MCR_DTR                    (1u << 0)
#define UART_MCR_RTS                    (1u << 1)
#define UART_MCR_LOOP                   (1u << 4) /* sends to itself; the TX pin stays idle */
#define UART_MCR_CTS_EN                 (1u << 5)
#define UART_MCR_RTS_EN                 (1u << 6)
#define UART_MCR_HW_FLOW                (UART_MCR_RTS | UART_MCR_CTS_EN | UART_MCR_RTS_EN)

#define UART_LSR_RDR                    (1u << 0)
#define UART_LSR_OE                     (1u << 1)
#define UART_LSR_PE                     (1u << 2)
#define UART_LSR_FE                     (1u << 3)
#define UART_LSR_BI                     (1u << 4)
#define UART_LSR_ERRORS                 (UART_LSR_OE | UART_LSR_PE | UART_LSR_FE | UART_LSR_BI)
#define UART_LSR_THRE                   (1u << 5)
#define UART_LSR_TEMT                   (1u << 6)

#define TEGRA_UART_SAFE_TX_BURST        16u
#define TEGRA_UART_RX_TRIGGER_BYTES     8u

static __inline u16_t TegraUartCalcDivisor(u32_t ClockHz, u32_t BaudRate)
{
    u32_t denom;
    u32_t div;
    if (BaudRate == 0u || ClockHz == 0u) return 1u;
    denom = 16u * BaudRate;
    div = (ClockHz + (denom / 2u)) / denom;
    return (div == 0u) ? 1u : (u16_t)div;
}

/* CLK_SOURCE_UARTx value and divisor latch for a baud rate; PLLP is source 0. */
static __inline u32_t TegraUartClockSource(u32_t BaudRate, u16_t *OutDivisor)
{
    if (BaudRate == 3000000u) { *OutDivisor = 1u; return TEGRA_UART_CAR_3M_OVR; }
    if (BaudRate == 1000000u) { *OutDivisor = 1u; return TEGRA_UART_CAR_1M_OVR; }
    *OutDivisor = TegraUartCalcDivisor(TEGRA_PLLP_HZ, BaudRate);
    return 0u;
}

/* CAR offsets of one UART: clock source, and its bit in the clock enable and reset registers */
typedef struct _TEGRA_UART_CAR {
    u16_t Source;
    u16_t Enabled, EnableSet;
    u16_t Reset, ResetSet, ResetClear;
    u32_t Bit;
    u32_t Invert; /* a Joy-Con listens to an inverted TXD, and sends only while RTS is high */
} TEGRA_UART_CAR;

static __inline const TEGRA_UART_CAR *TegraUartCarFromPhys(u32_t PhysLow)
{
    static const TEGRA_UART_CAR uartB = { TEGRA_CAR_SRC_UARTB, 0x010u, 0x320u, 0x004u, 0x300u, 0x304u, 1u << 7, TEGRA_UART_INVERT_RAIL };
    static const TEGRA_UART_CAR uartC = { TEGRA_CAR_SRC_UARTC, 0x014u, 0x328u, 0x008u, 0x308u, 0x30Cu, 1u << 23, TEGRA_UART_INVERT_RAIL };
    static const TEGRA_UART_CAR uartD = { TEGRA_CAR_SRC_UARTD, 0x018u, 0x330u, 0x00Cu, 0x310u, 0x314u, 1u << 1, 0u };
    switch (PhysLow) {
    case TEGRA_UARTB_PHYS_BASE: return &uartB;
    case TEGRA_UARTC_PHYS_BASE: return &uartC;
    case TEGRA_UARTD_PHYS_BASE: return &uartD;
    default:                    return 0;
    }
}

#endif /* TEGRA_UART_HW_H */
