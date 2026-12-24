#include "watch_store.h"

#include <errno.h>
#include <math.h> /* isfinite */
#include <stdio.h>
#include <string.h>
#include <fcntl.h> /* open's O_ flags: O_EXCL, the exclusive create */
#include <sys/stat.h>
#ifndef _WIN32
#include <unistd.h>
#else
#include <io.h> /* _open, _close */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "app.h" /* APP_SPEED_COUNT */
#include "camera.h"
#include "levels.h"
#include "options.h" /* OPTIONS_MAX_SIDE */
#include "save.h"

/*
 * v1: "VEREDASW", u32 version, u32 payload size, u32 FNV-1a of payload.
 * Payload: u64 seed, tick; u32 width, height; u64 world and story fingerprints;
 * selection and pending death (u8 present, u32 id and lineage, u8 origin);
 * u8 mode, camera enabled; two f32 coordinates; u8 zoom, level, held, speed,
 * paused, Story open and subject present; u32 Story subject; u8 favourite
 * count, then u8 kind and u32 id and lineage per entry. All numbers are
 * little-endian, including IEEE 754 float bits, as in the world file.
 *
 * v2: v1's payload, then the dead body a pending death's card shows
 * (WatchDeadBody): u32 tick, by; u8 cause; u32 x, y; u8 heading; u32 lineage,
 * age, children; f32 grown and each trait. Written only when there is such a
 * body: every other file stays v1, which older versions read too.
 *
 * v3: v1's payload, then u8 whether a dead body follows and v2's body if so,
 * then what the achievements remember (AchieveKept): u64 ticks watched; u8
 * following, u8 from its first season, u32 whom, u64 for how long; u8 count,
 * then for each animal chosen u32 id and two parents, u8 bits (1 its parents
 * are known, 2 followed). Written once a world has been watched at all.
 */
static const unsigned char VIEW_MAGIC[] = "VEREDASW";
enum {
    VIEW_VERSION = 1,
    VIEW_VERSION_BODY = 2,
    VIEW_VERSION_ACHIEVE = 3,
    HEADER_BYTES = 20,
    PAYLOAD_FIXED = 82,
    FAVOURITE_BYTES = 9,
    BODY_BYTES = 34 + 4 * GENE_TRAITS,
    KEPT_FIXED = 23,
    CHOSEN_BYTES = 13,
    CHOSEN_BORN_HERE = 1, /* the bits of its last byte */
    CHOSEN_FOLLOWED = 2,
    PAYLOAD_MAX = PAYLOAD_FIXED + WATCH_FAVOURITE_MAX * FAVOURITE_BYTES + 1 + BODY_BYTES +
                  KEPT_FIXED + ACHIEVE_CHOSEN * CHOSEN_BYTES,
    WORLD_PATH_CAPACITY = 4096, /* D's resolved path and save_write */
    VIEW_PATH_CAPACITY = WORLD_PATH_CAPACITY + sizeof(".view.tmp") - 1
};

_Static_assert(sizeof(float) == sizeof(uint32_t), "view float size");

static void put_le(unsigned char **out, uint64_t value, unsigned bytes)
{
    for (unsigned i = 0; i < bytes; i++) {
        *(*out)++ = (unsigned char)(value >> (8 * i));
    }
}

static uint64_t get_le(const unsigned char **in, unsigned bytes)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < bytes; i++) {
        value |= (uint64_t)*(*in)++ << (8 * i);
    }
    return value;
}

static void put_float(unsigned char **out, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    put_le(out, bits, 4);
}

