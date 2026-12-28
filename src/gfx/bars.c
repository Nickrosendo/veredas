#include "bars.h"

#include <stdio.h> /* snprintf */

#include "icons.h"
#include "palette.h"
#include "panel.h"   /* panel_format_count */
#include "lang.h"
#include "utf8.h"
#include "weather.h" /* WEATHER_ */
#include "years.h"   /* SEASON_ */
#include "text.h"

#define EDGE 2        /* air at the bar's two ends */
#define BUTTON_GAP 2  /* between buttons of one group */
#define GROUP_GAP 10  /* between groups */
#define LABEL_PAD 4   /* each side of the speed's "2/s" */
#define MAX_ITEMS 24

enum { GROUP_WATCH, GROUP_SANDBOX, GROUP_RIGHT };

/*
 * One thing on the bar: a button, or (label) the speed's words between its
 * - and + buttons, which are not a button. keep orders what goes when the
 * window is too narrow: the lowest keep goes first.
 */
typedef struct {
    UiButton b;
    int group;
    int keep;
    bool label;
    bool shown; /* still on the bar after the narrowing */
} Item;

typedef struct {
    Item items[MAX_ITEMS];
    int n;
} Items;

static void add(Items *list, int group, int keep, UiButton b)
{
    if (list->n >= MAX_ITEMS) {
        return;
    }
    /* A compound literal, (Item){...}, is an unnamed struct value built on the
     * spot; assigning it copies every field. Fields not named become 0. */
    list->items[list->n++] = (Item){.b = b, .group = group, .keep = keep,
                                    .shown = true};
}

/* The buttons for this state, left to right. The strings are literals or
 * live in speed_word, which the caller keeps alive while the bar is drawn. */
