#include "test.h"

#include <math.h> /* fabsf */

#include "anim.h"
#include "art.h"
#include "brain.h"
#include "intent.h"
#include "settings.h"
#include "sim.h"
#include "sprite.h"

#define NEAR(a, b) (fabsf((a) - (b)) < 0.001f)

/* A real Sim with its creatures removed, so a test can place its own. */
static void empty_sim(Sim *s, int w, int h)
{
    Settings set = settings_default();
    CHECK(sim_init(s, &set, 1, w, h));
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive) {
            pool_kill(&s->pool, &s->world, i, &s->set, DEATH_WOUNDS);
        }
    }
    /* Every cell free, bare soil, so any position is allowed and nothing is
     * in reach of a bite. Killing leaves carrion behind, so this comes after. */
    for (int i = 0; i < w * h; i++) {
        s->world.terrain[i] = TERRAIN_SOIL;
        s->world.veg[i] = 0;
        s->world.carrion[i] = 0.0f;
    }
}

/* Moves a creature as the simulation would: occupant layer included. */
static void move_to(Sim *s, int slot, int x, int y)
{
    Creature *c = &s->pool.items[slot];
    s->world.occupant[world_idx(&s->world, c->x, c->y)] = -1;
    c->x = x;
    c->y = y;
    s->world.occupant[world_idx(&s->world, x, y)] = slot;
}

/* Sets the speed gene so one move takes exactly move_ticks ticks. */
static void set_move_ticks(Sim *s, int slot, float move_ticks)
{
    float speed = 1.0f / move_ticks;
    s->pool.items[slot].genome.g[GENE_SPEED] =
        (speed - s->set.speed_min) / (1.0f - s->set.speed_min);
}

static void test_glide_halfway(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    set_move_ticks(&s, slot, 4.0f);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    s.tick++;
    move_to(&s, slot, 11, 10);
    anim_update(&a, &s, 10, 0);
    s.tick += 1;
    anim_update(&a, &s, 10, 0);
    s.tick += 1;
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.x, 10.5f));
    CHECK(NEAR(p.y, 10.0f));
    CHECK(p.action == ACTION_WALK && p.frame >= 0 && p.frame < SPRITE_FRAMES[ACTION_WALK]);
    /* The fraction of a tick counts too: smooth between ticks. */
    anim_pose(&a, &s, slot, 0.5f, 0, &p);
    CHECK(NEAR(p.x, 10.625f));
    /* When the move is over: on the cell, and resting. */
    s.tick += 2;
    anim_update(&a, &s, 10, 0);
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.x, 11.0f));
    CHECK(p.action == ACTION_REST && p.frame >= 0 && p.frame < SPRITE_FRAMES[ACTION_REST]);
    anim_free(&a);
    sim_free(&s);
}

static void test_glide_across_wrap(void)
{
    Sim s;
    empty_sim(&s, 256, 16);
    int slot = pool_spawn(&s.pool, &s.world, 255, 5);
    set_move_ticks(&s, slot, 2.0f);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    s.tick++;
    move_to(&s, slot, 0, 5);
    anim_update(&a, &s, 10, 0);
    s.tick++;
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.x, 255.5f)); /* never about 127 */
    anim_free(&a);
    sim_free(&s);
}

static void test_jump_above_15_ticks(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    set_move_ticks(&s, slot, 4.0f);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 30, 0);
    s.tick++;
    move_to(&s, slot, 11, 10);
    anim_update(&a, &s, 30, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.5f, 0, &p);
    CHECK(NEAR(p.x, 11.0f));
    /* Jumping, but still walking for the tick after the move. */
    CHECK(p.action == ACTION_WALK && p.frame >= 0 && p.frame < SPRITE_FRAMES[ACTION_WALK]);
    anim_free(&a);
    sim_free(&s);
}

static void test_jump_when_several_ticks_passed(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    set_move_ticks(&s, slot, 4.0f);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    s.tick += 3;
    move_to(&s, slot, 13, 10);
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.x, 13.0f));
    anim_free(&a);
    sim_free(&s);
}

static void test_first_sight_does_not_glide(void)
{
    /* As after --load: a large tick, a creature already mid-world. */
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 40, 20);
    s.pool.items[slot].age = 5000;
    s.tick = 1000000;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.x, 40.0f));
    CHECK(NEAR(p.y, 20.0f));
    CHECK(p.action == ACTION_REST);
    CHECK(NEAR(p.pop, 1.0f)); /* old: no birth to show */
    anim_free(&a);
    sim_free(&s);
}

static void test_new_id_in_slot_forgets_old(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    s.pool.items[slot].age = 500;
    s.pool.items[slot].heading = HEADING_WEST;
    s.tick = 1000;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(p.flip);

    pool_kill(&s.pool, &s.world, slot, &s.set, DEATH_WOUNDS);
    s.world.carrion[world_idx(&s.world, 10, 10)] = 0.0f;
    int again = pool_spawn(&s.pool, &s.world, 50, 25);
    CHECK(again == slot); /* the free list hands the same slot back */
    s.tick++;
    anim_update(&a, &s, 10, 0);
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.x, 50.0f));
    CHECK(NEAR(p.y, 25.0f));
    CHECK(p.pop < 1.0f);
    CHECK(!p.flip);
    anim_free(&a);
    sim_free(&s);
}

static void test_reset_after_ids_restart(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    uint32_t id = s.pool.items[slot].id;
    set_move_ticks(&s, slot, 4.0f);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    /* The same slot and id, somewhere else: what r can produce. */
    anim_reset(&a);
    move_to(&s, slot, 30, 20);
    CHECK(s.pool.items[slot].id == id);
    s.tick++;
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.x, 30.0f));
    CHECK(NEAR(p.y, 20.0f));
    anim_free(&a);
    sim_free(&s);
}