static float get_float(const unsigned char **in)
{
    uint32_t bits = (uint32_t)get_le(in, 4);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static bool get_flag(const unsigned char **in, bool *valid)
{
    unsigned char value = *(*in)++;
    if (value > 1) {
        *valid = false;
    }
    return value != 0;
}

static uint32_t integrity(const unsigned char *data, size_t size)
{
    uint32_t hash = UINT32_C(2166136261);
    for (size_t i = 0; i < size; i++) {
        hash = (hash ^ data[i]) * UINT32_C(16777619);
    }
    return hash;
}

static void put_selection(unsigned char **out, WatchSelection selection)
{
    bool present = selection.animal.present;
    *(*out)++ = present;
    put_le(out, present ? selection.animal.id : 0, 4);
    put_le(out, present ? selection.last_lineage : 0, 4);
    *(*out)++ = (unsigned char)selection.origin;
}

static WatchSelection get_selection(const unsigned char **in, bool *valid)
{
    WatchSelection selection = {0};
    selection.animal.present = get_flag(in, valid);
    selection.animal.id = (uint32_t)get_le(in, 4);
    selection.last_lineage = (uint32_t)get_le(in, 4);
    selection.origin = (WatchFollowOrigin)*(*in)++;
    if (!selection.animal.present &&
        (selection.animal.id != 0 || selection.last_lineage != 0)) {
        *valid = false;
    }
    return selection;
}

static bool selection_valid(WatchSelection selection)
{
    if (selection.animal.present) {
        return selection.origin == WATCH_FOLLOW_AUTOMATIC ||
               selection.origin == WATCH_FOLLOW_PLAYER;
    }
    return selection.origin == WATCH_FOLLOW_NONE;
}

static void put_body(unsigned char **out, const WatchDeadBody *body)
{
    put_le(out, body->tick, 4);
    put_le(out, body->by, 4);
    *(*out)++ = (unsigned char)body->cause;
    /* The casts: a cell is never negative (body_valid). */
    put_le(out, (uint32_t)body->x, 4);
    put_le(out, (uint32_t)body->y, 4);
    *(*out)++ = body->heading;
    put_le(out, body->lineage, 4);
    put_le(out, body->age, 4);
    put_le(out, body->children, 4);
    put_float(out, body->grown);
    for (int i = 0; i < GENE_TRAITS; i++) {
        put_float(out, body->traits[i]);
    }
}

static WatchDeadBody get_body(const unsigned char **in, bool *valid)
{
    WatchDeadBody body = {.kept = true};
    body.tick = (uint32_t)get_le(in, 4);
    body.by = (uint32_t)get_le(in, 4);
    body.cause = (DeathCause)*(*in)++;
    uint32_t x = (uint32_t)get_le(in, 4), y = (uint32_t)get_le(in, 4);
    /* Before the casts: a number over INT32_MAX has no int32_t of its own. */
    if (x >= OPTIONS_MAX_SIDE || y >= OPTIONS_MAX_SIDE) {
        *valid = false;
        return body;
    }
    body.x = (int32_t)x;
    body.y = (int32_t)y;
    body.heading = *(*in)++;
    body.lineage = (uint32_t)get_le(in, 4);
    body.age = (uint32_t)get_le(in, 4);
    body.children = (uint32_t)get_le(in, 4);
    body.grown = get_float(in);
    for (int i = 0; i < GENE_TRAITS; i++) {
        body.traits[i] = get_float(in);
    }
    return body;
}

static void put_kept(unsigned char **out, const AchieveKept *kept)
{
    put_le(out, kept->watched, 8);
    *(*out)++ = kept->following;
    *(*out)++ = kept->from_first;
    put_le(out, kept->followed, 4);
    put_le(out, kept->followed_ticks, 8);
    *(*out)++ = (unsigned char)kept->chosen_count;
    for (int i = 0; i < kept->chosen_count; i++) {
        const AchieveChosen *e = &kept->chosen[i];
        put_le(out, e->id, 4);
        put_le(out, e->parents[0], 4);
        put_le(out, e->parents[1], 4);
        *(*out)++ = (unsigned char)((e->born_here ? CHOSEN_BORN_HERE : 0) |
                                    (e->followed ? CHOSEN_FOLLOWED : 0));
    }
}

/* Reads what put_kept wrote from the last bytes of a payload, left of them:
 * *valid is false when they are not exactly that. */
static AchieveKept get_kept(const unsigned char **in, uint64_t left, bool *valid)
{
    AchieveKept kept = {0};
    if (left < KEPT_FIXED) {
        *valid = false;
        return kept;
    }
    kept.watched = get_le(in, 8);
    kept.following = get_flag(in, valid);
    kept.from_first = get_flag(in, valid);
    kept.followed = (uint32_t)get_le(in, 4);
    kept.followed_ticks = get_le(in, 8);
    int count = *(*in)++;
    if (count > ACHIEVE_CHOSEN || left != KEPT_FIXED + (uint64_t)count * CHOSEN_BYTES) {
        *valid = false;
        return kept;
    }
    kept.chosen_count = count;
    for (int i = 0; i < count; i++) {
        AchieveChosen *e = &kept.chosen[i];
        e->id = (uint32_t)get_le(in, 4);
        e->parents[0] = (uint32_t)get_le(in, 4);
        e->parents[1] = (uint32_t)get_le(in, 4);
        unsigned char bits = *(*in)++;
        *valid = *valid && bits <= (CHOSEN_BORN_HERE | CHOSEN_FOLLOWED);
        e->born_here = (bits & CHOSEN_BORN_HERE) != 0;
        e->followed = (bits & CHOSEN_FOLLOWED) != 0;
    }
    return kept;
}

/* A body that can be drawn and told: no body at all is fine too. Written as
 * "not within", so a NaN, for which every comparison is false, is refused. */
static bool body_valid(const WatchPendingDeath *death, uint32_t width, uint32_t height)
{
    const WatchDeadBody *body = &death->body;
    if (!body->kept) {
        return true;
    }
    if (!death->subject.animal.present || (int)body->cause < 0 ||
        body->cause >= DEATH_COUNT || body->heading >= HEADING_COUNT || body->x < 0 ||
        body->y < 0 || (uint32_t)body->x >= width || (uint32_t)body->y >= height ||
        !isfinite(body->grown)) {
        return false;
    }
    for (int i = 0; i < GENE_TRAITS; i++) {
        if (!(body->traits[i] >= 0.0f && body->traits[i] <= 1.0f)) {
            return false;
        }
    }
    return true;
}

static bool view_valid(const WatchViewSnapshot *view, uint32_t width,
                       uint32_t height)
{
    if (width == 0 || width > OPTIONS_MAX_SIDE ||
        height == 0 || height > OPTIONS_MAX_SIDE ||
        !selection_valid(view->selection) ||
        !selection_valid(view->pending_death.subject) ||
        !body_valid(&view->pending_death, width, height) ||
        (view->mode != WATCH_DOCUMENTARY && view->mode != WATCH_SANDBOX) ||
        !isfinite(view->cx) || view->cx < 0 || view->cx >= (float)width ||
        !isfinite(view->cy) || view->cy < 0 || view->cy >= (float)height ||
        view->zoom < 0 || view->zoom >= CAMERA_ZOOMS ||
        view->level < 0 || view->level >= LEVEL_COUNT ||
        view->requested_speed < 0 || view->requested_speed >= APP_SPEED_COUNT ||
        view->achieve.chosen_count < 0 || view->achieve.chosen_count > ACHIEVE_CHOSEN ||
        view->favourites.count < 0 || view->favourites.count > WATCH_FAVOURITE_MAX) {
        return false;
    }
    WatchFavourites seen = {0};
    for (int i = 0; i < view->favourites.count; i++) {
        if (watch_favourites_add(&seen, view->favourites.entries[i]) !=
            WATCH_FAVOURITE_ADDED) {
            return false;
        }
    }
    return true;
}

static size_t encode(unsigned char *file, const Sim *world,
                     const WatchViewSnapshot *view)
{
    unsigned char *payload = file + HEADER_BYTES;
    unsigned char *p = payload;
    put_le(&p, world->seed, 8);
    put_le(&p, world->tick, 8);
    put_le(&p, (uint32_t)world->world.w, 4);
    put_le(&p, (uint32_t)world->world.h, 4);
    put_le(&p, sim_checksum(world), 8);
    put_le(&p, sim_story_checksum(world), 8);
    put_selection(&p, view->selection);
    put_selection(&p, view->pending_death.subject);
    *p++ = (unsigned char)view->mode;
    *p++ = view->camera_enabled;
    put_float(&p, view->cx);
    put_float(&p, view->cy);
    *p++ = (unsigned char)view->zoom;
    *p++ = (unsigned char)view->level;
    *p++ = view->level_held;
    *p++ = (unsigned char)view->requested_speed;
    *p++ = view->paused;
    *p++ = view->story_open;
    *p++ = view->story_subject.present;
    put_le(&p, view->story_subject.present ? view->story_subject.id : 0, 4);
    *p++ = (unsigned char)view->favourites.count;
    for (int i = 0; i < view->favourites.count; i++) {
        WatchFavourite entry = view->favourites.entries[i];
        *p++ = (unsigned char)entry.key.kind;
        put_le(&p, entry.key.id, 4);
        put_le(&p, entry.key.kind == WATCH_ANIMAL ? entry.last_lineage : 0, 4);
    }
    const WatchDeadBody *body = &view->pending_death.body;
    const AchieveKept *kept = &view->achieve;
    bool watched = kept->watched > 0 || kept->chosen_count > 0;
    if (watched) {
        *p++ = body->kept;
    }
    if (body->kept) {
        put_body(&p, body);
    }
    if (watched) {
        put_kept(&p, kept);
    }
    size_t size = (size_t)(p - payload);
    memcpy(file, VIEW_MAGIC, sizeof(VIEW_MAGIC) - 1);
    p = file + sizeof(VIEW_MAGIC) - 1;
    put_le(&p, watched      ? VIEW_VERSION_ACHIEVE
               : body->kept ? VIEW_VERSION_BODY
                            : VIEW_VERSION, 4);
    put_le(&p, size, 4);
    put_le(&p, integrity(payload, size), 4);
    return HEADER_BYTES + size;
}

static void restore_cause(WatchPendingDeath *death, const Sim *world)
{
    if (death->body.kept) {
        death->cause_known = true;
        death->cause = death->body.cause;
    }
    if (!death->subject.animal.present || world->chronicle.lives == NULL) {
        return;
    }
    const NotableLife *life =
        chronicle_find(&world->chronicle, death->subject.animal.id);
    if (life == NULL || life->alive || life->lineage != death->subject.last_lineage) {
        return;
    }
    uint32_t kept = life->events_noted < NOTABLE_EVENTS ? life->events_noted
                                                       : NOTABLE_EVENTS;
    for (uint32_t i = 0; i < kept; i++) {
        LifeEvent event = life->events[(life->events_noted - 1 - i) % NOTABLE_EVENTS];
        if (event.kind == LIFE_DIED && event.value >= 0 && event.value < DEATH_COUNT) {
            death->cause_known = true;
            death->cause = (DeathCause)event.value;
            return;
        }
    }
}

static WatchStoreLoadResult decode(const unsigned char *file, size_t file_size,
                                   const Sim *world, WatchViewSnapshot *out)
{
    if (file_size < HEADER_BYTES + PAYLOAD_FIXED ||
        memcmp(file, VIEW_MAGIC, sizeof(VIEW_MAGIC) - 1) != 0) {
        return WATCH_STORE_INVALID;
    }
    const unsigned char *p = file + sizeof(VIEW_MAGIC) - 1;
    uint64_t version = get_le(&p, 4);
    uint64_t size = get_le(&p, 4);
    uint32_t hash = (uint32_t)get_le(&p, 4);
    if (version < VIEW_VERSION || version > VIEW_VERSION_ACHIEVE || size > PAYLOAD_MAX ||
        size != file_size - HEADER_BYTES || hash != integrity(p, (size_t)size)) {
        return WATCH_STORE_INVALID;
    }

    uint64_t seed = get_le(&p, 8);
    uint64_t tick = get_le(&p, 8);
    uint32_t width = (uint32_t)get_le(&p, 4);
    uint32_t height = (uint32_t)get_le(&p, 4);
    uint64_t checksum = get_le(&p, 8);
    uint64_t story = get_le(&p, 8);
    WatchViewSnapshot view = {0};
    bool valid = true;
    view.selection = get_selection(&p, &valid);
    view.pending_death.subject = get_selection(&p, &valid);
    view.mode = (WatchMode)*p++;
    view.camera_enabled = get_flag(&p, &valid);
    view.cx = get_float(&p);
    view.cy = get_float(&p);
    view.zoom = *p++;
    view.level = *p++;
    view.level_held = get_flag(&p, &valid);
    view.requested_speed = *p++;
    view.paused = get_flag(&p, &valid);
    view.story_open = get_flag(&p, &valid);
    view.story_subject.present = get_flag(&p, &valid);
    view.story_subject.id = (uint32_t)get_le(&p, 4);
    view.favourites.count = *p++;
    /* What the version adds after the favourites: exactly a body, or at least
     * the byte that says whether there is one (get_kept checks the rest). */
    uint64_t upto = PAYLOAD_FIXED + FAVOURITE_BYTES * (uint64_t)view.favourites.count;
    uint64_t left = size >= upto ? size - upto : 0;
    if (!valid || (!view.story_subject.present && view.story_subject.id != 0) ||
        view.favourites.count > WATCH_FAVOURITE_MAX || size < upto ||
        (version == VIEW_VERSION_ACHIEVE
             ? left < 1
             : left != (version == VIEW_VERSION_BODY ? BODY_BYTES : 0))) {
        return WATCH_STORE_INVALID;
    }
    for (int i = 0; i < view.favourites.count; i++) {
        WatchFavourite *entry = &view.favourites.entries[i];
        entry->key.kind = (WatchFavouriteKind)*p++;
        entry->key.id = (uint32_t)get_le(&p, 4);
        entry->last_lineage = (uint32_t)get_le(&p, 4);
        if (entry->key.kind == WATCH_FAMILY && entry->last_lineage != 0) {
            return WATCH_STORE_INVALID;
        }
    }
    bool body = version == VIEW_VERSION_BODY;
    if (version == VIEW_VERSION_ACHIEVE) {
        body = get_flag(&p, &valid);
        left -= 1;
        if (body && left < BODY_BYTES) {
            return WATCH_STORE_INVALID;
        }
    }
    if (body) {
        view.pending_death.body = get_body(&p, &valid);
        left -= BODY_BYTES;
    }
    if (version == VIEW_VERSION_ACHIEVE) {
        view.achieve = get_kept(&p, left, &valid);
    }
    if (!valid || !view_valid(&view, width, height)) {
        return WATCH_STORE_INVALID;
    }
    if (seed != world->seed || tick != world->tick ||
        width != (uint32_t)world->world.w || height != (uint32_t)world->world.h ||
        checksum != sim_checksum(world) || story != sim_story_checksum(world)) {
        return WATCH_STORE_MISMATCH;
    }
    restore_cause(&view.pending_death, world);
    *out = view;
    return WATCH_STORE_VALID;
}

typedef enum {
    PATH_MISSING,
    PATH_FILE,
    PATH_UNUSABLE,
    PATH_UNKNOWN
} PathStatus;

static PathStatus path_status(const char *path)
{
#ifdef _WIN32
    DWORD attributes = GetFileAttributesA(path);
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        DWORD other = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT |
                      FILE_ATTRIBUTE_DEVICE;
        return (attributes & other) == 0 ? PATH_FILE : PATH_UNUSABLE;
    }
    DWORD problem = GetLastError();
    if (problem == ERROR_FILE_NOT_FOUND || problem == ERROR_PATH_NOT_FOUND) {
        return PATH_MISSING;
    }
    return problem == ERROR_FILENAME_EXCED_RANGE ? PATH_UNUSABLE : PATH_UNKNOWN;
#else
    struct stat info;
    if (lstat(path, &info) == 0) {
        return S_ISREG(info.st_mode) ? PATH_FILE : PATH_UNUSABLE;
    }
    if (errno == ENOENT) {
        return PATH_MISSING;
    }
    return errno == ENAMETOOLONG ? PATH_UNUSABLE : PATH_UNKNOWN;
#endif
}

