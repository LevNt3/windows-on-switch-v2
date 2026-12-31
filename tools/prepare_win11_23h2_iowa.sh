#!/usr/bin/env bash
# Prepares a Windows 11 23H2 ARM64 (Build 22631) boot disk (microSD or USB-C SSD)
# from a Linux host for bare-metal Nintendo Switch V2 (Iowa / HAD-001 / T210b01).

set -euo pipefail

DISK=""
IMAGE=""
IMAGE_INDEX=1
ESP_SIZE_MB=512
FIRMWARE_OUT=""
TARGET_MEDIA="usb"
DRY_RUN=0
SETUP_MEDIA=""

usage() {
  cat <<'EOF'
Usage:
  prepare_win11_23h2_iowa.sh --disk <block_dev> --image <install.wim|esd|iso_mount> [options]

Options:
  --disk <dev>           Target block device (e.g., /dev/sdX or /dev/mmcblkX)
  --image <path>         Path to install.wim, install.esd, or mounted ISO directory
  --index <n>            WIM image index (default: 1)
  --esp-size-mb <mb>     FAT32 ESP size in MiB (default: 512)
  --firmware-out <dir>   Optional path to edk2-switch-iowa/out to stage bl31/bl33/hekate ini
  --media <sd|usb>       Target boot medium (default: usb). usb: an external USB SSD or hard disk,
                         sd: a card in a card reader. Internal disks are always refused.
  --setup-media <dir>    For --media sd: the folder media/ from "make_regression.py --setup". The card then starts WinPE
                         on the console, which adds the drivers and the boot settings. No Windows PC needed.
  --dry-run              Check the image and, if given, the firmware and the disk. Writes nothing.
  -h, --help             Show this help message
EOF
}

log() { printf '[iowa-prep] %s\n' "$*"; }
die() { printf '[iowa-prep] ERROR: %s\n' "$*" >&2; exit 1; }

while [[ $# -gt 0 ]]; do
  case "$1" in
    --disk) DISK="${2:-}"; shift 2 ;;
    --image) IMAGE="${2:-}"; shift 2 ;;
    --index) IMAGE_INDEX="${2:-}"; shift 2 ;;
    --esp-size-mb) ESP_SIZE_MB="${2:-}"; shift 2 ;;
    --firmware-out) FIRMWARE_OUT="${2:-}"; shift 2 ;;
    --media) TARGET_MEDIA="${2:-}"; shift 2 ;;
    --setup-media) SETUP_MEDIA="${2:-}"; shift 2 ;;
    --dry-run) DRY_RUN=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) die "Unknown option: $1" ;;
  esac
done

[[ -n "$IMAGE" ]] || { usage; die "--image is required"; }
if [[ "$DRY_RUN" -eq 0 && -z "$DISK" ]]; then
  usage
  die "--disk is required unless --dry-run is specified"
fi
[[ "$IMAGE_INDEX" =~ ^[1-9][0-9]*$ ]] || die "Image index must be a positive integer."
[[ "$ESP_SIZE_MB" =~ ^[1-9][0-9]{0,8}$ ]] || die "ESP size must be a positive integer in MiB."
if [[ "$TARGET_MEDIA" != "sd" && "$TARGET_MEDIA" != "usb" ]]; then
  die "--media must be 'sd' or 'usb'"
fi
if [[ -n "$SETUP_MEDIA" ]]; then
  [[ "$TARGET_MEDIA" == "sd" ]] || die "--setup-media needs --media sd: the console cannot start from USB yet."
  [[ -n "$FIRMWARE_OUT" ]] || die "--setup-media needs --firmware-out: the card must start the console."
  for f in sources/boot.wim EFI/Microsoft/Boot/BCD Boot/boot.sdi; do
    [[ -s "$SETUP_MEDIA/$f" ]] || die "Not a setup folder, $f is missing: $SETUP_MEDIA"
  done
fi

resolve_wim_path() {
  local p="$1"
  [[ -e "$p" ]] || die "Image path not found: $p"
  if [[ -d "$p" ]]; then
    for cand in "$p/sources/install.wim" "$p/sources/install.esd" "$p/install.wim" "$p/install.esd"; do
      if [[ -f "$cand" ]]; then
        printf '%s\n' "$cand"
        return 0
      fi
    done
    die "No install.wim or install.esd found under $p"
  fi
  printf '%s\n' "$p"
}

