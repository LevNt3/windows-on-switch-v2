// gcc -std=gnu11 -fshort-wchar -Wall -Wextra -Werror -Wno-unused-parameter -DEFIAPI= -DNO_MSABI_VA_FUNCS -DMDEPKG_NDEBUG -DSWITCH_SOC_T210B01 -Iedk2-switch-iowa/edk2/MdePkg/Include/X64 -Iedk2-switch-iowa/edk2/MdePkg/Include -Iedk2-switch-iowa/edk2/EmbeddedPkg/Include -Iedk2-switch-iowa/edk2/ArmPkg/Include -Iedk2-switch-iowa/NintendoSwitchPkg/Include tools/test_rtc.c -o /tmp/test_rtc && /tmp/test_rtc
// SPDX-License-Identifier: GPL-2.0-only
// Runs the firmware's clock (-D SWITCH_RTC=1) on a made-up power chip: the right time, and never a change to the chip's clock.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#undef NULL
#include "../edk2-switch-iowa/NintendoSwitchPkg/Library/Max77620RealTimeClockLib/Max77620RealTimeClockLib.c"

static UINT8 chip[16];
static UINT64 counter;
static int pmic, runtime, fail_at, transfers;
static EFI_BOOT_SERVICES services;
EFI_BOOT_SERVICES *gBS = &services;
BOOLEAN EfiAtRuntime (VOID) { return (BOOLEAN) runtime; }
UINT64 GetPerformanceCounter (VOID) { return counter; }
UINTN MicroSecondDelay (UINTN Us) { counter += Us * 192 / 10; return Us; }
UINTN ArmGenericTimerGetTimerFreq (VOID) { return 19200000; }
static EFI_STATUS Locate (EFI_GUID *Guid, VOID *Registration, VOID **Interface) { return pmic ? EFI_SUCCESS : EFI_NOT_FOUND; }
static int answers (UINT32 Bus, UINT32 Address) {
  assert (Bus == I2C_5 && Address == RTC_I2C_ADDR && !runtime); // Windows owns the bus later
  return ++transfers != fail_at;
}
UINT32 i2c_send_byte (UINT32 Bus, UINT32 Address, UINT32 Register, UINT8 Value) {
  assert (Register == RTC_UPDATE0_REG && Value == RTC_READ_UPDATE); // the only write that is allowed
  return (UINT32) answers (Bus, Address);
}
int i2c_recv_buf_small (UINT8 *Buffer, UINT32 Size, UINT32 Bus, UINT32 Address, UINT32 Register) {
  assert (Size == 1 && Register < sizeof chip);
  if (!answers (Bus, Address)) return 0;
  *Buffer = chip[Register];
  return 1;
}
UINT8 i2c_recv_byte (UINT32 Bus, UINT32 Address, UINT32 Register) { assert (!"hides a failed read"); return 0; }

static void fresh (void) {
  mSynced = mHwValid = mFallbackSet = FALSE;
  mSyncTries = 0;
  runtime = fail_at = transfers = 0;
  pmic = 1;
}
static void set (int Year, int Month, int Day, int Hour, int Minute, int Second) {
  chip[RTC_CONTROL_REG] = RTC_BIN_FORMAT | RTC_24H;
  chip[RTC_SEC_REG] = (UINT8) Second; chip[RTC_MIN_REG] = (UINT8) Minute; chip[RTC_HOUR_REG] = (UINT8) Hour;
  chip[RTC_DAY_REG] = (UINT8) Day; chip[RTC_MONTH_REG] = (UINT8) Month; chip[RTC_YEAR_REG] = (UINT8) (Year - 2000);
}
static long long get (void) { // seconds since 1970, by the C library
  EFI_TIME t;
  assert (LibGetTime (&t, NULL) == EFI_SUCCESS && t.TimeZone == 0);
  struct tm tm = { .tm_year = t.Year - 1900, .tm_mon = t.Month - 1, .tm_mday = t.Day, .tm_hour = t.Hour, .tm_min = t.Minute, .tm_sec = t.Second };
  return timegm (&tm);
}

int main (void) {
  const long long base = 1798761599; // 2026-12-31 23:59:59
  UINT8 before[sizeof chip];
  services.LocateProtocol = Locate;
  // The chip's time, also across midnight and the year, and later in Windows without another transfer.
  fresh (); set (2026, 12, 31, 23, 59, 59);
  assert (get () == base);
  counter += 19200000ULL * 2;
  runtime = 1;
  assert (get () == base + 2);
  counter += 19200000ULL * 86400 * 400;
  assert (get () == base + 2 + 86400LL * 400);
  // 12 hour format, and a leap day.
  fresh (); set (2028, 2, 29, 12 | RTC_HOUR_PM_MASK, 30, 0); chip[RTC_CONTROL_REG] = RTC_BIN_FORMAT;
  assert (get () == 1835440200);
  // Setting the time never reaches the chip, and still works for the software clock.
  fresh (); set (2026, 12, 31, 23, 59, 59); memcpy (before, chip, sizeof chip);
  EFI_TIME t = { .Year = 2030, .Month = 1, .Day = 1 };
  assert (LibSetTime (&t) == EFI_SUCCESS && get () == 1893456000 && !memcmp (before, chip, sizeof chip));
  // The power chip's driver comes later: first the build date, then the real time.
  fresh (); pmic = 0;
  long long build = BuildDateEpochSeconds ();
  long long first = get ();
  assert (first >= build && first < build + 2 && !transfers);
  pmic = 1;
  assert (get () == base);
  // A failed transfer, any of them, or an impossible date: the build date.
  for (int i = 1; i <= 8; i++) { fresh (); fail_at = i; first = get (); assert (first >= build && first < build + 2); }
  assert (transfers == 8);
  static const int wrong[][2] = { { RTC_MONTH_REG, 13 }, { RTC_MONTH_REG, 0 }, { RTC_DAY_REG, 0 }, { RTC_HOUR_REG, 24 }, { RTC_MIN_REG, 60 }, { RTC_SEC_REG, 60 }, { RTC_YEAR_REG, 19 } };
  for (unsigned i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
    fresh (); set (2026, 12, 31, 23, 59, 59); chip[wrong[i][0]] = (UINT8) wrong[i][1];
    first = get ();
    assert (first >= build && first < build + 2);
  }
  puts ("firmware clock: PASS");
  return 0;
}
