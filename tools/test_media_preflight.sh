#!/usr/bin/env bash
# Use tiny synthetic WIMs and pretend disks: an empty file, a fake lsblk that describes it, and fake erasing tools.
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/empty"
check_image() {
  local build=$1 arch=$2 expected=$3 result
  shift 3
  local image="$tmp/$build-$arch.wim"
  if [[ ! -f "$image" ]]; then
    wimcapture "$tmp/empty" "$image" Iowa --image-property="WINDOWS/ARCH=$arch" \
      --image-property="WINDOWS/VERSION/BUILD=$build" >/dev/null
  fi
  if result=$(./prepare_win11_23h2_iowa.sh --dry-run --image "$image" "$@" 2>&1); then
    [[ "$expected" == "Dry run passed" ]] || exit 1
  else
    [[ "$expected" != "Dry run passed" ]] || exit 1
  fi
  [[ "$result" == *"$expected"* ]] || { echo "$result" >&2; exit 1; }
}
check_image 22631 12 "Dry run passed"
check_image 22621 12 "Dry run passed"
check_image 22631 9 "Unsupported architecture"
check_image 22632 12 "Unsupported build"
check_image 26100 12 "Unsupported build"
check_image 22631 12 "firmware:" --firmware-out "$tmp/empty"
# The firmware must protect the SD card, except for Windows on that card, which is erased for it.
for name in protected SDM1 write; do
  mkdir "$tmp/$name"
  echo x > "$tmp/$name/bl31.bin"
  python3 -c 'import sys; sys.path.insert(0, "winpe/console"); from test_sd_protection import pretend_firmware
sys.stdout.buffer.write(pretend_firmware(*sys.argv[1:]))' "${name/protected/none}" > "$tmp/$name/bl33.bin"
done
mkdir "$tmp/unknown"
echo x | tee "$tmp/unknown/bl31.bin" > "$tmp/unknown/bl33.bin"
check_image 22631 12 "Dry run passed" --firmware-out "$tmp/protected"
check_image 22631 12 "not proven to protect" --firmware-out "$tmp/SDM1"
check_image 22631 12 "not proven to protect" --firmware-out "$tmp/write"
check_image 22631 12 "not proven to protect" --firmware-out "$tmp/unknown"
check_image 22631 12 "Dry run passed" --media sd --firmware-out "$tmp/SDM1"
check_image 22631 12 "cannot start from microSD" --media sd --firmware-out "$tmp/protected"
check_image 22631 12 "cannot start from microSD" --media sd --firmware-out "$tmp/unknown"

# Disks. Every program that could touch one is replaced, and the "disk" is an empty file.
mkdir "$tmp/fake"
: > "$tmp/sdx"
for tool in parted partprobe mkfs.fat mkfs.ntfs wimapply mount umount mountpoint; do
  printf '#!/bin/sh\necho "%s $*" >> "%s/erased"\nexit 1\n' "$tool" "$tmp" > "$tmp/fake/$tool"
done
printf '#!/bin/sh\necho "${FAKE_UID:-0}"\n' > "$tmp/fake/id"
cat > "$tmp/fake/lsblk" <<'EOF'
#!/bin/bash
# FAKE is "type tran rm", FAKE_USE the devices below it, FAKE_SWAP a second model name for later calls.
read -r type tran rm <<<"$FAKE"
[[ "$tran" != none ]] || tran=""
case "$*" in
  "-dn -P -o TYPE,TRAN,RM "*) echo "TYPE=\"$type\" TRAN=\"$tran\" RM=\"$rm\"" ;;
  "-nr -o TYPE,MOUNTPOINTS "*) printf "$type \n${FAKE_USE:-part }\n" ;;
  "-dnr -o NAME,"*)
    model=Pretend
    [[ ! -e "$0.called" ]] || model=${FAKE_SWAP:-Pretend}
    : > "$0.called"
    echo "sdx 931.5G $type $tran $rm $model" ;;
  "-o NAME,SIZE,"*) echo "sdx 931.5G Pretend SSD" ;;
  *) echo "unexpected: $*" >&2; exit 1 ;;
