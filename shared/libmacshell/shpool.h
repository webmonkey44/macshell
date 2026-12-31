/*
 * shpool.h -- one shared pool, allocated with a stack discipline.
 *
 * WHY
 * The shell's largest buffers were all fixed-size arrays holding
 * variable-size data, each sized for its own worst case and each
 * reserving that worst case permanently:
 *
 *     4 nested script buffers   4 x 8 KB = 32 KB, whatever the script
 *     sort/tac line pool                   16 KB, whether or not used
 *     glob results 32 x 256                 8 KB for 32 filenames
 *     history 24 x 256                      6 KB for 24 short commands
 *
 * That is 62 KB reserved so that four unlikely worst cases could
 * coincide. In practice a twenty-line script wants 500 bytes and a
 * typed command wants twelve.
 *
 * The lifetimes are strictly nested -- a script outlives the sort it
 * runs, which outlives the glob that fed it -- so a stack allocator is
 * exactly the right shape. Each user takes a mark, allocates what it
 * actually needs, and releases back to the mark when it finishes.
 * Nothing is freed out of order, so there is no free list, no
 * fragmentation and no bookkeeping beyond a single offset.
 *
 * This is the classic arrangement for constrained systems, and it is
 * what lets one 20 KB pool replace 62 KB of reserved buffers while
 * ALSO raising the effective limits: a single large script may now use
 * the whole pool rather than being capped at its own 8 KB slice.
 */
#pragma once

#define SH_POOL_SIZE 20480

/* Returns NULL when the pool is exhausted. Callers must check: running
 * out is a normal condition here, reported to the user, not a crash. */
char *shpool_alloc(int bytes);

/* Mark and release. Releasing to a mark frees everything allocated
 * since, in one operation. */
int  shpool_mark(void);
void shpool_release(int mark);

/* For diagnostics -- `free` reports these so a user can see how much
 * of the shell's own working space a script is using. */
int  shpool_used(void);
int  shpool_size(void);
int  shpool_peak(void);
