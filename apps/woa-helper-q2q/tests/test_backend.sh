#!/bin/sh
# Host-only test of android/assets/q2q_dualboot.sh (run under mksh/dash in WSL; no device, no adb).
# The block devices are replaced by regular files in a temporary directory; only the path
# constants, the block-device test and the tmpfs staging location are rewritten for the test.
#   wsl -e mksh apps/woa-helper-q2q/tests/test_backend.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../android/assets/q2q_dualboot.sh"
T=$(mktemp -d /tmp/q2qdb.XXXXXX)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/bin" "$T/by-name" "$T/sys/sda19" "$T/sys/sda38" "$T/sys/sda20" "$T/media" "$T/dev" "$T/mnt"
SIZE=100663296
fail=0
ok() { echo "PASS $*"; }
bad() { echo "FAIL $*"; fail=1; }

sed -e "s#^PATH=.*#PATH=$T/bin:\$PATH#" \
    -e "s#^BOOT_LINK=.*#BOOT_LINK=$T/by-name/boot#" \
    -e "s#^BOOT_NODE=.*#BOOT_NODE=$T/sda19#" \
    -e "s#^BOOT_SYS=.*#BOOT_SYS=$T/sys/sda19#" \
    -e "s#^WIN_LINK=.*#WIN_LINK=$T/by-name/win#" \
    -e "s#^WIN_NODE=.*#WIN_NODE=$T/sda38#" \
    -e "s#^WIN_SYS=.*#WIN_SYS=$T/sys/sda38#" \
    -e "s#^WIN_SIZE=.*#WIN_SIZE=8192#" \
    -e "s#^BASE=.*#BASE=$T/media/WOAHelperQ2Q#" \
    -e "s#^MNT=.*#MNT=$T/mnt/win#"     -e "s#^DAILY_UEFI_SHA=.*#DAILY_UEFI_SHA=\$(cat $T/daily.sha)#"     -e "s#^EU3E_UEFI_SHA=.*#EU3E_UEFI_SHA=\$(cat $T/eu3e.sha)#" \
    -e 's#\[ -b "\$node" \]#[ -f "$node" ]#' \
    -e "s#grep -q '^\[^ \]\* /dev tmpfs ' /proc/mounts#true#" \
    -e "s#mktemp -d /dev/woaq2q.XXXXXX#mktemp -d $T/dev/woaq2q.XXXXXX#" \
    -e "s#/dev/woaq2q\.\*/boot\.img)#$T/dev/woaq2q.*/boot.img)#" \
    "$SRC" > "$T/db.sh"
for k in BOOT_LINK BOOT_NODE WIN_NODE BASE "$T/daily.sha" "$T/eu3e.sha" 'mktemp -d '"$T" "$T/dev/woaq2q.\*"; do
    grep -q -- "$k" "$T/db.sh" || { echo "harness rewrite failed: $k"; exit 2; }
done
grep -q '\[ -b ' "$T/db.sh" && { echo "harness rewrite failed: -b"; exit 2; }
# Placeholder pins until the mock pinned images are made (a hash that matches no image).
printf '%064d
' 0 > "$T/daily.sha"; printf '%064d
' 0 > "$T/eu3e.sha"

cat > "$T/bin/getprop" <<EOF
#!/bin/sh
case "\$1" in
  ro.product.model) cat "$T/model" ;;
  ro.product.device) echo q2q ;;
  ro.boot.bootloader) echo F926BXXSJJZH3 ;;
  ro.boot.slot_suffix) echo ;;
  sys.boot_completed) echo 1 ;;
esac
EOF
cat > "$T/bin/blockdev" <<'EOF'
#!/bin/sh
[ "$1" = --getsize64 ] && stat -c %s "$2"
EOF
printf '#!/bin/sh\necho 0\n' > "$T/bin/id"
chmod +x "$T/bin/"*
echo SM-F926B > "$T/model"
export PATH="$T/bin:$PATH"

mkimg() { # $1 file, $2 size, $3 seed
    { printf 'ANDROID!'; head -c $(( $2 - 8 )) /dev/zero | tr '\000' "$3"; } > "$1"
}
h() { sha256sum "$1" | cut -d' ' -f1; }

# boot = an "Android" boot (full partition), recovery/misc stand-ins that must never change.
mkimg "$T/sda19" $SIZE a
mkimg "$T/sda20" $SIZE r
head -c 8192 /dev/zero > "$T/sda38"
ln -s "$T/sda19" "$T/by-name/boot"
ln -s "$T/sda38" "$T/by-name/win"
printf 'PARTNAME=boot\n' > "$T/sys/sda19/uevent"; echo 19 > "$T/sys/sda19/partition"
printf 'PARTNAME=win\n' > "$T/sys/sda38/uevent"
R0=$(h "$T/sda20"); A0=$(h "$T/sda19")
DB="mksh $T/db.sh"

$DB check | grep -q '^BOOT_OK' && ok check || bad check

echo SM-F936B > "$T/model"
$DB backup >/dev/null 2>&1 && bad "wrong model accepted" || ok "wrong model refused"
echo SM-F926B > "$T/model"

out=$($DB backup); echo "$out" | grep -q '^BACKUP_OK' && ok backup || bad "backup: $out"
bk=$(ls "$T/media/WOAHelperQ2Q/backups/"android-boot-*.img | head -1)
[ "$(h "$bk")" = "$A0" ] && ok "backup content" || bad "backup content"

