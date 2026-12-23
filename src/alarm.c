#include "alarm.h"

#include <math.h> /* sqrtf, ceilf */

#include "brain.h"
#include "chronicle.h"
#include "genome.h"
#include "grudge.h" /* DRIVEN_NOW */

/* A fear below this is none: twelve twelfths taken off 1 leave a rounding
 * crumb, not exactly 0. */
#define DANGER_MIN 1e-4f
/* Cells at which an attack remembered reads half as near (SENSE_DANGER_NEAR). */
#define DANGER_NEAR_HALF 32.0f
/* What the senses read at most. Not 1, as other senses: a founder's other
 * weights are random, and through 78 of them the rest of what it senses pushes a
 * hidden value up or down by about 1.7 (worked out from weight_start_spread).
 * Against weights that stop at 4, a sense of 1 was drowned in 3 of 10 animals
 * (2026-12-04); a fright is louder than a view. */
#define DANGER_LOUD 2.0f
/* view_clarity is 0 from this many sights on (creature.c's VIEW_REACH): where
 * the search may stop because nothing farther can be noticed. */
#define CLARITY_ENDS 2.5f

/* One step in each heading, in HEADING_ order, as in creature.c. */
static const int AHEAD_X[HEADING_COUNT] = {0, 1, 0, -1};
static const int AHEAD_Y[HEADING_COUNT] = {-1, 0, 1, 0};

int alarm_area(const World *w, const Creature *c)
{
    if (c->up > 0) {
        return AREA_SKY;
    }
    if (creature_sea_body(c) ||
        w->terrain[world_idx(w, c->x, c->y)] == TERRAIN_WATER) {
        return AREA_SEA;
    }
    return AREA_LAND;
}

float alarm_sight(const World *w, const Creature *c, int x, int y, float light,
                  const Settings *s)
{
    if (creature_asleep(c)) {
        return 0.0f;
    }
    int dx = wrapped_delta(c->x, x, w->w);
    int dy = wrapped_delta(c->y, y, w->h);
    float d = sqrtf((float)(dx * dx + dy * dy));
    float clear = view_clarity(d, creature_view_sight(c, light, s));
    if (clear <= 0.0f || d <= 0.0f) {
        return clear;
    }
    /* How far in front it lies: the cosine of the angle from the heading, 1
     * ahead, 0 to the side, -1 straight behind. In front and to the side it is
     * seen in full; from the side round to behind, evenly less. */
    float front = (float)(dx * AHEAD_X[c->heading] + dy * AHEAD_Y[c->heading]) / d;
    if (front < 0.0f) {
        clear *= 1.0f + front * (1.0f - s->notice_behind);
    }
    return clear;
}

float alarm_sound(const Creature *c, float d, bool killed, const Settings *s)
{
    if (creature_asleep(c) && c->hibernating) {
        return 0.0f;
    }
    return view_clarity(d, killed ? s->kill_loudness : s->hit_loudness);
}

bool alarm_scare(Creature *c, int x, int y, float how)
{
    if (how < DANGER_MIN || how <= c->danger) {
        return false;
    }
    c->danger = how;
    c->danger_x = x;
    c->danger_y = y;
    return true;
}

float alarm_fade(float danger, const Settings *s)
{
    float left = danger - 1.0f / (float)s->danger_ticks;
    return left < DANGER_MIN ? 0.0f : left;
}

/* Whether something of this chance happens. Draws only when it is in doubt. */
static bool happens(float chance, Rng *r)
{
    return chance >= 1.0f || (chance > 0.0f && rng_unit(r) < chance);
}

/* One hit, as those around it meet it. */
typedef struct {
    const Creature *attacker, *target;
    int areas; /* AREA_ bits it can be noticed in */
    bool killed;
} Attack;

/* Whether c notices attack k: how much it was scared, 0 for not at all. */
static float noticed(const World *w, const Pool *p, const Creature *c,
                     const Attack *k, const Settings *s, Rng *r)
{
    if (c == k->attacker || c == k->target || c->health <= 0.0f ||
        (alarm_area(w, c) & k->areas) == 0) {
        return 0.0f;
    }
    const Creature *t = k->target;
    float seen = alarm_sight(w, c, t->x, t->y, p->light, s);
    int dx = wrapped_delta(c->x, t->x, w->w);
    int dy = wrapped_delta(c->y, t->y, w->h);
    float heard =
        alarm_sound(c, sqrtf((float)(dx * dx + dy * dy)), k->killed, s);
    if (seen <= 0.0f && heard <= 0.0f) {
        return 0.0f;
    }
    /* The dear test last: kinship compares whole genomes. */
    if (pool_kinship(p, c, k->attacker) >= s->kin_sense) {
        return 0.0f;
    }
    float clear = happens(seen, r) ? seen : 0.0f;
    if (heard > clear && happens(heard, r)) {
        clear = heard;
    }
    /* The square root: still 1 for the clearest, and 0 for nothing, smoothly
     * between, but something half made out scares more than half. Noticed at a
     * clarity of 0.3, the middle case, a fear of 0.3 was gone in 4 ticks, 2 of
     * them spent turning round. */
    return sqrtf(clear);
}

