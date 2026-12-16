/*
 * The fight state (rules 14): hits capped by a share of the target's health,
 * wind that swings and hits spend, bracing, breaking away, and the link
 * between two fighters that must never point at the wrong animal.
 */
#include "test.h"

#include <math.h>   /* fabsf */
#include <string.h> /* memcmp */

#include "creature.h"
#include "fight.h"
#include "settings.h"
#include "world.h"

static bool near(float a, float b)
{
    return fabsf(a - b) < 1e-4f;
}

/* A world of bare soil. */
static void make_world(World *w, int width, int height)
{
    CHECK(world_init(w, width, height));
    for (int i = 0; i < width * height; i++) {
        w->terrain[i] = TERRAIN_SOIL;
        w->fertility[i] = 1.0f;
    }
}

/* A size 1 plant-eater at full speed, at full health and well fed. hue sets
 * its colour, and with it whether two of them may strike each other: the
 * network weights are set apart from an all-zero genome's too, so that two
 * spawned with different hues are strangers by the genes as well. */
static int spawn(Pool *p, World *w, int x, int y, float hue, const Settings *s)
{
    int idx = pool_spawn(p, w, x, y);
    if (idx < 0) {
        return idx;
    }
    Creature *c = &p->items[idx];
    c->genome.g[GENE_SIZE] = 0.5f;
    c->genome.g[GENE_SPEED] = 1.0f;
    c->genome.g[GENE_LEAF] = 1.0f;
    c->genome.g[GENE_HUE] = hue;
    for (int i = GENE_TRAITS; i < GENOME_LEN; i++) {
        c->genome.g[i] = hue; /* 0 and 0.5 give kinship far below family_peace */
    }
    c->energy = 100.0f;
    c->health = creature_max_health(c, s);
    return idx;
}

/* Two strangers side by side: a at (3, 3) facing north, t right ahead. */
static void two_fighters(World *w, Pool *p, const Settings *s, int *a, int *t)
{
    make_world(w, 8, 8);
    CHECK(pool_init(p, 4));
    *a = spawn(p, w, 3, 3, 0.0f, s);
    *t = spawn(p, w, 3, 2, 0.5f, s);
}

static const Action ATTACK = {.kind = ACT_ATTACK, .hold = 1};

/* Settings in which wind never changes: no swing or hit spends it and no
 * rest gives it back, so the odds stay what size alone makes them. */
static Settings steady_wind(void)
{
    Settings s = settings_default();
    s.wind_strike_cost = 0.0f;
    s.wind_hit_cost = 0.0f;
    s.wind_regen = 0.0f;
    s.brace_wind = 0.0f;
    return s;
}

static void test_cap(void)
{
    Settings s = settings_default();
    CHECK(near(fight_cap(1.0f, 1.0f, false, &s), 0.25f));
    CHECK(near(fight_cap(2.5f, 1.0f, false, &s), 0.375f));
    CHECK(near(fight_cap(4.0f, 1.0f, false, &s), 0.5f));
    CHECK(near(fight_cap(10.0f, 1.0f, false, &s), 0.5f));
    CHECK(near(fight_cap(0.5f, 1.0f, false, &s), 0.25f)); /* smaller: the floor */
    CHECK(near(fight_cap(1.0f, 1.0f, true, &s), s.fight_dive_cap));
    CHECK(near(fight_cap(10.0f, 1.0f, true, &s), s.fight_dive_cap)); /* a dive is a dive */
    /* No size at all on either side: even, never a division by 0. */
    CHECK(near(fight_cap(0.0f, 0.0f, false, &s), 0.25f));
    CHECK(near(fight_cap(1.0f, 0.0f, false, &s), 0.5f));
}

/* Two of a size: a hit of bite_damage 15 against 30 health would kill in two,
 * but the cap holds each to a quarter, so it takes at least four. */
static void test_equals_need_four_hits(void)
{
    Settings s = steady_wind();
    Rng r;
    rng_seed(&r, 11);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    float max = creature_max_health(&p.items[t], &s);
    int landed = 0;
    for (int k = 0; k < 200 && p.items[t].health > 0.0f; k++) {
        float before = p.items[t].health;
        creature_act(&w, &p, a, ATTACK, &s, &r);
        if (p.items[t].health < before) {
            landed++;
            CHECK(before - p.items[t].health <= 0.25f * max + 1e-4f);
        }
    }
    CHECK(p.items[t].health <= 0.0f);
    CHECK(landed >= 4);
    pool_free(&p);
    world_free(&w);
}

