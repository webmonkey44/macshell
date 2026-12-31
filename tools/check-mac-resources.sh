#!/bin/sh
# check-mac-resources.sh -- structural lint for Rez input files.
#
# Rez is not available on a Linux development machine, so .r files were
# the one part of the Mac build nothing here checked at all. That let a
# resource file reach a real build declaring MENU and MBAR resources
# while including only Retro68APPL.r, which does not define those
# templates -- "Can't find type definition for 'MBAR'".
#
# This cannot validate Rez syntax. It checks the one thing that has
# actually gone wrong: that a file declaring a resource type includes a
# header that defines it.
cd "$(dirname "$0")/.."
fail=0

for r in */*.r; do
    [ -f "$r" ] || continue
    types=$(grep -o "resource '[A-Za-z ]*'" "$r" | sed "s/resource '//;s/'//" | sort -u)
    [ -z "$types" ] && continue

    needs_types=0
    for t in $types; do
        # Only the types OBSERVED to fail without Types.r. SIZE is
        # deliberately absent: macshell/macshell.r declares one with
        # Retro68APPL.r alone and builds, so that header provides it.
        # A lint with false positives gets ignored, which is worse
        # than no lint.
        case "$t" in
            MENU|MBAR|DLOG|ALRT|DITL|WIND|CNTL)
                needs_types=1 ;;
        esac
    done

    if [ "$needs_types" = 1 ] && ! grep -q '#include "Types.r"' "$r"; then
        echo "  $r: declares a UI resource type"
        echo "      but does not #include \"Types.r\", which defines those templates."
        echo "      Retro68APPL.r alone is not enough -- see adventureNative.r."
        fail=1
    fi
done

[ "$fail" = 0 ] && echo "  all resource files include a header defining the types they declare"
exit $fail
