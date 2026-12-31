# MacShell Server -- the shell over SSH, no window (macshellServer.c).
set(APP_NAME "MacShellServer-${MAC_ARCH}")
add_application(${APP_NAME}
    macshellServer.c
    macshellServer.r
)
target_link_libraries(${APP_NAME} sshd_core macshell_core maccommon)
# Drop the SSH code nothing calls (see shared/libsshd/CMakeLists.txt).
target_link_options(${APP_NAME} PRIVATE -Wl,--gc-sections)

include(${CMAKE_SOURCE_DIR}/cmake/MacDiskImage.cmake)
add_datafiles_to_disk(${APP_NAME}
    ${CMAKE_SOURCE_DIR}/shared/libmacshell/macmodels.json
    ${CMAKE_SOURCE_DIR}/shared/libmacshell/manpages.json
    ${CMAKE_SOURCE_DIR}/shared/libmacshell/macprompts.json)
