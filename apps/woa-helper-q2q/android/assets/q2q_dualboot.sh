#!/system/bin/sh
# WOA Helper q2q - root back end for Samsung Galaxy Z Fold3 (SM-F926B, q2q) dual boot.
#
# Derived from the quickboot / boot backup / Windows mount flow of WOA Helper
# (https://github.com/n00b69/woa-helper, WOA Helper License 1.0; see ../../LICENSE and
# ../../NOTICE.md). Rewritten for q2q with the project's safety rules:
#   * partitions are resolved by NAME through /dev/block/by-name and cross-checked
#     against the node, PARTNAME, partition number and exact size seen on this unit;
#   * the ONLY partition this script ever writes is `boot` (function write_boot);
#   * the image must be an Android boot image no larger than the partition;
#   * the current boot is backed up (and the backup hash-checked) before any write;
#   * the staged image lives in tmpfs and the full partition is hashed ONCE after the write;
#   * Windows is mounted read-only only; misc, vbmeta, recovery, userdata, modem
#     partitions and the GPT are never opened.
#
# Usage (as root):  sh q2q_dualboot.sh <action> [args]
#   check | status | backup | list-uefi | list-backups
#   quickboot-pinned daily|eu3e [--reboot]   (pinned UEFI, found in the UEFI dir by its .sha256)
#   quickboot <file-in-UEFI-dir> [--reboot]  (any other UEFI with a .sha256: own risk)
#   restore <file-in-backups-dir>
#   mount-ro | umount
set -u
umask 077
PATH=/system/bin:/system/xbin:/vendor/bin:/sbin:$PATH

MODEL=SM-F926B
DEVICE=q2q
BL_PREFIX=F926B
BOOT_LINK=/dev/block/by-name/boot
BOOT_NODE=/dev/block/sda19
BOOT_SYS=/sys/class/block/sda19
BOOT_PARTNO=19
BOOT_SIZE=100663296
BLOCK=4096
BOOT_BLOCKS=24576
WIN_LINK=/dev/block/by-name/win
WIN_NODE=/dev/block/sda38
WIN_SYS=/sys/class/block/sda38
WIN_SIZE=178244268032
BASE=/data/media/0/WOAHelperQ2Q
BACKUPS=$BASE/backups
UEFI_DIR=$BASE/UEFI
LOG=$BASE/log.txt
MNT=/mnt/woaq2q/win
# Known images of this project (SHA-256 of the full 100663296-byte partition content).
STOCK_BOOT_SHA=192c3d57d30e267bc899bd53150590382d226bee31edb621fdaf709826373a1e   # stock F926BXXSJJZH3 boot
# Everyday Windows UEFI (2026-12-18): cam3 4918dd5b = rr4 + SSDT Q2QCAMP + SSDT Q2QCAM3 (6-CSIPHY camera topology,
# build/q2q-release-uefi-cam3-20261217T042409Z); retains Reboot to recovery (TWRP) + ESP marker restore from rr4.
# Previous daily rr4 3d34f21b (2026-12-15, rollback) = rr3 + restore of the ESP one-shot markers (\q2q\*.once) consumed when
# the recovery entry is used (build/q2q-release-uefi-20261215T210858Z); with rr3 the next boots lost the SPU (no SecureReady).
# Previous daily rr3 26943895 (rollback) = dsp1 865857e7 + the 'Reboot to recovery (TWRP)' entry of the Volume Up boot
# manager (misc BCB + cold reset; build/q2q-release-uefi-20261215T201515Z, scripts/build_q2qrebootrecovery_uefi.py).
# Previous daily dsp1 865857e7 (2026-12-13, rollback): pc2 + the fingerprint secure path (Q2QSECA, Q2QESE K250A on I2C9,
# pm8350c LDO3 1.8 V, SPSS boot), build/q2q-release-uefi-20261212T221929Z. Default for the Android -> Windows switch.
# Previous dailies: pc2 7215f0ef (2026-12-09, eSIM power, build/q2q-release-uefi-20261209T214740Z), pc1 875f923f (2026-12-09, build/q2q-release-uefi-20261208T043614Z), ad3 4bd1776d (2026-12-07), tz1 43c95c66 (2026-12-06, build/q2q-release-uefi-20261206T134627Z).
# Previous daily (2026-11-26): 0bf3453a, build/q2q-release-uefi-20261126T160754Z (no USB-C video rails).
DAILY_UEFI_SHA=4918dd5bbac6c831e73b6b9d481500b996dc77acdd10e013cf92057e0cb28a10
# Fallback: older stable UEFI EU3e (build/q2q-release-uefi-20261123T135203Z). Boots Windows, but with it
# there is no mobile data (no PAS 15) and no sensors (no SCSS/SEN2).
EU3E_UEFI_SHA=e445d3085b21dc1986173c5b9b91938d24de534f393b9a260b55873838edbee4

