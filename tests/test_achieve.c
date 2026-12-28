/*
 * The achievement rules (achieve.h): each is made to happen by hand in a small
 * world that does not step, so one test changes one thing. What the shared
 * rules leave out is checked beside what they let in.
 */
#include "test.h"

#include <string.h> /* strcmp */

#include "achieve.h"
#include "actions.h"
#include "chronicle.h"
#include "creature.h"
#include "grudge.h"
#include "settings.h"
#include "sim.h"
#include "weather.h"

/* A world, the notices of it, and a player watching. */
typedef struct {
    Sim s;
    Notices n;
    AchieveWatch w;
    AchieveView v;
} Bench;

static void open_bench(Bench *b)
{
    *b = (Bench){0};
    Settings set = settings_default();
    CHECK(sim_init(&b->s, &set, 3, 64, 32));
    b->v.counts = true;
}

static uint32_t look(Bench *b)
{
    return achieve_look(&b->w, &b->s, &b->n, &b->v);
}

/* The world moves on by ticks, and the player looks. */
static uint32_t after(Bench *b, uint64_t ticks)
{
    b->s.tick += ticks;
    return look(b);
}

static bool has(uint32_t got, int k)
{
    return (got & ACHIEVE_BIT(k)) != 0;
}

/* The k-th living creature. */
static Creature *living(Bench *b, int k)
{
    for (int i = 0; i < b->s.pool.capacity; i++) {
        if (b->s.pool.items[i].alive && k-- == 0) {
            return &b->s.pool.items[i];
        }
    }
    return NULL;
}

static void follow(Bench *b, const Creature *c)
{
    b->v.following = true;
    b->v.followed = c->id;
}

static void star(Bench *b, uint32_t id)
{
    b->n.starred[b->n.starred_count++] = id;
}

static void note(Bench *b, Creature *c, int kind)
{
    chronicle_note(&b->s.chronicle, c,
                   (LifeEvent){.tick = (uint32_t)b->s.tick, .kind = (uint8_t)kind});
}

static void dies(Bench *b, Creature *c)
{
    pool_kill(&b->s.pool, &b->s.world, (int)(c - b->s.pool.items), &b->s.set, DEATH_WOUNDS);
}

static int season(const Bench *b)
{
    return b->s.set.ticks_per_year / 4;
}

static void test_names(void)
{
    CHECK(ACHIEVE_COUNT == 22);
    for (int i = 0; i < ACHIEVE_COUNT; i++) {
        CHECK(strlen(achieve_id(i)) > 1 && strlen(achieve_title(i)) > 1);
        for (int j = 0; j < i; j++) {
            CHECK(strcmp(achieve_id(i), achieve_id(j)) != 0);
        }
    }
    CHECK(strcmp(achieve_id(ACHIEVE_HELLO_YOU), "HELLO_YOU") == 0);
    CHECK(strcmp(achieve_title(ACHIEVE_WHAT_IF), "What If") == 0);
    CHECK(strcmp(achieve_id(ACHIEVE_COUNT), "?") == 0);
    CHECK(strcmp(achieve_title(-1), "?") == 0);
}

/* A followed animal's events are told, once each time they happen, and an
 * animal nobody chose earns nothing. */
static void test_your_animals_life(void)
{
    static const struct { int event, achievement; } LIFE[] = {
        {LIFE_CHILD, ACHIEVE_NEW_ARRIVAL}, {LIFE_KILL, ACHIEVE_FIRST_HUNT},
        {LIFE_SLEPT, ACHIEVE_LONG_SLEEP},  {LIFE_GIANT, ACHIEVE_GIANT},
    };
    for (size_t i = 0; i < sizeof(LIFE) / sizeof(LIFE[0]); i++) {
        Bench b;
        open_bench(&b);
        Creature *mine = living(&b, 0), *other = living(&b, 1);
        mine->tally = other->tally = (LifeTally){.flags = TALLY_FOUNDER};
        follow(&b, mine);
        CHECK(look(&b) == 0);
        note(&b, other, LIFE[i].event);
        CHECK(after(&b, 1) == 0); /* not the player's */
        note(&b, mine, LIFE[i].event);
        CHECK(after(&b, 1) == ACHIEVE_BIT(LIFE[i].achievement));
        CHECK(after(&b, 1) == 0);
        sim_free(&b.s);
    }
}

