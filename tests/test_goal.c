/* goal: the held goal (the goals that last plan, design A). Most tests weigh
 * one creature's goal by hand: its senses and its brain's answer are made up,
 * and goal_update is called as the Sim calls it after the brain answers. */
#include "test.h"

#include <stdio.h>  /* snprintf */
#include <string.h> /* memset */

#include "brain.h"
#include "brain_script.h"
#include "genome.h"
#include "goal.h"
#include "sim.h"

static void make_sim(Sim *sim)
{
    Settings set = settings_default();
    snprintf(set.brain_name, sizeof(set.brain_name), "script");
    set.start_share = 0.0f;
    set.founders_per_sea_cell = 0.0f;
    set.min_creatures = 0;
    set.sleep_with_herd = 0; /* home is where it last slept; see test_sleep_with_herd */
    CHECK(sim_init(sim, &set, 7, 128, 128));
    if (sim->world.terrain == NULL) {
        return;
    }
    for (int i = 0; i < 128 * 128; i++) {
        sim->world.terrain[i] = TERRAIN_SOIL;
        sim->world.veg[i] = 0;
    }
}

/* A creature at (x, y) facing east, with the given resolve gene. */
static int spawn_at(Sim *sim, int x, int y, float resolve)
{
    int slot = pool_spawn(&sim->pool, &sim->world, x, y);
    CHECK(slot >= 0);
    Creature *c = &sim->pool.items[slot];
    c->energy = 1.0f;
    c->health = 10.0f;
    c->heading = HEADING_EAST;
    c->genome.g[GENE_RESOLVE] = resolve;
    return slot;
}

/* Senses with its herd's middle at (hx, hy). */
static Senses herd_at(int hx, int hy)
{
    Senses in = {0};
    in.herd_x = hx;
    in.herd_y = hy;
    in.herd_seen = 1;
    in.v[SENSE_HERD_COUNT] = 0.25f;
    return in;
}

/* A brain's answer: walk on, wanting food, home and the herd this much. */
static Action wanting(float food, float home, float herd)
{
    Action a = {.kind = ACT_MOVE, .hold = 1};
    a.want[AIM_FOOD - 1] = food;
    a.want[AIM_HOME - 1] = home;
    a.want[AIM_HERD - 1] = herd;
    return a;
}

static void update(Sim *sim, int slot, const Senses *in, const Action *a)
{
    goal_update(&sim->world, &sim->pool, slot, in, a, &sim->set);
}

/* A goal is taken up only when wanted above goal_take and its target is more
 * than goal_min_cells away; and never with held_goal off. */
static void test_taking_up(void)
{
    Sim sim;
    make_sim(&sim);
    int slot = spawn_at(&sim, 10, 10, 0.5f);
    Creature *c = &sim.pool.items[slot];
    Senses far = herd_at(20, 10);
    Senses near = herd_at(12, 10);
    Action calm = wanting(-1.0f, -1.0f, -0.5f);
    Action keen = wanting(-1.0f, -1.0f, 1.0f);

    update(&sim, slot, &far, &calm);
    CHECK(c->aim.kind == AIM_NONE); /* not wanted */
    update(&sim, slot, &near, &keen);
    CHECK(c->aim.kind == AIM_NONE); /* wanted, but 2 cells away */
    Senses too_far = herd_at(10 + sim.set.goal_max_cells + 1, 10);
    update(&sim, slot, &too_far, &keen);
    CHECK(c->aim.kind == AIM_NONE); /* wanted, but beyond goal_max_cells */
    sim.set.held_goal = 0;
    update(&sim, slot, &far, &keen);
    CHECK(c->aim.kind == AIM_NONE); /* the rule is off */
    sim.set.held_goal = 1;
    update(&sim, slot, &far, &keen);
    CHECK(c->aim.kind == AIM_HERD);
    CHECK(c->aim.to.x == 20 && c->aim.to.y == 10);
    CHECK(c->aim.start_cells == 10);
    CHECK(sim.pool.aim_far_taken == 1);

    /* No meal place known: wanting food takes up nothing. */
    c->aim.kind = AIM_NONE;
    Senses none = {0};
    Action hungry = wanting(2.0f, -1.0f, -1.0f);
    update(&sim, slot, &none, &hungry);
    CHECK(c->aim.kind == AIM_NONE);
    /* Knowing one, fresh, it goes. */
    c->meal_known = 1;
    c->meal_x = 10;
    c->meal_y = 30;
    c->meal_at = sim.pool.now;
    c->genome.g[GENE_PLACE_MEMORY] = 1.0f;
    update(&sim, slot, &none, &hungry);
    CHECK(c->aim.kind == AIM_FOOD);
    CHECK(c->aim.to.x == 10 && c->aim.to.y == 30);
    sim_free(&sim);
}

