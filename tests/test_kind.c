/*
 * test_kind: the drawn animal, moved into the core (kind.c) on 2026-12-18 for
 * the same-species mating rule, gives the same answer as the drawing's first
 * pick did before the move, result for result, and is what the picture shows at
 * every size (the owner's choice, 2026-12-25); and the role table, now rules data,
 * agrees with the drawing table and is pinned.
 */
#include "test.h"

#include <stdint.h>

#include "gfx_hash.h" /* gfx_mix, the drawing's hash */
#include "creature.h"
#include "kind.h"
#include "species.h" /* SPECIES, the drawing table */
#include "sprite.h"  /* sprite_body */

/* ---- The drawing's pick as it was before the move (gfx/species.c at
 * c632d59), copied word for word and frozen here, so the sweep below compares
 * the core against the old code and not against itself. ---- */

static uint32_t old_hash(uint32_t lineage, int role)
{
    return gfx_mix(lineage * 0x9E3779B1u ^ (uint32_t)role * 0x85EBCA77u);
}

static int old_nth_of_role(int role, int index)
{
    for (int s = 0; s < SPECIES_COUNT; s++) {
        if (SPECIES[s].role == role) {
            if (index == 0) {
                return s;
            }
            index--;
        }
    }
    return -1;
}

/* The old first pick, before any size swap: the one the mating rule has read
 * since it came, and since 2026-12-25 the only one. */
static int old_first_pick(uint32_t lineage, int role)
{
    int all = 0;
    for (int s = 0; s < SPECIES_COUNT; s++) {
        all += SPECIES[s].role == role;
    }
    if (all == 0) {
        return SPECIES_WOLF;
    }
    return old_nth_of_role(role, (int)(old_hash(lineage, role) % (uint32_t)all));
}

/* ---- The tests ---- */

static void test_role_table_matches_drawing(void)
{
    for (int s = 0; s < SPECIES_COUNT; s++) {
        CHECK(KIND_ROLE[s] == SPECIES[s].role);
    }
}

/* The rules data, pinned: changing it changes which families may mate. */
static void test_role_table_pinned(void)
{
    static const int pinned[SPECIES_COUNT] = {
        ROLE_HUNTER, ROLE_HUNTER, ROLE_HUNTER,
        ROLE_SWIMMER, ROLE_SWIMMER, ROLE_SWIMMER,
        ROLE_ARMOURED, ROLE_ARMOURED, ROLE_ARMOURED,
        ROLE_RUNNER, ROLE_RUNNER, ROLE_RUNNER,
        ROLE_WATCHER, ROLE_WATCHER,
        ROLE_GRAZER, ROLE_GRAZER, ROLE_GRAZER,
        ROLE_SEA_HUNTER, ROLE_SEA_HUNTER, ROLE_SEA_ARMOURED, ROLE_SEA_GRAZER,
        ROLE_AIR_HUNTER, ROLE_AIR_HUNTER, ROLE_AIR_GRAZER, ROLE_AIR_WATCHER};
    for (int s = 0; s < SPECIES_COUNT; s++) {
        CHECK(KIND_ROLE[s] == pinned[s]);
    }
    CHECK(SPECIES_COUNT == 25);
    CHECK(ROLE_COUNT == 12);
}

/* Every family name 0 to 19,999 and a spread of others, every role and two out
 * of range: the core's answer is the old first pick, result for result, so the
 * mating rule and every world stay as they were. */
static void test_pick_equals_old_first_pick(void)
{
    int mismatches = 0, hash_mismatches = 0;
    for (uint32_t i = 0; i < 24000; i++) {
        /* The first 20,000 names as they are, then some far apart ones. */
        uint32_t lineage = i < 20000 ? i : (i * 2654435761u) ^ 0xDEADBEEFu;
        for (int role = -1; role <= ROLE_COUNT; role++) {
            hash_mismatches += species_hash(lineage, role) != old_hash(lineage, role);
            mismatches += species_pick(lineage, role) != old_first_pick(lineage, role);
        }
    }
    CHECK(hash_mismatches == 0);
    CHECK(mismatches == 0);
}

static Creature creature_of(uint32_t lineage)
{
    Creature c = {0}; /* every field 0 or false */
    c.alive = true;
    c.lineage = lineage;
    for (int i = 0; i < GENOME_LEN; i++) {
        c.genome.g[i] = 0.5f;
    }
    return c;
}

/* One animal, whatever its size: the picture (gfx/sprite.c) shows the animal
 * the mating rule reads, from a newborn to a giant. */
static void test_creature_drawn_as_its_kind(void)
{
    Settings set = settings_default();
    int big_kinds_small = 0;
    for (uint32_t lineage = 1; lineage < 3000; lineage++) {
        Creature c = creature_of(lineage);
        c.genome.g[GENE_MEAT] = (float)(lineage % 4) * 0.3f;
        c.genome.g[GENE_ARMOUR] = (float)(lineage % 3) * 0.45f;
        c.genome.g[GENE_SWIM] = (float)(lineage % 7) * 0.15f;
        c.genome.g[GENE_WINGS] = (float)(lineage % 11) * 0.1f;
        c.genome.g[GENE_SIZE] = 0.0f;
        BodyTraits t = species_traits(&c.genome);
        BodyTraits r = species_round(&t);
        int role = species_role(&r);
        CHECK(creature_role(&c) == role);
        int kind = creature_kind(&c);
        CHECK(kind == old_first_pick(lineage, role));
        CHECK(KIND_ROLE[kind] == role);
        for (int k = 0; k < 4; k++) {
            c.grown = (float)k * 3.0f; /* a newborn, then past every old line */
            CHECK(sprite_body(&c, &set, SPRITE_BASE_NORMAL).species == kind);
        }
        big_kinds_small += kind == SPECIES_ELEPHANT || kind == SPECIES_RHINO ||
                           kind == SPECIES_HIPPO;
    }
    CHECK(big_kinds_small > 0); /* the sweep reaches them */
}

int main(void)
{
    test_role_table_matches_drawing();
    test_role_table_pinned();
    test_pick_equals_old_first_pick();
    test_creature_drawn_as_its_kind();
    TEST_SUMMARY();
}
