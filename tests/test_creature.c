#include "test.h"

#include <math.h>  /* fabsf, isfinite */
#include <stdio.h> /* snprintf */

#include "brain_script.h"
#include "climate.h"
#include "alarm.h" /* alarm_sight */
#include "creature.h"
#include "flora.h"
#include "kind.h" /* ROLE_GRAZER */
#include "settings.h"
#include "sim.h"
#include "world.h"
#include "years.h"

/* A world of all soil, fertility 1, no vegetation. */

/* The defaults with a child at the first meeting (court_ticks 1), as before
 * courtship (the meaningful lives plan, B9): these tests are about mating,
 * fighting and the rest; test_courtship below is about courtship. */
static Settings instant_mating(void)
{
    Settings s = settings_default();
    s.court_ticks = 1;
    return s;
}

static void make_world(World *w, int width, int height)
{
    CHECK(world_init(w, width, height));
    for (int i = 0; i < width * height; i++) {
        w->terrain[i] = TERRAIN_SOIL;
        w->fertility[i] = 1.0f;
    }
}

/* pool_spawn, then a standard body: size 1 and full speed (with the
 * default size_min 0.5 and birth_size_max 1.5), sight 1, a plant-eater. Tests
 * that are about one trait change it afterwards. */
static int spawn(Pool *p, World *w, int x, int y)
{
    int idx = pool_spawn(p, w, x, y);
    if (idx >= 0) {
        Genome *g = &p->items[idx].genome;
        g->g[GENE_SIZE] = 0.5f;
        g->g[GENE_SPEED] = 1.0f;
        g->g[GENE_SIGHT] = 0.0f;
        g->g[GENE_LEAF] = 1.0f; /* a plant-eater: full plant energy */
        g->g[GENE_MEAT] = 0.0f;
    }
    return idx;
}

/* Turns a creature from spawn into a hunter: meat digestion above plant. */
static void make_hunter(Creature *c)
{
    c->genome.g[GENE_MEAT] = 1.0f;
    c->genome.g[GENE_LEAF] = 0.0f;
}

/* Fights as they were before the fight state (rules 14): no cap on a hit, and
 * wind that never changes, so every swing has the odds size alone gives it.
 * For the tests below that are about one hit's damage or about the odds, not
 * about the cap or wind (tests/test_fight.c tests those). */
static void uncapped_fights(Settings *s)
{
    s->fight_hit_cap = 1.0f;
    s->fight_hit_cap_big = 1.0f;
    s->fight_dive_cap = 1.0f;
    s->wind_strike_cost = 0.0f;
    s->wind_hit_cost = 0.0f;
    s->wind_regen = 0.0f;
}

/* Default settings with the cheapest digestion, so that a creature from spawn
 * gets a plant's whole food. */
static Settings plant_eater_settings(void)
{
    Settings s = instant_mating();
    s.digest_floor = 0.25f;
    return s;
}

static bool near(float a, float b)
{
    return fabsf(a - b) < 1e-4f;
}

static void test_pool_slots_and_ids(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 3));
    int a = spawn(&p, &w, 1, 1);
    int b = spawn(&p, &w, 2, 1);
    int c = spawn(&p, &w, 3, 1);
    CHECK(a >= 0 && b >= 0 && c >= 0);
    CHECK(a != b && b != c && a != c);
    CHECK(spawn(&p, &w, 4, 1) == -1); /* full */
    CHECK(p.count == 3);
    CHECK(w.occupant[world_idx(&w, 2, 1)] == b);

    uint32_t old_id = p.items[b].id;
    pool_kill(&p, &w, b, &s, DEATH_WOUNDS);
    CHECK(p.count == 2);
    CHECK(w.occupant[world_idx(&w, 2, 1)] == -1);
    pool_kill(&p, &w, b, &s, DEATH_WOUNDS); /* killing a free slot changes nothing */
    CHECK(p.count == 2);

    int d = spawn(&p, &w, 5, 5);
    CHECK(d == b);                      /* the slot is reused */
    CHECK(p.items[d].id != old_id);     /* the id is not */
    CHECK(p.items[d].id == 3);
    pool_free(&p);
    world_free(&w);
}

static void test_spawn_needs_free_soil(void)
{
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 4));
    CHECK(spawn(&p, &w, 3, 3) >= 0);
    CHECK(spawn(&p, &w, 3, 3) == -1); /* occupied */
    w.terrain[world_idx(&w, 4, 4)] = TERRAIN_WATER;
    CHECK(spawn(&p, &w, 4, 4) == -1);
    CHECK(p.count == 1);
    CHECK(p.next_id == 1); /* failed spawns use no id */
    pool_free(&p);
    world_free(&w);
}

static void test_move_wraps(void)
{
    World w;
    make_world(&w, 8, 6);
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 4));
    int i = spawn(&p, &w, 0, 0); /* heading north */
    p.items[i].energy = 10.0f;
    creature_act(&w, &p, i, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    CHECK(p.items[i].x == 0 && p.items[i].y == 5);
    CHECK(w.occupant[world_idx(&w, 0, 0)] == -1);
    CHECK(w.occupant[world_idx(&w, 0, 5)] == i);
    CHECK(fabsf(p.items[i].energy - (10.0f - s.move_cost)) < 1e-6f);
    pool_free(&p);
    world_free(&w);
}

/* Fills the four cells around (x, y) with the given terrain. */
static void wall_around(World *w, int x, int y, uint8_t terrain)
{
    w->terrain[world_idx(w, x, y - 1)] = terrain;
    w->terrain[world_idx(w, x + 1, y)] = terrain;
    w->terrain[world_idx(w, x, y + 1)] = terrain;
    w->terrain[world_idx(w, x - 1, y)] = terrain;
}

/* Rock or water ahead: the creature turns aside and walks there, in the same
 * tick, for the price of one step. Which side is left to chance. */
static void test_move_blocked_turns_aside(void)
{
    const uint8_t walls[] = {TERRAIN_WATER, TERRAIN_ROCK};
    for (int k = 0; k < 2; k++) {
        bool went_east = false;
        bool went_west = false;
        for (uint64_t seed = 1; seed <= 32; seed++) {
            World w;
            make_world(&w, 8, 8);
            Settings s = instant_mating();
            Rng r;
            rng_seed(&r, seed);
            Pool p;
            CHECK(pool_init(&p, 4));
            int i = spawn(&p, &w, 3, 3); /* heading north */
            p.items[i].energy = 10.0f;
            w.terrain[world_idx(&w, 3, 2)] = walls[k];
            creature_act(&w, &p, i, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
            const Creature *c = &p.items[i];
            went_east = went_east || (c->x == 4 && c->heading == HEADING_EAST);
            went_west = went_west || (c->x == 2 && c->heading == HEADING_WEST);
            CHECK(c->y == 3 && c->x != 3);
            CHECK(w.occupant[world_idx(&w, 3, 3)] == -1);
            CHECK(w.occupant[world_idx(&w, c->x, c->y)] == i);
            CHECK(fabsf(c->energy - (10.0f - s.move_cost)) < 1e-6f);
            pool_free(&p);
            world_free(&w);
        }
        CHECK(went_east && went_west);
    }
}

/* Another creature ahead blocks the way just as rock does. */
static void test_move_blocked_by_creature_turns_aside(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 4));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].energy = 10.0f;
    int other = spawn(&p, &w, 3, 2);
    CHECK(other >= 0);
    creature_act(&w, &p, i, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    CHECK(p.items[i].y == 3 && p.items[i].x != 3);
    CHECK(p.items[other].x == 3 && p.items[other].y == 2);
    pool_free(&p);
    world_free(&w);
}

/* Both sides shut: back the way it came, the only way left. */
static void test_move_blocked_turns_back(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 4));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].energy = 10.0f;
    wall_around(&w, 3, 3, TERRAIN_ROCK);
    w.terrain[world_idx(&w, 3, 4)] = TERRAIN_SOIL;
    creature_act(&w, &p, i, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    CHECK(p.items[i].x == 3 && p.items[i].y == 4);
    CHECK(p.items[i].heading == HEADING_SOUTH);
    pool_free(&p);
    world_free(&w);
}

/* Shut in on all four sides: it stays, facing as it was, and has still paid for
 * the try. */
static void test_move_shut_in(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 4));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].energy = 10.0f;
    wall_around(&w, 3, 3, TERRAIN_WATER);
    creature_act(&w, &p, i, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    CHECK(p.items[i].x == 3 && p.items[i].y == 3);
    CHECK(p.items[i].heading == HEADING_NORTH);
    CHECK(fabsf(p.items[i].energy - (10.0f - s.move_cost)) < 1e-6f);
    pool_free(&p);
    world_free(&w);
}

/* Without a move point it cannot walk, so it does not turn either. */
static void test_move_blocked_without_a_point(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    s.speed_min = 0.0f;
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 4));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].energy = 10.0f;
    p.items[i].genome.g[GENE_SPEED] = 0.0f;
    p.items[i].move_points = 0.0f;
    w.terrain[world_idx(&w, 3, 2)] = TERRAIN_ROCK;
    creature_act(&w, &p, i, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    CHECK(p.items[i].x == 3 && p.items[i].y == 3);
    CHECK(p.items[i].heading == HEADING_NORTH);
    CHECK(p.items[i].energy == 10.0f);
    pool_free(&p);
    world_free(&w);
}

/* Steps an animal at this speed takes in 40 ticks of always walking on, on open
 * ground with the given step rule (keep_leftover_step). */
static int steps_in_40_ticks(float speed, int keep_leftover)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    s.speed_min = 0.0f;
    s.keep_leftover_step = keep_leftover;
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 4));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].energy = 1000.0f;
    p.items[i].genome.g[GENE_SPEED] = speed;
    p.items[i].move_points = 0.0f;
    int steps = 0;
    for (int t = 0; t < 40; t++) {
        int x = p.items[i].x, y = p.items[i].y;
        creature_act(&w, &p, i, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
        steps += p.items[i].x != x || p.items[i].y != y;
    }
    pool_free(&p);
    world_free(&w);
    return steps;
}

/* The cap on move points: 1 under the old rule, 1 plus the tick's earning when
 * the leftover step is kept. */
static void test_move_points_cap(void)
{
    Settings s = settings_default();
    s.keep_leftover_step = 0;
    CHECK(move_points_cap(1.44f, 0.72f, &s) == 1.0f);
    CHECK(move_points_cap(0.72f, 0.72f, &s) == 0.72f);
    s.keep_leftover_step = 1;
    CHECK(move_points_cap(1.44f, 0.72f, &s) == 1.44f);
    CHECK(move_points_cap(2.5f, 0.72f, &s) == 1.72f);
    CHECK(move_points_cap(0.72f, 0.72f, &s) == 0.72f);
}

/* The old rule: below full speed an animal steps every other tick at most, so
 * 0.5 and 0.99 walk alike. Keeping the leftover step, it steps on a share of
 * ticks equal to its speed, and full speed is the same under both rules. */
static void test_leftover_step_walks_at_its_speed(void)
{
    CHECK(steps_in_40_ticks(0.5f, 0) == 20);
    CHECK(steps_in_40_ticks(0.75f, 0) == 20);
    CHECK(steps_in_40_ticks(0.99f, 0) == 20);
    CHECK(steps_in_40_ticks(1.0f, 0) == 40);
    CHECK(steps_in_40_ticks(0.5f, 1) == 20);
    CHECK(steps_in_40_ticks(0.75f, 1) == 30);
    CHECK(steps_in_40_ticks(0.25f, 1) == 10);
    int fast = steps_in_40_ticks(0.99f, 1);
    CHECK(fast >= 38 && fast <= 40);
    CHECK(steps_in_40_ticks(1.0f, 1) == 40);
}

/* The region tests' ground: every cell soil, with this temperature and water. */
static void set_climate(World *w, float temperature, float water)
{
    for (int i = 0; i < w->w * w->h; i++) {
        w->temperature[i] = temperature;
        w->water[i] = water;
    }
}

/* Sets the whole world to one region, checked against what it is meant to be. */
static void set_region(World *w, const Settings *s, int region)
{
    switch (region) {
    case REGION_SHALLOW: set_climate(w, 0.5f, 0.5f); break;
    case REGION_COLD: set_climate(w, 0.0f, 0.5f); break;
    case REGION_HOT_DRY: set_climate(w, 1.0f, 0.0f); break;
    case REGION_WET: set_climate(w, 0.5f, 1.0f); break;
    default: set_climate(w, 0.5f, 0.5f); break;
    }
    CHECK(climate_region(w, 0, s) == region);
}

/* A creature wearing its region's colour is seen from less far, and one of another
 * colour is seen from as far as ever. */
static void test_colour_match_hides_and_mismatch_shows(void)
{
    World w;
    make_world(&w, 16, 16);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 4));
    int i = spawn(&p, &w, 3, 3);
    Creature *c = &p.items[i];
    const int regions[] = {REGION_COLD, REGION_HOT_DRY, REGION_TEMPERATE, REGION_WET};
    for (int k = 0; k < 4; k++) {
        set_region(&w, &s, regions[k]);
        float ground = climate_region_hue(regions[k]);
        int cell = world_idx(&w, 3, 3);
        c->genome.g[GENE_HUE] = ground;
        float match = sight_reach(c, cell, &w, &s);
        CHECK(fabsf(match - (1.0f - s.camouflage)) < 1e-5f);
        /* The far side of the colour wheel. */
        c->genome.g[GENE_HUE] = ground < 0.5f ? ground + 0.5f : ground - 0.5f;
        CHECK(sight_reach(c, cell, &w, &s) == 1.0f);
    }
    /* Deep water or rock is no region: the answer must not come from outside
     * the table of colours. */
    w.terrain[0] = TERRAIN_ROCK;
    CHECK(sight_reach(c, 0, &w, &s) == 1.0f);
    pool_free(&p);
    world_free(&w);
}

/* In the view: a creature matching the ground is seen less clearly, by the
 * camouflage share, but it still hides what stands behind it. */
static void test_hidden_creature_in_the_view(void)
{
    World w;
    make_world(&w, 32, 16);
    Settings s = instant_mating();
    s.sight_max = 10;
    set_region(&w, &s, REGION_TEMPERATE);
    float ground = climate_region_hue(REGION_TEMPERATE);
    Pool p;
    CHECK(pool_init(&p, 4));
    int looker = spawn(&p, &w, 5, 8);
    p.items[looker].heading = HEADING_EAST;
    p.items[looker].genome.g[GENE_SIGHT] = 1.0f;
    CHECK(creature_sight(&p.items[looker], &s) == 10);
    p.items[looker].genome.g[GENE_HUE] = ground;
    int hidden = spawn(&p, &w, 11, 8); /* six cells ahead */
    p.items[hidden].genome.g[GENE_HUE] = ground;
    Senses in;
    creature_sense(&w, &p, looker, &s, &in);
    float dim = view_clarity(6.0f, 10.0f) * (1.0f - s.camouflage);
    CHECK(fabsf(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] - dim) < 1e-5f);
    /* A different colour two cells behind it would be seen more clearly than
     * the match, but the match stands in the way: only the straight-ahead line
     * reaches that cell, and it stops at the match. */
    int bright = spawn(&p, &w, 13, 8);
    p.items[bright].genome.g[GENE_HUE] = ground + 0.5f;
    CHECK(view_clarity(8.0f, 10.0f) > dim);
    creature_sense(&w, &p, looker, &s, &in);
    CHECK(fabsf(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] - dim) < 1e-5f);
    /* With the match gone, the other is seen at its own clarity. */
    pool_kill(&p, &w, hidden, &s, DEATH_HUNGER);
    creature_sense(&w, &p, looker, &s, &in);
    CHECK(fabsf(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] - view_clarity(8.0f, 10.0f)) < 1e-5f);
    /* Right beside it, a perfect match is still seen, dimly. */
    int beside = spawn(&p, &w, 6, 8);
    p.items[beside].genome.g[GENE_HUE] = ground;
    creature_sense(&w, &p, looker, &s, &in);
    CHECK(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] > 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* Gives a test creature a size through what it has grown, whatever else it is. */
static void set_body_size(Creature *c, const Settings *s, float size)
{
    c->genome.g[GENE_SIZE] = 0.0f;
    c->grown = 0.0f;
    c->grown = size - creature_size(c, s);
    CHECK(fabsf(creature_size(c, s) - size) < 1e-5f);
}

static void test_big_body_gains_in_cold_loses_in_heat(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 2));
    int i = spawn(&p, &w, 3, 3);
    Creature *c = &p.items[i];

    set_region(&w, &s, REGION_COLD);
    set_body_size(c, &s, 1.0f);
    float small_cold = creature_region_cost(&w, c, &s);
    set_body_size(c, &s, 4.0f);
    float big_cold = creature_region_cost(&w, c, &s);
    CHECK(big_cold < small_cold);

    set_region(&w, &s, REGION_HOT_DRY);
    float big_hot = creature_region_cost(&w, c, &s);
    set_body_size(c, &s, 1.0f);
    float small_hot = creature_region_cost(&w, c, &s);
    CHECK(big_hot > small_hot);

    /* Ordinary ground asks nothing of any body. */
    set_region(&w, &s, REGION_TEMPERATE);
    CHECK(creature_region_cost(&w, c, &s) == 0.0f);
    set_region(&w, &s, REGION_WET);
    CHECK(creature_region_cost(&w, c, &s) == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* The poor region widens the gap a small body already has: the difference in what
 * a day costs is larger there than on ordinary ground. */
static void test_small_body_gains_where_poor(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 2));
    int i = spawn(&p, &w, 3, 3);
    Creature *c = &p.items[i];
    float gap[2];
    const int regions[2] = {REGION_TEMPERATE, REGION_HOT_DRY};
    for (int k = 0; k < 2; k++) {
        set_region(&w, &s, regions[k]);
        set_body_size(c, &s, 0.5f);
        float small = creature_upkeep_cost(c, &s) + creature_region_cost(&w, c, &s);
        set_body_size(c, &s, 3.0f);
        float big = creature_upkeep_cost(c, &s) + creature_region_cost(&w, c, &s);
        gap[k] = big - small;
    }
    CHECK(gap[1] > gap[0]);
    pool_free(&p);
    world_free(&w);
}

static void test_legs_cross_marsh_and_sand_cheaper_cost_elsewhere(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 2));
    int i = spawn(&p, &w, 3, 3);
    Creature *c = &p.items[i];
    int cell = world_idx(&w, 3, 3);
    const int hard[2] = {REGION_WET, REGION_HOT_DRY};
    for (int k = 0; k < 2; k++) {
        set_region(&w, &s, hard[k]);
        c->genome.g[GENE_LEGS] = 0.0f;
        float without = creature_step_extra(&w, c, cell, &s);
        c->genome.g[GENE_LEGS] = 1.0f;
        CHECK(creature_step_extra(&w, c, cell, &s) == 0.0f);
        CHECK(without == s.rough_step_cost);
    }
    const int easy[2] = {REGION_TEMPERATE, REGION_COLD};
    for (int k = 0; k < 2; k++) {
        set_region(&w, &s, easy[k]);
        c->genome.g[GENE_LEGS] = 0.0f;
        CHECK(creature_step_extra(&w, c, cell, &s) == 0.0f);
        c->genome.g[GENE_LEGS] = 1.0f;
        CHECK(creature_step_extra(&w, c, cell, &s) == s.legs_step_cost);
    }
    pool_free(&p);
    world_free(&w);
}

static void test_swim_crosses_shallow_cheaper_cost_elsewhere(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 2));
    int i = spawn(&p, &w, 3, 3);
    Creature *c = &p.items[i];
    c->energy = 10.0f;
    set_region(&w, &s, REGION_TEMPERATE);
    int land = world_idx(&w, 3, 3);
    int shallow = world_idx(&w, 3, 2);
    w.terrain[shallow] = TERRAIN_SHALLOW;

    /* Anyone can cross, and the step is the one to the shallows, paid in full. */
    Rng r;
    rng_seed(&r, 1);
    creature_act(&w, &p, i, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    CHECK(c->x == 3 && c->y == 2);
    CHECK(fabsf(c->energy - (10.0f - s.move_cost - s.rough_step_cost)) < 1e-5f);

    c->genome.g[GENE_SWIM] = 1.0f;
    CHECK(creature_step_extra(&w, c, shallow, &s) == 0.0f);
    CHECK(creature_step_extra(&w, c, land, &s) == s.swim_step_cost);
    c->genome.g[GENE_SWIM] = 0.0f;
    CHECK(creature_step_extra(&w, c, shallow, &s) == s.rough_step_cost);
    CHECK(creature_step_extra(&w, c, land, &s) == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* Shallows hold bodies, born or walking; deep water still holds none. */
static void test_shallow_can_be_stood_on(void)
{
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 4));
    w.terrain[world_idx(&w, 1, 1)] = TERRAIN_SHALLOW;
    w.terrain[world_idx(&w, 2, 1)] = TERRAIN_WATER;
    CHECK(pool_spawn(&p, &w, 1, 1) >= 0);
    CHECK(pool_spawn(&p, &w, 2, 1) == -1);
    CHECK(world_walkable(&w, world_idx(&w, 1, 2)));
    CHECK(!world_walkable(&w, world_idx(&w, 2, 1)));
    pool_free(&p);
    world_free(&w);
}

/* What leaves give, for a body with these genes: raising fruit digestion or meat
 * digestion takes from the leaf yield. And back the other way. */
static float leaf_bite_energy(float leaf, float fruit, float meat)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    s.plant_leaf_root = 0; /* about the bite itself: the root rule has its own test */
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 2));
    int i = spawn(&p, &w, 3, 3);
    Creature *c = &p.items[i];
    c->genome.g[GENE_LEAF] = leaf;
    c->genome.g[GENE_FRUIT] = fruit;
    c->genome.g[GENE_MEAT] = meat;
    c->energy = 10.0f;
    /* A bite looks at the cells around; a zeroed plant offers only leaves. */
    int cell = world_idx(&w, 3, 2);
    w.veg[cell] = 1;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    float gained = c->energy - 10.0f;
    pool_free(&p);
    world_free(&w);
    return gained;
}

static void test_digestion_tradeoff(void)
{
    float pure = leaf_bite_energy(1.0f, 0.0f, 0.0f);
    float with_fruit = leaf_bite_energy(1.0f, 1.0f, 0.0f);
    float with_meat = leaf_bite_energy(1.0f, 0.0f, 1.0f);
    CHECK(pure > 0.0f);
    CHECK(with_fruit < pure);
    CHECK(with_meat < pure);
    /* And the floor stands: no gene ever gives less than a body without any. */
    Settings s = instant_mating();
    float floor_gain = s.bite_veg_energy * s.digest_floor;
    CHECK(leaf_bite_energy(0.5f, 1.0f, 1.0f) > floor_gain);
}

/* The principle: every edge costs something elsewhere. Each body here loses
 * somewhere to another, in what standing and stepping cost on that ground. */
static void test_no_creature_best_everywhere(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 4));
    enum { BODIES = 3, REGIONS = 5 };
    const float size[BODIES] = {0.5f, 4.0f, 0.5f};
    const float legs[BODIES] = {0.0f, 1.0f, 0.0f};
    const float swim[BODIES] = {0.0f, 0.0f, 1.0f};
    const int regions[REGIONS] = {REGION_COLD, REGION_HOT_DRY, REGION_TEMPERATE,
                                  REGION_WET, REGION_SHALLOW};
    int ids[BODIES];
    for (int b = 0; b < BODIES; b++) {
        ids[b] = spawn(&p, &w, b, 0);
        Creature *c = &p.items[ids[b]];
        set_body_size(c, &s, size[b]);
        c->genome.g[GENE_LEGS] = legs[b];
        c->genome.g[GENE_SWIM] = swim[b];
    }
    int cell = world_idx(&w, 4, 4);
    bool beaten[BODIES] = {false, false, false};
    for (int k = 0; k < REGIONS; k++) {
        /* The whole world one region, so each body stands on it too. */
        bool shallow = regions[k] == REGION_SHALLOW;
        for (int i = 0; i < w.w * w.h; i++) {
            w.terrain[i] = shallow ? TERRAIN_SHALLOW : TERRAIN_SOIL;
        }
        set_region(&w, &s, regions[k]);
        float price[BODIES];
        for (int b = 0; b < BODIES; b++) {
            const Creature *c = &p.items[ids[b]];
            price[b] = creature_region_cost(&w, c, &s) +
                       creature_step_extra(&w, c, cell, &s);
        }
        for (int b = 0; b < BODIES; b++) {
            for (int o = 0; o < BODIES; o++) {
                beaten[b] = beaten[b] || price[o] < price[b];
            }
        }
    }
    for (int b = 0; b < BODIES; b++) {
        CHECK(beaten[b]);
    }
    pool_free(&p);
    world_free(&w);
}

/* A bite stops at the root: the plant lives on, and offers nothing more until it
 * regrows. Taken away, the same bite would finish the plant. */
static void test_leaf_bite_leaves_the_root(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    s.plant_leaf_root = 1;
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 2));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].energy = 10.0f;
    int cell = world_idx(&w, 3, 2);
    w.veg[cell] = 2;
    w.plant[cell].energy = 5.0f;
    Action bite = {.kind = ACT_BITE, .hold = 1};
    creature_act(&w, &p, i, bite, &s, &r);
    CHECK(w.veg[cell] == 1);
    float fed = p.items[i].energy;
    CHECK(fed > 10.0f);
    /* Only the root left: nothing to eat, and it stays. */
    creature_act(&w, &p, i, bite, &s, &r);
    CHECK(w.veg[cell] == 1);
    CHECK(p.items[i].energy == fed);
    /* With no root kept, the plant is eaten away. */
    s.plant_leaf_root = 0;
    creature_act(&w, &p, i, bite, &s, &r);
    CHECK(w.veg[cell] == 0);
    pool_free(&p);
    world_free(&w);
}

static void test_turns(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3);
    creature_act(&w, &p, i, (Action){.kind = ACT_TURN_LEFT, .hold = 1}, &s, &r);
    CHECK(p.items[i].heading == HEADING_WEST); /* left of north */
    creature_act(&w, &p, i, (Action){.kind = ACT_TURN_RIGHT, .hold = 1}, &s, &r);
    creature_act(&w, &p, i, (Action){.kind = ACT_TURN_RIGHT, .hold = 1}, &s, &r);
    CHECK(p.items[i].heading == HEADING_EAST);
    pool_free(&p);
    world_free(&w);
}

