#include "test.h"

#include <stdio.h>  /* snprintf */
#include <string.h>

#include "bars.h"
#include "canvas.h"
#include "scene.h" /* SCENE_MIN_W */
#include "ui.h"

static Ui u; /* static: a Ui is ~33 KB */

/* Draws the bar w wide into a fresh canvas and finishes the frame. */
static void draw_bar(Canvas *c, int w, const BottomState *st)
{
    canvas_resize(c, w, UI_BAR_H);
    canvas_fill(c, 0xFF000000u);
    ui_begin(&u);
    bar_bottom_draw(&u, c, 0, w, st);
    ui_end(&u);
}

static bool bar_has_key(int key)
{
    for (int i = 0; i < u.n_shown; i++) {
        if (u.shown[i].key == key) {
            return true;
        }
    }
    return false;
}

/* No two hits overlap, and every one is inside 0 .. w. */
static bool no_overlaps_and_inside(int w)
{
    for (int i = 0; i < u.n_shown; i++) {
        const UiHit *a = &u.shown[i];
        if (a->x < 0 || a->x + a->w > w || a->w <= 0) {
            return false;
        }
        for (int j = i + 1; j < u.n_shown; j++) {
            const UiHit *b = &u.shown[j];
            if (a->x < b->x + b->w && b->x < a->x + a->w) {
                return false;
            }
        }
    }
    return true;
}

static void test_documentary(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 1, 1));
    BottomState st = {0};
    st.speed = 2;
    draw_bar(&c, 1280, &st);
    CHECK(ui_key_at(&u, 3, UI_BAR_H / 2) == ' ');      /* pause at the left */
    CHECK(ui_key_at(&u, 1280 - 4, UI_BAR_H / 2) == '?'); /* help at the right */
    CHECK(bar_has_key('m'));
    CHECK(bar_has_key(UI_KEY_WORLD_MENU));
    CHECK(bar_has_key('-') && bar_has_key('+'));
    CHECK(bar_has_key('[') && bar_has_key(']'));
    CHECK(bar_has_key('l') && bar_has_key('e') && bar_has_key('f') &&
          bar_has_key('j'));
    CHECK(!bar_has_key('g')); /* no Sandbox tools */
    CHECK(!bar_has_key('w'));
    CHECK(no_overlaps_and_inside(1280));
    /* the words fit at 1280: a button is wider than its icon */
    for (int i = 0; i < u.n_shown; i++) {
        if (u.shown[i].key == 'l') {
            CHECK(u.shown[i].w > 30);
        }
    }
    canvas_free(&c);
}

static void test_sandbox(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 1, 1));
    BottomState st = {0};
    st.sandbox = true;
    st.speed = 2;
    draw_bar(&c, 1280, &st);
    CHECK(bar_has_key('g') && bar_has_key('w') && bar_has_key('k') &&
          bar_has_key('x') && bar_has_key('u'));
    CHECK(!bar_has_key('v') && !bar_has_key('\t'));
    CHECK(no_overlaps_and_inside(1280));
    st.split = true;
    draw_bar(&c, 1280, &st);
    CHECK(bar_has_key('\t') && bar_has_key('v'));
    CHECK(no_overlaps_and_inside(1280));
    /* each tip names its key */
    for (int i = 0; i < u.n_shown; i++) {
        if (u.shown[i].key == 'w') {
            CHECK(strstr(u.shown[i].tip, "(w)") != NULL);
        }
    }
    canvas_free(&c);
}

/* A Sandbox menu open: it takes every key, so no bar button may press one
 * (the setup screen's - and + would change its jump chance, not the speed). */
static void test_menu_open(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 1, 1));
    BottomState st = {0};
    st.sandbox = true;
    st.speed = 2;
    st.menu_open = true;
    draw_bar(&c, 1280, &st);
    CHECK(u.n_shown > 10);
    for (int i = 0; i < u.n_shown; i++) {
        CHECK(u.shown[i].key == UI_KEY_MENU_FIRST);
    }
    CHECK(!bar_has_key('-') && !bar_has_key('+'));
    canvas_free(&c);
}

