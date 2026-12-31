# The way to an installed Windows

Everything so far ran in WinPE, a small Windows that lives in memory. This is the plan for a real one that stays installed. It never writes to the internal storage (eMMC). Written on 2026-12-31 from the code and public sources. No step marked "console" has been tried.

## Recommendation: first a second microSD card, later a USB SSD

| Way | For | Against | Verdict |
|---|---|---|---|
| **Its own microSD card** | A Switch Lite, which has the same chip, already starts an installed Windows 11 23H2 from microSD, and its driver is in this repository. No NVIDIA firmware needed. The USB port stays free, so the console charges. The card with the games is not in the console at all | Slow at first (12.5 MB/s at most, probably about 5). The user has to swap cards with the console off | **Do this first** |
| **USB SSD** | Fast, much space | Four things have never been tried here: 5 V on the port, a USB device in Windows, USB drives in UEFI, and the handover between them. Needs NVIDIA's firmware file. The console does not charge meanwhile | Second |
| Windows next to the games on one card | No swapping. The Lite does this, with a driver that refuses writes outside the Windows partition | One mistake costs the games and saves. Hard Rule 5 in `AGENTS.md` forbids it | No |
| Everything in memory | Nothing is written | 4 GB is too little for a full Windows, and every restart forgets everything. That is WinPE, which we have | No |
| Over the network | No drive needed | Needs a network driver in UEFI: Wi-Fi has none there, and a USB adapter needs the same missing USB part | No |

## Way A: its own microSD card

The firmware that shows Windows the card lies on that card only. The card with the games keeps the firmware that hides it, so starting with the wrong card does no harm.

| Step | Where | Passed when | Risk |
|---|---|---|---|
| **A1. Driver, firmware and a read-only test image** | Computer. **Done**, see below | They build, and only the microSD slot is visible | None |
| **A2. Read test** with `card.wim` | Console | `SD CARD TEST PASSED`: 32 MB correct | Low: the driver refuses writes. New for this model: the driver itself |
| **A3. The card from Linux, and a setup that finishes it on the console**, so that no Windows PC is needed | Computer. **Written and tested with pretend disks and tools**, see below | The scripts pass | Wrong disk erased: the script refuses internal disks and always asks |
| **A4. Write test**: write a file, restart, compare | Console | The file is the same after a restart | Low: at worst that card has to be prepared again |
| **A5. Install and first start** | Console, 30 to 60 minutes, charger connected | The desktop appears, also after a restart | Heat: the first start takes far longer than our tests. Needs the firmware with the fan (`SWITCH_FAN_DUTY`), which also switches off at 85 °C. That shutdown has never triggered |
| **A6. Faster**: `nvtsdhcFast` (DMA, 48 MHz), later 1.8 V modes like on the Lite | Console | Same tests as A2 and A4 | Wrong data on the card. 1.8 V changes a regulator voltage, so the owner has to agree first |
| **A7. Wi-Fi**: [plan](../drivers-iowa/SwitchWireless/SPEC.md) | Console | The console is online | See there |

**The owner has to decide before A2:** `AGENTS.md` says that firmware which shows the card is never used for a test. A2 and A4 need exactly that, on a card without anything to lose.

### What A1 made

- **Driver:** `drivers-iowa/build_drivers_linux.sh nvtsdhc` builds the Lite's SD driver (from Microsoft's MIT-licensed sample) and signs it. All its functions exist in WinPE 22621.
  - `nvtsdhcReadOnly`: refuses every write. A Lite passed a read test in WinPE with these settings.
  - `nvtsdhc`: the same careful settings (3.3 V, 25 MHz, no DMA), but writes to the whole card. The Lite only ever wrote inside its Windows partition.
  - `nvtsdhcFast`: DMA and 48 MHz. Ran on the first Switch model only.
- **Firmware:** `-D SWITCH_UNPROTECTED_SD=TRUE` now describes the slot for this driver, because Windows' own driver cannot start Windows 11 from it, and as not removable, as on the Lite. The internal storage stays hidden. Without the flag, Windows gets exactly the same hardware table as before.
- **Test image:** `python3 tools/winpe/make_regression.py --card` makes `card.wim` and `iowa-pattern.bin` for the card.

### What A3 made

Windows itself is copied to the card on the computer. What needs Windows tools runs on the console in WinPE 22621, which has them all: adding the drivers (`dism`), trusting their certificate (`reg`), boot settings (`bcdboot`, `bcdedit`). Only for a card without games and saves:

```bash
python3 tools/winpe/make_regression.py --setup     # setup.wim, and media/ with the WinPE start files
sudo tools/prepare_win11_23h2_iowa.sh --disk /dev/sdX --image install.wim --media sd \
    --firmware-out <folder with bl31.bin, bl33.bin and the Hekate entry> --setup-media <folder of the image>/media
```

