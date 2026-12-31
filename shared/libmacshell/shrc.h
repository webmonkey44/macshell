/*
 * shrc.h -- macshellrc, the startup script beside the application.
 */
#ifndef BSD2MAC_SHRC_H
#define BSD2MAC_SHRC_H

/* The filename, so callers do not spell it twice. */
const char *shrc_name(void);

int shrc_exists(void);

/* Writes the default startup script, including a $PATH built from this
 * machine's actual boot volume. Returns 0 on success. Only ever called
 * when the file is absent -- an existing one is never rewritten, since
 * the user may have edited it. */
int shrc_create_default(void);

/* Rewrites (or appends) an `export NAME="value"` line in macshellrc, so
 * a setting made now is still there next time.
 *
 * The file is a shell script rather than a table of keys, so this
 * matches on the line's leading `export NAME=` and replaces the whole
 * line. Comments, blank lines and everything else are copied through
 * untouched -- a user who has edited their startup file should not
 * lose that because they picked a prompt from a menu.
 *
 * Returns 0 on success. */
int shrc_set_export(const char *name, const char *value);

#endif /* BSD2MAC_SHRC_H */
