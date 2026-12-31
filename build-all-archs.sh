#!/bin/bash
# build-all-archs.sh
# Builds every target this machine can build:
#
#   68k / ppc   Classic Mac, via Retro68
#   unix        console + X11 frontends
#   win32       Windows 32-bit (XP and later), via mingw-w64
#   win64       Windows 64-bit (XP x64 and later), via mingw-w64
#
# Everything lands under a single build/ directory:
#
#   build/68k    build/ppc    build/unix    build/win32    build/win64
#   build/logs   one log per target
#
# so the project root stays clean and "rm -rf build" is the whole
# clean step.
#
# Usage:
#   ./build-all-archs.sh                 build everything available
#   ./build-all-archs.sh 68k ppc         build only those targets
#   ./build-all-archs.sh unix
#   RETRO68=/path/to/Retro68-build ./build-all-archs.sh
#
# Targets whose toolchain is absent are SKIPPED with the reason. Targets
# that FAIL print the tail of their real output immediately -- the old
# "re-run without >/dev/null to see why" was useless, so the output is
# kept in build/logs/ and the relevant part shown on the spot.

SRC="$(cd "$(dirname "$0")" && pwd)"
BUILDROOT="$SRC/build"
LOGDIR="$BUILDROOT/logs"
mkdir -p "$LOGDIR"

# ---- finding Retro68, portably -------------------------------------
#
# THE ENVIRONMENT AND THE PATH DECIDE, not a hardcoded directory.
#
# This used to fall back to $HOME/macdev/Retro68-build, which is where
# it happens to live on one machine. On any other it failed with a
# confusing "no toolchain" even though the compiler was installed and on
# the PATH -- the script simply never looked there.
#
# Order:
#   1. $RETRO68 if set. Explicit beats clever.
#   2. Derived from the compiler on $PATH. If m68k-apple-macos-gcc can
#      be run, its toolchain is two directories up, and that is the most
#      portable signal there is: it needs no convention about where
#      anybody installs things.
#   3. A couple of common locations, purely as a convenience.
if [ -z "$RETRO68" ]; then
    _cc="$(command -v m68k-apple-macos-gcc 2>/dev/null ||
           command -v powerpc-apple-macos-gcc 2>/dev/null)"
    if [ -n "$_cc" ]; then
        # .../toolchain/bin/m68k-apple-macos-gcc -> .../toolchain
        RETRO68="$(cd "$(dirname "$_cc")/.." && pwd)"
        RETRO68_FROM="the compiler on \$PATH"
    else
        for _d in "$HOME/Retro68-build" "$HOME/macdev/Retro68-build" \
                  /opt/Retro68-build /usr/local/Retro68-build; do
            [ -d "$_d" ] && RETRO68="$_d" && RETRO68_FROM="a known location" && break
        done
    fi
else
    RETRO68_FROM="\$RETRO68"
fi
JOBS="${JOBS:-4}"

BUILT=""; SKIPPED=""; FAILED=""

# ---- timing --------------------------------------------------------
#
# Wall clock, from bash's own SECONDS, so nothing external is needed.
# Reported per target as well as in total: "the build took four minutes"
# is much less useful than knowing which target spent them.
START_ALL=$SECONDS
TIMES=""
mark_time() { TIMES="$TIMES$1=$(( SECONDS - $2 )) "; }
fmt_secs() {
    if [ "$1" -ge 60 ]; then printf '%dm %02ds' "$(( $1 / 60 ))" "$(( $1 % 60 ))"
    else printf '%ds' "$1"; fi
}

hdr()  { printf '\n============================================\n %s\n============================================\n' "$1"; }
ok()   { printf ' OK: %s\n' "$1"; BUILT="$BUILT $2"; }
skip() { printf ' SKIP: %s\n' "$1"; SKIPPED="$SKIPPED $2"; }

# Runs one build step. Output STREAMS to the terminal as it happens --
# with CMake's coloured [ 42%] progress intact -- and is teed to a log
# at the same time. An earlier version redirected straight to the file,
# which killed the progress display and left you watching nothing for
# minutes.
#
# CLICOLOR_FORCE makes CMake keep its colours even though its stdout is
# a pipe into tee rather than a terminal; without it the colour is
# silently dropped. PIPESTATUS recovers the build's real exit code from
# the far side of that pipe -- $? would be tee's.
# Real failure lines only. Deliberately excludes CMake's "will become a
# fatal error in future releases" deprecation notice, which matches a
# naive /error/ and buries the actual cause under noise.
errors_from() {
    grep -nE "error:|Error [0-9]+|CMake Error|Permission denied|command not found|undefined reference|No such file or directory" "$1" \
        | grep -vE "become a fatal error|Error 2$" \
        | head -15 | sed 's/^/ | /'
}

