/*
 * Shared by test_same_world.c and slow_same_world.c: a world grown from a seed
 * and then stepped tick by tick, folded into one number, to compare with the
 * number the code before the cheaper tick study made (the cheaper tick study,
 * 2026-11-25). A speed-up must not change the world, and "the same" is checked
 * here, not assumed: after every one of the compared ticks, both the world's
 * fingerprint (sim_checksum) and its story's (sim_story_checksum) go into the
 * number, so a difference on any tick, even one that later evened out, shows.
 *
 * The pinned numbers depend on the maths library, as the seed-7 fingerprint
 * in test_sim.c does: the same code gives one number on the machine they were
 * first pinned on and another on GitHub's Linux machines (gcc and clang
 * alike), and Windows another again. So each test pins up to three numbers,
 * one per maths library, told apart by the seed-7 fingerprint (test_sim.c's
 * SEED_7_AFTER_500 and SEED_7_AFTER_500_CI, and GitHub's Windows one, which
 * test_sim.c does not pin), and compares the one that fits. On a machine whose
 * seed-7 fingerprint is none of them, the number is printed for reading. When the rules change, the pinned numbers change with
 * them, like the seed-7 ones; GitHub's are read from a CI run's log.
 */
#ifndef VEREDAS_SAME_WORLD_H
#define VEREDAS_SAME_WORLD_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "settings.h"
#include "sim.h"
#include "test.h" /* CHECK */

/* Seed 7 at 64 by 32 after 500 steps: test_sim.c's SEED_7_AFTER_500 and
 * SEED_7_AFTER_500_CI, on the machine the numbers were first pinned on and on
 * GitHub's Linux machines, and on GitHub's Windows machine (MSYS2's gcc), the
 * same in runs 46213759379 and 46257258338, rules 7. All three re-pinned
 * for rules 15 (hunters that smell prey and about 1,000 animals,
 * 2026-12-08): this machine's from its own test run, GitHub's two read from
 * run 48221679114's log (Linux gcc and clang alike, Windows MSYS2's gcc).
 * All three re-pinned again for soaring (the sky hunting study, 2026-12-09):
 * this machine's from its own test run, GitHub's two read from run
 * 48354299691's log. This machine's re-pinned for the herd (rules 16,
 * 2026-12-11) from its own test run; GitHub's two read from run
 * 49016838134's log (rules 16 with the shoreline rule, 2026-12-12). This
 * machine's re-pinned for the leftover step on by default (rules 17,
 * 2026-12-12) from its own test run; GitHub's two read from run
 * 49054212822's log. All three re-pinned for the held goal (rules 18,
 * 2026-12-13): this machine's from its own test run, GitHub's two read from
 * run 49075821707's log (Linux gcc, Windows MSYS2's gcc). This machine's
 * re-pinned for the season routes (rules 19, 2026-12-13) from its own test
 * run; GitHub's two read from run 49528200174's log (Linux gcc and clang
 * alike, Windows MSYS2's gcc). */
/* This machine's re-pinned for stillness hides and the surprise strike
 * (rules 20, 2026-12-15) from its own test run; GitHub's two read from run
 * 49632226126's log (Linux gcc and clang alike, Windows MSYS2's gcc). */
/* All three re-pinned for the quarry (rules 21, 2026-12-16): this machine's
 * from its own test run, GitHub's two read from run 49897781123's log
 * (Linux gcc and clang alike, Windows MSYS2's gcc). */
/* All three re-pinned for season_inherit_body on (rules 22, 2026-12-16):
 * this machine's from its own test run, GitHub's two read from run
 * 49969881940's log (Linux gcc and clang alike, Windows MSYS2's gcc). */
/* All three re-pinned for the same-species rule on by default (rules 23,
 * 2026-12-18): this machine's from its own test run, GitHub's two read from
 * run 50349445211's log (Linux gcc and clang alike, Windows MSYS2's gcc). */
/* This machine's re-pinned for grudges on by default (rules 24, 2026-12-23)
 * from its own test run; GitHub's two are rules 23's until a run there prints
 * new ones (its Actions are off since 2026-12-20). This machine's again for
 * the child being its mother's animal (rules 25, 2026-12-25). */
