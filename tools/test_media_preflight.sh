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
