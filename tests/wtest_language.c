/*
 * The language box in the real window program (window_rig.h): opened from the
 * World menu, and closed by its x, Esc, Enter and a click on a language; what a
 * choice changes at once, what is kept of it, and that it changes nothing in
 * the world, its saves or its codes.
 */
#include "window_rig.h"

#include "save.h" /* save_to_memory */

#define WORLD "--seed 3 --size 64x32 --speed 5 --zoom close --window 640x400 --frames 60 "

static bool shows(int k)
{
    for (int i = 0; i < app->ui.n_shown; i++) {
        if (app->ui.shown[i].key == k) {
            return true;
        }
    }
    return false;
}

static void click_on(int k)
{
    for (int i = app->ui.n_shown - 1; i >= 0; i--) {
        const UiHit *h = &app->ui.shown[i];
        if (h->key == k) {
            push((Event){.kind = EV_DOWN, .x = h->x + 2, .y = h->y + 2});
            push((Event){.kind = EV_UP, .x = h->x + 2, .y = h->y + 2});
            return;
        }
    }
    CHECK(!"no such button");
}

static void nothing(long n)
{
    (void)n;
}

/* Opens the box with the mouse: the World menu, two frames on its row. */
static void open_box(long n, long from)
{
    if (n == from) {
        CHECK(!app->language_open && !shows(UI_KEY_LANGUAGE_CLOSE));
        click_on(UI_KEY_WORLD_MENU);
    }
    if (n == from + 2) {
        click_on(UI_KEY_LANGUAGE);
    }
    if (n == from + 4) {
        CHECK(app->language_open && !app->world_menu_open);
        CHECK(shows(UI_KEY_LANGUAGE_CLOSE) && shows(UI_KEY_LANGUAGE_FIRST));
    }
}

static void used(long n)
{
    static float x, y;
    open_box(n, 10);
    if (n == 14) {
        x = app->camera.cx;
        y = app->camera.cy;
        key(KEY_DOWN); /* the box's, not the map's */
        key(KEY_UP);
    }
    if (n == 16) {
        CHECK(app->language_open && app->camera.cx == x && app->camera.cy == y);
        CHECK(app->language_row == LANGUAGE_ENGLISH);
        key(KEY_ESCAPE);
    }
    open_box(n, 18);
    if (n == 22) {
        key('\r');
    }
    open_box(n, 24);
    if (n == 28) {
        click_on(UI_KEY_LANGUAGE_FIRST + LANGUAGE_ENGLISH);
    }
    open_box(n, 30);
    if (n == 34) {
        click_on(UI_KEY_LANGUAGE_CLOSE);
    }
    open_box(n, 36);
    if (n == 40 && sound_out_any()) { /* one box at a time */
        key('p');
    }
    if (n == 42) {
        CHECK(app->language_open == !sound_out_any());
        CHECK(app->sound_open == sound_out_any());
        CHECK(lang_current() == LANGUAGE_ENGLISH);
        key(KEY_ESCAPE);
    }
    if (n == 44) {
        CHECK(!app->language_open && !app->sound_open);
    }
}

/* Switching: the words change at once, on the frame after the choice; what is
 * kept made (a death's caption, the top line) is made again or goes; and the
 * world runs on as it would have. */
static void switched(long n)
{
    open_box(n, 10);
    if (n == 14) {
        CHECK(strcmp(T(BACK), "Back") == 0);
        key(KEY_DOWN);
        key('\r');
    }
    if (n == 16) {
        CHECK(!app->language_open && lang_current() == LANGUAGE_PORTUGUESE);
        CHECK(strcmp(T(BACK), "Voltar") == 0 && app->notice[0] == '\0');
    }
    open_box(n, 20);
    if (n == 24) {
        CHECK(app->language_row == LANGUAGE_PORTUGUESE); /* the one in use */
        click_on(UI_KEY_LANGUAGE_FIRST + LANGUAGE_SPANISH);
    }
    if (n == 26) {
        CHECK(lang_current() == LANGUAGE_SPANISH);
        key('l'); /* a page of words, and the key list */
    }
    if (n == 30) {
        key('l');
        key('?');
    }
    if (n == 34) {
        key('?');
    }
}

/* A world code and a save are the same bytes in every language. */
static char *code_then;
static unsigned char *save_then;
static size_t save_len;

static void same_files(long n)
{
    if (n != 20) {
        return;
    }
    for (int l = 0; l < LANGUAGES; l++) {
        lang_use(l);
        char *code = NULL, err[200];
        unsigned char *bytes = NULL;
        size_t len = 0;
        CHECK(worldcode_write(&app->sim, &code));
        CHECK(save_to_memory(&app->sim, &bytes, &len, err, sizeof(err)));
        if (l == 0) {
            code_then = code;
            save_then = bytes;
            save_len = len;
            continue;
        }
        CHECK(strcmp(code, code_then) == 0);
        CHECK(len == save_len && memcmp(bytes, save_then, len) == 0);
        free(code);
        free(bytes);
    }
    free(code_then);
    free(save_then);
}

/* The choice is kept for the next sitting in the player's own folder (here a
 * folder of the test's), and --language wins over it for one run. A --frames
 * run, for tests and pictures, neither reads nor keeps it. */
static int leave_in; /* the language chosen before leaving, or -1 */

static void live(long n)
{
    if (n == 3 && leave_in >= 0) {
        choose_language(app, leave_in);
    }
    if (n == 6) {
        push((Event){.kind = EV_KEY, .key = 'q'});
    }
    if (n >= 8) {
        push((Event){.kind = EV_KEY, .key = '\r'});
    }
}

static int started_in;

static void live_watch(long n)
{
    if (n == 1) {
        started_in = lang_current();
    }
    live(n);
}

#define LIVE "--seed 3 --size 32x16 --ancestors 0 --no-sound "

static void test_kept(void)
{
    char here[4096], path[4200];
    CHECK(getcwd(here, sizeof(here)) != NULL);
    snprintf(path, sizeof(path), "%s/build/test-language-data", here);
#ifdef _WIN32
    _putenv_s("APPDATA", path);
#else
    setenv("XDG_DATA_HOME", path, 1);
#endif
    char file[4096];
    CHECK(userdir_data_file_here(file, sizeof(file), LANGUAGE_FILE, false));
    files_remove(file);
    leave_in = LANGUAGE_SPANISH;
    run(LIVE, live_watch);
    CHECK(started_in == LANGUAGE_ENGLISH);
    CHECK(lang_setting_read(file) == LANGUAGE_SPANISH);
    leave_in = -1;
    run(LIVE, live_watch);
    CHECK(started_in == LANGUAGE_SPANISH);
    run(LIVE "--language pt-BR", live_watch);
    CHECK(started_in == LANGUAGE_PORTUGUESE);
    CHECK(lang_setting_read(file) == LANGUAGE_SPANISH); /* this run's only */
    run(WORLD, nothing);
    CHECK(lang_current() == LANGUAGE_ENGLISH);
    files_remove(file);
    run_to(WORLD "--language xx", nothing, EXIT_USAGE);
}

int main(void)
{
    run(WORLD, nothing);
    uint64_t quiet_sum = last_sum;
    run(WORLD, used);
    CHECK(last_sum == quiet_sum);
    run(WORLD, switched);
    CHECK(last_sum == quiet_sum);
    run(WORLD, same_files);
    CHECK(last_sum == quiet_sum);
    test_kept();
    TEST_SUMMARY();
}
