/* The gift menu's newer gifts: the single traits it added (speed, sight,
 * temper, lifespan, memory), the diet slider and the three bundles. Each must
 * move the right genes and only those, be one action in the log, and replay
 * the same from a save and from a world code. */
#include "test.h"

#include <stdio.h>  /* snprintf, remove */
#include <stdlib.h> /* free */
#include <string.h>

#include "actions.h"
#include "compare.h"
#include "creature.h"
#include "brain.h"
#include "genome.h"
#include "rng.h"
#include "sandbox.h"
#include "save.h"
#include "settings.h"
#include "sim.h"
#include "worldcode.h"

#define SAVE_FILE "build/test_gifts.save"

static void run_to(Sim *s, uint64_t tick)
{
    while (s->tick < tick) {
        sim_step(s);
    }
}

/* The slot of a living plant-eater (not a hunter), or -1. */
static int a_plant_eater(const Sim *s)
{
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (c->alive && !creature_is_hunter(c) && !creature_flyer(c)) {
            return i;
        }
    }
    return -1;
}

/* How many genes of the whole genome differ, and whether any outside the
 * allowed bits (1 << gene) did. */
/* The hunting habits' weights: the diet sense into each hidden value. */
static bool diet_weight(int i)
{
    for (int h = 0; h < NET_HIDDEN; h++) {
        if (net_hidden_weight(h, SENSE_DIET) == i) {
            return true;
        }
    }
    return false;
}

/* Allowed traits, and with habits also the diet sense's weights. */
static bool only_these_moved_habits(const Genome *before, const Genome *after,
                                    unsigned allowed, bool habits)
{
    for (int i = 0; i < GENOME_LEN; i++) {
        bool may = (i < 32 && (allowed >> i & 1u)) || (habits && diet_weight(i));
        if (!may && before->g[i] != after->g[i]) {
            return false;
        }
    }
    return true;
}

static bool only_these_moved(const Genome *before, const Genome *after,
                             unsigned allowed)
{
    for (int i = 0; i < GENOME_LEN; i++) {
        bool may = i < 32 && (allowed >> i & 1u);
        if (!may && before->g[i] != after->g[i]) {
            return false;
        }
    }
    return true;
}

#define BIT(g) (1u << (g))

/* The five single traits the gift menu added: each moves its own gene. The
 * lifespan goes through the menu, where more means a longer life, so the
 * ageing gene under it goes down. */
static void test_new_single_traits(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 9, 64, 32));
    int idx = a_plant_eater(&s);
    CHECK(idx >= 0);
    uint32_t id = s.pool.items[idx].id;
    const int GENES[] = {GENE_SPEED, GENE_SIGHT, GENE_TERRITORY,
                         GENE_PLACE_MEMORY};
    for (int k = 0; k < 4; k++) {
        Genome before = s.pool.items[idx].genome;
        CHECK(actions_give_trait(&s, id, GENES[k], 0.85f));
        actions_apply_due(&s);
        CHECK(s.pool.items[idx].genome.g[GENES[k]] == 0.85f);
        CHECK(only_these_moved(&before, &s.pool.items[idx].genome, BIT(GENES[k])));
    }
    /* Lifespan by keys: body group, item 7, all the way up. */
    Sandbox b = {.on = true};
    char notice[128] = "";
    const Creature *c = &s.pool.items[idx];
    sandbox_key(&b, &s, 'g', c, 0, notice, sizeof(notice));
    sandbox_key(&b, &s, '7', c, 0, notice, sizeof(notice));
    CHECK(strcmp(sandbox_item_name(sandbox_chosen(&b)), "lifespan") == 0);
    CHECK(b.value > 0.999f - c->genome.g[GENE_AGEING] &&
          b.value < 1.001f - c->genome.g[GENE_AGEING]);
    sandbox_key(&b, &s, '9', c, 0, notice, sizeof(notice));
    sandbox_key(&b, &s, '\r', c, 0, notice, sizeof(notice));
    CHECK(b.did == SANDBOX_DID_TRAIT);
    const PlayerAction *last = &s.actions.items[s.actions.count - 1];
    CHECK(last->kind == ACTION_TRAIT && last->gene == GENE_AGEING);
    CHECK(last->value == 0.0f); /* the longest life is the slowest ageing */
    CHECK(strstr(notice, "lifespan 1.00") != NULL);
    actions_apply_due(&s);
    CHECK(s.pool.items[idx].genome.g[GENE_AGEING] == 0.0f);
    sandbox_free(&b);
    sim_free(&s);
}

