/*
 * alarm_report: how the animals around an attack behave, for the notice and
 * run design's targets. A measuring tool, built by "make alarm", never part of
 * "make test". It builds on rules 12 (a373643, before noticing) and on rules 13
 * alike, so the same measure can be taken on both: copy this file into the
 * older tree and build it there.
 *
 * Usage: alarm_report --seed N --from TICK --watch TICKS
 *
 * It finds each landed hit of a tick from the hits the creatures keep, then:
 *
 * WITNESS: the animals it would be fair to expect to be scared, worked out by
 *   this tool alone and so alike on both rules: awake plant-eaters on the same
 *   ground as the attack, not struck themselves and not the attacker's
 *   relatives, that pass a draw of this tool's own against how clearly they see
 *   it (view_clarity, at their own sight, a share of it behind) or hear it. Of
 *   those alive 12 ticks later: how many are farther from the place.
 * SCARED (rules 13 only): the same for the awake plant-eaters that were really
 *   scared that tick (Creature.danger rose, and not by a call: it fears a place
 *   hit this very tick), all of them, then those scared by half or more.
 * FLEE (rules 13 only): the share of plant-eaters' ticks, awake or not, spent afraid, and
 *   shown as fleeing.
 * NOTICE (rules 13 only): of the awake on the attack's own ground, the share
 *   scared, by distance and by sight gene (below and above a half).
 * ALIVE: at the watch's end, walkers, hunters by genes (land, sea, air), and
 *   kills struck from the air in the watch.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "settings.h"
#include "sim.h"

#if VEREDAS_RULES >= 13
#define NOTICING 1
#else
#define NOTICING 0
#endif

#define LATER 12
/* The fading the WITNESS draw uses: the settings rules 13 starts with, written
 * out because rules 12 has none. */
#define BEHIND 0.15f
#define HIT_LOUD 2.0f
#define KILL_LOUD 4.0f
#define ROWS 16 /* distances told apart: 1 to ROWS - 1 cells */

/* Someone to look at again LATER ticks on. */
typedef struct {
    int slot;
    uint32_t id;
    int x, y;      /* the place of the attack */
    float was;     /* how far from it */
    uint64_t due;
    int kind;      /* a KIND_ value */
} Watched;

enum { KIND_WITNESS, KIND_SCARED, KIND_MUCH, KIND_COUNT };

#define WATCHED_MAX 200000
static Watched watched[WATCHED_MAX];
static int n_watched;
static long farther[KIND_COUNT], alive_later[KIND_COUNT], total[KIND_COUNT];
static double gained[KIND_COUNT];

static int gap(int a, int b, int n)
{
    int d = abs(b - a) % n;
    return d > n - d ? n - d : d;
}

static int signed_gap(int a, int b, int n)
{
    int d = b - a;
    if (d > n / 2) {
        d -= n;
    } else if (d < -n / 2) {
        d += n;
    }
    return d;
}

static float distance(const World *w, int ax, int ay, int bx, int by)
{
    int dx = gap(ax, bx, w->w), dy = gap(ay, by, w->h);
    return sqrtf((float)(dx * dx + dy * dy));
}

static void watch(int slot, uint32_t id, int x, int y, float was, uint64_t due,
                  int kind)
{
    if (n_watched < WATCHED_MAX) {
        watched[n_watched++] = (Watched){slot, id, x, y, was, due, kind};
        total[kind]++;
    }
}

/* Those due now: where they are. The rest move up in the array. */
static void look_again(const Sim *s)
{
    int kept = 0;
    for (int k = 0; k < n_watched; k++) {
        const Watched *o = &watched[k];
        if (o->due > s->tick) {
            watched[kept++] = *o;
            continue;
        }
        const Creature *c = &s->pool.items[o->slot];
        if (!c->alive || c->id != o->id) {
            continue; /* dead by now */
        }
        float now = distance(&s->world, c->x, c->y, o->x, o->y);
        alive_later[o->kind]++;
        farther[o->kind] += now > o->was;
        gained[o->kind] += (double)(now - o->was);
    }
    n_watched = kept;
}

/* What each creature was before the tick. */
typedef struct {
    uint32_t id, hits;
    int x, y;
    uint8_t heading, up;
    bool alive, asleep;
    float sight; /* creature_view_sight */
#if NOTICING
    float danger;
#endif
} Before;

