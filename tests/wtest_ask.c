/*
 * The question before a world ends (ask.h), for r, n, q, the window's X, d and
 * o, tried on the real window program: this file takes in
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

#include <sys/stat.h> /* stat */
#ifdef _WIN32
#include <direct.h> /* _rmdir, _getcwd */
#define remove_folder _rmdir
#define getcwd _getcwd
#else
#include <unistd.h> /* getcwd, rmdir */
#define remove_folder rmdir
#endif

#include "save.h"
#include "test.h"

/* ---- The stand-in platform: events from a list, no window. ----------- */

#define MAX_EVENTS 32
static Event queue[MAX_EVENTS];
static int queued, taken;
static bool stopped;
static App *app; /* the program's own App, while it runs */
/* What the test does before each frame: n counts them from 0. */
static void (*script)(long n);

/* The frame the last run ended in, and its world's checksum on leaving. */
static long last_frame;
static uint64_t last_sum;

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
/* What o finds; NULL for an empty clipboard. */
static const char *clipboard;
char *platform_clipboard_get(void)
{
    char *copy = clipboard != NULL ? malloc(strlen(clipboard) + 1) : NULL;
    return copy != NULL ? strcpy(copy, clipboard) : NULL;
}
char *platform_page_address(void) { return NULL; }
void platform_page_note(const char *text) { (void)text; }

void platform_run(void (*frame)(void *), void *arg, int frames_per_second)
{
    app = arg;
    for (long n = 0; !stopped; n++) {
        uint64_t start = platform_now_ms();
        script(n);
        frame(arg);
        last_frame = n;
        if (!app->running) {
            claim_world(app);
            last_sum = sim_checksum(&app->sim);
        }
        /* The live run (frames_per_second above 0) goes at about 200 frames a
         * second, so the world's own thread has time to work between them. */
        while (frames_per_second > 0 && platform_now_ms() - start < 5u) {
        }
    }
}

/* Runs the program with these options (one string, spaces between) and this
 * script to its end, which must give this exit code. */
static void run_to(const char *options, void (*what)(long n), int exit_code)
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
    CHECK(veredas_window_main(argc, argv) == exit_code);
    /* The App is static, zeros only when a program starts: again here, for
     * the next run in this same program. */
    memset(app, 0, sizeof(*app));
}

static void run(const char *options, void (*what)(long n))
{
    run_to(options, what, EXIT_FINE);
}

/* ---- What the scripts note ------------------------------------------- */

static uint64_t seed0, sum0, tick0, held_sum;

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
    static uint64_t held_tick;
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
                          "Any time you have not saved is lost.",
                          "start (Enter)", "start a new world (Enter)",
                          "save, then start (s)", save == 1};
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

/* ---- r, n, q, d and o: the same question -------------------------------- */

#define SAVE_FILE "wtest_ask.save"

#define DATA "wtest-ask-data"
#ifdef _WIN32
#define SAVES DATA "\\veredas\\saves\\"
#else
#define SAVES DATA "/veredas/saves/"
#endif
#define OLD_SAVE SAVES "world-2020-01-01-000000.save"

/* Points the saves folder at name in the working folder: never the
 * player's own. */
static void saves_in(const char *name)
{
    char here[2048], data[2200];
    CHECK(getcwd(here, sizeof(here)) != NULL);
    snprintf(data, sizeof(data), "%s/%s", here, name);
#ifdef _WIN32
    _putenv_s("APPDATA", data);
#else
    setenv("XDG_DATA_HOME", data, 1);
#endif
}

/* The newest save's checksum; 0 when there is none. */
static uint64_t newest_sum(void)
{
    static Sim back;
    char line[512];
    if (!app_load_now(&back, NULL, line, sizeof(line))) {
        return 0;
    }
    uint64_t sum = sim_checksum(&back);
    sim_free(&back);
    return sum;
}

/* Removes every save but the old one, which stays in place. */
static void only_old_save(void)
{
    AppSavePath path;
    static Sim back;
    char line[512];
    while (app_load_now_resolved(&back, NULL, line, sizeof(line), &path)) {
        sim_free(&back);
        if (strstr(path.path, "world-2020") != NULL) {
            return;
        }
        char view[sizeof(path.path) + 8];
        snprintf(view, sizeof(view), "%s.view", path.path);
        remove(path.path);
        remove(view);
    }
}

static uint64_t old_sum, code_sum, code_tick;
static char *code_text;

