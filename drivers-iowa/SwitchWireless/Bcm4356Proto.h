/* SPDX-License-Identifier: MIT */
#ifndef BCM4356_PROTO_H
#define BCM4356_PROTO_H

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

/* H4 Packet Types */
#define BCM_H4_CMD_PKT                  0x01u
#define BCM_H4_ACL_PKT                  0x02u
#define BCM_H4_SCO_PKT                  0x03u
#define BCM_H4_EVT_PKT                  0x04u

/* Standard & Broadcom Vendor HCI Opcodes */
#define HCI_OP_RESET                    0x0C03u
#define HCI_OP_READ_LOCAL_NAME          0x0C14u
#define HCI_OP_READ_LOCAL_VERSION       0x1001u
#define HCI_OP_READ_BD_ADDR             0x1009u
#define BCM_OP_WRITE_BD_ADDR            0xFC01u
#define BCM_OP_UPDATE_UART_BAUD         0xFC18u
#define BCM_OP_DOWNLOAD_MINIDRIVER      0xFC2Eu

#define HCI_EVT_COMMAND_COMPLETE        0x0Eu
#define BCM_BT_BAUD_ROM                 115200u
#define BCM_BT_BAUD_HS                  3000000u

/* GPIOs on _SB.GPI0 (Iowa T210b01) */
#define BCM_GPIO_WIFI_RF_DISABLE_PH0    56u
#define BCM_GPIO_WIFI_RST_PH1           57u
#define BCM_GPIO_WIFI_WAKE_AP_PH2       58u
#define BCM_GPIO_AP_WAKE_BT_PH3         59u
#define BCM_GPIO_BT_REG_ON_PH4          60u
#define BCM_GPIO_BT_WAKE_AP_PH5         61u

/* SDMMC3 / BCM4356 SDIO & AFI Addresses */
#define TEGRA_SDMMC3_PHYS_BASE          0x700B0400u
#define TEGRA_SDMMC3_SIZE               0x00000200u
#define BCM_SDIO_CCCR_IOEX              0x02u
#define BCM_SDIO_CCCR_IORX              0x03u
#define BCM_SDIO_CCCR_IENX              0x04u
#define BCM_SDIO_CCCR_IFACE             0x07u
#define BCM_SDIO_FUNC1_SBADDRLOW        0x1000Au
#define BCM_SDIO_CHIPCOMMON_ID          0x18000000u

static __inline u16_t BcmBuildHciCommand(
    u8_t       *OutBuf,
    u16_t       Opcode,
    const u8_t *Params,
    u8_t        ParamLen)
{
    u8_t i;
    OutBuf[0] = BCM_H4_CMD_PKT;
    OutBuf[1] = (u8_t)(Opcode & 0xFFu);
    OutBuf[2] = (u8_t)(Opcode >> 8);
    OutBuf[3] = ParamLen;
    for (i = 0; i < ParamLen; ++i) {
        OutBuf[4u + i] = Params[i];
    }
    return (u16_t)(4u + ParamLen);
}

static __inline u16_t BcmBuildBaudUpdateCmd(u8_t *OutBuf, u32_t BaudRate)
{
    u8_t params[6];
    params[0] = 0u;
    params[1] = 0u;
    params[2] = (u8_t)(BaudRate & 0xFFu);
    params[3] = (u8_t)((BaudRate >> 8) & 0xFFu);
    params[4] = (u8_t)((BaudRate >> 16) & 0xFFu);
    params[5] = (u8_t)((BaudRate >> 24) & 0xFFu);
    return BcmBuildHciCommand(OutBuf, BCM_OP_UPDATE_UART_BAUD, params, 6u);
}

static __inline int BcmValidateHcdStream(const u8_t *Data, u32_t Length, u32_t *OutRecordCount)
{
    u32_t off = 0u;
    u32_t count = 0u;
    if (Data == 0 || Length == 0u) return 0;
    while (off < Length) {
        u8_t plen;
        if ((Length - off) < 3u) return 0;
        plen = Data[off + 2u];
        if ((Length - off - 3u) < (u32_t)plen) return 0;
        off += 3u + (u32_t)plen;
        count++;
    }
    if (OutRecordCount != 0) *OutRecordCount = count;
    return (count > 0u) ? 1 : 0;
}

#endif /* BCM4356_PROTO_H */