# Runs one build step. Output STREAMS to the terminal as it happens --
# with CMake's coloured [ 42%] progress intact -- and is teed to a log
# at the same time. An earlier version redirected straight to the file,
# which killed the progress display and left you watching nothing.
#
# CLICOLOR_FORCE keeps CMake's colours even though stdout is a pipe into
# tee rather than a terminal; without it colour is silently dropped.
# PIPESTATUS recovers the build's real exit code from the far side of
# that pipe -- plain $? would be tee's.
run_build() {
    label=$1; tag=$2; log="$LOGDIR/$tag.log"
    shift 2
    CLICOLOR_FORCE=1 CMAKE_COLOR_DIAGNOSTICS=ON "$@" 2>&1 | tee "$log"
    rc=${PIPESTATUS[0]}
    [ "$rc" = "0" ] && return 0

    printf '\n FAIL: %s\n' "$label"
    printf ' ---- errors from %s ----\n' "$log"
    if [ -n "$(errors_from "$log")" ]; then
        errors_from "$log"
    else
        tail -15 "$log" | sed 's/^/ | /'
    fi
    printf ' ---- full log: %s\n' "$log"
    case " $FAILED " in *" $tag "*) ;; *) FAILED="$FAILED $tag" ;; esac
    return 1
}

want() {
    [ -z "$WANTED" ] && return 0
    for w in $WANTED; do [ "$w" = "$1" ] && return 0; done
    return 1
}
WANTED="$*"

# ------------------------------------------------------------------ Mac
build_mac() {
    arch=$1; label=$2
    hdr "$label"

    case "$arch" in
        ppc) sub=powerpc-apple-macos; tcname=retroppc.toolchain.cmake ;;
        *)   sub=m68k-apple-macos;    tcname=retro68.toolchain.cmake  ;;
    esac

    # RETRO68 is variously set to the build root OR to the toolchain
    # directory inside it, and the PPC toolchain file has a different
    # name from the 68k one, so try the sensible combinations rather
    # than guessing a single path.
    TC=""
    for cand in \
        "$RETRO68/toolchain/$sub/cmake/$tcname" \
        "$RETRO68/$sub/cmake/$tcname" \
        "$RETRO68/toolchain/$sub/cmake/retro68.toolchain.cmake" \
        "$RETRO68/$sub/cmake/retro68.toolchain.cmake"
    do
        [ -f "$cand" ] && TC="$cand" && break
    done
    if [ -z "$TC" ]; then
        skip "no $arch toolchain under ${RETRO68:-<unset>} (looked for $sub/cmake/$tcname).
       Set RETRO68, or put m68k-apple-macos-gcc on your PATH." "mac-$arch"
        return
    fi

    mkdir -p "$BUILDROOT/$arch"
    run_build "$label (configure)" "mac-$arch-cmake" \
        cmake -S "$SRC" -B "$BUILDROOT/$arch" \
              -DCMAKE_TOOLCHAIN_FILE="$TC" -DCMAKE_BUILD_TYPE=Release || return
    run_build "$label (compile)" "mac-$arch" \
        cmake --build "$BUILDROOT/$arch" -j "$JOBS" || return
    ok "$label" "mac-$arch"
}

# ----------------------------------------------------------------- Unix
build_unix() {
    hdr "Unix (console + X11)"
    if ! command -v cmake >/dev/null 2>&1; then
        skip "cmake not found" "unix"; return
    fi
    if [ ! -f /usr/include/X11/Xlib.h ] && ! pkg-config --exists x11 2>/dev/null; then
        printf ' note: libX11 headers absent -- console frontends only\n'
        printf '       (apt install libx11-dev / dnf install libX11-devel)\n'
    fi
    run_build "Unix (configure)" "unix-cmake" \
        cmake -S "$SRC/desktop" -B "$BUILDROOT/unix" -DCMAKE_BUILD_TYPE=Release || return
    run_build "Unix (compile)" "unix" \
        cmake --build "$BUILDROOT/unix" -j "$JOBS" || return
    ok "Unix" "unix"
}

# -------------------------------------------------------------- Windows
build_win() {
    bits=$1; prefix=$2; tc=$3
    hdr "Windows ${bits}-bit"
    if ! command -v ${prefix}-gcc >/dev/null 2>&1; then
        skip "${prefix}-gcc not found (apt install mingw-w64)" "win$bits"; return
    fi
    if ! command -v cmake >/dev/null 2>&1; then
        skip "cmake not found" "win$bits"; return
    fi
    run_build "Windows ${bits}-bit (configure)" "win$bits-cmake" \
        cmake -S "$SRC/desktop" -B "$BUILDROOT/win$bits" \
              -DCMAKE_TOOLCHAIN_FILE="$SRC/cmake/$tc" \
              -DCMAKE_BUILD_TYPE=Release || return
    run_build "Windows ${bits}-bit (compile)" "win$bits" \
        cmake --build "$BUILDROOT/win$bits" -j "$JOBS" || return
    ok "Windows ${bits}-bit" "win$bits"
}

