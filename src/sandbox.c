#include "sandbox.h"

#include <stdio.h> /* snprintf */

#include "actions.h"
#include "chronicle.h" /* name_from_id */
#include "genome.h"
#include "lang.h"
#include "utf8.h"
#include "weather.h"

/* The window's key codes for Enter and Escape. Enter arrives as the carriage
 * return character; Escape has a code of its own (window/platform.h), which a
 * core file cannot include, so the number is repeated here and checked by
 * tests/test_sandbox.c. */
#define KEY_ENTER '\r'
#define SANDBOX_KEY_ESCAPE 1004

/* The three skips offered, in years, on keys 1 to 3. */
static const int SKIP_YEARS[3] = {1, 5, 20};

/* The setup screen's steps. 1 and 0.02 are the defaults (settings.c), so a
 * screen opened on a plain world and closed with Enter changes nothing. */
static const float WILD_STEPS[SANDBOX_WILD_STEPS] = {0.5f, 1.0f, 2.0f, 3.0f,
                                                     5.0f, 10.0f};
static const float JUMP_STEPS[SANDBOX_JUMP_STEPS] = {0.01f, 0.02f, 0.05f,
                                                     0.1f, 0.2f};
/* Room for animals: 0.45 is the default (settings.c); 1 the room before rules
 * 15. Beside each, about how many animals a 256 by 144 world holds at it over
 * its first 23 years: measured at 0.2, 0.45 and 1 on seeds 1 to 5 (458, 1,057
 * and 2,310, studies of 2026-12-08), 0.1 and 0.7 estimated between them,
 * rounded. At 0.2 and below the land's hunters are few and may die out. */
static const float ROOM_STEPS[SANDBOX_ROOM_STEPS] = {0.1f, 0.2f, 0.45f, 0.7f, 1.0f};
static const int ROOM_ANIMALS[SANDBOX_ROOM_STEPS] = {250, 500, 1000, 1600, 2300};

/* The browser demo (the player agency design, section 9) keeps weather only:
 * this says so when a cut tool's key is pressed. #ifdef keeps it out of the
 * full build, where nothing calls it: a static function never called draws an
 * "unused function" warning. */
#ifdef VEREDAS_DEMO
static int not_in_demo(char *notice, size_t size)
{
    utf8_copy(notice, size, T(NOT_IN_THE_BROWSER_DEMO_WEATHER_ONLY));
    return SANDBOX_TAKEN;
}
#endif

static float clamp01(float v)
{
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

/* The digit keys '1'.. as 0.., or -1 for another key. Characters are numbers
 * in C, and the digits are in order, so key - '1' is the digit less one. */
static int digit(int key, int count)
{
    int d = key - '1';
    return d >= 0 && d < count ? d : -1;
}

/* The living creature with this id, or NULL. */
static const Creature *find_creature(const Sim *s, uint32_t id)
{
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (c->alive && c->id == id) {
            return c;
        }
    }
    return NULL;
}

/* ---- the gift menu's groups ---- */

#define TRAIT(g) {SANDBOX_ITEM_TRAIT, (g)}
#define GIFT(g) {SANDBOX_ITEM_GIFT, (g)}

/* Each group's items, in menu order. Body keeps the old menu's first five in
 * their old places, so 2 is still armour. A row shorter than
 * SANDBOX_GROUP_MOST leaves the rest of it zero, and GROUP_SIZE says how many
 * are real. */
static const SandboxItem GROUPS[SANDBOX_GROUP_COUNT][SANDBOX_GROUP_MOST] = {
    [SANDBOX_GROUP_BODY] = {TRAIT(GENE_SIZE), TRAIT(GENE_ARMOUR),
                            TRAIT(GENE_WEAPON), TRAIT(GENE_SWIM),
                            TRAIT(GENE_LEGS), TRAIT(GENE_SPEED),
                            TRAIT(GENE_AGEING)},
    [SANDBOX_GROUP_SENSES] = {TRAIT(GENE_SIGHT), TRAIT(GENE_NIGHT_EYES)},
    [SANDBOX_GROUP_DIET] = {GIFT(GIFT_DIET)},
    [SANDBOX_GROUP_BEHAVIOUR] = {TRAIT(GENE_TERRITORY), TRAIT(GENE_LEARN),
                                 TRAIT(GENE_PLACE_MEMORY)},
    [SANDBOX_GROUP_BUNDLES] = {GIFT(GIFT_PACK_HUNTER), GIFT(GIFT_ARMOURED_GRAZER),
                               GIFT(GIFT_NIGHT_STALKER)},
};
static const int GROUP_SIZE[SANDBOX_GROUP_COUNT] = {7, 2, 1, 3, 3};
static const int GROUP_NAMES[SANDBOX_GROUP_COUNT] = {
    T_BODY, T_SENSES, T_DIET, T_BEHAVIOUR, T_BUNDLES};

