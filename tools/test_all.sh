#!/usr/bin/env bash
# Run every check that needs no console, side by side, in one to two minutes. Exit code 0: nothing failed.
# A check whose tools or files are missing here is SKIPPED, which is not a pass. The dry run tests the last commit.
set -uo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."
kit=${IOWA_WDK:-$HOME/.cache/iowa-wdk}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
names=()

check() {  # <name> <file or program that it needs, or -> <command...>
    local name=$1 need=$2
    shift 2
    names+=("$name")
    if [ "$need" != - ] && [ ! -e "$need" ] && ! command -v "$need" >/dev/null; then
        echo "$need is missing" >"$tmp/$name.log"
        echo skip >"$tmp/$name.exit"
        return
    fi
    (nice "$@" >"$tmp/$name.log" 2>&1; echo $? >"$tmp/$name.exit") &
}

for file in $(grep -l '^// gcc ' tools/test_*.c); do  # their first line is the command
    check "$(basename "$file" .c)" gcc bash -c "$(sed -n "1{s|^// ||;s|/tmp/|$tmp/|g;p}" "$file")"
done
check rails_only gcc bash -c "gcc -DIOWA_RAIL_TEST -std=gnu11 -fshort-wchar -Wall -Wextra -Werror -Itools/host-wdk tools/test_uart_driver.c -o $tmp/rails && $tmp/rails"
check audio_record gcc bash -c "$(sed -n "1{s|^// gcc|gcc -DIOWA_AUDIO_TEST|;s|/tmp/|$tmp/record_|g;p}" tools/test_audio_driver.c)"
check driver_headers gcc gcc -std=c11 -Wall -Wextra -Werror -Idrivers-iowa -fsyntax-only drivers-iowa/*/*Hw.h drivers-iowa/*/Max17050Regs.h \
    drivers-iowa/*/Ftm4Protocol.h drivers-iowa/*/FanControl.h drivers-iowa/*/JoyConNwcp.h drivers-iowa/*/Bcm4356Proto.h drivers-iowa/*/Alc5639Ahub.h
check usb_clocks edk2-switch-iowa/edk2/MdePkg/Include tools/test_usb_clocks.sh
check wifi_protocol gcc bash -c "cd edk2-switch-iowa/NintendoSwitchPkg/WindowsDrivers/t214/Hoag/drivers/SwitchWifi && for t in tests/*.c; do
    gcc -std=c11 -Wall -Wextra -Werror core/*.c \$t -o $tmp/wifi_test && $tmp/wifi_test || exit 1; done"
check power_button gcc bash -c "cd edk2-switch-iowa/NintendoSwitchPkg/WindowsDrivers/t214/Hoag/drivers/SwitchPowerButton && for t in tests/*.c; do
    gcc -std=c11 -Wall -Wextra -Werror \$t -o $tmp/power_test && $tmp/power_test || exit 1; done"
check rotated_blt edk2-switch-iowa/edk2/MdePkg/Include tools/test_rotated_blt.sh
check joycon_pads edk2-switch-iowa/edk2/MdePkg/Include tools/test_joycon_pads.sh
check media_preflight wimcapture tools/test_media_preflight.sh
check media_disk "${PWSH:-pwsh}" "${PWSH:-pwsh}" -NoProfile -File tools/test_media_disk.ps1
check check_log - python3 tools/winpe/check_log.py --self-check
check sd_protection - python3 tools/winpe/console/test_sd_protection.py
check console_scripts - python3 tools/winpe/console/test_mock.py
check dry_run "$kit/wdk" python3 tools/winpe/test_dry_run.py
wait

failed=0 skipped=0
for name in "${names[@]}"; do
    case $(cat "$tmp/$name.exit" 2>/dev/null) in
        0) echo "ok      $name" ;;
        skip) echo "SKIPPED $name: $(cat "$tmp/$name.log")"; skipped=$((skipped + 1)) ;;
        *) echo "FAILED  $name"; tail -n 30 "$tmp/$name.log" | sed 's/^/        /'; failed=$((failed + 1)) ;;
    esac
done
echo "${#names[@]} checks, $failed failed, $skipped skipped"
[ $failed = 0 ]
