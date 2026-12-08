/*
 * camera_picks: the Documentary camera's picks, without a window, for the
 * hunting verdict's fifth bar (the livelier hunting design, section 6). A
 * world is run headless to tick FROM; then, for WATCH ticks, the camera picks
 * by the window's own rule (src/window/window_main.c, update_look): a pick
 * when nobody is followed, the followed creature has died, or it has been
 * followed for LOOKAHEAD_REPICK_TICKS with nothing coming
 * (lookahead_repick_due, the same function the window asks), the look-ahead
 * copy run to its end first (as the window does for --frames runs), the
 * kinds of the last two picks marking what it is tired of, and whether the
 * last hunt pick was a dive or a hunt at sea (false at the watch's start, "no
 * hunt pick yet") so hunt picks alternate. The player never
 * touches anything, so the camera is never held off by a key.
 *
 * Picks favour the families of recent picks, as the window's do
 * (lookahead_pick_among). With --dull N, the camera also leaves its pick once it has idled awake
 * (resting, looking round, wandering) for N ticks, as the window does
 * (DOC_DULL_TICKS, the meaningful lives plan, A5); 0, the default, never.
 *
 * Prints a PICK line per pick (tick, reason number, the reason's words), a
 * WATCH line on what the watch showed (ticks with someone followed, of them
 * asleep, idle awake and busy, and the events of the followed lives in
 * those ticks) and a last line: PICKS total N sea_sky N, sea_sky counting the
 * picks for a dive or a hunt at sea. A measuring tool, built by "make camera", never part of
 * "make test".
 */
#include <stdio.h>
#include <stdlib.h> /* strtol */
#include <string.h> /* strcmp */

#include "lifepage.h" /* life_find_slot */
#include "lookahead.h"
#include "settings.h"
#include "sim.h"

static int usage(void)
{
    fprintf(stderr, "usage: camera_picks --seed N --from TICK --watch TICKS "
                    "[--config PATH]\n");
    return 2;
}

int main(int argc, char **argv)
{
    long seed = 1, from = 12000, watch = 1200, dull = 0;
    const char *config = NULL;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--seed") == 0) {
            seed = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--from") == 0) {
            from = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--watch") == 0) {
            watch = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--dull") == 0) {
            dull = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--config") == 0) {
            config = argv[i + 1];
        } else {
            return usage();
        }
    }
    if (argc % 2 == 0 || seed < 0 || from < 0 || watch < 0) {
        return usage();
    }
    Settings set = settings_default();
    char err[256];
    if (config != NULL && !settings_load(&set, config, err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    Sim sim;
    /* The window's own world size on a desktop. */
    if (!sim_init(&sim, &set, (uint64_t)seed, 256, 144)) {
        fprintf(stderr, "could not make the world\n");
        return 1;
    }
    for (long t = 0; t < from && !sim_is_over(&sim); t++) {
        sim_step(&sim);
    }
    Lookahead look;
    lookahead_init(&look, (uint64_t)(sim.set.ticks_per_year / 4));
    uint32_t followed = LOOKAHEAD_NOBODY;
    uint64_t picked_at = 0;
    int last[2] = {LOOK_QUIET, LOOK_QUIET};
    bool sea_sky_last = false; /* a new watch: no hunt pick yet */
    int total = 0, sea_sky = 0;
    /* The families of recent picks, to come back to, as the window keeps
     * them (DOC_FAMILIES). */
    uint32_t families[8];
    int n_families = 0, next_family = 0;
    long seen = 0, asleep = 0, idle = 0, events = 0, idle_run = 0;
    uint32_t events_before = 0;
    for (long t = 0; t < watch && !sim_is_over(&sim); t++) {
        sim_step(&sim);
        lookahead_sync_all(&look, &sim);
        int slot = followed != LOOKAHEAD_NOBODY ? life_find_slot(&sim, followed) : -1;
        if (slot >= 0) {
            const Creature *c = &sim.pool.items[slot];
            seen++;
            events += (long)(c->events_noted - events_before);
            events_before = c->events_noted;
            int goal = intents_goal(&sim.intents, slot, c->id, sim.tick);
            if (c->current.kind == ACT_SLEEP) {
                asleep++;
            } else if (goal == GOAL_REST || goal == GOAL_LOOK || goal == GOAL_WANDER) {
                idle++;
                idle_run++;
            } else {
                idle_run = 0;
            }
        }
        bool dull_now = dull > 0 && idle_run >= dull;
        if (slot >= 0 && !dull_now &&
            !lookahead_repick_due(&look, &sim, followed, picked_at)) {
            continue; /* still following someone alive, not yet quiet for long */
        }
        unsigned tired = (1u << lookahead_kind(last[0])) | (1u << lookahead_kind(last[1]));
        int reason;
        char why[LOOKAHEAD_WHY];
        uint32_t id = lookahead_pick_among(&look, &sim, tired, sea_sky_last,
                                           families, n_families, &reason, why,
                                           sizeof(why));
        if (id == LOOKAHEAD_NOBODY) {
            followed = LOOKAHEAD_NOBODY;
            (void)actions_follow(&sim, followed); /* as the window tells it */
            continue;
        }
        sea_sky_last = lookahead_sea_sky_last(sea_sky_last, reason);
        followed = id;
        /* The window tells the world whom it follows (rules 15): a pick is a
         * follow, and the follow help goes with it. */
        (void)actions_follow(&sim, followed);
        idle_run = 0;
        int picked = life_find_slot(&sim, id);
        events_before = picked >= 0 ? sim.pool.items[picked].events_noted : 0;
        if (picked >= 0) {
            uint32_t lineage = sim.pool.items[picked].lineage;
            bool known = false;
            for (int k = 0; k < n_families; k++) {
                known = known || families[k] == lineage;
            }
            if (!known) {
                families[next_family] = lineage;
                next_family = (next_family + 1) % 8;
                n_families += n_families < 8;
            }
        }
        picked_at = sim.tick;
        last[1] = last[0];
        last[0] = reason;
        total++;
        sea_sky += reason == LOOK_DIVE || reason == LOOK_SEA_HUNT;
        printf("PICK %llu %d %s\n", (unsigned long long)sim.tick, reason,
               lookahead_reason_text(reason));
    }
    printf("WATCH followed %ld asleep %ld idle %ld busy %ld events %ld\n", seen,
           asleep, idle, seen - asleep - idle, events);
    printf("PICKS total %d sea_sky %d\n", total, sea_sky);
    lookahead_free(&look);
    sim_free(&sim);
    return 0;
}
