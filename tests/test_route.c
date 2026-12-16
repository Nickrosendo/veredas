/* route: the season routes (the goals that last plan, section 4) and the way
 * round water and rock (design C). Season places are noted by calling
 * route_note as the Sim does after everyone acts; the way is walked by
 * stepping a creature along the headings route_way gives. */
#include "test.h"

#include <stdio.h>  /* snprintf */
#include <string.h> /* memset */

#include "brain.h"
#include "brain_script.h"
#include "genome.h"
#include "goal.h"
#include "route.h"
#include "sim.h"

#define SIDE 64

static void make_sim(Sim *sim)
{
    Settings set = settings_default();
    snprintf(set.brain_name, sizeof(set.brain_name), "script");
    set.start_share = 0.0f;
    set.founders_per_sea_cell = 0.0f;
    set.min_creatures = 0;
    CHECK(sim_init(sim, &set, 7, SIDE, SIDE));
    if (sim->world.terrain == NULL) {
        return;
    }
    for (int i = 0; i < SIDE * SIDE; i++) {
        sim->world.terrain[i] = TERRAIN_SOIL;
        sim->world.veg[i] = 0;
    }
}

static int spawn_at(Sim *sim, int x, int y)
{
    int slot = pool_spawn(&sim->pool, &sim->world, x, y);
    CHECK(slot >= 0);
    Creature *c = &sim->pool.items[slot];
    c->energy = 1.0f;
    c->health = 10.0f;
    c->heading = HEADING_EAST;
    c->genome.g[GENE_RESOLVE] = 0.5f;
    return slot;
}

/* Where it eats best in a season becomes that season's place when the season
 * ends; a season with no meal keeps last year's; the rule off notes nothing. */
static void test_season_places(void)
{
    Sim sim;
    make_sim(&sim);
    int slot = spawn_at(&sim, 10, 10);
    Creature *c = &sim.pool.items[slot];
    Settings *s = &sim.set;

    /* A small meal at (10, 10), then a run of big ones at (30, 20). */
    c->meal_tick = 1.0f;
    route_note(&sim.pool, slot, s, -1);
    CHECK(c->feed_rate > 0.0f);
    CHECK(c->season_best.x == 10 && c->season_best.y == 10);
    c->x = 30;
    c->y = 20;
    for (int t = 0; t < 10; t++) {
        c->meal_tick = 5.0f;
        route_note(&sim.pool, slot, s, -1);
    }
    CHECK(c->season_best.x == 30 && c->season_best.y == 20);
    /* Away and not eating: the rate falls, the best place stays. */
    c->x = 50;
    for (int t = 0; t < 10; t++) {
        c->meal_tick = 0.0f;
        route_note(&sim.pool, slot, s, -1);
    }
    CHECK(c->season_best.x == 30);
    CHECK(c->season_known == 0);

    /* Summer ends as this tick begins: (30, 20) is its summer place. */
    c->meal_tick = 0.0f;
    route_note(&sim.pool, slot, s, SEASON_SUMMER);
    CHECK(c->season_known == (1u << SEASON_SUMMER));
    int x = -1, y = -1;
    CHECK(route_place(c, SEASON_SUMMER, &x, &y));
    CHECK(x == 30 && y == 20);
    CHECK(!route_place(c, SEASON_WINTER, &x, &y));
    CHECK(c->season_best_rate == 0.0f);

    /* The next summer passes with no meal: last summer's place stays. */
    route_note(&sim.pool, slot, s, SEASON_SUMMER);
    CHECK(route_place(c, SEASON_SUMMER, &x, &y) && x == 30 && y == 20);

    /* A summer eating less well elsewhere does not replace the place while
     * its kept rate, fading by season_fade a year, is higher; one eating
     * better does. */
    float kept = c->season_rate[SEASON_SUMMER];
    CHECK(kept > 0.0f);
    c->season_best = (Place){.x = 5, .y = 5};
    c->season_best_rate = kept * s->season_fade * s->season_fade * 0.9f;
    route_note(&sim.pool, slot, s, SEASON_SUMMER);
    CHECK(route_place(c, SEASON_SUMMER, &x, &y) && x == 30 && y == 20);
    c->season_best = (Place){.x = 5, .y = 5};
    c->season_best_rate = kept;
    route_note(&sim.pool, slot, s, SEASON_SUMMER);
    CHECK(route_place(c, SEASON_SUMMER, &x, &y) && x == 5 && y == 5);
    CHECK(c->season_rate[SEASON_SUMMER] == kept);

    /* Off: nothing is noted. */
    s->season_routes = 0;
    float before = c->feed_rate;
    c->meal_tick = 9.0f;
    route_note(&sim.pool, slot, s, SEASON_AUTUMN);
    CHECK(c->feed_rate == before);
    CHECK((c->season_known & (1u << SEASON_AUTUMN)) == 0);
    sim_free(&sim);
}

