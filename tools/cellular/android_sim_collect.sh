#!/system/bin/sh
# q2q 2026-12-08 (SIM 2 / eSIM): read-only snapshot of the Android telephony state, run as root from tmpfs (/dev/q2qsim).
# Nothing is written outside /dev/q2qsim. Every output goes through mask(): runs of >= 6 hex/decimal digits keep only their
# last 2 characters (ICCID, IMSI, EID, IMEI, MSISDN never leave the phone in clear).
P=/dev/q2qsim; O=$P/out; mkdir -p $O
mask() { sed -E -e 's/[0-9A-Fa-f]{4,}([0-9A-Fa-f]{2})/<m>\1/g' -e 's/\+[0-9 ]{6,}/<tel>/g'; }
run() { n=$1; shift; { echo "### $*"; "$@" 2>&1; } | mask > $O/$n.txt; }
run getprop sh -c "getprop | grep -iE 'gsm|ril|radio|sim|esim|euicc|multisim|telephony|slot|uicc|dsds|tsds'"
run isub dumpsys isub
run registry dumpsys telephony.registry
run tds dumpsys activity service com.android.phone/.TelephonyDebugService
run pkgs sh -c "pm list packages | grep -iE 'euicc|lpa|esim|simsetting|telephony|sim'"
run carrier sh -c "dumpsys carrier_config | grep -iE 'phoneId|esim|euicc|slot' | head -200"
run radiolog sh -c "logcat -b radio -d | grep -iE 'slot|esim|euicc|switch|uicc|Provision|subscription' | tail -800"
run mainlog sh -c "logcat -b main -b system -d | grep -iE 'euicc|esim|lpa|slotswitch|SimSlot' | tail -400"
run qmi_slots $P/q2qqrtr slots
run qmi_status $P/q2qqrtr status
run dt sh -c "find /proc/device-tree -iname '*esim*' -o -iname '*uim*' -o -iname '*sim_*' 2>/dev/null | head -50; ls /sys/class/sec 2>/dev/null | grep -iE 'sim|uim'"
cd $P && tar -cf $P/out.tar out && echo TAR_OK
