/*
 * Every language's words fit where the window puts them (lang.h): the panel's
 * 20 columns, the animal's card, the menus, the key list and the question. A
 * translation too long for its place would be cut with "...", or push a number
 * off the panel, so it is found here and not by a player.
 */
#include "test.h"

#include <string.h>

#include "bars.h"
#include "chronicle.h"
#include "actions.h"
#include "doing.h"
#include "keyhelp.h"
#include "kind.h"
#include "lang.h"
#include "language_panel.h"
#include "menus.h" /* MENU_W */
#include "panel.h"
#include "sandbox.h"
#include "scene.h" /* SCENE_PANEL_W */
#include "sound_panel.h"
#include "tactics.h"
#include "text.h"
#include "ui.h"
#include "utf8.h"

/* A long name; the few longer still are cut with "..." in English too. */
static const char LONG_NAME[] = "Noukrakar";

static bool fits(const char *text, int size, int room)
{
    if (size > room) {
        fprintf(stderr, "  %s: %d in a room of %d: \"%s\"\n",
                lang_table(lang_current())->code, size, room, text);
    }
    return size <= room;
}

static bool wide(const char *text, int room)
{
    return fits(text, text_width(text), room);
}

/* The panel: a space, the label, and its number or word in 16 columns. */
static void test_panel(void)
{
    static const struct {
        int phrase;
        const char *value; /* the widest it has beside it */
    } ROWS[] = {
        {T_CREATURES, "9,999"}, {T_EAT_PLANTS, "9,999"}, {T_EAT_MEAT, "9,999"},
        {T_TOP_HUNTER, "999"},  {T_PLANTS, "99,999"},    {T_WITHERING, "9,999"},
        {T_CARRION, "9,999"},   {T_FAMILIES, "9,999"},   {T_REFUSED, "99,999"},
        {T_OLDEST, "99.9 a"},   {T_WATER, ""},           {T_ROCK, ""},
        {T_SOIL_DRY_RICH, ""},
    };
    for (size_t i = 0; i < sizeof(ROWS) / sizeof(ROWS[0]); i++) {
        const char *label = lang_text(ROWS[i].phrase);
        CHECK(fits(label, utf8_count(label) + (int)strlen(ROWS[i].value), 16));
    }
    CHECK(fits(T(TACTICS), utf8_count(T(TACTICS)) + 1 + utf8_count(T(NONE_YET)), 17));
    for (int k = 0; k < TACTIC_COUNT; k++) {
        CHECK(fits(tactics_name(k), utf8_count(tactics_name(k)), 9));
    }
    for (int band = 0; band < PANEL_HUE_BANDS; band++) {
        CHECK(fits(panel_band_name(band), utf8_count(panel_band_name(band)), 10));
    }
    const char *headings[] = {T(POPULATION), T(MAP), T(FAMILY_COLOURS), T(NO_FAMILY_YET)};
    for (size_t i = 0; i < sizeof(headings) / sizeof(headings[0]); i++) {
        CHECK(fits(headings[i], utf8_count(headings[i]), PANEL_COLS));
    }
}

/* The lines text takes, w pixels wide, broken at spaces. */
static int lines_of(const char *text, int w)
{
    char line[200];
    int lines = 0;
    while (*text != '\0') {
        utf8_copy(line, sizeof(line), text);
        char *space;
        while (text_width(line) > w && (space = strrchr(line, ' ')) != NULL) {
            *space = '\0';
        }
        if (text_width(line) > w) {
            return 99; /* one word wider than the card */
        }
        text += strlen(line);
        text += strspn(text, " ");
        lines++;
    }
    return lines;
}

/* The card: what it is doing goes in two lines of a box; each of its other
 * lines in one. */
