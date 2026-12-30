#!/usr/bin/env bash
# Rebuild every Civ-Autoloader artifact from the current tree with one
# command. Keeps the embedded and manual persist builds separate so the
# Switch 2 (embedded) and manual TCP payloads cannot drift.
#
# Usage: tools/build-all.sh [options]
#   --manual       leave dist/persist from the manual listener build at the
#                  end (for tcp-payload.py development); default is embedded
#   --no-esp32     skip the ESP32 firmware/blobs build
#   --no-s1        skip the Switch 1 NRO build
#   --no-s2        skip the Switch 2 NRO build
#   --tests        also run the CivSwitchFS host test suite
#   --package      build the ESP32 release zip after the firmware build
#   --chip         target chip for the ESP32 build (default esp32s3; supported:
#                  esp32s3, esp32c3, esp32c6, esp32c2, esp32s2, esp32)
#   -h, --help     show this help
#
# Environment:
#   DEVKITPRO       devkitPro root (defaults to /opt/devkitpro if present)
#   ESP_IDF_EXPORT  path to ESP-IDF export.sh (fallbacks: $IDF_PATH/export.sh,
#                   ../tools/esp-idf/export.sh, /opt/esp-idf/export.sh)
set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
CFS="$ROOT/third_party/CivSwitchFS"
CFS_DIST="$CFS/dist"
ESP32="$ROOT/packages/installer/esp32"
S2="$ROOT/packages/installer/switch2"
S1="$ROOT/packages/installer/switch1"

manual=0
build_esp32=1
build_s1=1
build_s2=1
run_tests=0
build_package=0
chip=esp32s3

usage() {
    sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'
}

die() {
    printf 'build-all: %s\n' "$*" >&2
    exit 1
}

step() {
    printf '\n=== %s ===\n' "$1"
}

while [ $# -gt 0 ]; do
    case "$1" in
        --manual) manual=1 ;;
        --no-esp32) build_esp32=0 ;;
        --no-s1) build_s1=0 ;;
        --no-s2) build_s2=0 ;;
        --tests) run_tests=1 ;;
        --package) build_package=1 ;;
        --chip) [ $# -ge 2 ] || die "--chip requires a chip name"; chip="$2"; shift ;;
        --chip=*) chip="${1#*=}" ;;
        -h|--help) usage; exit 0 ;;
        *) die "unknown option: $1 (try --help)" ;;
    esac
    shift
done

command -v node >/dev/null 2>&1 || die "node is required"
command -v python3 >/dev/null 2>&1 || die "python3 is required"

if ! python3 "$ESP32/tools/esp_chips.py" --validate "$chip" >/dev/null 2>&1; then
    supported=$(python3 "$ESP32/tools/esp_chips.py" --list)
    die "unsupported --chip: $chip (expected one of: $supported)"
fi

if [ "$build_s1" = 1 ] || [ "$build_s2" = 1 ]; then
    command -v make >/dev/null 2>&1 || die "make is required for the NRO builds"
    if [ -z "${DEVKITPRO:-}" ]; then
        if [ -d /opt/devkitpro ]; then
            DEVKITPRO=/opt/devkitpro
        else
            die "DEVKITPRO is not set (e.g. export DEVKITPRO=/opt/devkitpro)"
        fi
    fi
    [ -d "$DEVKITPRO" ] || die "DEVKITPRO does not exist: $DEVKITPRO"
    export DEVKITPRO
    export PATH="$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH"
fi

if [ "$build_esp32" = 1 ] && ! command -v idf.py >/dev/null 2>&1; then
    idf_export=""
    for candidate in \
        "${ESP_IDF_EXPORT:-}" \
        "${IDF_PATH:+$IDF_PATH/export.sh}" \
        "$ROOT/../tools/esp-idf/export.sh" \
        "/opt/esp-idf/export.sh" \
        "$HOME/esp/esp-idf/export.sh"; do
        if [ -n "$candidate" ] && [ -f "$candidate" ]; then
            idf_export="$candidate"
            break
        fi
    done
    if [ -n "$idf_export" ]; then
        step "source ESP-IDF ($idf_export)"
        # shellcheck disable=SC1090
        source "$idf_export" >/dev/null 2>&1 || die "failed to source $idf_export"
    fi
fi
if [ "$build_esp32" = 1 ]; then
    command -v idf.py >/dev/null 2>&1 || \
        die "idf.py is not on PATH; source ESP-IDF or set ESP_IDF_EXPORT"
fi

