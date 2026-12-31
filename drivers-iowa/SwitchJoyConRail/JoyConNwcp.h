/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef JOYCON_NWCP_H
#define JOYCON_NWCP_H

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

#define NWCP_BAUD_INITIAL               1000000u
#define NWCP_BAUD_HIGHSPEED             3000000u
#define NWCP_CRC8_POLY                  0x8Du

#define NWCP_CMD_WIRED                  0x91u
#define NWCP_CMD_HID                    0x92u
#define NWCP_CMD_REPLY                  0x94u
#define NWCP_CMD_HANDSHAKE              0xA5u

#define NWCP_SUBCMD_GET_INFO            0x01u
#define NWCP_SUBCMD_HID_CONN            0x10u
#define NWCP_SUBCMD_HID_DISC            0x11u
#define NWCP_SUBCMD_SET_HIDRATE         0x12u
#define NWCP_SUBCMD_SET_BRATE           0x20u

#define NWCP_HID_OUT_RPT                0x01u
#define NWCP_HID_IN_SUBCMD              0x21u
#define NWCP_HID_IN_STANDARD            0x30u
#define NWCP_SUBCMD_SPI_READ            0x10u

#define NWCP_SPI_ADDR_FACTORY_CAL       0x603Du
#define NWCP_SPI_ADDR_USER_CAL_MAGIC    0x8010u

#define NWCP_SIDE_LEFT                  0x01u
#define NWCP_SIDE_RIGHT                 0x02u

/* Output pins of a rail, in the order of the GpioIo entries in _CRS */
#define JC_PIN_RAIL                     0       /* PCC3 (left) or PK3 (right): 5 V to this Joy-Con */
#define JC_PIN_REGULATOR                1       /* PA5: 5 V for both rails and the fan */
#define JC_PINS                         2

/* Sets one pin, returns 0 on failure. The driver asks TegraGpio, tools/test_drivers.c a simulated chip. */
int JcSetPin(void *Ctx, int Pin, int High);

/* Switches the 5 V of one rail. Never switches the regulator off: that would stop the fan. */
static __inline int JcRailPower(void *Ctx, int On)
{
    if (On && JcSetPin(Ctx, JC_PIN_REGULATOR, 1) && JcSetPin(Ctx, JC_PIN_RAIL, 1)) return 1;
    return JcSetPin(Ctx, JC_PIN_RAIL, 0) && !On;
}

/* Windows HID Gamepad Report */
#define NWCP_GAMEPAD_REPORT_ID          0x01u
#define NWCP_BTN_LEFT_MASK              0xFF2900u
#define NWCP_BTN_RIGHT_MASK             0x0056FFu

#pragma pack(push, 1)
typedef struct _NWCP_WIRED_HDR {
    u8_t  Magic[3];     /* TX: 19 01 03, RX: 19 81 03 */
    u16_t TotalSize;
    u8_t  Cmd;
    u8_t  SubCmd;
    u16_t PayloadSize;
    u8_t  Status;
    u8_t  PayloadCrc;
    u8_t  HdrCrc;
} NWCP_WIRED_HDR;

typedef struct _NWCP_CALIB_AXIS {
    u16_t Center;
    u16_t MinDelta;
    u16_t MaxDelta;
} NWCP_CALIB_AXIS;

typedef struct _NWCP_GAMEPAD_REPORT {
    u8_t  ReportId;
    u16_t Buttons;
    u8_t  HatSwitch;    /* 0 = center, 1..8 = N..NW */
    s16_t LeftX;
    s16_t LeftY;
    s16_t RightX;
    s16_t RightY;
} NWCP_GAMEPAD_REPORT;
#pragma pack(pop)

static __inline u8_t NwcpCrc8(const u8_t *Data, u32_t Len)
{
    u32_t i;
    u8_t b;
    u8_t crc = 0u;
    for (i = 0; i < Len; ++i) {
        crc ^= Data[i];
        for (b = 0; b < 8u; ++b) {
            if (crc & 0x80u) crc = (u8_t)((crc << 1) ^ NWCP_CRC8_POLY);
            else crc <<= 1;
        }
    }
    return crc;
}

