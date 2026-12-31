# libsshd -- the SSH server (see sshd.h). The Mac builds use MacTCP;
# sshnet_posix.c is for the Unix test build only.
add_library(sshd_core STATIC
    sshd.c
    sshd_shell.c
    sshcrypto.c
    sshrng.c
    sftp.c
    sshnet_mactcp.c
    monocypher.c
)
target_compile_definitions(sshd_core PUBLIC SSHD_SFTP)
target_include_directories(sshd_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(sshd_core PUBLIC macshell_core)
# Each function in its own section, so the applications' --gc-sections
# drops what is not called (most of Monocypher: Argon2, BLAKE2b ...).
# 68k optimises for size: the code lives in the application heap, and
# the key exchange runs once per connection. PowerPC optimises for speed.
target_compile_options(sshd_core PRIVATE -ffunction-sections -fdata-sections)
if(MAC_ARCH STREQUAL "68k")
    target_compile_options(sshd_core PRIVATE -Os)
else()
    target_compile_options(sshd_core PRIVATE -O2)
endif()
