#include "goal.h"

#include <limits.h> /* INT_MAX */

#include "genome.h"
#include "grudge.h"
#include "route.h"

int goal_time_limit(const Creature *c, const Settings *s)
{
    /* The float product is cast to int, which drops the fraction: the limit
     * is rounded down. */
    int limit = s->goal_time_min +
                (int)(c->genome.g[GENE_RESOLVE] * (float)s->goal_time_span);
    /* A season's place lies far: that journey may take longer. */
    return c->aim.kind == AIM_SEASON ? limit * s->season_time_factor : limit;
}

int goal_cells(const World *w, const Creature *c, int x, int y)
{
    int dx = wrapped_delta(c->x, x, w->w);
    int dy = wrapped_delta(c->y, y, w->h);
    int ax = dx < 0 ? -dx : dx;
    int ay = dy < 0 ? -dy : dy;
    return ax > ay ? ax : ay;
}

/* Whether c still remembers its meal place: it knows one, and it has not
 * faded (creature_place_span). The test sense_place makes. */
static bool meal_fresh(const Pool *p, const Creature *c, const Settings *s)
{
    int span = creature_place_span(c, s);
    /* Unsigned subtraction: the true age even across the wrap of the date. */
    return c->meal_known && span > 0 && p->now - c->meal_at < (uint32_t)span;
}

/* The animal a quarry goal of c's points at: its slot if the slot still holds
 * that animal (the same id), alive and unhurt to death; else NULL. */
static const Creature *quarry_of(const Pool *p, const Creature *c)
{
    int slot = c->aim.quarry_slot;
    if (slot < 0 || slot >= p->capacity) {
        return NULL;
    }
    const Creature *q = &p->items[slot];
    return q->alive && q->id == c->aim.quarry_id && q->health > 0.0f ? q : NULL;
}

/* The quarry hunter c would take up now, into *slot, and the relative it
 * shares it with into *partner (-1 for its own); false for none. First a
 * relative's quarry (kinship kin_sense or more), the nearest relative holding
 * one that it sees (within its herd reach) or hears calling (within
 * call_reach): pack-mates converge on one animal rather than on the herd's
 * middle. Else the animal it sees most clearly (Senses.quarry). Draws no
 * random numbers; ties keep the first found, row by row. */
static bool quarry_pick(const World *w, const Pool *p, const Creature *c,
                        const Senses *in, const Settings *s, int *slot,
                        int *partner)
{
    *slot = -1;
    *partner = -1;
    if (!s->quarry_goal || !creature_is_hunter(c) || c->driven == DRIVEN_NOW) {
        return false;
    }
    int seen_reach = creature_herd_reach(c, p->light, s);
    int reach = seen_reach > s->call_reach ? seen_reach : s->call_reach;
    const int32_t *grid = creature_grid(w, c);
    int best = INT_MAX;
    for (int dy = -reach; dy <= reach; dy++) {
        for (int dx = -reach; dx <= reach; dx++) {
            int o_slot = grid[world_idx(w, c->x + dx, c->y + dy)];
            if (o_slot < 0) {
                continue;
            }
            const Creature *o = &p->items[o_slot];
            if (o == c || !o->alive || o->aim.kind != AIM_QUARRY ||
                o->aim.grudge == CHARGE_HERD) {
                continue; /* a herd driving a killer off hunts nobody */
            }
            int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            int d = ax > ay ? ax : ay;
            bool seen = d <= seen_reach;
            bool heard = o->calling && d <= s->call_reach;
            if (d >= best || !(seen || heard)) {
                continue;
            }
            const Creature *q = quarry_of(p, o);
            /* The kinship last: it is the costly test. */
            if (q == NULL || q == c || pool_kinship(p, c, q) >= s->family_peace ||
                pool_kinship(p, c, o) < s->kin_sense) {
                continue;
            }
            best = d;
            *slot = o->aim.quarry_slot;
            *partner = o_slot;
        }
    }
    if (*slot >= 0) {
        return true;
    }
    if (in->quarry > 0 && in->quarry <= p->capacity) {
        *slot = in->quarry - 1;
        return true;
    }
    return false;
}

