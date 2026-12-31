# Porting nano: where it stands

Three of the four layers are built and verified. What remains is nano
itself.

## Built

| Layer | Lines | Status |
|---|---|---|
| `libmacscreen` | 315 | cursor-addressable grid over QuickDraw; compiles, links |
| `libmaccurses` | 225 | **all 33 curses functions nano calls**; compiles, links |
| `libmaccompat` | ~200 | regex, identity, terminal and signal surface; regexec tested |

Each depends only on the one below it, and none touches the rest of
this project — so the GPL constraint stays satisfied.

## Remaining, and it is not small

nano's own 24,000 lines still need:

**Compiled out, not stubbed.** `fork`, `execvp`, `pipe`, `waitpid`
back the shell-command, spelling and formatter features. There is no
second process on Classic Mac OS. Build with `NO_PIPES` and
`NO_SPELLER` so the menu items disappear; a stub returning -1 would
leave an editor offering commands that silently do nothing, which is
worse than not offering them.

**Checked case by case.** `browser.c` uses `select()` and `lstat`;
`files.c` uses `mkstemp`, `chmod`, `chown`, `symlink`. The file browser
is the most POSIX-dependent part and is the obvious first candidate to
disable while getting an initial build running.

**A real limitation to keep in view.** The regex shim is built on this
project's BRE matcher: `^ $ . *` and bracket expressions work;
back-references, `\{n,m\}` and alternation do not. `REG_EXTENDED` is
accepted and ignored, so an ERE-only pattern such as `a|b` finds
nothing rather than finding something wrong. Search and replace will
work for ordinary patterns; syntax highlighting, which leans on richer
regexes, will be patchy.

## Step 1 is done: all 16 of nano's source files compile

Sweep against the three layers plus a hand-written `config.h`:

| | files compiling |
|---|---|
| first attempt | 0 / 16 |
| after completing `curses.h` | 14 / 16 |
| after key codes and `curscr` | **16 / 16** |

**What the first sweep actually revealed** was not deep POSIX trouble
at all: 1,221 uses of `bool` and 121 of `FILE` failed because my
`curses.h` was *tidier* than the one it replaces. A real `curses.h`
drags in `stdio.h`, `stdbool.h` and friends, and programs rely on
that. The rest was key codes, the `COLS`/`LINES` globals, and
`curscr`.

The POSIX layer largely held. That is the layers doing their job:
`regexec`, `sigaction` and `tcgetattr` never appeared in the error
list because `libmaccompat` had already answered them.

### Files added

- `shared/libmaccompat/nano/config.h` — what autoconf would have
  concluded, written by hand. autoconf cannot probe a cross-compiler
  usefully: its tests compile *and run* programs.
- `shared/libmaccompat/nano/revision.h` — normally generated from git.

### One configuration decision worth recording

`ENABLE_MULTIBUFFER` is **on**, though multi-buffer editing is not
wanted. It also gates the `next`/`prev` links in `openfilestruct`, and
`nano.c` dereferences them outside any guard. Keeping the struct
members is a smaller change than patching nano's source, and this port
should modify nano as little as possible — every patch is one more
thing to carry forward at the next release.

## What "compiles" does and does not mean

This is a **syntax check with the host compiler**. It proves the
headers and configuration are coherent. It does **not** prove the
result links, and certainly not that it runs. Still ahead:

1. **Linking.** Every function nano calls must resolve. The compile
   sweep says nothing about this, and it is where the last three build
   failures in this project came from.
2. **Retro68.** A cross-compiler with different headers will disagree
   with the host in places. Expect a second round.
3. **Behaviour.** `napms` returns immediately, `beep` is silent, and
   the regex shim is BRE-only, so `REG_EXTENDED` patterns quietly find
   nothing. None of that shows up in a compile.

## Step 2 is done: it links

    nano objects   16
    layer objects   5
    LINKED          259,576 bytes

The link exposed **8 undefined symbols**, which is what a compile
sweep cannot see and is where this project's last several build
failures came from:

| Symbol | What it was |
|---|---|
| `mvwaddch`, `mvwprintw`, `waddnstr`, `mvwaddnstr`, `wscrl`, `isendwin`, `halfdelay` | curses functions the subset lacked -- nano calls them but they did not appear in the earlier frequency scan, because that scan matched a fixed list of names rather than everything |
| `free_chararray` | nano's own |