const char *sandbox_group_name(int group)
{
    return group >= 0 && group < SANDBOX_GROUP_COUNT ? lang_text(GROUP_NAMES[group]) : "?";
}

int sandbox_group_size(int group)
{
    return group >= 0 && group < SANDBOX_GROUP_COUNT ? GROUP_SIZE[group] : 0;
}

SandboxItem sandbox_item(int group, int i)
{
    if (group < 0 || group >= SANDBOX_GROUP_COUNT) {
        group = SANDBOX_GROUP_BODY;
    }
    int n = GROUP_SIZE[group];
    return GROUPS[group][i < 0 ? 0 : i >= n ? n - 1 : i];
}

const char *sandbox_item_name(SandboxItem it)
{
    return it.kind == SANDBOX_ITEM_GIFT ? actions_gift_name(it.what)
                                        : actions_gene_name(it.what);
}

bool sandbox_item_has_value(SandboxItem it)
{
    return it.kind == SANDBOX_ITEM_TRAIT || it.what == GIFT_DIET;
}

const char *sandbox_item_about(SandboxItem it)
{
    if (it.kind != SANDBOX_ITEM_GIFT) {
        return "";
    }
    switch (it.what) {
    case GIFT_DIET: return T(N0_LEAF_0_5_FRUIT_1_MEAT);
    case GIFT_PACK_HUNTER: return T(MEAT_DIET_SPEED_AND_SIGHT_AT_LEAST);
    case GIFT_ARMOURED_GRAZER: return T(LEAF_DIET_ARMOUR_AT_LEAST_0_8);
    case GIFT_NIGHT_STALKER: return T(MEAT_DIET_FULL_NIGHT_EYES_1_00);
    default: return "";
    }
}

const char *sandbox_diet_words(float place)
{
    if (place <= 0.1f) {
        return T(LEAF);
    }
    if (place < 0.4f) {
        return T(LEAF_AND_FRUIT);
    }
    if (place <= 0.6f) {
        return T(FRUIT);
    }
    /* creature_is_hunter: meat over the stronger plant gene, from 0.75 up. */
    if (place <= 0.75f) {
        return T(FRUIT_AND_MEAT);
    }
    return place < 0.9f ? T(FRUIT_AND_MEAT_A_HUNTER) : T(MEAT_A_HUNTER);
}

SandboxItem sandbox_chosen(const Sandbox *b)
{
    return sandbox_item(b->group, b->trait);
}

/* The value the slider starts at for item it of creature c: what c has now,
 * so Enter alone changes nothing (the diet's genes may be put in order). */
static float start_value(SandboxItem it, const Creature *c)
{
    const float *g = c->genome.g;
    if (it.kind == SANDBOX_ITEM_GIFT) {
        return it.what == GIFT_DIET
                   ? actions_diet_place(g[GENE_LEAF], g[GENE_FRUIT], g[GENE_MEAT])
                   : 0.0f;
    }
    /* The ageing gene is shown as a lifespan: more is a longer life. */
    return it.what == GENE_AGEING ? 1.0f - g[GENE_AGEING] : g[it.what];
}

static void pick(Sandbox *b, const Sim *s, int group, int i)
{
    b->group = group;
    b->trait = i;
    const Creature *c = find_creature(s, b->target);
    if (c != NULL) {
        b->value = start_value(sandbox_chosen(b), c);
    }
}