# Each target is timed individually. `timed` records the elapsed seconds
# against the tag whether the target succeeded, failed or was skipped --
# a target that failed after three minutes is exactly the one you want
# the number for.
timed() { _t0=$SECONDS; _tag=$1; shift; "$@"; mark_time "$_tag" "$_t0"; }

ATTEMPTED=0
try() { ATTEMPTED=$(( ATTEMPTED + 1 )); timed "$@"; }

if [ -n "$RETRO68" ] && { want 68k || want ppc; }; then
    echo "Retro68: $RETRO68 (from ${RETRO68_FROM:-a known location})"
fi

want 68k   && try 68k   build_mac 68k "Building 68k (System 6+)"
want ppc   && try ppc   build_mac ppc "Building PowerPC / CFM (System 7.1.2+)"
want unix  && try unix  build_unix
want win32 && try win32 build_win 32 i686-w64-mingw32   mingw-w64-i686.cmake
want win64 && try win64 build_win 64 x86_64-w64-mingw32 mingw-w64-x86_64.cmake

# -------------------------------------------------------------- Summary
# One image with everything on it, for people who would rather mount a
# single hard disk than juggle a floppy per application. Only attempted
# when a Mac build actually produced something.
if [ -d "$BUILDROOT/68k" ] || [ -d "$BUILDROOT/ppc" ]; then
    if command -v hformat >/dev/null 2>&1; then
        hdr "Combined disk image"
        "$SRC/tools/make-combined-disk.sh" "$BUILDROOT/BSD-Games-All.dsk" || true
    fi
    # And the same contents as a burnable CD, for the machine that has
    # a CD drive and no way to mount an image. Hybrid HFS/ISO 9660: the
    # Mac sees HFS with resource forks intact, the burner sees an ISO.
    # Skips itself with a message if genisoimage/mkisofs is absent.
    if command -v genisoimage >/dev/null 2>&1 || command -v mkisofs >/dev/null 2>&1; then
        hdr "CD image"
        "$SRC/tools/make-cd-image.sh" "$BUILDROOT/BSD-Games-All.iso" || true
    fi
fi

# nano is optional and its source is not vendored. Say plainly whether
# it was built, rather than leaving someone to notice it missing from a
# summary of a dozen other things -- which is exactly what happened.
# nano's status, stated either way. It is an optional extra built from
# vendored source, so it is worth being explicit: a silent success and
# a target that never configured look the same in a long build log.
hdr "nano"
if [ ! -f "$SRC/tools/reference/editors/nano/src/nano.c" ]; then
    echo "  source MISSING from tools/reference/editors/nano/src"
    echo "  It is vendored, so the directory has probably been deleted."
    echo "  Everything else is unaffected."
else
    echo "  source present ($(ls "$SRC"/tools/reference/editors/nano/src/*.c 2>/dev/null | wc -l) files)"
    found=0
    for a in 68k ppc; do
        if [ -f "$BUILDROOT/$a/nanoApp/Nano-$a.dsk" ] || \
           [ -f "$BUILDROOT/$a/nanoApp/Nano-$a.bin" ]; then
            echo "  built for $a"
            found=1
        elif [ -d "$BUILDROOT/$a" ]; then
            echo "  NOT built for $a -- check the log in $LOGDIR"
        fi
    done
    [ "$found" = 0 ] && [ -d "$BUILDROOT/68k" ] && \
        echo "  (no Nano binary found; the target may not have configured)"
fi

hdr "Build Summary"
list_disks() {
    dir=$1; label=$2
    [ -d "$dir" ] || return
    echo ""
    echo "$label -- 1.44MB floppies (drag onto Mini vMac):"
    find "$dir" -name "*.dsk" ! -name "*-full.dsk" 2>/dev/null | sort | sed 's/^/  /'
    if find "$dir" -name "*-full.dsk" 2>/dev/null | grep -q .; then
        echo ""
        echo "$label -- FULL images, app + every campaign."
        echo "  These exceed 1.44MB, so mount them as a HARD DISK,"
        echo "  not a floppy (Basilisk II/SheepShaver: add as a hard"
        echo "  disk volume; Mini vMac handles it automatically):"
        find "$dir" -name "*-full.dsk" 2>/dev/null | sort | sed 's/^/  /'
    fi
}
list_disks "$BUILDROOT/68k" "68k (System 6+)"
list_disks "$BUILDROOT/ppc" "PPC (System 7.1.2+ with CFM)"
for d in unix win32 win64; do
    if [ -d "$BUILDROOT/$d" ]; then
        echo ""
        echo "build/$d:"
        find "$BUILDROOT/$d" -maxdepth 1 -type f \( -perm -u+x -o -name "*.exe" \) \
            2>/dev/null | sort | sed 's/^/  /'
    fi
