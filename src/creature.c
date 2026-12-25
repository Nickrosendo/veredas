#include "creature.h"

#include <math.h>   /* powf, floorf, ceilf, lroundf, sqrtf */
#include <stdlib.h> /* malloc, free, abs */
#include <string.h> /* memset */

#include "alarm.h" /* alarm_attack, alarm_sense, alarm_fade */
#include "bigmem.h" /* bigmem_alloc */
#include "chronicle.h" /* chronicle_note, LIFE_ kinds */
#include "climate.h" /* climate_region, climate_region_hue */
#include "fight.h" /* fight_cap, fight_join, fight_opponent, ... (rules 14) */
#include "flora.h"
#include "plankton.h" /* carrion_add, CARRION_MIN, plant_gives_shade */
#include "rounding.h" /* round_half_away */
#include "tactics.h" /* tactics_note_hit */
#include "years.h" /* SEASON_SUMMER */
#include "goal.h" /* goal_cells */
#include "grudge.h" /* grudge_bold, DRIVEN_NOW */
#include "route.h" /* route_way, route_place */
#include "kind.h" /* creature_kind lives in kind.c; declared in creature.h */

/* One step in each heading, in HEADING_ order: north is up, which is
 * row y - 1. */
static const int STEP_X[HEADING_COUNT] = {0, 1, 0, -1};
static const int STEP_Y[HEADING_COUNT] = {-1, 0, 1, 0};

/* The eight neighbours of a cell, clockwise from north. */
static const int AROUND_X[8] = {0, 1, 1, 1, 0, -1, -1, -1};
static const int AROUND_Y[8] = {-1, -1, 0, 1, 1, 1, 0, -1};

bool pool_init(Pool *p, int capacity)
{
    *p = (Pool){0};
    if (capacity < 1) {
        return false;
    }
    /* sizeof(*p->items) is the size of one Creature, worked out by the
     * compiler from the pointer's type; it stays right if the type of
     * items ever changes. bigmem_alloc is malloc in large pages (bigmem.h). */
    p->items = bigmem_alloc((size_t)capacity * sizeof(*p->items));
    if (p->items == NULL) {
        return false;
    }
    /* The falling bodies are drawing's business: without them the world runs
     * the same, so a failure here is not the pool's (falls stays NULL). */
    p->falls = calloc(FALLS_KEPT, sizeof(*p->falls));
    p->capacity = capacity;
    pool_clear(p);
    return true;
}

float pool_follow_pay(const Pool *p, const Creature *c, const Settings *s)
{
    return c->id == p->followed ? 1.0f - s->follow_help : 1.0f;
}

void pool_clear(Pool *p)
{
    for (int i = 0; i < p->capacity; i++) {
        p->items[i] = (Creature){0};
        /* Each free slot points at the next; the last ends the list. */
        p->items[i].next_free = i + 1 < p->capacity ? i + 1 : -1;
    }
    p->free_head = 0;
    p->count = 0;
    p->next_id = 0;
    p->followed = NOBODY_FOLLOWED;
    pool_forget_kinship(p); /* ids start again from 0 */
    /* A new pool starts at noon, in full light, until the Sim says otherwise:
     * a pool made by hand (a test, a tool) would otherwise be at light 0, and
     * every creature in it near blind. */
    p->light = 1.0f;
    p->plant_eaters = 0;
    p->births_refused = 0;
    p->hunts_total = 0;
    p->births_total = 0;
    p->falls_total = 0;
    /* The struct's array itself, so this clears every cause, however many. */
    memset(p->deaths, 0, sizeof(p->deaths));
    memset(p->aim_ends, 0, sizeof(p->aim_ends));
    memset(p->aim_ticks, 0, sizeof(p->aim_ticks));
    p->aim_far_taken = p->aim_far_reached = 0;
}

void pool_count_plant_eaters(Pool *p, const Settings *s)
{
    int n = 0;
    for (int i = 0; i < p->capacity; i++) {
        if (p->items[i].alive &&
            creature_counts_as_plant_eater(&p->items[i], s)) {
            n++;
        }
    }
    p->plant_eaters = n;
}

/* One remembered kinship: the pair of ids, the lower first, and the answer. */
typedef struct {
    uint32_t lo, hi;
    float kin;
    bool used;
} KinEntry;

/* A table of 2^16 entries, each pair of ids always in the same one (its hash),
 * a newer pair overwriting an older: 1 MB, enough for every pair of
 * neighbours in a crowded world. A struct with a name, so creature.h can hold
 * a pointer to it without saying what is inside. */
#define KIN_CACHE_BITS 16
struct KinCache {
    KinEntry entry[1 << KIN_CACHE_BITS];
};

void pool_free(Pool *p)
{
    free(p->items);
    free(p->falls);
    free(p->kin_cache); /* free(NULL) does nothing */
    free(p->fan_cache);
    *p = (Pool){0};
}

bool pool_cache_kinship(Pool *p)
{
    if (p->kin_cache == NULL) {
        /* calloc zeroes what it gives: every entry starts unused. */
        p->kin_cache = calloc(1, sizeof(*p->kin_cache));
    }
    return p->kin_cache != NULL;
}

void pool_forget_kinship(Pool *p)
{
    if (p->kin_cache != NULL) {
        memset(p->kin_cache, 0, sizeof(*p->kin_cache));
    }
}

float pool_kinship(const Pool *p, const Creature *a, const Creature *b)
{
    /* p is const, but what kin_cache points to is not: a const struct holds a
     * pointer it may not change, while the memory behind that pointer may
     * change freely. The cache never changes an answer, only how fast it
     * comes, so the pool still looks the same to every reader. */
    struct KinCache *cache = p->kin_cache;
    if (cache == NULL) {
        return genome_kinship(&a->genome, &b->genome);
    }
    uint32_t lo = a->id < b->id ? a->id : b->id;
    uint32_t hi = a->id < b->id ? b->id : a->id;
    /* Multiplying by a large odd constant mixes the bits of the pair; the top
     * KIN_CACHE_BITS bits of the product pick the entry. */
    uint64_t key = ((uint64_t)hi << 32) | lo;
    uint64_t mixed = key * 0x9E3779B97F4A7C15ull;
    KinEntry *e = &cache->entry[mixed >> (64 - KIN_CACHE_BITS)];
    if (e->used && e->lo == lo && e->hi == hi) {
        return e->kin;
    }
    float kin = genome_kinship(&a->genome, &b->genome);
    *e = (KinEntry){lo, hi, kin, true};
    return kin;
}

const BirthNote *pool_birth(const Pool *p, uint32_t child)
{
    uint32_t kept = p->births_total < BIRTHS_KEPT ? p->births_total : BIRTHS_KEPT;
    uint32_t first = p->births_total - kept; /* the oldest kept, counted from 0 */
    /* Ids are given in birth order, so along the ring from its oldest entry
     * they rise: a binary search, 11 looks for 2048 entries instead of up to
     * 2048. lo and hi count from the oldest; the answer is in [lo, hi). */
    uint32_t lo = 0, hi = kept;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        const BirthNote *b = &p->births[(first + mid) % BIRTHS_KEPT];
        if (b->child == child) {
            return b;
        }
        if (b->child < child) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

int pool_spawn(Pool *p, World *w, int x, int y)
{
    return pool_spawn_body(p, w, x, y, false);
}

int pool_spawn_body(Pool *p, World *w, int x, int y, bool sea)
{
    return pool_spawn_as(p, w, x, y, (BodyKind){sea, false});
}

int pool_spawn_as(Pool *p, World *w, int x, int y, BodyKind body)
{
    int cell = world_idx(w, x, y);
    if (p->free_head < 0 || !world_ground_for(w, cell, body.sea, body.flyer) ||
        w->occupant[cell] >= 0) {
        return -1;
    }
    /* Take the first free slot off the list. */
    int idx = p->free_head;
    Creature *c = &p->items[idx];
    p->free_head = c->next_free;

    /* A compound literal assigned to *c: every field not named is 0
     * (false, 0.0f, ACT_REST). The coordinates are stored wrapped, the
     * same way world_idx sees them. */
    *c = (Creature){
        .alive = true,
        .next_free = -1,
        .id = p->next_id,
        .lineage = p->next_id,
        .x = cell % w->w,
        .y = cell / w->w,
        .heading = HEADING_NORTH,
        .level = LEVEL_START,
        .health = 1.0f,
        /* No mother, nobody courted: slots, and 0 is a real slot (B8, B9). */
        .mother_slot = -1,
        .court_slot = -1,
        .fight_slot = -1, /* no opponent (rules 14) */
        .warn_slot = -1,  /* has warned nobody */
        .wind = 1.0f,     /* born rested */
    };
    /* An unsigned counter: after 2^32 - 1 it wraps to 0, which is defined
     * in C (unlike signed overflow). At 1,000 births a second that takes
     * over 49 days. */
    p->next_id++;
    p->count++;
    w->occupant[cell] = idx;
    return idx;
}

/* Notes a death in the falling bodies' ring, over its oldest once it is full.
 * The body is copied whole (a struct assignment copies every byte, the genome
 * array included), and comes down to the ground: a flyer that dies up falls. */
static void note_fall(Pool *p, const Creature *c, DeathCause cause)
{
    if (p->falls == NULL) {
        return;
    }
    FallNote *f = &p->falls[p->falls_total % FALLS_KEPT];
    f->tick = p->now;
    f->body = *c;
    f->body.up = 0;
    f->by = c->hits_taken > 0 ? c->recent_hits[(c->hits_taken - 1) % HITS_KEPT].by : 0;
    f->cause = (uint8_t)cause;
    p->falls_total++;
}

void pool_kill(Pool *p, World *w, int idx, const Settings *s, DeathCause cause)
{
    Creature *c = &p->items[idx];
    if (!c->alive) {
        return;
    }
    note_fall(p, c, cause);
    int cell = world_idx(w, c->x, c->y);
    /* The body, plus whatever energy was left: a starved creature has none,
     * one killed by wounds may have plenty, and all of it lands on the cell. */
    float left = c->energy > 0.0f ? c->energy : 0.0f;
    carrion_add(w, cell, s->body_energy * creature_size(c, s) + left,
                c->level);
    /* A flyer that dies up falls: its sky cell is freed, its body lies on the
     * ground below, whatever the ground is. */
    creature_grid(w, c)[cell] = -1;
    c->alive = false;
    /* Put the slot at the front of the free list: the next spawn reuses
     * it. Its old contents stay until then, but alive is false. */
    c->next_free = p->free_head;
    p->free_head = idx;
    p->count--;
    p->deaths[cause]++;
}

/* The heading after turning: turns is 1 for right, 3 for left. heading
 * is promoted to int for the +, and the result, 0..3, fits back into a
 * uint8_t, which the cast says out loud. */
static uint8_t turned(uint8_t heading, int turns)
{
    return (uint8_t)((heading + turns) % HEADING_COUNT);
}

/* The cell one step from (x, y) in the given heading. */
static int cell_towards(const World *w, int x, int y, uint8_t heading)
{
    return world_idx(w, x + STEP_X[heading], y + STEP_Y[heading]);
}

bool creature_sea_body(const Creature *c)
{
    return c->genome.g[GENE_SWIM] >= SEA_FROM;
}

bool creature_flyer(const Creature *c)
{
    return c->genome.g[GENE_WINGS] >= AIR_FROM;
}

BodyKind genome_body(const Genome *g)
{
    return (BodyKind){g->g[GENE_SWIM] >= SEA_FROM, g->g[GENE_WINGS] >= AIR_FROM};
}

BodyKind creature_body_type(const Creature *c)
{
    return genome_body(&c->genome);
}

int creature_habitat(const Creature *c)
{
    if (creature_flyer(c)) {
        return HABITAT_AIR;
    }
    return creature_sea_body(c) ? HABITAT_SEA : HABITAT_LAND;
}

int32_t *creature_grid(const World *w, const Creature *c)
{
    /* w is a pointer to a const World, so its fields cannot be changed through
     * it; but the fields are pointers, and what they point at is not const.
     * Returning one hands out memory the caller may write, which is meant. */
    return c->up > 0 ? w->sky[c->up - 1] : w->occupant;
}

/* Whether a body could step onto this cell on the ground: ground that body can
 * stand on, with nobody on it. */
static bool cell_is_free(const World *w, int cell, BodyKind body)
{
    return world_ground_for(w, cell, body.sea, body.flyer) && w->occupant[cell] < 0;
}

/* Whether c could step onto this cell where it is now: on the ground as
 * cell_is_free says, in the air onto any sky cell with nobody on it. */
static bool can_enter(const World *w, const Creature *c, int cell)
{
    if (c->up > 0) {
        return w->sky[c->up - 1][cell] < 0;
    }
    return cell_is_free(w, cell, creature_body_type(c));
}

static float clamp01(float v)
{
    if (v < 0.0f) {
        return 0.0f;
    }
    return v > 1.0f ? 1.0f : v;
}

float creature_size(const Creature *c, const Settings *s)
{
    float gene = c->genome.g[GENE_SIZE];
    return s->size_min + gene * (s->birth_size_max - s->size_min) + c->grown;
}

bool creature_grown(const Creature *c)
{
    return c->age >= CREATURE_GROWN_AGE;
}

int bite_steps(float size)
{
    /* Compared as a float before converting: converting a float too large for
     * int is undefined behaviour, and size has no top. */
    if (size >= (float)VEG_MAX) {
        return VEG_MAX;
    }
    int steps = (int)(size + 0.5f);
    return steps < 1 ? 1 : steps;
}

float creature_speed(const Creature *c, const Settings *s)
{
    float gene = c->genome.g[GENE_SPEED];
    return s->speed_min + gene * (1.0f - s->speed_min);
}

int creature_sight(const Creature *c, const Settings *s)
{
    float gene = c->genome.g[GENE_SIGHT];
    /* + 0.5f then converting to int rounds to the nearest whole cell. */
    return 1 + (int)(gene * (float)(s->sight_max - 1) + 0.5f);
}

float creature_vision(const Creature *c, float light, const Settings *s)
{
    float eyes = c->genome.g[GENE_NIGHT_EYES];
    float seen = clamp01(light + (1.0f - light) * eyes * s->night_eye_power);
    return seen * clamp01(1.0f - s->night_glare * eyes * light);
}

int creature_sight_now(const Creature *c, float light, const Settings *s)
{
    float cells = (float)creature_sight(c, s) * creature_vision(c, light, s);
    int now = (int)(cells + 0.5f);
    return now > 1 ? now : 1;
}

float creature_max_health(const Creature *c, const Settings *s)
{
    return s->health_per_size * creature_size(c, s);
}

/* See creature.h. Floats, so a huge age gives a huge result and not a wrapped
 * one. */
float creature_aged(const Creature *c, const Settings *s)
{
    float gene = c->genome.g[GENE_AGEING];
    float rate = s->ageing_min_rate + (1.0f - s->ageing_min_rate) * gene;
    return (float)c->age * rate / s->ageing_span;
}

/* What age costs this creature per tick. e is how far it has aged
 * (creature_aged). Squared, so that the cost is small for most of a life and
 * then climbs until food cannot pay for it: a practical end set by genes and
 * food, not a tick that kills a healthy creature. Slow ageing is paid for from
 * birth. */
static float ageing_cost(const Creature *c, const Settings *s)
{
    float gene = c->genome.g[GENE_AGEING];
    float e = creature_aged(c, s);
    return s->ageing_upkeep * e * e + s->slow_ageing_upkeep * (1.0f - gene);
}

float creature_upkeep_cost(const Creature *c, const Settings *s)
{
    float digest = c->genome.g[GENE_LEAF] + c->genome.g[GENE_FRUIT] +
                   c->genome.g[GENE_MEAT];
    return s->upkeep_base + s->size_upkeep * creature_size(c, s) +
           s->speed_upkeep * creature_speed(c, s) +
           s->sight_upkeep * (float)creature_sight(c, s) +
           s->digest_upkeep * digest * digest + ageing_cost(c, s) +
           s->armour_upkeep * c->genome.g[GENE_ARMOUR] +
           s->weapon_upkeep * c->genome.g[GENE_WEAPON] +
           s->territory_upkeep * c->genome.g[GENE_TERRITORY] +
           s->night_eye_upkeep * c->genome.g[GENE_NIGHT_EYES] +
           s->learn_upkeep * c->genome.g[GENE_LEARN] +
           s->place_memory_upkeep * c->genome.g[GENE_PLACE_MEMORY] +
           s->wings_upkeep * c->genome.g[GENE_WINGS] +
           (s->stillness_hides ? s->stealth_upkeep * c->genome.g[GENE_STEALTH] : 0.0f);
}

int creature_place_span(const Creature *c, const Settings *s)
{
    return (int)(c->genome.g[GENE_PLACE_MEMORY] * (float)s->place_memory_max + 0.5f);
}

float creature_region_cost(const World *w, const Creature *c, const Settings *s)
{
    int region = climate_region(w, world_idx(w, c->x, c->y), s);
    if (region == REGION_COLD) {
        return s->cold_upkeep / creature_size(c, s);
    }
    if (region == REGION_HOT_DRY) {
        return s->heat_upkeep * creature_size(c, s);
    }
    return 0.0f;
}

bool creature_in_shade(const World *w, const Creature *c, const Settings *s)
{
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            /* world_idx wraps both axes, so the edge of the world has no edge. */
            int cell = world_idx(w, c->x + dx, c->y + dy);
            if (w->veg[cell] > 0 && plant_gives_shade(&w->plant[cell], s)) {
                return true;
            }
        }
    }
    return false;
}

bool creature_asleep(const Creature *c)
{
    return c->current.kind == ACT_SLEEP;
}

float creature_heat_cost(const World *w, const Creature *c, const Settings *s,
                         int season)
{
    if (season != SEASON_SUMMER || creature_in_shade(w, c, s)) {
        return 0.0f;
    }
    /* Deep water cools a body as shade does, and the sea has no trees. */
    if (w->terrain[world_idx(w, c->x, c->y)] == TERRAIN_WATER) {
        return 0.0f;
    }
    /* A hibernating body makes little heat of its own, and pays the same small
     * share of the sun as of its upkeep. A nap saves nothing here. */
    float share = creature_asleep(c) && c->hibernating ? s->sleep_upkeep : 1.0f;
    return s->summer_heat_upkeep * share;
}

float creature_step_extra(const World *w, const Creature *c, int cell,
                          const Settings *s)
{
    float legs = c->genome.g[GENE_LEGS];
    float swim = c->genome.g[GENE_SWIM];
    int region = climate_region(w, cell, s);
    /* A sea body pays the shallows' price in deep water too: deep water has no
     * region of its own, and the land's price there would charge a whale for
     * swimming. A land body never stands in deep water. */
    if (region == REGION_SHALLOW || w->terrain[cell] == TERRAIN_WATER) {
        return s->rough_step_cost * (1.0f - swim) + s->legs_step_cost * legs;
    }
    float on_land = s->swim_step_cost * swim;
    if (region == REGION_WET || region == REGION_HOT_DRY) {
        return s->rough_step_cost * (1.0f - legs) + on_land;
    }
    return s->legs_step_cost * legs + on_land;
}