static void test_facing_north_keeps_last(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    AnimPose p;
    s.pool.items[slot].heading = HEADING_EAST;
    anim_update(&a, &s, 10, 0);
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(!p.flip);
    s.pool.items[slot].heading = HEADING_NORTH;
    anim_update(&a, &s, 10, 0);
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(!p.flip);
    s.pool.items[slot].heading = HEADING_WEST;
    anim_update(&a, &s, 10, 0);
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(p.flip);
    s.pool.items[slot].heading = HEADING_SOUTH;
    anim_update(&a, &s, 10, 0);
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(p.flip);
    anim_free(&a);
    sim_free(&s);
}

/* Two resting creatures side by side breathe out of step, and each moves on
 * to its next frame a frame's length later: 6 s over 24 frames, 250 ms. */
static void test_rest_breathing_offset(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int one = pool_spawn(&s.pool, &s.world, 10, 10);
    int two = pool_spawn(&s.pool, &s.world, 20, 10);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p1, p2;
    anim_pose(&a, &s, one, 0.0f, 0, &p1);
    anim_pose(&a, &s, two, 0.0f, 0, &p2);
    CHECK(p1.action == ACTION_REST && p2.action == ACTION_REST);
    CHECK(p1.frame != p2.frame);
    AnimPose later;
    anim_pose(&a, &s, one, 0.0f, 250, &later);
    CHECK(later.frame == (p1.frame + 1) % SPRITE_FRAMES[ACTION_REST]);
    anim_free(&a);
    sim_free(&s);
}

/* Mating has no picture of its own: the creature rests. */
static void test_mating_creature_rests(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    s.pool.items[slot].current.kind = ACT_MATE;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(p.action == ACTION_REST);
    CHECK(p.bite == BITE_NOTHING);
    anim_free(&a);
    sim_free(&s);
}

/* A creature in deep sleep is drawn asleep, with no bite, its frames moving on
 * with the body clock; two sleepers side by side breathe out of step. */
static void test_sleeper_is_drawn_asleep(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int one = pool_spawn(&s.pool, &s.world, 10, 10);
    int two = pool_spawn(&s.pool, &s.world, 20, 10);
    s.pool.items[one].current.kind = ACT_SLEEP;
    s.pool.items[two].current.kind = ACT_SLEEP;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p, later, other;
    anim_pose(&a, &s, one, 0.0f, 0, &p);
    CHECK(p.action == ACTION_SLEEP);
    CHECK(p.bite == BITE_NOTHING);
    CHECK(p.frame >= 0 && p.frame < SPRITE_FRAMES[ACTION_SLEEP]);
    anim_pose(&a, &s, one, 0.0f, 500, &later);
    CHECK(later.frame != p.frame);
    anim_pose(&a, &s, two, 0.0f, 0, &other);
    CHECK(other.frame != p.frame);
    anim_free(&a);
    sim_free(&s);
}

/* A plant-eater, biting, with a plant on the cell at (dx, dy) from it. */
static int biter_beside_plant(Sim *s, int dx, int dy)
{
    empty_sim(s, 64, 32);
    int slot = pool_spawn(&s->pool, &s->world, 10, 10);
    s->pool.items[slot].current.kind = ACT_BITE;
    s->pool.items[slot].genome.g[GENE_LEAF] = 1.0f;
    s->world.veg[world_idx(&s->world, 10 + dx, 10 + dy)] = 2;
    /* The starting plants' genes are random: this one must offer leaves. */
    s->world.plant[world_idx(&s->world, 10 + dx, 10 + dy)].fruit_share = 0.0f;
    return slot;
}

static void test_bite_at_nothing_shows_no_bite(void)
{
    /* A creature can hold "bite" with nothing in reach. It must not look
     * as if it were eating. */
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    s.pool.items[slot].current.kind = ACT_BITE;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(p.bite == BITE_NOTHING);
    CHECK(p.action == ACTION_REST);
    anim_free(&a);
    sim_free(&s);
}

/* Eating leaves is grazing: head down, facing the plant, the cycle moving on
 * with the body clock. */
static void test_eating_leaves_grazes_and_faces_it(void)
{
    Sim s;
    int slot = biter_beside_plant(&s, -1, 0);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p0, p1;
    anim_pose(&a, &s, slot, 0.0f, 0, &p0);
    anim_pose(&a, &s, slot, 0.0f, 500, &p1);
    CHECK(p0.bite == BITE_PLANT);
    CHECK(p0.target_x == 9 && p0.target_y == 10);
    CHECK(p0.flip); /* the plant is on its left, and it was facing right */
    CHECK(p0.action == ACTION_GRAZE && p1.action == ACTION_GRAZE);
    CHECK(p0.frame != p1.frame);
    CHECK(p0.eyes == 1.0f); /* no blinking while it eats */
    anim_free(&a);
    sim_free(&s);
}

static void test_bite_straight_up_keeps_facing(void)
{
    Sim s;
    int slot = biter_beside_plant(&s, 0, -1);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(p.bite == BITE_PLANT);
    CHECK(!p.flip);
    anim_free(&a);
    sim_free(&s);
}

static void test_bite_target_across_wrap(void)
{
    /* At x = 0, the plant at x = 63 is one step left, not 63 steps right. */
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 0, 10);
    s.pool.items[slot].current.kind = ACT_BITE;
    s.pool.items[slot].genome.g[GENE_LEAF] = 1.0f;
    s.world.veg[world_idx(&s.world, 63, 10)] = 2;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(p.target_x == 63 && p.target_y == 10);
    CHECK(p.flip);
    anim_free(&a);
    sim_free(&s);
}

