# MacDiskImage.cmake -- put campaign data files onto the .dsk images.
#
# Retro68's add_application() builds a 1.44MB HFS floppy image
# containing just the application. The Adventure campaigns beyond the
# built-in one are loaded from data files at run time, so those files
# have to be ON the disk image or the Campaign menu can only ever offer
# the two built-in worlds.
#
# Retro68 bundles hfsutils for exactly this, and the documented way to
# add files to an existing image is hmount / hcopy / humount. If the
# tools are not on PATH the build still succeeds -- the data files are
# copied next to the .dsk instead, with a message explaining that they
# must be placed on the disk by hand.
#
# hcopy -r copies raw data with no MacBinary or BinHex wrapper, which is
# what the loader wants: it opens these with plain fopen().
#
# CONCURRENCY: hfsutils keeps the "currently mounted volume" in a state
# file at $HOME/.hcwd. Two targets doing hmount/hcopy/humount at the
# same time -- which a parallel make will happily do, since Adventure
# and AdventureNative are independent, and MacShell and MacShellNative
# add the same three JSON files -- trample each other through it.
#
# Each target therefore runs its disk step with HOME pointed at a
# private directory under its own build directory. $HOME is the only
# input hfsutils uses to find that file: hfsutils 3.2.6, the version in
# the Retro68 toolchain, has no HCWD variable, which is what this used
# to set. The isolation was a no-op for as long as it was spelled that
# way, and the symptom was visible in the build log -- "could not copy
# manpages.json", "could not copy macprompts.json", "unmount reported a
# problem", and one disk image shipped without its data.

find_program(HFS_HFORMAT hformat)
find_program(HFS_HMOUNT  hmount)
find_program(HFS_HCOPY   hcopy)
find_program(HFS_HUMOUNT humount)

