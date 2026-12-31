# Compile-check stubs

Minimal fake Mac headers that let the `MAC_PORT` code paths be
**syntax-checked on a Linux development machine**, where Retro68 may
not be installed.

They are **not** an SDK. They declare just enough for the compiler to
resolve types and prototypes, so they catch:

- undeclared functions and missing includes
- wrong argument counts and types
- pointer-width mistakes (`-DSTUB64`)
- struct members that do not exist

They cannot catch wrong *semantics* — a real Retro68 build is still the
only proof.

### A stub that is more permissive than reality is worse than no stub

Three failures reached a real build because these headers were kinder
than the toolchain's:

| Mistake in the stub | What it let through |
|---|---|
| `monaco` defined at all | `TextFont(monaco)` — Retro68's Universal Interfaces use `kFontIDMonaco`; the lowercase names do not exist |
| Font constants in `Quickdraw.h` | code that never included `<Fonts.h>` |
| Missing-include-path blindness | `#include "shcolor.h"` from a library that did not reference it |

The rule that follows: when unsure whether the real headers define
something, **leave it out of the stub**. A false failure here costs a
minute; a false pass costs a round trip through a real Mac build.

When code needs a value the headers may not provide, look it up at run
time instead of naming a constant — `GetFNum("\pMonaco", &n)` works on
every System and cannot fail to compile.

## Why they exist

Three bugs shipped to a real build because these paths were never
compiled here:

| Bug | Would the stub have caught it? |
|---|---|
| `procfs.c` including `<time.h>` on Mac, where `clock_t` is undefined | yes |
| `ApplicZone()` used without a prototype, returning `int` | yes |
| `_stat`/`_S_IFDIR` used on Windows with no `<sys/stat.h>` | yes (that path has since been removed with the Windows port) |
| `macshellNative.c` calling `TV_HandleScrollbarPart()`, which does not exist | yes |
| `TV_Init()` passed a `Rect *` where it takes a `Rect` | yes |

All three now check clean.

## Run the LINKER, not just the compiler

`tools/check-mac-link.sh` links each Mac application against
`stubimpl.c`, which implements every stubbed routine as a no-op. The
result is not runnable; the point is that **every symbol an app
references has somewhere to come from**.

This exists because `-fsyntax-only` proves a call *compiles* and says
nothing about whether it *resolves*. Four undefined references reached
real Mac builds that way:

| Symbol | Why it was missing |
|---|---|
| `HiWord`, `LoWord` | Retro68's headers do not provide them; every frontend carries its own `#ifndef` block and macshellNative was written without one |
| `OpenDeskAcc` | same — the games `#define` it away |
| `debugOn` | each game *core* defines it, and `macshell_core` had no equivalent, so an app built on it plus `nativeui` had nothing to resolve against |

```sh
./tools/check-mac-link.sh
```

## Use the REAL include paths

Compile each file with the include directories its CMake target
actually supplies, one `-I` per entry. Do **not** copy the sources into
a single flat directory first — that makes every header resolve
regardless of whether the build system would find it, and it hides
missing-include-path bugs completely.

That mistake shipped a real failure: `transcript_view.c` gained
`#include "shcolor.h"` while `shcolor.h` lived in `libmacshell`, which
`libnativeui` does not reference. It compiled here and failed on the
first Mac build. It would also have failed at *link* time for the
games, since `shcolor.o` was only in `macshell_core`.

```sh
S=tools/stubs
gcc -fsyntax-only -Wall -std=c99 -DMAC_PORT \
    -I$S -Ishared/libnativeui -Ishared/libcommon -Ishared/compat \
    shared/libnativeui/transcript_view.c
```

## Usage

```sh
gcc -fsyntax-only -Wall -std=c99 -DMAC_PORT -Itools/stubs -Ishared/libmacshell \
    shared/libmacshell/procfs.c
```

All fifteen macshell sources check clean this way, including
`shellfs_mac.c` and `macshellNative.c`, neither of which any compiler
had seen before these stubs existed.

**Expected warnings.** `'DRVR'` multi-character constants, `"\p"`
Pascal-string literals and their pointer signedness are all things
Retro68's compiler handles natively and host gcc does not. They are
noise here, not defects.