static void test_attacker_faces_what_it_attacks(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int attacker = pool_spawn(&s.pool, &s.world, 10, 10);
    int target = pool_spawn(&s.pool, &s.world, 11, 10);
    s.pool.items[attacker].current.kind = ACT_ATTACK;
    s.set.family_peace = 2.0f; /* both all-zero genomes: twins, otherwise spared */
    s.set.colour_peace = 0.0f;
    s.pool.items[attacker].heading = HEADING_EAST;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, attacker, 0.0f, 0, &p);
    CHECK(p.bite == POSE_ATTACK);
    CHECK(p.target_x == 11 && p.target_y == 10);
    anim_free(&a);
    /* Nobody ahead: a swing at nothing never starts a fight. (A fight already
     * on plays out to its end: test_attack_stops_when_the_sim_says.) */
    s.pool.items[attacker].heading = HEADING_WEST;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    anim_pose(&a, &s, attacker, 0.0f, 0, &p);
    CHECK(p.bite == BITE_NOTHING);
    CHECK(p.action != ACTION_ATTACK);
    CHECK(a.slots[target].hit_by == -1);
    anim_free(&a);
    sim_free(&s);
}

static void test_biter_beside_creature_and_carrion_eats(void)
{
    /* A bite is only ever a meal, whatever stands beside it. */
    Sim s;
    empty_sim(&s, 64, 32);
    int hunter = pool_spawn(&s.pool, &s.world, 10, 10);
    int prey = pool_spawn(&s.pool, &s.world, 11, 10);
    s.pool.items[hunter].current.kind = ACT_BITE;
    s.pool.items[hunter].genome.g[GENE_MEAT] = 1.0f;
    s.pool.items[prey].genome.g[GENE_LEAF] = 1.0f;
    s.world.carrion[world_idx(&s.world, 9, 10)] = 5.0f;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, hunter, 0.0f, 0, &p);
    CHECK(p.bite == BITE_CARRION);
    CHECK(p.target_x == 9 && p.target_y == 10);
    anim_free(&a);
    sim_free(&s);
}


/* What the simulation says a creature does picks its cycle: moving walks, a
 * one-tick mover runs, eating fruit or carrion bites, standing rests, asleep
 * sleeps (leaves graze: test_eating_leaves_grazes_and_faces_it). */
static void test_action_follows_the_sim(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int walker = pool_spawn(&s.pool, &s.world, 10, 10);
    int runner = pool_spawn(&s.pool, &s.world, 20, 10);
    int fruit_eater = pool_spawn(&s.pool, &s.world, 30, 10);
    int scavenger = pool_spawn(&s.pool, &s.world, 40, 10);
    int rester = pool_spawn(&s.pool, &s.world, 50, 10);
    int sleeper = pool_spawn(&s.pool, &s.world, 10, 20);
    set_move_ticks(&s, walker, 4.0f);
    set_move_ticks(&s, runner, 1.0f);
    /* Fruit, and a mouth for fruit only, so fruit beats the leaves. */
    Creature *f = &s.pool.items[fruit_eater];
    f->current.kind = ACT_BITE;
    f->genome.g[GENE_FRUIT] = 1.0f;
    f->genome.g[GENE_LEAF] = 0.0f;
    int tree = world_idx(&s.world, 31, 10);
    s.world.veg[tree] = 2;
    s.world.plant[tree].fruit = 3.0f;
    Creature *m = &s.pool.items[scavenger];
    m->current.kind = ACT_BITE;
    m->genome.g[GENE_MEAT] = 1.0f;
    s.world.carrion[world_idx(&s.world, 41, 10)] = 5.0f;
    s.pool.items[sleeper].current.kind = ACT_SLEEP;

    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    s.tick++;
    move_to(&s, walker, 11, 10);
    move_to(&s, runner, 21, 10);
    anim_update(&a, &s, 10, 0);
    AnimPose p;
    anim_pose(&a, &s, walker, 0.2f, 0, &p);
    CHECK(p.action == ACTION_WALK);
    anim_pose(&a, &s, runner, 0.2f, 0, &p);
    CHECK(p.action == ACTION_RUN);
    anim_pose(&a, &s, fruit_eater, 0.2f, 0, &p);
    CHECK(p.bite == BITE_PLANT && p.action == ACTION_BITE);
    anim_pose(&a, &s, scavenger, 0.2f, 0, &p);
    CHECK(p.bite == BITE_CARRION && p.action == ACTION_BITE);
    anim_pose(&a, &s, rester, 0.2f, 0, &p);
    CHECK(p.action == ACTION_REST);
    anim_pose(&a, &s, sleeper, 0.2f, 0, &p);
    CHECK(p.action == ACTION_SLEEP && p.eyes == 0.0f);
    anim_free(&a);
    sim_free(&s);
}

/* Two walkers of the same body at the same moment are in different frames. */
static void test_herd_out_of_step(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int one = pool_spawn(&s.pool, &s.world, 10, 10);
    int two = pool_spawn(&s.pool, &s.world, 10, 12);
    set_move_ticks(&s, one, 4.0f);
    set_move_ticks(&s, two, 4.0f);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    s.tick++;
    move_to(&s, one, 11, 10);
    move_to(&s, two, 11, 12);
    anim_update(&a, &s, 10, 0);
    AnimPose p1, p2;
    anim_pose(&a, &s, one, 0.3f, 777, &p1);
    anim_pose(&a, &s, two, 0.3f, 777, &p2);
    CHECK(p1.action == ACTION_WALK && p2.action == ACTION_WALK);
    CHECK(p1.frame != p2.frame);
    anim_free(&a);
    sim_free(&s);
}

/* While paused the body clock stands still: whatever the tick fraction, the
 * frame and the eyes hold. */
static void test_paused_clock_holds_the_frame(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int walker = pool_spawn(&s.pool, &s.world, 10, 10);
    int rester = pool_spawn(&s.pool, &s.world, 20, 10);
    set_move_ticks(&s, walker, 4.0f);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 10, 0);
    s.tick++;
    move_to(&s, walker, 11, 10);
    anim_update(&a, &s, 10, 0);
    AnimPose w0, w1, r0, r1;
    anim_pose(&a, &s, walker, 0.1f, 4321, &w0);
    anim_pose(&a, &s, walker, 0.6f, 4321, &w1);
    anim_pose(&a, &s, rester, 0.1f, 4321, &r0);
    anim_pose(&a, &s, rester, 0.6f, 4321, &r1);
    CHECK(w0.action == w1.action && w0.frame == w1.frame);
    CHECK(r0.frame == r1.frame && r0.eyes == r1.eyes);
    anim_free(&a);
    sim_free(&s);
}

