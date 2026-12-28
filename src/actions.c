#include "actions.h"

#include <math.h>   /* fabsf */
#include <stddef.h> /* ptrdiff_t */
#include <stdio.h>  /* snprintf */
#include <stdlib.h> /* realloc, free */

#include "brain.h"  /* SENSE_DIET */
#include "genome.h"
#include "sim.h"
#include "lang.h"
#include "utf8.h"

const int ACTIONS_GIVABLE[] = {
    GENE_SIZE, GENE_ARMOUR, GENE_WEAPON, GENE_SWIM,
    GENE_LEGS, GENE_NIGHT_EYES, GENE_LEARN,
};
/* A check made by the compiler, not at run time: if someone adds a trait to
 * the list and forgets the count in actions.h, the build stops here. */
_Static_assert(sizeof(ACTIONS_GIVABLE) / sizeof(ACTIONS_GIVABLE[0]) ==
                   ACTIONS_GIVABLE_COUNT,
               "ACTIONS_GIVABLE_COUNT must match the list");

bool actions_add(ActionLog *log, PlayerAction a)
{
    if (log->count > 0 && a.tick < log->items[log->count - 1].tick) {
        return false;
    }
    if (log->count == log->capacity) {
        /* Doubling keeps the copying cheap overall: n entries cost fewer than
         * 2n copies in all. The first time capacity is 0, so start at 16. */
        int bigger = log->capacity == 0 ? 16 : log->capacity * 2;
        /* realloc into a new pointer first: on failure it returns NULL and
         * leaves the old block as it was, and writing NULL straight into
         * log->items would lose the only pointer to that block (a leak). */
        PlayerAction *grown =
            realloc(log->items, (size_t)bigger * sizeof(*grown));
        if (grown == NULL) {
            return false;
        }
        log->items = grown;
        log->capacity = bigger;
    }
    log->items[log->count] = a; /* a struct assignment copies every field */
    log->count++;
    return true;
}

void actions_clear(ActionLog *log)
{
    log->count = 0;
    log->next = 0;
}

void actions_free(ActionLog *log)
{
    free(log->items);
    *log = (ActionLog){0};
}

void actions_seek(ActionLog *log, uint64_t tick)
{
    log->next = 0;
    while (log->next < log->count && log->items[log->next].tick < tick) {
        log->next++;
    }
}

/* The slot of the living creature with this id, or -1. A walk over the whole
 * pool: actions are rare, so a faster index would not pay for itself. */
static int find_living(const Pool *p, uint32_t id)
{
    for (int i = 0; i < p->capacity; i++) {
        if (p->items[i].alive && p->items[i].id == id) {
            return i;
        }
    }
    return -1;
}

/* Where c's body would be after a gift that makes it body: its own cell when
 * it may stay (a flyer up keeps flying; on the ground, ground the new body can
 * use), else the nearest free cell that body can use within GIFT_MOVE_RADIUS;
 * -1 for none. */
static int gift_cell(const World *w, const Creature *c, BodyKind body)
{
    int own = world_idx(w, c->x, c->y);
    if (c->up > 0 && body.flyer) {
        return own;
    }
    if (c->up == 0 && world_ground_for(w, own, body.sea, body.flyer)) {
        return own;
    }
    return creature_nearest_ground(w, c->x, c->y, body, GIFT_MOVE_RADIUS);
}

/* Declared before apply_trait, which calls it; defined after. C reads a file
 * top to bottom, and a function used before the compiler has seen it is an
 * error (C99 dropped the old guess that it returns int). */
static void after_gift(Sim *s, Creature *c, const PlayerAction *a);

static void apply_trait(Sim *s, const PlayerAction *a)
{
    int idx = find_living(&s->pool, a->creature);
    if (idx < 0 || a->gene >= GENE_TRAITS) {
        return;
    }
    Creature *c = &s->pool.items[idx];
    float old = c->genome.g[a->gene];
    c->genome.g[a->gene] = a->value;
    /* A swim or wings gift may move the body across a line: it goes to the
     * nearest ground its new body can use, and a flyer that loses its wings
     * up in the air comes down there. actions_give_trait checked there was
     * some; should the cells have filled since, the gift does nothing. */
    int from = world_idx(&s->world, c->x, c->y);
    int to = gift_cell(&s->world, c, creature_body_type(c));
    if (to < 0) {
        c->genome.g[a->gene] = old;
        return;
    }
    if (to != from || (c->up > 0 && !creature_flyer(c))) {
        creature_grid(&s->world, c)[from] = -1;
        c->up = 0;
        s->world.occupant[to] = idx;
        c->x = to % s->world.w;
        c->y = to / s->world.w;
    }
    after_gift(s, c, a);
}

