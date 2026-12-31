# macshell -- console build (RetroConsole), the simplest way to use the
# shell on a Mac. macshellNative/ is the windowed one.
set(APP_NAME "MacShell-${MAC_ARCH}")
# shellfs_mac.c is NOT listed here: macshell_core already contains it.
# Compiling it into the app as well was redundant -- harmless with a
# static library, since the linker then never pulls the archive member,
# but misleading to read.
add_application(${APP_NAME} CONSOLE
    macshell.c
    macshell.r
)
target_link_libraries(${APP_NAME} sshd_core macshell_core maccommon)
# Drop the SSH code nothing calls (see shared/libsshd/CMakeLists.txt).
target_link_options(${APP_NAME} PRIVATE -Wl,--gc-sections)

# Data read from beside the application at run time, never compiled in.
include(${CMAKE_SOURCE_DIR}/cmake/MacDiskImage.cmake)
# One call, one mount cycle -- see add_datafiles_to_disk().
add_datafiles_to_disk(${APP_NAME}
    ${CMAKE_SOURCE_DIR}/shared/libmacshell/macmodels.json
    ${CMAKE_SOURCE_DIR}/shared/libmacshell/manpages.json
    ${CMAKE_SOURCE_DIR}/shared/libmacshell/macprompts.json)
