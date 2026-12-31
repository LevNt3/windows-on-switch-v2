/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef TEGRA_I2C_HW_H
#define TEGRA_I2C_HW_H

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

/* Tegra210b01 (Iowa) I2C Controller MMIO bases */
#define TEGRA_I2C1_PHYS_BASE            0x7000C000u
#define TEGRA_I2C3_PHYS_BASE            0x7000C500u
#define TEGRA_I2C5_PHYS_BASE            0x7000D000u
#define TEGRA_I2C_MMIO_SIZE             0x00000100u

/* Register Offsets */
#define TEGRA_I2C_CNFG                  0x000u
#define TEGRA_I2C_CMD_ADDR0             0x004u
#define TEGRA_I2C_CMD_DATA1             0x00Cu
#define TEGRA_I2C_CMD_DATA2             0x010u
#define TEGRA_I2C_STATUS                0x01Cu
#define TEGRA_I2C_TX_FIFO               0x050u
#define TEGRA_I2C_RX_FIFO               0x054u
#define TEGRA_I2C_PKT_XFER_STATUS       0x058u
#define TEGRA_I2C_FIFO_CONTROL          0x05Cu
#define TEGRA_I2C_FIFO_STATUS           0x060u
#define TEGRA_I2C_INT_MASK              0x064u
#define TEGRA_I2C_INT_STATUS            0x068u
#define TEGRA_I2C_CLK_DIVISOR           0x06Cu
#define TEGRA_I2C_INT_SOURCE            0x070u
#define TEGRA_I2C_BUS_CLEAR_CONFIG      0x084u
#define TEGRA_I2C_BUS_CLEAR_STATUS      0x088u
#define TEGRA_I2C_CONFIG_LOAD           0x08Cu

/* I2C_CNFG Bits */
#define I2C_CNFG_CMD1_READ              (1u << 6)
#define I2C_CNFG_NORMAL_MODE_GO         (1u << 9)
#define I2C_CNFG_PACKET_MODE_GO         (1u << 10)
#define I2C_CNFG_NEW_MASTER_FSM         (1u << 11)
#define I2C_CNFG_DEBOUNCE_4T            (2u << 12)

/* I2C_STATUS Bits */
#define I2C_STATUS_NOACK_MASK           0x0Fu
#define I2C_STATUS_BUSY                 (1u << 8)

/* I2C_FIFO_CONTROL / FIFO_STATUS */
#define I2C_FIFO_CTRL_RX_FLUSH          (1u << 0)
#define I2C_FIFO_CTRL_TX_FLUSH          (1u << 1)
#define I2C_FIFO_STAT_RX_CNT_MASK       0x0Fu
#define I2C_FIFO_STAT_TX_EMPTY_SHIFT    4u
#define I2C_FIFO_STAT_TX_EMPTY_MASK     0x0Fu

/* I2C_INT_MASK / I2C_INT_STATUS Bits */
#define I2C_INT_RX_FIFO_DATA_REQ        (1u << 0)
#define I2C_INT_TX_FIFO_DATA_REQ        (1u << 1)
#define I2C_INT_ARB_LOST                (1u << 2)
#define I2C_INT_NO_ACK                  (1u << 3)
#define I2C_INT_RX_FIFO_UNDER           (1u << 4)
#define I2C_INT_TX_FIFO_OVER            (1u << 5)
#define I2C_INT_ALL_PACKETS_COMPLETE    (1u << 6)
#define I2C_INT_PACKET_COMPLETE         (1u << 7)
#define I2C_INT_BUS_CLEAR_DONE          (1u << 11)
#define I2C_INT_ERR_MASK \
    (I2C_INT_ARB_LOST | I2C_INT_NO_ACK | I2C_INT_RX_FIFO_UNDER | I2C_INT_TX_FIFO_OVER)

/* I2C_CONFIG_LOAD & BUS_CLEAR */
#define I2C_CONFIG_LOAD_MSTR            (1u << 0)
#define I2C_CONFIG_LOAD_TIMEOUT         (1u << 2)
#define I2C_CONFIG_LOAD_RESERVED_BIT5   (1u << 5)
#define I2C_BUS_CLEAR_ENABLE            (1u << 0)
#define I2C_BUS_CLEAR_TERMINATE         (1u << 1)
#define I2C_BUS_CLEAR_SCLK_THRESH(n)    (((u32_t)(n) & 0xFFu) << 16)

/* Packet-Mode Header Fields */
#define I2C_PKT_HDR0_PROTO_I2C          (1u << 4)
#define I2C_PKT_HDR2_CONT_XFER          (1u << 15)
#define I2C_PKT_HDR2_REP_START          (1u << 16)
#define I2C_PKT_HDR2_IE_ENABLE          (1u << 17)
#define I2C_PKT_HDR2_READ               (1u << 19)

static __inline u32_t TegraI2cBuildHeader2(
    u16_t SlaveAddr7,
    int IsRead,
    int RepeatStart,
    int InterruptEnable)
{
    u32_t hdr = ((u32_t)(SlaveAddr7 & 0x7Fu)) << 1;
    if (IsRead)          hdr |= I2C_PKT_HDR2_READ;
    if (RepeatStart)     hdr |= I2C_PKT_HDR2_REP_START;
    if (InterruptEnable) hdr |= I2C_PKT_HDR2_IE_ENABLE;
    return hdr;
}

#endif /* TEGRA_I2C_HW_H */
