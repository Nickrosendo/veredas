#include "test.h"

#include <math.h> /* NAN */
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define make_dir(path) _mkdir(path)
#define remove_dir _rmdir
#define process_id _getpid
#else
#include <sys/stat.h>
#include <unistd.h>
#define make_dir(path) mkdir(path, 0700)
#define remove_dir rmdir
#define process_id getpid
#endif

#include "app.h"
#include "camera.h"
#include "levels.h"
#include "save.h"
#include "userdir.h"
#include "watch_store.h"

/* A fixture uses D's dated naming convention and keeps spaces in the path. */
typedef struct {
    char folder[4096];
    char world[4200], view[4200], previous[4200], temp[4200], world_temp[4200];
    char plain[4200], other[4200], other_view[4200];
} Paths;

static bool make_paths(Paths *paths)
{
#ifdef _WIN32
    const char *temp = getenv("TEMP");
    const char *separator = "\\";
#else
    const char *temp = getenv("TMPDIR");
    const char *separator = "/";
#endif
    if (temp == NULL || *temp == '\0') {
        temp = ".";
    }
    int len = snprintf(paths->folder, sizeof(paths->folder), "%s%sveredas watch %lu",
                       temp, separator, (unsigned long)process_id());
    if (len < 0 || (size_t)len >= sizeof(paths->folder) ||
        make_dir(paths->folder) != 0) {
        return false;
    }
    const char *folder = paths->folder;
    const char *name = "world-2026-12-15-160000.save";
    snprintf(paths->world, sizeof(paths->world), "%s%s%s", folder, separator, name);
    snprintf(paths->view, sizeof(paths->view), "%s%s%s.view", folder, separator, name);
    snprintf(paths->previous, sizeof(paths->previous), "%s%s%s.view.old",
             folder, separator, name);
    snprintf(paths->temp, sizeof(paths->temp), "%s%s%s.view.tmp", folder, separator, name);
    snprintf(paths->world_temp, sizeof(paths->world_temp), "%s%s%s.tmp",
             folder, separator, name);
    snprintf(paths->plain, sizeof(paths->plain), "%s%splain world.save",
             folder, separator);
    snprintf(paths->other, sizeof(paths->other), "%s%sother world.save", folder, separator);
    snprintf(paths->other_view, sizeof(paths->other_view), "%s%sother world.save.view",
             folder, separator);
    return true;
}

static void remove_paths(const Paths *paths)
{
    remove(paths->world);
    remove(paths->view);
    remove(paths->previous);
    remove(paths->temp);
    remove(paths->world_temp);
    remove(paths->plain);
    remove(paths->other);
    remove(paths->other_view);
    CHECK(remove_dir(paths->folder) == 0);
}

static void put_file(const char *path, const unsigned char *bytes, size_t size)
{
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        CHECK(fwrite(bytes, 1, size, f) == size);
        CHECK(fclose(f) == 0);
    }
}

static bool equals_file(const char *path, const unsigned char *bytes, size_t size)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return false;
    }
    unsigned char buffer[1024];
    bool match = true;
    while (size > 0 && match) {
        size_t n = size < sizeof(buffer) ? size : sizeof(buffer);
        match = fread(buffer, 1, n, f) == n && memcmp(buffer, bytes, n) == 0;
        bytes += n;
        size -= n;
    }
    match = match && fgetc(f) == EOF && ferror(f) == 0;
    return fclose(f) == 0 && match;
}