static void test_bite(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    s.plant_leaf_root = 0; /* about the bite itself: the root rule has its own test */
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].energy = 10.0f;
    /* Every plant gives the full bite_veg_energy, whatever its rule;
     * test_vigorous_plants_feed_less covers the food cost. */
    w.veg[world_idx(&w, 3, 2)] = 3; /* ahead, to the north */
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[world_idx(&w, 3, 2)] == 2);
    CHECK(fabsf(p.items[i].energy - (10.0f + s.bite_veg_energy)) < 1e-6f);

    /* A plant beside the creature, not ahead, is eaten just the same. */
    w.veg[world_idx(&w, 3, 2)] = 0;
    w.veg[world_idx(&w, 2, 4)] = 1; /* behind, to the left */
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[world_idx(&w, 2, 4)] == 0);

    /* With nothing to eat around, a bite gains nothing. */
    float before = p.items[i].energy;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(p.items[i].energy == before);
    pool_free(&p);
    world_free(&w);
}

/* Two grown creatures with plenty of energy, side by side at (3, 3) and
 * (4, 3), each with its own random genome. */
/* A grown, fed creature of random genes and size 1, ready to mate. */
static void make_ready(Creature *c, const Settings *s, Rng *r)
{
    genome_random(&c->genome, r, s);
    c->genome.g[GENE_SIZE] = 0.5f; /* size 1 */
    c->genome.g[GENE_SWIM] = 0.0f; /* a land body: its child is born on soil */
    c->age = (uint32_t)s->mate_age;
    c->energy = s->mate_threshold + 10.0f;
}

/* Two ready adults on an 8 x 8 world, a at (3,3) and b at (bx,by). */
static void adult_pair_at(World *w, Pool *p, int *a, int *b, int bx, int by,
                          const Settings *s, Rng *r)
{
    make_world(w, 8, 8);
    CHECK(pool_init(p, 8));
    *a = spawn(p, w, 3, 3);
    *b = spawn(p, w, bx, by);
    make_ready(&p->items[*a], s, r);
    make_ready(&p->items[*b], s, r);
}

/* Two ready adults side by side, a at (3,3) and b at (4,3). */
static void adult_pair(World *w, Pool *p, int *a, int *b, const Settings *s,
                       Rng *r)
{
    adult_pair_at(w, p, a, b, 4, 3, s, r);
}

static void test_mate_needs_both(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 1);
    Action mate = {.kind = ACT_MATE, .hold = 1};

    /* One willing, the other not asked: no child and no energy spent. */
    adult_pair(&w, &p, &a, &b, &s, &r);
    float before = p.items[a].energy;
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(p.count == 2);
    CHECK(p.items[a].energy == before);
    CHECK(p.items[a].mate_wish == s.mate_window);

    /* The second chooses inside the window: one child. Upkeep is what counts
     * the wish down, one tick each. */
    creature_upkeep(&p.items[a], &s);
    CHECK(p.items[a].mate_wish == s.mate_window - 1);
    int child = creature_act(&w, &p, b, mate, &s, &r);
    CHECK(child >= 0);
    CHECK(p.count == 3);
    /* A birth clears both wishes. */
    CHECK(p.items[a].mate_wish == 0 && p.items[b].mate_wish == 0);
    pool_free(&p);
    world_free(&w);

    /* The second chooses after the window closed: nothing. */
    adult_pair(&w, &p, &a, &b, &s, &r);
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    for (int t = 0; t < s.mate_window; t++) {
        creature_upkeep(&p.items[a], &s);
    }
    CHECK(p.items[a].mate_wish == 0);
    CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
    CHECK(p.count == 2);
    pool_free(&p);
    world_free(&w);
}

/* mate_reach: a partner two steps away is found at 2 and not at 1, and on a
 * world narrower than the search a creature never pairs with itself. */
static void test_mate_reach(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    CHECK(s.mate_reach == 2);
    Rng r;
    rng_seed(&r, 1);
    Action mate = {.kind = ACT_MATE, .hold = 1};

    /* Two steps apart on the diagonal: (3,3) and (5,5). */
    for (int reach = 1; reach <= 2; reach++) {
        s.mate_reach = reach;
        adult_pair_at(&w, &p, &a, &b, 5, 5, &s, &r);
        CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
        int child = creature_act(&w, &p, b, mate, &s, &r);
        CHECK(reach == 1 ? child == -1 : child >= 0);
        CHECK(p.count == (reach == 1 ? 2 : 3));
        pool_free(&p);
        world_free(&w);
    }

    /* Alone on a 2 x 2 world at reach 2: two steps in any direction wraps
     * round to where it started, so ring 2 holds the creature itself (on 3 x 3
     * it would not: 1 + 2 wraps to 0, and 1 - 2 to 2). Still no child. */
    s.mate_reach = 2;
    make_world(&w, 2, 2);
    CHECK(pool_init(&p, 8));
    a = spawn(&p, &w, 0, 0);
    make_ready(&p.items[a], &s, &r);
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(p.count == 1);
    pool_free(&p);
    world_free(&w);
}

/* mate_by_kin: of the willing partners in reach, the most related is chosen
 * over a nearer stranger; off, the nearest is. a at (3,3); b, a stranger, beside
 * it at (4,3); c, a's twin, two steps away at (1,1). b and c are three steps
 * apart, beyond each other's reach, so each wishes alone first. The partner is
 * the one whose wish the birth clears. */
static void test_mate_by_kin(void)
{
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    /* Nor the same-species rule (on by default since rules 23): with it, the
     * twin c, drawn as a's animal, is taken first even with mate_by_kin off,
     * whenever the stranger b is drawn as another. */
    s.mate_same_kind = 0;
    CHECK(s.mate_reach == 2);
    Action mate = {.kind = ACT_MATE, .hold = 1};
    for (int on = 0; on <= 1; on++) {
        s.mate_by_kin = on;
        World w;
        Pool p;
        int a, b;
        Rng r;
        rng_seed(&r, 1);
        adult_pair(&w, &p, &a, &b, &s, &r);
        int c = spawn(&p, &w, 1, 1);
        make_ready(&p.items[c], &s, &r);
        p.items[c].genome = p.items[a].genome; /* a struct copy: a twin */
        CHECK(genome_body_likeness(&p.items[a].genome, &p.items[b].genome) >=
              s.mate_barrier);
        CHECK(genome_kinship(&p.items[a].genome, &p.items[b].genome) <
              genome_kinship(&p.items[a].genome, &p.items[c].genome));
        CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
        CHECK(creature_act(&w, &p, c, mate, &s, &r) == -1);
        CHECK(creature_act(&w, &p, a, mate, &s, &r) >= 0);
        int partner = on ? c : b;
        int passed = on ? b : c;
        CHECK(p.items[partner].mate_wish == 0);
        CHECK(p.items[passed].mate_wish == s.mate_window);
        pool_free(&p);
        world_free(&w);
    }
}

/* A lineage from `from` up whose animal, with c's genes, is (same true) or is
 * not (same false) drawn as want. */
static uint32_t lineage_drawn(Creature *c, int want, bool same, uint32_t from)
{
    uint32_t keep = c->lineage;
    uint32_t l = from;
    /* Bounded: a role with one animal has no other to find. */
    for (; l < from + 1000; l++) {
        c->lineage = l;
        if ((creature_kind(c) == want) == same) {
            break;
        }
    }
    c->lineage = keep;
    return l;
}

/* The same-species rule (mate_same_kind, the same-species mating plan): a at
 * (3,3); b, a stranger drawn as another animal, beside it at (4,3); c two
 * steps away at (1,1), drawn as a's animal or, in the last case, a close
 * relative drawn otherwise. All three share a's body genes (so the same role
 * and the body barrier passes); brains stay their own, so b and c are
 * strangers to a by kinship unless made twins. The partner is the one whose
 * wish the birth clears. */
typedef enum { C_SAME_ANIMAL, C_KIN_OTHER_ANIMAL } CKind;

static void same_kind_trio(World *w, Pool *p, int *a, int *b, int *c, CKind ck,
                           Settings *s, Rng *r)
{
    adult_pair(w, p, a, b, s, r);
    *c = spawn(p, w, 1, 1);
    make_ready(&p->items[*c], s, r);
    Creature *ca = &p->items[*a], *cb = &p->items[*b], *cc = &p->items[*c];
    if (ck == C_KIN_OTHER_ANIMAL) {
        cc->genome = ca->genome; /* a twin: kinship 1 */
    }
    for (int i = 0; i < GENE_TRAITS; i++) {
        cb->genome.g[i] = ca->genome.g[i];
        cc->genome.g[i] = ca->genome.g[i];
    }
    /* Grazers on land, a role with three animals, so another family can be
     * another: no meat, wings, sea body, armour, speed, long legs or keen
     * sight (species_role's earlier rules). */
    const int off[] = {GENE_MEAT, GENE_WINGS, GENE_SWIM, GENE_ARMOUR, GENE_SPEED,
                       GENE_LEGS, GENE_SIGHT};
    for (int i = 0; i < (int)(sizeof off / sizeof off[0]); i++) {
        ca->genome.g[off[i]] = cb->genome.g[off[i]] = cc->genome.g[off[i]] = 0.0f;
    }
    CHECK(creature_role(ca) == ROLE_GRAZER);
    int own = creature_kind(ca);
    cb->lineage = lineage_drawn(cb, own, false, 1000);
    cc->lineage = lineage_drawn(cc, own, ck == C_SAME_ANIMAL, 2000);
    CHECK(genome_kinship(&ca->genome, &cb->genome) < s->mate_kin_pass);
    CHECK((genome_kinship(&ca->genome, &cc->genome) >= s->mate_kin_pass) ==
          (ck == C_KIN_OTHER_ANIMAL));
}

static void test_mate_same_kind(void)
{
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f;   /* nor the flyers' brake */
    s.mate_kind_years = 0.0f; /* the whole line from tick 0 */
    Action mate = {.kind = ACT_MATE, .hold = 1};
    World w;
    Pool p;
    int a, b, c;
    Rng r;

    /* Off: the nearest, the stranger b. On: c, the same animal, though
     * farther. */
    for (int on = 0; on <= 1; on++) {
        s.mate_same_kind = on;
        rng_seed(&r, 1);
        same_kind_trio(&w, &p, &a, &b, &c, C_SAME_ANIMAL, &s, &r);
        CHECK(creature_kind(&p.items[a]) == creature_kind(&p.items[c]));
        CHECK(creature_kind(&p.items[a]) != creature_kind(&p.items[b]));
        CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
        CHECK(creature_act(&w, &p, c, mate, &s, &r) == -1);
        CHECK(creature_act(&w, &p, a, mate, &s, &r) >= 0);
        CHECK(p.items[on ? c : b].mate_wish == 0);
        CHECK(p.items[on ? b : c].mate_wish == s.mate_window);
        pool_free(&p);
        world_free(&w);
    }

    /* On, with only the stranger in reach: no child, and both keep their
     * wish. A close relative drawn as another animal passes. */
    s.mate_same_kind = 1;
    rng_seed(&r, 2);
    same_kind_trio(&w, &p, &a, &b, &c, C_KIN_OTHER_ANIMAL, &s, &r);
    CHECK(creature_kind(&p.items[a]) != creature_kind(&p.items[c]));
    p.items[c].age = 0; /* c cannot mate yet: only b is a partner */
    CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(p.count == 3);
    CHECK(p.items[b].mate_wish == s.mate_window);
    /* c grown: it finds a's standing wish, and the relative pairs, though
     * a stranger stands nearer a. */
    p.items[c].age = (uint32_t)s.mate_age;
    CHECK(creature_act(&w, &p, c, mate, &s, &r) >= 0);
    CHECK(p.items[a].mate_wish == 0);
    CHECK(p.items[b].mate_wish == s.mate_window);
    pool_free(&p);
    world_free(&w);

    /* Fading in: at tick 0 a stranger still pairs (chance 1), but a close
     * relative is preferred to it; at the fade's end, no stranger. */
    s.mate_kind_years = 2.0f;
    for (int at_end = 0; at_end <= 1; at_end++) {
        rng_seed(&r, 3);
        same_kind_trio(&w, &p, &a, &b, &c, C_KIN_OTHER_ANIMAL, &s, &r);
        p.now = at_end ? (uint32_t)(2 * s.ticks_per_year) : 0;
        p.items[c].age = 0;
        CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
        int child = creature_act(&w, &p, a, mate, &s, &r);
        CHECK(at_end ? child == -1 : child >= 0);
        pool_free(&p);
        world_free(&w);
        rng_seed(&r, 3);
        same_kind_trio(&w, &p, &a, &b, &c, C_KIN_OTHER_ANIMAL, &s, &r);
        p.now = at_end ? (uint32_t)(2 * s.ticks_per_year) : 0;
        CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
        CHECK(creature_act(&w, &p, c, mate, &s, &r) == -1);
        CHECK(creature_act(&w, &p, a, mate, &s, &r) >= 0);
        CHECK(p.items[c].mate_wish == 0);
        CHECK(p.items[b].mate_wish == s.mate_window);
        pool_free(&p);
        world_free(&w);
    }

    /* Halfway through the fade a stranger pair has its child about half the
     * times it reaches a birth; refused, it parts (the courtship restarts). */
    int born = 0, tries = 400;
    for (int i = 0; i < tries; i++) {
        rng_seed(&r, (uint64_t)(100 + i));
        same_kind_trio(&w, &p, &a, &b, &c, C_KIN_OTHER_ANIMAL, &s, &r);
        p.now = (uint32_t)s.ticks_per_year; /* one year of two */
        p.items[c].age = 0;
        CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
        int child = creature_act(&w, &p, a, mate, &s, &r);
        born += child >= 0;
        if (child < 0) {
            CHECK(p.items[a].court_ticks == 0);
        }
        pool_free(&p);
        world_free(&w);
    }
    CHECK(born > tries * 4 / 10 && born < tries * 6 / 10);
}

/* Parents whose bodies differ too much have no child, and the wish stays with
 * each, since either might yet find someone like itself. */
static void test_barrier_stops_different_parents(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    s.mate_barrier = 0.6f;
    Rng r;
    rng_seed(&r, 1);
    adult_pair(&w, &p, &a, &b, &s, &r);
    for (int i = 0; i < GENE_TRAITS; i++) {
        p.items[a].genome.g[i] = 0.0f;
        p.items[b].genome.g[i] = 1.0f;
    }
    /* Size and energy from the same gene values, so each can still mate. */
    p.items[a].energy = 1000.0f;
    p.items[b].energy = 1000.0f;
    Action mate = {.kind = ACT_MATE, .hold = 1};
    CHECK(genome_body_likeness(&p.items[a].genome, &p.items[b].genome) < s.mate_barrier);
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
    CHECK(p.count == 2);
    CHECK(p.items[a].energy == 1000.0f);
    /* The barrier off: the same two have a child. Its swim gene may come
     * from b (1), a sea body: a deep cell beside them lets it be born. */
    s.mate_barrier = 0.0f;
    w.terrain[world_idx(&w, 3, 2)] = TERRAIN_WATER;
    CHECK(creature_act(&w, &p, a, mate, &s, &r) >= 0);
    pool_free(&p);
    world_free(&w);
}

/* It compares bodies alone: minds as different as can be do not stop a birth. */
static void test_barrier_ignores_weights(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    s.mate_barrier = 0.99f;
    Rng r;
    rng_seed(&r, 1);
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.items[b].genome = p.items[a].genome;
    for (int i = GENE_TRAITS; i < GENOME_LEN; i++) {
        p.items[a].genome.g[i] = -s.weight_limit;
        p.items[b].genome.g[i] = s.weight_limit;
    }
    Action mate = {.kind = ACT_MATE, .hold = 1};
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(creature_act(&w, &p, b, mate, &s, &r) >= 0);
    pool_free(&p);
    world_free(&w);
}

/* Random founders stay able to mate, which is what sets the default. */
static void test_founders_can_mate_at_default(void)
{
    Settings s = instant_mating();
    CHECK(s.mate_barrier > 0.0f); /* on from tick 0, with no later switch */
    Rng r;
    rng_seed(&r, 7);
    int can = 0;
    enum { PAIRS = 2000 };
    for (int i = 0; i < PAIRS; i++) {
        Genome a, b;
        genome_random(&a, &r, &s);
        genome_random(&b, &r, &s);
        can += genome_body_likeness(&a, &b) >= s.mate_barrier;
    }
    CHECK(can * 10 > PAIRS * 9);
}

static void test_mate_costs_both_parents(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 2);
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.items[a].energy = 100.0f;
    p.items[b].energy = 60.0f;
    Action mate = {.kind = ACT_MATE, .hold = 1};
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    int child = creature_act(&w, &p, b, mate, &s, &r);
    CHECK(child >= 0);
    CHECK(near(p.items[a].energy, 100.0f * (1.0f - s.mate_share)));
    CHECK(near(p.items[b].energy, 60.0f * (1.0f - s.mate_share)));
    CHECK(near(p.items[child].energy, 160.0f * s.mate_share));
    CHECK(near(p.items[a].energy + p.items[b].energy + p.items[child].energy,
               160.0f));
    /* The child is on a neighbouring cell of its parents, with no age. */
    CHECK(p.items[child].age == 0);
    int dx = p.items[child].x - 3;
    int dy = p.items[child].y - 3;
    CHECK(dx >= -1 && dx <= 2 && dy >= -1 && dy <= 1);
    pool_free(&p);
    world_free(&w);
}

static void test_mate_needs_adults(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 3);
    Action mate = {.kind = ACT_MATE, .hold = 1};

    /* Too young. */
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.items[a].age = (uint32_t)s.mate_age - 1;
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(p.items[a].mate_wish == 0);
    pool_free(&p);
    world_free(&w);

    /* Too little energy for its size: a bigger body needs more. */
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.items[a].genome.g[GENE_SIZE] = 1.0f; /* size 1.5 */
    p.items[a].energy = s.mate_threshold * 1.25f;
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(p.items[a].mate_wish == 0);
    pool_free(&p);
    world_free(&w);

    /* A partner that has wished but has since spent its energy is no use. */
    adult_pair(&w, &p, &a, &b, &s, &r);
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    p.items[a].energy = 1.0f;
    CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
    CHECK(p.count == 2);
    pool_free(&p);
    world_free(&w);
}

static void test_child_surname_from_a_parent(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    s.mate_barrier = 0.0f; /* the pairs here are random, and must all have a child */
    s.mate_mother_body = 0; /* the rule before rules 25: by colour, from either */
    Rng r;
    rng_seed(&r, 4);
    int from_a = 0;
    int from_b = 0;
    int neither = 0;
    Action mate = {.kind = ACT_MATE, .hold = 1};
    for (int k = 0; k < 100; k++) {
        adult_pair(&w, &p, &a, &b, &s, &r);
        p.items[a].level = 2.0f;
        p.items[b].level = 3.0f;
        creature_start_family(&p.items[a]);
        creature_start_family(&p.items[b]);
        creature_act(&w, &p, a, mate, &s, &r);
        int child = creature_act(&w, &p, b, mate, &s, &r);
        CHECK(child >= 0);
        CHECK(near(p.items[child].level, 2.5f)); /* the mean of its parents */
        uint32_t name = p.items[child].lineage;
        if (name == p.items[a].lineage) {
            from_a++;
        } else if (name == p.items[b].lineage) {
            from_b++;
        } else {
            neither++;
        }
        pool_free(&p);
        world_free(&w);
    }
    CHECK(neither == 0);
    CHECK(from_a > 0 && from_b > 0);
}

/* Water everywhere except the two parents' own cells. */
static void drown_around_pair(World *w)
{
    for (int i = 0; i < w->w * w->h; i++) {
        w->terrain[i] = TERRAIN_WATER;
    }
    w->terrain[world_idx(w, 3, 3)] = TERRAIN_SOIL;
    w->terrain[world_idx(w, 4, 3)] = TERRAIN_SOIL;
}

static void test_mate_no_room(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 5);
    adult_pair(&w, &p, &a, &b, &s, &r);
    drown_around_pair(&w);
    float before_a = p.items[a].energy;
    float before_b = p.items[b].energy;
    Action mate = {.kind = ACT_MATE, .hold = 1};
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
    CHECK(p.count == 2);
    CHECK(p.items[a].energy == before_a && p.items[b].energy == before_b);
    CHECK(p.births_refused == 0); /* no room is not a full pool */

    /* Room only beside the partner: the child goes there. */
    w.terrain[world_idx(&w, 5, 3)] = TERRAIN_SOIL;
    int child = creature_act(&w, &p, a, mate, &s, &r);
    CHECK(child >= 0);
    CHECK(child >= 0 && p.items[child].x == 5 && p.items[child].y == 3);
    pool_free(&p);
    world_free(&w);
}

static void test_pool_full_counts_refused(void)
{
    World w;
    Pool p;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 6);
    make_world(&w, 8, 8);
    CHECK(pool_init(&p, 2));
    int a = spawn(&p, &w, 3, 3);
    int b = spawn(&p, &w, 4, 3);
    for (int k = 0; k < 2; k++) {
        p.items[k].age = (uint32_t)s.mate_age;
        p.items[k].energy = 100.0f;
    }
    Action mate = {.kind = ACT_MATE, .hold = 1};
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(p.births_refused == 0);
    CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
    CHECK(p.births_refused == 1);
    CHECK(p.count == 2);
    CHECK(p.items[a].energy == 100.0f && p.items[b].energy == 100.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_senses_ready_and_alike(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 7);
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.items[a].heading = HEADING_EAST; /* looking straight at b */
    /* Sight 1, so no view reaches round this small map's wrap to b. */
    p.items[a].genome.g[GENE_SIGHT] = 0.0f;
    p.items[b].mate_wish = 3;
    Senses in;
    creature_sense(&w, &p, a, &s, &in);
    /* Each detail comes scaled by how clearly the creature is seen. */
    const float *ahead = &in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES];
    float seen = ahead[VIEW_SEEN];
    CHECK(seen > 0.0f);
    CHECK(ahead[VIEW_READY] == seen);
    CHECK(ahead[VIEW_ALIKE] ==
          seen * genome_body_likeness(&p.items[a].genome, &p.items[b].genome));
    /* Not wishing: not ready, however alike. */
    p.items[b].mate_wish = 0;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(ahead[VIEW_READY] == 0.0f);
    /* No creature in that view: both 0. */
    const float *left = &in.v[SENSE_VIEWS + VIEW_LEFT * VIEW_VALUES];
    CHECK(left[VIEW_READY] == 0.0f && left[VIEW_ALIKE] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* In season a fed adult is willing with no choice made: whatever it does, it
 * wishes, and two such neighbours have a child. */
static void test_season_drives_fed_adults(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 8);
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.in_season = true;
    Action rest = {.kind = ACT_REST, .hold = 1};
    CHECK(creature_act(&w, &p, a, rest, &s, &r) == -1);
    CHECK(p.items[a].mate_wish == s.mate_window);
    int child = creature_act(&w, &p, b, rest, &s, &r);
    CHECK(child >= 0);
    CHECK(p.count == 3);
    pool_free(&p);
    world_free(&w);

    /* The season does not excuse being young or hungry. */
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.in_season = true;
    p.items[a].age = (uint32_t)s.mate_age - 1;
    p.items[b].energy = s.mate_threshold / 2.0f;
    CHECK(creature_act(&w, &p, a, rest, &s, &r) == -1);
    CHECK(creature_act(&w, &p, b, rest, &s, &r) == -1);
    CHECK(p.items[a].mate_wish == 0 && p.items[b].mate_wish == 0);
    CHECK(p.count == 2);
    pool_free(&p);
    world_free(&w);
}

/* A willing creature still does what its brain said: a season must not stop
 * anyone eating or walking towards a mate. */
static void test_season_leaves_the_action(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 9);
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.in_season = true;
    p.items[b].energy = 1.0f; /* the neighbour is no partner */
    /* Nor a stranger to turn on: the territorial drive would take the tick. Its
     * territory gene is 0.99, and b's random colour used to spare b; a new action
     * re-rolled every brain, the genome grew, and b's colour came out different. */
    p.items[a].genome.g[GENE_TERRITORY] = 0.0f;
    p.items[a].heading = HEADING_NORTH;
    p.items[a].move_points = 1.0f;
    CHECK(creature_act(&w, &p, a, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r) == -1);
    CHECK(p.items[a].y == 2);
    CHECK(p.items[a].mate_wish == s.mate_window);
    pool_free(&p);
    world_free(&w);
}

/* Out of season nothing is automatic: resting never starts a wish, and a child
 * still needs both to choose. */
static void test_out_of_season_needs_a_choice(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 10);
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.in_season = false;
    Action rest = {.kind = ACT_REST, .hold = 1};
    Action mate = {.kind = ACT_MATE, .hold = 1};
    CHECK(creature_act(&w, &p, a, rest, &s, &r) == -1);
    CHECK(creature_act(&w, &p, b, rest, &s, &r) == -1);
    CHECK(p.items[a].mate_wish == 0 && p.items[b].mate_wish == 0);
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(creature_act(&w, &p, b, mate, &s, &r) >= 0);
    pool_free(&p);
    world_free(&w);
}

static void test_senses_season(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 11);
    adult_pair(&w, &p, &a, &b, &s, &r);
    Senses in;
    p.in_season = false;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(in.v[SENSE_SEASON] == 0.0f);
    p.in_season = true;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(in.v[SENSE_SEASON] == 1.0f);
    /* The time of year, as a point going round a circle: the middle of winter
     * is 7/8 of the way round, where sin is -0.707 and cos 0.707, each moved
     * from -1..1 into 0..1. */
    p.in_season = false;
    p.season = SEASON_WINTER;
    p.year_phase = 0.875f;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(in.v[SENSE_SEASON] == 0.0f);
    CHECK(fabsf(in.v[SENSE_YEAR_SIN] - 0.1464f) < 0.001f);
    CHECK(fabsf(in.v[SENSE_YEAR_COS] - 0.8536f) < 0.001f);
    /* The start of spring: sin 0, cos 1. */
    p.year_phase = 0.0f;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(fabsf(in.v[SENSE_YEAR_SIN] - 0.5f) < 0.001f);
    CHECK(fabsf(in.v[SENSE_YEAR_COS] - 1.0f) < 0.001f);
    pool_free(&p);
    world_free(&w);
}

static void test_senses_day(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 11);
    adult_pair(&w, &p, &a, &b, &s, &r);
    Senses in;
    /* A quarter of the way through the day: sin 1, cos 0, moved into 0..1. */
    p.day_phase = 0.25f;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(fabsf(in.v[SENSE_DAY_SIN] - 1.0f) < 0.001f);
    CHECK(fabsf(in.v[SENSE_DAY_COS] - 0.5f) < 0.001f);
    pool_free(&p);
    world_free(&w);
}