static void open_trait(Sandbox *b, const Sim *s, const Creature *followed)
{
    b->menu = SANDBOX_MENU_TRAIT;
    b->target = followed->id;
    /* The group and item last used stay chosen, held inside what exists. */
    if (b->group < 0 || b->group >= SANDBOX_GROUP_COUNT) {
        b->group = SANDBOX_GROUP_BODY;
    }
    if (b->trait < 0 || b->trait >= GROUP_SIZE[b->group]) {
        b->trait = 0;
    }
    pick(b, s, b->group, b->trait);
}

/* The words for a gift refused: dead, or no ground for the new body. */
static void refused(const Sim *s, uint32_t target, int gene, float value,
                    char *notice, size_t size)
{
    char name[16];
    name_from_id(target, name, sizeof(name));
    if (find_creature(s, target) == NULL) {
        lang_write(notice, size, X_IS_NO_LONGER_ALIVE, name);
    } else if (gene == GENE_SWIM && value >= SEA_FROM) {
        lang_write(notice, size, NO_WATER_NEAR_ENOUGH_FOR_X_TO, name);
    } else if (gene == GENE_WINGS) {
        lang_write(notice, size, NO_GROUND_NEAR_ENOUGH_FOR_X_TO, name);
    } else {
        lang_write(notice, size, NO_LAND_NEAR_ENOUGH_FOR_X_TO, name);
    }
}

/* Gives the chosen item: a trait at the slider's value (a lifespan as the
 * ageing gene under it), or a gift of several genes, as one action. */
static void give(Sandbox *b, Sim *s, char *notice, size_t size)
{
    SandboxItem it = sandbox_chosen(b);
    char name[16];
    name_from_id(b->target, name, sizeof(name));
    bool ok;
    if (it.kind == SANDBOX_ITEM_GIFT) {
        ok = actions_give_gift(s, b->target, it.what, b->value);
    } else {
        float gene = it.what == GENE_AGEING ? 1.0f - b->value : b->value;
        ok = actions_give_trait(s, b->target, it.what, gene);
    }
    if (ok) {
        b->did = SANDBOX_DID_TRAIT;
        /* The label the comparison and the notices use, so the three agree. */
        char label[48];
        actions_gift_label(&s->actions.items[s->actions.count - 1], label,
                           sizeof(label));
        lang_write(notice, size, GAVE_NAME_TRAIT, name, label);
    } else {
        refused(s, b->target, it.what, b->value, notice, size);
    }
    b->menu = SANDBOX_MENU_NONE;
}

/* The sea body as one gift (the water and air design, 5.7): a land body gets
 * swim SANDBOX_SEA_SWIM, over the line; a sea body gets SANDBOX_LAND_SWIM, a
 * good swimmer's land body. It is a swim gift like the slider's, so it lands
 * in the action log and the playlog the same way. */
static void give_sea_body(Sandbox *b, Sim *s, char *notice, size_t size)
{
    const Creature *c = find_creature(s, b->target);
    float value = c != NULL && creature_sea_body(c) ? SANDBOX_LAND_SWIM
                                                     : SANDBOX_SEA_SWIM;
    char name[16];
    name_from_id(b->target, name, sizeof(name));
    if (c != NULL && actions_give_trait(s, b->target, GENE_SWIM, value)) {
        b->did = SANDBOX_DID_TRAIT;
        if (value >= SEA_FROM) {
            lang_write(notice, size, GAVE_X_A_SEA_BODY, name);
        } else {
            lang_write(notice, size, GAVE_X_A_LAND_BODY, name);
        }
    } else {
        refused(s, b->target, GENE_SWIM, value, notice, size);
    }
    b->menu = SANDBOX_MENU_NONE;
}

/* Wings as one gift, like the sea body: a body without wings over the line gets
 * SANDBOX_WINGS, a flyer SANDBOX_HALF_WINGS (half-wings that still dodge). */
