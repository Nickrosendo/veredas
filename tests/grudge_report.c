/*
 * grudge_report: how often a killed animal's young could take a grudge out on
 * the killer (the grudges plan, slice 0, 2026-12-23). No rule knows of grudges:
 * this runs a world headless and keeps its own table beside it. For every
 * death by wounds whose killer lives on, it finds the dead animal's living
 * young, by mother or father, and pairs each with the killer, unless the two
 * are close family (genome_kinship at family_peace or more). A young one keeps
 * its first killer while that one lives. Every tick after, it asks of each pair
 * whether the plan's rule would let the young one act now:
 *
 *   a hunter, once grown: at SIZE_SHARE of the killer's size or more, the
 *   killer on ground it may stand on and not up in the air, within FAR_CELLS
 *   (and, counted apart, NEAR_CELLS);
 *   a plant-eater, once grown: the killer within MOB_CELLS, and MOB_MIN or
 *   more grown plant-eaters of its herd, itself included, within MOB_ROUND
 *   cells of it, together at least the killer's size.
 *
 * A chance is one such moment, and at most one every REST_TICKS for a pair, as
 * the rule rests between tries. It is the most the rule could give: whether the
 * young one would catch the killer, or win, is not known here. A measuring
 * tool, built by "make grudge", never part of the tests; it changes nothing in
 * the simulation, which the CHECKSUM line shows: the same with --count 0.
 *
 * With the setting grudges on it also counts what the rule did (the RULE and
 * WORLD lines, printed with it off too, as the baseline tests/grudge_verdict.sh
 * compares with): herds that went at a killer, killers driven off, how much
 * farther from the place one was DRIVEN_LOOK ticks later, and killers killed by
 * a holder; and the world at the end, hunting kills (a hunter's own strike
 * killed, as fight_report counts them) and how old the animals that held a
 * grudge, or would have, grew.
 *
 * Prints a YEARS block for the seen years (after the default 2-year prelude)
 * and one for the ticks after FROM, then one SUMMARY line for the latter.
 *
 * Usage: grudge_report --seed N [--from T] [--ticks T] [--count 0|1]
 *                      [--config PATH]
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chronicle.h"
#include "creature.h"
#include "genome.h"
#include "grudge.h"
#include "settings.h"
#include "sim.h"

/* The plan's numbers (section 3 and slices 2 and 3). */
#define FAR_CELLS 24
#define NEAR_CELLS 12
#define SIZE_SHARE 0.8f
#define REST_TICKS 60
#define MOB_CELLS 6
#define MOB_ROUND 3
#define MOB_MIN 3
/* The default prelude, in years: what comes after it is seen. */
#define PRELUDE_YEARS 2

/* Other size limits, to see what SIZE_SHARE costs: 0 is none at all. */
#define LIMITS 4
static const float LIMIT[LIMITS] = {0.0f, 0.5f, 0.65f, SIZE_SHARE};

/* What a pair came to, the farthest it got; the order is that of the steps. */
enum { GOT_SMALL, GOT_GROWN, GOT_SIZE, GOT_FAR, GOT_NEAR, GOT_COUNT };

/* One young animal and its parent's killer, both by id and slot. A slot of
 * the table is free while used is false; there is one per pool slot, since an
 * animal holds one grudge at a time, so the young one's slot is the index. */
typedef struct {
    bool used, hunter, same_kind;
    uint32_t young, killer;
    int killer_slot;
    long since;
    int got;           /* a GOT_ value */
    bool mobbed;       /* had a chance as a herd */
    bool met[LIMITS];  /* in reach once at this size limit */
    long last_chance;  /* the tick of its last chance, or -REST_TICKS */
} Pair;

/* What happened in a stretch of years. */
typedef struct {
    long deaths, killer_lives, with_young;       /* deaths by wounds */
    long young, by_mother, small, kin, holding;  /* the young of those dead */
    long pairs[2], same_kind[2];                 /* [1]: the young is a hunter */
    long at_24;          /* pairs within FAR_CELLS as the parent died */
    long first_far, first_near, first_mob;       /* pairs, their first time */
    long met[LIMITS];    /* pairs, their first time, at each size limit */
    long chances, chances_near, chances_same, faster, mobs, mobs_same;
    long ended[2], got[GOT_COUNT], killer_first[2];
    double held_ticks[2];
    long hunting_kills;  /* by a hunter's own strike */
} Years;

/* Ticks after a killer was driven off when its distance is measured: the
 * grudge_driven_ticks default. */
#define DRIVEN_LOOK 30

