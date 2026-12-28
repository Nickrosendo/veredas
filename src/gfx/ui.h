/*
 * ui: buttons drawn in pixels that remember where they were drawn.
 *
 * "Immediate mode": nothing about a button is kept from one frame to the
 * next. Each frame the window draws its buttons again, and drawing one also
 * records its rectangle and the key a click on it presses (a "hit"). When the
 * frame is finished (ui_end), those hits become the ones the mouse is tested
 * against, so a click always lands on what the player sees. A click is turned
 * into a key, and the key goes through the window's ordinary key handling:
 * a button can do nothing its key does not.
 *
 * Knows nothing about SDL or the simulation: it draws onto a Canvas.
 */
#ifndef VEREDAS_UI_H
#define VEREDAS_UI_H

#include <stdbool.h>
#include <stdint.h>

#include "canvas.h"

/* UI_NONE: no button. Keys are what the window's handle_key takes (ASCII, or
 * the KEY_ values of platform.h, 1000 and up). From 3000 up, buttons that
 * have no key of their own: the window answers to them directly. */
enum { UI_NONE = -1, UI_KEY_WORLD_MENU = 3000 };
/* Continue has a keyboard shortcut and uses the same action on both screens. */
enum { UI_KEY_CONTINUE = 'd' };
/* A box's background (a menu, a page): a click there presses nothing, but
 * never reaches the world behind the box. Added before the box's buttons, so
 * they, added later, win. */
enum { UI_KEY_BLOCK = 3010 };
/* The bottom bar's buttons while a Sandbox menu or a skip is open: the menu
 * takes every key then, so the bar is drawn dim and each of its buttons
 * presses this instead of its key, which only says why nothing happens. */
enum { UI_KEY_MENU_FIRST = 3011 };
/* The world panel's clickable lines (nobody followed): each follows who it
 * names. They had no key before the buttons came and have none now. */
enum {
    UI_KEY_FOLLOW_TOP_HUNTER = 3001,
    UI_KEY_FOLLOW_OLDEST = 3002,
    UI_KEY_FOLLOW_LARGEST_FAMILY = 3003
};
/* The close button of each page drawn over the map. Each closes its own
 * page and no other: Escape closes whichever comes first in its order, which
 * is the wrong one when two pages are open and the player clicked the x of
 * the one behind. */
enum {
    UI_KEY_CLOSE_STORY = 3020,
    UI_KEY_CLOSE_NOTICES = 3021,
    UI_KEY_CLOSE_COMPARE = 3022,
    UI_KEY_CLOSE_KEYS = 3023
};
/* The card's "let go": lets go of the followed animal whatever page is open
 * (Escape would close the page first). */
enum { UI_KEY_LET_GO = 3025 };
/* Everywhere outside the question before a world ends (ask.h): a click there keeps the
 * world, as Escape does, and reaches nothing behind the question. */
enum { UI_KEY_ASK_KEEP = 3030 };

enum {
    UI_KEY_WATCH_STORY = 3040,
    UI_KEY_WATCH_CHILDREN,
    UI_KEY_WATCH_DISMISS,
    UI_KEY_WATCH_BACK,
    UI_KEY_WATCH_PREV,
    UI_KEY_WATCH_NEXT,
    UI_KEY_WATCH_FAMILY,
    UI_KEY_WATCH_KILLER,
    UI_KEY_WATCH_CHILD_FIRST = 3050
};

/* Favourites (the attachment plan, C): the card's and the Story's two
 * toggles, and the Favourites panel's buttons. A row's three buttons are
 * its row on the page added to a FIRST value: 3110 follows the first row,
 * 3121 opens the second row's Children or Story, 3132 removes the third.
 * FAV_ROWS_MAX (favourites.h) rows at most, so each range has room. */
enum {
    UI_KEY_FAV_CLOSE = 3100,
    UI_KEY_FAV_PREV,
    UI_KEY_FAV_NEXT,
    UI_KEY_FAV_CARD_ANIMAL,
    UI_KEY_FAV_CARD_FAMILY,
    UI_KEY_FAV_STORY_ANIMAL,
    UI_KEY_FAV_STORY_FAMILY,
    UI_KEY_FAV_FOLLOW_FIRST = 3110,
    UI_KEY_FAV_OPEN_FIRST = 3120,
    UI_KEY_FAV_REMOVE_FIRST = 3130
};
/* The sound box (sound_panel.h). Its less, more and mute are the row
 * (SOUND_ROW_) added to a FIRST value. */
enum {
    UI_KEY_SOUND_CLOSE = 3200,
    UI_KEY_SOUND_LESS_FIRST = 3210,
    UI_KEY_SOUND_MORE_FIRST = 3220,
    UI_KEY_SOUND_MUTE_FIRST = 3230
};
/* The World menu's language row, which has no letter of its own, and the
 * language box's buttons (language_panel.h): its x, and one for each language. */
