#include "sim.h"

#include <stddef.h> /* size_t */
#include <stdlib.h> /* malloc, free */
#include <string.h> /* memcpy */

#include "alarm.h"
#include "chronicle.h"
#include "climate.h"
#include "flora.h"
#include "goal.h"
#include "grudge.h"
#include "route.h"
#include "plankton.h"
#include "fish.h"
#include "terrain.h"
#include "years.h"

/* How many random cells to try when placing one creature before giving
 * up (the world may have little free soil left). */
#define PLACE_ATTEMPTS 64

/* Mixed into the seed for the brain, so the brain's random numbers are
 * not the same series as the world's. Any odd 64-bit constant would do;
 * this one is the fractional part of the golden ratio. */
#define BRAIN_SEED_SALT 0x9E3779B97F4A7C15ULL
/* The same idea for the climate's generator. */
#define CLIMATE_SEED_SALT 0xC2B2AE3D27D4EB4FULL

/* A starting plant's genes are all random, as a founder creature's are: most
 * will suit their place badly and die, and the ones that fit are the start of
 * selection. Separate statements, so the draws have a fixed order. */
static void random_plant(Plant *p, Rng *r, const Settings *s)
{
    p->energy = s->plant_start_energy;
    p->fruit = 0.0f;
    p->fruit_share = rng_unit(r);
    p->water_need = rng_unit(r);
    p->temp_pref = rng_unit(r);
    p->gut_time = rng_unit(r);
    p->size = 0.0f; /* founders start as seedlings too */
}

/* Random starting plants, in row order, with the same number of draws for every
 * soil cell, so that the count of draws does not depend on what the draws decide.
 * Each gets a random age up to the age of maturity: all born on one tick, they
 * would all wither together. */
static void plant_start(World *w, Rng *r, const Settings *s)
{
    for (int i = 0; i < w->w * w->h; i++) {
        if (w->terrain[i] == TERRAIN_SOIL) {
            w->veg[i] = rng_unit(r) < s->veg_start_chance ? 1 : 0;
            random_plant(&w->plant[i], r, s);
            /* veg_mature_age is at most 65535 (the settings table), so it
             * fits; + 1u keeps rng_below from being asked for 0 values. */
            uint32_t age = rng_below(r, (uint32_t)s->veg_mature_age + 1u);
            w->veg_age[i] = w->veg[i] > 0 ? (uint16_t)age : 0;
        }
    }
}

/* Where this Sim records life stories, or NULL with the chronicle setting off. */
static Chronicle *recorder(Sim *s)
{
    return s->set.chronicle ? &s->chronicle : NULL;
}

/* The low 32 bits of the tick, the date events carry. */
static uint32_t story_date(const Sim *s)
{
    return (uint32_t)s->tick;
}

/* Places one creature with genome *g on a random free cell its body can use:
 * deep water for a sea body, soil or shallows for a land body. It gets the
 * starting energy and a random heading, and the brain is told. Returns its
 * slot, or -1 if the pool is full or PLACE_ATTEMPTS random cells in a row
 * did not suit it. */
static int place_body(Sim *s, const Genome *g)
{
    if (s->pool.count >= s->pool.capacity) {
        return -1; /* full: spend no random draws */
    }
    bool sea = g->g[GENE_SWIM] >= SEA_FROM;
    for (int attempt = 0; attempt < PLACE_ATTEMPTS; attempt++) {
        /* Two statements, so the draws happen in a fixed order (x
         * first). Inside one function call's arguments the order would
         * be up to the compiler. */
        int x = (int)rng_below(&s->rng, (uint32_t)s->world.w);
        int y = (int)rng_below(&s->rng, (uint32_t)s->world.h);
        /* A sea founder starts out at sea, not in the shallows by the shore. */
        if (sea && s->world.terrain[world_idx(&s->world, x, y)] != TERRAIN_WATER) {
            continue;
        }
        int idx = pool_spawn_body(&s->pool, &s->world, x, y, sea);
        if (idx >= 0) {
            Creature *c = &s->pool.items[idx];
            c->energy = s->set.energy_start;
            c->heading = (uint8_t)rng_below(&s->rng, HEADING_COUNT);
            /* A placed creature has no parent: the genome given, and the
             * lineage pool_spawn gave it (its own id) starts a new line. */
            c->genome = *g;
            c->health = creature_max_health(c, &s->set); /* needs the genes */
            creature_start_family(c);
            chronicle_note(recorder(s),
                           c, (LifeEvent){.tick = story_date(s), .kind = LIFE_BORN});
            s->brain.on_birth(&s->brain, c->id, &c->genome);
            return idx;
        }
    }
    return -1;
}

/* A founder's resolve gene from its random one, r in 0..1. */
float founder_resolve(const Settings *set, float r)
{
    return set->founder_resolve_low +
           r * (set->founder_resolve_high - set->founder_resolve_low);
}

/* A random founder's genome: random genes, and the founder instinct when it is
 * on. Drawn before its cell, since its body decides where it may live. */
static void founder_genome(Sim *s, Genome *g)
{
    genome_random(g, &s->rng, &s->set);
    if (s->set.instinct && s->set.clean_goal_hidden) {
        genome_clear_hidden(g, GOAL_HIDDEN_FIRST, NET_HIDDEN);
    }
    if (s->set.instinct) {
        genome_add_instinct(g, &s->set); /* draws nothing */
        /* A founder holds its goals firmly enough to get somewhere, some
         * more than others: its random resolve (0..1, drawn above) is laid
         * into founder_resolve_low..high, so no extra number is drawn. Its
         * children's resolve drifts from there like any trait. */
        g->g[GENE_RESOLVE] = founder_resolve(&s->set, g->g[GENE_RESOLVE]);
    }
    /* Founders' stealth spread from 0 to founder_stealth_high (rules 20): its
     * random 0..1 scaled, so no extra number is drawn. With or without the
     * instinct: nothing tells a founder to creep, only how much stillness
     * would hide it. */
    g->g[GENE_STEALTH] *= s->set.founder_stealth_high;
}

/* Places one random creature wherever its body can live (the floor's top-up).
 * Returns its slot, or -1 as place_body does. */
static int place_creature(Sim *s)
{
    if (s->pool.count >= s->pool.capacity) {
        return -1;
    }
    Genome g; /* about 3 KB: fine on the stack for one call */
    founder_genome(s, &g);
    return place_body(s, &g);
}

/* A habitat's founders are given up after this many failed placements in a
 * row: its free cells are as good as full. */
#define FOUNDER_MISSES 3
/* At most this many random genomes per founder wanted: a world whose sea is
 * tiny still ends its search, with fewer sea founders than asked. */
#define FOUNDER_DRAWS_PER_SLOT 40

/* The founders (the water and air design, 5.2): random genomes, each placed
 * where its body can live, until the land holds start_share of its soil and
 * the sea founders_per_sea_cell of its deep water. A genome whose habitat is
 * full already is not used. So the land keeps the founder count it had before
 * the sea, and the sea's founders are random genomes like any other: about
 * one in five has a swim gene over the line. + 0.5f before converting to int
 * rounds to the nearest whole creature. */