That last one is worth recording, because it is **not** a fault of
this port. nano guards the DEFINITION with

    #if !defined(ENABLE_TINY) || defined(ENABLE_TABCOMP) || defined(ENABLE_BROWSER)

while `text.c` CALLS it unguarded. With `ENABLE_TINY` and neither of
the others, it compiles and fails to link. Enabling `ENABLE_TABCOMP`
-- the cheapest of the three guards -- fixes it without patching
nano's source, which remains the goal.

The method lesson: the earlier "33 of 33 functions covered" figure was
measured against a **fixed list of curses names I wrote down**. Seven
real calls were outside that list. Grepping for names you thought of
only ever confirms the names you thought of; the linker is what
actually enumerates.

`tools/build-nano.sh` reproduces both steps, host or cross:

    ./tools/build-nano.sh                            host check
    CC=m68k-apple-macos-gcc ./tools/build-nano.sh     real build

## Step 3: it is now part of the Mac build

`nanoApp/` builds a real Macintosh application: `Nano-68k` and
`Nano-ppc`, alongside the games and the shell.

It appears **only when nano's source is present**, so a fresh checkout
does not fail for want of an optional editor. `build-all-archs.sh` says
so explicitly rather than leaving it missing from a long summary:

    nano
      not built -- source not present.
      Fetch it with: ./tools/reference/editors/fetch.sh

### Zero lines of nano are modified

`nano.c` is compiled with `-Dmain=nano_main`, so its `main()` becomes an
ordinary function and `nanoApp/nanomain.c` supplies the real one. A
rename on the compiler command line is not a change to the source, so
the patch count stays at **zero** — and there is nothing to reapply at
nano's next release.

The entry point does the two things a Unix `main` never has to: create
the window and hand it to the screen layer, since there is no terminal
to inherit; and build `argv` from the documents the Finder passed,
since a double-clicked application receives none.

Verified by linking with the real wrapper in place: 260,152 bytes.

## Step 4 is done: it builds under Retro68, on both architectures

    Nano-68k.APPL   313 KB in the resource fork (68k code lives there)
    Nano-ppc.APPL   365 KB in the data fork (CFM)

Both from a clean configure, alongside all eleven other applications,
with no errors. The step that was expected to surface "disagreements
the host did not surface" surfaced four, and all four were the same
kind of problem: **a header shadowing another header**.

### The one root cause, in three disguises

`shared/compat` holds the *games'* Unix stubs, and its `sys/types.h`
and `sys/stat.h` are deliberately EMPTY — the games reach POSIX types
through `mac_compat.h` and never include the real headers. The
top-level `include_directories(${COMPAT_DIR})` puts that directory on
**every** target in the tree. Three separate failures came out of it:

| Where | What it looked like |
|---|---|
| `posixfs.c` | `unknown type name 'clock_t'`, then `struct stat` incomplete, `mode_t`/`uid_t` undefined — the recurring error that `check-nano-headers.sh` records three misdiagnoses of |
| nano's sources | `array type has incomplete element type 'struct timespec'` — `#include_next <sys/stat.h>` from `posix/sys/stat.h` landed on the empty `compat/sys/stat.h` instead of newlib's, so nothing was defined |
| `mactypes_compat.h` | `conflicting types for 'gid_t'` — once newlib was reachable again, this file's hand-guessed widths (`uid_t`/`gid_t` as `unsigned int`, `mode_t` as `unsigned int`) disagreed with newlib's real ones (`unsigned short`, `int`) |

The fix is the same in each case: keep `shared/compat` off the include
path of anything that needs real POSIX headers, and stop guessing types
newlib already defines. `mactypes_compat.h` is now four lines — it
forwards to `<sys/types.h>`.

Worth noting *why* `#include_next` made this so hard to see: it does not
mean "the toolchain's copy", it means "the next directory on the search
path". Any shim directory sitting between ours and the compiler's
intercepts it silently. `check-nano-headers.sh` already warned that
include ORDER is the thing it cannot test; this is what that warning
was about.

### The link enumerated six more, again

`ENABLE_TABCOMP` reaches `opendir`/`readdir`/`closedir` from `files.c`,
which the old `posix/dirent.h` had left deliberately unimplemented on
the reasoning that `ENABLE_BROWSER` is off. They are now implemented in
`posixdir.c` over `shfs_opendir`, so path resolution stays in one
place. `basename`, `dirname` and `dup2` were also missing: Retro68
*ships* `<libgen.h>` but newlib implements neither of the first two,
and `dup2` it does not even declare.

