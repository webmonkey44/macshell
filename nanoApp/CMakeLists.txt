# nano for Classic Mac OS.
#
# nano's source is VENDORED, in tools/reference/editors/nano/src, so
# this builds offline with no fetch step. It is 724K across 18 files --
# less than twice this project's own campaign data, and the "too large
# to vendor" reasoning that once applied here was inherited from vim,
# where 17MB genuinely is too much. It did not survive being checked.
#
# The target still degrades gracefully if the directory is removed.
#
# nano is GPL-3.0. It links only libmacscreen, libmaccurses,
# libmaccompat and libmaclaunch, all original to this project and
# permissively licensed. It must NEVER link adventurecore, which is
# BSD 4-clause and GPL-incompatible.
# See tools/reference/editors/LICENCE-COMPATIBILITY.md.

set(NANO_SRC ${CMAKE_SOURCE_DIR}/tools/reference/editors/nano/src)

if(NOT EXISTS ${NANO_SRC}/nano.c)
    message(STATUS "nano source missing from tools/reference/editors/nano/src; skipping")
    return()
endif()

file(GLOB NANO_SOURCES ${NANO_SRC}/*.c)
list(LENGTH NANO_SOURCES NANO_COUNT)

# Say so on the way past. Configuring silently on success meant a
# successful build and a target that never configured looked identical
# in the log -- which is exactly how this went unnoticed.
message(STATUS "nano: building Nano-${MAC_ARCH} from ${NANO_COUNT} source files")

set(APP_NAME "Nano-${MAC_ARCH}")
add_application(${APP_NAME}
    nanomain.c
    bindings.c
    opendlg.c
    nano.r
    ${NANO_SOURCES}
)

# nano's main() becomes an ordinary function so nanomain.c can supply
# the real one. This is why the port modifies ZERO lines of nano.
set_source_files_properties(${NANO_SRC}/nano.c PROPERTIES
    COMPILE_DEFINITIONS "main=nano_main")

target_compile_definitions(${APP_NAME} PRIVATE HAVE_CONFIG_H)
# Drop the inherited shared/compat directory (top-level
# include_directories(${COMPAT_DIR})). Its sys/types.h and sys/stat.h
# are deliberately EMPTY stubs for the games, and they broke nano two
# ways: <sys/types.h> resolved to nothing, and -- worse -- the
# #include_next <sys/stat.h> in posix/sys/stat.h landed on the empty
# compat/sys/stat.h instead of newlib's, so struct stat and struct
# timespec were never defined ("array type has incomplete element type
# 'struct timespec'"). nano wants the toolchain's real <sys/*.h> with
# only its own posix/ shims in front; nothing here needs shared/compat.
set_target_properties(${APP_NAME} PROPERTIES INCLUDE_DIRECTORIES "")
# BEFORE matters. nano's definitions.h includes <dirent.h>, <regex.h>
# and <signal.h> directly, so the shadow copies must be found ahead of
# the toolchain's -- Retro68's <dirent.h> is a bare #error, and its
# regex.h and signal.h cascade on off_t and pid_t. Declaring things in
# a header nobody includes achieves nothing; shadowing the header they
# DO include is what works.
target_include_directories(${APP_NAME} BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/shared/libmaccompat/posix
    ${CMAKE_SOURCE_DIR}/shared/libmaccompat
    ${CMAKE_SOURCE_DIR}/shared/libmaccompat/nano   # config.h, revision.h
    ${NANO_SRC}
)
# maccommon is linked for its config file reader ONLY (nano.ini, which
# remembers the chosen key bindings). bindings.c declares those three
# functions by hand rather than including <config.h>, because nano has
# a config.h of its own and it is ahead of everything on this target's
# include path -- see the note in bindings.c.
target_link_libraries(${APP_NAME} maccurses macscreen maccompat maclaunch maccommon)