mkdir -p "$T/media/WOAHelperQ2Q/UEFI"
U="$T/media/WOAHelperQ2Q/UEFI"
mkimg "$U/small.img" 8388608 u; echo "$(h "$U/small.img")  small.img" > "$U/small.img.sha256"
mkimg "$U/big.img" $((SIZE + 4096)) b; echo "$(h "$U/big.img")  big.img" > "$U/big.img.sha256"
mkimg "$U/badsha.img" 8388608 x; echo "$(h "$U/small.img")  badsha.img" > "$U/badsha.img.sha256"
mkimg "$U/odd.img" 8388609 o; echo "$(h "$U/odd.img")  odd.img" > "$U/odd.img.sha256"

for n in big.img badsha.img odd.img ../x.img; do
    $DB quickboot "$n" >/dev/null 2>&1 && bad "quickboot $n accepted" || ok "quickboot $n refused"
    [ "$(h "$T/sda19")" = "$A0" ] || bad "boot changed by refused $n"
done

rm "$T/by-name/boot"; ln -s "$T/sda20" "$T/by-name/boot"
$DB quickboot small.img >/dev/null 2>&1 && bad "wrong by-name target accepted" || ok "wrong by-name target refused"
rm "$T/by-name/boot"; ln -s "$T/sda19" "$T/by-name/boot"

out=$($DB quickboot small.img --reboot)
echo "$out" | grep -q '^READBACK_OK' && ok "quickboot readback" || bad "quickboot: $out"
[ "$(stat -c %s "$T/sda19")" = $SIZE ] && ok "boot size kept" || bad "boot size changed"
head -c 8388608 "$T/sda19" | cmp -s - "$U/small.img" && ok "uefi written" || bad "uefi content"
[ "$(tail -c +8388609 "$T/sda19" | tr -d '\000' | wc -c)" -eq 0 ] && ok "zero padding" || bad "padding"
ls "$T/dev" | grep -q woaq2q && bad "stage not cleaned" || ok "stage cleaned"
$DB quickboot small.img | grep -q ALREADY_FLASHED && ok "idempotent quickboot" || bad "idempotent"
$DB backup >/dev/null 2>&1 && bad "backup of UEFI as Android accepted" || ok "backup of UEFI refused"
$DB status | grep -q 'BOOT_CONTENT uefi' && ok "status uefi" || bad "status"

out=$($DB restore "$(basename "$bk")")
echo "$out" | grep -q '^READBACK_OK' && ok "restore readback" || bad "restore: $out"
[ "$(h "$T/sda19")" = "$A0" ] && ok "android restored" || bad "android not restored"
ls "$T/media/WOAHelperQ2Q/backups/"uefi-boot-*.img >/dev/null 2>&1 && ok "uefi backed up before restore" || bad "no pre-restore backup"
cp "$U/small.img" "$T/media/WOAHelperQ2Q/backups/fake.img"; cp "$U/small.img.sha256" "$T/media/WOAHelperQ2Q/backups/fake.img.sha256"
$DB restore fake.img >/dev/null 2>&1 && bad "UEFI restored as Android" || ok "UEFI-as-Android restore refused"

# Pinned switch (daily 43c95c66 / fallback EU3e), with mock full-size images standing in for the pinned hashes.
mkimg "$U/daily.img" $SIZE d; h "$U/daily.img" > "$T/daily.sha"; echo "$(cat "$T/daily.sha")  daily.img" > "$U/daily.img.sha256"
mkimg "$U/eu3e.img" $SIZE e; h "$U/eu3e.img" > "$T/eu3e.sha"; echo "$(cat "$T/eu3e.sha")  eu3e.img" > "$U/eu3e.img.sha256"
$DB quickboot-pinned other >/dev/null 2>&1 && bad "quickboot-pinned other accepted" || ok "quickboot-pinned other refused"
out=$($DB quickboot-pinned daily --reboot)
echo "$out" | grep -q '^READBACK_OK' && echo "$out" | grep -q 'UEFI daily 7215f0ef' && ok "pinned daily readback" || bad "pinned daily: $out"
cmp -s "$T/sda19" "$U/daily.img" && ok "daily written" || bad "daily content"
$DB status | grep -q 'BOOT_UEFI daily-data-sensors' && ok "status daily label" || bad "status daily label"
$DB status >/dev/null && ok "status exit 0" || bad "status exit"
out=$($DB quickboot-pinned eu3e)
echo "$out" | grep -q '^READBACK_OK' && echo "$out" | grep -q 'fallback EU3e' && ok "pinned eu3e readback" || bad "pinned eu3e: $out"
ls "$T/media/WOAHelperQ2Q/backups/"uefi-boot-*.img | wc -l | grep -q '^ *2$' && ok "uefi backed up before each pinned write" || bad "pinned backups"
cp "$U/daily.img" "$U/daily2.img"; cp "$U/daily.img.sha256" "$U/daily2.img.sha256"
$DB quickboot-pinned daily >/dev/null 2>&1 && bad "two daily candidates accepted" || ok "two daily candidates refused"
rm "$U/daily2.img" "$U/daily2.img.sha256"
printf 'x' | dd of="$U/daily.img" bs=1 seek=4096 conv=notrunc 2>/dev/null
eb=$(h "$T/sda19")
$DB quickboot-pinned daily >/dev/null 2>&1 && bad "tampered daily accepted" || ok "tampered daily refused"
[ "$(h "$T/sda19")" = "$eb" ] || bad "boot changed by refused tampered daily"
$DB restore "$(basename "$bk")" | grep -q '^READBACK_OK' && $DB status >/dev/null && ok "status exit 0 on android" || bad "status exit on android"

[ "$(h "$T/sda20")" = "$R0" ] && ok "recovery stand-in untouched" || bad "recovery stand-in changed"
[ "$fail" = 0 ] && echo "ALL PASS" || { echo "SOME FAILED"; exit 1; }