static void test_vision_in_the_dark(void)
{
    Settings s = instant_mating();
    Creature c = {0};
    /* No night eyes: as far as the light lets it see. */
    CHECK(creature_vision(&c, 0.0f, &s) == 0.0f);
    CHECK(creature_vision(&c, 1.0f, &s) == 1.0f);
    /* Full night eyes: 0.8 at midnight, 0.6 at noon from the glare. */
    c.genome.g[GENE_NIGHT_EYES] = 1.0f;
    CHECK(fabsf(creature_vision(&c, 0.0f, &s) - 0.8f) < 1e-6f);
    CHECK(fabsf(creature_vision(&c, 1.0f, &s) - 0.6f) < 1e-6f);
    /* They cost upkeep. */
    Creature plain = {0};
    CHECK(creature_upkeep_cost(&c, &s) > creature_upkeep_cost(&plain, &s));
}

static void test_dark_view_sees_beside(void)
{
    /* At midnight with no night eyes, sight falls to its floor of 1 cell: a
     * creature beside is still seen, and one three cells off, past 2.5 sights,
     * is not. */
    World w;
    make_world(&w, 12, 12);
    Pool p;
    CHECK(pool_init(&p, 4));
    Settings s = instant_mating();
    int a = spawn(&p, &w, 5, 5);
    p.items[a].genome.g[GENE_SIGHT] = 1.0f;
    p.items[a].heading = HEADING_EAST;
    int b = spawn(&p, &w, 6, 5);
    Senses in;
    p.light = 0.0f;
    CHECK(creature_view_sight(&p.items[a], p.light, &s) == 1.0f);
    creature_sense(&w, &p, a, &s, &in);
    CHECK(fabsf(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] - view_clarity(1.0f, 1.0f)) < 1e-6f);
    pool_kill(&p, &w, b, &s, DEATH_HUNGER);
    spawn(&p, &w, 8, 5);
    creature_sense(&w, &p, a, &s, &in);
    CHECK(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] == 0.0f);
    p.light = 1.0f; /* by day it is seen */
    creature_sense(&w, &p, a, &s, &in);
    CHECK(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] > 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* A looker at (5, 5) facing east, and a stranger with a random genome two
 * cells ahead, in a pool whose date is 100. */
static void view_scene(World *w, Pool *p, int *looker, int *seen, Rng *r,
                        const Settings *s)
{
    make_world(w, 16, 16);
    CHECK(pool_init(p, 16));
    *looker = spawn(p, w, 5, 5);
    p->items[*looker].genome.g[GENE_SIGHT] = 1.0f;
    p->items[*looker].heading = HEADING_EAST;
    genome_random(&p->items[*looker].genome, r, s);
    p->items[*looker].genome.g[GENE_SIGHT] = 1.0f;
    *seen = spawn(p, w, 7, 5);
    genome_random(&p->items[*seen].genome, r, s);
    p->items[*seen].health = creature_max_health(&p->items[*seen], s);
    p->now = 100;
}

/* One detail of the creature seen ahead, divided by how clearly it is seen:
 * the detail as it would read were it seen perfectly clearly. x / x is exactly
 * 1 for any float x that is not 0, infinite or NaN, so a full detail reads 1. */
static float ahead_value(const World *w, const Pool *p, int looker, int which,
                         const Settings *s)
{
    Senses in;
    creature_sense(w, p, looker, s, &in);
    const float *ahead = &in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES];
    CHECK(ahead[VIEW_SEEN] > 0.0f);
    return ahead[which] / ahead[VIEW_SEEN];
}

static void test_view_sees_a_fight(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 5);
    World w;
    Pool p;
    int a, b;
    view_scene(&w, &p, &a, &b, &r, &s);
    CHECK(ahead_value(&w, &p, a, VIEW_FIGHTING, &s) == 0.0f);
    p.items[b].recent_hits[0] = (Hit){99, 97}; /* 3 ticks ago */
    p.items[b].hits_taken = 1;
    CHECK(ahead_value(&w, &p, a, VIEW_FIGHTING, &s) == 1.0f);
    p.items[b].recent_hits[0].tick = 80; /* 20 ago, with gang_window 10 */
    CHECK(ahead_value(&w, &p, a, VIEW_FIGHTING, &s) == 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_view_alone_and_hurt(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 6);
    World w;
    Pool p;
    int a, b;
    view_scene(&w, &p, &a, &b, &r, &s);
    CHECK(ahead_value(&w, &p, a, VIEW_ALONE, &s) == 1.0f); /* a stray */
    /* Four relatives around it, copies of its genome: half its cells. */
    int around[4][2] = {{7, 4}, {7, 6}, {8, 4}, {8, 6}};
    for (int k = 0; k < 4; k++) {
        int kin = spawn(&p, &w, around[k][0], around[k][1]);
        p.items[kin].genome = p.items[b].genome;
    }
    CHECK(fabsf(ahead_value(&w, &p, a, VIEW_ALONE, &s) - 0.5f) < 1e-6f);
    CHECK(ahead_value(&w, &p, a, VIEW_HURT, &s) == 0.0f);
    p.items[b].health = 0.25f * creature_max_health(&p.items[b], &s);
    CHECK(fabsf(ahead_value(&w, &p, a, VIEW_HURT, &s) - 0.75f) < 1e-5f);
    pool_free(&p);
    world_free(&w);
}

static void test_kin_hit_sense(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 7);
    World w;
    Pool p;
    int a, b;
    view_scene(&w, &p, &a, &b, &r, &s);
    Senses in;
    /* A relative three cells off, just hit. */
    int kin = spawn(&p, &w, 5, 8);
    p.items[kin].genome = p.items[a].genome;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(in.v[SENSE_KIN_HIT] == 0.0f);
    p.items[kin].recent_hits[0] = (Hit){99, 99};
    p.items[kin].hits_taken = 1;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(in.v[SENSE_KIN_HIT] == 1.0f);
    /* A stranger being hit is not felt. */
    p.items[kin].hits_taken = 0;
    p.items[b].recent_hits[0] = (Hit){99, 99};
    p.items[b].hits_taken = 1;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(in.v[SENSE_KIN_HIT] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_blind_mask_zeroes(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 8);
    World w;
    Pool p;
    int a, b;
    view_scene(&w, &p, &a, &b, &r, &s);
    p.items[b].recent_hits[0] = (Hit){99, 99};
    p.items[b].hits_taken = 1;
    p.day_phase = 0.25f;
    Senses open, shut;
    creature_sense(&w, &p, a, &s, &open);
    s.blind_senses = BLIND_FIGHTING;
    creature_sense(&w, &p, a, &s, &shut);
    int ahead = SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES;
    CHECK(open.v[ahead + VIEW_FIGHTING] > 0.0f && shut.v[ahead + VIEW_FIGHTING] == 0.0f);
    /* Nothing else moved. */
    int differ = 0;
    for (int i = 0; i < SENSE_COUNT; i++) {
        differ += open.v[i] != shut.v[i];
    }
    CHECK(differ == 1);
    s.blind_senses = BLIND_DAY | BLIND_ALONE;
    creature_sense(&w, &p, a, &s, &shut);
    CHECK(shut.v[SENSE_DAY_SIN] == 0.0f && shut.v[SENSE_DAY_COS] == 0.0f);
    CHECK(open.v[ahead + VIEW_ALONE] > 0.0f && shut.v[ahead + VIEW_ALONE] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* A hearer at (5, 5) facing north with a genome of its own, in a pool whose
 * calls are listed in callers. */
static void call_scene(World *w, Pool *p, int *hearer, Rng *r, const Settings *s,
                       Caller *callers)
{
    make_world(w, 24, 24);
    CHECK(pool_init(p, 16));
    *hearer = spawn(p, w, 5, 5);
    genome_random(&p->items[*hearer].genome, r, s);
    p->items[*hearer].heading = HEADING_NORTH;
    p->callers = callers;
    p->n_callers = 0;
}

/* A creature at (x, y) calling, listed among the pool's calls. relative: a copy
 * of the hearer's genome; otherwise a random one. */
static int add_caller(World *w, Pool *p, int x, int y, int hearer, bool relative,
                      Rng *r, const Settings *s, Caller *callers)
{
    int idx = spawn(p, w, x, y);
    if (relative) {
        p->items[idx].genome = p->items[hearer].genome;
    } else {
        genome_random(&p->items[idx].genome, r, s);
    }
    p->items[idx].calling = 1;
    callers[p->n_callers] = (Caller){.idx = idx, .id = p->items[idx].id, .x = x, .y = y};
    p->n_callers++;
    return idx;
}

static void test_hears_kin_call(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 21);
    World w;
    Pool p;
    Caller callers[16];
    int h;
    call_scene(&w, &p, &h, &r, &s, callers);
    Senses in;
    creature_sense(&w, &p, h, &s, &in);
    CHECK(in.v[SENSE_CALL_KIN] == 0.0f && in.v[SENSE_CALL_STRANGER] == 0.0f);
    /* A relative 3 cells to the east, the hearer's right when facing north:
     * loudness 1 - (3 - 1) / 6. */
    add_caller(&w, &p, 8, 5, h, true, &r, &s, callers);
    creature_sense(&w, &p, h, &s, &in);
    CHECK(fabsf(in.v[SENSE_CALL_KIN] - (1.0f - 2.0f / 6.0f)) < 1e-6f);
    CHECK(in.v[SENSE_CALL_KIN_SIDE] == 1.0f);
    CHECK(in.v[SENSE_CALL_STRANGER] == 0.0f);
    /* Facing south, the same call comes from the left. */
    p.items[h].heading = HEADING_SOUTH;
    creature_sense(&w, &p, h, &s, &in);
    CHECK(in.v[SENSE_CALL_KIN_SIDE] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_stranger_call_and_reach(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 22);
    World w;
    Pool p;
    Caller callers[16];
    int h;
    call_scene(&w, &p, &h, &r, &s, callers);
    Senses in;
    add_caller(&w, &p, 5, 3, h, false, &r, &s, callers); /* 2 cells north */
    creature_sense(&w, &p, h, &s, &in);
    CHECK(in.v[SENSE_CALL_KIN] == 0.0f);
    CHECK(fabsf(in.v[SENSE_CALL_STRANGER] - (1.0f - 1.0f / 6.0f)) < 1e-6f);
    /* Seven cells away is out of reach; so is the far side of a wrapping map
     * only when it really is far: (5, 22) is 7 cells north across the edge. */
    p.n_callers = 0;
    add_caller(&w, &p, 12, 5, h, false, &r, &s, callers);
    add_caller(&w, &p, 5, 22, h, false, &r, &s, callers);
    creature_sense(&w, &p, h, &s, &in);
    CHECK(in.v[SENSE_CALL_STRANGER] == 0.0f);
    add_caller(&w, &p, 5, 23, h, false, &r, &s, callers); /* 6 across the edge */
    creature_sense(&w, &p, h, &s, &in);
    CHECK(fabsf(in.v[SENSE_CALL_STRANGER] - (1.0f - 5.0f / 6.0f)) < 1e-5f);
    /* Asleep, it hears nothing; blinded, nothing either. */
    s.blind_senses = BLIND_HEARING;
    creature_sense(&w, &p, h, &s, &in);
    CHECK(in.v[SENSE_CALL_STRANGER] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_dead_caller_not_heard(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 23);
    World w;
    Pool p;
    Caller callers[16];
    int h;
    call_scene(&w, &p, &h, &r, &s, callers);
    int caller = add_caller(&w, &p, 6, 5, h, true, &r, &s, callers);
    /* The caller dies and a newborn takes its slot before the call is heard. */
    pool_kill(&p, &w, caller, &s, DEATH_HUNGER);
    int newborn = spawn(&p, &w, 6, 5);
    CHECK(newborn == caller);
    p.items[newborn].genome = p.items[h].genome;
    Senses in;
    creature_sense(&w, &p, h, &s, &in);
    CHECK(in.v[SENSE_CALL_KIN] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* What is one step ahead, in the way the creature faces: the sense a creature
 * needs in order to stop walking into a wall. */
static void test_senses_blocked(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 2));
    int i = spawn(&p, &w, 3, 3);
    Senses in;
    int ahead = world_idx(&w, 3, 2); /* heading north */

    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_BLOCKED] == 0.0f);

    w.terrain[ahead] = TERRAIN_WATER;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_BLOCKED] == 1.0f);
    w.terrain[ahead] = TERRAIN_ROCK;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_BLOCKED] == 1.0f);

    /* Turned away from it, the way is clear. */
    p.items[i].heading = HEADING_EAST;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_BLOCKED] == 0.0f);
    p.items[i].heading = HEADING_NORTH;

    /* A neighbour in the way counts too. */
    w.terrain[ahead] = TERRAIN_SOIL;
    int other = spawn(&p, &w, 3, 2);
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_BLOCKED] == 1.0f);
    pool_kill(&p, &w, other, &s, DEATH_WOUNDS);
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_BLOCKED] == 0.0f);

    /* Across the world's edge, as walking does. */
    pool_free(&p);
    CHECK(pool_init(&p, 1));
    world_free(&w);
    make_world(&w, 8, 8);
    i = spawn(&p, &w, 3, 0);
    w.terrain[world_idx(&w, 3, 7)] = TERRAIN_WATER;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_BLOCKED] == 1.0f);
    pool_free(&p);
    world_free(&w);
}

/* A creature that eats well remembers the food's cell and the tick; a meal
 * smaller than meal_place_share of what mating needs is not worth it. */
static void test_good_meal_remembered(void)
{
    World w;
    make_world(&w, 16, 16);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 1));
    Rng r;
    rng_seed(&r, 3);
    int i = spawn(&p, &w, 5, 5);
    Creature *c = &p.items[i];
    c->energy = 1.0f;
    p.now = 40;
    int cell = world_idx(&w, 5, 4);
    w.veg[cell] = VEG_MAX;
    w.plant[cell].energy = 5.0f;
    CHECK(c->meal_known == 0);
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(c->energy > 1.0f);
    CHECK(c->meal_known == 1 && c->meal_x == 5 && c->meal_y == 4 && c->meal_at == 40);
    /* The same meal, made not worth remembering. */
    s.meal_place_share = 1000.0f;
    p.now = 50;
    w.veg[cell] = VEG_MAX;
    float before = c->energy;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(c->energy > before);
    CHECK(c->meal_at == 40); /* still the first */
    pool_free(&p);
    world_free(&w);
}

/* The five place senses of a creature at (30, 30) facing north, with a full
 * memory gene, whose good meal was at (30 + dx, 30 + dy) on tick 100, read
 * age ticks later. */
static void place_senses(int dx, int dy, uint32_t age, const Settings *s,
                         float out[5])
{
    World w;
    make_world(&w, 64, 64);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 30, 30);
    Creature *c = &p.items[i];
    c->genome.g[GENE_PLACE_MEMORY] = 1.0f;
    c->meal_known = 1;
    /* The coordinates are stored wrapped, as a meal's cell always is. */
    c->meal_x = (30 + dx + 64) % 64;
    c->meal_y = (30 + dy + 64) % 64;
    c->meal_at = 100;
    p.now = 100 + age;
    Senses in;
    creature_sense(&w, &p, i, s, &in);
    for (int k = 0; k < 5; k++) {
        out[k] = in.v[SENSE_PLACE_LEFT + k];
    }
    pool_free(&p);
    world_free(&w);
}

static void test_place_sense_sides(void)
{
    Settings s = instant_mating();
    CHECK(SENSE_PLACE_AHEAD == SENSE_PLACE_LEFT + 1);
    CHECK(SENSE_PLACE_RIGHT == SENSE_PLACE_LEFT + 2);
    CHECK(SENSE_PLACE_NEAR == SENSE_PLACE_LEFT + 3);
    CHECK(SENSE_PLACE_FRESH == SENSE_PLACE_LEFT + 4);
    float v[5];
    place_senses(0, -5, 0, &s, v); /* straight ahead (north) */
    CHECK(v[0] == 0.0f && v[1] == 1.0f && v[2] == 0.0f);
    CHECK(near(v[3], 1.0f - 5.0f / 32.0f) && v[4] == 1.0f);
    place_senses(5, -2, 0, &s, v); /* ahead, but more to the right */
    CHECK(v[0] == 0.0f && v[1] == 0.0f && v[2] == 1.0f);
    place_senses(-5, 1, 0, &s, v); /* behind, to the left */
    CHECK(v[0] == 1.0f && v[1] == 0.0f && v[2] == 0.0f);
    place_senses(3, -3, 0, &s, v); /* a diagonal ahead counts as ahead */
    CHECK(v[1] == 1.0f);
    place_senses(0, 5, 0, &s, v); /* straight behind: no side, but known */
    CHECK(v[0] == 0.0f && v[1] == 0.0f && v[2] == 0.0f && v[4] == 1.0f);
    place_senses(40, 0, 0, &s, v); /* far: 24 cells the short way round */
    CHECK(v[0] == 1.0f && near(v[3], 1.0f - 24.0f / 32.0f));
    place_senses(0, -50, 0, &s, v); /* past 32 cells, NEAR stops at 0 */
    CHECK(v[3] >= 0.0f);
}

static void test_place_on_it_and_fading(void)
{
    Settings s = instant_mating();
    float v[5];
    place_senses(0, 0, 0, &s, v); /* standing on it: nothing */
    for (int k = 0; k < 5; k++) {
        CHECK(v[k] == 0.0f);
    }
    int span = (int)s.place_memory_max; /* the full gene */
    place_senses(0, -5, (uint32_t)span / 2, &s, v);
    CHECK(near(v[1], 0.5f) && near(v[4], 0.5f));
    place_senses(0, -5, (uint32_t)span, &s, v); /* faded */
    for (int k = 0; k < 5; k++) {
        CHECK(v[k] == 0.0f);
    }
    /* Blinded, nothing either. */
    s.blind_senses = BLIND_PLACE;
    place_senses(0, -5, 0, &s, v);
    for (int k = 0; k < 5; k++) {
        CHECK(v[k] == 0.0f);
    }
}

static void test_place_span_and_price(void)
{
    Settings s = instant_mating();
    Creature c = {0};
    CHECK(creature_place_span(&c, &s) == 0);
    float none = creature_upkeep_cost(&c, &s);
    c.genome.g[GENE_PLACE_MEMORY] = 0.5f;
    CHECK(creature_place_span(&c, &s) == s.place_memory_max / 2);
    CHECK(near(creature_upkeep_cost(&c, &s) - none, 0.5f * s.place_memory_upkeep));
    /* A gene of 0 remembers nothing, so a known place reads nothing. */
    World w;
    make_world(&w, 16, 16);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 8, 8);
    p.items[i].meal_known = 1;
    p.items[i].meal_x = 8;
    p.items[i].meal_y = 3;
    p.items[i].meal_at = 0;
    p.now = 0;
    Senses in;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_PLACE_FRESH] == 0.0f && in.v[SENSE_PLACE_AHEAD] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* The kinship cache gives exactly genome_kinship, either way round, and
 * clearing the pool forgets it (ids then start again and name others). */
static void test_kinship_cache(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 12);
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 4));
    CHECK(pool_cache_kinship(&p));
    int a = spawn(&p, &w, 1, 1);
    int b = spawn(&p, &w, 2, 1);
    genome_random(&p.items[a].genome, &r, &s);
    genome_random(&p.items[b].genome, &r, &s);
    float want = genome_kinship(&p.items[a].genome, &p.items[b].genome);
    CHECK(pool_kinship(&p, &p.items[a], &p.items[b]) == want);
    CHECK(pool_kinship(&p, &p.items[b], &p.items[a]) == want); /* remembered */
    pool_clear(&p);
    world_free(&w);
    make_world(&w, 8, 8);
    a = spawn(&p, &w, 1, 1); /* the same ids as before, other creatures */
    b = spawn(&p, &w, 2, 1);
    p.items[b].genome = p.items[a].genome;
    CHECK(pool_kinship(&p, &p.items[a], &p.items[b]) == 1.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_view_clarity_falls_smoothly(void)
{
    /* Falls at every step, with no jump bigger than the one before it near
     * the start: no edge anywhere. */
    float sight = 6.0f;
    float last = view_clarity(0.0f, sight);
    CHECK(last == 1.0f);
    for (int k = 1; k < 150; k++) {
        float d = 0.1f * (float)k; /* 0.1 .. 14.9 cells */
        float c = view_clarity(d, sight);
        CHECK(c < last); /* still falling: above 0 up to 2.5 sights */
        CHECK(last - c < 0.05f); /* small steps only */
        last = c;
    }
    CHECK(view_clarity(15.0f, sight) == 0.0f); /* exactly 0 at 2.5 sights */
    CHECK(view_clarity(40.0f, sight) == 0.0f);
    float at_sight = view_clarity(6.0f, sight);
    CHECK(at_sight > 0.4f && at_sight < 0.45f); /* about 0.42 at one sight */
}

/* A looker at (16, 16) facing north, sight 6, on a 32 x 32 world of soil. */
static int view_looker(World *w, Pool *p)
{
    make_world(w, 32, 32);
    CHECK(pool_init(p, 4));
    int i = spawn(p, w, 16, 16); /* heading north */
    p->items[i].genome.g[GENE_SIGHT] = 1.0f;
    return i;
}

/* The plant value of the view ahead. */
static float plant_ahead(const World *w, const Pool *p, int i, const Settings *s)
{
    Senses in;
    creature_sense(w, p, i, s, &in);
    return in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_PLANT];
}

static void test_view_plant_nearer_is_stronger(void)
{
    World w;
    Pool p;
    Settings s = instant_mating();
    int i = view_looker(&w, &p);
    CHECK(plant_ahead(&w, &p, i, &s) == 0.0f); /* nothing to see */
    /* A leaf plant with a step above its root, ever nearer: ever stronger, so
     * a brain has a slope to climb. */
    float last = 0.0f;
    for (int d = 14; d >= 1; d--) {
        int cell = world_idx(&w, 16, 16 - d);
        w.veg[cell] = 2;
        float now = plant_ahead(&w, &p, i, &s);
        CHECK(now > last);
        last = now;
        w.veg[cell] = 0;
    }
    /* Seen to the side as well, not only straight ahead: four cells up and two
     * to the right, between where the old rays looked. */
    w.veg[world_idx(&w, 18, 12)] = 2;
    CHECK(plant_ahead(&w, &p, i, &s) > 0.0f);
    w.veg[world_idx(&w, 18, 12)] = 0;
    /* Past 2.5 sights (15 cells): nothing. */
    w.veg[world_idx(&w, 16, 1)] = 2;
    CHECK(plant_ahead(&w, &p, i, &s) == 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_view_many_far_like_one_near(void)
{
    World w;
    Pool p;
    Settings s = instant_mating();
    int i = view_looker(&w, &p);
    w.veg[world_idx(&w, 16, 14)] = 2; /* one plant two cells ahead */
    float one_near = plant_ahead(&w, &p, i, &s);
    w.veg[world_idx(&w, 16, 14)] = 0;
    /* A row of plants across the view, nine cells out. */
    for (int x = 10; x <= 22; x++) {
        w.veg[world_idx(&w, x, 7)] = 2;
    }
    float many_far = plant_ahead(&w, &p, i, &s);
    CHECK(many_far > 0.5f * one_near && many_far < 2.0f * one_near);
    pool_free(&p);
    world_free(&w);
}

static void test_view_rock_and_creatures_hide(void)
{
    World w;
    Pool p;
    Settings s = instant_mating();
    int i = view_looker(&w, &p);
    w.veg[world_idx(&w, 16, 12)] = 2; /* four cells ahead */
    float open = plant_ahead(&w, &p, i, &s);
    CHECK(open > 0.0f);
    /* Water in front hides nothing. */
    w.terrain[world_idx(&w, 16, 15)] = TERRAIN_WATER;
    CHECK(plant_ahead(&w, &p, i, &s) == open);
    /* A wall of rock across the view, one cell ahead: nothing behind it. */
    for (int x = 13; x <= 19; x++) {
        w.terrain[world_idx(&w, x, 15)] = TERRAIN_ROCK;
    }
    CHECK(plant_ahead(&w, &p, i, &s) == 0.0f);
    for (int x = 13; x <= 19; x++) {
        w.terrain[world_idx(&w, x, 15)] = TERRAIN_SOIL;
    }
    /* A row of creatures there instead hides it too, and is seen. */
    for (int x = 15; x <= 17; x++) {
        spawn(&p, &w, x, 15);
    }
    Senses in;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_PLANT] == 0.0f);
    CHECK(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] > 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_view_wraps_at_edge(void)
{
    /* Near the top edge, a plant across it, at the bottom of the map, is seen
     * three cells ahead as if the map went on. */
    World w;
    make_world(&w, 16, 16);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 8, 1); /* heading north */
    p.items[i].genome.g[GENE_SIGHT] = 1.0f;
    w.veg[world_idx(&w, 8, 14)] = 2; /* y = 1 - 3, wrapped */
    float across = plant_ahead(&w, &p, i, &s);
    w.veg[world_idx(&w, 8, 14)] = 0;
    pool_free(&p);
    world_free(&w);
    World w2;
    Pool p2;
    int j = view_looker(&w2, &p2);
    w2.veg[world_idx(&w2, 16, 13)] = 2; /* three cells ahead, no edge */
    CHECK(across > 0.0f && across == plant_ahead(&w2, &p2, j, &s));
    pool_free(&p2);
    world_free(&w2);

    /* Alone on a map smaller than its view, it never sees itself round the
     * wrap, in any view. */
    World tiny;
    make_world(&tiny, 4, 4);
    Pool alone;
    CHECK(pool_init(&alone, 1));
    int k = spawn(&alone, &tiny, 1, 1);
    alone.items[k].genome.g[GENE_SIGHT] = 1.0f;
    Senses in;
    creature_sense(&tiny, &alone, k, &s, &in);
    for (int view = 0; view < VIEW_COUNT; view++) {
        CHECK(in.v[SENSE_VIEWS + view * VIEW_VALUES + VIEW_SEEN] == 0.0f);
    }
    pool_free(&alone);
    world_free(&tiny);
}

static void test_reach_food_sense(void)
{
    World w;
    Pool p;
    Settings s = instant_mating();
    int i = view_looker(&w, &p);
    Senses in;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_REACH_FOOD] == 0.0f);
    /* Behind it, out of every view, but within a bite. */
    w.veg[world_idx(&w, 17, 17)] = 2;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_REACH_FOOD] == 1.0f);
    /* Two cells off is out of reach. */
    w.veg[world_idx(&w, 17, 17)] = 0;
    w.veg[world_idx(&w, 18, 18)] = 2;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_REACH_FOOD] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* The plant view sees only food a bite could take now: not a leaf plant grazed
 * to its root or standing bare for autumn and winter, not a fruit tree without
 * a whole fruit. A fruit tree bearing one is food in any season. */
