#!/bin/sh
# build-nano.sh -- build nano against this project's Mac layers.
#
# nano is VENDORED, in tools/reference/editors/nano/src, so there is
# nothing to fetch. (The default here used to point at
# tools/reference/editors/src/nano-master/src, a fetch.sh unpack
# directory that is not what the CMake build uses -- so this script
# reported "nano source not found" on a tree that builds perfectly.)
#
#     ./tools/build-nano.sh                            host check
#     CC=m68k-apple-macos-gcc ./tools/build-nano.sh     cross build
#
# WHAT THE HOST CHECK IS AND IS NOT WORTH.
#
# It is an offline syntax-and-symbol check that needs no Retro68. It is
# NOT evidence the Mac build works, and it has already been wrong in
# both directions:
#
#   - It PASSED while the cross build failed on struct stat, struct
#     timespec and a conflicting gid_t, because glibc's headers and
#     glibc's include ordering are not newlib's.
#   - It LINKED without opendir, readdir, closedir, basename, dirname
#     or dup2 existing anywhere in this project, because the host libc
#     supplies all six. The cross link is what enumerated them.
#
# The real build is the authority. Prefer:
#     ./build-all-archs.sh
set -e
cd "$(dirname "$0")/.."
B=$(pwd)
CC=${CC:-gcc}
SRC=${NANO_SRC:-tools/reference/editors/nano/src}
OUT=${OUT:-build/nano}

[ -d "$SRC" ] || { echo "nano source not found at $SRC"; exit 1; }

INC="-I$B/shared/libmaccompat/nano -I$B/shared/libmaccompat \
     -I$B/shared/libmaccurses -I$B/shared/libmacscreen -I$SRC"

# posix/ is on the CROSS include path only, and that asymmetry is
# deliberate rather than an oversight. Those shims are written against
# newlib: signal.h's sigset_t, dirent.h's DIR and sys/stat.h's
# #include_next all assume newlib's definitions and newlib's ordering.
# Put them in front of glibc and the host build fails on conflicts
# between the two libcs -- failures that say nothing about the Mac. So
# the host check runs nano against glibc's POSIX headers, which is
# precisely why it cannot see the include-resolution bugs that the real
# build catches. See the note at the top.
if [ "$CC" = "gcc" ]; then
    INC="$INC -I$B/tools/stubs"
else
    INC="-I$B/shared/libmaccompat/posix $INC"
fi

# The filesystem backend behind posixdir.c's opendir and posixfs.c's
# stat: the File Manager when cross-compiling, POSIX on the host. Same
# choice shared/libmacshell/CMakeLists.txt makes for macshellfs.
FSLAYER="shared/libmacshell/procfs.c shared/libmacshell/mactrap.c"
if [ "$CC" = "gcc" ]; then
    FSLAYER="$FSLAYER shared/libmacshell/shellfs_posix.c"
else
    FSLAYER="$FSLAYER shared/libmacshell/shellfs_mac.c \
             shared/libmaccompat/posixfs.c"
fi

# -Wno-implicit matches what the CMake build passes. Without it GCC 14
# makes an implicit declaration a hard ERROR, and this script then
# failed on strcasestr -- which newlib does supply -- while the real
# build compiled the same file without complaint. A check that is
# stricter than the build it stands in for reports failures that are
# not there.
CFLAGS="-std=gnu99 -w -Wno-implicit"

mkdir -p "$OUT"
rm -f "$OUT"/*.o
echo "Compiling nano..."
for f in "$SRC"/*.c; do
    $CC -c $CFLAGS -DHAVE_CONFIG_H $INC "$f" -o "$OUT/$(basename "$f" .c).o"
done
echo "Compiling the support layers..."
for f in shared/libmacscreen/macscreen.c shared/libmaccurses/curses.c \
         shared/libmaccompat/nanocompat.c shared/libmaccompat/posixdir.c \
         shared/libmacshell/shregex.c $FSLAYER; do
    $CC -c $CFLAGS -DMAC_PORT $INC -I$B/shared/libmacshell "$f" \
        -o "$OUT/lay_$(basename "$f" .c).o"
done
if [ "$CC" = "gcc" ]; then
    $CC -c $CFLAGS $INC tools/stubs/stubimpl.c -o "$OUT/lay_stub.o"
fi
echo "Linking..."
$CC "$OUT"/*.o -o "$OUT/nano" 2>&1 | grep -E "undefined" || true
[ -f "$OUT/nano" ] && echo "Built $OUT/nano ($(stat -c%s "$OUT/nano") bytes)"
