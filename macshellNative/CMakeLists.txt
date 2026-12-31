# macshellNative -- macshell in a real Macintosh window.
#
# THIS IS THE BUILD TO USE ON 68k. RetroConsole does not work on a 68k
# Mac under Mini vMac with System 7.5.5 -- the console build bombs at
# launch -- while this native QuickDraw frontend runs. The console
# build is fine on PowerPC (confirmed on Mac OS 9), so both are kept.
set(APP_NAME "MacShellNative-${MAC_ARCH}")
# shellfs_mac.c comes from macshell_core; see macshell/CMakeLists.txt.
add_application(${APP_NAME}
    macshellNative.c
    macshellNative.r
)
# Names taken from the real add_library() targets, not guessed: the
# widget library is `nativeui`, and `macnativeui` -- which an earlier
# draft of this file used -- does not exist.
target_link_libraries(${APP_NAME}
    macshell_core
    nativeui
    maccommon
    m
)

# macmodels.json holds the hardware identification table and is read
# from beside the application at run time, never compiled in.
include(${CMAKE_SOURCE_DIR}/cmake/MacDiskImage.cmake)
# One call, one mount cycle -- see add_datafiles_to_disk().
add_datafiles_to_disk(${APP_NAME}
    ${CMAKE_SOURCE_DIR}/shared/libmacshell/macmodels.json
    ${CMAKE_SOURCE_DIR}/shared/libmacshell/manpages.json
    ${CMAKE_SOURCE_DIR}/shared/libmacshell/macprompts.json)