/* Resolve holds a goal whose want has fallen below the line; without it the
 * creature gives up. */
static void test_resolve_holds(void)
{
    Sim sim;
    make_sim(&sim);
    int firm = spawn_at(&sim, 10, 10, 1.0f);
    int fickle = spawn_at(&sim, 10, 20, 0.0f);
    Senses in_firm = herd_at(25, 10);
    Senses in_fickle = herd_at(25, 20);
    Action keen = wanting(-1.0f, -1.0f, 1.0f);
    update(&sim, firm, &in_firm, &keen);
    update(&sim, fickle, &in_fickle, &keen);
    CHECK(sim.pool.items[firm].aim.kind == AIM_HERD);
    CHECK(sim.pool.items[fickle].aim.kind == AIM_HERD);

    /* The want falls to -1: under the line, but -1 + RESOLVE_MAX is above. */
    Action cooled = wanting(-1.0f, -1.0f, -1.0f);
    update(&sim, firm, &in_firm, &cooled);
    update(&sim, fickle, &in_fickle, &cooled);
    CHECK(sim.pool.items[firm].aim.kind == AIM_HERD);
    CHECK(sim.pool.items[fickle].aim.kind == AIM_NONE);
    CHECK(sim.pool.aim_ends[AIM_HERD][AIM_END_GAVE_UP] == 1);
    sim_free(&sim);
}

/* Another want beats the held one only by more than its resolve. */
static void test_other_want(void)
{
    Sim sim;
    make_sim(&sim);
    int slot = spawn_at(&sim, 10, 10, 0.5f); /* resolve bonus RESOLVE_MAX / 2 */
    Creature *c = &sim.pool.items[slot];
    c->home_known = 1;
    c->home_x = 10;
    c->home_y = 40;
    Senses in = herd_at(25, 10);
    Action herd = wanting(-1.0f, -1.0f, 1.0f);
    update(&sim, slot, &in, &herd);
    CHECK(c->aim.kind == AIM_HERD);
    /* Home just below 1 + the bonus: the herd is kept. */
    Action home_some = wanting(-1.0f, 0.9f + 0.5f * RESOLVE_MAX, 1.0f);
    update(&sim, slot, &in, &home_some);
    CHECK(c->aim.kind == AIM_HERD);
    /* Just above: it goes home instead. */
    Action home_more = wanting(-1.0f, 1.1f + 0.5f * RESOLVE_MAX, 1.0f);
    update(&sim, slot, &in, &home_more);
    CHECK(c->aim.kind == AIM_HOME);
    CHECK(c->aim.to.x == 10 && c->aim.to.y == 40);
    CHECK(sim.pool.aim_ends[AIM_HERD][AIM_END_OTHER] == 1);
    sim_free(&sim);
}

/* Arriving ends it; arriving at a meal place with no food there forgets the
 * place. */