esac
EOF
printf '#!/bin/sh\n[ "$1" = /sys/block/sdx/device/type ] && echo "$FAKE_CARD" || exec /usr/bin/cat "$@"\n' > "$tmp/fake/cat"
chmod +x "$tmp"/fake/*

check_disk() {  # <type tran rm> <answer> <expected text> <erased: yes or no> [options]
  local result erased=no
  rm -f "$tmp/erased" "$tmp/fake/lsblk.called"
  result=$(FAKE=$1 PATH="$tmp/fake:$PATH" ./prepare_win11_23h2_iowa.sh --disk "$tmp/sdx" --image "$tmp/22631-12.wim" "${@:5}" 2>&1 <<<"$2") || true
  [[ ! -e "$tmp/erased" ]] || erased=yes
  [[ "$result" == *"$3"* && "$result" == *"931.5G Pretend SSD"* && "$erased" == "$4" ]] ||
    { echo "disk '$1' answer '$2' ${*:5}: erased=$erased, expected $4 and '$3'"; echo "$result"; exit 1; } >&2
}
check_disk "disk usb 0" IOWA "Partitioning" yes
check_disk "disk usb 0" iowa "Aborted" no
check_disk "disk usb 0" "" "Aborted" no
check_disk "disk usb 0" IOWA "Dry run passed" no --dry-run
for internal in nvme sata ata mmc none; do
  check_disk "disk $internal 0" IOWA "Not a USB drive" no
  check_disk "disk $internal 1" IOWA "Not a USB drive" no
  check_disk "disk $internal 0" IOWA "Not an SD card" no --media sd
  check_disk "disk $internal 1" IOWA "Not an SD card" no --media sd
done
check_disk "disk usb 1" IOWA "card reader or a USB stick" no
check_disk "disk usb 1" IOWA "Partitioning" yes --media sd
check_disk "disk usb 0" IOWA "Not an SD card" no --media sd
FAKE_CARD=SD check_disk "disk mmc 0" IOWA "Partitioning" yes --media sd
FAKE_CARD=MMC check_disk "disk mmc 0" IOWA "Not an SD card" no --media sd
check_disk "part usb 0" IOWA "whole disk" no
FAKE_USE="part /" check_disk "disk usb 0" IOWA "in use" no
FAKE_USE="part \ncrypt " check_disk "disk usb 0" IOWA "in use" no
FAKE_SWAP=Other check_disk "disk usb 0" IOWA "different disk" no
FAKE_UID=1000 check_disk "disk usb 0" IOWA "Root privileges" no
! grep -n -- --force prepare_win11_23h2_iowa.sh || exit 1

# The whole way for a microSD card with the setup for the console: real partitions in a file, folders instead of file systems.
fake() { cat > "$tmp/fake/$1"; chmod +x "$tmp/fake/$1"; }
parted=$(PATH="$PATH:/usr/sbin:/sbin" command -v parted) wimapply=$(command -v wimapply)
truncate -s 2G "$tmp/sdx"
mkdir -p "$tmp"/{part1,part2,media/{Boot,sources,EFI/BOOT,EFI/Microsoft/Boot},windows/Windows/Boot/EFI}
for name in media/Boot/boot.sdi media/sources/boot.wim media/EFI/BOOT/bootaa64.efi media/EFI/Microsoft/Boot/BCD windows/Windows/Boot/EFI/bootmgfw.efi; do
  echo "$name" > "$tmp/$name"
done
wimcapture "$tmp/windows" "$tmp/windows.wim" Iowa --image-property="WINDOWS/ARCH=12" --image-property="WINDOWS/VERSION/BUILD=22631" >/dev/null
fake parted <<<"#!/bin/sh
exec '$parted' \"\$@\""
fake wimapply <<<"#!/bin/sh
exec '$wimapply' \"\$1\" \"\$2\" '$tmp/part2'"
fake mount <<<"#!/bin/sh
rmdir \"\$2\" && ln -s '$tmp/part'\"\${1#$tmp/sdx}\" \"\$2\""
fake umount <<<'#!/bin/sh
rm "$1" && mkdir "$1"'
fake mountpoint <<<'#!/bin/sh
[ -L "$2" ]'
for tool in partprobe mkfs.fat mkfs.ntfs sync; do fake $tool <<<'#!/bin/sh'; done
card() { FAKE="disk usb 1" PATH="$tmp/fake:$PATH" ./prepare_win11_23h2_iowa.sh --disk "$tmp/sdx" --image "$tmp/windows.wim" "$@" 2>&1 <<<IOWA; }
rm -f "$tmp/fake/lsblk.called"
result=$(card --media sd --firmware-out "$tmp/SDM1" --setup-media "$tmp/media") || { echo "$result"; exit 1; } >&2
[[ "$result" == *"payload.bin"* ]]
layout=$("$parted" -sm "$tmp/sdx" unit MiB print)
[[ "$layout" == *:msdos:* && "$layout" == *"1:1.00MiB:513MiB:"* && "$layout" == *"2:513MiB:2048MiB:"* ]] || { echo "$layout"; exit 1; } >&2
cmp "$tmp/SDM1/bl33.bin" "$tmp/part1/switchroot/winx-iowa/bl33.bin"
cmp "$tmp/media/EFI/Microsoft/Boot/BCD" "$tmp/part1/EFI/Microsoft/Boot/BCD"
cmp "$tmp/media/sources/boot.wim" "$tmp/part1/sources/boot.wim"
cmp "$tmp/part1/iowa-setup.txt" "$tmp/part2/Windows/Panther/iowa-setup.txt"
python3 -c 'import sys, xml.dom.minidom; xml.dom.minidom.parse(sys.argv[1])' "$tmp/part2/Windows/Panther/unattend.xml"
rm "$tmp/media/Boot/boot.sdi"
for wrong in "--media sd --setup-media $tmp/media --firmware-out $tmp/SDM1" "--media sd --setup-media $tmp/media" "--setup-media $tmp/media --firmware-out $tmp/protected"; do
  if result=$(card --dry-run $wrong); then echo "accepted: $wrong" >&2; exit 1; fi
  [[ "$result" == *setup* ]]
done