/* How far apart two colours are, round the wheel: 0.98 and 0.01 are close. */
static float hue_distance(float a, float b)
{
    float d = fabsf(a - b);
    return d > 0.5f ? 1.0f - d : d;
}

float sight_reach(const Creature *seen, int seen_cell, const World *w,
                  const Settings *s)
{
    int region = climate_region(w, seen_cell, s);
    /* REGION_NONE is -1: used as an array index it would read outside the
     * table of colours, with nothing to stop it. Keeping still hides on any
     * ground, so it is worked out first. */
    float still = creature_stillness(seen, s);
    if (region == REGION_NONE) {
        return still;
    }
    float apart = hue_distance(seen->genome.g[GENE_HUE], climate_region_hue(region));
    float match = 1.0f - apart / s->camouflage_width;
    return still * (match > 0.0f ? 1.0f - s->camouflage * match : 1.0f);
}

float creature_stillness(const Creature *c, const Settings *s)
{
    if (!s->stillness_hides) {
        return 1.0f;
    }
    return 1.0f - c->genome.g[GENE_STEALTH] * (1.0f - c->pace);
}

void creature_note_pace(Creature *c, const Settings *s)
{
    /* A bool used as a number is 0 or 1: the walk is 1, anything else 0. */
    float walking = (float)(c->current.kind == ACT_MOVE);
    c->pace += s->pace_rate * (walking - c->pace);
}

float creature_unaware(const Creature *c)
{
    if (c->aim.kind == AIM_QUARRY && c->aim.grudge != CHARGE_NONE) {
        return 0.0f; /* going at a killer: it minds nothing else as much */
    }
    float worst = c->fear > c->danger ? c->fear : c->danger;
    return clamp01(1.0f - worst);
}

int creature_crowd(const World *w, const Creature *c, int radius)
{
    int own_cell = world_idx(w, c->x, c->y);
    int crowd = 0;
    for (int dy = -radius; dy <= radius; dy++) {
        for (int dx = -radius; dx <= radius; dx++) {
            int cell = world_idx(w, c->x + dx, c->y + dy);
            if (cell != own_cell && w->occupant[cell] >= 0) {
                crowd++;
            }
        }
    }
    return crowd;
}

float creature_crowd_cost(const World *w, const Creature *c, const Settings *s)
{
    if (s->crowd_upkeep <= 0.0f || c->up > 0) {
        return 0.0f; /* off, or up in the open air: no crowd to count */
    }
    int over = creature_crowd(w, c, s->crowd_radius) - s->crowd_free;
    return over > 0 ? s->crowd_upkeep * (float)over : 0.0f;
}

float creature_mate_needs(const Creature *c, const Settings *s)
{
    return s->mate_threshold * creature_size(c, s);
}

bool creature_can_hibernate(const Creature *c, const Settings *s)
{
    return c->energy >= s->hibernate_energy * creature_mate_needs(c, s);
}

float attack_chance(float a, float t, float k)
{
    return attack_odds(a, t, k, 0, 0.0f);
}

float attack_odds(float a, float t, float k, int others_recently,
                  float gang_bonus)
{
    return attack_odds_weighted(a, t, k, 1.0f + (float)others_recently * gang_bonus);
}

float creature_pack_help(const World *w, const Pool *p, const Creature *c,
                         const Creature *target, const Settings *s)
{
    float help = 0.0f;
    /* From the target to the striker: one side of the angle. */
    float ax = (float)wrapped_delta(target->x, c->x, w->w);
    float ay = (float)wrapped_delta(target->y, c->y, w->h);
    float alen = sqrtf(ax * ax + ay * ay);
    int reach = s->pack_cells;
    for (int dy = -reach; dy <= reach; dy++) {
        for (int dx = -reach; dx <= reach; dx++) {
            int slot = w->occupant[world_idx(w, target->x + dx, target->y + dy)];
            if (slot < 0) {
                continue;
            }
            const Creature *o = &p->items[slot];
            if (o == c || o == target || !o->alive || o->aim.kind != AIM_QUARRY ||
                o->aim.quarry_id != target->id || pool_kinship(p, c, o) < s->kin_sense) {
                continue;
            }
            /* cos of the angle at the target between striker and relative:
             * the dot product over both lengths. Both are at least one cell
             * off unless the striker is up above it (alen 0): then any
             * relative on it counts half. */
            float bx = (float)dx, by = (float)dy;
            float blen = sqrtf(bx * bx + by * by); /* at least 1: (0, 0) is the target */
            float cosine = alen > 0.0f ? (ax * bx + ay * by) / (alen * blen) : 0.0f;
            help += 0.5f * (1.0f - cosine);
        }
    }
    return help;
}

float attack_odds_weighted(float a, float t, float k, float weight)
{
    /* a^k / (a^k + t^k), divided through by a^k. Raising the ratio instead of
     * each size keeps this a real number for sizes far apart: 1000000^16
     * overflows a float to infinity, and infinity / infinity is NaN, which a
     * comparison with a random draw would quietly read as a miss for ever. */
    float t_over_a = 1.0f;
    if (a > 0.0f || t > 0.0f) { /* both 0 would divide 0 by 0: then, even odds */
        t_over_a = powf(t / a, k);
    }
    return weight / (weight + t_over_a);
}

int creature_others_recently(const Creature *target, uint32_t attacker,
                             uint32_t now, int window)
{
    uint32_t kept = target->hits_taken < HITS_KEPT ? target->hits_taken
                                                   : HITS_KEPT;
    int others = 0;
    for (uint32_t i = 0; i < kept; i++) {
        const Hit *h = &target->recent_hits[i];
        /* Unsigned subtraction wraps modulo 2^32, so this is the true distance
         * in ticks even if the counter passed 2^32 between the two. window is
         * checked to be 0 or more when settings load. */
        if (h->by == attacker || now - h->tick > (uint32_t)window) {
            continue;
        }
        /* Seen already, earlier in the ring? Repeats by one creature count once. */
        bool repeat = false;
        for (uint32_t j = 0; j < i; j++) {
            const Hit *e = &target->recent_hits[j];
            if (e->by == h->by && now - e->tick <= (uint32_t)window) {
                repeat = true;
            }
        }
        if (!repeat) {
            others++;
        }
    }
    return others;
}

void creature_ate(Creature *c, float energy, float source_level)
{
    /* The division below is by eaten + energy. eaten is never negative,
     * so it is 0 only when nothing has been eaten and energy is 0: the
     * check here rules that out. */
    if (energy <= 0.0f) {
        return;
    }
    c->meal_tick += energy;
    c->since_meal = 0;
    float total = c->eaten + energy;
    c->level = 1.0f + (c->eaten * (c->level - 1.0f) + energy * source_level) /
                          total;
    c->eaten = total;
}

/* Whether a bite could take something from plant cell i right now, by the same
 * rules as plant_take and fruit_take below: a fruit tree offers no leaves, so
 * only a whole fruit; a leaf plant offers its leaves above the root, unless it
 * stands bare for the season. What the eater's own digestion would make of it
 * does not matter here: this is what the plant ray reports. */
static bool plant_has_food(const World *w, int i, const Settings *s, int season)
{
    const Plant *plant = &w->plant[i];
    if (w->veg[i] == 0) {
        return false;
    }
    if (plant_offers_fruit(plant)) {
        return plant->fruit >= 1.0f;
    }
    if (plant_is_bare(plant, season)) {
        return false;
    }
    /* veg is a uint8_t and plant_leaf_root an int: the uint8_t is promoted to
     * int before the comparison, so nothing wraps round. */
    return w->veg[i] > s->plant_leaf_root;
}

/* Whether c was hit in the last gang_window ticks. Unsigned subtraction gives
 * the true distance even across the wrap of the 32-bit date. */
static bool hit_lately(const Creature *c, uint32_t now, const Settings *s)
{
    if (c->hits_taken == 0) {
        return false;
    }
    const Hit *last = &c->recent_hits[(c->hits_taken - 1) % HITS_KEPT];
    return now - last->tick <= (uint32_t)s->gang_window;
}

/* The share of the 8 cells around c holding its own relatives. */
static float kin_share_around(const World *w, const Pool *p, const Creature *c,
                              const Settings *s)
{
    int kin = 0;
    for (int dir = 0; dir < 8; dir++) {
        int other = w->occupant[world_idx(w, c->x + AROUND_X[dir], c->y + AROUND_Y[dir])];
        if (other >= 0 &&
            pool_kinship(p, c, &p->items[other]) >= s->kin_sense) {
            kin++;
        }
    }
    return (float)kin / 8.0f;
}

/* Whether a relative of c within KIN_NEAR cells (a square) was hit lately. The
 * date is checked first: it is cheap, and kinship compares whole genomes. */
static bool kin_hit_near(const World *w, const Pool *p, const Creature *c,
                         const Settings *s)
{
    /* The square's wrapped columns and rows, worked out once: 14 wraps instead
     * of the 98 that world_idx would do for 49 cells. The square is
     * 2 * KIN_NEAR + 1 cells a side. */
    enum { SIDE = 2 * KIN_NEAR + 1 };
    int cols[SIDE], rows[SIDE];
    for (int k = 0; k < SIDE; k++) {
        cols[k] = world_wrap(c->x + k - KIN_NEAR, w->w);
        rows[k] = world_wrap(c->y + k - KIN_NEAR, w->h);
    }
    for (int i = 0; i < SIDE; i++) {
        for (int j = 0; j < SIDE; j++) {
            int other = w->occupant[rows[i] * w->w + cols[j]];
            if (other < 0 || &p->items[other] == c) {
                continue;
            }
            const Creature *o = &p->items[other];
            if (hit_lately(o, p->now, s) &&
                pool_kinship(p, c, o) >= s->kin_sense) {
                return true;
            }
        }
    }
    return false;
}

/* The clarity a view reaches 0 at, in sights: past 2.5 sights nothing is seen.
 * VIEW_FLOOR is what 1 / (1 + r * r) is there, 1 / (1 + 2.5 * 2.5). */
#define VIEW_REACH 2.5f
#define VIEW_FLOOR (1.0f / (1.0f + VIEW_REACH * VIEW_REACH))

float view_clarity(float d, float sight)
{
    float r = d / sight;
    /* 1 / (1 + r^2) falls smoothly from 1 and is 0.5 at one sight. Taking
     * VIEW_FLOOR off and stretching what is left back to 0..1 makes it end at
     * exactly 0 at VIEW_REACH sights instead of trailing on for ever, without
     * a step anywhere: the cut-off adds no edge. */
    float c = (1.0f / (1.0f + r * r) - VIEW_FLOOR) / (1.0f - VIEW_FLOOR);
    return c > 0.0f ? c : 0.0f;
}

float creature_view_sight(const Creature *c, float light, const Settings *s)
{
    float sight = (float)creature_sight(c, s) * creature_vision(c, light, s);
    if (c->up > 0) {
        sight *= s->aloft_sight; /* the ground spread out below */
    }
    return sight > 1.0f ? sight : 1.0f;
}

/* v moved back onto a ring of n cells. Cheaper than world_idx's two % (each a
 * division): one comparison, and an addition or subtraction. Right only for v
 * within one lap of the ring, -n <= v < 2n, which sense_view checks before
 * using it. */
static int wrap_near(int v, int n)
{
    if (v < 0) {
        return v + n;
    }
    return v >= n ? v - n : v;
}

/* The fan of fine lines a creature's views are walked along: each line's
 * slope, and each line's sideways offset at each step, worked out once for
 * all three views of one creature. The offsets are the same in every view
 * (only the heading differs), and rounding one is a call into the maths
 * library, which also makes the compiler save and restore every float it
 * holds around the call: in the walk itself that was paid at every step of
 * every line (the cheaper tick study, 2026-11-25). A row is filled the first
 * time a view reaches that step; steps past FAN_STEPS, only for a very long
 * sight, are rounded as they come. */
#define FAN_STEPS 48
/*
 * One step of the fan, as the cells it reaches: lines whose offsets are the
 * same at this step reach the same cell, and since the offsets never fall as
 * j rises, those lines are neighbours. So a step is a few runs: each run's
 * offset, and which lines it holds, one bit per line (bit j for line j; at most
 * VIEW_LINES_MAX = 15 lines, so 16 bits are enough). Near the looker the 7
 * lines make 1 to 3 runs; far out, one run per line.
 */
typedef struct {
    int runs;
    int16_t offset[VIEW_LINES_MAX];
    uint16_t lines[VIEW_LINES_MAX];
    uint8_t run_of[VIEW_LINES_MAX]; /* the run line j is in */
} FanStep;

typedef struct {
    int lines;
    float slope[VIEW_LINES_MAX];
    int filled; /* steps 1 .. filled of step are worked out */
    FanStep step[FAN_STEPS + 1];
    FanStep far; /* a step past FAN_STEPS, worked out each time it is asked for */
} Fan;

static void fan_start(Fan *f, int lines)
{
    f->lines = lines;
    for (int j = 0; j < lines; j++) {
        f->slope[j] = lines == 1 ? 0.0f : -0.75f + 1.5f * (float)j / (float)(lines - 1);
    }
    f->filled = 0;
}

/* Fills out with step d's runs: line j's offset is round(slope_j * d), halves
 * away from zero (lroundf past FAN_STEPS, where nothing has checked
 * round_half_away; at most 0.75 * FAN_STEPS cells within it, an int16_t, and
 * well inside round_half_away's million). Rounding half away from zero is the
 * same on both sides, so the fan is symmetric. */
static void fan_fill(const Fan *f, int d, FanStep *out)
{
    /* Without an if for "same cell as the line before?": which way it goes
     * changes from step to step and creature to creature, so the processor
     * would guess it wrong often (the cheaper sense_view study, 2026-11-28).
     * A new run is counted by adding a comparison, 1 or 0, and the line's
     * bit goes into whichever run is the last one now. */
    for (int j = 0; j < f->lines; j++) {
        out->lines[j] = 0; /* so a run's first line starts from nothing */
    }
    int runs = 0;
    int last = 0;
    for (int j = 0; j < f->lines; j++) {
        float v = f->slope[j] * (float)d;
        int offset = d > FAN_STEPS ? (int)lroundf(v) : round_half_away(v);
        int fresh = j == 0 || offset != last; /* 1: a new run starts here */
        runs += fresh;
        int r = runs - 1;
        out->lines[r] = (uint16_t)(out->lines[r] | (1u << j));
        out->offset[r] = (int16_t)offset;
        out->run_of[j] = (uint8_t)r;
        last = offset;
    }
    out->runs = runs;
}

/* Step d of the fan, worked out the first time a view reaches it. */
static const FanStep *fan_step(Fan *f, int d)
{
    if (d > FAN_STEPS) {
        fan_fill(f, d, &f->far);
        return &f->far;
    }
    while (f->filled < d) {
        f->filled++;
        fan_fill(f, f->filled, &f->step[f->filled]);
    }
    return &f->step[d];
}

/* The pool's fan (Pool.fan_cache): one Fan, every step to FAN_STEPS worked
 * out, for the number of lines it was made for. */
struct FanCache {
    Fan fan;
};

bool pool_cache_views(Pool *p)
{
    if (p->fan_cache == NULL) {
        /* calloc: fan.lines 0, which no setting allows, so the first look
         * makes it (the_fan). */
        p->fan_cache = calloc(1, sizeof(*p->fan_cache));
    }
    return p->fan_cache != NULL;
}

/*
 * The fan for a creature's three views. With the pool's cache, that one,
 * made again only when view_lines differs from what it was made for (every
 * step at once, so later looks only read it; a step past FAN_STEPS is still
 * worked out each time, in its own slot). p is const, but the cache behind
 * the pointer is not, like the kinship cache: it never changes an answer.
 * Without one, own, filled as the views reach each step.
 */
static Fan *the_fan(const Pool *p, int lines, Fan *own)
{
    struct FanCache *cache = p->fan_cache;
    if (cache == NULL) {
        fan_start(own, lines);
        return own;
    }
    if (cache->fan.lines != lines) {
        fan_start(&cache->fan, lines);
        (void)fan_step(&cache->fan, FAN_STEPS);
    }
    return &cache->fan;
}

/* The number of the lowest bit set in v, which must not be 0: line j for the
 * lowest open line. gcc and clang have it as one instruction; elsewhere, a
 * loop. */
static int lowest_bit(unsigned v)
{
#if defined(__GNUC__)
    return __builtin_ctz(v);
#else
    int n = 0;
    while ((v & 1u) == 0) {
        v >>= 1;
        n++;
    }
    return n;
#endif
}

/* The creature a view sees most clearly, while the view is walked. */
typedef struct {
    float clarity; /* 0 while none is seen */
    int idx;       /* its pool slot */
} Seen;

/* Fills in the details of the creature a view saw, each times how clearly it
 * is seen (VIEW_ in brain.h). */
static void describe_seen(const World *w, const Pool *p, const Creature *c,
                          const Settings *s, Seen seen, float *out)
{
    const Creature *o = &p->items[seen.idx];
    float clear = seen.clarity;
    float a = creature_size(c, s);
    float t = creature_size(o, s);
    out[VIEW_SEEN] = clear;
    out[VIEW_RELSIZE] = clear * t / (a + t);
    out[VIEW_KIN] = clear * pool_kinship(p, c, o);
    /* A bool converted to float is exactly 0.0f or 1.0f. */
    out[VIEW_HUNTER] = clear * (float)creature_is_hunter(o);
    out[VIEW_READY] = o->mate_wish > 0 ? clear : 0.0f;
    out[VIEW_ALIKE] = clear * genome_body_likeness(&c->genome, &o->genome);
    out[VIEW_FIGHTING] = hit_lately(o, p->now, s) ? clear : 0.0f;
    out[VIEW_ALONE] = clear * (1.0f - kin_share_around(w, p, o, s));
    out[VIEW_HURT] = clear * clamp01(1.0f - o->health / creature_max_health(o, s));
}

/*
 * One view, written into its VIEW_VALUES slots of out (brain.h says what each
 * means). The view is the wedge of ground around heading, walked outward one
 * step d at a time along view_lines fine lines fanned evenly from -0.75 to
 * 0.75 cells sideways per step: line j at step d is the cell d steps ahead
 * and round(slope_j * d) to the side, seen with the clarity of its true
 * distance, the square root of d^2 + side^2. A line stops at rock (water hides
 * nothing) and at a creature, which it sees. On a small map a line can come
 * round the wrap to the looker's own cell: the looker is not seen there and
 * hides nothing. Near the looker several lines
 * pass through the same cell; a cell is counted once, if any line still open
 * reaches it at that step. The lines' sideways offsets never fall as j rises,
 * so the lines through one cell are neighbours, a run (FanStep), and each step
 * is walked run by run in order of offset, which is the order of the lines.
 * With looks_down, a flyer up also sees the creature on the ground of its own
 * cell, at step 0.
 */
