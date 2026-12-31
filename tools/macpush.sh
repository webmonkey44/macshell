#!/bin/sh
# macpush.sh HOST DEST FILE.bin... -- send Mac files to a Mac running
# MacShell's SSH server and unpack them there.
#
# Each FILE.bin is MacBinary (the build writes these). It goes over
# sftp to DEST, a folder on the Mac such as /untitled/PPC, and "unbin -f"
# turns it into the real file with both forks; the .bin is then removed.
# An application that is running cannot be replaced: quit it first.
#
#   tools/macpush.sh mac@my-mac /untitled/PPC build/ppc/*/*-ppc.bin
#
# ssh options (port, key) come from ~/.ssh/config or SSH_OPTS.
set -e
[ $# -ge 3 ] || { echo "usage: $0 HOST DEST FILE.bin..." >&2; exit 2; }
HOST=$1 DEST=$2
shift 2
B=$(mktemp)
trap 'rm -f "$B"' EXIT
CMD=""
for f; do
	n=$(basename "$f")
	printf 'put "%s" "%s/%s"\n' "$f" "$DEST" "$n" >> "$B"
	CMD="$CMD unbin -f \"$DEST/$n\" && rm \"$DEST/$n\";"
done
# shellcheck disable=SC2086
sftp $SSH_OPTS -b "$B" "$HOST" >/dev/null
sleep 1.1		# the server takes one new connection a second
# shellcheck disable=SC2086
ssh $SSH_OPTS "$HOST" "$CMD"