static WatchViewSnapshot full_view(WatchSelection death)
{
    WatchViewSnapshot view = {
        .selection = {{true, 0}, 17, WATCH_FOLLOW_AUTOMATIC},
        .pending_death = {.subject = death, .cause_known = true, .cause = DEATH_WOUNDS},
        .mode = WATCH_SANDBOX,
        .camera_enabled = true,
        .cx = 3.125f, .cy = 14.75f,
        .zoom = CAMERA_WORLD, .level = LEVEL_ABYSS, .level_held = true,
        .requested_speed = APP_SPEED_COUNT - 1, .paused = true,
        .story_open = true, .story_subject = {true, 71}
    };
    for (int i = 0; i < WATCH_FAVOURITE_MAX; i++) {
        WatchFavourite entry = {
            .key = {i % 2 == 0 ? WATCH_ANIMAL : WATCH_FAMILY, (uint32_t)(i / 2)},
            .last_lineage = i % 2 == 0 ? (uint32_t)i * 100 : 0
        };
        CHECK(watch_favourites_add(&view.favourites, entry) == WATCH_FAVOURITE_ADDED);
    }
    return view;
}

static void check_selection(WatchSelection actual, WatchSelection expected)
{
    CHECK(actual.animal.present == expected.animal.present);
    CHECK(actual.animal.id == expected.animal.id);
    CHECK(actual.last_lineage == expected.last_lineage);
    CHECK(actual.origin == expected.origin);
}

static void check_view(const WatchViewSnapshot *actual, const WatchViewSnapshot *expected)
{
    check_selection(actual->selection, expected->selection);
    check_selection(actual->pending_death.subject, expected->pending_death.subject);
    const WatchDeadBody *was = &expected->pending_death.body, *is = &actual->pending_death.body;
    CHECK(is->kept == was->kept && is->tick == was->tick && is->by == was->by);
    CHECK(is->cause == was->cause);
    CHECK(is->x == was->x && is->y == was->y && is->heading == was->heading);
    CHECK(is->lineage == was->lineage && is->age == was->age);
    CHECK(is->children == was->children);
    CHECK(is->grown == was->grown);
    CHECK(memcmp(is->traits, was->traits, sizeof(is->traits)) == 0);
    CHECK(actual->mode == expected->mode);
    CHECK(actual->camera_enabled == expected->camera_enabled);
    CHECK(actual->cx == expected->cx && actual->cy == expected->cy);
    CHECK(actual->zoom == expected->zoom && actual->level == expected->level);
    CHECK(actual->level_held == expected->level_held);
    CHECK(actual->requested_speed == expected->requested_speed);
    CHECK(actual->paused == expected->paused);
    CHECK(actual->story_open == expected->story_open);
    CHECK(actual->story_subject.present == expected->story_subject.present);
    CHECK(actual->story_subject.id == expected->story_subject.id);
    CHECK(actual->favourites.count == expected->favourites.count);
    for (int i = 0; i < expected->favourites.count; i++) {
        WatchFavourite a = actual->favourites.entries[i], b = expected->favourites.entries[i];
        CHECK(a.key.kind == b.key.kind && a.key.id == b.key.id);
        CHECK(a.last_lineage == b.last_lineage);
    }
}

static void check_bad(const char *path, const Sim *world, WatchStoreLoadResult result)
{
    WatchViewSnapshot out = {.cx = 15.125f, .mode = WATCH_SANDBOX};
    CHECK(watch_store_load(path, world, &out) == result);
    CHECK(out.cx == 15.125f && out.mode == WATCH_SANDBOX);
}

static void check_newest(const Paths *paths)
{
#ifdef _WIN32
    UserdirSystem system = USERDIR_WINDOWS;
#else
    UserdirSystem system = USERDIR_UNIX;
#endif
    char newest[4200] = "";
    CHECK(userdir_newest_save(newest, sizeof(newest), system, paths->folder));
    CHECK(strcmp(newest, paths->world) == 0);
}

enum {
    HEADER = 20, AT_HASH = 16,
    AT_SELECTION = HEADER + 40, AT_DEATH = AT_SELECTION + 10,
    AT_MODE = AT_DEATH + 10, AT_CX = AT_MODE + 2, AT_CY = AT_CX + 4,
    AT_ZOOM = AT_CY + 4, AT_STORY = AT_ZOOM + 5, AT_COUNT = AT_STORY + 6,
    AT_FAVOURITES = AT_COUNT + 1, ENTRY = 9,
    FULL_SIZE = AT_FAVOURITES + WATCH_FAVOURITE_MAX * ENTRY
};