static void list_items(Items *list, const BottomState *st, char *speed_word)
{
    list->n = 0;
    add(list, GROUP_WATCH, 100,
        (UiButton){st->paused ? ICON_PLAY : ICON_PAUSE, st->paused ? T(PLAY) : T(PAUSE),
                   st->paused ? T(PLAY_SPACE) : T(PAUSE_SPACE), ' ', false,
                   st->paused, false});
    add(list, GROUP_WATCH, 55,
        (UiButton){ICON_SLOWER, NULL, T(SLOWER), '-', false, false, false});
    add(list, GROUP_WATCH, 50, (UiButton){-1, speed_word, NULL, UI_NONE, false, false, false});
    list->items[list->n - 1].label = true;
    add(list, GROUP_WATCH, 55,
        (UiButton){ICON_FASTER, NULL, T(FASTER), '+', false, false, false});
    add(list, GROUP_WATCH, 30,
        (UiButton){ICON_ZOOM_OUT, NULL, T(ZOOM_OUT), '[', false, false, false});
    add(list, GROUP_WATCH, 30,
        (UiButton){ICON_ZOOM_IN, NULL, T(ZOOM_IN), ']', false, false, false});
    /* The level keys, beside the zoom: dim where there is no level that way. */
    add(list, GROUP_WATCH, 29,
        (UiButton){ICON_LEVEL_UP, NULL, T(LEVEL_UP_OR_PAGE_UP), ',', !st->level_up,
                   false, false});
    add(list, GROUP_WATCH, 29,
        (UiButton){ICON_LEVEL_DOWN, NULL, T(LEVEL_DOWN_UNDER_THE_WATER_OR_PAGE),
                   '.', !st->level_down, false, false});
    add(list, GROUP_WATCH, 58,
        (UiButton){ICON_STORY, T(STORY), T(LIFE_STORY_L), 'l', false, false, false});
    add(list, GROUP_WATCH, 57,
        (UiButton){ICON_NOTICES, T(NOTICES), T(NOTICES_E), 'e', false, false, false});
    add(list, GROUP_WATCH, 40,
        (UiButton){ICON_CAMERA, T(CAMERA), T(CAMERA_PICKS_WHO_TO_FOLLOW_F), 'f',
                   false, st->look_on, false});
    add(list, GROUP_WATCH, 20,
        (UiButton){ICON_JUMP, T(NEXT_2), T(FOLLOW_THE_NEXT_INTERESTING_ANIMAL_J), 'j',
                   false, false, false});
    if (st->sandbox) {
        add(list, GROUP_SANDBOX, 80,
            (UiButton){ICON_TRAIT, T(GIVE_TRAIT),
                       st->following ? T(GIVE_A_TRAIT_G)
                                     : T(GIVE_A_TRAIT_G_FOLLOW_AN_ANIMAL),
                       'g', st->demo || !st->following, false, true});
        add(list, GROUP_SANDBOX, 79,
            (UiButton){ICON_WEATHER, T(WEATHER), T(WEATHER_W), 'w', false, false, true});
        add(list, GROUP_SANDBOX, 70,
            (UiButton){ICON_SKIP, T(SKIP), T(SKIP_AHEAD_K), 'k', st->demo, false, true});
        add(list, GROUP_SANDBOX, 69,
            (UiButton){ICON_BRANCH, st->split ? T(KEEP_THIS) : T(BRANCH),
                       st->split ? T(KEEP_THIS_BRANCH_X_TWICE) : T(SPLIT_IN_TWO_X),
                       'x', st->demo, false, true});
        if (st->split) {
            add(list, GROUP_SANDBOX, 68,
                (UiButton){ICON_OTHER_BRANCH, T(OTHER), T(OTHER_BRANCH_TAB), '\t',
                           false, false, true});
            add(list, GROUP_SANDBOX, 67,
                (UiButton){ICON_COMPARE, T(COMPARE), T(COMPARE_THE_BRANCHES_V), 'v',
                           false, false, true});
        }
        add(list, GROUP_SANDBOX, 60,
            (UiButton){ICON_NEW_START, T(NEW_START), T(NEW_START_U), 'u', st->demo,
                       false, true});
    }
    add(list, GROUP_RIGHT, 95,
        (UiButton){st->sandbox ? ICON_MODE_SANDBOX : ICON_MODE_WATCH,
                   st->sandbox ? T(SANDBOX_DOCUMENTARY) : T(DOCUMENTARY_SANDBOX),
                   st->sandbox ? T(SWITCH_TO_DOCUMENTARY_M) : T(SWITCH_TO_SANDBOX_M),
                   'm', false, false, st->sandbox});
    if (st->has_sound) {
        add(list, GROUP_RIGHT, 59,
            (UiButton){st->silent ? ICON_SOUND_OFF : ICON_SOUND, T(SOUND),
                       st->silent ? T(SOUND_IS_MUTED_OPEN_TO_UNMUTE_P)
                                  : T(VOLUMES_MUTE_MUSIC_OR_EFFECTS_P),
                       UI_KEY_SOUND, false, st->sound_open, false});
    }
    add(list, GROUP_RIGHT, 85,
        (UiButton){ICON_WORLD, T(WORLD), T(WORLD_NEW_CODE_SAVE_QUIT), UI_KEY_WORLD_MENU,
                   false, st->world_menu_open, false});
    add(list, GROUP_RIGHT, 90,
        (UiButton){ICON_HELP, NULL, T(EVERY_KEY), '?', false, false, false});
    if (st->menu_open) {
        /* A Sandbox menu takes every key while open: nothing on the bar would
         * do what it says, so it is dim and says so when clicked. But sound's
         * keys work on every screen, so its button does too. */
        for (int i = 0; i < list->n; i++) {
            if (!list->items[i].label && list->items[i].b.key != UI_KEY_SOUND) {
                list->items[i].b.dim = true;
                list->items[i].b.key = UI_KEY_MENU_FIRST;
            }
        }
    }
}

/* An item's width with or without its word. */
static int item_width(const Item *it, bool words)
{
    if (it->label) {
        return text_width(it->b.word) + 2 * LABEL_PAD;
    }
    UiButton b = it->b; /* a copy: changing its word leaves the list alone */
    if (!words && b.icon >= 0) {
        b.word = NULL;
    }
    return ui_button_width(&b);
}

