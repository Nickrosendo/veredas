/*
 * The shown world's ticks on their own thread (tickthread.h) must give the
 * same world, tick for tick, as ticks run on the main thread: with the worker
 * ticking while the main thread takes snapshots, with the world taken back
 * for a player's action between two ticks, and without a thread at all (the
 * browser's way). The thread checker (make test-threads) runs these too.
 */
#include "test.h"

#include <string.h> /* memcmp */

#include "actions.h"
#include "settings.h"
#include "sim.h"
#include "snapshot.h"
#include "tickthread.h"
#include "weather.h"

/* A snapshot against a plain world at the same tick: the counts and every
 * living creature. */
static bool same_as(const Sim *plain, const Sim *view)
{
    if (plain->tick != view->tick || plain->pool.count != view->pool.count ||
        memcmp(&plain->stats, &view->stats, sizeof(plain->stats)) != 0) {
        return false;
    }
    for (int i = 0; i < plain->pool.capacity; i++) {
        const Creature *a = &plain->pool.items[i], *b = &view->pool.items[i];
        if (a->alive != b->alive || (a->alive && memcmp(a, b, sizeof(*a)) != 0)) {
            return false;
        }
    }
    return true;
}

/* The plain world stepped up to tick. */
static void plain_to(Sim *plain, uint64_t tick)
{
    while (plain->tick < tick && !sim_is_over(plain)) {
        sim_step(plain);
    }
}

/* The worker ticks while the main thread asks for more in uneven steps and
 * shows whatever is ready and due: every snapshot shown is the plain world
 * at its tick, and the world ends where the plain one does. */
static void test_same_world_through_the_thread(void)
{
    Settings set = settings_default();
    Sim plain, world;
    CHECK(sim_init(&plain, &set, 4, 64, 32));
    CHECK(sim_init(&world, &set, 4, 64, 32));
    TickThread t;
    CHECK(tickthread_init(&t, &world));
    CHECK(tickthread_start(&t));
    CHECK(tickthread_give(&t, 1));
    uint64_t due = 0;
    int shown = 0, differ = 0;
    for (int frame = 0; frame < 400; frame++) {
        due += (uint64_t)(frame % 3); /* 0, 1 or 2 ticks a frame */
        tickthread_ask(&t, due + 1); /* one ahead, as the window asks */
        if (frame % 4 == 0) {
            /* Time passing, now and then: under the memory checkers a tick
             * is slow, and the main thread would otherwise outrun it. */
            tickthread_wait(&t);
        }
        uint64_t moved = tickthread_newest(&t, due);
        const Sim *v = tickthread_view(&t);
        CHECK(v->tick <= due);
        if (moved > 0) {
            shown++;
            plain_to(&plain, v->tick);
            differ += !same_as(&plain, v);
        }
    }
    tickthread_ask(&t, due);
    tickthread_wait(&t);
    tickthread_take(&t);
    plain_to(&plain, world.tick);
    CHECK(shown > 50);
    CHECK(differ == 0);
    CHECK(sim_checksum(&plain) == sim_checksum(&world));
    tickthread_stop(&t);
    sim_free(&plain);
    sim_free(&world);
}

/* A player's action between two ticks: the world taken back, a gift and a
 * storm added on the main thread, the snapshot filled again, the world given
 * back. The same actions at the same ticks in the plain world give the same
 * world, and the snapshot shows the gift at once. */
static void test_actions_between_ticks(void)
{
    Settings set = settings_default();
    Sim plain, world;
    CHECK(sim_init(&plain, &set, 6, 64, 32));
    CHECK(sim_init(&world, &set, 6, 64, 32));
    TickThread t;
    CHECK(tickthread_init(&t, &world));
    CHECK(tickthread_start(&t));
    CHECK(tickthread_give(&t, 0));
    int gifts = 0;
    for (int round = 0; round < 12; round++) {
        tickthread_ask(&t, world.tick + 0u); /* nothing new: read below */
        uint64_t at = (uint64_t)(round + 1) * 25u;
        tickthread_ask(&t, at);
        tickthread_take(&t); /* may land mid-way: whatever tick it is */
        uint64_t now = world.tick;
        plain_to(&plain, now);
        CHECK(plain.tick == now);
        /* The first living body gets a gene, both worlds alike. */
        for (int i = 0; i < world.pool.capacity; i++) {
            const Creature *c = &world.pool.items[i];
            if (c->alive) {
                float value = c->genome.g[0] < 0.5f ? 0.8f : 0.2f;
                bool a = actions_give_trait(&world, c->id, 0, value);
                bool b = actions_give_trait(&plain, c->id, 0, value);
                CHECK(a == b);
                gifts += a;
                break;
            }
        }
        if (round % 4 == 0) {
            CHECK(actions_weather(&world, WEATHER_DROUGHT));
            CHECK(actions_weather(&plain, WEATHER_DROUGHT));
        }
        CHECK(tickthread_refresh(&t, true));
        CHECK(same_as(&plain, tickthread_view(&t)));
        CHECK(tickthread_give(&t, at));
    }
    tickthread_wait(&t);
    tickthread_take(&t);
    plain_to(&plain, world.tick);
    CHECK(gifts > 0);
    CHECK(sim_checksum(&plain) == sim_checksum(&world));
    tickthread_stop(&t);
    sim_free(&plain);
    sim_free(&world);
}

/* Unstarted, as in the browser: the world is never given away, and the main
 * thread ticks it and fills the shown snapshot itself. */
static void test_without_a_thread(void)
{
    Settings set = settings_default();
    Sim plain, world;
    CHECK(sim_init(&plain, &set, 4, 64, 32));
    CHECK(sim_init(&world, &set, 4, 64, 32));
    TickThread t;
    CHECK(tickthread_init(&t, &world));
    CHECK(!tickthread_give(&t, 10));
    for (int i = 0; i < 30; i++) {
        sim_step(&world);
        sim_step(&plain);
        CHECK(tickthread_refresh(&t, false));
        CHECK(same_as(&plain, tickthread_view(&t)));
    }
    CHECK(tickthread_newest(&t, 1000) == 0); /* nothing ready, ever */
    tickthread_stop(&t);
    tickthread_stop(&t); /* twice is safe */
    sim_free(&plain);
    sim_free(&world);
}

/* Stopping while the worker ticks waits for its tick and ends cleanly. */
static void test_stop_while_ticking(void)
{
    Settings set = settings_default();
    Sim world;
    CHECK(sim_init(&world, &set, 4, 64, 32));
    TickThread t;
    CHECK(tickthread_init(&t, &world));
    CHECK(tickthread_start(&t));
    CHECK(tickthread_give(&t, 1000));
    tickthread_stop(&t);
    CHECK(!t.away);
    CHECK(world.tick <= 1000);
    sim_free(&world);
}

int main(void)
{
    test_same_world_through_the_thread();
    test_actions_between_ticks();
    test_without_a_thread();
    test_stop_while_ticking();
    TEST_SUMMARY();
}