static void put32(unsigned char *bytes, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) {
        bytes[i] = (unsigned char)(value >> (8 * i));
    }
}

static void repair_hash(unsigned char *bytes)
{
    uint32_t hash = UINT32_C(2166136261);
    for (int i = HEADER; i < FULL_SIZE; i++) {
        hash = (hash ^ bytes[i]) * UINT32_C(16777619);
    }
    put32(bytes + AT_HASH, hash);
}

static void test_corruption(const Paths *paths, const Sim *world)
{
    unsigned char original[FULL_SIZE], damage[FULL_SIZE + 1];
    FILE *f = fopen(paths->view, "rb");
    CHECK(f != NULL);
    if (f == NULL) {
        return;
    }
    size_t bytes = fread(original, 1, sizeof(original), f);
    CHECK(bytes == sizeof(original) && fgetc(f) == EOF);
    CHECK(fclose(f) == 0);
    if (bytes != sizeof(original)) {
        return;
    }
    CHECK(memcmp(original, "VEREDASW\1\0\0\0", 12) == 0);
    memcpy(damage, original, sizeof(original));
    damage[FULL_SIZE] = 0;
    put_file(paths->view, damage, sizeof(damage));
    check_bad(paths->world, world, WATCH_STORE_INVALID);
    const size_t cut[] = {0, HEADER - 1, HEADER, AT_DEATH, AT_COUNT, FULL_SIZE - 1};
    for (size_t i = 0; i < sizeof(cut) / sizeof(*cut); i++) {
        put_file(paths->view, original, cut[i]);
        check_bad(paths->world, world, WATCH_STORE_INVALID);
    }
    /* Header, each payload group and the integrity field itself. */
    const size_t flips[] = {0, 8, 12, AT_HASH, HEADER, AT_SELECTION, AT_DEATH,
                            AT_MODE, AT_CX, AT_STORY, AT_FAVOURITES};
    for (size_t i = 0; i < sizeof(flips) / sizeof(*flips); i++) {
        memcpy(damage, original, sizeof(original));
        damage[flips[i]] ^= 1;
        put_file(paths->view, damage, FULL_SIZE);
        check_bad(paths->world, world, WATCH_STORE_INVALID);
    }
    /* With integrity repaired, check each independent binding component. */
    const size_t binding[] = {HEADER, HEADER + 8, HEADER + 16, HEADER + 20,
                              HEADER + 24, HEADER + 32};
    for (size_t i = 0; i < sizeof(binding) / sizeof(*binding); i++) {
        memcpy(damage, original, sizeof(original));
        damage[binding[i]] ^= 1;
        repair_hash(damage);
        put_file(paths->view, damage, FULL_SIZE);
        check_bad(paths->world, world, WATCH_STORE_MISMATCH);
    }
    const size_t fields[] = {
        AT_SELECTION, AT_SELECTION + 9, AT_DEATH, AT_DEATH + 9,
        AT_MODE, AT_MODE + 1, AT_ZOOM, AT_ZOOM + 1, AT_ZOOM + 2,
        AT_ZOOM + 3, AT_ZOOM + 4, AT_STORY, AT_STORY + 1, AT_COUNT, AT_FAVOURITES
    };
    for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); i++) {
        memcpy(damage, original, sizeof(original));
        damage[fields[i]] = 255;
        repair_hash(damage);
        put_file(paths->view, damage, FULL_SIZE);
        check_bad(paths->world, world, WATCH_STORE_INVALID);
    }
    const uint32_t coords[] = {0x7fc00000, 0x7f800000, 0xbf800000, 0x45800000};
    for (size_t i = 0; i < sizeof(coords) / sizeof(*coords); i++) {
        memcpy(damage, original, sizeof(original));
        put32(damage + (i % 2 == 0 ? AT_CX : AT_CY), coords[i]);
        repair_hash(damage);
        put_file(paths->view, damage, FULL_SIZE);
        check_bad(paths->world, world, WATCH_STORE_INVALID);
    }
    memcpy(damage, original, sizeof(original));
    memcpy(damage + AT_FAVOURITES + 2 * ENTRY, damage + AT_FAVOURITES, ENTRY);
    repair_hash(damage);
    put_file(paths->view, damage, FULL_SIZE);
    check_bad(paths->world, world, WATCH_STORE_INVALID);
    CHECK(save_write(world, paths->other, NULL, 0));
    Sim other;
    if (save_read(&other, paths->other, NULL, 0)) {
        /* Seed and shape stay the same, but running the world makes the
         * sidecar inappropriate even under its expected new filename. */
        sim_step(&other);
        CHECK(save_write(&other, paths->other, NULL, 0));
        sim_free(&other);
        if (save_read(&other, paths->other, NULL, 0)) {
            put_file(paths->other_view, original, FULL_SIZE);
            check_bad(paths->other, &other, WATCH_STORE_MISMATCH);
            sim_free(&other);
        } else {
            CHECK(false);
        }
    } else {
        CHECK(false);
    }
    put_file(paths->view, original, sizeof(original));
}

