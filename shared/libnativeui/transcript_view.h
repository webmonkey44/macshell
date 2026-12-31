/*
 * transcript_view.h -- a read-only scrolling text view for native
 * (non-console) Mac frontends, backed by a plain line buffer instead
 * of TextEdit.
 *
 * Why not TextEdit: a single TE record is only reliable up to
 * roughly 32K characters -- its internal bookkeeping (line-start
 * table, selection offsets) is 16-bit even though teLength itself is
 * declared long. A real play session comfortably exceeds that over
 * time, and once a TE record gets close to the limit its scrolling
 * state degrades badly: new text stops visibly appending, and
 * scrolling can lose existing text. Trimming old text out of a TE
 * record doesn't fix this reliably, since TEScroll's pixel-offset
 * bookkeeping (destRect vs viewRect) can still drift out of sync with
 * what the Control Manager scrollbar thinks it's showing.
 *
 * This widget instead owns a plain array of C strings that WE control
 * completely: word-wrapping via StringWidth, manual drawing via
 * DrawString, and a scroll offset in whole lines (not pixels). Once
 * full, it discards the oldest lines in batches rather than ever
 * "stopping" -- there is no hard ceiling a session can actually hit.
 *
 * This lives in one shared library (not copied into each native
 * frontend) specifically so a bug fixed here is fixed for
 * adventureNative/wumpNative/spirhuntNative all at once -- the same
 * reasoning that put the game logic itself into shared per-game
 * libraries.
 *
 * TextEdit is still used elsewhere for the single-line INPUT box
 * (never large enough to approach its limits) -- this widget only
 * replaces the read-only transcript.
 */
#pragma once

#ifdef MAC_PORT
#include <MacTypes.h>
#include <Quickdraw.h>
#include <Windows.h>
#include <Controls.h>
#include <Fonts.h>
#include "mac_compat.h"  /* MAC_ARCH_STR -- pure utility shims */
#endif

#include "debuglog.h"

/* Shared debug-logging flag -- defined once per final executable, in
 * whichever game-core library that executable links (adventurecore,
 * wumpcore, or spirhuntcore). This module only ever references it via
 * extern, so it works correctly regardless of which library actually
 * owns the definition. */
extern int debugOn;

#ifdef MAC_PORT

/* Registers the window/rect/scrollbar this view draws into. Callers
 * create the ControlHandle themselves (via NewControl) and keep
 * ownership of window/menu setup ordering; this module only manages
 * the scrollbar's value/max and responds to clicks routed to it. */
void TV_Init(WindowPtr window, Rect transcriptRect, ControlHandle scrollBar);

/* Reconfigures the view for a new rect (e.g. after a profile change
 * resizes the window). Existing lines are preserved as-is; already-
 * wrapped lines are not reflowed for the new width, which is a minor,
 * deliberate simplification -- profile changes are rare compared to
 * normal output. */
void TV_Resize(Rect newTranscriptRect);

/* Appends text (may contain embedded '\n'); word-wraps each resulting
 * segment to the transcript's current width, adds the wrapped lines
 * to the buffer, and auto-scrolls to the bottom. */
void TV_AppendText(const char *text);

/* Call from the window's mouseDown/inContent handler once you've
 * confirmed (via PtInRect) that the click is within the scrollbar's
 * own rect. */
void TV_HandleScrollbarClick(Point local);

/* Call from updateEvt handling to redraw the transcript + scrollbar. */
void TV_Redraw(void);

/* Clears all stored lines (e.g. on New Game). */
void TV_Clear(void);

#endif /* MAC_PORT */

/* ---- appearance -----------------------------------------------------
 *
 * Font, size and inverse video, so a frontend can offer them from the
 * menu bar. All three are widget state rather than port state: the
 * widget sets them itself before every measurement and every draw, so
 * a frontend that also draws (a prompt, say) cannot leave the port in
 * the wrong font and corrupt the layout.
 *
 * Inverse video uses ForeColor/BackColor with the classic white and
 * black constants -- original QuickDraw, so it works on a 1-bit screen
 * and needs no Color QuickDraw.
 *
 * NOTE ON REFLOW: changing the font or size does NOT re-wrap lines
 * already in the buffer, for the same reason TV_Resize does not -- the
 * widget stores lines already wrapped and no longer has the original
 * text to re-break. New output wraps to the new metrics. Clearing the
 * transcript gives a uniform result if that matters.
 */
void  TV_SetFont(short fontNum, short size);
short TV_GetFontNum(void);
short TV_GetFontSize(void);

void  TV_SetInverse(int on);
int   TV_GetInverse(void);