static __inline u16_t NwcpBuildPacket(
    u8_t       *OutBuf,
    u8_t        Cmd,
    u8_t        SubCmd,
    const u8_t *Payload,
    u16_t       PayloadLen)
{
    NWCP_WIRED_HDR *hdr = (NWCP_WIRED_HDR *)OutBuf;
    u16_t i;

    hdr->Magic[0]    = 0x19u;
    hdr->Magic[1]    = 0x01u;
    hdr->Magic[2]    = 0x03u;
    hdr->TotalSize   = (u16_t)(7u + PayloadLen);
    hdr->Cmd         = Cmd;
    hdr->SubCmd      = SubCmd;
    hdr->PayloadSize = PayloadLen;
    hdr->Status      = 0u;
    hdr->PayloadCrc  = (PayloadLen > 0u && Payload != 0) ? NwcpCrc8(Payload, PayloadLen) : 0u;
    hdr->HdrCrc      = NwcpCrc8(&hdr->Cmd, 6u);

    for (i = 0; i < PayloadLen; ++i) {
        OutBuf[sizeof(NWCP_WIRED_HDR) + i] = Payload[i];
    }
    return (u16_t)(sizeof(NWCP_WIRED_HDR) + PayloadLen);
}

/* Length of the answer to a packet, measured on the console. A read for exactly this much ends with the last byte.
 * A longer one ends only when a Windows timer runs out, up to 15.6 ms later. */
static __inline u32_t NwcpReplyLength(const u8_t *Tx)
{
    if (Tx[5] == NWCP_CMD_HID) return 61u;
    return Tx[5] == NWCP_CMD_WIRED && Tx[6] == NWCP_SUBCMD_GET_INFO ? 20u : 12u;
}

/* Payload of a received packet, or 0 if the packet is damaged, incomplete or has less than MinPayload bytes. */
static __inline const u8_t *NwcpGetPayload(const u8_t *Rx, u32_t RxLen, u32_t MinPayload)
{
    const NWCP_WIRED_HDR *hdr = (const NWCP_WIRED_HDR *)Rx;
    if (RxLen < sizeof(*hdr) || Rx[0] != 0x19u || Rx[1] != 0x81u || Rx[2] != 0x03u) return 0;
    if (hdr->HdrCrc != NwcpCrc8(&hdr->Cmd, 6u) || hdr->PayloadSize < MinPayload) return 0;
    if (RxLen - sizeof(*hdr) < hdr->PayloadSize) return 0;
    if (hdr->PayloadCrc != NwcpCrc8(Rx + sizeof(*hdr), hdr->PayloadSize)) return 0;
    return Rx + sizeof(*hdr);
}

/* Supplied by the driver, or by tools/test_drivers.c as a simulated Joy-Con. JcExchange sends a packet and
 * returns the length of the answer (0 = none). */
u32_t JcExchange(void *Ctx, const u8_t *Tx, u32_t TxLen, u8_t *Rx, u32_t RxSize);
int JcSetBaud(void *Ctx, u32_t Baud);

static __inline int JcCommand(void *Ctx, u8_t SubCmd, const u8_t *Payload, u16_t PayloadLen, u8_t Rx[64], u32_t MinReply)
{
    u8_t tx[32];
    u16_t len = NwcpBuildPacket(tx, NWCP_CMD_WIRED, SubCmd, Payload, PayloadLen);
    u32_t got = JcExchange(Ctx, tx, len, Rx, 64u);
    return NwcpGetPayload(Rx, got, MinReply) != 0 && Rx[5] == NWCP_CMD_REPLY && Rx[6] == SubCmd;
}

/* Connects to the Joy-Con with the same packets as the console, then talks to it at Baud.
 * Returns NWCP_SIDE_LEFT or NWCP_SIDE_RIGHT, or 0. */