static void place_founders(Sim *s)
{
    int soil = 0, deep = 0;
    for (int i = 0; i < s->world.w * s->world.h; i++) {
        soil += s->world.terrain[i] == TERRAIN_SOIL;
        deep += s->world.terrain[i] == TERRAIN_WATER;
    }
    /* room_scale shrinks or widens both, as it does the birth rooms
     * (creature.c, crowd_allows_birth): a world made for fewer animals starts
     * with fewer, instead of starving its first crowd down to size. */
    float room = s->set.room_scale;
    int want[2] = {(int)(room * s->set.start_share * (float)soil + 0.5f),
                   (int)(room * s->set.founders_per_sea_cell * (float)deep + 0.5f)};
    int have[2] = {0, 0};
    int misses[2] = {0, 0};
    /* long long: the product of two ints could pass INT_MAX on a huge map. */
    long long draws_left = (long long)FOUNDER_DRAWS_PER_SLOT * (want[0] + want[1]);
    while ((have[0] < want[0] || have[1] < want[1]) && draws_left > 0 &&
           s->pool.count < s->pool.capacity) {
        draws_left--;
        Genome g;
        founder_genome(s, &g);
        int habitat = g.g[GENE_SWIM] >= SEA_FROM ? 1 : 0; /* 0 land, 1 sea */
        if (have[habitat] >= want[habitat]) {
            continue; /* that habitat has its share: this genome is not used */
        }
        if (place_body(s, &g) < 0) {
            if (++misses[habitat] >= FOUNDER_MISSES) {
                want[habitat] = have[habitat]; /* full: stop filling it */
            }
            continue;
        }
        misses[habitat] = 0;
        have[habitat]++;
    }
}

static void sample(Sim *s)
{
    stats_sample(&s->stats, &s->world, &s->pool, s->tick, s->scratch);
}

/* One creature against the records so far. Only strictly greater wins, so of
 * two equals the first keeps the record. Draws no random numbers. */
static void records_note(WorldRecords *r, const Creature *c, const Settings *set)
{
    if (c->age > r->oldest_age) {
        r->oldest_age = c->age;
        r->oldest_id = c->id;
    }
    float size = creature_size(c, set);
    if (size > r->largest_size) {
        r->largest_size = size;
        r->largest_id = c->id;
    }
}

/* A new world's records: its founders. */
static void records_start(Sim *s)
{
    s->records = (WorldRecords){.peak_population = s->pool.count};
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive) {
            records_note(&s->records, &s->pool.items[i], &s->set);
        }
    }
}

bool sim_alloc(Sim *s, const Settings *set, int w, int h)
{
    /* Everything zero first: sim_free can then clean up after a failure
     * at any point below, since every free function accepts empty
     * parts. */
    *s = (Sim){0};
    s->set = *set; /* copies the whole struct, brain_name's characters too */
    if (!world_init(&s->world, w, h) ||
        !pool_init(&s->pool, set->pool_capacity) ||
        !pool_cache_kinship(&s->pool) || !pool_cache_views(&s->pool)) {
        sim_free(s);
        return false;
    }
    s->turns = malloc((size_t)set->pool_capacity * sizeof(*s->turns));
    s->callers = malloc((size_t)set->pool_capacity * sizeof(*s->callers));
    /* (w + CALL_BLOCK - 1) / CALL_BLOCK rounds the division up, so a map that
     * is not a whole number of squares wide gets a last, narrower square. */
    s->call_cols = (w + CALL_BLOCK - 1) / CALL_BLOCK;
    s->call_rows = (h + CALL_BLOCK - 1) / CALL_BLOCK;
    size_t squares = (size_t)s->call_cols * (size_t)s->call_rows;
    s->call_start = malloc((squares + 1) * sizeof(*s->call_start));
    s->call_fill = malloc(squares * sizeof(*s->call_fill));
    s->scratch = malloc((size_t)set->pool_capacity * sizeof(*s->scratch));
    if (s->turns == NULL || s->scratch == NULL || s->callers == NULL ||
        s->call_start == NULL || s->call_fill == NULL ||
        !chronicle_init(&s->chronicle) || !tactics_init(&s->tactics) ||
        !intents_init(&s->intents, set->pool_capacity)) {
        sim_free(s);
        return false;
    }
    return true;
}

bool sim_init(Sim *s, const Settings *set, uint64_t seed, int w, int h)
{
    if (!sim_alloc(s, set, w, h)) {
        return false;
    }
    if (!sim_reseed(s, seed)) {
        sim_free(s);
        return false;
    }
    return true;
}

/* Lists who is calling now, to be heard this tick, and points the Pool at the
 * list. Done at the start of every tick, and after a build or a load so the
 * drawing side's senses hear the same. */
static int call_square(const Sim *s, const Creature *c)
{
    return (c->y / CALL_BLOCK) * s->call_cols + c->x / CALL_BLOCK;
}

/* Sorted by square in two passes, a counting sort: count each square's calls,
 * turn the counts into where each square's calls start, then place each call
 * at its square's next free place. Within a square, calls stay in slot order. */
static void list_callers(Sim *s)
{
    int squares = s->call_cols * s->call_rows;
    for (int b = 0; b <= squares; b++) {
        s->call_start[b] = 0;
    }
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (c->alive && c->calling) {
            s->call_start[call_square(s, c) + 1]++;
        }
    }
    for (int b = 0; b < squares; b++) {
        s->call_start[b + 1] += s->call_start[b];
        s->call_fill[b] = s->call_start[b];
    }
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (c->alive && c->calling) {
            int b = call_square(s, c);
            s->callers[s->call_fill[b]] = (Caller){
                i, c->id, c->x, c->y, c->danger, c->danger_x, c->danger_y};
            s->call_fill[b]++;
        }
    }
    s->n_callers = s->call_start[squares];
    s->pool.callers = s->callers;
    s->pool.n_callers = s->n_callers;
    s->pool.call_start = s->call_start;
    s->pool.call_cols = s->call_cols;
    s->pool.call_rows = s->call_rows;
}

/* Tells the Pool the time of year, from the tick alone: creature_act and
 * creature_sense have no Sim to ask. Done before anyone acts, and again after a
 * load, since none of it is saved. */
static void tell_the_season(Sim *s)
{
    int per_year = s->set.ticks_per_year;
    s->pool.in_season = sim_in_season(s->tick, &s->set);
    /* A SEASON_ value is 0 to 3, so it fits a uint8_t; the cast says so. */
    s->pool.season = (uint8_t)years_season_of(s->tick, per_year);
    s->pool.year_phase = years_phase(s->tick, per_year);
    s->pool.light = years_light(s->tick, s->set.ticks_per_day);
    s->pool.day_phase = years_day_phase(s->tick, s->set.ticks_per_day);
}

