/*
 * founder_probe: why lone sea-line founders do not breed. A throwaway
 * measuring tool (2026-12-15), built by "make founder", never part of
 * "make test".
 *
 * Usage: founder_probe --seed N [--ticks T] [--config FILE]
 *
 * Runs the default world and follows every living sea body of a line that
 * took to the sea (Creature.sea_line), tick by tick: where it stands, who is
 * within mate_reach and within 6 cells, every in-season tick it could have
 * had a child and the first reason it did not, the goals it holds, and how
 * it dies. "First generation" is one whose mother had a land body.
 *
 * Output: one FOUNDER line per followed animal, then a TOTAL line.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "brain.h"
#include "creature.h"
#include "genome.h"
#include "settings.h"
#include "sim.h"
#include "plankton.h"
#include "world.h"

/* Why an in-season tick gave no child, the first reason that holds. */
enum {
    WHY_UP,       /* in the air or fighting: the drive does not act */
    WHY_YOUNG,    /* below mate_age */
    WHY_UNFED,    /* energy below its mate needs */
    WHY_ASLEEP,
    WHY_ALONE,    /* nobody at all within mate_reach */
    WHY_UNLIKE,   /* someone, but none alike enough (mate_barrier) */
    WHY_NOT_READY,/* alike ones, but none awake and fed */
    WHY_READY,    /* an alike, fed, awake one in reach: courting can go on */
    WHY_BORN,     /* it had a child this tick */
    WHY_COUNT
};
static const char *WHY_NAMES[WHY_COUNT] = {"up",     "young",  "unfed",
                                           "asleep", "alone",  "unlike",
                                           "notready", "ready", "born"};

typedef struct {
    uint32_t id;
    int slot;
    bool first_gen;
    bool done;
    uint64_t born, died;
    uint32_t ticks, deep, shallow, moved;
    uint32_t why[WHY_COUNT];
    /* Met within mate_reach / within 6: ticks with a land body, with a sea
     * body; and the best likeness ever met of each. */
    uint32_t near_land, near_sea, wide_land, wide_sea, wide_sea_alike, wide_land_alike;
    float best_like_land, best_like_sea;
    uint32_t aim[AIM_KINDS];
    uint32_t aim_dry; /* ticks holding a goal whose target is no water */
    int dry_places, places; /* at its end: season places known, those not water */
    uint32_t children;
    int start_x, start_y, far;
    float last_energy, last_health;
    uint32_t last_hits, age;
    int lx, ly;
    uint32_t meals, plankton2, plankton6, deep2, act[ACT_SLEEP + 1];
    float leaf, meat, energy_sum, need_sum;
} Follow;

#define MAX_FOLLOW 4096
static Follow follows[MAX_FOLLOW];
static int n_follow = 0;

static Follow *find_follow(uint32_t id)
{
    for (int i = 0; i < n_follow; i++) {
        if (follows[i].id == id) {
            return &follows[i];
        }
    }
    return NULL;
}

static bool could_mate(const Creature *o, const Settings *s)
{
    return o->age >= (uint32_t)s->mate_age && o->health > 0.0f &&
           o->energy > 0.0f && o->energy >= creature_mate_needs(o, s);
}

static int cheb(const World *w, int ax, int ay, int bx, int by)
{
    int dx = abs(wrapped_delta(ax, bx, w->w));
    int dy = abs(wrapped_delta(ay, by, w->h));
    return dx > dy ? dx : dy;
}

