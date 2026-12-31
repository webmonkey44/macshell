# Retro68 patches

bsd2mac-fixes.patch applies to Retro68 (github.com/autc04/Retro68,
tested on master of 2026-12-13). The console apps need it to link.

    cd Retro68
    patch -p1 < /path/to/bsd2mac/tools/retro68/bsd2mac-fixes.patch
    cd ../Retro68-build
    ../Retro68/build-toolchain.bash

What it changes:

- MakePEF: the code section starts at file offset 0x1000. With virtual
  memory on, the Code Fragment Manager file-maps code only when it is
  page aligned; otherwise it copies all of it into the application
  heap.
- InitConsole: skip InitGraf..InitMenus when the program already did
  them. A second InitMenus wipes the program's menu bar.
- ConsoleWindow: menu clicks, Cmd-keys and desk accessory clicks were
  dropped while the console waited for input. They now go to
  retro_console_event_hook, which the program sets
  (shared/libcommon/consolemenu.c). Without a hook the menu still
  tracks, desk accessories get SystemClick, and Cmd-Q quits.
- libretro open(): used fsRdWrPerm for every open, so reading a file
  on a CD or a locked disk failed. It now opens with the permission
  the flags ask for.