/* ---- Fights ---- */

/* Body time between two frames at 30 frames a second. */
#define FRAME_MS 33u

/* Two unrelated creatures face to face on a small world: the one on the left,
 * facing east, attacks the one on the right. Returns the attacker's slot and
 * writes the victim's. */
static int face_to_face(Sim *s, int *victim)
{
    empty_sim(s, 32, 16);
    int attacker = pool_spawn(&s->pool, &s->world, 10, 10);
    *victim = pool_spawn(&s->pool, &s->world, 11, 10);
    s->set.family_peace = 2.0f; /* both all-zero genomes: twins, otherwise spared */
    s->set.colour_peace = 0.0f;
    Creature *c = &s->pool.items[attacker];
    c->current.kind = ACT_ATTACK;
    c->heading = HEADING_EAST;
    c->genome.g[GENE_MEAT] = 1.0f;
    return attacker;
}

/* Steps n frames of body time from *ms, updating at tps ticks a second. */
static void frames(Anim *a, const Sim *s, int tps, uint64_t *ms, int n)
{
    for (int i = 0; i < n; i++) {
        *ms += FRAME_MS;
        anim_update(a, s, tps, *ms);
    }
}

/* An attack the simulation shows is found, its victim remembered, and the
 * attacker drawn attacking it; the victim knows who hits it. */
static void test_victim_found_for_a_fight(void)
{
    Sim s;
    int victim;
    int attacker = face_to_face(&s, &victim);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    uint64_t ms = 1000;
    anim_update(&a, &s, 10, ms);
    CHECK(a.slots[attacker].fight == FIGHT_ON);
    CHECK(a.slots[attacker].victim_slot == victim);
    CHECK(a.slots[attacker].victim_id == s.pool.items[victim].id);
    CHECK(a.slots[attacker].fight_c == 0.0f);
    CHECK(a.slots[victim].hit_by == attacker);
    CHECK(a.slots[attacker].hit_by == -1);
    AnimPose p;
    anim_pose(&a, &s, attacker, 0.0f, ms, &p);
    CHECK(p.action == ACTION_ATTACK && !p.flip);
    /* Before the pounce lands, the victim neither flashes nor moves. */
    anim_pose(&a, &s, victim, 0.0f, ms, &p);
    CHECK(p.flash == 0.0f && p.knock_x == 0.0f);
    /* At the impact (c 0.5 to 0.54) it flashes and is pushed east, away. */
    frames(&a, &s, 10, &ms, 28); /* 28 frames of 33 ms: c 0.51 */
    CHECK(a.slots[attacker].fight_c >= 0.5f && a.slots[attacker].fight_c < 0.54f);
    anim_pose(&a, &s, victim, 0.0f, ms, &p);
    CHECK(p.flash > 0.5f);
    frames(&a, &s, 10, &ms, 2);
    anim_pose(&a, &s, victim, 0.0f, ms, &p);
    CHECK(p.knock_x > 0.0f);
    anim_free(&a);
    sim_free(&s);
}

/* A long fight holds and shakes: once past the impact, fight_c stays between
 * 0.56 and 0.8 and never starts the stalk again. */
static void test_hold_repeats_not_restart(void)
{
    Sim s;
    int victim;
    int attacker = face_to_face(&s, &victim);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    uint64_t ms = 0;
    anim_update(&a, &s, 10, ms);
    frames(&a, &s, 10, &ms, 35); /* past the impact: c about 0.64 */
    bool stayed = true;
    for (int i = 0; i < 90; i++) { /* 3 more seconds */
        frames(&a, &s, 10, &ms, 1);
        float c = a.slots[attacker].fight_c;
        stayed = stayed && c >= 0.56f && c < 0.8f && a.slots[attacker].fight == FIGHT_ON;
    }
    CHECK(stayed);
    anim_free(&a);
    sim_free(&s);
}

/* The simulation wins: the attacker turns to rest mid-pounce, and within 6
 * frames its attack is over, having jumped forward to the bite and played the
 * release. */
static void test_attack_stops_when_the_sim_says(void)
{
    Sim s;
    int victim;
    int attacker = face_to_face(&s, &victim);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    uint64_t ms = 0;
    anim_update(&a, &s, 10, ms);
    frames(&a, &s, 10, &ms, 22); /* mid-pounce: c about 0.40 */
    CHECK(a.slots[attacker].fight_c > 0.35f && a.slots[attacker].fight_c < 0.5f);
    s.pool.items[attacker].current.kind = ACT_REST;
    float highest = 0.0f;
    AnimPose p = {0};
    int left = -1;
    for (int i = 1; i <= 6; i++) {
        frames(&a, &s, 10, &ms, 1);
        if (a.slots[attacker].fight != FIGHT_NONE) {
            highest = fmaxf(highest, a.slots[attacker].fight_c);
        }
        anim_pose(&a, &s, attacker, 0.0f, ms, &p);
        if (p.action != ACTION_ATTACK && left < 0) {
            left = i;
        }
    }
    CHECK(left > 0);              /* over within 6 frames */
    CHECK(highest >= 0.5f);       /* the bite was shown on the way out */
    CHECK(a.slots[attacker].fight == FIGHT_NONE);
    CHECK(p.action == ACTION_REST);
    anim_free(&a);
    sim_free(&s);
}

/* The victim dies and a newborn takes its slot: the newborn is never shown
 * hit, and the attack ends. */