static void give_wings(Sandbox *b, Sim *s, char *notice, size_t size)
{
    const Creature *c = find_creature(s, b->target);
    float value = c != NULL && creature_flyer(c) ? SANDBOX_HALF_WINGS : SANDBOX_WINGS;
    char name[16];
    name_from_id(b->target, name, sizeof(name));
    if (c != NULL && actions_give_trait(s, b->target, GENE_WINGS, value)) {
        b->did = SANDBOX_DID_TRAIT;
        if (value >= AIR_FROM) {
            lang_write(notice, size, GAVE_X_WINGS, name);
        } else {
            lang_write(notice, size, TOOK_X_S_WINGS_AWAY, name);
        }
    } else {
        refused(s, b->target, GENE_WINGS, value, notice, size);
    }
    b->menu = SANDBOX_MENU_NONE;
}

static int trait_key(Sandbox *b, Sim *s, int key, char *notice, size_t size)
{
    int d = digit(key, GROUP_SIZE[b->group]);
    bool has_value = sandbox_item_has_value(sandbox_chosen(b));
    if (d >= 0) {
        pick(b, s, b->group, d);
    } else if (key == '\t' || key == ']') {
        pick(b, s, (b->group + 1) % SANDBOX_GROUP_COUNT, 0);
    } else if (key == '[') {
        /* + COUNT - 1 rather than - 1: % of a negative number is negative in
         * C, so (0 - 1) % 5 would be -1, not 4. */
        pick(b, s, (b->group + SANDBOX_GROUP_COUNT - 1) % SANDBOX_GROUP_COUNT, 0);
    } else if (key >= SANDBOX_KEY_GROUP &&
               key < SANDBOX_KEY_GROUP + SANDBOX_GROUP_COUNT) {
        pick(b, s, key - SANDBOX_KEY_GROUP, 0);
    } else if (has_value && (key == ',' || key == '<')) {
        b->value = clamp01(b->value - SANDBOX_VALUE_STEP);
    } else if (has_value && (key == '.' || key == '>')) {
        b->value = clamp01(b->value + SANDBOX_VALUE_STEP);
    } else if (has_value && key == '0') {
        b->value = 0.0f;
    } else if (has_value && key == '9') {
        b->value = 1.0f;
    } else if (key == KEY_ENTER) {
        give(b, s, notice, size);
    } else if (key == 's') {
        give_sea_body(b, s, notice, size);
    } else if (key == 'w') {
        give_wings(b, s, notice, size);
    }
    return SANDBOX_TAKEN; /* every key while the menu is open */
}

static int weather_key(Sandbox *b, Sim *s, int key, char *notice, size_t size)
{
    int d = digit(key, WEATHER_COUNT - 1);
    if (d >= 0) {
        int kind = WEATHER_NONE + 1 + d;
        if (actions_weather(s, kind)) {
            b->did = SANDBOX_DID_WEATHER;
            static const int BEGINS[WEATHER_COUNT] = {
                [WEATHER_DROUGHT] = T_A_DROUGHT_BEGINS_FOR_ONE_SEASON,
                [WEATHER_HARD_WINTER] = T_A_HARD_WINTER_BEGINS_FOR_ONE_SEASON,
                [WEATHER_WARM_YEAR] = T_A_WARM_YEAR_BEGINS_FOR_ONE_SEASON,
            };
            utf8_copy(notice, size, lang_text(BEGINS[kind]));
        }
        b->menu = SANDBOX_MENU_NONE;
    }
    return SANDBOX_TAKEN;
}

static int skip_key(Sandbox *b, Sim *s, int key, uint64_t now_ms,
                    char *notice, size_t size)
{
    int d = digit(key, 3);
    if (d >= 0) {
        b->menu = SANDBOX_MENU_NONE;
        if (skip_start(&b->skip, s, SKIP_YEARS[d])) {
            b->did = SANDBOX_DID_SKIP;
            b->skip_started_ms = now_ms;
        } else {
            utf8_copy(notice, size, T(NOTHING_TO_SKIP_THE_WORLD_HAS_ENDED));
        }
    }
    return SANDBOX_TAKEN;
}

/* i held inside 0 .. n - 1. */
static int held(int i, int n)
{
    return i < 0 ? 0 : i >= n ? n - 1 : i;
}

int sandbox_skip_years(int i)
{
    return SKIP_YEARS[held(i, 3)];
}

float sandbox_wild_scale(int step)
{
    return WILD_STEPS[held(step, SANDBOX_WILD_STEPS)];
}

float sandbox_room_scale(int step)
{
    return ROOM_STEPS[held(step, SANDBOX_ROOM_STEPS)];
}

