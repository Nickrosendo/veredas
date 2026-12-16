#include "intent.h"

#include <stdlib.h>
#include <string.h>

#include "brain.h" /* ACT_ */
#include "sim.h"

bool intents_init(Intents *t, int capacity)
{
    t->slots = calloc((size_t)capacity, sizeof(*t->slots));
    t->capacity = t->slots == NULL ? 0 : capacity;
    return t->slots != NULL;
}

void intents_free(Intents *t)
{
    free(t->slots);
    t->slots = NULL;
    t->capacity = 0;
}

void intents_clear(Intents *t)
{
    if (t->slots != NULL) {
        memset(t->slots, 0, (size_t)t->capacity * sizeof(*t->slots));
    }
}

/* The shorter way from a to b on a ring of n cells, as the map wraps. */
static int ring_gap(int a, int b, int n)
{
    int d = abs(b - a) % n;
    return d > n - d ? n - d : d;
}

/* How far c is from its remembered meal place, and whether it still remembers
 * it: the same fading the SENSE_PLACE_ senses use (creature.c). */
static bool meal_fresh(const Sim *s, const Creature *c, uint16_t *steps)
{
    int span = creature_place_span(c, &s->set);
    if (!c->meal_known || span == 0) {
        return false;
    }
    /* Unsigned subtraction: the true age even across the wrap of the date. */
    if ((uint32_t)(s->pool.now - c->meal_at) >= (uint32_t)span) {
        return false;
    }
    int dx = ring_gap(c->x, c->meal_x, s->world.w);
    int dy = ring_gap(c->y, c->meal_y, s->world.h);
    int d = dx > dy ? dx : dy;
    *steps = (uint16_t)(d > 65535 ? 65535 : d);
    return true;
}

static int count_kind(const IntentStep *st, int n, int within, int kind)
{
    int k = 0;
    for (int i = 0; i < n && i < within; i++) {
        k += st[i].kind == kind;
    }
    return k;
}

static int count_flag(const IntentStep *st, int n, int within, int flag)
{
    int k = 0;
    for (int i = 0; i < n && i < within; i++) {
        k += (st[i].flags & flag) != 0;
    }
    return k;
}

static int count_moved(const IntentStep *st, int n, int within)
{
    int k = 0;
    for (int i = 0; i + 1 < n && i < within; i++) {
        k += st[i].x != st[i + 1].x || st[i].y != st[i + 1].y;
    }
    return k;
}

/* How far apart two cells are in steps, the map wrapped. */
static int steps_between(const Sim *s, int ax, int ay, int bx, int by)
{
    int dx = ring_gap(ax, bx, s->world.w);
    int dy = ring_gap(ay, by, s->world.h);
    return dx > dy ? dx : dy;
}

/* Afraid of an attack it noticed and getting away: it moved in the last 4
 * ticks and is farther from the place than it was then. What it did, not only
 * what it feels: a scared creature that stays or walks on towards the place is
 * not fleeing. */
static bool is_fleeing(const Sim *s, const Creature *c, const IntentStep *st,
                       int n)
{
    if (c->danger <= 0.0f || st[0].kind == ACT_REST || st[0].kind == ACT_BITE) {
        return false;
    }
    int back = n - 1 < 4 ? n - 1 : 4;
    return back > 0 && steps_between(s, st[0].x, st[0].y, c->danger_x, c->danger_y) >
                           steps_between(s, st[back].x, st[back].y, c->danger_x,
                                         c->danger_y);
}

/* Hungry: energy below half of what mating needs, the measure the doing
 * line's "not hungry" uses. */
static bool is_hungry(const Sim *s, const Creature *c)
{
    return c->energy <= 0.5f * creature_mate_needs(c, &s->set);
}

