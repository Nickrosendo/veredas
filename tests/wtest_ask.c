/*
 * r's question (ask.h), tried on the real window program: this file takes in
 * window_main.c whole and stands in for platform_sdl.c, so the keys and clicks
 * below go through the same code as a player's, with no SDL and no screen.
 */
/* #include pastes text, a .c file as well as a .h: every static function and
 * the App struct of the window program are then visible here. Its main would
 * clash with this test's, so while it is pasted the word main means another
 * name. */
#define main veredas_window_main
#include "../src/window/window_main.c"
#undef main

#include "test.h"

/* ---- The stand-in platform: events from a list, no window. ----------- */

#define MAX_EVENTS 32
static Event queue[MAX_EVENTS];
static int queued, taken;
static bool stopped;
static App *app; /* the program's own App, while it runs */
/* What the test does before each frame: n counts them from 0. */
static void (*script)(long n);

static void push(Event e)
{
    if (queued < MAX_EVENTS) {
        queue[queued++] = e;
    }
}

static void key(int k)
{
    push((Event){.kind = EV_KEY, .key = k});
}

static void click_at(int x, int y)
{
    push((Event){.kind = EV_MOVE, .x = x, .y = y});
    push((Event){.kind = EV_DOWN, .x = x, .y = y});
    push((Event){.kind = EV_UP, .x = x, .y = y});
}