/* Returns the slot of the creature it sees most clearly that way, or -1. */
static int sense_view(const World *w, const Pool *p, const Creature *c,
                      uint8_t heading, bool looks_down, const Settings *s,
                      Fan *fan, float *out)
{
    int first = cell_towards(w, c->x, c->y, heading);
    /* The scent on that first cell, squashed into 0..1: half at one bite's
     * worth. The three views together say which way it grows. A flyer up
     * smells the strongest of the first aloft_scent cells: the air carries
     * the smell of a carcass farther than the ground does. */
    float scent = w->scent[first];
    int smelled = c->up > 0 ? s->aloft_scent : 1;
    for (int d = 2; d <= smelled; d++) {
        float there = w->scent[world_idx(w, c->x + d * STEP_X[heading],
                                         c->y + d * STEP_Y[heading])];
        scent = there > scent ? there : scent;
    }
    out[VIEW_CARRION] = scent / (scent + s->bite_meat_energy);

    float sight = creature_view_sight(c, p->light, s);
    /* ceilf rounds up: the last step at which clarity can still be above 0. */
    int reach = (int)ceilf(VIEW_REACH * sight);
    uint8_t side = turned(heading, 1); /* the step to its right */
    /* The lines still open, one bit each (FanStep). 1u << lines - 1 sets the
     * lowest lines bits: 7 lines, 0x7F. */
    unsigned open = (1u << fan->lines) - 1u;
    /* The farthest a line goes from the looker along either axis is reach
     * cells (ahead) or 0.75 reach rounded (to the side). On a map at least that
     * wide either way, wrap_near is enough; on a smaller one world_idx does it. */
    bool small_map = reach >= w->w || reach >= w->h;
    bool sea = creature_sea_body(c);
    /* From up in the air nothing on the ground hides anything: rock and
     * creatures below stop only a walker's lines. */
    bool above = c->up > 0;
    const int32_t *sky = w->sky[SKY_LOW];
    float plants = 0.0f;
    /* Fish are meat food to a sea body and to a flyer (which can dive for
     * them): summed like plants, each cell by how much it holds. */
    bool sees_fish = sea || creature_flyer(c);
    float fish = 0.0f;
    float aloft = 0.0f; /* the clearest flyer up seen so far */
    Seen seen = {0.0f, -1};
    if (looks_down && above) {
        /* From the air the view ahead also takes in the ground right below,
         * where a strike from the air aims first (creature_attack_target; the
         * livelier hunting design, section 10.1). Only the creature there
         * counts, at the clarity of distance 0: no plants or fish, which the
         * strike does not need. A walker's own cell holds only itself. */
        int own = world_idx(w, c->x, c->y);
        int under = w->occupant[own];
        if (under >= 0 && &p->items[under] != c) {
            float how = view_clarity(0.0f, sight) * sight_reach(&p->items[under], own, w, s);
            seen = (Seen){how, under};
        }
    }
    for (int d = 1; d <= reach; d++) {
        const FanStep *step = fan_step(fan, d);
        /* Run by run: each cell once, for all the open lines that reach it,
         * in order of offset, as the lines are in order of slope. Only the
         * runs with a line still open: the lowest open line not yet looked
         * at names its run, and the whole run is then crossed off. */
        unsigned left = open;
        while (left != 0) {
            int r = step->run_of[lowest_bit(left)];
            unsigned here = open & step->lines[r];
            left &= ~(unsigned)step->lines[r]; /* the uint16_t widened first */
            int offset = step->offset[r];
            int x = c->x + d * STEP_X[heading] + offset * STEP_X[side];
            int y = c->y + d * STEP_Y[heading] + offset * STEP_Y[side];
            int cell = small_map ? world_idx(w, x, y)
                                 : wrap_near(y, w->h) * w->w + wrap_near(x, w->w);
            if (w->terrain[cell] == TERRAIN_ROCK && !above) {
                open &= ~here; /* rock stops every line through it */
                continue;
            }
            int other = w->occupant[cell];
            if (other >= 0 && &p->items[other] == c) {
                other = -1; /* itself, come round the wrap */
            }
            int bird = sky[cell];
            if (bird >= 0 && &p->items[bird] == c) {
                bird = -1;
            }
            if (other >= 0 && !above) {
                open &= ~here; /* the creature blocks what is behind it */
            }
            /* A sea body sees plankton as the leaf food it is to it: at least
             * one bite step of it on a deep cell. */
            bool food = sea && w->terrain[cell] == TERRAIN_WATER
                            ? w->plankton[cell] >= PLANKTON_STEP
                            : plant_has_food(w, cell, s, p->season);
            float shoal = sees_fish ? w->fish[cell] : 0.0f;
            if (!food && other < 0 && bird < 0 && shoal <= 0.0f) {
                continue; /* nothing here to see: no need for its clarity */
            }
            /* sqrtf is the float square root; d and offset are ints, converted
             * to float before multiplying. */
            float distance = sqrtf((float)(d * d + offset * offset));
            float clear = view_clarity(distance, sight);
            if (food) {
                plants += clear;
            }
            fish += clear * shoal;
            if (bird >= 0 && clear > aloft) {
                aloft = clear; /* a flyer against the sky: no ground to hide in */
            }
            if (other >= 0) {
                /* A creature matching the ground is seen less clearly, though
                 * it still hides what is behind it. */
                float how = clear * sight_reach(&p->items[other], cell, w, s);
                if (how > seen.clarity) {
                    seen = (Seen){how, other};
                }
            }
        }
        if (open == 0) {
            break; /* every line has stopped */
        }
    }
    out[VIEW_PLANT] = plants / (plants + s->view_half);
    /* Fish ride on the carrion value, as meat food ahead: whichever says more,
     * the scent or the shoals, so no new sense (and no longer genome) is
     * needed. */
    float shoals = fish / (fish + s->view_half);
    if (shoals > out[VIEW_CARRION]) {
        out[VIEW_CARRION] = shoals;
    }
    out[VIEW_ALOFT] = aloft;
    if (seen.idx >= 0) {
        describe_seen(w, p, c, s, seen, out);
    }
    return seen.idx;
}

/* The shares of the 8 cells around holding relatives and strangers. Who counts
 * as a relative is decided by how alike the genomes are, not by any family
 * name: all a creature can have to go on is what it can tell by looking. */
static void sense_neighbours(const World *w, const Pool *p, const Creature *c,
                             const Settings *s, Senses *out)
{
    int kin = 0, strangers = 0;
    for (int dir = 0; dir < 8; dir++) {
        int cell = world_idx(w, c->x + AROUND_X[dir], c->y + AROUND_Y[dir]);
        int other = w->occupant[cell];
        if (other < 0) {
            continue;
        }
        const Creature *o = &p->items[other];
        if (pool_kinship(p, c, o) >= s->kin_sense) {
            kin++;
        } else {
            strangers++;
        }
    }
    out->v[SENSE_KIN_NEAR] = (float)kin / 8.0f;
    out->v[SENSE_STRANGERS_NEAR] = (float)strangers / 8.0f;
    out->v[SENSE_KIN_HIT] = kin_hit_near(w, p, c, s) ? 1.0f : 0.0f;
}

/* The calls c hears: the loudest relative's, the side it comes from, and the
 * loudest stranger's (SENSE_CALL_, brain.h). */
/* Running loudest calls, as hear_calls finds them. */
typedef struct {
    float kin_loud, kin_side, stranger_loud;
    uint32_t kin_id; /* who made the loudest relative's call */
    float danger;    /* the most scared relative's fear, and of where */
    int danger_x, danger_y;
} Heard;

/* One call, against the loudest heard so far. */
static void hear_one(const World *w, const Pool *p, const Creature *c,
                     const Settings *s, const Caller *call, Heard *h)
{
    const Creature *who = &p->items[call->idx];
    /* Not itself, and not a slot that holds someone else by now. */
    if (who == c || !who->alive || who->id != call->id) {
        return;
    }
    int dx = wrapped_delta(c->x, call->x, w->w);
    int dy = wrapped_delta(c->y, call->y, w->h);
    int ax = dx < 0 ? -dx : dx;
    int ay = dy < 0 ? -dy : dy;
    int d = ax > ay ? ax : ay;
    if (d < 1 || d > s->call_reach) {
        return;
    }
    /* A warning: the most scared relative's, whoever is loudest. Of two
     * equally scared any will do only if they fear the same place, so the
     * lower place decides, not the order the calls are looked at in. */
    if (call->danger > 0.0f &&
        (call->danger > h->danger ||
         (call->danger == h->danger &&
          (call->danger_y < h->danger_y ||
           (call->danger_y == h->danger_y && call->danger_x < h->danger_x)))) &&
        pool_kinship(p, c, who) >= s->kin_sense) {
        h->danger = call->danger;
        h->danger_x = call->danger_x;
        h->danger_y = call->danger_y;
    }
    float loud = 1.0f - (float)(d - 1) / (float)s->call_reach;
    /* The cheap test first: kinship compares whole genomes, and a call quieter
     * than both heard so far cannot change anything. */
    if (loud < h->kin_loud && loud <= h->stranger_loud) {
        return;
    }
    if (pool_kinship(p, c, who) >= s->kin_sense) {
        /* Of two equally loud, the lower id: the answer must not depend on the
         * order the calls are looked at in, or sorting them would change the
         * world. Only the side can differ between them. */
        if (loud > h->kin_loud || (loud == h->kin_loud && who->id < h->kin_id)) {
            h->kin_loud = loud;
            h->kin_id = who->id;
            /* Right or left of the way it faces: the step to the right, dotted
             * with the way to the caller. */
            uint8_t right = turned(c->heading, 1);
            int towards = dx * STEP_X[right] + dy * STEP_Y[right];
            h->kin_side = towards > 0 ? 1.0f : towards < 0 ? 0.0f : 0.5f;
        }
    } else if (loud > h->stranger_loud) {
        h->stranger_loud = loud;
    }
}

/* The squares (CALL_BLOCK cells a side) within reach cells of v along one
 * direction of a map n cells long, as square numbers in out, each once. Returns
 * how many. The map wraps, and on a small map the reach can cover a square
 * twice, hence the check for repeats. */
static int squares_in_reach(int v, int reach, int n, int count, int *out)
{
    int found = 0;
    for (int d = -reach; d <= reach; d++) {
        int cell = world_wrap(v + d, n);
        int square = cell / CALL_BLOCK;
        bool seen = false;
        for (int k = 0; k < found; k++) {
            seen = seen || out[k] == square;
        }
        if (!seen && found < count) {
            out[found] = square;
            found++;
        }
    }
    return found;
}

static void hear_calls(const World *w, const Pool *p, const Creature *c,
                       const Settings *s, Senses *out)
{
    Heard h = {0.0f, 0.0f, 0.0f, UINT32_MAX, 0.0f, 0, 0};
    if (p->call_start == NULL) {
        for (int k = 0; k < p->n_callers; k++) {
            hear_one(w, p, c, s, &p->callers[k], &h);
        }
    } else {
        /* A reach of at most 32 cells spans at most 2 * 32 / 8 + 2 squares. */
        int cols[12], rows[12];
        int nc = squares_in_reach(c->x, s->call_reach, w->w, 12, cols);
        int nr = squares_in_reach(c->y, s->call_reach, w->h, 12, rows);
        for (int i = 0; i < nr; i++) {
            for (int j = 0; j < nc; j++) {
                int b = rows[i] * p->call_cols + cols[j];
                for (int k = p->call_start[b]; k < p->call_start[b + 1]; k++) {
                    hear_one(w, p, c, s, &p->callers[k], &h);
                }
            }
        }
    }
    out->v[SENSE_CALL_KIN] = h.kin_loud;
    out->v[SENSE_CALL_KIN_SIDE] = h.kin_side;
    out->v[SENSE_CALL_STRANGER] = h.stranger_loud;
    out->warned = h.danger * s->warn_share;
    out->warned_x = h.danger_x;
    out->warned_y = h.danger_y;
}

/* Which way (tx, ty) lies from c: value on the first (left), second (ahead)
 * or third (right) of the three senses from `left`, the one it lies most
 * towards, as SENSE_PLACE_ reads (straight behind gives none). Returns how
 * many steps away it is (the larger of the two distances, the map wrapped). */
static int sense_toward(const World *w, const Creature *c, int tx, int ty,
                        float value, Senses *out, int left)
{
    int dx = wrapped_delta(c->x, tx, w->w);
    int dy = wrapped_delta(c->y, ty, w->h);
    uint8_t right = turned(c->heading, 1);
    int forward = dx * STEP_X[c->heading] + dy * STEP_Y[c->heading];
    int side = dx * STEP_X[right] + dy * STEP_Y[right];
    int side_size = side < 0 ? -side : side;
    if (forward > 0 && forward >= side_size) {
        out->v[left + 1] = value;
    } else if (side > 0) {
        out->v[left + 2] = value;
    } else if (side < 0) {
        out->v[left] = value;
    }
    int ax = dx < 0 ? -dx : dx;
    int ay = dy < 0 ? -dy : dy;
    return ax > ay ? ax : ay;
}

/* Whether (x, y) is a water cell: which side of the shoreline it is on. The
 * herd and the grown young's bond count only those on the same side (rules 16,
 * 2026-12-12: pulled back to kin and look-alikes on land, lines that took to
 * the sea alive at year 23 fell from 6 of 15 worlds to 1). */
static bool in_water(const World *w, int x, int y)
{
    return w->terrain[world_idx(w, x, y)] == TERRAIN_WATER;
}

/* The SENSE_MOTHER_ senses (B8): a young one's way to its living mother. */
static void sense_mother(const World *w, const Pool *p, const Creature *c,
                         const Settings *s, Senses *out)
{
    /* Grown up (rules 16, the family bond), it still feels her, at
     * family_bond of a young one's pull; with the bond at 0 not at all. */
    bool grown = c->age >= (uint32_t)s->mate_age;
    if (c->mother_slot < 0 || c->mother_slot >= p->capacity ||
        (grown && s->family_bond <= 0.0f)) {
        return;
    }
    const Creature *m = &p->items[c->mother_slot];
    if (!m->alive || m->id != c->mother) {
        return; /* an orphan, or her slot has someone else in it now */
    }
    if (grown && in_water(w, m->x, m->y) != in_water(w, c->x, c->y)) {
        return; /* grown, and she is across the shoreline */
    }
    int dx = wrapped_delta(c->x, m->x, w->w);
    int dy = wrapped_delta(c->y, m->y, w->h);
    int cells = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx)
                                                          : (dy < 0 ? -dy : dy);
    out->v[SENSE_MOTHER_NEAR] = clamp01(1.0f - (float)cells / 16.0f);
    if (cells > 1) {
        sense_toward(w, c, m->x, m->y, grown ? s->family_bond : 1.0f, out,
                     SENSE_MOTHER_LEFT);
    }
}

/* The SENSE_PREY_ senses (brain.h): a hunter by its genes smells the
 * creatures around it but its close relatives, plant-eaters and hunters alike,
 * out to prey_smell_cells on the ground, each weighing
 * 1 - cells / (range + 1). The direction is that of their weighted middle.
 * Strength: the weights summed, 1 at most, times hunger. */
static void sense_prey(const World *w, const Pool *p, const Creature *c,
                       const Settings *s, float hunger, Senses *out)
{
    int range = s->prey_smell_cells;
    if (range <= 0 || !creature_is_hunter(c) || c->driven == DRIVEN_NOW) {
        return; /* driven off by a herd (grudge.h), it hunts nobody */
    }
    float sum = 0.0f, sum_x = 0.0f, sum_y = 0.0f;
    int nearest = range + 1;
    for (int dy = -range; dy <= range; dy++) {
        for (int dx = -range; dx <= range; dx++) {
            if (dx == 0 && dy == 0) {
                continue;
            }
            /* The map wraps: + w->w before % keeps the cell inside it. */
            int x = (c->x + dx + w->w) % w->w;
            int y = (c->y + dy + w->h) % w->h;
            int slot = w->occupant[world_idx(w, x, y)];
            if (slot < 0) {
                continue;
            }
            /* Any creature but a close relative (family_peace), hunters
             * too: what a hunter may strike is what it smells. */
            const Creature *o = &p->items[slot];
            if (!o->alive || pool_kinship(p, c, o) >= s->family_peace) {
                continue;
            }
            int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            int cells = ax > ay ? ax : ay;
            float weight = 1.0f - (float)cells / (float)(range + 1);
            sum += weight;
            sum_x += weight * (float)dx;
            sum_y += weight * (float)dy;
            if (cells < nearest) {
                nearest = cells;
            }
        }
    }
    if (sum <= 0.0f) {
        return;
    }
    out->v[SENSE_PREY_NEAR] = 1.0f - (float)nearest / (float)(range + 1);
    /* lroundf would need -lm's rounding; + 0.5 then floor by casting works
     * only for positive numbers, so the sign is handled apart. */
    float mx = sum_x / sum, my = sum_y / sum;
    int tx = (int)(mx < 0.0f ? mx - 0.5f : mx + 0.5f);
    int ty = (int)(my < 0.0f ? my - 0.5f : my + 0.5f);
    if (tx == 0 && ty == 0) {
        return; /* all round it: no one way */
    }
    float strength = sum < 1.0f ? sum : 1.0f;
    sense_toward(w, c, (c->x + tx + w->w) % w->w, (c->y + ty + w->h) % w->h,
                 strength * hunger, out, SENSE_PREY_LEFT);
}

int creature_herd_reach(const Creature *c, float light, const Settings *s)
{
    if (s->herd_cells <= 0) {
        return 0;
    }
    /* As far as its views still see (VIEW_REACH sights), herd_cells at most. */
    float seen = (float)creature_sight_now(c, light, s) * VIEW_REACH;
    int reach = (int)(seen + 0.5f);
    return reach < s->herd_cells ? reach : s->herd_cells;
}

/* Whether o is one of c's herd: alive, on the same side of the shoreline (wet:
 * whether c stands in water), and of its family line or looking like it. The
 * cheap test first: a few body genes against the whole genome; || skips the
 * kinship when the body already says yes. */
static bool is_herd_mate(const World *w, const Pool *p, const Creature *c,
                         const Creature *o, bool wet, const Settings *s)
{
    return o != c && o->alive && in_water(w, o->x, o->y) == wet &&
           (genome_body_likeness(&c->genome, &o->genome) >= s->herd_alike ||
            pool_kinship(p, c, o) >= s->herd_kin);
}

bool creature_has_herd_mate(const World *w, const Pool *p, const Creature *c,
                            const Settings *s)
{
    int reach = creature_herd_reach(c, p->light, s);
    const int32_t *grid = creature_grid(w, c);
    bool wet = in_water(w, c->x, c->y);
    for (int dy = -reach; dy <= reach; dy++) {
        for (int dx = -reach; dx <= reach; dx++) {
            int slot = grid[world_idx(w, c->x + dx, c->y + dy)];
            if (slot >= 0 && is_herd_mate(w, p, c, &p->items[slot], wet, s)) {
                return true;
            }
        }
    }
    return false;
}