log() {
    mkdir -p "$BASE" 2>/dev/null && echo "$(date -u +%Y-%m-%dT%H:%M:%SZ) $*" >> "$LOG"
}

die() {
    echo "ERROR: $*"
    log "ERROR $*"
    exit 1
}

sha_of() {
    # Prints the SHA-256 of a file or block device; empty on failure.
    set -- $(sha256sum "$1" 2>/dev/null)
    echo "${1:-}"
}

is_hex64() {
    case "$1" in
        *[!0-9a-f]*|'') return 1 ;;
    esac
    [ ${#1} -eq 64 ]
}

safe_name() {
    # Plain file names only (no slash, no leading dot, no shell metacharacters).
    case "$1" in
        ''|.*|*[!A-Za-z0-9._-]*) return 1 ;;
    esac
    return 0
}

need_root() {
    [ "$(id -u)" = 0 ] || die "root required"
}

check_device() {
    model=$(getprop ro.product.model)
    device=$(getprop ro.product.device)
    bl=$(getprop ro.boot.bootloader)
    slot=$(getprop ro.boot.slot_suffix)
    [ "$model" = "$MODEL" ] || die "wrong model '$model' (expected $MODEL); refusing"
    [ "$device" = "$DEVICE" ] || die "wrong device '$device' (expected $DEVICE); refusing"
    case "$bl" in
        "$BL_PREFIX"*) ;;
        *) die "bootloader '$bl' is not $BL_PREFIX*; refusing" ;;
    esac
    [ -z "$slot" ] || die "A/B slot suffix '$slot' found; q2q has no A/B boot, refusing"
}

partname_of() {
    sed -n 's/^PARTNAME=//p' "$1/uevent" 2>/dev/null
}

resolve_boot() {
    [ -L "$BOOT_LINK" ] || die "$BOOT_LINK missing"
    node=$(readlink -f "$BOOT_LINK")
    [ "$node" = "$BOOT_NODE" ] || die "boot resolves to '$node', expected $BOOT_NODE; refusing"
    [ -b "$node" ] || die "$node is not a block device"
    [ "$(partname_of "$BOOT_SYS")" = boot ] || die "PARTNAME of $BOOT_SYS is not 'boot'"
    [ "$(cat "$BOOT_SYS/partition" 2>/dev/null)" = "$BOOT_PARTNO" ] || die "partition number of $node is not $BOOT_PARTNO"
    size=$(blockdev --getsize64 "$node" 2>/dev/null)
    [ "$size" = "$BOOT_SIZE" ] || die "boot size '$size' != $BOOT_SIZE"
}

resolve_win() {
    [ -L "$WIN_LINK" ] || die "$WIN_LINK missing"
    node=$(readlink -f "$WIN_LINK")
    [ "$node" = "$WIN_NODE" ] || die "win resolves to '$node', expected $WIN_NODE; refusing"
    [ -b "$node" ] || die "$node is not a block device"
    [ "$(partname_of "$WIN_SYS")" = win ] || die "PARTNAME of $WIN_SYS is not 'win'"
    size=$(blockdev --getsize64 "$node" 2>/dev/null)
    [ "$size" = "$WIN_SIZE" ] || die "win size '$size' != $WIN_SIZE"
}

sidecar_sha() {
    # First token of <file>.sha256, lower-case 64 hex, or empty.
    [ -f "$1.sha256" ] || return 0
    set -- $(head -c 200 "$1.sha256" 2>/dev/null)
    v=$(echo "${1:-}" | tr 'A-F' 'a-f')
    is_hex64 "$v" && echo "$v"
}

