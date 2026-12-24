/*
 * achieve_report: how often each achievement (achieve.h) would be earned, to
 * find those too rare to keep (the owner's decision, 2026-12-24). A headless
 * world, watched by many made-up players at once: looking changes nothing, so
 * they cannot get in each other's way. A measuring tool, built by "make
 * achieve", never part of the tests.
 *
 * Three kinds of player, PLAYERS_EACH of each:
 *   stays   follows an animal at random until it dies, then one of its young,
 *           its killer or, failing those, another at random;
 *   hunters the same, but at random it takes a grown hunter;
 *   stars   stars whomever it follows, and moves on after a season.
 * They follow the whole time, at every tick, and never skip. The follow help
 * (settings.h, follow_help) is not given: the world runs as if unwatched, so a
 * real player's animal lives a little longer than these.
 *
 * With --sandbox 1 the players also act, all in one world: a hard winter at
 * the start of every other year, and in the years between a trait given to an
 * animal one of them follows, or with --gifts N the same trait to N of theirs.
 *
 * Prints, for the years after the ancestors':
 *   EARNED kind id  players that earned it, of how many, within HOUR years (an
 *                   hour at the normal speed) and within all the years, and the
 *                   year half of the earners had it by;
 *   SUPPLY id       for what happens to one animal: how many animals it happens
 *                   to in a year, whoever is watched;
 *   NEWS id         for what happens in the world: how often, and the first year;
 *   KILLED          of the players' animals that died, those with a living
 *                   killer to follow; GIFTS and WINTERS with --sandbox 1;
 *   CHECKSUM        the world's fingerprint: the same with --players 0.
 *
 * Not measured, being the player's own doing: the star, the story opened after
 * a death, the comparison.
 *
 * Usage: achieve_report --seed N [--years Y] [--sandbox 0|1] [--players 0|1]
 *                       [--gifts N]
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "achieve.h"
#include "actions.h"
#include "creature.h"
#include "genome.h"
#include "grudge.h"
#include "lifepage.h" /* life_find_slot */
#include "notices.h"
#include "rng.h"
#include "settings.h"
#include "sim.h"
#include "watch.h" /* watch_killer */
#include "weather.h"

#define PRELUDE_YEARS 2 /* the default ancestors, not watched */
#define HOUR 12         /* years in an hour at 2 ticks a second */
enum { STAYS, HUNTERS, STARS, KINDS, PLAYERS_EACH = 40 };
static const char *const KIND_NAME[KINDS] = {"stays", "hunters", "stars"};

typedef struct {
    int kind;
    AchieveWatch watch;
    bool following;
    uint32_t followed;
    uint64_t followed_from;
    uint32_t starred[NOTICE_STARRED];
    int starred_count;
    long earned_at[ACHIEVE_COUNT]; /* ticks watched by then; -1 for never */
} Player;

static Player players[KINDS * PLAYERS_EACH];
static Rng dice; /* the players' own: the world's is never touched */

/* A living animal at random, or -1; only grown hunters when hunter. */
static int pick(const Sim *s, bool hunter)
{
    int found = -1, seen = 0;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive || (hunter && !(creature_is_hunter(c) && creature_grown(c)))) {
            continue;
        }
        /* Each of the n so far is kept with chance 1/n: an even choice in one
         * pass, without counting them first. */
        seen++;
        if (rng_next(&dice) % (uint64_t)seen == 0) {
            found = i;
        }
    }
    return found;
}

static long deaths, killed;

/* Whom the player follows once its animal is gone. */
static int next_of(const Sim *s, const Player *p)
{
    for (uint32_t back = 0; back < FALLS_KEPT && back < s->pool.falls_total; back++) {
        const FallNote *f = &s->pool.falls[(s->pool.falls_total - 1 - back) % FALLS_KEPT];
        if (f->body.id != p->followed) {
            continue;
        }
        deaths++;
        WatchKiller k = watch_killer(s, (DeathCause)f->cause, f->by);
        killed += k.present;
        uint64_t die = rng_next(&dice) % 3;
        if (die == 0 && k.present) {
            return watch_killer_slot(s, k);
        }
        if (die == 1) {
            WatchChildPage young = watch_children(s, p->followed, NULL, 1);
            if (young.count > 0) {
                return life_find_slot(s, young.children[0].id);
            }
        }
        break;
    }
    return pick(s, p->kind == HUNTERS);
}