/* The SENSE_HERD_ senses (brain.h), and the fear of a relative seen running
 * (herd_fear_share): one look over the square around c on its own grid. */
static void sense_herd(const World *w, const Pool *p, const Creature *c,
                       const Settings *s, Senses *out)
{
    int reach = creature_herd_reach(c, p->light, s);
    if (reach <= 0) {
        return;
    }
    const int32_t *grid = creature_grid(w, c);
    /* Only herd-mates on its own side of the shoreline count, for the pull
     * and for fear passed on alike. */
    bool wet = in_water(w, c->x, c->y);
    /* sum: the pull's strength, each counting 1 - cells / (reach + 1). The
     * way: the middle weighted by 1 / cells squared, so the nearest decide it
     * (2026-12-11: weighted like the strength, the middle of look-alikes
     * scattered all round was often empty ground, and groups did not close). */
    float sum = 0.0f, near_sum = 0.0f, sum_x = 0.0f, sum_y = 0.0f;
    int seen = 0;
    float fear = 0.0f; /* the most scared relative's, and of where */
    int fear_x = 0, fear_y = 0;
    for (int dy = -reach; dy <= reach; dy++) {
        for (int dx = -reach; dx <= reach; dx++) {
            if (dx == 0 && dy == 0) {
                continue;
            }
            int slot = grid[world_idx(w, c->x + dx, c->y + dy)];
            if (slot < 0) {
                continue;
            }
            const Creature *o = &p->items[slot];
            /* o == c only on a map smaller than the square, wrapped round. */
            if (!is_herd_mate(w, p, c, o, wet, s)) {
                continue;
            }
            seen++;
            /* A relative running from an attack: the same tie rule as a call
             * (hear_one), so the lower place wins between two equally scared. */
            /* Seen running, that is: with herd_fear_running, a relative that
             * only remembers an attack but stands, grazes or rests passes
             * nothing on (2026-12-13: two thirds of all fear was passed on by
             * calm relatives, every tick, to the whole herd in sight). */
            bool running = !s->herd_fear_running || o->current.kind == ACT_MOVE;
            if (s->herd_fear_share > 0.0f && o->danger >= s->herd_fear_min && running) {
                /* With herd_fear_sight, a relative running far off, or
                 * behind it, is seen less clearly and scares it less, as an
                 * attack does (alarm_sight: its eyes, the light, the angle). */
                float clear_fear = s->herd_fear_sight
                                 ? o->danger * alarm_sight(w, c, o->x, o->y, p->light, s)
                                 : o->danger;
                if (clear_fear > fear ||
                    (clear_fear == fear && clear_fear > 0.0f &&
                     (o->danger_y < fear_y ||
                      (o->danger_y == fear_y && o->danger_x < fear_x)))) {
                    fear = clear_fear;
                    fear_x = o->danger_x;
                    fear_y = o->danger_y;
                }
            }
            int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            int cells = ax > ay ? ax : ay;
            if (cells < s->herd_space) {
                continue; /* near enough already: no pull from this one */
            }
            sum += 1.0f - (float)cells / (float)(reach + 1);
            float weight = 1.0f / (float)(cells * cells);
            near_sum += weight;
            sum_x += weight * (float)dx;
            sum_y += weight * (float)dy;
        }
    }
    out->v[SENSE_HERD_COUNT] = seen >= 8 ? 1.0f : (float)seen / 8.0f;
    float passed = fear * s->herd_fear_share;
    if (passed > out->warned) {
        out->warned = passed;
        out->warned_x = fear_x;
        out->warned_y = fear_y;
    }
    if (sum <= 0.0f) {
        return;
    }
    /* Rounded away from 0 by hand, as in sense_prey. */
    float mx = sum_x / near_sum, my = sum_y / near_sum;
    int tx = (int)(mx < 0.0f ? mx - 0.5f : mx + 0.5f);
    int ty = (int)(my < 0.0f ? my - 0.5f : my + 0.5f);
    if (tx == 0 && ty == 0) {
        return; /* they lie all round it: it is in the middle already */
    }
    float strength = sum < 1.0f ? sum : 1.0f;
    /* The middle's cell, for a goal to follow the herd (goal.h). */
    out->herd_x = world_wrap(c->x + tx, w->w);
    out->herd_y = world_wrap(c->y + ty, w->h);
    out->herd_seen = 1;
    sense_toward(w, c, out->herd_x, out->herd_y, strength, out, SENSE_HERD_LEFT);
    /* Behind it, sense_toward gives none of the three. For the herd that is
     * the way it is leaving them, so it reads on the side they lean to (the
     * right when straight behind): it turns round to them (2026-12-11:
     * without it, an animal walking away from its group felt nothing). */
    if (out->v[SENSE_HERD_LEFT] == 0.0f && out->v[SENSE_HERD_AHEAD] == 0.0f &&
        out->v[SENSE_HERD_RIGHT] == 0.0f) {
        uint8_t right = turned(c->heading, 1);
        int side = tx * STEP_X[right] + ty * STEP_Y[right];
        out->v[side < 0 ? SENSE_HERD_LEFT : SENSE_HERD_RIGHT] = strength;
    }
}

/* The SENSE_GOAL_ senses (brain.h): which way its held goal's target lies,
 * read like the herd's, behind it on the side it leans to. While the way
 * round water or rock (route.h) leads along an edge, they point along it. */
static void sense_goal(const World *w, const Pool *p, int idx, const Settings *s,
                       Senses *out)
{
    const Creature *c = &p->items[idx];
    if (c->aim.kind == AIM_NONE || c->aim.paused) {
        return; /* none, or stopped to eat: it feels no goal */
    }
    int cells = goal_cells(w, c, c->aim.to.x, c->aim.to.y);
    if (c->aim.kind == AIM_QUARRY &&
        (cells <= 1 || creature_attack_target(w, p, idx, s) >= 0)) {
        /* Beside its quarry, or any animal it could strike standing right
         * ahead: no goal to walk to, so nothing on its way holds it back from
         * striking (the founders' goal instinct lowers biting). Seeds 1-5,
         * 2026-12-15: without the second test hunters walked past the prey
         * they met while chasing one, and hunting fell by a quarter. */
        return;
    }
    out->v[SENSE_GOAL_NEAR] = clamp01(1.0f - (float)cells / 32.0f);
    Aim edge;
    int way = route_way(w, c, s, &edge);
    if (way >= 0) {
        /* Where that heading lies from the one it faces, in quarter turns
         * to the right: 0 ahead, 1 right, 3 left, 2 behind (read right). */
        int turns = (way - c->heading + HEADING_COUNT) % HEADING_COUNT;
        out->v[turns == 0   ? SENSE_GOAL_AHEAD
               : turns == 3 ? SENSE_GOAL_LEFT
                            : SENSE_GOAL_RIGHT] = 1.0f;
    } else {
        sense_toward(w, c, c->aim.to.x, c->aim.to.y, 1.0f, out, SENSE_GOAL_LEFT);
    }
    if (out->v[SENSE_GOAL_LEFT] == 0.0f && out->v[SENSE_GOAL_AHEAD] == 0.0f &&
        out->v[SENSE_GOAL_RIGHT] == 0.0f) {
        /* Behind it, or on its own cell (a herd's middle it stands in): on
         * the side it leans to, the right when straight behind or on it. */
        uint8_t right = turned(c->heading, 1);
        int dx = wrapped_delta(c->x, c->aim.to.x, w->w);
        int dy = wrapped_delta(c->y, c->aim.to.y, w->h);
        int side = dx * STEP_X[right] + dy * STEP_Y[right];
        out->v[side < 0 ? SENSE_GOAL_LEFT : SENSE_GOAL_RIGHT] = 1.0f;
    }
    /* The action that heads there; sense_all takes "walk on" back when the
     * way ahead turns out blocked. */
    out->way = out->v[SENSE_GOAL_LEFT] > 0.0f    ? ACT_TURN_LEFT + 1
               : out->v[SENSE_GOAL_RIGHT] > 0.0f ? ACT_TURN_RIGHT + 1
                                                 : ACT_MOVE + 1;
}

/* SENSE_SEASON_FAR (brain.h): how far this season's place lies, while a goal
 * could be taken up for it. */
static void sense_season(const World *w, const Pool *p, const Creature *c,
                         const Settings *s, Senses *out)
{
    int x, y;
    if (!s->season_routes || (s->season_once && c->season_reached) ||
        !route_place(c, p->season, &x, &y)) {
        return;
    }
    int cells = goal_cells(w, c, x, y);
    if (cells > s->goal_min_cells && cells <= s->season_max_cells) {
        out->v[SENSE_SEASON_FAR] = clamp01((float)cells / 24.0f);
    }
}

/* SENSE_TIRED and the SENSE_HOME_ senses (B8). */
static void sense_tired_home(const World *w, const Creature *c, const Settings *s,
                             Senses *out)
{
    float day = (float)(s->ticks_per_day > 0 ? s->ticks_per_day : 1);
    float tired = clamp01((float)c->awake / day);
    out->v[SENSE_TIRED] = tired;
    if (c->home_known && (c->x != c->home_x || c->y != c->home_y)) {
        sense_toward(w, c, c->home_x, c->home_y, tired, out, SENSE_HOME_LEFT);
    }
}

/* The five SENSE_PLACE_ senses (brain.h). */
static void sense_place(const World *w, const Pool *p, const Creature *c,
                        const Settings *s, Senses *out)
{
    int span = creature_place_span(c, s);
    if (!c->meal_known || span == 0) {
        return;
    }
    /* Unsigned subtraction: the true age even across the wrap of the date. */
    uint32_t age = p->now - c->meal_at;
    if (age >= (uint32_t)span) {
        return; /* faded */
    }
    int dx = wrapped_delta(c->x, c->meal_x, w->w);
    int dy = wrapped_delta(c->y, c->meal_y, w->h);
    if (dx == 0 && dy == 0) {
        return; /* standing on it */
    }
    float fresh = 1.0f - (float)age / (float)span;
    /* How far forward and how far to the right the place lies: the way there,
     * dotted with the step ahead and with the step to the right. */
    uint8_t right = turned(c->heading, 1);
    int forward = dx * STEP_X[c->heading] + dy * STEP_Y[c->heading];
    int side = dx * STEP_X[right] + dy * STEP_Y[right];
    int side_size = side < 0 ? -side : side;
    if (forward > 0 && forward >= side_size) {
        out->v[SENSE_PLACE_AHEAD] = fresh;
    } else if (side > 0) {
        out->v[SENSE_PLACE_RIGHT] = fresh;
    } else if (side < 0) {
        out->v[SENSE_PLACE_LEFT] = fresh;
    }
    int ax = dx < 0 ? -dx : dx;
    int ay = dy < 0 ? -dy : dy;
    int cells = ax > ay ? ax : ay;
    out->v[SENSE_PLACE_NEAR] = clamp01(1.0f - (float)cells / 32.0f);
    out->v[SENSE_PLACE_FRESH] = fresh;
}

/* Holds at 0 the senses blind_senses names (BLIND_ bits, brain.h). */
static void blind(int mask, Senses *out)
{
    if (mask & BLIND_DAY) {
        out->v[SENSE_DAY_SIN] = 0.0f;
        out->v[SENSE_DAY_COS] = 0.0f;
    }
    for (int view = 0; view < VIEW_COUNT; view++) {
        float *slots = &out->v[SENSE_VIEWS + view * VIEW_VALUES];
        if (mask & BLIND_FIGHTING) {
            slots[VIEW_FIGHTING] = 0.0f;
        }
        if (mask & BLIND_ALONE) {
            slots[VIEW_ALONE] = 0.0f;
        }
        if (mask & BLIND_PLANTS) {
            slots[VIEW_PLANT] = 0.0f;
        }
    }
    if (mask & BLIND_KIN_HIT) {
        out->v[SENSE_KIN_HIT] = 0.0f;
    }
    if (mask & BLIND_PLACE) {
        for (int k = SENSE_PLACE_LEFT; k <= SENSE_PLACE_FRESH; k++) {
            out->v[k] = 0.0f;
        }
    }
    if (mask & BLIND_HEARING) {
        out->v[SENSE_CALL_KIN] = 0.0f;
        out->v[SENSE_CALL_KIN_SIDE] = 0.0f;
        out->v[SENSE_CALL_STRANGER] = 0.0f;
        out->warned = 0.0f;
    }
}

static void sense_all(const World *w, const Pool *p, int idx,
                      const Settings *s, Senses *out);

void creature_sense(const World *w, const Pool *p, int idx,
                    const Settings *s, Senses *out)
{
    sense_all(w, p, idx, s, out);
    blind(s->blind_senses, out);
    /* After the blinding, which can take a warning heard away. The Sim keeps
     * a warning that scares it more than it was (take_turn). */
    const Creature *c = &p->items[idx];
    if (grudge_bold(c, s)) {
        return; /* going at a killer, no attack nearby turns it away */
    }
    if (out->warned > c->danger) {
        alarm_sense(w, c, out->warned, out->warned_x, out->warned_y, out);
    } else {
        alarm_sense(w, c, c->danger, c->danger_x, c->danger_y, out);
    }
}

/* Every sense, before any blinding. */
static void sense_all(const World *w, const Pool *p, int idx,
                      const Settings *s, Senses *out)
{
    const Creature *c = &p->items[idx];
    /* Every sense starts at 0, including those not filled in yet. */
    *out = (Senses){0};
    out->v[SENSE_ENERGY] = clamp01(c->energy / creature_mate_needs(c, s));
    /* age / (age + half) rises from 0 towards 1 and is 0.5 at half: no
     * upper limit on age is needed. */
    float age = (float)c->age;
    out->v[SENSE_AGE] = age / (age + s->sense_age_half);
    /* The same shape as age: 0.5 at size 1, and below 1 at any size, however
     * large, since size has no top. */
    float size = creature_size(c, s);
    out->v[SENSE_SIZE] = size / (size + 1.0f);
    out->v[SENSE_DIET] = c->genome.g[GENE_MEAT]; /* how much a hunter */
    out->v[SENSE_SEASON] = p->in_season ? 1.0f : 0.0f;
    /* 2 pi as a float constant: math.h's M_PI is not part of standard C. sinf
     * and cosf are the float versions; plain sin would work in doubles and
     * need a conversion back. */
    float angle = 6.28318531f * p->year_phase;
    out->v[SENSE_YEAR_SIN] = 0.5f + 0.5f * sinf(angle);
    out->v[SENSE_YEAR_COS] = 0.5f + 0.5f * cosf(angle);
    float day_angle = 6.28318531f * p->day_phase;
    out->v[SENSE_DAY_SIN] = 0.5f + 0.5f * sinf(day_angle);
    out->v[SENSE_DAY_COS] = 0.5f + 0.5f * cosf(day_angle);

    /* The drives. Hunger is the sense of energy the other way up. */
    out->v[SENSE_HUNGER] = 1.0f - out->v[SENSE_ENERGY];
    out->v[SENSE_PAIN] = clamp01(1.0f - c->health / creature_max_health(c, s));
    /* Both are converted to float before dividing: as ints, 75 / 150 would be
     * 0, not 0.5. */
    out->v[SENSE_FED] =
        clamp01(1.0f - (float)c->since_meal / (float)s->fed_fade_ticks);
    for (int m = 0; m < MEMORY_VALUES; m++) {
        out->v[SENSE_MEMORY + m] = c->memory[m];
    }
    sense_place(w, p, c, s, out);
    out->v[SENSE_ALOFT] = c->up > 0 ? 1.0f : 0.0f;
    sense_mother(w, p, c, s, out);
    sense_tired_home(w, c, s, out);
    sense_goal(w, p, idx, s, out);
    sense_season(w, p, c, s, out);
    /* Going at a killer it is not afraid of what went before (grudge.h). */
    bool bold = grudge_bold(c, s);
    out->v[SENSE_FEAR] = bold ? 0.0f : c->fear;

    /* Asleep, it feels only its own body and the time of year: everything
     * outside it (the way ahead, who is beside it, the three views, food in
     * reach) stays at the 0 it started from. */
    if (creature_asleep(c)) {
        return;
    }
    /* The same test act_move makes, so the sense cannot disagree with walking. */
    int ahead = cell_towards(w, c->x, c->y, c->heading);
    out->v[SENSE_BLOCKED] = can_enter(w, c, ahead) ? 0.0f : 1.0f;
    if (out->v[SENSE_BLOCKED] > 0.0f && out->way == ACT_MOVE + 1) {
        out->way = 0; /* no way on: its instincts turn it round the block */
    }
    sense_neighbours(w, p, c, s, out);
    sense_prey(w, p, c, s, out->v[SENSE_HUNGER], out);
    hear_calls(w, p, c, s, out);
    sense_herd(w, p, c, s, out); /* after the calls: it may raise their warning */

    BiteChoice bite = creature_bite_choice(w, p, idx, s);
    out->v[SENSE_REACH_FOOD] = bite.kind != BITE_NOTHING ? 1.0f : 0.0f;

    /* The directions of the three views, in VIEW_ order. */
    const uint8_t view_heading[VIEW_COUNT] = {
        c->heading, turned(c->heading, 3), turned(c->heading, 1)};
    /* One fan for the three views (Fan, above): the pool's, or own. */
    Fan own;
    Fan *fan = the_fan(p, s->view_lines, &own);
    /* A hunter's quarry, if it took one up (rules 21): the clearest seen. */
    bool hunter = s->quarry_goal && creature_is_hunter(c);
    float quarry_clear = 0.0f;
    for (int view = 0; view < VIEW_COUNT; view++) {
        /* A pointer into the middle of the array: the view's first slot.
         * sense_view writes out[0] .. out[VIEW_VALUES - 1] from there. */
        float *slots = &out->v[SENSE_VIEWS + view * VIEW_VALUES];
        /* Only the view ahead, the way a strike goes, looks down as well. */
        int seen = sense_view(w, p, c, view_heading[view], view == VIEW_AHEAD, s,
                              fan, slots);
        if (hunter && seen >= 0 && slots[VIEW_SEEN] > quarry_clear &&
            p->items[seen].up == 0 &&
            pool_kinship(p, c, &p->items[seen]) < s->family_peace) {
            quarry_clear = slots[VIEW_SEEN];
            out->quarry = seen + 1;
        }
        if (bold && seen == c->aim.quarry_slot) {
            slots[VIEW_HUNTER] = 0.0f; /* the killer it goes at: no fear of it */
        }
        /* A hunter seen, not of its kin, frightens it as clearly as it is
         * seen; the Sim keeps the fear (take_turn). */
        float fright = slots[VIEW_HUNTER] * (1.0f - slots[VIEW_KIN]);
        if (fright > out->v[SENSE_FEAR]) {
            out->v[SENSE_FEAR] = fright;
        }
    }
}

