# libmacshell -- the shell core: parser, POSIX utilities and the
# synthetic /proc. Frontend-agnostic in exactly the way the game cores
# are: it emits through sh_out()/sh_outf() and consumes one line at a
# time, so the same console/X11/Win32/Mac frontends serve it.
#
# The filesystem backend is chosen here: the Mac build uses the File
# Manager, everything else uses POSIX.
#
# It is a SEPARATE library from the shell proper because nano needs it
# too. libmaccompat's stat()/opendir() are implemented over shfs_*, so
# that nano and the shell resolve HFS paths through one implementation
# rather than two that can disagree -- but nano has no use for the
# parser, the command table or the man pages, and pulling the whole
# shell into a 68k editor to reach shfs_stat is not a trade worth
# making. These three files are self-contained: shellfs_mac.c needs
# procfs.c for the synthetic /proc, and procfs.c needs mactrap.c to ask
# Gestalt what machine it is on. Nothing else.
add_library(macshellfs STATIC
    shellfs_mac.c
    procfs.c
    mactrap.c
    # Here rather than in macshell_core because procfs.c -- which is in
    # this library -- reports a directory per running process and needs
    # it.
    shproc_mac.c
    shmods_mac.c
)
target_include_directories(macshellfs PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(macshell_core STATIC
    shell.c
    commands.c
    # Launching the editor, not linking it -- see shlaunch.h.
    # Here rather than in macshellfs because it needs libcommon's
    # config file, and macshellfs is deliberately minimal so nano
    # can link it without dragging the shell in.
    shlaunch_mac.c
    # The required Apple events, for both applications (see macae.h).
    macae.c
    shrc.c
    shalias.c
    fastfetch.c
    vars.c
    script.c
    textutils.c
    macbin.c
    macarc.c
    shregex.c
    man.c
    shpool.c
    machinedb.c
)
# maccommon comes with it: shlaunch_mac.c writes the file to open into
# the editor's settings file, which is libcommon's config reader.
target_link_libraries(macshell_core PUBLIC macshellfs maccommon)
target_include_directories(macshell_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/shared/libcommon
    ${CMAKE_SOURCE_DIR}/shared/compat
)
# The file converters run once in a while and must stay small: size
# first on 68k, where code lives in the application heap.
if(MAC_ARCH STREQUAL "68k")
    set_source_files_properties(macbin.c macarc.c PROPERTIES COMPILE_OPTIONS "-Os")
endif()