bool platform_open(const char *title, int w, int h, char *err, size_t errlen)
{
    (void)title, (void)w, (void)h, (void)err, (void)errlen;
    return true;
}
void platform_close(void) {}
bool platform_poll(Event *e)
{
    if (taken == queued) {
        taken = queued = 0;
        return false;
    }
    *e = queue[taken++];
    return true;
}
void platform_present(const Canvas *c) { (void)c; }
void platform_error(const char *message) { fprintf(stderr, "%s\n", message); }
uint64_t platform_now_us(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
uint64_t platform_now_ms(void) { return platform_now_us() / 1000u; }
void platform_stop(void) { stopped = true; }
void platform_post_quit(void) { push((Event){.kind = EV_QUIT}); }
int platform_cpu_cores(void) { return 1; }
bool platform_clipboard_set(const char *text) { (void)text; return true; }
char *platform_clipboard_get(void) { return NULL; }
char *platform_page_address(void) { return NULL; }
void platform_page_note(const char *text) { (void)text; }

void platform_run(void (*frame)(void *), void *arg, int frames_per_second)
{
    app = arg;
    for (long n = 0; !stopped; n++) {
        uint64_t start = platform_now_ms();
        script(n);
        frame(arg);
        /* The live run (frames_per_second above 0) goes at about 200 frames a
         * second, so the world's own thread has time to work between them. */
        while (frames_per_second > 0 && platform_now_ms() - start < 5u) {
        }
    }
}

/* Runs the program with these options (one string, spaces between) and this
 * script to its end. */
static void run(const char *options, void (*what)(long n))
{
    static char text[256];
    static char name[] = "veredas-window";
    char *argv[32] = {name};
    int argc = 1;
    snprintf(text, sizeof(text), "%s", options);
    for (char *w = strtok(text, " "); w != NULL && argc < 31; w = strtok(NULL, " ")) {
        argv[argc++] = w;
    }
    queued = taken = 0;
    stopped = false;
    script = what;
    CHECK(veredas_window_main(argc, argv) == EXIT_FINE);
    /* The App is static, zeros only when a program starts: again here, for
     * the next run in this same program. */
    memset(app, 0, sizeof(*app));
}

/* ---- What the scripts note ------------------------------------------- */

static uint64_t seed0, sum0, tick0;

static uint64_t sum_now(void) { return sim_checksum(&app->sim); }

/* The middle of the topmost button on screen that presses k. */
static bool find(int k, int *x, int *y)
{
    for (int i = app->ui.n_shown - 1; i >= 0; i--) {
        const UiHit *h = &app->ui.shown[i];
        if (h->key == k) {
            *x = h->x + h->w / 2;
            *y = h->y + h->h / 2;
            return true;
        }
    }
    return false;
}

static void press(int k)
{
    int x = 0, y = 0;
    bool found = find(k, &x, &y);
    CHECK(found);
    if (found) {
        click_at(x, y);
    }
}

#define WORLD "--seed 3 --size 64x32 --speed 30 --window 480x270 "

/* ---- r then Esc ------------------------------------------------------- */

static void remember(long n)
{
    if (n == 55) {
        sum0 = sum_now();
        tick0 = app->sim.tick;
    }
}

/* Asked for five frames: the world stands still, then goes on as if nothing
 * had been asked. */
static void keeps(long n)
{
    static uint64_t held_sum, held_tick;
    if (n == 20) {
        key('r');
    }
    if (n == 21) {
        CHECK(app->asking && app->ask_shown);
        CHECK(time_held(app) && !app->paused);
        held_sum = sum_now();
        held_tick = app->sim.tick;
        /* None of these is an answer. */
        key(' ');
        key('+');
        key('n');
        key('l');
    }
    if (n == 25) {
        CHECK(app->asking);
        CHECK(app->sim.tick == held_tick && sum_now() == held_sum);
        key(KEY_ESCAPE);
    }
    if (n == 26) {
        CHECK(!app->asking && !app->paused && !app->page.open);
        CHECK(APP_SPEEDS[app->speed] == 30);
    }
    if (n == 60) {
        CHECK(app->sim.seed == 3 && app->sim.tick == tick0);
        CHECK(sum_now() == sum0);
    }
}

/* Paused before, paused after. */
static void keeps_paused(long n)
{
    if (n == 2) {
        sum0 = sum_now();
        key('r');
    }
    if (n == 4) {
        key(KEY_ESCAPE);
    }
    if (n == 8) {
        CHECK(!app->asking && app->paused && sum_now() == sum0);
    }
}

/* ---- r then Enter, r twice -------------------------------------------- */

static void starts(long n)
{
    if (n == 20) {
        key('r');
    }
    if (n == 22) {
        CHECK(app->sim.seed == 3);
        key('\r');
    }
    if (n == 23) {
        CHECK(!app->asking && app->sim.seed != 3 && app->sim.tick <= 1);
    }
    if (n == 30) {
        CHECK(app->sim.tick > 1); /* and it runs */
    }
}

static void twice(long n)
{
    if (n == 20) { /* a doubled key: both in one frame */
        key('r');
        key('r');
        tick0 = app->sim.tick;
    }
    if (n > 20 && n < 30) { /* a held one: over and over */
        CHECK(app->asking);
        key('r');
    }
    if (n == 30) {
        CHECK(app->asking && app->sim.seed == 3 && app->sim.tick == tick0);
        key(KEY_ESCAPE);
        /* Asked and answered before a frame could show the question. */
        key('r');
        key('\r');
        click_at(100, 100);
    }
    if (n == 31) {
        CHECK(app->asking && app->sim.seed == 3);
    }
}

/* ---- After a world has died out --------------------------------------- */

static int dead_key;

static void died(long n)
{
    static bool pressed;
    pressed = n == 0 ? false : pressed;
    if (!pressed && sim_is_over(&app->sim)) {
        pressed = true;
        seed0 = app->sim.seed;
        key(dead_key);
        tick0 = (uint64_t)n;
        return;
    }
    if (pressed && (uint64_t)n == tick0 + 1) {
        CHECK(!app->asking && app->sim.seed != seed0 && !sim_is_over(&app->sim));
        app->running = false;
    }
    CHECK(n < 4000);
}

/* ---- The World menu's row, and the mouse ------------------------------ */

static void menu_row(long n)
{
    static uint32_t followed;
    static float cx, cy;
    static int row_x, row_y;
    switch (n) {
    case 10: key('l'); key('j'); key(KEY_ESCAPE); break; /* follow someone */
    case 12:
        CHECK(app->inspect.following);
        followed = app->inspect.id;
        press(UI_KEY_WORLD_MENU);
        break;
    case 13:
        CHECK(find('r', &row_x, &row_y));
        click_at(row_x, row_y);
        click_at(row_x, row_y); /* a double click asks too */
        break;
    case 14:
        CHECK(app->asking && !app->world_menu_open && app->sim.seed == 3);
        /* A third click in the same place never starts a world. */
        CHECK(ui_key_at(&app->ui, row_x, row_y) != '\r');
        sum0 = sum_now();
        cx = app->camera.cx;
        cy = app->camera.cy;
        /* On the box beside its buttons: no answer. The wheel: no zoom. */
        click_at(app->ui.shown[1].x + 2, app->ui.shown[1].y + 2);
        push((Event){.kind = EV_WHEEL, .x = 5, .y = 60, .delta = 1});
        break;
    case 16:
        CHECK(app->asking && app->sim.seed == 3 && sum_now() == sum0);
        CHECK(app->camera.zoom == CAMERA_NORMAL && app->camera.cx == cx &&
              app->camera.cy == cy);
        /* The map, and below the bar: each only keeps the world. */
        click_at(5, 60);
        break;
    case 17:
        CHECK(!app->asking && app->inspect.following && app->inspect.id == followed);
        key('r');
        break;
    case 18: {
        int x = 0, y = 0;
        CHECK(!find(' ', &x, &y)); /* the bar's pause is behind it */
        click_at(8, 260);          /* where it is drawn */
        break;
    }
    case 19:
        CHECK(!app->asking && !app->paused && app->sim.seed == 3);
        CHECK(app->inspect.following);
        key('r');
        break;
    case 20: press(KEY_ESCAPE); break;
    case 21:
        CHECK(!app->asking && app->inspect.following && app->sim.seed == 3);
        key('r');
        break;
    case 22: press('\r'); break;
    case 23: CHECK(!app->asking && app->sim.seed != 3); break;
    default: break;
    }
}

/* ---- Saving first ----------------------------------------------------- */

#define SAVE_FILE "wtest_ask.save"

static void saves(long n)
{
    if (n == 10) {
        remove(SAVE_FILE);
        key('r');
    }
    if (n == 11) {
        press('s');
    }
    if (n == 12) {
        CHECK(app->asking && app->sim.seed == 3);
        CHECK(strstr(app->ask_line, "Saved") != NULL);
        FILE *f = fopen(SAVE_FILE, "rb");
        CHECK(f != NULL);
        if (f != NULL) {
            fclose(f);
        }
        key(KEY_ESCAPE);
    }
}

/* ---- The open window, its world on a thread of its own ---------------- */

static void live(long n)
{
    static long asked;
    static uint64_t held;
    asked = n == 0 ? 0 : asked;
    uint64_t shown = screen_world(app)->tick;
    if (asked == 0 && shown > 30) {
        key('r');
        asked = n;
    }
    if (asked > 0 && n == asked + 1) {
        CHECK(app->asking);
        held = shown;
    }
    if (asked > 0 && n > asked + 1 && n <= asked + 60) {
        CHECK(shown == held);
    }
    if (asked > 0 && n == asked + 60) {
        key(KEY_ESCAPE);
    }
    if (asked > 0 && n > asked + 60 && shown > held + 10) {
        CHECK(!app->paused && APP_SPEEDS[app->speed] == 120);
        app->running = false;
    }
    if (n >= 6000) { /* 30 s: something is stuck */
        CHECK(false);
        app->running = false;
    }
}

/* ---- The box in windows of every size --------------------------------- */

static void test_sizes(void)
{
    static Ui u;
    ui_init(&u);
    int sizes[][2] = {{1920, 1080}, {1280, 720}, {480, 270}, {320, 200},
                      {SCENE_MIN_W, SCENE_MIN_H}};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        for (int save = 0; save < 2; save++) {
            Canvas c;
            CHECK(canvas_init(&c, sizes[i][0], sizes[i][1]));
            AskBox box = {"Start a new world? This one ends.",
                          "Any time you have not saved is lost.", save == 1};
            ui_begin(&u);
            while (ui_add_hit(&u, 0, 0, 4, 4, 'k')) { /* a full list behind it */
            }
            ask_draw(&u, &c, &box);
            ui_end(&u);
            CHECK(u.shown[0].key == UI_KEY_ASK_KEEP && u.shown[1].key == UI_KEY_BLOCK);
            CHECK(ui_key_at(&u, 0, 0) == UI_KEY_ASK_KEEP);
            UiHit b = u.shown[1];
            CHECK(b.x >= 0 && b.y >= 0 && b.x + b.w <= c.w && b.y + b.h <= c.h);
            bool start = false, keep = false, first = false;
            for (int k = 2; k < u.n_shown; k++) {
                UiHit h = u.shown[k];
                start = start || h.key == '\r';
                keep = keep || h.key == KEY_ESCAPE;
                first = first || h.key == 's';
                CHECK(h.x > b.x && h.y > b.y && h.x + h.w < b.x + b.w &&
                      h.y + h.h < b.y + b.h);
                for (int j = 2; j < k; j++) {
                    UiHit o = u.shown[j];
                    CHECK(h.x >= o.x + o.w || o.x >= h.x + h.w || h.y >= o.y + o.h ||
                          o.y >= h.y + h.h);
                }
            }
            CHECK(start && keep);
            CHECK(first == (save == 1) || c.h == SCENE_MIN_H);
            /* At 480x270 the whole question can be read, in one row. */
            if (c.w >= 480) {
                CHECK(b.w >= text_width(box.title) + 16 &&
                      b.w >= text_width(box.line) + 16);
                CHECK(u.shown[2].y == u.shown[u.n_shown - 1].y);
            }
            canvas_free(&c);
        }
    }
}

int main(void)
{
    test_sizes();
    run(WORLD "--frames 56", remember);
    run(WORLD "--frames 61", keeps);
    run(WORLD "--frames 10 --paused", keeps_paused);
    run(WORLD "--frames 32", starts);
    run(WORLD "--frames 33", twice);
    dead_key = 'r';
    run("--seed 6 --size 40x20 --speed 120 --window 160x96 --frames 5000", died);
    dead_key = 'n';
    run("--seed 6 --size 40x20 --speed 120 --window 160x96 --frames 5000", died);
    run(WORLD "--frames 25", menu_row);
    run(WORLD "--frames 15 --save " SAVE_FILE, saves);
    remove(SAVE_FILE);
    remove(SAVE_FILE ".view");
    run("--seed 3 --size 64x32 --speed 120 --window 480x270 --ancestors 0", live);
    TEST_SUMMARY();
}