/* What every gift does after changing genes: marks the creature's line, keeps
 * its health inside the new body's limit, and forgets the kinship cache. */
static void after_gift(Sim *s, Creature *c, const PlayerAction *a)
{
    /* The gift marks its line (Creature.gifts): a is in the log at this index.
     * Subtracting two pointers into one array gives how many elements apart
     * they are (a ptrdiff_t), not how many bytes. */
    ptrdiff_t entry = a - s->actions.items;
    if (entry >= 0 && entry < ACTIONS_GIFT_LINES) {
        c->gifts |= UINT64_C(1) << entry;
    }
    /* A smaller or less armoured body has a lower most health: keep the
     * health it has within the new limit, as a newborn's is. */
    float most = creature_max_health(c, &s->set);
    if (c->health > most) {
        c->health = most;
    }
    /* The kinship cache assumes a genome never changes after birth, so what
     * it remembers about this creature is now wrong. Forgetting all of it
     * costs some speed for a moment and changes no result. */
    pool_forget_kinship(&s->pool);
}

const char *actions_gene_name(int gene)
{
    switch (gene) {
    case GENE_SIZE: return T(SIZE);
    case GENE_ARMOUR: return T(ARMOUR);
    case GENE_WEAPON: return T(HORN);
    case GENE_SWIM: return T(SWIMMING);
    case GENE_LEGS: return T(LONG_LEGS);
    case GENE_NIGHT_EYES: return T(NIGHT_EYES);
    case GENE_LEARN: return T(LEARNING);
    case GENE_WINGS: return T(WINGS);
    case GENE_SPEED: return T(SPEED);
    case GENE_SIGHT: return T(SIGHT);
    case GENE_TERRITORY: return T(TEMPER);
    case GENE_AGEING: return T(LIFESPAN);
    case GENE_PLACE_MEMORY: return T(MEMORY);
    default: return "?";
    }
}

/* The slider's traits, wings, which are given only whole (the w key), and
 * the gift menu's own single genes, which the setup screen and the card do
 * not list (so they are not in ACTIONS_GIVABLE). The ageing gene is given as
 * a lifespan, but the action holds the gene itself. */
static bool givable(int gene)
{
    if (gene == GENE_WINGS || gene == GENE_SPEED || gene == GENE_SIGHT ||
        gene == GENE_TERRITORY || gene == GENE_AGEING ||
        gene == GENE_PLACE_MEMORY) {
        return true;
    }
    for (int i = 0; i < ACTIONS_GIVABLE_COUNT; i++) {
        if (ACTIONS_GIVABLE[i] == gene) {
            return true;
        }
    }
    return false;
}

bool actions_body_fits(const Sim *s, uint32_t creature, int gene, float value)
{
    int idx = find_living(&s->pool, creature);
    if (idx < 0) {
        return false;
    }
    const Creature *c = &s->pool.items[idx];
    BodyKind body = creature_body_type(c);
    if (gene == GENE_SWIM) {
        body.sea = value >= SEA_FROM;
    } else if (gene == GENE_WINGS) {
        body.flyer = value >= AIR_FROM;
    }
    return gift_cell(&s->world, c, body) >= 0;
}

bool actions_give_trait(Sim *s, uint32_t creature, int gene, float value)
{
    /* Written as "not inside" so that NaN, for which every comparison is
     * false, is refused too. */
    int idx = find_living(&s->pool, creature);
    if (!givable(gene) || !(value >= 0.0f && value <= 1.0f) || idx < 0) {
        return false;
    }
    if (!actions_body_fits(s, creature, gene, value)) {
        return false;
    }
    PlayerAction a = {.tick = s->tick, .kind = ACTION_TRAIT,
                      .gene = (uint8_t)gene, .creature = creature,
                      .value = value};
    return actions_add(&s->actions, a);
}

bool actions_weather(Sim *s, int kind)
{
    if (kind <= WEATHER_NONE || kind >= WEATHER_COUNT) {
        return false;
    }
    PlayerAction a = {.tick = s->tick, .kind = ACTION_WEATHER,
                      .weather = (uint8_t)kind};
    return actions_add(&s->actions, a);
}

