#!/bin/bash
# q2q 2026-12-09: run euicc_hw_probe.sh on the phone in Android (Magisk) and pull the snapshot.
#   run_euicc_hw_probe.sh <tag> <outdir>     (e.g. esim-off-1, esim-on, esim-off-2); read only on the phone, tmpfs /dev/q2qhw
#   run_euicc_hw_probe.sh clean              removes /dev/q2qhw
set -e
export MSYS_NO_PATHCONV=1
export ADB_SERVER_SOCKET=${ADB_SERVER_SOCKET:-tcp:127.0.0.1:5037}
A="adb -s ${Q2Q_ADB_SERIAL:?set Q2Q_ADB_SERIAL to the phone adb serial}"
ROOT="$(cd "$(dirname "$0")" && pwd)"
if [ "$1" = clean ]; then $A shell su -c "'umount /dev/q2qhw/dbg 2>/dev/null; rm -rf /dev/q2qhw'"; echo cleaned; exit 0; fi
TAG=${1:?tag}; OUT=${2:?outdir}; mkdir -p "$OUT"
$A shell su -c "'mkdir -p /dev/q2qhw && chmod 700 /dev/q2qhw'"
$A exec-in su -c 'cat > /dev/q2qhw/probe.sh' < "$ROOT/euicc_hw_probe.sh"
$A shell su -c "'sh /dev/q2qhw/probe.sh $TAG'"
$A exec-out "su -c 'cat /dev/q2qhw/$TAG.txt'" > "$OUT/$TAG.txt"
wc -l "$OUT/$TAG.txt"