int sandbox_room_animals(int step)
{
    return ROOM_ANIMALS[held(step, SANDBOX_ROOM_STEPS)];
}

float sandbox_jump_chance(int step)
{
    return JUMP_STEPS[held(step, SANDBOX_JUMP_STEPS)];
}

/* The step nearest to v in a table of n. */
static int nearest(const float *steps, int n, float v)
{
    int best = 0;
    for (int i = 1; i < n; i++) {
        float d = steps[i] - v, best_d = steps[best] - v;
        if (d * d < best_d * best_d) {
            best = i;
        }
    }
    return best;
}

void sandbox_open_setup(Sandbox *b, const Settings *set)
{
    b->menu = SANDBOX_MENU_SETUP;
    b->wild_step = nearest(WILD_STEPS, SANDBOX_WILD_STEPS,
                           set->trait_mutation_scale);
    b->jump_step = nearest(JUMP_STEPS, SANDBOX_JUMP_STEPS, set->jump_chance);
    b->jump_genes = set->jump_genes;
    b->room_step = nearest(ROOM_STEPS, SANDBOX_ROOM_STEPS, set->room_scale);
    b->follow_help = set->follow_help > 0.0f;
}

void sandbox_setup_apply(const Sandbox *b, Settings *set)
{
    set->trait_mutation_scale = WILD_STEPS[b->wild_step];
    set->jump_chance = JUMP_STEPS[b->jump_step];
    set->jump_genes = b->jump_genes;
    set->room_scale = ROOM_STEPS[b->room_step];
    /* On: the default's help, whatever a settings file had; off: none. */
    set->follow_help = b->follow_help ? settings_default().follow_help : 0.0f;
}

static int setup_key(Sandbox *b, int key)
{
    int d = digit(key, ACTIONS_GIVABLE_COUNT);
    if (d >= 0) {
        /* ^ is exclusive or: the bit flips, on to off or off to on. 1 << gene
         * is a number with only that gene's bit set. */
        b->jump_genes ^= 1 << ACTIONS_GIVABLE[d];
    } else if ((key == ',' || key == '<') && b->wild_step > 0) {
        b->wild_step--;
    } else if ((key == '.' || key == '>') && b->wild_step < SANDBOX_WILD_STEPS - 1) {
        b->wild_step++;
    } else if (key == '-' && b->jump_step > 0) {
        b->jump_step--;
    } else if ((key == '+' || key == '=') && b->jump_step < SANDBOX_JUMP_STEPS - 1) {
        b->jump_step++;
    } else if (key == '[' && b->room_step > 0) {
        b->room_step--;
    } else if (key == ']' && b->room_step < SANDBOX_ROOM_STEPS - 1) {
        b->room_step++;
    } else if (key == 'h' || key == 'H') {
        b->follow_help = !b->follow_help;
    } else if (key == KEY_ENTER) {
        b->menu = SANDBOX_MENU_NONE;
        return SANDBOX_RESTART;
    }
    return SANDBOX_TAKEN;
}