static void test_victim_slot_reused(void)
{
    Sim s;
    int victim;
    int attacker = face_to_face(&s, &victim);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    uint64_t ms = 0;
    anim_update(&a, &s, 10, ms);
    frames(&a, &s, 10, &ms, 10); /* in the stalk */
    uint32_t old_id = s.pool.items[victim].id;
    pool_kill(&s.pool, &s.world, victim, &s.set, DEATH_WOUNDS);
    s.world.carrion[world_idx(&s.world, 11, 10)] = 0.0f;
    int newborn = pool_spawn(&s.pool, &s.world, 11, 10);
    CHECK(newborn == victim);                 /* the same slot... */
    CHECK(s.pool.items[newborn].id != old_id); /* ...for someone else */
    bool flashed = false;
    for (int i = 0; i < 6; i++) {
        frames(&a, &s, 10, &ms, 1);
        AnimPose p;
        anim_pose(&a, &s, newborn, 0.0f, ms, &p);
        flashed = flashed || p.flash > 0.0f || p.knock_x != 0.0f;
    }
    CHECK(!flashed);
    /* The old fight ended; a new one against the newborn may have begun, but
     * never mid-way through the old one. */
    CHECK(a.slots[attacker].fight == FIGHT_NONE ||
          a.slots[attacker].victim_id == s.pool.items[newborn].id);
    anim_free(&a);
    sim_free(&s);
}

/* At 30 ticks a second there is no time for the stalk or a long hold: the
 * attack starts at the pounce, and fight_c never stays in the hold. */
static void test_fast_speed_shows_pounce_and_hit(void)
{
    Sim s;
    int victim;
    int attacker = face_to_face(&s, &victim);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    uint64_t ms = 0;
    anim_update(&a, &s, 30, ms);
    CHECK(a.slots[attacker].fight_c == 0.35f);
    int in_hold = 0;
    bool hit = false;
    for (int i = 0; i < 90; i++) {
        frames(&a, &s, 30, &ms, 1);
        float c = a.slots[attacker].fight_c;
        in_hold += c > 0.56f && c < 0.8f;
        hit = hit || (c >= 0.5f && c < 0.56f);
        CHECK(c >= 0.35f); /* never the stalk */
    }
    CHECK(hit);
    CHECK(in_hold <= 1);
    anim_free(&a);
    sim_free(&s);
}

/* A flyer going up rises over one tick, coming down sinks over one tick
 * (the drawn swoop, the air half's talk 2026-11-21); a walker never rises.
 * anim reads only Creature.up, so the test sets it by hand. */
static void test_flyer_rises_and_sinks_over_a_tick(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 2, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.5f, 0, &p);
    CHECK(NEAR(p.rise, 0.0f));
    s.tick++;
    s.pool.items[slot].up = 1;
    anim_update(&a, &s, 2, 0);
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.rise, 0.0f));
    anim_pose(&a, &s, slot, 0.25f, 0, &p);
    CHECK(NEAR(p.rise, 0.25f));
    s.tick++;
    anim_update(&a, &s, 2, 0);
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.rise, 1.0f));
    s.tick++;
    s.pool.items[slot].up = 0; /* it comes down */
    anim_update(&a, &s, 2, 0);
    anim_pose(&a, &s, slot, 0.75f, 0, &p);
    CHECK(NEAR(p.rise, 0.25f));
    s.tick++;
    anim_update(&a, &s, 2, 0);
    anim_pose(&a, &s, slot, 0.5f, 0, &p);
    CHECK(NEAR(p.rise, 0.0f));
    anim_free(&a);
    sim_free(&s);
}

/* A flyer first seen up (after a load) is up at once; at high speed a rise
 * jumps as a move does. */
static void test_flyer_seen_up_or_fast_does_not_glide(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    s.pool.items[slot].up = 1;
    s.tick = 500;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 2, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.rise, 1.0f));
    s.tick++;
    s.pool.items[slot].up = 0;
    anim_update(&a, &s, 60, 0); /* above ANIM_GLIDE_MAX_SPEED */
    anim_pose(&a, &s, slot, 0.0f, 0, &p);
    CHECK(NEAR(p.rise, 0.0f));
    anim_free(&a);
    sim_free(&s);
}

/* One tick as the Sim would end it, with the creature in slot having done
 * kind: the clock moves on and its history notes the tick. */
static void sim_tick(Sim *s, int slot, int kind)
{
    s->pool.items[slot].current.kind = (uint8_t)kind;
    s->pool.now = (uint32_t)s->tick;
    s->tick++;
    intents_note(&s->intents, s);
}

/* A bite at carrion starts at its first frame, whenever the clock is; between
 * the bites of the same meal the creature keeps eating rather than standing. */
static void test_meal_starts_and_carries_on(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    Creature *c = &s.pool.items[slot];
    c->genome.g[GENE_MEAT] = 1.0f;
    c->energy = 1.0f;
    s.world.carrion[world_idx(&s.world, 11, 10)] = 1.0f;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    sim_tick(&s, slot, ACT_REST);
    anim_update(&a, &s, 2, 1000);
    c->since_meal = 1;
    sim_tick(&s, slot, ACT_BITE);
    anim_update(&a, &s, 2, 1737);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 1737, &p);
    CHECK(p.action == ACTION_BITE);
    CHECK(p.frame == 0);
    /* A pause: resting, nothing in its mouth, still at the meal. */
    c->since_meal = 2;
    sim_tick(&s, slot, ACT_REST);
    anim_update(&a, &s, 2, 2200);
    anim_pose(&a, &s, slot, 0.0f, 2200, &p);
    CHECK(p.action == ACTION_BITE);
    anim_free(&a);
    sim_free(&s);
}

/* Hungry and searching, a creature standing still sniffs the ground: the
 * graze, with nothing in its mouth. */
