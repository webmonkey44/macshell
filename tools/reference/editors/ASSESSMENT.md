# Porting vim and nano to Classic Mac OS — assessment

Sources fetched and measured.

**nano is vendored** in `nano/` — 724 KB across 18 files, and the build
uses it directly with no fetch step. **vim is not**: its 17 MB tree is
genuinely too large to carry for something nothing compiles, and
`fetch.sh` retrieves it if wanted.

The blanket "do not vendor" policy originally stated here was reasoned
from vim's size and applied to nano without rechecking. nano is under
twice the size of this project's own campaign data. Measuring it is
what changed the decision.

## What the measurement says

| | vim 9.1 | nano |
|---|---|---|
| lines in `src/` | **525,068** | **24,052** |
| files using `regcomp` | 31 | 3 |
| files using `select()` | 12 | 1 |
| files using `fork()` | 8 | 2 |
| files using `iconv` | 9 | 0 |
| draws its own screen? | yes | **no — needs curses** |

### vim

`os_mac.c` — the Classic Mac port — **was removed after vim 7.x**. 9.1
ships `os_mac.h`, `os_mac_conv.c` and `os_macosx.m`, which are Carbon
and Cocoa. There is no Classic base to revive.

Half a million lines with regex, iconv, `select` and process control
threaded through it is not a port; it is a rewrite. It also will not
fit: vim expects megabytes, and the machines here have a few hundred K.

**Recommendation: don't.** If the goal is vi *keystrokes*, a small vi
clone written against the screen layer below is a few thousand lines
and would actually run. That is a different and achievable project.

### nano

24,000 lines is not unreasonable, and it is the better candidate — but
**nano does not draw the screen**. It is written against curses, so
porting nano means porting curses first, and ncurses is roughly 100,000
lines plus a terminfo database.

A curses *subset* is the realistic route: nano uses a modest slice of
the API. That subset is worth building on its own merits, because it is
the same thing any full-screen program needs.

**Licence note:** nano is GPL-3.0. Anything distributed containing it
must comply, which affects this whole project's licensing. vim's
charityware licence has its own conditions. Worth deciding before
either is embedded rather than after.

## The part that is genuinely needed, and is achievable

Both editors need the same thing this project lacks: **a cursor-
addressable screen**. The transcript widget appends lines and cannot
move backwards, which is exactly why it cannot host a full-screen app,
and why RetroConsole was the only option.

A screen layer would provide:

    scr_open/scr_close        take over the window
    scr_size(&rows, &cols)
    scr_move(row, col)        cursor addressing -- the missing piece
    scr_putc / scr_puts       write at the cursor
    scr_clear / scr_clear_eol / scr_clear_eos
    scr_attr(normal|bold|inverse)
    scr_refresh               flush a damaged-region redraw
    scr_getkey                blocking key, with arrows and control keys

That is a few hundred lines over QuickDraw, it works on a 68000 with no
Color QuickDraw, and it has none of RetroConsole's problems because it
is built on the same primitives the native frontends already use.

With it: a vi clone is realistic, a curses subset for nano is plausible,
and full vim remains out of reach regardless.

## Suggested order

1. `libmacscreen` — the screen layer above. Verifiable on its own.
2. A full-screen frontend hosting it, alongside the transcript one.
3. `ed`-style then `vi`-style editing on top, in-tree and small.
4. Only then, if still wanted, a curses subset and a real nano port.

Step 1 is the one that unblocks everything else, and the one I would
build first.