int sandbox_key(Sandbox *b, Sim *s, int key, const Creature *followed,
                uint64_t now_ms, char *notice, size_t size)
{
    b->did = SANDBOX_DID_NONE;
    if (sandbox_skipping(b)) {
        /* While skipping, Escape stops it and nothing else does anything. */
        if (key == SANDBOX_KEY_ESCAPE) {
            skip_cancel(&b->skip);
            b->menu = SANDBOX_MENU_SUMMARY;
        }
        return SANDBOX_TAKEN;
    }
    if (b->menu == SANDBOX_MENU_SUMMARY) {
        b->menu = SANDBOX_MENU_NONE; /* any key closes it */
        return SANDBOX_TAKEN;
    }
    if (b->menu != SANDBOX_MENU_NONE && key == SANDBOX_KEY_ESCAPE) {
        b->menu = SANDBOX_MENU_NONE;
        return SANDBOX_TAKEN;
    }
    switch (b->menu) {
    case SANDBOX_MENU_TRAIT: return trait_key(b, s, key, notice, size);
    case SANDBOX_MENU_WEATHER: return weather_key(b, s, key, notice, size);
    case SANDBOX_MENU_SKIP: return skip_key(b, s, key, now_ms, notice, size);
    case SANDBOX_MENU_SETUP: return setup_key(b, key);
    default: break;
    }
    if (key == 'm' || key == 'M') {
        b->on = !b->on;
        b->menu = SANDBOX_MENU_NONE;
#ifdef VEREDAS_DEMO
        utf8_copy(notice, size, b->on ? T(SANDBOX_W_WEATHER_THE_BROWSER_DEMO_HAS)
                                      : T(DOCUMENTARY_WATCHING_ONLY));
#else
        utf8_copy(notice, size, b->on ? T(SANDBOX_G_GIVE_A_TRAIT_W_WEATHER)
                                      : T(DOCUMENTARY_WATCHING_ONLY));
#endif
        return SANDBOX_TAKEN;
    }
#ifndef VEREDAS_DEMO
    /* The setup screen in either mode (rules 15): how many animals and the
     * follow help are a watcher's choices too. */
    if (key == 'u' || key == 'U') {
        sandbox_open_setup(b, &s->set);
        return SANDBOX_TAKEN;
    }
#endif
    if (!b->on) {
        return SANDBOX_IGNORED;
    }
#ifdef VEREDAS_DEMO
    if (key == 'g' || key == 'G' || key == 'k' || key == 'K' || key == 'u' ||
        key == 'U') {
        return not_in_demo(notice, size);
    }
#endif
    if (key == 'g' || key == 'G') {
        if (followed == NULL) {
            utf8_copy(notice, size, T(CLICK_A_CREATURE_FIRST_THEN_G));
        } else {
            open_trait(b, s, followed);
        }
        return SANDBOX_TAKEN;
    }
    if (key == 'w' || key == 'W') {
        b->menu = SANDBOX_MENU_WEATHER;
        return SANDBOX_TAKEN;
    }
    if (key == 'k' || key == 'K') {
        b->menu = SANDBOX_MENU_SKIP;
        return SANDBOX_TAKEN;
    }
    return SANDBOX_IGNORED;
}

bool sandbox_skipping(const Sandbox *b)
{
    return b->skip.active;
}

bool sandbox_skip_step(Sandbox *b, Sim *s, uint64_t (*now_ms)(void),
                       uint64_t budget_ms)
{
    if (!b->skip.active) {
        return false;
    }
    if (!skip_step(&b->skip, s, now_ms, budget_ms)) {
        b->menu = SANDBOX_MENU_SUMMARY;
    }
    return b->skip.active;
}

/* The four tool menus as lines of text. The window draws them as buttons
 * (gfx/menus.c), so these are for the tests alone, in English. */
static int setup_lines(const Sandbox *b, char lines[][SKIP_COLS], int max)
{
    int n = 0;
    if (max < ACTIONS_GIVABLE_COUNT + 8) {
        return 0; /* the screen is all or nothing */
    }
    utf8_copy(lines[n++], SKIP_COLS,
              "A new start: how many animals, and how bodies change from parent to young");
    snprintf(lines[n++], SKIP_COLS, " wildness  x%.1f  (, and . change it; 1 is nature's own)",
             (double)WILD_STEPS[b->wild_step]);
    snprintf(lines[n++], SKIP_COLS, " jumps     %.0f %% of changes  (- and + change it)",
             (double)(JUMP_STEPS[b->jump_step] * 100.0f));
    snprintf(lines[n++], SKIP_COLS, " animals   about %d  ([ and ] change it)",
             ROOM_ANIMALS[b->room_step]);
    snprintf(lines[n++], SKIP_COLS, " [%c] help the one I follow, quietly  (h)",
             b->follow_help ? 'x' : ' ');
    utf8_copy(lines[n++], SKIP_COLS, " traits that may jump to any value:");
    for (int i = 0; i < ACTIONS_GIVABLE_COUNT; i++) {
        int gene = ACTIONS_GIVABLE[i];
        snprintf(lines[n++], SKIP_COLS, "   %d [%c] %s", i + 1,
                 (b->jump_genes >> gene & 1) ? 'x' : ' ', actions_gene_name(gene));
    }
    utf8_copy(lines[n++], SKIP_COLS,
              "Enter starts this world again from its first tick with these;");
    utf8_copy(lines[n++], SKIP_COLS, "Esc keeps the world as it is");
    return n;
}

