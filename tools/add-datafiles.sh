#!/bin/sh
# add-datafiles.sh IMAGE FILE...
#
# Copies data files onto an HFS image in one mount cycle.
#
# ALWAYS EXITS 0. A data file that fails to copy must not fail the
# build: macmodels.json and manpages.json are both read on demand and
# both degrade gracefully when absent -- fastfetch falls back to
# Gestalt, and man says where the file should be. Losing them is a
# nuisance; losing the whole build over it is worse.
#
# ---- why HOME is moved, and why HCWD was not enough ----------------
#
# hfsutils remembers which volume is "mounted" in a state file, and
# every hmount/hcopy/humount in the pipeline reads and writes it. Under
# a parallel make two targets run their disk steps at the same time --
# MacShell and MacShellNative both add these same JSON files -- so the
# second hmount replaces the first one's volume mid-run. What that
# produced is what the build log showed: "could not copy
# manpages.json", "could not copy macprompts.json", "unmount reported a
# problem", and one disk image silently shipped without its data.
#
# This script already tried to isolate that state by exporting HCWD.
# THAT VARIABLE DOES NOT EXIST. hfsutils 3.2.6 -- the version in the
# Retro68 toolchain -- looks only at $HOME and uses $HOME/.hcwd; there
# is no HCWD anywhere in the binary. So the isolation was a no-op that
# read as if it worked, and the collisions carried on happening
# underneath it.
#
# Moving HOME is what actually separates them, because that is the one
# input hfsutils uses to find the file. Each invocation therefore gets
# its own current-volume state and they no longer interfere; two
# processes writing two DIFFERENT images at once is fine.
image=$1
shift
[ -f "$image" ] || { echo "  (no $image; skipping data files)"; exit 0; }

HFS_STATE=$(mktemp -d) || { echo "  WARNING: no temp dir; data files not added"; exit 0; }
HOME=$HFS_STATE
export HOME
trap 'rm -rf "$HFS_STATE"' EXIT

if ! hmount "$image" >/dev/null 2>&1; then
    echo "  WARNING: could not mount $image; data files not added"
    exit 0
fi

for f in "$@"; do
    [ -f "$f" ] || continue
    if hcopy -r "$f" : 2>/dev/null; then
        echo "  added $(basename "$f")"
    else
        echo "  WARNING: could not copy $(basename "$f")"
    fi
done

humount >/dev/null 2>&1 || echo "  WARNING: unmount reported a problem"
exit 0
