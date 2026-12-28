/*
 * The death card in the real window program (window_rig.h): the dead animal
 * lies in the light over the map, the words say what time does next and space
 * changes them, and a world saved with the card open comes back with the same
 * card: its picture, its words and the body in the light. An animal that was
 * killed is seen to fall first, and then has its card like any other.
 */
#include "window_rig.h"

#define SAVE_FILE "wtest_death.save"
/* Seed 6 of this small world empties quickly, so whoever is followed dies
 * soon (the window smoke test's own fixture). */
#define SMALL "--seed 6 --size 40x20 --zoom close --window 1280x720 "

/* The card as it was when the first run left. */
static char caption[sizeof(app->death_caption)], life[160];
static Creature body;
static bool seen;
static uint64_t sum;

static bool card_in(void)
{
    return app->death_card_up && !death_card_entering(app);
}

/* The body's pixels as they should show, from a canvas of its own, against
 * those on screen: most of them, since the near half of the ring crosses it. */
static void check_body_in_light(void)
{
    int x, y;
    CHECK(death_spot(app, &x, &y));
    Canvas alone;
    CHECK(canvas_init(&alone, app->canvas.w, app->canvas.h));
    size_t n = (size_t)alone.w * (size_t)alone.h;
    memset(alone.px, 0, n * sizeof(*alone.px));
    scene_draw_fallen(&app->scene, &alone, &app->camera, screen_world(app),
                      &app->death_body, app->layout.view_x, app->layout.view_y);
    int inked = 0, same = 0;
    for (size_t i = 0; i < n; i++) {
        if (alone.px[i] != 0) {
            inked++;
            same += alone.px[i] == app->canvas.px[i];
        }
    }
    CHECK(inked > 50 && same * 10 > inked * 8);
    canvas_free(&alone);
}

/* Follows someone, and stops at the death card, once it is all in. */
static void to_the_card(long n)
{
    static long card_at;
    if (n == 60) {
        key('l');
        key('j');
        key(KEY_ESCAPE);
    }
    if (!card_in()) {
        card_at = n;
        return;
    }
    if (n == card_at + 2) {
        CHECK(manual_death(app) && app->death.body.kept);
        check_body_in_light();
        CHECK(!app->paused);
        CHECK(strcmp(death_time_words(app), "Then time goes on") == 0);
        key(' ');
    }
    if (n == card_at + 4) {
        CHECK(app->paused && manual_death(app));
        CHECK(strcmp(death_time_words(app), "Time waits for you") == 0);
        key(' ');
    }
    if (n == card_at + 6) {
        CHECK(!app->paused && manual_death(app));
        snprintf(caption, sizeof(caption), "%s", app->death_caption);
        death_life(app, life, sizeof(life));
        body = app->death_body;
        sum = sim_checksum(&app->sim);
        seen = true;
        app->running = false; /* leaving saves (--save) */
    }
}

static void same_card(long n)
{
    if (n != 30) {
        return;
    }
    CHECK(card_in() && manual_death(app));
    CHECK(app->sim.pool.falls_total == 0); /* the fall itself is not saved */
    CHECK(strcmp(app->death_caption, caption) == 0);
    char now[160];
    death_life(app, now, sizeof(now));
    CHECK(strcmp(now, life) == 0);
    CHECK(app->death.body.kept && app->death.cause_known);
    const Creature *b = &app->death_body;
    CHECK(b->id == body.id && b->x == body.x && b->y == body.y);
    SpriteBody was = sprite_body(&body, &app->sim.set, SPRITE_BASE_DETAIL);
    SpriteBody is = sprite_body(b, &app->sim.set, SPRITE_BASE_DETAIL);
    CHECK(sprite_body_equal(&was, &is));
    CHECK(b->genome.g[GENE_HUE] == body.genome.g[GENE_HUE]);
    CHECK(sim_checksum(&app->sim) == sum);
    check_body_in_light();
}

/* The details of a save from before the body was kept: the card as it was
 * then, on what the world itself knows. */
static void older_save(long n)
{
    if (n == 0) {
        CHECK(manual_death(app));
        WatchViewSnapshot view = view_snapshot(app);
        view.pending_death.body = (WatchDeadBody){0};
        clear_death(app);
        apply_view(app, &view);
        CHECK(manual_death(app) && !app->death.body.kept);
    }
    if (n == 30) {
        int x, y;
        CHECK(card_in() && !death_spot(app, &x, &y));
        CHECK(sim_checksum(&app->sim) == sum);
    }
}

/* Neither line is cut in the compact card of a 480 by 270 window (312 pixels
 * wide, 6 of air a side), even with a two-figure number of children. */
static void check_words_fit(void)
{
    static App held = {.paused = true}, going;
    const App *both[2] = {&held, &going};
    for (int i = 0; i < 2; i++) {
        char line[96];
        snprintf(line, sizeof(line), "12 living children  |  %s", death_time_words(both[i]));
        CHECK(text_width(line) <= 312 - 12);
    }
}

