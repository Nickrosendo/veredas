/* alarm: who notices an attack, what it remembers, what it feels of it, and
 * how a warning is passed on. Small worlds made by hand. */
#include "test.h"

#include <math.h>
#include <stdio.h>

#include "alarm.h"
#include "grudge.h"
#include "brain.h"
#include "brain_script.h"
#include "chronicle.h"
#include "sim.h"

static bool near(float a, float b)
{
    return fabsf(a - b) < 1e-4f;
}

static void make_world(World *w, int width, int height)
{
    CHECK(world_init(w, width, height));
    for (int i = 0; i < width * height; i++) {
        w->terrain[i] = TERRAIN_SOIL;
        w->fertility[i] = 1.0f;
    }
}

/* A plant-eater of middling sight whose genome is like nobody else's: n picks
 * values no other n is near, so no two are relatives. */
static int spawn(Pool *p, World *w, int x, int y, int n, const Settings *s)
{
    int idx = pool_spawn(p, w, x, y);
    CHECK(idx >= 0);
    Creature *c = &p->items[idx];
    Rng r;
    rng_seed(&r, (uint64_t)n + 1);
    genome_random(&c->genome, &r, s);
    c->genome.g[GENE_SIZE] = 0.5f;
    c->genome.g[GENE_SIGHT] = 0.5f;
    c->genome.g[GENE_LEAF] = 1.0f;
    c->genome.g[GENE_FRUIT] = 0.0f;
    c->genome.g[GENE_MEAT] = 0.0f;
    c->genome.g[GENE_SWIM] = 0.0f;
    c->genome.g[GENE_WINGS] = 0.0f;
    c->genome.g[GENE_NIGHT_EYES] = 0.0f;
    c->health = 10.0f;
    c->energy = 50.0f;
    return idx;
}

static void test_sight_and_sound_fade(void)
{
    Settings s = settings_default();
    World w;
    make_world(&w, 64, 64);
    Pool p;
    CHECK(pool_init(&p, 4));
    int a = spawn(&p, &w, 30, 40, 1, &s);
    Creature *c = &p.items[a];
    c->heading = HEADING_NORTH;
    /* Ahead: exactly the game's own clarity at its own sight. */
    float sight = creature_view_sight(c, 1.0f, &s);
    CHECK(near(alarm_sight(&w, c, 30, 37, 1.0f, &s), view_clarity(3.0f, sight)));
    /* Ever less with distance and never a step bigger than the fading's own,
     * and heard the same way; a kill farther than a hit. */
    float seen = 1.0f, hit = 1.0f, kill = 1.0f;
    for (int d = 1; d < 25; d++) {
        float now = alarm_sight(&w, c, 30, 40 - d, 1.0f, &s);
        CHECK(now <= seen && seen - now < 0.3f);
        seen = now;
        float h = alarm_sound(c, (float)d, false, &s);
        float k = alarm_sound(c, (float)d, true, &s);
        CHECK(h <= hit && k <= kill && k >= h);
        CHECK(h == 0.0f || k > h);
        hit = h;
        kill = k;
    }
    CHECK(seen == 0.0f && hit == 0.0f && kill == 0.0f);
    /* To the side as in front; behind far less, but not never. */
    float ahead = alarm_sight(&w, c, 30, 37, 1.0f, &s);
    CHECK(near(alarm_sight(&w, c, 33, 40, 1.0f, &s), ahead));
    float behind = alarm_sight(&w, c, 30, 43, 1.0f, &s);
    CHECK(near(behind, ahead * s.notice_behind) && behind > 0.0f);
    float aslant = alarm_sight(&w, c, 32, 42, 1.0f, &s);
    CHECK(aslant > behind && aslant < ahead);
    /* Night shortens it, better sight reaches farther, across the edge too. */
    CHECK(alarm_sight(&w, c, 30, 37, 0.0f, &s) < ahead);
    c->genome.g[GENE_SIGHT] = 1.0f;
    CHECK(alarm_sight(&w, c, 30, 37, 1.0f, &s) > ahead);
    c->y = 1;
    CHECK(near(alarm_sight(&w, c, 30, 62, 1.0f, &s), view_clarity(3.0f, 6.0f)));
    /* Asleep it only hears; hibernating, nothing. */
    c->current.kind = ACT_SLEEP;
    CHECK(alarm_sight(&w, c, 30, 0, 1.0f, &s) == 0.0f);
    CHECK(alarm_sound(c, 1.0f, false, &s) > 0.0f);
    c->hibernating = 1;
    CHECK(alarm_sound(c, 1.0f, true, &s) == 0.0f);
    pool_free(&p);
    world_free(&w);
}

