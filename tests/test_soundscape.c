/* The rules of what is heard when (audio/soundscape.h). */
#include "test.h"

#include "camera.h"
#include "levels.h"
#include "soundscape.h"
#include "weather.h"
#include "years.h"

/* Noon in spring at Close, the default speed, a little water in view. */
static SoundFacts noon(void)
{
    return (SoundFacts){.now_ms = 1000, .world = true, .zoom = CAMERA_CLOSE,
                        .level = LEVEL_SURFACE, .speed = 2, .light = 1.0f,
                        .season = SEASON_SPRING, .weather = WEATHER_NONE, .water = 0.3f};
}

static float level_of(const SoundOrders *o, int kind)
{
    return o->ambience[kind - SOUND_AMBIENCE_FIRST];
}

/* The gain a kind starts with in these orders, 0 when it does not. */
static float cue(const SoundOrders *o, int kind)
{
    for (int i = 0; i < o->cue_count; i++) {
        if (o->cues[i].kind == kind) {
            return o->cues[i].gain;
        }
    }
    return 0.0f;
}

static SoundOrders orders_for(const SoundFacts *f)
{
    Soundscape s;
    SoundOrders o;
    soundscape_init(&s, 1);
    soundscape_step(&s, f, &o);
    return o;
}

static void test_reach(void)
{
    CHECK(soundscape_reach(CAMERA_CLOSE, 2) == 1.0f);
    CHECK(soundscape_reach(CAMERA_NORMAL, 2) < 1.0f);
    CHECK(soundscape_reach(CAMERA_NORMAL, 2) > 0.3f);
    CHECK(soundscape_reach(CAMERA_FAR, 2) == 0.0f);
    CHECK(soundscape_reach(CAMERA_WORLD, 2) == 0.0f);
    CHECK(soundscape_reach(CAMERA_CLOSE, 15) < 1.0f);
    CHECK(soundscape_reach(CAMERA_CLOSE, 30) < soundscape_reach(CAMERA_CLOSE, 15));
    CHECK(soundscape_reach(CAMERA_CLOSE, 30) > 0.0f);
    CHECK(soundscape_reach(CAMERA_CLOSE, 60) == 0.0f);
    CHECK(soundscape_reach(CAMERA_CLOSE, 120) == 0.0f);
}

static void test_ambience_of_the_day(void)
{
    SoundFacts f = noon();
    SoundOrders o = orders_for(&f);
    CHECK(level_of(&o, SOUND_WIND) > 0.0f);
    CHECK(level_of(&o, SOUND_WATER) > 0.0f);
    CHECK(level_of(&o, SOUND_BIRDS) > 0.0f);
    CHECK(level_of(&o, SOUND_NIGHT) == 0.0f);
    CHECK(level_of(&o, SOUND_UNDERWATER) == 0.0f);
    CHECK(level_of(&o, SOUND_SNOWSTORM) == 0.0f);
    CHECK(level_of(&o, SOUND_DROUGHT) == 0.0f);
    CHECK(o.cue_count == 0);

    SoundFacts dry = f;
    dry.water = 0.0f;
    SoundOrders none = orders_for(&dry);
    CHECK(level_of(&none, SOUND_WATER) == 0.0f);

    SoundFacts night = f;
    night.light = 0.0f;
    SoundOrders dark = orders_for(&night);
    CHECK(level_of(&dark, SOUND_BIRDS) == 0.0f);
    CHECK(level_of(&dark, SOUND_NIGHT) > 0.0f);
    night.season = SEASON_WINTER;
    dark = orders_for(&night);
    CHECK(level_of(&dark, SOUND_NIGHT) == 0.0f);

    SoundFacts winter = f;
    winter.season = SEASON_WINTER;
    SoundOrders cold = orders_for(&winter);
    CHECK(level_of(&cold, SOUND_BIRDS) < level_of(&o, SOUND_BIRDS) * 0.5f);
}

/* Further out and faster, everything is quieter, and the birds and crickets
 * go: at 60 ticks a second a day passes in a second. */
