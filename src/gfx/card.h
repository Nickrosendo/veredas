/*
 * card: the followed animal's card, drawn where the world panel is while
 * someone is followed. Top to bottom: its picture, its name, its kind of body,
 * family colour and age, what it is doing and why (doing.h) in a highlighted
 * box, energy and health bars, what it eats with its young and kills (and,
 * when lonely is true, "no partner of its kind nearby", partners.h), a bar
 * per trait a player can give, its family's bodies over time, and buttons:
 * the favourite animal and favourite family toggles (t, z), then story (l),
 * let go (Esc) and, in Sandbox, give trait (g).
 *
 * The buttons keep the bottom of the card; the parts above them that do not
 * fit a short window are left out from the bottom up (the family strip
 * first), so nothing is drawn outside the card's rectangle.
 */
#ifndef VEREDAS_CARD_H
#define VEREDAS_CARD_H

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <stdint.h>

#include "canvas.h"
#include "creature.h"
#include "family.h"
#include "scene.h"
#include "sim.h"
#include "ui.h"

/* Whether the followed animal and its family are favourites (watch.h): the
 * card's two toggles, above its other buttons, say so in words ("Favourite
 * animal: on") and are drawn pushed in while on. */
typedef struct {
    bool animal, family;
} CardStars;

/* The card's line of counts: "3 young, 2 kills"; "0 young, 1 kill". */
void card_counts_text(uint32_t young, uint32_t kills, char *out, size_t size);

/* Draws the card for followed (living, in s) inside the rectangle x, y, w, h,
 * and adds its buttons to u. body_ms is the body clock the picture breathes
 * by. stars: the toggles' states, NULL for no toggles; a card too short for
 * them leaves them out (t and z still work). lonely: say PARTNERS_LINE under
 * its young (the caller asks partners_lonely, which remembers between frames).
 * Nothing, and no buttons, for NULL or a creature no longer alive. */
void card_draw(Ui *u, Scene *sc, Canvas *c, int x, int y, int w, int h,
               const Sim *s, const Families *f, const Creature *followed,
               uint64_t body_ms, bool sandbox, const CardStars *stars,
               bool lonely);

#endif