static void test_plant_view_sees_only_food(void)
{
    World w;
    make_world(&w, 32, 32);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 16, 16); /* heading north */
    p.items[i].genome.g[GENE_SIGHT] = 1.0f;
    Senses in;
    const float *ahead = &in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES];
    int cell = world_idx(&w, 16, 13);

    /* A leaf plant: food above its root, nothing at it. */
    w.veg[cell] = (uint8_t)(s.plant_leaf_root + 1);
    p.season = SEASON_SPRING;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(ahead[VIEW_PLANT] > 0.0f);
    w.veg[cell] = (uint8_t)s.plant_leaf_root;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(ahead[VIEW_PLANT] == 0.0f);

    /* Bare in autumn and winter, however dense. */
    w.veg[cell] = VEG_MAX;
    p.season = SEASON_AUTUMN;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(ahead[VIEW_PLANT] == 0.0f);
    p.season = SEASON_WINTER;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(ahead[VIEW_PLANT] == 0.0f);

    /* A fruit tree: no leaves to eat, so food only with a whole fruit. */
    w.plant[cell].fruit_share = 1.0f;
    w.plant[cell].fruit = 0.9f;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(ahead[VIEW_PLANT] == 0.0f);
    w.plant[cell].fruit = 1.0f;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(ahead[VIEW_PLANT] > 0.0f); /* winter does not strip a fruit tree */
    pool_free(&p);
    world_free(&w);
}

/* How recently it ate: 1 just after a meal, falling evenly to 0 over
 * fed_fade_ticks of upkeep with no meal, and back to 1 with the next. A body
 * sense, so a sleeper feels it too. */
static void test_senses_how_recently_fed(void)
{
    World w;
    make_world(&w, 16, 16);
    Settings s = instant_mating();
    s.fed_fade_ticks = 10;
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 8, 8);
    Creature *c = &p.items[i];
    c->energy = 1000.0f; /* never starving here */
    Senses in;

    CHECK(c->since_meal == 0); /* born as if just fed */
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_FED] == 1.0f);
    for (int t = 0; t < 5; t++) {
        CHECK(creature_upkeep(c, &s));
    }
    CHECK(c->since_meal == 5);
    creature_sense(&w, &p, i, &s, &in);
    CHECK(near(in.v[SENSE_FED], 0.5f));
    for (int t = 0; t < 20; t++) {
        CHECK(creature_upkeep(c, &s));
    }
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_FED] == 0.0f); /* not below 0 */

    /* Asleep: still felt. */
    c->current = (Action){.kind = ACT_SLEEP, .hold = 50};
    c->hold_left = 50;
    c->since_meal = 5;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(near(in.v[SENSE_FED], 0.5f));

    /* A meal sets it back; nothing eaten does not. */
    creature_ate(c, 0.0f, 1.0f);
    CHECK(c->since_meal == 5);
    creature_ate(c, 2.0f, 1.0f);
    CHECK(c->since_meal == 0);

    /* It stops at the top of its type instead of wrapping round to 0. */
    c->since_meal = UINT16_MAX;
    CHECK(creature_upkeep(c, &s));
    CHECK(c->since_meal == UINT16_MAX);
    pool_free(&p);
    world_free(&w);
}

/* A bite that finds nothing costs energy; one that finds food does not. */
static void test_empty_bite_costs(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    s.bite_empty_cost = 0.25f;
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].energy = 10.0f;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(near(p.items[i].energy, 9.75f));

    w.veg[world_idx(&w, 3, 2)] = 3;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(near(p.items[i].energy, 9.75f + s.bite_veg_energy));

    /* Off is off. */
    w.veg[world_idx(&w, 3, 2)] = 0;
    s.bite_empty_cost = 0.0f;
    float before = p.items[i].energy;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(near(p.items[i].energy, before));
    pool_free(&p);
    world_free(&w);
}

static void test_plant_eater_cap(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    /* Plant-eaters told by their genes; test_cap_by_level covers the
     * count by food-chain level. */
    s.cap_by_level = 0;
    Rng r;
    rng_seed(&r, 1);
    adult_pair(&w, &p, &a, &b, &s, &r);
    for (int k = 0; k < 2; k++) {
        p.items[k].genome.g[GENE_LEAF] = 1.0f;
        p.items[k].genome.g[GENE_MEAT] = 0.0f;
        p.items[k].energy = 100.0f;
    }
    pool_count_plant_eaters(&p, &s);
    CHECK(p.plant_eaters == 2);
    Action mate = {.kind = ACT_MATE, .hold = 1};

    /* Two alive and a cap of 2: no birth. */
    s.max_plant_eaters = 2;
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
    CHECK(p.count == 2);

    /* A cap of 3: one birth, which the count follows at once. */
    s.max_plant_eaters = 3;
    CHECK(creature_act(&w, &p, a, mate, &s, &r) >= 0);
    CHECK(p.plant_eaters == 3);

    /* 0 means no cap. */
    s.max_plant_eaters = 0;
    p.items[a].energy = 100.0f;
    p.items[b].energy = 100.0f;
    creature_act(&w, &p, b, mate, &s, &r);
    CHECK(creature_act(&w, &p, a, mate, &s, &r) >= 0);
    pool_free(&p);
    world_free(&w);
}

/* Asks a for a child of a crowded pair: a and b side by side with two more
 * creatures near a, so a has 3 neighbours within crowd_radius 2, 2 past the
 * first crowd_free. True when a child was born. b asks first, as a partner
 * must already wish to mate. */
static bool crowded_pair_has_child(const Settings *s, Rng *r)
{
    World w;
    Pool p;
    int a, b;
    adult_pair(&w, &p, &a, &b, s, r);
    /* The same body, so the pair is always alike enough to mate (mate_barrier):
     * this test is about crowding, and two random bodies may not be. */
    for (int g = 0; g < GENE_TRAITS; g++) {
        p.items[b].genome.g[g] = p.items[a].genome.g[g];
    }
    spawn(&p, &w, 2, 2);
    spawn(&p, &w, 2, 4);
    CHECK(creature_crowd(&w, &p.items[a], s->crowd_radius) == 3);
    Action mate = {.kind = ACT_MATE, .hold = 1};
    creature_act(&w, &p, b, mate, s, r);
    bool born = creature_act(&w, &p, a, mate, s, r) >= 0;
    pool_free(&p);
    world_free(&w);
    return born;
}

static void test_births_that_answer_crowding(void)
{
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* the plants' rule has its own test below */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    CHECK(s.crowd_radius == 2 && s.crowd_free == 1);
    CHECK(near(s.mate_threshold, 30.0f)); /* each parent holds 40 */
    Rng r;
    rng_seed(&r, 1);
    CHECK(s.birth_room == 0 && s.birth_crowd_price == 0.0f &&
          s.birth_capacity == 0);
    CHECK(crowded_pair_has_child(&s, &r)); /* all three off */

    /* Room: 3 neighbours is too many for a limit of 2, enough for 3. */
    s.birth_room = 2;
    CHECK(!crowded_pair_has_child(&s, &r));
    s.birth_room = 3;
    CHECK(crowded_pair_has_child(&s, &r));
    s.birth_room = 0;

    /* Price: 2 neighbours past the free one. At 0.5 a child needs 30 * 2 = 60,
     * more than 40; at 0.1 it needs 30 * 1.2 = 36. */
    s.birth_crowd_price = 0.5f;
    CHECK(!crowded_pair_has_child(&s, &r));
    s.birth_crowd_price = 0.1f;
    CHECK(crowded_pair_has_child(&s, &r));
    s.birth_crowd_price = 0.0f;

    /* Capacity: 4 alive at a capacity of 4 is full; at 4,000,000 the chance of
     * a refusal is one in a million. */
    s.birth_capacity = 4;
    CHECK(!crowded_pair_has_child(&s, &r));
    s.birth_capacity = 4000000;
    CHECK(crowded_pair_has_child(&s, &r));
    s.birth_capacity = 0;
}

/* The plants' capacity: birth_per_plant times the plants counted this tick. */
static void test_plants_set_the_capacity(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    CHECK(s.birth_per_plant == 0.4f); /* on by default since 2026-11-07 */
    Rng r;
    rng_seed(&r, 1);
    Action mate = {.kind = ACT_MATE, .hold = 1};
    s.birth_per_plant = 1.0f;

    /* No plants: no room, whoever asks. */
    adult_pair(&w, &p, &a, &b, &s, &r);
    CHECK(p.plants == 0);
    creature_act(&w, &p, b, mate, &s, &r);
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    /* Two alive and two plants at one each: full. */
    p.plants = 2;
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    /* Two million plants: a refusal is one in a million. */
    p.plants = 2000000;
    CHECK(creature_act(&w, &p, a, mate, &s, &r) >= 0);
    pool_free(&p);
    world_free(&w);
}

static void test_fruit_tree_has_no_leaves_to_eat(void)
{
    /* A leaf plant feeds a bite in full. A fruit tree with no ripe fruit gives
     * nothing, and a bite with both in reach takes the one that feeds. */
    World w;
    make_world(&w, 7, 7);
    Settings s = plant_eater_settings();
    s.bite_empty_cost = 0.0f;
    s.plant_leaf_root = 0; /* about the bite itself: the root rule has its own test */
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3);
    int ahead = world_idx(&w, 3, 2);

    p.items[i].energy = 10.0f;
    w.veg[ahead] = 1;
    w.plant[ahead].fruit_share = 0.5f; /* exactly on the line is still leaves */
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(fabsf(p.items[i].energy - (10.0f + s.bite_veg_energy)) < 1e-5f);

    p.items[i].energy = 10.0f;
    w.veg[ahead] = 1;
    w.plant[ahead].fruit_share = 1.0f;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(p.items[i].energy == 10.0f);
    CHECK(w.veg[ahead] == 1);

    int behind = world_idx(&w, 3, 4);
    w.veg[behind] = 1;
    w.plant[behind].fruit_share = 0.0f;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[behind] == 0 && w.veg[ahead] == 1);
    pool_free(&p);
    world_free(&w);
}

/* Autumn and winter strip a leaf plant: a bite finds nothing on it however
 * dense it stands, while a fruit tree's hanging fruit can still be eaten. */
static void test_bare_leaves_cannot_be_bitten(void)
{
    World w;
    make_world(&w, 7, 7);
    Settings s = plant_eater_settings();
    s.plant_leaf_root = 0;
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].energy = 10.0f;
    int ahead = world_idx(&w, 3, 2);
    w.veg[ahead] = 4;
    w.plant[ahead].fruit_share = 0.0f;
    w.plant[ahead].energy = 5.0f;
    p.season = SEASON_SUMMER;
    CHECK(creature_bite_choice(&w, &p, i, &s).kind == BITE_PLANT);
    p.season = SEASON_AUTUMN;
    CHECK(creature_bite_choice(&w, &p, i, &s).kind == BITE_NOTHING);
    p.season = SEASON_WINTER;
    CHECK(creature_bite_choice(&w, &p, i, &s).kind == BITE_NOTHING);
    /* And biting anyway takes nothing from it. */
    Rng r;
    rng_seed(&r, 1);
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[ahead] == 4 && w.plant[ahead].energy == 5.0f);

    w.plant[ahead].fruit_share = 1.0f;
    w.plant[ahead].fruit = 2.0f;
    BiteChoice fruit = creature_bite_choice(&w, &p, i, &s);
    CHECK(fruit.kind == BITE_PLANT && fruit.fruit);
    pool_free(&p);
    world_free(&w);
}

/* Leaves: the bite takes the plant's body and hurts what it has stored. */
static void test_leaf_bite_harms_plant(void)
{
    World w;
    make_world(&w, 7, 7);
    Settings s = plant_eater_settings();
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3);
    int ahead = world_idx(&w, 3, 2);
    w.veg[ahead] = 3;
    w.plant[ahead].energy = 5.0f;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[ahead] == 2);
    CHECK(fabsf(w.plant[ahead].energy - (5.0f - s.plant_leaf_harm)) < 1e-5f);
    /* It never goes below nothing. */
    w.plant[ahead].energy = 0.01f;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.plant[ahead].energy == 0.0f);
    /* No seed comes along with leaves. */
    CHECK(p.items[i].gut_ticks == 0);
    pool_free(&p);
    world_free(&w);
}

/* Fruit: gives its food, leaves the plant whole, and the eater carries a seed. */
static void test_fruit_bite_carries_seed(void)
{
    World w;
    make_world(&w, 7, 7);
    Settings s = plant_eater_settings();
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].genome.g[GENE_FRUIT] = 1.0f;
    p.items[i].genome.g[GENE_LEAF] = 0.0f; /* so the trade-off takes nothing */
    p.items[i].energy = 10.0f;
    int ahead = world_idx(&w, 3, 2);
    w.veg[ahead] = 2;
    w.plant[ahead] = (Plant){.energy = 5.0f, .fruit = 1.5f, .fruit_share = 1.0f,
                             .water_need = 0.25f, .temp_pref = 0.75f,
                             .gut_time = 0.5f};
    s.plant_mutation = 0.0f;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(fabsf(p.items[i].energy - (10.0f + s.bite_fruit_energy)) < 1e-5f);
    CHECK(w.veg[ahead] == 2);
    CHECK(w.plant[ahead].energy == 5.0f);
    CHECK(fabsf(w.plant[ahead].fruit - 0.5f) < 1e-5f);
    CHECK(p.items[i].gut_ticks == plant_gut_ticks(&w.plant[ahead], &s));
    CHECK(p.items[i].gut_seed.temp_pref == 0.75f);
    /* Half a fruit is not a meal, and a plant offering only fruit has no leaves
     * to eat: the bite finds nothing. */
    float before = p.items[i].energy;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(p.items[i].energy <= before);
    CHECK(fabsf(w.plant[ahead].fruit - 0.5f) < 1e-5f);
    pool_free(&p);
    world_free(&w);
}

/* A second fruit does not replace the seed being carried. */
static void test_gut_keeps_first_seed(void)
{
    World w;
    make_world(&w, 7, 7);
    Settings s = plant_eater_settings();
    s.plant_mutation = 0.0f;
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].genome.g[GENE_FRUIT] = 1.0f;
    int ahead = world_idx(&w, 3, 2);
    w.veg[ahead] = 1;
    w.plant[ahead] = (Plant){.fruit = 5.0f, .fruit_share = 1.0f, .temp_pref = 0.25f};
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    w.plant[ahead].temp_pref = 0.75f;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(p.items[i].gut_seed.temp_pref == 0.25f);
    pool_free(&p);
    world_free(&w);
}

/* The seed drops wherever the animal has got to, and sprouts with far more
 * energy than one falling beside its parent. */
static void test_dung_seed_sprouts_far_away_with_a_start(void)
{
    World w;
    make_world(&w, 40, 40);
    Settings s = plant_eater_settings();
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3);
    /* As if it had eaten far away: only the genes and the timer matter. */
    p.items[i].gut_seed = (Plant){.temp_pref = 0.75f, .water_need = 0.25f};
    p.items[i].gut_ticks = 2;
    int here = world_idx(&w, 3, 3);
    creature_act(&w, &p, i, (Action){.kind = ACT_REST, .hold = 1}, &s, &r);
    CHECK(w.veg[here] == 0);
    creature_act(&w, &p, i, (Action){.kind = ACT_REST, .hold = 1}, &s, &r);
    CHECK(w.veg[here] == 1);
    CHECK(w.plant[here].energy == s.plant_dung_start);
    CHECK(s.plant_dung_start > s.plant_seed_start);
    CHECK(w.plant[here].temp_pref == 0.75f);
    CHECK(p.items[i].gut_ticks == 0);
    /* Landing on a plant already there, a seed is lost and changes nothing. */
    w.plant[here].temp_pref = 0.5f;
    p.items[i].gut_seed.temp_pref = 0.1f;
    p.items[i].gut_ticks = 1;
    creature_act(&w, &p, i, (Action){.kind = ACT_REST, .hold = 1}, &s, &r);
    CHECK(w.plant[here].temp_pref == 0.5f);
    CHECK(p.items[i].gut_ticks == 0);
    pool_free(&p);
    world_free(&w);
}

static void test_gut_seed_lost_on_death(void)
{
    World w;
    make_world(&w, 7, 7);
    Settings s = plant_eater_settings();
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].gut_seed = (Plant){.temp_pref = 0.75f};
    p.items[i].gut_ticks = 5;
    pool_kill(&p, &w, i, &s, DEATH_HUNGER);
    int planted = 0;
    for (int c = 0; c < 49; c++) {
        planted += w.veg[c] > 0;
    }
    CHECK(planted == 0);
    /* The slot's next owner carries nothing. */
    int j = spawn(&p, &w, 3, 3);
    CHECK(p.items[j].gut_ticks == 0);
    CHECK(p.items[j].gut_seed.temp_pref == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* A hunter is judged against the plant food it digests better. */
static void test_hunter_compares_larger_plant_gene(void)
{
    Creature c = {0};
    c.genome.g[GENE_MEAT] = 0.5f;
    c.genome.g[GENE_LEAF] = 0.2f;
    c.genome.g[GENE_FRUIT] = 0.3f;
    CHECK(creature_is_hunter(&c));
    c.genome.g[GENE_FRUIT] = 0.7f;
    CHECK(!creature_is_hunter(&c));
}

static void test_cap_by_level(void)
{
    /* Two creatures that live on plants (level 2), one with hunter
     * genes. By genes only one counts as a plant-eater; by level both
     * do. A third with plant genes that has eaten meat (level 3) counts
     * by genes but not by level. */
    World w;
    make_world(&w, 12, 12);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 8));
    int grazer = spawn(&p, &w, 1, 1);
    int grazing_hunter = spawn(&p, &w, 5, 5);
    int meat_grazer = spawn(&p, &w, 9, 9);
    make_hunter(&p.items[grazing_hunter]);
    p.items[grazer].level = 2.0f;
    p.items[grazing_hunter].level = 2.0f;
    p.items[meat_grazer].level = 3.0f;

    s.cap_by_level = 0;
    pool_count_plant_eaters(&p, &s);
    CHECK(p.plant_eaters == 2); /* grazer and meat_grazer */
    CHECK(creature_counts_as_plant_eater(&p.items[meat_grazer], &s));
    CHECK(!creature_counts_as_plant_eater(&p.items[grazing_hunter], &s));

    s.cap_by_level = 1;
    pool_count_plant_eaters(&p, &s);
    CHECK(p.plant_eaters == 2); /* grazer and grazing_hunter */
    CHECK(!creature_counts_as_plant_eater(&p.items[meat_grazer], &s));
    CHECK(creature_counts_as_plant_eater(&p.items[grazing_hunter], &s));

    pool_free(&p);
    world_free(&w);
}

static void test_sense(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 3); /* heading north */
    p.items[i].energy = s.mate_threshold / 2.0f;
    p.items[i].age = (uint32_t)s.sense_age_half;
    w.veg[world_idx(&w, 3, 2)] = VEG_MAX; /* ahead */
    w.veg[world_idx(&w, 2, 3)] = 2;       /* left: west */
    w.veg[world_idx(&w, 4, 3)] = 0;       /* right: east */
    Senses in;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(fabsf(in.v[SENSE_ENERGY] - 0.5f) < 1e-6f);
    CHECK(fabsf(in.v[SENSE_AGE] - 0.5f) < 1e-6f);
    /* Food ahead and to the left, both a cell away; none to the right. */
    CHECK(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_PLANT] > 0.0f);
    CHECK(in.v[SENSE_VIEWS + VIEW_LEFT * VIEW_VALUES + VIEW_PLANT] > 0.0f);
    CHECK(in.v[SENSE_VIEWS + VIEW_RIGHT * VIEW_VALUES + VIEW_PLANT] == 0.0f);
    CHECK(in.v[SENSE_REACH_FOOD] == 1.0f);
    CHECK(in.v[SENSE_SIZE] == 0.5f); /* the gene spawn set */
    CHECK(in.v[SENSE_DIET] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* A Sim using the scripted brain, with no creatures and no floor, whose
 * world is then turned into bare soil everywhere: whatever happens in the
 * test comes from the creatures it places itself. */
static void make_sim(Sim *sim, Settings *set)
{
    *set = instant_mating();
    snprintf(set->brain_name, sizeof(set->brain_name), "script");
    set->start_share = 0.0f;
    set->founders_per_sea_cell = 0.0f;
    set->min_creatures = 0;
    set->veg_start_chance = 0.0f;
    CHECK(sim_init(sim, set, 7, 16, 16));
    for (int i = 0; i < 16 * 16; i++) {
        sim->world.terrain[i] = TERRAIN_SOIL;
        sim->world.veg[i] = 0;
    }
}

/* A tree on the cell, alive, a leaf tree unless fruit is true. */
static void plant_tree(World *w, int x, int y, float size, bool fruit)
{
    int cell = world_idx(w, x, y);
    w->veg[cell] = 1;
    w->plant[cell] = (Plant){.fruit_share = fruit ? 1.0f : 0.0f, .size = size};
}

static void test_shade_is_near_a_big_leaf_tree(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 2));
    Creature *c = &p.items[spawn(&p, &w, 3, 3)];
    CHECK(!creature_in_shade(&w, c, &s)); /* no tree at all */

    plant_tree(&w, 4, 3, s.tree_shade_size, false); /* beside it */
    CHECK(creature_in_shade(&w, c, &s));
    w.veg[world_idx(&w, 4, 3)] = 0; /* gone: the Plant left behind casts none */
    CHECK(!creature_in_shade(&w, c, &s));

    plant_tree(&w, 2, 2, s.tree_shade_size, false); /* the corner counts too */
    CHECK(creature_in_shade(&w, c, &s));
    w.veg[world_idx(&w, 2, 2)] = 0;

    plant_tree(&w, 5, 3, s.tree_shade_size, false); /* two cells away */
    CHECK(!creature_in_shade(&w, c, &s));

    plant_tree(&w, 4, 4, s.tree_shade_size, true); /* a fruit tree */
    CHECK(!creature_in_shade(&w, c, &s));
    plant_tree(&w, 4, 4, s.tree_shade_size - 0.1f, false); /* a small one */
    CHECK(!creature_in_shade(&w, c, &s));

    /* The world wraps: a tree across the edge shades a creature on the edge. */
    Creature *edge = &p.items[spawn(&p, &w, 0, 0)];
    plant_tree(&w, 7, 7, s.tree_shade_size, false);
    CHECK(creature_in_shade(&w, edge, &s));
    pool_free(&p);
    world_free(&w);
}

/* summer_heat_upkeep, once per tick, only in summer and only out of shade, the
 * same for a small body and a big one. */
static void test_heat_only_in_summer_sun(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 2));
    Creature *c = &p.items[spawn(&p, &w, 3, 3)];
    float sizes[2] = {1.0f, 8.0f};
    for (int k = 0; k < 2; k++) {
        set_body_size(c, &s, sizes[k]);
        w.veg[world_idx(&w, 4, 3)] = 0;
        CHECK(creature_heat_cost(&w, c, &s, SEASON_SUMMER) == s.summer_heat_upkeep);
        CHECK(creature_heat_cost(&w, c, &s, SEASON_SPRING) == 0.0f);
        CHECK(creature_heat_cost(&w, c, &s, SEASON_AUTUMN) == 0.0f);
        CHECK(creature_heat_cost(&w, c, &s, SEASON_WINTER) == 0.0f);
        plant_tree(&w, 4, 3, s.tree_shade_size, false);
        CHECK(creature_heat_cost(&w, c, &s, SEASON_SUMMER) == 0.0f);
    }
    CHECK(s.summer_heat_upkeep > 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_level(void)
{
    Creature c = {.level = LEVEL_START};
    creature_ate(&c, 10.0f, 1.0f);
    CHECK(near(c.level, 2.0f));
    creature_ate(&c, 10.0f, 2.0f);
    CHECK(near(c.level, 2.5f));
    creature_ate(&c, 20.0f, 2.5f);
    CHECK(near(c.level, 3.0f));
    CHECK(near(c.eaten, 40.0f));
    creature_ate(&c, 0.0f, 9.0f); /* nothing eaten: nothing changes */
    CHECK(near(c.level, 3.0f));
}

static void test_bite_carrion(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    s.bite_meat_energy = 8.0f;
    s.digest_floor = 0.0f; /* the pure curves; the floor is tested below */
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 2));
    int i = spawn(&p, &w, 3, 3); /* heading north: (3, 2) is ahead */
    p.items[i].genome.g[GENE_MEAT] = 1.0f; /* meat efficiency 1 */
    p.items[i].genome.g[GENE_LEAF] = 0.0f;
    p.items[i].energy = 10.0f;
    int ahead = world_idx(&w, 3, 2);
    carrion_add(&w, ahead, 5.0f, 2.0f);
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(near(p.items[i].energy, 15.0f));
    CHECK(w.carrion[ahead] == 0.0f);
    CHECK(near(p.items[i].level, 3.0f)); /* 1 + level of the meal */

    carrion_add(&w, ahead, 20.0f, 2.0f);
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(near(p.items[i].energy, 23.0f)); /* at most one bite of 8 */
    CHECK(near(w.carrion[ahead], 12.0f));

    /* Both carrion and plants ahead: a plant-eater eats the plants. */
    p.items[i].genome.g[GENE_MEAT] = 0.0f;
    p.items[i].genome.g[GENE_LEAF] = 1.0f;
    w.veg[ahead] = 2;
    float carrion_before = w.carrion[ahead];
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[ahead] == 1);
    CHECK(w.carrion[ahead] == carrion_before);
    /* A meat-eater, the carrion. */
    p.items[i].genome.g[GENE_MEAT] = 1.0f;
    p.items[i].genome.g[GENE_LEAF] = 0.0f;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[ahead] == 1);
    CHECK(w.carrion[ahead] < carrion_before);
    w.veg[ahead] = 0;

    /* A pure plant-eater gets nothing from meat, and its level stays. */
    p.items[i].genome.g[GENE_MEAT] = 0.0f;
    p.items[i].genome.g[GENE_LEAF] = 1.0f;
    float before = p.items[i].energy;
    float level_before = p.items[i].level;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(near(p.items[i].energy, before));
    CHECK(p.items[i].level == level_before);

    /* With a floor of 0.25, the same plant-eater gets a quarter of what
     * it takes, and its level moves towards the carrion's. */
    s.digest_floor = 0.25f;
    carrion_add(&w, ahead, 20.0f, 4.0f); /* a full bite of 8 */
    before = p.items[i].energy;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(near(p.items[i].energy, before + 0.25f * 8.0f));
    CHECK(p.items[i].level != level_before);
    pool_free(&p);
    world_free(&w);
}

