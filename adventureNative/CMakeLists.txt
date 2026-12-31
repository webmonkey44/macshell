project(AdventureNative C)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

if(MAC_ARCH STREQUAL "ppc")
    set(REZ_FLAGS -d TARGET_CPU_PPC)
else()
    set(REZ_FLAGS -d TARGET_CPU_68K)
endif()

# Deliberately NOT using add_application's CONSOLE flag (compare
# adventure/CMakeLists.txt). adventureNative never touches stdio --
# no printf, no fgets -- it's a pure QuickDraw/TextEdit app with a
# single scrolling window. Both frontends link the same adventurecore
# library for all gameplay logic; only the output/input mechanism
# (and therefore the adv_puts/adv_printf implementations) differ.
set(APP_NAME "AdventureNative-${MAC_ARCH}")

add_application(${APP_NAME}
    adventureNative.c
    adventureNative.r
)

target_link_libraries(${APP_NAME}
    adventurecore
    nativeui
    maccommon
    m
)

# Campaigns beyond the two built-in worlds are loaded from data files at
# run time, so they must be ON the disk image -- otherwise the Campaign
# menu can only ever offer the built-in pair.
include(${CMAKE_SOURCE_DIR}/cmake/MacDiskImage.cmake)
add_campaign_data_to_disk(${APP_NAME})
