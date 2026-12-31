/* SPDX-License-Identifier: GPL-2.0-only */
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

/* Bits of the GpioIo connection of BTH0, in the order of its pin list */
#define BT_PIN_POWER                    0x01u   /* PH4, high = on */
#define BT_PIN_SLEEP                    0x02u   /* PH3, low = awake */

/* Supplied by the driver, or by tools/test_drivers.c. BtSetPins sets both pins and returns 0 on failure. */
int BtSetPins(void *Ctx, u8_t Pins);
void BtWaitMs(void *Ctx, u32_t Ms);

/* Restarts the chip, so that it runs its ROM firmware at BCM_BT_BAUD_ROM. */
static __inline int BtPowerOn(void *Ctx)
{
    if (!BtSetPins(Ctx, 0)) return 0;
    BtWaitMs(Ctx, 20u);
    if (!BtSetPins(Ctx, BT_PIN_POWER)) return 0;
    BtWaitMs(Ctx, 150u);
    return 1;
}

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

/* Collects H4 packets from the UART byte stream. Data is the HCI packet without the leading type byte. */
#define BCM_ACL_MAX_BYTES               (4u + 1021u)
typedef struct _BCM_H4_RX {
    u32_t Len;                      /* bytes in Data */
    u8_t  Type;                     /* 0 = waiting for a type byte */
    u8_t  Data[BCM_ACL_MAX_BYTES];
} BCM_H4_RX;

/* Returns 1 when Type and Data hold a whole packet; set Type to 0 before the next call. */
static __inline int BcmH4Feed(BCM_H4_RX *Rx, u8_t Byte)
{
    u32_t header, total;
    if (Rx->Type == 0u) {
        if (Byte == BCM_H4_EVT_PKT || Byte == BCM_H4_ACL_PKT) Rx->Type = Byte;
        Rx->Len = 0u;
        return 0;
    }
    Rx->Data[Rx->Len++] = Byte;
    header = (Rx->Type == BCM_H4_EVT_PKT) ? 2u : 4u;
    if (Rx->Len < header) return 0;
    total = header + ((Rx->Type == BCM_H4_EVT_PKT) ? Rx->Data[1] : (u32_t)(Rx->Data[2] | (Rx->Data[3] << 8)));
    if (total > BCM_ACL_MAX_BYTES) {
        Rx->Type = 0u;              /* lost sync */
        return 0;
    }
    return Rx->Len == total;
}

/* 1 if Data is the Command Complete event of Opcode with status 0 */
static __inline int BcmIsCommandOk(const BCM_H4_RX *Rx, u16_t Opcode)
{
    return Rx->Type == BCM_H4_EVT_PKT && Rx->Len >= 6u && Rx->Data[0] == HCI_EVT_COMMAND_COMPLETE &&
           Rx->Data[3] == (u8_t)Opcode && Rx->Data[4] == (u8_t)(Opcode >> 8) && Rx->Data[5] == 0u;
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
