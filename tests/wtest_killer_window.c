/*
 * "Follow the killer" on the death card, in the real window program
 * (window_rig.h): a first run finds a real kill whose killer lives on, and the
 * runs after it follow that victim in the same world. The button is there for
 * a kill, its key and a click follow the killer as a click on it would, time
 * goes on or waits as the card says, and a saved card offers it again. Not
 * offered for a hunger death, nor once the killer is dead or its id is
 * another animal's.
 */
#include "window_rig.h"

#define SAVE_FILE "wtest_killer.save"
/* A small world with a kill in its first 1,000 ticks. */
#define WORLD "--seed 7 --size 64x32 --speed 120 "

/* The kill the first run found. */
static uint32_t victim, killer, victim_seen;
static bool found, reached;
static uint64_t sum;

static bool card_in(void)
{
    return app->death_card_up && !death_card_entering(app);
}

static const UiHit *hit_of(int k)
{
    for (int i = 0; i < app->ui.n_shown; i++) {
        if (app->ui.shown[i].key == k) {
            return &app->ui.shown[i];
        }
    }
    return NULL;
}

/* A kill whose victim was no newborn and whose killer lives. */
static void find_kill(long n)
{
    (void)n;
    const Sim *s = screen_world(app);
    if (s->pool.falls == NULL || s->pool.falls_total == 0) {
        return;
    }
    const FallNote *f = &s->pool.falls[(s->pool.falls_total - 1) % FALLS_KEPT];
    if (f->cause == DEATH_WOUNDS && f->by != 0 && life_find_slot(s, f->by) >= 0 &&
        f->body.age > 50) {
        victim = f->body.id;
        killer = f->by;
        victim_seen = f->tick - 8;
        found = true;
        app->running = false;
    }
}

/* Follows the victim just before its end (a followed animal gets a little
 * help, follow_help, which any longer could save it); true once its card is in. */
static bool at_card(void)
{
    const Sim *s = screen_world(app);
    if (!manual_death(app) && !app->inspect.following && s->tick >= victim_seen) {
        int slot = life_find_slot(s, victim);
        if (slot >= 0) {
            player_select(app, slot, true);
        }
    }
    return card_in() && manual_death(app);
}

static void check_offered(void)
{
    CHECK(app->death.subject.animal.id == victim);
    CHECK(app->shown_watch.killer.present && app->shown_watch.killer.id == killer);
    CHECK(hit_of(UI_KEY_WATCH_KILLER) != NULL);
}

static void check_followed(void)
{
    CHECK(!manual_death(app) && !app->death_killer.present);
    CHECK(app->inspect.following && app->inspect.id == killer);
    CHECK(app->selection.animal.id == killer &&
          app->selection.origin == WATCH_FOLLOW_PLAYER);
}

/* Saves at the card, then a: the killer is followed and time goes on. */
static void by_key(long n)
{
    static long card;
    static uint64_t tick;
    if (card == 0) {
        if (at_card()) {
            card = n;
        }
        return;
    }
    if (n == card + 1) {
        check_offered();
        claim_world(app);
        sum = sim_checksum(&app->sim);
        char said[256];
        WatchViewSnapshot view = view_snapshot(app);
        CHECK(watch_store_save(SAVE_FILE, &app->sim, &view, said, sizeof(said)) ==
              WATCH_STORE_SAVED);
        tick = screen_world(app)->tick;
        key('a');
    }
    if (n == card + 2) {
        check_followed();
    }
    if (n == card + 20) {
        CHECK(!app->paused && screen_world(app)->tick > tick);
        reached = true;
        app->running = false;
    }
}

/* From the save: the button is back; a click with time set to wait. */
static void by_click(long n)
{
    static uint64_t tick;
    if (n == 20) {
        CHECK(card_in());
        check_offered();
        CHECK(sim_checksum(&app->sim) == sum);
        tick = app->sim.tick;
        key(' ');
    }
    if (n == 22) {
        const UiHit *hit = hit_of(UI_KEY_WATCH_KILLER);
        CHECK(hit != NULL);
        if (hit != NULL) {
            push((Event){.kind = EV_DOWN, .x = hit->x + 5, .y = hit->y + 5});
            push((Event){.kind = EV_UP, .x = hit->x + 5, .y = hit->y + 5});
        }
    }
    if (n == 24) {
        check_followed();
        CHECK(app->paused);
    }
    if (n == 40) {
        CHECK(screen_world(app)->tick == tick);
    }
}

/* Enter keeps its meaning: the child, else the family, never the killer. */
static void by_enter(long n)
{
    static uint32_t heir;
    static bool any;
    if (n == 20) {
        const StoryWatchDraw *w = &app->shown_watch;
        any = w->children.count > 0 || w->family.state == WATCH_LIVING;
        heir = w->children.count > 0 ? w->children.children[0].id : w->family.target_id;
        key('\r');
    }
    if (n == 22) {
        CHECK(app->inspect.following == any && (!any || app->inspect.id == heir));
    }
}

/* The killer dead between the picture and the key: said so, nobody followed;
 * then another animal under its id; then a death by hunger. The world here is
 * thrown away, so the test may write in it. */
static void not_offered(long n)
{
    static Creature kept;
    static int slot;
    if (n == 20) {
        check_offered();
        claim_world(app);
        slot = life_find_slot(&app->sim, killer);
        CHECK(slot >= 0);
        kept = app->sim.pool.items[slot];
        app->sim.pool.items[slot].alive = false;
        world_changed(app, true); /* the window reads its snapshot */
        key('a');
    }
    if (n == 21) {
        CHECK(manual_death(app) && app->death.subject.animal.id == victim);
        CHECK(!app->inspect.following);
        CHECK(strstr(app->notice, "no longer alive") != NULL);
    }
    if (n == 30) {
        CHECK(manual_death(app) && hit_of(UI_KEY_WATCH_KILLER) == NULL);
        app->sim.pool.items[slot] = kept;
        app->sim.pool.items[slot].tally.born++;
        world_changed(app, true);
        app->redraw = true;
    }
    if (n == 40) {
        CHECK(hit_of(UI_KEY_WATCH_KILLER) == NULL);
        app->sim.pool.items[slot] = kept;
        world_changed(app, true);
        app->redraw = true;
    }
    if (n == 50) {
        CHECK(hit_of(UI_KEY_WATCH_KILLER) != NULL);
        app->death_killer = watch_killer(&app->sim, DEATH_HUNGER, killer);
        app->redraw = true;
    }
    if (n == 60) {
        CHECK(hit_of(UI_KEY_WATCH_KILLER) == NULL);
        key('a');
    }
    if (n == 62) {
        CHECK(manual_death(app) && !app->inspect.following);
    }
}

int main(void)
{
    remove(SAVE_FILE);
    remove(SAVE_FILE ".view");
    run(WORLD "--zoom far --window 480x270 --frames 1000", find_kill);
    CHECK(found);
    run(WORLD "--zoom close --window 480x270 --frames 1000", by_key);
    CHECK(reached);
    run("--load " SAVE_FILE " --window 1280x720 --frames 42", by_click);
    run("--load " SAVE_FILE " --window 480x270 --frames 42", by_click);
    run("--load " SAVE_FILE " --window 1280x720 --frames 24", by_enter);
    run("--load " SAVE_FILE " --window 1280x720 --frames 64", not_offered);
    remove(SAVE_FILE);
    remove(SAVE_FILE ".view");
    TEST_SUMMARY();
}
