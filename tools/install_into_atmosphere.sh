#!/usr/bin/env bash
# Copies the sysmodule sources into an Atmosphere checkout, builds it, and assembles
# an SD-card-ready tree in ./dist.
#
#   tools/install_into_atmosphere.sh /path/to/Atmosphere
#
# Requires devkitPro (devkitA64 + libnx) and the libraries Atmosphere itself needs.
set -euo pipefail

AMS="${1:?usage: $0 <path to Atmosphere checkout>}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TID="00FF000044444E58"
DEST="$AMS/stratosphere/DriftDenialNX"

# Atmosphere's build reads the git revision for its version string. When the checkout is
# owned by another user (e.g. root inside Docker, build run as your uid), git refuses with
# "dubious ownership". Trust this one directory for this process only.
export GIT_CONFIG_COUNT=1
export GIT_CONFIG_KEY_0=safe.directory
export GIT_CONFIG_VALUE_0="$AMS"

# Relax libstratosphere's firmware-minor check (no-op if already patched), and rebuild the library
# if that changed it.
"$ROOT/tools/patch_atmosphere.sh" "$AMS"
make -C "$AMS/libraries/libstratosphere" -j"$(nproc)"

rm -rf "$DEST"
mkdir -p "$DEST/source"
# Reuse a stock "nsp" system module's build files (LogManager) so they always match
# this Atmosphere version; the module directory name (DriftDenialNX) becomes TARGET.
cp "$AMS"/stratosphere/LogManager/Makefile "$AMS"/stratosphere/LogManager/system_module.mk "$DEST/"
cp "$ROOT"/sysmodule/DriftDenialNX.json "$DEST/"
cp "$ROOT"/sysmodule/source/* "$DEST/source/"
cp "$ROOT"/common/dz_config.hpp "$ROOT"/common/dz_filter.hpp "$ROOT"/common/dz_profile.hpp "$ROOT"/common/dz_version.hpp "$DEST/source/"

# Builds libstratosphere first if needed (the module's makefile checks for it).
make -C "$DEST" -j"$(nproc)"

NSP="$(find "$DEST/out" -name 'DriftDenialNX.nsp' -path '*release*' | head -n1)"
[ -n "$NSP" ] || { echo "build did not produce DriftDenialNX.nsp" >&2; exit 1; }

OUT="$ROOT/dist/atmosphere/contents/$TID"
rm -rf "$ROOT/dist"
mkdir -p "$OUT/flags"
cp "$NSP" "$OUT/exefs.nsp"
# NOTE: deliberately no mitm.lst. With it, sm blocks every hid client until this module
# registers; if the module fails to start, the console hangs at the logo.
# One byte rather than an empty file: some copy tools silently skip zero-byte files, and
# without this flag Atmosphere does not start the module at boot.
printf "1" > "$OUT/flags/boot2.flag"
cp "$ROOT/sysmodule/toolbox.json" "$OUT/toolbox.json"
mkdir -p "$ROOT/dist/config/DriftDenialNX"

if make -C "$ROOT/app" -j"$(nproc)"; then
    mkdir -p "$ROOT/dist/switch/DriftDenialNX"
    cp "$ROOT/app/DriftDenialNX.nro" "$ROOT/dist/switch/DriftDenialNX/"
fi
echo "Done. Copy the contents of $ROOT/dist to the root of your SD card."