static void test_arriving(void)
{
    Sim sim;
    make_sim(&sim);
    int slot = spawn_at(&sim, 10, 10, 1.0f);
    Creature *c = &sim.pool.items[slot];
    c->meal_known = 1;
    c->meal_x = 10;
    c->meal_y = 20;
    c->meal_at = sim.pool.now;
    c->genome.g[GENE_PLACE_MEMORY] = 1.0f;
    Senses in = {0};
    Action hungry = wanting(2.0f, -1.0f, -1.0f);
    update(&sim, slot, &in, &hungry);
    CHECK(c->aim.kind == AIM_FOOD);
    /* Walked there (by hand): one step off the place counts as there. */
    sim.world.occupant[world_idx(&sim.world, c->x, c->y)] = -1;
    c->y = 19;
    sim.world.occupant[world_idx(&sim.world, c->x, c->y)] = slot;
    update(&sim, slot, &in, &hungry);
    CHECK(c->aim.kind == AIM_NONE);
    CHECK(c->meal_known == 0); /* no food in reach: the place is forgotten */
    CHECK(sim.pool.aim_ends[AIM_FOOD][AIM_END_ARRIVED] == 1);
    CHECK(sim.pool.aim_far_reached == 1);
    sim_free(&sim);
}

/* Fear, a remembered attack, starving with food in reach, or choosing to
 * sleep break a goal whatever the resolve; the time limit ends it too. */
static void test_breaks(void)
{
    Sim sim;
    make_sim(&sim);
    int slot = spawn_at(&sim, 10, 10, 1.0f);
    Creature *c = &sim.pool.items[slot];
    Senses in = herd_at(30, 10);
    Action keen = wanting(-1.0f, -1.0f, 1.0f);

    update(&sim, slot, &in, &keen);
    Senses afraid = in;
    afraid.v[SENSE_FEAR] = sim.set.goal_break_fear + 0.1f;
    update(&sim, slot, &afraid, &keen);
    CHECK(c->aim.kind == AIM_NONE);
    /* Afraid, it takes up nothing either. */
    update(&sim, slot, &afraid, &keen);
    CHECK(c->aim.kind == AIM_NONE);

    update(&sim, slot, &in, &keen);
    Senses starving = in;
    starving.v[SENSE_HUNGER] = sim.set.goal_break_hunger + 0.05f;
    starving.v[SENSE_REACH_FOOD] = 1.0f;
    /* Starving with food in reach pauses the goal for a meal (its wants
     * not weighed: even wanting nothing it keeps it), and with no goal
     * senses; fed again, it goes on. */
    Action none = wanting(-9.0f, -9.0f, -9.0f);
    update(&sim, slot, &starving, &none);
    CHECK(c->aim.kind == AIM_HERD && c->aim.paused == 1);
    Senses felt;
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &felt);
    CHECK(felt.v[SENSE_GOAL_LEFT] + felt.v[SENSE_GOAL_AHEAD] + felt.v[SENSE_GOAL_RIGHT] == 0.0f);
    CHECK(felt.way == 0);
    update(&sim, slot, &in, &keen);
    CHECK(c->aim.kind == AIM_HERD && c->aim.paused == 0);
    /* Without the pause, it ends the goal. */
    sim.set.goal_meal_pause = 0;
    update(&sim, slot, &starving, &keen);
    CHECK(c->aim.kind == AIM_NONE);
    CHECK(sim.pool.aim_ends[AIM_HERD][AIM_END_URGENT] == 2);
    sim.set.goal_meal_pause = 1;

    update(&sim, slot, &in, &keen);
    c->danger = sim.set.goal_break_fear + 0.1f;
    update(&sim, slot, &in, &keen);
    CHECK(c->aim.kind == AIM_NONE);
    c->danger = 0.0f;

    update(&sim, slot, &in, &keen);
    Action sleep = keen;
    sleep.kind = ACT_SLEEP;
    update(&sim, slot, &in, &sleep);
    CHECK(c->aim.kind == AIM_NONE);
    CHECK(sim.pool.aim_ends[AIM_HERD][AIM_END_CHOSE] == 1);

    /* The time limit: goal_time_min + resolve * goal_time_span. */
    CHECK(goal_time_limit(c, &sim.set) ==
          sim.set.goal_time_min + sim.set.goal_time_span);
    c->genome.g[GENE_RESOLVE] = 0.0f;
    CHECK(goal_time_limit(c, &sim.set) == sim.set.goal_time_min);
    update(&sim, slot, &in, &keen);
    CHECK(c->aim.kind == AIM_HERD);
    sim.pool.now += (uint32_t)sim.set.goal_time_min - 1;
    update(&sim, slot, &in, &keen);
    CHECK(c->aim.kind == AIM_HERD);
    sim.pool.now += 1;
    update(&sim, slot, &in, &keen);
    CHECK(c->aim.kind == AIM_NONE);
    CHECK(sim.pool.aim_ends[AIM_HERD][AIM_END_TIME] == 1);
    sim_free(&sim);
}

