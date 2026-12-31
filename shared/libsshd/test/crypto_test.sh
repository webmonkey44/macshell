#!/bin/sh
# crypto_test.sh -- checks sshcrypto.c against Python's hashlib and
# OpenSSL (3.5 or later, for ML-KEM). Run from anywhere.
set -u
T=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/sshcrypto.XXXXXX")
cc -O2 -Wall -I"$T/.." -o "$W/ct" "$T/crypto_test.c" "$T/../sshcrypto.c" "$T/../monocypher.c" || exit 1
cd "$W" || exit 1
fail=0
bad() { echo "FAIL: $1"; fail=1; }
for len in 0 3 55 56 63 64 111 112 127 128 1000 5000; do
	head -c $len /dev/urandom >m
	[ "$(./ct sha256 m)" = "$(python3 -c 'import hashlib,sys;print(hashlib.sha256(open("m","rb").read()).hexdigest())')" ] || bad "sha256 $len"
	[ "$(./ct sha512 m)" = "$(python3 -c 'import hashlib,sys;print(hashlib.sha512(open("m","rb").read()).hexdigest())')" ] || bad "sha512 $len"
done
for i in 1 2 3 4 5; do
	head -c 32 /dev/urandom >seed; head -c $((i * 37)) /dev/urandom >m
	{ printf '\060\056\002\001\000\060\005\006\003\053\145\160\004\042\004\040'; cat seed; } >key.der
	openssl pkey -inform DER -in key.der -out key.pem 2>/dev/null
	openssl pkey -in key.pem -pubout -outform DER 2>/dev/null | tail -c 32 | od -An -tx1 | tr -d ' \n' >pub.ref; echo >>pub.ref
	openssl pkeyutl -sign -rawin -inkey key.pem -in m 2>/dev/null | od -An -tx1 | tr -d ' \n' >sig.ref; echo >>sig.ref
	./ct sign seed m >out
	[ "$(sed -n 1p out)" = "$(cat pub.ref)" ] || bad "ed25519 public $i"
	[ "$(sed -n 2p out)" = "$(cat sig.ref)" ] || bad "ed25519 sign $i"
	[ "$(sed -n 3p out)" = "verify 0" ] || bad "ed25519 verify $i"
	[ "$(sed -n 4p out)" = "verify-bad -1" ] || bad "ed25519 rejects bad $i"
done
for i in 1 2 3 4 5 6 7 8; do
	openssl genpkey -algorithm ML-KEM-768 -out kem.pem 2>/dev/null || { bad "openssl has no ML-KEM"; break; }
	openssl pkey -in kem.pem -pubout -outform DER 2>/dev/null | tail -c 1184 >ek
	./ct encaps ek ctext key || { bad "encaps $i"; continue; }
	openssl pkeyutl -decap -inkey kem.pem -in ctext -secret key.ref 2>/dev/null
	cmp -s key key.ref || bad "ml-kem shared key $i"
done
for bits in 128 256; do
	head -c 48 /dev/urandom >k; head -c 5000 /dev/urandom >m
	key=$(head -c $((bits / 8)) k | od -An -tx1 | tr -d ' \n'); iv=$(tail -c 16 k | od -An -tx1 | tr -d ' \n')
	./ct aesctr k $bits <m >c1
	openssl enc -aes-$bits-ctr -K $key -iv $iv -in m -out c2 2>/dev/null
	cmp -s c1 c2 || bad "aes-$bits-ctr"
done
head -c 32 /dev/urandom >k; head -c 300 /dev/urandom >m
[ "$(./ct hmac k m)" = "$(openssl dgst -sha256 -mac HMAC -macopt hexkey:$(od -An -tx1 k | tr -d ' \n') m | awk '{print $NF}')" ] || bad "hmac-sha256"
if [ $fail = 0 ]; then echo "sshcrypto: all pass"; else echo "sshcrypto: FAILED"; fi
cd / && rm -rf "$W"
exit $fail
