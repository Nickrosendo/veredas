/* intent: each creature's last ticks, and the goal they settle into. Ticks are
 * made by hand: the creature's action and place are set, then the tick is
 * noted as sim_step would note it. */
#include "test.h"

#include <stdio.h>  /* snprintf */
#include <string.h> /* strcmp */

#include "brain.h"
#include "brain_script.h"
#include "doing.h"
#include "intent.h"
#include "sim.h"

static void make_sim(Sim *sim)
{
    Settings set = settings_default();
    snprintf(set.brain_name, sizeof(set.brain_name), "script");
    set.start_share = 0.0f;
    set.founders_per_sea_cell = 0.0f;
    set.min_creatures = 0;
    CHECK(sim_init(sim, &set, 7, 32, 32));
    if (sim->world.terrain == NULL) {
        return;
    }
    for (int i = 0; i < 32 * 32; i++) {
        sim->world.terrain[i] = TERRAIN_SOIL;
        sim->world.veg[i] = 0;
    }
}

static int spawn_at(Sim *sim, int x, int y)
{
    int slot = pool_spawn(&sim->pool, &sim->world, x, y);
    CHECK(slot >= 0);
    Creature *c = &sim->pool.items[slot];
    c->energy = 1.0f; /* hungry */
    c->health = 10.0f;
    c->since_meal = 100;
    c->current = (Action){.kind = ACT_REST, .hold = 1};
    return slot;
}

/* One tick of slot's creature: it did `kind` and ended on x, y. */
static void tick(Sim *sim, int slot, int kind, int x, int y)
{
    Creature *c = &sim->pool.items[slot];
    sim->world.occupant[world_idx(&sim->world, c->x, c->y)] = -1;
    c->x = x;
    c->y = y;
    sim->world.occupant[world_idx(&sim->world, x, y)] = slot;
    c->current.kind = (uint8_t)kind;
    sim->pool.now = (uint32_t)sim->tick;
    sim->tick++;
    intents_note(&sim->intents, sim);
}

static int goal(const Sim *sim, int slot)
{
    return intents_goal(&sim->intents, slot, sim->pool.items[slot].id, sim->tick);
}

static bool says(const Sim *sim, int slot, const char *want)
{
    char out[DOING_LEN];
    doing_text(sim, &sim->pool.items[slot], out, sizeof(out));
    if (strcmp(out, want) != 0) {
        printf("  said \"%s\", wanted \"%s\"\n", out, want);
        return false;
    }
    return true;
}

/* Walking east to a remembered meal, turning and pausing on the way: the line
 * stays on the walk, where the tick alone would say "looking around" and
 * "resting" in turn. */
static void test_walk_to_food_holds(void)
{
    Sim sim;
    make_sim(&sim);
    int a = spawn_at(&sim, 2, 10);
    Creature *c = &sim.pool.items[a];
    c->genome.g[GENE_PLACE_MEMORY] = 1.0f;
    c->meal_known = 1;
    c->meal_x = 12;
    c->meal_y = 10;
    c->meal_at = 0;
    int kinds[] = {ACT_MOVE, ACT_MOVE, ACT_TURN_LEFT, ACT_MOVE, ACT_REST,
                   ACT_MOVE, ACT_MOVE, ACT_TURN_RIGHT, ACT_MOVE, ACT_REST};
    int x = 2;
    bool held = true;
    for (int i = 0; i < 10; i++) {
        if (kinds[i] == ACT_MOVE) {
            x++;
        }
        tick(&sim, a, kinds[i], x, 10);
        if (i >= INTENT_SETTLE) {
            held = held && goal(&sim, a) == GOAL_TO_FOOD;
        }
    }
    CHECK(held);
    CHECK(says(&sim, a, "walking to food"));
    /* Walking away from it, it is no longer walking to food. */
    for (int i = 0; i < 8; i++) {
        x--;
        tick(&sim, a, ACT_MOVE, x, 10);
    }
    CHECK(goal(&sim, a) == GOAL_SEARCH);
    CHECK(says(&sim, a, "searching for food"));
    sim_free(&sim);
}

/* A calm goal needs INTENT_SETTLE ticks running to show; a hit shows at once. */
static void test_settling(void)
{
    Sim sim;
    make_sim(&sim);
    int a = spawn_at(&sim, 5, 5);
    Creature *c = &sim.pool.items[a];
    c->energy = 1000.0f; /* not hungry */
    for (int i = 0; i < 8; i++) {
        tick(&sim, a, ACT_REST, 5, 5);
    }
    CHECK(goal(&sim, a) == GOAL_REST);
    for (int i = 0; i < INTENT_SETTLE - 1; i++) {
        tick(&sim, a, ACT_TURN_LEFT, 5, 5);
        CHECK(goal(&sim, a) == GOAL_REST);
    }
    tick(&sim, a, ACT_TURN_LEFT, 5, 5);
    CHECK(goal(&sim, a) == GOAL_LOOK);
    CHECK(says(&sim, a, "looking around"));
    /* Struck by a creature beside it: at once. */
    int b = spawn_at(&sim, 6, 5);
    c = &sim.pool.items[a];
    c->recent_hits[0] = (Hit){sim.pool.items[b].id, (uint32_t)sim.tick};
    c->hits_taken = 1;
    tick(&sim, a, ACT_REST, 5, 5);
    CHECK(goal(&sim, a) == GOAL_HIT);
    tick(&sim, a, ACT_MOVE, 4, 5);
    char want[DOING_LEN], name[16];
    name_from_id(sim.pool.items[b].id, name, sizeof(name));
    snprintf(want, sizeof(want), "running from %s", name);
    CHECK(says(&sim, a, want));
    sim_free(&sim);
}

