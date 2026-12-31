project(SpirhuntNative C)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

if(MAC_ARCH STREQUAL "ppc")
    set(REZ_FLAGS -d TARGET_CPU_PPC)
else()
    set(REZ_FLAGS -d TARGET_CPU_68K)
endif()

# Deliberately NOT using add_application's CONSOLE flag (compare
# spirhunt/CMakeLists.txt). spirhuntNative never touches stdio -- it's
# a pure QuickDraw/TextEdit app with a single scrolling transcript +
# input box, same as adventureNative/wumpNative. Both frontends link
# the same spirhuntcore library for all gameplay logic.
set(APP_NAME "SpirhuntNative-${MAC_ARCH}")

add_application(${APP_NAME}
    spirhuntNative.c
    spirhuntNative.r
)

target_link_libraries(${APP_NAME}
    spirhuntcore
    nativeui
    maccommon
    m
)
