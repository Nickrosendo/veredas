/*
 * j, the next button, in the real window program (window_rig.h): it follows
 * the animal the notice on the top line is about, else goes on to the next
 * interesting one, a different one each time, which is then the player's own.
 * It works with the camera off, paused, in a split world and from a death
 * card, and while the copy it picks from is made it says so and holds nothing
 * up. What the player opens or lets go of meanwhile takes it back.
 */
#include "window_rig.h"

#define SMALL "--seed 5 --size 64x36 --zoom normal --window 640x360 "

static bool done;
static int step;

static bool looking(void) { return strcmp(app->notice, T(LOOKING_A_SEASON_AHEAD_FOR_WHO_TO)) == 0; }

static bool said(const char *what) { return strstr(app->notice, what) != NULL; }

/* The animal followed is the player's, alive, and not `but`. */
static bool chose_another(uint32_t but)
{
    return app->inspect.following && app->inspect.id != but &&
           app->selection.origin == WATCH_FOLLOW_PLAYER && app->jump_wait == 0 &&
           life_find_slot(screen_world(app), app->inspect.id) >= 0;
}

/* ---- One after another, the camera off. ------------------------------ */

static uint32_t went[JUMP_PAST];

static void one_after_another(long n)
{
    if (n < 40 || n % 5 != 0) {
        return;
    }
    int k = (int)(n - 40) / 5;
    if (k == 0) {
        CHECK(!app->look_on && !app->inspect.following && !app->look.look.has);
        app->notice[0] = '\0'; /* whatever notice stands there */
        key('j');
    } else if (k <= JUMP_PAST) {
        /* Picked in the frame it was pressed, a --frames run's copy being
         * always ready, and never one it went to lately. */
        CHECK(chose_another(UINT32_MAX) && said("(j: another)"));
        for (int i = 0; i < k - 1; i++) {
            CHECK(went[i] != app->inspect.id);
        }
        went[k - 1] = app->inspect.id;
        CHECK(!app->look_on); /* the camera stays off */
        key('j');
    } else if (k == JUMP_PAST + 1) {
        app->jump_keep = 2;
        CHECK(app->look.look.has);
        key(KEY_ESCAPE);
    } else {
        /* Nothing left running behind once j is over. */
        CHECK(!app->look.look.has && !app->inspect.following);
        done = true;
        app->running = false;
    }
}

/* ---- The notice on the top line first, then on. ---------------------- */

static uint32_t told, before;

static void notice_first(long n)
{
    if (n == 40) {
        int slot = inspect_oldest(screen_world(app));
        told = screen_world(app)->pool.items[slot].id;
        notices_add(&app->notices, screen_world(app)->tick, told, "a thing was seen");
        say(app, "a thing was seen (j follows)", RARE_NOTICE_FRAMES);
        key('j');
    } else if (n == 42) {
        CHECK(app->inspect.following && app->inspect.id == told);
        CHECK(app->selection.origin == WATCH_FOLLOW_PLAYER);
        CHECK(said("a thing was seen")); /* still there, and already followed */
        key('j');
    } else if (n == 44) {
        CHECK(chose_another(told) && said("(j: another)"));
        before = app->inspect.id;
        /* About nobody, then about one long dead: on to the next. */
        notices_add(&app->notices, screen_world(app)->tick, NOTICE_NOBODY, "a storm");
        say(app, "a storm (e lists)", RARE_NOTICE_FRAMES);
        key('j');
    } else if (n == 46) {
        CHECK(chose_another(before) && said("(j: another)"));
        before = app->inspect.id;
        notices_add(&app->notices, screen_world(app)->tick, UINT32_MAX - 9u, "one gone");
        say(app, "one gone (j follows)", RARE_NOTICE_FRAMES);
        key('j');
    } else if (n == 48) {
        CHECK(chose_another(before) && said("(j: another)"));
        /* An open Story: its own subject, as ever. */
        key(KEY_ESCAPE);
        key('l');
    } else if (n == 50) {
        CHECK(app->page.open && !app->inspect.following);
        before = app->page.id;
        key('j');
    } else if (n == 52) {
        CHECK(app->page.open);
        CHECK(life_find_slot(screen_world(app), before) >= 0
                  ? app->inspect.id == before && app->inspect.following
                  : said("that creature is dead"));
        done = true;
        app->running = false;
    }
}

/* ---- The camera on: j takes over its pick, and keeps its own. -------- */

static long held;

static void camera_on(long n)
{
    if (n == 0) {
        step = 0;
        held = 0;
        key('f');
    } else if (step == 0 && n > 5 && app->selection.origin == WATCH_FOLLOW_AUTOMATIC) {
        before = app->inspect.id;
        app->notice[0] = '\0';
        key('j');
        step = 1;
    } else if (step == 1) {
        CHECK(app->look_on && chose_another(before));
        before = app->inspect.id;
        step = 2;
    } else if (step == 2 && app->inspect.following) {
        CHECK(app->inspect.id == before);
        app->dull_ticks = DOC_DULL_TICKS; /* past the camera's patience */
        held += app->idle_frames >= LOOK_IDLE_FRAMES;
        if (held > 100) {
            done = true;
            app->running = false;
        }
    } else if (step == 2) {
        CHECK(manual_death(app)); /* dead: its card waits for the player */
        done = true;
        app->running = false;
    }
}

/* ---- Paused, under a menu, in a split world. ------------------------- */

