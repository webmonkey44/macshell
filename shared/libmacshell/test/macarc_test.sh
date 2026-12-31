#!/bin/sh
# macarc_test.sh [SAMPLES] -- tests binhex, unbinhex, unsit, macbin and
# unbin on Unix (see macarc_test.c). Made-up cases always run; with a
# folder of real .hqx/.sit files and unar installed, those are unpacked
# by both and compared fork by fork.
D=$(cd "$(dirname "$0")/.." && pwd)
SAMPLES=${1:+$(cd "$1" && pwd)}
W=$(mktemp -d "${TMPDIR:-/tmp}/macarc.XXXXXX")
pass=0 fail=0
ok()  { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; }
check() { if eval "$2" >/dev/null 2>&1; then ok "$1"; else bad "$1"; fi; }

gcc -O2 -Wall -std=gnu99 -D_DEFAULT_SOURCE -include unistd.h \
	-I"$D" -I"$D/../../platform/common" -I"$D/../libcommon" \
	"$D/test/macarc_test.c" "$D/macarc.c" "$D/macbin.c" -o "$W/t" || exit 1
T=$W/t
cd "$W" || exit 1

# ---- BinHex: run-length edge cases, both forks, round trip ----
python3 - <<'EOF'
import os
cases = {
    'empty': (b'', b''),
    'x90s': (b'\x90' * 700, b'\x90\x90A\x90'),
    'runs': (b'A' * 300 + b'B' + b'C' * 2 + b'D' * 3 + b'\x00' * 256 + b'\x90' + b'\x90A' * 5, b''),
    'random': (os.urandom(70000), os.urandom(3333)),
}
for n, (d, r) in cases.items():
    open(n, 'wb').write(d)
    if r: open(n + '.rsrc', 'wb').write(r)
    open(n + '.finfo', 'wb').write(b'TEXTttxt\x01\x00' + bytes(6))
EOF
mkdir rt
for n in empty x90s runs random; do
	check "binhex round trip: $n" "$T binhex $n $n.hqx && cp $n.hqx rt/ && (cd rt && $W/t unbinhex $n.hqx) && cmp $n rt/$n && { [ ! -s $n.rsrc ] || cmp $n.rsrc rt/$n.rsrc; }"
done
check "binhex: lines are 64 wide" "! awk 'NR>1 && length(\$0)>64' random.hqx | grep -q ."
check "unbinhex: refuses to overwrite" "! (cd rt && $W/t unbinhex runs.hqx)"
check "unbinhex: -f replaces" "(cd rt && $W/t unbinhex -f runs.hqx)"
check "unbinhex: cut short is an error" "head -c 30000 random.hqx > cut.hqx && mkdir c && cp cut.hqx c/ && ! (cd c && $W/t unbinhex cut.hqx)"
python3 -c "b = bytearray(open('random.hqx', 'rb').read()); i = b.index(10, 300) + 10; b[i] = 33 if b[i] != 33 else 35; open('dmg.hqx', 'wb').write(b)"
check "unbinhex: damaged is an error" "mkdir d2 && cp dmg.hqx d2/ && (cd d2 && $W/t unbinhex dmg.hqx | grep -q checksum)"
check "unbinhex: not BinHex" "! $T unbinhex runs"
if command -v unar >/dev/null; then
	check "unar reads our BinHex" "mkdir u && unar -q -nr -k visible -o u random.hqx && cmp random u/random"
fi

# ---- StuffIt: a made-up archive with method 0 and RLE ----
python3 - <<'EOF'
import struct
def crc16(b, c=0):
    for x in b:
        c ^= x
        for _ in range(8): c = c >> 1 ^ 0xA001 if c & 1 else c >> 1
    return c
def rle(d):
    return d.replace(b'\x90', b'\x90\x00')
def entry(name, rm=0, dm=0, data=b'', rsrc=b'', rc=None, dc=None, dlen=None):
    rc = rsrc if rc is None else rc
    dc = data if dc is None else dc
    h = bytearray(112)
    h[0], h[1], h[2] = rm, dm, len(name)
    h[3:3 + len(name)] = name
    h[66:74] = b'TEXTttxt'
    struct.pack_into('>IIII', h, 84, len(rsrc), len(data) if dlen is None else dlen, len(rc), len(dc))
    struct.pack_into('>HH', h, 100, crc16(rsrc), crc16(data))
    struct.pack_into('>H', h, 110, crc16(h[:110]))
    return bytes(h) + rc + dc