/* Review Focus 2: narrow windows never overlap or leave the bar. */
static void test_narrow(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 1, 1));
    BottomState st = {0};
    st.sandbox = true;
    st.split = true;
    st.speed = 2;
    for (int w = 1280; w >= SCENE_MIN_W; w -= 7) {
        draw_bar(&c, w, &st);
        CHECK(no_overlaps_and_inside(w));
        CHECK(bar_has_key(' ')); /* pause stays */
        CHECK(bar_has_key('m')); /* and the mode switch */
    }
    draw_bar(&c, SCENE_MIN_W, &st);
    CHECK(no_overlaps_and_inside(SCENE_MIN_W));
    /* a middle width: the words go before any button does */
    st.split = false;
    st.sandbox = false;
    draw_bar(&c, 600, &st);
    CHECK(bar_has_key('j') && bar_has_key('['));
    CHECK(no_overlaps_and_inside(600));
    canvas_free(&c);
}

/* Review Focus 5: the demo shows the tools it lacks, dim, still pressing
 * their keys, which say "not in the demo". */
static void test_demo(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 1, 1));
    BottomState st = {0};
    st.sandbox = true;
    st.demo = true;
    st.speed = 2;
    draw_bar(&c, 1280, &st);
    CHECK(bar_has_key('g') && bar_has_key('k') && bar_has_key('x') &&
          bar_has_key('u') && bar_has_key('w'));
    canvas_free(&c);
}

/* The sound's own button, on the bar in both modes, so nobody has to know p
 * or look in a menu. A build without sounds has none. */
static void test_sound_button(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 1, 1));
    BottomState st = {.speed = 2};
    draw_bar(&c, 1280, &st);
    CHECK(!bar_has_key(UI_KEY_SOUND));
    st.has_sound = true;
    draw_bar(&c, 1280, &st);
    CHECK(bar_has_key(UI_KEY_SOUND));
    CHECK(no_overlaps_and_inside(1280));
    for (int i = 0; i < u.n_shown; i++) {
        if (u.shown[i].key == 'l') {
            CHECK(u.shown[i].w > 30); /* the words still fit beside it */
        }
    }
    /* Silent looks different. */
    static uint32_t on[1280 * UI_BAR_H];
    memcpy(on, c.px, sizeof(on));
    st.silent = true;
    draw_bar(&c, 1280, &st);
    CHECK(memcmp(on, c.px, sizeof(on)) != 0);
    /* It outlasts most of the bar as the window narrows. */
    st.sandbox = true;
    st.split = true;
    for (int w = 1280; w >= SCENE_MIN_W; w -= 7) {
        draw_bar(&c, w, &st);
        CHECK(no_overlaps_and_inside(w));
        CHECK(bar_has_key(UI_KEY_SOUND) || !bar_has_key('l'));
    }
    /* A Sandbox menu dims the bar, but p works under it, so this does. */
    st.split = false;
    st.menu_open = true;
    draw_bar(&c, 1280, &st);
    CHECK(bar_has_key(UI_KEY_SOUND) && !bar_has_key('+'));
    canvas_free(&c);
}