/* A young one takes its mother's places on the tick it grows up, where she
 * knows one; not before, not with the setting off, not as an orphan. */
static void test_young_take_mothers_places(void)
{
    Sim sim;
    make_sim(&sim);
    int mum = spawn_at(&sim, 10, 10);
    int kid = spawn_at(&sim, 11, 10);
    Creature *m = &sim.pool.items[mum];
    Creature *k = &sim.pool.items[kid];
    Settings *s = &sim.set;
    m->season_place[SEASON_WINTER] = (Place){.x = 40, .y = 41, .at = 3};
    m->season_place[SEASON_SPRING] = (Place){.x = 5, .y = 6, .at = 3};
    m->season_known = (1u << SEASON_WINTER) | (1u << SEASON_SPRING);
    k->season_place[SEASON_SUMMER] = (Place){.x = 20, .y = 21};
    k->season_place[SEASON_SPRING] = (Place){.x = 1, .y = 1};
    k->season_known = (1u << SEASON_SUMMER) | (1u << SEASON_SPRING);
    k->mother = m->id;
    k->mother_slot = mum;

    k->age = (uint32_t)s->mate_age - 1;
    route_note(&sim.pool, kid, s, -1);
    CHECK(k->season_known == ((1u << SEASON_SUMMER) | (1u << SEASON_SPRING)));

    k->age = (uint32_t)s->mate_age;
    s->season_inherit = 0;
    route_note(&sim.pool, kid, s, -1);
    CHECK((k->season_known & (1u << SEASON_WINTER)) == 0);

    s->season_inherit = 1;
    route_note(&sim.pool, kid, s, -1);
    int x, y;
    CHECK(route_place(k, SEASON_WINTER, &x, &y) && x == 40 && y == 41);
    CHECK(route_place(k, SEASON_SPRING, &x, &y) && x == 5 && y == 6); /* hers wins */
    CHECK(route_place(k, SEASON_SUMMER, &x, &y) && x == 20 && y == 21); /* its own kept */
    CHECK(k->season_place[SEASON_WINTER].at == sim.pool.now);
    CHECK(sim.pool.route_inherited == 1);

    /* An orphan (her slot holds someone else now) takes nothing. */
    int other = spawn_at(&sim, 30, 30);
    Creature *o = &sim.pool.items[other];
    o->mother = 999999;
    o->mother_slot = mum;
    o->age = (uint32_t)s->mate_age;
    route_note(&sim.pool, other, s, -1);
    CHECK(o->season_known == 0);
    sim_free(&sim);
}

/* Steps c along route_way's headings (or straight at the target when it says
 * -1) for at most `steps` steps, keeping the edge state as goal_update does.
 * Returns the steps taken to come within a cell of the target, or -1. */