/* The width the shown items of one side take: the left groups, or the right. */
static int side_width(const Items *list, bool right, bool words)
{
    int w = 0, last_group = -1;
    for (int i = 0; i < list->n; i++) {
        const Item *it = &list->items[i];
        if (!it->shown || (it->group == GROUP_RIGHT) != right) {
            continue;
        }
        if (last_group >= 0) {
            w += it->group == last_group ? BUTTON_GAP : GROUP_GAP;
        }
        w += item_width(it, words);
        last_group = it->group;
    }
    return w;
}

static bool fits(const Items *list, int w, bool words)
{
    return EDGE + side_width(list, false, words) + GROUP_GAP +
               side_width(list, true, words) + EDGE <= w;
}

/* Hides the shown item with the lowest keep. False when none is left to hide
 * but the last few, which always stay. */
static bool hide_least_needed(Items *list)
{
    int least = -1;
    for (int i = 0; i < list->n; i++) {
        const Item *it = &list->items[i];
        if (it->shown && it->keep < 90 &&
            (least < 0 || it->keep < list->items[least].keep)) {
            least = i;
        }
    }
    if (least < 0) {
        return false;
    }
    list->items[least].shown = false;
    return true;
}

/* Draws the shown items of one side from x, returning the x after them. */
static int draw_side(Ui *u, Canvas *c, int x, int y, const Items *list, bool right,
                     bool words)
{
    int last_group = -1;
    for (int i = 0; i < list->n; i++) {
        const Item *it = &list->items[i];
        if (!it->shown || (it->group == GROUP_RIGHT) != right) {
            continue;
        }
        if (last_group >= 0) {
            x += it->group == last_group ? BUTTON_GAP : GROUP_GAP;
        }
        last_group = it->group;
        if (it->label) {
            text_draw(c, x + LABEL_PAD, y + (UI_BUTTON_H - TEXT_H) / 2, it->b.word,
                      canvas_rgb(PALETTE_BUTTON_TEXT.r, PALETTE_BUTTON_TEXT.g,
                                 PALETTE_BUTTON_TEXT.b));
            x += item_width(it, words);
            continue;
        }
        UiButton b = it->b;
        if (!words && b.icon >= 0) {
            b.word = NULL;
        }
        x += ui_button(u, c, x, y, &b);
    }
    return x;
}

void bar_bottom_draw(Ui *u, Canvas *c, int y, int w, const BottomState *st)
{
    canvas_rect(c, 0, y, w, UI_BAR_H,
                canvas_rgb(PALETTE_TEXT_BACKGROUND.r, PALETTE_TEXT_BACKGROUND.g,
                           PALETTE_TEXT_BACKGROUND.b));
    char speed_word[16];
    lang_write(speed_word, sizeof(speed_word), TICKS_A_SECOND, st->speed);
    /* static: an Items is ~2 KB, fine on the stack too, but this keeps the
     * frame's stack small in the browser, whose stack is 1 MB. */
    static Items list;
    list_items(&list, st, speed_word);
    bool words = fits(&list, w, true);
    while (!words && !fits(&list, w, false) && hide_least_needed(&list)) {
        /* each pass hides one more button */
    }
    int top = y + (UI_BAR_H - UI_BUTTON_H) / 2;
    draw_side(u, c, EDGE, top, &list, false, words);
    if (fits(&list, w, words)) {
        draw_side(u, c, w - EDGE - side_width(&list, true, words), top, &list, true,
                  words);
    }
}

static UiButton continue_button(int room, bool save_available)
{
    UiButton b = {-1, T(CONTINUE_LATEST_SAVE_D),
                  save_available ? T(CONTINUE_LATEST_SAVE_D)
                                 : T(NO_SAVE_FOUND_IN_THE_WORLD_PRESS),
                  UI_KEY_CONTINUE, !save_available, false, false};
    if (ui_button_width(&b) > room) {
        b.word = T(CONTINUE_D);
    }
    return b;
}

