# Desktop frontends — Windows, Linux, BSD, Unix

The three text games (Adventure, Hunt the Wumpus, SpiRHunt) build for
Windows and for Unix from the same sources as the Classic Mac ports.
No engine code was changed to make this work: the game cores were
already frontend-agnostic — they emit text through callbacks and
consume one line at a time — so the desktop frontends only had to
supply those callbacks.

## What gets built

| Frontend | Platforms | Binaries |
|---|---|---|
| Console | Windows + Unix, one source | `adventure`, `wump`, `spirhunt` (`-console.exe` on Windows) |
| X11 | Linux / BSD / any X11 Unix | `adventure-x11`, `wump-x11`, `spirhunt-x11` |
| Win32 | Windows XP → 11, 32- and 64-bit | `adventure.exe`, `wump.exe`, `spirhunt.exe` |

One frontend serves all three games; each is compiled once per game
with a `-DTG_GAME_*` flag. See `platform/common/textgame.h`.

## Building

```sh
./build-all-archs.sh              # every target this machine can build
./build-all-archs.sh unix         # just one target
./build-all-archs.sh 68k ppc      # or a few
RETRO68=/path/to/Retro68-build ./build-all-archs.sh
```

One script now covers Classic Mac (68k and PPC), Unix and both Windows
word sizes. Missing toolchains are skipped with the reason; failures
print the tail of their real output immediately and keep the full log
in `build/logs/`.

The `Makefile.desktop` is a fallback that does the same thing without
CMake:

```sh
make -f Makefile.desktop              # console + X11
make -f Makefile.desktop win32        # Windows 32-bit (XP+)
make -f Makefile.desktop win64        # Windows 64-bit (XP x64+)
```

Cross-compiler: `apt install mingw-w64` (Debian/Ubuntu),
`dnf install mingw32-gcc mingw64-gcc` (Fedora),
`brew install mingw-w64` (macOS).

## Windows XP support

Both word sizes are built and both target XP:

| Build | Subsystem | `_WIN32_WINNT` | Oldest Windows |
|---|---|---|---|
| 32-bit | 5.1 | `0x0501` | Windows XP |
| 64-bit | 5.2 | `0x0502` | Windows XP Professional x64 |

The subsystem pin is the part that usually gets missed. Every API the
frontend calls dates from Windows 95/NT4, but mingw-w64 stamps a newer
subsystem version into the PE header by default, and XP then refuses
the binary outright with *"not a valid Win32 application"*. The
toolchain files pass `--major-subsystem-version` / `--minor-subsystem-version`
explicitly to prevent that.

64-bit uses **5.2, not 5.1**, because XP Professional x64 Edition is
built on the Server 2003 SP1 kernel and reports 5.2. Pinning 5.1 there
would produce a binary XP x64 rejects. 5.2 is also the lowest version
any 64-bit Windows reports, so it covers everything from XP x64 up.

Binaries link the runtime statically, so an `.exe` needs no DLLs
beside it.

## Menus

The desktop frontends now offer the same commands as the Mac build's
menu bar — Game, Campaign, and the hidden Test menu.

**Win32** has a real native menu bar (`HMENU`):

| Menu | Items |
|---|---|
| Game | New Game, Save, Restore, Exit |
| Campaign | one item per world, ticked for the active one; a campaign whose data file is missing is shown **greyed rather than hidden**, so it is clear it exists and what is absent |
| Test | only present when a file named `testing` sits beside the executable, matching the Mac behaviour |

**X11** has no menu bar. Drawing one would mean writing a popup-menu
widget in raw Xlib, so the same actions are on function keys instead,
with **F1** listing them:

```
F2  new game        F3  save        F4  restore
F5  list campaigns  Ctrl+1..9  switch campaign
F9  run tests       Esc  quit
```

**Console** uses typed commands, listed by `menu`: `save`, `restore`,
`campaigns`, `campaign <n>`, `test`.

Campaign and Test menus appear only where they apply. Wump and
SpiRHunt have one world and no test suite, so their adapters report
`tg_campaign_count() == 1` and `tg_testing_enabled() == 0`, and the
frontends simply omit those menus — no game-specific code in any
frontend.

## Wayland

The X11 frontends run on Wayland through **XWayland**, which Mutter
(GNOME), KWin (KDE), Sway and Weston all ship and enable by default.
For most users that is the whole story, and it is why the X11 build is
the one that ships.

A **natively** Wayland client is a different piece of work, not a flag
on this one:

- Wayland has no server-side text drawing at all. X11 gives you
  `XDrawString` and a server-side font; Wayland gives you a pixel
  buffer, so the frontend would need its own glyph rasterisation
  (Pango/Cairo, FreeType, or a bundled bitmap font).
- The window itself needs `wl_compositor` plus the `xdg-shell`
  protocol, whose C bindings are generated from XML by
  `wayland-scanner` at build time.
- Buffers are shared memory the client allocates and manages.

That is a self-contained backend of a few hundred lines and one new
build dependency. It was not written here, and — being honest about
why — the environment this work was done in had neither the Wayland
headers nor network access to install them, so anything written would
have been shipped unverified. The X11-via-XWayland path is verified
and covers the same machines.

## Verification status

Being explicit about what was and was not tested, since the
environment could not build everything:

| Component | Status |
|---|---|
| Console frontends | **Built and played.** All three games, real gameplay through to save/restore. |
| X11 frontends | **Built, linked against real libX11, and run.** Opened a real window under Xvfb and rendered the transcript correctly (screenshot verified). |
| Win32 frontend + menus | **Not compile-verified.** No mingw-w64 available and no network to install it. Syntax-checked in both 32- and 64-bit pointer models against a stub `windows.h`, which catches typos and pointer-width errors but is not a real SDK build. **Treat the first mingw build as a debugging pass.** |
| CMake build files | **Not verified** — no `cmake` in the environment. `Makefile.desktop` uses the exact commands that were verified, and is the safer path if CMake misbehaves. |
| Wayland | **Not implemented** (see above). |
| Tetris on desktop | **Not done.** Unlike the other three, Tetris still has its game logic entangled with the Mac Toolbox; it needs the same core/frontend split the others already have before it can build here. |

## Adding a fourth game

The split is what makes this cheap. A game qualifies when its core
exposes a reset entry point, a "feed one line" entry point, and output
callbacks it does not implement itself. Then:

1. Add a branch to `platform/common/tg_adapter.c` mapping those onto
   the `TextGame` descriptor.
2. Add the game to `desktop/CMakeLists.txt` and `Makefile.desktop`.

No frontend code changes.