static void test_ambience_fades(void)
{
    SoundFacts f = noon();
    SoundOrders near = orders_for(&f);
    f.zoom = CAMERA_WORLD;
    SoundOrders far = orders_for(&f);
    CHECK(level_of(&far, SOUND_WIND) < level_of(&near, SOUND_WIND));
    CHECK(level_of(&far, SOUND_WIND) > 0.0f);
    CHECK(level_of(&far, SOUND_BIRDS) == 0.0f);
    f = noon();
    f.speed = 60;
    SoundOrders fast = orders_for(&f);
    CHECK(level_of(&fast, SOUND_BIRDS) == 0.0f);
    CHECK(level_of(&fast, SOUND_WIND) > 0.0f);
    f = noon();
    f.still = true;
    SoundOrders paused = orders_for(&f);
    CHECK(level_of(&paused, SOUND_WIND) < level_of(&near, SOUND_WIND));
    CHECK(level_of(&paused, SOUND_WIND) > 0.0f);
    /* The ancestors' screen, a skip, a dead world: none of it. */
    f.world = false;
    SoundOrders away = orders_for(&f);
    for (int i = 0; i < SOUND_AMBIENCES; i++) {
        CHECK(away.ambience[i] == 0.0f);
    }
}

static void test_ambience_of_the_levels(void)
{
    SoundFacts f = noon();
    SoundOrders ground = orders_for(&f);
    f.level = LEVEL_UNDERWATER;
    SoundOrders under = orders_for(&f);
    for (int k = SOUND_AMBIENCE_FIRST; k < SOUND_AMBIENCE_FIRST + SOUND_AMBIENCES; k++) {
        CHECK((level_of(&under, k) > 0.0f) == (k == SOUND_UNDERWATER));
    }
    f.level = LEVEL_SKY;
    SoundOrders sky = orders_for(&f);
    CHECK(level_of(&sky, SOUND_WIND) > level_of(&ground, SOUND_WIND));
    CHECK(level_of(&sky, SOUND_WATER) == 0.0f);
}

static void test_ambience_of_the_weather(void)
{
    SoundFacts f = noon();
    SoundOrders calm = orders_for(&f);
    f.weather = WEATHER_HARD_WINTER;
    f.weather_strength = 1.0f;
    SoundOrders snow = orders_for(&f);
    CHECK(level_of(&snow, SOUND_SNOWSTORM) > 0.0f);
    CHECK(level_of(&snow, SOUND_BIRDS) == 0.0f);
    CHECK(level_of(&snow, SOUND_WIND) < level_of(&calm, SOUND_WIND));
    f.weather_strength = 0.5f;
    SoundOrders half = orders_for(&f);
    CHECK(level_of(&half, SOUND_SNOWSTORM) < level_of(&snow, SOUND_SNOWSTORM));
    f.weather = WEATHER_DROUGHT;
    SoundOrders dry = orders_for(&f);
    CHECK(level_of(&dry, SOUND_DROUGHT) > 0.0f && level_of(&dry, SOUND_SNOWSTORM) == 0.0f);
}

