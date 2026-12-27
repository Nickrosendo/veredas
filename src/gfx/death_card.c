#include "death_card.h"

#include <stdio.h>
#include <string.h>

#include "chronicle.h" /* name_from_id */
#include "palette.h"
#include "plural.h"
#include "text.h"

/* The full card's measures, in pixels: the air inside its edge, the dead
 * animal's picture box (the text beside it), the heir's, and the gaps. */
enum {
    PAD = 8,
    PORT_W = 120,
    PORT_H = 88,
    HEIR_W = 72,
    HEIR_H = 52,
    GAP = 6,
    BUTTON_PAD = 4, /* ui.c's air each side of a button's words */
    HINT_GAP = 10,  /* between a button's words and its key */
    NAME_SCALE = 2,
    SMALL_PAD = 6,
    SMALL_GAP = 2, /* between the compact card's two rows of buttons */
};

static uint32_t px(Colour k)
{
    return canvas_rgb(k.r, k.g, k.b);
}

int death_card_width(int view_w)
{
    int w = view_w - 2 * PAD;
    return w < DEATH_CARD_MAX_W ? w : DEATH_CARD_MAX_W;
}

int death_card_height(DeathCardSize size, bool killer)
{
    if (size == DEATH_CARD_COMPACT) {
        /* name, a line, the status, the row of buttons */
        return SMALL_PAD + NAME_SCALE * TEXT_H + 2 + 2 * TEXT_H + 4 + UI_BUTTON_H +
               SMALL_PAD + (killer ? UI_BUTTON_H + SMALL_GAP : 0);
    }
    /* picture and words, a rule, the heir, the buttons */
    return PAD + PORT_H + 2 * GAP + 1 + HEIR_H + GAP + UI_BUTTON_H + PAD +
           (killer ? UI_BUTTON_H + GAP : 0);
}

/* One line of words cut to w pixels. */
static void words(Canvas *c, int x, int y, int w, const char *text, Colour k)
{
    char visible[128];
    text_cut(text, w, visible, sizeof(visible));
    text_draw(c, x, y, visible, px(k));
}

/* A button, the given width at least: its words on the left and, when hint
 * is not NULL, its key on the right, dimmer, so the key is seen without a
 * hover. Returns its width. */
static int button(Ui *ui, Canvas *c, int x, int y, int w, int key, const char *word,
                  const char *hint, const char *tip, bool pressed)
{
    int hint_w = hint != NULL ? text_width(hint) + HINT_GAP : 0;
    char visible[96];
    text_cut(word, w - 2 * BUTTON_PAD - hint_w, visible, sizeof(visible));
    int drawn = ui_button_sized(ui, c, x, y, w, &(UiButton){
        .icon = -1, .word = visible, .tip = tip, .key = key, .pressed = pressed,
    });
    if (hint != NULL) {
        text_draw(c, x + drawn - BUTTON_PAD - text_width(hint), y + (UI_BUTTON_H - TEXT_H) / 2,
                  hint, px(PALETTE_TEXT_DIM));
    }
    return drawn;
}

/* The width a button needs for its words, and its key when hint is set. */
static int needs(const char *word, const char *hint)
{
    return text_width(word) + 2 * BUTTON_PAD + (hint != NULL ? text_width(hint) + HINT_GAP : 0);
}

/* What Follow offers: the first child, else a living member of its family.
 * Writes the button's words and tip and returns its key, or UI_NONE when
 * there is nobody to offer. */
static int follow_offer(const StoryWatchDraw *watch, char *word, size_t word_len,
                        char *tip, size_t tip_len)
{
    if (watch->children.count > 0) {
        char child[16];
        name_from_id(watch->children.children[0].id, child, sizeof(child));
        snprintf(word, word_len, "Follow %s", child);
        snprintf(tip, tip_len, "follow this child (Enter)");
        return UI_KEY_WATCH_CHILD_FIRST;
    }
    if (watch->family.state == WATCH_LIVING) {
        char member[16], family[16];
        name_from_id(watch->family.target_id, member, sizeof(member));
        name_from_id(watch->family.lineage, family, sizeof(family));
        snprintf(word, word_len, "Follow %s (%s family)", member, family);
        snprintf(tip, tip_len, "follow %s from family (Enter)", member);
        return UI_KEY_WATCH_FAMILY;
    }
    return UI_NONE;
}