/* The heading a blocked creature walks off in: one side or the other by chance,
 * else the other side, else back the way it came. Its own heading if all are
 * shut. The random draw comes first, so it is the same however the cells lie. */
static uint8_t way_around(const World *w, const Creature *c, Rng *r)
{
    int first_side = rng_below(r, 2) == 0 ? 1 : 3; /* right or left */
    const int tries[3] = {first_side, 4 - first_side, 2};
    for (int k = 0; k < 3; k++) {
        uint8_t heading = turned(c->heading, tries[k]);
        if (can_enter(w, c, cell_towards(w, c->x, c->y, heading))) {
            return heading;
        }
    }
    return c->heading;
}

/* The most move points a creature may hold once this tick's are earned. The
 * old rule (keep_leftover_step 0) is 1: a creature cannot save up, and what it
 * earned past 1 is lost, so an animal at 0.72 that stepped last tick has 0.72
 * now and stands, then is back at 1 and steps: every other tick, whatever its
 * speed below 1. With keep_leftover_step 1 the cap is 1 plus this tick's
 * earning, so the leftover of a step carries over (0.72, 1.44 -> step, 1.16 ->
 * step, 0.88, ...) and the animal steps on a share of ticks equal to its
 * speed. A resting animal still holds at most one tick's worth beyond a step,
 * and a tick has at most one step, so no burst is possible either way. */
float move_points_cap(float points, float earned, const Settings *s)
{
    float cap = s->keep_leftover_step ? 1.0f + earned : 1.0f;
    return points > cap ? cap : points;
}

/* Walks one cell forward if the creature has a move point; without one, nothing
 * happens. A blocked way does not stop it: it turns to a free side and walks
 * there in the same tick, so no brain can stand pushing at a rock. The step is
 * paid for either way, even by a creature shut in on all sides. */
/* The share of a step's price a creature pays (soaring, the sky hunting
 * study): 1 on the ground, and up in the air 1 - soar_cut times its wing gene,
 * so long wings that hold it up without flapping make its patrols cheap. */
static float soar_share(const Creature *c, const Settings *s)
{
    if (c->up == 0) {
        return 1.0f;
    }
    return 1.0f - s->soar_cut * c->genome.g[GENE_WINGS];
}

static void act_move(World *w, Creature *c, int idx, const Settings *s, Rng *r)
{
    if (c->move_points < 1.0f - MOVE_SLACK) {
        return;
    }
    c->move_points -= 1.0f;
    int from = world_idx(w, c->x, c->y);
    /* A flyer on the ground takes off when the air above it is free: moving is
     * what takes it up (the water and air design, 5.4). With the air above
     * taken it walks, as any body would. */
    if (c->up == 0 && creature_flyer(c) && w->sky[SKY_LOW][from] < 0) {
        w->occupant[from] = -1;
        w->sky[SKY_LOW][from] = idx;
        c->up = 1;
    }
    /* Paid here, after the take-off, so a step that leaves the ground is
     * already a step in the air. Paid even if the way is blocked below. */
    float share = soar_share(c, s);
    c->energy -= s->move_cost * share;
    int to = cell_towards(w, c->x, c->y, c->heading);
    if (!can_enter(w, c, to)) {
        c->heading = way_around(w, c, r);
        to = cell_towards(w, c->x, c->y, c->heading);
        if (!can_enter(w, c, to)) {
            return;
        }
    }
    /* In the air the ground's price does not apply; the air's is by size, so a
     * winged lion is possible but dear and a flying elephant starves. */
    c->energy -= c->up > 0 ? s->flight_step_cost * creature_size(c, s) * share
                           : creature_step_extra(w, c, to, s);
    int32_t *grid = creature_grid(w, c);
    grid[from] = -1;
    grid[to] = idx;
    c->x = to % w->w;
    c->y = to / w->w;
}

/* Whether the creature in slot other may be struck by c: someone there, not c
 * itself, not already taken to 0 this tick, not a close relative and not of a
 * similar colour. */
static bool may_strike(const Pool *p, const Creature *c, int idx, int other,
                       const Settings *s)
{
    /* other == idx only in a world one cell across, where ahead wraps to itself. */
    if (other < 0 || other == idx || p->items[other].health <= 0.0f) {
        return false;
    }
    /* Driven off by a herd, it strikes nobody; and the herd that goes at a
     * killer drives it off without a hit (grudge.h). */
    if (c->driven == DRIVEN_NOW ||
        (c->aim.kind == AIM_QUARRY && c->aim.grudge == CHARGE_HERD &&
         c->aim.quarry_id == p->items[other].id)) {
        return false;
    }
    /* Close relatives are not struck. The swing is still paid for, so choosing
     * to attack beside them costs energy and selection can act on that. */
    const Genome *theirs = &p->items[other].genome;
    if (genome_kinship(&c->genome, theirs) >= s->family_peace) {
        return false;
    }
    /* Nor, by a plant-eater, is anyone of a similar colour: what a creature
     * looks like is what can be seen on screen, and two who look alike can be
     * distant by their genes. A hunter (rules 15) spares only its close
     * relatives: to it anyone else is a meal, whatever its colour. The
     * territorial drive keeps the colour rule for everyone (looks_alike). */
    if (!creature_is_hunter(c) &&
        hue_distance(c->genome.g[GENE_HUE], theirs->g[GENE_HUE]) < s->colour_peace) {
        return false;
    }
    return true;
}

/* Whether two creatures look alike: hues within colour_peace. The
 * territorial drive spares them, a hunter's or not (rules 15). */
static bool looks_alike(const Creature *a, const Creature *b, const Settings *s)
{
    return hue_distance(a->genome.g[GENE_HUE], b->genome.g[GENE_HUE]) < s->colour_peace;
}

int creature_attack_target(const World *w, const Pool *p, int idx,
                           const Settings *s)
{
    const Creature *c = &p->items[idx];
    int ahead = cell_towards(w, c->x, c->y, c->heading);
    if (c->up > 0) {
        /* From the air a strike aims at whoever is on the ground right below,
         * or else at whoever is on the ground of the cell ahead (the livelier
         * hunting design, section 9): a reach, as a ground strike reaches the
         * cell ahead. Whether to strike at all is still the brain's choice. */
        int below = w->occupant[world_idx(w, c->x, c->y)];
        if (may_strike(p, c, idx, below, s)) {
            return below;
        }
    }
    int other = w->occupant[ahead];
    return may_strike(p, c, idx, other, s) ? other : -1;
}

/* Adds a hit to the target's ring, over its oldest once the ring is full. */
static void note_hit(Creature *target, uint32_t by, uint32_t now)
{
    target->recent_hits[target->hits_taken % HITS_KEPT] = (Hit){by, now};
    target->hits_taken++;
    target->fear = 1.0f; /* B8 */
}

/* Whether a hit landing now starts a fight: the first hit of its life, or the
 * first after more than FIGHT_GAP quiet ticks. Read before the hit joins the ring. */
static bool starts_fight(const Creature *target, uint32_t now)
{
    if (target->hits_taken == 0) {
        return true;
    }
    const Hit *last = &target->recent_hits[(target->hits_taken - 1) % HITS_KEPT];
    return now - last->tick > FIGHT_GAP;
}

/* The life stories' side of a landed hit, which took the target's health from
 * before to where it is now. The target's death itself is noted by the Sim's
 * accounting, where it dies. */
static void record_hit(Pool *p, Creature *c, Creature *target, float before,
                       const Settings *s)
{
    if (p->chronicle == NULL) {
        return;
    }
    if (starts_fight(target, p->now)) {
        chronicle_note(p->chronicle, target,
                       (LifeEvent){.tick = p->now, .kind = LIFE_ATTACKED,
                                   .other_id = c->id});
    }
    if (target->health <= 0.0f) {
        uint8_t kind = creature_is_hunter(target) ? LIFE_KILL_HUNTER : LIFE_KILL;
        chronicle_note(p->chronicle, c,
                       (LifeEvent){.tick = p->now, .kind = kind,
                                   .other_id = target->id});
        return;
    }
    float heavy = HEAVY_WOUND * creature_max_health(target, s);
    if (before >= heavy && target->health < heavy) {
        /* A share of an unhurt body's health, as a whole percentage. Converting
         * a float to an int cuts the fraction off; the value is 0 to 25 here. */
        float left = 100.0f * target->health / creature_max_health(target, s);
        chronicle_note(p->chronicle, target,
                       (LifeEvent){.tick = p->now, .kind = LIFE_WOUNDED,
                                   .other_id = c->id, .value = (int32_t)left});
    }
}

float creature_exposure(float cover, bool from_air, const Settings *s)
{
    float exposed = s->exposed_bonus + (from_air ? s->dive_exposed_bonus : 0.0f);
    float scale = 1.0f + exposed * (1.0f - cover) - s->herd_guard * cover;
    return scale > 0.0f ? scale : 0.0f; /* never a negative chance */
}

/* What one landed hit takes from the target, at attacker size a. A share of it
 * is blocked rather than an amount, so armour never makes anyone untouchable at
 * the default setting. The floor is for an armour_block above 1, where the
 * share would go negative and a hit would heal. */
static float hit_damage(const Creature *c, const Creature *target, float a,
                        const Settings *s)
{
    float raised = 1.0f + s->weapon_damage * c->genome.g[GENE_WEAPON];
    float left = 1.0f - s->armour_block * target->genome.g[GENE_ARMOUR];
    float hit = s->bite_damage * a * raised;
    if (c->up > 0) {
        hit += s->dive_strike_bonus * a; /* the weight of a dive behind it */
    }
    return hit * (left > 0.0f ? left : 0.0f);
}

/* Whether wings make a hit that would land miss: chance wing_dodge times the
 * wing gene, the mirror of armour (which takes a share off a hit that lands).
 * The random number is drawn only when a dodge is possible at all, so a world
 * with wing_dodge 0 draws what it did without wings. */
static bool dodged(const Creature *target, const Settings *s, Rng *r)
{
    float chance = s->wing_dodge * target->genome.g[GENE_WINGS];
    return chance > 0.0f && rng_unit(r) < chance;
}

/* A bitten sleeper wakes: it rests with nothing left to hold, so its brain
 * chooses again on its next turn, this tick or the next. A creature already
 * awake is left doing what it was doing, so a second hit changes nothing. */
void creature_wake(Creature *c)
{
    if (creature_asleep(c)) {
        c->current.kind = ACT_REST;
        c->current.hold = 1;
        c->hold_left = 0;
        c->hibernating = 0;
    }
}

/* A kill from the air or at sea: into the pool's ring for the notices, and
 * into the hunter's story for the Documentary camera. Changes no rule. */
static void note_hunt(Pool *p, Creature *c, const Creature *target, uint8_t kind)
{
    /* A creature_habitat value is 0 to 2: it fits a uint8_t. */
    p->hunts[p->hunts_total % HUNTS_KEPT] =
        (HuntNote){.tick = p->now, .hunter = c->id, .prey = target->id, .kind = kind,
                   .prey_habitat = (uint8_t)creature_habitat(target)};
    p->hunts_total++;
    if (p->chronicle != NULL) {
        if (kind == HUNT_DIVE) {
            c->tally.dive_kills++;
        } else {
            c->tally.sea_kills++;
        }
    }
}

/* What one landed hit by c (size a) takes from the target, all told: what
 * hit_damage gives, held to the cap (a share of the target's unhurt health,
 * fight_cap), then cut to brace_damage if the target is braced. The cap comes
 * after weapon and armour, so they still decide how close a hit gets to it. */
static float landed_damage(const Creature *c, const Creature *target, float a,
                           bool from_sky, const Settings *s)
{
    float hit = hit_damage(c, target, a, s);
    float cap = fight_cap(a, creature_size(target, s), from_sky, s) *
                creature_max_health(target, s);
    if (hit > cap) {
        hit = cap;
    }
    if (target->braced) {
        hit *= s->brace_damage;
    }
    return hit;
}

/* A swing by creature idx at the creature in slot (-1: at nothing). It costs
 * the same energy and wind, hit or miss or swing at nothing. The target is only
 * hurt: if its health reaches 0 it stops acting, and the end-of-tick accounting
 * kills it and leaves its body as carrion, so the attacker gains nothing
 * directly. chosen: the brain chose it (ACT_ATTACK), as against the territory
 * drive; only chosen hits are told to the tactic watch, which must never take a
 * reflex for a tactic. Returns slot. */
static int strike(const World *w, Pool *p, int idx, int slot, const Settings *s,
                  Rng *r, bool chosen)
{
    Creature *c = &p->items[idx];
    c->energy -= s->attack_cost;
    /* The odds come from the wind it swings with, before the swing spends any. */
    float share = fight_hit_share(c);
    c->wind = clamp01(c->wind - s->wind_strike_cost);
    p->dive_swings += c->up > 0; /* measures for the hunting verdict, read by no rule */
    if (slot < 0) {
        return -1;
    }
    Creature *target = &p->items[slot];
    bool dive_at_walker = c->up > 0 && creature_habitat(target) == HABITAT_LAND;
    p->dive_aimed_land += dive_at_walker;
    float a = creature_size(c, s);
    int others = creature_others_recently(target, c->id, p->now, s->gang_window);
    /* The surprise strike (rules 20): an animal that is not afraid, of a
     * hunter it sees or of an attack it noticed, is caught off guard. Read
     * before the hit, which frightens it. */
    float unaware = creature_unaware(target);
    float weight = 1.0f + (float)others * s->gang_bonus + s->surprise_bonus * unaware;
    /* The quarry's notice split (rules 21): relatives on it from another
     * side make it harder to watch them all. */
    if (s->pack_bonus > 0.0f) {
        float help = creature_pack_help(w, p, c, target, s);
        if (help > 0.0f) {
            weight += s->pack_bonus * help;
            p->pack_strikes++; /* measures, read by no rule */
            p->pack_help += help;
        }
    }
    float chance = attack_odds_weighted(a, creature_size(target, s), s->attack_steepness,
                                        weight) * share;
    /* The confusion effect (2026-12-13): relatives close round the target
     * (kin_share_around, what a hunter sees as VIEW_ALONE) make it harder to
     * single out and strike; one alone, a straggler or one at the edge of
     * its herd, is easier. From 1 + exposed_bonus with none of the 8 cells
     * round it holding a relative, down to 1 - herd_guard with all 8. A
     * strike from the air, which must single one animal out of the group
     * below, gains dive_exposed_bonus more on an exposed one. */
    if (s->exposed_bonus != 0.0f || s->herd_guard != 0.0f ||
        (c->up > 0 && s->dive_exposed_bonus != 0.0f)) {
        chance *= creature_exposure(kin_share_around(w, p, target, s), c->up > 0, s);
    }
    /* Talons in: a flyer that stooped on this animal and grips it beside it
     * does not miss. Nothing is in doubt, so nothing is drawn; || stops at a
     * true left side. Jaws hold the prey in place but each bite must still
     * land. */
    bool gripped = fight_grip_at(p, idx, slot) == GRIP_TALONS;
    if (gripped && s->grip_break > 0.0f) {
        /* Herd-mates round it break the grip (2026-12-14): the more of the 8
         * cells round the target hold its relatives, the likelier the talons
         * are shaken loose. Loose, it is a fight on the ground like any
         * other: this strike and the next must land by the odds. */
        float shake = s->grip_break * kin_share_around(w, p, target, s);
        if (shake > 0.0f && rng_unit(r) < shake) {
            c->fight_grip = GRIP_NONE;
            gripped = false;
        }
    }
    /* With talon_hold below 1, a gripped strike is sure only that often;
     * otherwise it must land by the odds like any strike. Drawn only when in
     * doubt, so talon_hold 1 draws what it always did. */
    bool sure = gripped && (s->talon_hold >= 1.0f || rng_unit(r) < s->talon_hold);
    if (sure || (rng_unit(r) < chance && !dodged(target, s, r))) {
        float before = target->health;
        if (dive_at_walker) {
            p->dive_hits_land++;
            p->dive_hit_share_sum += before / creature_max_health(target, s);
        }
        /* From the sky: a dive now, or a flyer that stooped on this same
         * animal and fights on beside it with its talons in. */
        bool from_sky = c->up > 0 || fight_grip_at(p, idx, slot) == GRIP_TALONS;
        /* The follow help: the followed creature takes a little less. */
        target->health -= landed_damage(c, target, a, from_sky, s) *
                          pool_follow_pay(p, target, s);
        target->hurt_tick += before - target->health;
        target->wind = clamp01(target->wind - s->wind_hit_cost);
        record_hit(p, c, target, before, s); /* reads the ring before the hit */
        bool killed = before > 0.0f && target->health <= 0.0f;
        if (killed && creature_is_hunter(c) && creature_sea_body(c) &&
            creature_sea_body(target)) {
            p->sea_kills++; /* a measure for the sea verdict, read by no rule */
        }
        if (killed && from_sky) {
            /* Measures for the hunting verdict, read by no rule: a kill from
             * the sky, by the dive itself or by the talons that followed it. */
            p->dive_kills++;
            p->dive_kills_land += creature_habitat(target) == HABITAT_LAND;
            note_hunt(p, c, target, HUNT_DIVE);
        } else if (killed && creature_sea_body(c) && creature_sea_body(target)) {
            note_hunt(p, c, target, HUNT_SEA);
        }
        if (chosen) {
            tactics_note_hit(p->tactics, w, p, c, target, target->health <= 0.0f,
                             unaware, s);
        }
        note_hit(target, c->id, p->now);
        creature_wake(target);
        /* Whatever it was holding ends too, so its brain chooses again on its
         * next turn: otherwise an animal in the middle of a long action (a walk
         * held for 30 ticks, say) could never answer a fight at all. */
        target->hold_left = 0;
        fight_join(p, idx, slot); /* the newest to hit it is its opponent */
        alarm_attack(w, p, idx, slot, killed, s, r);
    }
    return slot;
}

/* An attack on whatever stands ahead (creature_attack_target). */
static int act_attack(const World *w, Pool *p, int idx, const Settings *s,
                      Rng *r, bool chosen)
{
    int slot = creature_attack_target(w, p, idx, s);
    return strike(w, p, idx, slot, s, r, chosen);
}

/* How much one bite of carrion on cell i would take. A larger mouth takes more. */
static float carrion_take(const World *w, int i, const Creature *c,
                          const Settings *s)
{
    float mouth = s->bite_meat_energy * creature_size(c, s);
    return w->carrion[i] < mouth ? w->carrion[i] : mouth;
}

/* How many density steps a bite by c would take from plant cell i: what its
 * mouth can take, up to what the plant holds. A leaf plant standing bare for
 * the season (flora.h) has nothing to take. */
