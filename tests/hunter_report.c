/*
 * hunter_report: where the land's hunters are lost as the room for animals
 * shrinks (2026-12-08). Runs a world headless and prints, once a year, a YEAR
 * line: animals alive; land animals; land meat-eaters by food-chain level
 * (Creature.level at LEVEL_MEAT or above, what the panel counts) and by genes
 * (creature_is_hunter); births in the year, of them hunters by genes; deaths
 * of land meat-eaters (by level) in the year by wounds, hunger and other; the
 * mean ticks since a meal of the land meat-eaters alive; the mean plant-eaters
 * within PREY_RADIUS cells of each of them; and the mean meat digestion gene
 * of all land animals; the share of hunters by genes that are meat-eaters by
 * level; and how the land hunters by genes spent their ticks that year:
 * resting or asleep, chasing (a creature not a hunter clearly in the view
 * ahead, or striking), tracking (moving or turning with prey smelled, none seen),
 * or other (moving with neither). A FOUNDERS line first: animals at tick 0, of them
 * hunters by genes. A measuring tool, built by "make hunters", never part of
 * the tests.
 *
 * Usage: hunter_report --seed N [--ticks TICKS] [--config PATH]
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "brain.h"
#include "chronicle.h"
#include "creature.h"
#include "genome.h"
#include "settings.h"
#include "sim.h"

#define PREY_RADIUS 6

typedef struct {
    bool alive;
    uint32_t id;
    bool meat; /* a land meat-eater by level at the end of the last tick */
} Slot;

static const LifeEvent *death_event(const Creature *c)
{
    if (c->events_noted == 0) {
        return NULL;
    }
    const LifeEvent *e = &c->events[(c->events_noted - 1) % CREATURE_EVENTS];
    return e->kind == LIFE_DIED ? e : NULL;
}

static bool land_meat(const Creature *c)
{
    return c->alive && creature_habitat(c) == HABITAT_LAND && c->level >= LEVEL_MEAT;
}

/* Plant-eaters on land within PREY_RADIUS cells (a square) of c. */
static int prey_near(const Sim *s, const Creature *c)
{
    int n = 0;
    for (int dy = -PREY_RADIUS; dy <= PREY_RADIUS; dy++) {
        for (int dx = -PREY_RADIUS; dx <= PREY_RADIUS; dx++) {
            int x = c->x + dx, y = c->y + dy;
            if (x < 0 || y < 0 || x >= s->world.w || y >= s->world.h) {
                continue;
            }
            int slot = s->world.occupant[world_idx(&s->world, x, y)];
            if (slot >= 0 && slot != (int)(c - s->pool.items)) {
                const Creature *o = &s->pool.items[slot];
                n += o->alive && o->level < LEVEL_MEAT;
            }
        }
    }
    return n;
}