/* What the world did after FROM, whatever the rule. A slot's animal is known
 * by its id; holder says it took, or would have taken, a grudge. */
typedef struct {
    uint32_t id;
    bool holder;
    uint32_t age;
    uint8_t driven;
    int driven_x, driven_y; /* where it stood as it was driven off */
    long driven_tick;
} Life;
typedef struct {
    long holders_dead, gains;
    double holders_age, gained;
    uint32_t herds, driven, avenged, taken; /* the pool's counts at FROM */
} Rule;

/* After a tick: who died, who killed, and who was driven off. Before the
 * lives are brought up to date by note_lives. */
static void note_lives(const Sim *s, long t, Life *lives, const Pair *pairs, Rule *r,
                       bool measuring)
{
    const World *w = &s->world;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        Life *l = &lives[i];
        if (l->holder && l->id == c->id && !c->alive && measuring) {
            r->holders_dead++;
            r->holders_age += c->age;
        }
        if (!c->alive || l->id != c->id) {
            *l = (Life){.id = c->id};
        }
        if (!c->alive) {
            continue;
        }
        l->holder = l->holder || (pairs[i].used && pairs[i].young == c->id);
        if (c->driven == DRIVEN_NOW && l->driven != DRIVEN_NOW) {
            l->driven_x = c->x;
            l->driven_y = c->y;
            l->driven_tick = t;
        }
        l->driven = c->driven;
        if (measuring && l->driven_tick > 0 && t - l->driven_tick == DRIVEN_LOOK) {
            int dx = abs(wrapped_delta(l->driven_x, c->x, w->w));
            int dy = abs(wrapped_delta(l->driven_y, c->y, w->h));
            r->gains++;
            r->gained += dx > dy ? dx : dy;
        }
    }
}

static int find_id(const Sim *s, uint32_t id)
{
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive && s->pool.items[i].id == id) {
            return i;
        }
    }
    return -1;
}

static int cells_between(const World *w, const Creature *a, const Creature *b)
{
    int dx = abs(wrapped_delta(a->x, b->x, w->w));
    int dy = abs(wrapped_delta(a->y, b->y, w->h));
    return dx > dy ? dx : dy;
}

/* The death by wounds c died of, or NULL. Its slot still holds it: no slot is
 * given away between the accounting and the end of the tick, but by the floor
 * on the number of animals, which is off by default. */
static const LifeEvent *wounds_event(const Creature *c)
{
    if (c->events_noted == 0) {
        return NULL;
    }
    const LifeEvent *e = &c->events[(c->events_noted - 1) % CREATURE_EVENTS];
    return e->kind == LIFE_DIED && e->value == DEATH_WOUNDS && c->hits_taken > 0
               ? e : NULL;
}

/* The herd round c that could drive k off: how many, itself included; 0 when
 * together they are smaller than k. */
static int mob_round(const Sim *s, const Creature *c, const Creature *k)
{
    const World *w = &s->world;
    const int32_t *grid = creature_grid(w, c);
    bool wet = w->terrain[world_idx(w, c->x, c->y)] == TERRAIN_WATER;
    int n = 1;
    float size = creature_size(c, &s->set);
    for (int dy = -MOB_ROUND; dy <= MOB_ROUND; dy++) {
        for (int dx = -MOB_ROUND; dx <= MOB_ROUND; dx++) {
            int cell = world_idx(w, c->x + dx, c->y + dy);
            int slot = grid[cell];
            if (slot < 0 || (w->terrain[cell] == TERRAIN_WATER) != wet) {
                continue;
            }
            const Creature *o = &s->pool.items[slot];
            if (o == c || o == k || !o->alive || !creature_grown(o) ||
                creature_is_hunter(o)) {
                continue;
            }
            bool herd = genome_body_likeness(&c->genome, &o->genome) >= s->set.herd_alike ||
                        genome_kinship(&c->genome, &o->genome) >= s->set.herd_kin;
            if (herd && genome_kinship(&o->genome, &k->genome) < s->set.family_peace) {
                n++;
                size += creature_size(o, &s->set);
            }
        }
    }
    return size >= creature_size(k, &s->set) ? n : 0;
}

/* Notes c's death: a pair for each of its living young. y is the years block,
 * or NULL in the prelude. */
