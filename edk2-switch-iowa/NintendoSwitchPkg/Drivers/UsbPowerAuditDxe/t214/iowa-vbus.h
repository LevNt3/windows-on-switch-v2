/* SPDX-License-Identifier: GPL-2.0-only
 * USB-C port power on the V2. Pins from Switchroot's "Nintendo Switch (2019)" device tree:
 * PX3 enables the 5.3 V rail, PK5 enables VCONN, and the BM92T36 switches both onto the port.
 * The BQ24193 runs in boost mode meanwhile, or it would charge the battery from this rail. */
#define IOWA_PINMUX       0x70003000U
#define IOWA_PX           0x50CU
#define IOWA_PK           0x208U
#define IOWA_BM_FAULT     3U
#define IOWA_BM_SWITCHED  (BIT15 | BIT3) /* a source switch is closed */
#define IOWA_BM_PARTNER   (BM_INSERT | BM_SRC_MODE | BM_VSAFE | IOWA_BM_FAULT)
#define IOWA_BQ_INPUT     0xC4U          /* external VBUS present */
#define IOWA_BQ_BOOST_BAD BIT6

STATIC BOOLEAN IowaBmSet (UINT8 Reg, UINT16 Mask, UINT16 Value)
{
  UINT32 S;
  UINT16 Old, New;
  if (!R288Read16 (Reg, &Old, &S)) return FALSE;
  if ((Old & Mask) == Value) return TRUE;
  return R288Write16 (Reg, (UINT16)((Old & ~Mask) | Value), &S) &&
         R288Read16 (Reg, &New, &S) && (New & Mask) == Value;
}

STATIC BOOLEAN IowaBqSet (UINT8 Reg, UINT8 Mask, UINT8 Value)
{
  UINT32 S;
  UINT8 Old, New;
  if (!R288Read8 (BQ_ADDR, Reg, &Old, &S)) return FALSE;
  if ((Old & Mask) == Value) return TRUE;
  return R288Write8 (BQ_ADDR, Reg, (UINT8)((Old & ~Mask) | Value), &S) &&
         R288Read8 (BQ_ADDR, Reg, &New, &S) && (New & Mask) == Value;
}

STATIC VOID IowaPortRails (BOOLEAN On)
{
  if (On) {
    Rm (GPIO_BASE, IOWA_PX + GPIO_OUT, 0, BIT3);
    Us (10000);
    Rm (GPIO_BASE, IOWA_PK + GPIO_OUT, 0, BIT5);
  } else {
    Rm (GPIO_BASE, IOWA_PK + GPIO_OUT, BIT5, 0);
    Rm (GPIO_BASE, IOWA_PX + GPIO_OUT, BIT3, 0);
  }
}

// Wait for three equal answers in a row: a device without power (Powered FALSE), or our own power on the port.
STATIC BOOLEAN IowaPortWait (BOOLEAN Powered)
{
  UINT16 S1, S2, Want = BM_INSERT | BM_SRC_MODE | (Powered ? BM_VSAFE : 0);
  UINT32 S;
  for (UINTN I = 0, Same = 0; I < 15; I++) {
    if (!R288Read16 (BM_STATUS1, &S1, &S) || !R288Read16 (BM_STATUS2, &S2, &S)) return FALSE;
    if (S1 & IOWA_BM_FAULT) return FALSE;
    Same = ((S1 & IOWA_BM_PARTNER) == Want && (S2 & BM_OTG_INSERT) &&
            (!Powered || (S1 & IOWA_BM_SWITCHED))) ? Same + 1 : 0;
    if (Same == 3) return TRUE;
    Us (100000);
  }
  return FALSE;
}

