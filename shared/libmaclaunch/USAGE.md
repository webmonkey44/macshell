# Opening a double-clicked document

A Macintosh application gets no `argv`. `libmaclaunch` supplies it, so
a `main()` written for a command line needs no changes:

```c
#include "maclaunch.h"

int main(int argc, char **argv)
{
#ifdef MAC_PORT
    char *macargv[8];
    /* A Finder launch passes no arguments, so argc is 1 and argv[0]
     * is whatever the runtime put there. Replace both with the
     * documents the user actually opened. */
    if (argc <= 1) {
        argc = mac_launch_argv("nano", macargv, 8);
        argv = macargv;
    }
#endif
    ...
}
```

That is the whole change to nano — four lines inside a guard, and no
existing line altered. Keeping the patch this small matters: every line
changed is one more to reapply at nano's next release.

## Why CountAppFiles rather than Apple Events

`kAEOpenDocuments` is the System 7 answer and what a modern Macintosh
application would use. `CountAppFiles` predates it, still works under
System 7, and works on a Macintosh Plus under System 6 — the machine
this project exists for. The older mechanism costs nothing and covers
every Mac, so there is no reason to require the newer one.

## Two details that are easy to get wrong

**`af.vRefNum` is a working-directory reference, not a volume one.**
It must go through `PBGetWDInfo` to become a real volume and directory
ID. Building a path directly from it points at the wrong place — and
it would still *look* plausible, which is worse.

**Call `mac_launch_done()` once the documents are read.** It clears the
Finder's queue; leaving it makes the next launch inherit the same
files. `mac_launch_argv()` does it for you.

## Printing is declined, not mishandled

`CountAppFiles` reports whether the Finder wants the documents opened
or **printed**. A print request is recognised and ignored rather than
silently treated as an open — printing a file by opening it in an
editor is not what was asked for.
