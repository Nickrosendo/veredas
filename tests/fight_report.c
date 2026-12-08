/*
 * fight_report: how long fights last and how they end, for the longer fights
 * plan (section 4's bars). A measuring tool, built by "make fight", never part
 * of "make test". It only reads the Sim between steps, so it measures the
 * rules before the fight state and after them alike: copy it into an older
 * tree and build it there to measure that.
 *
 * Usage: fight_report --seed N [--from TICK] [--ticks TICK] [--config PATH]
 *   Runs to --ticks (default 20,000), measuring from --from (default 5,000).
 *
 * A fight, as this tool sees it, is told from the target's side: it opens at
 * a landed hit on an animal not already in one, and it ends with the target
 * dead by wounds, or escaped (ESCAPE_TICKS alive with no hit), or another way
 * (starved, or its slot taken before the tool could read it). A hit after an
 * escape opens a new fight. Hits are read from the ring each animal keeps
 * (Creature.recent_hits), deaths from its life story's last event.
 *
 * Prints, one line each:
 *   FIGHT    the bars: one_hit_share, median_ticks_equal, escape_share,
 *            underdog_share, wound_deaths_land, walkers at the end, then
 *            escape_share_two (escapes among fights of two landed hits or
 *            more, the bar since Nicolas's decision of 2026-12-04) and
 *            hunting_kills (meat-eaters' chosen kills, the bar that replaced
 *            walkers' wound deaths the same day)
 *   HITS     deaths by wounds by hits in the last 20 ticks of life
 *   KILLERS  who dealt the deadly hit: a meat-eater hunting (a strike it chose,
 *            ground or dive), the territorial drive (a reflex, by anyone), or a
 *            plant-eater's chosen fight; for all wound deaths and for adults
 *   ADULTS   adult deaths, their mean age, the share from wounds
 *   AFRAID   the share of plant-eaters' ticks spent afraid (Creature.danger)
 *   STOP     the plan's stop rule: fewer than 5 meat-eaters for 1,000 ticks
 *            in a row after tick 5,000 fails the run
 *   WARN     (rules 14 on) warnings the territorial drive gave
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chronicle.h"
#include "creature.h"
#include "settings.h"
#include "sim.h"

#define ESCAPE_TICKS 10
#define LAST_TICKS 20  /* hits counted over the victim's last 20 ticks */
#define EQUAL_RATIO 1.25f
#define STOP_FROM 5000
#define STOP_FEW 5
#define STOP_LONG 1000
#define LENGTHS_MAX 200000

/* The tool's own record of a slot, as it was at the end of the last tick. */
typedef struct {
    bool alive;
    uint32_t id;
    uint32_t hits;   /* hits_taken */
    uint32_t age;
    bool in_fight;
    uint32_t start;  /* tick of the fight's first hit */
    uint32_t last;   /* tick of its latest hit */
    uint32_t fight_hits; /* landed hits in this fight so far */
    float health;    /* health as a share of its most, at the end of the tick */
    bool starving;   /* energy at 0 at the end of the tick */
} Track;

enum { KILL_HUNT, KILL_DRIVE, KILL_PLANT, KILL_UNKNOWN, KILL_KINDS };
static const char *const KILL_NAMES[KILL_KINDS] = {"hunting", "territory",
                                                   "plant_eater_fight", "unknown"};

static int lengths[LENGTHS_MAX];
static int n_lengths;

static int compare_ints(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static double share(long part, long whole)
{
    return whole > 0 ? (double)part / (double)whole : 0.0;
}

/* The slot holding the living animal with this id, or -1. */
static int find_id(const Sim *s, uint32_t id)
{
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive && s->pool.items[i].id == id) {
            return i;
        }
    }
    return -1;
}

/* Its life story's last event, if that is its death. */
static const LifeEvent *death_event(const Creature *c)
{
    if (c->events_noted == 0) {
        return NULL;
    }
    const LifeEvent *e = &c->events[(c->events_noted - 1) % CREATURE_EVENTS];
    return e->kind == LIFE_DIED ? e : NULL;
}

