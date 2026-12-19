/*
 * favourites: the Favourites panel (the attachment plan, C), drawn over the
 * map while open (i, or the World menu). Animals first, then families, each
 * in the order they were added; a page holds what fits, at most FAV_ROWS_MAX
 * rows. Every row says who it is and whether it lives, and has buttons:
 * Follow (the animal itself, or the family's largest living member, named),
 * Children or Story for an animal, and Remove.
 *
 * Only drawing and words here. The window resolves the rows (watch.h) at
 * the displayed tick, keeps the values it drew, and checks them again when
 * a button is pressed: a row is never trusted to still name the same animal.
 */
#ifndef VEREDAS_FAVOURITES_H
#define VEREDAS_FAVOURITES_H

#include <stdbool.h>
#include <stddef.h> /* size_t */

#include "canvas.h"
#include "ui.h"
#include "watch.h"

/* At most this many rows a page: three buttons each, well inside
 * UI_MAX_HITS, and inside each of ui.h's ranges of ten keys. */
enum { FAV_ROWS_MAX = 8, FAV_PANEL_WIDTH = 560 };

/* One drawn row: copies of the entry and of what it resolved to. */
typedef struct {
    WatchFavourite entry;
    WatchFavouriteResult result;
    int children; /* living children, for an animal row; 0 for a family */
} FavRow;

typedef struct {
    int total, animals, families; /* entries in the whole list */
    int page, pages;              /* this page, 0 first, and how many */
    int first;                    /* the page's first row, in list order */
    int count;                    /* rows on this page */
    int focus;                    /* the row Enter acts on, 0..count-1 */
    FavRow rows[FAV_ROWS_MAX];
} FavPanelDraw;

/* The list order: indices into list->entries, animals in the order added,
 * then families in the order added. Returns how many it wrote. */
int fav_order(const WatchFavourites *list, int order[WATCH_FAVOURITE_MAX]);

/* How many rows a page holds in a panel this tall: 1..FAV_ROWS_MAX. */
int fav_panel_rows(int height);
/* The panel's height for d, at most available. */
int fav_panel_height(const FavPanelDraw *d, int available);

/* Whether the row's Follow button is there: its animal, or a member of its
 * family, is alive. */
bool fav_row_can_follow(const FavRow *row);
/* Whether an animal row has a Children (living children) or Story button. */
bool fav_row_can_open(const FavRow *row);

/* The row's line: who, alive or dead (or how many live), and the family.
 * "Nulous  |  alive  |  Kera family", "Kera family  |  12 living". */
void fav_row_text(const FavRow *row, char *out, size_t size);
/* "Follow Nulous": the animal the button follows, by name. */
void fav_follow_label(const FavRow *row, char *out, size_t size);
/* "Children (3)" or "Story". */
void fav_open_label(const FavRow *row, char *out, size_t size);

/* Draws the panel inside x, y, w, h and adds its buttons, after a hit over
 * the whole box so no click reaches the map behind it. */
void fav_panel_draw(Ui *ui, Canvas *c, int x, int y, int w, int h,
                    const FavPanelDraw *d);

#endif
