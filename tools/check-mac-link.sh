#!/bin/sh
# check-mac-link.sh -- LINK the Mac applications on the host.
#
# Syntax-checking proves a call compiles; it cannot prove the symbol
# resolves. Undefined references to HiWord, LoWord, OpenDeskAcc and
# debugOn all reached real Mac builds because nothing here ever ran the
# linker. This does.
#
# The result is not runnable -- tools/stubs/stubimpl.c does nothing and
# returns zero. The point is only that every symbol has somewhere to
# come from.
set -e
cd "$(dirname "$0")/.."
S=tools/stubs
CC=${CC:-gcc}
FLAGS="-std=c99 -DMAC_PORT -DTARGET_CPU_68K -DMAC_ARCH_STR=\"68k\" -w"
INC="-I$S -Ishared/libnativeui -Ishared/libcommon -Ishared/compat"
COMMON="shared/libcommon/shcolor.c shared/libcommon/debuglog.c shared/libcommon/config.c shared/libcommon/textfile.c $S/stubimpl.c"
MACSHELL=$(ls shared/libmacshell/*.c | grep -v shellfs_posix)
fail=0

try() {
    name=$1; shift
    if $CC $FLAGS $INC "$@" $COMMON -o /tmp/lnk-$name 2>/tmp/lnk-$name.err; then
        echo "  $name: links"
    else
        echo "  $name: FAILED"
        grep -E "undefined reference" /tmp/lnk-$name.err | sed 's/.*undefined reference to /      missing: /' | sort -u | head -6
        fail=1
    fi
}

echo "Linking Mac applications against stub implementations:"
try macshellNative -ImacshellNative -Ishared/libmacshell \
    macshellNative/macshellNative.c shared/libnativeui/transcript_view.c $MACSHELL
try adventureNative -IadventureNative -Ishared/libadventurecore \
    adventureNative/adventureNative.c shared/libnativeui/transcript_view.c \
    shared/libadventurecore/*.c
exit $fail
