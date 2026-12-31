# Shadow headers

These replace toolchain headers that Classic Mac OS cannot honour.
They are placed on the include path **before** the toolchain's, so a
program's `#include <dirent.h>` finds this one.

## Why they are necessary

`nanocompat.h` declares POSIX facilities, but nothing included it:
nano's `definitions.h` includes `<dirent.h>`, `<regex.h>` and
`<signal.h>` **directly**. On a Linux host those resolve to real system
headers and everything appears to work — which is exactly why the host
build passed while the Retro68 build failed on the first nano file.

Retro68 is honest about it: its `<sys/dirent.h>` is a bare

    #error "<dirent.h> not supported"

and its `regex.h` and `signal.h` then cascade on `off_t`, `ssize_t` and
`pid_t`, which do not exist either.

Declaring things a caller never includes achieves nothing. Shadowing
the header it *does* include is what actually works.

## Two kinds of header here, and the difference matters

**SHADOWED** — the toolchain's version is unusable, so this replaces it:

| Header | Why |
|---|---|
| `dirent.h` | Retro68's is a bare `#error "<dirent.h> not supported"` |
| `regex.h` | cascades on `off_t`; forwards to `nanocompat.h` |
| `signal.h` | cascades on `pid_t`; forwards to `nanocompat.h` |

**EXTENDED** — the toolchain's works but is thin, so this pulls it in
with `#include_next` and fills the gaps:

| Header | What was missing |
|---|---|
| `sys/stat.h` | `struct stat` itself, the `S_I*` permission bits, `struct timespec` |
| `unistd.h` | the `F_OK`/`R_OK`/`W_OK`/`X_OK` access modes |

Replacing a header that works throws away whatever else it declares.
An earlier attempt to shadow `sys/types.h` outright broke the
toolchain's own `<stdlib.h>`, which includes it — every nano file then
failed on `int32_t` inside a system header. Every addition here is
guarded, so a toolchain that grows these later wins rather than
collides.

## What each provides

| Header | Contents |
|---|---|
| `dirent.h` | `DIR`, `struct dirent` and the calls, so code that references directory reading compiles. The bodies are absent: with `ENABLE_BROWSER` off nothing calls them, and a link error is the correct outcome if something does. |
| `regex.h` | forwards to `nanocompat.h`, whose `regcomp`/`regexec` run on this project's BRE matcher |
| `signal.h` | forwards to `nanocompat.h`; signals are accepted and ignored |
| `mactypes_compat.h` | `off_t`, `ssize_t`, `pid_t` and friends, each individually guarded |

**Not** named `sys/types.h`. An earlier version shadowed that name and
broke the toolchain's own `<stdlib.h>`, which includes it and expects
the real one — every nano file then failed on `int32_t` inside a system
header. Shadowing a header the toolchain itself depends on is a trap,
and the three headers shadowed here are safe precisely because nothing
in the toolchain includes them.

## A rule learned the hard way

**Our own code never includes a shimmed header by its shimmed name.**

`posixfs.c` originally did `#include <sys/stat.h>` and relied on the
shim being found ahead of the toolchain's. It was not, and the failure
was silent in the worst way: the file compiled against a `struct stat`
that had never been defined, and every member access failed with a
different error message that pointed at the *use* rather than the
cause.

The substance now lives in `macstat.h`, included **by name**. That
cannot resolve to the wrong file. `sys/stat.h` is a two-line shim that
pulls in the toolchain's and then this one, so nano — which has no
choice but to include `<sys/stat.h>` — still sees the same definitions.

Include-order tricks are fine for code you do not control. For code you
do, name the file.

## Testing these headers honestly

`tools/check-nano-headers.sh` builds a **minimal fake toolchain** in a
temporary directory and compiles against it with **`-nostdinc`**.

That matters more than it sounds. Every earlier version of this check
ran with the host's glibc on the include path, and glibc quietly
supplied whatever these headers were missing — so the check passed
while the Mac build failed on exactly the thing it should have caught.
A test that can be rescued by the host is not testing the port.

The fake toolchain mirrors what Retro68 actually does, each detail
having cost a build round to discover:

| | |
|---|---|
| `sys/stat.h` | declares `stat()`, defines no struct — **thin, not absent** |
| `time.h` | uses `clock_t` *without* including `<sys/types.h>` |
| `sys/_timespec.h` | defines `struct timespec` **unconditionally** |
| `dirent.h` | a bare `#error` |

Minimal `string.h`, `stdio.h` and friends are provided too — not
because they are interesting, but because `-nostdinc` removes them
along with everything else, and a check that fails on `<string.h>` is
measuring nothing.
