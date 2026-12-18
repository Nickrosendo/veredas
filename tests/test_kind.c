/*
 * test_kind: the drawn animal, moved into the core (kind.c) on 2026-12-18 for
 * the same-species mating rule, gives the same answer as the drawing's pick did
 * before the move, result for result; and the role table, now rules data,
 * agrees with the drawing table and is pinned.
 */
#include "test.h"

#include <math.h> /* NAN */
#include <stdint.h>

#include "gfx_hash.h" /* gfx_mix, the drawing's hash */
#include "creature.h"
#include "kind.h"
#include "species.h" /* SPECIES, the drawing table */
#include "sprite.h"  /* SPRITE_TWO_TILES, SPRITE_THREE_TILES */

/* ---- The drawing's pick as it was before the move (gfx/species.c at
 * c632d59), copied word for word and frozen here, so the sweep below compares
 * the core against the old code and not against itself. ---- */

static uint32_t old_hash(uint32_t lineage, int role)
{
    return gfx_mix(lineage * 0x9E3779B1u ^ (uint32_t)role * 0x85EBCA77u);
}

static bool old_allowed_at(int species, float real_size)
{
    bool small = !(real_size >= SPRITE_TWO_TILES);
    switch (species) {
    case SPECIES_HIPPO:
        return real_size >= SPRITE_THREE_TILES;
    case SPECIES_ARMADILLO:
        return small;
    case SPECIES_ELEPHANT:
    case SPECIES_RHINO:
        return !small;
    default:
        return true;
    }
}

static int old_nth_of_role(int role, int index, bool only_allowed, float real_size)
{
    for (int s = 0; s < SPECIES_COUNT; s++) {
        if (SPECIES[s].role == role && (!only_allowed || old_allowed_at(s, real_size))) {
            if (index == 0) {
                return s;
            }
            index--;
        }
    }
    return -1;
}

static int old_count_of_role(int role, bool only_allowed, float real_size)
{
    int count = 0;
    for (int s = 0; s < SPECIES_COUNT; s++) {
        if (SPECIES[s].role == role && (!only_allowed || old_allowed_at(s, real_size))) {
            count++;
        }
    }
    return count;
}

static int old_pick(uint32_t lineage, int role, float real_size)
{
    int all = old_count_of_role(role, false, real_size);
    if (all == 0) {
        return SPECIES_WOLF;
    }
    uint32_t h = old_hash(lineage, role);
    int pick = old_nth_of_role(role, (int)(h % (uint32_t)all), false, real_size);
    if (old_allowed_at(pick, real_size)) {
        return pick;
    }
    int allowed = old_count_of_role(role, true, real_size);
    uint32_t h2 = gfx_mix(h ^ 0xC2B2AE35u);
    return old_nth_of_role(role, (int)(h2 % (uint32_t)allowed), true, real_size);
}

/* The old first pick, before any size swap. */
static int old_unsized(uint32_t lineage, int role)
{
    int all = old_count_of_role(role, false, 0.0f);
    if (all == 0) {
        return SPECIES_WOLF;
    }
    return old_nth_of_role(role, (int)(old_hash(lineage, role) % (uint32_t)all),
                           false, 0.0f);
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
    CHECK(KIND_TWO_TILES == 3.0f && KIND_THREE_TILES == 6.0f);
}

/* Every family name 0 to 19,999 and a spread of others, every role (and two
 * out of range), sizes across every swap line and a NaN: the core's answers
 * equal the old drawing's, result for result. */
static void test_pick_equals_old_pick(void)
{
    const float sizes[] = {0.0f, 0.3f, 1.0f, 2.99f, 3.0f, 3.01f, 5.99f, 6.0f,
                           6.01f, 9.0f, 40.0f, -1.0f, (float)NAN};
    int n_sizes = (int)(sizeof sizes / sizeof sizes[0]);
    int mismatches = 0, unsized_mismatches = 0, hash_mismatches = 0;
    for (uint32_t i = 0; i < 24000; i++) {
        /* The first 20,000 names as they are, then some far apart ones. */
        uint32_t lineage = i < 20000 ? i : (i * 2654435761u) ^ 0xDEADBEEFu;
        for (int role = -1; role <= ROLE_COUNT; role++) {
            hash_mismatches += species_hash(lineage, role) != old_hash(lineage, role);
            unsized_mismatches += kind_unsized(lineage, role) != old_unsized(lineage, role);
            for (int k = 0; k < n_sizes; k++) {
                mismatches += species_pick(lineage, role, sizes[k]) !=
                              old_pick(lineage, role, sizes[k]);
            }
        }
    }
    CHECK(hash_mismatches == 0);
    CHECK(unsized_mismatches == 0);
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

/* On creatures: creature_kind_drawn is the window's pick (as gfx/sprite.c does it), and
 * creature_kind the size-free pick, which equals the drawn one except where a size
 * swap happened. */
static void test_creature_kinds(void)
{
    Settings set = settings_default();
    int swapped = 0;
    for (uint32_t lineage = 1; lineage < 3000; lineage++) {
        Creature c = creature_of(lineage);
        c.genome.g[GENE_MEAT] = (float)(lineage % 4) * 0.3f;
        c.genome.g[GENE_ARMOUR] = (float)(lineage % 3) * 0.45f;
        c.genome.g[GENE_SWIM] = (float)(lineage % 7) * 0.15f;
        c.genome.g[GENE_WINGS] = (float)(lineage % 11) * 0.1f;
        c.genome.g[GENE_SIZE] = (float)(lineage % 5) * 0.25f;
        c.grown = (float)(lineage % 9) * 1.5f;
        BodyTraits t = species_traits(&c.genome);
        BodyTraits r = species_round(&t);
        int role = species_role(&r);
        CHECK(creature_role(&c) == role);
        int drawn = old_pick(lineage, role, creature_size(&c, &set));
        CHECK(creature_kind_drawn(&c, &set) == drawn);
        CHECK(creature_kind(&c) == old_unsized(lineage, role));
        CHECK(KIND_ROLE[creature_kind(&c)] == role);
        swapped += creature_kind(&c) != drawn;
    }
    /* The sweep reaches the size swaps (hippo, armadillo, elephant, rhino). */
    CHECK(swapped > 0);
}

int main(void)
{
    test_role_table_matches_drawing();
    test_role_table_pinned();
    test_pick_equals_old_pick();
    test_creature_kinds();
    TEST_SUMMARY();
}
