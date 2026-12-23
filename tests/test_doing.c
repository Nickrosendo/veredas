/* doing_text: one line per case, on a small world made by hand. */
#include "test.h"

#include <stdio.h>  /* snprintf */
#include <stdbool.h>
#include <string.h> /* strcmp, strlen */

#include "brain.h"
#include "brain_script.h"
#include "chronicle.h"
#include "doing.h"
#include "grudge.h"
#include "fight.h" /* territory_warn, territory_forget */
#include "sim.h"

/* A 16x16 world of bare soil, nobody in it, and peace never holding: any
 * creature ahead is a target, so the attack lines can be tested. */
static void make_sim(Sim *sim)
{
    Settings set = settings_default();
    snprintf(set.brain_name, sizeof(set.brain_name), "script");
    set.start_share = 0.0f;
    set.founders_per_sea_cell = 0.0f;
    set.min_creatures = 0;
    /* Kinship is 1 only for identical genomes; two spawned ones differ. */
    set.family_peace = 1.0f;
    set.colour_peace = 0.0f; /* no two hues are closer than 0 */
    CHECK(sim_init(sim, &set, 7, 16, 16));
    /* With no world the lines below would write through NULL. */
    if (sim->world.terrain == NULL) {
        return;
    }
    for (int i = 0; i < 16 * 16; i++) {
        sim->world.terrain[i] = TERRAIN_SOIL;
        sim->world.veg[i] = 0;
    }
}

static Creature *spawn_at(Sim *sim, int x, int y)
{
    int slot = pool_spawn(&sim->pool, &sim->world, x, y);
    CHECK(slot >= 0);
    Creature *c = &sim->pool.items[slot];
    c->energy = 1.0f; /* hungry until a test says otherwise */
    c->health = 10.0f;
    c->current = (Action){.kind = ACT_REST, .hold = 1};
    return c;
}

/* Whether c's line is exactly want. */
static bool says(const Sim *sim, const Creature *c, const char *want)
{
    char out[DOING_LEN];
    doing_text(sim, c, out, sizeof(out));
    if (strcmp(out, want) != 0) {
        printf("  said \"%s\", wanted \"%s\"\n", out, want);
        return false;
    }
    return true;
}

static void test_sleep(void)
{
    Sim sim;
    make_sim(&sim);
    Creature *c = spawn_at(&sim, 4, 4);
    c->current.kind = ACT_SLEEP;
    c->hibernating = 1;
    CHECK(says(&sim, c, "hibernating"));
    c->hibernating = 0;
    sim.pool.light = 0.1f;
    CHECK(says(&sim, c, "asleep for the night"));
    sim.pool.light = 0.9f;
    CHECK(says(&sim, c, "napping"));
    sim_free(&sim);
}

static void test_attack(void)
{
    Sim sim;
    make_sim(&sim);
    Creature *c = spawn_at(&sim, 4, 4);
    c->heading = HEADING_EAST;
    c->current.kind = ACT_ATTACK;
    CHECK(says(&sim, c, "fighting")); /* nobody ahead */
    /* spawn may move the pool's array: c is looked up again after it. */
    uint32_t id = c->id;
    Creature *other = spawn_at(&sim, 5, 4);
    uint32_t other_id = other->id;
    /* Spawned bodies share one genome: kinship 1, and family is not struck. */
    other->genome.g[GENE_ARMOUR] = 1.0f - other->genome.g[GENE_ARMOUR];
    c = NULL;
    for (int i = 0; i < sim.pool.capacity; i++) {
        if (sim.pool.items[i].alive && sim.pool.items[i].id == id) {
            c = &sim.pool.items[i];
        }
    }
    CHECK(c != NULL);
    if (c == NULL) {
        sim_free(&sim);
        return;
    }
    char name[16], want[DOING_LEN];
    name_from_id(other_id, name, sizeof(name));
    snprintf(want, sizeof(want), "fighting %s", name);
    CHECK(says(&sim, c, want));
    c->genome.g[GENE_MEAT] = 1.0f;
    c->genome.g[GENE_LEAF] = 0.0f;
    c->genome.g[GENE_FRUIT] = 0.0f;
    snprintf(want, sizeof(want), "hunting %s", name);
    CHECK(says(&sim, c, want));
    sim_free(&sim);
}

/* Going at the animal that killed its parent with its herd, and
 * being driven off; and the lines for who only remembers. */
