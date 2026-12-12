/*
 * The body tells the story (the engaging-animals plan, step 2): a picture
 * bent to a posture (shape.c), how far a creature is hungry, hurt, old or
 * young, and the poses that come of it: lying down, getting up, the curl,
 * the limp, courting. Drawing only: nothing here may change a world.
 */
#include "test.h"

#include <string.h> /* memset */

#include "anim.h"
#include "art.h"
#include "settings.h"
#include "shape.h"
#include "sim.h"
#include "sprite.h"

/* A plain body in a 30 x 20 grid: a block from x 5 to 24, y 4 to 11, and
 * four legs, columns 6, 8, 21 and 23, from y 12 to 15 (the ground row). The
 * eye at (22, 5); the ground point (15, 15). */
static void block_body(SkeletonRaster *r)
{
    memset(r, 0, sizeof(*r));
    r->w = 30;
    r->h = 20;
    for (int y = 4; y < 12; y++) {
        for (int x = 5; x < 25; x++) {
            r->ink[y * r->w + x] = INK_BASE;
        }
    }
    const int legs[4] = {6, 8, 21, 23};
    for (int k = 0; k < 4; k++) {
        for (int y = 12; y < 16; y++) {
            r->ink[y * r->w + legs[k]] = INK_OUTLINE;
        }
    }
    r->x0 = 5;
    r->x1 = 25;
    r->y0 = 4;
    r->y1 = 16;
    r->ox = 15;
    r->oy = 15;
    r->eye_x = 22;
    r->eye_y = 5;
}

static bool inked_at(const SkeletonRaster *r, int x, int y)
{
    return r->ink[y * r->w + x] != INK_NONE;
}

/* The lowest inked row of column x, or -1. */
static int lowest(const SkeletonRaster *r, int x)
{
    for (int y = r->h - 1; y >= 0; y--) {
        if (inked_at(r, x, y)) {
            return y;
        }
    }
    return -1;
}

static int highest(const SkeletonRaster *r, int x)
{
    for (int y = 0; y < r->h; y++) {
        if (inked_at(r, x, y)) {
            return y;
        }
    }
    return -1;
}

/* Nothing asked, nothing changed. */
static void test_no_shape(void)
{
    SkeletonRaster r, before;
    block_body(&r);
    before = r;
    Shape none = {0};
    CHECK(!shape_any(&none));
    shape_raster(&r, &none, ART_FACING_SIDE);
    CHECK(memcmp(r.ink, before.ink, sizeof(r.ink)) == 0);
    CHECK(r.y0 == 4 && r.y1 == 16 && r.eye_y == 5);
}

/* Shorter legs: the feet stay on the ground row, the back comes down, the
 * eye with it; three steps lower than one. */
static void test_legs(void)
{
    SkeletonRaster one, three;
    block_body(&one);
    block_body(&three);
    shape_raster(&one, &(Shape){.legs = 1}, ART_FACING_SIDE);
    shape_raster(&three, &(Shape){.legs = 3}, ART_FACING_SIDE);
    CHECK(lowest(&one, 6) == 15 && lowest(&three, 6) == 15);
    CHECK(one.y0 > 4 && three.y0 > one.y0);
    CHECK(one.y1 == 16 && three.y1 == 16);
    CHECK(three.eye_y == 5 + (three.y0 - 4));
    CHECK(inked_at(&three, three.eye_x, three.eye_y));
}

/* Lying down: the whole body lower, feet still on the ground. */
static void test_squash(void)
{
    SkeletonRaster r;
    block_body(&r);
    shape_raster(&r, &(Shape){.squash = 3}, ART_FACING_SIDE);
    CHECK(r.y1 == 16 && r.y1 - r.y0 <= 8);
}

