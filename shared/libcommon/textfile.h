/*
 * textfile.h -- generic text file read/write API
 *
 * Part of libcommon (shared/libcommon). Statically linked into each
 * game. Works with plain filenames or full paths; on Retro68 that
 * means paths relative to the application's working directory unless
 * a full HFS/POSIX-style path is given.
 *
 * Usage pattern: select a file, then read/write it. Each read/write
 * call opens, does its work, and closes the file immediately -- no
 * file handle is held open between calls. This keeps behavior simple
 * and predictable on cooperatively-multitasked Classic Mac OS, where
 * a game can be switched away from (or crash) with a handle left
 * open.
 *
 *     textfile_select("prefs.txt");
 *     textfile_write("hello\n");        // overwrites
 *     textfile_append("world\n");       // appends
 *     char *all = textfile_read_all(NULL);
 *     ...
 *     free(all);
 */
#ifndef LIBCOMMON_TEXTFILE_H
#define LIBCOMMON_TEXTFILE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Selects the file that subsequent textfile_* calls operate on.
 * `path` may be a bare filename or a full path; it is copied
 * internally, so the caller's buffer need not persist.
 * Returns 1 on success, 0 if path is NULL or too long. */
int textfile_select(const char *path);

/* Returns the path passed to the most recent successful
 * textfile_select() call, or NULL if none has been selected. */
const char *textfile_current(void);

/* Writes `text` to the selected file, replacing any existing
 * contents. Returns 1 on success, 0 on failure (including if no
 * file has been selected). */
int textfile_write(const char *text);

/* Appends `text` to the end of the selected file, creating it if it
 * does not exist. Returns 1 on success, 0 on failure. */
int textfile_append(const char *text);

/* Reads the entire selected file into a newly malloc()'d,
 * NUL-terminated buffer. The caller is responsible for free()'ing
 * the result. If out_len is non-NULL, it receives the number of
 * bytes read (not including the terminating NUL).
 * Returns NULL on failure (including if no file has been selected,
 * or the file does not exist). */
char *textfile_read_all(size_t *out_len);

/* Reads a single line (0-based line_number) from the selected file
 * into buf, stripping the trailing newline. At most bufsize-1
 * characters are copied and the result is always NUL-terminated.
 * Returns buf on success, NULL if the line/file doesn't exist or no
 * file has been selected. */
char *textfile_read_line(int line_number, char *buf, size_t bufsize);

/* Returns 1 if the selected file exists and can be opened for
 * reading, 0 otherwise. */
int textfile_exists(void);

#ifdef __cplusplus
}
#endif

#endif /* LIBCOMMON_TEXTFILE_H */
