#!/system/bin/sh
# q2q 2026-12-09: Android (Magisk root) capture of the MODEM diag messages of the SIM/eSIM path with the vendor diag_mdlog,
# while the operator/assistant enables and disables the eSIM profile from Settings. Logging and message masks only: the mask file
# holds one 7D 05 request (all runtime message masks MED..FATAL); no NV, EFS or SPC command, nothing written outside tmpfs.
# Everything lives in tmpfs /dev/q2qdiag; run_modem_diag.sh pulls one tar and removes the directory.
# usage: modem_diag.sh check | start | stop
D=/dev/q2qdiag
bin() { for b in /vendor/bin/diag_mdlog /system/bin/diag_mdlog /system/vendor/bin/diag_mdlog; do [ -x "$b" ] && { echo "$b"; return; }; done; }
case "$1" in
check)
    B=$(bin); echo "diag_mdlog=${B:-absent}"; [ -n "$B" ] && sha256sum "$B"
    ls -la /dev/diag 2>&1
    echo "running diag_mdlog: $(pidof diag_mdlog)"
    echo "selinux=$(getenforce) id=$(id -u)"
    ;;
start)
    B=$(bin); [ -n "$B" ] || { echo NO_DIAG_MDLOG; exit 4; }
    [ -z "$(pidof diag_mdlog)" ] || { echo "ANOTHER_DIAG_MDLOG_RUNNING $(pidof diag_mdlog): not touched"; exit 5; }
    [ -s $D/uim.cfg ] || { echo NO_MASK_FILE; exit 6; }
    # 2026-12-09: with a root-only 0700 directory diag_mdlog fell back to its default /storage/emulated/0/diag_logs (userdata).
    # The tmpfs directories are opened to it (tmpfs only), and the start is aborted if it writes anywhere outside $D.
    mkdir -p $D/log; chmod 0777 $D $D/log
    DL=/data/media/0/diag_logs; [ -e $DL ] && DLPRE=1 || DLPRE=0
    nohup "$B" -f $D/uim.cfg -o $D/log -s 48 -n 3 > $D/mdlog.out 2>&1 &
    echo $! > $D/mdlog.pid
    sleep 5
    P=$(cat $D/mdlog.pid)
    OUTSIDE=$(ls -l /proc/$P/fd 2>/dev/null | grep -- '-> /' | grep -v -e "-> $D/" -e '-> /dev/pmsg0' -e '-> /dev/null' -e '-> /dev/__properties__' | head -3)
    if [ -n "$OUTSIDE" ] || { [ $DLPRE = 0 ] && [ -e $DL ]; }; then
        kill -INT $P 2>/dev/null; sleep 2; kill $P 2>/dev/null
        [ $DLPRE = 0 ] && rm -rf $DL
        echo "ABORTED: diag_mdlog wrote outside $D: $OUTSIDE (diag_logs pre-existed=$DLPRE, removed if new)"; exit 7
    fi
    nohup logcat -b radio -b main -v threadtime > $D/radio.txt 2>/dev/null &
    echo $! > $D/logcat.pid
    echo "started mdlog pid $P alive=$( [ -d /proc/$P ] && echo 1 || echo 0 ); files: $(find $D/log -type f 2>/dev/null | head -5)"
    ;;
stop)
    for p in mdlog logcat; do
        [ -s $D/$p.pid ] || continue
        P=$(cat $D/$p.pid); kill -INT "$P" 2>/dev/null
        i=0; while [ -d /proc/$P ] && [ $i -lt 20 ]; do sleep 0.5; i=$((i+1)); done
        [ -d /proc/$P ] && kill "$P" 2>/dev/null
        echo "$p stopped (waited $i)"
    done
    find $D/log -type f -exec ls -la {} \; 2>/dev/null | head -20
    cd $D && tar -cf $D/cap.tar log radio.txt mdlog.out 2>/dev/null; ls -la $D/cap.tar
    ;;
*) echo "usage: $0 check|start|stop"; exit 2 ;;
esac
