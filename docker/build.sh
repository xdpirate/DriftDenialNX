#!/usr/bin/env bash
# Runs inside the container: builds sysmodule + NRO from the mounted project (/work).
set -euo pipefail

cd /work
[ -f tools/install_into_atmosphere.sh ] || {
    echo "Mount the project at /work (docker run -v \"\$PWD\":/work ...)" >&2
    exit 1
}

exec tools/install_into_atmosphere.sh "${AMS_DIR:-/opt/atmosphere}"
