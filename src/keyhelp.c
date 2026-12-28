#include "keyhelp.h"

#include <stdio.h>  /* snprintf */
#include <string.h> /* memcpy */

#include "lang.h"
#include "utf8.h"

/* The letters of the column of keys, the two spaces before it included, and
 * of a paragraph's indent. */
enum { KEYS_W = 13, INDENT = 2 };

/* The lines being written: the caller's rows, how many fit, how many so far. */
typedef struct {
    char (*text)[KEYHELP_LINE_BYTES]; /* a pointer to rows */
    int max, n;
} Lines;

/* A line of text at letter 0. */
static void heading(Lines *l, const char *text)
{
    if (l->n < l->max) {
        utf8_copy(l->text[l->n++], KEYHELP_LINE_BYTES, text);
    }
}

/* text broken at spaces into lines of KEYHELP_WIDTH letters, each starting
 * at letter `indent`; the first with start, at most that wide, before it. */
static void wrapped(Lines *l, const char *start, int indent, const char *text)
{
    int width = KEYHELP_WIDTH - indent;
    while (*text != '\0' && l->n < l->max) {
        size_t bytes = utf8_bytes(text, width);
        if (text[bytes] != '\0' && text[bytes] != ' ') {
            /* Back to the last space; a word wider than the line is cut. */
            size_t back = bytes;
            while (back > 0 && text[back] != ' ') {
                back--;
            }
            bytes = back > 0 ? back : bytes;
        }
        char *line = l->text[l->n++];
        size_t used = utf8_pad(line, KEYHELP_LINE_BYTES, start, indent);
        size_t room = KEYHELP_LINE_BYTES - 1 - used;
        bytes = bytes < room ? bytes : room;
        memcpy(line + used, text, bytes);
        line[used + bytes] = '\0';
        text += bytes;
        while (*text == ' ') {
            text++; /* the space a line broke at starts no line */
        }
        start = "";
    }
}

/* A key and what it does. */
static void row(Lines *l, const char *key, const char *what)
{
    char start[40];
    snprintf(start, sizeof(start), "  %s", key);
    wrapped(l, start, KEYS_W, what);
}

/* Watching and following: the same in both modes. */
static void watching(unsigned flags, Lines *l)
{
    heading(l, T(WATCHING));
    row(l, T(SPACE), T(PAUSE_AND_GO_ON));
    row(l, "+ -", T(FASTER_SLOWER));
    row(l, T(WHEEL), T(ZOOM_OUT_IN));
    row(l, "< >", T(LEVEL_UP_DOWN_THE_SURFACE_UNDERWATER_ALSO));
    row(l, T(ARROWS), T(MOVE_THE_VIEW_OR_DRAG_IT));
    row(l, "f", T(THE_CAMERA_FOLLOWS_WHOEVER_HAS_THE_MOST));
    row(l, "r", T(A_NEW_WORLD_ASKS_FIRST_N_AFTER));
    heading(l, "");
    heading(l, T(FOLLOWING));
    row(l, T(CLICK), T(FOLLOW_A_CREATURE_BARE_GROUND_LETS_GO));
    row(l, "Esc", T(LET_GO_OR_CLOSE_A_PAGE));
    row(l, "l", T(THE_LIFE_STORY_OF_THE_ONE_FOLLOWED));
    row(l, "y", T(LIVING_CHILDREN_IN_STORY_OR_ON_A));
    row(l, "a", T(AFTER_A_DEATH_FOLLOW_THE_KILLER_IF));
    row(l, T(ARROWS), T(CHOOSE_A_CHILD_OR_CHANGE_PAGES_IN));
    row(l, "1-5 Enter", T(FOLLOW_A_CHILD_OR_ENTER_OPENS_A));
    row(l, "Esc", T(BACK_FROM_CHILDREN_OR_THE_DEATH_CARD));
    row(l, T(SPACE), T(AFTER_A_DEATH_TIME_GOES_ON_OR));
    row(l, "e", T(NOTICES_RARE_THINGS_AS_THEY_HAPPEN_1));
    row(l, "j", T(FOLLOW_THE_NEXT_INTERESTING_ONE_OR_A));
    heading(l, "");
    heading(l, T(PAGES));
    row(l, T(OR_H), T(THIS_LIST_ESC_CLOSES_IT_TOO));
    /* A page cannot write files or close its own tab. */
    if ((flags & KEYHELP_PAGE) == 0) {
        row(l, "s  d  q", T(SAVE_CONTINUE_LATEST_SAVE_QUIT_D_AND));
    }
    if ((flags & KEYHELP_SOUND) != 0) {
        row(l, "p  b", T(VOLUMES_MUTE_MUSIC_OR_EFFECTS_B_ALL));
    }
    row(l, "F3", T(FRAMES_A_SECOND_TOP_RIGHT));
}