/* A star makes an animal the player's as following does; what it did before
 * the star does not count, nor does a hunter's second kill as its first. */
static void test_starred_and_before(void)
{
    Bench b;
    open_bench(&b);
    Creature *c = living(&b, 0);
    c->tally = (LifeTally){.flags = TALLY_FOUNDER};
    CHECK(look(&b) == 0);
    note(&b, c, LIFE_KILL);
    note(&b, c, LIFE_CHILD);
    note(&b, c, LIFE_SLEPT);
    b.s.tick++;
    star(&b, c->id);
    CHECK(look(&b) == 0);
    note(&b, c, LIFE_KILL);
    CHECK(after(&b, 1) == 0);
    note(&b, c, LIFE_CHILD);
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_NEW_ARRIVAL));
    b.n.starred_count = 0; /* the star taken back */
    CHECK(after(&b, 1) == 0);
    note(&b, c, LIFE_CHILD);
    CHECK(after(&b, 1) == 0);
    sim_free(&b.s);
}

/* What happens in a skip is not told, and is known afterwards. */
static void test_a_skip_does_not_count(void)
{
    Bench b;
    open_bench(&b);
    Creature *c = living(&b, 0);
    c->tally = (LifeTally){.flags = TALLY_FOUNDER};
    follow(&b, c);
    look(&b);
    b.v.counts = false;
    note(&b, c, LIFE_CHILD);
    CHECK(after(&b, 5) == 0);
    note(&b, c, LIFE_WOUNDED);
    b.v.counts = true;
    CHECK(after(&b, 5) == 0);
    note(&b, c, LIFE_SURVIVED); /* the wound was the skip's */
    CHECK(after(&b, 1) == 0);
    note(&b, c, LIFE_CHILD);
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_NEW_ARRIVAL));
    sim_free(&b.s);
}

/* Ids are never given twice in a world, but a save file altered by hand could
 * hold one many times over: the first is taken, and no array is overrun. */
static void test_one_id_many_times(void)
{
    Bench b;
    open_bench(&b);
    Creature *first = living(&b, 0);
    first->tally = (LifeTally){.flags = TALLY_FOUNDER};
    int same = 0;
    for (int i = 0; i < b.s.pool.capacity; i++) {
        if (b.s.pool.items[i].alive) {
            b.s.pool.items[i].id = first->id;
            same++;
        }
    }
    CHECK(same > ACHIEVE_LIVES);
    follow(&b, first);
    look(&b);
    CHECK(b.w.lives_count == 1);
    note(&b, first, LIFE_CHILD);
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_NEW_ARRIVAL));
    sim_free(&b.s);
}

/* Becoming the oldest alive earns nothing: it happens about once in ten years
 * in a world, too rare to keep (dropped by the owner, 2026-12-24). */
static void test_oldest_is_no_achievement(void)
{
    Bench b;
    open_bench(&b);
    Creature *c = living(&b, 0);
    c->tally = (LifeTally){.flags = TALLY_FOUNDER};
    follow(&b, c);
    look(&b);
    note(&b, c, LIFE_OLDEST);
    CHECK(after(&b, 1) == 0);
    sim_free(&b.s);
}

static void test_still_standing(void)
{
    Bench b;
    open_bench(&b);
    Creature *c = living(&b, 0);
    follow(&b, c);
    look(&b);
    note(&b, c, LIFE_SURVIVED); /* a fight with no bad wound */
    CHECK(after(&b, 1) == 0);
    note(&b, c, LIFE_WOUNDED);
    CHECK(after(&b, 1) == 0);
    note(&b, c, LIFE_SURVIVED);
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_STILL_STANDING));
    note(&b, c, LIFE_SURVIVED);
    CHECK(after(&b, 1) == 0);
    sim_free(&b.s);
}

