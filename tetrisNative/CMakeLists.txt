project(TetrisNative C)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

if(MAC_ARCH STREQUAL "ppc")
    set(REZ_FLAGS -d TARGET_CPU_PPC)
else()
    set(REZ_FLAGS -d TARGET_CPU_68K)
endif()

# Deliberately NOT using add_application's CONSOLE flag (compare
# tetris/CMakeLists.txt). tetrisNative never touches stdio -- no
# printf, no getchar -- it's a pure QuickDraw/Window Manager app with
# a single window. That's what eliminates the console-window-vs-
# game-window focus switching that caused input latency in the
# CONSOLE-linked Tetris build: there's only ever one window here, and
# native Dialogs (which the Mac Toolbox itself keeps correctly
# focused/modal) handle the rest. Without CONSOLE, this also links as
# plain C rather than pulling in RetroConsole's C++ runtime.
set(APP_NAME "TetrisNative-${MAC_ARCH}")

add_application(${APP_NAME}
    tetrisNative.c
    tetrisNative.r
)

target_link_libraries(${APP_NAME}
    maccommon
    m
)
