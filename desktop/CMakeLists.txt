# Top-level CMake for DESKTOP builds (Windows / Linux / BSD / Unix).
#
# Lives in its own directory because the Mac build needs a completely
# different top-level file (Retro68 toolchain, add_application macro,
# resource compilation). Keeping them apart avoids one CMakeLists full
# of if(RETRO68) branches that nobody can follow.
#
#   Unix:     cmake -S desktop -B build/unix && cmake --build build/unix
#   Windows:  cmake -S desktop -B build-win \
#                   -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86.cmake
#
# Or just run ./build-all-archs.sh, which drives every target.
cmake_minimum_required(VERSION 3.10)
project(BSDGamesDesktop C)

set(CMAKE_C_STANDARD 99)
# Keep GNU extensions on (-std=gnu99 rather than -std=c99).
#
# Strict ISO C99 turns off glibc's default feature-test macros, and on
# newer glibc that leaves <stdlib.h> referring to int32_t in
# struct random_data without <stdint.h> having been pulled in --
# "error: unknown type name 'int32_t'" from inside a system header,
# which looks alarming but has nothing to do with this code. GCC 16
# with a current glibc hits it; older combinations do not, which is why
# it only showed up on a newer machine.
set(CMAKE_C_EXTENSIONS ON)
add_compile_definitions(_DEFAULT_SOURCE)
get_filename_component(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)

if(WIN32)
    # Name the binaries after the ACTUAL word size rather than after the
    # "win32" API family -- an earlier revision hardcoded "-win32" and so
    # produced adventure-win32.exe from a 64-bit build, which is worse
    # than useless when both sit in the same folder.
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(WIN_SUFFIX "win64")
        set(ARCH_STR   "Win64")
    else()
        set(WIN_SUFFIX "win32")
        set(ARCH_STR   "Win32")
    endif()
else()
    set(ARCH_STR "Unix")
    find_package(X11)
    if(NOT X11_FOUND)
        message(WARNING
            "libX11 headers not found -- building console frontends only. "
            "Install libx11-dev (Debian/Ubuntu) or libX11-devel (Fedora) "
            "to get the GUI builds.")
    endif()
endif()

set(COMMON_SRCS
    # Colour rendering is a property of the transcript, so every
    # frontend links it -- the games' output can carry escapes too.
    ${REPO_ROOT}/shared/libcommon/shcolor.c
    ${REPO_ROOT}/shared/libcommon/debuglog.c
    ${REPO_ROOT}/shared/libcommon/config.c
    ${REPO_ROOT}/shared/libcommon/textfile.c
    ${REPO_ROOT}/platform/common/tg_adapter.c)

# NOTE: shared/compat is deliberately NOT on the include path.
# It holds stub headers for the Classic Mac port -- including an empty
# sys/types.h -- and putting it here makes the system <stdlib.h>
# resolve <sys/types.h> to that stub, so int32_t is never defined and
# the compile dies inside a system header. The compat stubs are only
# ever needed under -DMAC_PORT, which desktop builds do not define.
set(COMMON_INCLUDES
    ${REPO_ROOT}/platform/common
    ${REPO_ROOT}/shared/libcommon
    ${REPO_ROOT}/shared/libadventurecore
    ${REPO_ROOT}/shared/libwumpcore
    ${REPO_ROOT}/shared/libspirhuntcore
    ${REPO_ROOT}/shared/libmacshell)

# Each text game shares one frontend per platform, built once per game
# via a -D flag. See platform/common/textgame.h.
set(ADVENTURE_SRCS
    ${REPO_ROOT}/shared/libadventurecore/adventure_core.c
    ${REPO_ROOT}/shared/libadventurecore/advent_data.c
    ${REPO_ROOT}/shared/libadventurecore/advent_campaign.c
    ${REPO_ROOT}/shared/libadventurecore/advent_campaign2.c
    ${REPO_ROOT}/shared/libadventurecore/advent_loader.c
    ${REPO_ROOT}/shared/libadventurecore/adventure_test.c)
