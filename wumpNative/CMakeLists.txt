project(WumpNative C)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

if(MAC_ARCH STREQUAL "ppc")
    set(REZ_FLAGS -d TARGET_CPU_PPC)
else()
    set(REZ_FLAGS -d TARGET_CPU_68K)
endif()

# Deliberately NOT using add_application's CONSOLE flag (compare
# wump/CMakeLists.txt). wumpNative never touches stdio -- it's a pure
# QuickDraw/TextEdit app with a single scrolling transcript + input
# box, same as adventureNative. Both frontends link the same
# wumpcore library for all gameplay logic.
set(APP_NAME "WumpNative-${MAC_ARCH}")

add_application(${APP_NAME}
    wumpNative.c
    wumpNative.r
)

target_link_libraries(${APP_NAME}
    wumpcore
    nativeui
    maccommon
    m
)