bool sim_resume(Sim *s)
{
    if (!brain_open(&s->brain, s->set.brain_name, &s->set,
                    s->seed ^ BRAIN_SEED_SALT)) {
        return false;
    }
    /* The plankton's caps are not in the file: made again from what is. */
    plankton_prepare(&s->world, &s->set);
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (c->alive) {
            s->brain.on_birth(&s->brain, c->id, &c->genome);
        }
    }
    tell_the_season(s);
    list_callers(s);
    stats_measure(&s->stats, &s->world, &s->pool, s->tick, s->scratch);
    return true;
}

bool sim_reseed(Sim *s, uint64_t seed)
{
    s->seed = seed;
    s->tick = 0;
    rng_seed(&s->rng, seed);
    world_clear(&s->world);
    pool_clear(&s->pool);
    chronicle_clear(&s->chronicle);
    tactics_clear(&s->tactics);
    intents_clear(&s->intents);
    actions_clear(&s->actions); /* a new world, so nothing done to it yet */
    actions_clear(&s->follows);
    s->weather = (Weather){0};
    /* The brain's random numbers start over too, so a reseeded Sim and a
     * fresh one make the same decisions. */
    brain_close(&s->brain);
    if (!brain_open(&s->brain, s->set.brain_name, &s->set,
                    seed ^ BRAIN_SEED_SALT)) {
        return false;
    }
    terrain_generate(&s->world, &s->rng, &s->set);
    /* The climate gets a generator of its own, as the brain does. Drawing from
     * s->rng would shift every number after it, so plants and creatures would
     * all come out different for a reason that has nothing to do with them. */
    Rng climate_rng;
    rng_seed(&climate_rng, seed ^ CLIMATE_SEED_SALT);
    climate_generate(&s->world, &climate_rng, &s->set);
    plant_start(&s->world, &s->rng, &s->set);
    plankton_prepare(&s->world, &s->set); /* draws nothing */
    plankton_start(&s->world);
    fish_start(&s->world, &s->set); /* draws nothing */
    place_founders(s);
    records_start(s);
    list_callers(s);
    /* A first sample at tick 0, so the panel has numbers from the start,
     * and fresh histories for the new world. */
    stats_clear(&s->stats);
    sample(s);
    return true;
}

/* Fisher-Yates: walking down from the end, swap each entry with one at a
 * random position at or before it. Every order is equally likely. */
static void shuffle(Turn *turns, int n, Rng *r)
{
    for (int i = n - 1; i > 0; i--) {
        int j = (int)rng_below(r, (uint32_t)(i + 1));
        /* A struct is copied by assignment, so the swap needs a
         * temporary like any other value. */
        Turn tmp = turns[i];
        turns[i] = turns[j];
        turns[j] = tmp;
    }
}

/* Stores what the brain chose to remember, held to -1..1. The brain is not
 * trusted: a NaN fails the first comparison and so becomes -1, which keeps it
 * out of the creature and out of every sense and save after this. */
static void keep_memory(Creature *c, const Action *a)
{
    for (int m = 0; m < MEMORY_VALUES; m++) {
        float v = a->memory[m];
        if (!(v > -1.0f)) {
            v = -1.0f;
        } else if (v > 1.0f) {
            v = 1.0f;
        }
        c->memory[m] = v;
    }
}

/* What a sleep the brain asks for becomes. Begun in winter with stores enough
 * (creature_can_hibernate), it is a hibernation held until the first tick of
 * spring; any other is a nap held at least nap_min_ticks. Either way a bite
 * still wakes the sleeper early: it clears hold_left. Any other action ends
 * whatever hibernation there was. */
static void start_sleep(const Sim *s, Creature *c, Action *a)
{
    c->hibernating = 0;
    if (a->kind != ACT_SLEEP) {
        return;
    }
    /* Where it lies down is home (B8), for SENSE_HOME_. A flyer comes down
     * to sleep where it is, so this is a cell on the ground. */
    c->home_x = c->x;
    c->home_y = c->y;
    c->home_known = 1;
    int year = s->set.ticks_per_year;
    if (years_season_of(s->tick, year) == SEASON_WINTER &&
        creature_can_hibernate(c, &s->set)) {
        /* Turns at tick t run t, t + 1, ...; spring starts at the next whole
         * year, so this many turns sleep through the last tick of winter. The
         * table keeps year at 1 or more, so the % is safe. */
        uint64_t left = (uint64_t)year - s->tick % (uint64_t)year;
        a->hold = left < UINT16_MAX ? (uint16_t)left : UINT16_MAX;
        c->hibernating = 1;
        return;
    }
    /* The setting is an int already checked to fit a uint16_t, so the cast
     * loses nothing. */
    if (a->hold < s->set.nap_min_ticks) {
        a->hold = (uint16_t)s->set.nap_min_ticks;
    }
}

/* One creature's turn: ask the brain if the last answer has run out,
 * then do one tick of the current action. */
static void take_turn(Sim *s, int idx)
{
    Creature *c = &s->pool.items[idx];
    grudge_driven_fade(c, s->pool.now, &s->set);
    if (c->hold_left == 0) {
        Senses in;
        /* Every field not named is 0. An array cannot be assigned as a whole,
         * though a struct holding one can: hence memcpy for the memory here. */
        Action a = {.kind = ACT_REST, .hold = 1};
        memcpy(a.memory, c->memory, sizeof(a.memory));
        creature_sense(&s->world, &s->pool, idx, &s->set, &in);
        /* Here and not in creature_sense, which must draw no random numbers. */
        in.draw = rng_unit(&s->rng);
        /* What it was doing, for the steady gene. current.kind is checked
         * below every time a brain answers, so it is an ACT_ value. */
        in.held = (uint8_t)(c->current.kind + 1);
        /* The fear its senses found (a hunter in view) is kept (B8). */
        c->fear = in.v[SENSE_FEAR];
        /* So is a warning heard, when it scares it more than it was. */
        alarm_scare(c, in.warned_x, in.warned_y, in.warned);
        bool ready =
            s->brain.decide(&s->brain, c->id, &c->genome, &c->mind, &in, &a);
        /* The brain is not trusted: an unknown kind counts as resting,
         * like a brain that is not ready. */
        if (!ready || a.kind >= ACT_COUNT) {
            a.kind = ACT_REST;
            a.hold = 1;
        }
        /* The held goal (goal.h): weighed before the sleep begins, so a
         * goal ends when its holder lies down. */
        goal_update(&s->world, &s->pool, idx, &in, &a, &s->set);
        start_sleep(s, c, &a);
        /* A sleeper makes no sound, whatever its brain's call output says. */
        c->calling = a.kind != ACT_SLEEP && a.call > 0.5f;
        tactics_note_decision(s->pool.tactics, c, &in, a.kind, c->calling,
                              s->pool.light, s->pool.season);
        keep_memory(c, &a);
        c->current = a;
        c->hold_left = a.hold > 0 ? a.hold : 1;
    }
    c->hold_left--;
    if (c->calling) {
        c->energy -= s->set.call_cost;
    }
    int child = creature_act(&s->world, &s->pool, idx, c->current, &s->set,
                             &s->rng);
    creature_note_pace(c, &s->set); /* after the act: what it did this tick */
    if (child >= 0) {
        const Creature *born = &s->pool.items[child];
        s->brain.on_birth(&s->brain, born->id, &born->genome);
    }
}

