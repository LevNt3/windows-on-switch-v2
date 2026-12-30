#!/usr/bin/env bash
# Use tiny synthetic WIMs. No disk is supplied, even for rejection cases.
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