/* The animal followed since frame 60 is killed at frame 90, at the default
 * speed, in a world where it leaves no living young: health at 0 is a death
 * by wounds on the next tick. */
static long fell_at;      /* the frame its fall was first watched, or 0 */
static long card_first;   /* the frame its card first showed, or 0 */
static uint64_t fell_tick; /* the world's tick at fell_at */

static void kill_followed(long n)
{
    if (n == 0) {
        fell_at = card_first = 0;
    }
    if (n == 60) {
        key('l');
        key('j');
        key(KEY_ESCAPE);
    }
    if (n == 90) {
        CHECK(app->inspect.following);
        uint32_t id = app->inspect.id;
        for (int i = 0; i < app->sim.pool.capacity; i++) {
            Creature *c = &app->sim.pool.items[i];
            if (c->alive && (c->tally.parents[0] == id || c->tally.parents[1] == id)) {
                c->tally.parents[0] = c->tally.parents[1] = c->id;
            }
        }
        app->sim.pool.items[life_find_slot(&app->sim, id)].health = 0.0f;
    }
    if (fell_at == 0 && app->fall_watching) {
        fell_at = n;
        fell_tick = screen_world(app)->tick;
        CHECK(manual_death(app) && !app->death_card_up);
    }
    if (card_first == 0 && app->death_card_up) {
        card_first = n;
    }
}

/* The card stands as soon as the body is down, not once it has lain there
 * and faded, up to ten seconds later with the world going on and nothing on
 * the screen to say so (the owner's hand-check, 2026-12-23). */
static void killed(long n)
{
    kill_followed(n);
    if (card_first == 0 || n < card_first + 60) {
        return;
    }
    CHECK(fell_at > 0);
    CHECK((card_first - fell_at) * FIXED_FRAME_MS >= (long)ANIM_FALL_MS);
    CHECK((card_first - fell_at) * FIXED_FRAME_MS <= (long)ANIM_FALL_MS + 200);
    CHECK(card_in() && app->shown_watch.children.living_count == 0);
    CHECK(screen_world(app)->tick <= fell_tick + 3); /* and time waits */
    check_body_in_light();
    dismiss_death(app);
    CHECK(!manual_death(app) && !time_held(app));
    seen = true;
    app->running = false;
}

/* Esc while it still falls: there is no card yet to close, so it brings the
 * card, and a second Esc goes back to the world. */
static void killed_escape(long n)
{
    kill_followed(n);
    if (fell_at == 0) {
        return;
    }
    if (n == fell_at + 5) {
        CHECK(app->fall_watching && !app->death_card_up);
        key(KEY_ESCAPE);
    }
    if (n == fell_at + 7) {
        CHECK(manual_death(app) && app->death_card_up);
        key(KEY_ESCAPE);
    }
    if (n == fell_at + 9) {
        CHECK(!manual_death(app) && !app->death_card_up && !time_held(app));
        seen = true;
        app->running = false;
    }
}

/* The Story open as its animal dies closes, for the large card over the map
 * with the dead animal in the light (the owner's decision, 2026-12-23). l on
 * the card still opens the dead animal's Story, and again closes it. */
static void killed_in_story(long n)
{
    kill_followed(n);
    if (n == 70) {
        key('l');
    }
    if (n == 89) {
        CHECK(app->page.open && app->page.id == app->inspect.id);
    }
    if (card_first == 0) {
        return;
    }
    if (n == card_first + 20) {
        CHECK(!app->page.open && card_in());
        CHECK(app->shown_watch.kind == STORY_WATCH_DEATH);
        check_body_in_light();
        key('l');
    }
    if (n == card_first + 22) {
        CHECK(story_is_death(app) && app->page.known && !app->death_card_up);
        CHECK(manual_death(app) && time_held(app));
        key('l');
    }
    if (n == card_first + 24) {
        CHECK(!app->page.open && app->death_card_up && manual_death(app));
        seen = true;
        app->running = false;
    }
}

int main(void)
{
    check_words_fit();
    run(SMALL "--frames 1000", killed_in_story);
    CHECK(seen);
    seen = false;
    run(SMALL "--frames 1000", killed);
    CHECK(seen);
    seen = false;
    run(SMALL "--frames 1000", killed_escape);
    CHECK(seen);
    seen = false;
    remove(SAVE_FILE);
    remove(SAVE_FILE ".view");
    run(SMALL "--speed 120 --frames 5000 --save " SAVE_FILE, to_the_card);
    CHECK(seen && strstr(caption, " died") != NULL && strstr(life, " y, ") != NULL);
    run("--load " SAVE_FILE " --window 1280x720 --frames 32", same_card);
    CHECK(last_sum == sum);
    run("--load " SAVE_FILE " --window 480x270 --frames 32", same_card);
    run("--load " SAVE_FILE " --window 1280x720 --frames 32", older_save);
    remove(SAVE_FILE);
    remove(SAVE_FILE ".view");
    TEST_SUMMARY();
}
