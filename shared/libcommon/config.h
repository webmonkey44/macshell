/*
 * config.h -- simple "key=value" config file API
 *
 * Part of libcommon (shared/libcommon). Select a config file by name
 * (or full path), then get/set values in it. One key per line, in
 * the form:
 *
 *     key=value
 *
 * Blank lines and lines starting with '#' are ignored when reading.
 * config_set() rewrites the whole file: if the key already exists
 * its line is replaced in place, otherwise the key=value pair is
 * appended.
 *
 *     config_select("game.cfg");
 *     int vol = config_get_int("volume", 5);
 *     config_set_int("volume", 8);
 */
#ifndef LIBCOMMON_CONFIG_H
#define LIBCOMMON_CONFIG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Selects the config file that subsequent config_* calls operate on.
 * `path` may be a bare filename or a full path. The file does not
 * need to exist yet -- config_set() will create it.
 * Returns 1 on success, 0 if path is NULL/empty or too long. */
int config_select(const char *path);

/* Returns the path passed to the most recent successful
 * config_select() call, or NULL if none has been selected. */
const char *config_current(void);

/* Looks up `key` in the selected config file and copies its value
 * into buf (NUL-terminated, truncated to fit if necessary).
 * Returns buf on success, NULL if the key/file wasn't found or no
 * config file has been selected. */
char *config_get(const char *key, char *buf, size_t bufsize);

/* Convenience wrapper: returns the integer value of `key`, or
 * default_value if the key is missing, the file is missing, or the
 * value isn't a valid integer. */
int config_get_int(const char *key, int default_value);

/* Sets `key` to `value` in the selected config file, creating the
 * file if needed and replacing any existing line for that key.
 * Returns 1 on success, 0 on failure. */
int config_set(const char *key, const char *value);

/* Convenience wrapper around config_set() for integer values. */
int config_set_int(const char *key, int value);

#ifdef __cplusplus
}
#endif

#endif /* LIBCOMMON_CONFIG_H */
