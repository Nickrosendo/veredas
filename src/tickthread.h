/*
 * tickthread: the shown world's ticks on a thread of their own, so a tick
 * (about 26 to 35 ms on a grown world) never lands on a frame. The window
 * draws from a snapshot (snapshot.h) of the world as it was after its last
 * tick, which the worker fills, and never reads the world itself while the
 * worker has it.
 *
 * The same two-thread rule as preludethread.h: the world is given away to the
 * worker (tickthread_give) and taken back (tickthread_take). While away it is
 * the worker's alone, and the main thread (the window's) must not touch it,
 * not even its tick. The main thread takes it back whenever it needs the
 * world itself: a player's action, a save, a world code, a split, a skip, a
 * new world, the look-ahead camera's copy. Taking it back waits for the tick
 * under way, at most one; the actions then happen between two ticks, on the
 * main thread, as they always did.
 *
 * Three snapshots, so neither thread ever waits for the other's copy: the one
 * shown (the main thread's, read all frame long), the newest ready one (filled
 * and waiting to be shown, owned by nobody until taken) and the one the worker
 * is filling. The worker fills whichever is neither shown nor ready, and its
 * new snapshot replaces the ready one; the main thread shows the ready one
 * once its tick is due (tickthread_newest).
 *
 * While the world is the main thread's (taken, or never given: the browser
 * build, which has no threads, and --frames runs, whose pictures the tests
 * pin), the main thread fills the shown snapshot itself after it changes the
 * world (tickthread_refresh). Either way the window draws from the shown
 * snapshot, so the pictures are made the same way in both.
 */
#ifndef VEREDAS_TICKTHREAD_H
#define VEREDAS_TICKTHREAD_H

#include <stdbool.h>
#include <stdint.h>

#include "sim.h"
#include "snapshot.h"

/* As LOOKTHREAD_THREADS (lookthread.h): no threads in the browser page. */
#ifdef __EMSCRIPTEN__
#define TICKTHREAD_THREADS 0
#else
#define TICKTHREAD_THREADS 1
#include <pthread.h>
#endif

#define TICKTHREAD_SNAPS 3
#define TICKTHREAD_NONE (-1)

typedef struct {
    Sim *world;   /* the world it steps: the worker's while away */
    bool started; /* a worker thread is running */
    /* Set and cleared only by the main thread (give and take): it may read
     * it without the lock; the worker reads it under the lock. */
    bool away;
#if TICKTHREAD_THREADS
    pthread_t thread;
    pthread_mutex_t lock; /* guards the fields below and who owns the world */
    pthread_cond_t wake;  /* the main thread to the worker: more to do, or quit */
    pthread_cond_t idle;  /* the worker to the main thread: a tick is done */
#endif
    Snapshot snaps[TICKTHREAD_SNAPS];
    int shown; /* the main thread's alone: the snapshot it draws from */
    /* Under the lock: */
    int ready;         /* a filled snapshot newer than shown, or TICKTHREAD_NONE */
    bool quit;         /* the worker should end */
    bool busy;         /* the worker is ticking, without the lock */
    bool failed;       /* a snapshot could not be filled: memory ran out */
    uint64_t target;   /* the worker ticks the world until its tick is this */
    uint64_t done;     /* the world's tick, as the worker last left it */
    bool ended;        /* sim_is_over, as the worker last left the world */
} TickThread;

/* No thread yet, for world. Its shown snapshot is filled at once (by
 * tickthread_refresh), so there is always one to draw. False when memory ran
 * out; tickthread_stop then frees what was made. */
bool tickthread_init(TickThread *t, Sim *world);
/* Starts the worker thread. False when there are no threads (the browser
 * build) or one could not be made: then the world is never given away. */
bool tickthread_start(TickThread *t);
/* Gives the world to the worker, which ticks it up to target. False (and the
 * world stays here) without a worker. Never waits. */
bool tickthread_give(TickThread *t, uint64_t target);
/* While away: tick on up to target (a lower target than the world's tick is
 * kept as it is: a tick cannot be undone). Never waits. */
void tickthread_ask(TickThread *t, uint64_t target);
/* Takes the world back, waiting for the tick under way, at most one. Then the
 * world is the main thread's, the ready snapshot is dropped, and it may change
 * the world and call tickthread_refresh. Safe when not away. */
void tickthread_take(TickThread *t);
/* While away: shows the ready snapshot if its tick is at most up_to, and
 * returns how many ticks the shown snapshot moved on (0 when none). */
uint64_t tickthread_newest(TickThread *t, uint64_t up_to);
/* While the world is the main thread's: the shown snapshot filled again from
 * it. whole: the world changed in a way a plain fill does not look for (a
 * gift of a gene, a new world: snapshot_whole). False when memory ran out. */
bool tickthread_refresh(TickThread *t, bool whole);
/* The snapshot to draw from. In the browser build, which has no thread for
 * the world and a fixed 128 MB of memory, a snapshot (about 40 MB with a full
 * creature pool) would not fit: there the world itself is what is drawn, as
 * before the world had a thread, and tickthread_refresh copies nothing. */
static inline const Sim *tickthread_view(const TickThread *t)
{
#if TICKTHREAD_THREADS
    return snapshot_sim(&t->snaps[t->shown]);
#else
    return t->world;
#endif
}
/* The world's tick as the worker last left it, and whether its world had
 * ended then; while not away, the world's own. */
uint64_t tickthread_done(TickThread *t, bool *ended);
/* Whether a snapshot could not be filled (memory ran out). */
bool tickthread_failed(TickThread *t);
/* Waits until the worker has run the world to its target (or the world
 * ended). For tests and for measuring; the window never waits. */
void tickthread_wait(TickThread *t);
/* Takes the world back, ends the worker and frees the snapshots. Safe
 * without a thread and safe to call twice. */
void tickthread_stop(TickThread *t);

#endif
