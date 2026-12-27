#include "doing.h"

#include <stdbool.h>
#include <stdio.h> /* snprintf */
#include <string.h> /* strchr */

#include "brain.h"     /* ACT_ */
#include "chronicle.h" /* name_from_id */
#include "grudge.h"
#include "fight.h"     /* territory_warned, territory_warner */
#include "intent.h"
#include "plural.h"
#include "years.h"     /* years_season */

/* Light below this is dark (years.h: a third of every day). The pool's light
 * is the one the Sim set for this tick, the light every creature sees by. */
#define DARK_BELOW 0.25f

/* Whether a plant grows on c's cell or one of the eight around it.
 * world_idx wraps round the map's edges, as the world itself does. */
static bool food_beside(const World *w, const Creature *c)
{
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            if (w->veg[world_idx(w, c->x + dx, c->y + dy)] > 0) {
                return true;
            }
        }
    }
    return false;
}

/* What an attack is aimed at: "hunting Ralulus" for a meat-eater, "fighting
 * Ralulus" for anyone else, or the plain word when nobody stands ahead. */
static void attack_text(const Sim *s, const Creature *c, char *out, size_t size)
{
    /* The slot is c's place in the pool's array. Subtracting two pointers into
     * the same array counts the elements between them (not the bytes): a
     * ptrdiff_t, a signed whole number, here 0 or more. */
    int idx = (int)(c - s->pool.items);
    int target = creature_attack_target(&s->world, &s->pool, idx, &s->set);
    const char *verb = creature_is_hunter(c) ? "hunting" : "fighting";
    if (target < 0) {
        snprintf(out, size, "%s", verb);
        return;
    }
    char name[16];
    name_from_id(s->pool.items[target].id, name, sizeof(name));
    snprintf(out, size, "%s %s", verb, name);
}

/* Resting: why, as far as its state tells. "Not hungry" is energy above half
 * of what mating needs, the same measure its own brain senses. */
static const char *rest_text(const Sim *s, const Creature *c)
{
    bool fed = c->energy > 0.5f * creature_mate_needs(c, &s->set);
    if (fed && food_beside(&s->world, c)) {
        return "resting beside food: not hungry";
    }
    return fed ? "resting: not hungry" : "resting";
}

/* The slot of the living creature with this id within 3 cells of c, on the
 * ground or in the air, or -1: a fight is always close. */
static int nearby_id(const Sim *s, const Creature *c, uint32_t id)
{
    if (id == INTENT_NOBODY) {
        return -1;
    }
    for (int dy = -3; dy <= 3; dy++) {
        for (int dx = -3; dx <= 3; dx++) {
            int cell = world_idx(&s->world, c->x + dx, c->y + dy);
            int32_t o = s->world.occupant[cell];
            if (o >= 0 && s->pool.items[o].alive && s->pool.items[o].id == id) {
                return o;
            }
            for (int k = 0; k < SKY_LAYERS; k++) {
                if (s->world.sky[k] != NULL) {
                    int32_t a = s->world.sky[k][cell];
                    if (a >= 0 && s->pool.items[a].alive &&
                        s->pool.items[a].id == id) {
                        return a;
                    }
                }
            }
        }
    }
    return -1;
}

/* What it is eating: the newest meal in its history that told what it was,
 * else the bite it would take now. */
static const char *eating_text(const Sim *s, const Creature *c,
                               const IntentStep *st, int n)
{
    int food = INTENT_FOOD_SOME;
    for (int i = 0; i < n && food == INTENT_FOOD_SOME; i++) {
        if (st[i].flags & IN_ATE) {
            food = st[i].food;
        }
    }
    if (food == INTENT_FOOD_SOME) {
        int idx = (int)(c - s->pool.items);
        BiteChoice b = creature_bite_choice(&s->world, &s->pool, idx, &s->set);
        food = b.kind == BITE_PLANT    ? (b.plankton ? INTENT_FOOD_PLANKTON
                                          : b.fruit  ? INTENT_FOOD_FRUIT
                                                     : INTENT_FOOD_LEAVES)
               : b.kind == BITE_CARRION ? INTENT_FOOD_CARRION
               : b.kind == BITE_FISH    ? INTENT_FOOD_FISH
                                        : INTENT_FOOD_SOME;
    }
    switch (food) {
    case INTENT_FOOD_LEAVES:
        return "grazing";
    case INTENT_FOOD_FRUIT:
        return "eating fruit";
    case INTENT_FOOD_PLANKTON:
        return "grazing on plankton";
    case INTENT_FOOD_CARRION:
        return "feeding on a carcass";
    case INTENT_FOOD_FISH:
        return "catching fish";
    default:
        return "eating";
    }
}

/* A fight it is in, struck this tick or lately: named by whom it struck last,
 * when that one is still close. */