remember() {
    # Records the full-partition hash of a verified write (images smaller than boot are
    # zero-padded, so their partition hash differs from the file hash).
    f="$BASE/known-$1.txt"
    grep -qx "$2" "$f" 2>/dev/null || echo "$2" >> "$f"
}

known() {
    [ -f "$BASE/known-$1.txt" ] || return 0
    while read -r k; do is_hex64 "$k" && echo "$k"; done < "$BASE/known-$1.txt"
}

uefi_hashes() {
    echo "$DAILY_UEFI_SHA"
    echo "$EU3E_UEFI_SHA"
    for f in "$UEFI_DIR"/*.img; do
        [ -f "$f" ] && sidecar_sha "$f"
    done
    known uefi
}

android_hashes() {
    echo "$STOCK_BOOT_SHA"
    for f in "$BACKUPS"/android-boot-*.img; do
        [ -f "$f" ] && sidecar_sha "$f"
    done
    known android
}

uefi_label() {
    case "$1" in
        "$DAILY_UEFI_SHA") echo "daily-data-sensors" ;;
        "$EU3E_UEFI_SHA") echo "eu3e-fallback" ;;
        *) echo "other" ;;
    esac
}

classify() {
    for h in $(uefi_hashes); do [ "$h" = "$1" ] && { echo uefi; return; }; done
    for h in $(android_hashes); do [ "$h" = "$1" ] && { echo android; return; }; done
    echo unknown
}

validate_image() {
    # $1 image, $2 expected sha256. Android boot image, <= partition, 4 KiB multiple.
    [ -f "$1" ] || die "image $1 not found"
    is_hex64 "$2" || die "no valid expected SHA-256 for $1 (need $1.sha256)"
    isize=$(stat -c %s "$1")
    [ "$isize" -gt "$BLOCK" ] || die "image too small"
    [ "$isize" -le "$BOOT_SIZE" ] || die "image ($isize bytes) larger than boot ($BOOT_SIZE); refusing"
    [ $((isize % BLOCK)) -eq 0 ] || die "image size $isize is not a multiple of $BLOCK"
    [ "$(head -c 8 "$1")" = "ANDROID!" ] || die "image has no Android boot header"
    got=$(sha_of "$1")
    [ "$got" = "$2" ] || die "image SHA-256 $got does not match expected $2"
}

stage_image() {
    # Copies $1 (validated, sha $2) into a fresh tmpfs dir, pads with zeros to the exact
    # partition size and prints "<stage-file> <sha-of-padded-stage>".
    grep -q '^[^ ]* /dev tmpfs ' /proc/mounts || die "/dev is not tmpfs; no staging"
    sdir=$(mktemp -d /dev/woaq2q.XXXXXX) || die "mktemp failed"
    stage="$sdir/boot.img"
    cat "$1" > "$stage" || die "staging copy failed"
    isize=$(stat -c %s "$1")
    if [ "$isize" -lt "$BOOT_SIZE" ]; then
        truncate -s "$BOOT_SIZE" "$stage" || die "padding failed"
        tail_nonzero=$(tail -c +$((isize + 1)) "$stage" | tr -d '\000' | wc -c)
        [ "$tail_nonzero" -eq 0 ] || die "padding is not zero"
    fi
    [ "$(stat -c %s "$stage")" = "$BOOT_SIZE" ] || die "staged size wrong"
    [ "$(head -c "$isize" "$stage" | sha256sum | { read a b; echo "$a"; })" = "$2" ] || die "staged copy differs from image"
    echo "$stage $(sha_of "$stage")"
}

backup_current() {
    # Backs up the full current boot partition; prints "<file> <sha>".
    label=$1
    mkdir -p "$BACKUPS" || die "cannot create $BACKUPS"
    out="$BACKUPS/$label-$(date -u +%Y%m%dT%H%M%SZ).img"
    [ ! -e "$out" ] || die "$out already exists"
    dd if="$BOOT_NODE" of="$out" bs=$BLOCK count=$BOOT_BLOCKS 2>/dev/null || die "backup read failed"
    [ "$(stat -c %s "$out")" = "$BOOT_SIZE" ] || die "backup size wrong"
    bsha=$(sha_of "$out")
    psha=$(sha_of "$BOOT_NODE")
    [ -n "$bsha" ] && [ "$bsha" = "$psha" ] || die "backup hash $bsha differs from partition $psha"
    echo "$bsha  $(basename "$out")" > "$out.sha256"
    sync
    log "backup $out $bsha"
    echo "$out $bsha"
}

write_boot() {
    # The only write in this script. $1 staged full-size image, $2 its sha256.
    check_device
    resolve_boot
    [ "$(stat -c %s "$1")" = "$BOOT_SIZE" ] || die "stage size changed"
    [ "$(sha_of "$1")" = "$2" ] || die "stage hash changed"
    log "write boot $BOOT_NODE from $1 sha $2"
    dd if="$1" of="$BOOT_NODE" bs=$BLOCK count=$BOOT_BLOCKS conv=fsync 2>/dev/null || die "dd to boot failed; DO NOT REBOOT, restore from backup"
    sync
    after=$(sha_of "$BOOT_NODE")
    if [ "$after" != "$2" ]; then
        log "READBACK MISMATCH $after != $2"
        die "READBACK MISMATCH ($after != $2). DO NOT REBOOT. Restore a backup first."
    fi
    log "readback ok $after"
    echo "READBACK_OK $after"
}

cleanup_stage() {
    [ -n "${1:-}" ] && case "$1" in /dev/woaq2q.*/boot.img) rm -f "$1"; rmdir "${1%/boot.img}" 2>/dev/null ;; esac
}

