cmake_minimum_required(VERSION 3.5)
# CXX is enabled alongside C because Retro68's RetroConsole library (the
# text console window each game links via add_application(... CONSOLE ...))
# is implemented in C++ and must be linked with the C++ driver.
project(BSDGamesMac C CXX)

# ---------------------------------------------------------------------------
# Dual-architecture build: 68k and PowerPC
#
# Configure ONCE per architecture using the appropriate toolchain file:
#
#   68k:
#     cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68>/toolchain/m68k-apple-macos/cmake/retro68.toolchain.cmake
#
#   PowerPC:
#     cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68>/toolchain/powerpc-apple-macos/cmake/retro68.toolchain.cmake
#
# Or use build-all-archs.sh to do both in one shot.
# ---------------------------------------------------------------------------

# Detect active architecture.
#
# CMAKE_SYSTEM_PROCESSOR alone is not enough: Retro68's PowerPC
# toolchain file does not set it to "powerpc", so a PPC build fell
# through to the 68k branch. That was not merely cosmetic -- it named
# the PPC binaries "-68k" AND compiled them with -DTARGET_CPU_68K=1,
# so any code branching on the architecture was wrong. The compiler
# path is the reliable signal, since the toolchains are named
# m68k-apple-macos-gcc and powerpc-apple-macos-gcc.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "powerpc|ppc" OR
   CMAKE_C_COMPILER MATCHES "powerpc-apple-macos")
    set(MAC_ARCH "ppc")
    add_compile_options(-DTARGET_CPU_PPC=1)
    message(STATUS "Target architecture: PowerPC (CFM)")
else()
    set(MAC_ARCH "68k")
    add_compile_options(-DTARGET_CPU_68K=1)
    message(STATUS "Target architecture: 68k")
endif()

# Shared compat shims
set(COMPAT_DIR "${CMAKE_SOURCE_DIR}/shared/compat")

# Common flags
add_compile_options(
    -DMAC_PORT
    -Wno-implicit
    -Wno-return-type
)

# PPC Toolbox structs want 68k-compatible alignment. Not every Retro68
# PowerPC toolchain accepts -malign-mac68k, though: newer ones offer
# only "natural" and "power" and reject the flag outright with
#   error: unrecognized argument in option '-malign-mac68k'
#
# This went unnoticed for a long time because the architecture
# detection above used to misidentify PPC as 68k, so this branch never
# ran. Fixing the detection exposed it. Probe the flag rather than
# assuming it: where it is unsupported the compiler's default (power
# alignment) is what Classic Mac OS on PowerPC uses anyway.
if(MAC_ARCH STREQUAL "ppc")
    include(CheckCCompilerFlag)
    check_c_compiler_flag("-malign-mac68k" HAVE_MALIGN_MAC68K)
    if(HAVE_MALIGN_MAC68K)
        add_compile_options(-malign-mac68k)
    else()
        message(STATUS
            "PPC: -malign-mac68k not supported by this toolchain; "
            "using the compiler default alignment")
    endif()
endif()

include_directories(${COMPAT_DIR})

# Shared static library: generic text file I/O, config file, debug log.
# See shared/libcommon/CMakeLists.txt for why this is always STATIC.
add_subdirectory(shared/libcommon)

# Shared static library: the macshell command interpreter, its POSIX
# utilities and the synthetic /proc. Same arrangement as the game
# cores -- no I/O of its own, one line at a time.
add_subdirectory(shared/libmacshell)
add_subdirectory(shared/libsshd)

# Cursor-addressable screen, for full-screen programs the transcript
# widget cannot host. Stands alone so GPL code may link it.
add_subdirectory(shared/libmacscreen)

# A curses subset over the screen layer, sized from measurement: nano
# calls 33 distinct curses functions and all 33 are implemented.
add_subdirectory(shared/libmaccurses)

# The POSIX surface a curses editor expects. Sized from measuring what
# nano actually references, not from guesswork.
add_subdirectory(shared/libmaccompat)

# Documents from a Finder launch, so a double-clicked file opens.
add_subdirectory(shared/libmaclaunch)

# Shared static library: Colossal Cave's rooms/objects/verbs data and
# all core gameplay logic, linked by both adventure/ (console) and
# adventureNative/ (pure native window) -- see
# shared/libadventurecore/CMakeLists.txt.
add_subdirectory(shared/libadventurecore)

# Shared static library: Hunt the Wumpus's cave/movement/shooting
# logic, linked by both wump/ (console) and wumpNative/ (pure native
# window) -- see shared/libwumpcore/CMakeLists.txt.
add_subdirectory(shared/libwumpcore)

# Shared static library: SpiRHunt's (BSD Trek) galaxy/sector/combat
# logic, linked by both spirhunt/ (console) and spirhuntNative/ (pure
# native window) -- see shared/libspirhuntcore/CMakeLists.txt.
add_subdirectory(shared/libspirhuntcore)

# Shared static library: the scrolling transcript-view widget used by
# all three native (non-console) frontends -- see
# shared/libnativeui/CMakeLists.txt.
add_subdirectory(shared/libnativeui)

add_subdirectory(wump)
add_subdirectory(wumpNative)
add_subdirectory(spirhunt)
add_subdirectory(spirhuntNative)
add_subdirectory(adventure)
add_subdirectory(adventureNative)
add_subdirectory(tetris)
add_subdirectory(tetrisNative)

add_subdirectory(macshell)
add_subdirectory(macshellServer)
add_subdirectory(macshellNative)

# nano, built only when its source has been fetched. See
# tools/reference/editors/fetch.sh and nanoApp/CMakeLists.txt.
add_subdirectory(nanoApp)
