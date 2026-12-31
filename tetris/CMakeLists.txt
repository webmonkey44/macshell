project(Tetris C)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

if(MAC_ARCH STREQUAL "ppc")
    set(REZ_FLAGS -d TARGET_CPU_PPC)
else()
    set(REZ_FLAGS -d TARGET_CPU_68K)
endif()

# See wump/CMakeLists.txt for why the architecture is baked into the
# name passed to add_application() -- that's what actually renames
# the compiled binaries (Tetris-68k.bin / Tetris-ppc.bin, etc).
set(APP_NAME "Tetris-${MAC_ARCH}")

add_application(${APP_NAME} CONSOLE
    tetris.c
    tetris.r
)

target_link_libraries(${APP_NAME}
    maccommon
    RetroConsole
    m
)
