#include "goal.h"

#include "genome.h"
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

bool goal_target(const World *w, const Pool *p, const Creature *c,
                 const Senses *in, int kind, const Settings *s, int *x, int *y)
{
    (void)w;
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
    default:
        return false;
    }
}

/* The farthest target a goal of this kind is taken up for. */
static int max_cells(int kind, const Settings *s)
{
    return kind == AIM_SEASON ? s->season_max_cells : s->goal_max_cells;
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
}

/* Takes up a goal of this kind at (x, y), d steps away. */
static void take(Pool *p, Creature *c, int kind, int x, int y, int d)
{
    c->aim.kind = (uint8_t)kind;
    c->aim.to = (Place){.x = x, .y = y, .at = p->now};
    c->aim.start_cells = (uint16_t)(d < UINT16_MAX ? d : UINT16_MAX);
    c->aim.edge = ROUTE_STRAIGHT; /* a new way: straight until blocked */
    c->aim.paused = 0;
    if (d >= GOAL_FAR_CELLS) {
        p->aim_far_taken++;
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
        if (cells <= s->goal_min_cells || cells > max_cells(k, s)) {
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

/* Moves the target with what the creature knows now. False when it is gone. */
static bool refresh(const World *w, const Pool *p, Creature *c,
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

void goal_update(const World *w, Pool *p, int idx, const Senses *in, const Action *a,
                 const Settings *s)
{
    Creature *c = &p->items[idx];
    if (!s->held_goal) {
        c->aim.kind = AIM_NONE; /* not counted: the rule is off */
        return;
    }
    bool calm = !urgent(c, in, s);
    bool busy = a->kind == ACT_SLEEP || a->kind == ACT_MATE ||
                a->kind == ACT_ATTACK;
    /* With goal_meal_pause, starving only pauses a goal held: fear still
     * ends it. */
    bool pause = s->goal_meal_pause && !afraid(c, in, s) && starving(in, s);
    if (c->aim.kind != AIM_NONE) {
        c->aim.paused = 0;
        if (!calm && !pause) {
            goal_end(p, c, AIM_END_URGENT);
        } else if (!refresh(w, p, c, in, s)) {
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
                take(p, c, other, x, y, d);
            } else if (!(held >= s->goal_take)) {
                goal_end(p, c, AIM_END_GAVE_UP);
            }
        }
    } else if (calm && !busy) {
        int x = 0, y = 0, d = 0;
        int kind = best_want(w, p, c, in, a, s, AIM_NONE, s->goal_take, &x, &y, &d);
        if (kind != AIM_NONE) {
            take(p, c, kind, x, y, d);
        }
    }
    keep_way(w, c, s);
}