/* A world saved long ago, and the code of another. */
static void make_worlds(void)
{
    static Sim s;
    Settings set = settings_default();
    char line[512];
    AppSavePath path;
    saves_in(DATA);
    CHECK(app_save_path(NULL, &path, line, sizeof(line))); /* makes the folder */
    CHECK(sim_init(&s, &set, 5, 64, 32));
    for (int i = 0; i < 10; i++) {
        sim_step(&s);
    }
    old_sum = sim_checksum(&s);
    CHECK(save_write(&s, OLD_SAVE, line, sizeof(line)));
    CHECK(newest_sum() == old_sum);
    sim_free(&s);
    CHECK(sim_init(&s, &set, 9, 48, 32));
    for (int i = 0; i < 15; i++) {
        sim_step(&s);
    }
    code_sum = sim_checksum(&s);
    code_tick = s.tick;
    CHECK(worldcode_write(&s, &code_text));
    sim_free(&s);
}

/* Which question a script below opens, and how. */
static int ask_with;   /* 'r', 'n', 'q', 'd' or 'o' */
static bool with_menu; /* by the World menu's row, else by the key */
static bool with_mouse; /* answered on its buttons, else by keys */

static AskFor expected(void)
{
    switch (ask_with) {
    case 'q': return ASK_QUIT;
    case 'd': return ASK_CONTINUE;
    case 'o': return ASK_CODE;
    default: return ASK_NEW_WORLD;
    }
}

/* Opens the question in frame at; the menu is opened the frame before. */
static void ask_at(long n, long at)
{
    if (with_menu && n == at - 1) {
        press(UI_KEY_WORLD_MENU);
    }
    if (n == at) {
        if (with_menu) {
            press(ask_with);
        } else {
            key(ask_with);
        }
    }
}

static void answer(int k)
{
    if (with_mouse) {
        press(k);
    } else {
        key(k);
    }
}

/* The question on screen is the right one, and all of it can be read: inside
 * the window, no word cut, its buttons in one row. */
static void check_question(void)
{
    CHECK(app->asking && app->ask_shown && app->ask_for == expected());
    CHECK(!app->world_menu_open && time_held(app));
    UiHit b = app->ui.shown[1];
    CHECK(b.key == UI_KEY_BLOCK);
    CHECK(b.x >= 0 && b.y >= 0 && b.x + b.w <= app->canvas.w &&
          b.y + b.h <= app->canvas.h);
    const char *title = ASK_WORDS[app->ask_for].ends[app->branches.split ? 1 : 0];
    CHECK(b.w >= text_width(title) + 16 && b.w >= text_width(app->ask_line) + 16);
    int row = app->ui.shown[2].y, n = 0;
    for (int i = 2; i < app->ui.n_shown; i++) {
        CHECK(app->ui.shown[i].y == row);
        CHECK(app->ui.shown[i].x + app->ui.shown[i].w <= b.x + b.w);
        n++;
    }
    CHECK(n == (app->ask_can_save ? 3 : 2));
}

/* Five frames of asking, then no: the same world as with nothing asked. */
static void no_keeps(long n)
{
    ask_at(n, 20);
    if (n == 21) {
        check_question();
        CHECK(app->ask_can_save);
        CHECK(strcmp(app->ask_line, "Any time you have not saved is lost.") == 0);
        held_sum = sum_now();
        key(ask_with); /* the same key again is no answer */
        key(' ');
        key('n');
    }
    if (n == 25) {
        check_question();
        CHECK(sum_now() == held_sum);
        if (with_mouse) {
            click_at(5, 60); /* outside the box */
        } else {
            key(KEY_ESCAPE);
        }
    }
    if (n == 26) {
        CHECK(!app->asking && !app->paused && !app->next.ready && app->running);
    }
    if (n == 60) {
        CHECK(app->sim.seed == 3 && app->sim.tick == tick0 && sum_now() == sum0);
    }
}

/* What going on did: the program left, or the world opened is the one meant. */
static void check_went_on(long n)
{
    if (ask_with == 'q') {
        CHECK(false); /* the run had to end before */
        return;
    }
    CHECK(n > 0 && !app->asking && !app->next.ready);
    if (expected() == ASK_NEW_WORLD) {
        /* Neither seed the runs below start from. */
        CHECK(app->sim.seed != 3 && app->sim.seed != 8 && !sim_is_over(&app->sim));
        return;
    }
    CHECK(sum_now() == (ask_with == 'd' ? old_sum : code_sum));
    CHECK(ask_with == 'd' || app->sim.tick == code_tick);
}