/* One season from now, replacing any event under way. */
static void apply_weather(Sim *s, const PlayerAction *a)
{
    if (a->weather <= WEATHER_NONE || a->weather >= WEATHER_COUNT) {
        return;
    }
    uint64_t season = (uint64_t)s->set.ticks_per_year / 4u;
    s->weather = (Weather){.kind = a->weather, .until = s->tick + season};
}

/* ---- gifts of several genes ---- */

/*
 * The bundles' values. A gene the bundle raises ("more") is set to at least
 * this, never lowered: a creature already faster keeps its speed. A gene that
 * marks the bundle (its carriers are counted by it) is set to exactly this,
 * so every carrier starts from the same value.
 *
 * Pack hunter: a hunter needs to reach its prey and to see it first. 0.75 is
 * in the top quarter of what founders are born with, fast and far-sighted,
 * and leaves room above it for the line to evolve; speed's upkeep grows with
 * it, so a full 1 would cost the most.
 * Armoured grazer: 0.8 armour takes off most of a hit (fight.c), and a body
 * of 0.7 has the health to outlast a hunter's opening; both cost upkeep, which
 * the leaf diet (the commonest food) is there to pay.
 * Night stalker: night eyes at 1, full, so it sees in the dark as well as any
 * creature can; it pays for that with glare by day (creature.c), so it is a
 * hunter of the night, not of every hour.
 */
#define PACK_SPEED 0.75f
#define PACK_SIGHT 0.75f
#define GRAZER_ARMOUR 0.8f
#define GRAZER_SIZE 0.7f
#define STALKER_NIGHT_EYES 1.0f
#define DIET_LEAF 0.0f
#define DIET_MEAT 1.0f

void actions_diet_genes(float place, float *leaf, float *fruit, float *meat)
{
    float p = place < 0.0f ? 0.0f : place > 1.0f ? 1.0f : place;
    if (p <= 0.5f) {
        *leaf = 1.0f - 2.0f * p;
        *fruit = 2.0f * p;
        *meat = 0.0f;
    } else {
        *leaf = 0.0f;
        *fruit = 2.0f - 2.0f * p;
        *meat = 2.0f * p - 1.0f;
    }
}

float actions_diet_place(float leaf, float fruit, float meat)
{
    float sum = leaf + fruit + meat;
    if (!(sum > 0.0f)) {
        return 0.5f;
    }
    float p = (0.5f * fruit + meat) / sum;
    return p < 0.0f ? 0.0f : p > 1.0f ? 1.0f : p;
}

static void set_diet(Creature *c, float place)
{
    actions_diet_genes(place, &c->genome.g[GENE_LEAF], &c->genome.g[GENE_FRUIT],
                       &c->genome.g[GENE_MEAT]);
}

/* Raises a gene to at least v. */
static void at_least(Creature *c, int gene, float v)
{
    if (c->genome.g[gene] < v) {
        c->genome.g[gene] = v;
    }
}

bool actions_gift_hunts(int gift, float place)
{
    float leaf, fruit, meat;
    switch (gift) {
    case GIFT_PACK_HUNTER:
    case GIFT_NIGHT_STALKER: return true;
    case GIFT_DIET:
        actions_diet_genes(place, &leaf, &fruit, &meat);
        return meat > leaf && meat > fruit;
    default: return false;
    }
}

/* Hunting habits (actions.h): the diet sense's weight into every hidden
 * value set to 0. */
static void hunting_habits(Creature *c)
{
    for (int h = 0; h < NET_HIDDEN; h++) {
        c->genome.g[net_hidden_weight(h, SENSE_DIET)] = 0.0f;
    }
}

static void apply_gift(Sim *s, const PlayerAction *a)
{
    int idx = find_living(&s->pool, a->creature);
    if (idx < 0 || a->gene >= GIFT_COUNT) {
        return;
    }
    Creature *c = &s->pool.items[idx];
    /* No gift here touches swimming or wings, so the body stays on ground it
     * can use and never has to move, unlike apply_trait. */
    switch (a->gene) {
    case GIFT_DIET: set_diet(c, a->value); break;
    case GIFT_PACK_HUNTER:
        set_diet(c, DIET_MEAT);
        at_least(c, GENE_SPEED, PACK_SPEED);
        at_least(c, GENE_SIGHT, PACK_SIGHT);
        break;
    case GIFT_ARMOURED_GRAZER:
        set_diet(c, DIET_LEAF);
        at_least(c, GENE_ARMOUR, GRAZER_ARMOUR);
        at_least(c, GENE_SIZE, GRAZER_SIZE);
        break;
    case GIFT_NIGHT_STALKER:
        set_diet(c, DIET_MEAT);
        c->genome.g[GENE_NIGHT_EYES] = STALKER_NIGHT_EYES;
        break;
    default: return;
    }
    if (a->weather == GIFT_HABITS) {
        hunting_habits(c);
    }
    after_gift(s, c, a);
}

