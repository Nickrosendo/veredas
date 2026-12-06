/*
 * The cheaper tick study's check on a full-size world (2026-11-25): see
 * same_world.h. Too slow for every "make test" with the memory checkers on,
 * so "make test-slow" runs it; test_same_world.c does a small world every time.
 */
#include "test.h"

#include "same_world.h"

/* Seed 4 at 256 by 144, the window's size, grown 400 ticks (1,147 animals,
 * 277 flyers and 374 at sea when the compared ticks begin), then 300 ticks
 * compared (1,486 animals at the end): the number the code before the study
 * made (commit 5f8f6d3). Re-pinned for rules 7 (health grows with the body,
 * 2026-11-27, and dives that strike harder to match, 2026-11-28): another
 * world, 1,082 animals growing to 1,452. Re-pinned for rules 8 (the steady gene, 2026-12-01):
 * another world, 1156 animals growing to 1505; for rules 9 (the walking
 * search), 1132 growing to 1469; for rules 10 (courtship), 1138 growing to
 * 1460; for rules 11 (the new senses), 1158 growing to 1480; for rules 12
 * (day and night), 1122 growing to 1416; for rules 13 (noticing attacks),
 * 1074 growing to 1391. Still rules 13's: not yet re-pinned for rules 14
 * (longer fights, 2026-12-04), since make test-slow was not run then. */
#define SEED_4_256X144 0xcfa29e832f8202c4ULL
/* None pinned yet for GitHub's machines: its CI does not run make test-slow,
 * so no log has printed this one, on Linux or on Windows. */
#define SEED_4_256X144_CI 0
#define SEED_4_256X144_WINDOWS 0

static void test_full_world_same_as_before(void)
{
    int before = 0, after = 0;
    uint64_t fold = same_world_fold(4, 256, 144, 400, 300, &before, &after);
    CHECK(before > 1000 && after > 1000);
    printf("seed 4 at 256x144, ticks 401-700: 0x%016llx (%d -> %d animals)\n",
           (unsigned long long)fold, before, after);
    same_world_compare(fold, SEED_4_256X144, SEED_4_256X144_CI,
                       SEED_4_256X144_WINDOWS);
}

int main(void)
{
    test_full_world_same_as_before();
    TEST_SUMMARY();
}