static __inline u8_t JcHandshake(void *Ctx, u32_t Baud)
{
    static const u8_t hello[12] = {
        0x19u, 0x01u, 0x03u, 0x07u, 0x00u, NWCP_CMD_HANDSHAKE, 0x02u, 0x01u, 0x7Eu, 0x00u, 0x00u, 0x00u };
    static const u8_t rate[8] = { 0xC0u, 0xC6u, 0x2Du }; /* NWCP_BAUD_HIGHSPEED; the other 5 bytes are zero */
    static const u8_t hidRate[4] = { 15u };              /* ms */
    u8_t rx[64], side, tries = 10;

    if (!JcSetBaud(Ctx, NWCP_BAUD_INITIAL)) return 0;
    if (JcExchange(Ctx, hello, sizeof(hello), rx, sizeof(rx)) < sizeof(NWCP_WIRED_HDR)) return 0;
    if (rx[0] != 0x19u || rx[1] != 0x81u || rx[5] != NWCP_CMD_HANDSHAKE) return 0;

    if (!JcCommand(Ctx, NWCP_SUBCMD_GET_INFO, 0, 0, rx, 1)) return 0;
    side = rx[sizeof(NWCP_WIRED_HDR)];
    if (side != NWCP_SIDE_LEFT && side != NWCP_SIDE_RIGHT) return 0;

    if (Baud == NWCP_BAUD_HIGHSPEED) {
        if (!JcCommand(Ctx, NWCP_SUBCMD_SET_BRATE, rate, sizeof(rate), rx, 0)) return 0;
        if (!JcSetBaud(Ctx, Baud)) return 0;
    }
    /* Hekate repeats this up to 10 times too: the Joy-Con can miss the first packets at the new speed. */
    while (!JcCommand(Ctx, NWCP_SUBCMD_HID_DISC, 0, 0, rx, 0)) if (--tries == 0) return 0;
    if (!JcCommand(Ctx, NWCP_SUBCMD_HID_CONN, 0, 0, rx, 0)) return 0;
    if (!JcCommand(Ctx, NWCP_SUBCMD_SET_HIDRATE, hidRate, sizeof(hidRate), rx, 0)) return 0;
    return side;
}

static __inline s16_t NwcpNormalizeAxis(u16_t Raw12, const NWCP_CALIB_AXIS *Cal, int Invert)
{
    s32_t centered = (s32_t)Raw12 - (s32_t)Cal->Center;
    s32_t span = (centered >= 0) ? (s32_t)Cal->MaxDelta : (s32_t)Cal->MinDelta;
    s32_t scaled;

    if (span < 100) span = 1200;
    scaled = (centered * 32767) / span;
    if (Invert) scaled = -scaled;
    if (scaled > 32767) scaled = 32767;
    if (scaled < -32767) scaled = -32767;
    return (s16_t)scaled;
}

static __inline void NwcpUnpackStick12(const u8_t Data[3], u16_t *OutX, u16_t *OutY)
{
    *OutX = (u16_t)(Data[0] | ((Data[1] & 0x0Fu) << 8));
    *OutY = (u16_t)((Data[1] >> 4) | ((u16_t)Data[2] << 4));
}

/* Windows Standard Gamepad HID Descriptor: 16 buttons + D-Pad hat + 4x 16-bit axes */
static const u8_t gIowaGamepadHidDescriptor[] = {
    0x05, 0x01,       /* Usage Page (Generic Desktop) */
    0x09, 0x05,       /* Usage (Game Pad) */
    0xA1, 0x01,       /* Collection (Application) */
    0x85, NWCP_GAMEPAD_REPORT_ID,
    0x05, 0x09,       /*   Usage Page (Button) */
    0x19, 0x01,       /*   Usage Min (1) */
    0x29, 0x10,       /*   Usage Max (16) */
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x10, 0x81, 0x02,
    0x05, 0x01,       /*   Usage Page (Generic Desktop) */
    0x09, 0x39,       /*   Usage (Hat switch) */
    0x15, 0x01, 0x25, 0x08, 0x35, 0x00, 0x46, 0x3B, 0x01,
    0x65, 0x14, 0x75, 0x08, 0x95, 0x01, 0x81, 0x42,
    0x65, 0x00,
    0x09, 0x30,       /*   X */
    0x09, 0x31,       /*   Y */
    0x09, 0x32,       /*   Z (Right X) */
    0x09, 0x35,       /*   Rz (Right Y) */
    0x16, 0x01, 0x80, /*   Logical Min (-32767) */
    0x26, 0xFF, 0x7F, /*   Logical Max (+32767) */
    0x75, 0x10, 0x95, 0x04, 0x81, 0x02,
    0xC0
};

#endif /* JOYCON_NWCP_H */
