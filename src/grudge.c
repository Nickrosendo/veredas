#include "grudge.h"

#include <stddef.h> /* NULL */
#include <stdlib.h> /* abs */

#include "alarm.h"
#include "chronicle.h"
#include "fight.h"
#include "genome.h"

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

/* The creature in slot avenger has killed c, its parent's killer: into its
 * story and the pool's ring for the notices. Changes no rule. */
static void note_avenged(Pool *p, int avenger, const Creature *c, uint8_t parent)
{
    Creature *a = &p->items[avenger];
    p->grudges_avenged++;
    p->avenges[p->avenges_total % AVENGES_KEPT] =
        (AvengeNote){.tick = p->now, .avenger = a->id, .killer = c->id, .parent = parent};
    p->avenges_total++;
    if (p->chronicle != NULL) {
        chronicle_note(p->chronicle, a,
                       (LifeEvent){.tick = p->now, .kind = LIFE_AVENGED,
                                   .other_id = c->id, .value = parent});
    }
}

int grudge_on_death(Pool *p, const Creature *c, bool killed, const Settings *s)
{
    if (!s->grudges) {
        return 0;
    }
    bool by_known = killed && c->hits_taken > 0;
    uint32_t by = by_known ? c->recent_hits[(c->hits_taken - 1) % HITS_KEPT].by : 0;
    int killer = -1;
    int avenger = -1;
    uint8_t avenged = GRUDGE_NONE;
    for (int i = 0; i < p->capacity; i++) {
        Creature *o = &p->items[i];
        if (!o->alive || o == c) {
            continue;
        }
        if (by_known && o->id == by) {
            /* At 0 health it is dying in this same tick: nobody is left to
             * hold a grudge against. */
            killer = o->health > 0.0f ? i : -1;
            avenger = i;
            avenged = o->grudge.against == c->id ? o->grudge.held : GRUDGE_NONE;
        }
        if (o->grudge.held != GRUDGE_NONE && o->grudge.against == c->id) {
            o->grudge = (Grudge){0};
        }
    }
    if (avenged != GRUDGE_NONE) {
        note_avenged(p, avenger, c, avenged);
    }
    if (killer < 0 || (avenged != GRUDGE_NONE && !s->grudge_feud)) {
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

bool grudge_bold(const Creature *c, const Settings *s)
{
    return c->aim.kind == AIM_QUARRY && c->aim.grudge != CHARGE_NONE &&
           c->health >= 0.5f * creature_max_health(c, s);
}

/* How many steps apart two creatures stand on the wrapped map. */
static int cells_between(const World *w, const Creature *a, const Creature *b)
{
    int dx = abs(wrapped_delta(a->x, b->x, w->w));
    int dy = abs(wrapped_delta(a->y, b->y, w->h));
    return dx > dy ? dx : dy;
}

static bool on_water(const World *w, const Creature *c)
{
    return w->terrain[world_idx(w, c->x, c->y)] == TERRAIN_WATER;
}

/* Whether o would go with c at killer k. The cheap tests first: kinship
 * compares whole genomes. */
static bool goes_along(const World *w, const Pool *p, const Creature *c,
                       const Creature *o, const Creature *k, const Settings *s)
{
    return o->alive && o != k && o->health > 0.0f && creature_grown(o) &&
           !creature_is_hunter(o) && !creature_asleep(o) &&
           o->aim.grudge == CHARGE_NONE && on_water(w, o) == on_water(w, c) &&
           (genome_body_likeness(&c->genome, &o->genome) >= s->herd_alike ||
            pool_kinship(p, c, o) >= s->herd_kin) &&
           pool_kinship(p, o, k) < s->family_peace;
}

int grudge_herd_round(const World *w, const Pool *p, int idx, const Settings *s,
                      int herd[GRUDGE_HERD_MAX])
{
    const Creature *c = &p->items[idx];
    const Creature *k = grudge_killer(p, c);
    if (k == NULL || k->up > 0 || c->up > 0 || k->health <= 0.0f ||
        k->driven != DRIVEN_NOT || !creature_grown(c) || creature_is_hunter(c) ||
        cells_between(w, c, k) > s->grudge_herd_cells) {
        return 0;
    }
    int n = 0;
    herd[n++] = idx;
    float size = creature_size(c, s);
    for (int dy = -s->grudge_round; dy <= s->grudge_round; dy++) {
        for (int dx = -s->grudge_round; dx <= s->grudge_round; dx++) {
            int slot = w->occupant[world_idx(w, c->x + dx, c->y + dy)];
            /* n stays within the square's cells, 49 at the setting's top of 3:
             * a world narrower than the square would meet one twice, hence
             * the test. */
            if (slot < 0 || slot == idx || n >= GRUDGE_HERD_MAX ||
                !goes_along(w, p, c, &p->items[slot], k, s)) {
                continue;
            }
            herd[n++] = slot;
            size += creature_size(&p->items[slot], s);
        }
    }
    return n >= s->grudge_herd_min && size >= creature_size(k, s) ? n : 0;
}

int grudge_closing(const World *w, const Pool *p, int killer)
{
    const Creature *k = &p->items[killer];
    int n = 0;
    for (int dy = -GRUDGE_CLOSE; dy <= GRUDGE_CLOSE; dy++) {
        for (int dx = -GRUDGE_CLOSE; dx <= GRUDGE_CLOSE; dx++) {
            int slot = w->occupant[world_idx(w, k->x + dx, k->y + dy)];
            if (slot < 0 || slot == killer) {
                continue;
            }
            const Creature *o = &p->items[slot];
            n += o->alive && o->health > 0.0f && o->aim.kind == AIM_QUARRY &&
                 o->aim.grudge == CHARGE_HERD && o->aim.quarry_id == k->id;
        }
    }
    return n;
}

void grudge_drive_off(Pool *p, int killer, int x, int y)
{
    Creature *k = &p->items[killer];
    int other = k->fight_slot;
    if (other >= 0 && other < p->capacity && p->items[other].id == k->fight_with &&
        p->items[other].fight_slot == killer && p->items[other].fight_with == k->id) {
        fight_end(&p->items[other]);
    }
    fight_end(k);
    territory_forget(k);
    k->driven = DRIVEN_NOW;
    k->driven_at = p->now;
    alarm_scare(k, x, y, 1.0f);
    creature_wake(k);
    k->hold_left = 0; /* chooses again on its next turn, as after a hit */
    p->grudge_driven_off++;
}

void grudge_driven_fade(Creature *c, uint32_t now, const Settings *s)
{
    /* Unsigned: the true age even across the wrap of the date. */
    uint32_t age = now - c->driven_at;
    if (c->driven == DRIVEN_NOW && age >= (uint32_t)s->grudge_driven_ticks) {
        c->driven = DRIVEN_RESTING;
    }
    if (c->driven == DRIVEN_RESTING && age >= (uint32_t)s->grudge_driven_rest) {
        c->driven = DRIVEN_NOT;
    }
}