/* How often, of n tries, the creature in slot c notices a hit by a on t. */
static int times_noticed(World *w, Pool *p, int a, int t, int c, bool killed,
                         const Settings *s, int n)
{
    Rng r;
    rng_seed(&r, 99);
    Creature before = p->items[c];
    before.danger = 0.0f; /* an earlier test may have scared it */
    p->items[c] = before;
    int count = 0;
    for (int k = 0; k < n; k++) {
        (void)alarm_attack(w, p, a, t, killed, s, &r);
        count += p->items[c].danger > 0.0f;
        p->items[c] = before;
    }
    return count;
}

static void test_who_notices(void)
{
    Settings s = settings_default();
    World w;
    make_world(&w, 64, 64);
    Pool p;
    CHECK(pool_init(&p, 12));
    p.light = 1.0f;
    int a = spawn(&p, &w, 30, 30, 1, &s);
    int t = spawn(&p, &w, 30, 29, 2, &s);
    int by = spawn(&p, &w, 32, 32, 3, &s);
    p.items[by].heading = HEADING_NORTH;
    int often = times_noticed(&w, &p, a, t, by, false, &s, 1000);
    CHECK(often > 300 && often < 1000); /* a chance, not a rule */
    /* As clear as it was: remembered where, and how strong. */
    Rng r;
    rng_seed(&r, 5);
    int scared = 0;
    for (int k = 0; k < 50 && scared == 0; k++) {
        scared = alarm_attack(&w, &p, a, t, false, &s, &r);
    }
    CHECK(scared == 1);
    float seen = alarm_sight(&w, &p.items[by], 30, 29, 1.0f, &s);
    float heard = alarm_sound(&p.items[by], sqrtf(13.0f), false, &s);
    CHECK(near(p.items[by].danger, sqrtf(seen)) ||
          near(p.items[by].danger, sqrtf(heard)));
    CHECK(p.items[by].danger_x == 30 && p.items[by].danger_y == 29);
    /* Neither the attacker nor the one attacked. */
    CHECK(p.items[a].danger == 0.0f && p.items[t].danger == 0.0f);
    /* A stronger fear stays against a weaker one, and gives way to a stronger. */
    CHECK(!alarm_scare(&p.items[by], 1, 1, 0.01f));
    CHECK(p.items[by].danger_x == 30);
    CHECK(alarm_scare(&p.items[by], 1, 1, 0.99f));
    CHECK(p.items[by].danger_x == 1 && p.items[by].danger == 0.99f);
    p.items[by].danger = 0.0f;
    /* A relative of the attacker is not scared; nor is the dying. */
    Genome own = p.items[by].genome;
    p.items[by].genome = p.items[a].genome;
    CHECK(times_noticed(&w, &p, a, t, by, true, &s, 300) == 0);
    p.items[by].genome = own;
    p.items[by].health = 0.0f;
    CHECK(times_noticed(&w, &p, a, t, by, true, &s, 300) == 0);
    p.items[by].health = 10.0f;
    /* A hunter notices as well as anyone. */
    p.items[by].genome.g[GENE_MEAT] = 1.0f;
    p.items[by].genome.g[GENE_LEAF] = 0.0f;
    CHECK(times_noticed(&w, &p, a, t, by, false, &s, 300) > 60);
    p.items[by].genome = own;
    /* A sleeper hears a kill near by, now and then, and wakes; a hibernator
     * sleeps on. */
    Creature *c = &p.items[by];
    c->current.kind = ACT_SLEEP;
    c->hold_left = 9;
    int woken = times_noticed(&w, &p, a, t, by, true, &s, 1000);
    CHECK(woken > 50 && woken < 900);
    for (int k = 0; k < 200 && creature_asleep(c); k++) {
        (void)alarm_attack(&w, &p, a, t, true, &s, &r);
    }
    CHECK(!creature_asleep(c) && c->hold_left == 0);
    c->danger = 0.0f;
    c->current.kind = ACT_SLEEP;
    c->hibernating = 1;
    CHECK(times_noticed(&w, &p, a, t, by, true, &s, 300) == 0);
    pool_free(&p);
    world_free(&w);
}

