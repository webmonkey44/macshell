# libmaccompat -- the POSIX surface a curses editor expects.
#
# TWO TARGETS, and the split is the whole point.
#
# `posix/` holds shims that intercept <sys/stat.h>, <dirent.h> and
# friends. Consumers (nano) need them on the include path. Our OWN
# platform layer must NOT have them there: posixfs.c IMPLEMENTS stat()
# and needs the toolchain's real struct stat, so a shim standing in
# front of <sys/stat.h> is exactly what it must avoid.
#
# Putting posix/ on this library's own include path is what broke the
# build repeatedly: posixfs.c saw the shim instead of newlib and ended
# up compiling against a struct stat that was never defined, with
# mode_t and uid_t undefined alongside it.
#
# posix/ is not the only shim directory that can get in front of
# newlib here. The top-level CMakeLists does
# include_directories(${COMPAT_DIR}) for shared/compat, whose
# sys/types.h and sys/stat.h are deliberately EMPTY stubs (the games
# reach POSIX types through mac_compat.h and never include the real
# headers). That directory is inherited by every target in the tree,
# macposixfs included, and it left clock_t, mode_t, uid_t, off_t and
# struct stat all undefined in posixfs.c -- the recurring "unknown
# type name 'clock_t'" failure. Clearing this one target's inherited
# include path is what keeps those stubs from shadowing <sys/*.h>.

# The platform layer. Toolchain headers ONLY -- no posix/ shims, and
# none of the shared/compat game stubs either (see above).
# posixopen.c belongs here rather than beside posixdir.c for the same
# reason posixfs.c does: it implements open()/close()/fclose() and so
# must see the toolchain's own <fcntl.h> and <stdio.h>, with no shim in
# front of them.
add_library(macposixfs STATIC posixfs.c posixopen.c)
set_target_properties(macposixfs PROPERTIES INCLUDE_DIRECTORIES "")
target_include_directories(macposixfs PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/shared/libmacshell
)
# stat(), lstat() and access() are all written over shfs_stat, so the
# filesystem backend has to come with them.
target_link_libraries(macposixfs PUBLIC macshellfs)

# posixopen.c sits in front of fclose so it can convert line endings
# once the bytes are on disk. DEFINING fclose does not work -- newlib's
# own fclose.o is pulled in regardless and the link fails with
# "multiple definition of `fclose'". --wrap is the linker's supported
# way to do this: calls become __wrap_fclose and __real_fclose remains
# the original.
#
# INTERFACE, so it reaches the final link of anything that uses this
# library. Without it __real_fclose is an undefined symbol.
#
# 68k ONLY. The PowerPC linker rejects the same flag: CFM's function
# descriptors leave an undefined ".__real_fclose" behind. There
# posixopen.c defines fclose outright, which that linker accepts and
# the 68k one does not. Established by building both, not by reasoning
# about them.
if(NOT MAC_ARCH STREQUAL "ppc")
    target_link_options(macposixfs INTERFACE "-Wl,--wrap=fclose")
endif()

# The compat surface consumers see, shims included.
#
# posixdir.c is here rather than beside posixfs.c because it is the
# mirror-image case: it IMPLEMENTS posix/dirent.h's own declarations,
# so it must see that shim, where posixfs.c must not see the sys/stat.h
# one. One include path cannot be both.
add_library(maccompat STATIC
    nanocompat.c
    posixdir.c
    ${CMAKE_SOURCE_DIR}/shared/libmacshell/shregex.c
)
# Same reset as macposixfs above: shared/compat's empty sys/types.h
# would otherwise stand in front of newlib's here too, and posixdir.c
# needs the real ino_t.
set_target_properties(maccompat PROPERTIES INCLUDE_DIRECTORIES "")
target_link_libraries(maccompat PUBLIC macposixfs)
target_include_directories(maccompat PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/posix
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/shared/libmacshell
)
