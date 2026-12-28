#include "language_panel.h"

#include "palette.h"
#include "text.h"

#define PAD 10
#define NAME_W 140 /* a language's button */
#define MARK_GAP 10
#define ROW_H (UI_BUTTON_H + 8)
#define TITLE_H (TEXT_H + 10)

static const char MARK[] = "current";

/* Each language by its own name, so whoever reads it can find it. */
static const char *const NAMES[LANGUAGES] = {[LANGUAGE_ENGLISH] = "English"};

static uint32_t px_of(Colour k)
{
    return canvas_rgb(k.r, k.g, k.b);
}

void language_panel_draw(Ui *u, Canvas *c, int area_x, int area_y, int area_w,
                         int area_h, const LanguagePanelState *st)
{
    int w = 2 * PAD + NAME_W + MARK_GAP + text_width(MARK);
    int h = 2 * PAD + TITLE_H + LANGUAGES * ROW_H;
    if (w > area_w || h > area_h) {
        return;
    }
    int x = area_x + (area_w - w) / 2, y = area_y + (area_h - h) / 2;
    ui_add_hit(u, x, y, w, h, UI_KEY_BLOCK);
    ui_box(c, x, y, w, h, px_of(PALETTE_TEXT_BACKGROUND), px_of(PALETTE_BUTTON_EDGE));
    text_draw(c, x + PAD, y + PAD, "Language", px_of(PALETTE_BUTTON_TEXT));
    ui_close_button_key(u, c, x, y, w, UI_KEY_LANGUAGE_CLOSE, "close (Esc)");
    int at = y + PAD + TITLE_H;
    for (int i = 0; i < LANGUAGES; i++) {
        bool current = i == st->current;
        UiButton b = {-1, NAMES[i], current ? "the language in use" : "use this one (Enter)",
                      UI_KEY_LANGUAGE_FIRST + i, false, current, false};
        ui_button_sized(u, c, x + PAD, at, NAME_W, &b);
        if (i == st->focus) { /* a line under the row Enter chooses */
            canvas_rect(c, x + PAD, at + UI_BUTTON_H + 2, NAME_W, 1,
                        px_of(PALETTE_BUTTON_EDGE));
        }
        if (current) {
            text_draw(c, x + PAD + NAME_W + MARK_GAP, at + (UI_BUTTON_H - TEXT_H) / 2,
                      MARK, px_of(PALETTE_TEXT));
        }
        at += ROW_H;
    }
}
