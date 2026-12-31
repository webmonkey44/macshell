project(Wump C)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

# Pass arch define to Rez so #ifdef TARGET_CPU_PPC works in .r files
if(MAC_ARCH STREQUAL "ppc")
    set(REZ_FLAGS -d TARGET_CPU_PPC)
else()
    set(REZ_FLAGS -d TARGET_CPU_68K)
endif()

# Retro68's add_application() derives every output file (.bin, .APPL,
# .dsk, ...) directly from this name, so baking the architecture in
# here is what actually renames the compiled binaries -- e.g.
# Wump-68k.bin / Wump-68k.APPL / Wump-68k.dsk on the 68k build, and
# Wump-ppc.* on the PowerPC build.
set(APP_NAME "Wump-${MAC_ARCH}")

# Cave/movement/shooting logic now lives in shared/libwumpcore,
# linked below -- this frontend is just wump.c (Mac Toolbox init/menus
# + stdio output) plus the resource file. wumpNative/ links the same
# core library.
add_application(${APP_NAME} CONSOLE
        wump.c
        wump.r
)


target_link_libraries(${APP_NAME}
    wumpcore
    maccommon
    RetroConsole
    m
)
