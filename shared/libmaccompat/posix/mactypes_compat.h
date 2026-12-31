/*
 * mactypes_compat.h -- the POSIX scalar types the shadow headers need
 * (off_t, mode_t, pid_t, ino_t, dev_t, uid_t, gid_t, ssize_t ...).
 *
 * NOT called sys/types.h, deliberately. An earlier version shadowed
 * that name and broke the toolchain's own <stdlib.h>, which includes
 * it and expects the real one: every nano file then failed on
 * `int32_t` inside a system header. Shadowing a header the toolchain
 * itself depends on is a trap.
 *
 * This file USED TO hand-typedef every type here, on the assumption
 * that Retro68's <sys/types.h> was unusable. That assumption came from
 * shared/compat's deliberately EMPTY sys/types.h stub (meant for the
 * games) sitting in front of newlib on nano's include path. With that
 * directory removed from nano's build, the real newlib <sys/types.h>
 * is reachable and correct -- and the guessed widths did not match it
 * (uid_t/gid_t are `unsigned short`, not `unsigned int`; mode_t is
 * `int`; dev_t is `short`), which produced "conflicting types for
 * 'gid_t'" the moment newlib's own <sys/types.h> was also pulled in
 * via <sys/param.h>.
 *
 * So it now simply forwards to newlib. <regex.h>, <signal.h> and
 * <dirent.h>'s shims include this to get off_t / pid_t / ino_t before
 * they use them; newlib's <sys/types.h> supplies all of those, with
 * its own include guards, so including it twice is harmless.
 */
#ifndef BSD2MAC_MACTYPES_COMPAT_H
#define BSD2MAC_MACTYPES_COMPAT_H

#include <sys/types.h>

#endif /* BSD2MAC_MACTYPES_COMPAT_H */
