#include "favourites.h"

#include <stdio.h> /* snprintf */

#include "chronicle.h" /* name_from_id */
#include "palette.h"
#include "text.h"
#include "lang.h"
#include "utf8.h"

/* PAD: the box's margin. LINE: a line of text with 2 pixels of air.
 * ROW: one favourite, its line above its buttons. FOOT: the bottom row. */
enum {
    PAD = 4,
    LINE = TEXT_H + 2,
    ROW = LINE + UI_BUTTON_H + 4,
    FOOT = UI_BUTTON_H + 2,
    HEAD = PAD + LINE + 2,
    /* Room kept for two section lines ("Animals", "Families") and the
     * "none yet" line of an empty one. */
    SECTIONS = 3 * LINE
};

static uint32_t px(Colour k)
{
    return canvas_rgb(k.r, k.g, k.b);
}

int fav_order(const WatchFavourites *list, int order[WATCH_FAVOURITE_MAX])
{
    int n = 0;
    for (int pass = 0; pass < 2; pass++) {
        WatchFavouriteKind kind = pass == 0 ? WATCH_ANIMAL : WATCH_FAMILY;
        for (int i = 0; i < list->count && n < WATCH_FAVOURITE_MAX; i++) {
            if (list->entries[i].key.kind == kind) {
                order[n++] = i;
            }
        }
    }
    return n;
}

int fav_panel_rows(int height)
{
    int rows = (height - HEAD - SECTIONS - FOOT - PAD) / ROW;
    return rows < 1 ? 1 : rows > FAV_ROWS_MAX ? FAV_ROWS_MAX : rows;
}

int fav_panel_height(const FavPanelDraw *d, int available)
{
    int h = d->total == 0 ? HEAD + 3 * LINE + FOOT + PAD
                          : HEAD + SECTIONS + d->count * ROW + FOOT + PAD;
    return h < available ? h : available;
}

bool fav_row_can_follow(const FavRow *row)
{
    return row->result.state == WATCH_LIVING;
}

bool fav_row_can_open(const FavRow *row)
{
    return row->entry.key.kind == WATCH_ANIMAL &&
           (row->children > 0 || row->result.state == WATCH_LIVING ||
            row->result.state == WATCH_RETAINED_STORY);
}

void fav_row_text(const FavRow *row, char *out, size_t size)
{
    char name[16], family[16];
    name_from_id(row->result.lineage, family, sizeof(family));
    if (row->entry.key.kind == WATCH_FAMILY) {
        if (row->result.state == WATCH_LIVING) {
            lang_write(out, size, X_FAMILY_N_LIVING, family, row->result.living_count);
        } else if (row->result.state == WATCH_EMPTY) {
            lang_write(out, size, X_FAMILY_NO_LIVING_MEMBERS, family);
        } else {
            lang_write(out, size, X_FAMILY_NOT_KNOWN_HERE, family);
        }
        return;
    }
    name_from_id(row->entry.key.id, name, sizeof(name));
    const char *state = row->result.state == WATCH_LIVING ? T(ALIVE)
                        : row->result.state == WATCH_RETAINED_STORY
                            ? T(DIED)
                            : T(DIED_ITS_STORY_IS_NO_LONGER_KEPT);
    lang_write(out, size, X_X_X_FAMILY, name, state, family);
}

void fav_follow_label(const FavRow *row, char *out, size_t size)
{
    char name[16];
    name_from_id(row->result.target_id, name, sizeof(name));
    lang_write(out, size, FOLLOW_X, name);
}

void fav_open_label(const FavRow *row, char *out, size_t size)
{
    if (row->children > 0) {
        lang_write(out, size, CHILDREN_N, row->children);
    } else {
        utf8_copy(out, size, T(STORY_2));
    }
}

static void line(Canvas *c, int x, int y, int w, const char *words, Colour k)
{
    char visible[128];
    text_cut(words, w, visible, sizeof(visible));
    text_draw(c, x, y, visible, px(k));
}

/* A button no wider than w: its word cut with "..." to fit. Returns its
 * width, so the next one goes after it. */
static int button(Ui *ui, Canvas *c, int x, int y, int w, int key,
                  const char *word, const char *tip, bool pressed)
{
    char visible[64];
    text_cut(word, w - 2 * PAD, visible, sizeof(visible));
    return ui_button(ui, c, x, y, &(UiButton){
        .icon = -1, .word = visible, .tip = tip, .key = key, .pressed = pressed,
    });
}

/* A section's line where its first row on this page starts. */
static int section(Canvas *c, int x, int y, int w, const FavPanelDraw *d,
                   bool families, bool continued)
{
    char words[96];
    int count = families ? d->families : d->animals;
    if (families) {
        lang_write(words, sizeof(words), FAMILIES_N, count);
    } else {
        lang_write(words, sizeof(words), ANIMALS_N, count);
    }
    if (continued) {
        char whole[128];
        lang_write(whole, sizeof(whole), X_CONTINUED, words);
        line(c, x, y, w, whole, PALETTE_TEXT_DIM);
        return y + LINE;
    }
    line(c, x, y, w, words, PALETTE_TEXT_DIM);
    return y + LINE;
}

static int empty_section(Canvas *c, int x, int y, int w, bool families)
{
    line(c, x, y, w, families ? T(FAMILIES_0_PRESS_Z_ON_A_CARD)
                              : T(ANIMALS_0_PRESS_T_ON_A_CARD),
         PALETTE_TEXT_DIM);
    return y + LINE;
}