static void test_search_sniffs(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    s.pool.items[slot].energy = 0.5f;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    for (int i = 0; i < 8; i++) {
        sim_tick(&s, slot, i % 2 ? ACT_TURN_LEFT : ACT_TURN_RIGHT);
    }
    sim_tick(&s, slot, ACT_REST);
    anim_update(&a, &s, 2, 500);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 500, &p);
    CHECK(p.action == ACTION_GRAZE);
    CHECK(p.bite == BITE_NOTHING);
    anim_free(&a);
    sim_free(&s);
}

/* Heading north it is seen from behind, south from the front, east and
 * west from the side; a turn right round (east to west) shows the front for
 * ANIM_TURN_MS first, a short turn rather than a flip, and at once; a quarter
 * turn shows after ANIM_FACING_HOLD_MS. */
static void test_four_facings(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    Creature *c = &s.pool.items[slot];
    c->energy = 1000.0f;
    /* An id whose idle looks at the viewer (anim.c, idle_look) fall outside
     * the moments checked, so only the heading decides the facing here. */
    c->id = 1;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    AnimPose p;
    c->heading = HEADING_SOUTH;
    sim_tick(&s, slot, ACT_REST);
    anim_update(&a, &s, 2, 1000);
    anim_pose(&a, &s, slot, 0.0f, 1000, &p);
    CHECK(p.facing == ART_FACING_SOUTH);
    c->heading = HEADING_NORTH;
    sim_tick(&s, slot, ACT_REST);
    anim_update(&a, &s, 2, 2000);
    /* South to north passes through the side. */
    anim_pose(&a, &s, slot, 0.0f, 2000 + ANIM_TURN_MS / 2, &p);
    CHECK(p.facing == ART_FACING_SIDE);
    anim_pose(&a, &s, slot, 0.0f, 2000 + ANIM_TURN_MS + 10, &p);
    CHECK(p.facing == ART_FACING_NORTH);
    c->heading = HEADING_EAST;
    sim_tick(&s, slot, ACT_REST);
    anim_update(&a, &s, 2, 3000);
    /* A quarter turn waits for ANIM_FACING_HOLD_MS (the steadier facing). */
    anim_pose(&a, &s, slot, 0.0f, 3000, &p);
    CHECK(p.facing == ART_FACING_NORTH);
    anim_update(&a, &s, 2, 3000 + ANIM_FACING_HOLD_MS);
    anim_pose(&a, &s, slot, 0.0f, 3000 + ANIM_FACING_HOLD_MS + 10, &p);
    CHECK(p.facing == ART_FACING_SIDE && !p.flip);
    c->heading = HEADING_WEST;
    sim_tick(&s, slot, ACT_REST);
    anim_update(&a, &s, 2, 4000);
    anim_pose(&a, &s, slot, 0.0f, 4000 + ANIM_TURN_MS / 2, &p);
    CHECK(p.facing == ART_FACING_SOUTH);
    anim_pose(&a, &s, slot, 0.0f, 4000 + ANIM_TURN_MS + 10, &p);
    CHECK(p.facing == ART_FACING_SIDE && p.flip);
    anim_free(&a);
    sim_free(&s);
}

/* A turn shows as a glance the other way, for ANIM_GLANCE_MS from the turn,
 * once the new facing shows. */
static void test_turn_glances(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    Creature *c = &s.pool.items[slot];
    c->energy = 1000.0f; /* not hungry: it rests, not sniffs */
    c->heading = HEADING_EAST;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    sim_tick(&s, slot, ACT_REST);
    anim_update(&a, &s, 2, 1000);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 1000, &p);
    CHECK(!p.flip);
    c->heading = HEADING_NORTH;
    sim_tick(&s, slot, ACT_TURN_LEFT);
    anim_update(&a, &s, 2, 2000);
    /* The new facing shows after ANIM_FACING_HOLD_MS (the steadier facing). */
    anim_update(&a, &s, 2, 2000 + ANIM_FACING_HOLD_MS);
    anim_pose(&a, &s, slot, 0.0f, 2000 + ANIM_FACING_HOLD_MS + 10, &p);
    CHECK(p.action == ACTION_REST);
    /* Facing north now, its glance looks to its side (east, unflipped). */
    CHECK(p.facing == ART_FACING_SIDE && !p.flip);
    anim_pose(&a, &s, slot, 0.0f, 2000 + ANIM_GLANCE_MS + 10, &p);
    CHECK(p.facing == ART_FACING_NORTH);
    anim_free(&a);
    sim_free(&s);
}

/* A move from standing eases in: a quarter of the way through the move's
 * time it has gone less than a quarter of the way. A move straight after
 * another keeps an even pace. */
static void test_glide_from_standing_eases_in(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    set_move_ticks(&s, slot, 4.0f);
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    for (int i = 0; i < 6; i++) {
        anim_update(&a, &s, 2, 0);
        s.tick++;
    }
    move_to(&s, slot, 11, 10);
    anim_update(&a, &s, 2, 0);
    AnimPose p;
    anim_pose(&a, &s, slot, 1.0f, 0, &p); /* a quarter of 4 ticks */
    CHECK(p.x > 10.0f && p.x < 10.2f);
    for (int i = 0; i < 4; i++) {
        s.tick++;
        anim_update(&a, &s, 2, 0);
    }
    move_to(&s, slot, 12, 10);
    anim_update(&a, &s, 2, 0);
    anim_pose(&a, &s, slot, 1.0f, 0, &p);
    CHECK(NEAR(p.x, 11.25f));
    anim_free(&a);
    sim_free(&s);
}

/* Resting, the body sinks a pixel with each breath and rises again; walking,
 * it does not. */
static void test_rest_breathes(void)
{
    Sim s;
    empty_sim(&s, 64, 32);
    int slot = pool_spawn(&s.pool, &s.world, 10, 10);
    s.pool.items[slot].energy = 1000.0f;
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 2, 0);
    bool down = false, up = false;
    for (uint64_t ms = 0; ms < 6000; ms += 100) {
        AnimPose p;
        anim_pose(&a, &s, slot, 0.0f, ms, &p);
        CHECK(p.bob == 0 || p.bob == 1);
        down = down || p.bob == 1;
        up = up || p.bob == 0;
    }
    CHECK(down && up);
    anim_free(&a);
    sim_free(&s);
}