/* One landed hit of the tick just done. */
typedef struct {
    int x, y;
    int by;        /* the attacker's slot, -1 unknown */
    int target;
    bool killed, sky, sea;
} Blow;

int main(int argc, char **argv)
{
    long seed = 1, from = 6000, length = 3000;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--seed") == 0) {
            seed = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--from") == 0) {
            from = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--watch") == 0) {
            length = strtol(argv[i + 1], NULL, 10);
        }
    }
    static Sim s;
    Settings set = settings_default();
    if (!sim_init(&s, &set, (uint64_t)seed, 256, 144)) {
        fprintf(stderr, "could not make the world\n");
        return 1;
    }
    for (long t = 0; t < from && !sim_is_over(&s); t++) {
        sim_step(&s);
    }
    int cap = s.pool.capacity;
    Before *was = calloc((size_t)cap, sizeof(*was));
    Blow *blows = calloc((size_t)cap, sizeof(*blows));
    if (was == NULL || blows == NULL) {
        return 1;
    }
    Rng draws; /* the tool's own: the world's is not touched */
    rng_seed(&draws, 12345);
    long n_blows = 0, kills = 0, eater_ticks = 0, afraid = 0, fleeing = 0;
    long near[ROWS][2] = {{0}}, noticed[ROWS][2] = {{0}};
    uint32_t dives = s.pool.dive_kills, dives_land = s.pool.dive_kills_land;
    for (long t = 0; t < length && !sim_is_over(&s); t++) {
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            Before *b = &was[i];
            b->alive = c->alive;
            if (!c->alive) {
                continue;
            }
            b->id = c->id;
            b->hits = c->hits_taken;
            b->x = c->x;
            b->y = c->y;
            b->heading = c->heading;
            b->up = c->up;
            b->asleep = creature_asleep(c);
            b->sight = creature_view_sight(c, s.pool.light, &s.set);
#if NOTICING
            b->danger = c->danger;
#endif
        }
        sim_step(&s);
        look_again(&s);
        int n = 0;
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            const Before *b = &was[i];
            /* A slot freed this tick still holds the dead one's numbers. */
            if (!b->alive || c->id != b->id || c->hits_taken == b->hits) {
                continue;
            }
            const Hit *h = &c->recent_hits[(c->hits_taken - 1) % HITS_KEPT];
            Blow *o = &blows[n++];
            *o = (Blow){.x = c->x, .y = c->y, .by = -1, .target = i,
                        .killed = c->health <= 0.0f};
            for (int j = 0; j < cap; j++) {
                if (was[j].alive && was[j].id == h->by &&
                    s.pool.items[j].id == h->by) {
                    o->by = j;
                    o->sky = was[j].up > 0;
                    break;
                }
            }
            o->sea = creature_sea_body(c) ||
                     s.world.terrain[world_idx(&s.world, c->x, c->y)] == TERRAIN_WATER;
            kills += o->killed;
        }
        n_blows += n;
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            const Before *b = &was[i];
            if (!b->alive || !c->alive || c->id != b->id) {
                continue;
            }
            bool eater = !creature_is_hunter(c);
#if NOTICING
            if (eater) {
                eater_ticks++;
                afraid += c->danger > 0.0f;
                fleeing += intents_goal(&s.intents, i, c->id, s.tick) == GOAL_FLEE;
            }