/* Afraid of an attack and getting away from it: at once, and only then. One
 * that walks towards it, or stays, is not fleeing. */
static void test_fleeing(void)
{
    Sim sim;
    make_sim(&sim);
    int a = spawn_at(&sim, 5, 5);
    Creature *c = &sim.pool.items[a];
    c->energy = 1000.0f;
    for (int i = 0; i < 8; i++) {
        tick(&sim, a, ACT_REST, 5, 5);
    }
    c->danger = 0.5f;
    c->danger_x = 3;
    c->danger_y = 5;
    tick(&sim, a, ACT_REST, 5, 5); /* afraid, but staying */
    CHECK(goal(&sim, a) == GOAL_REST);
    tick(&sim, a, ACT_TURN_RIGHT, 5, 5);
    tick(&sim, a, ACT_MOVE, 6, 5);
    CHECK(goal(&sim, a) == GOAL_FLEE);
    CHECK(says(&sim, a, "fleeing an attack"));
    /* Its fear gone, it settles into what it does next. */
    c->danger = 0.0f;
    for (int i = 0; i < INTENT_SETTLE + 4; i++) {
        tick(&sim, a, ACT_REST, 6, 5);
    }
    CHECK(goal(&sim, a) == GOAL_REST);
    /* Towards it: not fleeing. */
    c->danger = 0.5f;
    c->danger_x = 14;
    tick(&sim, a, ACT_MOVE, 7, 5);
    CHECK(goal(&sim, a) != GOAL_FLEE);
    sim_free(&sim);
}

/* A meal keeps the line on eating through the pauses between bites, and names
 * the food: here a carcass all round. */
static void test_eating_holds(void)
{
    Sim sim;
    make_sim(&sim);
    int a = spawn_at(&sim, 5, 5);
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            sim.world.carrion[world_idx(&sim.world, 5 + dx, 5 + dy)] = 1.0f;
        }
    }
    Creature *c = &sim.pool.items[a];
    c->genome.g[GENE_MEAT] = 1.0f;
    for (int i = 0; i < 12; i++) {
        bool bite = i % 3 != 2;
        c->since_meal = bite ? 1 : 2;
        tick(&sim, a, bite ? ACT_BITE : ACT_TURN_RIGHT, 5, 5);
        if (i >= 1) {
            CHECK(goal(&sim, a) == GOAL_EAT);
        }
    }
    CHECK(says(&sim, a, "feeding on a carcass"));
    sim_free(&sim);
}

/* A history is its creature's: a newborn in a dead one's slot, or a tick that
 * was not noted, starts it again. */
static void test_history_is_its_own(void)
{
    Sim sim;
    make_sim(&sim);
    int a = spawn_at(&sim, 5, 5);
    for (int i = 0; i < 6; i++) {
        tick(&sim, a, ACT_TURN_LEFT, 5, 5);
    }
    IntentStep st[INTENT_KEEP];
    uint32_t id = sim.pool.items[a].id;
    CHECK(intents_recent(&sim.intents, a, id, sim.tick, st, INTENT_KEEP) == 6);
    CHECK(intents_recent(&sim.intents, a, id + 1, sim.tick, st, INTENT_KEEP) == 0);
    CHECK(intents_goal(&sim.intents, a, id, sim.tick + 1) == -1); /* a gap */
    sim.tick += 3; /* ticks nobody noted */
    tick(&sim, a, ACT_REST, 5, 5);
    CHECK(intents_recent(&sim.intents, a, id, sim.tick, st, INTENT_KEEP) == 1);
    sim_free(&sim);
}

/* Noting changes nothing in the world: two worlds stepped alike, one with its
 * history wiped every tick, keep the same fingerprint. */
static void test_world_unchanged(void)
{
    Settings set = settings_default();
    Sim a, b;
    CHECK(sim_init(&a, &set, 3, 48, 32));
    CHECK(sim_init(&b, &set, 3, 48, 32));
    for (int i = 0; i < 200; i++) {
        sim_step(&a);
        sim_step(&b);
        intents_clear(&b.intents);
    }
    CHECK(sim_checksum(&a) == sim_checksum(&b));
    sim_free(&a);
    sim_free(&b);
}

/* A fed creature moving about: before any tick is noted (a loaded world
 * before its first tick) the line says only that it moves; once the history
 * holds a few steps about one place, it is wandering. */
static void test_wandering_needs_history(void)
{
    Sim sim;
    make_sim(&sim);
    int s = spawn_at(&sim, 10, 10);
    Creature *c = &sim.pool.items[s];
    c->energy = creature_mate_needs(c, &sim.set); /* not hungry */
    c->current.kind = ACT_MOVE;
    CHECK(says(&sim, s, "on the move"));
    for (int i = 0; i < INTENT_KEEP; i++) {
        tick(&sim, s, ACT_MOVE, 10 + i % 2, 10);
    }
    CHECK(says(&sim, s, "wandering"));
    sim_free(&sim);
}

int main(void)
{
    CHECK(brain_register(&BRAIN_SCRIPT));
    test_walk_to_food_holds();
    test_settling();
    test_fleeing();
    test_eating_holds();
    test_history_is_its_own();
    test_world_unchanged();
    test_wandering_needs_history();
    TEST_SUMMARY();
}