/* Three moves since it was chosen, whatever it did before. */
static void test_wanderer(void)
{
    Bench b;
    open_bench(&b);
    Creature *c = living(&b, 0);
    note(&b, c, LIFE_MOVED);
    note(&b, c, LIFE_MOVED);
    follow(&b, c);
    look(&b);
    for (int k = 1; k <= ACHIEVE_MOVES; k++) {
        note(&b, c, LIFE_MOVED);
        CHECK(has(after(&b, 1), ACHIEVE_WANDERER) == (k == ACHIEVE_MOVES));
    }
    sim_free(&b.s);
}

static void test_kills_from_the_air_and_at_sea(void)
{
    Bench b;
    open_bench(&b);
    Creature *c = living(&b, 0);
    c->tally.kills = 5;
    follow(&b, c);
    look(&b);
    c->tally.dive_kills++;
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_FROM_ABOVE));
    c->tally.sea_kills++;
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_BELOW_THE_SURFACE));
    sim_free(&b.s);
}

/* What it did on the tick it died is read from its fall: its slot is free for
 * the next birth at once. */
static void test_last_act(void)
{
    Bench b;
    open_bench(&b);
    Creature *c = living(&b, 0);
    c->tally = (LifeTally){.flags = TALLY_FOUNDER};
    star(&b, c->id);
    look(&b);
    note(&b, c, LIFE_KILL);
    dies(&b, c);
    c->id = 999999; /* a newborn in its slot, with a tally of its own */
    c->alive = true;
    c->tally.children = 7;
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_FIRST_HUNT));
    note(&b, c, LIFE_CHILD);
    CHECK(after(&b, 1) == 0);
    sim_free(&b.s);
}

/* The one driven off, and one of the herd that did it. */
static void test_the_herd_remembers(void)
{
    Bench b;
    open_bench(&b);
    Creature *killer = living(&b, 0), *herd = living(&b, 1);
    b.s.tick = 1000;
    follow(&b, killer);
    look(&b);
    b.s.pool.now = (uint32_t)b.s.tick;
    grudge_drive_off(&b.s.pool, (int)(killer - b.s.pool.items), 3, 3);
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_HERD_REMEMBERS));
    CHECK(after(&b, 1) == 0);

    killer->driven = DRIVEN_NOT;
    follow(&b, herd);
    herd->aim.kind = AIM_QUARRY;
    herd->aim.grudge = CHARGE_HERD;
    herd->aim.quarry_id = killer->id;
    herd->aim.quarry_slot = (int)(killer - b.s.pool.items);
    CHECK(after(&b, 1) == 0); /* going at it, nothing yet */
    b.s.pool.now = (uint32_t)b.s.tick;
    grudge_drive_off(&b.s.pool, (int)(killer - b.s.pool.items), 3, 3);
    herd->aim.kind = AIM_NONE; /* its goal ends as the killer runs */
    herd->aim.grudge = CHARGE_NONE;
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_HERD_REMEMBERS));

    /* A charge given up, and the killer driven off by others later: no. */
    killer->driven = DRIVEN_NOT;
    herd->aim.kind = AIM_QUARRY;
    herd->aim.grudge = CHARGE_HERD;
    look(&b);
    herd->aim.kind = AIM_NONE;
    herd->aim.grudge = CHARGE_NONE;
    CHECK(after(&b, 1) == 0);
    b.s.pool.now = (uint32_t)b.s.tick;
    grudge_drive_off(&b.s.pool, (int)(killer - b.s.pool.items), 3, 3);
    CHECK(after(&b, 1) == 0);
    sim_free(&b.s);
}

/* One animal followed for a season without a break. A star is not enough. */
static void test_hello_you(void)
{
    Bench b;
    open_bench(&b);
    Creature *c = living(&b, 0), *d = living(&b, 1);
    star(&b, d->id);
    follow(&b, c);
    look(&b);
    CHECK(!has(after(&b, (uint64_t)season(&b) - 1), ACHIEVE_HELLO_YOU));
    b.v.following = false; /* let go: it starts again */
    after(&b, 1);
    follow(&b, c);
    look(&b);
    CHECK(!has(after(&b, (uint64_t)season(&b) - 1), ACHIEVE_HELLO_YOU));
    CHECK(has(after(&b, 1), ACHIEVE_HELLO_YOU));
    sim_free(&b.s);
}