/* The dead body a pending death's card shows is kept beside the world
 * (version 2 of the file), and only then: any other file is version 1, as
 * before 0.8.14. A body that is not one leaves the details unused. */
static void test_dead_body(const Paths *paths, const Sim *world, WatchViewSnapshot view)
{
    const FallNote *fall = &world->pool.falls[(world->pool.falls_total - 1) % FALLS_KEPT];
    CHECK(fall->body.id == view.pending_death.subject.animal.id);
    WatchDeadBody body = watch_dead_body(fall);
    CHECK(body.kept && body.cause == DEATH_HUNGER && body.age == fall->body.age);
    /* Back to a creature: what a picture and the card's words read. */
    Creature drawn = watch_dead_creature(&body, fall->body.id);
    CHECK(!drawn.alive && drawn.id == fall->body.id && drawn.x == fall->body.x &&
          drawn.y == fall->body.y && drawn.lineage == fall->body.lineage &&
          drawn.heading == fall->body.heading && drawn.age == fall->body.age &&
          drawn.tally.children == fall->body.tally.children);
    CHECK(creature_size(&drawn, &world->set) == creature_size(&fall->body, &world->set));
    CHECK(memcmp(drawn.genome.g, fall->body.genome.g, sizeof(body.traits)) == 0);

    view.pending_death.body = body;
    CHECK(watch_store_save(paths->world, world, &view, NULL, 0) == WATCH_STORE_SAVED);
    WatchViewSnapshot actual;
    if (watch_store_load(paths->world, world, &actual) != WATCH_STORE_VALID) {
        CHECK(false);
        return;
    }
    check_view(&actual, &view);
    CHECK(actual.pending_death.cause_known && actual.pending_death.cause == DEATH_HUNGER);

    unsigned char bytes[FULL_SIZE + 34 + 4 * GENE_TRAITS + 1];
    FILE *f = fopen(paths->view, "rb");
    CHECK(f != NULL);
    if (f == NULL) {
        return;
    }
    size_t size = fread(bytes, 1, sizeof(bytes), f);
    CHECK(fclose(f) == 0 && size == sizeof(bytes) - 1);
    CHECK(memcmp(bytes, "VEREDASW\2\0\0\0", 12) == 0);
    put_file(paths->view, bytes, size - 1); /* cut short */
    check_bad(paths->world, world, WATCH_STORE_INVALID);

    /* Not written at all: each of these is no body. */
    for (int i = 0; i < 7; i++) {
        WatchViewSnapshot bad = view;
        WatchDeadBody *b = &bad.pending_death.body;
        switch (i) {
        case 0: b->x = world->world.w; break;
        case 1: b->y = -1; break;
        case 2: b->heading = HEADING_COUNT; break;
        case 3: b->cause = DEATH_COUNT; break;
        case 4: b->traits[GENE_HUE] = 1.5f; break;
        case 5: b->grown = NAN; break;
        default: bad.pending_death.subject = (WatchSelection){0}; break;
        }
        CHECK(watch_store_save(paths->world, world, &bad, NULL, 0) ==
              WATCH_STORE_VIEW_FAILED);
    }
}