static void look(const Sim *s, const Creature *c, Follow *f, bool born_now)
{
    const World *w = &s->world;
    const Settings *set = &s->set;
    const Pool *p = &s->pool;
    int cell = world_idx(w, c->x, c->y);
    f->ticks++;
    if (w->terrain[cell] == TERRAIN_SHALLOW) {
        f->shallow++;
    } else {
        f->deep++;
    }
    if (c->x != f->lx || c->y != f->ly) {
        f->moved++;
    }
    f->lx = c->x;
    f->ly = c->y;
    int d0 = cheb(w, c->x, c->y, f->start_x, f->start_y);
    if (d0 > f->far) {
        f->far = d0;
    }
    f->aim[c->aim.kind]++;
    f->meals += c->meal_tick > 0.0f;
    if (c->current.kind <= ACT_SLEEP) f->act[c->current.kind]++;
    f->energy_sum += c->energy;
    f->need_sum += creature_mate_needs(c, set);
    {
        bool p2 = false, p6 = false, d2 = false;
        for (int dy = -6; dy <= 6; dy++) {
            for (int dx = -6; dx <= 6; dx++) {
                int i = world_idx(w, c->x + dx, c->y + dy);
                bool near = abs(dx) <= 2 && abs(dy) <= 2;
                if (w->terrain[i] == TERRAIN_WATER && near) d2 = true;
                if (w->plankton[i] >= PLANKTON_STEP) {
                    p6 = true;
                    if (near) p2 = true;
                }
            }
        }
        f->plankton2 += p2;
        f->plankton6 += p6;
        f->deep2 += d2;
    }
    if (c->aim.kind != AIM_NONE &&
        !world_walkable_for(w, world_idx(w, c->aim.to.x, c->aim.to.y), true)) {
        f->aim_dry++;
    }
    /* Who is round it. */
    bool any_reach = false, alike_reach = false, ready_reach = false;
    bool nl = false, ns = false, wl = false, wsea = false, wsa = false, wla = false;
    for (int dy = -6; dy <= 6; dy++) {
        for (int dx = -6; dx <= 6; dx++) {
            if (dx == 0 && dy == 0) {
                continue;
            }
            int o_slot = w->occupant[world_idx(w, c->x + dx, c->y + dy)];
            if (o_slot < 0) {
                continue;
            }
            const Creature *o = &p->items[o_slot];
            if (!o->alive || o == c) {
                continue;
            }
            bool sea = creature_sea_body(o);
            float like = genome_body_likeness(&c->genome, &o->genome);
            bool alike = like >= set->mate_barrier;
            int d = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
            if (sea) {
                wsea = true;
                wsa |= alike;
                if (like > f->best_like_sea) f->best_like_sea = like;
            } else {
                wl = true;
                wla |= alike;
                if (like > f->best_like_land) f->best_like_land = like;
            }
            if (d <= set->mate_reach) {
                any_reach = true;
                if (sea) ns = true; else nl = true;
                if (alike) {
                    alike_reach = true;
                    if (!creature_asleep(o) && could_mate(o, set)) {
                        ready_reach = true;
                    }
                }
            }
        }
    }
    f->near_land += nl;
    f->near_sea += ns;
    f->wide_land += wl;
    f->wide_sea += wsea;
    f->wide_sea_alike += wsa;
    f->wide_land_alike += wla;
    if (p->in_season) {
        int why;
        if (born_now) why = WHY_BORN;
        else if (c->up > 0 || c->fight_slot >= 0) why = WHY_UP;
        else if (c->age < (uint32_t)set->mate_age) why = WHY_YOUNG;
        else if (!could_mate(c, set)) why = WHY_UNFED;
        else if (creature_asleep(c)) why = WHY_ASLEEP;
        else if (!any_reach) why = WHY_ALONE;
        else if (!alike_reach) why = WHY_UNLIKE;
        else if (!ready_reach) why = WHY_NOT_READY;
        else why = WHY_READY;
        f->why[why]++;
    }
    f->last_energy = c->energy;
    f->last_health = c->health;
    f->last_hits = c->hits_taken;
    f->age = c->age;
    int places = 0, dry = 0;
    for (int k = 0; k < SEASON_COUNT; k++) {
        if (c->season_known & (1u << k)) {
            places++;
            dry += !world_walkable_for(
                w, world_idx(w, c->season_place[k].x, c->season_place[k].y), true);
        }
    }
    f->places = places;
    f->dry_places = dry;
}

