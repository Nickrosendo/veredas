/*
 * showing_report: how often the same-species plan's slice 4 ("showing it")
 * speaks in a world (2026-12-19). Runs a world headless to year 23 and counts:
 * the notices, by kind, from the first check after the 2 opening years (as the
 * window starts its list after the prelude), "a new kind" among them; the most
 * family kinds alive at once (Notices.kinds, NOTICE_KIND_SLOTS); for a sample
 * of followed animals, the share of their ticks the card says "no partner of
 * its kind nearby" (partners_lonely) and how often it comes on; and the
 * births after the fade by how the parents stood, the life page's words. A measuring tool, built by "make showing", never part of the tests; it
 * only reads the world.
 *
 * Usage: showing_report --seed N [--years Y]
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "notices.h"
#include "partners.h"
#include "settings.h"
#include "sim.h"

/* How many animals are followed at once, each by its own card memory. */
#define FOLLOWED 40

/* static: a Notices holds 36 KB of tables. */
static Notices notices;

int main(int argc, char **argv)
{
    long seed = 1, years = 23;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--seed") == 0) {
            seed = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--years") == 0) {
            years = strtol(argv[i + 1], NULL, 10);
        }
    }
    Settings set = settings_default();
    Sim s;
    if (!sim_init(&s, &set, (uint64_t)seed, 256, 144)) {
        fprintf(stderr, "could not make the world\n");
        return 1;
    }
    long ticks = years * set.ticks_per_year;
    long start = (long)(set.mate_kind_years * (float)set.ticks_per_year);
    notices_reset(&notices);
    PartnersWatch watch[FOLLOWED];
    memset(watch, 0, sizeof(watch));
    uint32_t followed[FOLLOWED];
    for (int k = 0; k < FOLLOWED; k++) {
        followed[k] = UINT32_MAX;
    }
    long shown_ticks = 0, watched_ticks = 0, switched_on = 0;
    bool was_shown[FOLLOWED] = {false};
    long ready_none = 0, ready_near = 0, not_ready = 0;
    int most_kinds = 0;
    long new_kind = 0;
    /* Births after the fade, by how the parents stood (the life page's
     * words), read from the pool's ring as they come. */
    long by_how[4] = {0};
    uint32_t births_read = 0;
    uint32_t pick = (uint32_t)seed * 7919u;
    for (long t = 1; t <= ticks && !sim_is_over(&s); t++) {
        sim_step(&s);
        if (t < start) {
            births_read = s.pool.births_total;
            continue;
        }
        for (; births_read < s.pool.births_total; births_read++) {
            by_how[s.pool.births[births_read % BIRTHS_KEPT].how]++;
        }
        uint32_t before = notices.total;
        notices_check(&notices, &s);
        for (uint32_t b = 0; b < notices.total - before && b < NOTICES_KEPT; b++) {
            const Notice *x = notices_get(&notices, b);
            if (strncmp(notice_text(x), "a new kind", 10) == 0) {
                new_kind++;
                printf("NOTICE year %.1f %s\n", (double)t / set.ticks_per_year,
                       notice_text(x));
            }
        }
        int used = 0;
        for (int k = 0; k < NOTICE_KIND_SLOTS; k++) {
            used += notices.kinds[k].flags != 0;
        }
        if (used > most_kinds) {
            most_kinds = used;
        }
        /* The followed sample: an animal that died is replaced by a grown one
         * picked by a fixed walk over the slots. */
        for (int k = 0; k < FOLLOWED; k++) {
            int slot = followed[k] == UINT32_MAX ? -1 : -2;
            if (slot == -2) {
                slot = -1;
                for (int i = 0; i < s.pool.capacity; i++) {
                    if (s.pool.items[i].alive && s.pool.items[i].id == followed[k]) {
                        slot = i;
                        break;
                    }
                }
            }
            for (int tries = 0; slot < 0 && tries < s.pool.capacity; tries++) {
                pick = pick * 1103515245u + 12345u;
                int i = (int)(pick % (uint32_t)s.pool.capacity);
                const Creature *c = &s.pool.items[i];
                if (c->alive && c->age >= (uint32_t)set.mate_age) {
                    slot = i;
                    followed[k] = c->id;
                    was_shown[k] = false;
                }
            }
            if (slot < 0) {
                continue;
            }
            const Creature *c = &s.pool.items[slot];
            bool shown = partners_lonely(&watch[k], &s, c);
            watched_ticks++;
            shown_ticks += shown;
            switched_on += shown && !was_shown[k];
            was_shown[k] = shown;
        }
        if (t % set.stats_every == 0) {
            for (int i = 0; i < s.pool.capacity; i++) {
                const Creature *c = &s.pool.items[i];
                if (!c->alive) {
                    continue;
                }
                PartnersNear r = partners_near(&s, c);
                ready_none += r == PARTNERS_NONE;
                ready_near += r == PARTNERS_NEAR;
                not_ready += r == PARTNERS_NOT_READY;
            }
        }
    }
    printf("SEED %ld years %ld notices %u new_kind %ld kinds_peak %d/%d\n", seed,
           years, (unsigned)notices.total, new_kind, most_kinds, NOTICE_KIND_SLOTS);
    printf("CARD lonely_share %.1f%% switched_on %ld per_hour_followed %.2f "
           "(of %ld followed ticks); grown animals at samples: none %ld near %ld "
           "not_ready %ld\n",
           watched_ticks ? 100.0 * (double)shown_ticks / (double)watched_ticks : 0.0,
           switched_on,
           watched_ticks ? (double)switched_on / ((double)watched_ticks / 7200.0) : 0.0,
           watched_ticks, ready_none, ready_near, not_ready);
    printf("PAGE births after the fade: same animal %ld close family %ld other "
           "%ld (unknown %ld); births a year %.0f\n",
           by_how[PARTNER_SAME], by_how[PARTNER_FAMILY], by_how[PARTNER_OTHER],
           by_how[PARTNER_UNKNOWN],
           (double)(by_how[1] + by_how[2] + by_how[3]) /
               ((double)(ticks - start) / set.ticks_per_year));
    sim_free(&s);
    return 0;
}