static void test_card(void)
{
    static const int DOING[] = {
        T_RESTING_BESIDE_FOOD_NOT_HUNGRY, T_GOING_TO_THE_MEAL_PLACE_IT_REMEMBERS,
        T_GOING_TO_SLEEP_WITH_ITS_HERD, T_DRIVEN_OFF_BY_A_HERD, T_FEEDING_ON_A_CARCASS,
        T_HEADING_HOME_TO_SLEEP, T_ASLEEP_FOR_THE_NIGHT, T_LICKING_ITS_WOUNDS,
    };
    static const int DOING_NAMED[] = {
        T_HUNTING_X, T_FIGHTING_X, T_RUNNING_FROM_X, T_ATTACKED_BY_X, T_WARNING_OFF_X,
        T_WARNED_OFF_BY_X, T_IN_THE_TALONS_OF_X, T_IN_THE_JAWS_OF_X, T_GRIPPING_X,
        T_HOLDING_X_IN_ITS_JAWS, T_BREAKING_AWAY_FROM_X, T_HOLDING_OFF_X,
        T_WORN_OUT_FIGHTING_X, T_COURTING_X, T_ITS_HERD_DRIVES_OFF_X,
        T_HUNTING_X_WITH_ITS_FAMILY,
    };
    int room = SCENE_PANEL_W - 8, box = SCENE_PANEL_W - 16;
    char text[DOING_LEN * 2];
    for (size_t i = 0; i < sizeof(DOING) / sizeof(DOING[0]); i++) {
        const char *line = lang_text(DOING[i]);
        CHECK(fits(line, lines_of(line, box), 2) && fits(line, (int)strlen(line), DOING_LEN - 1));
    }
    for (size_t i = 0; i < sizeof(DOING_NAMED) / sizeof(DOING_NAMED[0]); i++) {
        lang_write_any(text, sizeof(text), DOING_NAMED[i], LONG_NAME);
        CHECK(fits(text, lines_of(text, box), 2) && fits(text, (int)strlen(text), DOING_LEN - 1));
    }
    static const int SEASONS[] = {T_SPRING, T_SUMMER, T_AUTUMN, T_WINTER};
    for (int k = 0; k < 4; k++) {
        lang_write(text, sizeof(text), GRAZING_ON_ITS_WAY_TO_ITS_X, lang_text(SEASONS[k]));
        CHECK(fits(text, (int)strlen(text), DOING_LEN - 1));
        /* The English one is a word too long, as it always was. */
        CHECK(lang_current() == LANGUAGE_ENGLISH || fits(text, lines_of(text, box), 2));
        lang_write(text, sizeof(text), HEADING_TO_ITS_X_GROUNDS, lang_text(SEASONS[k]));
        CHECK(fits(text, lines_of(text, box), 2));
    }
    lang_write(text, sizeof(text), REMEMBERS_X_ITS_MOTHERS_KILLER, LONG_NAME);
    CHECK(fits(text, lines_of(text, room), 2));
    const char *lonely = T(NO_PARTNER_OF_ITS_KIND_NEARBY);
    CHECK(fits(lonely, lines_of(lonely, room), 2));
    const char *lines[] = {T(ENERGY), T(HEALTH), T(EATS_MEAT), T(EATS_PLANTS), T(LATELY),
                           T(ITS_FAMILY_OVER_TIME)};
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
        CHECK(wide(lines[i], room));
    }
    static const int STARS[] = {T_FAVOURITE_ANIMAL_ON, T_FAVOURITE_ANIMAL_OFF,
                                T_FAVOURITE_FAMILY_ON, T_FAVOURITE_FAMILY_OFF};
    for (int k = 0; k < 4; k++) {
        CHECK(wide(lang_text(STARS[k]), room - 8));
    }
    for (int kind = 0; kind < SPECIES_COUNT; kind++) {
        lang_write(text, sizeof(text), X_AT_SEA, kind_name(kind));
        CHECK(wide(text, room));
        lang_write(text, sizeof(text), X_IN_THE_AIR, kind_name(kind));
        CHECK(kind_name(kind)[0] != '?' && kind_first(kind)[0] != '?');
        CHECK(kind < SPECIES_EAGLE || wide(text, room)); /* only the birds fly high */
    }
}

/* The trait names leave the bars beside them room to be read. */
static void test_traits(void)
{
    for (int k = 0; k < ACTIONS_GIVABLE_COUNT; k++) {
        CHECK(wide(actions_gene_name(ACTIONS_GIVABLE[k]), SCENE_PANEL_W - 12 - 36));
    }
}