/* Rounder: shorter from end to end, still over the ground point. */
static void test_narrow(void)
{
    SkeletonRaster r;
    block_body(&r);
    shape_raster(&r, &(Shape){.narrow = 3}, ART_FACING_SIDE);
    CHECK(r.x1 - r.x0 < 20 && r.x1 - r.x0 >= 10);
    CHECK(r.x0 <= 15 && r.x1 > 15 && inked_at(&r, 15, 8));
    CHECK(inked_at(&r, r.eye_x, r.eye_y));
}

/* The head end bent down: the nose column's top comes down by the whole
 * head, the tail end not at all, the feet stay. Bent up, the column stays
 * joined from top to the body. */
static void test_head(void)
{
    SkeletonRaster down, up;
    block_body(&down);
    block_body(&up);
    shape_raster(&down, &(Shape){.head = 3}, ART_FACING_SIDE);
    shape_raster(&up, &(Shape){.head = -2}, ART_FACING_SIDE);
    CHECK(highest(&down, 24) == 7);
    CHECK(highest(&down, 5) == 4);
    CHECK(lowest(&down, 23) == 15);
    CHECK(down.eye_y > 5);
    CHECK(highest(&up, 24) == 2);
    for (int y = 2; y < 12; y++) {
        CHECK(inked_at(&up, 24, y));
    }
    CHECK(up.y0 == 2);
}

/* A young body's big eye. */
static void test_big_eye(void)
{
    SkeletonRaster r;
    block_body(&r);
    shape_raster(&r, &(Shape){.big_eye = true}, ART_FACING_SIDE);
    CHECK(r.eye_big);
}

/* The picture cache keeps a bent picture apart from the plain one, and the
 * plain one is the picture it always was. */
static void test_cache_keeps_postures_apart(void)
{
    static SpriteCache c;
    CHECK(sprite_cache_init(&c, 256, 16));
    BodyTraits t;
    memset(&t, 0, sizeof(t));
    SpriteBody plain = sprite_body_of(&t, SPECIES_WOLF, 4.0f, SPRITE_BASE_NORMAL);
    SpriteBody low = plain;
    low.shape.legs = 3;
    CHECK(!sprite_body_equal(&plain, &low));
    SpritePicture a = sprite_picture(&c, &plain, ACTION_WALK, 0);
    int a_h = a.y1 - a.y0;
    SpritePicture b = sprite_picture(&c, &low, ACTION_WALK, 0);
    CHECK(b.y1 - b.y0 < a_h);
    SpritePicture again = sprite_picture(&c, &plain, ACTION_WALK, 0);
    CHECK(again.y1 - again.y0 == a_h);
    sprite_cache_free(&c);
}

/* How hungry, hurt, old and young: 0 to 1 over their ranges. */
static void test_conditions(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 1, 32, 16));
    Creature c = s.pool.items[0];
    for (int i = 0; i < s.pool.capacity && !c.alive; i++) {
        c = s.pool.items[i];
    }
    CHECK(c.alive);
    float need = creature_mate_needs(&c, &s.set);
    c.energy = need;
    CHECK(anim_hunger(&c, &s.set) == 0.0f);
    c.energy = 0.05f * need;
    CHECK(anim_hunger(&c, &s.set) == 1.0f);
    c.energy = 0.225f * need;
    CHECK(anim_hunger(&c, &s.set) > 0.4f && anim_hunger(&c, &s.set) < 0.6f);
    float most = creature_max_health(&c, &s.set);
    c.health = most;
    CHECK(anim_hurt(&c, &s.set) == 0.0f);
    c.health = 0.2f * most;
    CHECK(anim_hurt(&c, &s.set) == 1.0f);
    c.age = 0;
    CHECK(anim_youth(&c) == 1.0f && anim_old(&c, &s.set) == 0.0f);
    c.age = ANIM_YOUNG_UNTIL;
    CHECK(anim_youth(&c) == 0.0f);
    c.age = UINT32_MAX;
    CHECK(anim_old(&c, &s.set) == 1.0f);
    sim_free(&s);
}

