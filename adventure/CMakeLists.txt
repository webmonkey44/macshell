project(Adventure C)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

if(MAC_ARCH STREQUAL "ppc")
    set(REZ_FLAGS -d TARGET_CPU_PPC)
else()
    set(REZ_FLAGS -d TARGET_CPU_68K)
endif()

# See wump/CMakeLists.txt for why the architecture is baked into the
# name passed to add_application() -- that's what actually renames
# the compiled binaries (Adventure-68k.bin / Adventure-ppc.bin, etc).
set(APP_NAME "Adventure-${MAC_ARCH}")

# rooms.c/objects.c/verbs.c and all core gameplay logic now live in
# shared/libadventurecore, linked below -- this frontend is just
# adventure.c (Mac Toolbox init/menus + stdio output) plus the
# resource file. adventureNative/ links the same core library.
add_application(${APP_NAME} CONSOLE
        adventure.c
        adventure.r
)


target_link_libraries(${APP_NAME}
    adventurecore
    maccommon
    RetroConsole
    m
)

# Campaigns beyond the two built-in worlds are loaded from data files at
# run time, so they must be ON the disk image -- otherwise the Campaign
# menu can only ever offer the built-in pair.
include(${CMAKE_SOURCE_DIR}/cmake/MacDiskImage.cmake)
add_campaign_data_to_disk(${APP_NAME})
