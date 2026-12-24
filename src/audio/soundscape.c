#include "soundscape.h"

#include "camera.h"
#include "levels.h"
#include "weather.h"
#include "years.h"

/* The least time from one sound of a kind to the next, so a fight or a herd
 * is a few sounds and not a rattle. */
static uint32_t least_gap_ms(int kind)
{
    switch (kind) {
    case SOUND_BITE: return 160;
    case SOUND_SPLASH: return 900;
    case SOUND_FALL: return 400;
    case SOUND_RUN: return 1200;
    case SOUND_COURT: return 2500;
    case SOUND_CLICK: return 40;
    case SOUND_NOTICE: return 20000;
    case SOUND_LOSS: return 3000;
    default: return 0;
    }
}

/* The sound a drawn effect makes; -1 for none. */
static int sound_of_effect(int effect)
{
    switch (effect) {
    case VFX_HIT: return SOUND_BITE;
    case VFX_SPLASH: return SOUND_SPLASH;
    case VFX_DEATH: return SOUND_FALL;
    case VFX_DUST: return SOUND_RUN;
    case VFX_COURT: return SOUND_COURT;
    default: return -1; /* blood comes with a bite, which is heard already */
    }
}

/* The share of a sound left at a speed: all of it while single animals can
 * be followed, none once a day passes in a second. */
static float speed_share(int speed)
{
    return speed <= 5    ? 1.0f
           : speed <= 10 ? 0.8f
           : speed <= 15 ? 0.6f
           : speed <= 30 ? 0.3f
                         : 0.0f;
}

float soundscape_reach(int zoom, int speed)
{
    float near = zoom == CAMERA_CLOSE ? 1.0f : zoom == CAMERA_NORMAL ? 0.55f : 0.0f;
    return near * speed_share(speed);
}

/* Its own random numbers, a multiply and an add (a "linear congruential"
 * generator): plenty for the order of five pieces. Unsigned arithmetic wraps
 * round by the rules of C, which is what this counts on. */
static uint32_t next_random(Soundscape *s, uint32_t below)
{
    s->random = s->random * 1664525u + 1013904223u;
    return (s->random >> 16) % below; /* the top bits are the better mixed */
}

void soundscape_init(Soundscape *s, uint32_t seed)
{
    *s = (Soundscape){.last = -1, .random = seed};
}

/* An ambience's place in the orders, by its kind. */
static float *of(float out[SOUND_AMBIENCES], int kind)
{
    return &out[kind - SOUND_AMBIENCE_FIRST];
}

static void ambience(const SoundFacts *f, float out[SOUND_AMBIENCES])
{
    for (int i = 0; i < SOUND_AMBIENCES; i++) {
        out[i] = 0.0f;
    }
    if (!f->world) {
        return;
    }
    static const float BY_ZOOM[CAMERA_ZOOMS] = {1.0f, 0.85f, 0.55f, 0.35f};
    float all = BY_ZOOM[f->zoom];
    if (f->speed > 30) {
        all *= 0.6f;
    }
    if (f->still) {
        all *= 0.45f;
    }
    if (f->level == LEVEL_UNDERWATER) {
        *of(out, SOUND_UNDERWATER) = 0.9f * all;
        return;
    }
    float storm = f->weather == WEATHER_HARD_WINTER ? f->weather_strength : 0.0f;
    float drought = f->weather == WEATHER_DROUGHT ? f->weather_strength : 0.0f;
    *of(out, SOUND_SNOWSTORM) = 0.9f * storm * all;
    *of(out, SOUND_DROUGHT) = 0.5f * drought * all;
    if (f->level == LEVEL_SKY) {
        *of(out, SOUND_WIND) = (1.0f - 0.7f * storm) * all;
        return;
    }
    *of(out, SOUND_WIND) = 0.5f * (1.0f - 0.7f * storm) * all;
    /* A third of the view in water is already a shore to the ear. */
    float shore = f->water * 3.0f > 1.0f ? 1.0f : f->water * 3.0f;
    *of(out, SOUND_WATER) = 0.8f * shore * all;
    /* The birds come from a quarter light on, where the world stops being dark
     * (years_light), and the crickets go there. */
    float day = f->light > 0.25f ? (f->light - 0.25f) / 0.75f : 0.0f;
    float dark = f->light < 0.25f ? 1.0f - f->light / 0.25f : 0.0f;
    static const float BIRDS_IN[SEASON_COUNT] = {1.0f, 0.75f, 0.45f, 0.15f};
    static const float CRICKETS_IN[SEASON_COUNT] = {0.6f, 1.0f, 0.6f, 0.0f};
    /* Small animals: heard from as near as the big ones, or a little further. */
    float small = f->zoom == CAMERA_WORLD ? 0.0f : all * speed_share(f->speed);
    *of(out, SOUND_BIRDS) =
        0.8f * day * BIRDS_IN[f->season] * (1.0f - storm) * (1.0f - 0.7f * drought) * small;
    *of(out, SOUND_NIGHT) = 0.5f * dark * CRICKETS_IN[f->season] * (1.0f - storm) * small;
}

/* Starts a sound unless one of its kind started too short a time ago: then it
 * is let go, not kept for later. */
