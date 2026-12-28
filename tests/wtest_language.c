/*
 * The language box in the real window program (window_rig.h): opened from the
 * World menu, and closed by its x, Esc, Enter and a click on a language. It
 * changes nothing in the world.
 */
#include "window_rig.h"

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
        CHECK(app->language == LANGUAGE_ENGLISH);
        key(KEY_ESCAPE);
    }
    if (n == 44) {
        CHECK(!app->language_open && !app->sound_open);
    }
}

int main(void)
{
    run(WORLD, nothing);
    uint64_t quiet_sum = last_sum;
    run(WORLD, used);
    CHECK(last_sum == quiet_sum);
    TEST_SUMMARY();
}