static void note_death(const Sim *s, const Creature *c, const LifeEvent *e, long t,
                       Pair *pairs, Years *y)
{
    int ks = find_id(s, e->other_id);
    Years none = {0};
    y = y != NULL ? y : &none; /* counted into nothing */
    y->deaths++;
    if (ks < 0) {
        return; /* killed in the same tick, or dead by then */
    }
    y->killer_lives++;
    const Creature *k = &s->pool.items[ks];
    bool chosen = k->current.kind == ACT_ATTACK || k->current.kind == ACT_BITE;
    y->hunting_kills += chosen && creature_is_hunter(k);
    long found = 0;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *o = &s->pool.items[i];
        bool by_mother = o->mother_slot >= 0 && o->mother == c->id;
        if (!o->alive || i == ks || (o->tally.flags & TALLY_FOUNDER) ||
            (!by_mother && o->tally.parents[0] != c->id && o->tally.parents[1] != c->id)) {
            continue;
        }
        found++;
        y->by_mother += by_mother;
        y->small += !creature_grown(o);
        if (genome_kinship(&o->genome, &k->genome) >= s->set.family_peace) {
            y->kin++;
            continue;
        }
        if (pairs[i].used && pairs[i].young == o->id) {
            y->holding++;
            continue;
        }
        bool hunter = creature_is_hunter(o);
        pairs[i] = (Pair){.used = true, .hunter = hunter, .young = o->id,
                          .same_kind = creature_kind(o) == creature_kind(k),
                          .killer = k->id, .killer_slot = ks, .since = t,
                          .last_chance = t - REST_TICKS};
        y->pairs[hunter]++;
        y->same_kind[hunter] += pairs[i].same_kind;
        y->at_24 += cells_between(&s->world, o, k) <= FAR_CELLS;
    }
    y->young += found;
    y->with_young += found > 0;
}

/* One tick of a pair whose two animals live. */
static void look(const Sim *s, Pair *p, const Creature *c, const Creature *k, long t,
                 Years *y)
{
    Years none = {0};
    y = y != NULL ? y : &none;
    if (!creature_grown(c)) {
        return;
    }
    int got = GOT_GROWN;
    bool rested = t - p->last_chance >= REST_TICKS;
    int cells = cells_between(&s->world, c, k);
    if (p->hunter) {
        float mine = creature_size(c, &s->set), theirs = creature_size(k, &s->set);
        int cell = world_idx(&s->world, k->x, k->y);
        bool open = k->up == 0 && world_ground_for(&s->world, cell, creature_sea_body(c),
                                                  creature_flyer(c));
        for (int m = 0; m < LIMITS; m++) {
            if (!p->met[m] && open && cells <= FAR_CELLS && mine >= LIMIT[m] * theirs) {
                p->met[m] = true;
                y->met[m]++;
            }
        }
        if (mine >= SIZE_SHARE * theirs) {
            got = GOT_SIZE;
            if (open && cells <= FAR_CELLS) {
                got = cells <= NEAR_CELLS ? GOT_NEAR : GOT_FAR;
                y->first_far += p->got < GOT_FAR;
                y->first_near += got == GOT_NEAR && p->got < GOT_NEAR;
                if (rested) {
                    y->chances++;
                    y->chances_near += got == GOT_NEAR;
                    y->chances_same += p->same_kind;
                    y->faster += creature_speed(c, &s->set) > creature_speed(k, &s->set);
                    p->last_chance = t;
                }
            }
        }
    } else if (cells <= MOB_CELLS && k->up == 0 && (rested || !p->mobbed) &&
               mob_round(s, c, k) >= MOB_MIN) {
        y->first_mob += !p->mobbed;
        p->mobbed = true;
        if (rested) {
            y->mobs++;
            y->mobs_same += p->same_kind;
            p->last_chance = t;
        }
    }
    p->got = got > p->got ? got : p->got;
}

static double share(double part, double whole)
{
    return whole > 0.0 ? 100.0 * part / whole : 0.0;
}

