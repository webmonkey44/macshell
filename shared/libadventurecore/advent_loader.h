/*
 * advent_loader.h -- load a campaign's world from an advent.dat-format
 * data file at runtime.
 *
 * WHY THIS EXISTS
 * ---------------
 * There are many published versions of Adventure, and their worlds are
 * genuinely different sizes: Crowther's original has 78 rooms, Woods'
 * 350 has 140, Woods' 430 has 184, McDonald's 551 has 248 and Long's
 * 751 has 304. Compiling them all into the application was measured at
 * roughly 514K of static tables, which cannot fit alongside the code,
 * stack, Toolbox and transcript buffer in the app's memory partition.
 *
 * So campaigns beyond the built-in one are shipped as DATA FILES and
 * parsed at startup, with only the selected campaign resident. This is
 * also what the original game does -- setup.c/init.c read advent.dat at
 * run time rather than baking it in -- so it is the faithful
 * arrangement as well as the affordable one.
 *
 * The parser accepts the standard 12-section format. Anything it cannot
 * read leaves the previously loaded world untouched and reports
 * failure, so a missing or damaged file degrades to "that campaign is
 * unavailable" rather than a corrupted game.
 */
#pragma once

#include "advent_data.h"

/* Parses `path` and repoints the advent_* tables at the result.
 * Returns 1 on success, 0 on failure (in which case the current world
 * is left alone). Frees any world previously loaded from a file; the
 * compiled-in world is never freed. */
int adv_load_world(const char *path);

/* Releases a file-loaded world and returns to the compiled-in one. */
void adv_unload_world(void);

/* True if the active world came from a file rather than the built-in
 * tables -- mainly so tests and the save file can tell them apart. */
int adv_world_is_loaded(void);

/* Human-readable reason the last adv_load_world() failed, or NULL. */
const char *adv_load_error(void);