enum { UI_KEY_LANGUAGE = 3300, UI_KEY_LANGUAGE_CLOSE, UI_KEY_LANGUAGE_FIRST = 3310 };
/* And the keyboard's: the box, and all sound on or off. */
enum { UI_KEY_SOUND = 'p', UI_KEY_MUTE = 'b' };
/* The keyboard's: the panel, a favourite animal, a favourite family. */
enum { UI_KEY_FAVOURITES = 'i', UI_KEY_STAR_ANIMAL = 't', UI_KEY_STAR_FAMILY = 'z' };

#define UI_MAX_HITS 160
#define UI_TIP_LEN 128 /* bytes: an accented letter takes two */
#define UI_BAR_H 24     /* a bar of buttons, the top line too */
#define UI_BUTTON_H 20  /* a button inside a bar: 2 pixels of air above and below */
#define UI_TIP_DELAY_MS 500

typedef struct {
    int x, y, w, h;
    int key;               /* what a click presses */
    char tip[UI_TIP_LEN];  /* the hover label, "" for none */
} UiHit;

typedef struct {
    UiHit hits[UI_MAX_HITS];  /* this frame's, being drawn */
    UiHit shown[UI_MAX_HITS]; /* the last finished frame's: what the player sees */
    int n_hits, n_shown;
    int mouse_x, mouse_y;
    int down_key;             /* the button the left button went down on, or UI_NONE */
    int down_x, down_y;       /* that button's top left corner: two buttons may
                               * share a key, and a click needs the same one */
    uint64_t hover_since_ms;  /* when the mouse came onto hover_key */
    int hover_key;
} Ui;

typedef struct {
    int icon;          /* an ICON_ value (icons.h), or -1 for none */
    const char *word;  /* NULL: icon only */
    const char *tip;   /* the hover label, e.g. "weather (w)"; NULL for none */
    int key;
    bool dim;          /* drawn at half brightness: the tool can't be used now */
    bool pressed;      /* drawn pushed in: a state that is on (paused, camera) */
    bool sandbox;      /* the brown look of the Sandbox tools */
} UiButton;

void ui_init(Ui *u);
/* Starts a frame: empties this frame's hits. */
void ui_begin(Ui *u);
/* Ends a frame: its hits become the shown ones the mouse is tested against. */
void ui_end(Ui *u);
/* Records a rectangle that presses key when clicked. False when the list is
 * full; nothing is written then. */
bool ui_add_hit(Ui *u, int x, int y, int w, int h, int key);
/* The same with a hover label; tip may be NULL. */
bool ui_add_hit_tip(Ui *u, int x, int y, int w, int h, int key, const char *tip);
/* The key of the topmost shown hit under (x, y): the last one added wins, so
 * a menu drawn after the bar beats the bar. UI_NONE when there is none. */
int ui_key_at(const Ui *u, int x, int y);

/* A button's width: padding, the 16-pixel icon, the word. */
int ui_button_width(const UiButton *b);
/* Draws b with its top left corner at (x, y), UI_BUTTON_H tall, records its
 * hit with its tip, and returns its width. */
int ui_button(Ui *u, Canvas *c, int x, int y, const UiButton *b);
/* The same, w pixels wide (at least its own width): rows of a menu, all
 * as wide as the widest. */
int ui_button_sized(Ui *u, Canvas *c, int x, int y, int w, const UiButton *b);
/* A filled box with a one-pixel edge. */
void ui_box(Canvas *c, int x, int y, int w, int h, uint32_t fill, uint32_t edge);
/* A small x button inside the top right corner of a box: presses Escape. */
void ui_close_button(Ui *u, Canvas *c, int box_x, int box_y, int box_w);
/* The same x pressing key instead, with its own tip. */
void ui_close_button_key(Ui *u, Canvas *c, int box_x, int box_y, int box_w,
                         int key, const char *tip);
/* After UI_TIP_DELAY_MS over a button with a tip, draws the tip near the
 * mouse, kept inside the canvas. Drawn last, over everything. */
void ui_tip(const Ui *u, Canvas *c, uint64_t now_ms);

/* The left button went down. True when it is over a shown button: the world
 * and the panel must not see this press then. */
bool ui_mouse_down(Ui *u, int x, int y);
/* The left button came up: the key to press, or UI_NONE. A click needs the
 * button to go down and come up over the same key, so a drag that starts on
 * the map and ends over a button presses nothing. */
int ui_mouse_up(Ui *u, int x, int y);
void ui_mouse_move(Ui *u, int x, int y, uint64_t now_ms);

#endif