static int walk_the_way(Sim *sim, Creature *c, int steps)
{
    const World *w = &sim->world;
    static const int SX[HEADING_COUNT] = {0, 1, 0, -1};
    static const int SY[HEADING_COUNT] = {-1, 0, 1, 0};
    for (int t = 0; t < steps; t++) {
        if (goal_cells(w, c, c->aim.to.x, c->aim.to.y) <= 1) {
            return t;
        }
        Aim next;
        int h = route_way(w, c, &sim->set, &next);
        c->aim = next;
        if (h < 0) {
            /* Straight: along the longer of the two distances. */
            int dx = wrapped_delta(c->x, c->aim.to.x, w->w);
            int dy = wrapped_delta(c->y, c->aim.to.y, w->h);
            int ax = dx < 0 ? -dx : dx;
            int ay = dy < 0 ? -dy : dy;
            h = ax >= ay ? (dx > 0 ? HEADING_EAST : HEADING_WEST)
                         : (dy > 0 ? HEADING_SOUTH : HEADING_NORTH);
        }
        int nx = (c->x + SX[h] + w->w) % w->w;
        int ny = (c->y + SY[h] + w->h) % w->h;
        if (w->terrain[world_idx(w, nx, ny)] == TERRAIN_ROCK ||
            w->terrain[world_idx(w, nx, ny)] == TERRAIN_WATER) {
            return -1; /* the way led into the block: wrong */
        }
        c->heading = (uint8_t)h;
        c->x = nx;
        c->y = ny;
    }
    return -1;
}

/* A wall of rock across the way, open only at one end, and a lake: the way
 * leads round both, never into them. Straight at the target it is -1. */
static void test_the_way_round(void)
{
    Sim sim;
    make_sim(&sim);
    World *w = &sim.world;
    int slot = spawn_at(&sim, 10, 30);
    Creature *c = &sim.pool.items[slot];
    c->aim = (Aim){.kind = AIM_SEASON, .to = {.x = 40, .y = 30}};
    Aim edge;
    CHECK(route_way(w, c, &sim.set, &edge) == -1); /* open ground: straight */
    CHECK(edge.edge == ROUTE_STRAIGHT);

    /* Rock from y = 10 to y = 50 at x = 20: the way goes round an end. */
    for (int y = 10; y <= 50; y++) {
        w->terrain[world_idx(w, 20, y)] = TERRAIN_ROCK;
    }
    int took = walk_the_way(&sim, c, 400);
    CHECK(took > 0);
    CHECK(took < 200);

    /* With the way off, it walks into the rock (the old straight senses). */
    c->x = 10;
    c->y = 30;
    c->aim = (Aim){.kind = AIM_SEASON, .to = {.x = 40, .y = 30}};
    sim.set.goal_way = 0;
    CHECK(route_way(w, c, &sim.set, &edge) == -1);
    sim.set.goal_way = 1;
    for (int y = 10; y <= 50; y++) {
        w->terrain[world_idx(w, 20, y)] = TERRAIN_SOIL;
    }

    /* A lake, 15 by 15, between it and the target. A flyer up in the air
     * flies straight over. */
    for (int y = 23; y < 38; y++) {
        for (int x = 18; x < 33; x++) {
            w->terrain[world_idx(w, x, y)] = TERRAIN_WATER;
        }
    }
    c->x = 10;
    c->y = 30;
    c->aim = (Aim){.kind = AIM_FOOD, .to = {.x = 40, .y = 30}};
    took = walk_the_way(&sim, c, 400);
    CHECK(took > 0);
    CHECK(took < 120);
    c->x = 17;
    c->y = 30;
    c->up = 1;
    c->aim = (Aim){.kind = AIM_FOOD, .to = {.x = 40, .y = 30}};
    CHECK(route_way(w, c, &sim.set, &edge) == -1);
    c->up = 0;
    /* On the ground beside the lake, the way leads along its shore. */
    int h = route_way(w, c, &sim.set, &edge);
    CHECK(h == HEADING_NORTH || h == HEADING_SOUTH);
    CHECK(edge.edge != ROUTE_STRAIGHT);
    CHECK(edge.edge_cells == 23);
    sim_free(&sim);
}

/* The goal senses point along the edge while the way follows it. */
static void test_senses_follow_the_way(void)
{
    Sim sim;
    make_sim(&sim);
    World *w = &sim.world;
    int slot = spawn_at(&sim, 10, 30);
    Creature *c = &sim.pool.items[slot];
    c->aim = (Aim){.kind = AIM_FOOD, .to = {.x = 40, .y = 30}};
    for (int y = 20; y <= 40; y++) {
        w->terrain[world_idx(w, 11, y)] = TERRAIN_WATER;
    }
    Senses in;
    creature_sense(w, &sim.pool, slot, &sim.set, &in);
    /* East is water: the way is north or south, a turn from east. */
    CHECK(in.v[SENSE_GOAL_AHEAD] == 0.0f);
    CHECK(in.v[SENSE_GOAL_LEFT] + in.v[SENSE_GOAL_RIGHT] == 1.0f);
    CHECK(in.way == ACT_TURN_LEFT + 1 || in.way == ACT_TURN_RIGHT + 1);
    sim_free(&sim);
}