static bool replace_file(const char *from, const char *to)
{
#ifdef _WIN32
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0;
#else
    return rename(from, to) == 0;
#endif
}

/* Only the store's regular staging files can be discarded. A directory or
 * other object occupying one of those paths leaves the view write failed. */
static void discard_staged(const char *path)
{
    if (path_status(path) == PATH_FILE) {
        (void)remove(path);
    }
}

/* A new file opened for writing, or NULL if anything (a file, a directory)
 * is already at path. C11's fopen mode "wbx" says the same, but the Windows
 * C library MSYS2's MINGW64 links against (msvcrt) does not know the x, and
 * there every companion write failed (the Windows CI, 2026-12-19). So the
 * file is made with open and O_EXCL, which both have, and then wrapped in a
 * FILE with fdopen. */
static FILE *create_new(const char *path)
{
#ifdef _WIN32
    int fd = _open(path, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
    if (fd < 0) {
        return NULL;
    }
    FILE *f = _fdopen(fd, "wb");
    if (f == NULL) {
        _close(fd);
    }
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) {
        return NULL;
    }
    /* From here the FILE owns the descriptor: fclose closes both. */
    FILE *f = fdopen(fd, "wb");
    if (f == NULL) {
        close(fd);
    }
#endif
    return f;
}

static bool valid_path(const char *world_path)
{
    return world_path != NULL && world_path[0] != '\0' &&
           strnlen(world_path, WORLD_PATH_CAPACITY) < WORLD_PATH_CAPACITY;
}