bool sim_in_season(uint64_t tick, const Settings *set)
{
    return years_season_of(tick, set->ticks_per_year) == SEASON_SPRING;
}

/* Every creature alive at the start of the tick acts once, in an order
 * shuffled anew each tick, so no slot is always first to the food. */
static void creatures_act(Sim *s)
{
    int n = 0;
    int sea = 0, air = 0;
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive) {
            s->turns[n] = (Turn){i, s->pool.items[i].id};
            n++;
            int habitat = creature_habitat(&s->pool.items[i]);
            /* A comparison is an int, 0 or 1, so it can be added. */
            sea += habitat == HABITAT_SEA;
            air += habitat == HABITAT_AIR;
        }
    }
    s->pool.sea_alive = sea;
    s->pool.air_alive = air;
    s->pool.plankton_rich = s->set.birth_per_plankton > 0.0f
                                ? plankton_count_rich(&s->world)
                                : 0;
    shuffle(s->turns, n, &s->rng);
    pool_count_plant_eaters(&s->pool, &s->set);
    /* Counted before anyone acts, so every birth this tick sees the same
     * land; skipped while the rule is off, as it reads every cell. */
    s->pool.plants = s->set.birth_per_plant > 0.0f
                         ? flora_count_planted(&s->world)
                         : 0;
    tell_the_season(s);
    /* Who called on the last tick, made from the calling flags as they stand
     * now, before anyone acts: the flags are saved, so a loaded world lists the
     * same calls as the world that wrote it. */
    list_callers(s);
    /* The conversion keeps the low 32 bits, which is defined for an unsigned
     * target, and all that comparing two recent ticks needs. */
    s->pool.now = (uint32_t)s->tick;
    for (int k = 0; k < n; k++) {
        const Creature *c = &s->pool.items[s->turns[k].idx];
        /* Children born this tick are not in the list. A slot that holds
         * a newborn with another id is skipped. So is a creature whose
         * health an attack took to 0 or below earlier in this tick: it is
         * dying, and the accounting removes it. */
        if (c->alive && c->id == s->turns[k].id && c->health > 0.0f) {
            take_turn(s, s->turns[k].idx);
        }
    }
}

/* After everyone acted, before the lessons clear this tick's meals: each
 * living creature's season places (route.h), in slot order, drawing no
 * random numbers. On the first tick of a season (not of the world), the one
 * before it has ended. */
static void routes(Sim *s)
{
    int season = s->pool.season;
    int ended = -1;
    if (s->tick > 0 && years_season_starts(s->tick, s->set.ticks_per_year, season)) {
        ended = (season + SEASON_COUNT - 1) % SEASON_COUNT;
    }
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive) {
            route_note(&s->pool, i, &s->set, ended);
        }
    }
}

/* After everyone acted: each living creature learns from what it felt this
 * tick, and the feelings are set back to 0. In slot order, drawing no random
 * numbers. The dying learn too; it changes nothing, as they are about to go. */
static void lessons(Sim *s)
{
    for (int i = 0; i < s->pool.capacity; i++) {
        Creature *c = &s->pool.items[i];
        if (!c->alive) {
            continue;
        }
        float rate = s->set.learn_rate_max * c->genome.g[GENE_LEARN];
        if (rate > 0.0f && (c->meal_tick > 0.0f || c->hurt_tick > 0.0f)) {
            float reward = s->set.reward_meal * c->meal_tick -
                           s->set.reward_pain * c->hurt_tick /
                               creature_max_health(c, &s->set);
            s->brain.learn(&s->brain, &c->mind, reward, rate, &s->set);
        } else if (rate > 0.0f) {
            /* Nothing felt: no lesson, but the trace still fades. */
            s->brain.learn(&s->brain, &c->mind, 0.0f, rate, &s->set);
        }
        c->meal_tick = 0.0f;
        c->hurt_tick = 0.0f;
    }
}

/* Why a creature found dying in the accounting died. The last blow decides:
 * health already gone before upkeep means an attack took it, and health still
 * there after upkeep means only the age limit can have ended it. */
static DeathCause death_cause(bool hit_to_death, const Creature *c)
{
    if (hit_to_death) {
        return DEATH_WOUNDS;
    }
    return c->health > 0.0f ? DEATH_AGE : DEATH_HUNGER;
}

/* ---- life stories, from the accounting ---- */

/* The newest hit c took. Only for a creature that has taken one. */
static const Hit *last_hit(const Creature *c)
{
    return &c->recent_hits[(c->hits_taken - 1) % HITS_KEPT];
}

/* A living creature at the end of its tick: a fight it came through, a new region
 * it has settled in, and its size. Reads the world, changes only the story. */
static void story_living(Sim *s, Creature *c)
{
    Chronicle *ch = recorder(s);
    if (ch == NULL) {
        return;
    }
    uint32_t now = story_date(s);
    if (c->hits_taken > 0 && now - last_hit(c)->tick == FIGHT_GAP) {
        chronicle_note(ch, c, (LifeEvent){.tick = now, .kind = LIFE_SURVIVED,
                                          .other_id = last_hit(c)->by});
    }
    LifeTally *t = &c->tally;
    /* REGION_ values run from -1 to 4, so the conversion to int8_t keeps them. */
    int8_t region = (int8_t)climate_region(
        &s->world, world_idx(&s->world, c->x, c->y), &s->set);
    if (!(t->flags & TALLY_HOME_KNOWN)) {
        t->flags |= TALLY_HOME_KNOWN; /* where it first stands is home */
        t->home_region = region;
        t->region_here = region;
    }
    if (region != t->region_here) {
        t->region_here = region;
        t->region_ticks = 0;
    }
    if (t->region_ticks < UINT16_MAX) {
        t->region_ticks++;
    }
    if (region != t->home_region && region != REGION_NONE &&
        t->region_ticks >= REGION_SETTLE) {
        t->home_region = region;
        chronicle_note(ch, c, (LifeEvent){.tick = now, .kind = LIFE_MOVED,
                                          .value = region});
    }
    float size = creature_size(c, &s->set);
    if (size > t->max_size) {
        t->max_size = size;
    }
    /* Only a grown body becomes a giant (creature_grown): a newborn already
     * past giant_size becomes one on the tick it is grown. */
    if (size >= s->set.giant_size && !(t->flags & TALLY_GIANT) && creature_grown(c)) {
        /* Tenths of a size, as a whole number; + 0.5f rounds to the nearest. */
        chronicle_note(ch, c, (LifeEvent){.tick = now, .kind = LIFE_GIANT,
                                          .value = (int32_t)(size * 10.0f + 0.5f)});
    }
}