/* What the achievements remember of a world (version 3 of the file), with a
 * dead body and without; and nothing of it in a world not watched yet. */
static void test_achievements(const Paths *paths, const Sim *world, WatchViewSnapshot view)
{
    const FallNote *fall = &world->pool.falls[(world->pool.falls_total - 1) % FALLS_KEPT];
    AchieveKept *k = &view.achieve;
    k->watched = UINT64_C(0x123456789a);
    k->following = k->from_first = true;
    k->followed = 0;
    k->followed_ticks = UINT64_C(0x100000002);
    for (uint32_t i = 0; i < ACHIEVE_CHOSEN; i++) {
        k->chosen[k->chosen_count++] =
            (AchieveChosen){.id = 1000 + i, .parents = {i, 2 * i}, .born_here = i % 2 == 0,
                            .followed = i % 3 == 0};
    }
    for (int with_body = 0; with_body < 2; with_body++) {
        view.pending_death.body = with_body ? watch_dead_body(fall) : (WatchDeadBody){0};
        CHECK(watch_store_save(paths->world, world, &view, NULL, 0) == WATCH_STORE_SAVED);
        WatchViewSnapshot actual = {0};
        CHECK(watch_store_load(paths->world, world, &actual) == WATCH_STORE_VALID);
        check_view(&actual, &view);
        const AchieveKept *is = &actual.achieve;
        CHECK(is->watched == k->watched && is->following && is->from_first);
        CHECK(is->followed == k->followed && is->followed_ticks == k->followed_ticks);
        CHECK(is->chosen_count == ACHIEVE_CHOSEN);
        for (int i = 0; i < is->chosen_count; i++) {
            const AchieveChosen *a = &is->chosen[i], *b = &k->chosen[i];
            CHECK(a->id == b->id && a->parents[0] == b->parents[0] &&
                  a->parents[1] == b->parents[1] && a->born_here == b->born_here &&
                  a->followed == b->followed);
        }
    }
    /* Cut anywhere, or with a count of animals that is not there, unused. */
    unsigned char bytes[4096];
    FILE *f = fopen(paths->view, "rb");
    CHECK(f != NULL);
    if (f == NULL) {
        return;
    }
    size_t size = fread(bytes, 1, sizeof(bytes), f);
    CHECK(fclose(f) == 0 && size > FULL_SIZE && size < sizeof(bytes));
    CHECK(memcmp(bytes, "VEREDASW\3\0\0\0", 12) == 0);
    for (size_t cut = FULL_SIZE; cut < size; cut += 7) {
        uint32_t payload = (uint32_t)(cut - HEADER), hash = UINT32_C(2166136261);
        for (size_t i = HEADER; i < cut; i++) {
            hash = (hash ^ bytes[i]) * UINT32_C(16777619);
        }
        put32(bytes + 12, payload); /* a whole file, by its size and hash */
        put32(bytes + AT_HASH, hash);
        put_file(paths->view, bytes, cut);
        check_bad(paths->world, world, WATCH_STORE_INVALID);
    }
    view.achieve.chosen_count = ACHIEVE_CHOSEN + 1;
    CHECK(watch_store_save(paths->world, world, &view, NULL, 0) == WATCH_STORE_VIEW_FAILED);
}

