/* The language box (gfx/language_panel.h): its buttons, and where they are. */
#include "test.h"

#include "language_panel.h"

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

static void draw(Canvas *c, int w, int h, const LanguagePanelState *st)
{
    canvas_resize(c, w, h);
    canvas_fill(c, 0);
    ui_begin(&u);
    language_panel_draw(&u, c, 0, 0, w, h, st);
    ui_end(&u);
}

static uint64_t sum(const Canvas *c)
{
    uint64_t s = 0;
    for (int i = 0; i < c->w * c->h; i++) {
        s = s * 31 + c->px[i];
    }
    return s;
}

int main(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 400, 300));
    LanguagePanelState st = {.current = LANGUAGE_ENGLISH, .focus = LANGUAGE_ENGLISH};
    draw(&c, 400, 300, &st);
    /* The background, close, and one button for each language: no more. */
    CHECK(u.n_shown == 2 + LANGUAGES);
    CHECK(u.shown[0].key == UI_KEY_BLOCK); /* first, so the buttons win */
    const UiHit *box = hit(UI_KEY_BLOCK);
    CHECK(hit(UI_KEY_LANGUAGE_CLOSE) != NULL);
    for (int i = 0; i < LANGUAGES; i++) {
        const UiHit *h = hit(UI_KEY_LANGUAGE_FIRST + i);
        CHECK(h != NULL);
        if (h != NULL && box != NULL) {
            CHECK(h->x >= box->x && h->x + h->w <= box->x + box->w);
            CHECK(h->y >= box->y && h->y + h->h <= box->y + box->h);
            CHECK(ui_key_at(&u, h->x + 1, h->y + 1) == h->key);
            CHECK(ui_key_at(&u, h->x + h->w - 2, h->y + h->h - 2) == h->key);
        }
    }
    /* The one in use is marked, and so is the row Enter chooses. */
    uint64_t marked = sum(&c);
    st.current = -1;
    draw(&c, 400, 300, &st);
    CHECK(sum(&c) != marked);
    st.current = LANGUAGE_ENGLISH;
    st.focus = -1;
    draw(&c, 400, 300, &st);
    CHECK(sum(&c) != marked);
    /* No room: nothing at all, rather than half a box. */
    draw(&c, 100, 40, &st);
    CHECK(u.n_shown == 0);
    canvas_free(&c);
    TEST_SUMMARY();
}
