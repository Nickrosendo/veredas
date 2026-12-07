/*
 * snapshot_report: loads a saved world, runs it some ticks, and after each
 * tick fills the drawing snapshot (snapshot.h) from it, as the world's thread
 * does. Prints the median and slowest of a tick and of a fill, in
 * milliseconds, and the animals alive. A measuring tool, built by
 * "make snapshots", never part of "make test".
 *
 *   snapshot_report world.save [ticks]
 */
#include <stdio.h>
#include <stdlib.h>
#include <time.h> /* clock_gettime */

#include "save.h"
#include "sim.h"
#include "snapshot.h"

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6;
}

static int by_value(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: snapshot_report world.save [ticks]\n");
        return 2;
    }
    long ticks = argc > 2 ? strtol(argv[2], NULL, 10) : 300;
    if (ticks < 1) {
        ticks = 1;
    }
    static Sim sim; /* too large for the stack */
    char err[256];
    if (!save_read(&sim, argv[1], err, sizeof err)) {
        fprintf(stderr, "snapshot_report: %s\n", err);
        return 1;
    }
    double *tick = malloc((size_t)ticks * sizeof *tick);
    double *fill = malloc((size_t)ticks * sizeof *fill);
    if (tick == NULL || fill == NULL) {
        return 1;
    }
    /* Two snapshots, filled in turn, as the world's thread fills them: each
     * one then misses every other tick, the dearer case for the creatures. */
    static Snapshot snaps[2];
    snapshot_init(&snaps[0]);
    snapshot_init(&snaps[1]);
    int animals = sim.pool.count;
    for (long i = 0; i < ticks; i++) {
        double t0 = now_ms();
        sim_step(&sim);
        double t1 = now_ms();
        if (!snapshot_fill(&snaps[i % 2], &sim)) {
            fprintf(stderr, "snapshot_report: no memory for a snapshot\n");
            return 1;
        }
        double t2 = now_ms();
        tick[i] = t1 - t0;
        fill[i] = t2 - t1;
    }
    qsort(tick, (size_t)ticks, sizeof *tick, by_value);
    qsort(fill, (size_t)ticks, sizeof *fill, by_value);
    printf("animals %d -> %d over %ld ticks\n", animals, sim.pool.count, ticks);
    printf("tick median %.2f ms, slowest %.2f ms\n", tick[ticks / 2], tick[ticks - 1]);
    printf("fill median %.2f ms, slowest %.2f ms (first fill included)\n",
           fill[ticks / 2], fill[ticks - 1]);
    snapshot_free(&snaps[0]);
    snapshot_free(&snaps[1]);
    sim_free(&sim);
    free(tick);
    free(fill);
    return 0;
}