/* The herd's goal follows its middle as it moves, and is there once the
 * herd lies all round. */
static void test_herd_moves(void)
{
    Sim sim;
    make_sim(&sim);
    int slot = spawn_at(&sim, 10, 10, 1.0f);
    Creature *c = &sim.pool.items[slot];
    Senses in = herd_at(25, 10);
    Action keen = wanting(-1.0f, -1.0f, 1.0f);
    update(&sim, slot, &in, &keen);
    Senses moved = herd_at(25, 14);
    update(&sim, slot, &moved, &keen);
    CHECK(c->aim.kind == AIM_HERD);
    CHECK(c->aim.to.x == 25 && c->aim.to.y == 14);
    /* Out of sight: it keeps for where they were. */
    Senses gone = {0};
    update(&sim, slot, &gone, &keen);
    CHECK(c->aim.kind == AIM_HERD);
    CHECK(c->aim.to.x == 25 && c->aim.to.y == 14);
    /* All round it: seen, but no middle away from it. */
    Senses around = {0};
    around.v[SENSE_HERD_COUNT] = 0.5f;
    update(&sim, slot, &around, &keen);
    CHECK(c->aim.kind == AIM_NONE);
    CHECK(sim.pool.aim_ends[AIM_HERD][AIM_END_ARRIVED] == 1);
    sim_free(&sim);
}

/* sleep_with_herd: 1, going to sleep leads to the herd when one is in sight,
 * else home; 2, the herd only. goal_kinds leaves a kind out. */
static void test_sleep_with_herd(void)
{
    Sim sim;
    make_sim(&sim);
    int slot = spawn_at(&sim, 10, 10, 1.0f);
    Creature *c = &sim.pool.items[slot];
    c->home_known = 1;
    c->home_x = 10;
    c->home_y = 40;
    Senses herd = herd_at(25, 10);
    Senses alone = {0};
    Action sleepy = wanting(-1.0f, 2.0f, -1.0f);

    sim.set.sleep_with_herd = 1;
    update(&sim, slot, &herd, &sleepy);
    CHECK(c->aim.kind == AIM_HOME && c->aim.to.x == 25 && c->aim.to.y == 10);
    Senses moved = herd_at(25, 16);
    update(&sim, slot, &moved, &sleepy);
    CHECK(c->aim.to.x == 25 && c->aim.to.y == 16); /* it follows the herd */
    c->aim.kind = AIM_NONE;
    update(&sim, slot, &alone, &sleepy);
    CHECK(c->aim.kind == AIM_HOME && c->aim.to.x == 10 && c->aim.to.y == 40);

    sim.set.sleep_with_herd = 2;
    c->aim.kind = AIM_NONE;
    update(&sim, slot, &alone, &sleepy);
    CHECK(c->aim.kind == AIM_NONE); /* no herd in sight: no goal */
    update(&sim, slot, &herd, &sleepy);
    CHECK(c->aim.kind == AIM_HOME);

    sim.set.goal_kinds = 1 | 4; /* food and the herd, not home */
    c->aim.kind = AIM_NONE;
    update(&sim, slot, &herd, &sleepy);
    CHECK(c->aim.kind == AIM_NONE);
    sim_free(&sim);
}

/* The senses: which way the target lies, and behind it on the side it leans
 * to; nothing with no goal. */