Goal intent_classify(const Sim *s, const Creature *c, const IntentStep *st,
                     int n)
{
    const IntentStep *now = &st[0];
    if (c->current.kind == ACT_SLEEP) {
        return GOAL_SLEEP;
    }
    if (c->current.kind == ACT_ATTACK) {
        return GOAL_FIGHT;
    }
    for (int i = 1; i < n && i < 4; i++) {
        if (st[i].kind == ACT_ATTACK && st[i].target != INTENT_NOBODY) {
            return GOAL_FIGHT;
        }
    }
    if (c->hits_taken > 0) {
        const Hit *last = &c->recent_hits[(c->hits_taken - 1) % HITS_KEPT];
        if ((uint32_t)((uint32_t)s->tick - last->tick) <= 6) {
            return GOAL_HIT;
        }
    }
    if (is_fleeing(s, c, st, n)) {
        return GOAL_FLEE;
    }
    /* A goal it holds is no guess: the card says it (goal.h). */
    switch (c->aim.kind) {
    case AIM_FOOD: return GOAL_TO_FOOD;
    case AIM_HOME: return GOAL_TO_HOME;
    case AIM_HERD: return GOAL_TO_HERD;
    case AIM_SEASON: return GOAL_TO_SEASON;
    case AIM_QUARRY: return GOAL_TO_QUARRY;
    default: break;
    }
    if (count_flag(st, n, 6, IN_ATE) > 0 &&
        (now->kind == ACT_BITE || count_moved(st, n, 4) <= 1)) {
        return GOAL_EAT;
    }
    if ((c->mate_wish > 0 && now->kind != ACT_REST) ||
        count_kind(st, n, 4, ACT_MATE) > 0) {
        return GOAL_MATE;
    }
    bool hungry = is_hungry(s, c);
    int moved = count_moved(st, n, 8);
    int turns = count_kind(st, n, 8, ACT_TURN_LEFT) +
                count_kind(st, n, 8, ACT_TURN_RIGHT);
    if (moved >= 2 || now->kind == ACT_MOVE) {
        if ((now->flags & IN_FRESH) && now->to_meal > 0) {
            /* Closing on it: nearer than the oldest kept tick that still
             * remembered it, or no such tick to compare with. */
            int then = -1;
            for (int i = n - 1; i > 0; i--) {
                if (st[i].flags & IN_FRESH) {
                    then = st[i].to_meal;
                    break;
                }
            }
            if (then < 0 || now->to_meal < then) {
                return GOAL_TO_FOOD;
            }
        }
        if (hungry) {
            return GOAL_SEARCH;
        }
        if (n >= INTENT_KEEP / 2) {
            int dx = ring_gap(st[n - 1].x, now->x, s->world.w);
            int dy = ring_gap(st[n - 1].y, now->y, s->world.h);
            if ((dx > dy ? dx : dy) >= 6) {
                return GOAL_TRAVEL;
            }
        }
        return GOAL_WANDER;
    }
    if (turns >= 3 || now->kind == ACT_TURN_LEFT || now->kind == ACT_TURN_RIGHT) {
        return hungry && n > 1 ? GOAL_SEARCH : GOAL_LOOK;
    }
    if (now->kind == ACT_BITE && hungry) {
        return GOAL_SEARCH; /* a bite at nothing */
    }
    return GOAL_REST;
}

/* What creature `idx` would bite now, as an INTENT_FOOD_ value. */
static uint8_t food_of(const Sim *s, int idx)
{
    BiteChoice b = creature_bite_choice(&s->world, &s->pool, idx, &s->set);
    switch (b.kind) {
    case BITE_PLANT:
        if (b.plankton) {
            return INTENT_FOOD_PLANKTON;
        }
        return b.fruit ? INTENT_FOOD_FRUIT : INTENT_FOOD_LEAVES;
    case BITE_CARRION:
        return INTENT_FOOD_CARRION;
    case BITE_FISH:
        return INTENT_FOOD_FISH;
    default:
        return INTENT_FOOD_SOME;
    }
}

/* Whether goal g shows at once rather than after settling: sleep, a fight, a
 * hit, running from an attack, and a meal (a creature that ate is eating, and the pauses between its
 * bites are what the settling holds it through). */