static void yes_goes_on(long n)
{
    ask_at(n, 20);
    if (n == 20 && !with_menu) {
        key('\r'); /* before the question was seen: no answer */
        key('s');
    }
    if (n == 21) {
        check_question();
        key(' '); /* no answer either */
        app->paused = true; /* so the world opened can be told by its sum */
        answer('\r');
    }
    if (n == 22) {
        check_went_on(n);
    }
}

/* Saved first: the world on screen is in a new file, then it goes on, and d
 * opens the save that was the latest before that file. */
static void saves_and_goes_on(long n)
{
    ask_at(n, 20);
    if (n == 21) {
        check_question();
        held_sum = sum_now();
        app->paused = true;
        answer('s');
    }
    if (n == 22) {
        check_went_on(n);
    }
}

/* r with --save: the box warns from the start that the file will be written
 * again on quitting; s saves this world there and starts the new one. */
static void new_over_file(long n)
{
    ask_at(n, 20);
    if (n == 21) {
        check_question();
        CHECK(app->ask_can_save);
        CHECK(strcmp(app->ask_line,
                     "Quitting later saves the new world over this one.") == 0);
        held_sum = sum_now();
        answer('s');
    }
    if (n == 22) {
        check_went_on(n);
        static Sim back;
        char line[512];
        bool read = save_read(&back, SAVE_FILE, line, sizeof(line));
        CHECK(read);
        if (read) {
            CHECK(sim_checksum(&back) == held_sum);
            sim_free(&back);
        }
    }
}

/* n where the branch shown has died out and the other lives: s saves the one
 * shown and goes on at once too. */
static void n_saves(long n)
{
    switch (n) {
    case 2: key(KEY_ESCAPE); break; /* the setup screen */
    case 4: key('x'); break;
    case 6:
        app->sim.pool.count = 0;
        world_changed(app, true);
        key('n');
        break;
    case 7:
        check_question();
        CHECK(app->ask_can_save);
        key('s');
        break;
    case 8:
        check_went_on(n);
        CHECK(!app->branches.split);
        break;
    default: break;
    }
}

/* Saving fails: said in the box, and the world stays. */
static void save_fails(long n)
{
    ask_at(n, 20);
    if (n == 21) {
        held_sum = sum_now();
        saves_in("wtest-ask-file"); /* a file, where a folder cannot be made */
        answer('s');
    }
    if (n == 23) {
        CHECK(app->asking && app->running && app->sim.seed == 3);
        CHECK(sum_now() == held_sum);
        CHECK(strstr(app->ask_line, "Could not save: ") != NULL);
        CHECK(text_width(app->ask_line) + 16 <= app->ui.shown[1].w);
        key(KEY_ESCAPE);
    }
    if (n == 24) {
        CHECK(!app->asking && app->sim.seed == 3);
    }
}

/* No question: what was asked for happens in the same frame. */
static long at_frame;
static void at_once(long n)
{
    if (n == at_frame) {
        key(ask_with);
    }
    if (n == at_frame + 1) {
        check_went_on(n);
        app->running = false;
    }
}

/* The same once the world has died out (seed 8 on a tiny map does soon). */
static void at_once_dead(long n)
{
    static long pressed;
    pressed = n == 0 ? 0 : pressed;
    if (pressed == 0 && sim_is_over(&app->sim)) {
        pressed = n;
        app->paused = true;
        key(ask_with);
    } else if (pressed > 0) {
        check_went_on(n);
        app->running = false;
    }
    CHECK(n < 4900);
}

/* Nothing to open: today's message, no question. */
static void nothing_to_open(long n)
{
    if (n == 20) {
        key(ask_with);
    }
    if (n == 21) {
        CHECK(!app->asking && !app->next.ready && app->sim.seed == 3);
        CHECK(app->notice_frames > 0);
        CHECK(ask_with == 'd' ? strstr(app->notice, "no saves yet") != NULL
              : clipboard == NULL
                  ? strcmp(app->notice, "copy a world code first, then o") == 0
                  : app->notice[0] != '\0');
    }
}

/* d with --save: the file to open is the file s writes, so s is not offered
 * and does nothing. */
static void same_file(long n)
{
    ask_at(n, 20);
    if (n == 21) {
        check_question();
        CHECK(!app->ask_can_save && strstr(app->ask_line, "replace") != NULL);
        int x, y;
        CHECK(!find('s', &x, &y));
        key('s');
    }
    if (n == 23) {
        check_question();
        CHECK(app->sim.seed == 3);
        key('\r');
    }
    if (n == 24) {
        CHECK(app->sim.seed == 5 && sum_now() == old_sum);
        app->running = false;
    }
}

