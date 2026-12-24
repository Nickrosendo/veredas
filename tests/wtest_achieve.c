/*
 * The achievements in the real window program (window_rig.h): what the window
 * tells the rules (achieve.h). The camera's own pick earns nothing and the
 * player's does; a skip is not watched; each branch has its own watch; the
 * comparison, the star, the killer's button and the story count; and what a
 * world has been watched comes back with its save.
 */
#include "window_rig.h"

#define SMALL "--size 64x32 --seed 7 --speed 120 "
#define SAVE_FILE "wtest_achieve.save"

static bool earned(int k)
{
    return (app->earned & ACHIEVE_BIT(k)) != 0;
}

/* A grown animal that will live a while: the youngest over 100 ticks. */
static int a_slot(void)
{
    const Sim *s = screen_world(app);
    int best = -1;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (c->alive && c->age >= 100 &&
            (best < 0 || c->age < s->pool.items[best].age)) {
            best = i;
        }
    }
    return best;
}

/* The camera's pick for a season and more, then the player's own. */
static void whose(long n)
{
    static long chosen_at;
    if (n == 60) {
        select_follow(app, a_slot(), WATCH_FOLLOW_AUTOMATIC);
    }
    if (n > 60 && n < 110) { /* 4 ticks a frame: 200 ticks */
        CHECK(!app->inspect.following || app->selection.origin == WATCH_FOLLOW_AUTOMATIC);
        CHECK(app->achieve.lives_count == 0 && !app->achieve.kept.following);
    }
    if (n == 110) {
        CHECK((app->earned & ~(ACHIEVE_BIT(ACHIEVE_SOMETHING_NEW) |
                               ACHIEVE_BIT(ACHIEVE_LEAVING_THE_LAND) |
                               ACHIEVE_BIT(ACHIEVE_WORKED_IT_OUT))) == 0);
        clear_death(app);
        player_select(app, a_slot(), true);
        chosen_at = n;
    }
    if (n == 112) {
        CHECK(app->achieve.lives_count == 1 && app->achieve.kept.following);
        CHECK(!earned(ACHIEVE_NAME_TO_REMEMBER));
        key('t');
    }
    if (n == 113) {
        CHECK(earned(ACHIEVE_NAME_TO_REMEMBER));
        CHECK(!earned(ACHIEVE_HELLO_YOU));
    }
    if (chosen_at > 0 && n == chosen_at + 45) {
        CHECK(app->inspect.following); /* the animal has to live for this */
        CHECK(earned(ACHIEVE_HELLO_YOU));
    }
}

/* A skip is not watched; the two branches are watched apart; the comparison. */
static void sandbox(long n)
{
    static uint64_t watched, tick;
    static int stage;
    if (n == 2) {
        key(KEY_ESCAPE); /* the setup screen --sandbox opens on */
    }
    if (n == 20) {
        watched = app->achieve.kept.watched;
        tick = app->sim.tick;
        CHECK(watched > 0);
        key('k');
        key('1');
        stage = 1;
    }
    if (stage == 1 && n > 21 && !sandbox_skipping(&app->sandbox)) {
        CHECK(app->sim.tick - tick >= 600);
        /* Only the frames before and after the skip: a few ticks each. */
        CHECK(app->achieve.kept.watched - watched < 20);
        key(KEY_ESCAPE);
        key(' '); /* so the branch behind needs no catching up */
        key('x');
        key('v');
        stage = 2;
    } else if (stage == 2 && app->compare_open) {
        CHECK(!earned(ACHIEVE_WHAT_IF)); /* two worlds alike */
        CHECK(app->other_achieve.kept.watched > 0);
        watched = app->other_achieve.kept.watched;
        key('v');
        key('\t');
        stage = 3;
    } else if (stage == 3 && app->branches.shown == 1) {
        CHECK(app->achieve.kept.watched - watched < 20);
        CHECK(app->other_achieve.kept.watched >= watched);
        key('w');
        key('2');
        stage = 4;
    } else if (stage == 4 && app->sandbox.menu == SANDBOX_MENU_NONE) {
        key('v');
        stage = 5;
    } else if (stage == 5 && app->compare_open) {
        CHECK(earned(ACHIEVE_WHAT_IF));
        key('x');
        key('x');
        stage = 6;
    } else if (stage == 6) {
        CHECK(!app->branches.split && app->other_achieve.kept.watched == 0);
        key('r');
        stage = 7;
    } else if (stage == 7) {
        key('\r');
        stage = 8;
    } else if (stage == 8 && !app->asking) {
        /* Another world, not watched yet; what was earned stays earned. */
        CHECK(app->achieve.kept.watched < 20 && earned(ACHIEVE_WHAT_IF));
        stage = 9;
        app->running = false;
    }
    if (n == 300) {
        CHECK(stage == 9);
        app->running = false;
    }
}