static void test_grudge_words(void)
{
    Sim sim;
    make_sim(&sim);
    uint32_t id = spawn_at(&sim, 4, 4)->id;
    uint32_t killer_id = spawn_at(&sim, 9, 4)->id;
    int me = -1, k = -1;
    for (int i = 0; i < sim.pool.capacity; i++) {
        if (sim.pool.items[i].alive) {
            me = sim.pool.items[i].id == id ? i : me;
            k = sim.pool.items[i].id == killer_id ? i : k;
        }
    }
    CHECK(me >= 0 && k >= 0);
    Creature *c = &sim.pool.items[me], *killer = &sim.pool.items[k];
    char name[16], want[64], line[64];
    name_from_id(killer_id, name, sizeof(name));
    CHECK(!doing_grudge_text(&sim, c, line, sizeof(line)) && line[0] == '\0');
    c->mother = 777;
    c->mother_slot = 3;
    c->grudge = (Grudge){.held = GRUDGE_MOTHER, .against = killer_id, .slot = k};
    CHECK(doing_grudge_text(&sim, c, line, sizeof(line)));
    snprintf(want, sizeof(want), "remembers %s, its mother's killer", name);
    CHECK(strcmp(line, want) == 0);
    CHECK(doing_remembering(&sim, 777) == 1 && doing_remembering(&sim, 778) == 0);
    c->current.kind = ACT_MOVE;
    c->aim = (Aim){.kind = AIM_QUARRY, .quarry_id = killer_id, .quarry_slot = k,
                   .grudge = CHARGE_HERD};
    snprintf(want, sizeof(want), "driving off %s with its herd", name);
    CHECK(says(&sim, c, want));
    CHECK(!doing_grudge_text(&sim, c, line, sizeof(line)));
    /* The longest name there is, 15 letters, fits the line whole. */
    CHECK(strlen("driving off  with its herd") + 15 < DOING_LEN);
    killer->current.kind = ACT_MOVE;
    killer->driven = DRIVEN_NOW;
    CHECK(says(&sim, killer, "driven off by a herd"));
    killer->driven = DRIVEN_RESTING;
    CHECK(!says(&sim, killer, "driven off by a herd"));
    doing_remember_text(0, killer_id, line, sizeof(line));
    CHECK(line[0] == '\0');
    doing_remember_text(1, killer_id, line, sizeof(line));
    snprintf(want, sizeof(want), "Its young one will remember %s", name);
    CHECK(strcmp(line, want) == 0);
    doing_remember_text(2, killer_id, line, sizeof(line));
    snprintf(want, sizeof(want), "Its 2 young will remember %s", name);
    CHECK(strcmp(line, want) == 0);
    sim_free(&sim);
}

static void test_eat_mate_move(void)
{
    Sim sim;
    make_sim(&sim);
    Creature *c = spawn_at(&sim, 4, 4);
    c->current.kind = ACT_BITE;
    CHECK(says(&sim, c, "eating"));
    c->current.kind = ACT_MATE;
    CHECK(says(&sim, c, "looking for a mate"));
    c->current.kind = ACT_MOVE;
    c->mate_wish = 10;
    CHECK(says(&sim, c, "looking for a mate"));
    c->mate_wish = 0;
    c->meal_known = 1;
    c->genome.g[GENE_PLACE_MEMORY] = 1.0f;
    CHECK(says(&sim, c, "walking to food"));
    /* A meal place remembered too long ago has faded: no longer food to walk
     * to. */
    sim.pool.now = c->meal_at + (uint32_t)creature_place_span(c, &sim.set);
    CHECK(says(&sim, c, "searching for food"));
    c->meal_known = 0;
    CHECK(says(&sim, c, "searching for food")); /* hungry */
    c->energy = creature_mate_needs(c, &sim.set);
    /* No history yet (a loaded world before its first tick): one step
     * cannot tell wandering from travelling, so the line does not guess. */
    CHECK(says(&sim, c, "on the move"));
    c->current.kind = ACT_TURN_LEFT;
    CHECK(says(&sim, c, "looking around"));
    sim_free(&sim);
}

static void test_rest(void)
{
    Sim sim;
    make_sim(&sim);
    Creature *c = spawn_at(&sim, 0, 0);
    CHECK(says(&sim, c, "resting")); /* hungry */
    c->energy = creature_mate_needs(c, &sim.set); /* above half of it */
    CHECK(says(&sim, c, "resting: not hungry"));
    /* A plant across the map's edge is still beside a creature at 0,0. */
    sim.world.veg[world_idx(&sim.world, 15, 15)] = 1;
    CHECK(says(&sim, c, "resting beside food: not hungry"));
    sim_free(&sim);
}