/* A drawn effect that started since the last frame is heard once. */
static void test_effects_are_heard(void)
{
    Soundscape s;
    SoundOrders o;
    SoundFacts f = noon();
    f.effects[VFX_HIT] = 40; /* the first frame hears nothing of the past */
    f.notices = 9;
    soundscape_init(&s, 1);
    soundscape_step(&s, &f, &o);
    CHECK(o.cue_count == 0);
    static const int PAIRS[][2] = {{VFX_HIT, SOUND_BITE}, {VFX_SPLASH, SOUND_SPLASH},
                                   {VFX_DEATH, SOUND_FALL}, {VFX_DUST, SOUND_RUN},
                                   {VFX_COURT, SOUND_COURT}};
    for (int i = 0; i < 5; i++) {
        f.now_ms += 5000;
        f.effects[PAIRS[i][0]] += 3; /* three at once are one sound */
        soundscape_step(&s, &f, &o);
        CHECK(o.cue_count == 1 && cue(&o, PAIRS[i][1]) == 1.0f);
        soundscape_step(&s, &f, &o);
        CHECK(o.cue_count == 0);
    }
    f.effects[VFX_BLOOD]++; /* the bite's own */
    f.now_ms += 5000;
    soundscape_step(&s, &f, &o);
    CHECK(o.cue_count == 0);
    /* The same kind again at once waits its turn, and is then forgotten. */
    f.effects[VFX_HIT]++;
    soundscape_step(&s, &f, &o);
    CHECK(o.cue_count == 1);
    f.effects[VFX_HIT]++;
    f.now_ms += 33;
    soundscape_step(&s, &f, &o);
    CHECK(o.cue_count == 0);
    f.now_ms += 5000;
    soundscape_step(&s, &f, &o);
    CHECK(o.cue_count == 0);
    /* Quieter at Normal; not at all when the world runs at 60. */
    f.zoom = CAMERA_NORMAL;
    f.effects[VFX_HIT]++;
    soundscape_step(&s, &f, &o);
    CHECK(cue(&o, SOUND_BITE) == soundscape_reach(CAMERA_NORMAL, 2));
    f.now_ms += 5000;
    f.speed = 60;
    f.effects[VFX_HIT]++;
    soundscape_step(&s, &f, &o);
    CHECK(o.cue_count == 0);
    /* A new world counts from 0 again: less than before is nothing new. */
    f.speed = 2;
    f.now_ms += 5000;
    f.effects[VFX_HIT] = 0;
    f.notices = 0;
    soundscape_step(&s, &f, &o);
    CHECK(o.cue_count == 0);
}

static void test_screen_sounds(void)
{
    Soundscape s;
    SoundOrders o;
    SoundFacts f = noon();
    soundscape_init(&s, 1);
    soundscape_step(&s, &f, &o);
    f.zoom = CAMERA_WORLD; /* the screen's own sounds do not depend on it */
    f.speed = 120;
    f.clicks++;
    f.notices++;
    f.loss = true;
    soundscape_step(&s, &f, &o);
    CHECK(o.cue_count == 3);
    CHECK(cue(&o, SOUND_CLICK) > 0.0f && cue(&o, SOUND_NOTICE) > 0.0f &&
          cue(&o, SOUND_LOSS) > 0.0f);
    f.now_ms += 1000;
    f.notices++; /* another notice so soon stays silent */
    f.clicks++;
    soundscape_step(&s, &f, &o);
    CHECK(o.cue_count == 1 && cue(&o, SOUND_CLICK) > 0.0f);
    /* A click is heard on every screen; notices only over a world. */
    f.world = false;
    f.now_ms += 60000;
    f.clicks++;
    f.notices++;
    soundscape_step(&s, &f, &o);
    CHECK(o.cue_count == 1 && cue(&o, SOUND_CLICK) > 0.0f);
}

/* Two hours of music, five pieces of 150 seconds: each round plays all five,
 * never the same twice running, with the quiet between them kept. */
static void test_music(void)
{
    Soundscape s;
    SoundOrders o;
    SoundFacts f = noon();
    f.pieces = 5;
    soundscape_init(&s, 77);
    uint64_t start = f.now_ms, ends = 0;
    int played[64], n = 0;
    bool orders_differ = false;
    while (f.now_ms < start + 2u * 3600u * 1000u) {
        soundscape_step(&s, &f, &o);
        if (o.music >= 0) {
            CHECK(!f.music_on);
            CHECK(o.music < 5);
            if (n == 0) {
                CHECK(f.now_ms - start <= MUSIC_FIRST_MS + 100);
                CHECK(f.now_ms - start >= MUSIC_FIRST_MS);
            } else {
                CHECK(f.now_ms - ends >= MUSIC_GAP_MIN_MS);
                CHECK(f.now_ms - ends <= MUSIC_GAP_MAX_MS + 200);
                CHECK(played[n - 1] != o.music);
            }
            played[n++] = o.music;
            f.music_on = true;
            ends = f.now_ms + 150000;
        }
        f.now_ms += 100;
        if (f.music_on && f.now_ms >= ends) {
            f.music_on = false;
        }
    }
    CHECK(n >= 25 && n < 40);
    for (int round = 0; round + 5 <= n; round += 5) {
        unsigned seen = 0;
        for (int i = 0; i < 5; i++) {
            seen |= 1u << played[round + i];
            orders_differ = orders_differ || played[round + i] != played[i];
        }
        CHECK(seen == 31u);
    }
    CHECK(orders_differ);
    /* It goes on over the ancestors' screen, and with no pieces never starts. */
    f = noon();
    f.world = false;
    f.pieces = 1;
    soundscape_init(&s, 1);
    soundscape_step(&s, &f, &o);
    f.now_ms += MUSIC_FIRST_MS;
    soundscape_step(&s, &f, &o);
    CHECK(o.music == 0);
    f.pieces = 0;
    f.now_ms += 10u * MUSIC_GAP_MAX_MS;
    soundscape_step(&s, &f, &o);
    CHECK(o.music == -1);
}