static void test_areas(void)
{
    Settings s = settings_default();
    World w;
    make_world(&w, 64, 64);
    Pool p;
    CHECK(pool_init(&p, 12));
    p.light = 1.0f;
    int a = spawn(&p, &w, 30, 30, 1, &s);
    int t = spawn(&p, &w, 30, 29, 2, &s);
    int land = spawn(&p, &w, 32, 31, 3, &s);
    int sea = spawn(&p, &w, 29, 31, 4, &s);
    p.items[sea].genome.g[GENE_SWIM] = 1.0f;
    int bird = spawn(&p, &w, 31, 32, 5, &s);
    p.items[bird].genome.g[GENE_WINGS] = 1.0f;
    w.occupant[world_idx(&w, 31, 32)] = -1;
    w.sky[SKY_LOW][world_idx(&w, 31, 32)] = bird;
    p.items[bird].up = 1;
    CHECK(alarm_area(&w, &p.items[land]) == AREA_LAND);
    CHECK(alarm_area(&w, &p.items[sea]) == AREA_SEA);
    CHECK(alarm_area(&w, &p.items[bird]) == AREA_SKY);
    /* On land: the land animal only. */
    CHECK(times_noticed(&w, &p, a, t, land, false, &s, 200) > 0);
    CHECK(times_noticed(&w, &p, a, t, sea, false, &s, 200) == 0);
    CHECK(times_noticed(&w, &p, a, t, bird, false, &s, 200) == 0);
    /* A dive from the sky at a land animal: land and sky. */
    w.occupant[world_idx(&w, 30, 30)] = -1;
    w.sky[SKY_LOW][world_idx(&w, 30, 30)] = a;
    p.items[a].up = 1;
    CHECK(times_noticed(&w, &p, a, t, land, false, &s, 200) > 0);
    CHECK(times_noticed(&w, &p, a, t, sea, false, &s, 200) == 0);
    CHECK(times_noticed(&w, &p, a, t, bird, false, &s, 200) > 0);
    /* In the sea: the sea animal only. */
    p.items[a].up = 0;
    p.items[a].genome.g[GENE_SWIM] = 1.0f;
    p.items[t].genome.g[GENE_SWIM] = 1.0f;
    CHECK(times_noticed(&w, &p, a, t, land, false, &s, 200) == 0);
    CHECK(times_noticed(&w, &p, a, t, sea, false, &s, 200) > 0);
    CHECK(times_noticed(&w, &p, a, t, bird, false, &s, 200) == 0);
    pool_free(&p);
    world_free(&w);
}

/* A real attack: a hit that lands is noticed, a miss scares nobody and draws
 * nothing more. */
static void test_only_a_hit_scares(void)
{
    Settings s = settings_default();
    s.territory_drive = 0.0f;
    s.family_peace = 1.0f;
    s.colour_peace = 0.0f;
    s.wing_dodge = 0.0f;
    World w;
    make_world(&w, 64, 64);
    Pool p;
    CHECK(pool_init(&p, 12));
    p.light = 1.0f;
    int a = spawn(&p, &w, 30, 30, 1, &s);
    int t = spawn(&p, &w, 30, 29, 2, &s);
    int by = spawn(&p, &w, 31, 30, 3, &s);
    p.items[a].heading = HEADING_NORTH;
    p.items[by].heading = HEADING_NORTH;
    p.items[t].health = 1e6f;
    Rng r;
    rng_seed(&r, 8);
    int after_hit = 0, after_miss = 0;
    for (int k = 0; k < 400; k++) {
        uint32_t hits = p.items[t].hits_taken;
        p.items[by].danger = 0.0f;
        creature_act(&w, &p, a, (Action){.kind = ACT_ATTACK, .hold = 1}, &s, &r);
        bool scared = p.items[by].danger > 0.0f;
        if (p.items[t].hits_taken > hits) {
            after_hit += scared;
        } else {
            after_miss += scared;
        }
    }
    CHECK(after_hit > 20);
    CHECK(after_miss == 0);
    pool_free(&p);
    world_free(&w);
}

