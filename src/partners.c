#include "partners.h"

#include "genome.h" /* genome_kinship */

/* Whether o could be c's partner by kind, whatever either wishes now: another
 * grown animal drawn as the same one, or close family. own is c's kind. */
static bool of_its_kind(const Creature *c, int own, const Creature *o,
                        const Settings *set)
{
    if (o == c || !o->alive || o->age < (uint32_t)set->mate_age) {
        return false;
    }
    if (creature_kind(o) == own) {
        return true;
    }
    /* genome_kinship, not pool_kinship: the pool's cache belongs to the
     * thread that ticks the world, and this runs on the one that draws. */
    return genome_kinship(&c->genome, &o->genome) >= set->mate_kin_pass;
}

/* Whether the slot in this layer's cell holds a partner of c's kind. */
static bool cell_has_partner(const Sim *s, const int32_t *layer, int cell,
                             const Creature *c, int own)
{
    int slot = layer[cell];
    return slot >= 0 && of_its_kind(c, own, &s->pool.items[slot], &s->set);
}

PartnersNear partners_near(const Sim *s, const Creature *c)
{
    const Settings *set = &s->set;
    float fade_end = set->mate_kind_years * (float)set->ticks_per_year;
    if (!set->mate_same_kind || (float)s->tick < fade_end) {
        return PARTNERS_NOT_ASKED;
    }
    /* Ready: grown, fed enough, awake, and wishing to mate now (it tried
     * lately: act_mate sets mate_wish). Without the wish, half the grown
     * animals of a world have nobody of their kind in sight at any moment
     * (measured 2026-12-19), and the line would be noise. */
    if (c->age < (uint32_t)set->mate_age || !(c->health > 0.0f) ||
        !(c->energy > 0.0f) || c->energy < creature_mate_needs(c, set) ||
        c->mate_wish == 0 || creature_asleep(c)) {
        return PARTNERS_NOT_READY;
    }
    int reach = creature_sight(c, set);
    if (reach < set->mate_reach) {
        reach = set->mate_reach;
    }
    const World *w = &s->world;
    /* On a small world the square could wrap round onto itself; past half the
     * world it would only look at the same cells twice. */
    if (2 * reach + 1 > w->w) {
        reach = (w->w - 1) / 2;
    }
    if (2 * reach + 1 > w->h) {
        reach = (w->h - 1) / 2;
    }
    int own = creature_kind(c);
    for (int dy = -reach; dy <= reach; dy++) {
        for (int dx = -reach; dx <= reach; dx++) {
            int cell = world_idx(w, c->x + dx, c->y + dy);
            if (cell_has_partner(s, w->occupant, cell, c, own)) {
                return PARTNERS_NEAR;
            }
            for (int k = 0; k < SKY_LAYERS; k++) {
                if (w->sky[k] != NULL && cell_has_partner(s, w->sky[k], cell, c, own)) {
                    return PARTNERS_NEAR;
                }
            }
        }
    }
    return PARTNERS_NONE;
}

bool partners_lonely(PartnersWatch *w, const Sim *s, const Creature *c)
{
    bool same = w->known && w->id == c->id && s->tick >= w->tick;
    if (!same || s->tick != w->tick) {
        bool none = partners_near(s, c) == PARTNERS_NONE;
        if (!same || !w->none) {
            w->since = s->tick; /* a new run of PARTNERS_NONE starts here */
        }
        *w = (PartnersWatch){.id = c->id, .known = true, .tick = s->tick,
                             .since = w->since, .none = none};
    }
    return w->none && w->tick - w->since >= PARTNERS_STEADY;
}