static void test_goal_senses(void)
{
    Sim sim;
    make_sim(&sim);
    int slot = spawn_at(&sim, 10, 10, 1.0f); /* facing east */
    Creature *c = &sim.pool.items[slot];
    Senses in;
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_GOAL_LEFT] == 0.0f && in.v[SENSE_GOAL_AHEAD] == 0.0f &&
          in.v[SENSE_GOAL_RIGHT] == 0.0f && in.v[SENSE_GOAL_NEAR] == 0.0f);

    CHECK(in.way == 0);
    c->aim = (Aim){.kind = AIM_HOME, .to = {.x = 26, .y = 10}};
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_GOAL_AHEAD] == 1.0f);
    CHECK(in.v[SENSE_GOAL_NEAR] == 0.5f); /* 16 cells: 1 - 16 / 32 */
    CHECK(in.way == ACT_MOVE + 1);
    /* Rock ahead, with the way round it off: no way on. */
    sim.world.terrain[world_idx(&sim.world, 11, 10)] = TERRAIN_ROCK;
    sim.set.goal_way = 0;
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_GOAL_AHEAD] == 1.0f && in.way == 0);
    /* With it on (route.h): the way leads round, to one side. */
    sim.set.goal_way = 1;
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_GOAL_AHEAD] == 0.0f);
    CHECK(in.way == ACT_TURN_LEFT + 1 || in.way == ACT_TURN_RIGHT + 1);
    sim.world.terrain[world_idx(&sim.world, 11, 10)] = TERRAIN_SOIL;
    c->aim.to = (Place){.x = 10, .y = 2}; /* north: to its left */
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_GOAL_LEFT] == 1.0f && in.v[SENSE_GOAL_AHEAD] == 0.0f);
    CHECK(in.way == ACT_TURN_LEFT + 1);
    c->aim.to = (Place){.x = 2, .y = 10}; /* straight behind: the right */
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_GOAL_RIGHT] == 1.0f && in.v[SENSE_GOAL_LEFT] == 0.0f);
    CHECK(in.way == ACT_TURN_RIGHT + 1);
    c->aim.to = (Place){.x = 4, .y = 7}; /* behind, leaning left */
    creature_sense(&sim.world, &sim.pool, slot, &sim.set, &in);
    CHECK(in.v[SENSE_GOAL_LEFT] == 1.0f && in.v[SENSE_GOAL_RIGHT] == 0.0f);
    sim_free(&sim);
}

/* The founder instinct: on its way it walks on more and bites less; it wants
 * food when hungry with a fresh meal place, home when tired at night, and the
 * herd with herd-mates in sight and none beside it. On a brain with no random
 * weights, so the recipe alone is read. */