static void test_hit_share(void)
{
    Creature c = {.wind = 0.0f};
    CHECK(near(fight_hit_share(&c), 0.5f));
    c.wind = 1.0f;
    CHECK(near(fight_hit_share(&c), 1.0f));
    c.wind = 0.5f;
    CHECK(near(fight_hit_share(&c), 0.75f));
}

static void test_escape_chance(void)
{
    Settings s = settings_default();
    Creature c = {.wind = 1.0f}, o = {.wind = 1.0f};
    c.genome.g[GENE_SPEED] = 0.5f;
    o.genome.g[GENE_SPEED] = 0.5f;
    CHECK(near(fight_escape_chance(&c, &o, &s), 0.5f));
    /* Out of wind it is slower, so the fresher one gets away more often. */
    o.wind = 0.0f;
    CHECK(fight_escape_chance(&c, &o, &s) > 0.5f);
    /* Neither can move at all: even, never 0 / 0. */
    s.speed_min = 0.0f;
    c.genome.g[GENE_SPEED] = 0.0f;
    o.genome.g[GENE_SPEED] = 0.0f;
    CHECK(near(fight_escape_chance(&c, &o, &s), 0.5f));
}

/* A newborn starts with its wind full and no fight. */
static void test_newborn(void)
{
    Settings s = settings_default();
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    CHECK(p.items[a].wind == 1.0f);
    CHECK(p.items[a].fight_with == 0);
    CHECK(p.items[a].fight_slot == -1);
    CHECK(p.items[a].braced == 0);
    CHECK(fight_opponent(&w, &p, a, &s) == -1);
    pool_free(&p);
    world_free(&w);
}

/* A landed hit joins the two, makes the target choose again, costs both wind;
 * a miss costs the attacker its swing all the same. */
static void test_hit_joins_and_costs_wind(void)
{
    Settings s = settings_default();
    Rng r;
    rng_seed(&r, 5);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    p.items[t].hold_left = 40; /* in the middle of a long action */
    p.now = 7;
    float health = p.items[t].health;
    int swings = 0;
    for (; swings < 50 && p.items[t].health == health; swings++) {
        creature_act(&w, &p, a, ATTACK, &s, &r);
    }
    CHECK(p.items[t].health < health);
    CHECK(fight_opponent(&w, &p, a, &s) == t);
    CHECK(fight_opponent(&w, &p, t, &s) == a);
    CHECK(p.items[a].fight_at == 7);
    CHECK(p.items[t].hold_left == 0);
    CHECK(near(p.items[t].wind, 1.0f - s.wind_hit_cost));
    /* The first swing came with full wind and nothing to regain; each after it
     * was engaged or not yet, so at most the regained wind sits on top. */
    CHECK(p.items[a].wind <= 1.0f - s.wind_strike_cost + 1e-4f);
    pool_free(&p);
    world_free(&w);
}

/* Engaged, an attack strikes the opponent whatever the heading: one beside it
 * is turned to, one on a diagonal is struck where it stands. */
static void test_engaged_attack_finds_the_opponent(void)
{
    Settings s = steady_wind();
    Rng r;
    rng_seed(&r, 9);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    fight_join(&p, a, t);
    p.items[a].heading = HEADING_SOUTH; /* its back to it */
    creature_act(&w, &p, a, ATTACK, &s, &r);
    CHECK(p.items[a].heading == HEADING_NORTH);
    /* Now to the north-east, a diagonal. */
    w.occupant[world_idx(&w, 3, 2)] = -1;
    w.occupant[world_idx(&w, 4, 2)] = t;
    p.items[t].x = 4;
    float health = p.items[t].health;
    for (int k = 0; k < 50 && p.items[t].health == health; k++) {
        creature_act(&w, &p, a, ATTACK, &s, &r);
    }
    CHECK(p.items[t].health < health);
    pool_free(&p);
    world_free(&w);
}

/* Bracing: ACT_REST while engaged takes back brace_wind wind, and a hit taken
 * before its next turn does brace_damage of what it would. */
