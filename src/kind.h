/*
 * kind: which animal a creature is drawn as, worked out in the core so a rule
 * can read it (the same-species mating plan, 2026-12-18). The simulation has
 * no species of its own: the drawn animal comes from the rounded body genes
 * (its role) and the family name (lineage), by a hash. Until 2026-12-18 this
 * lived in gfx/species.c, drawing only; it moved here unchanged, result for
 * result, and gfx/species.c keeps only the drawing numbers.
 *
 * Pure and derivable: no random numbers, no stored state. Only saved values are
 * read (genes, lineage, growth), so a load, a replay, the prelude thread and the
 * window always agree on an animal, and nothing new is saved.
 *
 * RULES DATA: the role of each animal (KIND_ROLE, in table order) decides,
 * through the hash, which families can have young together once the mating
 * rule is on. Adding, removing or reordering an animal changes every world
 * that has the rule on, so it needs a new rules version; test_kind pins it.
 */
#ifndef VEREDAS_KIND_H
#define VEREDAS_KIND_H

#include <stdint.h>

/* Only genome.h: the drawing includes this header too, and creature.h would
 * bring the core's names (Hit, for one) into drawing files that use the same
 * names for their own. The creature-facing calls (creature_role, creature_kind,
 * creature_kind_drawn) are declared in creature.h and defined in kind.c. */
#include "genome.h" /* Genome, the GENE_ values, SEA_FROM, AIR_FROM */

/* The inherited traits a body shows, each 0..1. The last four are parts:
 * armour shows as plates, weapon as a tusk and then a horn, legs as long legs
 * and swim as a fin tail and a fin on the back. */
typedef struct {
    float size, speed, sight, plant, meat;
    float armour, weapon, legs, swim;
    /* 1 for a sea body (the raw swim gene at SEA_FROM or above), else 0. The
     * rounded swim cannot say it: 0.75 and 0.8 both round to 1. */
    float sea;
    /* 1 for a flyer (the raw wing gene at AIR_FROM or above), else 0, read
     * like sea; and 1 while that flyer is up in the air, which only a living
     * creature's sprite_body sets: the picture spreads its wings. */
    float air, aloft;
} BodyTraits;

BodyTraits species_traits(const Genome *g);

/* A part gene from here up shows its part, and decides some roles. */
#define PART_FROM 0.5f
/* "Sight high" (plan's call). On rounded traits (0, 1/3, 2/3, 1) this is the
 * top step only: a raw sight gene of 0.75 or more. */
#define WATCHER_SIGHT 0.7f
#define SPECIES_TRAIT_STEPS 4

/* Every trait cut to 0, 1/3, 2/3 or 1, so a small mutation changes nothing. */
BodyTraits species_round(const BodyTraits *t);

enum { ROLE_HUNTER, ROLE_SWIMMER, ROLE_ARMOURED, ROLE_RUNNER, ROLE_WATCHER,
       ROLE_GRAZER, ROLE_SEA_HUNTER, ROLE_SEA_ARMOURED, ROLE_SEA_GRAZER,
       ROLE_AIR_HUNTER, ROLE_AIR_GRAZER, ROLE_AIR_WATCHER, ROLE_COUNT };
/* The role of rounded traits: the first rule that matches wins. A flyer asks
 * its habitat first (a gull too): a hunter, a watcher or anything else (the
 * air's grazer: an armoured or running flyer is drawn as one). Then a sea body:
 * a hunter, an armoured body or anything else (the sea's grazer: a sea runner
 * or watcher is drawn as one too). */
int species_role(const BodyTraits *rounded);

enum { SPECIES_WOLF, SPECIES_LION, SPECIES_TIGER, SPECIES_OTTER, SPECIES_BEAVER,
       SPECIES_HIPPO, SPECIES_ELEPHANT, SPECIES_RHINO, SPECIES_ARMADILLO,
       SPECIES_HARE, SPECIES_GAZELLE, SPECIES_FOX, SPECIES_FENNEC, SPECIES_LEMUR,
       SPECIES_DEER, SPECIES_ZEBRA, SPECIES_GOAT,
       SPECIES_SHARK, SPECIES_DOLPHIN, SPECIES_SEA_TURTLE, SPECIES_MANATEE,
       SPECIES_EAGLE, SPECIES_VULTURE, SPECIES_PARROT, SPECIES_OWL,
       SPECIES_COUNT };

/* The role of each animal, in table order: the rules data above. The drawing's
 * SPECIES table (gfx/species.c) repeats it per row; a test checks they agree. */
extern const int KIND_ROLE[SPECIES_COUNT];
/* Each animal's name in the plural ("wolves", "sea turtles"), for the notices,
 * which cannot reach the drawing's names. Not rules data. */
extern const char *const KIND_PLURAL[SPECIES_COUNT];

/* The sizes where a body is drawn two and three tiles wide (gfx/sprite.h names
 * them SPRITE_TWO_TILES and SPRITE_THREE_TILES). The pick reads them because
 * some animals only suit some sizes. */
#define KIND_TWO_TILES 3.0f
#define KIND_THREE_TILES 6.0f

/* A number from the founder's id and the role, the same every time. */
uint32_t species_hash(uint32_t lineage, int role);

/* The family's animal in this role before any size swap: the first pick from
 * the role's whole list. The mating rule compares this one, so a growing hippo
 * line is one animal for mating while its small young are drawn otherwise. */
int kind_unsized(uint32_t lineage, int role);

/* The family's species in this role at this real size. The hash picks from the
 * role's whole list, in table order, whatever the size, so a family keeps its
 * species as it grows. Only when that species is not allowed at this size
 * (hippo below KIND_THREE_TILES, armadillo at or above KIND_TWO_TILES,
 * elephant and rhino below it) does a second hash pick among the allowed ones. */
int species_pick(uint32_t lineage, int role, float real_size);

#endif
