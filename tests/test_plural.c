/* plural: the form of a word that goes with a count, and lines that use it. */
#include "test.h"

#include <stdint.h>
#include <string.h> /* strcmp */

#include "card.h"
#include "chronicle.h"
#include "plural.h"

static void test_forms(void)
{
    CHECK(strcmp(plural(0, "kill", "kills"), "kills") == 0);
    CHECK(strcmp(plural(1, "kill", "kills"), "kill") == 0);
    CHECK(strcmp(plural(2, "kill", "kills"), "kills") == 0);
    CHECK(strcmp(plural(21, "child", "children"), "children") == 0);
    CHECK(strcmp(plural(-1, "kill", "kills"), "kills") == 0);
    /* Past 32 bits the count is not cut: 2^32 + 1 is not 1. */
    CHECK(strcmp(plural(INT64_C(4294967297), "kill", "kills"), "kills") == 0);
}

static bool counts_read(uint32_t young, uint32_t kills, const char *want)
{
    char text[64];
    card_counts_text(young, kills, text, sizeof(text));
    return strcmp(text, want) == 0;
}

static void test_card_counts(void)
{
    CHECK(counts_read(0, 0, "0 young, 0 kills"));
    CHECK(counts_read(0, 1, "0 young, 1 kill"));
    CHECK(counts_read(1, 2, "1 young, 2 kills"));
    CHECK(counts_read(3, UINT32_MAX, "3 young, 4294967295 kills"));
}

/* A scatter's value counts the animal itself too, so 2 is one other. */
static bool scatter_reads(int value, const char *want)
{
    LifeEvent e = {.kind = LIFE_SCATTERED, .value = value, .other_id = 7};
    LifeTally t = {0};
    char text[128];
    chronicle_line(&e, &t, 600, text, sizeof(text));
    return strstr(text, want) != NULL;
}

static void test_story_counts(void)
{
    CHECK(scatter_reads(2, "with 1 other from"));
    CHECK(scatter_reads(3, "with 2 others from"));
}

int main(void)
{
    test_forms();
    test_card_counts();
    test_story_counts();
    TEST_SUMMARY();
}