STATIC CONST CHAR16 *IowaPortPowerOn (VOID)
{
  UINT32 S;
  UINT16 Type, Rev, Config, S1;
  UINT8 Bq, Input, Fault;
  CONST CHAR16 *Result = L"off: no device asks for power";
  if (!R288Read16 (BM_FW_TYPE, &Type, &S) || !R288Read16 (BM_FW_REV, &Rev, &S) ||
      !R288Read16 (BM_CONFIG1, &Config, &S) || !R288Read8 (BQ_ADDR, BQ_REVISION, &Bq, &S))
    return L"off: USB-C or charger chip does not answer";
  if (Type != 0x0603 || Rev <= 0x0644 || Bq != 0x2F) return L"off: unknown USB-C or charger chip";

  // Outputs low before the pads drive them.
  IowaPortRails (FALSE);
  Rm (GPIO_BASE, IOWA_PX + GPIO_OE, 0, BIT3);
  Rm (GPIO_BASE, IOWA_PX + GPIO_CNF, 0, BIT3);
  Rm (GPIO_BASE, IOWA_PK + GPIO_OE, 0, BIT5);
  Rm (GPIO_BASE, IOWA_PK + GPIO_CNF, 0, BIT5);
  Wr (IOWA_PINMUX, 0x228, BIT2);     /* rsvd0, pull-down */
  Wr (IOWA_PINMUX, 0x268, BIT2 | 1); /* rsvd1, pull-down */

  // The charger keeps its mode over a reset: undo boost left by an earlier boot.
  if (!IowaBqSet (BQ_PWR_ON, BQ_CHARGE_MODE_MASK, BQ_CHARGE_MODE)) return L"off: charger mode failed";
  if (!R288Read16 (BM_STATUS1, &S1, &S) || !R288Read8 (BQ_ADDR, BQ_SYS_STAT, &Input, &S))
    return L"off: port state unknown";
  Print (L"USB-C chip %04x/%04x config %04x status %04x, charger %02x\r\n", Type, Rev, Config, S1, Input);
  if ((Input & IOWA_BQ_INPUT) || (S1 & (BM_INSERT | BM_SRC_MODE)) == BM_INSERT)
    return L"off: the port already has power";

  if (!IowaBmSet (BM_VENDOR_CONFIG, BM_OCP_DISABLE, 0)) return L"off: over-current protection failed";
  // A device is only detected once the source switches may close.
  if (IowaBmSet (BM_CONFIG1, BM_SPDSRC_MASK, 0) && IowaPortWait (FALSE)) {
    Result = L"off: the 5 V supply failed";
    // Nobody serves the charger watchdog, and its timeout would end boost mode.
    if (R288Read8 (BQ_ADDR, BQ_SYS_STAT, &Input, &S) && !(Input & IOWA_BQ_INPUT) &&
        IowaBqSet (BQ_TERM_TIMER, BQ_WATCHDOG_MASK, 0) &&
        IowaBqSet (BQ_PWR_ON, BQ_CHARGE_MODE_MASK | BIT0, BQ_VBUS_MODE | BIT0)) {
      IowaPortRails (TRUE);
      // The first fault read returns old faults.
      if (IowaPortWait (TRUE) && R288Read8 (BQ_ADDR, BQ_FAULT, &Fault, &S) &&
          R288Read8 (BQ_ADDR, BQ_FAULT, &Fault, &S) && !(Fault & IOWA_BQ_BOOST_BAD))
        return L"on";
    }
  }
  // Open the switches first, then boost, then the rails.
  if (!IowaBmSet (BM_CONFIG1, BM_SPDSRC_MASK, Config & BM_SPDSRC_MASK)) Result = L"off: USB-C chip not restored";
  if (!IowaBqSet (BQ_PWR_ON, BQ_CHARGE_MODE_MASK, BQ_CHARGE_MODE)) Result = L"off: charging NOT restored";
  IowaPortRails (FALSE);
  return Result;
}

// The port state is set once per boot. Unplugging or plugging in later needs a Windows driver.
STATIC VOID IowaPortPower (VOID)
{
  volatile UINT32 *B = (volatile UINT32 *)BASE_ADDR;
  CONST CHAR16 *Result = L"off: I2C1 failed";
  // The I2C library waits forever on a gated controller.
  if (!(Rd (CAR_BASE, 0x10) & BIT12) || (Rd (CAR_BASE, 0x04) & BIT12)) {
    Print (L"USB port power off: I2C1 has no clock\r\n");
    return;
  }
  R288SaveI2cController (B);
  i2c_init (I2C_1);
  B[CNFG] |= 0x400U;
  if (R288LoadI2cConfig ()) Result = IowaPortPowerOn ();
  R288RestoreI2cController ();
  Print (L"USB port power %s\r\n", Result);
}