/* The diet slider sets three genes that add up to 1, and a place past 0.75
 * makes the creature a hunter by the game's own rule. */
static void test_diet(void)
{
    float leaf, fruit, meat;
    actions_diet_genes(0.0f, &leaf, &fruit, &meat);
    CHECK(leaf == 1.0f && fruit == 0.0f && meat == 0.0f);
    actions_diet_genes(0.5f, &leaf, &fruit, &meat);
    CHECK(leaf == 0.0f && fruit == 1.0f && meat == 0.0f);
    actions_diet_genes(1.0f, &leaf, &fruit, &meat);
    CHECK(leaf == 0.0f && fruit == 0.0f && meat == 1.0f);
    for (int k = 0; k <= 20; k++) {
        float p = (float)k / 20.0f;
        actions_diet_genes(p, &leaf, &fruit, &meat);
        float sum = leaf + fruit + meat;
        CHECK(sum > 0.999f && sum < 1.001f);
        float back = actions_diet_place(leaf, fruit, meat);
        CHECK(back > p - 0.001f && back < p + 0.001f);
    }

    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 9, 64, 32));
    int idx = a_plant_eater(&s);
    CHECK(idx >= 0);
    uint32_t id = s.pool.items[idx].id;
    Genome before = s.pool.items[idx].genome;
    CHECK(actions_give_gift(&s, id, GIFT_DIET, 1.0f));
    CHECK(s.actions.count == 1);
    CHECK(s.actions.items[0].kind == ACTION_GIFT);
    CHECK(s.actions.items[0].gene == GIFT_DIET);
    actions_apply_due(&s);
    const Creature *c = &s.pool.items[idx];
    CHECK(c->genome.g[GENE_MEAT] == 1.0f && c->genome.g[GENE_LEAF] == 0.0f &&
          c->genome.g[GENE_FRUIT] == 0.0f);
    CHECK(creature_is_hunter(c));
    CHECK(s.actions.items[0].weather == GIFT_HABITS);
    CHECK(only_these_moved_habits(&before, &c->genome,
                                  BIT(GENE_LEAF) | BIT(GENE_FRUIT) | BIT(GENE_MEAT),
                                  true));
    /* 0.7 is still a plant-eater, 0.8 a hunter. */
    CHECK(actions_give_gift(&s, id, GIFT_DIET, 0.7f));
    actions_apply_due(&s);
    CHECK(!creature_is_hunter(c));
    run_to(&s, s.tick + 1);
    CHECK(actions_give_gift(&s, id, GIFT_DIET, 0.8f));
    actions_apply_due(&s);
    CHECK(creature_is_hunter(c));
    /* Refused: a place outside 0..1, a gift that is none, nobody. */
    CHECK(!actions_give_gift(&s, id, GIFT_DIET, 1.5f));
    CHECK(!actions_give_gift(&s, id, GIFT_COUNT, 0.0f));
    CHECK(!actions_give_gift(&s, 0xFFFFFFFFu, GIFT_PACK_HUNTER, 0.0f));
    sim_free(&s);
}

