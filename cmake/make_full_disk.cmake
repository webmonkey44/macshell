# make_full_disk.cmake -- run with cmake -P from a POST_BUILD step.
#
# Builds a SECOND disk image, "<App>-full.dsk", sized to hold the
# application plus EVERY campaign data file. The normal .dsk that
# Retro68 produces is a 1.44MB floppy, and once the app and its
# built-in world are on it there is not always room for the rest --
# Adventure leaves about 198K free against roughly 395K of campaigns.
#
# This image is deliberately NOT a floppy. It is sized to fit, so it
# will be larger than 1.44MB and must be mounted as a HARD DISK:
#
#   Mini vMac        drag it onto the window (it mounts oversized
#                    images as a hard disk automatically)
#   Basilisk II /    add it as a hard disk volume in the preferences,
#   SheepShaver      not as a floppy
#
# The original floppy .dsk is still produced and still bootable-ish for
# the plain case; this is the "everything included" alternative.
#
# The application is copied with hcopy -m, MacBinary mode, which is what
# preserves the resource fork -- a Classic Mac application copied as raw
# data would lose its resources and refuse to launch.
#
# Expected -D arguments:
#   APPBIN    the MacBinary form of the app (<target>.bin)
#   OUTDSK    image to create
#   VOLNAME   HFS volume name
#   HCWD      directory to use as HOME, so hfsutils' state file is
#             private to this invocation
#   HFORMAT / HMOUNT / HCOPY / HUMOUNT   tool paths
#   FILES     semicolon-separated data files

if(NOT EXISTS "${APPBIN}")
    message(STATUS "full disk: ${APPBIN} not found; skipping")
    return()
endif()

# The caller passes the campaigns DIRECTORY rather than a file list:
# marshalling a list through the command line is not safe (semicolons
# are argument separators, and '|' is a shell pipe in the generated
# build rule). Glob it here instead.
file(GLOB FILES "${CAMPAIGN_DIR}/*.dat")
list(SORT FILES)

# --- work out how big the volume needs to be ---
set(total 0)
if(NOT CMAKE_VERSION VERSION_LESS 3.14)
    file(SIZE "${APPBIN}" appsz)
    math(EXPR total "${total} + ${appsz}")
    foreach(f ${FILES})
        if(EXISTS "${f}")
            file(SIZE "${f}" sz)
            math(EXPR total "${total} + ${sz}")
        endif()
    endforeach()
else()
    # Old CMake cannot measure files; just pick something generous.
    set(total 4194304)
endif()

# HFS needs room for its own structures, and small volumes waste a lot
# in allocation blocks, so add half again plus a fixed floor. Round up
# to a whole number of kilobytes for hformat.
math(EXPR padded "${total} + ${total} / 2 + 524288")
if(padded LESS 2097152)
    set(padded 2097152)
endif()
math(EXPR kb "${padded} / 1024")

find_program(DD_EXE dd)
if(NOT DD_EXE)
    message(STATUS "full disk: 'dd' not found; cannot create the image")
    return()
endif()

file(REMOVE "${OUTDSK}")
execute_process(
    COMMAND "${DD_EXE}" if=/dev/zero of=${OUTDSK} bs=1024 count=${kb}
    RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(NOT rc EQUAL 0)
    message(STATUS "full disk: could not create a ${kb}K image")
    return()
endif()

# hfsutils looks for its current-volume state at $HOME/.hcwd and
# NOWHERE ELSE. Version 3.2.6 -- the one in the Retro68 toolchain --
# has no HCWD variable at all; setting it, which is what this did, was
# a no-op that read like isolation. Pointing HOME at a private
# directory is what actually separates one target's mount from
# another's under a parallel make.
file(MAKE_DIRECTORY "${HCWD}")
set(ENV{HOME} "${HCWD}")

execute_process(COMMAND "${HFORMAT}" -l "${VOLNAME}" "${OUTDSK}"
                RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    string(STRIP "${err}" err)
    message(STATUS "full disk: hformat failed -- ${err}")
    file(REMOVE "${OUTDSK}")
    return()
endif()

execute_process(COMMAND "${HMOUNT}" "${OUTDSK}"
                RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    string(STRIP "${err}" err)
    message(STATUS "full disk: could not mount the new image -- ${err}")
    return()
endif()

# -m is MacBinary: this is what carries the resource fork across, and
# without it the application will not launch on the Mac.
execute_process(COMMAND "${HCOPY}" -m "${APPBIN}" ":"
                RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    string(STRIP "${err}" err)
    message(STATUS "full disk: could not copy the application -- ${err}")
    execute_process(COMMAND "${HUMOUNT}" OUTPUT_QUIET ERROR_QUIET)
    file(REMOVE_RECURSE "${HCWD}")
    return()
endif()

set(copied "")
set(skipped "")
foreach(f ${FILES})
    if(EXISTS "${f}")
        get_filename_component(base "${f}" NAME)
        execute_process(COMMAND "${HCOPY}" -r "${f}" ":"
                        RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
        if(rc EQUAL 0)
            list(APPEND copied "${base}")
        else()
            list(APPEND skipped "${base}")
        endif()
    endif()
endforeach()

execute_process(COMMAND "${HUMOUNT}" OUTPUT_QUIET ERROR_QUIET)
file(REMOVE_RECURSE "${HCWD}")

get_filename_component(outname "${OUTDSK}" NAME)
list(LENGTH copied ncopied)
message(STATUS "${outname}: ${kb}K image with the app and ${ncopied} campaign file(s) -- mount as a HARD DISK, not a floppy")
if(skipped)
    string(REPLACE ";" ", " s "${skipped}")
    message(STATUS "${outname}: unexpectedly could not add ${s}")
endif()