/* The cell a quarry goal aims at: the quarry's, or while more than 2 cells
 * from it, the flank cell beyond it (Aim.flank_x, flank_y). */
static void quarry_aim(const World *w, const Creature *c, const Creature *q,
                       int *x, int *y)
{
    *x = q->x;
    *y = q->y;
    if ((c->aim.flank_x != 0 || c->aim.flank_y != 0) &&
        goal_cells(w, c, q->x, q->y) > 2) {
        *x = world_wrap(q->x + c->aim.flank_x, w->w);
        *y = world_wrap(q->y + c->aim.flank_y, w->h);
    }
}

bool goal_target(const World *w, const Pool *p, const Creature *c,
                 const Senses *in, int kind, const Settings *s, int *x, int *y)
{
    switch (kind) {
    case AIM_FOOD:
        if (!meal_fresh(p, c, s)) {
            return false;
        }
        *x = c->meal_x;
        *y = c->meal_y;
        return true;
    case AIM_HOME:
        /* To sleep with its herd, where it is now, when it sees one
         * (sleep_with_herd); else where it last slept. */
        if (s->sleep_with_herd > 0 && in->herd_seen) {
            *x = in->herd_x;
            *y = in->herd_y;
            return true;
        }
        if (!c->home_known || s->sleep_with_herd > 1) {
            return false;
        }
        *x = c->home_x;
        *y = c->home_y;
        return true;
    case AIM_HERD:
        if (!in->herd_seen) {
            return false;
        }
        *x = in->herd_x;
        *y = in->herd_y;
        return true;
    case AIM_SEASON:
        if (!s->season_routes || (s->season_once && c->season_reached)) {
            return false;
        }
        return route_place(c, p->season, x, y);
    case AIM_QUARRY: {
        int slot, partner;
        if (!quarry_pick(w, p, c, in, s, &slot, &partner)) {
            return false;
        }
        *x = p->items[slot].x;
        *y = p->items[slot].y;
        return true;
    }
    default:
        return false;
    }
}

/* The farthest target a goal of this kind is taken up for. */
static int max_cells(int kind, const Settings *s)
{
    return kind == AIM_SEASON   ? s->season_max_cells
           : kind == AIM_QUARRY ? s->quarry_max_cells
                                : s->goal_max_cells;
}

/* The nearest target a goal of this kind is taken up for is one more than
 * this. A quarry two cells off is worth chasing; one beside it is struck. */
static int min_cells(int kind, const Settings *s)
{
    return kind == AIM_QUARRY ? 1 : s->goal_min_cells;
}

void goal_end(Pool *p, Creature *c, int how)
{
    if (c->aim.kind == AIM_NONE) {
        return;
    }
    /* The measures, read by no rule. Unsigned subtraction: the true age of
     * the goal even across the wrap of the date. */
    p->aim_ends[c->aim.kind][how]++;
    p->aim_ticks[c->aim.kind][how] += (double)(p->now - c->aim.to.at);
    c->aim.kind = AIM_NONE;
    if (c->aim.grudge != CHARGE_NONE) {
        c->aim.grudge = CHARGE_NONE;
        if (c->grudge.held != GRUDGE_NONE) {
            c->grudge.tried = 1; /* it rests before the next (grudge_rest) */
            c->grudge.tried_at = p->now;
        }
    }
}

/* Sets up c's quarry: which animal, and for a shared one, the flank side:
 * pack_flank cells beyond the quarry, on the far side from the relative that
 * holds it, so the two close in from two sides. */