/* Each bundle is one action, and sets its recipe and nothing else. */
static void test_bundles(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 9, 64, 32));
    int idx = a_plant_eater(&s);
    CHECK(idx >= 0);
    Creature *c = &s.pool.items[idx];
    uint32_t id = c->id;
    const unsigned DIET = BIT(GENE_LEAF) | BIT(GENE_FRUIT) | BIT(GENE_MEAT);

    /* Low genes first, so "at least" has something to raise. */
    c->genome.g[GENE_SPEED] = 0.2f;
    c->genome.g[GENE_SIGHT] = 0.9f; /* already more than the bundle's */
    Genome before = c->genome;
    int count = s.actions.count;
    CHECK(actions_give_gift(&s, id, GIFT_PACK_HUNTER, 0.5f));
    CHECK(s.actions.count == count + 1);
    CHECK(s.actions.items[count].value == 0.0f); /* the place is the diet's only */
    actions_apply_due(&s);
    CHECK(creature_is_hunter(c) && c->genome.g[GENE_MEAT] == 1.0f);
    CHECK(c->genome.g[GENE_SPEED] == 0.75f);
    CHECK(c->genome.g[GENE_SIGHT] == 0.9f); /* never lowered */
    CHECK(only_these_moved_habits(&before, &c->genome,
                                  DIET | BIT(GENE_SPEED) | BIT(GENE_SIGHT), true));

    run_to(&s, s.tick + 1);
    c = &s.pool.items[idx];
    CHECK(c->alive && c->id == id);
    c->genome.g[GENE_ARMOUR] = 0.1f;
    c->genome.g[GENE_SIZE] = 0.3f;
    before = c->genome;
    count = s.actions.count;
    CHECK(actions_give_gift(&s, id, GIFT_ARMOURED_GRAZER, 0.0f));
    CHECK(s.actions.count == count + 1);
    actions_apply_due(&s);
    CHECK(!creature_is_hunter(c) && c->genome.g[GENE_LEAF] == 1.0f);
    CHECK(c->genome.g[GENE_ARMOUR] == 0.8f && c->genome.g[GENE_SIZE] == 0.7f);
    CHECK(only_these_moved(&before, &c->genome,
                           DIET | BIT(GENE_ARMOUR) | BIT(GENE_SIZE)));
    CHECK(c->health <= creature_max_health(c, &s.set));

    run_to(&s, s.tick + 1);
    c = &s.pool.items[idx];
    CHECK(c->alive && c->id == id);
    before = c->genome;
    count = s.actions.count;
    CHECK(actions_give_gift(&s, id, GIFT_NIGHT_STALKER, 0.0f));
    CHECK(s.actions.count == count + 1);
    actions_apply_due(&s);
    CHECK(creature_is_hunter(c) && c->genome.g[GENE_NIGHT_EYES] == 1.0f);
    CHECK(only_these_moved_habits(&before, &c->genome, DIET | BIT(GENE_NIGHT_EYES),
                                  true));
    sim_free(&s);
}

/* Hunting habits: a gift that makes a hunter sets the diet sense's weights to
 * 0, recorded as GIFT_HABITS in its entry; one that does not leaves the brain
 * alone; and an entry recorded before the habits (0 there) is applied without
 * them, so old links replay as they did. */
static void test_hunting_habits(void)
{
    CHECK(actions_gift_hunts(GIFT_PACK_HUNTER, 0.0f));
    CHECK(actions_gift_hunts(GIFT_NIGHT_STALKER, 0.0f));
    CHECK(!actions_gift_hunts(GIFT_ARMOURED_GRAZER, 0.0f));
    CHECK(!actions_gift_hunts(GIFT_DIET, 0.75f)); /* meat and fruit equal */
    CHECK(actions_gift_hunts(GIFT_DIET, 0.8f));
    CHECK(!actions_gift_hunts(GIFT_DIET, 0.0f));

    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 9, 64, 32));
    int idx = a_plant_eater(&s);
    CHECK(idx >= 0);
    Creature *c = &s.pool.items[idx];
    uint32_t id = c->id;
    /* Weights to clear: none 0 to start with, so a change shows. */
    for (int h = 0; h < NET_HIDDEN; h++) {
        c->genome.g[net_hidden_weight(h, SENSE_DIET)] = 0.5f;
    }
    /* Not a hunter: no habits, the brain untouched. */
    Genome before = c->genome;
    CHECK(actions_give_gift(&s, id, GIFT_DIET, 0.7f));
    CHECK(s.actions.items[s.actions.count - 1].weather == 0);
    actions_apply_due(&s);
    CHECK(only_these_moved(&before, &c->genome,
                           BIT(GENE_LEAF) | BIT(GENE_FRUIT) | BIT(GENE_MEAT)));
    run_to(&s, s.tick + 1);
    c = &s.pool.items[idx];
    CHECK(c->alive && c->id == id);
    /* An old entry, without the habits: the brain untouched. */
    before = c->genome;
    PlayerAction old = {.tick = s.tick, .kind = ACTION_GIFT,
                        .gene = GIFT_PACK_HUNTER, .creature = id};
    CHECK(actions_add(&s.actions, old));
    actions_apply_due(&s);
    CHECK(creature_is_hunter(c));
    for (int h = 0; h < NET_HIDDEN; h++) {
        CHECK(c->genome.g[net_hidden_weight(h, SENSE_DIET)] == 0.5f);
    }
    run_to(&s, s.tick + 1);
    c = &s.pool.items[idx];
    CHECK(c->alive && c->id == id);
    /* A new one: the habits. */
    before = c->genome;
    CHECK(actions_give_gift(&s, id, GIFT_PACK_HUNTER, 0.0f));
    CHECK(s.actions.items[s.actions.count - 1].weather == GIFT_HABITS);
    actions_apply_due(&s);
    for (int h = 0; h < NET_HIDDEN; h++) {
        CHECK(c->genome.g[net_hidden_weight(h, SENSE_DIET)] == 0.0f);
    }
    CHECK(only_these_moved_habits(&before, &c->genome,
                                  BIT(GENE_LEAF) | BIT(GENE_FRUIT) | BIT(GENE_MEAT) |
                                      BIT(GENE_SPEED) | BIT(GENE_SIGHT),
                                  true));
    /* Inherited: a child of two carriers has the cleared weights, give or
     * take a mutation, and they are free to change. Checked through the
     * cross itself, which takes each hidden value's row from one parent. */
    Rng r;
    rng_seed(&r, 1);
    Genome child;
    genome_cross(&child, &c->genome, &c->genome, &r, &s.set);
    int kept = 0;
    for (int h = 0; h < NET_HIDDEN; h++) {
        kept += child.g[net_hidden_weight(h, SENSE_DIET)] == 0.0f;
    }
    CHECK(kept >= NET_HIDDEN - 3);
    sim_free(&s);
}