static void test_brace(void)
{
    Settings s = steady_wind();
    s.brace_wind = 0.06f;
    s.bite_damage = 10.0f;
    s.fight_hit_cap = 1.0f; /* so 10 is the hit, whole */
    s.fight_hit_cap_big = 1.0f;
    Rng r;
    rng_seed(&r, 4);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    fight_join(&p, a, t);
    p.items[t].wind = 0.5f;
    creature_act(&w, &p, t, (Action){.kind = ACT_REST, .hold = 1}, &s, &r);
    CHECK(p.items[t].braced == 1);
    CHECK(near(p.items[t].wind, 0.56f));
    float health = p.items[t].health;
    for (int k = 0; k < 50 && p.items[t].health == health; k++) {
        creature_act(&w, &p, a, ATTACK, &s, &r);
    }
    CHECK(near(health - p.items[t].health, 6.0f));
    /* Its next turn ends the brace, whatever it does then. */
    creature_act(&w, &p, t, (Action){.kind = ACT_TURN_LEFT, .hold = 1}, &s, &r);
    CHECK(p.items[t].braced == 0);
    pool_free(&p);
    world_free(&w);
}

static void test_opponent_checks(void)
{
    Settings s = settings_default();
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    p.now = 100;
    fight_join(&p, a, t);
    CHECK(fight_opponent(&w, &p, a, &s) == t);
    /* Quiet: still on at fight_quiet ticks, over after. */
    p.now = 100 + (uint32_t)s.fight_quiet;
    CHECK(fight_opponent(&w, &p, a, &s) == t);
    p.now++;
    CHECK(fight_opponent(&w, &p, a, &s) == -1);
    p.now = 100;
    /* Flown off. */
    p.items[t].up = 1;
    CHECK(fight_opponent(&w, &p, a, &s) == -1);
    CHECK(fight_opponent(&w, &p, t, &s) == -1);
    p.items[t].up = 0;
    /* Not beside it any more (only the coordinates matter to the check). */
    p.items[t].y = 1;
    CHECK(fight_opponent(&w, &p, a, &s) == -1);
    p.items[t].y = 2;
    CHECK(fight_opponent(&w, &p, a, &s) == t);
    /* Across the world's edge, x = 0 and x = width - 1 are neighbours. */
    p.items[a].x = 0;
    p.items[t].x = w.w - 1;
    CHECK(fight_opponent(&w, &p, a, &s) == t);
    p.items[a].x = 3;
    p.items[t].x = 3;
    /* Dead, then its slot reused by a newborn: neither may be followed. */
    pool_kill(&p, &w, t, &s, DEATH_WOUNDS);
    CHECK(fight_opponent(&w, &p, a, &s) == -1);
    int born = spawn(&p, &w, 3, 2, 0.5f, &s);
    CHECK(born == t);
    CHECK(fight_opponent(&w, &p, a, &s) == -1);
    /* A broken slot number is no opponent either. */
    p.items[a].fight_slot = 99;
    CHECK(fight_opponent(&w, &p, a, &s) == -1);
    p.items[a].fight_slot = -1;
    CHECK(fight_opponent(&w, &p, a, &s) == -1);
    pool_free(&p);
    world_free(&w);
}

/* Two attackers on one victim: the victim's link is to the newest. When the
 * other dies the link stands; when the newest dies it is not followed, even
 * into a newborn in its slot. */
static void test_two_attackers(void)
{
    Settings s = settings_default();
    World w;
    make_world(&w, 8, 8);
    Pool p;
    CHECK(pool_init(&p, 4));
    int v = spawn(&p, &w, 3, 3, 0.5f, &s);
    int a = spawn(&p, &w, 3, 2, 0.0f, &s);
    int b = spawn(&p, &w, 4, 3, 0.0f, &s);
    p.now = 10;
    fight_join(&p, a, v);
    p.now = 11;
    fight_join(&p, b, v);
    CHECK(fight_opponent(&w, &p, v, &s) == b);
    CHECK(fight_opponent(&w, &p, a, &s) == v); /* a still fights v */
    pool_kill(&p, &w, a, &s, DEATH_WOUNDS);
    CHECK(fight_opponent(&w, &p, v, &s) == b);
    CHECK(fight_opponent(&w, &p, b, &s) == v);
    pool_kill(&p, &w, b, &s, DEATH_WOUNDS);
    CHECK(fight_opponent(&w, &p, v, &s) == -1);
    int born = spawn(&p, &w, 4, 3, 0.0f, &s);
    CHECK(born == b);
    CHECK(fight_opponent(&w, &p, v, &s) == -1);
    pool_free(&p);
    world_free(&w);
}