body = b''.join([
    entry(b'plain', data=b'hello\n', rsrc=b'RSRC'),
    entry(b'rle', rm=1, dm=1, data=b'x\x90y' * 50, rsrc=b'\x90' * 9, rc=rle(b'\x90' * 9), dc=rle(b'x\x90y' * 50)),
    entry(b'..'),
    entry(b'a/b', data=b'slash'),
    entry(b'dir', rm=0x20, dm=0x20),
    entry(b'inner', dm=0, data=b'in a folder'),
    entry(b'dir2', rm=0x20, dm=0x20),
    entry(b'deep', data=b'two down'),
    entry(b'', rm=0x21, dm=0x21),
    entry(b'', rm=0x21, dm=0x21),
    entry(b'arsenic', dm=15, data=b'zzz', dc=b'zzz'),
    entry(b'secret', dm=0x80, data=b'k' * 16),
    entry(b'bomb', dm=3, dc=b'\x40\x20\x20', dlen=1000000000),
    entry(b'after', data=b'still read'),
])
hdr = bytearray(22)
hdr[0:4] = b'SIT!'
struct.pack_into('>HI', hdr, 4, 14, 22 + len(body))
hdr[10:14] = b'rLau'
hdr[14] = 2
open('made.sit', 'wb').write(bytes(hdr) + body)
# the same inside a MacBinary file, and behind 5000 bytes as in a SEA
open('sea.bin', 'wb').write(b'\x4e\x75' * 2500 + bytes(hdr) + body)
EOF
mkdir out
$T unsit made.sit out > unsit.log 2>&1
check "unsit: plain file, both forks" "[ \"\$(cat out/plain)\" = hello ] && [ \"\$(cat out/plain.rsrc)\" = RSRC ]"
check "unsit: RLE" "python3 -c \"import sys; sys.exit(open('out/rle','rb').read()!=b'x\\x90y'*50 or open('out/rle.rsrc','rb').read()!=b'\\x90'*9)\""
check "unsit: '..' stays inside" "[ -f out/_. ] && [ ! -f ../.. ]"
check "unsit: '/' in a name" "[ \"\$(cat out/a:b)\" = slash ]"
check "unsit: folders" "[ \"\$(cat out/dir/inner)\" = 'in a folder' ] && [ \"\$(cat out/dir/dir2/deep)\" = 'two down' ]"
check "unsit: type and creator" "head -c 8 out/plain.finfo | grep -q TEXTttxt"
check "unsit: unsupported method said" "grep -q 'method 15 (Arsenic) not supported' unsit.log"
check "unsit: encrypted said" "grep -q 'encrypted' unsit.log"
check "unsit: a lying size stops" "grep -q 'bomb: data fork damaged' unsit.log && [ \$(wc -c < out/bomb) -lt 100000 ]"
check "unsit: entries after a skipped one" "[ \"\$(cat out/after)\" = 'still read' ]"
check "unsit: refuses to overwrite" "$T unsit made.sit out | grep -q 'plain exists'"
check "unsit: -l lists" "$T unsit -l made.sit | grep -q 'inner'"
check "unsit: archive inside an application" "mkdir o2; $T unsit sea.bin o2; [ -f o2/dir/dir2/deep ]"
check "unsit: StuffIt 5 is named" "printf 'StuffIt (c)1997-2002 Aladdin' > s5.sit && $T unsit s5.sit | grep -q 'StuffIt 5'"
check "unsit: damaged header" "python3 -c \"b=bytearray(open('made.sit','rb').read()); b[40]^=1; open('dmg.sit','wb').write(b)\" && $T unsit dmg.sit o3 | grep -q damaged"

# ---- real archives, compared with unar ----
if [ -n "$SAMPLES" ] && command -v unar >/dev/null; then
	mkdir s s/h s/mine; cp "$SAMPLES"/*.hqx s/h/ 2>/dev/null; cp "$SAMPLES"/*.sit s/ 2>/dev/null
	cd s || exit 1
	for h in h/*.hqx; do
		[ -f "$h" ] || continue
		unar -q -nr -k visible -o ref -f "$h" >/dev/null 2>&1
		check "unbinhex: $h" "$T unbinhex '$h'"
		rm -f "$h"
	done
	check "unbinhex: all forks match unar" "python3 $D/test/forkcmp.py ref h | tail -1 | grep -q ' 0 differ'"
	cp h/*.sit . 2>/dev/null
	for a in *.sit; do
		[ -f "$a" ] || continue
		b=${a%.sit}
		unar -q -D -k visible -o "ru/$b" -f "$a" >/dev/null 2>&1
		check "unsit = unar: $a" "$T unsit $a 'mine/$b' && python3 $D/test/forkcmp.py 'ru/$b' 'mine/$b'"
	done
	cd "$W" || exit 1
fi

echo "passed $pass, failed $fail"
[ $fail = 0 ] && cd / && rm -rf "$W"
[ $fail = 0 ] || echo "kept $W"
exit $((fail > 0))