static void draw_row(Ui *ui, Canvas *c, int x, int y, int w, const FavRow *row,
                     int index, bool focused)
{
    char words[160], tip[UI_TIP_LEN];
    if (focused) {
        canvas_rect(c, x - 2, y - 1, w + 4, ROW - 2, px(PALETTE_BUTTON_FILL));
    }
    fav_row_text(row, words, sizeof(words));
    char numbered[176];
    snprintf(numbered, sizeof(numbered), "%d  %s", index + 1, words);
    line(c, x, y, w, numbered, PALETTE_TEXT);
    int by = y + LINE, at = x;
    /* Follow takes up to half the row, Children or Story a quarter, Remove
     * the rest: in a narrow window the words are cut, never the buttons. */
    if (fav_row_can_follow(row)) {
        char label[48]; /* "Follow " and a name of at most 15 letters */
        fav_follow_label(row, label, sizeof(label));
        lang_write(tip, sizeof(tip), FOLLOW_KEY_OR_ENTER, label, index + 1);
        at += button(ui, c, at, by, w / 2, UI_KEY_FAV_FOLLOW_FIRST + index,
                     label, tip, focused) + PAD;
    }
    if (fav_row_can_open(row)) {
        fav_open_label(row, words, sizeof(words));
        at += button(ui, c, at, by, w / 4, UI_KEY_FAV_OPEN_FIRST + index, words,
                     row->children > 0 ? T(ITS_LIVING_CHILDREN) : T(ITS_LIFE_STORY),
                     focused && !fav_row_can_follow(row)) + PAD;
    }
    int room = x + w - at;
    if (room > 2 * PAD) {
        button(ui, c, at, by, room, UI_KEY_FAV_REMOVE_FIRST + index, T(REMOVE),
               T(REMOVE_FROM_FAVOURITES_DELETE), false);
    }
}

void fav_panel_draw(Ui *ui, Canvas *c, int x, int y, int w, int h,
                    const FavPanelDraw *d)
{
    if (w < 8 * PAD || h < HEAD + FOOT) {
        return;
    }
    ui_box(c, x, y, w, h, px(PALETTE_TEXT_BACKGROUND), px(PALETTE_BUTTON_EDGE));
    ui_add_hit(ui, x, y, w, h, UI_KEY_BLOCK);
    int left = x + 2 * PAD, width = w - 4 * PAD, top = y + PAD;
    char words[160];
    if (d->total >= WATCH_FAVOURITE_MAX) {
        lang_write(words, sizeof(words), FAVOURITES_N_OF_N_FULL_REMOVE_ONE, d->total,
                   WATCH_FAVOURITE_MAX);
    } else {
        lang_write(words, sizeof(words), FAVOURITES_N_OF_N, d->total,
                   WATCH_FAVOURITE_MAX);
    }
    /* The first line stops short of the x in the corner. */
    line(c, left, top, width - UI_BUTTON_H, words, PALETTE_TEXT);
    ui_close_button_key(ui, c, x, y, w, UI_KEY_FAV_CLOSE, T(CLOSE_I_OR_ESC));
    int at = top + LINE + 2, bottom = y + h - FOOT - PAD;
    if (d->total == 0) {
        line(c, left, at, width, T(NO_FAVOURITES_YET), PALETTE_TEXT);
        line(c, left, at + LINE, width,
             T(FOLLOW_AN_ANIMAL_THEN_PRESS_T_FAVOURITE), PALETTE_TEXT_DIM);
        line(c, left, at + 2 * LINE, width,
             T(OR_Z_ITS_FAMILY_OR_USE_THE), PALETTE_TEXT_DIM);
    } else {
        if (d->page == 0 && d->animals == 0 && at + LINE <= bottom) {
            at = empty_section(c, left, at, width, false);
        }
        for (int r = 0; r < d->count; r++) {
            int index = d->first + r; /* in list order: animals come first */
            bool family = index >= d->animals;
            bool starts = r == 0 || index == d->animals;
            if (starts && at + LINE <= bottom) {
                at = section(c, left, at, width, d, family,
                             family ? index > d->animals : index > 0);
            }
            if (at + ROW - 4 > bottom) {
                break; /* a window too short for the page: its keys still work */
            }
            draw_row(ui, c, left, at, width, &d->rows[r], r, r == d->focus);
            at += ROW;
        }
        if (d->page == d->pages - 1 && d->families == 0 && at + LINE <= bottom) {
            empty_section(c, left, at, width, true);
        }
    }
    int fx = left;
    if (d->pages > 1) {
        if (d->page > 0) {
            fx += button(ui, c, fx, bottom, width / 5, UI_KEY_FAV_PREV, T(PREV),
                         T(PREVIOUS_PAGE_LEFT), false) + PAD;
        }
        if (d->page < d->pages - 1) {
            fx += button(ui, c, fx, bottom, width / 5, UI_KEY_FAV_NEXT, T(NEXT),
                         T(NEXT_PAGE_RIGHT), false) + PAD;
        }
        lang_write(words, sizeof(words), PAGE_N_OF_N, d->page + 1, d->pages);
        line(c, fx, bottom + 2, width / 3, words, PALETTE_TEXT_DIM);
        fx += width / 3;
    }
    if (left + width - fx > 2 * PAD) {
        button(ui, c, fx, bottom, left + width - fx, UI_KEY_FAV_CLOSE, T(CLOSE),
               T(CLOSE_I_OR_ESC), d->total == 0);
    }
}
