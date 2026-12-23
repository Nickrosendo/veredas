/*
 * The world never stops for a reason the player cannot see, in the real window
 * program (window_rig.h). A death card holds the world until it is answered;
 * covered by a Sandbox menu or the ? page it was not on screen, and the world
 * stood still with nothing to say why (the owner's report, 2026-12-23: the
 * animals stopped while the buttons still worked). And m goes both ways while
 * a new world grows, where it only ever opened the setup screen, which holds
 * the world, again.
 */
#include "window_rig.h"

#define SMALL "--seed 5 --size 64x40 --window 640x360 "

/* What covers the card: the keys that open it, and what closes it. */
static const char *cover;
static bool finished;

static bool card_drawn(void)
{
    return app->shown_watch.kind == STORY_WATCH_DEATH;
}

/* The followed animal dies in the world's next tick. */
static void kill_followed(void)
{
    claim_world(app);
    int slot = life_find_slot(&app->sim, app->inspect.id);
    CHECK(slot >= 0);
    if (slot >= 0) {
        app->sim.pool.items[slot].health = -1.0f;
        app->sim.pool.items[slot].energy = -100.0f;
    }
}

/* Follows an animal, covers the map, and the animal dies: the world goes on
 * under the cover, then waits with the card once the cover is closed. */
static void dies_under_a_cover(long n)
{
    static int step;
    static uint64_t tick;
    static long since;
    step = n == 0 ? 0 : step;
    if (n >= 6000) { /* something is stuck: say so, and end */
        CHECK(false);
        app->running = false;
        return;
    }
    uint64_t now = screen_world(app)->tick;
    switch (step) {
    case 0:
        if (now < 3) {
            return;
        }
        for (int i = 0; i < app->sim.pool.capacity; i++) {
            if (screen_world(app)->pool.items[i].alive) {
                player_select(app, i, false);
                break;
            }
        }
        for (const char *k = cover; *k != '\0'; k++) {
            key(*k);
        }
        break;
    case 1:
        kill_followed();
        break;
    case 2: /* the fall is watched to its end first, the world running */
        if (!manual_death(app) || app->fall_watching) {
            return;
        }
        CHECK(!card_drawn());
        CHECK(!time_held(app));
        tick = now;
        since = n;
        break;
    case 3: /* 400 frames is over 10 ticks at this speed */
        if (now < tick + 10 && n < since + 400) {
            return;
        }
        CHECK(now >= tick + 10);
        key(KEY_ESCAPE); /* the cover closes, and the card is there */
        break;
    case 4:
    case 5: break; /* a frame to take the key, and one to draw */
    case 6:
        CHECK(card_drawn() && time_held(app));
        tick = now;
        since = n;
        break;
    case 7: /* now it does wait: the card says so */
        if (n < since + 60) {
            return;
        }
        CHECK(screen_world(app)->tick == tick);
        key(KEY_ESCAPE);
        break;
    case 8: /* answered: time goes on */
        if (now < tick + 5 && n < since + 1000) {
            return;
        }
        CHECK(now >= tick + 5 && !manual_death(app));
        finished = true;
        app->running = false;
        break;
    default: break;
    }
    step++;
}

/* m while a new world grows: Sandbox and its setup screen, which holds the
 * world; m again: Documentary, and the world grows on. The same after Esc. */
static void m_while_it_grows(long n)
{
    static uint64_t tick;
    static long since;
    uint64_t now = world_top(app).tick;
    switch (n) {
    case 3: key('m'); return;
    case 5:
        CHECK(app->sandbox.on && !app->look_on);
        CHECK(app->sandbox.menu == SANDBOX_MENU_SETUP);
        key('m');
        return;
    case 7:
        CHECK(!app->sandbox.on && app->look_on);
        CHECK(app->sandbox.menu == SANDBOX_MENU_NONE);
        CHECK(app->prelude.active);
        key('m');
        return;
    case 9: key(KEY_ESCAPE); return;
    case 11:
        CHECK(app->sandbox.on && app->sandbox.menu == SANDBOX_MENU_NONE);
        key('m');
        return;
    case 13:
        CHECK(!app->sandbox.on && app->look_on);
        CHECK(app->sandbox.menu == SANDBOX_MENU_NONE);
        CHECK(app->prelude.active);
        tick = now;
        since = n;
        return;
    default: break;
    }
    if (n > 13 && (now >= tick + 5 || n > since + 2000)) {
        CHECK(now >= tick + 5);
        finished = true;
        app->running = false;
    }
}

int main(void)
{
    /* The weather menu, the gift menu, the skip menu, the setup screen (open
     * in Documentary too) and the ? page. */
    static const char *const COVERS[] = {"mw", "mg", "mk", "u", "?"};
    for (size_t i = 0; i < sizeof COVERS / sizeof COVERS[0]; i++) {
        cover = COVERS[i];
        finished = false;
        run(SMALL "--ancestors 0 --speed 30 --frames 6001", dies_under_a_cover);
        CHECK(finished);
    }
    /* The open window, whose ticks run on the world's own thread and have
     * their own reading of the hold (thread_frame_ticks). */
    cover = "mw";
    finished = false;
    run(SMALL "--ancestors 0 --speed 30", dies_under_a_cover);
    CHECK(finished);
    finished = false;
    run(SMALL "--ancestors 20", m_while_it_grows);
    CHECK(finished);
    TEST_SUMMARY();
}
