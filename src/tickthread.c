#include "tickthread.h"

#if TICKTHREAD_THREADS

static void lock(TickThread *t)
{
    if (t->started) {
        pthread_mutex_lock(&t->lock);
    }
}

static void unlock(TickThread *t)
{
    if (t->started) {
        pthread_mutex_unlock(&t->lock);
    }
}

/* The snapshot that is neither shown nor ready: the worker's to fill. Read
 * under the lock, the only way shown and ready may be read together. */
static int free_snapshot(const TickThread *t)
{
    for (int i = 0; i < TICKTHREAD_SNAPS; i++) {
        if (i != t->shown && i != t->ready) {
            return i;
        }
    }
    return TICKTHREAD_NONE; /* never: three snapshots, two taken at most */
}

/* Whether the worker should tick now. Read under the lock, and only while
 * not busy, the only times the world's own fields may be looked at from
 * outside a tick. */
static bool has_work(const TickThread *t)
{
    return t->away && !t->ended && t->done < t->target;
}

/*
 * The worker thread's whole life, as lookthread.c's: it holds the lock except
 * while it ticks and fills, and while it waits (pthread_cond_wait lets go of
 * the lock while it sleeps). busy = true is what keeps the main thread's hands
 * off the world and the snapshot being filled meanwhile.
 */
static void *worker(void *arg)
{
    TickThread *t = arg;
    pthread_mutex_lock(&t->lock);
    while (!t->quit) {
        if (!has_work(t)) {
            pthread_cond_wait(&t->wake, &t->lock);
            continue;
        }
        int fill = free_snapshot(t);
        t->busy = true;
        pthread_mutex_unlock(&t->lock);
        sim_step(t->world);
        bool ok = snapshot_fill(&t->snaps[fill], t->world);
        pthread_mutex_lock(&t->lock);
        t->busy = false;
        t->done = t->world->tick;
        t->ended = sim_is_over(t->world);
        if (ok) {
            t->ready = fill; /* the older ready one, if any, is free again */
        } else {
            t->failed = true;
        }
        pthread_cond_broadcast(&t->idle);
    }
    pthread_mutex_unlock(&t->lock);
    return NULL;
}

bool tickthread_start(TickThread *t)
{
    if (t->started) {
        return true;
    }
    pthread_mutex_init(&t->lock, NULL);
    pthread_cond_init(&t->wake, NULL);
    pthread_cond_init(&t->idle, NULL);
    t->quit = false;
    t->busy = false;
    if (pthread_create(&t->thread, NULL, worker, t) != 0) {
        pthread_cond_destroy(&t->idle);
        pthread_cond_destroy(&t->wake);
        pthread_mutex_destroy(&t->lock);
        return false;
    }
    t->started = true;
    return true;
}

/* Sleeps until the worker's tick is over. Called with the lock held. */
static void wait_not_busy(TickThread *t)
{
    while (t->started && t->busy) {
        pthread_cond_wait(&t->idle, &t->lock);
    }
}

static void wake(TickThread *t)
{
    if (t->started) {
        pthread_cond_signal(&t->wake);
    }
}

#else /* no threads: the browser build */

bool tickthread_start(TickThread *t)
{
    (void)t; /* there is nothing to start */
    return false;
}

static void lock(TickThread *t) { (void)t; }
static void unlock(TickThread *t) { (void)t; }
static void wait_not_busy(TickThread *t) { (void)t; }
static void wake(TickThread *t) { (void)t; }

#endif

bool tickthread_init(TickThread *t, Sim *world)
{
    *t = (TickThread){0};
    t->world = world;
    for (int i = 0; i < TICKTHREAD_SNAPS; i++) {
        snapshot_init(&t->snaps[i]);
    }
    t->shown = 0;
    t->ready = TICKTHREAD_NONE;
    return tickthread_refresh(t, true);
}

bool tickthread_give(TickThread *t, uint64_t target)
{
    if (!t->started) {
        return false;
    }
    lock(t);
    /* Not busy: the worker sleeps whenever the world is here. */
    t->away = true;
    t->done = t->world->tick;
    t->ended = sim_is_over(t->world);
    t->target = target;
    wake(t);
    unlock(t);
    return true;
}

void tickthread_ask(TickThread *t, uint64_t target)
{
    if (!t->away) {
        return;
    }
    lock(t);
    if (target != t->target) {
        t->target = target;
        wake(t);
    }
    unlock(t);
}

void tickthread_take(TickThread *t)
{
    if (!t->away) {
        return;
    }
    lock(t);
    wait_not_busy(t);
    t->away = false;
    /* The ready snapshot stays: it is still a true picture of the world at
     * its tick, until the main thread changes the world (refresh drops it). */
    unlock(t);
}

uint64_t tickthread_newest(TickThread *t, uint64_t up_to)
{
    uint64_t moved = 0;
    lock(t);
    if (t->ready != TICKTHREAD_NONE) {
        uint64_t tick = t->snaps[t->ready].sim.tick;
        uint64_t now = t->snaps[t->shown].sim.tick;
        if (tick <= up_to && tick >= now) {
            moved = tick - now;
            t->shown = t->ready; /* the old shown one is free for the worker */
            t->ready = TICKTHREAD_NONE;
        }
    }
    unlock(t);
    return moved;
}

bool tickthread_refresh(TickThread *t, bool whole)
{
#if !TICKTHREAD_THREADS
    (void)whole;
    return t->world != NULL; /* the world is drawn itself (tickthread_view) */
#endif
    if (t->away) {
        return false; /* the world is the worker's: a caller's mistake */
    }
    if (whole) {
        for (int i = 0; i < TICKTHREAD_SNAPS; i++) {
            snapshot_whole(&t->snaps[i]);
        }
    }
    lock(t);
    /* Not away, so the worker is asleep and fills nothing: the ready one
     * shows an older world than the one about to be shown, and goes. */
    t->ready = TICKTHREAD_NONE;
    unlock(t);
    return snapshot_fill(&t->snaps[t->shown], t->world);
}

uint64_t tickthread_done(TickThread *t, bool *ended)
{
    if (!t->away) {
        if (ended != NULL) {
            *ended = sim_is_over(t->world);
        }
        return t->world->tick;
    }
    lock(t);
    uint64_t done = t->done;
    if (ended != NULL) {
        *ended = t->ended;
    }
    unlock(t);
    return done;
}

bool tickthread_failed(TickThread *t)
{
    lock(t);
    bool failed = t->failed;
    unlock(t);
    return failed;
}

void tickthread_wait(TickThread *t)
{
#if TICKTHREAD_THREADS
    if (!t->started) {
        return;
    }
    pthread_mutex_lock(&t->lock);
    while (t->busy || has_work(t)) {
        pthread_cond_wait(&t->idle, &t->lock);
    }
    pthread_mutex_unlock(&t->lock);
#else
    (void)t;
#endif
}

void tickthread_stop(TickThread *t)
{
    tickthread_take(t);
#if TICKTHREAD_THREADS
    if (t->started) {
        pthread_mutex_lock(&t->lock);
        t->quit = true;
        pthread_cond_signal(&t->wake);
        pthread_mutex_unlock(&t->lock);
        pthread_join(t->thread, NULL);
        pthread_cond_destroy(&t->idle);
        pthread_cond_destroy(&t->wake);
        pthread_mutex_destroy(&t->lock);
        t->started = false;
    }
#endif
    for (int i = 0; i < TICKTHREAD_SNAPS; i++) {
        snapshot_free(&t->snaps[i]);
    }
}