To reach `shfs_stat` without dragging the whole shell into an editor,
`shellfs_mac.c` + `procfs.c` + `mactrap.c` were split out of
`macshell_core` into **`macshellfs`**, which both the shell and
`libmaccompat` link.

The host check had linked all six happily, because glibc supplies every
one of them. That is the third time in this port that a host build
confirmed its own assumptions; `tools/build-nano.sh` now says so at the
top, and its default source path — which pointed at a `fetch.sh` unpack
directory that does not exist in a tree where nano is vendored — is
fixed.

## Step 5: menus, because a great many Macs cannot send a Control chord

Testing under Mini vMac surfaced the obvious-in-hindsight problem: nano
is driven entirely by Control chords, and the **Macintosh Plus keyboard
has no Control key at all** — Shift, Option, Command, Caps Lock is the
whole set. Mini vMac emulates a Plus by default and takes the host
Control key for its own commands precisely *because* the guest has no
use for it. This is not an emulator quirk: the Plus is inside this
project's stated System 6+ target, so the port had to answer for it.

### Three things were wrong, not one

1. **`scr_getkey` never read `ev.modifiers`.** Control chords worked
   only because Mac OS folds them into the character code. Command and
   Option were invisible, so neither could stand in.
2. **Navigation keys collided with Control chords.** On Classic Mac OS
   they are the SAME character code — Home and `^A` are both 0x01, Page
   Up and `^K` are both 0x0B. `MapKey` ran unconditionally, so nano's
   `^K` (cut line) arrived as Page Up. That bug was independent of the
   Control key and would have bitten on an ADB keyboard too.
3. **The close box did nothing.** It returned `SCR_KEY_QUIT`, which
   nano has no binding for and quietly discarded.

### What replaced it

`libmacscreen` gained a configurable set of Control stand-ins
(`SCR_CTLMOD_CONTROL|OPTION|COMMAND`), a key-injection queue, a menu
hook, and a settable close-box key. **Option is the default stand-in
rather than Command**: Option is not spoken for anywhere in the Mac OS
keyboard interface, while Command carries every menu shortcut a Mac
user already knows.

Chords are decoded from the **virtual key code, not the character
code**, which Option makes mandatory — the KCHR turns Option-O into
`ø`, and Option-E, -U, -I, -N and -` are dead keys that produce no
character at all.

nano gets a menu bar whose items **inject the chord they stand for**, so
the editor cannot tell a menu selection from a keystroke and the port
keeps its zero-modified-lines property. A "Keys" menu toggles the
stand-ins live.

### The escape hatch is the part worth copying

Every menu item routed through the same key mechanism that might be
broken — including Quit. **File ▸ Force Quit** calls `ExitToShell()`
directly: no chord, no dependence on nano listening, a `CautionAlert`
because it cannot save first, and deliberately **no Command
equivalent**, since a key equivalent is the one thing it cannot rely
on. Mouse only.

### A project-wide bug found on the way

`#ifdef TARGET_CPU_PPC` in a `.r` file **has never worked**. Retro68's
`add_application()` opens with a bare `set(REZ_FLAGS)`, clearing
whatever the caller set, and exposes no argument for Rez defines — so
the `set(REZ_FLAGS -d TARGET_CPU_PPC)` lines in `wump`, `spirhunt` and
the rest reach Rez as nothing, and every arch-conditional block takes
its `#else`. Confirmed by building for PowerPC and finding `"68k"` in
the resource fork. The `'cfrg'` those blocks guard is unaffected —
Retro68 generates it itself — but the larger PowerPC `'SIZE'` has never
applied. `nano.r` sidesteps it with the `"^0"` + `ParamText` idiom
already used by `wump.r`'s Debug dialog, choosing the string in C where
`TARGET_CPU_PPC` genuinely is defined.

## Step 6: what running it actually found

Two symptoms reported from Mini vMac — typing scattered junk and left
the cursor blinking at the start of the line, and a prompt raised by a
command never appeared to accept input. They were two unrelated bugs,
and both were in code that had passed every compile and link.

### 1. `nodelay` was a no-op, so nano ran one keystroke behind