/* A creature awake at the end of a tick, with ticks of sleep still counted, woke
 * in this tick: by its own choice or by a bite. A sleep long enough to matter goes
 * into its story as one event; then the count starts again from 0. The count is
 * part of the world (hashed and saved), so it is cleared whether stories are
 * recorded or not. */
static void close_sleep(Sim *s, Creature *c)
{
    if (c->sleep_ticks == 0 || creature_asleep(c)) {
        return;
    }
    Chronicle *ch = recorder(s);
    if (ch != NULL && c->sleep_ticks >= SLEEP_NOTED) {
        chronicle_note(ch, c, (LifeEvent){.tick = story_date(s),
                                          .kind = LIFE_SLEPT,
                                          .value = c->sleep_ticks});
    }
    c->sleep_ticks = 0;
}

/* A creature about to die: relatives standing near are told, then its death is
 * noted, while it still holds its slot. */
static void story_death(Sim *s, Creature *dead, DeathCause cause)
{
    Chronicle *ch = recorder(s);
    if (ch == NULL) {
        return;
    }
    uint32_t now = story_date(s);
    for (int dy = -KIN_NEAR; dy <= KIN_NEAR; dy++) {
        for (int dx = -KIN_NEAR; dx <= KIN_NEAR; dx++) {
            int slot = s->world.occupant[world_idx(&s->world, dead->x + dx,
                                                   dead->y + dy)];
            if (slot < 0 || &s->pool.items[slot] == dead) {
                continue;
            }
            Creature *near = &s->pool.items[slot];
            if (pool_kinship(&s->pool, near, dead) >= s->set.kin_sense) {
                chronicle_note(ch, near,
                               (LifeEvent){.tick = now, .kind = LIFE_KIN_LOST,
                                           .other_id = dead->id});
            }
        }
    }
    LifeEvent died = {.tick = now, .kind = LIFE_DIED, .value = (int32_t)cause};
    if (cause == DEATH_WOUNDS && dead->hits_taken > 0) {
        died.other_id = last_hit(dead)->by;
    }
    chronicle_note(ch, dead, died);
}

/* After the accounting: the largest grown creature (creature_grown) and the
 * oldest creature alive, each told the first time in its life it holds that
 * place. Ties go to the earlier slot. While nobody is grown, nobody is the
 * largest. */
static void story_leaders(Sim *s)
{
    Chronicle *ch = recorder(s);
    if (ch == NULL || s->pool.count == 0) {
        return;
    }
    Creature *largest = NULL, *oldest = NULL;
    float largest_size = 0.0f;
    for (int i = 0; i < s->pool.capacity; i++) {
        Creature *c = &s->pool.items[i];
        if (!c->alive) {
            continue;
        }
        float size = creature_size(c, &s->set);
        if (creature_grown(c) && (largest == NULL || size > largest_size)) {
            largest = c;
            largest_size = size;
        }
        if (oldest == NULL || c->age > oldest->age) {
            oldest = c;
        }
    }
    uint32_t now = story_date(s);
    if (largest != NULL && !(largest->tally.flags & TALLY_WAS_LARGEST)) {
        chronicle_note(ch, largest,
                       (LifeEvent){.tick = now, .kind = LIFE_LARGEST,
                                   .value = (int32_t)(largest_size * 10.0f + 0.5f)});
    }
    if (!(oldest->tally.flags & TALLY_WAS_OLDEST)) {
        chronicle_note(ch, oldest, (LifeEvent){.tick = now, .kind = LIFE_OLDEST});
    }
}

/* Upkeep for everyone, in slot order; those left without health die. The
 * records are read here because this already visits every creature, after this
 * tick's births and before this tick's deaths, so a creature's last age counts. */
static void accounting(Sim *s)
{
    if (s->pool.count > s->records.peak_population) {
        s->records.peak_population = s->pool.count;
    }
    int season = years_season_of(s->tick, s->set.ticks_per_year);
    for (int i = 0; i < s->pool.capacity; i++) {
        Creature *c = &s->pool.items[i];
        if (!c->alive) {
            continue;
        }
        bool hit_to_death = c->health <= 0.0f; /* read before upkeep changes it */
        /* In slot order, seeing everyone still standing, the dying included, so a
         * creature's crowd does not depend on who happened to die first. */
        /* pay is 1 for everyone but the followed creature (the follow
         * help, settings.h): multiplying by 1 changes no float. */
        float pay = pool_follow_pay(&s->pool, c, &s->set);
        c->energy -= creature_crowd_cost(&s->world, c, &s->set) * pay;
        c->energy -= creature_region_cost(&s->world, c, &s->set) * pay;
        c->energy -= creature_heat_cost(&s->world, c, &s->set, season) * pay;
        bool lives = creature_upkeep_paying(c, &s->set, pay);
        records_note(&s->records, c, &s->set);
        if (lives) {
            close_sleep(s, c);
            story_living(s, c);
        } else {
            DeathCause cause = death_cause(hit_to_death, c);
            if (cause == DEATH_WOUNDS && creature_habitat(c) == HABITAT_LAND) {
                s->pool.land_wound_deaths++; /* a measure, read by no rule */
            }
            story_death(s, c, cause);
            s->brain.on_death(&s->brain, c->id);
            grudge_on_death(&s->pool, c, cause == DEATH_WOUNDS, &s->set);
            pool_kill(&s->pool, &s->world, i, &s->set, cause);
        }
    }
    story_leaders(s);
}

/* The floor: top the population up to min_creatures, so a long-running
 * world is never empty. Each newcomer is a random genome placed where its
 * body can live; one that finds no cell (a sea body in a world without deep
 * water) is not used. Stops after RESTOCK_MISSES failures in a row: the free
 * cells are as good as full. More than the founders' FOUNDER_MISSES, since
 * one genome in five is a sea body and a world may have no sea. */
#define RESTOCK_MISSES 12
static void restock(Sim *s)
{
    int misses = 0;
    while (s->pool.count < s->set.min_creatures && misses < RESTOCK_MISSES) {
        if (place_creature(s) < 0) {
            misses++;
        } else {
            misses = 0;
        }
    }
}

bool sim_is_over(const Sim *s)
{
    return s->pool.count == 0;
}

void sim_stats_now(const Sim *s, Stats *out)
{
    *out = s->stats; /* the histories; stats_measure keeps them */
    stats_measure(out, &s->world, &s->pool, s->tick, s->scratch);
}

/* After a step: dates the end the first time the world is found empty. A world
 * nobody ever lived in has no end to date. A floor from a settings file can bring
 * a world back, and then it has not ended after all. True on the tick it ended. */
