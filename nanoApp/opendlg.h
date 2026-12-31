/*
 * opendlg.h -- the standard Open dialog.
 */
#ifndef BSD2MAC_NANO_OPENDLG_H
#define BSD2MAC_NANO_OPENDLG_H

/* Shows the Macintosh Open dialog. On success writes the chosen file's
 * path into `buf` in the Unix-style form this project's filesystem
 * layer and nano both understand -- "/Volume/folder/file" -- and
 * returns 1. Returns 0 if the user cancelled, or if the path could not
 * be built.
 *
 * The caller feeds the result to nano by injecting it into the key
 * stream; see the File menu in nanomain.c. */
int open_dialog(char *buf, int cap);

#endif /* BSD2MAC_NANO_OPENDLG_H */