/* ---- The steadier facing (2026-12-17) ---- */

/* One tick of a walk at the window's 15 ticks a second (67 ms a tick): the
 * creature steps one cell (dx, dy), its heading that way, unless both are 0
 * (a tick with no step, the heading given). Returns the body time. */
static uint64_t walk_tick(Sim *s, Anim *a, int slot, int dx, int dy, int heading,
                          uint64_t *ms)
{
    Creature *c = &s->pool.items[slot];
    c->heading = (uint8_t)heading;
    s->tick++;
    if (dx != 0 || dy != 0) {
        move_to(s, slot, c->x + dx, c->y + dy);
    }
    *ms += 67;
    anim_update(a, s, 15, *ms);
    return *ms;
}

/* A walker for these tests: grown, fed, one move a tick, id 1 so its idle
 * looks fall outside the moments checked. */
static int walker(Sim *s, Anim *a, uint64_t *ms)
{
    int slot = pool_spawn(&s->pool, &s->world, 20, 20);
    Creature *c = &s->pool.items[slot];
    c->energy = 1000.0f;
    c->age = 5000;
    c->id = 1;
    set_move_ticks(s, slot, 1.0f);
    CHECK(anim_init(a, s->pool.capacity));
    c->heading = HEADING_NORTH;
    *ms = 1000;
    anim_update(a, s, 15, *ms);
    return slot;
}

/* Walking up the screen, one step aside and then up again shows the back
 * all the way: never side-on for that step. The same for a turn on the spot
 * it takes back the next tick. */
static void test_step_aside_keeps_facing(void)
{
    Sim s;
    empty_sim(&s, 64, 64);
    Anim a;
    uint64_t ms;
    int slot = walker(&s, &a, &ms);
    AnimPose p;
    for (int i = 0; i < 4; i++) {
        walk_tick(&s, &a, slot, 0, -1, HEADING_NORTH, &ms);
    }
    anim_pose(&a, &s, slot, 0.5f, ms, &p);
    CHECK(p.facing == ART_FACING_NORTH);
    /* The step aside, then up again; looked at every 10 ms of body time. */
    int sequence[4][3] = {{1, 0, HEADING_EAST}, {0, -1, HEADING_NORTH},
                          {0, 0, HEADING_EAST}, {0, 0, HEADING_NORTH}};
    for (int k = 0; k < 4; k++) {
        walk_tick(&s, &a, slot, sequence[k][0], sequence[k][1], sequence[k][2], &ms);
        for (int f = 0; f < 6; f++) {
            anim_pose(&a, &s, slot, (float)f / 6.0f, ms + (uint64_t)(f * 10), &p);
            CHECK(p.facing == ART_FACING_NORTH);
        }
    }
    anim_free(&a);
    sim_free(&s);
}

/* A lasting change of way does show, but only after ANIM_FACING_HOLD_MS:
 * walking up, then three steps east, it turns side-on once the new way has
 * been wanted that long, not on the first step. */
static void test_lasting_turn_waits_for_hold(void)
{
    Sim s;
    empty_sim(&s, 64, 64);
    Anim a;
    uint64_t ms;
    int slot = walker(&s, &a, &ms);
    AnimPose p;
    for (int i = 0; i < 4; i++) {
        walk_tick(&s, &a, slot, 0, -1, HEADING_NORTH, &ms);
    }
    uint64_t wanted_from = 0;
    bool side_seen = false;
    for (int i = 0; i < 12; i++) {
        walk_tick(&s, &a, slot, 1, 0, HEADING_EAST, &ms);
        anim_pose(&a, &s, slot, 0.0f, ms, &p);
        if (a.slots[slot].wanting && wanted_from == 0) {
            wanted_from = ms;
        }
        if (p.facing == ART_FACING_SIDE && !side_seen) {
            side_seen = true;
            /* Three in four of its steps east, then the hold. */
            CHECK(i >= 2);
            CHECK(wanted_from != 0 && ms - wanted_from >= ANIM_FACING_HOLD_MS);
            CHECK(!p.flip);
        }
    }
    CHECK(side_seen);
    anim_free(&a);
    sim_free(&s);
}

/* Walking up, then two steps down: it turns right round at once, through
 * the quarter turn, not after the hold, so it never walks backwards long. */
static void test_turn_right_round_is_at_once(void)
{
    Sim s;
    empty_sim(&s, 64, 64);
    Anim a;
    uint64_t ms;
    int slot = walker(&s, &a, &ms);
    AnimPose p;
    for (int i = 0; i < 4; i++) {
        walk_tick(&s, &a, slot, 0, -1, HEADING_NORTH, &ms);
    }
    walk_tick(&s, &a, slot, 0, 0, HEADING_EAST, &ms);
    walk_tick(&s, &a, slot, 0, 0, HEADING_SOUTH, &ms);
    walk_tick(&s, &a, slot, 0, 1, HEADING_SOUTH, &ms);
    anim_pose(&a, &s, slot, 0.5f, ms, &p);
    CHECK(p.facing == ART_FACING_NORTH); /* one step back is not a turn */
    walk_tick(&s, &a, slot, 0, 1, HEADING_SOUTH, &ms);
    anim_pose(&a, &s, slot, 0.0f, ms + ANIM_TURN_MS / 2, &p);
    CHECK(p.facing == ART_FACING_SIDE); /* the quarter turn */
    anim_pose(&a, &s, slot, 0.0f, ms + ANIM_TURN_MS + 10, &p);
    CHECK(p.facing == ART_FACING_SOUTH);
    anim_free(&a);
    sim_free(&s);
}

/* Standing, a turn the simulation takes back within the hold never shows,
 * and a turn it keeps shows once held. */
