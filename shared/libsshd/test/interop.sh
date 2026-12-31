#!/bin/bash
# interop.sh SERVER [CLIENTS] -- runs the Unix build of MacShell Server
# and checks it with every SSH client found:
#
#   OpenSSH ssh/sftp/scp, curl (libssh2), paramiko, asyncssh,
#   PuTTY plink/pscp/psftp, Dropbear dbclient
#
# CLIENTS is a folder with extra clients: CLIENTS/root/usr/bin (PuTTY,
# Dropbear, from "apt-get download putty-tools dropbear-bin" unpacked
# with dpkg-deb -x) and CLIENTS/py (pip install --target: paramiko,
# asyncssh, ssh-audit). Missing clients are skipped and listed.
# Exit status 0 only if every check that ran passed.
set -u
SERVER=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
X=${2:-}
PORT=${PORT:-2299}
W=$(mktemp -d "${TMPDIR:-/tmp}/sshd-interop.XXXXXX")
cd "$W" || exit 1
fail=0 pass=0 skipped=""
ok()   { pass=$((pass + 1)); echo "ok   $1"; }
bad()  { fail=$((fail + 1)); echo "FAIL $1"; }
check() { if eval "$2" >/dev/null 2>&1; then ok "$1"; else bad "$1"; fi; }
skip() { skipped="$skipped $1"; }
[ -n "$X" ] && PATH=$X/root/usr/bin:$PATH && export PYTHONPATH=$X/py

ssh-keygen -q -t ed25519 -N "" -f idkey -C test </dev/null
mkdir -p srv files
cp "$SERVER" srv/server
printf 'port %s\npassword pw-%s\nkey %s\n' "$PORT" "$$" "$(cat idkey.pub)" > "srv/MacShell SSH Settings"
PW=pw-$$
(cd srv && { ./server 2>&1 & echo $! > ../server.pid; wait; } | head -c 1000000 > server.log) &
for i in $(seq 50); do ssh-keyscan -t ed25519 -p "$PORT" 127.0.0.1 >known 2>/dev/null && [ -s known ] && break; sleep 0.2; done
sed -i "s/^\[127.0.0.1\]:$PORT/[127.0.0.1]:$PORT/" known
F=$W/files
head -c 3000000 /dev/urandom > up.bin
python3 -c "import sys; sys.stdout.buffer.write(bytes(range(256))*64)" > allbytes.bin
: > empty.bin
sleep 1.1                       # the server takes one new connection a second
pause() { sleep 1.05; }

# ---- OpenSSH ----
O="-o StrictHostKeyChecking=yes -o UserKnownHostsFile=$W/known -o BatchMode=yes -o IdentitiesOnly=yes -i $W/idkey"
S="ssh $O -p $PORT mac@127.0.0.1"
check "openssh: exec"                 '[ "$($S echo hello)" = hello ]'; pause
check "openssh: exit status 1"        '$S false; [ $? = 1 ]'; pause
check "openssh: exit status 127"      '$S nosuchcmd; [ $? = 127 ]'; pause
check "openssh: no post-quantum warning" '! $S echo x 2>&1 | grep -qi "post-quantum\|warn"'; pause
for k in mlkem768x25519-sha256 curve25519-sha256 curve25519-sha256@libssh.org; do
	check "openssh: kex $k" '[ "$($S -o KexAlgorithms=$k echo k)" = k ]'; pause