static bool note_ending(Sim *s)
{
    WorldRecords *r = &s->records;
    if (s->pool.count > 0) {
        r->ended_at = 0;
        return false;
    }
    if (r->peak_population == 0 || r->ended_at != 0) {
        return false;
    }
    r->ended_at = s->tick;
    return true;
}

void sim_step(Sim *s)
{
    /* Set each step rather than once: a pointer into this Sim, stored once,
     * would point at the old place if the Sim were ever copied elsewhere. */
    s->pool.chronicle = recorder(s);
    s->pool.tactics = s->set.tactics ? &s->tactics : NULL;
    /* The player's actions for this tick, before anything moves. */
    actions_apply_due(s);
    /* A weather event runs this tick on its own copy of the settings, and the
     * player's settings are put back at the end, so a save or the panel never
     * sees the pushed numbers. With no event, nothing is copied. */
    bool weather_on = weather_active(&s->weather, s->tick);
    Settings base;
    if (weather_on) {
        base = s->set;
        s->set = weather_settings(&base, &s->weather, s->tick);
    } else if (s->weather.kind != WEATHER_NONE) {
        s->weather = (Weather){0}; /* it ended: forget it */
    }
    climate_step(&s->world, &s->set, s->tick);
    int season = years_season_of(s->tick, s->set.ticks_per_year);
    flora_step(&s->world, &s->rng, &s->set, season);
    if (s->tick % (uint64_t)s->set.plankton_every == 0) {
        plankton_step(&s->world, &s->set, season);
    }
    if (s->tick % (uint64_t)s->set.fish_every == 0) {
        /* The eaters' fear is measured against now, which creatures_act sets
         * only later in the tick: set it here too, for the fish. */
        s->pool.now = (uint32_t)s->tick;
        fish_step(&s->world, &s->pool, &s->set);
    }
    carrion_step(&s->world, &s->set);
    scent_step(&s->world, &s->set);
    creatures_act(s);
    routes(s);
    lessons(s);
    accounting(s);
    restock(s);
    s->tick++;
    bool sample_due =
        s->set.stats_every > 0 && s->tick % (uint64_t)s->set.stats_every == 0;
    /* The programs stop stepping a dead world, so without this last sample the
     * panel would show the living population from up to stats_every ticks ago,
     * for ever. */
    if (note_ending(s) || sample_due) {
        sample(s);
    }
    if (sample_due && s->set.tactics) {
        tactics_check(&s->tactics, &s->world, &s->pool, recorder(s), &s->set);
    }
    if (weather_on) {
        s->set = base;
    }
    intents_note(&s->intents, s);
}

void sim_free(Sim *s)
{
    brain_close(&s->brain);
    free(s->turns);
    s->turns = NULL;
    free(s->callers);
    s->callers = NULL;
    free(s->call_start);
    s->call_start = NULL;
    free(s->call_fill);
    s->call_fill = NULL;
    free(s->scratch);
    s->scratch = NULL;
    chronicle_free(&s->chronicle);
    tactics_free(&s->tactics);
    intents_free(&s->intents);
    actions_free(&s->actions);
    actions_free(&s->follows);
    pool_free(&s->pool);
    world_free(&s->world);
}

/*
 * FNV-1a, a simple hash over bytes: for each byte, mix it in with
 * exclusive-or, then multiply by a fixed prime (wrapping modulo 2^64).
 * data is "const void *", a pointer to bytes of any type; it is read
 * through an unsigned char pointer, the one type C allows to look at the
 * bytes of any object.
 */