static void test_instinct(void)
{
    Settings set = settings_default();
    static Genome g; /* static: zeroed, and large */
    memset(&g, 0, sizeof(g));
    genome_add_instinct(&g, &set);

    Senses food_here = {0};
    food_here.v[SENSE_REACH_FOOD] = 1.0f;
    food_here.v[SENSE_VIEWS + VIEW_AHEAD * VIEW_VALUES + VIEW_PLANT] = 0.5f;
    Senses on_way = food_here;
    on_way.v[SENSE_GOAL_AHEAD] = 1.0f;
    float idle[ACT_COUNT], going[ACT_COUNT];
    brain_net_chances(&g, NULL, &food_here, idle);
    brain_net_chances(&g, NULL, &on_way, going);
    CHECK(going[ACT_MOVE] > idle[ACT_MOVE]);
    CHECK(going[ACT_BITE] < idle[ACT_BITE]);
    CHECK(going[ACT_MOVE] > going[ACT_BITE]);

    Action a;
    Senses hungry = {0};
    hungry.v[SENSE_HUNGER] = 0.7f;
    hungry.v[SENSE_PLACE_FRESH] = 0.8f;
    CHECK(BRAIN_NET.decide(NULL, 1, &g, NULL, &hungry, &a));
    CHECK(a.want[AIM_FOOD - 1] > 0.0f);
    Senses fed = hungry;
    fed.v[SENSE_HUNGER] = 0.1f;
    CHECK(BRAIN_NET.decide(NULL, 1, &g, NULL, &fed, &a));
    CHECK(a.want[AIM_FOOD - 1] < 0.0f);

    Senses tired = {0};
    tired.v[SENSE_TIRED] = 0.5f; /* at midnight: the light sense is 0 */
    CHECK(BRAIN_NET.decide(NULL, 1, &g, NULL, &tired, &a));
    CHECK(a.want[AIM_HOME - 1] > 0.0f);
    tired.v[SENSE_DAY_COS] = 1.0f; /* at noon */
    CHECK(BRAIN_NET.decide(NULL, 1, &g, NULL, &tired, &a));
    CHECK(a.want[AIM_HOME - 1] < 0.0f);

    Senses herd = {0};
    herd.v[SENSE_HERD_AHEAD] = 0.6f;
    CHECK(BRAIN_NET.decide(NULL, 1, &g, NULL, &herd, &a));
    CHECK(a.want[AIM_HERD - 1] > 0.0f);
    herd.v[SENSE_KIN_NEAR] = 0.25f; /* two relatives beside it */
    CHECK(BRAIN_NET.decide(NULL, 1, &g, NULL, &herd, &a));
    CHECK(a.want[AIM_HERD - 1] < 0.0f);

    /* A quarry (rules 21): wanted hungry with prey smelled near, not fed or
     * with nothing smelled. */
    Senses prey = {0};
    prey.v[SENSE_HUNGER] = 0.6f;
    prey.v[SENSE_PREY_NEAR] = 0.7f;
    CHECK(BRAIN_NET.decide(NULL, 1, &g, NULL, &prey, &a));
    CHECK(a.want[AIM_QUARRY - 1] > 0.0f);
    prey.v[SENSE_PREY_NEAR] = 0.0f;
    CHECK(BRAIN_NET.decide(NULL, 1, &g, NULL, &prey, &a));
    CHECK(a.want[AIM_QUARRY - 1] < 0.0f);
}

/* The resolve gene pulls towards the way to the goal, and a step on that way
 * is left out of what the creature learns. */
static void test_way(void)
{
    static Genome g;
    memset(&g, 0, sizeof(g)); /* every output 0: all eight alike */
    g.g[GENE_SURE] = 0.5f;
    Senses in = {0};
    in.way = ACT_TURN_LEFT + 1;
    float loose[ACT_COUNT], firm[ACT_COUNT];
    brain_net_chances(&g, NULL, &in, loose); /* resolve 0: no pull */
    CHECK(loose[ACT_TURN_LEFT] == loose[ACT_MOVE]);
    g.g[GENE_RESOLVE] = 1.0f;
    brain_net_chances(&g, NULL, &in, firm);
    CHECK(firm[ACT_TURN_LEFT] > 0.9f);

    /* The draw lands on turning left (its share runs from rest's chance up):
     * marked as a habit with no goal, not marked on the goal's way. */
    static Mind mind;
    memset(&mind, 0, sizeof(mind));
    Action a;
    in.draw = firm[ACT_REST] + 0.5f * firm[ACT_TURN_LEFT];
    CHECK(BRAIN_NET.decide(NULL, 1, &g, &mind, &in, &a));
    CHECK(a.kind == ACT_TURN_LEFT);
    float bias = mind.trace[ACT_TURN_LEFT * (NET_HIDDEN + 1) + NET_HIDDEN];
    CHECK(bias == 0.0f);
    in.way = 0;
    in.draw = 1.5f / (float)ACT_COUNT; /* all alike again: the second action */
    g.g[GENE_RESOLVE] = 0.0f;
    CHECK(BRAIN_NET.decide(NULL, 1, &g, &mind, &in, &a));
    CHECK(a.kind == ACT_TURN_LEFT);
    bias = mind.trace[ACT_TURN_LEFT * (NET_HIDDEN + 1) + NET_HIDDEN];
    CHECK(bias == 1.0f);
}

