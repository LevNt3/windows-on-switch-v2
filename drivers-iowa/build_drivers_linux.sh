#!/usr/bin/env bash
# Build and test-sign the ARM64 drivers on Linux with Zig (its built-in clang and lld).
#   build_drivers_linux.sh [driver...]      default: all of them, except the test tools IowaCrashLog and IowaSensorLog,
#                                           and three drivers of the Switch Lite: switchwifi (SwitchWireless/SPEC.md),
#                                           switchpwrbtn, the power button (README.md)
#                                           and nvtsdhc, the SD card (tools/WINDOWS_INSTALL.md), also as nvtsdhcReadOnly and nvtsdhcFast
# IOWA_WDK holds the unpacked NuGet packages (Microsoft licence, never commit them):
#   wdk/ = Microsoft.Windows.WDK.ARM64 10.0.26100.*   sdk/ = Microsoft.Windows.SDK.CPP 10.0.26100.*
# The same commit always gives the same files. DriverVer is the date and number of the last commit in this folder,
# 1.0.<number>.0, so Windows takes the newer of two builds. Uncommitted changes: the time now, 1.0.<number>.<minute + 1>.
# ZIG is the zig program (the "ziglang" pip package has it). Signing needs osslsigncode and openssl.
set -euo pipefail
cd "$(dirname "$0")"
wdk=${IOWA_WDK:-$HOME/.cache/iowa-wdk}
zig=${ZIG:-$(command -v zig || echo "$wdk/tools/cc/ziglang/zig")}
sign=$(command -v osslsigncode || echo "$wdk/tools/usr/bin/osslsigncode")
inc=$wdk/wdk/c/Include/10.0.26100.0 lib=$wdk/wdk/c/Lib/10.0.26100.0/km/ARM64
shared=$wdk/sdk/c/Include/10.0.26100.0/shared
for need in "$zig" "$sign" "$inc/km/ntddk.h" "$lib/ntoskrnl.lib" "$shared/ntdef.h"; do
    [ -e "$need" ] || { echo "missing: $need" >&2; exit 1; }
done

# The headers include each other with the wrong case, so give clang a case-insensitive view.
overlay=obj/linux/overlay.json   # not in $wdk: two checkouts may use that folder at once
mkdir -p obj/linux
python3 -I - "$overlay" "$wdk/wdk/c/Include" "$wdk/sdk/c/Include" <<'PY'
import json, os, sys
def tree(path):
    return [{"name": e.name, "type": "directory", "contents": tree(e.path)} if e.is_dir()
            else {"name": e.name, "type": "file", "external-contents": e.path} for e in os.scandir(path)]
json.dump({"version": 0, "case-sensitive": "false",
           "roots": [{"name": p, "type": "directory", "contents": tree(p)} for p in sys.argv[2:]]}, open(sys.argv[1], "w"))
PY

# The version is counted from the history, so a shallow clone would make drivers that Windows takes for older ones.
[ "$(git rev-parse --is-shallow-repository 2>/dev/null)" != true ] || { echo "shallow clone: run git fetch --unshallow" >&2; exit 1; }
version=
export SOURCE_DATE_EPOCH=$(git log -1 --format=%ct -- . 2>/dev/null || true)   # make_cat.py uses it too
if [ -z "$SOURCE_DATE_EPOCH" ]; then
    SOURCE_DATE_EPOCH=$(date +%s)
    echo "no git history here: every driver keeps the DriverVer of its .inf" >&2
else
    minute=0
    if [ -n "$(git status --porcelain -- .)" ]; then
        SOURCE_DATE_EPOCH=$(date +%s)
        minute=$((SOURCE_DATE_EPOCH / 60 % 1440 + 1))
    fi
    version=$(date -u -d "@$SOURCE_DATE_EPOCH" +%m/%d/%Y),1.0.$(git rev-list --count HEAD -- .).$minute
fi

cert=$wdk/cert
if [ ! -e "$cert/test.key" ]; then
    mkdir -p "$cert"
    (umask 077; openssl req -x509 -newkey rsa:2048 -sha256 -nodes -days 3650 -subj /CN=SwitchIowaTestSign \
        -addext extendedKeyUsage=codeSigning -keyout "$cert/test.key" -out "$cert/test.crt" 2>/dev/null)
fi