static void test_standing_turn_needs_hold(void)
{
    Sim s;
    empty_sim(&s, 64, 64);
    Anim a;
    uint64_t ms;
    int slot = walker(&s, &a, &ms);
    AnimPose p;
    walk_tick(&s, &a, slot, 0, 0, HEADING_EAST, &ms);
    anim_pose(&a, &s, slot, 0.0f, ms, &p);
    CHECK(p.facing == ART_FACING_NORTH);
    walk_tick(&s, &a, slot, 0, 0, HEADING_NORTH, &ms);
    for (int i = 0; i < 8; i++) {
        walk_tick(&s, &a, slot, 0, 0, HEADING_NORTH, &ms);
        anim_pose(&a, &s, slot, 0.0f, ms, &p);
        CHECK(p.facing == ART_FACING_NORTH);
    }
    uint64_t turned = walk_tick(&s, &a, slot, 0, 0, HEADING_WEST, &ms);
    while (ms - turned < ANIM_FACING_HOLD_MS + 67) {
        walk_tick(&s, &a, slot, 0, 0, HEADING_WEST, &ms);
    }
    /* Past the hold and the glance that follows a turn. */
    walk_tick(&s, &a, slot, 0, 0, HEADING_WEST, &ms);
    anim_pose(&a, &s, slot, 0.0f, ms + ANIM_GLANCE_MS, &p);
    CHECK(p.facing == ART_FACING_SIDE && p.flip);
    anim_free(&a);
    sim_free(&s);
}

/* A corner on a walk is drawn as a curve: it sets off still going the old
 * way, a little, and never leaves the square of the cell it turns in towards
 * a cell it did not walk. */
static void test_corner_is_a_curve(void)
{
    Sim s;
    empty_sim(&s, 64, 64);
    Anim a;
    uint64_t ms;
    int slot = walker(&s, &a, &ms);
    AnimPose p;
    for (int i = 0; i < 3; i++) {
        walk_tick(&s, &a, slot, 0, -1, HEADING_NORTH, &ms);
    }
    /* At 20, 17 now; the corner turns east in cell (20, 17). */
    walk_tick(&s, &a, slot, 1, 0, HEADING_EAST, &ms);
    float most_north = 0.0f;
    bool behind_line = false;
    for (int f = 0; f <= 10; f++) {
        anim_pose(&a, &s, slot, (float)f / 10.0f, ms, &p);
        float north = 17.0f - p.y;
        most_north = north > most_north ? north : most_north;
        /* Within the cells walked: x from 20 to 21, y within cell 17's square. */
        CHECK(p.x >= 20.0f - 0.001f && p.x <= 21.0f + 0.001f);
        CHECK(p.y >= 16.5f && p.y <= 17.0f + 0.001f);
        behind_line = behind_line || (f > 0 && f < 10 && north > 0.01f);
    }
    CHECK(behind_line);            /* it swings: not a sharp corner */
    CHECK(most_north <= 4.0f / 27.0f + 0.01f);
    /* Straight on, no curve: the plain glide. */
    walk_tick(&s, &a, slot, 1, 0, HEADING_EAST, &ms);
    anim_pose(&a, &s, slot, 0.5f, ms, &p);
    CHECK(NEAR(p.x, 21.5f) && NEAR(p.y, 17.0f));
    anim_free(&a);
    sim_free(&s);
}

/* In a pause between two steps up the screen (a tick with a turn, no step)
 * it does not glance side-on; standing, it still does. */
static void test_no_glance_in_a_pause(void)
{
    Sim s;
    empty_sim(&s, 64, 64);
    Anim a;
    uint64_t ms;
    int slot = walker(&s, &a, &ms);
    Creature *c = &s.pool.items[slot];
    AnimPose p;
    for (int i = 0; i < 4; i++) {
        walk_tick(&s, &a, slot, 0, -1, HEADING_NORTH, &ms);
    }
    c->current.kind = ACT_TURN_RIGHT;
    walk_tick(&s, &a, slot, 0, 0, HEADING_EAST, &ms);
    anim_pose(&a, &s, slot, 0.0f, ms + 30, &p);
    CHECK(p.action == ACTION_REST);
    CHECK(p.facing == ART_FACING_NORTH);
    anim_free(&a);
    sim_free(&s);
}

int main(void)
{
    test_glide_halfway();
    test_glide_across_wrap();
    test_jump_above_15_ticks();
    test_jump_when_several_ticks_passed();
    test_first_sight_does_not_glide();
    test_new_id_in_slot_forgets_old();
    test_reset_after_ids_restart();
    test_facing_north_keeps_last();
    test_rest_breathing_offset();
    test_mating_creature_rests();
    test_sleeper_is_drawn_asleep();
    test_bite_at_nothing_shows_no_bite();
    test_eating_leaves_grazes_and_faces_it();
    test_bite_straight_up_keeps_facing();
    test_bite_target_across_wrap();
    test_attacker_faces_what_it_attacks();
    test_biter_beside_creature_and_carrion_eats();
    test_action_follows_the_sim();
    test_herd_out_of_step();
    test_paused_clock_holds_the_frame();
    test_victim_found_for_a_fight();
    test_hold_repeats_not_restart();
    test_attack_stops_when_the_sim_says();
    test_victim_slot_reused();
    test_fast_speed_shows_pounce_and_hit();
    test_flyer_rises_and_sinks_over_a_tick();
    test_flyer_seen_up_or_fast_does_not_glide();
    test_meal_starts_and_carries_on();
    test_search_sniffs();
    test_turn_glances();
    test_four_facings();
    test_step_aside_keeps_facing();
    test_lasting_turn_waits_for_hold();
    test_turn_right_round_is_at_once();
    test_standing_turn_needs_hold();
    test_corner_is_a_curve();
    test_no_glance_in_a_pause();
    test_glide_from_standing_eases_in();
    test_rest_breathes();
    TEST_SUMMARY();
}