static void take_quarry(const World *w, Pool *p, Creature *c, const Senses *in,
                        const Settings *s)
{
    int slot, partner;
    c->aim.quarry_slot = -1;
    c->aim.quarry_id = 0;
    c->aim.shared = 0;
    c->aim.flank_x = 0;
    c->aim.flank_y = 0;
    if (!quarry_pick(w, p, c, in, s, &slot, &partner)) {
        return;
    }
    const Creature *q = &p->items[slot];
    c->aim.quarry_slot = slot;
    c->aim.quarry_id = q->id;
    int d = goal_cells(w, c, q->x, q->y);
    c->aim.quarry_best = (uint16_t)(d < UINT16_MAX ? d : UINT16_MAX);
    c->aim.quarry_gain_at = p->now;
    p->quarry_taken++;
    if (partner < 0) {
        return;
    }
    c->aim.shared = 1;
    p->quarry_shared++;
    /* The way from the relative to the quarry, each axis -1, 0 or 1: the
     * flank cell lies on along it, past the quarry. */
    const Creature *o = &p->items[partner];
    int dx = wrapped_delta(o->x, q->x, w->w);
    int dy = wrapped_delta(o->y, q->y, w->h);
    int sx = (dx > 0) - (dx < 0), sy = (dy > 0) - (dy < 0);
    c->aim.flank_x = (int8_t)(sx * s->pack_flank);
    c->aim.flank_y = (int8_t)(sy * s->pack_flank);
}

/* Takes up a goal of this kind at (x, y), d steps away. */
static void take(const World *w, Pool *p, Creature *c, const Senses *in,
                 const Settings *s, int kind, int x, int y, int d)
{
    c->aim.kind = (uint8_t)kind;
    c->aim.to = (Place){.x = x, .y = y, .at = p->now};
    c->aim.start_cells = (uint16_t)(d < UINT16_MAX ? d : UINT16_MAX);
    c->aim.edge = ROUTE_STRAIGHT; /* a new way: straight until blocked */
    c->aim.paused = 0;
    if (d >= GOAL_FAR_CELLS) {
        p->aim_far_taken++;
    }
    if (kind == AIM_QUARRY) {
        take_quarry(w, p, c, in, s);
    }
}

/* Something urgent: afraid (a hunter seen, a hit of its own), remembering an
 * attack, or starving with food in reach. Not asked of the brain: it breaks
 * the goal at once, the guard against a resolve that evolves too high. */
static bool afraid(const Creature *c, const Senses *in, const Settings *s)
{
    return in->v[SENSE_FEAR] >= s->goal_break_fear || c->danger >= s->goal_break_fear;
}

/* Starving with food in reach: a meal comes first. */
static bool starving(const Senses *in, const Settings *s)
{
    return in->v[SENSE_HUNGER] >= s->goal_break_hunger && in->v[SENSE_REACH_FOOD] > 0.0f;
}

static bool urgent(const Creature *c, const Senses *in, const Settings *s)
{
    return afraid(c, in, s) || starving(in, s);
}

/* The want of kind k (an AIM_ value) in the brain's answer. */
static float want_of(const Action *a, int kind)
{
    return a->want[kind - 1];
}

/* The kind, other than `skip`, with the strongest want above `floor` that has
 * a target more than goal_min_cells away, with the target into *x, *y and
 * its distance into *d; AIM_NONE for none. Kinds are tried in AIM_ order and
 * a tie keeps the first, so the answer never depends on anything but the
 * numbers. */
static int best_want(const World *w, const Pool *p, const Creature *c,
                     const Senses *in, const Action *a, const Settings *s,
                     int skip, float floor, int *x, int *y, int *d)
{
    int best = AIM_NONE;
    float best_want = floor;
    for (int k = AIM_FOOD; k < AIM_KINDS; k++) {
        float want = want_of(a, k);
        /* !(want > best_want) is also true for a NaN from a broken brain. */
        bool allowed = (s->goal_kinds & (1 << (k - 1))) != 0;
        if (k == skip || !allowed || !(want > best_want)) {
            continue;
        }
        int tx, ty;
        if (!goal_target(w, p, c, in, k, s, &tx, &ty)) {
            continue;
        }
        int cells = goal_cells(w, c, tx, ty);
        if (cells <= min_cells(k, s) || cells > max_cells(k, s)) {
            continue;
        }
        best = k;
        best_want = want;
        *x = tx;
        *y = ty;
        *d = cells;
    }
    return best;
}