/* q with a --save file that cannot be written: asked, with the reason. */
static void save_file_fails(long n)
{
    if (n == 10) {
        key('q');
    }
    if (n == 12) {
        check_question();
        CHECK(strstr(app->ask_line, "Could not save: ") != NULL && app->running);
        key('s'); /* tries again */
    }
    if (n == 13) {
        CHECK(app->asking && app->running);
        key(KEY_ESCAPE);
        key('q'); /* and is asked again */
    }
    if (n == 14) {
        check_question();
        key('\r');
    }
}

/* q in another question asks about quitting instead. */
static void q_in_another(long n)
{
    if (n == 10) {
        key('d');
    }
    if (n == 11) {
        CHECK(app->asking && app->ask_for == ASK_CONTINUE && app->next.ready);
        key('q');
    }
    if (n == 12) {
        check_question();
        CHECK(!app->next.ready);
        key('\r');
    }
}

/* The run ends with the question open: nothing waits for an answer. */
static void open_at_the_end(long n)
{
    ask_at(n, 8);
    if (n == 9) {
        check_question();
    }
}

/* q during a skip: the skip waits too, and goes on after. */
static void in_a_skip(long n)
{
    static uint64_t tick;
    switch (n) {
    case 2: key(KEY_ESCAPE); break; /* the setup screen */
    case 4: key('k'); break;
    case 5: key('3'); break;
    case 7:
        CHECK(sandbox_skipping(&app->sandbox));
        key('q');
        break;
    case 8:
        check_question();
        tick = app->sim.tick;
        break;
    case 12:
        CHECK(app->sim.tick == tick && sandbox_skipping(&app->sandbox));
        key(KEY_ESCAPE);
        break;
    case 15: CHECK(app->sim.tick > tick); break;
    default: break;
    }
}

/* Split in two. With --save only the branch shown is saved, so q asks; and
 * when the one shown has died but the other lives, every key asks. */
static bool shown_dies;
static void split(long n)
{
    switch (n) {
    case 2: key(KEY_ESCAPE); break;
    case 4: key('x'); break;
    case 6:
        CHECK(app->branches.split);
        if (shown_dies) {
            app->sim.pool.count = 0;
            world_changed(app, true);
        }
        key(ask_with);
        break;
    case 7:
        CHECK(app->asking && app->sim.seed == 3);
        check_question();
        CHECK(!shown_dies || strstr(app->ask_line, "still lives") != NULL);
        key(KEY_ESCAPE);
        break;
    case 8: CHECK(!app->asking && app->branches.split && app->sim.seed == 3); break;
    default: break;
    }
}

/* ---- Closing the window, in a live one ---------------------------------- */

static void close_window(void) { platform_post_quit(); }

/* The live runs: waits for the world to run, then counts frames from 1. */
static long live_frame(long n)
{
    static long from;
    from = n == 0 ? 0 : from;
    if (n >= 6000) { /* 30 s: something is stuck */
        CHECK(false);
        app->running = false;
    }
    if (from == 0 && !app->prelude.active && screen_world(app)->tick > 30) {
        from = n;
    }
    return from == 0 ? 0 : n - from + 1;
}

static bool closed_twice;
static void x_asks(long n)
{
    static uint64_t held;
    long at = live_frame(n);
    ask_with = 'q';
    if (at == 1) {
        close_window();
    }
    if (at == 2) {
        check_question();
        held = screen_world(app)->tick;
    }
    if (at > 2 && at <= 40) {
        CHECK(app->asking && screen_world(app)->tick == held);
    }
    if (at == 40) {
        key(KEY_ESCAPE);
    }
    if (at > 40 && at < 5000 && screen_world(app)->tick > held + 10) {
        CHECK(!app->asking);
        close_window(); /* asks again; the next one, unanswered, closes */
        close_window();
        closed_twice = true;
    }
}

static void x_save_first(long n)
{
    long at = live_frame(n);
    if (at == 1) {
        close_window();
    }
    if (at == 2) {
        check_question();
        press('s');
    }
    CHECK(at < 4);
}

/* In r's question the X asks about quitting; once more closes. A q's question
 * is closed by one X. */
static void x_in_another(long n)
{
    long at = live_frame(n);
    if (at == 1) {
        key('r');
    }
    if (at == 2) {
        CHECK(app->asking && app->ask_for == ASK_NEW_WORLD);
        close_window();
    }
    if (at == 3) {
        check_question();
        close_window();
    }
    CHECK(at < 5);
}