`winio.c` reads a key, then drains the rest of the sequence:

    nodelay(frame, TRUE);
    while (TRUE) {
        input = wgetch(frame);
        if (input == ERR) break;      /* never happened */
        key_buffer[waiting_codes++] = input;
    }

`nodelay`, `halfdelay` and `wtimeout` were all "accepted and ignored",
and `wgetch` always blocked. So the drain loop waited for a key that
was not coming, and nano held each keystroke until the NEXT one
arrived. Everything was one behind — which is exactly what "the prompt
does not work" looks like from the outside.

`libmacscreen` gained `scr_getkey_timeout(ticks)`: negative blocks,
zero polls, positive waits. `nodelay`/`halfdelay`/`wtimeout` now set
it, and `raw()`/`cbreak()` put it back to blocking, which is how nano
leaves half-delay mode.

`napms` was stubbed to return immediately too, so every status message
flashed past unread. It now really pauses — pumping update events, and
deliberately **leaving keystrokes in the queue** so a key pressed
during the pause survives.

### 2. The cursor was XOR-drawn and never undrawn

`scr_refresh()` ended in a bare `InvertRect` on the cursor cell, with
nothing erasing the previous one:

- refreshing twice without moving inverted the same cell twice, so the
  cursor **vanished** — it "blinked" as the caller refreshed
- moving it left the old cell inverted unless that row happened to be
  redrawn, so typing **scattered black blocks** through the text

The layer now tracks where the cursor was drawn and erases before
redrawing, skips the work entirely when nothing is dirty and the cursor
has not moved (two inversions per refresh is a flicker on a 68000), and
clears the record in `scr_invalidate()` where every row is repainted
anyway. `curs_set()` was tracking a flag and never acting on it; it now
reaches `scr_show_cursor()`.

### The method note

None of this could have been found by building. A compile and a link
say nothing about whether a stub that returns OK *does the thing*, and
three of these — `nodelay`, `wtimeout`, `napms` — were stubs whose
comments claimed the shortcut was harmless. "Accepted and ignored" is a
claim about behaviour, and only running it can check one.

## Step 7: the menus follow nano, not the Macintosh

Reported from testing: Option-X cut a line and Option-R opened Replace,
while nano's own bottom bar said ^X is Exit and ^R is Read File. The
top and bottom of the screen disagreed about what a letter meant.

Two causes, compounding.

**The menus had been written to Macintosh convention** — Cmd-X for Cut,
Cmd-R for Replace, Cmd-Q for Quit. Those are the right answers for a
Mac application and the wrong ones for a curses editor that advertises
its own chords on screen at all times.

**The emulator maps Alt onto Command.** Mini vMac puts the host Alt key
where a Mac keyboard puts Command, so a user pressing what they
reasonably call "Option" arrives as Cmd — landing on the Mac-convention
equivalents rather than on the Option-as-Control path.

### The rule now

**An item's Command letter is the same letter as the nano chord it
sends, and it carries nano's own name for the command.** Cmd-X,
Option-X and Control-X all produce ^X, which is Exit, which is what the
bottom bar says. There is nothing left for the two halves of the screen
to disagree about.

Cmd-Q is deliberately *not* Quit; Exit is Cmd-X, because nano exits
with ^X. Following the Mac there would rebuild the same trap.