/* Saved with an animal followed, and opened again. */
static uint64_t saved_watched, saved_ticks;
static uint32_t saved_id;
static void save_it(long n)
{
    if (n == 40) {
        player_select(app, a_slot(), true);
    }
    if (n == 60) {
        saved_watched = app->achieve.kept.watched;
        saved_ticks = app->achieve.kept.followed_ticks;
        saved_id = app->achieve.kept.followed;
        CHECK(saved_ticks > 0 && saved_watched > saved_ticks);
        char said[256];
        WatchViewSnapshot view = view_snapshot(app);
        CHECK(watch_store_save(SAVE_FILE, &app->sim, &view, said, sizeof(said)) ==
              WATCH_STORE_SAVED);
    }
}

static void load_it(long n)
{
    if (n == 3) {
        const AchieveKept *k = &app->achieve.kept;
        CHECK(k->watched >= saved_watched && k->watched < saved_watched + 20);
        CHECK(k->following && k->followed == saved_id);
        CHECK(k->followed_ticks >= saved_ticks && k->followed_ticks < saved_ticks + 20);
    }
}

/* The player's animal dies of hits: its killer followed from the card, and
 * its story opened. The kill is the one wtest_killer_window.c finds. */
static uint32_t victim, seen_at;
static void find_kill(long n)
{
    (void)n;
    const Pool *p = &screen_world(app)->pool;
    if (p->falls_total == 0) {
        return;
    }
    const FallNote *f = &p->falls[(p->falls_total - 1) % FALLS_KEPT];
    if (f->cause == DEATH_WOUNDS && f->by != 0 && f->body.age > 50 &&
        life_find_slot(screen_world(app), f->by) >= 0) {
        victim = f->body.id;
        seen_at = f->tick - 8;
        app->running = false;
    }
}

static void mourn(long n)
{
    static long card;
    const Sim *s = screen_world(app);
    if (card == 0 && !manual_death(app) && !app->inspect.following && s->tick >= seen_at) {
        int slot = life_find_slot(s, victim);
        if (slot >= 0) {
            player_select(app, slot, true);
        }
    }
    if (card == 0 && app->death_card_up && !death_card_entering(app)) {
        CHECK(app->death.subject.animal.id == victim);
        CHECK(!earned(ACHIEVE_LIFE_IN_LINES) && !earned(ACHIEVE_OTHER_SIDE));
        card = n;
        key('l');
    }
    if (card > 0 && n == card + 2) {
        CHECK(earned(ACHIEVE_LIFE_IN_LINES) && !earned(ACHIEVE_OTHER_SIDE));
        key('a');
    }
    if (card > 0 && n == card + 4) {
        CHECK(earned(ACHIEVE_OTHER_SIDE));
        app->running = false;
    }
    if (n == 3999) {
        CHECK(card > 0);
    }
}

int main(void)
{
    run("--frames 200 " SMALL, whose);
    run("--sandbox --frames 1000 " SMALL, sandbox);
    run("--frames 61 " SMALL, save_it);
    run("--frames 6 --speed 120 --load " SAVE_FILE, load_it);
    remove(SAVE_FILE);
    remove(SAVE_FILE ".view");
    run("--ancestors 0 --frames 4000 " SMALL, find_kill);
    CHECK(victim != 0);
    run("--ancestors 0 --frames 4000 " SMALL, mourn);
    TEST_SUMMARY();
}
