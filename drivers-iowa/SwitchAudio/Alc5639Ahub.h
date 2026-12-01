/* SPDX-License-Identifier: MIT */
#ifndef ALC5639_AHUB_H
#define ALC5639_AHUB_H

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

/* Physical MMIO Addresses (Iowa T210b01) */
#define TEGRA_AHUB_PHYS_BASE            0x702D0000u
#define TEGRA_AHUB_SIZE                 0x00002000u
#define TEGRA_ADMA_PHYS_BASE            0x702E2000u
#define TEGRA_ADMA_SIZE                 0x00001000u

/* CAR & PMC Clock-Gate Check Registers (read-only safety preflight) */
#define TEGRA_CAR_PHYS                  0x60006000u
#define CAR_RST_DEVICES_L               0x004u
#define CAR_CLK_OUT_ENB_L               0x010u
#define CAR_CLK_OUT_ENB_Y               0x298u
#define CAR_RST_DEVICES_Y               0x2A4u
#define CAR_RST_DEVICES_V               0x358u
#define CAR_CLK_OUT_ENB_V               0x360u
#define CAR_L_I2S0_BIT                  (1u << 30)
#define CAR_V_D_AUDIO_BIT               (1u << 10)
#define CAR_Y_APE_BIT                   (1u << 6)

#define TEGRA_PMC_PHYS                  0x7000E400u
#define PMC_PWRGATE_STATUS              0x038u
#define PMC_PG_AUD_BIT                  (1u << 27)

/* AHUB / ADMAIF1 / XBAR / I2S1 Offsets (from TEGRA_AHUB_PHYS_BASE) */
#define AHUB_ADMAIF_TX1_ENABLE          0x0300u
#define AHUB_ADMAIF_TX1_STATUS          0x030Cu
#define AHUB_ADMAIF_TX1_INT_STATUS      0x0310u
#define AHUB_ADMAIF_TX1_ACIF_CTRL       0x0320u
#define AHUB_ADMAIF_GLOBAL_ENABLE       0x0700u
#define AHUB_XBAR_I2S1_RX_MUX           0x0840u
#define AHUB_I2S1_RX_ENABLE             0x1000u
#define AHUB_I2S1_RX_STATUS             0x100Cu
#define AHUB_I2S1_ENABLE                0x1080u
#define AHUB_I2S1_STATUS                0x108Cu
#define AHUB_I2S1_CTRL                  0x10A0u

/* ADMA Channel 0 Offsets (from TEGRA_ADMA_PHYS_BASE) */
#define ADMA_CH0_CMD                    0x000u
#define ADMA_CH0_STATUS                 0x00Cu
#define ADMA_CH0_CTRL                   0x024u
#define ADMA_CH0_CONFIG                 0x028u
#define ADMA_CH0_FIFO_CTRL              0x02Cu
#define ADMA_CH0_LOWER_SRC              0x034u
#define ADMA_CH0_LOWER_TRG              0x03Cu
#define ADMA_CH0_TC                     0x044u
#define ADMA_CH0_XFER_STATUS            0x054u
#define ADMA_GLOBAL_CMD                 0xC00u

#define ADMA_CTRL_TX1_CONT              ((1u << 28) | (4u << 12) | (2u << 8) | (1u << 1))
#define ADMA_CONFIG_PERIODS(p)          ((((u32_t)(p) - 1u) << 28) | (5u << 20) | 1u)
#define ADMA_FIFO_TX3                   (3u << 8)

/* PCM Format: 48 kHz, 16-bit, Stereo */
#define IOWA_AUDIO_SAMPLE_RATE          48000u
#define IOWA_AUDIO_CHANNELS             2u
#define IOWA_AUDIO_BITS                 16u
#define IOWA_AUDIO_FRAME_BYTES          ((IOWA_AUDIO_CHANNELS * IOWA_AUDIO_BITS) / 8u)
#define IOWA_AUDIO_PERIODS              8u
#define IOWA_AUDIO_ALIGN                64u

/* Realtek ALC5639 Codec (I2C1 0x1C, 16-bit Big-Endian Registers) */
#define ALC5639_I2C_ADDR                0x1Cu
#define ALC5639_REG_RESET               0x00u
#define ALC5639_REG_SPK_VOL             0x01u
#define ALC5639_REG_HP_VOL              0x02u
#define ALC5639_REG_HPO_MIXER           0x45u
#define ALC5639_REG_VENDOR_ID1          0xFEu
#define ALC5639_REG_VENDOR_ID2          0xFFu

#define ALC5639_VENDOR_ID1_EXPECTED     0x10ECu
#define ALC5639_VENDOR_ID2_EXPECTED     0x6231u
#define ALC5639_SPK_VOL_18DB            0x1414u
#define ALC5639_HP_VOL_24DB             0x1818u
#define ALC5639_VOL_MUTE                0x8080u
#define ALC5639_HPO_M_HPVOL_HM          (1u << 13)

/* Jack Detect GPIO PV6 = port V (21) * 8 + 6 = 174, LDO1_EN PZ4 = port Z (25) * 8 + 4 = 204 */
#define IOWA_GPIO_HP_DET_PV6            174u
#define IOWA_GPIO_CODEC_LDO1_PZ4        204u
#define IOWA_GPIO_PV_IN_OFFSET          0x534u
#define IOWA_GPIO_PV6_BIT               (1u << 6)

static __inline void Alc5639EncodeBe16(u8_t Reg, u16_t Val, u8_t Out[3])
{
    Out[0] = Reg;
    Out[1] = (u8_t)(Val >> 8);
    Out[2] = (u8_t)(Val & 0xFFu);
}

static __inline u16_t Alc5639DecodeBe16(const u8_t In[2])
{
    return (u16_t)(((u16_t)In[0] << 8) | In[1]);
}

static __inline u32_t AdmaCalcPeriodBytes(u32_t TotalBufBytes)
{
    u32_t per = TotalBufBytes / IOWA_AUDIO_PERIODS;
    per &= ~(IOWA_AUDIO_ALIGN - 1u);
    return (per < 1024u) ? 1024u : per;
}

#endif /* ALC5639_AHUB_H */