static int plant_take(const World *w, int i, const Creature *c, const Settings *s,
                      int season)
{
    if (plant_is_bare(&w->plant[i], season)) {
        return 0;
    }
    int mouth = bite_steps(creature_size(c, s));
    /* What a bite may reach: never the root, which regrows the plant. */
    int edible = (int)w->veg[i] - s->plant_leaf_root;
    if (edible <= 0) {
        return 0;
    }
    return edible < mouth ? edible : mouth;
}

/* The share of a food's energy a digestion gene of this value gets out of it:
 * from digest_floor (gene 0) to 1 (gene 1, with the other two genes at 0). A
 * strong other gene takes from what lies above the floor, never the floor. */
static float digest_eff(float gene, float other_a, float other_b, const Settings *s)
{
    float other = other_a > other_b ? other_a : other_b;
    float above = (1.0f - s->digest_floor) * gene * (1.0f - s->digest_tradeoff * other);
    return s->digest_floor + above;
}

static float leaf_eff(const Creature *c, const Settings *s)
{
    return digest_eff(c->genome.g[GENE_LEAF], c->genome.g[GENE_FRUIT],
                      c->genome.g[GENE_MEAT], s);
}

static float fruit_eff(const Creature *c, const Settings *s)
{
    return digest_eff(c->genome.g[GENE_FRUIT], c->genome.g[GENE_LEAF],
                      c->genome.g[GENE_MEAT], s);
}

static float meat_eff(const Creature *c, const Settings *s)
{
    return digest_eff(c->genome.g[GENE_MEAT], c->genome.g[GENE_LEAF],
                      c->genome.g[GENE_FRUIT], s);
}

static float meat_gain(const Creature *c, float take, const Settings *s)
{
    return take * meat_eff(c, s);
}

/* What one density step of this plant's leaves gives c: nothing from a fruit
 * tree, and less for a weak leaf gene. */
static float leaf_gain(const Creature *c, const Plant *plant, const Settings *s)
{
    if (plant_offers_fruit(plant)) {
        return 0.0f;
    }
    return s->bite_veg_energy * leaf_eff(c, s);
}

/* How many whole fruit a bite by c would take from plant cell i. Worked out in
 * floats and only then converted: fruit from a damaged save could be too large
 * for an int, and that conversion would be undefined. mouth is small, so
 * whichever is returned fits. */
static int fruit_take(const World *w, int i, const Creature *c, const Settings *s)
{
    float mouth = (float)bite_steps(creature_size(c, s));
    float whole = floorf(w->plant[i].fruit);
    return (int)(whole < mouth ? whole : mouth);
}

/* Eats what its mouth can take of the carrion ahead. */
static void eat_carrion(World *w, Creature *c, int ahead, const Settings *s)
{
    float take = carrion_take(w, ahead, c, s);
    float level = w->carrion_level[ahead]; /* read before it may be reset */
    w->carrion[ahead] -= take;
    if (w->carrion[ahead] < CARRION_MIN) {
        w->carrion[ahead] = 0.0f;
        w->carrion_level[ahead] = 0.0f;
    }
    float gain = meat_gain(c, take, s);
    c->energy += gain;
    creature_ate(c, gain, level);
}

/* Eats what its mouth can take of the leaves on this cell. When that leaves
 * the cell bare, flora_step resets the cell's age on the next tick. Harm may
 * take the plant's energy to 0, and then it starts withering on the next tick. */
static void eat_leaves(World *w, Creature *c, int cell, const Settings *s,
                       int season)
{
    Plant *plant = &w->plant[cell];
    int take = plant_take(w, cell, c, s, season);
    /* veg is a uint8_t, promoted to int for the subtraction. The result is
     * between 0 and what it held, so the cast back loses nothing. */
    w->veg[cell] = (uint8_t)(w->veg[cell] - take);
    float energy = plant->energy - (float)take * s->plant_leaf_harm;
    plant->energy = energy < 0.0f ? 0.0f : energy;
    float gain = (float)take * leaf_gain(c, plant, s);
    c->energy += gain;
    creature_ate(c, gain, 1.0f); /* plants are level 1 */
}

/* How many steps of plankton a bite by c would take from deep cell i. */
static int plankton_take(const World *w, int i, const Creature *c, const Settings *s)
{
    int mouth = bite_steps(creature_size(c, s));
    int there = plankton_steps(w, i);
    return there < mouth ? there : mouth;
}

/* What one step of plankton gives c: a leaf step's energy, by its leaf gene. */
static float plankton_gain(const Creature *c, const Settings *s)
{
    return s->bite_veg_energy * leaf_eff(c, s);
}

/* Eats what its mouth can take of the plankton on this deep cell. Plankton is
 * a level-1 food, like plants. */
static void eat_plankton(World *w, Creature *c, int cell, const Settings *s)
{
    int take = plankton_take(w, cell, c, s);
    float left = w->plankton[cell] - (float)take * PLANKTON_STEP;
    /* Float subtraction may land a hair below 0 (0.75 - 3 * 0.25 is exact, but
     * plankton that grew to 0.7500001 is not): never keep a negative amount. */
    w->plankton[cell] = left > 0.0f ? left : 0.0f;
    float gain = (float)take * plankton_gain(c, s);
    c->energy += gain;
    creature_ate(c, gain, 1.0f);
}

bool creature_fish_eater(const World *w, const Creature *c)
{
    if (creature_sea_body(c)) {
        return true;
    }
    return creature_flyer(c) && c->up == 0 &&
           w->terrain[world_idx(w, c->x, c->y)] == TERRAIN_WATER;
}

/* How much energy one bite of the fish on cell i would take: what the mouth
 * takes of carrion, up to what the cell's fish hold (fish_energy a full cell). */
static float fish_take(const World *w, int i, const Creature *c, const Settings *s)
{
    float mouth = s->bite_meat_energy * creature_size(c, s);
    float there = w->fish[i] * s->fish_energy;
    return there < mouth ? there : mouth;
}

/* What c gets from taking that much: fish_yield of it, then digested as meat.
 * Below carrion's whole take, so a large kill still pays a sea hunter more. */
static float fish_gain(const Creature *c, float take, const Settings *s)
{
    return take * s->fish_yield * meat_eff(c, s);
}

/* Eats what its mouth can take of the fish on this deep cell. Fish are a
 * level-2 food: they eat plankton, a level-1 one. The meal is remembered as
 * the newest, so the fish nearby slide away from it for a while (fish.h). */
static void eat_fish(World *w, Creature *c, int cell, uint32_t now, const Settings *s)
{
    float take = fish_take(w, cell, c, s);
    /* fish_energy is above 0 whenever take is: a cell of 0 energy gives 0. */
    float left = s->fish_energy > 0.0f ? w->fish[cell] - take / s->fish_energy : 0.0f;
    w->fish[cell] = left > 0.0f ? left : 0.0f;
    float gain = fish_gain(c, take, s);
    c->energy += gain;
    creature_ate(c, gain, 2.0f);
    c->fish_meal_at = now;
    c->fish_fed = 1;
}

/* Eats whole fruit. The plant paid for it when it was made, so nothing else
 * happens to the plant. A creature already carrying a seed keeps that one: if
 * a newer seed replaced it, a steady fruit-eater would never drop any. */
static void eat_fruit(World *w, Creature *c, int cell, const Settings *s, Rng *r)
{
    Plant *plant = &w->plant[cell];
    int take = fruit_take(w, cell, c, s);
    plant->fruit -= (float)take;
    float gain = (float)take * s->bite_fruit_energy *
                 fruit_eff(c, s);
    c->energy += gain;
    creature_ate(c, gain, 1.0f);
    if (c->gut_ticks == 0) {
        plant_make_seed(&c->gut_seed, plant, r, s);
        c->gut_ticks = plant_gut_ticks(&c->gut_seed, s);
    }
}

/* One tick of carrying a seed. On the last one it drops where the creature
 * stands, which sprouts only if that soil is bare. */
static void carry_seed(World *w, Creature *c, const Settings *s)
{
    if (c->gut_ticks == 0) {
        return;
    }
    c->gut_ticks--;
    if (c->gut_ticks == 0) {
        plant_sow(w, world_idx(w, c->x, c->y), &c->gut_seed, s->plant_dung_start);
    }
}

bool creature_is_hunter(const Creature *c)
{
    /* Against whichever plant food it digests better. */
    float leaf = c->genome.g[GENE_LEAF];
    float fruit = c->genome.g[GENE_FRUIT];
    return c->genome.g[GENE_MEAT] > (leaf > fruit ? leaf : fruit);
}

bool creature_counts_as_plant_eater(const Creature *c, const Settings *s)
{
    if (s->cap_by_level) {
        return c->level < LEVEL_MEAT;
    }
    return !creature_is_hunter(c);
}

/* The reasoning behind creature_bite_choice:
 *
 * A bite looks at the eight cells around the creature, starting with the
 * one ahead and going clockwise; on a tie, the first one seen wins.
 *
 * Food on a cell holding a creature is covered by it and is not eaten.
 * Among the free cells, the bite takes the food (plants or carrion) that
 * gives this creature the most energy, carrion first on a tie, and on one
 * plant fruit before leaves on a tie, since fruit costs the plant nothing; a bite
 * that would gain nothing does nothing. Hurting anyone takes ACT_ATTACK. */
BiteChoice creature_bite_choice(const World *w, const Pool *p, int idx,
                                const Settings *s)
{
    const Creature *c = &p->items[idx];
    int food_cell = -1;
    bool food_is_carrion = false;
    bool food_is_fruit = false;
    bool food_is_plankton = false;
    bool food_is_fish = false;
    float best_gain = 0.0f;
    bool sea = creature_sea_body(c);
    bool fish_eater = creature_fish_eater(w, c);

    /* AROUND_ is clockwise from north, two steps per heading. */
    int start = 2 * c->heading;
    for (int k = 0; k < 8; k++) {
        int dir = (start + k) % 8;
        int cell = world_idx(w, c->x + AROUND_X[dir], c->y + AROUND_Y[dir]);
        if (w->occupant[cell] >= 0) {
            continue; /* the food under a creature is covered */
        }
        if (w->carrion[cell] > 0.0f) {
            float gain = meat_gain(c, carrion_take(w, cell, c, s), s);
            if (gain > best_gain) {
                best_gain = gain;
                food_cell = cell;
                food_is_carrion = true;
                food_is_fruit = false;
                food_is_plankton = false;
                food_is_fish = false;
            }
        }
        if (fish_eater && w->fish[cell] > 0.0f) {
            float gain = fish_gain(c, fish_take(w, cell, c, s), s);
            if (gain > best_gain) {
                best_gain = gain;
                food_cell = cell;
                food_is_carrion = false;
                food_is_fruit = false;
                food_is_plankton = false;
                food_is_fish = true;
            }
        }
        /* Plankton grows only on deep water, where no plant does. */
        if (sea && w->terrain[cell] == TERRAIN_WATER) {
            float gain = (float)plankton_take(w, cell, c, s) * plankton_gain(c, s);
            if (gain > best_gain) {
                best_gain = gain;
                food_cell = cell;
                food_is_carrion = false;
                food_is_fruit = false;
                food_is_plankton = true;
                food_is_fish = false;
            }
            continue;
        }
        if (w->veg[cell] > 0) {
            float leaves = (float)plant_take(w, cell, c, s, p->season) *
                           leaf_gain(c, &w->plant[cell], s);
            float fruit = (float)fruit_take(w, cell, c, s) * s->bite_fruit_energy *
                          fruit_eff(c, s);
            float gain = fruit >= leaves ? fruit : leaves;
            if (gain > best_gain) {
                best_gain = gain;
                food_cell = cell;
                food_is_carrion = false;
                food_is_fruit = fruit >= leaves;
                food_is_plankton = false;
                food_is_fish = false;
            }
        }
    }

    BiteChoice choice = {BITE_NOTHING, -1, false, false};
    if (food_cell >= 0) {
        choice.fruit = food_is_fruit;
        choice.plankton = food_is_plankton;
        choice.kind = food_is_carrion ? BITE_CARRION
                      : food_is_fish  ? BITE_FISH
                                      : BITE_PLANT;
        choice.cell = food_cell;
    }
    return choice;
}

/* A mouth built for meat bites whatever stands in front of it: with
 * bite_strikes on, a hunter's bite at a creature an attack would strike is
 * that attack, cost and odds included, and counts as chosen, since the brain
 * chose to bite. Without it, the brain had to link "stranger ahead" to a
 * separate attack output, and almost never did (2026-11-10 hunt probe: 89 %
 * of attacks struck an empty cell). */
/* After a bite that gave gain energy from the food on cell: a meal worth at
 * least meal_place_share of what mating needs is remembered, place and tick. */
static void remember_meal(Creature *c, float gain, int cell, const World *w,
                          uint32_t now, const Settings *s)
{
    if (cell < 0 || gain < s->meal_place_share * creature_mate_needs(c, s)) {
        return;
    }
    c->meal_x = cell % w->w;
    c->meal_y = cell / w->w;
    c->meal_at = now;
    c->meal_known = 1;
}

static void act_bite(World *w, Pool *p, int idx, const Settings *s, Rng *r)
{
    Creature *c = &p->items[idx];
    if (s->bite_strikes && creature_is_hunter(c) &&
        creature_attack_target(w, p, idx, s) >= 0) {
        act_attack(w, p, idx, s, r, true);
        return;
    }
    BiteChoice choice = creature_bite_choice(w, p, idx, s);
    float before = c->energy;
    switch (choice.kind) {
    case BITE_CARRION:
        eat_carrion(w, c, choice.cell, s);
        break;
    case BITE_PLANT:
        if (choice.plankton) {
            eat_plankton(w, c, choice.cell, s);
        } else if (choice.fruit) {
            eat_fruit(w, c, choice.cell, s, r);
        } else {
            eat_leaves(w, c, choice.cell, s, p->season);
        }
        break;
    case BITE_FISH:
        eat_fish(w, c, choice.cell, p->now, s);
        if (p->chronicle != NULL) {
            c->tally.fish_meals++; /* the story's count, as kills are */
        }
        break;
    default:
        /* Nothing in reach: the effort is wasted, and it is paid for. */
        c->energy -= s->bite_empty_cost;
        break;
    }
    bool meat = choice.kind == BITE_CARRION || choice.kind == BITE_FISH;
    if (creature_flyer(c) && c->energy > before) {
        /* Measures for the air verdict, read by no rule. */
        if (meat) {
            p->air_meals_meat++;
            p->air_meals_fish += choice.kind == BITE_FISH;
        } else if (choice.kind == BITE_PLANT) {
            p->air_meals_plant++;
        }
    } else if (creature_sea_body(c) && c->energy > before && meat) {
        /* And for the hunting verdict. */
        p->sea_meals_meat++;
        p->sea_meals_fish += choice.kind == BITE_FISH;
    }
    remember_meal(c, c->energy - before, choice.cell, w, p->now, s);
}

void creature_start_family(Creature *c)
{
    c->lineage = c->id;
    c->family_hue = c->genome.g[GENE_HUE];
}

/* Grown up and fed enough to have a child. mate_age is an int checked to be
 * 0 or more when settings load, so the cast cannot make a huge number of it.
 * A creature an attack has just taken to 0 is dying, and must not become a
 * parent; the check for energy above 0 is for a mate_threshold of 0. */
static bool can_mate(const Creature *c, const Settings *s)
{
    return c->age >= (uint32_t)s->mate_age && c->health > 0.0f &&
           c->energy > 0.0f && c->energy >= creature_mate_needs(c, s);
}

/* How a partner ranks under the same-species rule (mate_same_kind): not a
 * partner; a stranger drawn as another animal, a partner only while the rule
 * fades in; a close relative; the same animal. Higher is preferred. With the
 * rule off every partner ranks MATE_SAME, so nothing changes. */
enum { MATE_NONE, MATE_STRANGER, MATE_KIN, MATE_SAME };

/* The share of the fade-in still to come at the pool's tick: 1 at tick 0,
 * falling in a straight line to 0 at mate_kind_years years, then 0. */
static float kind_fade_left(const Pool *p, const Settings *s)
{
    float span = s->mate_kind_years * (float)s->ticks_per_year;
    if (!(span > 0.0f)) {
        return 0.0f; /* a fade of 0 years: the whole line from tick 0 */
    }
    float left = 1.0f - (float)p->now / span;
    return left > 0.0f ? left : 0.0f;
}

/* The rank of the pair c and o under the rule; own_kind is creature_kind(c),
 * worked out once by the caller since c is weighed against many. Kinship is
 * asked only when the animals differ: it is the costly one (cached). */
static int kind_rank(const Pool *p, const Creature *c, int own_kind,
                     const Creature *o, const Settings *s)
{
    if (creature_kind(o) == own_kind) {
        return MATE_SAME;
    }
    if (pool_kinship(p, c, o) >= s->mate_kin_pass) {
        return MATE_KIN;
    }
    return kind_fade_left(p, s) > 0.0f ? MATE_STRANGER : MATE_NONE;
}

/* The rank of the creature in slot other as c's partner now (a MATE_ value):
 * MATE_NONE when it is none. own_kind is creature_kind(c) when the rule is on;
 * with it off it is not read. */
static int partner_rank(const Pool *p, const Creature *c, int own_kind, int other,
                        const Settings *s)
{
    if (other < 0) {
        return MATE_NONE; /* an empty cell */
    }
    const Creature *o = &p->items[other];
    /* On a world narrower than the search, a far cell can wrap round onto c
     * itself, and c has just made its wish: without this it would pair with
     * itself. Two pointers into one array are equal only for the same slot. */
    if (o == c) {
        return MATE_NONE;
    }
    /* A sleeper is no partner, whatever wish it fell asleep with. */
    if (!(o->mate_wish > 0 && !creature_asleep(o) && can_mate(o, s) &&
          genome_body_likeness(&c->genome, &o->genome) >= s->mate_barrier)) {
        return MATE_NONE;
    }
    return s->mate_same_kind ? kind_rank(p, c, own_kind, o, s) : MATE_SAME;
}

/* Whether the creature in slot other can be c's partner now. */
static bool is_partner_for(const Pool *p, const Creature *c, int other,
                           const Settings *s)
{
    int own_kind = s->mate_same_kind ? creature_kind(c) : -1;
    return partner_rank(p, c, own_kind, other, s) != MATE_NONE;
}

/* The k-th cell, 0 <= k < 8 * d, of the square ring d steps from the centre,
 * walked clockwise from its top-left corner: top row, right side, bottom row,
 * left side, each side 2 * d cells long. Written to *dx and *dy. */
static void ring_cell(int d, int k, int *dx, int *dy)
{
    int side = k / (2 * d);
    int t = k % (2 * d);
    switch (side) {
    case 0: *dx = -d + t; *dy = -d; break;
    case 1: *dx = d; *dy = -d + t; break;
    case 2: *dx = d - t; *dy = d; break;
    default: *dx = -d; *dy = d - t; break;
    }
}

