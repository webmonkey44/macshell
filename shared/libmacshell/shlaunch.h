/*
 * shlaunch.h -- launching other applications from the shell.
 *
 * LAUNCH, NOT LINK, and for nano that is a licence decision rather
 * than a technical preference.
 *
 * nano is GPL-3.0. Loading it into this process -- statically, or as a
 * shared library sitting beside the application -- makes the whole of
 * macshell a combined work that would have to ship under GPL-3.0.
 * Putting the code in a separate file does not change that; what
 * matters is that it ends up in one address space. Launching it as its
 * own application is the case the GPL explicitly permits as mere
 * aggregation, so macshell stays permissively licensed.
 *
 * See tools/reference/editors/LICENCE-COMPATIBILITY.md, which posed
 * this exact choice before either was built.
 *
 * HOW APPLICATIONS ARE FOUND. Three ways, in order of how much the
 * caller knows:
 *
 *   by path      the user named a file, and it turned out to be an
 *                application
 *   by name      "Nano-68k" -- searched through the folders where such
 *                a thing plausibly lives
 *   by creator   'ttxt' -- looked up in the DESKTOP DATABASE, which is
 *                the same lookup the Finder does when you double-click
 *                a document. Far better than guessing folders: it
 *                finds SimpleText wherever the user has put it, on any
 *                mounted volume.
 *
 * HOW DOCUMENTS ARE PASSED. An 'odoc' Apple Event, which is what the
 * Finder sends and what every Macintosh application already
 * understands. nano is the exception and takes its file through its
 * own settings file -- see shl_handoff() and shlaunch_mac.c.
 */
#ifndef BSD2MAC_SHLAUNCH_H
#define BSD2MAC_SHLAUNCH_H

/* Every call returns 0 on success. On failure they return non-zero and
 * write a one-line reason into `err`, which the caller is expected to
 * show -- "it did nothing" is the least useful thing a shell command
 * can do. `docPath`, when not NULL, is a shell path to open. */

/* Searches, in this order: the current directory, the folder this
 * application is in, that folder's parent, the boot volume's root, and
 * the boot volume's "Applications" and "Apple Extras" folders. */
int shl_launch(const char *appName, const char *docPath,
               char *err, int errCap);

/* By creator signature, through the Desktop Database. */
int shl_launch_creator(unsigned long creator, const char *docPath,
                       char *err, int errCap);

/* An application the caller has already located by path. */
int shl_launch_path(const char *appPath, const char *docPath,
                    char *err, int errCap);

/* Is this file an application? Lets the shell tell "run this script"
 * from "start this program" when a bare name is typed. */
int shl_is_app(const char *path);

/* The creator signature of a document, so it can be opened with
 * whatever application owns it. Returns 0 on success. */
int shl_doc_creator(const char *docPath, unsigned long *creator);

/* Writes a path into nano's settings file for it to pick up at
 * startup. nano's 68k build reads its documents from the Segment
 * Loader at launch and cannot see an Apple Event sent afterwards, so
 * this is how it is told. Harmless elsewhere; nano consumes and clears
 * the key. */
int shl_handoff(const char *docPath);

#endif /* BSD2MAC_SHLAUNCH_H */