static void test_attack_chance(void)
{
    CHECK(near(attack_chance(1.0f, 1.0f, 3.0f), 0.5f));
    CHECK(near(attack_chance(2.0f, 1.0f, 3.0f), 0.8889f));
    CHECK(near(attack_chance(1.0f, 2.0f, 3.0f), 0.1111f));
}

static void test_attacks_hit_half_the_time(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    uncapped_fights(&s); /* about the odds and a whole hit (rules 14) */
    Rng r;
    rng_seed(&r, 7);
    Pool p;
    CHECK(pool_init(&p, 2));
    int a = spawn(&p, &w, 3, 3);
    int t = spawn(&p, &w, 3, 2); /* right ahead, the same size */
    p.items[a].energy = 1e6f;
    p.items[t].energy = 50.0f;
    s.family_peace = 2.0f; /* this is about the odds: identical genomes */
    s.colour_peace = 0.0f;
    /* The hit ring would otherwise change nothing, as a sole attacker is never
     * one of the others; the health is reset by hand each time. */
    int hits = 0, misses_checked = 0;
    for (int k = 0; k < 10000; k++) {
        p.items[t].health = 1000.0f;
        float attacker_before = p.items[a].energy;
        creature_act(&w, &p, a, (Action){.kind = ACT_ATTACK, .hold = 1}, &s, &r);
        if (p.items[t].health < 1000.0f) {
            hits++;
            CHECK(near(p.items[t].health, 1000.0f - s.bite_damage * 1.0f));
        } else if (misses_checked < 10) {
            /* A miss still costs the attacker; the target is untouched. */
            CHECK(p.items[t].health == 1000.0f);
            misses_checked++;
        }
        CHECK(p.items[t].energy == 50.0f);
        /* Every attack costs the same, hit or miss. The tolerance is
         * relative: at a million, a float's steps are 0.0625 apart. */
        CHECK(fabsf(attacker_before - p.items[a].energy - s.attack_cost) <
              0.1f);
    }
    CHECK(hits >= 4800 && hits <= 5200);
    CHECK(misses_checked == 10);
    pool_free(&p);
    world_free(&w);
}

/* Sets a creature's network weights apart from an all-zero one's, so the two are
 * not close relatives and an attack between them strikes. */
static void make_stranger(Creature *c)
{
    for (int i = GENE_TRAITS; i < GENOME_LEN; i++) {
        c->genome.g[i] = 1.0f;
    }
    c->genome.g[GENE_HUE] = 0.5f; /* and far from an all-zero colour */
}

/* Two creatures side by side, the first heading north with the second
 * ahead of it, on an 8 by 8 world of bare soil. */
static void two_neighbours(World *w, Pool *p, int *a, int *t)
{
    make_world(w, 8, 8);
    CHECK(pool_init(p, 2));
    *a = spawn(p, w, 3, 3);
    *t = spawn(p, w, 3, 2);
    p->items[*a].energy = 100.0f;
    p->items[*t].energy = 100.0f;
    make_stranger(&p->items[*t]);
}

static void test_food_under_a_creature(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 3);
    World w;
    Pool p;
    int a, t;
    two_neighbours(&w, &p, &a, &t);
    w.veg[world_idx(&w, 3, 2)] = 3; /* under t: covered */
    creature_act(&w, &p, a, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[world_idx(&w, 3, 2)] == 3);
    CHECK(p.items[a].energy == 100.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_slow_creature(void)
{
    World w;
    make_world(&w, 8, 8);
    Settings s = instant_mating();
    s.speed_min = 0.25f;
    Rng r;
    rng_seed(&r, 1);
    Pool p;
    CHECK(pool_init(&p, 1));
    int i = spawn(&p, &w, 3, 7);
    p.items[i].genome.g[GENE_SPEED] = 0.0f; /* speed 0.25 */
    p.items[i].energy = 100.0f;
    int moves = 0, y = p.items[i].y;
    for (int t = 0; t < 8; t++) {
        creature_act(&w, &p, i, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
        if (p.items[i].y != y) {
            moves++;
            y = p.items[i].y;
        }
    }
    CHECK(moves == 2); /* once in four ticks */
    pool_free(&p);
    world_free(&w);
}

static void test_view_sees_creature(void)
{
    World w;
    make_world(&w, 12, 12);
    Settings s = instant_mating();
    s.sight_max = 4;
    Pool p;
    CHECK(pool_init(&p, 2));
    int i = spawn(&p, &w, 5, 8);
    p.items[i].genome.g[GENE_SIGHT] = 1.0f; /* sight 4 */
    int j = spawn(&p, &w, 5, 6); /* two cells ahead (north) */
    p.items[j].genome.g[GENE_HUE] = 0.3f; /* not identical to the viewer */
    Senses in;
    creature_sense(&w, &p, i, &s, &in);
    const float *ahead = &in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES];
    float seen = view_clarity(2.0f, 4.0f);
    CHECK(near(ahead[VIEW_SEEN], seen));
    CHECK(near(ahead[VIEW_RELSIZE], 0.5f * seen));
    CHECK(near(ahead[VIEW_KIN],
               seen * genome_kinship(&p.items[i].genome, &p.items[j].genome)));
    CHECK(ahead[VIEW_HUNTER] == 0.0f); /* a plant-eater */
    make_hunter(&p.items[j]);
    creature_sense(&w, &p, i, &s, &in);
    CHECK(near(ahead[VIEW_HUNTER], seen)); /* a hunter, as clearly as it is seen */
    /* Nothing to the sides. */
    CHECK(in.v[SENSE_VIEWS + VIEW_LEFT * VIEW_VALUES + VIEW_SEEN] == 0.0f);
    /* Carrion three cells to the left (west). After its scent has
     * spread for a while, the left view smells more than the right. */
    carrion_add(&w, world_idx(&w, 2, 8), 40.0f, 2.0f);
    for (int t = 0; t < 30; t++) {
        scent_step(&w, &s);
    }
    creature_sense(&w, &p, i, &s, &in);
    float left = in.v[SENSE_VIEWS + VIEW_LEFT * VIEW_VALUES + VIEW_CARRION];
    float right = in.v[SENSE_VIEWS + VIEW_RIGHT * VIEW_VALUES + VIEW_CARRION];
    CHECK(left > 0.0f && left < 1.0f);
    CHECK(left > right);
    pool_free(&p);
    world_free(&w);
}

static void test_view_limits(void)
{
    World w;
    make_world(&w, 16, 16);
    Settings s = instant_mating();
    s.sight_max = 4;
    Pool p;
    CHECK(pool_init(&p, 3));
    int i = spawn(&p, &w, 5, 10);
    p.items[i].genome.g[GENE_SIGHT] = 1.0f; /* sight 4 */
    int far = spawn(&p, &w, 5, 0); /* ten cells ahead: 2.5 sights, unseen */
    Senses in;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] == 0.0f);
    pool_kill(&p, &w, far, &s, DEATH_HUNGER);
    spawn(&p, &w, 5, 1); /* nine: faintly seen */
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] > 0.0f);

    /* Rock right ahead of the viewer, and a creature two cells ahead: the
     * lines that would reach it pass through the rock or beside the creature. */
    spawn(&p, &w, 5, 8);
    w.terrain[world_idx(&w, 5, 9)] = TERRAIN_ROCK;
    creature_sense(&w, &p, i, &s, &in);
    CHECK(in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_starved_creature_dies(void)
{
    Sim sim;
    Settings set;
    make_sim(&sim, &set);
    int i = spawn(&sim.pool, &sim.world, 4, 4);
    sim.pool.items[i].energy = set.upkeep_base / 2.0f;
    /* Out of energy on this tick, and with less health than a tick of it takes. */
    sim.pool.items[i].health = set.starve_damage / 2.0f;
    sim_step(&sim);
    CHECK(!sim.pool.items[i].alive);
    CHECK(sim.pool.count == 0);
    CHECK(sim.world.occupant[world_idx(&sim.world, 4, 4)] == -1);
    CHECK(brain_script_deaths(&sim.brain) == 1);
    /* The body is left as carrion, at the creature's level. No energy was
     * left, so only the body counts. */
    int cell = world_idx(&sim.world, 4, 4);
    CHECK(near(sim.world.carrion[cell], set.body_energy * 1.0f));
    CHECK(near(sim.world.carrion_level[cell], LEVEL_START));
    sim_free(&sim);
}

static void test_killed_creature_leaves_carrion(void)
{
    Sim sim;
    Settings set;
    make_sim(&sim, &set);
    sim.set.attack_steepness = 50.0f; /* the bigger one always hits */
    sim.set.family_peace = 2.0f; /* identical but for size */
    sim.set.colour_peace = 0.0f;
    int a = spawn(&sim.pool, &sim.world, 4, 6);
    int t = spawn(&sim.pool, &sim.world, 4, 5); /* ahead of a */
    sim.pool.items[a].genome.g[GENE_SIZE] = 1.0f; /* size 1.5 */
    sim.pool.items[t].genome.g[GENE_SIZE] = 0.0f; /* size 0.5 */
    sim.pool.items[a].energy = 100.0f;
    sim.pool.items[a].health = 100.0f;
    sim.pool.items[t].energy = 3.0f; /* its food is there for whoever eats it */
    sim.pool.items[t].health = 1.0f; /* one hit is enough */
    sim.pool.items[t].level = 2.5f;
    uint32_t target_id = sim.pool.items[t].id;
    /* Both answers are attacks; the target's swings at the empty cell ahead of it. */
    Action script[] = {{.kind = ACT_ATTACK, .hold = 1}, {.kind = ACT_ATTACK, .hold = 1}};
    brain_script_load(&sim.brain, script, 2);
    sim_step(&sim);
    CHECK(!sim.pool.items[t].alive || sim.pool.items[t].id != target_id);
    int cell = world_idx(&sim.world, 4, 5);
    CHECK(sim.world.occupant[cell] == -1);
    /* The body, and what energy it had left: all 3 if it was struck first, less
     * its swing and upkeep if it acted first. The order is a random draw. */
    CHECK(sim.world.carrion[cell] > set.body_energy * 0.5f);
    CHECK(sim.world.carrion[cell] <= set.body_energy * 0.5f + 3.0f);
    CHECK(near(sim.world.carrion_level[cell], 2.5f));
    sim_free(&sim);
}

static void test_digestion_costs(void)
{
    Settings s = instant_mating();
    s.digest_upkeep = 0.1f;
    Creature c = {0}; /* size, speed and sight genes 0 */
    c.genome.g[GENE_LEAF] = 0.0f;
    float none = creature_upkeep_cost(&c, &s);
    c.genome.g[GENE_LEAF] = 1.0f;
    float specialist = creature_upkeep_cost(&c, &s);
    c.genome.g[GENE_MEAT] = 1.0f;
    float generalist = creature_upkeep_cost(&c, &s);
    CHECK(near(specialist - none, 0.1f));
    CHECK(near(generalist - none, 0.4f)); /* (1 + 1)^2 = 4 times */
    /* A little meat on top of full plants costs little more at first. */
    c.genome.g[GENE_MEAT] = 0.1f;
    CHECK(near(creature_upkeep_cost(&c, &s) - specialist, 0.1f * 0.21f));
}

static void test_old_age(void)
{
    Settings s = instant_mating();
    s.max_age = 100;
    Creature c = {.alive = true, .energy = 1000.0f, .health = 1.0f, .age = 98};
    CHECK(creature_upkeep(&c, &s));  /* turns 99 */
    CHECK(!creature_upkeep(&c, &s)); /* turns 100: dies, energy or not */
    CHECK(c.energy > 0.0f);

    /* No limit: only energy decides, and being this old costs a lot of it. */
    s.max_age = 0;
    c.age = 1000000;
    c.energy = 1e7f;
    CHECK(creature_upkeep(&c, &s));
}

static void test_upkeep_rises_with_age(void)
{
    Settings s = instant_mating();
    Creature c = {.alive = true};
    c.genome.g[GENE_AGEING] = 0.5f;
    c.age = 0;
    float young = creature_upkeep_cost(&c, &s);
    c.age = 500;
    float middle = creature_upkeep_cost(&c, &s);
    c.age = 5000;
    float old = creature_upkeep_cost(&c, &s);
    CHECK(young < middle);
    CHECK(middle < old);
}

/* creature_aged: 1 at ageing_span for the quickest genes, and the slowest age
 * at ageing_min_rate of that speed. */
static void test_how_far_aged(void)
{
    Settings s = instant_mating();
    Creature c = {.alive = true};
    c.genome.g[GENE_AGEING] = 1.0f;
    CHECK(creature_aged(&c, &s) == 0.0f);
    c.age = (uint32_t)s.ageing_span;
    CHECK(creature_aged(&c, &s) == 1.0f);
    c.genome.g[GENE_AGEING] = 0.0f;
    CHECK(creature_aged(&c, &s) == s.ageing_min_rate);
}

/* Slow ageing is a trade, not a gift: dearer while young, cheaper when old. */
static void test_slow_ageing_pays_later(void)
{
    Settings s = instant_mating();
    Creature slow = {.alive = true};
    Creature fast = {.alive = true};
    slow.genome.g[GENE_AGEING] = 0.0f;
    fast.genome.g[GENE_AGEING] = 1.0f;
    CHECK(creature_upkeep_cost(&slow, &s) > creature_upkeep_cost(&fast, &s));
    slow.age = 20000;
    fast.age = 20000;
    CHECK(creature_upkeep_cost(&slow, &s) < creature_upkeep_cost(&fast, &s));
}

/* No tick kills a fed creature: it outlives the old fixed limit by far, and
 * what ends it is running out of energy. */
static void test_no_fixed_death_age(void)
{
    Settings s = instant_mating();
    CHECK(s.max_age == 0);
    Creature c = {.alive = true, .energy = 1e7f, .health = 1.0f};
    c.genome.g[GENE_AGEING] = 0.5f;
    /* A for and not a while: a creature that dies stops ageing, and a loop
     * waiting for its age would then never end. */
    for (int k = 0; k < 6000; k++) {
        CHECK(creature_upkeep(&c, &s));
    }
    CHECK(c.age == 6000);
    CHECK(c.energy > 0.0f);
    c.energy = 0.01f;
    c.health = s.starve_damage / 2.0f;
    CHECK(!creature_upkeep(&c, &s));
}

static void test_ageing_cost_stays_finite(void)
{
    Settings s = instant_mating();
    Creature c = {.alive = true, .energy = 100.0f, .health = 1.0f,
                  .age = UINT32_MAX};
    c.genome.g[GENE_AGEING] = 1.0f;
    CHECK(isfinite(creature_upkeep_cost(&c, &s)));
    /* It stays at its top instead of wrapping back to young. */
    creature_upkeep(&c, &s);
    CHECK(c.age == UINT32_MAX);
}

static void test_hold_then_rest(void)
{
    Sim sim;
    Settings set;
    make_sim(&sim, &set);
    int i = spawn(&sim.pool, &sim.world, 4, 4);
    sim.pool.items[i].energy = 100.0f;
    sim.pool.items[i].heading = HEADING_EAST;
    Action script[] = {{.kind = ACT_MOVE, .hold = 3}};
    brain_script_load(&sim.brain, script, 1);

    int xs[5];
    for (int t = 0; t < 5; t++) {
        sim_step(&sim);
        xs[t] = sim.pool.items[i].x;
    }
    /* Moves on three ticks, then rests. */
    CHECK(xs[0] == 5 && xs[1] == 6 && xs[2] == 7);
    CHECK(xs[3] == 7 && xs[4] == 7);
    CHECK(sim.pool.items[i].current.kind == ACT_REST);
    /* Asked on tick 1, then not again until the hold ran out: ticks 4
     * and 5 (each "not ready" rests one tick and asks again). */
    CHECK(brain_script_decisions(&sim.brain) == 3);
    sim_free(&sim);
}

static void test_floor_restocks(void)
{
    Sim sim;
    Settings set;
    make_sim(&sim, &set);
    sim.set.min_creatures = 5;
    sim_step(&sim);
    CHECK(sim.pool.count >= 5);
    /* Every creature killed: the next step brings the count back up. */
    for (int i = 0; i < sim.pool.capacity; i++) {
        if (sim.pool.items[i].alive) {
            pool_kill(&sim.pool, &sim.world, i, &sim.set, DEATH_WOUNDS);
        }
    }
    CHECK(sim.pool.count == 0);
    sim_step(&sim);
    CHECK(sim.pool.count >= 5);
    CHECK(brain_script_births(&sim.brain) >= 10);
    sim_free(&sim);
}

static void test_full_pool_runs(void)
{
    /* The random brain tries to mate often; with a pool of 8 started full on
     * a small world, births must be refused without harm, and counted. The
     * checkers in the test build report any out-of-bounds access. */
    Settings set = instant_mating();
    set.birth_per_plant = 0.0f; /* about the pool limit, not the birth rule */
    set.birth_per_air = 0.0f; /* nor the flyers' brake */
    snprintf(set.brain_name, sizeof(set.brain_name), "random");
    set.pool_capacity = 8;
    set.start_share = 1.0f; /* stops at the pool's 8 */
    set.min_creatures = 8;
    set.mate_threshold = 1.0f; /* everyone can mate at once */
    set.mate_age = 0;
    Sim sim;
    CHECK(sim_init(&sim, &set, 3, 10, 10));
    CHECK(sim.pool.count == 8);
    int over = 0;
    for (int t = 0; t < 1000; t++) {
        sim_step(&sim);
        if (sim.pool.count > 8) {
            over++;
        }
    }
    CHECK(over == 0);
    CHECK(sim.pool.births_refused > 0);
    sim_free(&sim);
}

static void test_bad_brain_name(void)
{
    Settings set = instant_mating();
    snprintf(set.brain_name, sizeof(set.brain_name), "nope");
    Sim sim;
    CHECK(!sim_init(&sim, &set, 1, 16, 16));
}

/* A world with two creatures side by side, the first facing the second, both
 * at full health and well fed: the scene for most fight tests. */
static void fight_scene(World *w, Pool *p, const Settings *s, int *a, int *t)
{
    two_neighbours(w, p, a, t);
    p->items[*a].health = creature_max_health(&p->items[*a], s);
    p->items[*t].health = creature_max_health(&p->items[*t], s);
}

static void test_hit_takes_health_not_energy(void)
{
    Settings s = instant_mating();
    uncapped_fights(&s); /* a whole hit, uncapped (rules 14) */
    /* Even a cap of 1 holds a hit to the target's unhurt health (15 here), so
     * the hit is made smaller than that: 6 * 1.5 = 9, the same formula. */
    s.bite_damage = 6.0f;
    s.attack_steepness = 16.0f;
    Rng r;
    rng_seed(&r, 3);
    World w;
    Pool p;
    int a, t;
    fight_scene(&w, &p, &s, &a, &t);
    p.items[a].genome.g[GENE_SIZE] = 1.0f; /* far larger: almost always hits */
    p.items[t].genome.g[GENE_SIZE] = 0.0f;
    float health = p.items[t].health;
    for (int k = 0; k < 5 && p.items[t].health == health; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_ATTACK, .hold = 1}, &s, &r);
    }
    CHECK(near(p.items[t].health, health - s.bite_damage * 1.5f));
    CHECK(p.items[t].energy == 100.0f);
    pool_free(&p);
    world_free(&w);
}

/* A mouth built for meat bites whatever is in front of it: a hunter that
 * chooses to bite while a stranger stands ahead strikes it, as an attack
 * would, and pays an attack's cost. A plant-eater's bite never hurts anyone,
 * nor a hunter's with bite_strikes off. */
static void test_hunter_bite_strikes_a_stranger(void)
{
    Settings s = instant_mating();
    uncapped_fights(&s); /* a whole hit, uncapped (rules 14) */
    /* Even a cap of 1 holds a hit to the target's unhurt health (15 here), so
     * the hit is made smaller than that: 6 * 1.5 = 9, the same formula. */
    s.bite_damage = 6.0f;
    s.attack_steepness = 16.0f;
    Rng r;
    rng_seed(&r, 3);
    World w;
    Pool p;
    int a, t;
    fight_scene(&w, &p, &s, &a, &t);
    p.items[a].genome.g[GENE_SIZE] = 1.0f; /* far larger: almost always hits */
    p.items[t].genome.g[GENE_SIZE] = 0.0f;
    float health = p.items[t].health;
    /* A plant-eater's bite: nobody hurt, nothing to eat, the empty cost. */
    creature_act(&w, &p, a, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(p.items[t].health == health);
    CHECK(near(p.items[a].energy, 100.0f - s.bite_empty_cost));
    /* The same bite from a hunter strikes. */
    make_hunter(&p.items[a]);
    p.items[a].energy = 100.0f;
    for (int k = 0; k < 5 && p.items[t].health == health; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    }
    CHECK(near(p.items[t].health, health - s.bite_damage * 1.5f));
    CHECK(p.items[t].energy == 100.0f);
    /* Each bite cost an attack's price, not an empty bite's. */
    float spent = 100.0f - p.items[a].energy;
    float per = spent / roundf(spent / s.attack_cost);
    CHECK(near(per, s.attack_cost));
    /* With the rule off, a hunter's bite is a plain bite again. */
    s.bite_strikes = 0;
    health = p.items[t].health;
    for (int k = 0; k < 20; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    }
    CHECK(p.items[t].health == health);
    pool_free(&p);
    world_free(&w);
}

static void test_zero_energy_loses_health_slowly(void)
{
    Settings s = instant_mating();
    Creature c = {.alive = true, .energy = 0.0f, .health = 10.0f};
    CHECK(creature_upkeep(&c, &s));
    CHECK(near(c.health, 10.0f - s.starve_damage));
    CHECK(c.energy == 0.0f); /* never below 0: a debt would outlive the hunger */
}

static void test_death_only_at_zero_health(void)
{
    Settings s = instant_mating();
    /* No energy, some health: alive. */
    Creature c = {.alive = true, .energy = 0.0f,
                  .health = s.starve_damage * 2.5f};
    CHECK(creature_upkeep(&c, &s));
    CHECK(creature_upkeep(&c, &s));
    CHECK(!creature_upkeep(&c, &s));
    /* Plenty of energy, no health: dead, and upkeep cannot heal it back. */
    Creature d = {.alive = true, .energy = 1000.0f, .health = -1.0f};
    CHECK(!creature_upkeep(&d, &s));
    CHECK(d.health <= 0.0f);
}

static void test_healing_costs_energy(void)
{
    Settings s = instant_mating();
    Creature whole = {.alive = true, .energy = 100.0f};
    whole.health = creature_max_health(&whole, &s);
    Creature hurt = whole;
    hurt.health = whole.health - 5.0f;
    CHECK(creature_upkeep(&whole, &s));
    CHECK(creature_upkeep(&hurt, &s));
    CHECK(whole.health == creature_max_health(&whole, &s)); /* no higher */
    CHECK(near(hurt.health, creature_max_health(&hurt, &s) - 5.0f + s.heal_rate));
    CHECK(near(whole.energy - hurt.energy, s.heal_rate * s.heal_cost));
    /* The last of a wound costs only what is left of it. */
    Creature nearly = whole;
    nearly.energy = 100.0f;
    nearly.health = creature_max_health(&nearly, &s) - s.heal_rate / 2.0f;
    Creature full = nearly;
    full.health = creature_max_health(&full, &s);
    CHECK(creature_upkeep(&nearly, &s));
    CHECK(creature_upkeep(&full, &s));
    CHECK(near(nearly.health, creature_max_health(&nearly, &s)));
    CHECK(near(full.energy - nearly.energy, s.heal_rate / 2.0f * s.heal_cost));
}

static void test_no_healing_when_starving(void)
{
    Settings s = instant_mating();
    Creature c = {.alive = true, .energy = 0.0f, .health = 5.0f};
    CHECK(creature_upkeep(&c, &s));
    CHECK(c.health < 5.0f);
    /* Healing never spends more energy than there is. */
    s.upkeep_base = 0.0f;
    s.size_upkeep = s.speed_upkeep = s.sight_upkeep = s.digest_upkeep = 0.0f;
    s.slow_ageing_upkeep = 0.0f;
    s.heal_cost = 100.0f;
    Creature d = {.alive = true, .energy = 1.0f, .health = 5.0f};
    CHECK(creature_upkeep(&d, &s));
    CHECK(d.energy >= 0.0f);
    CHECK(near(d.health, 5.0f + 1.0f / 100.0f));
}

static void test_prey_can_fight_back(void)
{
    Settings s = instant_mating();
    s.attack_steepness = 16.0f;
    Rng r;
    rng_seed(&r, 5);
    World w;
    Pool p;
    int a, t;
    fight_scene(&w, &p, &s, &a, &t);
    /* t is the hunter; a, a plant-eater from spawn, is the one attacking. */
    make_hunter(&p.items[t]);
    p.items[a].genome.g[GENE_SIZE] = 1.0f;
    float health = p.items[t].health;
    for (int k = 0; k < 20; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_ATTACK, .hold = 1}, &s, &r);
    }
    CHECK(p.items[t].health < health);
    pool_free(&p);
    world_free(&w);
}

static void test_attack_needs_a_target_ahead(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 5);
    World w;
    Pool p;
    int a, t;
    fight_scene(&w, &p, &s, &a, &t);
    /* Beside it, not ahead: a keeps facing east, t is to the north. */
    p.items[a].heading = HEADING_EAST;
    float health = p.items[t].health;
    uint64_t draws_before = r.s[0];
    creature_act(&w, &p, a, (Action){.kind = ACT_ATTACK, .hold = 1}, &s, &r);
    CHECK(p.items[t].health == health);
    CHECK(near(p.items[a].energy, 100.0f - s.attack_cost));
    CHECK(r.s[0] == draws_before); /* nothing to hit: no draw */
    CHECK(creature_attack_target(&w, &p, a, &s) == -1);
    p.items[a].heading = HEADING_NORTH;
    CHECK(creature_attack_target(&w, &p, a, &s) == t);
    /* One already at 0 this tick has nothing left to hit. */
    p.items[t].health = 0.0f;
    CHECK(creature_attack_target(&w, &p, a, &s) == -1);
    pool_free(&p);
    world_free(&w);
}