WatchStoreLoadResult watch_store_load(const char *world_path, const Sim *world,
                                      WatchViewSnapshot *out)
{
    if (!valid_path(world_path)) {
        return WATCH_STORE_INVALID;
    }
    char path[VIEW_PATH_CAPACITY];
    snprintf(path, sizeof(path), "%s.view", world_path);
    PathStatus status = path_status(path);
    if (status == PATH_MISSING) {
        return WATCH_STORE_ABSENT;
    }
    if (status != PATH_FILE) {
        return WATCH_STORE_INVALID;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return errno == ENOENT ? WATCH_STORE_ABSENT : WATCH_STORE_INVALID;
    }
    /* The extra byte catches trailing data, even on the longest valid file. */
    unsigned char bytes[HEADER_BYTES + PAYLOAD_MAX + 1];
    size_t size = fread(bytes, 1, sizeof(bytes), f);
    bool complete = feof(f) != 0 && ferror(f) == 0;
    if (fclose(f) != 0 || !complete) {
        return WATCH_STORE_INVALID;
    }
    return decode(bytes, size, world, out);
}

static bool write_companion(const char *path, const char *temp, const Sim *world,
                            const WatchViewSnapshot *view)
{
    if (!view_valid(view, (uint32_t)world->world.w, (uint32_t)world->world.h)) {
        return false;
    }
    unsigned char bytes[HEADER_BYTES + PAYLOAD_MAX];
    size_t size = encode(bytes, world, view);
    discard_staged(temp);
    FILE *f = create_new(temp);
    if (f == NULL) {
        return false;
    }
    bool complete = fwrite(bytes, 1, size, f) == size;
    if (fclose(f) == 0 && complete && replace_file(temp, path)) {
        return true;
    }
    discard_staged(temp);
    return false;
}

