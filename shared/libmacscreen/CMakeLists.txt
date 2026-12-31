# libmacscreen -- a cursor-addressable character screen over QuickDraw.
#
# Deliberately depends on NOTHING else in this project. It must stay
# linkable by GPL code (nano), so it cannot pull in anything whose
# licence would conflict -- and in particular never adventurecore,
# which is BSD 4-clause and GPL-incompatible. See
# tools/reference/editors/LICENCE-COMPATIBILITY.md.
# mactrace.c is here rather than in nanoApp because libmaccurses needs
# it too: the useful trace points are spread across the screen layer,
# the curses layer and the application, and all three already link this
# library. It adds no dependency -- File Manager calls only.
add_library(macscreen STATIC macscreen.c mactrace.c)
# shared/compat is PRIVATE, not PUBLIC: macscreen.h includes nothing, so
# no consumer needs it -- and propagating it forced nano to inherit
# shared/compat's deliberately empty sys/types.h and sys/stat.h stubs,
# which broke nano's build (struct stat / struct timespec never
# defined). macscreen.c itself only needs the Toolbox headers and libc.
target_include_directories(macscreen
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${CMAKE_SOURCE_DIR}/shared/compat
)