static void test_world_menu(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 400, 300));
    ui_begin(&u);
    bar_world_menu_draw(&u, &c, 390, 290, false, false, true, false);
    ui_end(&u);
    CHECK(bar_has_key('r') && bar_has_key('c') && bar_has_key('o') &&
          bar_has_key(UI_KEY_CONTINUE) && bar_has_key('s') && bar_has_key('q') &&
          bar_has_key(UI_KEY_FAVOURITES));
    /* Seven rows, and the box's background under them first. */
    CHECK(u.n_shown == 9);
    CHECK(bar_has_key(UI_KEY_LANGUAGE)); /* in every build */
    CHECK(u.shown[0].key == UI_KEY_BLOCK);
    for (int i = 0; i < u.n_shown; i++) {
        CHECK(u.shown[i].x + u.shown[i].w <= 390);
        CHECK(u.shown[i].y + u.shown[i].h <= 290);
        if (u.shown[i].key == UI_KEY_CONTINUE) {
            CHECK(strcmp(u.shown[i].tip, "Continue latest save (D)") == 0);
            CHECK(ui_mouse_down(&u, u.shown[i].x + 1, u.shown[i].y + 1));
            CHECK(ui_mouse_up(&u, u.shown[i].x + 1, u.shown[i].y + 1) == 'd');
        }
    }
    ui_begin(&u);
    bar_world_menu_draw(&u, &c, 390, 290, true, false, true, false);
    ui_end(&u);
    CHECK(bar_has_key('r') && bar_has_key('c') && bar_has_key('o') &&
          bar_has_key(UI_KEY_FAVOURITES)); /* no file in it: a page has it too */
    CHECK(!bar_has_key('s') && !bar_has_key('q') && !bar_has_key(UI_KEY_CONTINUE));
    ui_begin(&u);
    bar_world_menu_draw(&u, &c, 390, 290, false, true, true, false);
    ui_end(&u);
    CHECK(!bar_has_key(UI_KEY_CONTINUE) && bar_has_key('q'));
    CHECK(!bar_has_key(UI_KEY_SOUND)); /* a build without sounds */
    /* With sounds, one row more: volumes, in a page too. */
    ui_begin(&u);
    bar_world_menu_draw(&u, &c, 390, 290, false, false, true, true);
    ui_end(&u);
    CHECK(bar_has_key(UI_KEY_SOUND) && bar_has_key('q') && bar_has_key(UI_KEY_CONTINUE));
    CHECK(u.n_shown == 10);
    for (int i = 0; i < u.n_shown; i++) {
        CHECK(u.shown[i].y + u.shown[i].h <= 290);
    }
    ui_begin(&u);
    bar_world_menu_draw(&u, &c, 390, 290, true, false, true, true);
    ui_end(&u);
    CHECK(bar_has_key(UI_KEY_SOUND) && !bar_has_key('q'));
    /* The menu starts at the top of the smallest window. Continue fits. */
    ui_begin(&u);
    bar_world_menu_draw(&u, &c, SCENE_MIN_W - 2, SCENE_MIN_H - UI_BAR_H - 2,
                        false, false, false, false);
    ui_end(&u);
    CHECK(u.shown[0].key == UI_KEY_BLOCK);
    CHECK(u.shown[0].y == 0 && u.shown[0].x >= 0);
    CHECK(bar_has_key('r') && bar_has_key(UI_KEY_CONTINUE));
    for (int i = 0; i < u.n_shown; i++) {
        if (u.shown[i].key == UI_KEY_CONTINUE) {
            CHECK(u.shown[i].x + u.shown[i].w <= SCENE_MIN_W);
            CHECK(u.shown[i].y + u.shown[i].h <= SCENE_MIN_H);
            CHECK(strstr(u.shown[i].tip, "press S") != NULL);
        }
    }
    ui_begin(&u);
    bar_continue_draw(&u, &c, 0, 50, SCENE_MIN_W, true);
    ui_end(&u);
    CHECK(u.n_shown == 1 && u.shown[0].key == UI_KEY_CONTINUE);
    CHECK(no_overlaps_and_inside(SCENE_MIN_W));
    canvas_free(&c);
}

/* Whether any pixel in columns from .. c->w - 1 is not black. */
static bool inked_from(const Canvas *c, int from)
{
    for (int y = 0; y < c->h; y++) {
        for (int x = from; x < c->w; x++) {
            if (c->px[y * c->w + x] != 0xFF000000u) {
                return true;
            }
        }
    }
    return false;
}

static void top_state(TopState *st)
{
    memset(st, 0, sizeof(*st));
    st->year = 2;
    st->season = 0;
    st->animals = 499;
    st->speed = 2;
    snprintf(st->following, sizeof(st->following), "Theloulu");
}

/* Review Focus 3: long text is cut inside its box, never past the line's end,
 * and never over the "following" box. */
