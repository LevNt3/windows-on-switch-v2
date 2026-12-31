# Windows on a USB drive: what works and what is missing

**It cannot work yet.** Our UEFI on this model cannot read a USB drive, so Windows cannot start from one. Checked offline on 2026-12-30. Nothing here was tried on the console.

The path: Hekate and our firmware start from the Switch's SD card, UEFI loads Windows from the USB drive, and Windows keeps using that drive. The SD card stays hidden from Windows.

## Works

| Step | How we know |
|---|---|
| Hekate, `bl31.bin`, `bl33.bin` and a small Windows (WinPE 22621) in memory | Ran on the console |
| Windows' own USB 3 driver starts on this model | Ran on the console: root hub with code 0. No USB device was ever plugged in |
| The normal firmware hides the SD card, and UEFI refuses to write to it | Read from the finished file. Not tested on the console |
| The image check refuses everything but ARM64 builds 22621 and 22631 | Tested with pretend images |
| Unpacking an image onto an NTFS partition from Linux | Tested with WinPE on a file. A full Windows image was not available |
| The install scripts refuse internal disks, card readers and USB sticks, show name and size, and always ask | Tested with pretend disks on Linux. The PowerShell script was not run on a real Windows |
| Windows' USB storage drivers are marked for starting from USB | Read from the registry of WinPE 22621, not from a full Windows |

## Missing, in this order

1. **A fan that runs.** The first start of Windows takes far longer than our 180-second tests. It turned in three WinPE runs on 2026-12-31. How it behaves when the console gets warm is untested.
2. **A real USB device on the port.** The code that switches on its 5 V has never powered one. It needs a yes from the owner.
3. **USB drives in UEFI.** `bl33.bin` for this model has the drivers for USB storage, but none for its USB controller (`XhciDxe`), and nothing tells UEFI that there is one after `UsbPrepare.efi` has started it. This is new firmware code. The older `-D SWITCH_USB=1` is written for the first Switch model, so do not use it here.
4. **The handover.** UEFI has to let go of the controller so that Windows can start it again while it runs from that drive. This can only be tested on the console.
5. **Boot settings (BCD) from Linux.** The Linux script cannot make them. Either run `prepare_win11_23h2_iowa.ps1` on a Windows PC, or we write that part.
6. **Drivers from Linux.** The Linux script installs none, so there would be no touch screen. The Windows script can (`-DriverDir`).
7. **The first setup.** Windows 11 asks for an internet connection there, but Wi-Fi does not work yet at that point. An answer file (`unattend.xml`) has to skip that and create the user.
8. **Wi-Fi itself**, which was the reason for all this: [plan](../drivers-iowa/SwitchWireless/SPEC.md).

## What the user has to supply

- **The drive:** an external USB SSD of 128 GB or more that takes its power from the port, with a USB-C plug or cable. 64 GB is the minimum that Microsoft gives for Windows 11, and 3 GiB of it become the page file. Everything on it is erased. USB sticks are refused: they are slow, and the scripts cannot tell them from a card reader with the Switch's card in it. How much power the port can give is unknown, so a small SSD that needs little is the best choice.
- **Windows:** their own `install.wim` or `install.esd` of Windows 11 ARM64 22H2 or 23H2 (build 22621 or 22631). Newer versions do not run on this processor.
- **NVIDIA's USB firmware for this model**, `tegra210b01_xusb_firmware` (version `0x51`), on the Switch's SD card in `SwitchWOA/Usb/`, next to `UsbPrepare.efi`. A copy on the USB drive is of no use, because USB does not work before it is loaded.
- **For Wi-Fi:** the two Broadcom files named in the [plan](../drivers-iowa/SwitchWireless/SPEC.md).
- **A Windows PC for an hour**, unless we write points 5 and 6 for Linux.
- **A charged battery.** The console does not charge while it powers the drive.