static void test_overwrites(const Paths *paths, Sim *world, WatchViewSnapshot view,
                            const unsigned char *world_bytes, size_t world_size)
{
    WatchViewSnapshot actual;
    char notice[4200];
    view.story_subject.id = 0;
    CHECK(watch_favourites_remove(&view.favourites, view.favourites.entries[0].key));
    CHECK(watch_store_save(paths->world, world, &view, notice, sizeof(notice)) ==
          WATCH_STORE_SAVED);
    CHECK(equals_file(paths->world, world_bytes, world_size));
    if (watch_store_load(paths->world, world, &actual) == WATCH_STORE_VALID) {
        check_view(&actual, &view);
    } else {
        CHECK(false);
    }
    /* Staging failure must leave both old files available. */
    CHECK(make_dir(paths->previous) == 0);
    CHECK(watch_store_save(paths->world, world, &view, notice, sizeof(notice)) ==
          WATCH_STORE_WORLD_FAILED);
    CHECK(remove_dir(paths->previous) == 0);
    CHECK(equals_file(paths->world, world_bytes, world_size));
    CHECK(watch_store_load(paths->world, world, &actual) == WATCH_STORE_VALID);

    /* World write failure after staging restores the old viewing details. */
    CHECK(make_dir(paths->world_temp) == 0);
    WatchViewSnapshot replacement = view;
    replacement.favourites.count = 0;
    CHECK(watch_store_save(paths->world, world, &replacement, notice, sizeof(notice)) ==
          WATCH_STORE_WORLD_FAILED);
    CHECK(remove_dir(paths->world_temp) == 0);
    CHECK(equals_file(paths->world, world_bytes, world_size));
    if (watch_store_load(paths->world, world, &actual) == WATCH_STORE_VALID) {
        check_view(&actual, &view);
    } else {
        CHECK(false);
    }
    /* Same tick and exact same world bytes, but a failed view replacement
     * must never bring back the previous favourites. */
    CHECK(make_dir(paths->temp) == 0);
    CHECK(watch_store_save(paths->world, world, &replacement, notice, sizeof(notice)) ==
          WATCH_STORE_VIEW_FAILED);
    CHECK(strcmp(notice, "World saved. Viewing details could not be saved.") == 0);
    CHECK(equals_file(paths->world, world_bytes, world_size));
    check_bad(paths->world, world, WATCH_STORE_ABSENT);
    CHECK(remove_dir(paths->temp) == 0);

    replacement.pending_death.subject.animal.id = 0;
    replacement.pending_death.subject.last_lineage = 0;
    CHECK(watch_store_save(paths->world, world, &replacement, NULL, 0) == WATCH_STORE_SAVED);
    if (watch_store_load(paths->world, world, &actual) == WATCH_STORE_VALID) {
        check_view(&actual, &replacement);
        CHECK(!actual.pending_death.cause_known);
    } else {
        CHECK(false);
    }
    /* Valid old bytes under temporary names alone are never recovered. */
    CHECK(rename(paths->view, paths->previous) == 0);
    check_bad(paths->world, world, WATCH_STORE_ABSENT);
    check_newest(paths);
    CHECK(rename(paths->previous, paths->temp) == 0);
    check_bad(paths->world, world, WATCH_STORE_ABSENT);
    check_newest(paths);
    CHECK(watch_store_save(paths->world, world, &replacement, NULL, 0) == WATCH_STORE_SAVED);

    /* Reject unsafe snapshot input without losing the actual world. */
    replacement.favourites.count = WATCH_FAVOURITE_MAX + 1;
    CHECK(watch_store_save(paths->world, world, &replacement, NULL, 0) ==
          WATCH_STORE_VIEW_FAILED);
    CHECK(equals_file(paths->world, world_bytes, world_size));
    check_bad(paths->world, world, WATCH_STORE_ABSENT);
}

