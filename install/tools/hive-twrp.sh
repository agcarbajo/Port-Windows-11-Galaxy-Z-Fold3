# hive-twrp.sh hashes | push <planned file in /tmp> <sha planned> <sha SYSTEM> <sha LOG1> <sha LOG2>     (TWRP shell, Windows 38)
#  hashes : mounts WINQ2Q read-only and prints the sha256 of SYSTEM, SYSTEM.LOG1, SYSTEM.LOG2 (for the host pull check).
#  push   : writes the planned hive over Windows/System32/config/SYSTEM ONLY when the three files still have the given hashes
#           (the ones the plan was made from) and the staged file has the planned hash; sync; ONE read-back hash.
# Companion of scripts/q2q_driverpack/plan_sz_values.py. The host keeps the backup of the three original files.
set -u
M=${1:?mode}; C=/tmp/w/Windows/System32/config
h() { sha256sum "$1" 2>/dev/null | cut -d' ' -f1; }
# Q2Q_SERIAL: your phone's serial number (adb get-serialno), exported before running the script.
id="$(getprop ro.product.model) $(getprop ro.product.device) $(getprop ro.serialno) $(id -u)"
[ "$id" = "SM-F926B q2q ${Q2Q_SERIAL:?set Q2Q_SERIAL} 0" ] || { echo "GUARD identity: $id"; exit 2; }
mkdir -p /tmp/w; grep -q ' /tmp/w ' /proc/mounts && umount /tmp/w
case "$M" in
hashes)
  mount.ntfs -o ro /dev/block/sda38 /tmp/w || { echo MOUNT-FAIL; exit 2; }
  echo "HASHES $(h $C/SYSTEM) $(h $C/SYSTEM.LOG1) $(h $C/SYSTEM.LOG2)"
  umount /tmp/w && echo NTFS-UNMOUNTED ;;
push)
  P=${2:?planned}; WP=${3:?}; WS=${4:?}; W1=${5:?}; W2=${6:?}
  case "$P" in /tmp/*) ;; *) echo "GUARD planned file not under /tmp"; exit 2;; esac
  [ "$(h $P)" = "$WP" ] || { echo GUARD-PLANNED-HASH; exit 3; }
  mount.ntfs /dev/block/sda38 /tmp/w || { echo MOUNT-FAIL; exit 2; }
  grep ' /tmp/w ' /proc/mounts | grep -q ' rw,' || { echo NTFS-NOT-RW; umount /tmp/w; exit 2; }
  if [ "$(h $C/SYSTEM)" != "$WS" ] || [ "$(h $C/SYSTEM.LOG1)" != "$W1" ] || [ "$(h $C/SYSTEM.LOG2)" != "$W2" ]; then
    echo "GUARD phone hive changed since the plan: nothing written"; umount /tmp/w; exit 3; fi
  [ "$(wc -c < $P)" = "$(wc -c < $C/SYSTEM)" ] || echo "note: size differs (planned $(wc -c < $P), phone $(wc -c < $C/SYSTEM))"
  cp $P $C/SYSTEM; sync
  rb=$(h $C/SYSTEM)
  sync; umount /tmp/w && echo NTFS-UNMOUNTED
  [ "$rb" = "$WP" ] && echo "HIVE-WRITTEN $rb" || { echo "HIVE-MISMATCH readback $rb"; exit 9; } ;;
*) echo unknown-mode; exit 64 ;;
esac
