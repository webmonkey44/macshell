#!/bin/sh
# check-mac.sh -- everything that can be checked about the Mac build
# without Retro68 installed. Run this before handing over a change.
#
#   1. compile, with each target's REAL include paths
#   2. link, against stub implementations
#   3. lint the Rez input files
#
# None of this proves the code RUNS, and it cannot catch a Toolbox trap
# that is absent on the target machine. It does catch the four classes
# that have actually reached real builds: missing includes, missing
# include paths, undefined references, and undefined resource types.
set -e
cd "$(dirname "$0")/.."
S=tools/stubs
fail=0

echo "1. Compiling with real include paths"
for spec in \
    "shared/libnativeui/transcript_view.c|-Ishared/libnativeui -Ishared/libcommon -Ishared/compat" \
    "macshellNative/macshellNative.c|-ImacshellNative -Ishared/libmacshell -Ishared/libnativeui -Ishared/libcommon -Ishared/compat" \
    "adventureNative/adventureNative.c|-IadventureNative -Ishared/libadventurecore -Ishared/libnativeui -Ishared/libcommon -Ishared/compat"
do
    f=$(echo "$spec" | cut -d'|' -f1)
    inc=$(echo "$spec" | cut -d'|' -f2)
    if gcc -fsyntax-only -Wall -std=c99 -DMAC_PORT -DTARGET_CPU_68K -I$S $inc "$f" 2>/tmp/cm.err; then
        echo "   $(basename $f): ok"
    else
        echo "   $(basename $f): FAILED"; head -4 /tmp/cm.err; fail=1
    fi
done

echo "2. Linking"
./tools/check-mac-link.sh || fail=1

echo "3. Resource files"
./tools/check-mac-resources.sh || fail=1

exit $fail
