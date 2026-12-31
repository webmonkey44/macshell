# Toolchain: Windows 32-bit via mingw-w64, targeting Windows XP and later.
#
#   Debian/Ubuntu:  apt install mingw-w64
#   Fedora:         dnf install mingw32-gcc
#   Arch:           pacman -S mingw-w64-gcc
#   macOS:          brew install mingw-w64
#
# The subsystem-version pin is the part people miss: without it
# mingw-w64 stamps a newer subsystem into the PE header and XP refuses
# the binary with "not a valid Win32 application", even though every
# API it calls exists in XP.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86)

set(TOOLCHAIN_PREFIX i686-w64-mingw32)
set(CMAKE_C_COMPILER   ${TOOLCHAIN_PREFIX}-gcc)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN_PREFIX}-g++)
set(CMAKE_RC_COMPILER  ${TOOLCHAIN_PREFIX}-windres)

set(CMAKE_FIND_ROOT_PATH /usr/${TOOLCHAIN_PREFIX})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)

# Windows XP is 5.1.
add_compile_definitions(_WIN32_WINNT=0x0501 WINVER=0x0501)

# Static runtime so the .exe stands alone, and an XP-compatible PE header.
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "-static -static-libgcc -Wl,--major-subsystem-version,5 -Wl,--minor-subsystem-version,1")

set(WIN_BITS 32 CACHE STRING "" FORCE)