int main(int argc, char **argv)
{
    long seed = 1;
    long ticks = 23 * 600;
    const char *config = NULL;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--seed") == 0) seed = strtol(argv[i + 1], NULL, 10);
        else if (strcmp(argv[i], "--ticks") == 0) ticks = strtol(argv[i + 1], NULL, 10);
        else if (strcmp(argv[i], "--config") == 0) config = argv[i + 1];
    }
    Settings set = settings_default();
    char err[512];
    if (config != NULL && !settings_load(&set, config, err, sizeof(err))) {
        fprintf(stderr, "founder_probe: %s\n", err);
        return 2;
    }
    static Sim sim;
    if (!sim_init(&sim, &set, (uint64_t)seed, 256, 144)) {
        return 1;
    }
    Pool *p = &sim.pool;
    long sea_ticks = 0;
    double sea_sum = 0;
    for (long t = 0; t < ticks; t++) {
        uint32_t born_from = p->next_id;
        sim_step(&sim);
        int sea_alive = 0;
        for (int i = 0; i < p->capacity; i++) {
            Creature *c = &p->items[i];
            if (!c->alive) continue;
            bool sea = creature_sea_body(c);
            sea_alive += sea;
            /* A newborn: count it on its parents, and follow it if it is a
             * sea body of a sea line. */
            bool newborn = c->id - born_from < p->next_id - born_from;
            if (newborn) {
                for (int k = 0; k < 2; k++) {
                    Follow *pf = find_follow(c->tally.parents[k]);
                    if (pf != NULL) pf->children++;
                }
                if (c->sea_line && sea && n_follow < MAX_FOLLOW) {
                    Follow *f = &follows[n_follow++];
                    memset(f, 0, sizeof(*f));
                    f->id = c->id;
                    f->slot = i;
                    f->born = sim.tick;
                    f->start_x = f->lx = c->x;
                    f->start_y = f->ly = c->y;
                    const Creature *m = c->mother_slot >= 0 ? &p->items[c->mother_slot] : NULL;
                    f->leaf = c->genome.g[GENE_LEAF];
                    f->meat = c->genome.g[GENE_MEAT];
                    f->first_gen = m != NULL && m->id == c->mother && !creature_sea_body(m);
                }
            }
        }
        sea_sum += sea_alive;
        sea_ticks++;
        for (int k = 0; k < n_follow; k++) {
            Follow *f = &follows[k];
            if (f->done) continue;
            Creature *c = &p->items[f->slot];
            if (!c->alive || c->id != f->id) {
                f->done = true;
                f->died = sim.tick;
                continue;
            }
            /* Born this tick to it: its children count went up. */
            bool born_now = false;
            static uint32_t seen_children[MAX_FOLLOW];
            if (c->tally.children != seen_children[k]) {
                born_now = c->tally.children > seen_children[k];
                seen_children[k] = c->tally.children;
            }
            look(&sim, c, f, born_now);
        }
        if (p->count == 0) break;
    }
    long tot_why[WHY_COUNT] = {0};
    int fg = 0, fg_kids = 0;
    for (int k = 0; k < n_follow; k++) {
        Follow *f = &follows[k];
        const char *cause = !f->done ? "alive"
                            : f->last_energy <= 0.0f ? "hunger"
                                                     : "wounds";
        printf("FOUNDER seed %ld id %u gen1 %d born %llu died %llu age %u cause %s "
               "kids %u deep%% %.0f moved%% %.0f far %d",
               seed, f->id, f->first_gen, (unsigned long long)f->born,
               (unsigned long long)(f->done ? f->died : 0), f->age, cause,
               f->children, 100.0 * f->deep / (f->ticks ? f->ticks : 1),
               100.0 * f->moved / (f->ticks ? f->ticks : 1), f->far);
        printf(" | near_land%% %.0f near_sea%% %.0f wide_land%% %.0f wide_sea%% %.0f "
               "wide_sea_alike%% %.0f wide_land_alike%% %.0f like_land %.2f like_sea %.2f",
               100.0 * f->near_land / (f->ticks ? f->ticks : 1),
               100.0 * f->near_sea / (f->ticks ? f->ticks : 1),
               100.0 * f->wide_land / (f->ticks ? f->ticks : 1),
               100.0 * f->wide_sea / (f->ticks ? f->ticks : 1),
               100.0 * f->wide_sea_alike / (f->ticks ? f->ticks : 1),
               100.0 * f->wide_land_alike / (f->ticks ? f->ticks : 1),
               f->best_like_land, f->best_like_sea);
        printf(" | season");
        for (int w = 0; w < WHY_COUNT; w++) {
            printf(" %s %u", WHY_NAMES[w], f->why[w]);
            tot_why[w] += f->why[w];
        }
        printf(" | aim none %u food %u home %u herd %u season %u dry %u places %d dry %d\n",
               f->aim[AIM_NONE], f->aim[AIM_FOOD], f->aim[AIM_HOME], f->aim[AIM_HERD],
               f->aim[AIM_SEASON], f->aim_dry, f->places, f->dry_places);
        double n = f->ticks ? f->ticks : 1;
        printf("FOOD id %u leaf %.2f meat %.2f meal%% %.1f plankton2%% %.0f plankton6%% %.0f "
               "deep2%% %.0f energy %.1f need %.1f | act rest %u left %u right %u move %u "
               "bite %u mate %u attack %u sleep %u\n",
               f->id, f->leaf, f->meat, 100.0 * f->meals / n, 100.0 * f->plankton2 / n,
               100.0 * f->plankton6 / n, 100.0 * f->deep2 / n, f->energy_sum / n,
               f->need_sum / n, f->act[ACT_REST], f->act[ACT_TURN_LEFT],
               f->act[ACT_TURN_RIGHT], f->act[ACT_MOVE], f->act[ACT_BITE], f->act[ACT_MATE],
               f->act[ACT_ATTACK], f->act[ACT_SLEEP]);
        if (f->first_gen) {
            fg++;
            fg_kids += f->children > 0;
        }
    }
    printf("TOTAL seed %ld followed %d gen1 %d gen1_with_kids %d mean_sea_alive %.0f",
           seed, n_follow, fg, fg_kids, sea_sum / (double)(sea_ticks ? sea_ticks : 1));
    for (int w = 0; w < WHY_COUNT; w++) printf(" %s %ld", WHY_NAMES[w], tot_why[w]);
    printf("\n");
    sim_free(&sim);
    return 0;
}
