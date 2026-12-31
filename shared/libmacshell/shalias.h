/*
 * shalias.h -- command aliases.
 *
 * `alias ll='ls -la'` and the name becomes the command. Expansion
 * happens on the LINE, before it is tokenised, so an alias may carry
 * arguments, quoting and redirection exactly as if it had been typed.
 *
 * Only the FIRST word of a line is expanded, which is what every shell
 * does and what keeps `rm alias` from meaning something surprising.
 */
#ifndef BSD2MAC_SHALIAS_H
#define BSD2MAC_SHALIAS_H

#define ALIAS_MAX      24
#define ALIAS_NAME_MAX 31
#define ALIAS_VAL_MAX  127

/* Defines or replaces one. Returns 0 on success, -1 if the table is
 * full or the name is unusable. */
int alias_set(const char *name, const char *value);

/* The value, or NULL. */
const char *alias_get(const char *name);

int alias_unset(const char *name);

/* For listing: alias_count() then alias_at(i, &name, &value). */
int alias_count(void);
int alias_at(int index, const char **name, const char **value);

/* Rewrites `line` in place if its first word is an alias.
 *
 * Expands repeatedly, so one alias may name another, but stops when an
 * expansion begins with the name it just replaced -- `alias ls='ls -F'`
 * has to expand exactly once and then stop, or it would never
 * terminate. A hard iteration cap backstops that. */
void alias_expand(char *line, int cap);

#endif /* BSD2MAC_SHALIAS_H */