done
check "openssh: big output (3 MB base64)" 'base64 -w 76 up.bin > big.txt; $S cat $W/big.txt | cmp - big.txt'; pause
check "openssh: script on stdin, no pty" '[ "$(printf "echo one\necho two\n" | $S -T)" = "$(printf "one\ntwo")" ]'; pause
check "openssh: 400 long stdin lines, all words intact" 'for i in $(seq 100 499); do echo "echo \"$i /Macintosh/Desktop Folder/data archive/7.6.1/CD Extras/QuickDraw 3D Extras/Cumulus 2.5 for QuickDraw 3D/Docs/X$i\""; done > many.txt; sed "s/^echo \"//; s/\"\$//" many.txt > many.want; $S -T < many.txt | cmp - many.want'; pause
check "openssh: quoted redirection target" '$S "echo q > \"$F/a b\"" && [ "$(cat "$F/a b")" = q ]'; pause
check "openssh: pty session" '(sleep 1; printf "echo pty-ok\r"; sleep 1; printf "exit\r"; sleep 1) | $S -tt | grep -q "^pty-ok"'; pause
check "openssh: SetEnv refused politely" '[ "$($S -o SetEnv=FOO=1 echo e)" = e ]'; pause
check "openssh: -A agent request refused politely" '[ "$($S -A echo a)" = a ]'; pause
check "openssh: -L forward refused, session works" '[ "$($S -L 23456:127.0.0.1:1 echo f)" = f ]'; pause
check "openssh: password login" 'printf "#!/bin/sh\necho $PW\n" > ap; chmod +x ap; [ "$(SSH_ASKPASS=$W/ap SSH_ASKPASS_REQUIRE=force DISPLAY=:0 ssh -o StrictHostKeyChecking=yes -o UserKnownHostsFile=$W/known -o PubkeyAuthentication=no -p $PORT mac@127.0.0.1 echo pw)" = pw ]'; pause
check "openssh: wrong password refused" 'printf "#!/bin/sh\necho nope\n" > ap2; chmod +x ap2; ! SSH_ASKPASS=$W/ap2 SSH_ASKPASS_REQUIRE=force DISPLAY=:0 ssh -o StrictHostKeyChecking=yes -o UserKnownHostsFile=$W/known -o PubkeyAuthentication=no -o NumberOfPasswordPrompts=2 -p $PORT mac@127.0.0.1 echo no'; pause
check "openssh: unknown key refused" 'ssh-keygen -q -t ed25519 -N "" -f other </dev/null; ! ssh -o StrictHostKeyChecking=yes -o UserKnownHostsFile=$W/known -o BatchMode=yes -o IdentitiesOnly=yes -i $W/other -p $PORT mac@127.0.0.1 echo no'; pause
check "openssh: rsa key skipped, ed25519 used" 'ssh-keygen -q -t rsa -b 2048 -N "" -f rsakey </dev/null; [ "$(ssh $O -i $W/rsakey -p $PORT mac@127.0.0.1 echo r)" = r ]'; pause
SF="sftp $O -P $PORT -b - mac@127.0.0.1"
check "openssh: sftp put/get/mkdir/rename/rm" "printf 'cd $F\nput up.bin\nmkdir d\nrename up.bin d/x.bin\nget d/x.bin down.bin\nls -l d\nrm d/x.bin\nrmdir d\n' | $SF && cmp up.bin down.bin && [ ! -e $F/d ]"; pause
check "openssh: sftp all byte values" "printf 'put allbytes.bin $F/ab\nget $F/ab ab2\n' | $SF && cmp allbytes.bin ab2"; pause
check "openssh: sftp empty file" "printf 'put empty.bin $F/e\nget $F/e e2\n' | $SF && cmp empty.bin e2"; pause
check "openssh: sftp missing file is an error" "! printf 'get $F/nosuch x\n' | $SF"; pause
check "openssh: scp up and down" "scp $O -P $PORT up.bin mac@127.0.0.1:$F/s.bin && scp $O -P $PORT mac@127.0.0.1:$F/s.bin s2.bin && cmp up.bin s2.bin"; pause
check "openssh: rekey every 32K, down" "scp $O -o RekeyLimit=32K -P $PORT mac@127.0.0.1:$F/s.bin r1.bin && cmp up.bin r1.bin"; pause
check "openssh: rekey every 32K, up" "rm -f $F/r2.bin; scp $O -o RekeyLimit=32K -P $PORT up.bin mac@127.0.0.1:$F/r2.bin && cmp up.bin $F/r2.bin"; pause
python3 -c "
import struct
d = open('up.bin','rb').read()[:1000]; n = b'MB test'
h = bytearray(128); h[1] = len(n); h[2:2+len(n)] = n; h[65:73] = b'TEXTttxt'
h[83:87] = struct.pack('>I', len(d)); h[122] = 129; h[123] = 129
c = 0
for x in h[:124]:
    c ^= x << 8
    for _ in range(8): c = (c << 1 ^ 0x1021 if c & 0x8000 else c << 1) & 0xFFFF
h[124:126] = struct.pack('>H', c)
open('mb.bin','wb').write(bytes(h) + d + bytes(-len(d) % 128))"
head -c 1000 up.bin > mb.data
check "macshell: unbin after sftp put" "printf 'put mb.bin $F/mb.bin\n' | $SF && $S unbin $F/mb.bin && cmp mb.data '$F/MB test'"; pause
check "macshell: macbin back" "$S macbin \"'$F/MB test'\" $F/mb2.bin && cmp -i 128 -n 1000 mb.bin $F/mb2.bin" ; pause
check "openssh: rekey during big output" '$S -o RekeyLimit=64K cat $W/big.txt | cmp - big.txt'; pause

# ---- libssh2 (curl) ----
if curl -V 2>/dev/null | grep -q sftp; then
	check "libssh2: sftp download (key)" "curl -s --insecure -u mac: --key idkey --pubkey idkey.pub sftp://127.0.0.1:$PORT$F/s.bin -o c1.bin && cmp up.bin c1.bin"; pause
	check "libssh2: sftp upload (password)" "curl -s --insecure -u mac:$PW -T up.bin sftp://127.0.0.1:$PORT$F/c2.bin && cmp up.bin $F/c2.bin"; pause
else skip curl-libssh2; fi

