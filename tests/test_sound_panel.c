/* The sound box (gfx/sound_panel.h): its buttons, and where they are. */
#include "test.h"

#include <string.h> /* strstr */

#include "sound_panel.h"

static Ui u;

static const UiHit *hit(int key)
{
    for (int i = 0; i < u.n_shown; i++) {
        if (u.shown[i].key == key) {
            return &u.shown[i];
        }
    }
    return NULL;
}

static void draw(Canvas *c, int w, int h, const SoundPanelState *st)
{
    canvas_resize(c, w, h);
    canvas_fill(c, 0);
    ui_begin(&u);
    sound_panel_draw(&u, c, 0, 0, w, h, st);
    ui_end(&u);
}

/* A row's mute says what a click would do, on the same button in the same
 * place whatever it says. */
static void test_row_mute(Canvas *c)
{
    static const int KEY = UI_KEY_SOUND_MUTE_FIRST + SOUND_ROW_MUSIC;
    SoundPanelState st = {.volume = {3, 7}, .most = 10, .device = true};
    draw(c, 400, 300, &st);
    const UiHit *h = hit(KEY);
    CHECK(h != NULL);
    if (h == NULL) {
        return;
    }
    UiHit before = *h; /* a copy: the next frame writes over the list */
    CHECK(strstr(before.tip, "mute the music") == before.tip);
    st.row_muted[SOUND_ROW_MUSIC] = true;
    draw(c, 400, 300, &st);
    h = hit(KEY);
    CHECK(h != NULL && strstr(h->tip, "unmute the music") == h->tip);
    CHECK(h != NULL && h->x == before.x && h->y == before.y && h->w == before.w);
    h = hit(UI_KEY_SOUND_MUTE_FIRST + SOUND_ROW_EFFECTS);
    CHECK(h != NULL && strstr(h->tip, "mute the effects") == h->tip);
}

/* How many pixels differ from the last picture kept; keeps this one. */
static uint32_t kept[400 * 300];
static int changed(const Canvas *c)
{
    int n = 0;
    for (int i = 0; i < c->w * c->h; i++) {
        n += c->px[i] != kept[i];
        kept[i] = c->px[i];
    }
    return n;
}

int main(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 400, 300));
    test_row_mute(&c);
    SoundPanelState st = {.volume = {3, 7}, .most = 10, .device = true};
    draw(&c, 400, 300, &st);
    static const int KEYS[] = {UI_KEY_BLOCK, UI_KEY_SOUND_CLOSE,
                               UI_KEY_SOUND_LESS_FIRST + SOUND_ROW_MUSIC,
                               UI_KEY_SOUND_MORE_FIRST + SOUND_ROW_MUSIC,
                               UI_KEY_SOUND_LESS_FIRST + SOUND_ROW_EFFECTS,
                               UI_KEY_SOUND_MORE_FIRST + SOUND_ROW_EFFECTS,
                               UI_KEY_SOUND_MUTE_FIRST + SOUND_ROW_MUSIC,
                               UI_KEY_SOUND_MUTE_FIRST + SOUND_ROW_EFFECTS, UI_KEY_MUTE};
    CHECK(u.n_shown == (int)(sizeof(KEYS) / sizeof(KEYS[0])));
    CHECK(u.shown[0].key == UI_KEY_BLOCK); /* first, so the buttons win */
    const UiHit *box = hit(UI_KEY_BLOCK);
    for (size_t i = 1; i < sizeof(KEYS) / sizeof(KEYS[0]); i++) {
        const UiHit *h = hit(KEYS[i]);
        CHECK(h != NULL);
        if (h != NULL && box != NULL) {
            CHECK(h->x >= box->x && h->x + h->w <= box->x + box->w);
            CHECK(h->y >= box->y && h->y + h->h <= box->y + box->h);
            /* No button on top of another. */
            CHECK(ui_key_at(&u, h->x + 1, h->y + 1) == KEYS[i]);
            CHECK(ui_key_at(&u, h->x + h->w - 2, h->y + h->h - 2) == KEYS[i]);
        }
    }
    /* What it says changes the picture: the volumes, the row, on or off, and
     * a computer without a device. */
    changed(&c);
    st.volume[SOUND_ROW_MUSIC] = 4;
    draw(&c, 400, 300, &st);
    CHECK(changed(&c) > 0);
    st.focus = SOUND_ROW_EFFECTS;
    draw(&c, 400, 300, &st);
    CHECK(changed(&c) > 0);
    st.row_muted[SOUND_ROW_EFFECTS] = true;
    draw(&c, 400, 300, &st);
    CHECK(changed(&c) > 0);
    st.muted = true;
    draw(&c, 400, 300, &st);
    CHECK(changed(&c) > 0);
    st.device = false;
    draw(&c, 400, 300, &st);
    CHECK(changed(&c) > 0);
    draw(&c, 400, 300, &st);
    CHECK(changed(&c) == 0);
    /* No room: nothing at all, rather than half a box. */
    draw(&c, 100, 40, &st);
    CHECK(u.n_shown == 0);
    canvas_free(&c);
    TEST_SUMMARY();
}