static void q_then_x(long n)
{
    long at = live_frame(n);
    if (at == 1) {
        key('q');
    }
    if (at == 2) {
        check_question();
        close_window();
    }
    CHECK(at < 4);
}

static void x_once(long n)
{
    if (live_frame(n) == 1) {
        close_window();
    }
    CHECK(live_frame(n) < 3);
}

/* On the ancestors' screen. */
static bool by_window;
static void ancestors(long n)
{
    if (n == 3) {
        CHECK(app->prelude.active);
        if (by_window) {
            close_window();
        } else {
            key(ask_with);
        }
    }
    if (n == 4) {
        CHECK(ask_with == 'd' && !app->asking && !app->prelude.active);
        CHECK(app->sim.seed == 5);
        app->running = false;
    }
}

static bool there(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0;
}

static void test_quit_continue_code(void)
{
    static const int KEYS[] = {'q', 'd', 'o', 'r'};
    make_worlds();
    clipboard = code_text;
    run(WORLD "--frames 56", remember);
    uint64_t plain = sum0;
    for (int i = 0; i < 4; i++) {
        ask_with = KEYS[i];
        for (int way = 0; way < 2; way++) {
            with_menu = with_mouse = way == 1;
            sum0 = plain;
            run(WORLD "--frames 61", no_keeps);
            CHECK(newest_sum() == old_sum); /* and nothing was written */

            run(WORLD "--frames 30", yes_goes_on);
            CHECK(ask_with != 'q' || last_frame == 21);
            CHECK(newest_sum() == old_sum);

            run(WORLD "--frames 23", saves_and_goes_on);
            CHECK(ask_with != 'q' || last_frame == 21);
            CHECK(newest_sum() == held_sum && held_sum != old_sum);
            only_old_save();
        }
        with_menu = with_mouse = false;
        FILE *f = fopen("wtest-ask-file", "wb");
        CHECK(f != NULL && fclose(f) == 0);
        run(WORLD "--frames 26", save_fails);
        saves_in(DATA);
        remove("wtest-ask-file");
        run(WORLD "--frames 10", open_at_the_end);
        CHECK(last_frame == 10 && newest_sum() == old_sum);
        run("--seed 8 --size 20x10 --speed 120 --window 160x96 --frames 5000",
            at_once_dead);
    }
    ask_with = 'q';
    run(WORLD "--frames 30", q_in_another);
    CHECK(last_frame == 12);
    run(WORLD "--sandbox --frames 16", in_a_skip);

    /* With --save, q saves and leaves unasked. */
    at_frame = 20;
    run(WORLD "--frames 30 --save " SAVE_FILE, at_once);
    CHECK(last_frame == 20 && there(SAVE_FILE));
    run_to(WORLD "--frames 30 --save wtest-no-folder/a.save", save_file_fails,
           EXIT_FAILED);
    CHECK(last_frame == 14);

    /* d with --save: its own file, here a copy of the old save. */
    static Sim s;
    char line[512];
    CHECK(save_read(&s, OLD_SAVE, line, sizeof(line)));
    CHECK(save_write(&s, SAVE_FILE, line, sizeof(line)));
    sim_free(&s);
    remove(SAVE_FILE ".view");
    ask_with = 'd';
    run(WORLD "--paused --frames 30 --save " SAVE_FILE, same_file);
    remove(SAVE_FILE);
    remove(SAVE_FILE ".view");

    /* r with --save, and n's s on a split world. */
    ask_with = 'r';
    for (int way = 0; way < 2; way++) {
        with_menu = with_mouse = way == 1;
        run(WORLD "--frames 24 --save " SAVE_FILE, new_over_file);
        remove(SAVE_FILE);
        remove(SAVE_FILE ".view");
    }
    with_menu = with_mouse = false;
    ask_with = 'n';
    CHECK(newest_sum() == old_sum);
    run(WORLD "--sandbox --frames 10", n_saves);
    CHECK(newest_sum() != old_sum);
    only_old_save();
    ask_with = 'd';

    /* Nothing to open. */
    run(WORLD "--frames 23 --save wtest-none.save", nothing_to_open);
    remove("wtest-none.save");
    remove("wtest-none.save.view");
    ask_with = 'o';
    clipboard = NULL;
    run(WORLD "--frames 23", nothing_to_open);
    clipboard = "not a code";
    run(WORLD "--frames 23", nothing_to_open);
    clipboard = code_text;

    /* Split. */
    static const int SPLIT_KEYS[] = {'q', 'd', 'o', 'n', 'r'};
    for (int i = 0; i < 5; i++) {
        ask_with = SPLIT_KEYS[i];
        shown_dies = ask_with == 'n';
        run(WORLD "--sandbox --frames 10", split);
        if (ask_with != 'n') {
            shown_dies = true;
            run(WORLD "--sandbox --frames 10", split);
        }
    }
    ask_with = 'q';
    shown_dies = false;
    run(WORLD "--sandbox --frames 10 --save " SAVE_FILE, split);
    ask_with = 'o'; /* --save's own line about the code's world */
    run(WORLD "--sandbox --frames 10 --save " SAVE_FILE, split);
    remove(SAVE_FILE);
    remove(SAVE_FILE ".view");

#define LIVE "--seed 3 --size 64x32 --speed 120 --window 480x270 --ancestors 0"
    ask_with = 'q';
    closed_twice = false;
    run(LIVE, x_asks);
    CHECK(closed_twice && newest_sum() == old_sum);
    run(LIVE, x_save_first);
    CHECK(newest_sum() == last_sum && last_sum != old_sum);
    only_old_save();
    run(LIVE, x_in_another);
    run(LIVE, q_then_x);
    run(LIVE " --save " SAVE_FILE, x_once);
    CHECK(there(SAVE_FILE));
    remove(SAVE_FILE);
    remove(SAVE_FILE ".view");
#define ANCESTORS "--seed 3 --size 64x32 --window 480x270 --ancestors 200"
    by_window = true;
    run(ANCESTORS, ancestors);
    CHECK(last_frame == 3);
    by_window = false;
    run(ANCESTORS, ancestors);
    CHECK(last_frame == 3);
    ask_with = 'd';
    run(ANCESTORS, ancestors);

    free(code_text);
    remove(OLD_SAVE);
#ifdef _WIN32
    remove_folder(DATA "\\veredas\\saves");
    remove_folder(DATA "\\veredas");
#else
    remove_folder(DATA "/veredas/saves");
    remove_folder(DATA "/veredas");
#endif
    CHECK(remove_folder(DATA) == 0); /* nothing left behind */
}

