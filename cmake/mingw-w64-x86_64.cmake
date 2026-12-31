# Toolchain: Windows 64-bit via mingw-w64, targeting Windows XP
# Professional x64 Edition and later.
#
#   Debian/Ubuntu:  apt install mingw-w64
#   Fedora:         dnf install mingw64-gcc
#
# NOTE ON XP x64: it is built on the Windows Server 2003 SP1 kernel and
# so reports version 5.2, NOT 5.1. Pinning the subsystem to 5.1 here
# would produce a binary XP x64 rejects; 5.2 is the correct floor for
# 64-bit, and it is also the lowest 64-bit Windows that exists, so this
# covers every 64-bit target from XP x64 upward.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(TOOLCHAIN_PREFIX x86_64-w64-mingw32)
set(CMAKE_C_COMPILER   ${TOOLCHAIN_PREFIX}-gcc)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN_PREFIX}-g++)
set(CMAKE_RC_COMPILER  ${TOOLCHAIN_PREFIX}-windres)

set(CMAKE_FIND_ROOT_PATH /usr/${TOOLCHAIN_PREFIX})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)

# XP x64 / Server 2003 is 5.2.
add_compile_definitions(_WIN32_WINNT=0x0502 WINVER=0x0502)

set(CMAKE_EXE_LINKER_FLAGS_INIT
    "-static -static-libgcc -Wl,--major-subsystem-version,5 -Wl,--minor-subsystem-version,2")

set(WIN_BITS 64 CACHE STRING "" FORCE)
