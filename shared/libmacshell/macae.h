/*
 * macae.h -- the required Apple events: 'oapp', 'odoc', 'pdoc', 'quit'.
 *
 * An application that is high-level-event aware (its SIZE says so)
 * must answer these. Being aware is also what lets it SEND events:
 * AESend fails for a sender that is not, and `kill` sends 'quit'.
 */
#pragma once

#include <Events.h>

/* Installs the handlers when the Apple Event Manager is there (System 7
 * and later). Returns 1 if it is. */
int mac_ae_init(void);

/* Hand a kHighLevelEvent to the Apple Event Manager. */
void mac_ae_event(EventRecord *e);

/* Set once a 'quit' came in (Shut Down, Restart, `kill`). */
int mac_ae_quit_requested(void);