static void fight_text(const Sim *s, const Creature *c, const IntentStep *st,
                       int n, char *out, size_t size)
{
    if (c->current.kind == ACT_ATTACK) {
        attack_text(s, c, out, size);
        if (strchr(out, ' ') != NULL) {
            return; /* it has a name */
        }
    }
    const char *verb = creature_is_hunter(c) ? "hunting" : "fighting";
    for (int i = 0; i < n; i++) {
        int t = nearby_id(s, c, st[i].target);
        if (t >= 0) {
            char name[16];
            name_from_id(s->pool.items[t].id, name, sizeof(name));
            snprintf(out, size, "%s %s", verb, name);
            return;
        }
    }
    snprintf(out, size, "%s", verb);
}

/* Struck lately by someone, not striking back: running when it moved in the
 * newest 2 ticks, else under attack, with the attacker's name while close. */
static void hit_text(const Sim *s, const Creature *c, const IntentStep *st,
                     int n, char *out, size_t size)
{
    bool ran = n > 1 && (st[0].x != st[1].x || st[0].y != st[1].y);
    if (c->hits_taken > 0) {
        const Hit *last = &c->recent_hits[(c->hits_taken - 1) % HITS_KEPT];
        int by = nearby_id(s, c, last->by);
        if (by >= 0) {
            char name[16];
            name_from_id(s->pool.items[by].id, name, sizeof(name));
            snprintf(out, size, "%s %s", ran ? "running from" : "attacked by",
                     name);
            return;
        }
    }
    snprintf(out, size, "%s", ran ? "running away" : "licking its wounds");
}

/* The territorial drive's warning, from either side (rules 14): "warning off
 * X" while its own warning is out, "warned off by X" while a neighbour's is
 * out on it. True when it wrote one. A fight or a hit says more, so the
 * caller asks this only outside them. */
static bool warning_text(const Sim *s, int idx, char *out, size_t size)
{
    char name[16];
    int warned = territory_warned(&s->pool, idx, &s->set);
    if (warned >= 0) {
        name_from_id(s->pool.items[warned].id, name, sizeof(name));
        snprintf(out, size, "warning off %s", name);
        return true;
    }
    int by = territory_warner(&s->world, &s->pool, idx, &s->set);
    if (by >= 0) {
        name_from_id(s->pool.items[by].id, name, sizeof(name));
        snprintf(out, size, "warned off by %s", name);
        return true;
    }
    return false;
}

/* Wind below this reads as worn out (the longer fights plan, Task 6). */
#define WORN_OUT_WIND 0.25f

/* An animal engaged in a fight (fight.h), from the real state: held in talons
 * or jaws, holding its prey, breaking away (a move in a fight), holding off
 * (braced: it rested in the fight), worn out (little wind left). True when it
 * wrote one; an engaged animal doing none of these says what its goal says. */
static bool engaged_text(const Sim *s, const Creature *c, int idx, char *out,
                         size_t size)
{
    int o = fight_opponent(&s->world, &s->pool, idx, &s->set);
    if (o < 0) {
        return false;
    }
    char name[16];
    name_from_id(s->pool.items[o].id, name, sizeof(name));
    int held = fight_grip_at(&s->pool, o, idx);
    int holds = fight_grip_at(&s->pool, idx, o);
    if (held == GRIP_TALONS) {
        snprintf(out, size, "in the talons of %s", name);
    } else if (held == GRIP_JAWS) {
        snprintf(out, size, "in the jaws of %s", name);
    } else if (holds == GRIP_TALONS) {
        snprintf(out, size, "gripping %s", name);
    } else if (holds == GRIP_JAWS) {
        snprintf(out, size, "holding %s in its jaws", name);
    } else if (c->current.kind == ACT_MOVE) {
        snprintf(out, size, "breaking away from %s", name);
    } else if (c->braced) {
        snprintf(out, size, "holding off %s", name);
    } else if (c->wind < WORN_OUT_WIND) {
        snprintf(out, size, "worn out, fighting %s", name);
    } else {
        return false;
    }
    return true;
}