int creature_nearest_cell_for(const World *w, int x, int y, bool sea, int radius)
{
    int own = world_idx(w, x, y);
    if (world_walkable_for(w, own, sea)) {
        return own; /* where it stands already suits that body */
    }
    return creature_nearest_ground(w, x, y, (BodyKind){sea, false}, radius);
}

int creature_nearest_ground(const World *w, int x, int y, BodyKind body, int radius)
{
    int own = world_idx(w, x, y);
    if (cell_is_free(w, own, body)) {
        return own;
    }
    for (int d = 1; d <= radius; d++) {
        /* A ring of side 2d + 1 has 8d cells. */
        for (int k = 0; k < 8 * d; k++) {
            int dx, dy;
            ring_cell(d, k, &dx, &dy);
            int cell = world_idx(w, x + dx, y + dy);
            if (cell_is_free(w, cell, body)) {
                return cell;
            }
        }
    }
    return -1;
}

/* The best partner found so far by find_partner: its slot (-1 for none), its
 * rank under the same-species rule and its kinship (read only with
 * mate_by_kin on). */
typedef struct {
    int slot, rank;
    float kin;
} BestPartner;

/* Weighs the creature in slot other as c's partner: if it is one, and better
 * than the best so far, it becomes the best. Better means a higher rank under
 * the same-species rule (always equal with the rule off), then, with
 * mate_by_kin on, more related to c. Returns true when the search can stop
 * here: with mate_by_kin off, the first partner of the top rank found is the
 * one. Only a strictly better one replaces the best, so of two as good the one
 * found first, the nearer, stays. */
static bool weigh_partner(const Pool *p, const Creature *c, int own_kind, int other,
                          const Settings *s, BestPartner *best)
{
    int rank = partner_rank(p, c, own_kind, other, s);
    if (rank == MATE_NONE) {
        return false;
    }
    if (!s->mate_by_kin) {
        if (rank > best->rank) {
            best->slot = other;
            best->rank = rank;
        }
        /* With the rule off every partner is MATE_SAME: the first one found,
         * as before the rule. */
        return rank == MATE_SAME;
    }
    float kin = pool_kinship(p, c, &p->items[other]);
    if (rank > best->rank || (rank == best->rank && kin > best->kin)) {
        best->slot = other;
        best->rank = rank;
        best->kin = kin;
    }
    return false;
}

/* The slot of a creature within mate_reach steps that wishes to mate and still
 * can; -1 for none. The 8 cells beside come first, then each wider ring. With
 * mate_by_kin off the first one found is chosen, so a nearer partner always wins
 * over a farther one; on, every cell in reach is weighed and the most related
 * wins (weigh_partner). Each ring is looked round from a random start so that no
 * side is favoured. The first ring is read in the AROUND order with the one draw
 * it always had, so a mate_reach of 1 draws the same numbers as before the
 * setting and gives the same worlds. With mate_by_kin on, every ring is drawn
 * for even when a partner was found beside: a different count of draws, so
 * different worlds, which a new rule gives anyway. */
/* The partner c courts, while that one is still in reach and still a partner
 * for it (B9): a courtship goes on with the same partner rather than jumping
 * to whoever else is beside it. -1 when there is none. */
static int courted_partner(const World *w, const Pool *p, const Creature *c,
                           const Settings *s)
{
    if (c->court_ticks == 0 || c->court_slot < 0 || c->court_slot >= p->capacity) {
        return -1;
    }
    const Creature *o = &p->items[c->court_slot];
    if (!o->alive || o->id != c->court_with || o->up > 0) {
        return -1;
    }
    int dx = abs(wrapped_delta(c->x, o->x, w->w));
    int dy = abs(wrapped_delta(c->y, o->y, w->h));
    if ((dx > dy ? dx : dy) > s->mate_reach) {
        return -1;
    }
    return is_partner_for(p, c, c->court_slot, s) ? c->court_slot : -1;
}

static int find_partner(const World *w, const Pool *p, const Creature *c,
                        const Settings *s, Rng *r)
{
    int courted = courted_partner(w, p, c, s);
    if (courted >= 0) {
        return courted;
    }
    /* Below any kinship (0 to 1) and any rank, so the first partner weighed
     * always counts. */
    BestPartner best = {-1, MATE_NONE, -1.0f};
    int own_kind = s->mate_same_kind ? creature_kind(c) : -1;
    int start = (int)rng_below(r, 8);
    for (int k = 0; k < 8; k++) {
        int dir = (start + k) % 8;
        int cell = world_idx(w, c->x + AROUND_X[dir], c->y + AROUND_Y[dir]);
        if (weigh_partner(p, c, own_kind, w->occupant[cell], s, &best)) {
            return best.slot;
        }
    }
    for (int d = 2; d <= s->mate_reach; d++) {
        int cells = 8 * d;
        /* cells is at most 32 (mate_reach is at most 4), so the cast is safe. */
        int from = (int)rng_below(r, (uint32_t)cells);
        for (int k = 0; k < cells; k++) {
            int dx, dy;
            ring_cell(d, (from + k) % cells, &dx, &dy);
            int cell = world_idx(w, c->x + dx, c->y + dy);
            if (weigh_partner(p, c, own_kind, w->occupant[cell], s, &best)) {
                return best.slot;
            }
        }
    }
    return best.slot;
}

/* A free cell beside c that a body (sea or land) can stand on, looking round
 * from start; -1 for none. The body is the child's, not c's: a sea child of
 * land parents is born in the water beside them. */
static int free_cell_around(const World *w, const Creature *c, int start, BodyKind body)
{
    for (int k = 0; k < 8; k++) {
        int dir = (start + k) % 8;
        int cell = world_idx(w, c->x + AROUND_X[dir], c->y + AROUND_Y[dir]);
        if (cell_is_free(w, cell, body)) {
            return cell;
        }
    }
    return -1;
}

/* The family of a child by its colour, the rule with mate_mother_body off: the
 * parent's family whose colour it is closer to, or a new one of its own when
 * even that one is too far (family_split). */
static void join_family_by_colour(Creature *child, const Creature *a,
                                  const Creature *b, const Settings *s)
{
    /* It joins the family whose colour it is closer to. Only then is any distance
     * left real drift: naming it at random could give it one parent's colour and
     * the other's family, and two-coloured parents would found a family per birth. */
    float hue = child->genome.g[GENE_HUE];
    float a_off = hue_distance(hue, a->family_hue);
    float b_off = hue_distance(hue, b->family_hue);
    const Creature *family = a_off <= b_off ? a : b;
    child->lineage = family->lineage;
    child->family_hue = family->family_hue;
    if (hue_distance(hue, child->family_hue) > s->family_split) {
        creature_start_family(child);
    }
}

/* Fills in a newborn from its parents, with the heading and genes already
 * drawn (act_mate draws them first, since the genes decide where the child can
 * be born). Both parents pay here, together, so the energy is only moved: the
 * three of them hold afterwards what the two held before. a and b stay valid
 * across the pool_spawn before this: spawning never moves the array, which
 * was allocated once. Had items been reallocated to grow, they would now
 * point at freed memory. */
static void make_child(Creature *child, Creature *a, Creature *b,
                       const Genome *genes, uint8_t heading, const Settings *s)
{
    float from_a = a->energy * s->mate_share;
    float from_b = b->energy * s->mate_share;
    a->energy -= from_a;
    b->energy -= from_b;
    child->energy = from_a + from_b;
    child->heading = heading;
    child->level = (a->level + b->level) / 2.0f; /* until its first meal */
    /* A struct assignment copies every one of the GENOME_LEN floats: the
     * child gets its own genes, not a pointer to the local they were made in. */
    child->genome = *genes;
    bool sea = creature_sea_body(child);
    child->sea_line = (uint8_t)((a->sea_line || b->sea_line ||
                                 (sea && !creature_sea_body(a) &&
                                  !creature_sea_body(b)))
                                    ? 1
                                    : 0);
    bool flyer = creature_flyer(child);
    child->air_line = (uint8_t)((a->air_line || b->air_line ||
                                 (flyer && !creature_flyer(a) && !creature_flyer(b)))
                                    ? 1
                                    : 0);
    child->gifts = a->gifts | b->gifts;
    child->health = creature_max_health(child, s); /* needs the genes above */
    /* Its mother's family, whatever its colour (mate_mother_body): with her
     * family name and her animal's genes it is the animal she is. */
    if (s->mate_mother_body) {
        child->lineage = a->lineage;
        child->family_hue = a->family_hue;
    } else {
        join_family_by_colour(child, a, b, s);
    }
    a->mate_wish = 0;
    b->mate_wish = 0;
    /* A courtship ends with its child. */
    a->court_ticks = b->court_ticks = 0;
    a->court_with = b->court_with = 0;
    a->court_slot = b->court_slot = -1;
}

/* The life stories' side of a birth: the child's, and one event for each parent. */
static void record_birth(Pool *p, Creature *child, Creature *a, Creature *b)
{
    if (p->chronicle == NULL) {
        return;
    }
    child->tally.parents[0] = a->id;
    child->tally.parents[1] = b->id;
    chronicle_note(p->chronicle, child,
                   (LifeEvent){.tick = p->now, .kind = LIFE_BORN,
                               .other_id = a->id, .value = 1});
    LifeEvent had = {.tick = p->now, .kind = LIFE_CHILD, .other_id = child->id};
    chronicle_note(p->chronicle, a, had); /* had is copied in: a struct is */
    chronicle_note(p->chronicle, b, had); /* passed by value, like a number */
}

/* How the parents a and b stand to each other, a PARTNER_ value, by the
 * mating rule's own readings whether the rule is on or not. Read by no rule.
 * pool_kinship only answers from the cache or fills it, so asking changes no
 * other answer. */
static int partner_relation(const Pool *p, const Creature *a, const Creature *b,
                            const Settings *s)
{
    if (creature_kind(a) == creature_kind(b)) {
        return PARTNER_SAME;
    }
    return pool_kinship(p, a, b) >= s->mate_kin_pass ? PARTNER_FAMILY
                                                     : PARTNER_OTHER;
}

/* Notes a birth in the pool's ring, for the life page. */
static void note_birth(Pool *p, const Creature *child, const Creature *a,
                       const Creature *b, const Settings *s)
{
    p->births[p->births_total % BIRTHS_KEPT] =
        (BirthNote){.child = child->id, .parent_a = a->id, .parent_b = b->id,
                    .how = (uint8_t)partner_relation(p, a, b, s)};
    p->births_total++;
}

/* Whether a land with room for capacity creatures lets one more be born, with
 * alive already on it: chance 1 - alive / capacity, none at or above it. The
 * random number is drawn only when the answer is not already no. */
static bool room_on_the_land(int alive, float capacity, Rng *r)
{
    if (!(capacity > 0.0f)) {
        return false; /* no plants at all: no room (also catches NaN) */
    }
    /* alive is an int; the cast makes the division a float one. With plain
     * ints, alive / capacity would be 0 for every count below the capacity,
     * and the rule would never slow anything. */
    float full = (float)alive / capacity;
    return full < 1.0f && rng_unit(r) >= full;
}

/* Whether crowding lets a's pair have a child now, by the four birth rules in
 * settings.h (birth_room, birth_crowd_price, birth_capacity, birth_per_plant).
 * Each one that is off costs nothing: the crowd is only counted, and a random
 * number only drawn, when a rule needs it, so a world with all four off is the
 * world without them. */
static bool crowd_allows_birth(const World *w, const Pool *p, const Creature *a,
                               const Settings *s, Rng *r)
{
    if (s->birth_room > 0 || s->birth_crowd_price > 0.0f) {
        int crowd = creature_crowd(w, a, s->crowd_radius);
        if (s->birth_room > 0 && crowd > s->birth_room) {
            return false; /* no room to raise one */
        }
        int over = crowd - s->crowd_free;
        if (over > 0 &&
            a->energy < creature_mate_needs(a, s) *
                            (1.0f + s->birth_crowd_price * (float)over)) {
            return false; /* too dear here */
        }
    }
    if (s->birth_capacity > 0 &&
        !room_on_the_land(p->count, (float)s->birth_capacity, r)) {
        return false;
    }
    /* Each habitat has its own brake: a sea body's pair counts only the sea
     * bodies against the plankton, a land pair only the land bodies against
     * the plants, a flyers' pair only the flyers against a share of both
     * rooms together, since a flyer can feed over either. A mixed pair goes by
     * a's body. */
    /* room_scale (settings.h) widens or narrows every habitat's room alike,
     * so the land, the sea and the air keep their shares of a smaller world. */
    int habitat = creature_habitat(a);
    float land_room = s->room_scale * s->birth_per_plant * (float)p->plants;
    float sea_room = s->room_scale * s->birth_per_plankton * (float)p->plankton_rich;
    if (habitat == HABITAT_AIR) {
        if (s->birth_per_air > 0.0f &&
            !room_on_the_land(p->air_alive, s->birth_per_air * (land_room + sea_room),
                              r)) {
            return false;
        }
    } else if (habitat == HABITAT_SEA) {
        if (s->birth_per_plankton > 0.0f &&
            !room_on_the_land(p->sea_alive, sea_room, r)) {
            return false;
        }
    } else if (s->birth_per_plant > 0.0f &&
               !room_on_the_land(p->count - p->sea_alive - p->air_alive, land_room,
                                 r)) {
        return false;
    }
    return true;
}

/* See creature_act in creature.h. */
static int act_mate(World *w, Pool *p, int idx, const Settings *s, Rng *r)
{
    Creature *a = &p->items[idx];
    if (!can_mate(a, s)) {
        return -1;
    }
    /* mate_window is at most 65535 (the settings table), so this fits. */
    a->mate_wish = (uint16_t)s->mate_window;
    int partner = find_partner(w, p, a, s, r);
    if (partner < 0) {
        return -1;
    }
    /* Courtship (B9): the same partner, in reach and wishing, tick after
     * tick, court_ticks times before a child. A tick apart, or another
     * partner, starts it again. */
    if (s->court_ticks > 1) {
        const Creature *o = &p->items[partner];
        bool going_on = a->court_ticks > 0 && a->court_with == o->id &&
                        (uint32_t)(p->now - a->court_at) <= 1;
        a->court_ticks = going_on ? (uint8_t)(a->court_ticks < 255 ? a->court_ticks + 1
                                                                   : 255)
                                  : 1;
        a->court_with = o->id;
        a->court_slot = partner;
        a->court_at = p->now;
        if (a->court_ticks < s->court_ticks) {
            return -1;
        }
    }
    if (s->max_plant_eaters > 0 && creature_counts_as_plant_eater(a, s) &&
        p->plant_eaters >= s->max_plant_eaters) {
        return -1; /* too many plant-eaters already */
    }
    if (!crowd_allows_birth(w, p, a, s, r)) {
        return -1; /* nobody pays, and they can try again */
    }
    Creature *b = &p->items[partner];
    /* The same-species rule while it fades in: strangers drawn as different
     * animals have their child with the chance still left of the fade (one
     * draw, only for such a pair). Refused, they part: the courtship starts
     * again, so a pair cannot simply try every tick. */
    if (s->mate_same_kind &&
        kind_rank(p, a, creature_kind(a), b, s) == MATE_STRANGER &&
        !(rng_unit(r) < kind_fade_left(p, s))) {
        a->court_ticks = 0;
        return -1;
    }
    int start = (int)rng_below(r, 8);
    /* The child's heading and genes come before its cell, each a statement of
     * its own so the draws keep a fixed order. The genome is about 3 KB: a
     * local on the stack, copied into the child only if it is born. */
    uint8_t heading = (uint8_t)rng_below(r, HEADING_COUNT);
    Genome genes;
    genome_cross(&genes, &a->genome, &b->genome, r, s);
    BodyKind body = genome_body(&genes);
    int cell = free_cell_around(w, a, start, body);
    if (cell < 0) {
        cell = free_cell_around(w, b, start, body);
    }
    if (cell < 0) {
        return -1; /* no room for this body: nobody pays, they can try again */
    }
    int child_idx = pool_spawn_as(p, w, cell % w->w, cell / w->w, body);
    /* pool_spawn_as can move nothing (the pool is allocated once), so a and
     * idx still name the parent that chose to mate: its mother (B8). */
    if (child_idx < 0) {
        /* The cell suits the body and is free, so only a full pool said no. */
        p->births_refused++;
        return -1;
    }
    Creature *child = &p->items[child_idx];
    make_child(child, a, b, &genes, heading, s);
    child->mother = a->id;
    child->mother_slot = idx;
    child->father = b->id; /* the other parent, for the grudges (grudge.h) */
    int habitat = creature_habitat(child);
    if (habitat == HABITAT_SEA) {
        p->sea_alive++;
    } else if (habitat == HABITAT_AIR) {
        p->air_alive++;
    }
    record_birth(p, child, a, b);
    note_birth(p, child, a, b, s);
    /* Read after the crossing: a child can differ from both parents. */
    if (creature_counts_as_plant_eater(child, s)) {
        p->plant_eaters++;
    }
    return child_idx;
}

/* Turns c to face the cell beside it at (x, y), if it is one of the four side
 * cells. True when it is one, so c now faces it. */
static bool face_side_cell(const World *w, Creature *c, int x, int y)
{
    int dx = wrapped_delta(c->x, x, w->w);
    int dy = wrapped_delta(c->y, y, w->h);
    if (dx == 0 && (dy == 1 || dy == -1)) {
        c->heading = dy < 0 ? HEADING_NORTH : HEADING_SOUTH;
        return true;
    }
    if (dy == 0 && (dx == 1 || dx == -1)) {
        c->heading = dx > 0 ? HEADING_EAST : HEADING_WEST;
        return true;
    }
    return false;
}

/* A warning the drive gave, once territory_grace ticks have passed: if the
 * stranger is still on one of the four cells beside it, and may still be
 * struck, the owner turns to it and strikes; if it has gone, the warning
 * worked and nothing happens. Either way the warning is over. True when it
 * struck, which takes up its tick. Draws a random number only for the strike
 * itself. */
static bool settle_warning(const World *w, Pool *p, int idx, const Settings *s,
                           Rng *r)
{
    Creature *c = &p->items[idx];
    int stranger = territory_warned(p, idx, s);
    territory_forget(c);
    if (stranger < 0) {
        return false; /* dead, or the warning too old to act on */
    }
    uint8_t own_heading = c->heading;
    const Creature *t = &p->items[stranger];
    /* A stranger already down to territory_spare_below of its unhurt health
     * (wounded, or starving) is not struck: the drive chases rivals off, it
     * does not finish the weak (rules 15). */
    if (t->health < s->territory_spare_below * creature_max_health(t, s)) {
        return false;
    }
    if (face_side_cell(w, c, t->x, t->y) &&
        creature_attack_target(w, p, idx, s) == stranger) {
        act_attack(w, p, idx, s, r, false);
        return true;
    }
    c->heading = own_heading;
    return false;
}