done

# ---- documentation -------------------------------------------------
#
# TWO PDFs in the build root:
#
#   macshell-reference.pdf   the shell -- its manual pages, prompt styles
#                            and model table read back out of the JSON
#                            that ships beside it, plus its own README
#                            and those of the layers it uses
#   nano-reference.pdf       the nano port, and the GPL it ships under
#
# Kept apart rather than bound together for the same reason the programs
# are: nano is GPL-3.0 and macshell is not, and one document covering
# both invites the assumption that they are one work.
#
# Generated rather than written, so the shell's half cannot describe a
# command it does not have or miss one it does.
#
# OPTIONAL, like the hfsutils step above. A missing python3 costs the
# documentation, not the build -- a reference PDF is not worth failing a
# compile over.
if command -v python3 >/dev/null 2>&1; then
    if python3 "$SRC/tools/make-docs.py" "$BUILDROOT" \
               > "$LOGDIR/docs.log" 2>&1; then
        DOCS=$(sed -n 's/^make-docs: //p' "$LOGDIR/docs.log")
    else
        echo " NOTE: the reference PDFs could not be generated; see $LOGDIR/docs.log"
    fi
else
    echo " NOTE: python3 not found -- skipping the reference PDFs."
fi

echo ""
echo "--------------------------------------------"
[ -n "$BUILT" ]   && echo "built:   $BUILT"
[ -n "$SKIPPED" ] && echo "skipped: $SKIPPED"
if [ -n "$FAILED" ]; then
    echo "FAILED:  $FAILED"
    echo "logs in $LOGDIR/"
fi

# ---- timing ---------------------------------------------------------
#
# Per target and in total, with a completion figure.
#
# "how long did it take" is only half the question; the other half is
# whether that time bought a complete build. A four-minute run that
# finished one target of five is not the same as a four-minute run that
# finished all of them, and a bare elapsed time cannot tell them apart.
TOTAL=$(( SECONDS - START_ALL ))
NBUILT=0;   for _x in $BUILT;   do NBUILT=$(( NBUILT + 1 ));   done
NFAILED=0;  for _x in $FAILED;  do NFAILED=$(( NFAILED + 1 )); done
NSKIPPED=0; for _x in $SKIPPED; do NSKIPPED=$(( NSKIPPED + 1 )); done

echo ""
echo "time:"
for _e in $TIMES; do
    _tag=${_e%%=*}; _sec=${_e##*=}
    printf '  %-8s %s\n' "$_tag" "$(fmt_secs "$_sec")"
done
printf '  %-8s %s\n' "TOTAL" "$(fmt_secs "$TOTAL")"

if [ "$ATTEMPTED" -gt 0 ]; then
    PCT=$(( NBUILT * 100 / ATTEMPTED ))
    if [ "$PCT" -eq 100 ]; then
        printf '  completed %d of %d targets (100%%) in %s\n' \
               "$NBUILT" "$ATTEMPTED" "$(fmt_secs "$TOTAL")"
    else
        printf '  completed %d of %d targets (%d%%) in %s' \
               "$NBUILT" "$ATTEMPTED" "$PCT" "$(fmt_secs "$TOTAL")"
        [ "$NFAILED"  -gt 0 ] && printf ' -- %d failed' "$NFAILED"
        [ "$NSKIPPED" -gt 0 ] && printf ', %d skipped' "$NSKIPPED"
        printf '\n'
    fi
fi
echo "--------------------------------------------"
if [ -f "$BUILDROOT/BSD-Games-All.dsk" ]; then
    echo ""
    echo "Everything on one volume (mount as a HARD DISK, not a floppy):"
    echo "  $BUILDROOT/BSD-Games-All.dsk"
    echo "  :68k:  :PPC:  :Data:"
fi
if [ -f "$BUILDROOT/BSD-Games-All.iso" ]; then
    echo ""
    echo "The same, as a burnable CD (hybrid HFS/ISO 9660; also a CD image"
    echo "for Basilisk II / SheepShaver):"
    echo "  $BUILDROOT/BSD-Games-All.iso"
    echo "  wodim -v -dao speed=4 dev=/dev/sr0 $BUILDROOT/BSD-Games-All.iso"
fi

if [ -n "$DOCS" ]; then
    echo ""
    echo "Reference PDFs in $BUILDROOT/:"
    # One line per document, as make-docs.py reported them.
    echo "$DOCS" | while IFS= read -r line; do echo "  $line"; done
fi

echo ""
echo "Open .dsk files in Mini vMac (68k) or Basilisk II / SheepShaver (PPC)."

[ -z "$FAILED" ]