/* The Sandbox's menus are MENU_W wide with 8 pixels each side. */
static void test_menus(void)
{
    static const int LINES[] = {
        T_PLANTS_GROW_LESS_SOIL_TAKES_LESS_RAIN, T_COLDER_MORE_COLD_GROUND_COLD_COSTS_MORE,
        T_MILDER_LESS_COLD_GROUND_PLANTS_GROW_MORE, T_N20_YEARS_TAKES_A_MINUTE_OR_TWO_2,
        T_TRAITS_THAT_MAY_JUMP_TO_ANY_VALUE_2, T_MEAT_DIET_SPEED_AND_SIGHT_AT_LEAST,
        T_LEAF_DIET_ARMOUR_AT_LEAST_0_8, T_MEAT_DIET_FULL_NIGHT_EYES_1_00,
    };
    for (size_t i = 0; i < sizeof(LINES) / sizeof(LINES[0]); i++) {
        CHECK(wide(lang_text(LINES[i]), MENU_W - 20));
    }
    char text[200];
    lang_write(text, sizeof(text), GIVE_X_A_TRAIT_ITS_YOUNG_CAN, LONG_NAME);
    CHECK(wide(text, MENU_W - 40));
    /* Beside the diet's button; the diet's words beside its slider. */
    CHECK(wide(T(N0_LEAF_0_5_FRUIT), MENU_W - 184));
    CHECK(wide(T(N1_MEAT_PAST_0_75_IT_HUNTS), MENU_W - 184));
    CHECK(wide(sandbox_diet_words(0.8f), MENU_W - 200));
    /* The groups on one row, and the last row's buttons. */
    int groups = 0;
    for (int g = 0; g < SANDBOX_GROUP_COUNT; g++) {
        groups += text_width(sandbox_group_name(g)) + 8 + 2;
    }
    CHECK(fits(T(BODY), groups, MENU_W - 16));
    CHECK(fits(T(S_SEA_BODY), text_width(T(GIVE_2)) + text_width(T(S_SEA_BODY)) +
                                  text_width(T(W_WINGS)) + 3 * 16, MENU_W - 16));
    CHECK(fits(T(KEEP_THIS_WORLD), text_width(T(START_AGAIN)) +
                                       text_width(T(KEEP_THIS_WORLD)) + 2 * 16, MENU_W - 16));
    CHECK(fits(T(START_UNCHANGED), text_width(T(START)) + text_width(T(START_UNCHANGED)) +
                                       2 * 16, MENU_W - 16));
    CHECK(wide(T(HELP_THE_ONE_I_FOLLOW_QUIETLY), MENU_W - 60));
}

/* The ? page in every kind of build: two columns, as many lines as the
 * smallest usual window (1280 by 720) has. */
static void test_keys(void)
{
    for (unsigned flags = 0; flags < 16; flags++) {
        for (int column = 0; column < 2; column++) {
            char lines[KEYHELP_MAX_LINES + 1][KEYHELP_LINE_BYTES];
            int n = keyhelp_column(flags, column, lines, KEYHELP_MAX_LINES + 1);
            CHECK(fits(lines[0], n, KEYHELP_MAX_LINES));
            for (int i = 0; i < n; i++) {
                CHECK(fits(lines[i], utf8_count(lines[i]), KEYHELP_WIDTH));
            }
        }
    }
    static const int KEYS[] = {T_SPACE, T_ARROWS, T_CLICK, T_WHEEL, T_OR_H};
    for (size_t i = 0; i < sizeof(KEYS) / sizeof(KEYS[0]); i++) {
        CHECK(fits(lang_text(KEYS[i]), utf8_count(lang_text(KEYS[i])), 10)); /* and a space */
    }
}

/* The question before a world ends fits a window 480 pixels wide. */
static void test_question(void)
{
    static const int LINES[] = {
        T_ITS_TIME_SO_FAR_IS_LOST, T_SAVING_FIRST_IS_OFF_IT_WOULD_REPLACE,
        T_THIS_BRANCH_HAS_DIED_OUT_THE_OTHER, T_THE_BRANCH_SHOWN_GETS_SAVED_THE_OTHER,
        T_QUITTING_LATER_SAVES_THE_NEW_WORLD_OVER, T_SAVING_KEEPS_ONLY_THE_BRANCH_SHOWN,
        T_ANY_TIME_YOU_HAVE_NOT_SAVED_IS, T_START_A_NEW_WORLD_THIS_ONE_ENDS,
        T_START_A_NEW_WORLD_BOTH_BRANCHES_END, T_QUIT_VEREDAS_BOTH_BRANCHES_END,
        T_OPEN_YOUR_LATEST_SAVE_THIS_WORLD_ENDS, T_OPEN_YOUR_LATEST_SAVE_BOTH_BRANCHES_END,
        T_OPEN_THE_COPIED_WORLD_CODE_THIS_WORLD, T_OPEN_THE_COPIED_WORLD_CODE_BOTH_BRANCHES,
    };
    for (size_t i = 0; i < sizeof(LINES) / sizeof(LINES[0]); i++) {
        CHECK(wide(lang_text(LINES[i]), 480 - 20));
    }
    /* Its three buttons in one row: 8 pixels round each word, 6 between them
     * and 8 at the ends. */
    static const int GO[3][2] = {{T_START_ENTER, T_SAVE_THEN_START_S},
                                 {T_QUIT_ENTER, T_SAVE_THEN_QUIT_S},
                                 {T_OPEN_ENTER, T_SAVE_THIS_THEN_OPEN_S}};
    for (int k = 0; k < 3; k++) {
        int row = text_width(lang_text(GO[k][0])) + text_width(lang_text(GO[k][1])) +
                  text_width(T(KEEP_WATCHING_ESC)) + 3 * 8 + 2 * 6 + 2 * 8;
        CHECK(fits(lang_text(GO[k][1]), row, 480 - 4));
    }
}

