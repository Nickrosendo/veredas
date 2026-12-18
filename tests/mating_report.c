/*
 * mating_report: who has young with whom, for the same-species mating plan
 * (2026-12-18). "The same species" is the same drawn animal (Nicolas,
 * 2026-12-18): the animal the window draws, from the family name and the
 * body's role (species_pick, gfx/species.h). Runs a world headless, with no
 * prelude, and for every birth compares the two parents (found by id after the
 * tick): drawn as the same animal, or not; if not, whether they are close kin
 * (genome_kinship at KIN_PASS or more, the kin pass the plan lets through
 * always) or strangers (the pairs the rule would refuse). It also notes a
 * young drawn as neither parent, a young whose role is neither parent's, and
 * same-animal pairs of different families (the family-name hash gave both
 * families the same animal). Each young is followed to its death or the run's
 * end, for its own children. A measuring tool, built by "make mating", never
 * part of the tests; it changes nothing in the simulation.
 *
 * Prints a YEAR line once a year, the totals, and one SUMMARY line that
 * tests/mating_verdict.sh reads: births in the seen years (3 to the end, after
 * the default 2-year prelude) by kind of pair, and the world at the end.
 *
 * Usage: mating_report --seed N [--ticks T] [--config PATH]
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "creature.h"
#include "genome.h"
#include "gfx/species.h"
#include "settings.h"
#include "sim.h"

/* The plan's kin pass: parents this related may always have young. */
#define KIN_PASS 0.5f
/* The first year the player sees: the default prelude is 2 years. */
#define FIRST_SEEN_YEAR 3

/* The kinds of pair, one per birth. */
enum { PAIR_SAME, PAIR_KIN, PAIR_STRANGER, PAIR_KINDS };
static const char *PAIR_NAME[PAIR_KINDS] = {"same_animal", "kin_pass", "stranger_cross"};

/* What the report remembers of a pool slot between ticks. */
typedef struct {
    bool alive;
    uint32_t id;
    bool tracked;  /* born in the run, with both parents found */
    int8_t pair;   /* a PAIR_ value */
    bool neither;  /* drawn as neither parent */
    uint32_t age, kids; /* last seen */
} Slot;

/* Young of one kind of pair, followed through their lives. */
typedef struct {
    long born, dead, dead_kids, alive_end, alive_kids;
    double dead_age;
} Fate;

/* The animal the window draws c as, and its role through *role. */
static int drawn(const Creature *c, const Settings *s, int *role)
{
    BodyTraits t = species_traits(&c->genome);
    BodyTraits r = species_round(&t);
    *role = species_role(&r);
    return species_pick(c->lineage, *role, creature_size(c, s));
}

/* Counts per year (and for the seen years together). */
typedef struct {
    long births, pair[PAIR_KINDS], same_animal_other_family, neither, new_role;
    long habitat_cross;
    /* Strangers by the rule's own reading (creature_kind, kind.h: the animal
     * before any size swap) rather than as drawn: the births the rule, once
     * whole, would refuse. Added with the rule (slice 2); the baseline has
     * no such field. */
    long rule_cross;
} Counts;

static void add_counts(Counts *into, const Counts *c)
{
    into->births += c->births;
    for (int k = 0; k < PAIR_KINDS; k++) {
        into->pair[k] += c->pair[k];
    }
    into->same_animal_other_family += c->same_animal_other_family;
    into->neither += c->neither;
    into->new_role += c->new_role;
    into->habitat_cross += c->habitat_cross;
    into->rule_cross += c->rule_cross;
}

static void end_life(Fate *f, const Slot *sl)
{
    f->dead++;
    f->dead_kids += sl->kids;
    f->dead_age += sl->age;
}