WatchStoreSaveResult watch_store_save(const char *world_path, const Sim *world,
                                      const WatchViewSnapshot *view,
                                      char *notice, size_t notice_size)
{
    if (!valid_path(world_path)) {
        snprintf(notice, notice_size, "cannot save: missing or overlong world path");
        return WATCH_STORE_WORLD_FAILED;
    }
    char path[VIEW_PATH_CAPACITY], previous[VIEW_PATH_CAPACITY], temp[VIEW_PATH_CAPACITY];
    snprintf(path, sizeof(path), "%s.view", world_path);
    snprintf(previous, sizeof(previous), "%s.view.old", world_path);
    snprintf(temp, sizeof(temp), "%s.view.tmp", world_path);
    PathStatus status = path_status(path);
    bool staged = status == PATH_FILE;
    if (status == PATH_UNKNOWN || (staged && !replace_file(path, previous))) {
        snprintf(notice, notice_size, "cannot save: could not set aside prior viewing details");
        return WATCH_STORE_WORLD_FAILED;
    }
    if (!save_write(world, world_path, notice, notice_size)) {
        if (staged && !replace_file(previous, path)) {
            snprintf(notice, notice_size,
                     "cannot save: could not restore the previous viewing details");
        }
        return WATCH_STORE_WORLD_FAILED;
    }
    if (staged) {
        discard_staged(previous);
    }
    if (status == PATH_UNUSABLE || !write_companion(path, temp, world, view)) {
        snprintf(notice, notice_size, "World saved. Viewing details could not be saved.");
        return WATCH_STORE_VIEW_FAILED;
    }
    snprintf(notice, notice_size, "saved to %s", world_path);
    return WATCH_STORE_SAVED;
}