/* The buttons and keys are one: said once, at the end of the second column. */
static void buttons(Lines *l)
{
    heading(l, "");
    heading(l, T(BUTTONS));
    wrapped(l, "", INDENT, T(EVERY_BUTTON_PRESSES_ONE_OF_THESE_KEYS));
}

/* Favourites (the attachment plan, C): the same in both modes. */
static void favourites(Lines *l)
{
    heading(l, "");
    heading(l, T(FAVOURITES));
    row(l, "t  z", T(MARK_THE_ONE_FOLLOWED_OR_IN_STORY));
    row(l, "i", T(THE_FAVOURITES_LIST_ALSO_IN_WORLD_THERE));
}

/* The modes, world codes and Sandbox's tools. */
static void changing(unsigned flags, Lines *l)
{
    bool sandbox = (flags & KEYHELP_SANDBOX) != 0;
    heading(l, T(MODES));
    row(l, "m", sandbox ? T(SWITCH_DOCUMENTARY_WATCH_OR_SANDBOX_CHANGE_THE)
                        : T(SWITCH_DOCUMENTARY_WATCH_OR_SANDBOX_CHANGE_THE_WORLD));
    heading(l, "");
    heading(l, T(WORLD_CODES));
    row(l, "c", (flags & KEYHELP_PAGE) != 0
                    ? T(COPY_A_LINK_TO_THIS_WORLD_WHOEVER)
                    : T(COPY_THIS_WORLDS_CODE_WHOEVER_OPENS_IT));
    row(l, "o", T(OPEN_A_CODE_OR_A_LINK_ASKS));
    heading(l, "");
    heading(l, sandbox ? T(SANDBOX_TOOLS) : T(SANDBOX_TOOLS_M_FIRST));
    row(l, "w", T(WEATHER_FOR_A_SEASON_DROUGHT_HARD_WINTER));
    if ((flags & KEYHELP_DEMO) != 0) {
        heading(l, "");
        wrapped(l, "", INDENT, T(THE_FULL_GAME_ALSO_GIVES_TRAITS_SKIPS));
    } else {
        row(l, "g", T(GIVE_THE_ONE_FOLLOWED_A_TRAIT_BODY));
        row(l, "k", T(SKIP_1_5_OR_20_YEARS_AHEAD));
        row(l, "x", T(SPLIT_THE_WORLD_IN_TWO_TO_COMPARE));
        row(l, "Tab", T(SHOW_THE_OTHER_HALF));
        row(l, "v", T(THE_TWO_HALVES_SIDE_BY_SIDE));
        row(l, "u", T(A_NEW_START_ANIMALS_HOW_BODIES_CHANGE));
    }
    favourites(l);
    buttons(l);
}

int keyhelp_column(unsigned flags, int column, char lines[][KEYHELP_LINE_BYTES], int max)
{
    Lines l = {.text = lines, .max = max, .n = 0};
    if (column == 0) {
        watching(flags, &l);
    } else {
        changing(flags, &l);
    }
    return l.n;
}
