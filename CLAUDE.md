# MacShell and friends: notes for Claude Code

Read README.md first. Current status and open bugs: the top of
CONTINUE_HERE.md. (CONTINUE_HERE.json is an older machine-readable log,
September 2026.)

## Priorities

MacShell and Nano are the project; keep them Mac-native (Mac paths,
Finder types, Toolbox), not Unix clones. The games, the Native game
frontends and the desktop builds are experiments, built as test
programs for the code MacShell and Nano use.

## Build

    export RETRO68=~/macdev/Retro68-build      # this machine
    ./build-all-archs.sh 68k ppc
    ./build-all-archs.sh                       # + unix, win32, win64

Retro68 needs tools/retro68/bsd2mac-fixes.patch (console menu hook,
page-aligned PEF code). Logs in build/logs/. All output under build/.

## Layout

- macshell/ (console, RetroConsole) and macshellNative/ (own window,
  libnativeui transcript view) share shared/libmacshell.
- nanoApp/ = GNU nano (tools/reference/editors/nano, unmodified) on
  libmaccurses -> libmacscreen. GPL-3: it must never link game code.
- Game cores in shared/lib*core; frontends per game: console
  (adventure/, wump/, spirhunt/, tetris/), *Native/ (windowed),
  platform/ (Windows, Unix).
- shared/libcommon: config, debug log, boottrace, consolemenu (menus
  for console apps via retro_console_event_hook).

## Conventions

- Mac code under `#ifdef MAC_PORT`; arch via TARGET_CPU_PPC/68K, also
  passed to Rez as REZ_FLAGS.
- Console apps: init the Toolbox and menus before the first output,
  then console_menus_install(handler). RetroConsole skips its own init.
- Games log with debug=1 in their .ini (default on); MacShell and Nano
  do not log. boottrace writes "<name> startup log" beside the app.
- PowerPC: the PEF code is file-mapped with VM on (page aligned, see
  the patch); SIZE partitions only need to cover the heap.

## Testing

- 68k: Mini vMac (~/macdev/minivmac). PowerPC: QEMU mac99 + Mac OS 9.1
  (~/macdev/qemu-ppc, see ~/macdev/VM-NOTES.md); also a real Power Mac
  7600 (Mac OS 9.0) owned by the user.
- /tmp is RAM on this machine: emulator output always through
  `head -c` to a file on disk.

## Never commit

campaigns/mcdonald551.dat, campaigns/long751.dat and the advent-family
sources without a licence notice (see .gitignore). They stay local.
