/*
 * grudge: an animal killed by another leaves its young with a grudge against
 * the killer (the grudges plan, 2026-12-23). All its living young take one, by
 * mother or father, small or grown, but for close family of the killer
 * (family_peace); each keeps its first while that killer lives. When the killer
 * dies, however it dies, the grudges against it are over, and with grudge_feud
 * an avenger's kill leaves grudges of its own.
 *
 * A grown plant-eater acts on its grudge only with its herd (grudge_herd): when
 * the killer is near and enough of them stand together, they all go at it, and
 * once enough are close it is driven off: it drops its hunt and its fight, and
 * for a while hunts and strikes nobody and gets away from the place. No hit is
 * struck. A killer is driven off at most once every grudge_driven_rest ticks.
 *
 * Behind the setting grudges: at 0 none is ever taken and the world is as if
 * this were not here. No brain sense or output: the rules here read only what
 * the Creature holds, never its life story.
 */
#ifndef VEREDAS_GRUDGE_H
#define VEREDAS_GRUDGE_H

#include <stdbool.h>
#include <stdint.h>

#include "creature.h"
#include "settings.h"
#include "world.h"

/* Grudge.held: which parent it was; 0 for no grudge. */
enum { GRUDGE_NONE, GRUDGE_MOTHER, GRUDGE_FATHER };

/* Aim.grudge: no charge, or one with its herd. */
enum { CHARGE_NONE, CHARGE_HERD };
/* Creature.driven: not driven off lately; being driven off now; or driven off
 * less than grudge_driven_rest ticks ago, and left alone by the herds. */
enum { DRIVEN_NOT, DRIVEN_NOW, DRIVEN_RESTING };

/* Whether young may hold a grudge against killer: anyone but itself and its
 * close family. A killer drawn as the same animal is no exception (Nicolas,
 * 2026-12-23). */
bool grudge_allowed(const Pool *p, const Creature *young, const Creature *killer,
                    const Settings *s);
/* The living animal c's grudge is against, or NULL: none held, or it is dead,
 * its slot free or another's. */
const Creature *grudge_killer(const Pool *p, const Creature *c);
/* Called for every death of c, before its slot is given up: ends the grudges
 * against it, and, killed is true for a death by wounds, gives its living young
 * theirs against whoever landed the last hit, if that one lives. Returns how
 * many took one. Draws no random numbers. */
int grudge_on_death(Pool *p, const Creature *c, bool killed, const Settings *s);

/* Whether c is going at a killer now, whole enough (half its health or more)
 * to mind neither the sight of it nor an attack nearby. */
bool grudge_bold(const Creature *c, const Settings *s);

/* The most animals grudge_herd_round can name: every cell of its square. */
#define GRUDGE_HERD_MAX 49
/* The herd round creature idx that could drive off the killer of its parent
 * now, itself first, their slots into herd: grown plant-eaters of its herd
 * within grudge_round cells of it, awake, on the ground, and neither the
 * killer nor close family of the killer. Returns how many; 0 when it has no
 * such killer within grudge_herd_cells, on the ground and not driven off
 * lately, when they are fewer than grudge_herd_min, or when together they are
 * smaller than the killer. Reads only. */
int grudge_herd_round(const World *w, const Pool *p, int idx, const Settings *s,
                      int herd[GRUDGE_HERD_MAX]);
/* How many of a herd going at the creature in slot killer stand within
 * GRUDGE_CLOSE cells of it. */
#define GRUDGE_CLOSE 2
int grudge_closing(const World *w, const Pool *p, int killer);
/* The creature in slot killer is driven off from the place (x, y): its fight
 * and its hold end, it wakes, and it is as scared of the place as an attack can
 * make it. Its goal is for the caller to end (goal.h). */
void grudge_drive_off(Pool *p, int killer, int x, int y);
/* Moves c on from being driven off, to resting, to not, as the ticks pass. The
 * Sim calls it at the start of its turn. */
void grudge_driven_fade(Creature *c, uint32_t now, const Settings *s);

#endif