/* The gift menu as text: the title, the groups with the one shown in
 * brackets, its items, and the value (or what a bundle sets). */
static int trait_lines(const Sandbox *b, const Sim *s, char lines[][SKIP_COLS],
                       int max)
{
    (void)s;
    int n = 0;
    if (max < 3) {
        return 0;
    }
    char name[16];
    name_from_id(b->target, name, sizeof(name));
    snprintf(lines[n++], SKIP_COLS, "Give %s a trait. Its young can inherit it.", name);
    /* The groups on one line, built a piece at a time: at says how far the
     * line is written, and each snprintf goes on from there. */
    int at = 0;
    for (int g = 0; g < SANDBOX_GROUP_COUNT && at < SKIP_COLS; g++) {
        at += snprintf(lines[n] + at, (size_t)(SKIP_COLS - at),
                       g == b->group ? " [%s]" : "  %s ", sandbox_group_name(g));
    }
    if (at < SKIP_COLS) {
        utf8_copy(lines[n] + at, (size_t)(SKIP_COLS - at), "  (Tab, [ and ] change group)");
    }
    n++;
    for (int i = 0; i < GROUP_SIZE[b->group] && n < max - 1; i++) {
        snprintf(lines[n++], SKIP_COLS, " %c %d %s", i == b->trait ? '>' : ' ',
                 i + 1, sandbox_item_name(GROUPS[b->group][i]));
    }
    SandboxItem it = sandbox_chosen(b);
    if (n >= max) {
        return n;
    }
    if (!sandbox_item_has_value(it)) {
        snprintf(lines[n++], SKIP_COLS, "%s  (Enter gives, Esc closes)",
                 sandbox_item_about(it));
    } else if (it.kind == SANDBOX_ITEM_GIFT) {
        snprintf(lines[n++], SKIP_COLS, "value %.2f: %s  (%s; , and . change it, "
                                        "Enter gives, Esc closes)",
                 (double)b->value, sandbox_diet_words(b->value),
                 sandbox_item_about(it));
    } else {
        snprintf(lines[n++], SKIP_COLS,
                 "value %.2f  (, and . change it, 0 and 9 the ends; "
                 "Enter gives, s a sea body, w wings, Esc closes)",
                 (double)b->value);
    }
    return n;
}

int sandbox_menu_lines(const Sandbox *b, const Sim *s, uint64_t now_ms,
                       char lines[][SKIP_COLS], int max)
{
    int n = 0;
    if (sandbox_skipping(b)) {
        if (max > 0) {
            skip_progress_text(&b->skip, s, now_ms - b->skip_started_ms,
                               lines[n++], SKIP_COLS);
        }
        return n;
    }
    switch (b->menu) {
    case SANDBOX_MENU_TRAIT:
        n = trait_lines(b, s, lines, max);
        break;
    case SANDBOX_MENU_WEATHER:
        utf8_copy(lines[n++], SKIP_COLS, "Weather for one season:");
        for (int k = 1; k < WEATHER_COUNT && n < max; k++) {
            snprintf(lines[n++], SKIP_COLS, "   %d %s", k, weather_name(k));
        }
        if (n < max) {
            utf8_copy(lines[n++], SKIP_COLS, "Esc closes");
        }
        break;
    case SANDBOX_MENU_SKIP:
        utf8_copy(lines[n++], SKIP_COLS, "Skip ahead:");
        for (int k = 0; k < 3 && n < max; k++) {
            snprintf(lines[n++], SKIP_COLS, "   %d %d %s", k + 1, SKIP_YEARS[k],
                     SKIP_YEARS[k] == 1 ? "year" : "years");
        }
        if (n < max) {
            utf8_copy(lines[n++], SKIP_COLS, "20 years takes a minute or two. Esc closes");
        }
        break;
    case SANDBOX_MENU_SUMMARY:
        n = skip_summary_lines(&b->skip, s, lines, max - 1);
        utf8_copy(lines[n++], SKIP_COLS, T(ANY_KEY_CLOSES));
        break;
    case SANDBOX_MENU_SETUP:
        n = setup_lines(b, lines, max);
        break;
    default: break;
    }
    return n;
}