static void test_bite_never_attacks(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 3);
    World w;
    Pool p;
    int a, t;
    fight_scene(&w, &p, &s, &a, &t);
    make_hunter(&p.items[a]);
    s.bite_strikes = 0; /* on, a hunter's bite strikes: tested below */
    float health = p.items[t].health;
    for (int k = 0; k < 20; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    }
    CHECK(p.items[t].health == health);
    CHECK(p.items[a].energy == 100.0f);
    pool_free(&p);
    world_free(&w);
}

/* Stillness hides (rules 20): seen 1 - stealth * (1 - pace) as clearly, on
 * top of the colour; the pace follows the walk; off, it hides nothing. */
static void test_stillness_hides(void)
{
    World w;
    make_world(&w, 16, 16);
    Settings s = instant_mating();
    Pool p;
    CHECK(pool_init(&p, 4));
    int i = spawn(&p, &w, 3, 3);
    Creature *c = &p.items[i];
    int cell = world_idx(&w, 3, 3);
    set_region(&w, &s, REGION_TEMPERATE);
    float ground = climate_region_hue(REGION_TEMPERATE);
    /* The far side of the colour wheel: no camouflage at all. */
    c->genome.g[GENE_HUE] = ground < 0.5f ? ground + 0.5f : ground - 0.5f;
    c->genome.g[GENE_STEALTH] = 1.0f;
    c->pace = 0.0f;
    CHECK(sight_reach(c, cell, &w, &s) == 0.0f);
    c->pace = 1.0f;
    CHECK(sight_reach(c, cell, &w, &s) == 1.0f);
    c->genome.g[GENE_STEALTH] = 0.5f;
    c->pace = 0.5f;
    CHECK(near(sight_reach(c, cell, &w, &s), 0.75f));
    /* With the colour matching too, the two shares multiply. */
    c->genome.g[GENE_HUE] = ground;
    CHECK(near(sight_reach(c, cell, &w, &s), 0.75f * (1.0f - s.camouflage)));
    /* Off: stealth hides nothing and costs nothing. */
    float on_cost = creature_upkeep_cost(c, &s);
    s.stillness_hides = 0;
    CHECK(near(sight_reach(c, cell, &w, &s), 1.0f - s.camouflage));
    CHECK(near(on_cost - creature_upkeep_cost(c, &s), 0.5f * s.stealth_upkeep));
    s.stillness_hides = 1;
    /* The pace: an eighth of the way towards walking, or towards keeping still. */
    c->pace = 0.0f;
    c->current.kind = ACT_MOVE;
    creature_note_pace(c, &s);
    CHECK(near(c->pace, s.pace_rate));
    c->current.kind = ACT_REST;
    creature_note_pace(c, &s);
    CHECK(near(c->pace, s.pace_rate * (1.0f - s.pace_rate)));
    pool_free(&p);
    world_free(&w);
}

/* The surprise strike (rules 20): unawareness is 1 less the fear or the
 * remembered attack, whichever is higher, and the weighted odds are the gang
 * odds when the weight is the gang's. */
static void test_surprise_needs_an_unaware_target(void)
{
    Creature c = {0};
    CHECK(creature_unaware(&c) == 1.0f);
    c.fear = 0.6f;
    CHECK(near(creature_unaware(&c), 0.4f));
    c.danger = 0.9f;
    CHECK(near(creature_unaware(&c), 0.1f));
    c.fear = 1.0f;
    CHECK(creature_unaware(&c) == 0.0f);
    CHECK(near(attack_odds_weighted(1.0f, 1.0f, 3.0f, 1.0f + 2 * 0.5f),
               attack_odds(1.0f, 1.0f, 3.0f, 2, 0.5f)));
    /* The bonus helps as a second attacker would: a full surprise of 0.5 is
     * one more attacker at gang_bonus 0.5. */
    CHECK(attack_odds_weighted(1.0f, 1.0f, 3.0f, 1.5f) > attack_chance(1.0f, 1.0f, 3.0f));
}

static void test_odds_rise_with_others(void)
{
    float alone = attack_chance(1.0f, 1.0f, 3.0f);
    CHECK(near(attack_odds(1.0f, 1.0f, 3.0f, 0, 0.5f), alone));
    CHECK(near(attack_odds(2.0f, 1.0f, 3.0f, 0, 0.5f),
               attack_chance(2.0f, 1.0f, 3.0f)));
    float last = alone;
    for (int others = 1; others <= 50; others++) {
        float odds = attack_odds(1.0f, 1.0f, 3.0f, others, 0.5f);
        CHECK(odds > last);
        CHECK(odds < 1.0f);
        last = odds;
    }
    /* No bonus, no change. */
    CHECK(near(attack_odds(1.0f, 1.0f, 3.0f, 9, 0.0f), alone));
    /* Sizes far apart at the steepest setting stay real numbers. */
    float huge = attack_odds(1000000.0f, 0.5f, 16.0f, 3, 0.5f);
    float tiny = attack_odds(0.5f, 1000000.0f, 16.0f, 3, 0.5f);
    CHECK(huge > 0.99f && huge <= 1.0f);
    CHECK(tiny >= 0.0f && tiny < 0.01f);
}

static void test_others_counts_distinct_recent(void)
{
    Creature t = {.alive = true};
    Hit first = {.by = 7, .tick = 100};
    t.recent_hits[0] = first;
    t.hits_taken = 1;
    /* A fresh ring is not a hit by creature 0 at tick 0. */
    Creature fresh = {.alive = true};
    CHECK(creature_others_recently(&fresh, 9, 0, 10) == 0);
    /* Repeats by one attacker count once. */
    t.recent_hits[1] = (Hit){.by = 7, .tick = 101};
    t.recent_hits[2] = (Hit){.by = 8, .tick = 102};
    t.hits_taken = 3;
    CHECK(creature_others_recently(&t, 9, 102, 10) == 2);
    /* The attacker itself does not count. */
    CHECK(creature_others_recently(&t, 7, 102, 10) == 1);
    /* Only what lies within the window. */
    CHECK(creature_others_recently(&t, 9, 111, 10) == 2); /* 7 at 101 still is */
    CHECK(creature_others_recently(&t, 9, 112, 10) == 1);
    CHECK(creature_others_recently(&t, 9, 113, 10) == 0);
    /* A window of 0 still counts this very tick. */
    CHECK(creature_others_recently(&t, 9, 102, 0) == 1);
}

static void test_hits_fill_the_ring_and_wrap(void)
{
    Settings s = instant_mating();
    s.attack_steepness = 16.0f;
    s.gang_window = 1000;
    Rng r;
    rng_seed(&r, 3);
    World w;
    Pool p;
    int a, t;
    fight_scene(&w, &p, &s, &a, &t);
    p.items[a].genome.g[GENE_SIZE] = 1.0f;
    p.items[t].genome.g[GENE_SIZE] = 0.0f;
    p.items[t].health = 1e6f;
    for (int k = 0; k < HITS_KEPT * 3; k++) {
        p.now = (uint32_t)k;
        creature_act(&w, &p, a, (Action){.kind = ACT_ATTACK, .hold = 1}, &s, &r);
    }
    CHECK(p.items[t].hits_taken > (uint32_t)HITS_KEPT);
    for (int k = 0; k < HITS_KEPT; k++) {
        CHECK(p.items[t].recent_hits[k].by == p.items[a].id);
    }
    pool_free(&p);
    world_free(&w);
}

static void test_rule_never_asks_who_is_related(void)
{
    /* Attackers identical to the target, then strangers to it, by genome: the
     * rule sees only ids and ticks, so the same hits give the same count. */
    Settings s = instant_mating();
    (void)s;
    Creature kin = {.alive = true, .hits_taken = 2};
    kin.recent_hits[0] = (Hit){.by = 1, .tick = 50};
    kin.recent_hits[1] = (Hit){.by = 2, .tick = 50};
    Creature stranger = kin;
    for (int i = 0; i < GENOME_LEN; i++) {
        stranger.genome.g[i] = 1.0f - kin.genome.g[i];
    }
    CHECK(creature_others_recently(&kin, 3, 50, 10) ==
          creature_others_recently(&stranger, 3, 50, 10));
}

static void test_death_causes_counted(void)
{
    Sim sim;
    Settings set;
    make_sim(&sim, &set);
    sim.set.attack_steepness = 16.0f;
    sim.set.family_peace = 2.0f; /* identical but for size */
    sim.set.colour_peace = 0.0f;
    int a = spawn(&sim.pool, &sim.world, 4, 6);
    int t = spawn(&sim.pool, &sim.world, 4, 5); /* ahead of a */
    int hungry = spawn(&sim.pool, &sim.world, 1, 1);
    Creature *pa = &sim.pool.items[a];
    pa->genome.g[GENE_SIZE] = 1.0f;
    pa->energy = 100.0f;
    pa->health = 100.0f;
    sim.pool.items[t].genome.g[GENE_SIZE] = 0.0f;
    sim.pool.items[t].energy = 100.0f;
    sim.pool.items[t].health = 0.01f;
    sim.pool.items[hungry].energy = 0.0f;
    sim.pool.items[hungry].health = sim.set.starve_damage / 2.0f;
    Action script[] = {{.kind = ACT_ATTACK, .hold = 1}, {.kind = ACT_ATTACK, .hold = 1}, {.kind = ACT_ATTACK, .hold = 1}};
    brain_script_load(&sim.brain, script, 3);
    for (int k = 0; k < 10 && sim.pool.deaths[DEATH_WOUNDS] == 0; k++) {
        sim_step(&sim);
    }
    CHECK(sim.pool.deaths[DEATH_WOUNDS] == 1);
    CHECK(sim.pool.deaths[DEATH_HUNGER] == 1);
    CHECK(sim.pool.deaths[DEATH_AGE] == 0);
    sim_free(&sim);
}

static void test_age_limit_is_its_own_cause(void)
{
    Sim sim;
    Settings set;
    make_sim(&sim, &set);
    sim.set.max_age = 1;
    int i = spawn(&sim.pool, &sim.world, 2, 2);
    sim.pool.items[i].energy = 100.0f;
    sim.pool.items[i].health = 100.0f;
    Action script[] = {{.kind = ACT_REST, .hold = 1}};
    brain_script_load(&sim.brain, script, 1);
    sim_step(&sim);
    CHECK(sim.pool.deaths[DEATH_AGE] == 1);
    sim_free(&sim);
}

static void test_born_at_full_health(void)
{
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 3);
    World w;
    Pool p;
    int a, t;
    make_world(&w, 8, 8);
    CHECK(pool_init(&p, 3)); /* room for the child */
    a = spawn(&p, &w, 3, 3);
    t = spawn(&p, &w, 3, 2);
    p.items[a].energy = p.items[t].energy = 100.0f;
    p.items[a].age = p.items[t].age = (uint32_t)s.mate_age;
    p.items[t].mate_wish = 5;
    int child = creature_act(&w, &p, a, (Action){.kind = ACT_MATE, .hold = 1}, &s, &r);
    CHECK(child >= 0);
    CHECK(near(p.items[child].health,
               creature_max_health(&p.items[child], &s)));
    pool_free(&p);
    world_free(&w);
}

/* A hit from one creature of size 1 on another, with these two genes. */
static float damage_with(float weapon, float armour, const Settings *s)
{
    World w;
    Pool p;
    int a, t;
    Rng r;
    rng_seed(&r, 3);
    two_neighbours(&w, &p, &a, &t);
    p.items[a].genome.g[GENE_WEAPON] = weapon;
    p.items[t].genome.g[GENE_ARMOUR] = armour;
    p.items[t].health = 1000.0f;
    /* Attacks until one lands: even odds, so this ends after a few. */
    for (int k = 0; k < 200 && p.items[t].health == 1000.0f; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_ATTACK, .hold = 1}, s, &r);
    }
    float damage = 1000.0f - p.items[t].health;
    pool_free(&p);
    world_free(&w);
    return damage;
}

static void test_armour_reduces_damage(void)
{
    Settings s = instant_mating();
    uncapped_fights(&s); /* the genes' share of a whole hit (rules 14) */
    float bare = damage_with(0.0f, 0.0f, &s);
    CHECK(near(bare, s.bite_damage));
    CHECK(near(damage_with(0.0f, 1.0f, &s), bare * (1.0f - s.armour_block)));
    CHECK(damage_with(0.0f, 0.5f, &s) < bare);
    CHECK(damage_with(0.0f, 0.5f, &s) > damage_with(0.0f, 1.0f, &s));
}

static void test_weapon_raises_damage(void)
{
    Settings s = instant_mating();
    uncapped_fights(&s); /* the genes' share of a whole hit (rules 14) */
    float bare = damage_with(0.0f, 0.0f, &s);
    CHECK(near(damage_with(1.0f, 0.0f, &s), bare * (1.0f + s.weapon_damage)));
    CHECK(damage_with(0.5f, 0.0f, &s) > bare);
}

static void test_both_cost_upkeep(void)
{
    Settings s = instant_mating();
    Creature c = {.alive = true};
    float bare = creature_upkeep_cost(&c, &s);
    c.genome.g[GENE_ARMOUR] = 1.0f;
    CHECK(near(creature_upkeep_cost(&c, &s) - bare, s.armour_upkeep));
    c.genome.g[GENE_ARMOUR] = 0.0f;
    c.genome.g[GENE_WEAPON] = 1.0f;
    CHECK(near(creature_upkeep_cost(&c, &s) - bare, s.weapon_upkeep));
}

static void test_damage_never_below_zero(void)
{
    /* A setting above 1 would make the share negative, and a hit a heal. */
    Settings s = instant_mating();
    s.armour_block = 5.0f;
    CHECK(damage_with(0.0f, 1.0f, &s) == 0.0f);
}

/* A creature fed by hand: energy well above what growth needs. */
static void test_growth_needs_surplus(void)
{
    Settings s = instant_mating();
    Creature c = {.alive = true, .health = 1.0f};
    c.genome.g[GENE_GROWTH] = 1.0f;
    float size = creature_size(&c, &s);
    /* Below the line: nothing goes into body. */
    c.energy = s.growth_surplus * s.mate_threshold * size - 5.0f;
    CHECK(creature_upkeep(&c, &s));
    CHECK(creature_size(&c, &s) == size);
    /* Well above it: some does, and it is paid for. */
    c.energy = s.growth_surplus * s.mate_threshold * size + 50.0f;
    float before = c.energy;
    CHECK(creature_upkeep(&c, &s));
    float gained = creature_size(&c, &s) - size;
    CHECK(gained > 0.0f);
    CHECK(c.energy < before - gained * s.growth_cost + 1e-3f);
}

static void test_growth_follows_gene(void)
{
    Settings s = instant_mating();
    Creature keeper = {.alive = true, .energy = 1000.0f, .health = 1.0f};
    Creature grower = keeper;
    keeper.genome.g[GENE_GROWTH] = 0.0f;
    grower.genome.g[GENE_GROWTH] = 1.0f;
    float start = creature_size(&keeper, &s);
    for (int k = 0; k < 10; k++) {
        keeper.energy = grower.energy = 1000.0f;
        CHECK(creature_upkeep(&keeper, &s));
        CHECK(creature_upkeep(&grower, &s));
    }
    CHECK(creature_size(&keeper, &s) == start);
    CHECK(creature_size(&grower, &s) > start);
    /* A middle gene grows by the matching share, on the same surplus. */
    Creature half = {.alive = true, .energy = 1000.0f, .health = 1.0f};
    Creature full = half;
    half.genome.g[GENE_GROWTH] = 0.5f;
    full.genome.g[GENE_GROWTH] = 1.0f;
    CHECK(creature_upkeep(&half, &s));
    CHECK(creature_upkeep(&full, &s));
    CHECK(near((creature_size(&full, &s) - start) / 2.0f,
               creature_size(&half, &s) - start));
}

/* Health grows with the body (rules 7): a creature that grows keeps the same
 * share of an unhurt body's health, sound as sound and hurt as hurt. Healing
 * is turned off so only growth moves it. */
static void test_growth_keeps_health_share(void)
{
    Settings s = instant_mating();
    s.heal_rate = 0.0f;
    Creature c = {.alive = true};
    c.genome.g[GENE_GROWTH] = 1.0f;
    for (int k = 0; k < 2; k++) {
        float share = k == 0 ? 1.0f : 0.4f; /* unhurt, then hurt */
        c.grown = 0.0f;
        c.health = share * creature_max_health(&c, &s);
        float size = creature_size(&c, &s);
        for (int t = 0; t < 50; t++) {
            c.age = 0;
            c.energy = 1000.0f;
            CHECK(creature_upkeep(&c, &s));
        }
        CHECK(creature_size(&c, &s) > 2.0f * size); /* it did grow, a lot */
        CHECK(fabsf(c.health / creature_max_health(&c, &s) - share) < 1e-4f);
    }
}

static void test_no_top_size(void)
{
    Settings s = instant_mating();
    Creature c = {.alive = true, .health = 1.0f};
    c.genome.g[GENE_GROWTH] = 1.0f;
    float young = creature_upkeep_cost(&c, &s);
    for (int k = 0; k < 20000; k++) {
        c.age = 0; /* so that what rises below is the body's cost, not age's */
        c.energy = 1e6f;
        CHECK(creature_upkeep(&c, &s));
    }
    float size = creature_size(&c, &s);
    CHECK(size > s.birth_size_max * 100.0f);
    CHECK(isfinite(size));
    c.age = 0;
    CHECK(creature_upkeep_cost(&c, &s) > young + s.size_upkeep * 99.0f);
    /* Everything built on size stays a real number. */
    CHECK(isfinite(creature_max_health(&c, &s)));
    CHECK(isfinite(attack_chance(size, 0.5f, 16.0f)));
    CHECK(isfinite(attack_chance(0.5f, size, 16.0f)));
}

/* The seasons design, section 4.5: a healthy adult that is fed lives through
 * several winters. A size 8 creature with middling genes walks every tick and
 * is given, every tick, what it cost on the day it was born plus the step: as
 * if it found one bite a tick. Only the rise in its ageing cost is left for its
 * own store to pay. With the default settings it must still be alive after 4
 * years (2,400 ticks), and age must then cost it less than three times what its
 * whole body cost at birth. */
static void test_fed_giant_lives_four_years(void)
{
    Settings s = instant_mating();
    Creature c = {.alive = true, .energy = s.energy_start};
    for (int g = 0; g < GENE_TRAITS; g++) {
        c.genome.g[g] = 0.5f;
    }
    c.genome.g[GENE_SIZE] = 1.0f;
    c.genome.g[GENE_GROWTH] = 0.0f; /* stays the size it is */
    /* grown is the body added after birth, on top of what the size gene gives. */
    c.grown = 8.0f - creature_size(&c, &s);
    c.health = creature_max_health(&c, &s);
    c.current.kind = ACT_MOVE;
    CHECK(near(creature_size(&c, &s), 8.0f));
    float at_birth = creature_upkeep_cost(&c, &s);
    bool alive = true;
    for (int t = 0; t < 2400 && alive; t++) {
        c.energy += at_birth + s.move_cost; /* the bite */
        c.energy -= s.move_cost;            /* the step */
        alive = creature_upkeep(&c, &s);
    }
    CHECK(alive);
    CHECK(c.age == 2400);
    /* The ageing cost at 2,400 ticks, as the rise in upkeep since birth: the
     * body has not changed, so nothing else in the upkeep has. */
    float ageing = creature_upkeep_cost(&c, &s) - at_birth;
    CHECK(isfinite(ageing));
    CHECK(ageing < at_birth * 3.0f);
}

static void test_big_bites_more(void)
{
    Settings s = instant_mating();
    s.plant_leaf_root = 0; /* about the bite itself: the root rule has its own test */
    Rng r;
    rng_seed(&r, 3);
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 2));
    int i = spawn(&p, &w, 3, 3);
    p.items[i].energy = 0.0f;
    int ahead = world_idx(&w, 3, 2);
    /* Size 1: one step of the plant. */
    w.veg[ahead] = VEG_MAX;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[ahead] == VEG_MAX - 1);
    float small_gain = p.items[i].energy;
    /* Size 3: three steps, three times the food. */
    p.items[i].grown = 2.0f;
    p.items[i].energy = 0.0f;
    w.veg[ahead] = VEG_MAX;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[ahead] == VEG_MAX - 3);
    CHECK(near(p.items[i].energy, 3.0f * small_gain));
    /* No more than the plant holds. */
    p.items[i].grown = 1000.0f;
    p.items[i].energy = 0.0f;
    w.veg[ahead] = 2;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.veg[ahead] == 0);
    CHECK(near(p.items[i].energy, 2.0f * small_gain));
    /* Meat: a bite scales with size, up to what lies there. */
    p.items[i].grown = 2.0f;
    p.items[i].energy = 0.0f;
    p.items[i].genome.g[GENE_MEAT] = 1.0f;
    carrion_add(&w, ahead, 200.0f, 2.0f); /* more than one bite (40 * 3) */
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(near(w.carrion[ahead], 200.0f - s.bite_meat_energy * 3.0f));
    p.items[i].grown = 1000.0f;
    creature_act(&w, &p, i, (Action){.kind = ACT_BITE, .hold = 1}, &s, &r);
    CHECK(w.carrion[ahead] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_bite_steps_any_size(void)
{
    /* Converting a float too large for int is undefined, so this must stop
     * before the conversion. */
    CHECK(bite_steps(0.5f) == 1);
    CHECK(bite_steps(1.0f) == 1);
    CHECK(bite_steps(3.0f) == 3);
    CHECK(bite_steps(1e30f) == VEG_MAX);
}

static void test_senses_handle_any_size(void)
{
    Settings s = instant_mating();
    World w;
    Pool p;
    int a, t;
    two_neighbours(&w, &p, &a, &t);
    Senses in;
    float sizes[] = {0.0f, 1.0f, 1000.0f, 1e9f};
    /* sizeof the whole array over sizeof one element: only works here, where
     * the array has not decayed to a pointer. */
    for (size_t k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
        p.items[a].grown = sizes[k];
        p.items[t].grown = 1e9f - sizes[k];
        creature_sense(&w, &p, a, &s, &in);
        float own = in.v[SENSE_SIZE];
        float rel = in.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_RELSIZE];
        CHECK(own >= 0.0f && own <= 1.0f);
        CHECK(rel >= 0.0f && rel <= 1.0f);
    }
    pool_free(&p);
    world_free(&w);
}

static void test_memory_persists(void)
{
    Sim sim;
    Settings set;
    make_sim(&sim, &set);
    int i = spawn(&sim.pool, &sim.world, 4, 4);
    sim.pool.items[i].energy = 100.0f;
    Action script[] = {
        {.kind = ACT_REST, .hold = 1, .memory = {0.5f, -0.25f, 1.0f}},
        {.kind = ACT_REST, .hold = 1, .memory = {0.0f, 0.0f, 0.0f}},
    };
    brain_script_load(&sim.brain, script, 2);
    sim_step(&sim);
    Senses in;
    creature_sense(&sim.world, &sim.pool, i, &sim.set, &in);
    CHECK(in.v[SENSE_MEMORY + 0] == 0.5f);
    CHECK(in.v[SENSE_MEMORY + 1] == -0.25f);
    CHECK(in.v[SENSE_MEMORY + 2] == 1.0f);
    /* Next tick the brain is shown it. */
    sim_step(&sim);
    CHECK(brain_script_last_senses(&sim.brain).v[SENSE_MEMORY] == 0.5f);
    sim_free(&sim);
}

static void test_memory_from_a_bad_brain_is_held(void)
{
    Sim sim;
    Settings set;
    make_sim(&sim, &set);
    int i = spawn(&sim.pool, &sim.world, 4, 4);
    sim.pool.items[i].energy = 100.0f;
    Action script[] = {
        {.kind = ACT_REST, .hold = 1, .memory = {NAN, 5.0f, -5.0f}},
    };
    brain_script_load(&sim.brain, script, 1);
    sim_step(&sim);
    CHECK(sim.pool.items[i].memory[0] == -1.0f);
    CHECK(sim.pool.items[i].memory[1] == 1.0f);
    CHECK(sim.pool.items[i].memory[2] == -1.0f);
    sim_free(&sim);
}

static void test_child_memory_starts_empty(void)
{
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 3);
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 3));
    int a = spawn(&p, &w, 3, 3);
    int t = spawn(&p, &w, 3, 2);
    p.items[a].energy = p.items[t].energy = 100.0f;
    p.items[a].age = p.items[t].age = (uint32_t)s.mate_age;
    p.items[a].memory[0] = 0.75f;
    p.items[t].memory[0] = 0.75f;
    p.items[t].mate_wish = 5;
    int child = creature_act(&w, &p, a, (Action){.kind = ACT_MATE, .hold = 1},
                             &s, &r);
    CHECK(child >= 0);
    for (int m = 0; m < MEMORY_VALUES; m++) {
        CHECK(p.items[child].memory[m] == 0.0f);
    }
    pool_free(&p);
    world_free(&w);
}

