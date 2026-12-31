/*
 * adventure_test.h -- compliance / regression test suite for the
 * Colossal Cave port, runnable from a hidden Test menu.
 *
 * ---------------------------------------------------------------
 * READ THIS FIRST: what this suite can and cannot honestly claim
 * ---------------------------------------------------------------
 * This port's Adventure is a from-memory RECONSTRUCTION of Crowther &
 * Woods' 350-point "Colossal Cave" (see adventure_core.h). It has 63
 * rooms and 13 treasures; the original has roughly 140 rooms and 15
 * treasures, with exact prose stored in a data file (advent.dat).
 *
 * That means a suite claiming to verify "every interaction matches the
 * original" would be circular -- it would really only be checking that
 * the port matches itself. This suite therefore separates its checks
 * into three explicitly-labelled categories:
 *
 *   CANONICAL   Rules that genuinely hold in the original game and are
 *               well-established (magic word destinations, the bird/rod
 *               interaction, the snake puzzle, the crystal bridge, the
 *               locked grate, treasure-deposit scoring). A failure here
 *               is a real fidelity bug.
 *
 *   REGRESSION  Invariants of THIS port's own implementation. A failure
 *               here means a recent change broke something that used to
 *               work. These say nothing about fidelity to the original.
 *
 *   DEVIATION   Places this port knowingly differs from the original.
 *               These are REPORTED, not failed -- documenting the gap
 *               honestly instead of pretending it isn't there.
 *
 * A caveat on scope: these tests assert on game STATE (room numbers,
 * object locations, flags, score), not on message wording. Verifying
 * prose against the original would require the original advent.dat as
 * ground truth. If you can supply advent.dat or the original Fortran/C
 * source, message-level and full-map compliance tests become possible
 * and I'd suggest generating them from that file rather than by hand.
 * ---------------------------------------------------------------
 */
#pragma once

#include "adventure_core.h"

/* Returns 1 if the marker file that enables the hidden Test menu is
 * present in the app's folder, 0 otherwise. The file is named
 * "testing" and its contents are irrelevant -- only existence matters. */
int adv_testing_enabled(void);

/* Runs the suite and reports results through adv_puts()/adv_printf(),
 * so output lands in whichever frontend is running (console window or
 * the native transcript view) with no extra plumbing.
 *
 * Each returns the number of FAILURES (0 == all good). Deviations are
 * reported but never counted as failures. */
int adv_run_canonical_tests(void);
int adv_run_regression_tests(void);
int adv_report_deviations(void);
int adv_run_all_tests(void);   /* all three, plus a summary block */

/* ---------------------------------------------------------------
 * PER-CAMPAIGN VALIDATION
 * ---------------------------------------------------------------
 * The canonical tests above are specific to Woods 350: they assert
 * that room 3 is the well house, that XYZZY links rooms 3 and 11, that
 * there are 15 treasures, and so on. Those facts are meaningless in
 * the 430-, 551- and 751-point worlds, which have their own maps.
 *
 * So campaigns other than the built-in one are checked STRUCTURALLY
 * instead: that the data loaded coherently, that every travel entry
 * points somewhere real, that nothing is spliced or truncated, and
 * that the engine can actually start and move around in the world.
 * That is what can be asserted about a world whose ground truth we do
 * not independently have -- and it is exactly what catches a
 * malformed or half-parsed data file.
 *
 * Each returns the number of failures. The active campaign is
 * restored before returning. */
int adv_validate_campaign(int campaign);   /* one campaign */
int adv_run_all_campaign_tests(void);      /* every available campaign */