/* Ends the held goal if it has arrived, and if it was a meal place with no
 * food left there, forgets the place, so it does not pull again. True when
 * it ended. */
static bool arrived(const World *w, Pool *p, Creature *c, const Senses *in,
                    const Settings *s)
{
    if (c->aim.kind == AIM_QUARRY) {
        return false; /* a chase ends with the quarry dead, lost or given up */
    }
    int d = goal_cells(w, c, c->aim.to.x, c->aim.to.y);
    /* With a relative beside it, it has reached its herd, wherever their
     * middle lies (the herd sense leaves those beside it out of the middle). */
    bool to_herd = c->aim.kind == AIM_HERD ||
                   (c->aim.kind == AIM_HOME && s->sleep_with_herd > 0);
    bool met = to_herd && in->v[SENSE_KIN_NEAR] > 0.0f;
    int near = to_herd                        ? s->goal_herd_near
               : c->aim.kind == AIM_SEASON ? s->season_near
                                              : 1;
    if (d > near && !met) {
        return false;
    }
    if (c->aim.kind == AIM_SEASON) {
        c->season_reached = 1;
    }
    if (c->aim.kind == AIM_FOOD && in->v[SENSE_REACH_FOOD] <= 0.0f) {
        c->meal_known = 0; /* the food is gone */
    }
    if (c->aim.start_cells >= GOAL_FAR_CELLS) {
        p->aim_far_reached++;
    }
    goal_end(p, c, AIM_END_ARRIVED);
    return true;
}

/* How long c's chase may go without coming nearer: quarry_patience plus its
 * resolve gene times quarry_patience_span, rounded down. */
static int quarry_patience(const Creature *c, const Settings *s)
{
    return s->quarry_patience +
           (int)(c->genome.g[GENE_RESOLVE] * (float)s->quarry_patience_span);
}

/* Moves the target with what the creature knows now. False when it is gone. */
static bool refresh(const World *w, Pool *p, Creature *c,
                    const Senses *in, const Settings *s)
{
    int x, y;
    switch (c->aim.kind) {
    case AIM_HERD:
        /* The herd moves: follow its middle while it is seen. Seen all round
         * it (herd-mates in sight but no middle away from it), it is among
         * them: there. Out of sight, it keeps for where they were last. */
        if (goal_target(w, p, c, in, AIM_HERD, s, &x, &y)) {
            c->aim.to.x = x;
            c->aim.to.y = y;
        } else if (in->v[SENSE_HERD_COUNT] > 0.0f) {
            c->aim.to.x = c->x;
            c->aim.to.y = c->y;
        }
        return true;
    case AIM_FOOD:
        /* Forgotten, or another meal on the way moved the place: the old
         * target is no longer the place it remembers. */
        return goal_target(w, p, c, in, AIM_FOOD, s, &x, &y) &&
               x == c->aim.to.x && y == c->aim.to.y;
    case AIM_HOME:
        if (s->sleep_with_herd > 0) {
            /* Going to sleep with its herd: follow the herd while it is
             * seen, as for the herd's goal; out of sight, keep the target. */
            if (in->herd_seen) {
                c->aim.to.x = in->herd_x;
                c->aim.to.y = in->herd_y;
            }
            return true;
        }
        return c->home_known && c->home_x == c->aim.to.x &&
               c->home_y == c->aim.to.y;
    case AIM_SEASON:
        /* The season may have turned: then the target is the new season's
         * place, or gone if it knows none. */
        if (!route_place(c, p->season, &x, &y)) {
            return false;
        }
        c->aim.to.x = x;
        c->aim.to.y = y;
        return true;
    case AIM_QUARRY: {
        /* Dead, or gone from its slot: the chase is over. Out of reach (it
         * outran the hunter): lost too. */
        const Creature *q = quarry_of(p, c);
        if (q == NULL) {
            return false;
        }
        int d = goal_cells(w, c, q->x, q->y);
        if (d > s->quarry_max_cells) {
            return false;
        }
        /* Gaining keeps the chase going; not gaining for its patience ends
         * it: a losing chase is given up, and the hunter is free again. */
        if (d < c->aim.quarry_best) {
            c->aim.quarry_best = (uint16_t)d;
            c->aim.quarry_gain_at = p->now;
        } else if (p->now - c->aim.quarry_gain_at > (uint32_t)quarry_patience(c, s)) {
            p->quarry_dropped++;
            return false;
        }
        quarry_aim(w, c, q, &x, &y);
        c->aim.to.x = x;
        c->aim.to.y = y;
        return true;
    }
    default:
        return false;
    }
}

