#include "grudge.h"

#include <stddef.h> /* NULL */

bool grudge_allowed(const Pool *p, const Creature *young, const Creature *killer,
                    const Settings *s)
{
    return young != killer && pool_kinship(p, young, killer) < s->family_peace;
}

const Creature *grudge_killer(const Pool *p, const Creature *c)
{
    int slot = c->grudge.slot;
    if (c->grudge.held == GRUDGE_NONE || slot < 0 || slot >= p->capacity) {
        return NULL;
    }
    const Creature *k = &p->items[slot];
    /* The id tells: the slot goes to the next birth once the killer is dead. */
    return k->alive && k->id == c->grudge.against ? k : NULL;
}

/* Which parent of o the creature with this id is, a GRUDGE_ value. A creature
 * with no parents has mother_slot -1, and its two ids then mean nothing (0 is
 * a real animal's id). */
static uint8_t parent_of(const Creature *o, uint32_t id)
{
    if (o->mother_slot < 0) {
        return GRUDGE_NONE;
    }
    return o->mother == id ? GRUDGE_MOTHER : o->father == id ? GRUDGE_FATHER : GRUDGE_NONE;
}

int grudge_on_death(Pool *p, const Creature *c, bool killed, const Settings *s)
{
    if (!s->grudges) {
        return 0;
    }
    bool by_known = killed && c->hits_taken > 0;
    uint32_t by = by_known ? c->recent_hits[(c->hits_taken - 1) % HITS_KEPT].by : 0;
    int killer = -1;
    bool avenged = false;
    for (int i = 0; i < p->capacity; i++) {
        Creature *o = &p->items[i];
        if (!o->alive || o == c) {
            continue;
        }
        if (by_known && o->id == by) {
            /* At 0 health it is dying in this same tick: nobody is left to
             * hold a grudge against. */
            killer = o->health > 0.0f ? i : -1;
            avenged = o->grudge.held != GRUDGE_NONE && o->grudge.against == c->id;
        }
        if (o->grudge.held != GRUDGE_NONE && o->grudge.against == c->id) {
            o->grudge = (Grudge){0};
        }
    }
    p->grudges_avenged += avenged; /* a measure, read by no rule */
    if (killer < 0 || (avenged && !s->grudge_feud)) {
        return 0;
    }
    int taken = 0;
    const Creature *k = &p->items[killer];
    for (int i = 0; i < p->capacity; i++) {
        Creature *o = &p->items[i];
        if (!o->alive || o == c || o->health <= 0.0f) {
            continue;
        }
        uint8_t parent = parent_of(o, c->id);
        /* The first stays while its killer lives; the kinship last: it is the
         * costly test. */
        if (parent == GRUDGE_NONE || grudge_killer(p, o) != NULL ||
            !grudge_allowed(p, o, k, s)) {
            continue;
        }
        o->grudge = (Grudge){.held = parent, .against = k->id, .slot = killer,
                             .since = p->now};
        taken++;
    }
    p->grudges_taken += (uint32_t)taken;
    return taken;
}