/* The menu by keys: groups change with Tab, [ and ], and their buttons' key
 * codes; a bundle has no value; Enter gives it as one action. */
static void test_menu_groups(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 2, 64, 32));
    int idx = a_plant_eater(&s);
    CHECK(idx >= 0);
    const Creature *c = &s.pool.items[idx];
    Sandbox b = {.on = true};
    char notice[128] = "";
    sandbox_key(&b, &s, 'g', c, 0, notice, sizeof(notice));
    CHECK(b.menu == SANDBOX_MENU_TRAIT && b.group == SANDBOX_GROUP_BODY);
    sandbox_key(&b, &s, '\t', c, 0, notice, sizeof(notice));
    CHECK(b.group == SANDBOX_GROUP_SENSES);
    sandbox_key(&b, &s, '[', c, 0, notice, sizeof(notice));
    sandbox_key(&b, &s, '[', c, 0, notice, sizeof(notice));
    CHECK(b.group == SANDBOX_GROUP_BUNDLES); /* round from the first to the last */
    sandbox_key(&b, &s, ']', c, 0, notice, sizeof(notice));
    CHECK(b.group == SANDBOX_GROUP_BODY);
    sandbox_key(&b, &s, SANDBOX_KEY_GROUP + SANDBOX_GROUP_BEHAVIOUR, c, 0, notice,
                sizeof(notice));
    CHECK(b.group == SANDBOX_GROUP_BEHAVIOUR);
    CHECK(strcmp(sandbox_item_name(sandbox_chosen(&b)), "temper") == 0);
    sandbox_key(&b, &s, '3', c, 0, notice, sizeof(notice));
    CHECK(strcmp(sandbox_item_name(sandbox_chosen(&b)), "memory") == 0);
    sandbox_key(&b, &s, '4', c, 0, notice, sizeof(notice)); /* no fourth: nothing */
    CHECK(b.trait == 2);

    /* Every group's lines fit SKIP_LINES, the shown one in brackets. */
    char lines[SKIP_LINES][SKIP_COLS];
    for (int g = 0; g < SANDBOX_GROUP_COUNT; g++) {
        sandbox_key(&b, &s, SANDBOX_KEY_GROUP + g, c, 0, notice, sizeof(notice));
        int n = sandbox_menu_lines(&b, &s, 0, lines, SKIP_LINES);
        CHECK(n == sandbox_group_size(g) + 3);
        char want[32];
        snprintf(want, sizeof(want), "[%s]", sandbox_group_name(g));
        CHECK(strstr(lines[1], want) != NULL);
    }

    /* Bundles: , and 9 change nothing; Enter gives Pack hunter. */
    sandbox_key(&b, &s, SANDBOX_KEY_GROUP + SANDBOX_GROUP_BUNDLES, c, 0, notice,
                sizeof(notice));
    CHECK(!sandbox_item_has_value(sandbox_chosen(&b)));
    float v = b.value;
    sandbox_key(&b, &s, '9', c, 0, notice, sizeof(notice));
    CHECK(b.value == v);
    int count = s.actions.count;
    sandbox_key(&b, &s, '\r', c, 0, notice, sizeof(notice));
    CHECK(b.did == SANDBOX_DID_TRAIT && b.menu == SANDBOX_MENU_NONE);
    CHECK(s.actions.count == count + 1);
    CHECK(s.actions.items[count].kind == ACTION_GIFT &&
          s.actions.items[count].gene == GIFT_PACK_HUNTER);
    CHECK(strstr(notice, "Pack hunter") != NULL);

    /* The diet by keys: the group remembered, the slider's end gives meat. */
    sandbox_key(&b, &s, 'g', c, 0, notice, sizeof(notice));
    CHECK(b.group == SANDBOX_GROUP_BUNDLES); /* the last group stays chosen */
    sandbox_key(&b, &s, SANDBOX_KEY_GROUP + SANDBOX_GROUP_DIET, c, 0, notice,
                sizeof(notice));
    sandbox_key(&b, &s, '9', c, 0, notice, sizeof(notice));
    CHECK(strcmp(sandbox_diet_words(b.value), "meat (a hunter)") == 0);
    sandbox_key(&b, &s, '\r', c, 0, notice, sizeof(notice));
    CHECK(strstr(notice, "meat diet") != NULL);
    CHECK(s.actions.items[count + 1].kind == ACTION_GIFT &&
          s.actions.items[count + 1].gene == GIFT_DIET &&
          s.actions.items[count + 1].value == 1.0f);
    sandbox_free(&b);
    sim_free(&s);
}

