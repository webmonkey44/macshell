#!/bin/sh
# make-combined-disk.sh -- one disk image with everything on it.
#
# Builds a single HFS volume containing every application from both
# architectures, sorted into folders:
#
#     BSD Games:68k:      Adventure, Wump, SpiRHunt, Tetris, MacShell
#                         and the Native variants
#     BSD Games:PPC:      the same for PowerPC
#     BSD Games:Data:     campaign files and macmodels.json
#
# Mount it as a HARD DISK, not a floppy -- it is far larger than
# 1.44MB. Basilisk II and SheepShaver take it as a hard disk volume;
# Mini vMac handles it if built with a large enough disk limit.
#
# Applications are copied with `hcopy -m`: MacBinary preserves the
# RESOURCE FORK, without which a Classic application will not launch.
# Data files are copied with -r (raw), since they have no resource
# fork to keep.
set -e
cd "$(dirname "$0")/.."
ROOT=$(pwd)
OUT=${1:-build/BSD-Games-All.dsk}
SIZE_MB=${SIZE_MB:-40}

for t in hformat hmount hcopy humount hmkdir hcd; do
    command -v $t >/dev/null 2>&1 || {
        echo "error: $t not found. Install hfsutils (apt install hfsutils)." >&2
        exit 1
    }
done

if [ ! -d build/68k ] && [ ! -d build/ppc ]; then
    echo "error: no Mac builds found. Run ./build-all-archs.sh first." >&2
    exit 1
fi

mkdir -p "$(dirname "$OUT")"
rm -f "$OUT"

# hformat wants the size in 512-byte blocks.
BLOCKS=$((SIZE_MB * 1024 * 1024 / 512))
echo "Creating ${SIZE_MB}MB volume: $OUT"
dd if=/dev/zero of="$OUT" bs=512 count=$BLOCKS status=none
VOLNAME="BSD Games"
hformat -l "$VOLNAME" "$OUT" >/dev/null

# hfsutils keeps its notion of the mounted volume in $HOME/.hcwd, and
# $HOME is the only way to point it elsewhere -- hfsutils 3.2.6 has no
# HCWD variable, which is what this used to set and why the isolation
# did nothing. Moving HOME keeps this run from colliding with the disk
# steps of a parallel build, and from leaving a stale mount behind in
# the real home directory afterwards. See tools/add-datafiles.sh.
HFS_STATE=$(mktemp -d)
HOME=$HFS_STATE
export HOME
trap 'rm -rf "$HFS_STATE"' EXIT
hmount "$OUT" >/dev/null

copied=0
copy_arch() {
    arch=$1; label=$2
    [ -d "build/$arch" ] || return 0
    # Return to the volume root by NAME. `hcd :` does not do it --
    # it leaves the working directory where it is, which nested PPC
    # and Data inside the 68k folder.
    hcd "$VOLNAME:" >/dev/null
    hmkdir "$label" 2>/dev/null || true
    hcd "$label" >/dev/null
    echo "  $label:"
    # A Retro68 application is the .bin (MacBinary) beside the target.
    #
    # CMakeFiles/ is excluded: CMake's compiler-probe artifacts
    # (CMakeDetermineCompilerABI_C and friends) are .bin files too and
    # are not applications, so they were being picked up and failing to
    # copy. Anything under CMakeFiles is build machinery, never output.
    for bin in $(find "build/$arch" -name "*.bin" \
                      ! -name "*.code.bin" ! -name "*.rsrc.bin" \
                      ! -path "*/CMakeFiles/*" | sort); do
        name=$(basename "$bin" .bin)

        if hcopy -m "$bin" ":$name" 2>/dev/null; then
            echo "    $name"
            copied=$((copied + 1))
        else
            echo "    $name -- copy FAILED" >&2
        fi
    done
}

copy_arch 68k "68k"
copy_arch ppc "PPC"

# Data files the applications read from beside themselves.
hcd "$VOLNAME:" >/dev/null
hmkdir "Data" 2>/dev/null || true
hcd "Data" >/dev/null
echo "  Data:"
for f in campaigns/*.dat shared/libmacshell/*.json; do
    [ -f "$f" ] || continue
    if hcopy -r "$f" ":$(basename $f)" 2>/dev/null; then
        echo "    $(basename $f)"
    fi
done

humount >/dev/null

echo
echo "$copied application(s) on $OUT"
echo "Mount as a HARD DISK, not a floppy."