/* "-31 %", "+4 %", "same" or "new": now against then, rounded. */
static void change_text(int then, int now, char *out, size_t size)
{
    if (then <= 0) {
        utf8_copy(out, size, now > 0 ? T(CHANGE_NEW) : T(CHANGE_NONE));
        return;
    }
    /* long long: a count times 100 could pass an int on a very large world. */
    long long diff = (long long)(now - then) * 100;
    long long pct = (diff + (diff >= 0 ? then / 2 : -(then / 2))) / then;
    if (pct == 0) {
        utf8_copy(out, size, T(CHANGE_SAME));
    } else {
        lang_write(out, size, CHANGE_PERCENT, pct);
    }
}

bool sandbox_weather_check(Sandbox *b, const Sim *s, char *out, size_t size)
{
    WeatherWatch *w = &b->weather;
    const Stats *st = &s->stats;
    int meat_now = st->by_level[BAND_MEAT] + st->by_level[BAND_TOP];
    bool active = weather_active(&s->weather, s->tick);
    /* An event under way that is not the one watched: start watching, if it
     * started lately enough to count as its start. */
    if (active && (!w->watching || w->until != s->weather.until)) {
        uint64_t season = (uint64_t)s->set.ticks_per_year / 4u;
        /* until - season is when it started; checked so the subtraction
         * cannot wrap round below 0. */
        uint64_t start = s->weather.until > season ? s->weather.until - season : 0;
        if (s->tick - start <= SANDBOX_WEATHER_LATE) {
            *w = (WeatherWatch){
                .watching = true,
                .kind = s->weather.kind,
                .until = s->weather.until,
                .plant_eaters = st->by_level[BAND_PLANT],
                .meat_eaters = meat_now,
                .planted = st->planted,
            };
        } else {
            *w = (WeatherWatch){0};
        }
        return false;
    }
    if (active || !w->watching) {
        return false;
    }
    /* The watched event is over. A world put back in time (a load, a code)
     * is another story: no line. */
    bool ended_here = s->tick >= w->until;
    WeatherWatch was = *w;
    *w = (WeatherWatch){0};
    if (!ended_here) {
        return false;
    }
    char plants[24], meat[24], ground[24];
    change_text(was.plant_eaters, st->by_level[BAND_PLANT], plants, sizeof(plants));
    change_text(was.meat_eaters, meat_now, meat, sizeof(meat));
    change_text(was.planted, st->planted, ground, sizeof(ground));
#ifdef VEREDAS_DEMO
    const char *more = "";
#else
    /* A season changes things with no weather too; a split world shows
     * what the weather itself did. */
    const char *more = T(X_SPLIT_TO_COMPARE);
#endif
    /* Short: it shares the title line with the world's own numbers. A phrase
     * for each event: "over" agrees with it in other languages. */
    static const int OVER[WEATHER_COUNT] = {
        [WEATHER_DROUGHT] =
            T_DROUGHT_OVER_PLANT_EATERS_X_MEAT_EATERS,
        [WEATHER_HARD_WINTER] =
            T_HARD_WINTER_OVER_PLANT_EATERS_X_MEAT,
        [WEATHER_WARM_YEAR] =
            T_WARM_YEAR_OVER_PLANT_EATERS_X_MEAT,
    };
    lang_write_any(out, size, OVER[was.kind], plants, meat, ground, more);
    return true;
}

void sandbox_weather_forget(Sandbox *b)
{
    b->weather = (WeatherWatch){0};
}

const char *sandbox_help(const Sandbox *b)
{
#ifdef VEREDAS_DEMO
    return b->on ? " Sandbox | m mode | w weather | c copy code | o open code"
                 : " Documentary | m mode | c copy code | o open code";
#else
    return b->on ? " Sandbox | m mode | g trait | w weather | k skip | x branch"
                   " | Tab | v compare | u new start | c/o code"
                 : " Documentary | m mode | c copy code | o open code";
#endif
}

void sandbox_free(Sandbox *b)
{
    skip_free(&b->skip);
}
