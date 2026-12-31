/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Polled I2C transfers, shared with the test tool tools/winpe/sensor-log.h and tools/test_drivers.c.
 * The includer defines TEGRA_I2C_CONTROLLER with a Regs member.
 */
#ifndef TEGRA_I2C_XFER_H
#define TEGRA_I2C_XFER_H

#include "TegraI2cHw.h"

#define TEGRA_I2C_MAX_FIFO_CHUNK        32u
#define TEGRA_I2C_POLL_TIMEOUT_US       50000u

static __forceinline ULONG RegRead(PTEGRA_I2C_CONTROLLER Ctl, ULONG Off)
{
    return READ_REGISTER_ULONG((PULONG)(Ctl->Regs + Off));
}

static __forceinline VOID RegWrite(PTEGRA_I2C_CONTROLLER Ctl, ULONG Off, ULONG Val)
{
    WRITE_REGISTER_ULONG((PULONG)(Ctl->Regs + Off), Val);
}

static BOOLEAN TegraI2cWaitConfigLoad(PTEGRA_I2C_CONTROLLER Ctl)
{
    ULONG i;
    RegWrite(Ctl, TEGRA_I2C_CONFIG_LOAD,
             I2C_CONFIG_LOAD_RESERVED_BIT5 | I2C_CONFIG_LOAD_TIMEOUT | I2C_CONFIG_LOAD_MSTR);
    for (i = 0; i < 100; ++i) {
        if ((RegRead(Ctl, TEGRA_I2C_CONFIG_LOAD) & I2C_CONFIG_LOAD_MSTR) == 0) {
            return TRUE;
        }
        KeStallExecutionProcessor(1);
    }
    return FALSE;
}

static VOID TegraI2cFlushFifos(PTEGRA_I2C_CONTROLLER Ctl)
{
    ULONG i;
    RegWrite(Ctl, TEGRA_I2C_FIFO_CONTROL, I2C_FIFO_CTRL_RX_FLUSH | I2C_FIFO_CTRL_TX_FLUSH);
    for (i = 0; i < 100; ++i) {
        if ((RegRead(Ctl, TEGRA_I2C_FIFO_CONTROL) & (I2C_FIFO_CTRL_RX_FLUSH | I2C_FIFO_CTRL_TX_FLUSH)) == 0) {
            break;
        }
        KeStallExecutionProcessor(1);
    }
}

static VOID TegraI2cBusClear(PTEGRA_I2C_CONTROLLER Ctl)
{
    ULONG i;
    RegWrite(Ctl, TEGRA_I2C_BUS_CLEAR_CONFIG,
             I2C_BUS_CLEAR_SCLK_THRESH(9) | I2C_BUS_CLEAR_TERMINATE | I2C_BUS_CLEAR_ENABLE);
    (VOID)TegraI2cWaitConfigLoad(Ctl);
    for (i = 0; i < 50; ++i) {
        if (RegRead(Ctl, TEGRA_I2C_INT_STATUS) & I2C_INT_BUS_CLEAR_DONE) {
            break;
        }
        KeStallExecutionProcessor(25);
    }
    (VOID)RegRead(Ctl, TEGRA_I2C_BUS_CLEAR_STATUS);
    RegWrite(Ctl, TEGRA_I2C_INT_STATUS, I2C_INT_BUS_CLEAR_DONE);
}

/* The TX FIFO holds 8 words, less than the headers plus a full chunk. */
static BOOLEAN TegraI2cPushWord(PTEGRA_I2C_CONTROLLER Ctl, ULONG Word, ULONG *ElapsedUs)
{
    while (((RegRead(Ctl, TEGRA_I2C_FIFO_STATUS) >> I2C_FIFO_STAT_TX_EMPTY_SHIFT) & I2C_FIFO_STAT_TX_EMPTY_MASK) == 0) {
        if ((RegRead(Ctl, TEGRA_I2C_INT_STATUS) & I2C_INT_ERR_MASK) || *ElapsedUs >= TEGRA_I2C_POLL_TIMEOUT_US) {
            return FALSE;
        }
        KeStallExecutionProcessor(5);
        *ElapsedUs += 5;
    }
    RegWrite(Ctl, TEGRA_I2C_TX_FIFO, Word);
    return TRUE;
}

static BOOLEAN TegraI2cPushHeader(PTEGRA_I2C_CONTROLLER Ctl, ULONG Len, ULONG Header2, ULONG *ElapsedUs)
{
    return TegraI2cPushWord(Ctl, I2C_PKT_HDR0_PROTO_I2C, ElapsedUs) &&
           TegraI2cPushWord(Ctl, Len - 1u, ElapsedUs) &&
           TegraI2cPushWord(Ctl, Header2, ElapsedUs);
}