[ $# -gt 0 ] || set -- TegraI2cSpb TegraGpio SwitchTouchFtm4 SwitchBattery SwitchFan TegraUartSerCx SwitchJoyConRail SwitchBtHci SwitchWifiNet SwitchAudio
for package; do
    name=$package
    case $package in SwitchFanWinPE|TegraUartSerCxWinPE|SwitchJoyConRailWinPE|SwitchAudioWinPE) name=${package%WinPE} ;; nvtsdhcReadOnly|nvtsdhcFast) name=nvtsdhc ;; esac
    hoag=../edk2-switch-iowa/NintendoSwitchPkg/WindowsDrivers/t214/Hoag
    src=$name/$name.c minor=15 entry=FxDriverEntry flags=() libs=() inf= more=()
    case $name in
        SwitchFan) ;;
        TegraI2cSpb) libs=("$lib/spb/1.0/spbcxstubs.lib") ;;
        TegraGpio) libs=("$lib/msgpioclxstub.lib") ;;
        SwitchTouchFtm4 | SwitchJoyConRail) libs=("$lib/vhfkm.lib" "$lib/libcntpr.lib") ;;
        SwitchBattery) libs=("$lib/battc.lib") ;;
        TegraUartSerCx) flags=("/imsvc$inc/km/sercx/2.0") libs=("$lib/sercx/2.0/sercxstubs.lib") ;;
        SwitchBtHci) src=SwitchWireless/$name.c ;;
        SwitchWifiNet)
            src=SwitchWireless/$name.c minor=31
            flags=("/imsvc$inc/km/netcx/kmdf/adapter/2.0" "/imsvc$shared/netcx/shared/1.0"
                   /DNETADAPTER_VERSION_MAJOR=2 /DNETADAPTER_VERSION_MINOR=0)
            libs=("$lib/netcx/kmdf/adapter/2.0/netadaptercxstub.lib") ;;
        switchwifi)
            src=$hoag/drivers/SwitchWifi/windows/tlv_memory.cpp inf=$hoag/drivers/SwitchWifi/package/switchwifi.inf minor=33
            more=("$hoag"/tools/kmdf_support.c "$hoag"/drivers/SwitchWifi/{core,windows}/*.c)
            flags=("/imsvc$inc/km/wificx/1.0" "/imsvc$inc/km/wlan/2.0" "/imsvc$inc/km/netcx/kmdf/adapter/2.2" "/imsvc$shared/netcx/shared/1.0"
                   "/imsvc$(dirname "$zig")/lib/include" /GR- -Wno-invalid-token-paste -Wno-ignored-attributes -Wno-unused-command-line-argument)
            libs=("$lib/wificx/1.0/wificxstub.lib" "$lib/netcx/kmdf/adapter/2.2/netadaptercxstub.lib"
                  "$lib/wlan/2.0/WificxTLVGenParse.lib" "$lib/ndis.lib" "$lib/libcntpr.lib") ;;
        switchpwrbtn)
            src=$hoag/drivers/SwitchPowerButton/src/$name.c inf=$hoag/drivers/SwitchPowerButton/$name.inf
            flags=("/imsvc$(dirname "$zig")/lib/include")
            libs=("$lib/vhfkm.lib" "$lib/libcntpr.lib") ;;
        nvtsdhc)
            src=$hoag/drivers/Tegra210Sdhc/src/nvtsdhc.c inf=$hoag/drivers/Tegra210Sdhc/nvtsdhc.inf entry=DriverEntry
            flags=(-Wno-unused-function -Wno-invalid-token-paste -Wno-ignored-attributes)
            case $package in
                nvtsdhc) flags+=(/DNV_T210_LITE_SLOT=1) ;;   # no DMA, 25 MHz at most: the settings that ran on the Switch Lite
                nvtsdhcReadOnly) flags+=(/DNV_T210_LITE_READ_ONLY=1) ;;   # the same, but refuses every write
            esac   # nvtsdhcFast: DMA and 48 MHz, ran on the first Switch model only
            libs=("$lib/sdport.lib") ;;
        SwitchAudio)
            src=$name/$name.cpp entry=GsDriverEntry
            if [ "$package" = SwitchAudioWinPE ]; then
                # WinPE has ks.sys but no ks.inf. Keep the portcls copy from wdmaudio.inf.
                inf=obj/linux/SwitchAudioWinPE.inf
                sed 's/ks\.inf, //; s/KS\.Registration, //' SwitchAudio/SwitchAudio.inf > "$inf"
                flags=(/DIOWA_AUDIO_TEST)
            elif [ -n "${SWITCH_AUDIO_SPEAKER:-}" ]; then
                flags=(/DSWITCH_AUDIO_SPEAKER)   # see SwitchAudio/SPEC.md first
            fi
            libs=("$lib/portcls.lib" "$lib/stdunk.lib" "$lib/libcntpr.lib") ;;
        IowaCrashLog) src=../tools/winpe/crash-log.c entry=DriverEntry ;;
        IowaSensorLog) src=../tools/winpe/crash-log.c entry=DriverEntry flags=(/DIOWA_SENSOR_LOG) ;;   # and temperature
        *) echo "unknown driver: $name" >&2; exit 1 ;;
    esac
    if [ $entry = FxDriverEntry ]; then
        kmdf=$wdk/wdk/c/Lib/wdf/kmdf/ARM64/1.$minor
        libs+=("$kmdf/wdfdriverentry.lib" "$kmdf/wdfldr.lib")
    fi
    case $package in SwitchFanWinPE|TegraUartSerCxWinPE|SwitchJoyConRailWinPE) flags+=(/DIOWA_RAIL_TEST) ;; esac
    obj=obj/linux/$package out=out/ARM64/$package
    mkdir -p "$obj" "$out"
    objs=()
    for file in "$src" "${more[@]}"; do
        objs+=("$obj/$(basename "${file%.*}").obj")
        "$zig" clang --driver-mode=cl --target=aarch64-pc-windows-msvc /nologo /c /kernel /GS- /Zl /Gy /O2 /W4 /WX \
            -Wno-unused-parameter -Wno-microsoft -Wno-ignored-pragma-intrinsic -Wno-unknown-pragmas -Wno-pragma-pack \
            /D_ARM64_ /DARM64 /D_WIN64 /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DNTDDI_VERSION=0x0A00000C \
            /DKMDF_VERSION_MAJOR=1 /DKMDF_VERSION_MINOR=$minor /DPOOL_NX_OPTIN=1 \
            -Xclang -ivfsoverlay -Xclang "$overlay" \
            "/imsvc$inc/km/crt" "/imsvc$inc/km" "/imsvc$inc/shared" "/imsvc$shared" "/imsvc$inc/km/spb/1.0" \
            "/imsvc$wdk/wdk/c/Include/wdf/kmdf/1.$minor" "${flags[@]}" "/Fo${objs[-1]}" -- "$file"
    done
    # Windows refuses the file (code 39, C0000018) without the P (not paged) flags that link.exe sets itself.
    "$zig" lld-link /nologo /driver /subsystem:native,10.0 /machine:arm64 /entry:$entry /nodefaultlib \
        /release "/timestamp:$SOURCE_DATE_EPOCH" /opt:ref /opt:icf /tsaware:no /merge:.impcall=.rdata \
        /section:.text,ERP /section:.rdata,RP /section:.data,RWP /section:.pdata,RP /section:INIT,ERD "/out:$obj/$name.sys" "${objs[@]}" \
        "$lib/ntoskrnl.lib" "$lib/hal.lib" \
        "$lib/bufferoverflowfastfailk.lib" "${libs[@]}"
    rm -f "$out/$name".{sys,cat}
    "$sign" sign -certs "$cert/test.crt" -key "$cert/test.key" -h sha256 -time "$SOURCE_DATE_EPOCH" -ph \
        -in "$obj/$name.sys" -out "$out/$name.sys" >/dev/null
    inf=${inf:-${src%.*}.inf}
    [ -e "$inf" ] || { echo "$out/$name.sys"; continue; }
    sed "s/\r*\$/\r/${version:+; s|^\(DriverVer *= *\)[^\r]*|\1$version|}" "$inf" > "$out/$name.inf"
    grep "^DriverVer.*$version" "$out/$name.inf" >/dev/null || { echo "$name.inf has no DriverVer" >&2; exit 1; }
    python3 make_cat.py "$obj/$name.cat" "$out/$name.sys" "$out/$name.inf"
    "$sign" sign -certs "$cert/test.crt" -key "$cert/test.key" -h sha256 -time "$SOURCE_DATE_EPOCH" \
        -in "$obj/$name.cat" -out "$out/$name.cat" >/dev/null
    # The catalog must be signed and list both files. osslsigncode cannot hash an INF, so look that one up.
    "$sign" verify -CAfile "$cert/test.crt" -catalog "$out/$name.cat" "$out/$name.sys" > "$obj/verify.log" 2>&1 ||
        { cat "$obj/verify.log" >&2; exit 1; }
    hash=$(sha256sum < "$out/$name.inf")
    openssl asn1parse -inform DER -in "$out/$name.cat" | grep -i "${hash%% *}" >/dev/null ||
        { echo "$name.cat does not list $name.inf" >&2; exit 1; }
    echo "$out/$name".{sys,inf,cat}
done
openssl x509 -in "$cert/test.crt" -outform DER -out out/ARM64/SwitchIowaTestSign.cer