/* Keeps the edge state of the way round water and rock (route.h) that the
 * senses read this tick, so the next tick goes on from it. */
static void keep_way(const World *w, Creature *c, const Settings *s)
{
    if (c->aim.kind == AIM_NONE) {
        return;
    }
    Aim next;
    route_way(w, c, s, &next);
    c->aim = next;
}

/* ---- grudges (grudge.h) ---- */

/* Sends c at the killer in slot k, whatever goal it held: a quarry like any
 * other, but for how (a CHARGE_ value). */
static void charge(const World *w, Pool *p, Creature *c, int k, int how)
{
    const Creature *q = &p->items[k];
    goal_end(p, c, AIM_END_OTHER);
    int d = goal_cells(w, c, q->x, q->y);
    c->aim = (Aim){.kind = AIM_QUARRY,
                   .to = {.x = q->x, .y = q->y, .at = p->now},
                   .start_cells = (uint16_t)d,
                   .edge = ROUTE_STRAIGHT,
                   .quarry_id = q->id,
                   .quarry_slot = k,
                   .quarry_best = (uint16_t)d,
                   .quarry_gain_at = p->now,
                   .grudge = (uint8_t)how};
}

/* A plant-eater whose parent's killer is near, with enough of its herd round
 * it: they all go at the killer. True when they do. */
static bool herd_sets_out(const World *w, Pool *p, int idx, const Settings *s)
{
    Creature *c = &p->items[idx];
    if (!s->grudge_herd || c->grudge.held == GRUDGE_NONE ||
        (c->grudge.tried && p->now - c->grudge.tried_at < (uint32_t)s->grudge_rest)) {
        return false;
    }
    int herd[GRUDGE_HERD_MAX];
    int n = grudge_herd_round(w, p, idx, s, herd);
    for (int i = 0; i < n; i++) {
        charge(w, p, &p->items[herd[i]], c->grudge.slot, CHARGE_HERD);
    }
    p->grudge_herds += n > 0;
    return n > 0;
}

/* One tick of c going at a killer with its herd: the target moves with it, and
 * with enough of them close it is driven off, which ends it for them all. */
static void herd_goes_on(const World *w, Pool *p, Creature *c, const Action *a,
                         const Settings *s)
{
    const Creature *k = quarry_of(p, c);
    /* Twice the reach it set out from: after that it has got away. The time a
     * goal without resolve is held is time enough for so short a way. */
    if (k == NULL || k->up > 0 || k->driven != DRIVEN_NOT || !grudge_bold(c, s) ||
        goal_cells(w, c, k->x, k->y) > 2 * s->grudge_herd_cells ||
        p->now - c->aim.to.at >= (uint32_t)s->goal_time_min) {
        goal_end(p, c, AIM_END_LOST);
        return;
    }
    if (a->kind == ACT_SLEEP || a->kind == ACT_MATE) {
        goal_end(p, c, AIM_END_CHOSE);
        return;
    }
    c->aim.to.x = k->x;
    c->aim.to.y = k->y;
    int slot = c->aim.quarry_slot;
    if (goal_cells(w, c, k->x, k->y) <= GRUDGE_CLOSE &&
        grudge_closing(w, p, slot) >= s->grudge_herd_min) {
        goal_end(p, &p->items[slot], AIM_END_URGENT);
        grudge_drive_off(p, slot, c->x, c->y);
        goal_end(p, c, AIM_END_ARRIVED); /* the others see it on their turn */
    }
}