static void player_turn(Player *p, const Sim *s, Notices *n, long watched)
{
    bool alive = p->following && life_find_slot(s, p->followed) >= 0;
    bool bored = p->kind == STARS && alive &&
                 s->tick - p->followed_from > (uint64_t)(s->set.ticks_per_year / 4);
    /* The window lets go of a dead animal a frame after the look: here the
     * look below still sees it followed on the tick it died. */
    AchieveView v = {.counts = true, .following = p->following, .followed = p->followed};
    memcpy(n->starred, p->starred, sizeof(p->starred));
    n->starred_count = p->starred_count;
    uint32_t got = achieve_look(&p->watch, s, n, &v);
    for (int k = 0; k < ACHIEVE_COUNT; k++) {
        if ((got & ACHIEVE_BIT(k)) && p->earned_at[k] < 0) {
            p->earned_at[k] = watched;
        }
    }
    if (alive && !bored) {
        return;
    }
    int slot = p->following && !alive ? next_of(s, p) : pick(s, p->kind == HUNTERS);
    p->following = slot >= 0;
    if (slot < 0) {
        return;
    }
    p->followed = s->pool.items[slot].id;
    p->followed_from = s->tick;
    if (p->kind == STARS) {
        if (p->starred_count == NOTICE_STARRED) {
            memmove(&p->starred[0], &p->starred[1], (NOTICE_STARRED - 1) * sizeof(p->starred[0]));
            p->starred_count--;
        }
        p->starred[p->starred_count++] = p->followed;
    }
}

/* ---- the supply: what happens to any animal ---- */

/* The bits already counted for the animal in each slot, and its last tally. */
typedef struct {
    uint32_t id;
    bool known, wounded;
    LifeTally last;
    uint32_t events, driven_at, bits;
} Seen;

static void supply_look(Seen *seen, const Creature *c, long count[ACHIEVE_COUNT])
{
    if (!seen->known || seen->id != c->id) {
        *seen = (Seen){.id = c->id, .known = true, .last = c->tally,
                       .events = c->events_noted, .driven_at = c->driven_at};
        return;
    }
    const LifeTally *a = &seen->last, *b = &c->tally;
    uint32_t got = 0;
    got |= b->children > a->children ? ACHIEVE_BIT(ACHIEVE_NEW_ARRIVAL) : 0;
    got |= a->kills == 0 && b->kills > 0 ? ACHIEVE_BIT(ACHIEVE_FIRST_HUNT) : 0;
    if (b->fights > a->fights) {
        got |= seen->wounded ? ACHIEVE_BIT(ACHIEVE_STILL_STANDING) : 0;
        seen->wounded = false;
    }
    seen->wounded = seen->wounded || b->heavy_wounds > a->heavy_wounds;
    for (uint32_t e = seen->events; e != c->events_noted; e++) {
        got |= c->events[e % CREATURE_EVENTS].kind == LIFE_SLEPT
                   ? ACHIEVE_BIT(ACHIEVE_LONG_SLEEP) : 0;
    }
    got |= b->moves >= ACHIEVE_MOVES ? ACHIEVE_BIT(ACHIEVE_WANDERER) : 0;
    uint8_t flags = (uint8_t)(b->flags & ~a->flags);
    got |= flags & TALLY_WAS_OLDEST ? ACHIEVE_BIT(ACHIEVE_ELDER) : 0;
    got |= flags & TALLY_GIANT ? ACHIEVE_BIT(ACHIEVE_GIANT) : 0;
    got |= b->dive_kills > a->dive_kills ? ACHIEVE_BIT(ACHIEVE_FROM_ABOVE) : 0;
    got |= b->sea_kills > a->sea_kills ? ACHIEVE_BIT(ACHIEVE_BELOW_THE_SURFACE) : 0;
    got |= c->driven_at != seen->driven_at ? ACHIEVE_BIT(ACHIEVE_HERD_REMEMBERS) : 0;
    for (int k = 0; k < ACHIEVE_COUNT; k++) {
        count[k] += (got & ~seen->bits & ACHIEVE_BIT(k)) != 0;
    }
    seen->bits |= got;
    seen->last = *b;
    seen->events = c->events_noted;
    seen->driven_at = c->driven_at;
}

static int by_size(const void *a, const void *b)
{
    long x = *(const long *)a, y = *(const long *)b;
    return (x > y) - (x < y);
}

static void print_players(long year)
{
    for (int kind = 0; kind < KINDS; kind++) {
        for (int k = 0; k < ACHIEVE_COUNT; k++) {
            long at[PLAYERS_EACH];
            int n = 0, hour = 0;
            for (int i = 0; i < PLAYERS_EACH; i++) {
                long t = players[kind * PLAYERS_EACH + i].earned_at[k];
                if (t >= 0) {
                    at[n++] = t;
                    hour += t <= HOUR * year;
                }
            }
            qsort(at, (size_t)n, sizeof(at[0]), by_size);
            printf("EARNED %-7s %-18s hour %d all %d of %d half_by %.1f\n", KIND_NAME[kind],
                   achieve_id(k), hour, n, PLAYERS_EACH,
                   n > 0 ? (double)at[n / 2] / (double)year : -1.0);
        }
    }
}

