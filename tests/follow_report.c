/*
 * follow_report: what the follow help (settings.h, follow_help) is worth, in
 * paired runs. A world is run headless to tick FROM; then, PAIRS times, one
 * living creature is drawn at random (any age, any habitat), and the world is
 * copied twice: in one copy the creature is followed (actions_follow, as the
 * window tells it), in the other nobody is. Both copies run until that
 * creature dies, or CAP ticks. The two start as the same world, so the
 * difference in how long it lived is the help's, plus the chaos one changed
 * meal or hit sets off. Between pairs the world runs on GAP ticks.
 *
 * Prints a PAIR line per pair (tick, id, age at the start, ticks lived
 * followed and not), and a FOLLOW line: pairs, mean ticks followed and not,
 * pairs where the followed one lived longer, shorter, the same, and how many
 * reached CAP. A measuring tool, built by "make follow", never part of the
 * tests.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "rng.h"
#include "save.h" /* sim_copy */
#include "settings.h"
#include "sim.h"

static int usage(void)
{
    fprintf(stderr, "usage: follow_report --seed N [--from TICK] [--pairs N] "
                    "[--cap TICKS] [--gap TICKS] [--config PATH]\n");
    return 2;
}

/* The slot of the living creature with this id, or -1. */
static int slot_of(const Sim *s, uint32_t id)
{
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive && s->pool.items[i].id == id) {
            return i;
        }
    }
    return -1;
}

/* Ticks creature id lives on in s, up to cap. s is stepped and changed. */
static long lives_on(Sim *s, uint32_t id, long cap)
{
    long t = 0;
    while (t < cap && slot_of(s, id) >= 0) {
        sim_step(s);
        t++;
    }
    return t;
}

int main(int argc, char **argv)
{
    long seed = 1, from = 12000, pairs = 20, cap = 6000, gap = 300;
    const char *config = NULL;
    for (int i = 1; i + 1 < argc; i += 2) {
        long *field = strcmp(argv[i], "--seed") == 0    ? &seed
                      : strcmp(argv[i], "--from") == 0  ? &from
                      : strcmp(argv[i], "--pairs") == 0 ? &pairs
                      : strcmp(argv[i], "--cap") == 0   ? &cap
                      : strcmp(argv[i], "--gap") == 0   ? &gap
                                                        : NULL;
        if (field != NULL) {
            *field = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--config") == 0) {
            config = argv[i + 1];
        } else {
            return usage();
        }
    }
    if (argc % 2 == 0 || seed < 0 || from < 0 || pairs < 1 || cap < 1 || gap < 0) {
        return usage();
    }
    Settings set = settings_default();
    char err[256];
    if (config != NULL && !settings_load(&set, config, err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    Sim sim;
    if (!sim_init(&sim, &set, (uint64_t)seed, 256, 144)) {
        fprintf(stderr, "could not make the world\n");
        return 1;
    }
    for (long t = 0; t < from && !sim_is_over(&sim); t++) {
        sim_step(&sim);
    }
    /* The draws have a generator of their own, so they change no world. */
    Rng pick;
    rng_seed(&pick, (uint64_t)seed * 7919u + 17u);
    double sum_followed = 0.0, sum_alone = 0.0;
    long longer = 0, shorter = 0, same = 0, capped = 0, done = 0;
    for (long k = 0; k < pairs && !sim_is_over(&sim); k++) {
        uint32_t nth = rng_below(&pick, (uint32_t)sim.pool.count);
        int slot = -1;
        for (int i = 0; i < sim.pool.capacity; i++) {
            if (sim.pool.items[i].alive && nth-- == 0) {
                slot = i;
                break;
            }
        }
        uint32_t id = sim.pool.items[slot].id;
        uint32_t age = sim.pool.items[slot].age;
        Sim followed, alone;
        if (!sim_copy(&followed, &sim, err, sizeof(err)) ||
            !sim_copy(&alone, &sim, err, sizeof(err))) {
            fprintf(stderr, "%s\n", err);
            return 1;
        }
        (void)actions_follow(&followed, id);
        long a = lives_on(&followed, id, cap);
        long b = lives_on(&alone, id, cap);
        sim_free(&followed);
        sim_free(&alone);
        printf("PAIR %llu %u %u %ld %ld\n", (unsigned long long)sim.tick, id, age, a,
               b);
        fflush(stdout);
        sum_followed += (double)a;
        sum_alone += (double)b;
        longer += a > b;
        shorter += a < b;
        same += a == b;
        capped += a >= cap || b >= cap;
        done++;
        for (long t = 0; t < gap && !sim_is_over(&sim); t++) {
            sim_step(&sim);
        }
    }
    printf("FOLLOW pairs %ld followed %.1f alone %.1f longer %ld shorter %ld "
           "same %ld capped %ld\n",
           done, done > 0 ? sum_followed / (double)done : 0.0,
           done > 0 ? sum_alone / (double)done : 0.0, longer, shorter, same, capped);
    sim_free(&sim);
    return 0;
}