| Menu | Sends |
|---|---|
| Read File ⌘R / Write Out ⌘O / Save ⌘S / Exit ⌘X | `^R` `^O` `^S` `^X` |
| Cut Text ⌘K / Uncut Text ⌘U / Justify ⌘J | `^K` `^U` `^J` |
| Where Is ⌘W / Where Is Next / Replace / Go To Line | `^W` `M-W` `^\` `^_` |
| Get Help ⌘G | `^G` |

Replace and Go To Line have no Command equivalent because `^\` and `^_`
are punctuation a MENU key field cannot carry; they stay on the mouse
and on the chord itself.

### Command now falls through

`MenuKey` is offered the chord first; if **no item claims it**, it is
decoded as a Control stand-in like any other modifier. Menus can only
ever name a handful of a curses program's chords, and where Command is
the only modifier a user can send, swallowing the rest would leave most
of the editor unreachable. `^A`, `^E`, `^Y` and the others now work off
Command without appearing in any menu.

## Step 8: two keyboard vocabularies, and the bottom bar follows

**Keys ▸ nano Key Bindings / Macintosh Key Bindings**, saved in
`nano.ini` beside the application.

| | nano mode | Macintosh mode |
|---|---|---|
| Open a file | Read File ⌘R | Open… ⌘O |
| Save | Save ⌘S | Save ⌘S |
| Leave | Exit ⌘X | Quit ⌘Q |
| Cut / paste | Cut Text ⌘K, Uncut Text ⌘U | Cut ⌘X, Paste ⌘V |
| Search | Where Is ⌘W | Find… ⌘F, Find Again ⌘G |
| Replace | Replace | Replace… ⌘R |
| Help | Get Help ⌘G | Help ⌘/ |

The editor underneath never changes: each Mac chord still *sends* the
nano chord it stands for.

### nano's own key bar is relabelled too, and that is the point

A mode that changed only the menus would be a trap — the user would
read `^K Cut Text` along the bottom of the screen while ⌘X is what
actually cuts, told the wrong thing by the program itself.

`bottombars()` renders `post_one_key(s->keystr, ...)` straight from
`sclist`, and `keystr` is a `const char *` nano only ever reads. So
pointing it at our own strings relabels the bar with **no patch to
nano** — the port's zero-modified-lines property survives. Matching is
by current string, so it converts in both directions with nothing to
remember.

`sclist` does not exist at `initscr()` time — nano builds it at
`shortcut_init()`, later in its own `main`. Hence the generic idle hook
added to `libmacscreen`: a bare `void(*)(void)` called before the layer
waits for a key, which is the earliest moment the table is certain to
exist. The screen layer learns nothing about nano.

### One table, three surfaces

The menu position, both Command letters, both displayed names and both
key-bar strings live in one array in `bindings.c`. Menus, key handling
and nano's own bar are all generated from it, because maintaining them
separately is exactly how the last conflict arose.

### Two findings on the way

**`NANO_TINY` is never defined in this build.** Our hand-written
`config.h` sets `ENABLE_TINY`, but nano's tiny checks test
`NANO_TINY`, which only autoconf ever defines. So every
`#ifndef NANO_TINY` block is compiled in: **this is the full nano, not
the tiny one.** It matters concretely — `^L` is `do_center` in the main
menu here, not `full_refresh`, so switching modes calls `bottombars()`
directly rather than injecting a refresh chord that would scroll the
view as a side effect.

**The ⌘ glyph is one column off, harmlessly.** Mac Roman puts Command
at 0x11, and nano's `advance_over()` charges any byte below 0x20 two
columns, expecting to display it as `^Q`. `bottombars()` positions
every item absolutely, so a miscount inside one item cannot shift
another; the only effect is one column less room for the description.

## Step 9: it could not open a file at all, and three reasons why

### 1. `open()` went to newlib, `stat()` came here

Retro68's newlib **has** an `open()`, so nano linked and looked fine
and could not read a single file. The project has two ideas of what a
path is: `stat()` goes through `shfs_stat`, which speaks the shell's
Unix-style paths and converts them to HFS; newlib's `open()` knows
nothing of that. `open_file()` calls `stat()` and then `open()`, so the
first succeeded and the second failed — nano reported it could not read
a file whose existence it had just confirmed.

`posixopen.c` puts `open`, `close` and `fdopen` through `shfs_fopen`,
so there is once again ONE path-resolution implementation. This is the
same lesson as `clock_t`: **a symbol resolving is not a symbol
working.** The link proved `open` existed; nothing proved it understood
our paths.

### 2. `wscrl` scrolled nothing

nano scrolls its edit window with `wscrl(midwin, ±1)` and then draws
**only the newly exposed line**, because it believes the rest moved.
Ours walked the region copying nothing and asked for a repaint — which
redrew the grid unchanged. Text that should have scrolled off stayed,
new text landed on top of it, and lines appeared in the wrong order.
`libmacscreen` gained a real `scr_scroll(top, bottom, lines)`.

### 3. Line endings, which nano can no longer help with

Classic Mac OS ends a line with CR. nano's format enum is
`{ UNSPECIFIED, NIX_FILE, DOS_FILE }` — **`MAC_FILE` was removed
upstream**, so it reads and writes LF and CRLF and nothing else. A Mac
text file is therefore one enormous line to it, and a file it writes is
unreadable to every other Macintosh application.

Translation is done at the file boundary, invisible to nano: CR to LF
on the way in, LF to CR on the way out. **Keys ▸ Macintosh Line Endings
(CR)**, saved in `nano.ini`, OFF by default — guessing wrong about a
file's format is worse than leaving it alone. Reading sniffs the first
line terminator and does nothing to a file that is already LF.