static void print_years(const char *name, const Years *y, double years)
{
    if (years <= 0.0) {
        return;
    }
    printf("YEARS %s %.1f (each number a year, unless a share)\n", name, years);
    printf("  DEATHS by_wounds %.1f killer_lives %.1f of_them_leaving_young %.1f (%.0f %%)\n",
           (double)y->deaths / years, (double)y->killer_lives / years,
           (double)y->with_young / years,
           share((double)y->with_young, (double)y->killer_lives));
    printf("  YOUNG left %.1f by_mother %.0f %% not_grown %.0f %% family_of_killer %.0f %% "
           "already_holding %.0f %%\n",
           (double)y->young / years, share((double)y->by_mother, (double)y->young),
           share((double)y->small, (double)y->young), share((double)y->kin, (double)y->young),
           share((double)y->holding, (double)y->young));
    long all = y->pairs[0] + y->pairs[1];
    printf("  GRUDGES %.1f hunters %.1f (same animal %.0f %%) plant_eaters %.1f (same animal "
           "%.0f %%) within_%d_at_the_death %.0f %%\n",
           (double)all / years, (double)y->pairs[1] / years,
           share((double)y->same_kind[1], (double)y->pairs[1]), (double)y->pairs[0] / years,
           share((double)y->same_kind[0], (double)y->pairs[0]), FAR_CELLS,
           share((double)y->at_24, (double)all));
    printf("  HUNTERS first_within_%d %.1f first_within_%d %.1f chances %.1f (within %d: %.0f %%, "
           "same animal %.0f %%, faster than the killer %.0f %%)\n",
           FAR_CELLS, (double)y->first_far / years, NEAR_CELLS, (double)y->first_near / years,
           (double)y->chances / years, NEAR_CELLS,
           share((double)y->chances_near, (double)y->chances),
           share((double)y->chances_same, (double)y->chances),
           share((double)y->faster, (double)y->chances));
    printf("  HUNTERS_BY_SIZE_LIMIT first_within_%d: none %.1f half %.1f 0.65 %.1f 0.8 %.1f\n",
           FAR_CELLS, (double)y->met[0] / years, (double)y->met[1] / years,
           (double)y->met[2] / years, (double)y->met[3] / years);
    printf("  HERDS holders_with_a_chance %.1f chances %.1f (same animal %.0f %%)\n",
           (double)y->first_mob / years, (double)y->mobs / years,
           share((double)y->mobs_same, (double)y->mobs));
    long end = y->ended[0] + y->ended[1];
    printf("  ENDED %.1f killer_died_first %.0f %% ticks_held hunters %.0f plant_eaters %.0f\n",
           (double)end / years,
           share((double)(y->killer_first[0] + y->killer_first[1]), (double)end),
           y->ended[1] > 0 ? y->held_ticks[1] / (double)y->ended[1] : 0.0,
           y->ended[0] > 0 ? y->held_ticks[0] / (double)y->ended[0] : 0.0);
    printf("  HUNTERS_GOT never_grown %ld never_big_enough %ld never_within_%d %ld within_%d %ld "
           "within_%d %ld\n",
           y->got[GOT_SMALL], y->got[GOT_GROWN], FAR_CELLS, y->got[GOT_SIZE], FAR_CELLS,
           y->got[GOT_FAR], NEAR_CELLS, y->got[GOT_NEAR]);
}

/* A pair is over: one of the two has died. */
static void end_pair(Pair *p, bool killer_first, long t, Years *y)
{
    p->used = false;
    if (y == NULL) {
        return;
    }
    y->ended[p->hunter]++;
    y->killer_first[p->hunter] += killer_first;
    y->held_ticks[p->hunter] += (double)(t - p->since);
    if (p->hunter) {
        y->got[p->got]++;
    }
}

/* After a tick: the pairs that ended, the ones that go on, the new ones.
 * alive and ids say who stood in each slot before it. */
static void count_tick(const Sim *s, long t, Pair *pairs, bool *alive, uint32_t *ids,
                       Years *y)
{
    int cap = s->pool.capacity;
    for (int i = 0; i < cap; i++) {
        Pair *p = &pairs[i];
        if (!p->used) {
            continue;
        }
        const Creature *c = &s->pool.items[i], *k = &s->pool.items[p->killer_slot];
        if (!c->alive || c->id != p->young) {
            end_pair(p, false, t, y);
        } else if (!k->alive || k->id != p->killer) {
            end_pair(p, true, t, y);
        } else {
            look(s, p, c, k, t, y);
        }
    }
    for (int i = 0; i < cap; i++) {
        const Creature *c = &s->pool.items[i];
        if (alive[i] && !c->alive && c->id == ids[i]) {
            const LifeEvent *e = wounds_event(c);
            if (e != NULL) {
                note_death(s, c, e, t, pairs, y);
            }
        }
    }
    for (int i = 0; i < cap; i++) {
        alive[i] = s->pool.items[i].alive;
        ids[i] = s->pool.items[i].id;
    }
}