int main(int argc, char **argv)
{
    long seed = 1, ticks = 13800;
    const char *config = NULL;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--seed") == 0) {
            seed = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--ticks") == 0) {
            ticks = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--config") == 0) {
            config = argv[i + 1];
        } else {
            fprintf(stderr, "usage: hunter_report --seed N [--ticks T] [--config PATH]\n");
            return 2;
        }
    }
    Settings set = settings_default();
    char err[256];
    if (config != NULL && !settings_load(&set, config, err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    Sim s;
    if (!sim_init(&s, &set, (uint64_t)seed, 256, 144)) {
        fprintf(stderr, "could not make the world\n");
        return 1;
    }
    int cap = s.pool.capacity;
    Slot *sl = calloc((size_t)cap, sizeof(*sl));
    if (sl == NULL) {
        return 1;
    }
    int founders = 0, founder_hunters = 0;
    for (int i = 0; i < cap; i++) {
        const Creature *c = &s.pool.items[i];
        if (c->alive) {
            founders++;
            founder_hunters += creature_is_hunter(c);
            sl[i] = (Slot){.alive = true, .id = c->id, .meat = land_meat(c)};
        }
    }
    printf("FOUNDERS seed %ld room %.2f animals %d hunters_by_genes %d\n", seed,
           (double)set.room_scale, founders, founder_hunters);
    int year_ticks = set.ticks_per_year;
    long births = 0, hunter_births = 0, d_wounds = 0, d_hunger = 0, d_other = 0;
    long d_by_meat = 0; /* meat-eaters killed by a meat-eater */
    long t_rest = 0, t_chase = 0, t_track = 0, t_other = 0;
    for (long t = 1; t <= ticks && !sim_is_over(&s); t++) {
        sim_step(&s);
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            bool same = sl[i].alive && c->id == sl[i].id;
            if (sl[i].alive && (!same || !c->alive)) {
                if (sl[i].meat) {
                    const LifeEvent *e = same ? death_event(c) : NULL;
                    int cause = e != NULL ? (int)e->value : -1;
                    d_wounds += cause == DEATH_WOUNDS;
                    if (cause == DEATH_WOUNDS && e->other_id != 0) {
                        for (int k = 0; k < cap; k++) {
                            const Creature *o = &s.pool.items[k];
                            if (o->alive && o->id == e->other_id) {
                                d_by_meat += o->level >= LEVEL_MEAT;
                                break;
                            }
                        }
                    }
                    d_hunger += cause == DEATH_HUNGER;
                    d_other += cause != DEATH_WOUNDS && cause != DEATH_HUNGER;
                }
                sl[i].alive = false;
            }
            if (c->alive && !sl[i].alive) {
                births++;
                hunter_births += creature_is_hunter(c);
                sl[i] = (Slot){.alive = true, .id = c->id};
            }
            if (c->alive) {
                sl[i].meat = land_meat(c);
                if (creature_is_hunter(c) && creature_habitat(c) == HABITAT_LAND) {
                    uint8_t did = c->current.kind;
                    if (did == ACT_REST || did == ACT_SLEEP) {
                        t_rest++;
                        continue;
                    }
                    if (did == ACT_ATTACK || did == ACT_BITE) {
                        t_chase++;
                        continue;
                    }
                    Senses sn;
                    creature_sense(&s.world, &s.pool, i, &s.set, &sn);
                    /* Chasing: a creature not a hunter clearly in the view
                     * ahead, seen at least half as clearly as beside. */
                    const float *ahead = &sn.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES];
                    bool seen = ahead[VIEW_SEEN] >= 0.5f &&
                                ahead[VIEW_HUNTER] < 0.5f * ahead[VIEW_SEEN];
                    bool smelled = sn.v[SENSE_PREY_LEFT] > 0.0f ||
                                   sn.v[SENSE_PREY_AHEAD] > 0.0f ||
                                   sn.v[SENSE_PREY_RIGHT] > 0.0f;
                    if (seen) {
                        t_chase++;
                    } else if (smelled) {
                        t_track++;
                    } else {
                        t_other++;
                    }
                }
            }
        }
        if (t % year_ticks != 0) {
            continue;
        }
        int alive = 0, land = 0, meat = 0, genes = 0, genes_meat = 0;
        double since = 0.0, prey = 0.0, meat_gene = 0.0;
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            if (!c->alive) {
                continue;
            }
            alive++;
            if (creature_habitat(c) != HABITAT_LAND) {
                continue;
            }
            land++;
            meat_gene += c->genome.g[GENE_MEAT];
            genes += creature_is_hunter(c);
            genes_meat += creature_is_hunter(c) && c->level >= LEVEL_MEAT;
            if (c->level >= LEVEL_MEAT) {
                meat++;
                since += c->since_meal;
                prey += prey_near(&s, c);
            }
        }
        printf("YEAR %ld alive %d land %d meat %d hunters_by_genes %d births %ld "
               "hunter_births %ld meat_deaths wounds %ld hunger %ld other %ld "
               "since_meal %.0f prey_near %.2f meat_gene %.3f on_meat %.3f "
               "time rest %.3f chase %.3f track %.3f other %.3f meat_killed_by_meat %ld\n",
               t / year_ticks, alive, land, meat, genes, births, hunter_births, d_wounds,
               d_hunger, d_other, meat > 0 ? since / meat : 0.0,
               meat > 0 ? prey / meat : 0.0, land > 0 ? meat_gene / land : 0.0,
               genes > 0 ? (double)genes_meat / genes : 0.0,
               (double)t_rest / (double)(t_rest + t_chase + t_track + t_other + 1),
               (double)t_chase / (double)(t_rest + t_chase + t_track + t_other + 1),
               (double)t_track / (double)(t_rest + t_chase + t_track + t_other + 1),
               (double)t_other / (double)(t_rest + t_chase + t_track + t_other + 1),
               d_by_meat);
        fflush(stdout);
        births = hunter_births = d_wounds = d_hunger = d_other = d_by_meat = 0;
        t_rest = t_chase = t_track = t_other = 0;
    }
    free(sl);
    sim_free(&s);
    return 0;
}