/* In a real world, goals are taken up and held, and the world steps the same
 * way twice: goal_update draws no random numbers of its own. */
static void test_in_a_world(void)
{
    Settings set = settings_default();
    static Sim a, b;
    CHECK(sim_init(&a, &set, 5, 96, 64));
    CHECK(sim_init(&b, &set, 5, 96, 64));
    int held = 0;
    for (int t = 0; t < 600; t++) {
        sim_step(&a);
        sim_step(&b);
        for (int i = 0; i < a.pool.capacity; i++) {
            held += a.pool.items[i].alive && a.pool.items[i].aim.kind != AIM_NONE;
        }
    }
    CHECK(held > 0);
    CHECK(sim_checksum(&a) == sim_checksum(&b));
    uint32_t ended = 0;
    for (int k = 0; k < AIM_KINDS; k++) {
        for (int e = 0; e < AIM_END_COUNT; e++) {
            ended += a.pool.aim_ends[k][e];
        }
    }
    CHECK(ended > 0);
    sim_free(&a);
    sim_free(&b);
}


/* A hunter at (x, y) facing east: meat digestion only. Two hunters made here
 * have the same genome, so they are relatives. */
static int hunter_at(Sim *sim, int x, int y)
{
    int slot = spawn_at(sim, x, y, 0.5f);
    Creature *c = &sim->pool.items[slot];
    c->genome.g[GENE_MEAT] = 1.0f;
    c->genome.g[GENE_LEAF] = 0.0f;
    c->genome.g[GENE_FRUIT] = 0.0f;
    return slot;
}

/* A plant-eater at (x, y) with a random genome of its own: a stranger to the
 * hunters above. */
static int prey_at(Sim *sim, int x, int y, uint64_t seed)
{
    int slot = spawn_at(sim, x, y, 0.5f);
    Creature *c = &sim->pool.items[slot];
    Rng r;
    rng_seed(&r, seed);
    genome_random(&c->genome, &r, &sim->set);
    c->genome.g[GENE_MEAT] = 0.0f;
    c->genome.g[GENE_LEAF] = 1.0f;
    return slot;
}

/* The quarry (rules 21): a hunter takes up the animal it sees most clearly;
 * a relative that sees it holding one takes up the same animal and aims at
 * the far side of it first; the chase ends when the quarry dies; a
 * plant-eater never takes one up. */