/* Followed from its first season without a break until it died. */
static void test_first_step_to_last(void)
{
    enum { YOUNG, OLD, LET_GO, SKIPPED, CASES };
    for (int k = 0; k < CASES; k++) {
        Bench b;
        open_bench(&b);
        Creature *c = living(&b, 0);
        c->age = (uint32_t)season(&b) + (k == OLD ? 1u : 0u);
        follow(&b, c);
        look(&b);
        CHECK(!has(after(&b, 400), ACHIEVE_FIRST_STEP_TO_LAST));
        c->age += 400;
        if (k == LET_GO) {
            b.v.following = false;
            after(&b, 1);
            b.v.following = true;
            look(&b);
        } else if (k == SKIPPED) {
            b.v.counts = false;
            after(&b, 600);
            b.v.counts = true;
            look(&b);
        }
        dies(&b, c);
        /* The window may have let go of the dead animal already, or not. */
        b.v.following = k != YOUNG;
        CHECK(has(after(&b, 1), ACHIEVE_FIRST_STEP_TO_LAST) == (k == YOUNG));
        sim_free(&b.s);
    }
}

static void test_three_generations(void)
{
    Bench b;
    open_bench(&b);
    Creature *old = living(&b, 0), *mid = living(&b, 1), *young = living(&b, 2);
    old->tally.flags |= TALLY_FOUNDER;
    mid->tally.flags &= (uint8_t)~TALLY_FOUNDER;
    young->tally.flags &= (uint8_t)~TALLY_FOUNDER;
    mid->tally.parents[0] = 777777;
    mid->tally.parents[1] = old->id;
    young->tally.parents[0] = mid->id;
    young->tally.parents[1] = 888888;
    star(&b, mid->id); /* a star on the middle one is not following it */
    follow(&b, old);
    look(&b);
    follow(&b, young);
    CHECK(after(&b, 1) == 0);
    follow(&b, mid);
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_THREE_GENERATIONS));
    sim_free(&b.s);
}

/* Its story opened after it died; not one never chosen, nor one open since
 * before the death. */
static void test_life_in_lines(void)
{
    Bench b;
    open_bench(&b);
    Creature *c = living(&b, 0), *stranger = living(&b, 1);
    follow(&b, c);
    look(&b);
    b.v.story_open = true;
    b.v.story = c->id;
    CHECK(after(&b, 1) == 0); /* alive */
    uint32_t id = c->id, other = stranger->id;
    dies(&b, c);
    dies(&b, stranger);
    b.v.following = false;
    CHECK(!has(after(&b, 1), ACHIEVE_LIFE_IN_LINES)); /* the page was open already */
    b.v.story_open = false;
    look(&b);
    b.v.story_open = true;
    b.v.story = other;
    CHECK(look(&b) == 0);
    b.v.story = id;
    CHECK(look(&b) == ACHIEVE_BIT(ACHIEVE_LIFE_IN_LINES));
    sim_free(&b.s);
}

/* A death card brought back by a save is the player's animal's. */
static void test_mourned_after_a_load(void)
{
    Bench b;
    open_bench(&b);
    b.v.mourning = true;
    b.v.mourned = 424242;
    look(&b);
    CHECK(achieve_followed_killer(&b.w, 424242) == ACHIEVE_BIT(ACHIEVE_OTHER_SIDE));
    CHECK(achieve_followed_killer(&b.w, 424243) == 0);
    sim_free(&b.s);
}

static void test_other_side(void)
{
    Bench b;
    open_bench(&b);
    Creature *c = living(&b, 0), *stranger = living(&b, 1);
    follow(&b, c);
    look(&b);
    uint32_t id = c->id;
    dies(&b, c);
    b.v.following = false;
    after(&b, 1);
    CHECK(achieve_followed_killer(&b.w, id) == ACHIEVE_BIT(ACHIEVE_OTHER_SIDE));
    CHECK(achieve_followed_killer(&b.w, stranger->id) == 0);
    sim_free(&b.s);
}