/* The territorial drive: an adult may turn on a stranger on one of the four cells
 * beside it, looking round from a random heading so no side is favoured.
 * Whoever counts as a stranger is decided by creature_attack_target, the same
 * test an attack it chose itself would meet, so close relatives are safe here
 * too. Since rules 14 it warns first (territory_warn): the stranger is scared
 * of it and has territory_grace ticks to leave; only one still beside it then
 * is struck (settle_warning). While a warning is out it gives no other. With
 * territory_grace 0 it strikes at once, as before. True when it warned or
 * struck, which takes up its tick. With the drive off, this draws no random
 * numbers at all, so the world is the same as if it were not here. */
static bool territorial_drive(const World *w, Pool *p, int idx, const Settings *s,
                              Rng *r)
{
    Creature *c = &p->items[idx];
    if (s->territory_drive <= 0.0f || c->age < (uint32_t)s->mate_age) {
        return false;
    }
    if (c->warn_slot >= 0) {
        /* Unsigned: the true distance in ticks, as for fight_at. */
        if (p->now - c->warn_at < (uint32_t)s->territory_grace) {
            return false; /* still waiting: it does what its brain said */
        }
        return settle_warning(w, p, idx, s, r);
    }
    uint8_t own_heading = c->heading;
    uint8_t start = (uint8_t)rng_below(r, HEADING_COUNT);
    for (int k = 0; k < HEADING_COUNT; k++) {
        c->heading = turned(start, k);
        int stranger = creature_attack_target(w, p, idx, s);
        if (stranger >= 0 && looks_alike(c, &p->items[stranger], s)) {
            stranger = -1; /* as before rules 15: one alike is no stranger */
        }
        if (stranger >= 0) {
            float chance = s->territory_drive * c->genome.g[GENE_TERRITORY];
            if (rng_unit(r) < chance) {
                if (s->territory_grace > 0) {
                    territory_warn(p, idx, stranger); /* now facing it */
                } else {
                    act_attack(w, p, idx, s, r, false); /* now facing it */
                }
                return true;
            }
            break;
        }
    }
    c->heading = own_heading;
    return false;
}

/* Comes down from the air onto the ground right below, if nobody is there and
 * a flyer may stand there: soil, shallows, rock, and deep water for a sea body
 * or, with dive, for anyone (a dive to bite). True when it came down. */
static bool come_down(World *w, Pool *p, Creature *c, int idx, bool dive)
{
    int cell = world_idx(w, c->x, c->y);
    bool ground = world_ground_for(w, cell, creature_sea_body(c), true) ||
                  (dive && w->terrain[cell] == TERRAIN_WATER);
    if (!ground || w->occupant[cell] >= 0) {
        return false;
    }
    w->sky[c->up - 1][cell] = -1;
    w->occupant[cell] = idx;
    c->up = 0;
    p->air_landings++; /* a measure, read by no rule */
    return true;
}

/* After a strike from the air on the creature in slot prey: the flyer comes
 * down onto a free cell beside it that a flyer may stand on, deep water
 * included, looking round from the way it faces; with none free it stays up. */
static void land_beside(World *w, Pool *p, Creature *c, int idx, int prey)
{
    const Creature *t = &p->items[prey];
    int start = 2 * c->heading;
    for (int k = 0; k < 8; k++) {
        int dir = (start + k) % 8;
        int cell = world_idx(w, t->x + AROUND_X[dir], t->y + AROUND_Y[dir]);
        bool ground = world_ground_for(w, cell, creature_sea_body(c), true) ||
                      w->terrain[cell] == TERRAIN_WATER;
        if (ground && w->occupant[cell] < 0) {
            w->sky[c->up - 1][world_idx(w, c->x, c->y)] = -1;
            w->occupant[cell] = idx;
            c->x = cell % w->w;
            c->y = cell / w->w;
            c->up = 0;
            p->air_landings++;
            return;
        }
    }
}

/* What action a does to a creature up in the air (the water and air design,
 * 5.4). A bite or an attack aims at the ground: a hunter's strike (at the
 * animal below, or else at the one ahead) brings it down beside its prey, and a plain bite brings it down to eat.
 * Mating, resting and sleeping bring it down. Where it cannot come down, mating
 * fails, and resting or sleeping is a rest whose brain chooses again next tick:
 * nothing sleeps in the air. Returns true when the tick is used up here, false
 * when the action goes on as usual (it came down, or it moves or turns). */
static bool act_in_air(World *w, Pool *p, int idx, Action a, const Settings *s,
                       Rng *r)
{
    Creature *c = &p->items[idx];
    switch (a.kind) {
    case ACT_BITE:
    case ACT_ATTACK: {
        bool strike = a.kind == ACT_ATTACK ||
                      (s->bite_strikes && creature_is_hunter(c) &&
                       creature_attack_target(w, p, idx, s) >= 0);
        if (strike) {
            int prey = act_attack(w, p, idx, s, r, true);
            if (prey >= 0) {
                land_beside(w, p, c, idx, prey);
            }
            return true;
        }
        if (come_down(w, p, c, idx, true)) {
            return false; /* bites from the ground, this same tick */
        }
        c->energy -= s->bite_empty_cost; /* nothing in reach from up here */
        return true;
    }
    case ACT_MATE:
    case ACT_REST:
    case ACT_SLEEP:
        if (come_down(w, p, c, idx, false)) {
            return false;
        }
        if (a.kind != ACT_MATE) {
            c->current.kind = ACT_REST;
            c->current.hold = 1;
            c->hold_left = 0;
            c->hibernating = 0;
        }
        return true;
    default:
        return false;
    }
}

/* An engaged creature's attack: at its opponent, wherever it stands beside it.
 * One on a side cell is turned to, as a strike ahead would face it; one on a
 * diagonal is struck where it stands, without a turn (no heading points there).
 * The peace rules still apply: the swing is paid for, and strikes nobody. */
static void strike_opponent(const World *w, Pool *p, int idx, int opponent,
                            const Settings *s, Rng *r)
{
    Creature *c = &p->items[idx];
    const Creature *o = &p->items[opponent];
    int dx = wrapped_delta(c->x, o->x, w->w);
    int dy = wrapped_delta(c->y, o->y, w->h);
    if (dx == 0) {
        c->heading = dy < 0 ? HEADING_NORTH : HEADING_SOUTH;
    } else if (dy == 0) {
        c->heading = dx > 0 ? HEADING_EAST : HEADING_WEST;
    }
    int target = may_strike(p, c, idx, opponent, s) ? opponent : -1;
    strike(w, p, idx, target, s, r, true);
}

/* The first cell beside c it could step onto that is out of the opponent's
 * reach (two or more cells from it, the world wrapped), looking round
 * clockwise from c's heading, so the same scene always gives the same cell.
 * -1 for none. *dir is set to the cell's place in AROUND_X/AROUND_Y. */
static int escape_cell(const World *w, const Creature *c, const Creature *o,
                       int *dir)
{
    int start = 2 * c->heading; /* AROUND_ runs at twice HEADING_'s steps */
    for (int k = 0; k < 8; k++) {
        int d = (start + k) % 8;
        int cell = world_idx(w, c->x + AROUND_X[d], c->y + AROUND_Y[d]);
        if (!can_enter(w, c, cell)) {
            continue;
        }
        int dx = abs(wrapped_delta(cell % w->w, o->x, w->w));
        int dy = abs(wrapped_delta(cell / w->w, o->y, w->h));
        if ((dx > dy ? dx : dy) >= 2) {
            *dir = d;
            return cell;
        }
    }
    return -1;
}

/* An engaged creature's move: it tries to break away, with chance
 * fight_escape_chance. With nowhere to go nothing is in doubt, so it fails
 * without a draw. Otherwise one draw: a success steps it onto escape_cell's
 * cell, facing that way, and ends the fight on its side and, if the opponent
 * was fighting it, on the opponent's; a failure spends the tick where it is.
 * A break-away needs no move points: the fight, not its speed's slow build-up
 * of points, is what holds it, and the chance already weighs its speed. A
 * success costs what a step there costs. */
static void break_away(World *w, Pool *p, int idx, int opponent,
                       const Settings *s, Rng *r)
{
    Creature *c = &p->items[idx];
    Creature *o = &p->items[opponent];
    /* Held: a flyer that stooped on it has its talons in, or a sea hunter its
     * jaws, and there is no walking or swimming away from that. It can still
     * brace or strike back. */
    if (fight_grip_at(p, opponent, idx) != GRIP_NONE) {
        return;
    }
    int dir = 0;
    int to = escape_cell(w, c, o, &dir);
    /* The escape cut (rules 21): the opponent's relatives on it from another
     * side close the ways out, pack_hold of the chance for each full side
     * (creature_pack_help), never below 0. */
    float chance = fight_escape_chance(c, o, s);
    if (s->pack_hold > 0.0f) {
        float help = creature_pack_help(w, p, o, c, s);
        float keep = 1.0f - s->pack_hold * help;
        chance *= keep > 0.0f ? keep : 0.0f;
        p->pack_holds += help > 0.0f; /* a measure, read by no rule */
    }
    if (to < 0 || rng_unit(r) >= chance) {
        return; /* || stops at a true left side: no cell, no draw */
    }
    c->energy -= s->move_cost + creature_step_extra(w, c, to, s);
    int32_t *grid = creature_grid(w, c);
    grid[world_idx(w, c->x, c->y)] = -1;
    grid[to] = idx;
    c->x = to % w->w;
    c->y = to / w->w;
    /* A diagonal step faces the heading just before it, clockwise: dir / 2
     * drops the half (int division cuts the fraction off), so north-east
     * faces north. 0..3 fits a uint8_t. */
    c->heading = (uint8_t)(dir / 2);
    /* Both, the slot and the id: one with no fight has slot -1, and an id
     * alone could match by chance (fight_with 0 against the first founder). */
    if (o->fight_slot == idx && o->fight_with == c->id) {
        fight_end(o);
    }
    fight_end(c);
}

/* What action a means to a creature engaged with the one in slot opponent:
 * an attack (or a hunter's bite, with bite_strikes) strikes the opponent, a
 * rest braces, a move tries to break away. True when the tick was used up
 * here; false for any other action, which goes on as usual. */
static bool act_in_fight(World *w, Pool *p, int idx, int opponent, Action a,
                         const Settings *s, Rng *r)
{
    Creature *c = &p->items[idx];
    switch (a.kind) {
    case ACT_BITE:
        if (!s->bite_strikes || !creature_is_hunter(c)) {
            return false; /* a plain bite: it eats, if there is food */
        }
        strike_opponent(w, p, idx, opponent, s, r);
        return true;
    case ACT_ATTACK:
        strike_opponent(w, p, idx, opponent, s, r);
        return true;
    case ACT_REST:
        /* Bracing: until its next turn hits do brace_damage of their damage,
         * and it gets back some wind, the only wind it gets in a fight. */
        c->braced = 1;
        c->wind = clamp01(c->wind + s->brace_wind);
        return true;
    case ACT_MOVE:
        /* A flyer with the air above it free takes off, as any move of a
         * flyer on the ground does (act_move): up there the fight is over
         * (fight_opponent), and it can stoop again. Its wings are its way out;
         * only a walker, or a flyer under a taken sky, tries to break away on
         * foot. */
        if (creature_flyer(c) &&
            w->sky[SKY_LOW][world_idx(w, c->x, c->y)] < 0) {
            return false;
        }
        break_away(w, p, idx, opponent, s, r);
        return true;
    default:
        return false;
    }
}

int creature_act(World *w, Pool *p, int idx, Action a, const Settings *s,
                 Rng *r)
{
    Creature *c = &p->items[idx];
    /* A brace lasts until its own next turn: this one. */
    c->braced = 0;
    /* Whether it is in a fight, read once at the start of its turn. A link
     * that no longer holds (the opponent dead, gone, up in the air, or the
     * fight gone quiet) is cleared here. Out of a fight its wind comes back. */
    int opponent = fight_opponent(w, p, idx, s);
    if (opponent < 0) {
        fight_end(c);
        c->wind = clamp01(c->wind + s->wind_regen);
    }
    carry_seed(w, c, s);
    /* Move points build up every tick, whatever the action. */
    float earned = creature_speed(c, s);
    if (c->up > 0) {
        /* Soaring: in the air the wings carry it on, faster by its wing gene. */
        earned += creature_speed(c, s) * s->soar_speed * c->genome.g[GENE_WINGS];
    }
    c->move_points += earned;
    c->move_points = move_points_cap(c->move_points, earned, s);
    /* Up in the air, the action may bring it down first, or use up the tick
     * there (act_in_air). */
    if (c->up > 0 && act_in_air(w, p, idx, a, s, r)) {
        return -1;
    }
    /* Deep sleep: nothing else happens, not even the season's drive or the
     * territorial one below. The seed above still travels and drops, and move
     * points still build up, as they do whatever the action. */
    if (a.kind == ACT_SLEEP) {
        return -1;
    }
    /* The two drives below act only on the ground: up in the air there is
     * nobody beside it to mate with or to drive off. Nor in a fight: they would
     * take the tick its brain gave to the fight. fight_opponent says -1 for a
     * creature up, so engaged means on the ground. */
    bool engaged = opponent >= 0;
    bool down = c->up == 0 && !engaged;
    /* The season's drive: no choice needed. ACT_MATE below would only try a
     * second time in one tick, so it is left to the switch. */
    /* Not while busy (B9): a creature eating or fighting is not turned to
     * courting, so the season's young come to those that make time for it. */
    if (down && p->in_season && a.kind != ACT_MATE) {
        int child = act_mate(w, p, idx, s, r);
        if (child >= 0) {
            return child;
        }
    }
    /* A creature that has chosen to mate is not turned from it by this. */
    if (down && a.kind != ACT_MATE && territorial_drive(w, p, idx, s, r)) {
        return -1;
    }
    if (engaged && act_in_fight(w, p, idx, opponent, a, s, r)) {
        return -1;
    }
    switch (a.kind) {
    case ACT_TURN_LEFT:
        c->heading = turned(c->heading, 3);
        break;
    case ACT_TURN_RIGHT:
        c->heading = turned(c->heading, 1);
        break;
    case ACT_MOVE:
        act_move(w, c, idx, s, r);
        break;
    case ACT_BITE:
        act_bite(w, p, idx, s, r);
        break;
    case ACT_ATTACK:
        act_attack(w, p, idx, s, r, true);
        break;
    case ACT_MATE:
        return act_mate(w, p, idx, s, r);
    default:
        break; /* ACT_REST, or a kind no brain should send */
    }
    return -1;
}

/* Heals one tick's worth, or what is left of the wound, or what energy can pay
 * for, whichever is least. Called only with energy above 0. */
static void heal(Creature *c, const Settings *s)
{
    float amount = creature_max_health(c, s) - c->health;
    if (amount > s->heal_rate) {
        amount = s->heal_rate;
    }
    /* The check also keeps a heal_cost of 0 from being divided by. */
    if (s->heal_cost > 0.0f && amount * s->heal_cost > c->energy) {
        amount = c->energy / s->heal_cost;
    }
    if (amount > 0.0f) {
        c->health += amount;
        c->energy -= amount * s->heal_cost;
    }
}

/* Turns the growth gene's share of any surplus energy into body. Surplus is
 * energy above growth_surplus * what mating needs, so a creature always keeps
 * enough to mate. growth_cost is at least a small number, by the table's check.
 * Its health grows with its body, keeping the same share of an unhurt body's
 * (creature_max_health, which rises with size): new body is as sound as the
 * rest. Before rules 7 health stayed put while the body grew, and healing
 * (heal_rate a tick) could not keep up, so a grown animal untouched by any
 * wound read as badly hurt to its own pain sense, to those who saw it, and on
 * the card: giants held 31 % of their health on average, none above 95 %
 * (seed 4, year 3, 2026-11-27). */
static void grow(Creature *c, const Settings *s)
{
    float surplus = c->energy - s->growth_surplus * creature_mate_needs(c, s);
    if (surplus <= 0.0f) {
        return;
    }
    float spent = surplus * c->genome.g[GENE_GROWTH];
    float max_before = creature_max_health(c, s);
    c->energy -= spent;
    c->grown += spent / s->growth_cost;
    /* health_per_size is above 0 by the table's check and size_min too, so
     * max_before is never 0. */
    c->health *= creature_max_health(c, s) / max_before;
}

/* The share of its upkeep a creature pays this tick, by what it is doing. The
 * ageing part is included in the discount: a body at rest or napping costs
 * less, and a hibernating one far less. Ageing itself goes on at the same pace. */
static float upkeep_share(const Creature *c, const Settings *s)
{
    if (c->up > 0) {
        return 1.0f; /* a body holding itself up in the air never rests */
    }
    if (creature_asleep(c) && c->hibernating) {
        return s->sleep_upkeep;
    }
    if (c->current.kind != ACT_REST && !creature_asleep(c)) {
        return 1.0f;
    }
    /* Digesting (rules 15): a hunter lying up after a meal pays less, by its
     * meat gene, so a plant-eater gains almost nothing. */
    if (c->since_meal < s->digest_rest_ticks) {
        return s->rest_upkeep * (1.0f - s->digest_rest_cut * c->genome.g[GENE_MEAT]);
    }
    return s->rest_upkeep;
}

bool creature_upkeep(Creature *c, const Settings *s)
{
    return creature_upkeep_paying(c, s, 1.0f);
}

bool creature_upkeep_paying(Creature *c, const Settings *s, float pay)
{
    if (c->health <= 0.0f) {
        return false;
    }
    c->energy -= creature_upkeep_cost(c, s) * upkeep_share(c, s) * pay;
    if (c->age < UINT32_MAX) {
        c->age++;
    }
    if (creature_asleep(c) && c->sleep_ticks < UINT16_MAX) {
        c->sleep_ticks++;
    }
    if (c->since_meal < UINT16_MAX) {
        c->since_meal++;
    }
    /* B8: fear fades, and the time awake counts up until it sleeps. */
    c->fear *= s->fear_fade;
    c->danger = alarm_fade(c->danger, s);
    if (creature_asleep(c)) {
        /* Paid back a little at a time: a short nap leaves it still tired. */
        uint16_t back = (uint16_t)s->sleep_recovery;
        c->awake = c->awake > back ? (uint16_t)(c->awake - back) : 0;
    } else if (c->awake < UINT16_MAX) {
        c->awake++;
    }
    if (c->mate_wish > 0) {
        c->mate_wish--;
    }
    /* max_age is an int and age a uint32_t: comparing them directly would
     * convert the int to unsigned (a negative one to a huge number), which
     * -Wextra warns about. Checking > 0 first makes the cast safe. */
    if (s->max_age > 0 && c->age >= (uint32_t)s->max_age) {
        return false;
    }
    if (c->energy > 0.0f) {
        heal(c, s);
        grow(c, s);
    } else {
        /* Exactly 0, not below: a debt would have to be eaten off before the
         * first meal did any good, and starving is already the price. */
        c->energy = 0.0f;
        c->health -= s->starve_damage;
    }
    return c->health > 0.0f;
}