static void test_senses_hunger_pain_near(void)
{
    Settings s = instant_mating();
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 5));
    int c = spawn(&p, &w, 3, 3);
    p.items[c].energy = s.mate_threshold / 4.0f; /* a quarter of mating's need */
    p.items[c].health = creature_max_health(&p.items[c], &s) * 0.75f;
    Senses in;
    creature_sense(&w, &p, c, &s, &in);
    CHECK(near(in.v[SENSE_HUNGER], 0.75f));
    CHECK(near(in.v[SENSE_PAIN], 0.25f));
    CHECK(in.v[SENSE_KIN_NEAR] == 0.0f && in.v[SENSE_STRANGERS_NEAR] == 0.0f);
    CHECK(in.draw == 0.0f); /* creature_sense never draws */

    /* A twin one way and two strangers the other, one of them diagonal. */
    int twin = spawn(&p, &w, 3, 2);
    p.items[twin].genome = p.items[c].genome;
    int far1 = spawn(&p, &w, 4, 4);
    int far2 = spawn(&p, &w, 2, 3);
    for (int i = 0; i < GENOME_LEN; i++) {
        p.items[far1].genome.g[i] = p.items[c].genome.g[i] + 2.0f;
        p.items[far2].genome.g[i] = p.items[c].genome.g[i] - 2.0f;
    }
    /* Two cells away is not near. */
    spawn(&p, &w, 5, 3);
    creature_sense(&w, &p, c, &s, &in);
    CHECK(in.v[SENSE_KIN_NEAR] == 1.0f / 8.0f);
    CHECK(in.v[SENSE_STRANGERS_NEAR] == 2.0f / 8.0f);

    /* Every one of them stays within 0..1 at the extremes. */
    p.items[c].energy = 0.0f;
    p.items[c].health = -5.0f;
    creature_sense(&w, &p, c, &s, &in);
    CHECK(in.v[SENSE_HUNGER] == 1.0f);
    CHECK(in.v[SENSE_PAIN] == 1.0f);
    p.items[c].energy = 1e6f;
    p.items[c].health = 1e6f; /* above an unhurt body's: no negative pain */
    creature_sense(&w, &p, c, &s, &in);
    CHECK(in.v[SENSE_HUNGER] == 0.0f);
    CHECK(in.v[SENSE_PAIN] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_random_sense_is_seeded(void)
{
    /* Two runs of one seed see the same draws, and the draws change. */
    float seen[2][8];
    for (int run = 0; run < 2; run++) {
        Sim sim;
        Settings set;
        make_sim(&sim, &set);
        int i = spawn(&sim.pool, &sim.world, 4, 4);
        sim.pool.items[i].energy = 100.0f;
        Action script[8];
        for (int k = 0; k < 8; k++) {
            script[k] = (Action){.kind = ACT_REST, .hold = 1};
        }
        brain_script_load(&sim.brain, script, 8);
        for (int k = 0; k < 8; k++) {
            sim_step(&sim);
            seen[run][k] = brain_script_last_senses(&sim.brain).draw;
        }
        sim_free(&sim);
    }
    bool varies = false;
    for (int k = 0; k < 8; k++) {
        CHECK(seen[0][k] == seen[1][k]);
        CHECK(seen[0][k] >= 0.0f && seen[0][k] < 1.0f);
        varies = varies || seen[0][k] != seen[0][0];
    }
    CHECK(varies);
}

static void test_attack_spares_close_relatives(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 5);
    World w;
    Pool p;
    int a, t;
    fight_scene(&w, &p, &s, &a, &t);
    CHECK(creature_attack_target(&w, &p, a, &s) == t); /* strangers */
    p.items[t].genome = p.items[a].genome; /* now twins */
    CHECK(creature_attack_target(&w, &p, a, &s) == -1);
    float health = p.items[t].health;
    for (int k = 0; k < 50; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_ATTACK, .hold = 1}, &s, &r);
    }
    CHECK(p.items[t].health == health);
    CHECK(near(p.items[a].energy, 100.0f - 50.0f * s.attack_cost)); /* still paid */
    /* With both settings at their ends, nobody is spared. */
    s.family_peace = 2.0f;
    s.colour_peace = 0.0f;
    CHECK(creature_attack_target(&w, &p, a, &s) == t);
    pool_free(&p);
    world_free(&w);
}

/* Two parents of one colour and family, and a child made from them. */
static void family_birth(float hue, float mutation, uint64_t seed, Creature *child_out)
{
    Settings s = instant_mating();
    s.mate_mother_body = 0; /* the family by colour, as before rules 25 */
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    s.mutation_rate = mutation;
    s.mutation_spread = 1.0f; /* any mutation is a large one */
    Rng r;
    rng_seed(&r, seed);
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 3));
    int a = spawn(&p, &w, 3, 3);
    int t = spawn(&p, &w, 3, 2);
    /* Large mutations may give the child a sea body: water beside a for it. */
    w.terrain[world_idx(&w, 2, 3)] = TERRAIN_WATER;
    p.items[a].energy = p.items[t].energy = 100.0f;
    p.items[a].age = p.items[t].age = (uint32_t)s.mate_age;
    p.items[a].genome.g[GENE_HUE] = p.items[t].genome.g[GENE_HUE] = hue;
    p.items[a].family_hue = p.items[t].family_hue = hue;
    p.items[a].lineage = p.items[t].lineage = 77;
    p.items[t].mate_wish = 5;
    int child = creature_act(&w, &p, a, (Action){.kind = ACT_MATE, .hold = 1}, &s, &r);
    CHECK(child >= 0);
    *child_out = p.items[child];
    pool_free(&p);
    world_free(&w);
}

static void test_child_starts_blank(void)
{
    /* Parents who have learned a lot; a child who has learned nothing. */
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f;
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 12);
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 3));
    int a = spawn(&p, &w, 3, 3);
    int t = spawn(&p, &w, 3, 2);
    p.items[a].energy = p.items[t].energy = 100.0f;
    p.items[a].age = p.items[t].age = (uint32_t)s.mate_age;
    for (int i = 0; i < MIND_LEN; i++) {
        p.items[a].mind.adjust[i] = p.items[t].mind.adjust[i] = 1.5f;
        p.items[a].mind.trace[i] = p.items[t].mind.trace[i] = 2.0f;
    }
    p.items[t].mate_wish = 5;
    int child = creature_act(&w, &p, a, (Action){.kind = ACT_MATE, .hold = 1}, &s, &r);
    CHECK(child >= 0);
    if (child >= 0) {
        for (int i = 0; i < MIND_LEN; i++) {
            CHECK(p.items[child].mind.adjust[i] == 0.0f);
            CHECK(p.items[child].mind.trace[i] == 0.0f);
        }
    }
    pool_free(&p);
    world_free(&w);
}

static void test_child_stays_in_family_without_drift(void)
{
    Creature c;
    family_birth(0.5f, 0.0f, 11, &c);
    CHECK(c.lineage == 77);
    CHECK(c.family_hue == 0.5f);
}

static void test_child_of_two_colours_joins_the_closer_family(void)
{
    /* No mutation, parents of far-apart colours in two families: the child's colour
     * is one parent's, so it must carry that parent's family and not found a new one.
     * The rule before rules 25, still there with mate_mother_body off. */
    Settings s = instant_mating();
    s.mate_mother_body = 0;
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    s.mutation_rate = 0.0f;
    Rng r;
    rng_seed(&r, 11);
    for (int k = 0; k < 40; k++) {
        World w;
        make_world(&w, 8, 8);
        Pool p;
        CHECK(pool_init(&p, 3));
        int a = spawn(&p, &w, 3, 3);
        int t = spawn(&p, &w, 3, 2);
        p.items[a].energy = p.items[t].energy = 100.0f;
        p.items[a].age = p.items[t].age = (uint32_t)s.mate_age;
        p.items[a].genome.g[GENE_HUE] = p.items[a].family_hue = 0.1f;
        p.items[t].genome.g[GENE_HUE] = p.items[t].family_hue = 0.6f;
        p.items[a].lineage = 10;
        p.items[t].lineage = 20;
        p.items[t].mate_wish = 5;
        int child = creature_act(&w, &p, a, (Action){.kind = ACT_MATE, .hold = 1}, &s, &r);
        CHECK(child >= 0);
        uint32_t expected = p.items[child].genome.g[GENE_HUE] == 0.1f ? 10u : 20u;
        CHECK(p.items[child].lineage == expected);
        pool_free(&p);
        world_free(&w);
    }
}

/* With mate_mother_body on (rules 25) a child is its mother's: her family name
 * whatever its colour, and with no mutation her animal, whoever the father
 * is. The mother is the one that chose to mate (B8). */
static void test_child_is_its_mothers_animal(void)
{
    Settings s = instant_mating();
    CHECK(s.mate_mother_body == 1);
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rules */
    s.birth_per_air = 0.0f;
    s.birth_per_plankton = 0.0f;
    s.mate_barrier = 0.0f;   /* any two bodies */
    s.mate_same_kind = 0;    /* and any two animals */
    s.mutation_rate = 0.0f;
    Rng r;
    rng_seed(&r, 12);
    int other_animal = 0, fathers_colour = 0;
    for (int k = 0; k < 200; k++) {
        World w;
        make_world(&w, 8, 8);
        /* Water beside the mother, for a sea child. */
        w.terrain[world_idx(&w, 2, 3)] = TERRAIN_WATER;
        Pool p;
        CHECK(pool_init(&p, 3));
        int a = spawn(&p, &w, 3, 3);
        int t = spawn(&p, &w, 3, 2);
        Creature *mother = &p.items[a], *father = &p.items[t];
        genome_random(&mother->genome, &r, &s);
        genome_random(&father->genome, &r, &s);
        mother->energy = father->energy = 10000.0f;
        mother->health = father->health = 1.0f;
        mother->age = father->age = (uint32_t)s.mate_age;
        mother->genome.g[GENE_HUE] = mother->family_hue = 0.1f;
        father->genome.g[GENE_HUE] = father->family_hue = 0.6f;
        mother->lineage = 100u + (uint32_t)k;
        father->lineage = 1000u + (uint32_t)k;
        father->mate_wish = 5;
        int child = creature_act(&w, &p, a, (Action){.kind = ACT_MATE, .hold = 1}, &s, &r);
        CHECK(child >= 0);
        if (child >= 0) {
            const Creature *c = &p.items[child];
            CHECK(c->mother == mother->id);
            CHECK(c->lineage == mother->lineage);
            CHECK(c->family_hue == mother->family_hue);
            CHECK(creature_role(c) == creature_role(mother));
            CHECK(creature_kind(c) == creature_kind(mother));
            other_animal += creature_kind(father) != creature_kind(mother);
            fathers_colour += c->genome.g[GENE_HUE] == 0.6f;
        }
        pool_free(&p);
        world_free(&w);
    }
    CHECK(other_animal > 100); /* most fathers were another animal */
    CHECK(fathers_colour > 50 && fathers_colour < 150); /* the rest still mixes */
}

/* A close relative of another animal passes from a kinship of 0.75 (rules 25;
 * 0.5 before): the share of all genes and weights that match. */
static void test_relatives_must_be_closer(void)
{
    Settings s = instant_mating();
    CHECK(s.mate_kin_pass == 0.75f);
    s.birth_per_plant = 0.0f;
    s.birth_per_air = 0.0f;
    s.mate_kind_years = 0.0f; /* the whole line from tick 0 */
    const float share[] = {0.60f, 0.70f, 0.80f};
    for (int k = 0; k < 3; k++) {
        World w;
        Pool p;
        int a, b, c;
        Rng r;
        rng_seed(&r, 5);
        same_kind_trio(&w, &p, &a, &b, &c, C_KIN_OTHER_ANIMAL, &s, &r);
        p.items[b].age = 0; /* only the relative is grown */
        /* c is a's twin: move its last weights away until this share is left. */
        for (int i = (int)(share[k] * (float)GENOME_LEN); i < GENOME_LEN; i++) {
            p.items[c].genome.g[i] = p.items[a].genome.g[i] > 0.0f ? -1.0f : 1.0f;
        }
        float kin = genome_kinship(&p.items[a].genome, &p.items[c].genome);
        CHECK(fabsf(kin - share[k]) < 0.01f);
        CHECK(creature_act(&w, &p, c, (Action){.kind = ACT_MATE, .hold = 1}, &s, &r) == -1);
        int child = creature_act(&w, &p, a, (Action){.kind = ACT_MATE, .hold = 1}, &s, &r);
        CHECK((child >= 0) == (share[k] >= 0.75f));
        pool_free(&p);
        world_free(&w);
    }
}

static void test_drifted_child_starts_a_family(void)
{
    /* Every value mutates by a large step, so over these seeds the colour lands
     * both near and far: each child is checked against the side it landed on. */
    Settings s = instant_mating();
    int left = 0, stayed = 0;
    for (uint64_t seed = 1; seed <= 60; seed++) {
        Creature c;
        family_birth(0.5f, 1.0f, seed, &c);
        float d = fabsf(c.genome.g[GENE_HUE] - 0.5f);
        d = d > 0.5f ? 1.0f - d : d;
        if (d > s.family_split) {
            left++;
            CHECK(c.lineage == c.id);
            CHECK(c.family_hue == c.genome.g[GENE_HUE]);
        } else {
            stayed++;
            CHECK(c.lineage == 77);
            CHECK(c.family_hue == 0.5f);
        }
    }
    CHECK(left > 0 && stayed > 0);
}

static void test_rest_costs_less(void)
{
    Settings s = instant_mating();
    Creature resting = {.alive = true, .energy = 100.0f, .health = 1.0f};
    resting.health = creature_max_health(&resting, &s);
    Creature busy = resting;
    resting.current.kind = ACT_REST;
    busy.current.kind = ACT_TURN_LEFT;
    float cost = creature_upkeep_cost(&busy, &s);
    CHECK(creature_upkeep(&resting, &s));
    CHECK(creature_upkeep(&busy, &s));
    CHECK(near(100.0f - busy.energy, cost));
    CHECK(near(100.0f - resting.energy, cost * s.rest_upkeep));
}

static void test_crowd_counts_anyone_near(void)
{
    World w;
    make_world(&w, 16, 16);
    Pool p;
    CHECK(pool_init(&p, 6));
    int c = spawn(&p, &w, 0, 0);
    CHECK(creature_crowd(&w, &p.items[c], 1) == 0); /* it does not count itself */
    spawn(&p, &w, 1, 0);
    spawn(&p, &w, 15, 15); /* diagonal, across the wrap */
    spawn(&p, &w, 2, 0);   /* two away */
    spawn(&p, &w, 3, 0);   /* three away */
    CHECK(creature_crowd(&w, &p.items[c], 1) == 2);
    CHECK(creature_crowd(&w, &p.items[c], 2) == 3);
    CHECK(creature_crowd(&w, &p.items[c], 3) == 4);
    pool_free(&p);
    world_free(&w);
}

static void test_crowd_cost_past_the_free_ones(void)
{
    Settings s = instant_mating();
    s.crowd_upkeep = 0.1f;
    s.crowd_radius = 1;
    s.crowd_free = 1;
    World w;
    make_world(&w, 16, 16);
    Pool p;
    CHECK(pool_init(&p, 4));
    int c = spawn(&p, &w, 5, 5);
    CHECK(creature_crowd_cost(&w, &p.items[c], &s) == 0.0f);
    spawn(&p, &w, 6, 5);
    CHECK(creature_crowd_cost(&w, &p.items[c], &s) == 0.0f); /* the free one */
    spawn(&p, &w, 4, 5);
    CHECK(near(creature_crowd_cost(&w, &p.items[c], &s), 0.1f));
    int stranger = spawn(&p, &w, 5, 4);
    CHECK(near(creature_crowd_cost(&w, &p.items[c], &s), 0.2f));
    /* Relatives or strangers cost the same: the rule never asks. */
    p.items[stranger].genome = p.items[c].genome;
    CHECK(near(creature_crowd_cost(&w, &p.items[c], &s), 0.2f));
    s.crowd_upkeep = 0.0f;
    CHECK(creature_crowd_cost(&w, &p.items[c], &s) == 0.0f);
    pool_free(&p);
    world_free(&w);
}

static void test_crowd_charged_each_tick(void)
{
    Sim sim;
    Settings set;
    make_sim(&sim, &set);
    sim.set.crowd_upkeep = 0.5f;
    sim.set.crowd_radius = 1;
    sim.set.crowd_free = 0;
    /* Those two and the third may stand in different regions. */
    sim.set.cold_upkeep = 0.0f;
    sim.set.heat_upkeep = 0.0f;
    int a = spawn(&sim.pool, &sim.world, 2, 2);
    int b = spawn(&sim.pool, &sim.world, 3, 2);
    int alone = spawn(&sim.pool, &sim.world, 8, 8);
    sim.pool.items[a].energy = 50.0f;
    sim.pool.items[b].energy = 50.0f;
    sim.pool.items[alone].energy = 50.0f;
    sim.pool.items[a].genome = sim.pool.items[alone].genome;
    sim.pool.items[b].genome = sim.pool.items[alone].genome;
    sim_step(&sim);
    CHECK(near(sim.pool.items[alone].energy - sim.pool.items[a].energy, 0.5f));
    CHECK(near(sim.pool.items[alone].energy - sim.pool.items[b].energy, 0.5f));
    sim_free(&sim);
}

/* An adult with a full territory gene and a certain drive, a stranger to the east,
 * facing north, its brain having said to rest. */
static void territory_scene(World *w, Pool *p, Settings *s, int *a, int *t)
{
    fight_scene(w, p, s, a, t); /* t starts ahead: north */
    p->items[*a].age = (uint32_t)s->mate_age;
    p->items[*a].genome.g[GENE_TERRITORY] = 1.0f;
    s->territory_drive = 1.0f;
    s->attack_steepness = 0.0f; /* even odds whatever the sizes */
}

static void test_territory_attacks_a_stranger_beside_it(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 5);
    World w;
    Pool p;
    int a, t;
    territory_scene(&w, &p, &s, &a, &t);
    /* Moved to the east: a must turn to reach it. */
    w.occupant[world_idx(&w, 3, 2)] = -1;
    p.items[t].x = 4;
    p.items[t].y = 3;
    w.occupant[world_idx(&w, 4, 3)] = t;
    float health = p.items[t].health;
    /* The clock moves on: since rules 14 the drive first warns, and strikes
     * only once territory_grace ticks have passed with the stranger still there. */
    for (int k = 0; k < 20; k++) {
        p.now = (uint32_t)k;
        creature_act(&w, &p, a, (Action){.kind = ACT_REST, .hold = 1}, &s, &r);
    }
    CHECK(p.items[t].health < health);
    CHECK(p.items[a].heading == HEADING_EAST);
    pool_free(&p);
    world_free(&w);
}

static void test_territory_spares_relatives(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 5);
    World w;
    Pool p;
    int a, t;
    territory_scene(&w, &p, &s, &a, &t);
    p.items[t].genome = p.items[a].genome;
    float energy = p.items[a].energy;
    for (int k = 0; k < 20; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_REST, .hold = 1}, &s, &r);
    }
    CHECK(p.items[t].health == creature_max_health(&p.items[t], &s));
    CHECK(p.items[a].energy == energy); /* no swing, so nothing paid */
    CHECK(p.items[a].heading == HEADING_NORTH); /* it did not turn either */
    pool_free(&p);
    world_free(&w);
}

static void test_territory_follows_the_gene_and_age(void)
{
    Settings s = instant_mating();
    Rng r;
    rng_seed(&r, 5);
    World w;
    Pool p;
    int a, t;
    territory_scene(&w, &p, &s, &a, &t);
    float health = p.items[t].health;
    /* Gene 0: it never fires. */
    p.items[a].genome.g[GENE_TERRITORY] = 0.0f;
    for (int k = 0; k < 50; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_REST, .hold = 1}, &s, &r);
    }
    CHECK(p.items[t].health == health);
    /* A full gene on the young: not yet. */
    p.items[a].genome.g[GENE_TERRITORY] = 1.0f;
    p.items[a].age = 0;
    for (int k = 0; k < 50; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_REST, .hold = 1}, &s, &r);
    }
    CHECK(p.items[t].health == health);
    pool_free(&p);
    world_free(&w);
}

static void test_territory_gene_costs_upkeep(void)
{
    Settings s = instant_mating();
    Creature c = {.alive = true};
    float bare = creature_upkeep_cost(&c, &s);
    c.genome.g[GENE_TERRITORY] = 1.0f;
    CHECK(near(creature_upkeep_cost(&c, &s) - bare, s.territory_upkeep));
}

static void test_territory_does_not_stop_a_chosen_mating(void)
{
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 5);
    World w;
    Pool p;
    make_world(&w, 8, 8);
    CHECK(pool_init(&p, 3));
    int a = spawn(&p, &w, 3, 3);
    int t = spawn(&p, &w, 3, 2);
    make_stranger(&p.items[t]);
    p.items[a].energy = p.items[t].energy = 100.0f;
    p.items[a].age = p.items[t].age = (uint32_t)s.mate_age;
    p.items[a].genome.g[GENE_TERRITORY] = 1.0f;
    p.items[t].mate_wish = 5;
    s.territory_drive = 1.0f;
    int child = creature_act(&w, &p, a, (Action){.kind = ACT_MATE, .hold = 1}, &s, &r);
    CHECK(child >= 0);
    pool_free(&p);
    world_free(&w);
}

static void test_attack_spares_similar_colours(void)
{
    Settings s = instant_mating();
    World w;
    Pool p;
    int a, t;
    fight_scene(&w, &p, &s, &a, &t); /* strangers by genes: only colour differs below */
    p.items[a].genome.g[GENE_HUE] = 0.5f;
    p.items[t].genome.g[GENE_HUE] = 0.5f + s.colour_peace / 2.0f;
    CHECK(creature_attack_target(&w, &p, a, &s) == -1);
    p.items[t].genome.g[GENE_HUE] = 0.5f + s.colour_peace * 2.0f;
    CHECK(creature_attack_target(&w, &p, a, &s) == t);
    /* Round the wheel: 0.98 and 0.01 look alike. */
    p.items[a].genome.g[GENE_HUE] = 0.98f;
    p.items[t].genome.g[GENE_HUE] = 0.01f;
    CHECK(creature_attack_target(&w, &p, a, &s) == -1);
    /* The instinct meets the same test. */
    s.territory_drive = 1.0f;
    p.items[a].age = (uint32_t)s.mate_age;
    p.items[a].genome.g[GENE_TERRITORY] = 1.0f;
    Rng r;
    rng_seed(&r, 5);
    float health = p.items[t].health;
    for (int k = 0; k < 30; k++) {
        creature_act(&w, &p, a, (Action){.kind = ACT_REST, .hold = 1}, &s, &r);
    }
    CHECK(p.items[t].health == health);
    pool_free(&p);
    world_free(&w);
}

/* ---- deep sleep ---- */

/* A tick asleep costs sleep_upkeep's share of a busy tick's upkeep, ageing
 * included, and of the summer heat; the creature still ages. */
static void test_sleep_costs_little(void)
{
    Settings s = instant_mating();
    Creature asleep = {.alive = true, .energy = 100.0f, .age = 40};
    asleep.health = creature_max_health(&asleep, &s);
    Creature busy = asleep;
    asleep.current.kind = ACT_SLEEP;
    asleep.hibernating = 1; /* the cheap rate is hibernation's; a nap pays rest's */
    busy.current.kind = ACT_TURN_LEFT;
    float cost = creature_upkeep_cost(&busy, &s);
    CHECK(creature_upkeep(&asleep, &s));
    CHECK(creature_upkeep(&busy, &s));
    CHECK(near(100.0f - busy.energy, cost));
    CHECK(near(100.0f - asleep.energy, cost * s.sleep_upkeep));
    CHECK(asleep.age == 41);
    CHECK(asleep.sleep_ticks == 1); /* counted while asleep */
    CHECK(busy.sleep_ticks == 0);
    CHECK(s.sleep_upkeep > 0.0f && s.sleep_upkeep < s.rest_upkeep);

    /* The summer sun: the same share. */
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 1));
    Creature *c = &p.items[spawn(&p, &w, 3, 3)];
    c->current.kind = ACT_SLEEP;
    c->hibernating = 1;
    CHECK(near(creature_heat_cost(&w, c, &s, SEASON_SUMMER),
               s.summer_heat_upkeep * s.sleep_upkeep));
    c->hibernating = 0; /* a nap pays the sun in full, as resting does */
    CHECK(near(creature_heat_cost(&w, c, &s, SEASON_SUMMER), s.summer_heat_upkeep));
    c->hibernating = 1;
    CHECK(creature_heat_cost(&w, c, &s, SEASON_WINTER) == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* Asleep, a creature does nothing outside its own body: in spring beside a
 * willing adult it neither mates nor starts wishing to, and it does not move,
 * bite or attack, nor turn on a stranger beside it. It still carries a seed and
 * gains move points. */
static void test_sleeper_does_nothing(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = instant_mating();
    s.birth_per_plant = 0.0f; /* about mating itself, not the birth rule */
    s.birth_per_air = 0.0f; /* nor the flyers' brake */
    Rng r;
    rng_seed(&r, 12);
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.items[b].genome = p.items[a].genome; /* no barrier between them */
    p.in_season = true;
    p.items[b].mate_wish = (uint16_t)s.mate_window; /* willing */
    Creature *c = &p.items[a];
    c->current = (Action){.kind = ACT_SLEEP, .hold = 50};
    c->move_points = 0.0f;
    c->gut_ticks = 5;
    int ahead = world_idx(&w, 3, 2);
    w.veg[ahead] = VEG_MAX;
    w.veg[world_idx(&w, 3, 3)] = VEG_MAX;
    float energy = c->energy;
    Action sleep = {.kind = ACT_SLEEP, .hold = 50};
    CHECK(creature_act(&w, &p, a, sleep, &s, &r) == -1);
    CHECK(p.count == 2);
    CHECK(c->mate_wish == 0);
    CHECK(c->x == 3 && c->y == 3 && c->heading == HEADING_NORTH);
    CHECK(c->energy == energy); /* no bite, no attack paid for */
    CHECK(w.veg[ahead] == VEG_MAX && w.veg[world_idx(&w, 3, 3)] == VEG_MAX);
    CHECK(near(c->move_points, creature_speed(c, &s)));
    CHECK(c->gut_ticks == 4);
    /* The willing neighbour finds no partner in it, even one with a wish left
     * over from before it fell asleep. */
    c->mate_wish = 3;
    CHECK(creature_act(&w, &p, b, (Action){.kind = ACT_MATE, .hold = 1}, &s, &r) == -1);
    CHECK(p.count == 2);
    pool_free(&p);
    world_free(&w);

    /* A territorial adult asleep with a stranger beside it leaves it alone. */
    s = instant_mating();
    int t;
    territory_scene(&w, &p, &s, &a, &t);
    p.items[a].current = (Action){.kind = ACT_SLEEP, .hold = 50};
    float health = p.items[t].health;
    for (int k = 0; k < 20; k++) {
        creature_act(&w, &p, a, sleep, &s, &r);
    }
    CHECK(p.items[t].health == health);
    CHECK(p.items[t].hits_taken == 0);
    pool_free(&p);
    world_free(&w);
}

/* A sleeper feels only its own body and the time of year: everything it would
 * see, smell or have beside it reads 0. */
static void test_sleeper_senses_only_inside(void)
{
    Settings s = instant_mating();
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 4));
    p.in_season = true;
    p.season = SEASON_SPRING;
    p.year_phase = 0.1f;
    int c = spawn(&p, &w, 3, 3); /* heading north */
    Creature *me = &p.items[c];
    me->genome.g[GENE_SIGHT] = 1.0f;
    me->energy = s.mate_threshold / 3.0f;
    me->health = creature_max_health(me, &s) * 0.6f;
    me->age = 77;
    me->memory[0] = 0.5f;
    me->memory[2] = -0.25f;
    /* A twin ahead, a stranger to the left, plants and carrion around. */
    int twin = spawn(&p, &w, 3, 2);
    p.items[twin].genome = me->genome;
    int stranger = spawn(&p, &w, 2, 3);
    for (int i = 0; i < GENOME_LEN; i++) {
        p.items[stranger].genome.g[i] = me->genome.g[i] + 2.0f;
    }
    w.veg[world_idx(&w, 4, 3)] = VEG_MAX;
    w.veg[world_idx(&w, 3, 2)] = VEG_MAX;
    w.scent[world_idx(&w, 2, 3)] = 5.0f;

    Senses awake, asleep;
    me->current.kind = ACT_REST;
    creature_sense(&w, &p, c, &s, &awake);
    me->current.kind = ACT_SLEEP;
    creature_sense(&w, &p, c, &s, &asleep);

    /* Awake, the outside is there to sense: the test means something. */
    CHECK(awake.v[SENSE_BLOCKED] == 1.0f);
    CHECK(awake.v[SENSE_KIN_NEAR] > 0.0f && awake.v[SENSE_STRANGERS_NEAR] > 0.0f);
    CHECK(awake.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_SEEN] > 0.0f);
    CHECK(awake.v[SENSE_VIEWS + VIEW_RIGHT * VIEW_VALUES + VIEW_PLANT] > 0.0f);
    CHECK(awake.v[SENSE_VIEWS + VIEW_LEFT * VIEW_VALUES + VIEW_CARRION] > 0.0f);
    CHECK(awake.v[SENSE_REACH_FOOD] == 1.0f);

    for (int k = 0; k < VIEW_COUNT * VIEW_VALUES; k++) {
        CHECK(asleep.v[SENSE_VIEWS + k] == 0.0f);
    }
    CHECK(asleep.v[SENSE_REACH_FOOD] == 0.0f);
    CHECK(asleep.v[SENSE_BLOCKED] == 0.0f);
    CHECK(asleep.v[SENSE_KIN_NEAR] == 0.0f);
    CHECK(asleep.v[SENSE_STRANGERS_NEAR] == 0.0f);
    const int inside[] = {SENSE_ENERGY, SENSE_AGE, SENSE_SIZE, SENSE_DIET,
                          SENSE_HUNGER, SENSE_PAIN, SENSE_SEASON,
                          SENSE_YEAR_SIN, SENSE_YEAR_COS, SENSE_MEMORY,
                          SENSE_MEMORY + 1, SENSE_MEMORY + 2};
    for (size_t k = 0; k < sizeof(inside) / sizeof(inside[0]); k++) {
        CHECK(asleep.v[inside[k]] == awake.v[inside[k]]);
    }
    CHECK(asleep.v[SENSE_HUNGER] > 0.0f && asleep.v[SENSE_PAIN] > 0.0f);
    CHECK(asleep.v[SENSE_SEASON] == 1.0f);
    pool_free(&p);
    world_free(&w);
}