- The card gets an MBR partition table, because a modchip may not read GPT.
- On the console, `setup.cmd` ends with `SETUP PASSED` and switches off, or with `SETUP FAILED`. It can run again.
- It adds the drivers for the card, touch, battery, fan, I2C and GPIO. Joy-Cons, sound, Bluetooth and Wi-Fi come later.
- An answer file (`unattend.xml`) skips the internet question of the first setup and creates the user `Switch` without a password. Windows still asks for language, keyboard and the licence.
- **Not tested:** the real `dism`, `bcdboot` and `bcdedit` with a full Windows image (none was available), and the start of Windows from an MBR card on this model. `prepare_win11_23h2_iowa.ps1` still makes a GPT card and does not know this setup.

## Way B: USB SSD

Hekate and our firmware start from the SD card, UEFI loads Windows from the SSD, and Windows keeps using it. The SD card stays hidden.

### What there is and what is missing

| Part | State |
|---|---|
| **USB controller** | This chip has only NVIDIA's XUSB (xHCI). The older EHCI controller of the first model does not exist here, so `-D SWITCH_USB=1` is of no use. `UsbPrepare.efi` starts XUSB, and Windows' own driver then starts it with code 0 |
| **Its firmware** | `tegra210b01_xusb_firmware`, version `0x51`, by NVIDIA. `linux-firmware` has the file for the first model with a licence to pass it on, but **not this one**. So it cannot be in the repository: the user takes it from their own Switchroot Linux ([how](../edk2-switch-iowa/NintendoSwitchPkg/docs/hdh001-home/PORTING.md#usb-c-host-on-hdh-001)) |
| **USB drives in UEFI** | Built but never run: `-D SWITCH_USB_DRIVES=TRUE` adds `XhciDxe` and tells UEFI about the controller after `UsbPrepare.efi` has started it (`IowaUsbDrives.h`). On the first model exactly these parts of EDK2 found USB sticks |
| **Power on the port** | The code exists but has never powered a device. How much current the port can give is unknown. It is switched once per boot: plugging in later does not work |
| **Dock or powered hub** | Does not work: if the port already gets power, our code leaves it alone. Charging and using USB together needs the USB-C chip to swap roles. That exists for the first model only |
| **Handover to Windows** | `XhciDxe` stops the controller when Windows takes over, and the 5 V stays on. Untested |
| **After the start of Windows** | Windows brings all drivers: `USBXHCI`, `USBHUB3`, `USBSTOR`, `UASPSTOR`. In WinPE they are marked for starting from USB. Nobody answers the controller's messages, which the first model did not need at USB 2 speed. For USB 3 the Lite has a driver, `TegraXusb`, not tested there either |

Code that we may use:

| Project | Licence | What it has |
|---|---|---|
| EDK2 | BSD-2-Clause-Patent | `XhciDxe`, USB hubs, storage. Already in our tree. Needs [a patch](../edk2-switch-iowa/NintendoSwitchPkg/patches/edk2/0001-XhciDxe-write-combined-DMA-buffers.patch), which is applied in ours |
| Linux | GPL-2.0 | Complete XUSB driver. Support for this chip was sent to the kernel in July 2025 but is not in its main branch |
| Switchroot Linux, Hekate | GPL-2.0 | The same for this console. Our start-up code follows them |
| FreeBSD | BSD-2-Clause | XUSB driver for the first model's chip |
| NVIDIA's EDK2 | BSD-2-Clause-Patent | UEFI drivers for newer Tegra chips, useful for reading |
| U-Boot, coreboot | GPL-2.0 | Nothing for us: both only drive the older EHCI controller |

### Steps

| Step | Where | Passed when | Risk |
|---|---|---|---|
| **B1.** Register the controller in UEFI and add `XhciDxe`, off by default | Computer | **Done.** It builds, the wait for drives passes `tools/test_usb_drives.c`, and both firmware files pass `check_sd_protection.py`. Without the flag only the boot manager is compiled anew, without a change in what it does | None |
| **B2.** A USB stick in WinPE | Console | Windows shows the stick | 5 V on the port for the first time. The owner has to agree |
| **B3.** The stick in UEFI | Console | The screen shows `USB in UEFI: 1 devices, 1 drives` and the boot menu shows the stick | UEFI may hang: hold POWER |
| **B4.** WinPE from the stick | Console | It starts and still sees the stick | As B3 |
| **B5.** Windows on the SSD | Console | As A5 | As A5, and the battery empties: no charging meanwhile |

## Both ways

- **Windows:** only builds 22621 and 22631. The scripts refuse all others.

## What the user has to supply

- **Windows:** their own `install.wim` or `install.esd` of Windows 11 ARM64 22H2 or 23H2, and the ARM64 WinPE files that the tests already use.
- **Way A:** a microSD card without anything important on it, better 128 GB than 64 GB (64 GB is Microsoft's minimum), class A2 if possible. Everything on it is erased. It also needs the files that the modchip starts, copied from the present card.
- **Way B:** an external SSD of 128 GB or more that takes its power from the port and needs little of it, with a USB-C plug. The scripts refuse USB sticks and card readers. And NVIDIA's firmware file in `SwitchWOA/Usb/` on the SD card, next to `UsbPrepare.efi`.
- **For Wi-Fi:** the two Broadcom files named in the [plan](../drivers-iowa/SwitchWireless/SPEC.md).
