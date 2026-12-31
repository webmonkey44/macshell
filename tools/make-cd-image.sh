#!/bin/sh
# make-cd-image.sh -- a burnable CD image with everything on it.
#
# WHAT IT MAKES
# A HYBRID HFS / ISO 9660 image: one disc with two filesystems that
# share the same data blocks. A Macintosh sees the HFS side -- a real
# HFS volume with resource forks, types and creators intact, mounted
# by the plain Apple CD-ROM driver on any System from 6 up, no ISO
# 9660 File Access extension needed. Everything else (Linux, Windows,
# a modern Mac, the burning software) sees an ordinary ISO 9660 disc it
# can verify and burn without complaint.
#
# WHY NOT JUST BURN THE .dsk
# You can: an HFS volume image written to a CD-R IS an HFS CD, and
# Apple's own discs were exactly that. But a raw HFS image is an
# unknown filesystem to every burning tool and host OS, so it cannot be
# checked before burning or browsed afterwards, and some burners refuse
# an image that is not a recognisable disc format. The hybrid costs
# nothing on the Mac side and removes all of that.
#
# The layout matches make-combined-disk.sh -- :68k:, :PPC:, :Data: --
# so the two images are interchangeable; this one is for the machine
# with a CD drive and no way to mount a disk image.
#
# Applications go in as MacBinary (the .bin beside each target).
# genisoimage's --macbin unwraps them onto the HFS side with both forks
# and the Finder info, and puts data fork plus an associated resource
# file on the ISO side per Apple's ISO 9660 extensions. Data files go
# in raw, typed TEXT/ttxt so a double-click on the Mac opens them in
# SimpleText.
#
# ALWAYS EXITS 0 when the tools are missing, saying so: the CD image is
# a convenience on top of a finished build, not part of it.
set -e
cd "$(dirname "$0")/.."
OUT=${1:-build/MacShell.iso}
VOLNAME="MacShell"

# genisoimage (cdrkit) and mkisofs (cdrtools) take the same options
# for everything used here; whichever is installed will do.
MKISO=
for t in genisoimage mkisofs; do
    if command -v $t >/dev/null 2>&1; then MKISO=$t; break; fi
done
if [ -z "$MKISO" ]; then
    echo "make-cd-image: genisoimage/mkisofs not found; no CD image made."
    echo "  (Debian/Ubuntu: apt install genisoimage)"
    exit 0
fi

if [ ! -d build/68k ] && [ ! -d build/ppc ]; then
    echo "error: no Mac builds found. Run ./build-all-archs.sh first." >&2
    exit 1
fi

# A staging tree, laid out exactly as the disc will be. genisoimage
# takes a directory, so the whole image is described by what is put
# here; nothing is mounted and nothing has shared state to collide on
# under a parallel build.
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE" "$STAGE.map"' EXIT

copied=0
stage_arch() {
    arch=$1; label=$2
    [ -d "build/$arch" ] || return 0
    mkdir -p "$STAGE/$label"
    echo "  $label:"
    # Same selection as make-combined-disk.sh: the MacBinary beside each
    # target, never the .code.bin / .rsrc.bin intermediates and never
    # CMake's compiler probes under CMakeFiles/, which are .bin too.
    for bin in $(find "build/$arch" -name "*.bin" \
                      ! -name "*.code.bin" ! -name "*.rsrc.bin" \
                      ! -path "*/CMakeFiles/*" | sort); do
        name=$(basename "$bin" .bin)
        cp "$bin" "$STAGE/$label/$name.bin"
        echo "    $name"
        copied=$((copied + 1))
    done
}

stage_arch 68k "68k"
stage_arch ppc "PPC"

# Data: only files git tracks. The Adventure packs that may not be
# redistributed (.gitignore) can sit in campaigns/ locally; they must
# never reach the disc.
mkdir -p "$STAGE/Data"
echo "  Data:"
for f in $(git ls-files 'campaigns/*.dat' 'shared/libmacshell/*.json'); do
    cp "$f" "$STAGE/Data/"
    echo "    $(basename "$f")"
done
for f in mcdonald551.dat long751.dat; do
    if [ -e "$STAGE/Data/$f" ]; then
        echo "error: $f may not be redistributed" >&2
        exit 1
    fi
done

cp "tools/cd/Read Me.txt" "$STAGE/Read Me.txt"

