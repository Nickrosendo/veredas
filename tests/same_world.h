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
 * same in runs 46213759379 and 46257258338, rules 7. This machine's for
 * rules 14 (longer fights, 2026-12-04); GitHub's two are still rules 13's,
 * read from run 47306902228's log (Linux gcc and clang alike, Windows MSYS2's
 * gcc), until a GitHub run's log gives rules 14's. */
#define SAME_WORLD_MATHS 0xb7db89c0773a37b4ULL
#define SAME_WORLD_MATHS_CI 0xc17dd76bd4eef6f8ULL
#define SAME_WORLD_MATHS_WINDOWS 0x4df1aecc01c42be0ULL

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
#define SEED_4_96X54 0xcc6aef4b0cc24d73ULL
#define SEED_4_96X54_CI 0xdc121deb0ce9668aULL
#define SEED_4_96X54_WINDOWS 0xc7b5d2f8e606a472ULL

/* Re-pinned on this machine for rules 13 (noticing attacks, 2026-12-04): 97
 * animals growing to 147; GitHub's numbers for it read from run
 * 47306902228's log (Linux gcc and clang alike, Windows MSYS2's gcc).
 * Re-pinned on this machine for rules 14 (longer fights, 2026-12-04): 135
 * animals growing to 166, and SAME_WORLD_MATHS with test_sim's seed 7.
 * GitHub's numbers above, here and for seed 7, are still rules 13's, which
 * nothing matches, until a run's log gives the new. */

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
