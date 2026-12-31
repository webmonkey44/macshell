/*
 * bindings.h -- which keyboard vocabulary nano speaks.
 *
 * TWO MODES, and the choice is the user's:
 *
 *   BIND_NANO   nano's own chords. Cmd-X exits, because ^X exits.
 *               The menu bar and nano's bottom key bar agree because
 *               both say the same thing.
 *
 *   BIND_MAC    Macintosh convention. Cmd-Q quits, Cmd-X cuts, Cmd-V
 *               pastes, Cmd-F finds. The underlying editor is
 *               unchanged -- each Mac chord SENDS the nano chord it
 *               stands for -- but everything the user sees is
 *               relabelled, INCLUDING nano's own bottom bar.
 *
 * Relabelling that bottom bar is what makes the mode honest rather
 * than a trap. A user in Mac mode reading "^K Cut Text" along the
 * bottom while Cmd-X is what actually cuts has been told the wrong
 * thing by the program itself.
 *
 * The choice persists in nano.ini beside the application.
 */
#ifndef BSD2MAC_NANO_BINDINGS_H
#define BSD2MAC_NANO_BINDINGS_H

#define BIND_NANO 0
#define BIND_MAC  1

/* Reads the saved choice. Call once, before the menus are built. */
void bind_load(void);

int  bind_mode(void);

/* Switches mode, relabels the menus, marks nano's key bar for
 * rewriting, and saves the choice. */
void bind_set_mode(int mode);

/* Applies the current mode to the menu bar. Call after the menus are
 * created. */
void bind_apply_menus(void);

/* Rewrites nano's shortcut table so its bottom bar shows the keys that
 * actually work. Safe to call repeatedly; it does nothing unless
 * something changed. This is the idle hook -- nano builds that table
 * after initscr(), so the first key read is the earliest it can run. */
void bind_apply_keybar(void);

/* ---- line endings ---------------------------------------------------
 *
 * Classic Mac OS ends a line with CR; nano can only read and write LF
 * and CRLF, because upstream removed the MAC_FILE case from its format
 * enum. With this on, the compat layer converts at the file boundary --
 * CR to LF on the way in, LF to CR on the way out -- so files written
 * here are readable by other Macintosh applications and files written
 * by them are readable here.
 *
 * OFF by default: guessing wrong about a file's format is worse than
 * leaving it alone. Saved in nano.ini alongside the binding mode. */
/* The path macshell asked this launch to open, if any. Returns 1 and
 * fills buf; the request is consumed, so a later launch with no
 * document does not reopen it. See bindings.c for why the two
 * programs talk through a settings file rather than a function call. */
int  bind_take_handoff(char *buf, int cap);

int  bind_mac_eol(void);
void bind_set_mac_eol(int on);

#endif /* BSD2MAC_NANO_BINDINGS_H */