/* ---- F3, the frames-a-second counter ---------------------------------- */

/* --fps starts with it on; F3 switches it off and on again and does nothing
 * else: the world is the same as a run without it. */
static void fps_from_start(long n)
{
    if (n == 1) {
        CHECK(app->fps_on);
        key(KEY_F3);
    }
    if (n == 2) {
        CHECK(!app->fps_on);
        key(KEY_F3);
    }
    if (n == 3) {
        CHECK(app->fps_on);
    }
}

/* With r's question open F3 is no answer: the box stays, the world held. */
static void fps_in_question(long n)
{
    if (n == 20) {
        CHECK(!app->fps_on);
        key('r');
    }
    if (n == 21) {
        CHECK(app->asking && app->ask_shown);
        held_sum = sum_now();
        key(KEY_F3);
    }
    if (n == 22) {
        CHECK(app->fps_on && app->asking && app->ask_shown && time_held(app));
        CHECK(sum_now() == held_sum);
        key(KEY_ESCAPE);
    }
    if (n == 23) {
        CHECK(!app->asking && app->fps_on);
    }
}

/* On the ancestors' screen F3 shows the counter and the ancestors go on
 * evolving: it does not end the prelude. */
static void fps_on_ancestors(long n)
{
    if (n == 3) {
        CHECK(app->prelude.active && !app->fps_on);
        key(KEY_F3);
    }
    if (n == 4) {
        CHECK(app->prelude.active && app->fps_on && !app->asking);
        key(KEY_F3);
    }
    if (n == 5) {
        CHECK(app->prelude.active && !app->fps_on && !app->asking);
        app->running = false;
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
    run("--seed 3 --size 64x32 --speed 120 --window 480x270 --ancestors 0", live);
    test_quit_continue_code();
    run(WORLD "--frames 5 --fps", fps_from_start);
    uint64_t with_f3 = last_sum;
    run(WORLD "--frames 5", remember);
    CHECK(last_sum == with_f3);
    run(WORLD "--frames 30", fps_in_question);
    run("--seed 3 --size 64x32 --window 480x270 --ancestors 200", fps_on_ancestors);
    CHECK(last_frame == 5);
    TEST_SUMMARY();
}