/* The killer's row, w wide: "Follow <name> (the killer)" and its key. */
static void killer_row(Ui *ui, Canvas *c, int x, int y, int w, const StoryWatchDraw *watch)
{
    char word[64];
    story_watch_killer_words(watch->killer.id, word, sizeof(word));
    button(ui, c, x, y, w, UI_KEY_WATCH_KILLER, word, "a", "follow the killer (a)", false);
}

/* The bottom row: "All <n> children" (y) when more than one lives, then
 * "Back to world" (Esc) to the right edge. */
static void footer(Ui *ui, Canvas *c, int x, int y, int w, const StoryWatchDraw *watch,
                   bool short_words)
{
    int at = x;
    int living = watch->children.living_count;
    if (living > 1) {
        char all[48];
        if (short_words) {
            snprintf(all, sizeof(all), "Children");
        } else {
            snprintf(all, sizeof(all), "All %d %s", living,
                     plural(living, "child", "children"));
        }
        at += button(ui, c, at, y, w / 2 - GAP / 2, UI_KEY_WATCH_CHILDREN, all, "y",
                     "all living children (y)", false) + GAP;
    }
    button(ui, c, at, y, x + w - at, UI_KEY_WATCH_DISMISS,
           short_words ? "Back" : "Back to world", "Esc", "back to world (Esc)", false);
}

/* The dead animal's picture in its box: its body, else its family's
 * sample, else nothing. */
static void dead_picture(Scene *sc, Canvas *c, const Sim *s, const DeathCard *card, int x,
                         int y, int w, int h)
{
    if (sc == NULL || s == NULL) {
        return;
    }
    if (card->body != NULL) {
        scene_draw_portrait(sc, c, s, card->body, true, card->body_ms, 3, x, y, w, h);
    } else if (card->sample != NULL) {
        scene_draw_portrait_sample(sc, c, card->sample, card->lineage, 3, x, y, w, h);
    }
}

static void draw_full(Ui *ui, Scene *sc, Canvas *c, const Sim *s, int x, int y, int w,
                      const DeathCard *card)
{
    const StoryWatchDraw *watch = card->watch;
    int left = x + PAD, right = x + w - PAD;
    int top = y + PAD;
    /* The dead animal: its picture, and beside it the name, large, how it
     * died and a line from its life. */
    /* With no picture to show (a restored decision whose body and family
     * are gone), no empty frame: the words start at the left. */
    int tx = left + 2;
    if (sc != NULL && s != NULL && (card->body != NULL || card->sample != NULL)) {
        ui_box(c, left, top, PORT_W, PORT_H, px(PALETTE_TEXT_BACKGROUND),
               px(PALETTE_BUTTON_EDGE));
        dead_picture(sc, c, s, card, left + 1, top + 1, PORT_W - 2, PORT_H - 2);
        tx = left + PORT_W + PAD + 2;
    }
    int tw = right - tx;
    char name[32];
    text_cut(card->name, tw / NAME_SCALE, name, sizeof(name));
    /* Three lines under the name fill the picture's height exactly, so the
     * air goes when its young hold a grudge. */
    bool grudge = card->grudge != NULL && card->grudge[0] != '\0';
    int air = grudge ? 0 : 6;
    int line = top + air + NAME_SCALE * TEXT_H + (grudge ? 4 : 6);
    text_draw_scaled(c, tx, top + air, name, px(PALETTE_TEXT), NAME_SCALE);
    words(c, tx, line, tw, card->how, PALETTE_TEXT);
    words(c, tx, line + TEXT_H + 2, tw, card->life, PALETTE_TEXT_DIM);
    if (grudge) {
        words(c, tx, line + 2 * (TEXT_H + 2), tw, card->grudge, PALETTE_TEXT);
    }
    /* A rule between the life ended and the one offered. */
    int rule = top + PORT_H + GAP;
    canvas_rect(c, left, rule, right - left, 1, px(PALETTE_BUTTON_EDGE));
    /* The heir: its picture, Follow, and what time does next. */
    int hy = rule + 1 + GAP;
    int bx = left;
    if (card->heir != NULL && sc != NULL && s != NULL) {
        ui_box(c, left, hy, HEIR_W, HEIR_H, px(PALETTE_TEXT_BACKGROUND),
               px(PALETTE_BUTTON_EDGE));
        scene_draw_portrait(sc, c, s, card->heir, false, card->body_ms, 2, left + 1, hy + 1,
                            HEIR_W - 2, HEIR_H - 2);
        bx = left + HEIR_W + PAD;
    }
    char word[64], tip[UI_TIP_LEN];
    int key = follow_offer(watch, word, sizeof(word), tip, sizeof(tip));
    int line_y = hy + 4 + UI_BUTTON_H + 6;
    if (key != UI_NONE) {
        button(ui, c, bx, hy + 4, right - bx, key, word, "Enter", tip, true);
    } else {
        words(c, bx, hy + 6, right - bx, "No living children", PALETTE_TEXT);
    }
    words(c, bx, line_y, right - bx, watch->status, PALETTE_TEXT_DIM);
    int row_y = hy + HEIR_H + GAP;
    if (watch->killer.present) {
        killer_row(ui, c, left, row_y, right - left, watch);
        row_y += UI_BUTTON_H + GAP;
    }
    footer(ui, c, left, row_y, right - left, watch, false);
}