# ---- paramiko ----
if python3 -c "import paramiko" 2>/dev/null; then
	cat > pm.py <<EOF
import paramiko, sys
c = paramiko.SSHClient()
c.load_host_keys("$W/known")
c.connect("127.0.0.1", $PORT, "mac", key_filename="$W/idkey", look_for_keys=False, allow_agent=False)
i, o, e = c.exec_command("echo paramiko")
assert o.read().strip() == b"paramiko", "exec"
assert o.channel.recv_exit_status() == 0
s = c.open_sftp()
s.put("$W/up.bin", "$F/p.bin")
s.get("$F/p.bin", "$W/p2.bin")
assert open("$W/p2.bin","rb").read() == open("$W/up.bin","rb").read(), "sftp"
assert "p.bin" in s.listdir("$F")
s.close(); c.close()
EOF
	check "paramiko: exec, sftp put/get/listdir" 'python3 pm.py'; pause
else skip paramiko; fi

# ---- asyncssh ----
if python3 -c "import asyncssh" 2>/dev/null; then
	cat > as.py <<EOF
import asyncio, asyncssh
async def main():
    async with asyncssh.connect("127.0.0.1", $PORT, username="mac", client_keys=["$W/idkey"], known_hosts="$W/known") as c:
        r = await c.run("echo asyncssh", check=True)
        assert r.stdout.strip() == "asyncssh"
        r = await c.run("false")
        assert r.exit_status == 1
        async with c.start_sftp_client() as s:
            await s.put("$W/up.bin", "$F/a.bin")
            await s.get("$F/a.bin", "$W/a2.bin")
    assert open("$W/a2.bin","rb").read() == open("$W/up.bin","rb").read()
asyncio.run(main())
EOF
	check "asyncssh: exec, exit status, sftp" 'python3 as.py'; pause
else skip asyncssh; fi

# ---- PuTTY ----
if command -v plink >/dev/null; then
	HK=$(ssh-keygen -lf known -E sha256 | awk '{print $2}')
	P="-batch -hostkey $HK -P $PORT -pw $PW"
	check "putty: plink exec" '[ "$(plink $P mac@127.0.0.1 echo plink | tr -d "\r")" = plink ]'; pause
	check "putty: pscp up and down" "pscp -q $P up.bin mac@127.0.0.1:$F/pt.bin && pscp -q $P mac@127.0.0.1:$F/pt.bin pt2.bin && cmp up.bin pt2.bin"; pause
	check "putty: psftp batch" "printf 'cd $F\nls\nget pt.bin pt3.bin\n' > pb; psftp $P -b pb mac@127.0.0.1 && cmp up.bin pt3.bin"; pause
else skip putty; fi

# ---- Dropbear ----
if command -v dbclient >/dev/null; then
	dropbearconvert openssh dropbear idkey idkey.db >/dev/null 2>&1
	mkdir -p dbhome/.ssh && grep -v "^#" known > dbhome/.ssh/known_hosts
	check "dropbear: dbclient exec" '[ "$(HOME=$W/dbhome dbclient -y -i idkey.db -p $PORT mac@127.0.0.1 echo dropbear)" = dropbear ]'; pause
else skip dropbear; fi

# ---- ssh-audit ----
if [ -n "$X" ] && [ -x "$X/py/bin/ssh-audit" ]; then
	check "ssh-audit: no fail lines" "! python3 $X/py/bin/ssh-audit --skip-rate-test -p $PORT 127.0.0.1 | grep -q '\[fail\]'"; pause
else skip ssh-audit; fi

LONG=$(python3 -c "print('echo ' + 'x' * 1000)")
check "macshell: 1005-char command runs" "[ \"\$($S \"$LONG\" | wc -c)\" = 1001 ]"; pause
TOOLONG=$(python3 -c "print('echo ' + 'x' * 1100)")
check "macshell: too long is refused, not cut" "out=\$($S \"$TOOLONG\"; echo rc=\$?); echo \"\$out\" | grep -q 'too long' && echo \"\$out\" | grep -q rc=2 && ! echo \"\$out\" | grep -q xxxx"; pause
check "macshell: long stdin line is not run" "python3 -c \"print('echo ' + 'z' * 1100); print('echo next')\" | $S 2>/dev/null | grep -q next && ! python3 -c \"print('echo ' + 'z' * 1100)\" | $S 2>/dev/null | grep -q zzzz"; pause
check "server: still up after everything" '[ "$($S echo alive)" = alive ]'; pause
check "server: remote sshd stop ends cleanly" '$S sshd stop && sleep 2 && ! kill -0 "$(cat server.pid)"'
kill "$(cat server.pid)" 2>/dev/null
echo "passed $pass, failed $fail${skipped:+, skipped:$skipped}"
[ $fail = 0 ] && cd / && rm -rf "$W"
[ $fail = 0 ] || echo "kept $W"
exit $((fail > 0))