/* SENSE_SEASON_FAR: cells / 24 for this season's place, when a goal could be
 * taken up for it; 0 near, too far, unknown, or reached with season_once. */
static void test_season_sense(void)
{
    Sim sim;
    make_sim(&sim);
    int slot = spawn_at(&sim, 10, 10);
    Creature *c = &sim.pool.items[slot];
    int season = sim.pool.season;
    Senses in;
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_SEASON_FAR] == 0.0f);
    c->season_place[season] = (Place){.x = 22, .y = 10};
    c->season_known = (uint8_t)(1u << season);
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_SEASON_FAR] == 0.5f); /* 12 / 24 */
    c->season_place[season].x = 13; /* 3 cells: too near for a goal */
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_SEASON_FAR] == 0.0f);
    c->season_place[season].x = 50; /* 40 cells: 1 */
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_SEASON_FAR] == 1.0f);
    c->season_reached = 1;
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_SEASON_FAR] == 0.0f);
    sim.set.season_once = 0;
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_SEASON_FAR] == 1.0f);
    sim_free(&sim);
}

/* The goal AIM_SEASON: taken up for this season's place out to
 * season_max_cells, reached within season_near (then not wanted again until
 * the season turns), held season_time_factor times as long. */
static void test_season_goal(void)
{
    Sim sim;
    make_sim(&sim);
    int slot = spawn_at(&sim, 10, 10);
    Creature *c = &sim.pool.items[slot];
    Settings *s = &sim.set;
    int season = sim.pool.season;
    c->season_place[season] = (Place){.x = 10 + 40, .y = 10};
    c->season_known = (uint8_t)(1u << season);
    Senses in = {0};
    Action a = {.kind = ACT_MOVE, .hold = 1};
    a.want[AIM_SEASON - 1] = 1.0f;
    goal_update(&sim.world, &sim.pool, slot, &in, &a, s);
    CHECK(c->aim.kind == AIM_SEASON); /* 40 cells: beyond goal_max_cells, within season's */
    CHECK(c->aim.to.x == 50);
    int plain = s->goal_time_min + (int)(0.5f * (float)s->goal_time_span);
    CHECK(goal_time_limit(c, s) == plain * s->season_time_factor);

    /* Off in goal_kinds: not taken up. */
    goal_end(&sim.pool, c, AIM_END_GAVE_UP);
    s->goal_kinds = 7;
    goal_update(&sim.world, &sim.pool, slot, &in, &a, s);
    CHECK(c->aim.kind == AIM_NONE);
    s->goal_kinds = 15;

    /* Within season_near of it: arrived, and reached for this season. */
    goal_update(&sim.world, &sim.pool, slot, &in, &a, s);
    CHECK(c->aim.kind == AIM_SEASON);
    c->x = 50 - s->season_near;
    goal_update(&sim.world, &sim.pool, slot, &in, &a, s);
    CHECK(c->aim.kind == AIM_NONE);
    CHECK(c->season_reached == 1);
    c->x = 10;
    goal_update(&sim.world, &sim.pool, slot, &in, &a, s);
    CHECK(c->aim.kind == AIM_NONE); /* season_once: not again this season */
    /* The season turns: reached is cleared, so it may go again. */
    route_note(&sim.pool, slot, s, season);
    CHECK(c->season_reached == 0);
    goal_update(&sim.world, &sim.pool, slot, &in, &a, s);
    CHECK(c->aim.kind == AIM_SEASON);
    sim_free(&sim);
}

/* The founder instinct: this season's place far off means wanting it; none
 * means not. */