do_reboot() {
    sync
    if [ "$(getprop sys.boot_completed)" = 1 ] && [ -x /system/bin/svc ]; then
        log "reboot requested"
        /system/bin/svc power reboot
    else
        echo "NOTE: not in booted Android; reboot manually"
    fi
}

act_check() {
    check_device
    resolve_boot
    echo "DEVICE_OK model=$MODEL device=$DEVICE bootloader=$(getprop ro.boot.bootloader)"
    echo "BOOT_OK $BOOT_LINK -> $BOOT_NODE size=$BOOT_SIZE"
    if [ -L "$WIN_LINK" ]; then
        ( resolve_win && echo "WIN_OK $WIN_LINK -> $WIN_NODE size=$WIN_SIZE" ) || echo "WIN_BAD"
    else
        echo "WIN_MISSING"
    fi
}

act_status() {
    act_check
    cur=$(sha_of "$BOOT_NODE")
    echo "BOOT_SHA256 $cur"
    kind=$(classify "$cur")
    echo "BOOT_CONTENT $kind"
    if [ "$kind" = uefi ]; then echo "BOOT_UEFI $(uefi_label "$cur")"; fi
    if grep -q " $MNT " /proc/mounts; then echo "WIN_MOUNTED_RO $MNT"; else echo "WIN_NOT_MOUNTED"; fi
}

act_backup() {
    check_device
    resolve_boot
    cur=$(sha_of "$BOOT_NODE")
    kind=$(classify "$cur")
    [ "$kind" != uefi ] || die "boot currently holds a UEFI image ($cur), not Android; nothing to back up as Android"
    bk=$(backup_current android-boot) || die "${bk#ERROR: }"
    echo "BACKUP_OK $bk"
}