/* What a grudge makes of idx's goal this tick. True when it goes at a killer,
 * or has just ended going: its wants are not weighed then. */
static bool grudge_goal(const World *w, Pool *p, int idx, const Action *a,
                        const Settings *s)
{
    Creature *c = &p->items[idx];
    if (c->aim.kind == AIM_QUARRY && c->aim.grudge == CHARGE_HERD) {
        herd_goes_on(w, p, c, a, s);
        return true;
    }
    return a->kind != ACT_SLEEP && a->kind != ACT_MATE && herd_sets_out(w, p, idx, s);
}

void goal_update(const World *w, Pool *p, int idx, const Senses *in, const Action *a,
                 const Settings *s)
{
    Creature *c = &p->items[idx];
    if (!s->held_goal) {
        c->aim.kind = AIM_NONE; /* not counted: the rule is off */
        c->aim.grudge = CHARGE_NONE;
        return;
    }
    if (s->grudges && grudge_goal(w, p, idx, a, s)) {
        keep_way(w, c, s);
        return;
    }
    bool calm = !urgent(c, in, s);
    /* Striking its quarry is the chase, not a change of mind. */
    bool busy = a->kind == ACT_SLEEP || a->kind == ACT_MATE ||
                (a->kind == ACT_ATTACK && c->aim.kind != AIM_QUARRY);
    /* With goal_meal_pause, starving only pauses a goal held: fear still
     * ends it. */
    bool pause = s->goal_meal_pause && !afraid(c, in, s) && starving(in, s);
    if (c->aim.kind != AIM_NONE) {
        c->aim.paused = 0;
        if (!calm && !pause) {
            goal_end(p, c, AIM_END_URGENT);
        } else if (!refresh(w, p, c, in, s)) {
            /* A quarry that died while chased: counted apart, by no rule. */
            if (c->aim.kind == AIM_QUARRY && c->aim.quarry_slot >= 0 &&
                c->aim.quarry_slot < p->capacity) {
                const Creature *q = &p->items[c->aim.quarry_slot];
                p->quarry_dead += q->id == c->aim.quarry_id &&
                                  (!q->alive || q->health <= 0.0f);
            }
            goal_end(p, c, AIM_END_LOST);
        } else if (arrived(w, p, c, in, s)) {
            /* ended there */
        } else if (busy) {
            goal_end(p, c, AIM_END_CHOSE);
        } else if (p->now - c->aim.to.at >= (uint32_t)goal_time_limit(c, s)) {
            goal_end(p, c, AIM_END_TIME);
        } else if (pause) {
            c->aim.paused = 1; /* eats first; its wants are not weighed */
        } else {
            float held = want_of(a, c->aim.kind) +
                         RESOLVE_MAX * c->genome.g[GENE_RESOLVE];
            int x = 0, y = 0, d = 0;
            int other = best_want(w, p, c, in, a, s, c->aim.kind, held, &x,
                                  &y, &d);
            if (other != AIM_NONE) {
                goal_end(p, c, AIM_END_OTHER);
                take(w, p, c, in, s, other, x, y, d);
            } else if (!(held >= s->goal_take)) {
                goal_end(p, c, AIM_END_GAVE_UP);
            }
        }
    } else if (calm && !busy) {
        int x = 0, y = 0, d = 0;
        int kind = best_want(w, p, c, in, a, s, AIM_NONE, s->goal_take, &x, &y, &d);
        if (kind != AIM_NONE) {
            take(w, p, c, in, s, kind, x, y, d);
            if (kind == AIM_QUARRY) {
                /* Aim at the flank cell from the first tick. */
                const Creature *q = quarry_of(p, c);
                if (q != NULL) {
                    quarry_aim(w, c, q, &c->aim.to.x, &c->aim.to.y);
                }
            }
        }
    }
    keep_way(w, c, s);
}