/* Every line, with the longest name, fits DOING_LEN; a small buffer is cut,
 * never overrun, and ends with '\0'. */
/* The territorial drive's warning, from both sides (rules 14). */
static void test_warning(void)
{
    Sim sim;
    make_sim(&sim);
    Creature *owner = spawn_at(&sim, 4, 4);
    Creature *stranger = spawn_at(&sim, 4, 3);
    int a = (int)(owner - sim.pool.items);
    int t = (int)(stranger - sim.pool.items);
    char name[16];
    char want[DOING_LEN];
    territory_warn(&sim.pool, a, t);
    name_from_id(stranger->id, name, sizeof(name));
    snprintf(want, sizeof(want), "warning off %s", name);
    CHECK(says(&sim, owner, want));
    name_from_id(owner->id, name, sizeof(name));
    snprintf(want, sizeof(want), "warned off by %s", name);
    CHECK(says(&sim, stranger, want));
    /* Over: neither side says it any more. */
    territory_forget(owner);
    char out[DOING_LEN];
    doing_text(&sim, stranger, out, sizeof(out));
    CHECK(strstr(out, "warned off") == NULL);
    sim_free(&sim);
}

/* The fight's words (the longer fights plan, Task 6), each only in its state:
 * held in talons or jaws, holding its prey, breaking away, holding off
 * (braced), worn out; none once the two are apart. */
static void test_fight_words(void)
{
    Sim sim;
    make_sim(&sim);
    Creature *x = spawn_at(&sim, 4, 4);
    Creature *y = spawn_at(&sim, 5, 4);
    int a = (int)(x - sim.pool.items);
    int t = (int)(y - sim.pool.items);
    sim.pool.now = 0;
    fight_join(&sim.pool, a, t);
    char xn[16], yn[16], want[DOING_LEN];
    name_from_id(x->id, xn, sizeof(xn));
    name_from_id(y->id, yn, sizeof(yn));
    x->fight_grip = GRIP_TALONS;
    snprintf(want, sizeof(want), "in the talons of %s", xn);
    CHECK(says(&sim, y, want));
    snprintf(want, sizeof(want), "gripping %s", yn);
    CHECK(says(&sim, x, want));
    x->fight_grip = GRIP_JAWS;
    snprintf(want, sizeof(want), "in the jaws of %s", xn);
    CHECK(says(&sim, y, want));
    snprintf(want, sizeof(want), "holding %s in its jaws", yn);
    CHECK(says(&sim, x, want));
    x->fight_grip = GRIP_NONE;
    y->current.kind = ACT_MOVE;
    snprintf(want, sizeof(want), "breaking away from %s", xn);
    CHECK(says(&sim, y, want));
    y->current.kind = ACT_REST;
    y->braced = 1;
    snprintf(want, sizeof(want), "holding off %s", xn);
    CHECK(says(&sim, y, want));
    y->braced = 0;
    y->wind = 0.1f;
    snprintf(want, sizeof(want), "worn out, fighting %s", xn);
    CHECK(says(&sim, y, want));
    /* Apart: none of them. */
    fight_end(x);
    fight_end(y);
    char out[DOING_LEN];
    doing_text(&sim, y, out, sizeof(out));
    CHECK(strstr(out, "worn out") == NULL && strstr(out, xn) == NULL);
    sim_free(&sim);
}

static void test_fits(void)
{
    Sim sim;
    make_sim(&sim);
    Creature *c = spawn_at(&sim, 4, 4);
    c->energy = creature_mate_needs(c, &sim.set);
    sim.world.veg[world_idx(&sim.world, 4, 5)] = 1;
    char small[8];
    doing_text(&sim, c, small, sizeof(small));
    CHECK(strlen(small) == 7);
    CHECK(strcmp(small, "resting") == 0);
    sim_free(&sim);
}

int main(void)
{
    /* The scripted brain lives in the tests only; the Sim finds it by name. */
    CHECK(brain_register(&BRAIN_SCRIPT));
    test_sleep();
    test_attack();
    test_grudge_words();
    test_eat_mate_move();
    test_rest();
    test_warning();
    test_fight_words();
    test_fits();
    TEST_SUMMARY();
}