static void test_quarry(void)
{
    Sim sim;
    make_sim(&sim);
    sim.set.pack_flank = 2; /* off by default; tried here */
    int h = hunter_at(&sim, 10, 10);
    int v = prey_at(&sim, 14, 10, 99);
    Creature *c = &sim.pool.items[h];
    CHECK(pool_kinship(&sim.pool, c, &sim.pool.items[v]) < sim.set.family_peace);
    Senses sees = {0};
    sees.quarry = v + 1;
    Action a = {.kind = ACT_MOVE, .hold = 1};
    a.want[AIM_QUARRY - 1] = 1.0f;
    update(&sim, h, &sees, &a);
    CHECK(c->aim.kind == AIM_QUARRY);
    CHECK(c->aim.quarry_slot == v && c->aim.quarry_id == sim.pool.items[v].id);
    CHECK(!c->aim.shared && c->aim.to.x == 14 && c->aim.to.y == 10);
    CHECK(sim.pool.quarry_taken == 1 && sim.pool.quarry_shared == 0);

    /* Its relative, two cells off, sees none of its own: it joins, aiming
     * pack_flank (2) cells past the quarry on the far side from h. */
    int r = hunter_at(&sim, 11, 12);
    sim.pool.items[h].calling = 1; /* heard as well as seen */
    Senses none = {0};
    update(&sim, r, &none, &a);
    Creature *m = &sim.pool.items[r];
    CHECK(m->aim.kind == AIM_QUARRY && m->aim.quarry_slot == v && m->aim.shared);
    /* From h (10, 10) to the quarry (14, 10): east, so the flank cell is two
     * cells east of the quarry. */
    CHECK(m->aim.flank_x == 2 && m->aim.flank_y == 0);
    CHECK(m->aim.to.x == 16 && m->aim.to.y == 10);
    CHECK(sim.pool.quarry_shared == 1);
    /* Within 2 cells of the quarry it goes straight at it. */
    sim.world.occupant[world_idx(&sim.world, m->x, m->y)] = -1;
    m->x = 13;
    m->y = 11;
    sim.world.occupant[world_idx(&sim.world, m->x, m->y)] = r;
    update(&sim, r, &none, &a);
    CHECK(m->aim.kind == AIM_QUARRY && m->aim.to.x == 14 && m->aim.to.y == 10);

    /* The pack's help: h strikes from the west (10, 10 is 4 cells off, so
     * move it beside the quarry), m from the south-west at (13, 11). */
    sim.world.occupant[world_idx(&sim.world, c->x, c->y)] = -1;
    c->x = 13;
    c->y = 10;
    sim.world.occupant[world_idx(&sim.world, c->x, c->y)] = h;
    const Creature *q = &sim.pool.items[v];
    float side = creature_pack_help(&sim.world, &sim.pool, c, q, &sim.set);
    /* The angle at the quarry between west and south-west is 45 degrees:
     * (1 - cos 45) / 2, about 0.15. */
    CHECK(side > 0.14f && side < 0.15f);
    sim.world.occupant[world_idx(&sim.world, m->x, m->y)] = -1;
    m->x = 15; /* straight across: the full 1 */
    m->y = 10;
    sim.world.occupant[world_idx(&sim.world, m->x, m->y)] = r;
    CHECK(creature_pack_help(&sim.world, &sim.pool, c, q, &sim.set) > 0.99f);
    m->aim.kind = AIM_NONE; /* not on the quarry: no help */
    CHECK(creature_pack_help(&sim.world, &sim.pool, c, q, &sim.set) == 0.0f);

    /* The quarry dies: both chases end, counted as quarries dead. */
    sim.pool.items[v].health = 0.0f;
    update(&sim, h, &sees, &a);
    CHECK(c->aim.kind == AIM_NONE);
    CHECK(sim.pool.quarry_dead == 1);

    /* A chase that does not gain is given up after its patience: resolve
     * 0.5 gives 6 + 6 = 12 ticks. */
    int h2 = hunter_at(&sim, 50, 50);
    int v3 = prey_at(&sim, 55, 50, 123);
    Senses sees3 = {0};
    sees3.quarry = v3 + 1;
    update(&sim, h2, &sees3, &a);
    Creature *c2 = &sim.pool.items[h2];
    CHECK(c2->aim.kind == AIM_QUARRY && c2->aim.quarry_best == 5);
    uint32_t start = sim.pool.now;
    Senses quiet = {0};
    for (uint32_t t = 1; t <= 12; t++) {
        sim.pool.now = start + t;
        update(&sim, h2, &quiet, &a);
    }
    CHECK(c2->aim.kind == AIM_QUARRY); /* 12 ticks without gaining: still on */
    sim.pool.now = start + 13;
    update(&sim, h2, &quiet, &a);
    CHECK(c2->aim.kind == AIM_NONE);
    CHECK(sim.pool.quarry_dropped == 1);

    /* A plant-eater wanting a quarry and seeing one takes none. */
    int e = prey_at(&sim, 30, 30, 7);
    int v2 = prey_at(&sim, 34, 30, 8);
    Senses sees2 = {0};
    sees2.quarry = v2 + 1;
    update(&sim, e, &sees2, &a);
    CHECK(sim.pool.items[e].aim.kind == AIM_NONE);
    sim_free(&sim);
}

int main(void)
{
    CHECK(brain_register(&BRAIN_SCRIPT));
    test_taking_up();
    test_resolve_holds();
    test_other_want();
    test_arriving();
    test_breaks();
    test_herd_moves();
    test_sleep_with_herd();
    test_goal_senses();
    test_instinct();
    test_way();
    test_quarry();
    test_in_a_world();
    TEST_SUMMARY();
}