int main(int argc, char **argv)
{
    long seed = 1, from = 12000, ticks = 13800, count = 1;
    const char *config = NULL;
    for (int i = 1; i < argc; i += 2) {
        bool more = i + 1 < argc;
        if (more && strcmp(argv[i], "--seed") == 0) {
            seed = strtol(argv[i + 1], NULL, 10);
        } else if (more && strcmp(argv[i], "--from") == 0) {
            from = strtol(argv[i + 1], NULL, 10);
        } else if (more && strcmp(argv[i], "--ticks") == 0) {
            ticks = strtol(argv[i + 1], NULL, 10);
        } else if (more && strcmp(argv[i], "--count") == 0) {
            count = strtol(argv[i + 1], NULL, 10);
        } else if (more && strcmp(argv[i], "--config") == 0) {
            config = argv[i + 1];
        } else {
            fprintf(stderr, "usage: grudge_report --seed N [--from T] [--ticks T] "
                            "[--count 0|1] [--config PATH]\n");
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
    size_t cap = (size_t)s.pool.capacity;
    Pair *pairs = calloc(cap, sizeof(*pairs));
    bool *alive = calloc(cap, sizeof(*alive));
    uint32_t *ids = calloc(cap, sizeof(*ids));
    Life *lives = calloc(cap, sizeof(*lives));
    if (pairs == NULL || alive == NULL || ids == NULL || lives == NULL) {
        fprintf(stderr, "out of memory\n");
        free(pairs);
        free(alive);
        free(ids);
        free(lives);
        sim_free(&s);
        return 1;
    }
    for (size_t i = 0; i < cap; i++) {
        alive[i] = s.pool.items[i].alive;
        ids[i] = s.pool.items[i].id;
    }
    /* The seen years up to FROM and the ticks after it, never overlapping. */
    long prelude = (long)PRELUDE_YEARS * set.ticks_per_year;
    Years early = {0}, late = {0};
    Rule rule = {0};
    long t = 0;
    while (t < ticks && !sim_is_over(&s)) {
        sim_step(&s);
        t++;
        if (count != 0) {
            count_tick(&s, t, pairs, alive, ids,
                       t > from ? &late : t > prelude ? &early : NULL);
            note_lives(&s, t, lives, pairs, &rule, t > from);
            if (t == from) {
                rule.herds = s.pool.grudge_herds;
                rule.driven = s.pool.grudge_driven_off;
                rule.avenged = s.pool.grudges_avenged;
                rule.taken = s.pool.grudges_taken;
            }
        }
    }
    printf("WORLD seed %ld ticks %ld alive %d\n", seed, t, s.pool.count);
    printf("CHECKSUM %016llx\n", (unsigned long long)sim_checksum(&s));
    if (count != 0) {
        double year = (double)set.ticks_per_year;
        double late_years = (double)(t - from) / year;
        print_years("before_from", &early, (double)((t < from ? t : from) - prelude) / year);
        print_years("after_from", &late, late_years);
        int walkers = 0, sea = 0, flyers = 0, hunters = 0, meat = 0;
        for (int i = 0; i < s.pool.capacity; i++) {
            const Creature *c = &s.pool.items[i];
            if (!c->alive) {
                continue;
            }
            int habitat = creature_habitat(c);
            walkers += habitat == HABITAT_LAND;
            sea += habitat == HABITAT_SEA;
            flyers += habitat == HABITAT_AIR;
            hunters += creature_is_hunter(c);
            meat += c->level >= LEVEL_MEAT;
        }
        printf("RULE taken %u herds %u driven_off %u cells_gained %.1f avenged %u\n",
               (unsigned)(s.pool.grudges_taken - rule.taken),
               (unsigned)(s.pool.grudge_herds - rule.herds),
               (unsigned)(s.pool.grudge_driven_off - rule.driven),
               rule.gains > 0 ? rule.gained / (double)rule.gains : 0.0,
               (unsigned)(s.pool.grudges_avenged - rule.avenged));
        printf("END walkers %d sea %d flyers %d hunters %d meat_eaters %d alive %d wound_deaths %ld "
               "hunting_kills %ld holders_dead %ld holders_age %.0f\n",
               walkers, sea, flyers, hunters, meat, s.pool.count, late.deaths,
               late.hunting_kills, rule.holders_dead,
               rule.holders_dead > 0 ? rule.holders_age / (double)rule.holders_dead : 0.0);
        if (late_years > 0.0) {
            printf("SUMMARY seed %ld years %.2f grudges %ld hunter_grudges %ld hunters_far %ld "
                   "hunters_near %ld hunter_chances %ld herd_holders %ld herd_chances %ld "
                   "alive %d\n",
                   seed, late_years, late.pairs[0] + late.pairs[1], late.pairs[1],
                   late.first_far, late.first_near, late.chances, late.first_mob, late.mobs,
                   s.pool.count);
        }
    }
    free(pairs);
    free(alive);
    free(ids);
    free(lives);
    sim_free(&s);
    return 0;
}