static void test_notices(void)
{
    static const struct { int what, achievement; } NEWS[] = {
        {NOTICE_KIND, ACHIEVE_SOMETHING_NEW}, {NOTICE_CROSSED, ACHIEVE_LEAVING_THE_LAND},
        {NOTICE_TACTIC, ACHIEVE_WORKED_IT_OUT}, {NOTICE_SPREAD, ACHIEVE_GIFT_THAT_LASTS},
    };
    Bench b;
    open_bench(&b);
    notices_tell(&b.n, b.s.tick, NOTICE_NOBODY, NOTICE_KIND, (NoticeSays){0});
    CHECK(look(&b) == 0);
    b.s.tick += (uint64_t)b.s.set.stats_every;
    for (int i = 0; i < 4; i++) {
        notices_tell(&b.n, b.s.tick, NOTICE_NOBODY, NEWS[i].what, (NoticeSays){0});
        CHECK(look(&b) == ACHIEVE_BIT(NEWS[i].achievement));
        CHECK(look(&b) == 0);
    }
    notices_add(&b.n, b.s.tick, NOTICE_NOBODY, "other news");
    CHECK(look(&b) == 0);
    /* More at once than the list keeps: the newest are still read. */
    for (int i = 0; i < 2 * NOTICES_KEPT; i++) {
        notices_tell(&b.n, b.s.tick, NOTICE_NOBODY, NOTICE_TACTIC, (NoticeSays){0});
    }
    CHECK(look(&b) == ACHIEVE_BIT(ACHIEVE_WORKED_IT_OUT));
    /* A skip's news, told in it, and at the first sample after it. */
    b.v.counts = false;
    b.s.tick += 600;
    notices_tell(&b.n, b.s.tick, NOTICE_NOBODY, NOTICE_KIND, (NoticeSays){0});
    CHECK(look(&b) == 0);
    b.v.counts = true;
    CHECK(after(&b, 1) == 0);
    b.s.tick += (uint64_t)b.s.set.stats_every - 1;
    notices_tell(&b.n, b.s.tick, NOTICE_NOBODY, NOTICE_KIND, (NoticeSays){0});
    CHECK(look(&b) == 0);
    b.s.tick += (uint64_t)b.s.set.stats_every;
    notices_tell(&b.n, b.s.tick, NOTICE_NOBODY, NOTICE_KIND, (NoticeSays){0});
    CHECK(look(&b) == ACHIEVE_BIT(ACHIEVE_SOMETHING_NEW));
    sim_free(&b.s);
}

/* 25 years of watching, a skip's years left out; kept through a break. */
static void test_quarter_century(void)
{
    Bench b;
    open_bench(&b);
    uint64_t year = (uint64_t)b.s.set.ticks_per_year;
    b.s.tick = 2 * year; /* the ancestors' years are not watched */
    look(&b);
    CHECK(after(&b, 20 * year) == 0);
    b.v.counts = false;
    CHECK(after(&b, 20 * year) == 0);
    b.v.counts = true;
    CHECK(look(&b) == 0);
    CHECK(after(&b, 4 * year) == 0);
    achieve_rest(&b.w);
    CHECK(look(&b) == 0);
    CHECK(after(&b, year - 1) == 0);
    CHECK(after(&b, 1) == ACHIEVE_BIT(ACHIEVE_QUARTER_CENTURY));
    sim_free(&b.s);
}

/* Yours when the winter began and still yours, and alive, when it ended. */
static void test_hard_winter(void)
{
    enum { LIVES, DIES, CHOSEN_LATE, REPLACED, DROUGHT, CASES };
    for (int k = 0; k < CASES; k++) {
        Bench b;
        open_bench(&b);
        Creature *c = living(&b, 0);
        if (k != CHOSEN_LATE) {
            follow(&b, c);
        }
        look(&b);
        b.s.weather = (Weather){k == DROUGHT ? WEATHER_DROUGHT : WEATHER_HARD_WINTER,
                                b.s.tick + (uint64_t)season(&b)};
        CHECK(after(&b, 1) == 0);
        follow(&b, c);
        CHECK(!has(after(&b, (uint64_t)season(&b) - 3), ACHIEVE_HARD_WINTER));
        if (k == DIES) {
            dies(&b, c);
        } else if (k == REPLACED) {
            b.s.weather = (Weather){WEATHER_WARM_YEAR, b.s.tick + 150};
        }
        CHECK(!has(after(&b, 1), ACHIEVE_HARD_WINTER));
        CHECK(has(after(&b, 1), ACHIEVE_HARD_WINTER) == (k == LIVES));
        b.s.weather = (Weather){0};
        CHECK(!has(after(&b, 1), ACHIEVE_HARD_WINTER));
        sim_free(&b.s);
    }
}