static void test_world_files(const Paths *paths, Sim *world, WatchViewSnapshot view)
{
    unsigned char *world_bytes = NULL;
    size_t world_size = 0;
    uint64_t checksum = sim_checksum(world), story = sim_story_checksum(world);
    CHECK(save_to_memory(world, &world_bytes, &world_size, NULL, 0));
    if (world_bytes == NULL) {
        return;
    }
    CHECK(save_write(world, paths->plain, NULL, 0));
    CHECK(equals_file(paths->plain, world_bytes, world_size));
    Sim loaded;
    if (save_read(&loaded, paths->plain, NULL, 0)) {
        check_bad(paths->plain, &loaded, WATCH_STORE_ABSENT);
        sim_free(&loaded);
    } else {
        CHECK(false);
    }
    CHECK(watch_store_save(paths->world, world, &view, NULL, 0) == WATCH_STORE_SAVED);
    CHECK(equals_file(paths->world, world_bytes, world_size));
    if (save_read(&loaded, paths->world, NULL, 0)) {
        CHECK(sim_checksum(&loaded) == checksum);
        CHECK(sim_story_checksum(&loaded) == story);
        CHECK(loaded.pool.followed == world->pool.followed);
        CHECK(loaded.follows.count == world->follows.count);
        CHECK(loaded.follows.next == world->follows.next);
        if (loaded.follows.count > 0 && world->follows.count > 0) {
            CHECK(loaded.follows.items[0].creature == world->follows.items[0].creature);
            CHECK(loaded.follows.items[0].tick == world->follows.items[0].tick);
        }
        WatchViewSnapshot actual;
        if (watch_store_load(paths->world, &loaded, &actual) == WATCH_STORE_VALID) {
            check_view(&actual, &view);
            CHECK(actual.pending_death.cause_known);
            CHECK(actual.pending_death.cause == DEATH_HUNGER);
        } else {
            CHECK(false);
        }
        sim_free(&loaded);
    } else {
        CHECK(false);
    }
    check_newest(paths);
    test_corruption(paths, world);
    test_dead_body(paths, world, view);
    test_achievements(paths, world, view);
    test_overwrites(paths, world, view, world_bytes, world_size);
    CHECK(sim_checksum(world) == checksum && sim_story_checksum(world) == story);
    CHECK(world->follows.count == 1 && world->follows.next == 0);
    if (sim_copy(&loaded, world, NULL, 0)) {
        check_bad(paths->plain, &loaded, WATCH_STORE_ABSENT);
        sim_free(&loaded);
    } else {
        CHECK(false);
    }
    char overlong[4097];
    memset(overlong, 'a', sizeof(overlong) - 1);
    overlong[sizeof(overlong) - 1] = '\0';
    check_bad(overlong, world, WATCH_STORE_INVALID);
    CHECK(watch_store_save(overlong, world, &view, NULL, 0) == WATCH_STORE_WORLD_FAILED);
    free(world_bytes);
}

int main(void)
{
    Paths paths;
    if (!make_paths(&paths)) {
        CHECK(false);
        TEST_SUMMARY();
    }
    Settings settings = settings_default();
    settings.pool_capacity = 48;
    settings.min_creatures = 8;
    Sim world;
    if (sim_init(&world, &settings, 4, 32, 16)) {
        for (int i = 0; i < 5; i++) {
            sim_step(&world);
        }
        WatchSelection death = {0};
        for (int i = 0; i < world.pool.capacity; i++) {
            Creature *c = &world.pool.items[i];
            if (c->alive && c->id != 0) {
                death = (WatchSelection){{true, c->id}, c->lineage, WATCH_FOLLOW_PLAYER};
                chronicle_note(&world.chronicle, c,
                               (LifeEvent){.tick = (uint32_t)world.tick, .kind = LIFE_DIED,
                                           .value = DEATH_HUNGER});
                pool_kill(&world.pool, &world.world, i, &world.set, DEATH_HUNGER);
                break;
            }
        }
        CHECK(death.animal.present);
        CHECK(actions_follow(&world, 0));
        test_world_files(&paths, &world, full_view(death));
        sim_free(&world);
    } else {
        CHECK(false);
    }
    remove_paths(&paths);
    TEST_SUMMARY();
}