set(WUMP_SRCS     ${REPO_ROOT}/shared/libwumpcore/wump_core.c)
set(SHELL_SRCS
    ${REPO_ROOT}/shared/libmacshell/shell.c
    ${REPO_ROOT}/shared/libmacshell/commands.c
    ${REPO_ROOT}/shared/libmacshell/procfs.c
    ${REPO_ROOT}/shared/libmacshell/fastfetch.c
    ${REPO_ROOT}/shared/libmacshell/vars.c
    ${REPO_ROOT}/shared/libmacshell/script.c
    ${REPO_ROOT}/shared/libmacshell/textutils.c
    ${REPO_ROOT}/shared/libmacshell/macbin.c
    ${REPO_ROOT}/shared/libmacshell/macarc.c
    ${REPO_ROOT}/shared/libmacshell/shregex.c
    ${REPO_ROOT}/shared/libmacshell/man.c
    ${REPO_ROOT}/shared/libmacshell/shpool.c
    ${REPO_ROOT}/shared/libmacshell/mactrap.c
    ${REPO_ROOT}/shared/libmacshell/machinedb.c
    ${REPO_ROOT}/shared/libmacshell/shellfs_posix.c
    # The `nano` command launches the editor on Classic Mac OS; here it
    # reports that it is not implemented. See shlaunch.h.
    ${REPO_ROOT}/shared/libmacshell/shlaunch_posix.c
    ${REPO_ROOT}/shared/libmacshell/shrc.c
    ${REPO_ROOT}/shared/libmacshell/shalias.c
    ${REPO_ROOT}/shared/libmacshell/shproc_posix.c
    ${REPO_ROOT}/shared/libmacshell/shmods_posix.c)
set(SPIRHUNT_SRCS ${REPO_ROOT}/shared/libspirhuntcore/spirhunt_core.c)

# `unixOnly` marks a target that is not built for Windows. macshell is
# the one: Windows already has cmd, PowerShell and WSL, so a Unix shell
# emulator there is redundant. Its reason to exist is Classic Mac OS,
# where there is no shell at all.
function(add_game_frontend game gamedef gsrcs unixOnly)
    # console -- one source file serves Windows and Unix alike
    if(WIN32 AND unixOnly)
        return()                      # not built for Windows at all
    endif()

    if(WIN32)
        set(CONSOLE_NAME ${game}-console-${WIN_SUFFIX})
    else()
        set(CONSOLE_NAME ${game}-console)
    endif()
    add_executable(${CONSOLE_NAME}
        ${REPO_ROOT}/platform/console/console_main.c ${gsrcs} ${COMMON_SRCS})
    target_include_directories(${CONSOLE_NAME} PRIVATE ${COMMON_INCLUDES})
    target_compile_definitions(${CONSOLE_NAME} PRIVATE ${gamedef} MAC_ARCH_STR="${ARCH_STR}")
    if(NOT WIN32)
        target_link_libraries(${CONSOLE_NAME} m)
    endif()

    if(WIN32)
        add_executable(${game}-${WIN_SUFFIX} WIN32
            ${REPO_ROOT}/platform/win32/win32_main.c ${gsrcs} ${COMMON_SRCS})
        target_include_directories(${game}-${WIN_SUFFIX} PRIVATE ${COMMON_INCLUDES})
        target_compile_definitions(${game}-${WIN_SUFFIX} PRIVATE ${gamedef} MAC_ARCH_STR="${ARCH_STR}")
        target_link_libraries(${game}-${WIN_SUFFIX} gdi32 user32)
    elseif(X11_FOUND)
        # Native X11. Also runs on Wayland through XWayland; see
        # platform/README.md for what a native Wayland backend needs.
        add_executable(${game}-x11
            ${REPO_ROOT}/platform/x11/x11_main.c ${gsrcs} ${COMMON_SRCS})
        target_include_directories(${game}-x11 PRIVATE ${COMMON_INCLUDES} ${X11_INCLUDE_DIR})
        target_compile_definitions(${game}-x11 PRIVATE ${gamedef} MAC_ARCH_STR="${ARCH_STR}")
        target_link_libraries(${game}-x11 ${X11_LIBRARIES} m)
    endif()
endfunction()

add_game_frontend(adventure TG_GAME_ADVENTURE "${ADVENTURE_SRCS}" OFF)
add_game_frontend(wump      TG_GAME_WUMP      "${WUMP_SRCS}"      OFF)
add_game_frontend(spirhunt  TG_GAME_SPIRHUNT  "${SPIRHUNT_SRCS}"  OFF)

# macshell is not a game, but it is line-driven in exactly the same way,
# so it reuses the identical console and X11 frontends. NOT built for
# Windows -- see add_game_frontend() above.
add_game_frontend(macshell  TG_GAME_SHELL     "${SHELL_SRCS}"    ON)

# Campaign data files must sit beside the executables for the runtime
# loader to find them.
file(GLOB CAMPAIGN_DATA ${REPO_ROOT}/campaigns/*.dat)
if(CAMPAIGN_DATA)
    file(COPY ${CAMPAIGN_DATA} DESTINATION ${CMAKE_BINARY_DIR})
endif()
