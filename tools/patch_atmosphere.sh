#!/usr/bin/env bash
# Relaxes libstratosphere's startup firmware check in an Atmosphere checkout, so a module built
# against one Atmosphere release keeps starting on a newer *minor* firmware / Atmosphere release.
#
# Stock libstratosphere aborts at startup (the console shows "std::abort() called (0xffe)") when the
# running firmware's major.minor is newer than the one the library was built for, even though minor
# updates do not change the IPC interfaces this module uses. With this patch only a newer MAJOR
# version still stops it. Atmosphere's own comment in that code calls this the possible next step.
#
#   tools/patch_atmosphere.sh /path/to/Atmosphere
#
# Idempotent: running it again on a patched checkout does nothing.
set -euo pipefail

AMS="${1:?usage: $0 <path to Atmosphere checkout>}"
FILE="$AMS/libraries/libstratosphere/source/hos/hos_version_api.cpp"
[ -f "$FILE" ] || { echo "patch_atmosphere: $FILE not found" >&2; exit 1; }

python3 - "$FILE" <<'PY'
import sys
path = sys.argv[1]
src = open(path).read()

old = "const bool is_safely_tryable_version = (current <= hos::Version_Max) || (major == MaxMajor && minor <= MaxMinor);"
new = ("const bool is_safely_tryable_version = (current <= hos::Version_Max) || (major == MaxMajor);"
       " /* DriftDenialNX: minor version no longer checked */\n"
       "                AMS_UNUSED(minor, MaxMinor);")

if "DriftDenialNX: minor version no longer checked" in src:
    print("patch_atmosphere: already patched")
elif src.count(old) == 1:
    open(path, "w").write(src.replace(old, new))
    print("patch_atmosphere: patched", path)
else:
    sys.exit("patch_atmosphere: the version check in hos_version_api.cpp looks different in this Atmosphere "
             "release, so the patch no longer applies. Update tools/patch_atmosphere.sh (or drop it if "
             "Atmosphere no longer checks the minor version).")
PY
