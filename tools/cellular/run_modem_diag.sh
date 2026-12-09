#!/bin/bash
# q2q 2026-12-09: drive modem_diag.sh on the phone booted in Android (Magisk), adb over USB of this PC.
#   run_modem_diag.sh check            diag_mdlog present? (read only)
#   run_modem_diag.sh start            mask file + script into tmpfs /dev/q2qdiag, diag_mdlog + radio logcat started
#   (enable / disable the eSIM profile from Settings in between; the profile must end DISABLED)
#   run_modem_diag.sh stop <outdir>    stop, pull the tar into a scratch dir, remove /dev/q2qdiag on the phone, decode + mask into
#                                      <outdir> (modem-uim.txt, radio-sim.txt, summary.txt), then delete every raw file of the PC.
set -e
export MSYS_NO_PATHCONV=1
export ADB_SERVER_SOCKET=${ADB_SERVER_SOCKET:-tcp:127.0.0.1:5037}
A="adb -s ${Q2Q_ADB_SERIAL:?set Q2Q_ADB_SERIAL to the phone adb serial}"
ROOT="$(cd "$(dirname "$0")" && pwd)"
QDB="${Q2Q_QDB:?set Q2Q_QDB to the text form of the QShrink 4 database of your own modem image}"
case "$1" in
check|start)
    $A shell su -c "'mkdir -p /dev/q2qdiag && chmod 700 /dev/q2qdiag'"
    $A exec-in su -c 'cat > /dev/q2qdiag/modem_diag.sh' < "$ROOT/modem_diag.sh"
    if [ "$1" = start ]; then
        T=$(mktemp -d); env -u MSYS_NO_PATHCONV python "$ROOT/decode_qmdl.py" mkcfg "$T/uim.cfg"
        $A exec-in su -c 'cat > /dev/q2qdiag/uim.cfg' < "$T/uim.cfg"; rm -rf "${T:?}"
    fi
    $A shell su -c "'sh /dev/q2qdiag/modem_diag.sh $1'"
    [ "$1" = check ] && $A shell su -c "'rm -rf /dev/q2qdiag'"
    ;;
stop)
    OUT=${2:?outdir}; mkdir -p "$OUT"
    T=$(mktemp -d); trap 'rm -rf "${T:?}"' EXIT   # raw data never stays on the PC, also on an error
    $A shell su -c "'sh /dev/q2qdiag/modem_diag.sh stop'"
    PS=$($A shell su -c "'stat -c %s /dev/q2qdiag/cap.tar'" | tr -d '\r')
    $A exec-out "su -c 'cat /dev/q2qdiag/cap.tar'" > "$T/cap.tar"
    LS=$(stat -c %s "$T/cap.tar")
    # the phone copy is removed only once the pulled tar is complete and readable
    if [ "$PS" != "$LS" ] || ! tar -tf "$T/cap.tar" > /dev/null; then echo "PULL FAILED phone=$PS pc=$LS: /dev/q2qdiag kept on the phone"; exit 8; fi
    $A shell su -c "'rm -rf /dev/q2qdiag'"
    echo "phone tmpfs removed: $($A shell su -c "'ls -d /dev/q2qdiag 2>&1'")"
    tar -xf "$T/cap.tar" -C "$T"
    grep -v '^$' "$T/mdlog.out" | head -20 > "$OUT/mdlog-out.txt" || true
    env -u MSYS_NO_PATHCONV python "$ROOT/decode_qmdl.py" decode "$QDB" "$OUT" $(find "$T/log" -type f \( -iname '*.qmdl*' -o -iname '*.bin' \))
    # radio/main log: only the SIM-switch path, every digit run >= 3 and hex run >= 4 with a digit masked
    env -u MSYS_NO_PATHCONV python - "$T/radio.txt" "$OUT/radio-sim.txt" <<'EOF'
import re, sys
keep = re.compile(r'SimManager|SlotSwitch|SlotMapping|SimLowLevel|LowLevelControl|esim|euicc|lpa|slot|uicc|sim_check', re.I)
out = []
for line in open(sys.argv[1], encoding='utf-8', errors='replace'):
    if keep.search(line):
        line = re.sub(r'(?<![G-Zg-z])[0-9A-Fa-f]*\d[0-9A-Fa-f]*', lambda m: '#' * len(m.group()) if len(m.group()) >= 4 else m.group(), line)
        out.append(re.sub(r'\d{3,}', lambda m: '#' * len(m.group()), line.rstrip()))
open(sys.argv[2], 'w', encoding='ascii', errors='replace').write('\n'.join(out) + '\n')
print('radio lines kept', len(out))
EOF
    echo "raw files deleted at exit; OUT $OUT"; ls -la "$OUT"
    ;;
*) echo "usage: $0 check | start | stop <outdir>"; exit 2 ;;
esac