mkdir -p "$STAGE/Licences"
cp tools/cd/Licences/* "$STAGE/Licences/"
cp tools/reference/editors/nano-COPYING.txt "$STAGE/Licences/GPL-3.0 (nano).txt"
cp campaigns/woods430-COPYRIGHT.txt "$STAGE/Licences/woods430 copyright.txt"
cp shared/libsshd/MONOCYPHER-LICENCE.md "$STAGE/Licences/Monocypher.txt"

# The reference PDFs, if make-docs.py has made them.
if ls build/*-reference.pdf >/dev/null 2>&1; then
    mkdir -p "$STAGE/Documentation"
    cp build/*-reference.pdf "$STAGE/Documentation/"
fi

# Documents get Mac line ends (CR), so SimpleText shows them right.
# Both sides of a hybrid share the same bytes, so this is done here;
# genisoimage cannot translate one side only. The data files keep LF:
# the programs read those.
find "$STAGE" -maxdepth 2 -name "*.txt" | while IFS= read -r f; do
    tr '\n' '\r' < "$f" > "$f.cr" && mv "$f.cr" "$f"
done

# Types and creators by extension.
MAP="$STAGE.map"
cat > "$MAP" <<'MAPEOF'
.txt  Raw  'ttxt'  'TEXT'  "Text"
.pdf  Raw  'CARO'  'PDF '  "PDF"
MAPEOF

mkdir -p "$(dirname "$OUT")"
rm -f "$OUT"

# -hfs          the hybrid
# -part         an Apple partition map as well. Without it the HFS
#               volume is found only by its signature, which current
#               drivers manage; genisoimage's own manual says "some
#               older Macintosh CD-ROM drivers need an HFS partition
#               table to be able to recognize a hybrid CD-ROM", and a
#               vintage machine is the whole audience for this disc.
#               Pressed Apple CDs carry a partition map, so this is the
#               conventional layout, not an addition to it
# --macbin      applications arrive as MacBinary; unwrap them
# -map         type, creator and line ends by extension (see above)
# -hfs-type/-creator  what the other data files become on the HFS side
# -r -J         Rock Ridge and Joliet, so the ISO side keeps real names
#               instead of 8.3 upper case
# -hfs-volid    the name the Mac shows on the desktop
"$MKISO" -quiet -hfs -part --macbin -map "$MAP" \
    -hfs-type TEXT -hfs-creator ttxt \
    -r -J \
    -V "$VOLNAME" -hfs-volid "$VOLNAME" \
    -o "$OUT" "$STAGE"

echo
echo "$copied application(s) on $OUT ($(du -h "$OUT" | cut -f1))"

# The HFS side is what the Mac will see, so that is the side to check.
# hfsutils reads the hybrid straight off, partition map and all.
if command -v hmount >/dev/null 2>&1; then
    CHK=$(mktemp -d)
    if HOME=$CHK hmount "$OUT" >/dev/null 2>&1; then
        # CHECKED, not asserted. An application whose resource fork
        # did not survive is the one failure this whole script exists
        # to avoid, and it would still show up as a file with the right
        # name. hls -l prints type/creator, resource size, data size;
        # every APPL must have a resource fork -- on 68k the code is
        # in it, on PowerPC the 'cfrg' that makes the file launchable.
        listing=$(HOME=$CHK hls -lR 2>/dev/null || true)
        HOME=$CHK humount >/dev/null 2>&1 || true
        n=$(printf '%s\n' "$listing" | grep -c "^f" || true)
        napp=$(printf '%s\n' "$listing" | grep -c "^f  APPL" || true)
        bad=$(printf '%s\n' "$listing" | awk '/^f  APPL/ && $3 == 0 { print $NF }')
        if [ -n "$bad" ]; then
            echo "WARNING: application(s) with NO resource fork on the HFS side:" >&2
            printf '%s\n' "$bad" | sed 's/^/  /' >&2
        else
            echo "HFS side verified: $n files, all $napp applications carry a resource fork."
        fi
    else
        echo "WARNING: hfsutils could not read the HFS side of $OUT" >&2
    fi
    rm -rf "$CHK"
fi

cat <<EOF

To burn (any of these; use a slow speed for a vintage CD drive and
let it finalise the disc -- old Apple CD-ROM drives want a closed,
single-session CD-R):
  wodim -v -dao speed=4 dev=/dev/sr0 "$OUT"
  cdrecord -v -dao speed=4 dev=/dev/sr0 "$OUT"
  (or open the .iso in any burning program as a disc image)

The same file also mounts as a CD-ROM in Basilisk II and SheepShaver.
EOF