/* Shut in: every cell a step away from the opponent is rock, so a break-away
 * has nowhere to go. It fails, and with nothing in doubt draws nothing. */
static void test_break_away_shut_in(void)
{
    Settings s = settings_default();
    Rng r;
    rng_seed(&r, 2);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t); /* t to the north of a */
    fight_join(&p, a, t);
    /* The cells around a that are two from t: south-west, south, south-east. */
    w.terrain[world_idx(&w, 2, 4)] = TERRAIN_ROCK;
    w.terrain[world_idx(&w, 3, 4)] = TERRAIN_ROCK;
    w.terrain[world_idx(&w, 4, 4)] = TERRAIN_ROCK;
    Rng before = r;
    creature_act(&w, &p, a, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    CHECK(memcmp(&before, &r, sizeof(r)) == 0);
    CHECK(p.items[a].x == 3 && p.items[a].y == 3);
    CHECK(fight_opponent(&w, &p, a, &s) == t);
    pool_free(&p);
    world_free(&w);
}

/* A sure break-away (the opponent cannot move at all): it steps to the first
 * cell out of reach looking round from its heading, faces that way, and the
 * fight is over on both sides. */
static void test_break_away(void)
{
    Settings s = settings_default();
    s.speed_min = 0.0f;
    Rng r;
    rng_seed(&r, 2);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    p.items[t].genome.g[GENE_SPEED] = 0.0f;
    fight_join(&p, a, t);
    p.items[a].move_points = 0.0f; /* a break-away needs none */
    creature_act(&w, &p, a, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    /* From north, round clockwise: the first cell two from t is south-east. */
    CHECK(p.items[a].x == 4 && p.items[a].y == 4);
    CHECK(w.occupant[world_idx(&w, 4, 4)] == a);
    CHECK(w.occupant[world_idx(&w, 3, 3)] == -1);
    CHECK(p.items[a].heading == HEADING_EAST);
    CHECK(p.items[a].fight_with == 0);
    CHECK(p.items[t].fight_with == 0);
    CHECK(fight_opponent(&w, &p, t, &s) == -1);
    pool_free(&p);
    world_free(&w);
}

/* The escape cut (rules 21): the same sure break-away fails when a relative
 * of the attacker holds the fleeing animal as its quarry from straight across;
 * with pack_hold 0 it goes as before. */
static void test_escape_cut(void)
{
    for (int on = 0; on <= 1; on++) {
        Settings s = settings_default();
        s.speed_min = 0.0f;
        s.pack_hold = on ? 1.0f : 0.0f;
        Rng r;
        rng_seed(&r, 2);
        World w;
        Pool p;
        int a, t;
        two_fighters(&w, &p, &s, &a, &t); /* t to the north of a */
        p.items[t].genome.g[GENE_SPEED] = 0.0f;
        /* t's relative, south of a, on a as its quarry. */
        int m = spawn(&p, &w, 3, 4, 0.5f, &s);
        p.items[m].genome = p.items[t].genome;
        p.items[m].aim.kind = AIM_QUARRY;
        p.items[m].aim.quarry_id = p.items[a].id;
        p.items[m].aim.quarry_slot = a;
        CHECK(near(creature_pack_help(&w, &p, &p.items[t], &p.items[a], &s), 1.0f));
        fight_join(&p, a, t);
        creature_act(&w, &p, a, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
        bool escaped = !(p.items[a].x == 3 && p.items[a].y == 3);
        CHECK(escaped == !on);
        pool_free(&p);
        world_free(&w);
    }
}

/* Not engaged, wind comes back wind_regen a tick, never past 1. */
static void test_wind_returns(void)
{
    Settings s = settings_default();
    Rng r;
    rng_seed(&r, 2);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    p.items[a].wind = 0.5f;
    creature_act(&w, &p, a, (Action){.kind = ACT_TURN_LEFT, .hold = 1}, &s, &r);
    CHECK(near(p.items[a].wind, 0.5f + s.wind_regen));
    p.items[a].wind = 0.99f;
    creature_act(&w, &p, a, (Action){.kind = ACT_TURN_LEFT, .hold = 1}, &s, &r);
    CHECK(p.items[a].wind == 1.0f);
    /* Engaged, none comes back. */
    fight_join(&p, a, t);
    p.items[a].wind = 0.5f;
    creature_act(&w, &p, a, (Action){.kind = ACT_TURN_LEFT, .hold = 1}, &s, &r);
    CHECK(p.items[a].wind == 0.5f);
    pool_free(&p);
    world_free(&w);
}

/* With every cap at 1 and wind standing still, the cap changes nothing: each
 * landed hit takes exactly what hit_damage gives, weapon and armour and all. */
static void test_no_cap_no_change(void)
{
    Settings s = steady_wind();
    s.fight_hit_cap = 1.0f;
    s.fight_hit_cap_big = 1.0f;
    s.fight_dive_cap = 1.0f;
    Rng r;
    rng_seed(&r, 8);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    p.items[a].genome.g[GENE_WEAPON] = 0.5f;
    p.items[t].genome.g[GENE_ARMOUR] = 0.2f;
    /* hit_damage: bite_damage * size * (1 + weapon_damage * weapon), times
     * 1 - armour_block * armour. */
    float raw = s.bite_damage * 1.0f * (1.0f + s.weapon_damage * 0.5f) *
                (1.0f - s.armour_block * 0.2f);
    CHECK(raw < creature_max_health(&p.items[t], &s)); /* under even a cap of 1 */
    int landed = 0;
    for (int k = 0; k < 200; k++) {
        p.items[t].health = 1000.0f;
        creature_act(&w, &p, a, ATTACK, &s, &r);
        if (p.items[t].health < 1000.0f) {
            landed++;
            CHECK(fabsf(1000.0f - p.items[t].health - raw) < 1e-3f);
        }
    }
    CHECK(landed > 50);
    CHECK(p.items[a].wind == 1.0f);
    pool_free(&p);
    world_free(&w);
}

/* ---- the territorial drive warns before it strikes ---- */

static const Action REST = {.kind = ACT_REST, .hold = 1};

/* two_fighters, with a an adult holding a full territory gene and a certain
 * drive: t, a stranger right ahead, is always noticed. */
static void owner_and_stranger(World *w, Pool *p, Settings *s, int *a, int *t)
{
    s->territory_drive = 1.0f;
    two_fighters(w, p, s, a, t);
    p->items[*a].age = (uint32_t)s->mate_age;
    p->items[*a].genome.g[GENE_TERRITORY] = 1.0f;
}

/* The first time the drive fires it only threatens: no swing, no health lost,
 * and the stranger is scared of the owner's cell as by the clearest attack,
 * woken to choose again. Both sides can be read for the card. */
static void test_territory_warns_first(void)
{
    Settings s = settings_default();
    Rng r;
    rng_seed(&r, 4);
    World w;
    Pool p;
    int a, t;
    owner_and_stranger(&w, &p, &s, &a, &t);
    p.items[t].hold_left = 9;
    float energy = p.items[a].energy;
    float health = p.items[t].health;
    creature_act(&w, &p, a, REST, &s, &r);
    CHECK(p.items[a].energy == energy); /* a threat is not a swing */
    CHECK(p.items[t].health == health);
    CHECK(p.items[t].hits_taken == 0);
    CHECK(p.items[t].danger == 1.0f);
    CHECK(p.items[t].danger_x == 3 && p.items[t].danger_y == 3);
    CHECK(p.items[t].hold_left == 0);
    CHECK(p.items[a].warn_slot == t && p.items[a].warn_with == p.items[t].id);
    CHECK(territory_warned(&p, a, &s) == t);
    CHECK(territory_warner(&w, &p, t, &s) == a);
    CHECK(territory_warner(&w, &p, a, &s) == -1);
    pool_free(&p);
    world_free(&w);
}

/* A stranger still beside it when the grace is over is struck, then and not
 * before; the warning is over either way. */
static void test_territory_strikes_one_that_stays(void)
{
    Settings s = settings_default();
    Rng r;
    rng_seed(&r, 4);
    World w;
    Pool p;
    int a, t;
    owner_and_stranger(&w, &p, &s, &a, &t);
    creature_act(&w, &p, a, REST, &s, &r); /* the warning, at tick 0 */
    p.items[a].heading = HEADING_EAST;     /* looking away meanwhile */
    float energy = p.items[a].energy;
    for (int k = 1; k < s.territory_grace; k++) {
        p.now = (uint32_t)k;
        creature_act(&w, &p, a, REST, &s, &r);
        CHECK(p.items[a].energy == energy); /* waiting: no swing */
    }
    p.now = (uint32_t)s.territory_grace;
    creature_act(&w, &p, a, REST, &s, &r);
    CHECK(near(energy - p.items[a].energy, s.attack_cost)); /* it swung */
    CHECK(p.items[a].heading == HEADING_NORTH);             /* at t */
    CHECK(p.items[a].warn_slot == -1);
    pool_free(&p);
    world_free(&w);
}

/* A stranger that left in time is not struck, and settling the warning draws
 * no random number. */
static void test_territory_spares_one_that_left(void)
{
    Settings s = settings_default();
    Rng r;
    rng_seed(&r, 4);
    World w;
    Pool p;
    int a, t;
    owner_and_stranger(&w, &p, &s, &a, &t);
    creature_act(&w, &p, a, REST, &s, &r);
    /* It goes two cells north. */
    w.occupant[world_idx(&w, 3, 2)] = -1;
    p.items[t].y = 0;
    w.occupant[world_idx(&w, 3, 0)] = t;
    p.now = (uint32_t)s.territory_grace;
    float energy = p.items[a].energy;
    Rng before = r;
    creature_act(&w, &p, a, REST, &s, &r);
    CHECK(memcmp(&before, &r, sizeof(r)) == 0);
    CHECK(p.items[a].energy == energy);
    CHECK(p.items[t].hits_taken == 0);
    CHECK(p.items[a].warn_slot == -1);
    CHECK(territory_warner(&w, &p, t, &s) == -1);
    pool_free(&p);
    world_free(&w);
}

/* A warning to an animal that died, its slot taken by a newborn, is nobody's:
 * the newborn is never struck for it. And a grace of 0 strikes at once. */
static void test_territory_reused_slot_and_no_grace(void)
{
    Settings s = settings_default();
    Rng r;
    rng_seed(&r, 4);
    World w;
    Pool p;
    int a, t;
    owner_and_stranger(&w, &p, &s, &a, &t);
    creature_act(&w, &p, a, REST, &s, &r);
    p.items[t].id += 1000; /* as if it died and a newborn took the slot */
    CHECK(territory_warned(&p, a, &s) == -1);
    p.now = (uint32_t)s.territory_grace;
    float energy = p.items[a].energy;
    creature_act(&w, &p, a, REST, &s, &r);
    CHECK(p.items[a].energy == energy);
    CHECK(p.items[t].hits_taken == 0);
    pool_free(&p);
    world_free(&w);

    s.territory_grace = 0;
    owner_and_stranger(&w, &p, &s, &a, &t);
    energy = p.items[a].energy;
    creature_act(&w, &p, a, REST, &s, &r);
    CHECK(near(energy - p.items[a].energy, s.attack_cost));
    CHECK(p.items[a].warn_slot == -1);
    CHECK(territory_warned(&p, a, &s) == -1);
    pool_free(&p);
    world_free(&w);
}

/* ---- stoop and grapple: a flyer's fight ---- */

/* two_fighters with a a flyer, up over (3, 3): its strike from there aims at
 * whoever stands below or ahead, t at (3, 2) ahead. */
static void flyer_over_prey(World *w, Pool *p, const Settings *s, int *a, int *t)
{
    two_fighters(w, p, s, a, t);
    Creature *c = &p->items[*a];
    c->genome.g[GENE_WINGS] = 1.0f;
    w->occupant[world_idx(w, 3, 3)] = -1;
    w->sky[SKY_LOW][world_idx(w, 3, 3)] = *a;
    c->up = 1;
}

/* A dive that lands opens the fight with the talons in: the flyer keeps the
 * dive's cap against that same animal, and only that one. */
static void test_dive_grips(void)
{
    Settings s = steady_wind();
    s.attack_steepness = 0.0f;
    Rng r;
    rng_seed(&r, 9);
    World w;
    Pool p;
    int a, t;
    flyer_over_prey(&w, &p, &s, &a, &t);
    for (int k = 0; k < 50 && p.items[t].hits_taken == 0; k++) {
        creature_act(&w, &p, a, ATTACK, &s, &r);
    }
    CHECK(p.items[t].hits_taken == 1);
    CHECK(p.items[a].fight_grip == GRIP_TALONS);
    CHECK(p.items[t].fight_grip == GRIP_NONE);
    CHECK(fight_grip_at(&p, a, t) == GRIP_TALONS);
    CHECK(fight_grip_at(&p, t, a) == GRIP_NONE);
    /* Another animal in t's slot is not gripped. */
    p.items[t].id += 1000;
    CHECK(fight_grip_at(&p, a, t) != GRIP_TALONS);
    p.items[t].id -= 1000;
    fight_end(&p.items[a]);
    CHECK(p.items[a].fight_grip == GRIP_NONE);
    pool_free(&p);
    world_free(&w);
}

/* Talons in, with talon_hold 1 and grip_break 0 (the rule before
 * 2026-12-14): the flyer, down beside its prey, does not miss and draws no
 * random number for it; its hit keeps the dive's cap. */
static void test_talons_do_not_miss(void)
{
    Settings s = steady_wind();
    s.talon_hold = 1.0f;
    s.grip_break = 0.0f;
    s.attack_steepness = 16.0f; /* a small attacker would all but never land */
    Rng r;
    rng_seed(&r, 9);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    p.items[a].genome.g[GENE_WINGS] = 1.0f;
    p.items[a].genome.g[GENE_SIZE] = 0.0f; /* the smallest body */
    p.items[t].health = 1000.0f; /* lives through every hit */
    fight_join(&p, a, t);
    p.items[a].fight_grip = GRIP_TALONS; /* as after its dive */
    Rng before = r;
    creature_act(&w, &p, a, ATTACK, &s, &r);
    CHECK(p.items[t].hits_taken == 1);
    CHECK(memcmp(&before, &r, sizeof(r)) == 0);
    pool_free(&p);
    world_free(&w);
}

/* The talon grip's two settings (2026-12-14). With talon_hold 0 a gripped
 * strike must land by the odds, so a tiny flyer misses some; with grip_break,
 * relatives all round the prey shake the talons loose. */
static void test_talons_can_slip(void)
{
    Settings s = steady_wind();
    s.attack_steepness = 16.0f; /* a small attacker would all but never land */
    s.talon_hold = 0.0f;
    Rng r;
    rng_seed(&r, 9);
    World w;
    Pool p;
    make_world(&w, 8, 8);
    CHECK(pool_init(&p, 12));
    int a = spawn(&p, &w, 3, 3, 0.0f, &s);
    int t = spawn(&p, &w, 3, 2, 0.5f, &s);
    p.items[a].genome.g[GENE_WINGS] = 1.0f;
    p.items[a].genome.g[GENE_SIZE] = 0.0f;
    p.items[t].health = 1000.0f;
    fight_join(&p, a, t);
    int hits = 0;
    for (int k = 0; k < 20; k++) {
        p.items[a].fight_grip = GRIP_TALONS;
        p.items[a].energy = 10.0f;
        uint32_t before = p.items[t].hits_taken;
        creature_act(&w, &p, a, ATTACK, &s, &r);
        hits += p.items[t].hits_taken > before;
    }
    CHECK(hits < 20); /* no longer sure */
    /* Relatives on the other 7 cells round the prey: with grip_break 8 the
     * grip is always shaken loose. */
    s.talon_hold = 1.0f;
    s.grip_break = 8.0f;
    int dx[7] = {2, 4, 2, 4, 2, 4, 3}, dy[7] = {1, 1, 2, 2, 3, 3, 1};
    for (int k = 0; k < 7; k++) {
        int kin = spawn(&p, &w, dx[k], dy[k], 0.5f, &s);
        p.items[kin].genome = p.items[t].genome;
    }
    p.items[a].fight_grip = GRIP_TALONS;
    p.items[a].energy = 10.0f;
    creature_act(&w, &p, a, ATTACK, &s, &r);
    CHECK(p.items[a].fight_grip == GRIP_NONE);
    pool_free(&p);
    world_free(&w);
}

/* The gripped animal cannot walk away: its move fails without a draw, and the
 * fight goes on. */
static void test_gripped_cannot_walk_away(void)
{
    Settings s = settings_default();
    Rng r;
    rng_seed(&r, 9);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    p.items[a].genome.g[GENE_WINGS] = 1.0f;
    fight_join(&p, a, t);
    p.items[a].fight_grip = GRIP_TALONS;
    Rng before = r;
    creature_act(&w, &p, t, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    CHECK(memcmp(&before, &r, sizeof(r)) == 0);
    CHECK(p.items[t].x == 3 && p.items[t].y == 2);
    CHECK(fight_opponent(&w, &p, t, &s) == a);
    pool_free(&p);
    world_free(&w);
}

/* A flyer in a fight on the ground takes off when it moves and the sky above
 * is free, and up there the fight is over for both. */
static void test_flyer_takes_off(void)
{
    Settings s = settings_default();
    Rng r;
    rng_seed(&r, 9);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    p.items[a].genome.g[GENE_WINGS] = 1.0f;
    p.items[a].move_points = 1.0f;
    fight_join(&p, a, t);
    creature_act(&w, &p, a, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    CHECK(p.items[a].up == 1);
    CHECK(fight_opponent(&w, &p, a, &s) == -1);
    CHECK(fight_opponent(&w, &p, t, &s) == -1);
    pool_free(&p);
    world_free(&w);
}

/* A sea hunter that bites a sea animal holds it with its jaws: the held
 * animal cannot swim away, but the hunter's bites must still land (a draw),
 * and keep the ordinary cap. */
static void test_jaws_hold(void)
{
    Settings s = steady_wind();
    s.attack_steepness = 0.0f;
    Rng r;
    rng_seed(&r, 9);
    World w;
    Pool p;
    int a, t;
    two_fighters(&w, &p, &s, &a, &t);
    for (int i = 0; i < 8 * 8; i++) {
        w.terrain[i] = TERRAIN_WATER;
    }
    p.items[a].genome.g[GENE_SWIM] = 1.0f;
    p.items[a].genome.g[GENE_MEAT] = 1.0f; /* a hunter */
    p.items[a].genome.g[GENE_LEAF] = 0.0f;
    p.items[t].genome.g[GENE_SWIM] = 1.0f;
    p.items[t].health = 1000.0f;
    for (int k = 0; k < 50 && p.items[t].hits_taken == 0; k++) {
        creature_act(&w, &p, a, ATTACK, &s, &r);
    }
    CHECK(p.items[t].hits_taken == 1);
    CHECK(fight_grip_at(&p, a, t) == GRIP_JAWS);
    /* It cannot swim off, and no number is drawn for trying. */
    Rng before = r;
    creature_act(&w, &p, t, (Action){.kind = ACT_MOVE, .hold = 1}, &s, &r);
    CHECK(memcmp(&before, &r, sizeof(r)) == 0);
    CHECK(fight_opponent(&w, &p, t, &s) == a);
    /* Its next bite still draws: jaws hold, they do not aim. */
    before = r;
    creature_act(&w, &p, a, ATTACK, &s, &r);
    CHECK(memcmp(&before, &r, sizeof(r)) != 0);
    /* A land hunter's bite holds nothing. */
    fight_end(&p.items[a]);
    p.items[a].genome.g[GENE_SWIM] = 0.0f;
    fight_join(&p, a, t);
    CHECK(fight_grip_at(&p, a, t) == GRIP_NONE);
    pool_free(&p);
    world_free(&w);
}

int main(void)
{
    test_cap();
    test_equals_need_four_hits();
    test_hit_share();
    test_escape_chance();
    test_newborn();
    test_hit_joins_and_costs_wind();
    test_engaged_attack_finds_the_opponent();
    test_brace();
    test_opponent_checks();
    test_two_attackers();
    test_break_away_shut_in();
    test_break_away();
    test_escape_cut();
    test_wind_returns();
    test_no_cap_no_change();
    test_territory_warns_first();
    test_territory_strikes_one_that_stays();
    test_territory_spares_one_that_left();
    test_territory_reused_slot_and_no_grace();
    test_dive_grips();
    test_talons_do_not_miss();
    test_talons_can_slip();
    test_gripped_cannot_walk_away();
    test_flyer_takes_off();
    test_jaws_hold();
    TEST_SUMMARY();
}