### The fclose hook needs a different mechanism per architecture

nano finishes a write with `fclose()`, not `close()`, so that is where
the conversion must run — and where the descriptor slot must be freed,
or four saves would exhaust the table. The two linkers disagree, and
this was settled by building both rather than by reasoning:

| | Defining `fclose` | `-Wl,--wrap=fclose` |
|---|---|---|
| **68k** | fails — newlib's `fclose.o` is pulled in anyway, "multiple definition" | **works** |
| **PPC** | **works** — this linker takes ours and never pulls newlib's | fails — CFM descriptors leave `.__real_fclose` undefined |

Both routes end at `_fclose_r`, the function newlib's own `fclose`
wraps, so nothing is bypassed either way.

## Step 10: a real Open dialog

**File ▸ Read File** (nano mode) / **Open…** (Macintosh mode) now shows
the standard Macintosh file dialog instead of leaving the user to type
a pathname into nano's prompt.

Still no patch to nano. The dialog **types the answer**: it injects the
chord that raises nano's filename prompt, then the pathname, then
Return. nano cannot tell the difference. That is what the key-injection
queue is for, and why it now holds 320 entries rather than 8 --
`scr_inject_string()` puts a whole path in, all-or-nothing, since half
a pathname would be worse than none.

The raw chord still reaches nano's own prompt: Option-R goes through
`ControlCodeFor` and never touches the menu, so both routes remain
available.

### SFGetFile, and the path walk it forces

`StandardGetFile` returns a tidy `FSSpec` but is System 7. `SFGetFile`
exists from System 6 -- which is what the 68k build claims -- and
System 7 quietly gives it the modern dialog anyway. The cost is that
its reply names a **working directory**, not a folder, so the path has
to be built by hand: `PBGetWDInfo` to get a real volume and directory
ID, then `PBGetCatInfo` with `ioFDirIndex = -1` walking up parent by
parent to the root, collecting names.

The separator swap in `opendlg.c` mirrors `unix_to_hfs()` in
`shellfs_mac.c` and has to: HFS separates with `:` and allows `/`
inside a name, exactly the reverse of the Unix convention this
project's paths use. A file called "9/10" on the desktop is "9:10" in a
path here. Omitting the swap would produce a path that resolves to
nothing.

## Step 11: macshell runs it — by launching, not linking

`macshell` gained a **`nano [file]`** command. It finds `Nano-68k` /
`Nano-ppc` in the folder the shell itself was launched from and starts
it with `LaunchApplication`, keeping the shell running alongside.

### Why not a shared library, which is what was asked for

Two reasons, and the first is the one that decided it.

**A shared library would not have avoided the GPL.** nano is GPL-3.0.
What matters is that the code ends up in one address space, not how it
got there — dynamic linking is still a combined work, so an external
library beside macshell would have obliged *macshell* to ship under
GPL-3.0 exactly as a static link would. Launching a separate
application is the case the GPL explicitly permits as mere
aggregation. `LICENCE-COMPATIBILITY.md` posed this choice before either
program existed; it is now recorded there as decided.

**And it could not have been built for both machines.** Retro68 ships a
`SharedLibrary` sample for PowerPC, so CFM fragments are supported
there — but Classic Mac OS on 68k has no dynamic linking at all. Half
the supported machines could never have loaded it.

### Which frontends have it

**Both.** `do_nano` and `shlaunch_mac.c` live in `macshell_core`, which
`macshell` (RetroConsole) and `macshellNative` both link — so the
command is in all four binaries, 68k and PowerPC. Confirmed by finding
its strings in each; note that a PowerPC build has no `.code.bin`, so
the artefact to search is the `.APPL` or `.pef`.

### Launching generally, not just nano

The shell can now start any application, four ways:

| Command | Finds it by |
|---|---|
| `nano [FILE]` | name, searched (below) |
| `simpletext [FILE]` / `teachtext` | **creator `'ttxt'`**, via the Desktop Database |
| `open FILE` | the **file's own creator** — what double-clicking does |
| `NAME [FILE]` | a file in the current folder whose Finder type is `'APPL'` |

`open` is why there is no list of "other built-in editors": the
document itself names the program that should open it, and a plain
`TEXT` file with no owner installed falls back to SimpleText.