act_list() {
    dir=$1
    for f in "$dir"/*.img; do
        [ -f "$f" ] || continue
        h=$(sidecar_sha "$f")
        [ -n "$h" ] && echo "ITEM $(basename "$f") $h $(stat -c %s "$f")"
    done
}

flash_validated() {
    # $1 validated image, $2 its sha256, $3 kind (uefi|android). Stage, back up the current
    # boot, write, ONE readback. Prints the staged full-partition sha256 (STAGED <sha>).
    st=$(stage_image "$1" "$2") || die "${st#ERROR: }"
    stage=${st% *}; staged=${st##* }
    is_hex64 "$staged" || die "staging produced no hash"
    cur=$(sha_of "$BOOT_NODE")
    if [ "$cur" = "$staged" ]; then
        cleanup_stage "$stage"
        echo "ALREADY_FLASHED $cur"
    else
        if [ "$(classify "$cur")" = uefi ]; then label=uefi-boot; else label=android-boot; fi
        bk=$(backup_current "$label") || { cleanup_stage "$stage"; die "${bk#ERROR: }"; }
        echo "BACKUP_OK $bk"
        write_boot "$stage" "$staged"
        cleanup_stage "$stage"
    fi
    remember "$3" "$staged"
    echo "STAGED $staged"
}

act_quickboot() {
    name=${1:-}
    reboot_flag=${2:-}
    safe_name "$name" || die "invalid UEFI file name"
    img="$UEFI_DIR/$name"
    want=$(sidecar_sha "$img")
    check_device
    resolve_boot
    validate_image "$img" "$want"
    flash_validated "$img" "$want" uefi
    case "$(uefi_label "$want")" in
        daily-data-sensors) echo "UEFI daily 4918dd5b (cam3: GPU, touch, Wi-Fi, BT, USB, modem/datos, sensores, audio/mic, eSIM, SPU/huella, menu Vol+ a TWRP, camaras Stage 3b/4)" ;;
        eu3e-fallback) echo "UEFI fallback EU3e (no mobile data, no sensors)" ;;
        *) echo "UEFI is not a pinned image (own risk)" ;;
    esac
    if [ "$reboot_flag" = "--reboot" ]; then do_reboot; fi
}

act_quickboot_pinned() {
    # Pinned switch: exactly one .img in the UEFI dir whose .sha256 is the pinned hash; then the
    # normal quickboot path (validation of the file hash itself, stage, backup, write, ONE readback).
    case "${1:-}" in
        daily) pin=$DAILY_UEFI_SHA ;;
        eu3e) pin=$EU3E_UEFI_SHA ;;
        *) die "quickboot-pinned expects 'daily' or 'eu3e'" ;;
    esac
    found=''; count=0
    for f in "$UEFI_DIR"/*.img; do
        [ -f "$f" ] || continue
        [ "$(sidecar_sha "$f")" = "$pin" ] || continue
        found=$(basename "$f"); count=$((count + 1))
    done
    [ "$count" -eq 1 ] || die "need exactly one image with .sha256 = $pin in $UEFI_DIR (found $count)"
    [ "$(stat -c %s "$UEFI_DIR/$found")" = "$BOOT_SIZE" ] || die "pinned image $found is not $BOOT_SIZE bytes"
    act_quickboot "$found" "${2:-}"
}

act_restore() {
    name=${1:-}
    safe_name "$name" || die "invalid backup file name"
    img="$BACKUPS/$name"
    want=$(sidecar_sha "$img")
    check_device
    resolve_boot
    validate_image "$img" "$want"
    for h in $(uefi_hashes); do
        [ "$h" != "$want" ] || die "$name is a UEFI image; restore expects an Android boot backup"
    done
    flash_validated "$img" "$want" android
}

act_mount_ro() {
    check_device
    resolve_win
    if grep -q " $MNT " /proc/mounts; then
        grep " $MNT " /proc/mounts | grep -q ' ro[ ,]' || die "$MNT is mounted but not read-only"
        echo "WIN_MOUNTED_RO $MNT"
        return 0
    fi
    mkdir -p "$MNT" || die "mkdir $MNT failed"
    if grep -qw ntfs3 /proc/filesystems; then fstype=ntfs3; elif grep -qw ntfs /proc/filesystems; then fstype=ntfs; else die "kernel has no NTFS driver"; fi
    mount -t "$fstype" -o ro,nosuid,nodev,noexec "$WIN_NODE" "$MNT" || die "mount -t $fstype ro failed"
    grep " $MNT " /proc/mounts | grep -q ' ro[ ,]' || { umount "$MNT"; die "mount is not read-only; unmounted"; }
    log "mounted $WIN_NODE ro at $MNT ($fstype)"
    echo "WIN_MOUNTED_RO $MNT $fstype"
}

act_umount() {
    if grep -q " $MNT " /proc/mounts; then
        umount "$MNT" || die "umount failed"
        log "unmounted $MNT"
    fi
    echo "WIN_NOT_MOUNTED"
}

need_root
action=${1:-}
[ $# -gt 0 ] && shift
case "$action" in
    check) act_check ;;
    status) act_status ;;
    backup) act_backup ;;
    list-uefi) act_list "$UEFI_DIR" ;;
    list-backups) act_list "$BACKUPS" ;;
    quickboot) act_quickboot "$@" ;;
    quickboot-pinned) act_quickboot_pinned "$@" ;;
    restore) act_restore "$@" ;;
    mount-ro) act_mount_ro ;;
    umount) act_umount ;;
    *) die "unknown action '$action'" ;;
esac