void doing_text(const Sim *s, const Creature *c, char *out, size_t size)
{
    int idx = (int)(c - s->pool.items);
    IntentStep st[INTENT_KEEP];
    int n = intents_recent(&s->intents, idx, c->id, s->tick, st, INTENT_KEEP);
    int goal = intents_goal(&s->intents, idx, c->id, s->tick);
    bool alone = n == 0 || goal < 0;
    if (alone) {
        /* No history (a test's creature, the tick after a load): this tick
         * alone, as its newest step would have been kept. */
        st[0] = intent_step_now(s, idx);
        /* Alone, a meal counts only with the bite that took it: a newborn's
         * since_meal is 0 too. */
        if (c->current.kind == ACT_BITE && c->since_meal <= 1) {
            st[0].flags |= IN_ATE;
        } else {
            st[0].flags &= (uint8_t)~IN_ATE;
        }
        n = 1;
        goal = (int)intent_classify(s, c, st, n);
    }
    if (goal != GOAL_SLEEP && c->driven == DRIVEN_NOW) {
        snprintf(out, size, "driven off by a herd");
        return;
    }
    if (goal != GOAL_SLEEP && engaged_text(s, c, idx, out, size)) {
        return;
    }
    if (goal != GOAL_FIGHT && goal != GOAL_HIT && goal != GOAL_SLEEP &&
        warning_text(s, idx, out, size)) {
        return;
    }
    const char *text = "resting";
    switch (goal) {
    case GOAL_SLEEP:
        if (c->hibernating) {
            text = "hibernating";
        } else if (s->pool.light < DARK_BELOW) {
            text = "asleep for the night";
        } else {
            text = "napping";
        }
        break;
    case GOAL_FIGHT:
        fight_text(s, c, st, n, out, size);
        return;
    case GOAL_HIT:
        hit_text(s, c, st, n, out, size);
        return;
    case GOAL_FLEE:
        text = "fleeing an attack";
        break;
    case GOAL_EAT:
        text = eating_text(s, c, st, n);
        break;
    case GOAL_MATE:
        /* Courting someone close, this tick or the last (B9): named. */
        if (c->court_ticks > 0 && (uint32_t)(s->pool.now - c->court_at) <= 1) {
            int with = nearby_id(s, c, c->court_with);
            if (with >= 0) {
                char name[16];
                name_from_id(s->pool.items[with].id, name, sizeof(name));
                snprintf(out, size, "courting %s", name);
                return;
            }
        }
        text = "looking for a mate";
        break;
    case GOAL_TO_FOOD:
        /* Held (goal.h), it is the place it remembers; read from its steps,
         * only that it is closing on it. */
        text = c->aim.kind == AIM_FOOD ? "going to the meal place it remembers"
                                       : "walking to food";
        break;
    case GOAL_TO_HOME:
        text = c->aim.to.x == c->home_x && c->aim.to.y == c->home_y
                   ? "heading home to sleep"
                   : "going to sleep with its herd";
        break;
    case GOAL_TO_HERD:
        text = "going to its herd";
        break;
    case GOAL_TO_SEASON:
        /* The season's name is a constant string (years.h); %s copies it. */
        snprintf(out, size, c->aim.paused ? "grazing on its way to its %s grounds"
                                          : "heading to its %s grounds",
                 years_season(s->tick, s->set.ticks_per_year));
        return;
    case GOAL_TO_QUARRY: {
        /* Its quarry by name, while its slot still holds it (the id tells). */
        int q = c->aim.quarry_slot;
        if (q >= 0 && q < s->pool.capacity && s->pool.items[q].alive &&
            s->pool.items[q].id == c->aim.quarry_id) {
            char name[16];
            name_from_id(s->pool.items[q].id, name, sizeof(name));
            if (c->aim.grudge == CHARGE_HERD) {
                snprintf(out, size, "its herd drives off %s", name);
                return;
            }
            snprintf(out, size, c->aim.shared ? "hunting %s with its family" : "hunting %s",
                     name);
            return;
        }
        text = "hunting";
        break;
    }
    case GOAL_SEARCH:
        text = "searching for food";
        break;
    case GOAL_TRAVEL:
        text = "travelling";
        break;
    case GOAL_WANDER:
        /* One step cannot tell wandering about one place from travelling
         * far: that takes the history a load or a new world has not got yet
         * (the restore the watch study, 2026-12-19). Said plainly until the
         * first tick gives it some. */
        text = alone ? "on the move" : "wandering";
        break;
    case GOAL_LOOK:
        text = "looking around";
        break;
    default:
        text = rest_text(s, c);
        break;
    }
    snprintf(out, size, "%s", text);
}

bool doing_grudge_text(const Sim *s, const Creature *c, char *out, size_t size)
{
    out[0] = '\0';
    const Creature *k = grudge_killer(&s->pool, c);
    if (k == NULL || (c->aim.kind == AIM_QUARRY && c->aim.grudge != CHARGE_NONE)) {
        return false; /* going at it, the line on what it does says so */
    }
    char name[16];
    name_from_id(k->id, name, sizeof(name));
    snprintf(out, size, "remembers %s, its %s's killer", name,
             c->grudge.held == GRUDGE_FATHER ? "father" : "mother");
    return true;
}

int doing_remembering(const Sim *s, uint32_t dead)
{
    int n = 0;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive || c->grudge.held == GRUDGE_NONE) {
            continue;
        }
        n += (c->grudge.held == GRUDGE_FATHER ? c->father : c->mother) == dead;
    }
    return n;
}

void doing_remember_text(int young, uint32_t killer, char *out, size_t size)
{
    out[0] = '\0';
    if (young <= 0) {
        return;
    }
    char name[16];
    name_from_id(killer, name, sizeof(name));
    if (young == 1) { /* no number for one: "Its young one", not "Its 1 young" */
        snprintf(out, size, "Its young one will remember %s", name);
    } else {
        snprintf(out, size, "Its %d %s will remember %s", young,
                 plural(young, "young", "young"), name);
    }
}