/* A Sim with one land creature at (8, 8), well fed, unhurt and grown; the
 * rest removed. Its slot in *slot. */
static void one_creature(Sim *s, int *slot)
{
    Settings set = settings_default();
    CHECK(sim_init(s, &set, 1, 32, 16));
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive) {
            pool_kill(&s->pool, &s->world, i, &s->set, DEATH_HUNGER);
        }
    }
    for (int i = 0; i < s->world.w * s->world.h; i++) {
        s->world.terrain[i] = TERRAIN_SOIL;
    }
    *slot = pool_spawn(&s->pool, &s->world, 8, 8);
    CHECK(*slot >= 0);
    Creature *c = &s->pool.items[*slot];
    c->energy = 10.0f * creature_mate_needs(c, &s->set);
    c->health = creature_max_health(c, &s->set);
    c->age = 1000;
    c->up = 0;
    c->current.kind = ACT_REST;
}

/* Falling asleep lies down (legs folding, the body sinking) and then curls;
 * waking, it uncurls and rises before it stands. */
static void test_lie_down_and_stand_up(void)
{
    Sim s;
    int slot;
    one_creature(&s, &slot);
    if (creature_sea_body(&s.pool.items[slot])) {
        sim_free(&s); /* a sea body keeps its look: nothing to see here */
        return;
    }
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 2, 1000);
    s.pool.items[slot].current.kind = ACT_SLEEP;
    s.tick++;
    anim_update(&a, &s, 2, 2000);
    AnimPose p;
    anim_pose(&a, &s, slot, 0.0f, 2000, &p);
    CHECK(p.action == ACTION_REST && p.shape.legs >= 2);
    anim_pose(&a, &s, slot, 0.0f, 2000 + ANIM_LIE_DOWN_MS / 2, &p);
    CHECK(p.action == ACTION_REST && p.shape.squash >= 1);
    anim_pose(&a, &s, slot, 0.0f, 2000 + ANIM_LIE_DOWN_MS, &p);
    CHECK(p.action == ACTION_SLEEP && p.shape.narrow == SHAPE_NARROW_MAX);
    s.pool.items[slot].current.kind = ACT_REST;
    s.tick++;
    anim_update(&a, &s, 2, 5000);
    anim_pose(&a, &s, slot, 0.0f, 5000, &p);
    CHECK(p.action == ACTION_SLEEP && p.shape.narrow == 1);
    anim_pose(&a, &s, slot, 0.0f, 5000 + ANIM_STAND_UP_MS / 2, &p);
    CHECK(p.action == ACTION_REST && p.shape.legs > 0);
    anim_pose(&a, &s, slot, 0.0f, 5000 + ANIM_STAND_UP_MS, &p);
    CHECK(p.action == ACTION_REST && !shape_any(&p.shape));
    /* Hungry and young, standing: lower, the head down; young, big-eyed. */
    Creature *c = &s.pool.items[slot];
    c->energy = 0.0f;
    anim_pose(&a, &s, slot, 0.0f, 9000, &p);
    CHECK(p.shape.legs == 3 && p.shape.head == 3);
    c->energy = 10.0f * creature_mate_needs(c, &s.set);
    c->age = 10;
    anim_pose(&a, &s, slot, 0.0f, 9000, &p);
    CHECK(p.shape.big_eye && p.shape.legs == 2 && p.shape.head == -1);
    c->age = UINT32_MAX;
    anim_pose(&a, &s, slot, 0.0f, 9000, &p);
    CHECK(p.grey > 0.5f && !p.shape.big_eye);
    anim_free(&a);
    sim_free(&s);
}

int main(void)
{
    test_no_shape();
    test_legs();
    test_squash();
    test_narrow();
    test_head();
    test_big_eye();
    test_cache_keeps_postures_apart();
    test_conditions();
    test_lie_down_and_stand_up();
    TEST_SUMMARY();
}