void bar_continue_draw(Ui *u, Canvas *c, int x, int y, int w,
                       bool save_available)
{
    UiButton b = continue_button(w, save_available);
    ui_button(u, c, x + (w - ui_button_width(&b)) / 2, y, &b);
}

void bar_world_menu_draw(Ui *u, Canvas *c, int right_x, int bottom_y, bool page,
                         bool replay, bool save_available, bool has_sound)
{
    UiButton rows[] = {
        {-1, T(NEW_WORLD), T(A_NEW_WORLD_ASKS_FIRST_R), 'r', false, false, false},
        {-1, T(COPY_CODE), T(COPY_THIS_WORLDS_CODE_C), 'c', false, false, false},
        {-1, T(OPEN_CODE), T(OPEN_A_WORLDS_CODE_ASKS_FIRST_O), 'o', false, false, false},
        {-1, T(FAVOURITES_2), T(FAVOURITE_ANIMALS_AND_FAMILIES_I), UI_KEY_FAVOURITES,
         false, false, false},
        {-1, T(SOUND), T(VOLUMES_MUTE_MUSIC_OR_EFFECTS_P), UI_KEY_SOUND, false, false, false},
        {-1, T(LANGUAGE), T(THE_GAMES_LANGUAGE), UI_KEY_LANGUAGE, false, false, false},
        {-1, T(SAVE), T(SAVE_S), 's', false, false, false},
        {-1, T(QUIT), T(QUIT_Q), 'q', false, false, false},
    };
    int n = 0;
    for (int i = 0; i < (int)(sizeof(rows) / sizeof(rows[0])); i++) {
        bool file = rows[i].key == 's' || rows[i].key == 'q';
        if (!(page && file) && (has_sound || rows[i].key != UI_KEY_SOUND)) {
            rows[n++] = rows[i]; /* moved up over the rows left out */
        }
    }
    bool show_continue = !page && !replay;
    UiButton resume = continue_button(right_x - 8, save_available);
    int widest = 0;
    for (int i = 0; i < n; i++) {
        int bw = ui_button_width(&rows[i]);
        widest = bw > widest ? bw : widest;
    }
    if (show_continue && ui_button_width(&resume) > widest) {
        widest = ui_button_width(&resume);
    }
    int box_w = widest + 8;
    int box_h = (n + (int)show_continue) * (UI_BUTTON_H + 2) + 6;
    int x = right_x - box_w, y = bottom_y - box_h;
    /* A window shorter than the menu: it keeps its top on screen and runs
     * down over the bar, drawn after the bar so its rows win; what is still
     * below the window's edge is cut off, and its keys still work. */
    if (x < 0) {
        x = 0;
    }
    if (y < 0) {
        y = 0;
    }
    /* The background first: a click between the rows stops here. */
    ui_add_hit(u, x, y, box_w, box_h, UI_KEY_BLOCK);
    ui_box(c, x, y, box_w, box_h,
           canvas_rgb(PALETTE_TEXT_BACKGROUND.r, PALETTE_TEXT_BACKGROUND.g,
                      PALETTE_TEXT_BACKGROUND.b),
           canvas_rgb(PALETTE_BUTTON_EDGE.r, PALETTE_BUTTON_EDGE.g,
                      PALETTE_BUTTON_EDGE.b));
    int row_y = y + 4;
    for (int i = 0; i < n; i++) {
        if (i == 3 && show_continue) {
            ui_button_sized(u, c, x + 4, row_y, widest, &resume);
            row_y += UI_BUTTON_H + 2;
        }
        ui_button_sized(u, c, x + 4, row_y, widest, &rows[i]);
        row_y += UI_BUTTON_H + 2;
    }
}

/* ---- The top line ---------------------------------------------------- */

#define BOX_PAD 4
#define MIN_NOTICE_W 40 /* a notice narrower than this is not worth showing */

typedef struct {
    Colour fill, edge, ink;
} BoxLook;