#define SAME_WORLD_MATHS 0x4f8f7f2f323ba994ULL
#define SAME_WORLD_MATHS_CI 0x2c9fe08e1e650b58ULL
#define SAME_WORLD_MATHS_WINDOWS 0x44f7f017f73c6bbaULL

/* Seed 4 at 96 by 54, grown 600 ticks, then 300 ticks compared: rules 7's
 * world, 120 animals growing to 161. The number the machine the numbers were
 * first pinned on gives (re-pinned for rules 7: health grows with the body,
 * 2026-11-27, and dives strike harder to match, 2026-11-28); GitHub's Linux
 * machines' (gcc and clang alike, read from run 46213759379's log, commit
 * c39d35a); and GitHub's Windows machine's (MSYS2's gcc, the same in runs
 * 46213759379 and 46257258338). Here, not in test_same_world.c, since
 * 2026-11-30: test_preludethread.c compares with them too. */
/* Re-pinned on this machine for rules 8 to 12 (the meaningful lives plan,
 * 2026-12-01 to 03): rules 12's world, 114 animals growing to 159; GitHub's
 * Linux (gcc and clang alike) and Windows numbers for it read from run
 * 47125495872's log. */
/* This machine's re-pinned for the herd (rules 16, 2026-12-11): 89 animals
 * growing to 93 with the family bond and look-alikes stopping at the
 * shoreline (0x651df8edcdf7333c without the shoreline, 0xd2db960fd51175d5
 * before them); soaring's was 0xb7add5c88bc0cbbd. GitHub's two (Linux gcc
 * and clang alike, Windows MSYS2's gcc) read from run 49016838134's log.
 * This machine's re-pinned for the leftover step on by default (rules 17,
 * 2026-12-12): 100 animals staying at 100; the herd's was
 * 0xc08b0ec4202ea99b. GitHub's two (Linux gcc and clang alike, Windows
 * MSYS2's gcc) read from run 49054212822's log. This machine's re-pinned for
 * the held goal (rules 18, 2026-12-13): 78 animals growing to 105; rules 17's
 * was 0xd1a22b1592e6daab. GitHub's two read from run 49075821707's log
 * (Linux gcc, Windows MSYS2's gcc). */
/* This machine's re-pinned for the season routes (rules 19, 2026-12-13):
 * 72 animals growing to 108 (with fear passed on only by a relative seen
 * running, stoops easier on an exposed animal, talons that can slip:
 * 78 growing to 113);
 * rules 18's was 0xa6ebdd685b61f4da. GitHub's two read from run
 * 49528200174's log. */
/* This machine's re-pinned for stillness hides and the surprise strike
 * (rules 20, 2026-12-15): 92 animals falling to 90; rules 19's was
 * 0x7523c60a17b7afb2. GitHub's two read from run 49632226126's log. */
/* This machine's re-pinned for the quarry (rules 21, 2026-12-15): 83 animals
 * growing to 101; rules 20's was 0x341095b87f05320a. GitHub's two read from
 * run 49897781123's log. */
/* This machine's re-pinned for season_inherit_body on (rules 22, 2026-12-16):
 * 83 animals growing to 101; rules 21's was 0x1b4026acc999bdbd. GitHub's two
 * read from run 49969881940's log. */
/* This machine's re-pinned for the same-species rule on by default (rules
 * 23, 2026-12-18): 87 animals growing to 104; rules 22's was
 * 0x5302058010e7501b. GitHub's two read from run 50349445211's log. */
/* This machine's re-pinned for the records counting only the grown
 * (creature_grown, 2026-12-22): the world's fingerprint is the same on every
 * one of the 300 ticks (0xb1edccf02bfccc4f folded alone, before and after),
 * only the story's changes, since a giant is now told when it is grown.
 * Rules 23's was 0xb6deaf3bccbdf302. GitHub's Actions are off (2026-12-20),
 * so its two (rules 23's: 0x9981185d1fb13dd3 and 0x6eecc8ba3d1dd38c) could
 * not be read again: 0, not compared, until a CI run prints them. */
/* This machine's re-pinned for grudges on by default (rules 24, 2026-12-23):
 * 87 animals growing to 104, as under rules 23, whose number was
 * 0xabea627140cf45b5; the fathers and the grudges are now in the fingerprint. */
