project(SpiRHunt C)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

if(MAC_ARCH STREQUAL "ppc")
    set(REZ_FLAGS -d TARGET_CPU_PPC)
else()
    set(REZ_FLAGS -d TARGET_CPU_68K)
endif()

# See wump/CMakeLists.txt for why the architecture is baked into the
# name passed to add_application() -- that's what actually renames
# the compiled binaries (SpiRHunt-68k.bin / SpiRHunt-ppc.bin, etc).
set(APP_NAME "SpiRHunt-${MAC_ARCH}")

# Galaxy/sector/combat logic now lives in shared/libspirhuntcore,
# linked below -- this frontend is just spirhunt.c (Mac Toolbox
# init/menus + stdio output) plus the resource file. getpar.c is gone;
# its blocking-prompt role is now the state machine in
# spirhunt_core.c. spirhuntNative/ links the same core library.
add_application(${APP_NAME} CONSOLE
        spirhunt.c
        spirhunt.r
)


target_link_libraries(${APP_NAME}
    spirhuntcore
    maccommon
    RetroConsole
    m
)
