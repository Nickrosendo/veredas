/*
 * Whom the window follows, in the real window program (window_rig.h): it never
 * becomes another animal unless the player asks. Tab between two branches keeps
 * an animal both of them have and lets go of one born after the split, whose id
 * is a stranger's on the other side; and the Documentary camera, on and with the
 * player idle, never leaves an animal the player chose while it lives. A star
 * on the animal the camera picked is such a choice (the owner's decision,
 * 2026-12-23), and the top line tells the two apart.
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

/* ---- A star on the camera's own pick. -------------------------------- */

static uint32_t top_right[UI_BAR_H * 200]; /* the top line's right end */

static void copy_top_right(void)
{
    const Canvas *c = &app->canvas;
    for (int y = 0; y < UI_BAR_H; y++) {
        memcpy(&top_right[y * 200], &c->px[y * c->w + c->w - 200],
               200 * sizeof(uint32_t));
    }
}

static bool top_right_same(void)
{
    const Canvas *c = &app->canvas;
    for (int y = 0; y < UI_BAR_H; y++) {
        if (memcmp(&top_right[y * 200], &c->px[y * c->w + c->w - 200],
                   200 * sizeof(uint32_t)) != 0) {
            return false;
        }
    }
    return true;
}

static bool line_says(const char *what)
{
    char line[128];
    restored_line(app, line, sizeof(line));
    return strstr(line, what) != NULL;
}

static long starred_at;
static bool card_seen;

static void star(long n)
{
    if (n == 0) {
        step = 0;
        held = 0;
        key('f');
    } else if (step == 0 && app->selection.origin == WATCH_FOLLOW_AUTOMATIC && n > 5) {
        chosen = app->inspect.id;
        CHECK(line_says("camera on "));
        /* Its family's star is not a choice of this animal. */
        star_key(app, WATCH_FAMILY);
        CHECK(app->selection.origin == WATCH_FOLLOW_AUTOMATIC);
        /* Nor is a star another animal gets, in its open Story. */
        star_toggle(app, WATCH_ANIMAL, chosen + 1, 0);
        CHECK(app->selection.origin == WATCH_FOLLOW_AUTOMATIC);
        /* Nor one that a full list refuses. */
        WatchFavourites before = app->favourites;
        for (uint32_t i = 0; app->favourites.count < WATCH_FAVOURITE_MAX; i++) {
            watch_favourites_add(&app->favourites, (WatchFavourite){
                .key = {WATCH_FAMILY, 1000000u + i}});
        }
        star_key(app, WATCH_ANIMAL);
        CHECK(app->selection.origin == WATCH_FOLLOW_AUTOMATIC);
        app->favourites = before;
        copy_top_right();
        key('t');
        starred_at = n;
        step = 1;
    } else if (step == 1) {
        CHECK(app->inspect.following && app->inspect.id == chosen);
        CHECK(app->selection.origin == WATCH_FOLLOW_PLAYER);
        CHECK(line_says("following "));
        CHECK(!top_right_same());
        /* Unstarred it is still the player's: a removal lets nobody go. */
        key('t');
        step = 2;
    } else if (step == 2) {
        CHECK(!watch_favourites_contains(&app->favourites,
                                         (WatchFavouriteKey){WATCH_ANIMAL, chosen}));
        CHECK(app->selection.origin == WATCH_FOLLOW_PLAYER);
        key('t');
        step = 3;
    } else if (step == 3) {
        if (app->inspect.following) {
            CHECK(app->look_on && app->inspect.id == chosen);
            /* Past every limit after which the camera leaves its own pick. */
            app->dull_ticks = DOC_DULL_TICKS;
            held += app->idle_frames >= LOOK_IDLE_FRAMES;
        } else {
            /* Dead: the card, which waits for the player. */
            CHECK(manual_death(app) && app->death.subject.animal.id == chosen);
            card_seen = true;
        }
    }
}

int main(void)
{
    run("--seed 3 --sandbox --frames 1500 --speed 30 " SMALL, tab);
    CHECK(step == 5);
    run("--seed 5 --frames 500 --speed 30 " SMALL, idle);
    CHECK(chose && held > 0);
    /* Seed 2 since rules 25: the camera's pick is held a while, then dies. */
    run("--seed 2 --frames 3000 --speed 30 " SMALL, star);
    CHECK(step == 3 && held > 0 && starred_at > 0);
    CHECK(card_seen);
    TEST_SUMMARY();
}