/* The fear fades evenly: the greatest in danger_ticks ticks, a half in half. */
static void test_fades(void)
{
    Settings s = settings_default();
    float full = 1.0f, half = 0.5f;
    int full_ticks = 0, half_ticks = 0;
    while (full > 0.0f && full_ticks < 100) {
        full = alarm_fade(full, &s);
        full_ticks++;
    }
    while (half > 0.0f && half_ticks < 100) {
        half = alarm_fade(half, &s);
        half_ticks++;
    }
    CHECK(full_ticks == 12 && half_ticks == 6);
    Creature c = {.health = 5.0f, .energy = 10.0f, .danger = 1.0f};
    CHECK(creature_upkeep(&c, &s));
    CHECK(near(c.danger, 11.0f / 12.0f));
}

static void test_senses(void)
{
    Settings s = settings_default();
    World w;
    make_world(&w, 64, 64);
    Pool p;
    CHECK(pool_init(&p, 4));
    int a = spawn(&p, &w, 30, 30, 1, &s);
    Creature *c = &p.items[a];
    c->heading = HEADING_NORTH;
    c->danger = 0.8f;
    /* Where it is, and the one sense that says so (-1: behind, none). */
    static const struct { int x, y, sense; } PLACES[] = {
        {30, 26, SENSE_DANGER_AHEAD}, {31, 26, SENSE_DANGER_AHEAD},
        {26, 30, SENSE_DANGER_LEFT},  {26, 29, SENSE_DANGER_LEFT},
        {34, 31, SENSE_DANGER_RIGHT}, {34, 30, SENSE_DANGER_RIGHT},
        {30, 34, -1},                 {31, 34, -1}, {28, 34, -1},
    };
    for (size_t k = 0; k < sizeof(PLACES) / sizeof(PLACES[0]); k++) {
        c->danger_x = PLACES[k].x;
        c->danger_y = PLACES[k].y;
        Senses in;
        creature_sense(&w, &p, a, &s, &in);
        for (int v = SENSE_DANGER_LEFT; v <= SENSE_DANGER_RIGHT; v++) {
            CHECK(in.v[v] == (v == PLACES[k].sense ? 2.0f : 0.0f));
        }
        CHECK(near(in.v[SENSE_DANGER_NEAR], 2.0f / (1.0f + 4.0f / 32.0f)));
    }
    /* To a meat-eater it reads below 0. */
    c->genome.g[GENE_MEAT] = 1.0f;
    c->genome.g[GENE_LEAF] = 0.0f;
    c->danger_x = 30;
    c->danger_y = 26;
    Senses hunter;
    creature_sense(&w, &p, a, &s, &hunter);
    CHECK(hunter.v[SENSE_DANGER_AHEAD] == -2.0f);
    CHECK(near(hunter.v[SENSE_DANGER_NEAR], -2.0f / (1.0f + 4.0f / 32.0f)));
    /* Not afraid: nothing. */
    c->danger = 0.0f;
    Senses in;
    creature_sense(&w, &p, a, &s, &in);
    for (int v = SENSE_DANGER_LEFT; v <= SENSE_DANGER_NEAR; v++) {
        CHECK(in.v[v] == 0.0f);
    }
    pool_free(&p);
    world_free(&w);
}

/* A scared relative's call gives half its fear, of the same place; passed on
 * it halves again, and never comes back up. A stranger's gives none, nor does
 * a relative's that is not afraid. */