/* The piece a fresh sitting starts with, for these facts. */
static int first_piece(SoundFacts f, uint32_t seed)
{
    Soundscape s;
    SoundOrders o;
    soundscape_init(&s, seed);
    soundscape_step(&s, &f, &o);
    f.now_ms += MUSIC_FIRST_MS;
    soundscape_step(&s, &f, &o);
    return o.music;
}

/* A piece marked for some seasons starts only in those, and one with no mark
 * in any, whatever the random numbers say. */
static void test_music_fits_the_season(void)
{
    SoundFacts f = noon();
    f.pieces = SEASON_COUNT;
    for (int k = 0; k < SEASON_COUNT; k++) {
        f.piece_seasons[k] = 1 << k;
    }
    for (int k = 0; k < SEASON_COUNT; k++) {
        f.season = k;
        for (uint32_t seed = 0; seed < 20; seed++) {
            CHECK(first_piece(f, seed) == k);
        }
    }
    /* Marked for two seasons: heard in both. */
    f.piece_seasons[0] = 1 << SEASON_SPRING | 1 << SEASON_WINTER;
    f.piece_seasons[SEASON_WINTER] = 1 << SEASON_AUTUMN;
    f.season = SEASON_WINTER;
    CHECK(first_piece(f, 5) == 0);
    /* None for this season: a piece of another is better than none. */
    f.piece_seasons[0] = 1 << SEASON_SPRING;
    CHECK(first_piece(f, 5) >= 0);
    /* Before there is a world there is no season: every piece may start. */
    f.world = false;
    f.season = SEASON_SPRING;
    unsigned seen = 0;
    for (uint32_t seed = 0; seed < 200; seed++) {
        seen |= 1u << first_piece(f, seed * 7919u);
    }
    CHECK(seen == 15u);
}

/* A season's end never touches the piece that is playing, and the next one is
 * the new season's. The season's only piece may come twice running. */
static void test_music_waits_for_the_end(void)
{
    Soundscape s;
    SoundOrders o;
    SoundFacts f = noon();
    f.pieces = 2;
    f.piece_seasons[0] = 1 << SEASON_SPRING;
    f.piece_seasons[1] = 1 << SEASON_SUMMER;
    soundscape_init(&s, 9);
    soundscape_step(&s, &f, &o);
    f.now_ms += MUSIC_FIRST_MS;
    soundscape_step(&s, &f, &o);
    CHECK(o.music == 0);
    f.music_on = true;
    f.season = SEASON_SUMMER;
    for (int i = 0; i < 100; i++) {
        f.now_ms += 1500;
        soundscape_step(&s, &f, &o);
        CHECK(o.music == -1);
    }
    for (int turn = 0; turn < 2; turn++) {
        f.music_on = false;
        soundscape_step(&s, &f, &o);
        CHECK(o.music == -1);
        f.now_ms += MUSIC_GAP_MAX_MS;
        soundscape_step(&s, &f, &o);
        CHECK(o.music == 1);
        f.music_on = true;
        soundscape_step(&s, &f, &o);
    }
}

int main(void)
{
    test_reach();
    test_ambience_of_the_day();
    test_ambience_fades();
    test_ambience_of_the_levels();
    test_ambience_of_the_weather();
    test_effects_are_heard();
    test_screen_sounds();
    test_music();
    test_music_fits_the_season();
    test_music_waits_for_the_end();
    TEST_SUMMARY();
}
