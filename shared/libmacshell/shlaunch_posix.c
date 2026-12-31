/*
 * shlaunch_posix.c -- see shlaunch.h. The desktop half.
 *
 * The Unix and Windows builds of macshell exist to develop and test
 * the shell itself, not to host a Macintosh editor. There is no Nano
 * application beside them to launch, so this reports that plainly
 * rather than pretending.
 *
 * Refusing rather than shelling out is deliberate. Running the host's
 * own nano would look like success while testing nothing about the
 * thing that matters -- the Macintosh launch path -- which is exactly
 * the sort of simulated pass this project has been caught by before.
 */

#include "shlaunch.h"

static int Refuse(char *err, int errCap) {
    int n = 0;
    const char *msg = "launching applications is only implemented "
                      "on Classic Mac OS";
    if (!err || errCap <= 0) return 1;
    while (msg[n] && n < errCap - 1) { err[n] = msg[n]; n++; }
    err[n] = '\0';
    return 1;
}

int shl_launch(const char *appName, const char *docPath,
               char *err, int errCap) {
    (void)appName; (void)docPath;
    return Refuse(err, errCap);
}

int shl_launch_creator(unsigned long creator, const char *docPath,
                       char *err, int errCap) {
    (void)creator; (void)docPath;
    return Refuse(err, errCap);
}

int shl_launch_path(const char *appPath, const char *docPath,
                    char *err, int errCap) {
    (void)appPath; (void)docPath;
    return Refuse(err, errCap);
}

/* Nothing here has a Finder type, so nothing here is an application. */
int shl_is_app(const char *path) { (void)path; return 0; }

int shl_doc_creator(const char *docPath, unsigned long *creator) {
    (void)docPath; (void)creator;
    return 1;
}

int shl_handoff(const char *docPath) { (void)docPath; return -1; }