static uint32_t px_of(Colour k)
{
    return canvas_rgb(k.r, k.g, k.b);
}

static int box_width(int icon, const char *text)
{
    return 2 * BOX_PAD + (icon >= 0 ? ICON_SIZE + BOX_PAD : 0) + text_width(text);
}

/*
 * A box at x with an icon (or -1) and text, cut with "..." so the box is at
 * most max_w wide. Returns its width, 0 when not even the icon and "..." fit:
 * nothing is drawn then.
 */
static int top_box(Canvas *c, int x, int icon, const char *text, BoxLook look,
                   int max_w)
{
    char cut[256];
    int room = max_w - box_width(icon, "");
    if (room <= 0) {
        return 0;
    }
    text_cut(text, room, cut, sizeof(cut));
    if (cut[0] == '\0' && text[0] != '\0') {
        return 0;
    }
    int w = box_width(icon, cut);
    int y = (UI_BAR_H - UI_BUTTON_H) / 2;
    ui_box(c, x, y, w, UI_BUTTON_H, px_of(look.fill), px_of(look.edge));
    int at = x + BOX_PAD;
    if (icon >= 0) {
        icon_draw(c, at, y + (UI_BUTTON_H - ICON_SIZE) / 2, icon);
        at += ICON_SIZE + BOX_PAD;
    }
    text_draw(c, at, y + (UI_BUTTON_H - TEXT_H) / 2, cut, px_of(look.ink));
    return w;
}

void bar_animals_text(int animals, char *out, size_t size)
{
    char count[32];
    panel_format_count(count, sizeof(count), animals);
    /* The count goes in twice: as text, with its thousands marked, and as the
     * number the plural goes by. */
    lang_write(out, size, A_COUNT_OF_ANIMALS, count, animals);
}

static int weather_icon(int kind)
{
    switch (kind) {
    case WEATHER_DROUGHT:
        return ICON_DROUGHT;
    case WEATHER_HARD_WINTER:
        return ICON_HARD_WINTER;
    case WEATHER_WARM_YEAR:
        return ICON_WARM_YEAR;
    default:
        return -1;
    }
}

void bar_follow_text(const char *name, bool by_camera, char *out, size_t size)
{
    if (by_camera) {
        lang_write(out, size, CAMERA_ON_X, name);
    } else {
        lang_write(out, size, FOLLOWING_X, name);
    }
}