check_tools() {
  local missing=()
  local required=(wiminfo)
  [[ -z "$DISK" ]] || required+=(lsblk)
  if [[ "$DRY_RUN" -eq 0 ]]; then
    required+=(wimapply partprobe parted mkfs.fat mkfs.ntfs mount umount mountpoint)
  fi
  for cmd in "${required[@]}"; do
    command -v "$cmd" >/dev/null 2>&1 || missing+=("$cmd")
  done
  if [[ ${#missing[@]} -gt 0 ]]; then
    die "Missing required tools: ${missing[*]} (install wimlib-utils, parted, dosfstools, ntfs-3g)"
  fi
}

check_tools
WIM_FILE="$(resolve_wim_path "$IMAGE")"

log "Inspecting Windows image: $WIM_FILE (index $IMAGE_INDEX)"
WIM_INFO="$(LC_ALL=C wiminfo "$WIM_FILE" "$IMAGE_INDEX")" || die "wiminfo failed on $WIM_FILE"

ARCH="$(printf '%s\n' "$WIM_INFO" | awk -F: '/^[[:space:]]*Architecture[[:space:]]*:/ {gsub(/^[[:space:]]+|[[:space:]]+$/,"",$2); print tolower($2); exit}')"
BUILD="$(printf '%s\n' "$WIM_INFO" | awk -F: '/^[[:space:]]*Build[[:space:]]*:/ {gsub(/^[[:space:]]+|[[:space:]]+$/,"",$2); print $2; exit}')"
NAME="$(printf '%s\n' "$WIM_INFO" | awk -F: '/^[[:space:]]*Name[[:space:]]*:/ {gsub(/^[[:space:]]+|[[:space:]]+$/,"",$2); print $2; exit}')"

[[ "$ARCH" == "arm64" ]] || die "Unsupported architecture '$ARCH'. Switch V2 (Iowa) requires ARM64."
[[ "$BUILD" =~ ^[0-9]+$ ]] || die "Unable to parse numeric Build from wiminfo."

log "Edition: ${NAME:-Unknown} | Architecture: $ARCH | Build: $BUILD"

[[ "$BUILD" == 22621 || "$BUILD" == 22631 ]] || die "Unsupported build $BUILD. Use ARM64 build 22621 or 22631."

if [[ -n "$FIRMWARE_OUT" ]]; then
  for f in bl31.bin bl33.bin; do
    [[ -f "$FIRMWARE_OUT/$f" && -r "$FIRMWARE_OUT/$f" && -s "$FIRMWARE_OUT/$f" ]] ||
      die "Missing, empty or unreadable firmware: $FIRMWARE_OUT/$f"
  done
  rc=0
  python3 "$(dirname "$(readlink -f "$0")")/winpe/console/check_sd_protection.py" "$FIRMWARE_OUT/bl33.bin" || rc=$?
  if [[ "$TARGET_MEDIA" == "sd" ]]; then
    # Windows on the card needs the card. Everything else on it is erased here anyway.
    [[ "$rc" -eq 1 ]] || die "Windows cannot start from microSD with this firmware: it hides the card, or could not be read. Build it with -D SWITCH_UNPROTECTED_SD=TRUE."
  else
    [[ "$rc" -eq 0 ]] || die "This firmware is not proven to protect the SD card with your games and saves. Build it without SWITCH_UNPROTECTED_SD."
  fi
fi

# What the disk is, so that it can be compared again right before erasing.
disk_identity() { lsblk -dnr -o NAME,SIZE,TYPE,TRAN,RM,VENDOR,MODEL,SERIAL "$DISK"; }

if [[ -n "$DISK" ]]; then
  DISK="$(realpath -e -- "$DISK")" || die "No such disk."
  IDENTITY="$(disk_identity)" || die "Target is not a block device: $DISK"
  log "Selected disk:"
  lsblk -o NAME,SIZE,TYPE,TRAN,FSTYPE,LABEL,VENDOR,MODEL "$DISK"
  read -r type tran removable < <(lsblk -dn -P -o TYPE,TRAN,RM "$DISK" | sed 's/[A-Z]*="\([^"]*\)"/\1-/g')
  [[ "$type" == disk- ]] || die "Select a whole disk, not a partition."
  if [[ "$TARGET_MEDIA" == "usb" ]]; then
    [[ "$tran" == usb- ]] || die "Not a USB drive (connection: ${tran%-}). Internal disks are never erased."
    # A card reader is a USB drive too, and the card in it may be the one with the games and saves.
    [[ "$removable" == 0- ]] || die "This is a card reader or a USB stick. Use an external USB SSD or hard disk."
  else
    [[ "$tran$removable" == usb-1- || "$(cat "/sys/block/${DISK##*/}/device/type" 2>/dev/null)" == SD ]] ||
      die "Not an SD card (connection: ${tran%-}). Internal disks are never erased."
  fi
  # Include device-mapper descendants, swap and all mount points. Never auto-unmount a live system.
  used="$(lsblk -nr -o TYPE,MOUNTPOINTS "$DISK")" || die "Cannot inspect target mounts."
  ! grep -qvxE '(disk|part) *' <<<"$used" || die "Target is in use. Unmount its filesystems first."
fi

if [[ "$DRY_RUN" -eq 1 ]]; then
  log "Dry run passed. No disk was modified."
  exit 0
fi

[[ "$(id -u)" -eq 0 ]] || die "Root privileges required for partitioning and mounting."

read -r -p "ALL DATA ON $DISK (shown above) WILL BE ERASED. Type 'IOWA' to continue: " ans || true
[[ "$ans" == "IOWA" ]] || die "Aborted by user."
[[ "$(disk_identity)" == "$IDENTITY" ]] || die "$DISK is a different disk now. Nothing was erased."

part_path() {
  local dev="$1" num="$2"
  if [[ "$dev" =~ [0-9]$ ]]; then
    printf '%sp%s\n' "$dev" "$num"
  else
    printf '%s%s\n' "$dev" "$num"
  fi
}

ESP_PART="$(part_path "$DISK" 1)"
WIN_PART="$(part_path "$DISK" 2)"
ESP_END_MIB=$((1 + ESP_SIZE_MB))

log "Partitioning $DISK (${ESP_SIZE_MB} MiB FAT32 for the start files + Windows NTFS)..."
if [[ "$TARGET_MEDIA" == "sd" ]]; then
  # MBR: a modchip has to find its files here too, and may not read GPT. Windows on the Switch Lite starts from MBR.
  parted -s "$DISK" mklabel msdos
  parted -s "$DISK" mkpart primary fat32 1MiB "${ESP_END_MIB}MiB"
  parted -s "$DISK" mkpart primary ntfs "${ESP_END_MIB}MiB" 100%
else
  parted -s "$DISK" mklabel gpt
  parted -s "$DISK" mkpart EFI fat32 1MiB "${ESP_END_MIB}MiB"
  parted -s "$DISK" set 1 esp on
  parted -s "$DISK" mkpart WIN11IOWA ntfs "${ESP_END_MIB}MiB" 100%
fi
partprobe "$DISK"
sleep 1

mkfs.fat -F 32 -n SWITCHESP "$ESP_PART"
mkfs.ntfs -f -L WIN11IOWA "$WIN_PART"

WORK_MNT="$(mktemp -d /tmp/iowa_prep.XXXXXX)"
ESP_MNT="$WORK_MNT/esp"
WIN_MNT="$WORK_MNT/win"
mkdir -p "$ESP_MNT" "$WIN_MNT"

cleanup() {
  set +e
  mountpoint -q "$ESP_MNT" && umount "$ESP_MNT"
  mountpoint -q "$WIN_MNT" && umount "$WIN_MNT"
  rmdir "$ESP_MNT" "$WIN_MNT" "$WORK_MNT" 2>/dev/null || true
}
trap cleanup EXIT

log "Applying $WIM_FILE (index $IMAGE_INDEX) to $WIN_PART..."
# To the partition, not a mounted folder: only this way wimlib keeps permissions, short names and links.
wimapply "$WIM_FILE" "$IMAGE_INDEX" "$WIN_PART"

mount "$ESP_PART" "$ESP_MNT"
mount "$WIN_PART" "$WIN_MNT"

log "Copying Windows UEFI boot manager files to ESP..."
mkdir -p "$ESP_MNT/EFI/BOOT" "$ESP_MNT/EFI/Microsoft/Boot"
BOOTMGFW_SRC="$WIN_MNT/Windows/Boot/EFI/bootmgfw.efi"
[[ -f "$BOOTMGFW_SRC" ]] || die "bootmgfw.efi not found at $BOOTMGFW_SRC"
cp -f "$BOOTMGFW_SRC" "$ESP_MNT/EFI/BOOT/BOOTAA64.EFI"
cp -f "$BOOTMGFW_SRC" "$ESP_MNT/EFI/Microsoft/Boot/bootmgfw.efi"

# Offline registry tuning via hivexregedit when available
SYS_HIVE="$WIN_MNT/Windows/System32/config/SYSTEM"
if command -v hivexregedit >/dev/null 2>&1 && [[ -f "$SYS_HIVE" ]]; then
  log "Patching offline SYSTEM hive (fixed 3 GiB pagefile, VBS/HVCI/Hibernate off)..."
  REG_PATCH="$WORK_MNT/iowa_mem.reg"
  cat >"$REG_PATCH" <<'EOF'
Windows Registry Editor Version 5.00

[ControlSet001\Control\Session Manager\Memory Management]
"PagingFiles"=hex(7):43,00,3a,00,5c,00,70,00,61,00,67,00,65,00,66,00,69,00,\
  6c,00,65,00,2e,00,73,00,79,00,73,00,20,00,33,00,30,00,37,00,32,00,20,00,\
  33,00,30,00,37,00,32,00,00,00,00,00
"ClearPageFileAtShutdown"=dword:00000000

[ControlSet001\Control\Power]
"HibernateEnabled"=dword:00000000

[ControlSet001\Control\DeviceGuard]
"EnableVirtualizationBasedSecurity"=dword:00000000

[ControlSet001\Control\DeviceGuard\Scenarios\HypervisorEnforcedCodeIntegrity]
"Enabled"=dword:00000000
EOF
  hivexregedit --merge "$SYS_HIVE" "$REG_PATCH"
else
  log "WARNING: hivexregedit not installed; relying on first-boot SetupComplete.cmd for memory tuning."
fi

# First-boot script: enforces Memory Compression, Page Combining, powercfg /h off, and fixed 3 GiB pagefile
SCRIPTS_DIR="$WIN_MNT/Windows/Setup/Scripts"
mkdir -p "$SCRIPTS_DIR"
cat >"$SCRIPTS_DIR/Configure-IowaMemory.ps1" <<'EOF'
try {
    powercfg /h off | Out-Null
    Enable-MMAgent -MemoryCompression -PageCombining -ErrorAction SilentlyContinue
    $cs = Get-CimInstance -ClassName Win32_ComputerSystem
    if ($cs.AutomaticManagedPagefile) {
        $cs | Set-CimInstance -Property @{ AutomaticManagedPagefile = $false }
    }
    $pf = Get-CimInstance -ClassName Win32_PageFileSetting -Filter "Name='C:\\pagefile.sys'" -ErrorAction SilentlyContinue
    if ($pf) {
        $pf | Set-CimInstance -Property @{ InitialSize = 3072; MaximumSize = 3072 }
    } else {
        New-CimInstance -ClassName Win32_PageFileSetting -Property @{ Name = 'C:\pagefile.sys'; InitialSize = 3072; MaximumSize = 3072 } | Out-Null
    }
} catch {
}
EOF
cat >"$SCRIPTS_DIR/SetupComplete.cmd" <<'EOF'
@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%SystemRoot%\Setup\Scripts\Configure-IowaMemory.ps1"
EOF

# The first setup asks for the internet, and there is no Wi-Fi yet. Language, keyboard and licence are still asked.
mkdir -p "$WIN_MNT/Windows/Panther"
cat >"$WIN_MNT/Windows/Panther/unattend.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<unattend xmlns="urn:schemas-microsoft-com:unattend">
  <settings pass="oobeSystem">
    <component name="Microsoft-Windows-Shell-Setup" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS" xmlns:wcm="http://schemas.microsoft.com/WMIConfig/2002/State">
      <OOBE>
        <HideOnlineAccountScreens>true</HideOnlineAccountScreens>
        <HideWirelessSetupInOOBE>true</HideWirelessSetupInOOBE>
        <ProtectYourPC>3</ProtectYourPC>
      </OOBE>
      <UserAccounts>
        <LocalAccounts>
          <LocalAccount wcm:action="add">
            <Name>Switch</Name>
            <Group>Administrators</Group>
            <Password><Value></Value><PlainText>true</PlainText></Password>
          </LocalAccount>
        </LocalAccounts>
      </UserAccounts>
    </component>
  </settings>
</unattend>
EOF

# Generate Windows-side BCD finalizer (binary BCD hive creation/signing requires bcdboot/bcdedit)
cat >"$ESP_MNT/apply_bcd_on_windows.cmd" <<'EOF'
@echo off
REM Run this once from an Administrator Windows Command Prompt or WinPE,
REM substituting W: (Windows NTFS volume) and S: (FAT32 ESP volume) as mounted:
set WIN_DRV=%1
set ESP_DRV=%2
if "%WIN_DRV%"=="" set WIN_DRV=W:
if "%ESP_DRV%"=="" set ESP_DRV=S:

bcdboot %WIN_DRV%\Windows /s %ESP_DRV% /f UEFI || exit /b 1
set BCD_STORE=%ESP_DRV%\EFI\Microsoft\Boot\BCD
bcdedit /store %BCD_STORE% /set {default} testsigning on || exit /b 1
bcdedit /store %BCD_STORE% /set {default} nointegritychecks on || exit /b 1
bcdedit /store %BCD_STORE% /set {default} hypervisorlaunchtype off || exit /b 1
bcdedit /store %BCD_STORE% /set {default} debug on || exit /b 1
bcdedit /store %BCD_STORE% /dbgsettings serial debugport:1 baudrate:115200 || exit /b 1
bcdedit /store %BCD_STORE% /set {default} bootmenupolicy legacy || exit /b 1
bcdedit /store %BCD_STORE% /set {default} bootlog yes || exit /b 1
bcdedit /store %BCD_STORE% /set {default} sos on || exit /b 1
bcdedit /store %BCD_STORE% /set {bootmgr} displaybootmenu yes || exit /b 1
bcdedit /store %BCD_STORE% /set {bootmgr} timeout 5 || exit /b 1
echo BCD configured for Nintendo Switch V2 (Iowa) over UART-A.
EOF

if [[ -n "$FIRMWARE_OUT" ]]; then
  log "Staging Switch V2 firmware from $FIRMWARE_OUT..."
  mkdir -p "$ESP_MNT/switchroot/winx-iowa" "$ESP_MNT/bootloader/ini"
  for f in bl31.bin bl33.bin; do
    cp -f "$FIRMWARE_OUT/$f" "$ESP_MNT/switchroot/winx-iowa/$f"
  done
  if [[ -f "$FIRMWARE_OUT/hekate_ipl_iowa.ini" ]]; then
    cp -f "$FIRMWARE_OUT/hekate_ipl_iowa.ini" "$ESP_MNT/bootloader/ini/win11_iowa.ini"
  fi
  if [[ "$TARGET_MEDIA" == "usb" && -f "$FIRMWARE_OUT/UsbPrepare.efi" ]]; then
    mkdir -p "$ESP_MNT/SwitchWOA/Usb"
    cp -f "$FIRMWARE_OUT/UsbPrepare.efi" "$ESP_MNT/SwitchWOA/Usb/UsbPrepare.efi"
    log "NOTE: The console reads switchroot, bootloader and SwitchWOA from its SD card, not from this drive."
    log "      SwitchWOA/Usb there also needs tegra210b01_xusb_firmware."
  fi
fi

if [[ -n "$SETUP_MEDIA" ]]; then
  log "Copying the setup for the console..."
  rm -rf "$ESP_MNT/EFI/Microsoft"
  cp -r "$SETUP_MEDIA"/. "$ESP_MNT/"
  cmp "$SETUP_MEDIA/sources/boot.wim" "$ESP_MNT/sources/boot.wim" || die "The card did not keep the setup correctly."
  echo "Windows card for the Switch V2" | tee "$WIN_MNT/Windows/Panther/iowa-setup.txt" > "$ESP_MNT/iowa-setup.txt"
  log "Writing everything to the card, this can take minutes..."
  sync
  log "Done. Copy the files that your modchip starts (such as payload.bin and the bootloader folder) from your"
  log "present card to this one, then start 'Windows 11 ARM64' in Hekate with the charger connected."
  exit 0
fi

log "Deployment complete."
log "IMPORTANT: Run ESP:/apply_bcd_on_windows.cmd on a Windows/WinPE host to generate & harden the binary BCD store."