static void test_warning_passed_on(void)
{
    Settings set = settings_default();
    snprintf(set.brain_name, sizeof(set.brain_name), "script");
    set.start_share = 0.0f;
    set.founders_per_sea_cell = 0.0f;
    set.min_creatures = 0;
    set.veg_start_chance = 0.0f;
    /* Calls alone: c would also see a running from 8 cells away (the herd,
     * rules 16; tested in test_creature.c, test_herd_senses). */
    set.herd_fear_share = 0.0f;
    Sim sim;
    CHECK(sim_init(&sim, &set, 7, 64, 32));
    for (int i = 0; i < 64 * 32; i++) {
        sim.world.terrain[i] = TERRAIN_SOIL;
    }
    int a = spawn(&sim.pool, &sim.world, 10, 10, 1, &set);
    int b = spawn(&sim.pool, &sim.world, 14, 10, 1, &set);
    int c = spawn(&sim.pool, &sim.world, 18, 10, 1, &set); /* hears b, not a */
    int other = spawn(&sim.pool, &sim.world, 11, 10, 9, &set);
    Creature *it = sim.pool.items;
    it[a].danger = 1.0f;
    it[a].danger_x = 5;
    it[a].danger_y = 6;
    it[a].calling = 1;
    it[b].calling = 1; /* not afraid yet: warns nobody */
    Action say[SCRIPT_MAX];
    for (int k = 0; k < SCRIPT_MAX; k++) {
        say[k] = (Action){.kind = ACT_REST, .hold = 1, .call = 1.0f};
    }
    brain_script_load(&sim.brain, say, SCRIPT_MAX);
    sim_step(&sim);
    float fade = 1.0f / 12.0f;
    CHECK(near(it[a].danger, 1.0f - fade));
    CHECK(near(it[b].danger, 0.5f - fade));
    CHECK(it[b].danger_x == 5 && it[b].danger_y == 6);
    CHECK(it[c].danger == 0.0f);
    CHECK(it[other].danger == 0.0f);
    sim_step(&sim);
    CHECK(near(it[c].danger, 0.5f * (0.5f - fade) - fade));
    for (int k = 0; k < 14; k++) {
        brain_script_load(&sim.brain, say, SCRIPT_MAX);
        CHECK(it[b].danger <= 0.5f && it[c].danger <= 0.25f);
        sim_step(&sim);
    }
    CHECK(it[a].danger == 0.0f && it[b].danger == 0.0f && it[c].danger == 0.0f);
    sim_free(&sim);
}

/* A hit that scares SCATTER_MIN plant-eaters is an event for one of them. */
static void test_scatter_event(void)
{
    Settings s = settings_default();
    World w;
    make_world(&w, 64, 64);
    Pool p;
    CHECK(pool_init(&p, 20));
    p.light = 1.0f;
    Chronicle ch;
    CHECK(chronicle_init(&ch));
    p.chronicle = &ch;
    int a = spawn(&p, &w, 30, 30, 1, &s);
    int t = spawn(&p, &w, 30, 29, 2, &s);
    int herd[8];
    for (int k = 0; k < 8; k++) {
        herd[k] = spawn(&p, &w, 27 + k % 4 * 2, 31 + k / 4, 10 + k, &s);
        p.items[herd[k]].heading = HEADING_NORTH;
    }
    Rng r;
    rng_seed(&r, 3);
    int scared = alarm_attack(&w, &p, a, t, true, &s, &r);
    CHECK(scared >= SCATTER_MIN);
    int told = 0, most = herd[0];
    for (int k = 0; k < 8; k++) {
        told += (int)p.items[herd[k]].tally.scatters;
        if (p.items[herd[k]].danger > p.items[most].danger) {
            most = herd[k];
        }
    }
    CHECK(told == 1 && p.items[most].tally.scatters == 1);
    const LifeEvent *e = &p.items[most].events[0];
    CHECK(e->kind == LIFE_SCATTERED && e->other_id == p.items[a].id &&
          e->value == scared);
    /* Already scared, they do not scatter a second time. */
    scared = alarm_attack(&w, &p, a, t, true, &s, &r);
    CHECK(scared < SCATTER_MIN);
    chronicle_free(&ch);
    pool_free(&p);
    world_free(&w);
}

/* A scared founder's brain, every other weight 0: it turns from a danger in
 * front or to the side, walks on from one behind it, hungry or beside food,
 * and calls. Calm, or a hunter, it does neither. */