/* Who was scared by one attack, as the search goes on. */
typedef struct {
    int fresh; /* scared, who were not before, hunters not counted */
    Creature *most; /* the most scared of them */
    int scared; /* scared, who were not before, hunters too */
} Scared;

/* The search's reach in cells: past it the clarity of everything is 0. A
 * square of at most the map's size, so no cell is met twice round the wrap. */
static int reach_of(float cells, int size)
{
    int reach = (int)ceilf(CLARITY_ENDS * cells);
    return reach < size / 2 ? reach : size / 2;
}

/* Everyone on one grid within the reach, in row order. */
static void search(const World *w, Pool *p, const int32_t *grid, float cells,
                   const Attack *k, const Settings *s, Rng *r, Scared *out)
{
    int rx = reach_of(cells, w->w), ry = reach_of(cells, w->h);
    /* On an even side the cell half way round is both +n/2 and -n/2 away. */
    int last_x = 2 * rx == w->w ? rx - 1 : rx;
    int last_y = 2 * ry == w->h ? ry - 1 : ry;
    for (int dy = -ry; dy <= last_y; dy++) {
        int row = world_wrap(k->target->y + dy, w->h) * w->w;
        for (int dx = -rx; dx <= last_x; dx++) {
            int slot = grid[row + world_wrap(k->target->x + dx, w->w)];
            if (slot < 0) {
                continue;
            }
            Creature *c = &p->items[slot];
            float how = noticed(w, p, c, k, s, r);
            bool calm = c->danger <= 0.0f;
            if (!alarm_scare(c, k->target->x, k->target->y, how)) {
                continue;
            }
            creature_wake(c);
            if (!calm) {
                continue;
            }
            out->scared++;
            if (!creature_is_hunter(c)) {
                out->fresh++;
                if (out->most == NULL || c->danger > out->most->danger) {
                    out->most = c;
                }
            }
        }
    }
}

int alarm_attack(const World *w, Pool *p, int attacker, int target, bool killed,
                 const Settings *s, Rng *r)
{
    Attack k = {.attacker = &p->items[attacker], .target = &p->items[target],
                .killed = killed};
    /* A dive is an attack in two areas: the sky it comes from and the ground
     * or the sea it ends on. */
    k.areas = alarm_area(w, k.attacker) | alarm_area(w, k.target);
    Scared out = {0, NULL, 0};
    float loud = killed ? s->kill_loudness : s->hit_loudness;
    float sight = (float)s->sight_max;
    if (k.areas & (AREA_LAND | AREA_SEA)) {
        search(w, p, w->occupant, sight > loud ? sight : loud, &k, s, r, &out);
    }
    if (k.areas & AREA_SKY) {
        float up = sight * s->aloft_sight;
        search(w, p, w->sky[SKY_LOW], up > loud ? up : loud, &k, s, r, &out);
    }
    if (out.fresh >= SCATTER_MIN) {
        chronicle_note(p->chronicle, out.most,
                       (LifeEvent){.tick = p->now, .kind = LIFE_SCATTERED,
                                   .other_id = k.attacker->id, .value = out.fresh});
    }
    return out.scared;
}

void alarm_sense(const World *w, const Creature *c, float danger, int x, int y,
                 Senses *out)
{
    if (danger <= 0.0f) {
        return;
    }
    /* A hunter driven off by a herd (grudge.h) reads it as its prey would. */
    bool meal = creature_is_hunter(c) && c->driven != DRIVEN_NOW;
    float loud = meal ? -DANGER_LOUD : DANGER_LOUD;
    int dx = wrapped_delta(c->x, x, w->w);
    int dy = wrapped_delta(c->y, y, w->h);
    int right = (c->heading + 1) % HEADING_COUNT;
    int forward = dx * AHEAD_X[c->heading] + dy * AHEAD_Y[c->heading];
    int side = dx * AHEAD_X[right] + dy * AHEAD_Y[right];
    int side_size = side < 0 ? -side : side;
    /* Four equal quarters, and nothing from the one behind: a creature that
     * turns until it feels no side is facing away, and turning once from a
     * place behind it to one side would only bring it round again. */
    if (forward > 0 && forward >= side_size) {
        out->v[SENSE_DANGER_AHEAD] = loud;
    } else if (forward < 0 && -forward >= side_size) {
        /* behind */
    } else if (side > 0) {
        out->v[SENSE_DANGER_RIGHT] = loud;
    } else if (side < 0) {
        out->v[SENSE_DANGER_LEFT] = loud;
    }
    int forward_size = forward < 0 ? -forward : forward;
    int cells = forward_size > side_size ? forward_size : side_size;
    out->v[SENSE_DANGER_NEAR] = loud / (1.0f + (float)cells / DANGER_NEAR_HALF);
}