static void start(Soundscape *s, const SoundFacts *f, SoundOrders *out, int kind, float gain)
{
    uint64_t heard = s->heard_ms[kind];
    if (gain <= 0.0f || out->cue_count == SOUND_CUES_MAX ||
        (heard > 0 && f->now_ms + 1 < heard + least_gap_ms(kind))) {
        return;
    }
    s->heard_ms[kind] = f->now_ms + 1;
    out->cues[out->cue_count++] = (SoundCue){kind, gain};
}

static void short_sounds(Soundscape *s, const SoundFacts *f, SoundOrders *out)
{
    /* Counts below the last frame's are another world's, begun again at 0. */
    if (f->clicks > s->clicks) {
        start(s, f, out, SOUND_CLICK, 1.0f);
    }
    if (!f->world) {
        return;
    }
    float reach = soundscape_reach(f->zoom, f->speed);
    for (int e = 0; e < VFX_KINDS; e++) {
        int kind = sound_of_effect(e);
        if (kind >= 0 && f->effects[e] > s->effects[e]) {
            start(s, f, out, kind, reach);
        }
    }
    if (f->notices > s->notices) {
        start(s, f, out, SOUND_NOTICE, 1.0f);
    }
    if (f->loss && !s->loss) {
        start(s, f, out, SOUND_LOSS, 1.0f);
    }
}

/* How long a number of ticks lasts at this speed. */
static int ticks_ms(const SoundFacts *f, int ticks)
{
    return f->speed > 0 ? (int)((int64_t)ticks * 1000 / f->speed) : 0;
}

/* The night layer: nothing at half light, rising to all of it where the world
 * is dark (a quarter light, years_light) and a little beyond. The light goes
 * smoothly, so this does too: at the default speed about four seconds in, eight
 * there, four out. */
static float night_layer(const SoundFacts *f)
{
    if (!f->world || !f->music_on || ticks_ms(f, f->ticks_per_day) / 3 < NIGHT_MIN_MS) {
        return 0.0f;
    }
    float dark = (0.5f - f->light) / 0.35f;
    return dark < 0.0f ? 0.0f : dark > 1.0f ? 1.0f : dark;
}

/* Whether a piece suits the season. */
static bool fits(const SoundFacts *f, int piece)
{
    int seasons = f->piece_seasons[piece];
    return seasons == 0 || (seasons & 1 << f->season) != 0;
}

/* The piece to start now: of those that fit, the ones heard least, and of
 * these any one. So each comes round before one comes again, in an order that
 * is never the same for long. The last piece is not repeated while another
 * fits; and when none fits at all, every piece may come. */
static int pick_piece(Soundscape *s, const SoundFacts *f, int pieces)
{
    int fitting = 0;
    for (int i = 0; i < pieces; i++) {
        fitting += fits(f, i) ? 1 : 0;
    }
    int best[MUSIC_PIECES_MAX], n = 0;
    for (int i = 0; i < pieces; i++) {
        if ((fitting > 0 && !fits(f, i)) ||
            (i == s->last && (fitting > 0 ? fitting : pieces) > 1)) {
            continue;
        }
        if (n > 0 && s->plays[i] < s->plays[best[0]]) {
            n = 0; /* heard less than all so far: the list begins again */
        }
        if (n == 0 || s->plays[i] == s->plays[best[0]]) {
            best[n++] = i;
        }
    }
    return best[next_random(s, (uint32_t)n)];
}

static int next_music(Soundscape *s, const SoundFacts *f)
{
    if (s->was_on && !f->music_on) {
        s->next_ms = f->now_ms + MUSIC_GAP_MIN_MS +
                     next_random(s, MUSIC_GAP_MAX_MS - MUSIC_GAP_MIN_MS);
        s->rest_ms = f->now_ms + MUSIC_REST_MS;
    }
    s->was_on = f->music_on;
    int pieces = f->pieces < MUSIC_PIECES_MAX ? f->pieces : MUSIC_PIECES_MAX;
    bool new_season = f->world && s->last >= 0 && f->season != s->season &&
                      ticks_ms(f, f->ticks_per_year) / SEASON_COUNT >= MUSIC_SEASON_MIN_MS;
    uint64_t from = new_season ? s->rest_ms : s->next_ms;
    if (f->music_on || pieces <= 0 || f->now_ms < from) {
        return -1;
    }
    s->last = pick_piece(s, f, pieces);
    s->plays[s->last]++;
    /* Should the piece not start after all, the next is tried a gap later. */
    s->next_ms = s->rest_ms = f->now_ms + MUSIC_GAP_MIN_MS;
    s->season = f->season;
    return s->last;
}

void soundscape_step(Soundscape *s, const SoundFacts *f, SoundOrders *out)
{
    out->cue_count = 0;
    ambience(f, out->ambience);
    if (s->started) {
        short_sounds(s, f, out);
    } else {
        s->started = true;
        s->next_ms = f->now_ms + MUSIC_FIRST_MS;
    }
    for (int e = 0; e < VFX_KINDS; e++) {
        s->effects[e] = f->effects[e];
    }
    s->notices = f->notices;
    s->clicks = f->clicks;
    s->loss = f->loss;
    out->music = next_music(s, f);
    out->night = night_layer(f);
}