static void test_top_line(void)
{
    Canvas c, plain;
    CHECK(canvas_init(&c, 840, UI_BAR_H));
    CHECK(canvas_init(&plain, 840, UI_BAR_H));
    TopState st;
    top_state(&st);
    canvas_fill(&plain, 0xFF000000u);
    ui_begin(&u);
    bar_top_draw(&u, &plain, 800, &st);
    ui_end(&u);
    CHECK(u.n_shown == 0); /* boxes, not buttons */
    CHECK(!inked_from(&plain, 800));

    memset(st.notice, 'm', 200);
    st.notice[200] = '\0';
    st.weather_kind = 1;
    st.weather_left = 0.5f;
    snprintf(st.weather_label, sizeof(st.weather_label), "drought, ends in summer");
    canvas_fill(&c, 0xFF000000u);
    bar_top_draw(&u, &c, 800, &st);
    CHECK(!inked_from(&c, 800));
    /* the right end, where "following Theloulu" is, looks the same with or
     * without the long notice */
    int same = 1;
    for (int y = 0; y < UI_BAR_H; y++) {
        for (int x = 800 - 120; x < 800; x++) {
            same &= c.px[y * c.w + x] == plain.px[y * plain.w + x];
        }
    }
    CHECK(same);
    /* very narrow: still inside */
    canvas_fill(&c, 0xFF000000u);
    bar_top_draw(&u, &c, 170, &st);
    CHECK(!inked_from(&c, 170));
    canvas_free(&c);
    canvas_free(&plain);

    char text[32];
    bar_animals_text(1234567, text, sizeof(text));
    CHECK(strcmp(text, "1,234,567 animals") == 0);
    bar_animals_text(1, text, sizeof(text));
    CHECK(strcmp(text, "1 animal") == 0);
}

/* Whose choice the followed animal is: the player's, or the camera's own. */
static void test_top_line_whose(void)
{
    char text[64];
    bar_follow_text("Theloulu", false, text, sizeof(text));
    CHECK(strcmp(text, "following Theloulu") == 0);
    bar_follow_text("Theloulu", true, text, sizeof(text));
    CHECK(strcmp(text, "camera on Theloulu") == 0);
}

/* The counter (--fps) sits left of "following", inside the line, and leaves the
 * "following" box where it was; with fps "" the line is as without it. */
static void test_top_line_fps(void)
{
    Canvas with, without;
    CHECK(canvas_init(&with, 840, UI_BAR_H));
    CHECK(canvas_init(&without, 840, UI_BAR_H));
    TopState st;
    top_state(&st);
    canvas_fill(&without, 0xFF000000u);
    bar_top_draw(&u, &without, 800, &st);
    snprintf(st.fps, sizeof(st.fps), "30 fps, 4.0 ms");
    canvas_fill(&with, 0xFF000000u);
    bar_top_draw(&u, &with, 800, &st);
    CHECK(!inked_from(&with, 800));
    int same_right = 1, differs = 0;
    for (int y = 0; y < UI_BAR_H; y++) {
        for (int x = 0; x < 800; x++) {
            bool eq = with.px[y * with.w + x] == without.px[y * without.w + x];
            if (x >= 800 - 100) {
                same_right &= eq;
            } else if (!eq) {
                differs = 1;
            }
        }
    }
    CHECK(same_right);
    CHECK(differs);
    /* Too narrow for it: it is left out, and the line still stays inside. */
    canvas_fill(&with, 0xFF000000u);
    bar_top_draw(&u, &with, 170, &st);
    CHECK(!inked_from(&with, 170));
    canvas_free(&with);
    canvas_free(&without);
}

/* A world that cannot keep up says so in its speed box, "120/s (only 59)":
 * the line changes, and stays inside however narrow. When it keeps up
 * (real_speed 0) the box is the plain "120/s". */
static void test_top_line_real_speed(void)
{
    Canvas keeps, behind;
    CHECK(canvas_init(&keeps, 840, UI_BAR_H));
    CHECK(canvas_init(&behind, 840, UI_BAR_H));
    TopState st;
    top_state(&st);
    st.speed = 120;
    canvas_fill(&keeps, 0xFF000000u);
    bar_top_draw(&u, &keeps, 800, &st);
    st.real_speed = 59;
    canvas_fill(&behind, 0xFF000000u);
    bar_top_draw(&u, &behind, 800, &st);
    CHECK(!inked_from(&behind, 800));
    int differs = 0;
    for (int i = 0; i < behind.w * behind.h; i++) {
        differs |= behind.px[i] != keeps.px[i];
    }
    CHECK(differs);
    canvas_fill(&behind, 0xFF000000u);
    bar_top_draw(&u, &behind, 170, &st);
    CHECK(!inked_from(&behind, 170));
    canvas_free(&keeps);
    canvas_free(&behind);
}

int main(void)
{
    test_top_line();
    test_top_line_whose();
    test_top_line_fps();
    test_top_line_real_speed();
    ui_init(&u);
    test_documentary();
    test_sandbox();
    test_menu_open();
    test_narrow();
    test_demo();
    test_world_menu();
    test_sound_button();
    TEST_SUMMARY();
}