/* The caller makes sure that only one transfer runs at a time. */
static NTSTATUS TegraI2cPacketTransfer(
    PTEGRA_I2C_CONTROLLER Ctl,
    USHORT                Addr7Bit,
    const UCHAR          *TxBuf,
    ULONG                 TxLen,
    UCHAR                *RxBuf,
    ULONG                 RxLen,
    SIZE_T               *BytesTransferred)
{
    ULONG elapsedUs = 0;
    ULONG intStat = 0;
    ULONG word;
    ULONG offset;
    BOOLEAN sent = TRUE;

    *BytesTransferred = 0;
    if ((TxLen > TEGRA_I2C_MAX_FIFO_CHUNK) || (RxLen > TEGRA_I2C_MAX_FIFO_CHUNK) ||
        (TxLen == 0 && RxLen == 0)) {
        return STATUS_INVALID_PARAMETER;
    }

    RegWrite(Ctl, TEGRA_I2C_INT_STATUS, RegRead(Ctl, TEGRA_I2C_INT_STATUS));
    RegWrite(Ctl, TEGRA_I2C_CMD_ADDR0, ((ULONG)(Addr7Bit & 0x7Fu) << 1) | (RxLen > 0 ? 1u : 0u));
    RegWrite(Ctl, TEGRA_I2C_CNFG, I2C_CNFG_DEBOUNCE_4T | I2C_CNFG_NEW_MASTER_FSM);
    TegraI2cFlushFifos(Ctl);
    (VOID)TegraI2cWaitConfigLoad(Ctl);

    RegWrite(Ctl, TEGRA_I2C_CNFG,
             I2C_CNFG_DEBOUNCE_4T | I2C_CNFG_NEW_MASTER_FSM | I2C_CNFG_PACKET_MODE_GO);

    if (TxLen > 0) {
        sent = TegraI2cPushHeader(Ctl, TxLen,
                 TegraI2cBuildHeader2(Addr7Bit, 0, (RxLen > 0) ? 1 : 0, (RxLen == 0) ? 1 : 0), &elapsedUs);

        for (offset = 0; sent && offset < TxLen; offset += sizeof(ULONG)) {
            ULONG chunk = min((ULONG)sizeof(ULONG), TxLen - offset);
            word = 0;
            RtlCopyMemory(&word, TxBuf + offset, chunk);
            sent = TegraI2cPushWord(Ctl, word, &elapsedUs);
        }
        *BytesTransferred += TxLen;
    }

    if (sent && RxLen > 0) {
        ULONG remaining = RxLen;
        offset = 0;

        (VOID)TegraI2cPushHeader(Ctl, RxLen, TegraI2cBuildHeader2(Addr7Bit, 1, 0, 1), &elapsedUs);

        while (remaining > 0 && elapsedUs < TEGRA_I2C_POLL_TIMEOUT_US) {
            intStat = RegRead(Ctl, TEGRA_I2C_INT_STATUS);
            if (intStat & I2C_INT_ERR_MASK) {
                break;
            }
            if ((RegRead(Ctl, TEGRA_I2C_FIFO_STATUS) & I2C_FIFO_STAT_RX_CNT_MASK) != 0) {
                ULONG chunk = min((ULONG)sizeof(ULONG), remaining);
                word = RegRead(Ctl, TEGRA_I2C_RX_FIFO);
                RtlCopyMemory(RxBuf + offset, &word, chunk);
                offset += chunk;
                remaining -= chunk;
                *BytesTransferred += chunk;
                continue;
            }
            KeStallExecutionProcessor(5);
            elapsedUs += 5;
        }
    }

    while (elapsedUs < TEGRA_I2C_POLL_TIMEOUT_US) {
        intStat = RegRead(Ctl, TEGRA_I2C_INT_STATUS);
        if (intStat & (I2C_INT_ALL_PACKETS_COMPLETE | I2C_INT_PACKET_COMPLETE | I2C_INT_ERR_MASK)) {
            break;
        }
        KeStallExecutionProcessor(5);
        elapsedUs += 5;
    }

    /* The stop signal needs up to two clock periods more. Cut short, the next transfer fails. */
    KeStallExecutionProcessor(20);
    RegWrite(Ctl, TEGRA_I2C_CNFG, I2C_CNFG_DEBOUNCE_4T | I2C_CNFG_NEW_MASTER_FSM);
    RegWrite(Ctl, TEGRA_I2C_INT_STATUS, intStat);

    if (intStat & I2C_INT_NO_ACK) {
        TegraI2cFlushFifos(Ctl);
        return STATUS_NO_SUCH_DEVICE;
    }
    if ((intStat & I2C_INT_ERR_MASK) || (elapsedUs >= TEGRA_I2C_POLL_TIMEOUT_US)) {
        TegraI2cBusClear(Ctl);
        TegraI2cFlushFifos(Ctl);
        return STATUS_IO_DEVICE_ERROR;
    }

    return STATUS_SUCCESS;
}

#endif /* TEGRA_I2C_XFER_H */