static void in_sandbox(long n)
{
    if (n == 0) {
        key(KEY_ESCAPE); /* the setup screen Sandbox opens on */
    } else if (n == 40) {
        app->notice[0] = '\0';
        key(' ');
        key('j');
    } else if (n == 42) {
        CHECK(app->paused && chose_another(UINT32_MAX));
        before = app->inspect.id;
        key('g'); /* the gift menu keeps its animal: j is not for it */
        key('j');
    } else if (n == 44) {
        CHECK(app->sandbox.menu == SANDBOX_MENU_TRAIT);
        CHECK(app->inspect.id == before && app->jump_wait == 0);
        key(KEY_ESCAPE);
        key('x');
    } else if (n == 46) {
        CHECK(app->branches.split && !app->look.look.has);
        app->notice[0] = '\0';
        key('j');
    } else if (n == 48) {
        /* No third world is kept once it has picked. */
        CHECK(chose_another(before) && !app->look.look.has);
        key('\t');
        app->notice[0] = '\0';
        key('j');
        before = app->inspect.id;
    } else if (n == 50) {
        CHECK(app->branches.shown == 1 && chose_another(before));
        done = true;
        app->running = false;
    }
}

/* ---- From a death card. ---------------------------------------------- */

static void from_a_card(long n)
{
    if (n == 0) {
        step = 0;
    } else if (step == 0 && n == 40) {
        app->notice[0] = '\0';
        key('j');
        step = 1;
    } else if (step == 1 && n == 45) {
        before = app->inspect.id;
        CHECK(app->inspect.following);
        app->sim.pool.items[life_find_slot(&app->sim, before)].health = 0.0f;
        step = 2;
    } else if (step == 2 && manual_death(app) && app->death_card_up) {
        CHECK(time_held(app));
        app->notice[0] = '\0';
        key('j');
        step = 3;
    } else if (step == 3) {
        CHECK(!manual_death(app) && !time_held(app) && chose_another(before));
        done = true;
        app->running = false;
    }
}

/* ---- Live, the copy made on its own thread. -------------------------- */

#define LIVE SMALL "--ancestors 0 --speed 2"

/* The copy is held back while j waits, as on a slow computer: a frame that
 * finds it unfinished goes on, and says what it waits for. */
static void live(long n)
{
    static long since;
    if (n == 0) {
        step = 0;
        app->look_on = false; /* a live Documentary starts with it on */
    } else if (n > 8000) {
        CHECK(false);
        app->running = false;
    } else if (step == 0 && n == 20) {
        app->look_on = false;
        release_follow(app);
        app->notice[0] = '\0';
        key('j');
        step = 1;
    } else if (step == 1) {
        /* A season is not looked ahead in one frame of 5 ms. */
        CHECK(app->jump_wait > 0 && looking() && !app->inspect.following);
        key(KEY_ESCAPE); /* taken back */
        since = n;
        step = 2;
    } else if (step == 2 && n == since + 2) {
        CHECK(app->jump_wait == 0 && !app->inspect.following && !looking());
        key('j');
        step = 3;
    } else if (step == 3 && n == since + 4) {
        CHECK(app->jump_wait > 0);
        key('e'); /* the notice list, or a line that there are none */
        app->notices_open = true;
        step = 4;
    } else if (step == 4 && n == since + 6) {
        app->notices_open = true;
        step = 5;
    } else if (step == 5 && n == since + 8) {
        CHECK(app->jump_wait == 0 && !app->inspect.following);
        app->notices_open = false;
        key('j');
        step = 6;
    } else if (step == 6 && app->inspect.following) {
        CHECK(chose_another(UINT32_MAX) && said("(j: another)"));
        CHECK(!app->look_on);
        before = app->inspect.id;
        app->notice[0] = '\0';
        key('j');
        step = 7;
    } else if (step == 7 && app->inspect.id != before) {
        CHECK(chose_another(before));
        /* Too slow a computer: it gives up, and says what to do. */
        lookthread_reset(&app->look, 1000000);
        before = app->inspect.id;
        app->notice[0] = '\0';
        key('j');
        since = n;
        step = 8;
    } else if (step == 8 && n == since + 2) {
        CHECK(app->jump_wait > 0);
        app->jump_wait = 1;
        step = 9;
    } else if (step == 9 && n == since + 4) {
        CHECK(app->jump_wait == 0 && said("could not look ahead in time"));
        CHECK(app->inspect.following && app->inspect.id == before);
        done = true;
        app->running = false;
    }
}

/* ---- j only looks. --------------------------------------------------- */

static bool press;

static void only_looks(long n)
{
    if (press && n % 40 == 30) {
        app->notice[0] = '\0';
        key('j');
    }
}

static void check(const char *options, void (*what)(long n))
{
    done = false;
    run(options, what);
    CHECK(done);
}

int main(void)
{
    check(SMALL "--speed 30 --frames 400", one_after_another);
    check(SMALL "--speed 30 --frames 400", notice_first);
    check(SMALL "--speed 30 --frames 3000", camera_on);
    check(SMALL "--sandbox --speed 30 --frames 400", in_sandbox);
    check(SMALL "--speed 30 --frames 2000", from_a_card);
    check(LIVE, live);
    /* With the follow help off, following changes nothing, so any difference
     * would be the look-ahead's. */
    FILE *conf = fopen("wtest_jump.conf", "w");
    CHECK(conf != NULL && fputs("follow_help = 0\n", conf) >= 0);
    if (conf != NULL) {
        fclose(conf);
    }
    press = false;
    run(SMALL "--speed 30 --frames 200 --config wtest_jump.conf", only_looks);
    uint64_t alone = last_sum;
    press = true;
    run(SMALL "--speed 30 --frames 200 --config wtest_jump.conf", only_looks);
    CHECK(last_sum == alone);
    remove("wtest_jump.conf");
    TEST_SUMMARY();
}