#endif
            if (b->asleep) {
                continue;
            }
            bool c_sea = creature_sea_body(c) ||
                         s.world.terrain[world_idx(&s.world, c->x, c->y)] == TERRAIN_WATER;
            bool struck = c->hits_taken != b->hits;
            const Blow *nearest = NULL, *feared = NULL;
            float best = 1e9f;
            for (int k = 0; k < n; k++) {
                const Blow *o = &blows[k];
                if (o->by == i || o->target == i || o->by < 0) {
                    continue;
                }
#if NOTICING
                if (c->danger > b->danger && c->danger_x == o->x &&
                    c->danger_y == o->y) {
                    feared = o;
                }
#endif
                bool same = b->up > 0 ? o->sky : c_sea == o->sea;
                float d = distance(&s.world, b->x, b->y, o->x, o->y);
                if (same && d < best &&
                    pool_kinship(&s.pool, c, &s.pool.items[o->by]) < s.set.kin_sense) {
                    best = d;
                    nearest = o;
                }
            }
            if (nearest != NULL && best >= 0.5f && best < (float)ROWS - 0.5f) {
                int row = (int)(best + 0.5f);
                int sharp = c->genome.g[GENE_SIGHT] >= 0.5f;
                near[row][sharp]++;
                noticed[row][sharp] += feared == nearest;
            }
            if (!eater || struck) {
                continue;
            }
            if (nearest != NULL) {
                const Blow *o = nearest;
                static const int STEP_X[4] = {0, 1, 0, -1}, STEP_Y[4] = {-1, 0, 1, 0};
                float clear = view_clarity(best, b->sight);
                int dx = signed_gap(b->x, o->x, s.world.w);
                int dy = signed_gap(b->y, o->y, s.world.h);
                float front = best > 0.0f ? (float)(dx * STEP_X[b->heading] +
                                                    dy * STEP_Y[b->heading]) / best
                                          : 1.0f;
                if (front < 0.0f) {
                    clear *= 1.0f + front * (1.0f - BEHIND);
                }
                float heard = view_clarity(best, o->killed ? KILL_LOUD : HIT_LOUD);
                /* Both draws always, so who passes does not depend on rules. */
                bool sees = rng_unit(&draws) < clear;
                bool hears = rng_unit(&draws) < heard;
                if (sees || hears) {
                    watch(i, c->id, o->x, o->y, best, s.tick + LATER, KIND_WITNESS);
                }
            }
#if NOTICING
            if (feared != NULL) {
                float d = distance(&s.world, b->x, b->y, feared->x, feared->y);
                watch(i, c->id, feared->x, feared->y, d, s.tick + LATER, KIND_SCARED);
                if (c->danger >= 0.45f) { /* half, one tick of fading later */
                    watch(i, c->id, feared->x, feared->y, d, s.tick + LATER, KIND_MUCH);
                }
            }
#endif
        }
    }
    static const char *const NAMES[KIND_COUNT] = {"WITNESS", "SCARED", "MUCH"};
    printf("RULES %d seed %ld ticks %ld to %ld: %ld hits, %ld deadly\n",
           VEREDAS_RULES, seed, from, from + length, n_blows, kills);
    for (int k = 0; k < (NOTICING ? KIND_COUNT : 1); k++) {
        long a = alive_later[k] > 0 ? alive_later[k] : 1;
        printf("%s %ld, alive %d ticks on %ld, farther %.1f %%, by %.2f cells\n",
               NAMES[k], total[k], LATER, alive_later[k],
               100.0 * (double)farther[k] / (double)a, gained[k] / (double)a);
    }
    if (NOTICING) {
        double e = eater_ticks > 0 ? (double)eater_ticks : 1.0;
        printf("FLEE afraid %.2f %% of plant-eaters' ticks, shown fleeing %.2f %%\n",
               100.0 * (double)afraid / e, 100.0 * (double)fleeing / e);
        for (int row = 1; row < ROWS; row++) {
            printf("NOTICE %2d cells: sight below half %5.1f %% of %ld, above %5.1f %% of %ld\n",
                   row, 100.0 * (double)noticed[row][0] / (double)(near[row][0] > 0 ? near[row][0] : 1),
                   near[row][0],
                   100.0 * (double)noticed[row][1] / (double)(near[row][1] > 0 ? near[row][1] : 1),
                   near[row][1]);
        }
    }
    long alive[3] = {0}, hunters[3] = {0};
    for (int i = 0; i < cap; i++) {
        const Creature *c = &s.pool.items[i];
        if (c->alive) {
            alive[creature_habitat(c)]++;
            hunters[creature_habitat(c)] += creature_is_hunter(c);
        }
    }
    printf("ALIVE land %ld sea %ld air %ld, hunters land %ld sea %ld air %ld, "
           "dive kills %u (of walkers %u)\n",
           alive[0], alive[1], alive[2], hunters[0], hunters[1], hunters[2],
           s.pool.dive_kills - dives, s.pool.dive_kills_land - dives_land);
    free(was);
    free(blows);
    sim_free(&s);
    return 0;
}