function(add_campaign_data_to_disk target)
    file(GLOB CAMPAIGN_FILES ${CMAKE_SOURCE_DIR}/campaigns/*.dat)
    if(NOT CAMPAIGN_FILES)
        return()
    endif()

    # IMPORTANT: the .dsk is produced by the SEPARATE "<target>_APPL"
    # target that Retro68's add_application() creates, not by the
    # executable target itself. Hanging this step off the executable
    # ran hmount before the disk image existed, which failed the build
    # outright ("error opening medium"). Attach to the _APPL target.
    set(DISK_TARGET ${target}_APPL)
    if(NOT TARGET ${DISK_TARGET})
        message(STATUS
            "add_campaign_data_to_disk: no target ${DISK_TARGET}; "
            "campaign data will not be placed on the disk image")
        return()
    endif()

    set(DSK "${CMAKE_CURRENT_BINARY_DIR}/${target}.dsk")

    # Pass the campaigns DIRECTORY, not a file list, and let the
    # receiving script glob it. Marshalling a list through the command
    # line here has bitten twice: a raw CMake list is semicolon-
    # separated and semicolons are ARGUMENT separators, and joining
    # with '|' instead is worse -- the generated build rule runs
    # through a shell, where '|' is a PIPE. "cmake -DFILES=/a|/b|/c -P
    # script" therefore ran cmake on the first path only (with no -P,
    # hence "does not contain CMakeLists.txt") and EXECUTED the other
    # two ("Permission denied"). A directory is a single argument with
    # no separator left to get wrong.

    if(HFS_HMOUNT AND HFS_HCOPY AND HFS_HUMOUNT)
        # Delegated to a cmake -P script so a full disk cannot fail the
        # build: the images are a fixed 1.44MB and how much the app
        # leaves free varies, so "some campaigns did not fit" has to be
        # a warning, not an error. See cmake/copy_campaigns.cmake.
        add_custom_command(TARGET ${DISK_TARGET} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                    -DDSK=${DSK}
                    -DHCWD=${CMAKE_CURRENT_BINARY_DIR}/.hcwd-${target}
                    -DHMOUNT=${HFS_HMOUNT}
                    -DHCOPY=${HFS_HCOPY}
                    -DHUMOUNT=${HFS_HUMOUNT}
                    -DCAMPAIGN_DIR=${CMAKE_SOURCE_DIR}/campaigns
                    -P ${CMAKE_SOURCE_DIR}/cmake/copy_campaigns.cmake
            COMMENT "Adding campaign data to ${target}.dsk")

        # A SECOND image, sized to hold everything. The floppy above is
        # capped at 1.44MB and often cannot take all the campaigns; this
        # one is built to fit and is mounted as a hard disk.
        if(HFS_HFORMAT)
            add_custom_command(TARGET ${DISK_TARGET} POST_BUILD
                COMMAND ${CMAKE_COMMAND}
                        -DAPPBIN=${CMAKE_CURRENT_BINARY_DIR}/${target}.bin
                        -DOUTDSK=${CMAKE_CURRENT_BINARY_DIR}/${target}-full.dsk
                        -DVOLNAME=${target}
                        -DHCWD=${CMAKE_CURRENT_BINARY_DIR}/.hcwd-${target}-full
                        -DHFORMAT=${HFS_HFORMAT}
                        -DHMOUNT=${HFS_HMOUNT}
                        -DHCOPY=${HFS_HCOPY}
                        -DHUMOUNT=${HFS_HUMOUNT}
                        -DCAMPAIGN_DIR=${CMAKE_SOURCE_DIR}/campaigns
                        -P ${CMAKE_SOURCE_DIR}/cmake/make_full_disk.cmake
                COMMENT "Building ${target}-full.dsk (app + all campaigns)")
        endif()
    else()
        foreach(f ${CAMPAIGN_FILES})
            add_custom_command(TARGET ${DISK_TARGET} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        ${f} ${CMAKE_CURRENT_BINARY_DIR}/)
        endforeach()
        add_custom_command(TARGET ${DISK_TARGET} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E echo
              "NOTE: hfsutils (hmount/hcopy/humount) not found -- campaign .dat files were copied beside ${target}.dsk but NOT onto it.")
    endif()
endfunction()


# Copies one arbitrary data file onto a target's disk image. Used for
# macmodels.json, which macshell reads from beside the application
# rather than carrying compiled in.
function(add_datafiles_to_disk target)
    # Delegates to tools/add-datafiles.sh, which does one mount cycle
    # and ALWAYS exits 0. Two reasons:
    #
    #   - the previous form ran a mount cycle per file and, under a
    #     parallel make, one reported "humount: No volume is current";
    #     both patterns work in isolation, so the cause was a race
    #     between targets rather than the sequence itself
    #   - a data file is not worth failing a build over. macmodels.json
    #     and manpages.json are read on demand and both degrade
    #     gracefully when missing.
    set(DISK_TARGET ${target}_APPL)
    if(NOT TARGET ${DISK_TARGET})
        return()
    endif()

    set(files ${ARGN})
    if(NOT files)
        return()
    endif()

    if(HFS_HMOUNT AND HFS_HCOPY AND HFS_HUMOUNT)
        # A STAMP FILE, not a POST_BUILD step on the disk target.
        #
        # POST_BUILD runs only when the disk target itself rebuilds, and
        # the disk target knows nothing about these files. Editing
        # manpages.json therefore left the copy on the .dsk untouched --
        # the build reported success and shipped the old manual, which
        # is the worst possible way for a data change to fail. Depending
        # on the .dsk AND on the files makes the copy re-run when
        # either moves.
        set(STAMP ${CMAKE_CURRENT_BINARY_DIR}/${target}-datafiles.stamp)
        add_custom_command(OUTPUT ${STAMP}
            COMMAND ${CMAKE_SOURCE_DIR}/tools/add-datafiles.sh
                    ${CMAKE_CURRENT_BINARY_DIR}/${target}.dsk ${files}
            COMMAND ${CMAKE_COMMAND} -E touch ${STAMP}
            DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/${target}.dsk ${files}
            COMMENT "Adding data files to ${target}.dsk")
        add_custom_target(${target}_datafiles ALL DEPENDS ${STAMP})
    else()
        foreach(f IN LISTS files)
            add_custom_command(TARGET ${DISK_TARGET} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        ${f} ${CMAKE_CURRENT_BINARY_DIR}/)
        endforeach()
    endif()
endfunction()

# Kept so a single-file caller still works; it simply forwards.
function(add_datafile_to_disk target datafile)
    add_datafiles_to_disk(${target} ${datafile})
endfunction()
