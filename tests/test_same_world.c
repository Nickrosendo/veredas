/*
 * The world is the same, tick for tick, after the cheaper tick study's
 * speed-ups (2026-11-25) as before them: see same_world.h. This one is small
 * enough for every "make test"; slow_same_world.c does a full-size world of
 * well over a thousand animals in "make test-slow".
 */
#include "test.h"

#include "same_world.h"

/* Seed 4 at 96 by 54, grown 600 ticks (106 animals, a sixth of them flyers
 * and half at sea), then 300 ticks compared (148 animals at the end): the
 * number the code before the study made (commit 5f8f6d3), on gcc and clang.
 * Re-pinned for rules 7 (health grows with the body, 2026-11-27, and dives
 * strike harder to match, 2026-11-28): another world, 120 animals growing to
 * 161. Re-pinned for rules 8 (the steady gene, 2026-12-01): another world,
 * 112 animals growing to 146; for rules 9 (the walking search), 108 growing
 * to 156; for rules 10 (courtship), 109 growing to 163; for rules 11 (the
 * new senses), 112 growing to 167; for rules 12 (day and night), 114
 * growing to 159. */
#define SEED_4_96X54 0xbe640898b300c496ULL

static void test_small_world_same_as_before(void)
{
    int before = 0, after = 0;
    uint64_t fold = same_world_fold(4, 96, 54, 600, 300, &before, &after);
    CHECK(before > 0 && after > 0);
    printf("seed 4 at 96x54, ticks 601-900: 0x%016llx (%d -> %d animals)\n",
           (unsigned long long)fold, before, after);
    if (same_world_maths_as_pinned()) {
        CHECK(fold == SEED_4_96X54);
    } else {
        printf("  (another maths library: not compared with the pinned value)\n");
    }
}

int main(void)
{
    test_small_world_same_as_before();
    TEST_SUMMARY();
}