void bar_top_draw(Ui *u, Canvas *c, int w, const TopState *st)
{
    (void)u; /* nothing on the top line is a button (yet); kept for the shape */
    canvas_rect(c, 0, 0, w, UI_BAR_H, px_of(PALETTE_TEXT_BACKGROUND));
    BoxLook plain = {PALETTE_TEXT_BACKGROUND, PALETTE_BUTTON_EDGE, PALETTE_BUTTON_TEXT};
    BoxLook mode = {PALETTE_BUTTON_FILL, PALETTE_BUTTON_EDGE, PALETTE_BUTTON_TEXT};
    if (st->sandbox) {
        mode.fill = PALETTE_SANDBOX_FILL;
        mode.edge = PALETTE_SANDBOX_EDGE;
    }
    BoxLook yellow = {{0x4a, 0x3c, 0x0c}, {0xe0, 0xc0, 0x40}, {0xff, 0xe0, 0x70}};
    BoxLook sky = {{0x16, 0x3a, 0x3a}, {0x5a, 0xb0, 0xa8}, {0xd8, 0xf4, 0xf0}};

    /* The followed animal's box at the right end first, so the rest knows
     * where it must stop. */
    char text[300];
    int right = w - EDGE;
    if (st->following[0] != '\0') {
        bar_follow_text(st->following, st->by_camera, text, sizeof(text));
        int fw = box_width(-1, text);
        if (fw <= w - 2 * EDGE) {
            right -= fw;
            top_box(c, right, -1, text, plain, fw);
            right -= BUTTON_GAP;
        }
    }
    /* The counter next, left of it: it belongs at the edge with the other
     * thing that is not about the world, and it must not move as notices come
     * and go, or it would be hard to read. */
    if (st->fps[0] != '\0') {
        int pw = box_width(-1, st->fps);
        if (pw <= right - EDGE) {
            right -= pw;
            top_box(c, right, -1, st->fps, plain, pw);
            right -= BUTTON_GAP;
        }
    }
    int x = EDGE;
    int drawn;
    drawn = top_box(c, x, st->sandbox ? ICON_MODE_SANDBOX : ICON_MODE_WATCH,
                    st->sandbox ? T(SANDBOX) : T(DOCUMENTARY), mode, right - x);
    x += drawn > 0 ? drawn + BUTTON_GAP : 0;

    static const int SEASONS[SEASON_COUNT] = {T_SPRING_2, T_SUMMER_2, T_AUTUMN_2,
                                                      T_WINTER_2};
    int season = st->season >= 0 && st->season < SEASON_COUNT ? st->season : 0;
    /* PRId64 would be the exact way to print an int64_t; a year fits a long
     * long, which "%lld" prints on every system. */
    lang_write(text, sizeof(text), YEAR_SEASON, (long long)st->year,
               lang_text(SEASONS[season]));
    drawn = top_box(c, x, ICON_SPRING + season, text, plain, right - x);
    x += drawn > 0 ? drawn + BUTTON_GAP : 0;

    bar_animals_text(st->animals, text, sizeof(text));
    drawn = top_box(c, x, ICON_ANIMALS, text, plain, right - x);
    x += drawn > 0 ? drawn + BUTTON_GAP : 0;

    if (st->game_over) {
        drawn = top_box(c, x, -1, T(GAME_OVER), yellow, right - x);
    } else if (st->paused) {
        drawn = top_box(c, x, ICON_PAUSE, T(PAUSED), yellow, right - x);
    } else {
        if (st->real_speed > 0) {
            lang_write(text, sizeof(text), TICKS_A_SECOND_ONLY, st->speed, st->real_speed);
        } else {
            lang_write(text, sizeof(text), TICKS_A_SECOND, st->speed);
        }
        drawn = top_box(c, x, -1, text, plain, right - x);
    }
    x += drawn > 0 ? drawn + BUTTON_GAP : 0;

    if (st->level[0] != '\0') {
        BoxLook deep = {{0x10, 0x2c, 0x3a}, {0x4a, 0x9a, 0xc0}, {0xd0, 0xec, 0xf8}};
        drawn = top_box(c, x, ICON_LEVEL_DOWN, st->level, deep, right - x);
        x += drawn > 0 ? drawn + BUTTON_GAP : 0;
    }
    if (st->split) {
        lang_write(text, sizeof(text), BRANCH_N_OF_2, st->branch);
        drawn = top_box(c, x, ICON_OTHER_BRANCH, text, mode, right - x);
        x += drawn > 0 ? drawn + BUTTON_GAP : 0;
    }
    if (st->weather_kind != WEATHER_NONE && st->weather_label[0] != '\0') {
        drawn = top_box(c, x, weather_icon(st->weather_kind), st->weather_label, sky,
                        right - x);
        if (drawn > 0) {
            /* What is left of the event: a 2-pixel bar along the box's bottom
             * edge, inside it, emptying from the right. */
            float left = st->weather_left < 0.0f ? 0.0f
                       : st->weather_left > 1.0f ? 1.0f : st->weather_left;
            int inner = drawn - 2;
            int bar_y = (UI_BAR_H - UI_BUTTON_H) / 2 + UI_BUTTON_H - 3;
            canvas_rect(c, x + 1, bar_y, (int)((float)inner * left + 0.5f), 2,
                        px_of(sky.edge));
            x += drawn + BUTTON_GAP;
        }
    }
    if (st->notice[0] != '\0' && right - x >= MIN_NOTICE_W) {
        top_box(c, x, -1, st->notice, plain, right - x);
    }
}