The bare-name case slots into the shell's existing fallthrough. A file
in the current folder used to be run as a script; it is now started as
an application first if the Finder says it is one, and only treated as
a script otherwise.

**Documents are passed with a real `'odoc'` Apple Event**, sent to the
process `LaunchApplication` returns — the same message the Finder
sends, which every Macintosh application already understands. nano is
the exception: its 68k build reads documents from the Segment Loader at
launch and cannot see an event sent afterwards, so it still gets its
file through `nano.ini`.

### Finding by creator beats searching folders

`PBDTGetPath` + `PBDTGetAPPLSync` asks the **Desktop Database** where
an application lives, which is the lookup the Finder itself performs.
It finds SimpleText wherever the user has actually put it, on any
mounted volume — a guarantee that no list of folder names can make.
Every mounted volume is tried.

### Which names it looks for

Read off the disk image rather than guessed. `BSD-Games-All.dsk` holds:

    :68k:   MacShell-68k  MacShellNative-68k  Nano-68k
    :PPC:   MacShell-ppc  MacShellNative-ppc  Nano-ppc

So the names are `Nano-68k` and `Nano-ppc`, with **no `.APPL`** — that
suffix is a host-side build artefact and never reaches the volume,
though it is tried last in case someone copied a host file across by
hand. Plain `Nano` is tried too.

**Case is not a concern:** HFS compares filenames case-insensitively,
so `nano-68k` finds `Nano-68k` and listing spelling variants would add
nothing.

The **running architecture is tried first**. Both builds normally live
in separate folders, but if someone merges them a PowerPC machine
should start the PowerPC editor rather than the 68k one it would
merely emulate.

### The folders a name is searched in

Rather than failing if the application is not immediately beside the
shell, six places are tried, most-specific first:

1. the folder the shell is currently in
2. the folder the shell itself lives in
3. that folder's parent — the builds sit in `:68k:` and `:PPC:`, so a
   sibling of those is a plausible place for something to be dragged to
4. the boot volume's root
5. the boot volume's `Applications`
6. the boot volume's `Apple Extras`

"Where this application lives" comes from `GetProcessInformation` with
`processAppSpec`, **not** the current directory — the shell moves that
around as the user changes folders, so by the time a command runs it
says nothing about where the program was launched from.
`machinedb.c`'s bare relative `shfs_fopen("macmodels.json")` gets away
with it; a launch cannot.

`launchContinue` keeps macshell running. Without it the shell would be
replaced by the program it started and there would be nothing to come
back to.

The path-to-`FSSpec` conversion goes through a newly exported
`shfs_hfs_path()`, so the separator swap between HFS and shell paths
still has exactly **one** implementation. Copying it into a second file
is how the two would eventually disagree.

### Passing the file, and why not an Apple Event

A document normally reaches an application as an `'odoc'` Apple Event
packed into the launch parameters — which is what `maclaunch.c` reads
on the way in. Building one by hand is a substantial piece of Apple
Event machinery that could not be tested from here, and getting it
subtly wrong would launch the editor with no file and no explanation.

So macshell writes the path into `nano.ini` as `openfile=` immediately
before launching, and nano consumes and clears the key at startup. It
is unglamorous, identical on both architectures, and reuses a channel
that already existed. The key is cleared as it is read, so a later
launch from the Finder does not silently reopen yesterday's file, and
a document dropped on the icon wins over a pending handoff.

The desktop builds get `shlaunch_posix.c`, which refuses and says so.
Shelling out to the host's own nano would look like success while
testing nothing about the Macintosh launch path — the kind of simulated
pass this port has been caught by before.

## What is left, and it is all on real hardware

1. **Running it.** `napms` returns at once, `beep` is silent, `wscrl`
   marks a repaint rather than copying rows, and the regex shim is
   BRE-only, so `REG_EXTENDED` patterns quietly find nothing. None of
   that shows up in a compile or a link, and none of it has been tried
   under Mini vMac or Basilisk II yet.
2. **Memory.** 313 KB of CODE resources is not obviously out of reach,
   but it is untested against a real `'SIZE'` partition.

## Licensing, unchanged

nano is GPL-3.0. It may link `libmacscreen`, `libmaccurses` and
`libmaccompat` — all permissive and original to this project. It must
never link `adventurecore`, which is BSD 4-clause and GPL-incompatible.
See LICENCE-COMPATIBILITY.md.