static void draw_compact(Ui *ui, Canvas *c, int x, int y, int w, const DeathCard *card)
{
    const StoryWatchDraw *watch = card->watch;
    int left = x + SMALL_PAD, width = w - 2 * SMALL_PAD;
    int top = y + SMALL_PAD;
    char name[32];
    text_cut(card->name, width / NAME_SCALE, name, sizeof(name));
    int after = text_draw_scaled(c, left, top, name, px(PALETTE_TEXT), NAME_SCALE);
    /* How it died beside the name when it fits, else under it with the life. */
    char line[160];
    int line_y = top + NAME_SCALE * TEXT_H + 2;
    if (after + 8 + text_width(card->how) <= left + width) {
        text_draw(c, after + 8, top + NAME_SCALE * TEXT_H - TEXT_H - 2, card->how,
                  px(PALETTE_TEXT));
        snprintf(line, sizeof(line), "%s", card->life);
    } else {
        snprintf(line, sizeof(line), card->life[0] != '\0' ? "%s. %s" : "%s%s", card->how,
                 card->life);
    }
    if (card->grudge != NULL && card->grudge[0] != '\0') {
        size_t used = strlen(line);
        snprintf(line + used, sizeof(line) - used, "%s%s", used > 0 ? ". " : "", card->grudge);
    }
    words(c, left, line_y, width, line, PALETTE_TEXT);
    words(c, left, line_y + TEXT_H, width, watch->status, PALETTE_TEXT_DIM);
    /* One row: Follow, then Children and Back, keys shown when they fit. */
    int row_y = line_y + 2 * TEXT_H + 4;
    char word[64], tip[UI_TIP_LEN];
    int key = follow_offer(watch, word, sizeof(word), tip, sizeof(tip));
    bool all = watch->children.living_count > 1;
    int rest = (all ? needs("Children", "y") + GAP : 0) + needs("Back", "Esc");
    int at = left;
    if (key != UI_NONE) {
        int fw = width - rest - GAP;
        bool hint = fw >= needs(word, "Enter");
        at += button(ui, c, at, row_y, fw, key, word, hint ? "Enter" : NULL, tip, true) + GAP;
    }
    footer(ui, c, at, row_y, left + width - at, watch, true);
    if (watch->killer.present) {
        killer_row(ui, c, left, row_y + UI_BUTTON_H + SMALL_GAP, width, watch);
    }
}

void death_card_draw(Ui *ui, Scene *sc, Canvas *c, const Sim *s, int x, int y, int w,
                     DeathCardSize size, const DeathCard *card)
{
    int h = death_card_height(size, card->watch->killer.present);
    /* A second edge just inside the first: the card has more weight than a
     * panel, so it stands out from a busy map. */
    ui_box(c, x, y, w, h, px(PALETTE_TEXT_BACKGROUND), px(PALETTE_BUTTON_EDGE));
    canvas_rect(c, x + 2, y + 2, w - 4, 1, px(PALETTE_TEXT_DIM));
    canvas_rect(c, x + 2, y + h - 3, w - 4, 1, px(PALETTE_TEXT_DIM));
    canvas_rect(c, x + 2, y + 2, 1, h - 4, px(PALETTE_TEXT_DIM));
    canvas_rect(c, x + w - 3, y + 2, 1, h - 4, px(PALETTE_TEXT_DIM));
    ui_add_hit(ui, x, y, w, h, UI_KEY_BLOCK);
    if (size == DEATH_CARD_COMPACT) {
        draw_compact(ui, c, x, y, w, card);
    } else {
        draw_full(ui, sc, c, s, x, y, w, card);
    }
}
