# copy_campaigns.cmake -- run with cmake -P from a POST_BUILD step.
#
# Copies campaign data files onto a Retro68 .dsk image, and NEVER fails
# the build. That matters: the disk images are a fixed 1.44MB floppy and
# the application already fills most of one, so how much room is left
# varies per app. Adventure (console build, with RetroConsole linked in)
# leaves about 198K free; AdventureNative leaves about 514K. The three
# campaign files together are roughly 395K, so they fit on one and not
# the other.
#
# Failing the build over that would be wrong -- the game works perfectly
# well with fewer campaigns, since it falls back to the two built-in
# worlds. So this copies the files smallest-first, stops when the disk
# is full, and prints exactly which ones did not make it and why.
#
# Expected -D arguments:
#   DSK      the disk image
#   HCWD     directory to use as HOME, so hfsutils' state file is private
#            to this invocation and parallel builds do not clash
#   HMOUNT / HCOPY / HUMOUNT   tool paths
#   FILES    semicolon-separated list of data files

if(NOT EXISTS "${DSK}")
    message(STATUS "campaign data: ${DSK} does not exist yet; skipping")
    return()
endif()

# The caller passes the campaigns DIRECTORY rather than a file list:
# marshalling a list through the command line is not safe (semicolons
# are argument separators, and '|' is a shell pipe in the generated
# build rule). Glob it here instead.
file(GLOB FILES "${CAMPAIGN_DIR}/*.dat")
list(SORT FILES)

# hfsutils looks for its current-volume state at $HOME/.hcwd and
# NOWHERE ELSE. Version 3.2.6 -- the one in the Retro68 toolchain --
# has no HCWD variable at all; setting it, which is what this did, was
# a no-op that read like isolation. Pointing HOME at a private
# directory is what actually separates one target's mount from
# another's under a parallel make.
file(MAKE_DIRECTORY "${HCWD}")
set(ENV{HOME} "${HCWD}")

execute_process(COMMAND "${HMOUNT}" "${DSK}"
                RESULT_VARIABLE mount_rc
                OUTPUT_QUIET ERROR_VARIABLE mount_err)
if(NOT mount_rc EQUAL 0)
    message(STATUS "campaign data: could not mount ${DSK} -- ${mount_err}")
    return()
endif()

# Smallest first, so a nearly-full disk still gets as many campaigns as
# it can hold rather than being blocked by one large file.
# file(SIZE) needs CMake 3.14. On anything older the files are simply
# tried in the order given -- worth doing, since the point of sorting is
# only to fit MORE campaigns on a tight disk, not correctness.
set(sized "")
foreach(f ${FILES})
    if(EXISTS "${f}")
        if(CMAKE_VERSION VERSION_LESS 3.14)
            list(APPEND sized "000000000000|${f}")
            continue()
        endif()
        file(SIZE "${f}" sz)
        # Zero-pad to a fixed width so a plain string sort orders the
        # files numerically. A literal pad keeps this working on
        # CMake 3.10, which predates string(REPEAT).
        set(pad "000000000000")
        string(LENGTH "${sz}" len)
        math(EXPR padlen "12 - ${len}")
        if(padlen LESS 0)
            set(padlen 0)
        endif()
        string(SUBSTRING "${pad}" 0 ${padlen} lead)
        list(APPEND sized "${lead}${sz}|${f}")
    endif()
endforeach()
list(SORT sized)

set(copied "")
set(skipped "")
foreach(entry ${sized})
    string(REGEX REPLACE "^[0-9]+\\|" "" f "${entry}")
    get_filename_component(base "${f}" NAME)
    execute_process(COMMAND "${HCOPY}" -r "${f}" ":"
                    RESULT_VARIABLE rc
                    OUTPUT_QUIET ERROR_VARIABLE err)
    if(rc EQUAL 0)
        list(APPEND copied "${base}")
    else()
        string(STRIP "${err}" err)
        list(APPEND skipped "${base}")
    endif()
endforeach()

execute_process(COMMAND "${HUMOUNT}" OUTPUT_QUIET ERROR_QUIET)
file(REMOVE_RECURSE "${HCWD}")

get_filename_component(dskname "${DSK}" NAME)
if(copied)
    string(REPLACE ";" ", " copied_str "${copied}")
    message(STATUS "${dskname}: added ${copied_str}")
endif()
if(skipped)
    string(REPLACE ";" ", " skipped_str "${skipped}")
    message(STATUS
        "${dskname}: NOT ENOUGH ROOM for ${skipped_str} -- "
        "the app plus its built-in world already fills most of the 1.44MB "
        "image. Those campaigns are in campaigns/ and can be copied to the "
        "Mac by hand; the game runs fine without them.")
endif()