/* The labels the comparison, the notices and the skip summary use. */
static void test_labels(void)
{
    char out[64];
    PlayerAction wings = {.kind = ACTION_TRAIT, .gene = GENE_WINGS, .value = 0.9f};
    actions_gift_label(&wings, out, sizeof(out));
    CHECK(strcmp(out, "wings 0.90") == 0);
    PlayerAction life = {.kind = ACTION_TRAIT, .gene = GENE_AGEING, .value = 0.2f};
    actions_gift_label(&life, out, sizeof(out));
    CHECK(strcmp(out, "lifespan 0.80") == 0);
    PlayerAction temper = {.kind = ACTION_TRAIT, .gene = GENE_TERRITORY, .value = 0.5f};
    actions_gift_label(&temper, out, sizeof(out));
    CHECK(strcmp(out, "temper 0.50") == 0);
    PlayerAction meat = {.kind = ACTION_GIFT, .gene = GIFT_DIET, .value = 1.0f};
    actions_gift_label(&meat, out, sizeof(out));
    CHECK(strcmp(out, "meat diet") == 0);
    PlayerAction mix = {.kind = ACTION_GIFT, .gene = GIFT_DIET, .value = 0.65f};
    actions_gift_label(&mix, out, sizeof(out));
    CHECK(strcmp(out, "diet 0.65") == 0);
    PlayerAction pack = {.kind = ACTION_GIFT, .gene = GIFT_PACK_HUNTER};
    actions_gift_label(&pack, out, sizeof(out));
    CHECK(strcmp(out, "Pack hunter") == 0);
    actions_gift_phrase(&pack, out, sizeof(out));
    CHECK(strcmp(out, "Pack hunter you gave") == 0);
    PlayerAction armour = {.kind = ACTION_TRAIT, .gene = GENE_ARMOUR, .value = 0.88f};
    actions_gift_phrase(&armour, out, sizeof(out));
    CHECK(strcmp(out, "armour you gave (0.88)") == 0);
    /* A diet gift and a bundle are different gifts even with the same genes. */
    PlayerAction grazer = {.kind = ACTION_GIFT, .gene = GIFT_ARMOURED_GRAZER};
    PlayerAction leaf = {.kind = ACTION_GIFT, .gene = GIFT_DIET, .value = 0.0f};
    CHECK(!actions_same_gift(&grazer, &leaf));
    CHECK(actions_same_gift(&pack, &pack));
    PlayerAction rain = {.kind = ACTION_WEATHER, .weather = 1};
    CHECK(!actions_is_gift(&rain) && !actions_same_gift(&rain, &rain));
}

/* A plant-eater given Pack hunter, split off as world B: the comparison
 * names the gift, and its carriers are counted in B, nobody in A. */
