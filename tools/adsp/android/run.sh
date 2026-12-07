#!/system/bin/sh
# idle snapshot -> record (source $1, 24 s, memory only) -> snapshot during capture -> snapshot after
S=${1:-1}; P=/dev/q2qmic
sh $P/cap.sh idle$S
CLASSPATH=$P/rec.dex app_process /dev Rec $S 24 > $P/rec$S.txt 2>&1 &
sleep 6
sh $P/cap.sh rec$S
which tinymix >/dev/null 2>&1 && tinymix > $P/rec$S/tinymix.txt 2>&1
wait
sleep 3
sh $P/cap.sh post$S
cd $P && tar -cf /dev/q2qmic-$S.tar idle$S rec$S post$S rec$S.txt && echo TAR_OK