bool actions_give_gift(Sim *s, uint32_t creature, int gift, float place)
{
    int idx = find_living(&s->pool, creature);
    if (gift < 0 || gift >= GIFT_COUNT || !(place >= 0.0f && place <= 1.0f) ||
        idx < 0) {
        return false;
    }
    PlayerAction a = {.tick = s->tick, .kind = ACTION_GIFT,
                      .gene = (uint8_t)gift, .creature = creature,
                      .value = gift == GIFT_DIET ? place : 0.0f,
                      .weather = actions_gift_hunts(gift, place) ? GIFT_HABITS : 0};
    return actions_add(&s->actions, a);
}

const char *actions_gift_name(int gift)
{
    switch (gift) {
    case GIFT_DIET: return T(DIET);
    case GIFT_PACK_HUNTER: return T(PACK_HUNTER);
    case GIFT_ARMOURED_GRAZER: return T(ARMOURED_GRAZER);
    case GIFT_NIGHT_STALKER: return T(NIGHT_STALKER);
    default: return "?";
    }
}

bool actions_is_gift(const PlayerAction *a)
{
    return a->kind == ACTION_TRAIT || a->kind == ACTION_GIFT;
}

bool actions_same_gift(const PlayerAction *a, const PlayerAction *b)
{
    return actions_is_gift(a) && a->kind == b->kind && a->gene == b->gene &&
           a->value == b->value;
}

void actions_gift_mark(const PlayerAction *a, int *gene, float *value)
{
    if (a->kind != ACTION_GIFT) {
        *gene = a->gene;
        *value = a->value;
        return;
    }
    float leaf, fruit, meat;
    switch (a->gene) {
    case GIFT_PACK_HUNTER: *gene = GENE_MEAT; *value = DIET_MEAT; return;
    case GIFT_ARMOURED_GRAZER: *gene = GENE_LEAF; *value = 1.0f - DIET_LEAF; return;
    case GIFT_NIGHT_STALKER:
        *gene = GENE_NIGHT_EYES;
        *value = STALKER_NIGHT_EYES;
        return;
    default:
        /* The diet: the strongest of its three genes; on a tie (0.25, 0.75)
         * the plant one, leaf before fruit. */
        actions_diet_genes(a->value, &leaf, &fruit, &meat);
        if (meat > leaf && meat > fruit) {
            *gene = GENE_MEAT;
            *value = meat;
        } else if (fruit > leaf) {
            *gene = GENE_FRUIT;
            *value = fruit;
        } else {
            *gene = GENE_LEAF;
            *value = leaf;
        }
        return;
    }
}

/* "meat diet" at the ends and the middle, else "diet 0.65". */
static void diet_label(float place, char *out, size_t size)
{
    if (place == 0.0f) {
        utf8_copy(out, size, T(LEAF_DIET));
    } else if (place == 0.5f) {
        utf8_copy(out, size, T(FRUIT_DIET));
    } else if (place == 1.0f) {
        utf8_copy(out, size, T(MEAT_DIET));
    } else {
        lang_write(out, size, DIET_N, (double)place);
    }
}

/* The value a trait's slider shows: the gene, but for the ageing gene, shown
 * as a lifespan, where more means a longer life. */
static float shown_value(int gene, float value)
{
    return gene == GENE_AGEING ? 1.0f - value : value;
}

void actions_gift_label(const PlayerAction *a, char *out, size_t size)
{
    if (a->kind == ACTION_GIFT && a->gene == GIFT_DIET) {
        diet_label(a->value, out, size);
    } else if (a->kind == ACTION_GIFT) {
        utf8_copy(out, size, actions_gift_name(a->gene));
    } else {
        lang_write(out, size, TRAIT_AND_VALUE, actions_gene_name(a->gene),
                   (double)shown_value(a->gene, a->value));
    }
}

