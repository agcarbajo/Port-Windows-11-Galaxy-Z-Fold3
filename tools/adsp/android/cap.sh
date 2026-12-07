#!/system/bin/sh
# Android ground truth for the q2q microphone (2026-12-07): snapshot of rails, pads, clocks and ALSA state into tmpfs
# (/dev/q2qmic/<tag>); nothing is written outside /dev. Usage (root): sh /dev/q2qmic/cap.sh <tag>
T=$1; D=/dev/q2qmic/$T; mkdir -p $D
grep -q ' /sys/kernel/debug ' /proc/mounts || mount -t debugfs debugfs /sys/kernel/debug 2>$D/debugfs-mount.err
date > $D/time.txt; cat /proc/uptime >> $D/time.txt
cat /sys/kernel/debug/regulator/regulator_summary > $D/regsum.txt 2>&1
for r in /sys/class/regulator/regulator.*; do
  echo "$(basename $r)|$(cat $r/name 2>/dev/null)|$(cat $r/state 2>/dev/null)|$(cat $r/microvolts 2>/dev/null)|$(cat $r/num_users 2>/dev/null)|$(cat $r/opmode 2>/dev/null)"
done > $D/regclass.txt 2>&1
cat /sys/kernel/debug/gpio > $D/gpio.txt 2>&1
for p in /sys/kernel/debug/pinctrl/*; do
  n=$(basename $p | tr ':' '_')
  for f in pins pinmux-pins pinconf-pins; do [ -f $p/$f ] && cat $p/$f > $D/pinctrl-$n-$f.txt 2>&1; done
done
cat /sys/kernel/debug/clk/clk_summary > $D/clk.txt 2>&1
{ cat /proc/asound/cards; cat /proc/asound/pcm; } > $D/asound.txt 2>&1
for f in /proc/asound/card*/pcm*c/sub0/status /proc/asound/card*/pcm*c/sub0/hw_params; do
  s=$(cat $f 2>/dev/null); [ "$s" != "closed" ] && echo "== $f" && echo "$s"
done > $D/pcmcap.txt 2>&1
dmesg | tail -400 > $D/dmesg.txt 2>&1
