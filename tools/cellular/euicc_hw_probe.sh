#!/system/bin/sh
# q2q 2026-12-09: READ-ONLY snapshot, in Android (Magisk root), of the AP-side state of the NXP NFC/eSE combo that the modem
# reports as 'combo_euicc' (DT: i2c@884000 pn547@2b with nfc_pvdd = pm8350c_l13, VEN = TLMM 62, firm = 201, clk_req = 63,
# irq = 87; spi@880000 ese_spi@0 'p61'), plus the k250a supply (pm8350c_l3) for comparison. Nothing is written to any device:
# reads of sysfs/debugfs/dmesg/settings only. debugfs, if not mounted, is mounted read-only on a tmpfs directory and unmounted.
# usage: euicc_hw_probe.sh <tag>   -> /dev/q2qhw/<tag>.txt (digit runs >= 7 masked)
T=${1:-snap}; D=/dev/q2qhw; mkdir -p $D; chmod 700 $D
O=$D/$T.txt
{
echo "== $T $(date +%H:%M:%S) gsm.sim.state=$(getprop gsm.sim.state) nfc_on=$(settings get global nfc_on 2>/dev/null) nfc_svc=$(getprop init.svc.vendor.nfc_hal_service 2>/dev/null)$(getprop init.svc.nfc_hal_service 2>/dev/null)"
echo "== regulators (sysfs)"
for r in /sys/class/regulator/regulator.*; do
    n=$(cat $r/name 2>/dev/null)
    case "$n" in *l13*|*l3*|*l9*|*l11*|*l8*|*nfc*|*ese*|*uim*|*sim*|*l2c*|*l12c*|*pm8350c*) echo "$n state=$(cat $r/state 2>/dev/null) uV=$(cat $r/microvolts 2>/dev/null) users=$(cat $r/num_users 2>/dev/null) mode=$(cat $r/opmode 2>/dev/null)";; esac
done
DBG=/sys/kernel/debug; MNT=0
if [ ! -e $DBG/gpio ]; then mkdir -p $D/dbg; mount -t debugfs -o ro none $D/dbg 2>/dev/null && { DBG=$D/dbg; MNT=1; }; fi
echo "== debugfs at $DBG (mounted here=$MNT)"
[ -e $DBG/cmd-db ] && grep -iE "ldoc13|ldoc3 |ldoc3$|ldoc3[^0-9]" $DBG/cmd-db | head -4
if [ -e $DBG/regulator/regulator_summary ]; then
    grep -iE "l13|ldoc13|l3c|ldoc3|pm8350c_l3|nfc|pn547|ese|p61" $DBG/regulator/regulator_summary
fi
for g in 62 63 87 201; do
    grep -E "gpio$g[ :]|gpio-$g |GPIO$g " $DBG/gpio 2>/dev/null | head -2
    for p in $DBG/pinctrl/*pinctrl*/pinconf-pins; do grep -E "^pin $g " $p 2>/dev/null | head -1; done
done
for p in $DBG/pinctrl/*pinctrl*/pinmux-pins; do grep -E "^pin (62|63|87|201) " $p 2>/dev/null; done
echo "== drivers"
ls -d /sys/bus/i2c/drivers/*pn5* /sys/bus/i2c/drivers/*nfc* /sys/bus/spi/drivers/*p61* /sys/bus/spi/drivers/*ese* 2>/dev/null
ls /sys/bus/i2c/devices/ 2>/dev/null | grep -iE "002b|0023"
for f in /sys/bus/i2c/devices/*-002b/* ; do case "$f" in *name|*modalias) echo "$f=$(cat $f 2>/dev/null)";; esac; done
ls -la /dev/pn547 /dev/p61 /dev/nq-nci /dev/sec-nfc /dev/k250a /dev/ese* 2>&1 | grep -v "No such"
echo "== dmesg (nfc/ese/euicc/sim)"
dmesg 2>/dev/null | grep -iE "pn547|p61|nfc|ese_|ese |euicc|esim|k250|uim" | tail -60
[ $MNT = 1 ] && umount $D/dbg
} 2>&1 | sed -E 's/[0-9]{7,}/#######/g' > $O
echo "$O $(wc -l < $O) lines"