static void chances_of(const Senses *in, float chances[ACT_COUNT],
                       float *call)
{
    Settings set = settings_default();
    Genome g = {0};
    g.g[GENE_SURE] = 1.0f;
    g.g[GENE_LEAF] = 1.0f;
    genome_add_instinct(&g, &set);
    brain_net_chances(&g, NULL, in, chances);
    Brain b;
    CHECK(brain_open(&b, "net", &set, 1));
    Action a = {0};
    CHECK(b.decide(&b, 1, &g, NULL, in, &a));
    *call = a.call;
    brain_close(&b);
}

static void test_instinct_runs(void)
{
    float ch[ACT_COUNT], call;
    for (int hungry = 0; hungry <= 1; hungry++) {
        for (int food = 0; food <= 1; food++) {
            for (int k = 0; k < 4; k++) {
                Senses in = {0};
                in.v[SENSE_HUNGER] = (float)hungry;
                in.v[SENSE_REACH_FOOD] = (float)food;
                in.v[SENSE_DANGER_NEAR] = 1.6f;
                if (k < 3) {
                    in.v[SENSE_DANGER_LEFT + k] = 2.0f;
                }
                chances_of(&in, ch, &call);
                if (k == 0) {
                    CHECK(ch[ACT_TURN_RIGHT] > 0.6f); /* left: turn right */
                } else if (k == 1) {
                    CHECK(ch[ACT_TURN_LEFT] + ch[ACT_TURN_RIGHT] > 0.6f);
                } else if (k == 2) {
                    CHECK(ch[ACT_TURN_LEFT] > 0.6f);
                } else {
                    CHECK(ch[ACT_MOVE] > 0.6f); /* behind: walk on */
                }
                CHECK(call > 0.5f);
                /* A hunter's senses of it read below 0: to the same recipe
                 * that is calm. */
                Senses calm = in;
                for (int v = SENSE_DANGER_LEFT; v <= SENSE_DANGER_NEAR; v++) {
                    in.v[v] = -in.v[v];
                    calm.v[v] = 0.0f;
                }
                float calm_ch[ACT_COUNT], calm_call;
                chances_of(&in, ch, &call);
                chances_of(&calm, calm_ch, &calm_call);
                for (int o = 0; o < ACT_COUNT; o++) {
                    CHECK(fabsf(ch[o] - calm_ch[o]) < 0.15f);
                }
                CHECK(call < 0.0f && calm_call < 0.0f);
            }
        }
    }
}

/* A hunter reads an attack as somebody's meal, but one a herd is driving off
 * (grudge.h) reads it as a danger, as its prey does. */
static void test_driven_hunter_reads_danger(void)
{
    World w;
    make_world(&w, 64, 64);
    Creature c = {.alive = true, .x = 10, .y = 10, .heading = HEADING_EAST};
    c.genome.g[GENE_MEAT] = 1.0f;
    CHECK(creature_is_hunter(&c));
    Senses in = {0};
    alarm_sense(&w, &c, 1.0f, 14, 10, &in);
    CHECK(in.v[SENSE_DANGER_AHEAD] < 0.0f && in.v[SENSE_DANGER_NEAR] < 0.0f);
    c.driven = DRIVEN_NOW;
    alarm_sense(&w, &c, 1.0f, 14, 10, &in);
    CHECK(in.v[SENSE_DANGER_AHEAD] > 0.0f && in.v[SENSE_DANGER_NEAR] > 0.0f);
    c.driven = DRIVEN_RESTING;
    alarm_sense(&w, &c, 1.0f, 14, 10, &in);
    CHECK(in.v[SENSE_DANGER_AHEAD] < 0.0f);
    world_free(&w);
}

int main(void)
{
    CHECK(brain_register(&BRAIN_SCRIPT));
    test_sight_and_sound_fade();
    test_who_notices();
    test_areas();
    test_only_a_hit_scares();
    test_fades();
    test_senses();
    test_warning_passed_on();
    test_scatter_event();
    test_instinct_runs();
    test_driven_hunter_reads_danger();
    TEST_SUMMARY();
}
