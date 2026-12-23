/*
 * Whom the window follows, in the real window program (window_rig.h): it never
 * becomes another animal unless the player asks. Tab between two branches keeps
 * an animal both of them have and lets go of one born after the split, whose id
 * is a stranger's on the other side; and the Documentary camera, on and with the
 * player idle, never leaves an animal the player chose while it lives.
 */
#include "window_rig.h"

#define SMALL "--size 64x36 --zoom normal --window 480x270 "

/* ---- Tab between the branches. --------------------------------------- */

static uint32_t split_next_id; /* the first id given out after the split */
static uint32_t chosen;
static int step;

/* An animal alive on both sides, by its id: from before the split, or (young)
 * born after it to other parents on each side. Its slot here, or -1. */
static int on_both(bool young)
{
    const Sim *here = screen_world(app), *there = &app->branches.other;
    for (int i = 0; i < here->pool.capacity; i++) {
        const Creature *c = &here->pool.items[i];
        if (!c->alive || (c->id >= split_next_id) != young) {
            continue;
        }
        int slot = life_find_slot(there, c->id);
        if (slot < 0) {
            continue;
        }
        const Creature *o = &there->pool.items[slot];
        if (!young || o->lineage != c->lineage ||
            o->tally.parents[0] != c->tally.parents[0]) {
            return i;
        }
    }
    return -1;
}

static void tab(long n)
{
    if (n == 0) {
        key(KEY_ESCAPE); /* the setup screen Sandbox opens on */
        key('x');
    } else if (step == 0 && app->branches.split) {
        split_next_id = app->branches.other.pool.next_id;
        key('w'); /* a drought in one of them: from here the two part */
        key('1');
        step = 1;
    } else if (step == 1 && n > 30 && branch_caught_up(&app->branches, screen_world(app))) {
        int slot = on_both(false);
        if (slot < 0) {
            return;
        }
        player_select(app, slot, true);
        chosen = app->inspect.id;
        key('\t');
        step = 2;
    } else if (step == 2) {
        /* The same animal on both sides: still followed. */
        CHECK(app->branches.shown == 1);
        CHECK(app->inspect.following && app->inspect.id == chosen);
        step = 3;
    } else if (step == 3 && branch_caught_up(&app->branches, screen_world(app))) {
        int slot = on_both(true);
        if (slot < 0) {
            return;
        }
        player_select(app, slot, true);
        key('\t');
        step = 4;
    } else if (step == 4) {
        /* A stranger has that id here: let go, not followed instead. */
        CHECK(app->branches.shown == 0);
        CHECK(!app->inspect.following);
        CHECK(app->selection.origin == WATCH_FOLLOW_NONE);
        step = 5;
        app->running = false;
    }
}

/* ---- The camera on, the player idle. --------------------------------- */

static bool chose;
static long held; /* frames it was followed past the camera's own patience */

static void idle(long n)
{
    if (n == 0) {
        key('f'); /* --frames runs start with the camera off */
    } else if (n == 60) {
        player_select(app, inspect_highest_level(screen_world(app)), true);
        chosen = app->inspect.id;
        chose = true;
    } else if (chose) {
        if (app->inspect.following) {
            CHECK(app->look_on && app->inspect.id == chosen);
            CHECK(app->selection.origin == WATCH_FOLLOW_PLAYER);
            held += app->idle_frames >= LOOK_IDLE_FRAMES;
        } else {
            /* It died: its card, and nobody else until the player says. */
            CHECK(manual_death(app) && app->death.subject.animal.id == chosen);
        }
    }
}

int main(void)
{
    run("--seed 3 --sandbox --frames 1500 --speed 30 " SMALL, tab);
    CHECK(step == 5);
    run("--seed 5 --frames 500 --speed 30 " SMALL, idle);
    CHECK(chose && held > 0);
    TEST_SUMMARY();
}
