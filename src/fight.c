#include "fight.h"

#include <stdlib.h> /* abs */

#include "alarm.h" /* alarm_scare */

float fight_cap(float attacker_size, float target_size, bool dive,
                const Settings *s)
{
    if (dive) {
        return s->fight_dive_cap; /* the weight of a fall behind it */
    }
    /* The size ratio, attacker to target. A target of no size at all would
     * divide by 0: it counts as dwarfed, unless the attacker has none either,
     * when the two are even. */
    float ratio = 1.0f;
    if (target_size > 0.0f) {
        ratio = attacker_size / target_size;
    } else if (attacker_size > 0.0f) {
        ratio = s->fight_big_ratio;
    }
    /* The big end is tested first: with fight_big_ratio at its lowest, 1, the
     * straight line below would divide by big_ratio - 1 = 0. */
    if (ratio >= s->fight_big_ratio) {
        return s->fight_hit_cap_big;
    }
    if (ratio <= 1.0f) {
        return s->fight_hit_cap;
    }
    float along = (ratio - 1.0f) / (s->fight_big_ratio - 1.0f); /* 0..1 */
    return s->fight_hit_cap + along * (s->fight_hit_cap_big - s->fight_hit_cap);
}

int fight_opponent(const World *w, const Pool *p, int idx, const Settings *s)
{
    const Creature *c = &p->items[idx];
    /* No fight is told by the slot, -1, not by fight_with 0: ids start at 0,
     * so 0 is the first founder's real id. */
    if (c->fight_slot < 0 || c->fight_slot >= p->capacity) {
        return -1;
    }
    /* The id as well as the slot, as for courted_partner: a slot is reused by
     * the next birth after a death, and a newborn there must never be struck
     * for what the dead one did. */
    const Creature *o = &p->items[c->fight_slot];
    if (!o->alive || o->id != c->fight_with || o->health <= 0.0f) {
        return -1;
    }
    /* Unsigned subtraction gives the true distance in ticks even across the
     * counter's wrap at 2^32, as for the hit ring. fight_quiet is checked to
     * be 0 or more when settings load, so the cast loses nothing. */
    if (p->now - c->fight_at > (uint32_t)s->fight_quiet) {
        return -1;
    }
    /* A fight is on the ground: a flyer taking to the air leaves it. */
    if (c->up > 0 || o->up > 0) {
        return -1;
    }
    /* Side by side, diagonals included, over the wrapped world: the bigger
     * of the two distances (the Chebyshev distance) is 1. */
    int dx = abs(wrapped_delta(c->x, o->x, w->w));
    int dy = abs(wrapped_delta(c->y, o->y, w->h));
    if ((dx > dy ? dx : dy) != 1) {
        return -1;
    }
    return c->fight_slot;
}

void fight_join(Pool *p, int a, int b)
{
    if (a == b) {
        return; /* never its own opponent: only in a world one cell across */
    }
    Creature *x = &p->items[a];
    Creature *y = &p->items[b];
    /* Each side keeps its grip only while it fights the same animal. a's
     * landed hit now grips with talons if a struck from the air, with jaws if
     * a is a sea hunter that bit a sea animal. Read before the links change;
     * the numbers are 0 to 2, so they fit the uint8_t. */
    int x_grip = fight_grip_at(p, a, b);
    if (x->up > 0) {
        x_grip = GRIP_TALONS;
    } else if (x_grip == GRIP_NONE && creature_is_hunter(x) &&
               creature_sea_body(x) && creature_sea_body(y)) {
        x_grip = GRIP_JAWS;
    }
    int y_grip = fight_grip_at(p, b, a);
    x->fight_grip = (uint8_t)x_grip;
    y->fight_grip = (uint8_t)y_grip;
    x->fight_with = y->id;
    x->fight_slot = b;
    x->fight_at = p->now;
    y->fight_with = x->id;
    y->fight_slot = a;
    y->fight_at = p->now;
}

void fight_end(Creature *c)
{
    c->fight_with = 0;
    c->fight_slot = -1;
    c->fight_grip = GRIP_NONE;
}

int fight_grip_at(const Pool *p, int idx, int slot)
{
    const Creature *c = &p->items[idx];
    bool same = c->fight_slot == slot && slot >= 0 &&
                c->fight_with == p->items[slot].id;
    return same ? c->fight_grip : GRIP_NONE;
}

float fight_hit_share(const Creature *c)
{
    return 0.5f + 0.5f * c->wind;
}

/* How fast c can get away or follow: its speed, halved out of wind. */
static float fight_speed(const Creature *c, const Settings *s)
{
    return creature_speed(c, s) * (0.5f + 0.5f * c->wind);
}

float fight_escape_chance(const Creature *c, const Creature *o,
                          const Settings *s)
{
    float v = fight_speed(c, s);
    float u = fight_speed(o, s);
    float vv = v * v, uu = u * u;
    if (vv + uu <= 0.0f) {
        return 0.5f; /* neither can move: even, rather than 0 / 0 */
    }
    return vv / (vv + uu);
}

void territory_warn(Pool *p, int owner, int stranger)
{
    Creature *o = &p->items[owner];
    Creature *t = &p->items[stranger];
    o->warn_with = t->id;
    o->warn_slot = stranger;
    o->warn_at = p->now;
    /* 1, the clearest fear an attack can give: the owner is right beside it.
     * alarm_scare keeps a greater fear it already has. */
    alarm_scare(t, o->x, o->y, 1.0f);
    creature_wake(t);
    t->hold_left = 0; /* chooses again on its next turn, as after a hit */
}

void territory_forget(Creature *c)
{
    c->warn_with = 0;
    c->warn_slot = -1;
}

int territory_warned(const Pool *p, int idx, const Settings *s)
{
    const Creature *c = &p->items[idx];
    if (s->territory_grace <= 0 || c->warn_slot < 0 || c->warn_slot >= p->capacity) {
        return -1;
    }
    /* Unsigned: the true distance in ticks, as for fight_at. */
    if (p->now - c->warn_at > 2u * (uint32_t)s->territory_grace) {
        return -1;
    }
    const Creature *t = &p->items[c->warn_slot];
    if (!t->alive || t->id != c->warn_with) {
        return -1;
    }
    return c->warn_slot;
}

int territory_warner(const World *w, const Pool *p, int idx, const Settings *s)
{
    const Creature *c = &p->items[idx];
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            /* world_idx wraps round the world's edges. */
            int other = w->occupant[world_idx(w, c->x + dx, c->y + dy)];
            if (other >= 0 && other != idx && territory_warned(p, other, s) == idx) {
                return other;
            }
        }
    }
    return -1;
}