if [ ! -d "$CFS/node_modules" ]; then
    step "install CivSwitchFS dependencies"
    (cd "$CFS" && npm ci)
fi
if [ ! -d "$ROOT/packages/userland/node_modules" ]; then
    step "install userland dependencies"
    (cd "$ROOT/packages/userland" && npm ci)
fi

STAMP=$(date -u +%Y-%m-%dT%H:%M:%SZ)
export CIV_BUILD_UTC="$STAMP"
printf 'build stamp: %s\n' "$STAMP"

TMPDIR_BUILD=$(mktemp -d "${TMPDIR:-/tmp}/civ-build-all.XXXXXX")
cleanup() {
    rm -rf "$TMPDIR_BUILD"
}
trap cleanup EXIT HUP INT TERM

step "CivSwitchFS embedded payload"
rm -rf "$CFS_DIST"
(cd "$CFS" && node tools/persist-build.mjs | tail -n 2)
cp -R "$CFS_DIST/persist" "$TMPDIR_BUILD/embedded-persist"

step "CivSwitchFS manual payload + Switch 2 stage files"
(cd "$CFS" && node tools/persist-build.mjs --manual-payload | tail -n 2)
cp "$CFS_DIST/persist/standalone.js" "$S2/stage/manual-stage.js"
cp "$CFS_DIST/persist/tcp-payload.js" "$S2/stage/tcp-payload.js"

step "overlay/payload checks"
(
    cd "$ROOT/packages/userland"
    node tools/check-core-api.mjs
    node tools/check-persist-payload.mjs
    node tools/test-log-pipeline.mjs
)

# Put the embedded build back for the release artifacts. The manual copies
# are already in packages/installer/switch2/stage/.
rm -rf "$CFS_DIST/persist"
cp -R "$TMPDIR_BUILD/embedded-persist" "$CFS_DIST/persist"

if [ "$run_tests" = 1 ]; then
    step "CivSwitchFS tests"
    (cd "$CFS" && node tools/run-tests.mjs)
fi

if [ "$build_s2" = 1 ]; then
    step "Civ-Autoloader-S2.nro"
    (
        cd "$S2"
        make clean >/dev/null 2>&1 || true
        make | tail -n 4
    )
fi

if [ "$build_s1" = 1 ]; then
    step "Civ-Autoloader-S1.nro"
    (
        cd "$S1"
        python3 tools/generate_assets.py --no-build | tail -n 4
        make clean >/dev/null 2>&1 || true
        make | tail -n 4
    )
fi

if [ "$build_esp32" = 1 ]; then
    step "ESP32 firmware + blobs"
    keys="$ESP32/prod.keys"
    if [ -f "$keys" ]; then
        (cd "$ESP32" && python3 tools/build_and_flash.py --keys "$keys" --chip "$chip" | tail -n 12)
    else
        (cd "$ESP32" && python3 tools/build_and_flash.py --chip "$chip" | tail -n 12)
    fi
    if [ "$build_package" = 1 ]; then
        step "ESP32 prebuilt package"
        (cd "$ESP32" && python3 tools/make_package.py --chip "$chip")
    fi
fi

if [ "$manual" = 1 ]; then
    step "leave manual payload in dist/persist"
    (cd "$CFS" && CIV_BUILD_UTC="$STAMP" node tools/persist-build.mjs --manual-payload | tail -n 2)
fi

printf '\n=== build summary ===\n'
CHIP_BDIR=$(python3 -c 'import sys; sys.path.insert(0, sys.argv[1]); import esp_chips; print(esp_chips.build_dir_for(sys.argv[2]))' "$ESP32/tools" "$chip")
for f in \
    "$ROOT/packages/installer/switch2/Civ-Autoloader-S2.nro" \
    "$ROOT/packages/installer/switch1/Civ-Autoloader-S1.nro" \
    "$ESP32/blobs/blob_tpl.bin" \
    "$ESP32/blobs/blob_apply.bin" \
    "$ESP32/$CHIP_BDIR/esp32-ldn-civ7.bin" \
    "$CFS_DIST/persist/standalone.js" \
    "$CFS_DIST/persist/tcp-payload.js" \
    "$CFS_DIST/persist/persist-bootstrap.js"; do
    if [ -f "$f" ]; then
        printf '%s  %s bytes  %s\n' "$(shasum -a 256 "$f" | awk '{print $1}')" \
            "$(wc -c < "$f" | tr -d ' ')" "${f#$ROOT/}"
    fi
done
printf 'done\n'