void actions_gift_phrase(const PlayerAction *a, char *out, size_t size)
{
    if (a->kind == ACTION_GIFT) {
        char label[48];
        actions_gift_label(a, label, sizeof(label));
        lang_write(out, size, X_YOU_GAVE, label);
    } else {
        lang_write(out, size, X_YOU_GAVE_N, actions_gene_name(a->gene),
                   (double)shown_value(a->gene, a->value));
    }
}

uint64_t actions_entry_mask(const Sim *s, const PlayerAction *a, bool *untracked)
{
    const ActionLog *log = &s->actions;
    uint64_t mask = 0;
    bool past = false;
    for (int i = 0; i < log->next; i++) {
        if (!actions_same_gift(&log->items[i], a)) {
            continue;
        }
        if (i < ACTIONS_GIFT_LINES) {
            mask |= UINT64_C(1) << i;
        } else {
            past = true;
        }
    }
    if (untracked != NULL) {
        *untracked = past;
    }
    return mask;
}

int actions_entry_carriers(const Sim *s, const PlayerAction *a)
{
    bool untracked = false;
    uint64_t mask = actions_entry_mask(s, a, &untracked);
    if (mask == 0 && !untracked) {
        return 0;
    }
    int gene;
    float value;
    actions_gift_mark(a, &gene, &value);
    int n = 0;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        /* A bool used as a number is 0 or 1, so this counts the matches. */
        n += c->alive && actions_carries_gift(c->genome.g[gene], c->gifts, value,
                                              mask, untracked);
    }
    return n;
}

/* The creature the follows ask for once every entry made so far is applied:
 * the newest entry's, or the one followed now when there is none. */
static uint32_t follow_asked(const Sim *s)
{
    const ActionLog *log = &s->follows;
    return log->count > 0 ? log->items[log->count - 1].creature : s->pool.followed;
}

bool actions_follow(Sim *s, uint32_t creature)
{
    uint32_t asked = follow_asked(s);
    if (creature == asked) {
        return false;
    }
    /* Letting go of one who has died changes nothing: the help ended with
     * its life. This keeps a long watch's log to the follows that matter. */
    if (creature == NOBODY_FOLLOWED && find_living(&s->pool, asked) < 0) {
        return false;
    }
    PlayerAction a = {.tick = s->tick, .kind = ACTION_FOLLOW, .creature = creature};
    return actions_add(&s->follows, a);
}

void actions_apply_due(Sim *s)
{
    ActionLog *log = &s->actions;
    while (log->next < log->count && log->items[log->next].tick <= s->tick) {
        const PlayerAction *a = &log->items[log->next];
        /* An entry for a tick already gone (only a damaged log has one) is
         * skipped rather than applied late. */
        if (a->tick == s->tick && a->kind == ACTION_TRAIT) {
            apply_trait(s, a);
        } else if (a->tick == s->tick && a->kind == ACTION_GIFT) {
            apply_gift(s, a);
        } else if (a->tick == s->tick && a->kind == ACTION_WEATHER) {
            apply_weather(s, a);
        }
        log->next++;
    }
    /* The follows: only the id changes hands, so their order among the
     * gifts of the same tick does not matter. */
    log = &s->follows;
    while (log->next < log->count && log->items[log->next].tick <= s->tick) {
        const PlayerAction *a = &log->items[log->next];
        if (a->tick == s->tick && a->kind == ACTION_FOLLOW) {
            s->pool.followed = a->creature;
        }
        log->next++;
    }
}

uint64_t actions_gift_mask(const Sim *s, int gene, float value, bool *untracked)
{
    /* Only entries already applied (before next) can have marked anyone. */
    PlayerAction a = {.kind = ACTION_TRAIT, .gene = (uint8_t)gene, .value = value};
    return actions_entry_mask(s, &a, untracked);
}

bool actions_carries_gift(float gene_now, uint64_t gifts, float value,
                          uint64_t mask, bool untracked)
{
    float d = gene_now - value;
    bool near = d < ACTIONS_CARRIER_TOLERANCE && d > -ACTIONS_CARRIER_TOLERANCE;
    return near && (untracked || (gifts & mask) != 0);
}

int actions_carriers(const Sim *s, int gene, float value)
{
    PlayerAction a = {.kind = ACTION_TRAIT, .gene = (uint8_t)gene, .value = value};
    return actions_entry_carriers(s, &a);
}

bool actions_gift_repeats(const ActionLog *log, int i)
{
    const PlayerAction *a = &log->items[i];
    for (int j = 0; j < i; j++) {
        if (actions_same_gift(&log->items[j], a)) {
            return true;
        }
    }
    return false;
}