static bool urgent(int g)
{
    return g == GOAL_SLEEP || g == GOAL_FIGHT || g == GOAL_HIT ||
           g == GOAL_FLEE || g == GOAL_EAT;
}

IntentStep intent_step_now(const Sim *s, int idx)
{
    const Creature *c = &s->pool.items[idx];
    IntentStep step = {
        .target = INTENT_NOBODY,
        .kind = c->current.kind,
        .x = (int16_t)c->x,
        .y = (int16_t)c->y,
    };
    /* creature_ate sets since_meal to 0 as it acts, and upkeep counts it
     * up after everyone has: 1 now means a meal in the tick just done. */
    if (c->since_meal == 1) {
        step.flags |= IN_ATE;
        step.food = food_of(s, idx);
    }
    if (c->mate_wish > 0) {
        step.flags |= IN_WISH;
    }
    if (meal_fresh(s, c, &step.to_meal)) {
        step.flags |= IN_FRESH;
    }
    if (c->current.kind == ACT_ATTACK) {
        int target = creature_attack_target(&s->world, &s->pool, idx, &s->set);
        step.target = target >= 0 ? s->pool.items[target].id : INTENT_NOBODY;
    }
    return step;
}

void intents_note(Intents *t, const Sim *s)
{
    if (t->slots == NULL || s->tick == 0) {
        return;
    }
    uint64_t done = s->tick - 1; /* the tick just stepped */
    int n = t->capacity < s->pool.capacity ? t->capacity : s->pool.capacity;
    for (int i = 0; i < n; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive) {
            continue;
        }
        IntentSlot *slot = &t->slots[i];
        if (slot->id != c->id || slot->n == 0 || slot->tick + 1 != done) {
            /* Someone new in the slot, or a gap (a load, a skip that did not
             * record): its history starts here. */
            slot->id = c->id;
            slot->n = 0;
        }
        IntentStep step = intent_step_now(s, i);
        bool fresh = slot->n == 0;
        slot->steps[slot->n % INTENT_KEEP] = step;
        slot->n++;
        slot->tick = done;
        IntentStep recent[INTENT_KEEP];
        int have = intents_recent(t, i, c->id, s->tick, recent, INTENT_KEEP);
        uint8_t g = (uint8_t)intent_classify(s, c, recent, have);
        if (fresh) {
            slot->shown = slot->wanted = g;
            slot->wanted_for = 1;
            continue;
        }
        if (g == slot->wanted) {
            if (slot->wanted_for < UINT8_MAX) {
                slot->wanted_for++;
            }
        } else {
            slot->wanted = g;
            slot->wanted_for = 1;
        }
        /* Leaving an urgent goal is not urgent: a creature that stops
         * fighting settles into what it does next like any other change. */
        /* A held goal shows at once too: it is what the creature holds, not
         * a reading that a tick or two could get wrong. */
        if (urgent(g) || c->aim.kind != AIM_NONE ||
            slot->wanted_for >= INTENT_SETTLE) {
            slot->shown = g;
        }
    }
}

int intents_goal(const Intents *t, int slot, uint32_t id, uint64_t tick)
{
    if (t->slots == NULL || slot < 0 || slot >= t->capacity) {
        return -1;
    }
    const IntentSlot *h = &t->slots[slot];
    if (h->n == 0 || h->id != id || h->tick + 1 != tick) {
        return -1;
    }
    return h->shown;
}

int intents_recent(const Intents *t, int slot, uint32_t id, uint64_t tick,
                   IntentStep *out, int max)
{
    if (t->slots == NULL || slot < 0 || slot >= t->capacity) {
        return 0;
    }
    const IntentSlot *h = &t->slots[slot];
    if (h->n == 0 || h->id != id || h->tick + 1 != tick) {
        return 0;
    }
    int have = h->n < INTENT_KEEP ? (int)h->n : INTENT_KEEP;
    if (have > max) {
        have = max;
    }
    for (int k = 0; k < have; k++) {
        out[k] = h->steps[(h->n - 1 - (uint32_t)k) % INTENT_KEEP];
    }
    return have;
}