int main(int argc, char **argv)
{
    long seed = 1, from = 5000, ticks = 20000;
    const char *config = NULL;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--seed") == 0) {
            seed = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--from") == 0) {
            from = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--ticks") == 0) {
            ticks = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--config") == 0) {
            config = argv[i + 1];
        }
    }
    Settings set = settings_default();
    char err[256];
    if (config != NULL && !settings_load(&set, config, err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    static Sim s;
    if (!sim_init(&s, &set, (uint64_t)seed, 256, 144)) {
        fprintf(stderr, "could not make the world\n");
        return 1;
    }
    int cap = s.pool.capacity;
    Track *tr = calloc((size_t)cap, sizeof(*tr));
    if (tr == NULL) {
        return 1;
    }
    long by_hits[5] = {0}; /* 1, 2, 3-4, 5+, and 0 (none read) */
    long wound_deaths = 0, one_hit = 0, escapes = 0, ended_other = 0;
    long escapes_two = 0, deaths_two = 0, warnings = 0;
    long deadly_known = 0, underdog = 0;
    /* The deaths by one hit, taken apart (2026-12-08): who struck, how hurt
     * the victim was the tick before, whether it was young or starving, and
     * whether the killer was twice its size or more, or struck from the air. */
    long oh_kind[KILL_KINDS] = {0}, oh_health[3] = {0};
    long oh_young = 0, oh_starving = 0, oh_big = 0, oh_air = 0;
    long killers[KILL_KINDS] = {0}, adult_killers[KILL_KINDS] = {0};
    long adult_deaths = 0, adult_wounds = 0, unread = 0;
    double adult_age = 0.0;
    long eater_ticks = 0, afraid = 0;
    long few_run = 0, few_longest = 0, meat_min = -1;
    uint32_t land_wounds_at = 0;
    for (long t = 0; t < ticks && !sim_is_over(&s); t++) {
        bool measuring = t >= from;
        if (t == from) {
            land_wounds_at = s.pool.land_wound_deaths;
        }
        sim_step(&s);
        uint32_t now = (uint32_t)(s.tick - 1); /* the tick the step ran */
        long meat = 0;
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            Track *k = &tr[i];
            bool same = k->alive && c->id == k->id;
            if (k->alive && !same) {
                /* Died, and the slot taken again before it could be read. */
                if (measuring) {
                    unread++;
                    ended_other += k->in_fight;
                }
                k->alive = false;
            }
            if (same && measuring) {
                /* New hits since the last tick, oldest first. */
                uint32_t fresh = c->hits_taken - k->hits;
                if (fresh > HITS_KEPT) {
                    fresh = HITS_KEPT;
                }
                for (uint32_t h = fresh; h > 0; h--) {
                    const Hit *hit = &c->recent_hits[(c->hits_taken - h) % HITS_KEPT];
                    if (!k->in_fight) {
                        k->in_fight = true;
                        k->start = hit->tick;
                        k->fight_hits = 0;
                    }
                    k->last = hit->tick;
                    k->fight_hits++;
                }
            }
            if (same && !c->alive) {
                const LifeEvent *e = death_event(c);
                int cause = e != NULL ? (int)e->value : -1;
                bool adult = k->age >= (uint32_t)s.set.mate_age;
                if (measuring && adult) {
                    adult_deaths++;
                    adult_age += (double)k->age;
                    adult_wounds += cause == DEATH_WOUNDS;
                }
                if (measuring && cause == DEATH_WOUNDS) {
                    wound_deaths++;
                    uint32_t end = c->hits_taken > 0
                        ? c->recent_hits[(c->hits_taken - 1) % HITS_KEPT].tick : now;
                    int n = 0;
                    uint32_t kept = c->hits_taken < HITS_KEPT ? c->hits_taken : HITS_KEPT;
                    for (uint32_t h = 0; h < kept; h++) {
                        n += end - c->recent_hits[h].tick < LAST_TICKS;
                    }
                    by_hits[n == 0 ? 4 : n == 1 ? 0 : n == 2 ? 1 : n <= 4 ? 2 : 3]++;
                    one_hit += n == 1;
                    deaths_two += k->in_fight && k->fight_hits >= 2;
                    /* The killer: the last hitter, still in its slot this tick. */
                    int ks = e->other_id != 0 ? find_id(&s, e->other_id) : -1;
                    int kind = KILL_UNKNOWN;
                    if (ks >= 0) {
                        const Creature *killer = &s.pool.items[ks];
                        uint8_t did = killer->current.kind;
                        bool chosen = did == ACT_ATTACK || did == ACT_BITE;
                        if (!chosen) {
                            kind = KILL_DRIVE;
                        } else {
                            kind = creature_is_hunter(killer) ? KILL_HUNT : KILL_PLANT;
                        }
                        float a = creature_size(killer, &s.set);
                        float v = creature_size(c, &s.set);
                        if (n == 1) {
                            oh_big += a >= 2.0f * v;
                            oh_air += killer->up > 0;
                        }
                        deadly_known++;
                        underdog += a < v;
                        float big = a > v ? a : v, small = a > v ? v : a;
                        if (k->in_fight && big <= EQUAL_RATIO * small &&
                            n_lengths < LENGTHS_MAX) {
                            lengths[n_lengths++] = (int)(end - k->start) + 1;
                        }
                    }
                    killers[kind]++;
                    if (n == 1) {
                        oh_kind[kind]++;
                        oh_health[k->health >= 0.9f ? 0 : k->health >= 0.5f ? 1 : 2]++;
                        oh_young += !adult;
                        oh_starving += k->starving;
                    }
                    if (adult) {
                        adult_killers[kind]++;
                    }
                } else if (measuring) {
                    ended_other += k->in_fight;
                }
                k->in_fight = false;
                k->alive = false;
                continue;
            }
            if (c->alive) {
                if (!same) {
                    *k = (Track){.alive = true, .id = c->id};
                }
                if (measuring && k->in_fight && now - k->last >= ESCAPE_TICKS) {
                    escapes++;
                    escapes_two += k->fight_hits >= 2;
                    k->in_fight = false;
                }
                k->hits = c->hits_taken;
                k->age = c->age;
                k->health = c->health / creature_max_health(c, &s.set);
                k->starving = c->energy <= 0.0f;
                meat += c->level >= LEVEL_MEAT;
#if VEREDAS_RULES >= 14
                /* A warning given this very tick. */
                warnings += measuring && c->warn_slot >= 0 && c->warn_at == now;
#endif
                if (measuring && !creature_is_hunter(c)) {
                    eater_ticks++;
                    afraid += c->danger > 0.0f;
                }
            }
        }
        if (t >= STOP_FROM) {
            few_run = meat < STOP_FEW ? few_run + 1 : 0;
            if (few_run > few_longest) {
                few_longest = few_run;
            }
            if (meat_min < 0 || meat < meat_min) {
                meat_min = meat;
            }
        }
    }
    int walkers = 0;
    for (int i = 0; i < cap; i++) {
        const Creature *c = &s.pool.items[i];
        walkers += c->alive && creature_habitat(c) == HABITAT_LAND;
    }
    qsort(lengths, (size_t)n_lengths, sizeof(int), compare_ints);
    double median = n_lengths == 0 ? 0.0
        : n_lengths % 2 ? lengths[n_lengths / 2]
                        : 0.5 * (lengths[n_lengths / 2 - 1] + lengths[n_lengths / 2]);
    printf("RULES %d seed %ld ticks %ld to %llu\n", VEREDAS_RULES, seed, from,
           (unsigned long long)s.tick);
    printf("FIGHT seed %ld one_hit_share %.3f median_ticks_equal %.1f escape_share %.3f "
           "underdog_share %.3f wound_deaths_land %u walkers %d escape_share_two %.3f "
           "hunting_kills %ld\n",
           seed, share(one_hit, wound_deaths), median,
           share(escapes, escapes + wound_deaths), share(underdog, deadly_known),
           s.pool.land_wound_deaths - land_wounds_at, walkers,
           share(escapes_two, escapes_two + deaths_two), killers[KILL_HUNT]);
    printf("HITS wound_deaths %ld one %.3f two %.3f three_four %.3f five_up %.3f none_read %ld "
           "equal_fights %d escapes %ld ended_other %ld unread_deaths %ld\n",
           wound_deaths, share(by_hits[0], wound_deaths), share(by_hits[1], wound_deaths),
           share(by_hits[2], wound_deaths), share(by_hits[3], wound_deaths), by_hits[4],
           n_lengths, escapes, ended_other, unread);
    printf("ONEHIT deaths %ld hunting %ld territory %ld plant %ld unknown %ld | "
           "health before: 90%%+ %ld 50-90%% %ld under 50%% %ld | young %ld starving %ld "
           "killer twice its size %ld from the air %ld\n",
           one_hit, oh_kind[KILL_HUNT], oh_kind[KILL_DRIVE], oh_kind[KILL_PLANT],
           oh_kind[KILL_UNKNOWN], oh_health[0], oh_health[1], oh_health[2], oh_young,
           oh_starving, oh_big, oh_air);
    printf("KILLERS all");
    for (int k = 0; k < KILL_KINDS; k++) {
        printf(" %s %ld (%.1f %%)", KILL_NAMES[k], killers[k],
               100.0 * share(killers[k], wound_deaths));
    }
    printf(" | adults");
    for (int k = 0; k < KILL_KINDS; k++) {
        printf(" %s %ld (%.1f %%)", KILL_NAMES[k], adult_killers[k],
               100.0 * share(adult_killers[k], adult_wounds));
    }
    printf("\n");
    printf("ADULTS deaths %ld mean_age %.0f wound_share %.3f\n", adult_deaths,
           adult_deaths > 0 ? adult_age / (double)adult_deaths : 0.0,
           share(adult_wounds, adult_deaths));
    printf("AFRAID plant_eaters %.2f %%\n", 100.0 * share(afraid, eater_ticks));
    printf("WARN warnings %ld\n", warnings);
    printf("STOP %s meat_eaters_min %ld longest_few_run %ld\n",
           few_longest >= STOP_LONG ? "failed" : "ok", meat_min, few_longest);
    free(tr);
    sim_free(&s);
    return 0;
}
