#!/bin/sh
# macpull.sh -- copy a folder tree off a Mac running MacShell Server,
# keeping both forks and the Finder info (each file as MacBinary).
#
#   macpull.sh HOST FILES.txt OUTDIR [TMPDIR]
#
# FILES.txt: one Mac path per line, as `find PATH -type f` prints them.
# OUTDIR gets N.bin for line N and manifest.txt ("N<TAB>path").
# TMPDIR is a folder on the Mac for the MacBinary copies on their way
# (default /Macintosh/macpull); it is emptied after each batch.
# A file already fetched (OUTDIR/N.bin there) is skipped, so a cut run
# can be started again. Failures go to OUTDIR/failed.txt.
#
# SSH_OPTS as for macpush.sh. The server takes one client at a time and
# one new connection a second, so each step waits a little.
set -u
HOST=$1 LIST=$2 OUT=$3 TMP=${4:-/Macintosh/macpull}
BATCH=${BATCH:-40}
SSH_OPTS=${SSH_OPTS:-}
mkdir -p "$OUT/logs"
W=$(mktemp -d) || exit 1
trap 'rm -rf "$W"' EXIT

pause() { sleep 1.3; }
# ssh exits 255 when it cannot connect: an old Mac may still be closing
# the last session. Try again a few times, waiting longer.
ssh_retry() {
    for t in 1 2 3 4 5; do
        pause
        ssh $SSH_OPTS "$HOST" < "$1" > "$2" 2>&1 && return 0
        [ $? -ne 255 ] && return 1
        sleep $((t * 2))
    done
    return 1
}
# whole: the file is as long as its MacBinary header says
whole() {
    python3 -c '
import struct, sys
b = open(sys.argv[1], "rb").read()
dl, rl = struct.unpack(">II", b[83:91]) if len(b) >= 128 else (0, 0)
ok = len(b) >= 128 and b[0] == 0 and b[74] == 0 and \
     len(b) >= 128 + (dl + 127) // 128 * 128 + rl
sys.exit(0 if ok else 1)' "$1" 2>/dev/null
}
q() { printf '"%s"' "$(printf %s "$1" | sed 's/"/\\"/g')"; }

pause
ssh $SSH_OPTS "$HOST" "mkdir $(q "$TMP")" >/dev/null 2>&1

awk '{ printf "%d\t%s\n", NR, $0 }' "$LIST" > "$OUT/manifest.txt"
: > "$OUT/failed.txt"
total=$(wc -l < "$LIST")
n=0
while [ $n -lt "$total" ]; do
    first=$((n + 1)) last=$((n + BATCH))
    [ $last -gt "$total" ] && last=$total
    : > "$W/cmds" ; : > "$W/get" ; : > "$W/rm"
    awk -F'\t' -v a=$first -v b=$last 'NR>=a && NR<=b' "$OUT/manifest.txt" |
    while IFS="$(printf '\t')" read -r i p; do
        [ -s "$OUT/$i.bin" ] && continue
        echo "macbin $(q "$p") $(q "$TMP/$i.bin")" >> "$W/cmds"
        echo "get $(q "$TMP/$i.bin") $(q "$OUT/$i.bin.part")" >> "$W/get"
        echo "rm $(q "$TMP/$i.bin")" >> "$W/rm"
    done
    n=$last
    [ -s "$W/cmds" ] || continue
    ssh_retry "$W/cmds" "$W/macbin.out"
    cp "$W/macbin.out" "$OUT/logs/$first.txt" 2>/dev/null
    # fetch; then fetch again what is missing (a refused connection
    # loses the whole session)
    for t in 1 2 3 4; do
        : > "$W/get2"
        while IFS= read -r line; do
            f=$(printf %s "$line" | sed 's/.*"\(.*\)"$/\1/')
            whole "$f" || { rm -f "$f"; echo "$line" >> "$W/get2"; }
        done < "$W/get"
        [ -s "$W/get2" ] || break
        pause
        sleep $((t - 1))
        sftp $SSH_OPTS "$HOST" < "$W/get2" > /dev/null 2>&1
    done
    ssh_retry "$W/rm" /dev/null
    for i in $(seq $first $last); do
        [ -s "$OUT/$i.bin" ] && continue
        f="$OUT/$i.bin.part"
        if whole "$f"; then
            mv "$f" "$OUT/$i.bin"
        else
            rm -f "$f"
            grep -P "^$i\t" "$OUT/manifest.txt" >> "$OUT/failed.txt"
        fi
    done
    echo "$last/$total"
done