static void print_fate(const char *name, const Fate *f, int year_ticks)
{
    double dead = f->dead > 0 ? (double)f->dead : 1.0;
    printf("FATE %s born %ld dead %ld children_each %.2f years_at_death %.2f "
           "alive_end %ld\n",
           name, f->born, f->dead, (double)f->dead_kids / dead,
           f->dead_age / dead / (double)year_ticks, f->alive_end);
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
            fprintf(stderr, "usage: mating_report --seed N [--ticks T] [--config PATH]\n");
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
        sim_free(&s);
        return 1;
    }
    int founders = 0;
    for (int i = 0; i < cap; i++) {
        const Creature *c = &s.pool.items[i];
        if (c->alive) {
            founders++;
            sl[i] = (Slot){.alive = true, .id = c->id};
        }
    }
    printf("FOUNDERS seed %ld animals %d\n", seed, founders);
    int year_ticks = set.ticks_per_year;
    Counts year = {0}, all = {0}, seen = {0};
    Fate fate[PAIR_KINDS] = {{0}}, fate_neither = {0};
    int end_alive = 0, end_hab[3] = {0}, end_kinds = 0, end_lines = 0;
    for (long t = 1; t <= ticks && !sim_is_over(&s); t++) {
        sim_step(&s);
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            bool same = sl[i].alive && c->id == sl[i].id;
            if (same && c->alive && sl[i].tracked) {
                sl[i].age = c->age;
                sl[i].kids = c->tally.children;
            }
            if (sl[i].alive && (!same || !c->alive)) {
                if (sl[i].tracked) {
                    end_life(&fate[sl[i].pair], &sl[i]);
                    if (sl[i].neither) {
                        end_life(&fate_neither, &sl[i]);
                    }
                }
                sl[i].alive = false;
            }
            if (!c->alive || sl[i].alive) {
                continue;
            }
            sl[i] = (Slot){.alive = true, .id = c->id};
            if (c->tally.flags & TALLY_FOUNDER) {
                continue;
            }
            /* Both parents had the child this tick, so both are alive now;
             * a slot freed and taken again in one tick is the only way to
             * miss one, and it is skipped. */
            const Creature *pa = NULL, *pb = NULL;
            for (int k = 0; k < cap && (pa == NULL || pb == NULL); k++) {
                const Creature *o = &s.pool.items[k];
                if (!o->alive) {
                    continue;
                }
                if (o->id == c->tally.parents[0]) {
                    pa = o;
                } else if (o->id == c->tally.parents[1]) {
                    pb = o;
                }
            }
            if (pa == NULL || pb == NULL) {
                continue;
            }
            int ra, rb, rc;
            int da = drawn(pa, &set, &ra), db = drawn(pb, &set, &rb);
            int dc = drawn(c, &set, &rc);
            float kin = genome_kinship(&pa->genome, &pb->genome);
            int pair = da == db ? PAIR_SAME : kin >= KIN_PASS ? PAIR_KIN : PAIR_STRANGER;
            bool neither = dc != da && dc != db;
            sl[i].tracked = true;
            sl[i].pair = (int8_t)pair;
            sl[i].neither = neither;
            fate[pair].born++;
            fate_neither.born += neither;
            year.births++;
            year.pair[pair]++;
            year.same_animal_other_family += pair == PAIR_SAME && pa->lineage != pb->lineage;
            year.neither += neither;
            year.new_role += rc != ra && rc != rb;
            year.habitat_cross += creature_habitat(pa) != creature_habitat(pb);
            year.rule_cross += creature_kind(pa) != creature_kind(pb) && kin < KIN_PASS;
        }
        if (t % year_ticks != 0 && t != ticks) {
            continue;
        }
        /* The world now: animals by habitat, drawn animals on show, and
         * animals of a line that took to the sea or the air by itself. */
        int alive = 0, hab[3] = {0}, lines = 0, shown[SPECIES_COUNT] = {0};
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            if (!c->alive) {
                continue;
            }
            int role;
            alive++;
            hab[creature_habitat(c)]++;
            lines += c->sea_line || c->air_line;
            shown[drawn(c, &set, &role)] = 1;
        }
        int kinds = 0;
        for (int k = 0; k < SPECIES_COUNT; k++) {
            kinds += shown[k];
        }
        end_alive = alive;
        end_hab[0] = hab[0];
        end_hab[1] = hab[1];
        end_hab[2] = hab[2];
        end_kinds = kinds;
        end_lines = lines;
        if (t % year_ticks != 0) {
            continue; /* a run that does not end on a year: the end only */
        }
        long y = t / year_ticks;
        printf("YEAR %ld walkers %d sea %d flyers %d alive %d drawn_animals %d "
               "line_animals %d births %ld same_animal %ld kin_pass %ld "
               "stranger_cross %ld same_animal_other_family %ld neither_parent %ld "
               "new_role %ld habitat_cross %ld rule_cross %ld\n",
               y, hab[0], hab[1], hab[2], alive, kinds, lines, year.births,
               year.pair[PAIR_SAME], year.pair[PAIR_KIN], year.pair[PAIR_STRANGER],
               year.same_animal_other_family, year.neither, year.new_role,
               year.habitat_cross, year.rule_cross);
        add_counts(&all, &year);
        if (y >= FIRST_SEEN_YEAR) {
            add_counts(&seen, &year);
        }
        year = (Counts){0};
    }
    for (int i = 0; i < cap; i++) {
        const Creature *c = &s.pool.items[i];
        if (c->alive && sl[i].tracked && c->id == sl[i].id) {
            fate[sl[i].pair].alive_end++;
            fate_neither.alive_end += sl[i].neither;
        }
    }
    for (int k = 0; k < PAIR_KINDS; k++) {
        print_fate(PAIR_NAME[k], &fate[k], year_ticks);
    }
    print_fate("neither_parent", &fate_neither, year_ticks);
    printf("TOTAL births %ld same_animal %ld kin_pass %ld stranger_cross %ld "
           "same_animal_other_family %ld neither_parent %ld new_role %ld "
           "habitat_cross %ld\n",
           all.births, all.pair[PAIR_SAME], all.pair[PAIR_KIN], all.pair[PAIR_STRANGER],
           all.same_animal_other_family, all.neither, all.new_role, all.habitat_cross);
    /* One line, in a fixed order, for the verdict script. */
    printf("SUMMARY seed %ld seen_births %ld same_animal %ld kin_pass %ld "
           "stranger_cross %ld neither_parent %ld alive %d walkers %d sea %d "
           "flyers %d drawn_animals %d line_animals %d rule_cross %ld\n",
           seed, seen.births, seen.pair[PAIR_SAME], seen.pair[PAIR_KIN],
           seen.pair[PAIR_STRANGER], seen.neither, end_alive, end_hab[0], end_hab[1],
           end_hab[2], end_kinds, end_lines, seen.rule_cross);
    free(sl);
    sim_free(&s);
    return 0;
}