/* This machine's re-pinned for the child being its mother's animal and closer
 * relatives (rules 25, 2026-12-25): 95 animals growing to 98; rules 24's was
 * 0xb942c4708a94398c. */
#define SEED_4_96X54 0xbf7c72ec845543f9ULL
#define SEED_4_96X54_CI 0
#define SEED_4_96X54_WINDOWS 0

/* Re-pinned for rules 15 (hunters that smell prey and about 1,000 animals,
 * 2026-12-08): 73 animals growing to 100 on every machine. This machine's
 * from its own test run; GitHub's, here and for seed 7, read from run
 * 48221679114's log (Linux gcc and clang alike, Windows MSYS2's gcc). Rules
 * 14's were 0x290bfd92d9c569ad, 0xc16602dbb94225f2 and 0x52921af112698811.
 * Re-pinned for soaring (2026-12-09): 80 animals growing to 96 on every
 * machine; this machine's from its own test run, GitHub's read from run
 * 48354299691's log. Rules 15's were 0x22b0578069a7a47b, 0xe5488b4b0a68953f
 * and 0xfdd784c0c439c62e. */

/* Which maths library this machine has, as far as the pinned numbers go. */
typedef enum {
    SAME_WORLD_LOCAL, /* the machine the numbers were first pinned on */
    SAME_WORLD_CI,    /* GitHub's Linux machines */
    SAME_WORLD_WINDOWS, /* GitHub's Windows machine */
    SAME_WORLD_OTHER  /* neither: nothing pinned to compare with */
} SameWorldMaths;

/* Tells this machine's maths library apart by seed 7's fingerprint. */
static SameWorldMaths same_world_maths(void)
{
    Settings set = settings_default();
    Sim s;
    if (!sim_init(&s, &set, 7, 64, 32)) {
        return SAME_WORLD_OTHER;
    }
    for (int i = 0; i < 500; i++) {
        sim_step(&s);
    }
    uint64_t seven = sim_checksum(&s);
    sim_free(&s);
    if (seven == SAME_WORLD_MATHS) {
        return SAME_WORLD_LOCAL;
    }
    if (seven == SAME_WORLD_MATHS_CI) {
        return SAME_WORLD_CI;
    }
    return seven == SAME_WORLD_MATHS_WINDOWS ? SAME_WORLD_WINDOWS : SAME_WORLD_OTHER;
}

/* Checks fold against the number pinned for this machine's maths: local, or
 * ci or windows where one has been read from GitHub (0 for none yet). Where
 * nothing is pinned for it, says so instead. Returns whether it compared. */
static bool same_world_compare(uint64_t fold, uint64_t local, uint64_t ci,
                               uint64_t windows)
{
    SameWorldMaths maths = same_world_maths();
    uint64_t pinned = maths == SAME_WORLD_LOCAL     ? local
                      : maths == SAME_WORLD_CI      ? ci
                      : maths == SAME_WORLD_WINDOWS ? windows
                                                    : 0;
    if (pinned == 0) {
        printf("  (no number pinned for this maths library: not compared)\n");
        return false;
    }
    CHECK(fold == pinned);
    return true;
}

/* Grows seed's world, w by h, for grow ticks, then steps it ticks more,
 * folding each of those ticks' two fingerprints into the answer (as
 * tests/tick_report.c does). *before and *after are how many animals were
 * alive when the compared ticks began and ended; 0 on a failed start. */
static uint64_t same_world_fold(uint64_t seed, int w, int h, int grow, int ticks,
                                int *before, int *after)
{
    Settings set = settings_default();
    Sim s;
    *before = *after = 0;
    if (!sim_init(&s, &set, seed, w, h)) {
        return 0;
    }
    for (int i = 0; i < grow; i++) {
        sim_step(&s);
    }
    *before = s.pool.count;
    uint64_t fold = 0;
    for (int i = 0; i < ticks; i++) {
        sim_step(&s);
        /* 1099511628211 is the 64-bit FNV prime: multiplying by it spreads
         * every bit of the number so far before the next fingerprint is
         * mixed in with ^ (exclusive or). */
        fold = fold * 1099511628211ULL ^ sim_checksum(&s);
        fold = fold * 1099511628211ULL ^ sim_story_checksum(&s);
    }
    *after = s.pool.count;
    sim_free(&s);
    return fold;
}

#endif