int main(int argc, char **argv)
{
    long seed = -1, years = 25, sandbox = 0, watching = 1, at_once = 1;
    for (int i = 1; i + 1 < argc; i += 2) {
        long v = strtol(argv[i + 1], NULL, 10);
        if (strcmp(argv[i], "--seed") == 0) {
            seed = v;
        } else if (strcmp(argv[i], "--years") == 0) {
            years = v;
        } else if (strcmp(argv[i], "--sandbox") == 0) {
            sandbox = v;
        } else if (strcmp(argv[i], "--players") == 0) {
            watching = v;
        } else if (strcmp(argv[i], "--gifts") == 0) {
            at_once = v;
        } else {
            seed = -1;
            break;
        }
    }
    if (seed < 0 || years < 1) {
        fprintf(stderr, "usage: achieve_report --seed N [--years Y] [--sandbox 0|1] "
                        "[--players 0|1] [--gifts N]\n");
        return 2;
    }
    Settings set = settings_default();
    static Sim s; /* static: a Sim is large for the stack */
    static Notices n;
    if (!sim_init(&s, &set, (uint64_t)seed, 256, 144)) {
        fprintf(stderr, "achieve_report: could not build the world\n");
        return 1;
    }
    Seen *seen = calloc((size_t)s.pool.capacity, sizeof(*seen));
    if (seen == NULL) {
        return 1;
    }
    long year = set.ticks_per_year;
    for (long t = 0; t < PRELUDE_YEARS * year; t++) {
        sim_step(&s);
    }
    rng_seed(&dice, (uint64_t)seed * 1000003u + 7u);
    for (int i = 0; i < KINDS * PLAYERS_EACH; i++) {
        players[i].kind = i / PLAYERS_EACH;
        for (int k = 0; k < ACHIEVE_COUNT; k++) {
            players[i].earned_at[k] = -1;
        }
    }
    long supply[ACHIEVE_COUNT] = {0}, news[NOTICE_SPREAD + 1] = {0};
    double first[NOTICE_SPREAD + 1];
    for (int k = 0; k <= NOTICE_SPREAD; k++) {
        first[k] = -1.0;
    }
    notices_reset(&n);
    notices_check(&n, &s);
    long gifts = 0, winters = 0;
    for (long t = 1; t <= years * year && !sim_is_over(&s); t++) {
        if (sandbox && t % (2 * year) == 1) {
            winters += actions_weather(&s, WEATHER_HARD_WINTER);
        } else if (sandbox && t % (2 * year) == year + 1) {
            /* Next to one another in the list, so not the same player twice. */
            uint64_t from = rng_next(&dice) % PLAYERS_EACH;
            int gene = ACTIONS_GIVABLE[t / (2 * year) % ACTIONS_GIVABLE_COUNT];
            for (long g = 0; g < at_once; g++) {
                const Player *p = &players[(from + (uint64_t)g) % PLAYERS_EACH];
                gifts += p->following && actions_give_trait(&s, p->followed, gene, 0.8f);
            }
        }
        sim_step(&s);
        uint32_t before = n.total;
        notices_check(&n, &s);
        for (uint32_t back = 0; back < n.total - before; back++) {
            const Notice *x = notices_get(&n, back);
            if (x != NULL) {
                news[x->what]++;
                first[x->what] = first[x->what] < 0.0 ? (double)t / (double)year
                                                      : first[x->what];
            }
        }
        for (int i = 0; i < s.pool.capacity; i++) {
            if (s.pool.items[i].alive) {
                supply_look(&seen[i], &s.pool.items[i], supply);
            }
        }
        for (int i = 0; watching && i < KINDS * PLAYERS_EACH; i++) {
            player_turn(&players[i], &s, &n, t);
        }
    }
    printf("WORLD seed %ld years %ld alive %d sandbox %ld\n", seed, years, s.pool.count,
           sandbox);
    if (watching) {
        print_players(year);
    }
    for (int k = ACHIEVE_NEW_ARRIVAL; k <= ACHIEVE_BELOW_THE_SURFACE; k++) {
        if (k != ACHIEVE_OTHER_SIDE) {
            printf("SUPPLY %-18s a_year %.1f\n", achieve_id(k),
                   (double)supply[k] / (double)years);
        }
    }
    static const struct { int what, achievement; } NEWS[] = {
        {NOTICE_KIND, ACHIEVE_SOMETHING_NEW}, {NOTICE_CROSSED, ACHIEVE_LEAVING_THE_LAND},
        {NOTICE_TACTIC, ACHIEVE_WORKED_IT_OUT}, {NOTICE_SPREAD, ACHIEVE_GIFT_THAT_LASTS},
    };
    for (int i = 0; i < 4; i++) {
        printf("NEWS   %-18s times %ld first_year %.1f\n", achieve_id(NEWS[i].achievement),
               news[NEWS[i].what], first[NEWS[i].what]);
    }
    printf("KILLED deaths %ld with_killer %ld\n", deaths, killed);
    printf("GIFTS given %ld WINTERS %ld\n", gifts, winters);
    printf("CHECKSUM 0x%016" PRIx64 "\n", sim_checksum(&s));
    free(seen);
    sim_free(&s);
    return 0;
}
