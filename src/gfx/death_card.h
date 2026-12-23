/*
 * death_card: the card that stops the world when the animal the player chose
 * to follow dies (the attachment plan's B, made larger on 2026-12-22 so it
 * reads as a moment, not a status line). Top to bottom: the dead animal's
 * picture beside its name, written twice the usual size, how it died and a
 * line from its life; then the young one it leaves, its picture beside
 * "Follow <name>" (Enter) and the line saying what time does next; then, when
 * another animal killed it and still lives, "Follow <name> (the killer)" (a);
 * then "All <n> children" (y) and "Back to world" (Esc).
 *
 * The buttons press the same keys as the small card's (story_watch.h), so the
 * window resolves them the same way. Drawing only: nothing here reads or
 * changes the world.
 *
 * Two sizes: DEATH_CARD_FULL with both pictures, and DEATH_CARD_COMPACT, no
 * pictures and one row of buttons, for a window too short to hold the full
 * card clear of the place the animal fell (480 by 270, say).
 */
#ifndef VEREDAS_DEATH_CARD_H
#define VEREDAS_DEATH_CARD_H

#include <stdbool.h>
#include <stdint.h>

#include "canvas.h"
#include "creature.h"
#include "family.h"
#include "scene.h"
#include "sim.h"
#include "story_watch.h"
#include "ui.h"

typedef enum { DEATH_CARD_FULL, DEATH_CARD_COMPACT } DeathCardSize;

/* The widest the card grows, in pixels. */
#define DEATH_CARD_MAX_W 520

/* What the card shows. Every pointer is a loan for one draw. */
typedef struct {
    /* kind STORY_WATCH_DEATH: the status line, the child or family member
     * offered and how many children live (draw_watch fills it). */
    const StoryWatchDraw *watch;
    const char *name; /* the dead animal's name */
    const char *how;  /* "died of hunger", "was killed by Lomi" */
    const char *life; /* "gazelle, 7.9 y, 3 young"; "" for nothing known */
    /* "Its 2 young will remember Lomi" (doing.h); NULL or "" for no grudge. */
    const char *grudge;
    /* Its picture: the body kept from its fall, else its family's newest
     * sample (sample with lineage), else none. */
    const Creature *body;
    const FamilySample *sample;
    uint32_t lineage;
    /* The living animal "Follow" offers, for its picture, or NULL. */
    const Creature *heir;
    uint64_t body_ms; /* the heir breathes and blinks by it */
} DeathCard;

/* The card's width in a view w pixels wide: DEATH_CARD_MAX_W, or the view
 * less 8 pixels each side. */
int death_card_width(int view_w);
/* Its height at that size, in pixels, with or without the killer's row. */
int death_card_height(DeathCardSize size, bool killer);
/* Draws the card with its top left corner at (x, y), w wide and
 * death_card_height(size, watch->killer.present) tall, and adds its buttons to
 * ui, with the whole card a UI_KEY_BLOCK hit under them so no click goes
 * through to the map.
 * sc and s may be NULL (a test): no pictures then. */
void death_card_draw(Ui *ui, Scene *sc, Canvas *c, const Sim *s, int x, int y, int w,
                     DeathCardSize size, const DeathCard *card);

#endif