/* A bite on a sleeper lands in full, and then it is awake: resting with no hold
 * left, so its brain chooses on its next turn. A second hit in the same tick
 * finds it already awake and changes nothing more, and a hit on a creature that
 * is awake leaves what it is doing alone. */
static void test_bitten_sleeper_wakes(void)
{
    Settings s = instant_mating();
    uncapped_fights(&s); /* about waking, with whole hits (rules 14) */
    s.attack_steepness = 16.0f;
    Rng r;
    rng_seed(&r, 3);
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 3));
    /* The sleeper, with an attacker south of it facing north and a second east
     * of it facing west. */
    int t = spawn(&p, &w, 3, 2);
    int a = spawn(&p, &w, 3, 3);
    int b = spawn(&p, &w, 4, 2);
    make_stranger(&p.items[t]);
    p.items[b].heading = HEADING_WEST;
    for (int k = 0; k < 3; k++) {
        p.items[k].energy = 100.0f;
        p.items[k].health = creature_max_health(&p.items[k], &s);
    }
    Creature *sleeper = &p.items[t];
    p.items[b].genome.g[GENE_SIZE] = 1.0f;
    p.items[a].genome.g[GENE_SIZE] = 1.0f; /* far larger: almost always hits */
    sleeper->genome.g[GENE_SIZE] = 0.0f;
    sleeper->current = (Action){.kind = ACT_SLEEP, .hold = 500};
    sleeper->hold_left = 400;
    sleeper->sleep_ticks = 100;
    sleeper->hibernating = 1; /* a hibernation ends on a bite like a nap */
    /* Three hits must land and leave it alive: about waking, not damage. */
    s.bite_damage = 6.0f;
    float health = sleeper->health;
    Action attack = {.kind = ACT_ATTACK, .hold = 1};
    for (int k = 0; k < 5 && sleeper->hits_taken == 0; k++) {
        creature_act(&w, &p, a, attack, &s, &r);
    }
    CHECK(sleeper->hits_taken == 1);
    CHECK(near(sleeper->health, health - s.bite_damage * 1.5f)); /* in full */
    CHECK(sleeper->current.kind == ACT_REST);
    CHECK(sleeper->hold_left == 0);
    CHECK(sleeper->hibernating == 0);
    /* Ended by the Sim, which notes the sleep once it sees it over. */
    CHECK(sleeper->sleep_ticks == 100);
    for (int k = 0; k < 5 && sleeper->hits_taken == 1; k++) {
        creature_act(&w, &p, b, attack, &s, &r);
    }
    CHECK(sleeper->hits_taken == 2);
    CHECK(sleeper->current.kind == ACT_REST && sleeper->hold_left == 0);
    CHECK(sleeper->sleep_ticks == 100);

    /* Awake and busy: it stays awake and keeps its action, but since the fight
     * state (rules 14) a hit ends what it was holding, so its brain chooses
     * again on its next turn and can answer the fight. */
    sleeper->current = (Action){.kind = ACT_MOVE, .hold = 5};
    sleeper->hold_left = 3;
    for (int k = 0; k < 5 && sleeper->hits_taken == 2; k++) {
        creature_act(&w, &p, a, attack, &s, &r);
    }
    CHECK(sleeper->hits_taken == 3);
    CHECK(sleeper->current.kind == ACT_MOVE && sleeper->hold_left == 0);
    pool_free(&p);
    world_free(&w);
}

/* Courtship (B9): with court_ticks 3, two partners side by side, both
 * choosing to mate tick after tick, have their child on the third tick and
 * not before; a tick apart starts the courtship again. */
static void test_courtship(void)
{
    World w;
    Pool p;
    int a, b;
    Settings s = settings_default();
    CHECK(s.court_ticks == 3);
    s.birth_per_plant = 0.0f;
    s.birth_per_air = 0.0f;
    Rng r;
    rng_seed(&r, 5);
    Action mate = {.kind = ACT_MATE, .hold = 1};
    adult_pair(&w, &p, &a, &b, &s, &r);
    p.now = 100;
    /* a wishes first: nobody to court yet. */
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    /* b finds a: the first tick of courting. */
    CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
    CHECK(p.items[b].court_ticks == 1);
    CHECK(p.items[b].court_with == p.items[a].id);
    p.now++;
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
    CHECK(p.items[b].court_ticks == 2);
    CHECK(p.count == 2);
    /* A tick missed: it starts again. */
    p.now += 2;
    CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1);
    CHECK(p.items[a].court_ticks == 1);
    CHECK(creature_act(&w, &p, b, mate, &s, &r) == -1);
    CHECK(p.items[b].court_ticks == 1);
    for (int k = 0; k < 2; k++) {
        p.now++;
        CHECK(creature_act(&w, &p, a, mate, &s, &r) == -1 || k == 1);
        if (p.count == 3) {
            break;
        }
        int child = creature_act(&w, &p, b, mate, &s, &r);
        CHECK(k == 1 ? child >= 0 || p.count == 3 : child == -1);
    }
    CHECK(p.count == 3);
    /* The child ends the courtship, for both. */
    CHECK(p.items[a].court_ticks == 0 && p.items[b].court_ticks == 0);
    pool_free(&p);
    world_free(&w);
}

/* B8: a young one senses which way its living mother is, and how near; an
 * adult, an orphan, or one beside her senses no way. */
static void test_mother_senses(void)
{
    Settings s = instant_mating();
    CHECK(SENSE_MOTHER_AHEAD == SENSE_MOTHER_LEFT + 1);
    CHECK(SENSE_MOTHER_RIGHT == SENSE_MOTHER_LEFT + 2);
    World w;
    make_world(&w, 64, 64);
    Pool p;
    CHECK(pool_init(&p, 4));
    int mom = spawn(&p, &w, 30, 25);
    int kid = spawn(&p, &w, 30, 30);
    Creature *c = &p.items[kid];
    c->heading = HEADING_NORTH;
    c->age = 0;
    c->mother = p.items[mom].id;
    c->mother_slot = mom;
    Senses in;
    creature_sense(&w, &p, kid, &s, &in);
    CHECK(in.v[SENSE_MOTHER_AHEAD] == 1.0f);
    CHECK(in.v[SENSE_MOTHER_LEFT] == 0.0f && in.v[SENSE_MOTHER_RIGHT] == 0.0f);
    CHECK(near(in.v[SENSE_MOTHER_NEAR], 1.0f - 5.0f / 16.0f));
    c->heading = HEADING_EAST; /* she is now to its left */
    creature_sense(&w, &p, kid, &s, &in);
    CHECK(in.v[SENSE_MOTHER_LEFT] == 1.0f && in.v[SENSE_MOTHER_AHEAD] == 0.0f);
    /* Grown up: the family bond, at family_bond of the pull, and the
     * nearness as before (rules 16). */
    c->age = (uint32_t)s.mate_age;
    creature_sense(&w, &p, kid, &s, &in);
    CHECK(near(in.v[SENSE_MOTHER_LEFT], s.family_bond));
    CHECK(near(in.v[SENSE_MOTHER_NEAR], 1.0f - 5.0f / 16.0f));
    /* Grown, with her in water and it on land: no bond felt. */
    w.terrain[world_idx(&w, 30, 25)] = TERRAIN_WATER;
    creature_sense(&w, &p, kid, &s, &in);
    CHECK(in.v[SENSE_MOTHER_LEFT] == 0.0f && in.v[SENSE_MOTHER_NEAR] == 0.0f);
    w.terrain[world_idx(&w, 30, 25)] = TERRAIN_SOIL;
    /* With the bond at 0: no mother sense, as before rules 16. */
    s.family_bond = 0.0f;
    creature_sense(&w, &p, kid, &s, &in);
    CHECK(in.v[SENSE_MOTHER_LEFT] == 0.0f && in.v[SENSE_MOTHER_NEAR] == 0.0f);
    /* Young, but her slot holds someone else: an orphan. */
    c->age = 0;
    c->mother = p.items[mom].id + 100;
    creature_sense(&w, &p, kid, &s, &in);
    CHECK(in.v[SENSE_MOTHER_LEFT] == 0.0f && in.v[SENSE_MOTHER_NEAR] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* Rules 16, the herd: a relative two cells or more away pulls the way it lies,
 * fading with distance; a stranger does not; one beside it is counted but does
 * not pull; and a relative seen running from an attack passes on part of its
 * fear and the place, as a call does. */
static void test_herd_senses(void)
{
    Settings s = instant_mating();
    s.herd_cells = 10; /* below the longest sight's 15 cells: the cap holds */
    CHECK(SENSE_HERD_AHEAD == SENSE_HERD_LEFT + 1);
    CHECK(SENSE_HERD_RIGHT == SENSE_HERD_LEFT + 2);
    World w;
    make_world(&w, 64, 64);
    Pool p;
    CHECK(pool_init(&p, 4));
    int me = spawn(&p, &w, 30, 30);
    int kin = spawn(&p, &w, 30, 26); /* 4 cells north */
    p.items[kin].genome = p.items[me].genome;
    Creature *c = &p.items[me];
    c->heading = HEADING_NORTH;
    c->genome.g[GENE_SIGHT] = 1.0f; /* the longest sight: reach herd_cells */
    p.items[kin].genome.g[GENE_SIGHT] = 1.0f;
    CHECK(creature_herd_reach(c, 1.0f, &s) == s.herd_cells);
    Senses in;
    creature_sense(&w, &p, me, &s, &in);
    float weight = 1.0f - 4.0f / (float)(s.herd_cells + 1);
    CHECK(near(in.v[SENSE_HERD_AHEAD], weight));
    CHECK(in.v[SENSE_HERD_LEFT] == 0.0f && in.v[SENSE_HERD_RIGHT] == 0.0f);
    CHECK(near(in.v[SENSE_HERD_COUNT], 1.0f / 8.0f));
    c->heading = HEADING_EAST; /* the relative is now to its left */
    creature_sense(&w, &p, me, &s, &in);
    CHECK(near(in.v[SENSE_HERD_LEFT], weight) && in.v[SENSE_HERD_AHEAD] == 0.0f);
    c->heading = HEADING_SOUTH; /* straight behind: read on the right */
    creature_sense(&w, &p, me, &s, &in);
    CHECK(near(in.v[SENSE_HERD_RIGHT], weight) && in.v[SENSE_HERD_LEFT] == 0.0f);
    c->heading = HEADING_EAST;
    /* A stranger instead: nothing. */
    for (int i = 0; i < GENOME_LEN; i++) {
        p.items[kin].genome.g[i] += 0.3f; /* every gene far from its own */
    }
    creature_sense(&w, &p, me, &s, &in);
    CHECK(in.v[SENSE_HERD_LEFT] == 0.0f && in.v[SENSE_HERD_COUNT] == 0.0f);
    /* A stranger that looks like it: one of its herd too. */
    for (int i = 0; i < GENE_TRAITS; i++) {
        p.items[kin].genome.g[i] = c->genome.g[i];
    }
    creature_sense(&w, &p, me, &s, &in);
    CHECK(near(in.v[SENSE_HERD_LEFT], weight));
    s.herd_alike = 1.5f; /* family only */
    creature_sense(&w, &p, me, &s, &in);
    CHECK(in.v[SENSE_HERD_LEFT] == 0.0f);
    /* A relative beside it (the stranger still there): counted, no pull. */
    kin = spawn(&p, &w, 31, 30);
    p.items[kin].genome = c->genome;
    creature_sense(&w, &p, me, &s, &in);
    CHECK(in.v[SENSE_HERD_LEFT] == 0.0f && in.v[SENSE_HERD_AHEAD] == 0.0f &&
          in.v[SENSE_HERD_RIGHT] == 0.0f);
    CHECK(near(in.v[SENSE_HERD_COUNT], 1.0f / 8.0f));
    /* It remembers an attack but stands: nothing passes (herd_fear_running,
     * 2026-12-13); as before with the setting off. */
    p.items[kin].danger = 0.8f;
    p.items[kin].danger_x = 40;
    p.items[kin].danger_y = 31;
    p.items[kin].current.kind = ACT_REST;
    creature_sense(&w, &p, me, &s, &in);
    CHECK(in.warned == 0.0f);
    s.herd_fear_running = 0;
    s.herd_fear_sight = 0;
    creature_sense(&w, &p, me, &s, &in);
    CHECK(near(in.warned, 0.8f * s.herd_fear_share));
    s.herd_fear_running = 1;
    s.herd_fear_sight = 1;
    /* It runs from an attack: the fear passes on, at herd_fear_share times
     * how clearly it is seen (alarm_sight). */
    p.items[kin].current.kind = ACT_MOVE;
    creature_sense(&w, &p, me, &s, &in);
    float clear = alarm_sight(&w, c, 31, 30, p.light, &s);
    CHECK(clear > 0.0f);
    CHECK(near(in.warned, 0.8f * clear * s.herd_fear_share));
    CHECK(in.warned_x == 40 && in.warned_y == 31);
    /* Running behind it, it is seen less clearly: less fear passes. */
    c->heading = HEADING_WEST;
    creature_sense(&w, &p, me, &s, &in);
    CHECK(in.warned < 0.8f * clear * s.herd_fear_share);
    c->heading = HEADING_EAST;
    /* Below herd_fear_min, or with the share at 0: nothing passes. */
    p.items[kin].danger = s.herd_fear_min * 0.5f;
    creature_sense(&w, &p, me, &s, &in);
    CHECK(in.warned == 0.0f);
    p.items[kin].danger = 0.8f;
    s.herd_fear_share = 0.0f;
    creature_sense(&w, &p, me, &s, &in);
    CHECK(in.warned == 0.0f);
    /* Across the shoreline: the relative beside it stands in water, it on
     * land, so it is not felt at all (rules 16, 2026-12-12). */
    w.terrain[world_idx(&w, 31, 30)] = TERRAIN_WATER;
    creature_sense(&w, &p, me, &s, &in);
    CHECK(in.v[SENSE_HERD_COUNT] == 0.0f);
    w.terrain[world_idx(&w, 31, 30)] = TERRAIN_SOIL;
    /* The sense off: nothing at all. */
    s.herd_cells = 0;
    creature_sense(&w, &p, me, &s, &in);
    CHECK(in.v[SENSE_HERD_COUNT] == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* B8: fear is felt as kept, rises to a hunter seen ahead that is not kin, and
 * fades by fear_fade a tick; time awake counts up and is felt as a share of a
 * day, and asleep it starts again; home pulls as hard as it is tired. */
static void test_fear_tired_home(void)
{
    Settings s = instant_mating();
    World w;
    make_world(&w, 64, 64);
    Pool p;
    CHECK(pool_init(&p, 4));
    int a = spawn(&p, &w, 30, 30);
    Creature *c = &p.items[a];
    c->heading = HEADING_NORTH;
    c->fear = 0.5f;
    Senses in;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(in.v[SENSE_FEAR] == 0.5f);
    creature_upkeep(c, &s);
    CHECK(near(c->fear, 0.5f * s.fear_fade));
    /* A hunter two cells ahead, of another family. */
    c->fear = 0.0f;
    int h = spawn(&p, &w, 30, 28);
    Rng r;
    rng_seed(&r, 9);
    genome_random(&p.items[h].genome, &r, &s);
    p.items[h].genome.g[GENE_MEAT] = 1.0f;
    p.items[h].genome.g[GENE_LEAF] = 0.0f;
    p.items[h].genome.g[GENE_FRUIT] = 0.0f;
    CHECK(creature_is_hunter(&p.items[h]));
    creature_sense(&w, &p, a, &s, &in);
    CHECK(in.v[SENSE_FEAR] > 0.0f);
    /* Awake, then asleep: fed, so upkeep does not starve it. */
    c = &p.items[a];
    c->energy = 1000.0f;
    c->health = 10.0f;
    c->awake = 0;
    for (int k = 0; k < s.ticks_per_day / 2; k++) {
        creature_upkeep(c, &s);
    }
    CHECK(c->awake == (uint16_t)(s.ticks_per_day / 2));
    creature_sense(&w, &p, a, &s, &in);
    CHECK(near(in.v[SENSE_TIRED], (float)(s.ticks_per_day / 2) / (float)s.ticks_per_day));
    /* Home behind it to the right, felt as its tiredness. */
    c->home_known = 1;
    c->home_x = 35;
    c->home_y = 31;
    creature_sense(&w, &p, a, &s, &in);
    CHECK(near(in.v[SENSE_HOME_RIGHT], in.v[SENSE_TIRED]));
    CHECK(in.v[SENSE_HOME_LEFT] == 0.0f && in.v[SENSE_HOME_AHEAD] == 0.0f);
    /* Asleep, it is paid back sleep_recovery ticks a tick, down to 0. */
    c->current.kind = ACT_SLEEP;
    c->hold_left = 5;
    uint16_t before = c->awake;
    creature_upkeep(c, &s);
    CHECK(c->awake == before - s.sleep_recovery);
    for (int k = 0; k < s.ticks_per_day; k++) {
        creature_upkeep(c, &s);
    }
    CHECK(c->awake == 0);
    pool_free(&p);
    world_free(&w);
}

/* The confusion effect (2026-12-13): a strike's chance scales with how few
 * relatives are round the target; a strike from the air gains more. */
static void test_exposure(void)
{
    Settings s = settings_default();
    s.exposed_bonus = 0.0f;
    s.herd_guard = 0.0f;
    s.dive_exposed_bonus = 2.0f;
    CHECK(creature_exposure(0.0f, false, &s) == 1.0f); /* on the ground: no change */
    CHECK(creature_exposure(0.0f, true, &s) == 3.0f);  /* alone, from the air */
    CHECK(creature_exposure(1.0f, true, &s) == 1.0f);  /* surrounded */
    CHECK(near(creature_exposure(0.5f, true, &s), 2.0f));
    s.exposed_bonus = 1.0f;
    s.herd_guard = 0.5f;
    CHECK(creature_exposure(0.0f, false, &s) == 2.0f);
    CHECK(near(creature_exposure(1.0f, false, &s), 0.5f));
    s.herd_guard = 1.0f;
    s.exposed_bonus = 0.0f;
    CHECK(creature_exposure(1.0f, false, &s) == 0.0f); /* never below 0 */
}

int main(void)
{
    test_stillness_hides();
    test_surprise_needs_an_unaware_target();
    CHECK(brain_register(&BRAIN_SCRIPT));
    test_pool_slots_and_ids();
    test_shade_is_near_a_big_leaf_tree();
    test_heat_only_in_summer_sun();
    test_spawn_needs_free_soil();
    test_move_wraps();
    test_move_blocked_turns_aside();
    test_move_points_cap();
    test_leftover_step_walks_at_its_speed();
    test_leaf_bite_leaves_the_root();
    test_colour_match_hides_and_mismatch_shows();
    test_hidden_creature_in_the_view();
    test_big_body_gains_in_cold_loses_in_heat();
    test_small_body_gains_where_poor();
    test_legs_cross_marsh_and_sand_cheaper_cost_elsewhere();
    test_swim_crosses_shallow_cheaper_cost_elsewhere();
    test_shallow_can_be_stood_on();
    test_digestion_tradeoff();
    test_no_creature_best_everywhere();
    test_move_blocked_by_creature_turns_aside();
    test_move_blocked_turns_back();
    test_move_shut_in();
    test_move_blocked_without_a_point();
    test_turns();
    test_bite();
    test_mate_needs_both();
    test_courtship();
    test_mother_senses();
    test_herd_senses();
    test_fear_tired_home();
    test_mate_reach();
    test_mate_by_kin();
    test_mate_same_kind();
    test_barrier_stops_different_parents();
    test_barrier_ignores_weights();
    test_founders_can_mate_at_default();
    test_mate_costs_both_parents();
    test_mate_needs_adults();
    test_child_surname_from_a_parent();
    test_mate_no_room();
    test_pool_full_counts_refused();
    test_senses_ready_and_alike();
    test_season_drives_fed_adults();
    test_season_leaves_the_action();
    test_out_of_season_needs_a_choice();
    test_senses_season();
    test_senses_day();
    test_vision_in_the_dark();
    test_dark_view_sees_beside();
    test_view_sees_a_fight();
    test_view_alone_and_hurt();
    test_kin_hit_sense();
    test_blind_mask_zeroes();
    test_hears_kin_call();
    test_stranger_call_and_reach();
    test_dead_caller_not_heard();
    test_child_starts_blank();
    test_senses_blocked();
    test_view_clarity_falls_smoothly();
    test_kinship_cache();
    test_view_plant_nearer_is_stronger();
    test_view_many_far_like_one_near();
    test_view_rock_and_creatures_hide();
    test_view_wraps_at_edge();
    test_reach_food_sense();
    test_good_meal_remembered();
    test_place_sense_sides();
    test_place_on_it_and_fading();
    test_place_span_and_price();
    test_plant_view_sees_only_food();
    test_senses_how_recently_fed();
    test_empty_bite_costs();
    test_plant_eater_cap();
    test_births_that_answer_crowding();
    test_plants_set_the_capacity();
    test_fruit_tree_has_no_leaves_to_eat();
    test_bare_leaves_cannot_be_bitten();
    test_leaf_bite_harms_plant();
    test_fruit_bite_carries_seed();
    test_gut_keeps_first_seed();
    test_dung_seed_sprouts_far_away_with_a_start();
    test_gut_seed_lost_on_death();
    test_hunter_compares_larger_plant_gene();
    test_cap_by_level();
    test_sense();
    test_level();
    test_bite_carrion();
    test_attack_chance();
    test_attacks_hit_half_the_time();
    test_food_under_a_creature();
    test_slow_creature();
    test_view_sees_creature();
    test_view_limits();
    test_starved_creature_dies();
    test_killed_creature_leaves_carrion();
    test_digestion_costs();
    test_old_age();
    test_upkeep_rises_with_age();
    test_how_far_aged();
    test_slow_ageing_pays_later();
    test_no_fixed_death_age();
    test_ageing_cost_stays_finite();
    test_hold_then_rest();
    test_floor_restocks();
    test_full_pool_runs();
    test_bad_brain_name();
    test_hit_takes_health_not_energy();
    test_zero_energy_loses_health_slowly();
    test_death_only_at_zero_health();
    test_healing_costs_energy();
    test_no_healing_when_starving();
    test_prey_can_fight_back();
    test_attack_needs_a_target_ahead();
    test_bite_never_attacks();
    test_odds_rise_with_others();
    test_others_counts_distinct_recent();
    test_hits_fill_the_ring_and_wrap();
    test_rule_never_asks_who_is_related();
    test_death_causes_counted();
    test_age_limit_is_its_own_cause();
    test_born_at_full_health();
    test_armour_reduces_damage();
    test_weapon_raises_damage();
    test_both_cost_upkeep();
    test_damage_never_below_zero();
    test_growth_needs_surplus();
    test_growth_follows_gene();
    test_growth_keeps_health_share();
    test_no_top_size();
    test_fed_giant_lives_four_years();
    test_big_bites_more();
    test_bite_steps_any_size();
    test_senses_handle_any_size();
    test_memory_persists();
    test_memory_from_a_bad_brain_is_held();
    test_child_memory_starts_empty();
    test_senses_hunger_pain_near();
    test_random_sense_is_seeded();
    test_attack_spares_close_relatives();
    test_child_stays_in_family_without_drift();
    test_child_of_two_colours_joins_the_closer_family();
    test_child_is_its_mothers_animal();
    test_relatives_must_be_closer();
    test_drifted_child_starts_a_family();
    test_rest_costs_less();
    test_crowd_counts_anyone_near();
    test_crowd_cost_past_the_free_ones();
    test_crowd_charged_each_tick();
    test_territory_attacks_a_stranger_beside_it();
    test_territory_spares_relatives();
    test_territory_follows_the_gene_and_age();
    test_territory_gene_costs_upkeep();
    test_territory_does_not_stop_a_chosen_mating();
    test_attack_spares_similar_colours();
    test_sleep_costs_little();
    test_sleeper_does_nothing();
    test_sleeper_senses_only_inside();
    test_bitten_sleeper_wakes();
    test_hunter_bite_strikes_a_stranger();
    test_exposure();
    TEST_SUMMARY();
}