static void test_compare_names_bundle(void)
{
    Settings set = settings_default();
    Sim a, b;
    CHECK(sim_init(&a, &set, 9, 64, 32));
    run_to(&a, 40);
    char err[128];
    CHECK(sim_copy(&b, &a, err, sizeof(err)));
    int idx = a_plant_eater(&b);
    CHECK(idx >= 0);
    CHECK(actions_give_gift(&b, b.pool.items[idx].id, GIFT_PACK_HUNTER, 0.0f));
    CHECK(actions_give_gift(&b, b.pool.items[idx].id, GIFT_DIET, 1.0f));
    run_to(&a, 41);
    run_to(&b, 41);
    static char lines[COMPARE_LINES][COMPARE_COLS];
    int n = compare_lines(&a, 'A', &b, 'B', 40, lines, COMPARE_LINES);
    bool pack = false, diet = false;
    for (int i = 0; i < n; i++) {
        pack = pack || (strstr(lines[i], "Pack hunter given") != NULL &&
                        strstr(lines[i], "new") != NULL);
        diet = diet || strstr(lines[i], "meat diet given") != NULL;
    }
    CHECK(pack && diet);
    CHECK(actions_entry_carriers(&b, &b.actions.items[0]) == 1);
    CHECK(actions_entry_carriers(&a, &b.actions.items[0]) == 0);
    sim_free(&a);
    sim_free(&b);
}

/* Every new gift in one world: a save loads to the same world, and a world
 * code replays to it. */
static void test_replay(void)
{
    Settings set = settings_default();
    Sim live;
    CHECK(sim_init(&live, &set, 7, 64, 32));
    run_to(&live, 60);
    int idx = a_plant_eater(&live);
    CHECK(idx >= 0);
    uint32_t id = live.pool.items[idx].id;
    CHECK(actions_give_gift(&live, id, GIFT_PACK_HUNTER, 0.0f));
    CHECK(actions_give_trait(&live, id, GENE_AGEING, 0.1f));
    run_to(&live, 80);
    idx = a_plant_eater(&live);
    CHECK(idx >= 0);
    id = live.pool.items[idx].id;
    CHECK(actions_give_gift(&live, id, GIFT_ARMOURED_GRAZER, 0.0f));
    CHECK(actions_give_gift(&live, id, GIFT_DIET, 0.4f));
    CHECK(actions_give_trait(&live, id, GENE_SPEED, 0.9f));
    run_to(&live, 100);
    idx = a_plant_eater(&live);
    CHECK(idx >= 0);
    id = live.pool.items[idx].id;
    CHECK(actions_give_gift(&live, id, GIFT_NIGHT_STALKER, 0.0f));
    CHECK(actions_give_trait(&live, id, GENE_SIGHT, 0.2f));
    CHECK(actions_give_trait(&live, id, GENE_TERRITORY, 0.7f));
    CHECK(actions_give_trait(&live, id, GENE_PLACE_MEMORY, 0.6f));
    run_to(&live, 120);

    char *text = NULL;
    CHECK(worldcode_write(&live, &text));
    WorldCode code;
    char err[128];
    CHECK(worldcode_read(text, &code, err, sizeof(err)));
    Sim again;
    CHECK(worldcode_start(&again, &code, err, sizeof(err)));
    CHECK(again.actions.count == live.actions.count);
    worldcode_free(&code);
    free(text);
    run_to(&again, 120);
    CHECK(sim_checksum(&again) == sim_checksum(&live));
    CHECK(sim_story_checksum(&again) == sim_story_checksum(&live));

    CHECK(save_write(&live, SAVE_FILE, err, sizeof(err)));
    Sim loaded;
    CHECK(save_read(&loaded, SAVE_FILE, err, sizeof(err)));
    run_to(&live, 300);
    run_to(&again, 300);
    run_to(&loaded, 300);
    CHECK(sim_checksum(&again) == sim_checksum(&live));
    CHECK(sim_checksum(&loaded) == sim_checksum(&live));

    /* And the gifts did something: a world without them differs. */
    Sim plain;
    CHECK(sim_init(&plain, &set, 7, 64, 32));
    run_to(&plain, 300);
    CHECK(sim_checksum(&plain) != sim_checksum(&live));
    sim_free(&plain);
    sim_free(&loaded);
    sim_free(&again);
    sim_free(&live);
    remove(SAVE_FILE);
}

int main(void)
{
    test_new_single_traits();
    test_diet();
    test_bundles();
    test_hunting_habits();
    test_menu_groups();
    test_labels();
    test_compare_names_bundle();
    test_replay();
    TEST_SUMMARY();
}
