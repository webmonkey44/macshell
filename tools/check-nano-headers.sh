#!/bin/sh
# check-nano-headers.sh -- compile the compat headers against the REAL
# newlib headers, with -nostdinc so the host's glibc cannot rescue them.
#
# Retro68 uses stock newlib ("Currently unmodified", per its README),
# and tools/reference/toolchain-headers holds those actual headers.
#
# This replaces an earlier version that tested against a toolchain
# written from my own guesses. That version passed while the Mac build
# failed, repeatedly -- a simulation built from assumptions can only
# confirm the assumptions. Three misdiagnoses of a single clock_t
# error came out of it.
#
# TWO LIMITS, so the result is not over-read:
#   - machine/_types.h and _newlib_version.h are stand-ins; the first
#     is genuinely machine-specific and Retro68 ships its own
#   - newlib is the C library, NOT the Mac Toolbox. This says nothing
#     about Windows.h, Quickdraw.h and friends -- check-mac.sh covers
#     those separately, and only a real build covers both at once.
#
#   - INCLUDE ORDER IS NOT FAITHFUL. Here the toolchain headers are a
#     plain -I directory; in the real build they are the compiler's own
#     system path, reached through #include_next from our shim. That
#     difference is not cosmetic: removing <sys/types.h> from
#     posixfs.c still passes HERE while failing the real build on
#     "unknown type name mode_t". Anything involving include ORDER or
#     #include_next must be confirmed by a real build. This check is
#     good for "do the declarations agree", not "will it resolve".
set -e
cd "$(dirname "$0")/.."
TC=tools/reference/toolchain-headers
[ -f "$TC/time.h" ] || { echo "  toolchain headers missing from $TC"; exit 1; }

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

INC="-Ishared/libmaccompat/posix -Ishared/libmaccompat -Ishared/libmacshell \
     -I$TC -I$(gcc -print-file-name=include)"

cat > "$WORK/probe.c" <<'H'
/* The headers nano's definitions.h pulls in, and the specific uses
   that have broken this build before -- each line here corresponds to
   a real failure, not a hypothetical one. */
#include <sys/stat.h>
#include <time.h>
#include <regex.h>
#include <signal.h>
#include <dirent.h>
#include <unistd.h>

int main(void) {
    struct stat fi;
    struct timespec ft[2];
    regex_t re;
    regmatch_t m[1];
    struct sigaction deed;
    struct dirent de;
    clock_t c;

    ft[0] = fi.st_atim;          /* timespec members, not scalars */
    ft[1] = fi.st_mtim;
    fi.st_mtime = 0;             /* and the scalar spelling still works */
    c = clock();                 /* clock_t must exist exactly once */

    regcomp(&re, "x", 0);
    if (regexec(&re, "hay", 1, m, REG_STARTEND) != 0) return 1;
    if (m[0].rm_so == (regoff_t)-1) return 2;

    deed.sa_flags = SA_RESETHAND;
    sigaction(SIGSEGV, &deed, 0);

    (void)de;
    (void)access("x", W_OK);
    return (int)(ft[0].tv_sec + re.re_nsub + S_IRUSR + (long)c);
}
H

fail=0
echo "Compat headers against REAL newlib headers (-nostdinc):"
if gcc -fsyntax-only -std=gnu99 -nostdinc $INC "$WORK/probe.c" 2>"$WORK/err"; then
    echo "  nano's include path: ok"
else
    echo "  nano's include path: FAILED"
    grep -E "error|fatal" "$WORK/err" | head -6
    fail=1
fi
for f in shared/libmaccompat/posixfs.c shared/libmaccompat/nanocompat.c; do
    if gcc -fsyntax-only -std=gnu99 -nostdinc $INC "$f" 2>"$WORK/err"; then
        echo "  $(basename "$f"): ok"
    else
        echo "  $(basename "$f"): FAILED"
        grep -E "error|fatal" "$WORK/err" | head -6
        fail=1
    fi
done
exit $fail