static void test_instinct(void)
{
    Settings set = settings_default();
    static Genome g;
    memset(&g, 0, sizeof(g));
    genome_add_instinct(&g, &set);
    Action a;
    Senses far = {0};
    far.v[SENSE_SEASON_FAR] = 1.0f;
    CHECK(BRAIN_NET.decide(NULL, 1, &g, NULL, &far, &a));
    CHECK(a.want[AIM_SEASON - 1] > 2.0f);
    Senses none = {0};
    CHECK(BRAIN_NET.decide(NULL, 1, &g, NULL, &none, &a));
    CHECK(a.want[AIM_SEASON - 1] < -2.0f);
}

/* In a real world over two years, season places are noted, young take their
 * mothers', season goals are taken up, and the world steps the same twice. */
static void test_in_a_world(void)
{
    Settings set = settings_default();
    static Sim a, b;
    CHECK(sim_init(&a, &set, 5, 96, 64));
    CHECK(sim_init(&b, &set, 5, 96, 64));
    int known = 0, season_goals = 0;
    for (int t = 0; t < 2 * set.ticks_per_year; t++) {
        sim_step(&a);
        sim_step(&b);
        for (int i = 0; i < a.pool.capacity; i++) {
            const Creature *c = &a.pool.items[i];
            if (c->alive) {
                known += c->season_known != 0;
                season_goals += c->aim.kind == AIM_SEASON;
            }
        }
    }
    CHECK(known > 0);
    CHECK(season_goals > 0);
    CHECK(a.pool.route_inherited > 0);
    CHECK(sim_checksum(&a) == sim_checksum(&b));
    sim_free(&a);
    sim_free(&b);
}

/* season_inherit_body (2026-12-15): a sea calf of a land mother takes her
 * places with the setting off, none with it on; a land calf takes them
 * either way, and so does a winged one (2026-12-16: flyers count with
 * walkers). */
static void test_sea_calf_keeps_off_her_pastures(void)
{
    Sim sim;
    make_sim(&sim);
    int mum = spawn_at(&sim, 10, 10);
    int kid = spawn_at(&sim, 11, 10);
    Creature *m = &sim.pool.items[mum];
    Creature *k = &sim.pool.items[kid];
    Settings *s = &sim.set;
    m->genome.g[GENE_SWIM] = 0.0f;
    m->genome.g[GENE_WINGS] = 0.0f;
    m->season_place[SEASON_WINTER] = (Place){.x = 40, .y = 41, .at = 3};
    m->season_known = 1u << SEASON_WINTER;
    k->mother = m->id;
    k->mother_slot = mum;
    k->age = (uint32_t)s->mate_age;
    k->genome.g[GENE_SWIM] = SEA_FROM + 0.1f;
    k->genome.g[GENE_WINGS] = 0.0f;
    CHECK(creature_habitat(k) == HABITAT_SEA && creature_habitat(m) == HABITAT_LAND);

    s->season_inherit_body = 1;
    route_note(&sim.pool, kid, s, -1);
    CHECK(k->season_known == 0);

    s->season_inherit_body = 0; /* the rule before: hers, whatever its body */
    route_note(&sim.pool, kid, s, -1);
    CHECK(k->season_known == (1u << SEASON_WINTER));

    /* A land calf takes them with the setting on too. */
    k->season_known = 0;
    k->genome.g[GENE_SWIM] = 0.0f;
    s->season_inherit_body = 1;
    route_note(&sim.pool, kid, s, -1);
    CHECK(k->season_known == (1u << SEASON_WINTER));

    /* A winged calf of a walking mother takes them with the setting on. */
    k->season_known = 0;
    k->genome.g[GENE_WINGS] = AIR_FROM + 0.1f;
    CHECK(creature_habitat(k) == HABITAT_AIR);
    route_note(&sim.pool, kid, s, -1);
    CHECK(k->season_known == (1u << SEASON_WINTER));
    sim_free(&sim);
}

int main(void)
{
    CHECK(brain_register(&BRAIN_SCRIPT));
    test_season_places();
    test_young_take_mothers_places();
    test_sea_calf_keeps_off_her_pastures();
    test_the_way_round();
    test_senses_follow_the_way();
    test_season_sense();
    test_season_goal();
    test_instinct();
    test_in_a_world();
    TEST_SUMMARY();
}
