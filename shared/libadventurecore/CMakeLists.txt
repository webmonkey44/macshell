# libadventurecore -- Colossal Cave's rooms/objects/verbs data and all
# core gameplay logic (parsing, movement, puzzles, scoring, death and
# respawn), shared by both the adventure/ (console) and adventureNative/
# (pure native window) frontends. A bug fixed here is fixed for both at
# once, and both frontends' debug logging shares the single `debugOn`
# flag defined in adventure_core.c (see adventure_core.h for why that
# matters).
#
# Always built STATIC, matching every other internal library in this
# project (see shared/libcommon/CMakeLists.txt for the rationale: no
# convenient Classic Mac OS/CFM equivalent of a Unix .so, and static
# linking keeps each game a single self-contained CODE resource / CFM
# fragment). Explicit rather than relying on BUILD_SHARED_LIBS
# defaulting off.
project(AdventureCore C)

add_library(adventurecore STATIC
    adventure_core.c
    advent_data.c
    advent_campaign.c
    advent_campaign2.c
    advent_loader.c
    adventure_test.c
)

target_include_directories(adventurecore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Needs maccommon for dlog_write_chk/selectLog/config_* -- every
# dlog_write_chk call in this library resolves against maccommon's
# debuglog.c regardless of which .c file (library or frontend) the
# call site lives in.
target_link_libraries(adventurecore PUBLIC maccommon)
