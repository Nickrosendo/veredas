#include "ask.h"

#include "palette.h"
#include "platform.h" /* KEY_ESCAPE: only the constant */
#include "text.h"

#define PAD 8
#define GAP 6         /* between buttons side by side */
#define ROW (UI_BUTTON_H + 2) /* buttons one under the other */
#define EDGE 2        /* air kept between the box and the window's edge */
#define TITLE_H (TEXT_H + 4)
#define LINE_H (TEXT_H + 6)
#define MAX_BUTTONS 3

static uint32_t px_of(Colour k)
{
    return canvas_rgb(k.r, k.g, k.b);
}

static int larger(int a, int b)
{
    return a > b ? a : b;
}

void ask_draw(Ui *u, Canvas *c, const AskBox *box)
{
    UiButton b[MAX_BUTTONS];
    int n = 0;
    b[n++] = (UiButton){-1, "start (Enter)", "start a new world (Enter)", '\r',
                        false, false, false};
    if (box->can_save) {
        b[n++] = (UiButton){-1, "save first (s)", "save this world (s)", 's',
                            false, false, false};
    }
    b[n++] = (UiButton){-1, "keep watching (Esc)", "keep this world (Esc)",
                        KEY_ESCAPE, false, false, false};

    int row_w = (n - 1) * GAP, widest = 0;
    for (int i = 0; i < n; i++) {
        row_w += ui_button_width(&b[i]);
        widest = larger(widest, ui_button_width(&b[i]));
    }
    int room_w = c->w - 2 * EDGE, room_h = c->h - 2 * EDGE;
    bool stacked = row_w + 2 * PAD > room_w;
    bool line = box->line[0] != '\0';
    if (stacked) {
        /* Too low for all of it: the line goes first, then the save button,
         * the middle one of three. */
        if (PAD + TITLE_H + LINE_H + n * ROW + PAD > room_h) {
            line = false;
        }
        if (n == MAX_BUTTONS && PAD + TITLE_H + n * ROW + PAD > room_h) {
            b[1] = b[2];
            n = 2;
        }
    }
    int w = larger(stacked ? widest : row_w,
                   larger(text_width(box->title), line ? text_width(box->line) : 0)) +
            2 * PAD;
    if (w > room_w) {
        w = room_w; /* the words are cut below; the buttons fit */
    }
    int h = PAD + TITLE_H + (line ? LINE_H : 0) + (stacked ? n * ROW : UI_BUTTON_H) + PAD;
    int x = (c->w - w) / 2, y = (c->h - h) / 2;
    y = y < 0 ? 0 : y;

    /* Every button drawn so far this frame is behind the question and must not
     * answer; dropping them also leaves room in the list for the box's own.
     * Then the whole window keeps the world, except the box itself. */
    ui_begin(u);
    ui_add_hit(u, 0, 0, c->w, c->h, UI_KEY_ASK_KEEP);
    ui_add_hit(u, x, y, w, h, UI_KEY_BLOCK);
    ui_box(c, x, y, w, h, px_of(PALETTE_TEXT_BACKGROUND), px_of(PALETTE_BUTTON_EDGE));

    char cut[256];
    int at = y + PAD;
    text_cut(box->title, w - 2 * PAD, cut, sizeof(cut));
    text_draw(c, x + PAD, at, cut, px_of(PALETTE_BUTTON_TEXT));
    at += TITLE_H;
    if (line) {
        text_cut(box->line, w - 2 * PAD, cut, sizeof(cut));
        text_draw(c, x + PAD, at, cut, px_of(PALETTE_TEXT));
        at += LINE_H;
    }
    int left = x + PAD;
    for (int i = 0; i < n; i++) {
        if (stacked) {
            ui_button_sized(u, c, left, at, w - 2 * PAD, &b[i]);
            at += ROW;
        } else {
            left += ui_button(u, c, left, at, &b[i]) + GAP;
        }
    }
}
