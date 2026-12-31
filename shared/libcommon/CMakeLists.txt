# libcommon -- generic text file, config file, and debug log helpers,
# shared by all games. Always built STATIC (Classic Mac OS/CFM has no
# convenient equivalent of a Unix .so, and static linking keeps each
# game a single self-contained CODE resource / CFM fragment), so this
# is explicit rather than relying on BUILD_SHARED_LIBS defaulting off.
project(MacCommon C)

# shcolor.c moved here from libmacshell: the transcript widget in
# libnativeui now renders ANSI attributes, so the GAMES need it too,
# and libnativeui does not link macshell_core. Keeping it in the shell
# library meant adventureNative would fail to link. libcommon is what
# everything already links, so this is where genuinely shared code
# belongs.
add_library(maccommon STATIC
    textfile.c
    config.c
    shcolor.c
    debuglog.c
    boottrace.c
    consolemenu.c
)

target_include_directories(maccommon PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