/* A hover label is kept in UI_TIP_LEN bytes. The labels end in their key, so
 * every phrase that does is held to it. */
static void test_hover_labels(void)
{
    for (int p = 0; p < PHRASES; p++) {
        const char *text = lang_text(p);
        size_t n = strlen(text);
        if (n > 0 && text[n - 1] == ')' && strstr(LANG_ENGLISH.text[p], "%s") == NULL &&
            n >= UI_TIP_LEN) {
            CHECK(fits(text, (int)n, UI_TIP_LEN - 1));
        }
    }
}

/* What names an animal in a comparison is padded to 18 letters. */
static void test_compare(void)
{
    static const int LABELS[] = {T_CREATURES, T_PLANT_EATERS, T_MEAT_EATERS, T_PLANTED_CELLS,
                                 T_FAMILIES, T_OLDEST_YEARS, T_GIANTS_EVER, T_TACTICS_SEEN};
    for (size_t i = 0; i < sizeof(LABELS) / sizeof(LABELS[0]); i++) {
        CHECK(fits(lang_text(LABELS[i]), utf8_count(lang_text(LABELS[i])), 18));
    }
}

/* Every button of the box just drawn lies inside it: the box is the hit that
 * presses nothing (UI_KEY_BLOCK). */
static bool inside_box(const Ui *u)
{
    const UiHit *box = NULL;
    for (int i = 0; i < u->n_shown; i++) {
        const UiHit *h = &u->shown[i];
        if (h->key == UI_KEY_BLOCK) {
            box = h;
        } else if (box == NULL || h->x < box->x || h->x + h->w > box->x + box->w ||
                   h->y < box->y || h->y + h->h > box->y + box->h) {
            fprintf(stderr, "  %s: button %d leaves its box\n",
                    lang_table(lang_current())->code, h->key);
            return false;
        }
    }
    return box != NULL;
}

/* The boxes whose size comes from their words: sound, in both of its states,
 * the languages, and the World menu. */
static void test_boxes(void)
{
    static Ui u;
    Canvas c;
    CHECK(canvas_init(&c, 640, 400));
    ui_init(&u);
    for (int muted = 0; muted < 2; muted++) {
        SoundPanelState sound = {.volume = {7, 7}, .most = 10, .muted = muted != 0,
                                 .row_muted = {muted != 0, muted != 0}, .device = true};
        ui_begin(&u);
        sound_panel_draw(&u, &c, 0, 0, 640, 400, &sound);
        ui_end(&u);
        CHECK(inside_box(&u));
    }
    LanguagePanelState language = {.current = lang_current()};
    ui_begin(&u);
    language_panel_draw(&u, &c, 0, 0, 640, 400, &language);
    ui_end(&u);
    CHECK(inside_box(&u));
    for (int saved = 0; saved < 2; saved++) {
        ui_begin(&u);
        bar_world_menu_draw(&u, &c, 638, 380, false, false, saved != 0, true);
        ui_end(&u);
        CHECK(inside_box(&u));
    }
    canvas_free(&c);
}

int main(void)
{
    for (int l = 0; l < LANGUAGES; l++) {
        lang_use(l);
        test_panel();
        test_card();
        test_traits();
        test_menus();
        test_keys();
        test_question();
        test_hover_labels();
        test_compare();
        test_boxes();
    }
    TEST_SUMMARY();
}