static uint64_t fnv1a(uint64_t hash, const void *data, size_t len)
{
    const unsigned char *bytes = data;
    for (size_t i = 0; i < len; i++) {
        hash ^= bytes[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

/* One living creature, field by field: Creature has padding, unused bytes the
 * compiler puts in so that floats start at a multiple of 4 (after alive, after
 * heading, inside Action between kind and hold, and more), so its raw bytes
 * are not safe to hash. */
static uint64_t hash_creature(uint64_t hash, const Creature *c, bool grudges)
{
    /* tally, events_noted and events are left out on purpose: they are the life
     * story, which no rule reads, and test_recording_leaves_fingerprints_equal
     * compares fingerprints with recording on and off. Hashing them would make
     * that test fail for a reason that says nothing about the world. */
    hash = fnv1a(hash, &c->id, sizeof(c->id));
    hash = fnv1a(hash, &c->lineage, sizeof(c->lineage));
    hash = fnv1a(hash, &c->sea_line, sizeof(c->sea_line));
    hash = fnv1a(hash, &c->air_line, sizeof(c->air_line));
    hash = fnv1a(hash, &c->up, sizeof(c->up));
    hash = fnv1a(hash, &c->family_hue, sizeof(c->family_hue));
    hash = fnv1a(hash, &c->x, sizeof(c->x));
    hash = fnv1a(hash, &c->y, sizeof(c->y));
    hash = fnv1a(hash, &c->heading, sizeof(c->heading));
    hash = fnv1a(hash, &c->energy, sizeof(c->energy));
    hash = fnv1a(hash, &c->health, sizeof(c->health));
    hash = fnv1a(hash, &c->grown, sizeof(c->grown));
    hash = fnv1a(hash, &c->hits_taken, sizeof(c->hits_taken));
    /* Hit is two uint32_t, so no padding: its raw bytes are safe to hash. Only
     * the used entries are always zero or real, and all of them are hashed. */
    hash = fnv1a(hash, c->recent_hits, sizeof(c->recent_hits));
    hash = fnv1a(hash, c->memory, sizeof(c->memory));
    hash = fnv1a(hash, &c->age, sizeof(c->age));
    hash = fnv1a(hash, &c->current.kind, sizeof(c->current.kind));
    hash = fnv1a(hash, &c->current.hold, sizeof(c->current.hold));
    hash = fnv1a(hash, &c->hold_left, sizeof(c->hold_left));
    hash = fnv1a(hash, &c->move_points, sizeof(c->move_points));
    hash = fnv1a(hash, &c->mate_wish, sizeof(c->mate_wish));
    hash = fnv1a(hash, &c->level, sizeof(c->level));
    hash = fnv1a(hash, &c->eaten, sizeof(c->eaten));
    hash = fnv1a(hash, &c->gut_seed, sizeof(c->gut_seed));
    hash = fnv1a(hash, &c->gut_ticks, sizeof(c->gut_ticks));
    hash = fnv1a(hash, &c->since_meal, sizeof(c->since_meal));
    hash = fnv1a(hash, &c->court_with, sizeof(c->court_with));
    hash = fnv1a(hash, &c->court_slot, sizeof(c->court_slot));
    hash = fnv1a(hash, &c->court_at, sizeof(c->court_at));
    hash = fnv1a(hash, &c->court_ticks, sizeof(c->court_ticks));
    hash = fnv1a(hash, &c->fight_with, sizeof(c->fight_with));
    hash = fnv1a(hash, &c->fight_slot, sizeof(c->fight_slot));
    hash = fnv1a(hash, &c->fight_at, sizeof(c->fight_at));
    hash = fnv1a(hash, &c->wind, sizeof(c->wind));
    hash = fnv1a(hash, &c->braced, sizeof(c->braced));
    hash = fnv1a(hash, &c->fight_grip, sizeof(c->fight_grip));
    hash = fnv1a(hash, &c->warn_with, sizeof(c->warn_with));
    hash = fnv1a(hash, &c->warn_slot, sizeof(c->warn_slot));
    hash = fnv1a(hash, &c->warn_at, sizeof(c->warn_at));
    hash = fnv1a(hash, &c->mother, sizeof(c->mother));
    hash = fnv1a(hash, &c->mother_slot, sizeof(c->mother_slot));
    hash = fnv1a(hash, &c->fear, sizeof(c->fear));
    hash = fnv1a(hash, &c->awake, sizeof(c->awake));
    hash = fnv1a(hash, &c->home_x, sizeof(c->home_x));
    hash = fnv1a(hash, &c->home_y, sizeof(c->home_y));
    hash = fnv1a(hash, &c->home_known, sizeof(c->home_known));
    hash = fnv1a(hash, &c->danger, sizeof(c->danger));
    hash = fnv1a(hash, &c->danger_x, sizeof(c->danger_x));
    hash = fnv1a(hash, &c->danger_y, sizeof(c->danger_y));
    hash = fnv1a(hash, &c->aim.kind, sizeof(c->aim.kind));
    hash = fnv1a(hash, &c->aim.to.x, sizeof(c->aim.to.x));
    hash = fnv1a(hash, &c->aim.to.y, sizeof(c->aim.to.y));
    hash = fnv1a(hash, &c->aim.to.at, sizeof(c->aim.to.at));
    hash = fnv1a(hash, &c->aim.start_cells, sizeof(c->aim.start_cells));
    hash = fnv1a(hash, &c->aim.edge, sizeof(c->aim.edge));
    hash = fnv1a(hash, &c->aim.edge_dir, sizeof(c->aim.edge_dir));
    hash = fnv1a(hash, &c->aim.paused, sizeof(c->aim.paused));
    hash = fnv1a(hash, &c->aim.edge_cells, sizeof(c->aim.edge_cells));
    hash = fnv1a(hash, &c->aim.edge_x, sizeof(c->aim.edge_x));
    hash = fnv1a(hash, &c->aim.edge_y, sizeof(c->aim.edge_y));
    hash = fnv1a(hash, &c->aim.quarry_id, sizeof(c->aim.quarry_id));
    hash = fnv1a(hash, &c->aim.quarry_slot, sizeof(c->aim.quarry_slot));
    hash = fnv1a(hash, &c->aim.shared, sizeof(c->aim.shared));
    hash = fnv1a(hash, &c->aim.flank_x, sizeof(c->aim.flank_x));
    hash = fnv1a(hash, &c->aim.flank_y, sizeof(c->aim.flank_y));
    hash = fnv1a(hash, &c->aim.quarry_best, sizeof(c->aim.quarry_best));
    hash = fnv1a(hash, &c->aim.quarry_gain_at, sizeof(c->aim.quarry_gain_at));
    /* Place has no padding (three 4-byte numbers), but field by field all
     * the same, so a change to it cannot slip garbage into the hash. */
    for (int k = 0; k < SEASON_COUNT; k++) {
        hash = fnv1a(hash, &c->season_place[k].x, sizeof(c->season_place[k].x));
        hash = fnv1a(hash, &c->season_place[k].y, sizeof(c->season_place[k].y));
        hash = fnv1a(hash, &c->season_place[k].at, sizeof(c->season_place[k].at));
    }
    hash = fnv1a(hash, c->season_rate, sizeof(c->season_rate));
    hash = fnv1a(hash, &c->season_known, sizeof(c->season_known));
    hash = fnv1a(hash, &c->season_reached, sizeof(c->season_reached));
    hash = fnv1a(hash, &c->season_best.x, sizeof(c->season_best.x));
    hash = fnv1a(hash, &c->season_best.y, sizeof(c->season_best.y));
    hash = fnv1a(hash, &c->season_best.at, sizeof(c->season_best.at));
    hash = fnv1a(hash, &c->season_best_rate, sizeof(c->season_best_rate));
    hash = fnv1a(hash, &c->feed_rate, sizeof(c->feed_rate));
    hash = fnv1a(hash, &c->pace, sizeof(c->pace));
    hash = fnv1a(hash, &c->fish_meal_at, sizeof(c->fish_meal_at));
    hash = fnv1a(hash, &c->fish_fed, sizeof(c->fish_fed));
    hash = fnv1a(hash, &c->sleep_ticks, sizeof(c->sleep_ticks));
    hash = fnv1a(hash, &c->hibernating, sizeof(c->hibernating));
    hash = fnv1a(hash, &c->calling, sizeof(c->calling));
    hash = fnv1a(hash, c->mind.adjust, sizeof(c->mind.adjust));
    hash = fnv1a(hash, c->mind.trace, sizeof(c->mind.trace));
    /* sizeof of an array that is a struct field is the whole array,
     * GENOME_LEN * sizeof(float): it has not decayed to a pointer here,
     * as an array passed to a function would. */
    hash = fnv1a(hash, c->genome.g, sizeof(c->genome.g));
    /* Only while the rule is on: with it off nothing reads them, and a world
     * keeps the fingerprint it had before there were grudges. */
    if (grudges) {
        hash = fnv1a(hash, &c->father, sizeof(c->father));
        hash = fnv1a(hash, &c->grudge.held, sizeof(c->grudge.held));
        hash = fnv1a(hash, &c->grudge.against, sizeof(c->grudge.against));
        hash = fnv1a(hash, &c->grudge.slot, sizeof(c->grudge.slot));
        hash = fnv1a(hash, &c->grudge.since, sizeof(c->grudge.since));
        hash = fnv1a(hash, &c->grudge.tried, sizeof(c->grudge.tried));
        hash = fnv1a(hash, &c->grudge.tried_at, sizeof(c->grudge.tried_at));
        hash = fnv1a(hash, &c->driven, sizeof(c->driven));
        hash = fnv1a(hash, &c->driven_at, sizeof(c->driven_at));
        hash = fnv1a(hash, &c->aim.grudge, sizeof(c->aim.grudge));
    }
    return hash;
}

/*
 * Hashes the state field by field, never the Sim struct's raw bytes:
 * the struct holds pointers (different addresses on every run) and may
 * hold padding, unused bytes the compiler inserts between fields to align
 * them, whose values are unspecified. The arrays hashed here have no
 * padding: uint8_t, uint16_t, int32_t, float and uint64_t elements sit
 * back to back. The brain's private state is not hashed: the Sim cannot
 * see inside it. Its effect shows up in what the creatures do.
 */
uint64_t sim_checksum(const Sim *s)
{
    const World *w = &s->world;
    size_t n = (size_t)w->w * (size_t)w->h;
    uint64_t hash = 14695981039346656037ULL; /* the FNV starting value */
    hash = fnv1a(hash, &s->tick, sizeof(s->tick));
    /* Field by field, as for a creature: a struct's raw bytes may hold padding. */
    hash = fnv1a(hash, &s->records.peak_population,
                 sizeof(s->records.peak_population));
    hash = fnv1a(hash, &s->records.oldest_id, sizeof(s->records.oldest_id));
    hash = fnv1a(hash, &s->records.oldest_age, sizeof(s->records.oldest_age));
    hash = fnv1a(hash, &s->records.largest_id, sizeof(s->records.largest_id));
    hash = fnv1a(hash, &s->records.largest_size,
                 sizeof(s->records.largest_size));
    hash = fnv1a(hash, &s->records.ended_at, sizeof(s->records.ended_at));
    hash = fnv1a(hash, s->rng.s, sizeof(s->rng.s));
    /* Only while there is an event: a world that never had weather keeps the
     * fingerprint it had before weather existed, and pinned values stay. */
    if (s->weather.kind != WEATHER_NONE) {
        hash = fnv1a(hash, &s->weather.kind, sizeof(s->weather.kind));
        hash = fnv1a(hash, &s->weather.until, sizeof(s->weather.until));
    }
    hash = fnv1a(hash, w->terrain, n * sizeof(uint8_t));
    hash = fnv1a(hash, w->fertility, n * sizeof(float));
    hash = fnv1a(hash, w->veg, n * sizeof(uint8_t));
    hash = fnv1a(hash, w->veg_age, n * sizeof(uint16_t));
    hash = fnv1a(hash, w->veg_wither, n * sizeof(uint8_t));
    /* Plant is seven floats, so no padding: its raw bytes are safe to hash. */
    hash = fnv1a(hash, w->plant, n * sizeof(Plant));
    hash = fnv1a(hash, w->carrion, n * sizeof(float));
    hash = fnv1a(hash, w->carrion_level, n * sizeof(float));
    hash = fnv1a(hash, w->scent, n * sizeof(float));
    hash = fnv1a(hash, w->water, n * sizeof(float));
    hash = fnv1a(hash, w->temperature, n * sizeof(float));
    hash = fnv1a(hash, w->rain, n * sizeof(float));
    hash = fnv1a(hash, w->snow, n * sizeof(float));
    hash = fnv1a(hash, &w->rain_seed, sizeof(w->rain_seed));
    hash = fnv1a(hash, w->plankton, n * sizeof(float));
    hash = fnv1a(hash, w->fish, n * sizeof(float));
    hash = fnv1a(hash, w->occupant, n * sizeof(int32_t));
    for (int k = 0; k < SKY_LAYERS; k++) {
        hash = fnv1a(hash, w->sky[k], n * sizeof(int32_t));
    }
    hash = fnv1a(hash, &s->pool.count, sizeof(s->pool.count));
    hash = fnv1a(hash, &s->pool.next_id, sizeof(s->pool.next_id));
    /* Whom the player follows changes the future only through the follow
     * help: with the help off, a world followed and one not are the same. */
    if (s->set.follow_help > 0.0f) {
        hash = fnv1a(hash, &s->pool.followed, sizeof(s->pool.followed));
    }
    hash = fnv1a(hash, &s->pool.births_refused,
                 sizeof(s->pool.births_refused));
    hash = fnv1a(hash, s->pool.deaths, sizeof(s->pool.deaths));
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive) {
            hash = hash_creature(hash, &s->pool.items[i], s->set.grudges != 0);
        }
    }
    return hash;
}

/* One tally, field by field: LifeTally has padding after flags and the regions. */
static uint64_t hash_tally(uint64_t hash, const LifeTally *t)
{
    hash = fnv1a(hash, t->parents, sizeof(t->parents));
    hash = fnv1a(hash, &t->born, sizeof(t->born));
    hash = fnv1a(hash, &t->kills, sizeof(t->kills));
    hash = fnv1a(hash, &t->hunter_kills, sizeof(t->hunter_kills));
    hash = fnv1a(hash, &t->children, sizeof(t->children));
    hash = fnv1a(hash, &t->fights, sizeof(t->fights));
    hash = fnv1a(hash, &t->heavy_wounds, sizeof(t->heavy_wounds));
    hash = fnv1a(hash, &t->kin_lost, sizeof(t->kin_lost));
    hash = fnv1a(hash, &t->moves, sizeof(t->moves));
    hash = fnv1a(hash, &t->dive_kills, sizeof(t->dive_kills));
    hash = fnv1a(hash, &t->sea_kills, sizeof(t->sea_kills));
    hash = fnv1a(hash, &t->fish_meals, sizeof(t->fish_meals));
    hash = fnv1a(hash, &t->scatters, sizeof(t->scatters));
    hash = fnv1a(hash, &t->max_size, sizeof(t->max_size));
    hash = fnv1a(hash, &t->flags, sizeof(t->flags));
    hash = fnv1a(hash, &t->home_region, sizeof(t->home_region));
    hash = fnv1a(hash, &t->region_here, sizeof(t->region_here));
    hash = fnv1a(hash, &t->region_ticks, sizeof(t->region_ticks));
    return hash;
}

/* Events have 3 bytes of padding after kind, so field by field too. */
static uint64_t hash_events(uint64_t hash, const LifeEvent *e, int n)
{
    for (int i = 0; i < n; i++) {
        hash = fnv1a(hash, &e[i].tick, sizeof(e[i].tick));
        hash = fnv1a(hash, &e[i].kind, sizeof(e[i].kind));
        hash = fnv1a(hash, &e[i].other_id, sizeof(e[i].other_id));
        hash = fnv1a(hash, &e[i].value, sizeof(e[i].value));
    }
    return hash;
}

uint64_t sim_story_checksum(const Sim *s)
{
    uint64_t hash = 14695981039346656037ULL;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (c->alive) {
            hash = hash_tally(hash, &c->tally);
            hash = fnv1a(hash, &c->events_noted, sizeof(c->events_noted));
            hash = hash_events(hash, c->events, CREATURE_EVENTS);
        }
    }
    for (int i = 0; i < CHRONICLE_NOTABLE; i++) {
        const NotableLife *n = &s->chronicle.lives[i];
        hash = fnv1a(hash, &n->used, sizeof(n->used));
        hash = fnv1a(hash, &n->alive, sizeof(n->alive));
        hash = fnv1a(hash, &n->id, sizeof(n->id));
        hash = fnv1a(hash, &n->lineage, sizeof(n->lineage));
        hash = fnv1a(hash, &n->age, sizeof(n->age));
        hash = fnv1a(hash, &n->score, sizeof(n->score));
        hash = hash_tally(hash, &n->tally);
        hash = fnv1a(hash, &n->events_noted, sizeof(n->events_noted));
        hash = hash_events(hash, n->events, NOTABLE_EVENTS);
    }
    return hash;
}