static void test_what_if(void)
{
    Bench a, b;
    open_bench(&a);
    open_bench(&b);
    CHECK(actions_weather(&a.s, WEATHER_DROUGHT));
    CHECK(actions_weather(&b.s, WEATHER_DROUGHT));
    CHECK(achieve_compared(&a.s, &b.s) == 0); /* the same past */
    CHECK(actions_weather(&b.s, WEATHER_HARD_WINTER));
    CHECK(achieve_compared(&a.s, &b.s) == ACHIEVE_BIT(ACHIEVE_WHAT_IF));
    CHECK(achieve_compared(&b.s, &a.s) == ACHIEVE_BIT(ACHIEVE_WHAT_IF));
    CHECK(actions_weather(&a.s, WEATHER_DROUGHT)); /* as many, but another */
    CHECK(achieve_compared(&a.s, &b.s) == ACHIEVE_BIT(ACHIEVE_WHAT_IF));
    sim_free(&a.s);
    sim_free(&b.s);
}

/* Each is told once: printed when asked, and passed to the pack when it has
 * somewhere to pass it. */
static char passed[64];
static void pass_on(const char *id)
{
    snprintf(passed + strlen(passed), sizeof(passed) - strlen(passed), "%s;", id);
}

static void test_tell(void)
{
    uint32_t told = 0;
    FILE *f = tmpfile();
    CHECK(f != NULL);
    if (f == NULL) {
        return;
    }
    achieve_tell(&told, ACHIEVE_BIT(ACHIEVE_GIANT) | ACHIEVE_BIT(ACHIEVE_WHAT_IF), pass_on, f);
    achieve_tell(&told, ACHIEVE_BIT(ACHIEVE_GIANT), pass_on, f);
    CHECK(told == (ACHIEVE_BIT(ACHIEVE_GIANT) | ACHIEVE_BIT(ACHIEVE_WHAT_IF)));
    CHECK(strcmp(passed, "GIANT;WHAT_IF;") == 0);
    achieve_tell(&told, ACHIEVE_BIT(ACHIEVE_LONG_SLEEP), NULL, NULL);
    CHECK(told & ACHIEVE_BIT(ACHIEVE_LONG_SLEEP));
    char text[128];
    rewind(f);
    size_t n = fread(text, 1, sizeof(text) - 1, f);
    text[n] = '\0';
    CHECK(strcmp(text, "earned GIANT (Giant)\nearned WHAT_IF (What If)\n") == 0);
    fclose(f);
}

/* Looking leaves the world as it is: the same world, watched and not. */
static void test_reads_only(void)
{
    Settings set = settings_default();
    Sim plain;
    CHECK(sim_init(&plain, &set, 3, 64, 32));
    Bench b;
    open_bench(&b);
    for (int t = 0; t < 1200; t++) {
        sim_step(&plain);
        sim_step(&b.s);
        const Creature *c = living(&b, t / 40 % 5);
        if (c != NULL) {
            follow(&b, c);
        }
        notices_check(&b.n, &b.s);
        look(&b);
    }
    CHECK(sim_checksum(&plain) == sim_checksum(&b.s));
    CHECK(sim_story_checksum(&plain) == sim_story_checksum(&b.s));
    sim_free(&plain);
    sim_free(&b.s);
}

int main(void)
{
    test_names();
    test_your_animals_life();
    test_starred_and_before();
    test_a_skip_does_not_count();
    test_one_id_many_times();
    test_oldest_is_no_achievement();
    test_still_standing();
    test_wanderer();
    test_kills_from_the_air_and_at_sea();
    test_last_act();
    test_the_herd_remembers();
    test_hello_you();
    test_first_step_to_last();
    test_three_generations();
    test_life_in_lines();
    test_mourned_after_a_load();
    test_other_side();
    test_notices();
    test_quarter_century();
    test_hard_winter();
    test_what_if();
    test_tell();
    test_reads_only();
    TEST_SUMMARY();
}
