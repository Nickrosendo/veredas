#include "app.h"

#include <errno.h>    /* errno, ENOENT */
#include <inttypes.h> /* PRIx64 */
#include <stdio.h>    /* snprintf */
#include <string.h>   /* strncmp, strlen */
#include <sys/stat.h>

#include "panel.h" /* panel_format_count */
#include "save.h"
#include "userdir.h" /* userdir_new_save_path, userdir_newest_save */
#include "years.h"

const int APP_SPEEDS[] = {1, 2, 5, 10, 15, 30, 60, 120};

/* Stops the build if someone adds a speed and forgets APP_SPEED_COUNT.
 * sizeof works here because this file has the array's definition. */
_Static_assert(sizeof(APP_SPEEDS) / sizeof(APP_SPEEDS[0]) == APP_SPEED_COUNT,
               "APP_SPEED_COUNT must match APP_SPEEDS");

int app_speed_step(int ticks_per_second)
{
    int step = 0;
    for (int i = 0; i < APP_SPEED_COUNT; i++) {
        if (APP_SPEEDS[i] <= ticks_per_second) {
            step = i;
        }
    }
    return step;
}

bool app_open_world(Sim *sim, const Options *o, const Settings *settings,
                    uint64_t seed, int w, int h, char *err, size_t errlen)
{
    if (o->load_path != NULL) {
        return save_read(sim, o->load_path, err, errlen);
    }
    if (!sim_init(sim, settings, seed, w, h)) {
        snprintf(err, errlen, "could not start: out of memory, or no brain "
                              "called '%s'",
                 settings->brain_name);
        return false;
    }
    return true;
}

int app_prelude_years(const Options *o, const Settings *s, bool interactive)
{
    if (o->load_path != NULL) {
        return 0; /* a saved world has lived already */
    }
    if (o->ancestors >= 0) {
        return o->ancestors;
    }
    return interactive ? s->ancestor_years : 0;
}

void app_prelude_start(Prelude *p, const Sim *sim, int years)
{
    p->years = years > 0 ? years : 0;
    /* Converted before multiplying: years times a long year could pass the
     * largest int, and signed overflow is undefined behaviour. */
    p->until = (uint64_t)p->years * (uint64_t)sim->set.ticks_per_year;
    p->active = sim->tick < p->until && !sim_is_over(sim);
    p->replay = false;
}

void app_prelude_replay(Prelude *p, const Sim *sim, uint64_t until)
{
    int per_year = sim->set.ticks_per_year;
    /* The years shown, rounded up, so a code a few ticks into year 3 says "of 3". */
    p->years = (int)((until + (uint64_t)per_year - 1) / (uint64_t)per_year);
    p->until = until;
    p->active = sim->tick < until && !sim_is_over(sim);
    p->replay = true;
}

void app_prelude_settle(Prelude *p, const Sim *sim)
{
    if (sim->tick >= p->until || sim_is_over(sim)) {
        p->active = false;
    }
}

/* One tick of the prelude, ending it when it is over. */
static void prelude_tick(Prelude *p, Sim *sim)
{
    sim_step(sim);
    app_prelude_settle(p, sim);
}

bool app_prelude_step(Prelude *p, Sim *sim, uint64_t (*now_ms)(void),
                      uint64_t budget_ms)
{
    uint64_t start = now_ms();
    while (p->active) {
        prelude_tick(p, sim);
        /* Unsigned subtraction: right even if the clock wrapped. */
        if (now_ms() - start >= budget_ms) {
            break;
        }
    }
    return p->active;
}

void app_prelude_finish(Prelude *p, Sim *sim)
{
    while (p->active) {
        prelude_tick(p, sim);
    }
}

void app_prelude_stop(Prelude *p)
{
    p->active = false;
}

void app_prelude_text(const Prelude *p, const Sim *sim, char *out, size_t size)
{
    app_prelude_line(p, sim->tick, sim->set.ticks_per_year, out, size);
}

void app_prelude_line(const Prelude *p, uint64_t tick, int ticks_per_year,
                      char *out, size_t size)
{
    int year = years_whole(tick, ticks_per_year) + 1;
    snprintf(out, size, p->replay ? "replaying the world code: year %d of %d, "
                                    "any key to stop there"
                                  : "evolving ancestors: year %d of %d, "
                                    "any key to stop",
             year < p->years ? year : p->years, p->years);
}

int app_game_over_lines(const Sim *sim, char lines[][APP_OVER_COLS])
{
    const WorldRecords *r = &sim->records;
    int per_year = sim->set.ticks_per_year;
    char when[32], peak[32], age[32];
    panel_format_count(when, sizeof(when), years_whole(r->ended_at, per_year));
    panel_format_count(peak, sizeof(peak), r->peak_population);
    years_format(age, sizeof(age), r->oldest_age, per_year);
    int n = 0;
    snprintf(lines[n++], APP_OVER_COLS, "game over");
    if (r->peak_population == 0) {
        snprintf(lines[n++], APP_OVER_COLS, "nobody ever lived in this world");
    } else {
        snprintf(lines[n++], APP_OVER_COLS, "the last creature died in year %s",
                 when);
    }
    snprintf(lines[n++], APP_OVER_COLS, "seed 0x%" PRIx64, sim->seed);
    snprintf(lines[n++], APP_OVER_COLS, "most alive at once: %s", peak);
    if (r->peak_population == 0) {
        snprintf(lines[n++], APP_OVER_COLS, "oldest: nobody");
        snprintf(lines[n++], APP_OVER_COLS, "largest: nobody");
    } else {
        snprintf(lines[n++], APP_OVER_COLS, "oldest: #%u, %s",
                 (unsigned)r->oldest_id, age);
        snprintf(lines[n++], APP_OVER_COLS, "largest: #%u, size %.2f",
                 (unsigned)r->largest_id, (double)r->largest_size);
    }
    return n;
}

static bool resolve_save_path(AppSavePath *chosen, const char *path,
                              char *notice, size_t size)
{
    if (path == NULL) {
        return userdir_new_save_path(chosen->path, sizeof(chosen->path), notice,
                                     size);
    }
    if (strlen(path) >= sizeof(chosen->path)) {
        snprintf(notice, size, "cannot save: the path is too long");
        return false;
    }
    strcpy(chosen->path, path);
    return true;
}

bool app_save_now_resolved(const Sim *sim, const char *path, char *notice,
                           size_t size, AppSavePath *resolved)
{
    AppSavePath chosen;
    bool ok = resolve_save_path(&chosen, path, notice, size) &&
              save_write(sim, chosen.path, notice, size);
    if (resolved != NULL) {
        resolved->path[0] = '\0';
        if (ok) {
            strcpy(resolved->path, chosen.path);
        }
    }
    if (ok) {
        snprintf(notice, size, "saved to %s", chosen.path);
    }
    return ok;
}

bool app_save_path(const char *path, AppSavePath *chosen, char *notice, size_t size)
{
    return resolve_save_path(chosen, path, notice, size);
}

void app_save_now(const Sim *sim, const char *path, char *notice, size_t size)
{
    (void)app_save_now_resolved(sim, path, notice, size, NULL);
}

/* The file's own name, after its last separator: the top line has room for
 * that and the reason, where a whole path would push the reason off. */
static const char *file_name(const char *path)
{
    const char *name = path;
    for (const char *c = path; *c != '\0'; c++) {
        if (*c == '/'
#ifdef _WIN32
            || *c == '\\'
#endif
        ) {
            name = c + 1;
        }
    }
    return name;
}

static bool resolve_load_path(AppSavePath *chosen, const char *save_path,
                              char *notice, size_t size)
{
    if (save_path != NULL) {
        if (strlen(save_path) >= sizeof(chosen->path)) {
            snprintf(notice, size, "cannot load: the path is too long");
            return false;
        }
        strcpy(chosen->path, save_path);
        return true;
    }
    char folder[sizeof(chosen->path)];
    if (!userdir_saves_folder_here(folder, sizeof(folder))) {
        snprintf(notice, size, "cannot load: no saves folder (HOME or "
                               "APPDATA is not set)");
        return false;
    }
    if (!userdir_newest_save(chosen->path, sizeof(chosen->path),
#ifdef _WIN32
                             USERDIR_WINDOWS,
#else
                             USERDIR_UNIX,
#endif
                             folder)) {
        int problem = errno;
        if (problem == 0 || problem == ENOENT) {
            snprintf(notice, size, "no saves yet: press s in the world to save one");
        } else {
            snprintf(notice, size, "cannot find the latest save: %s",
                     strerror(problem));
        }
        return false;
    }
    return true;
}

bool app_continue_available(const char *save_path)
{
    AppSavePath chosen;
    struct stat info;
    return resolve_load_path(&chosen, save_path, NULL, 0) &&
           (save_path == NULL || stat(chosen.path, &info) == 0);
}

bool app_load_now_resolved(Sim *fresh, const char *save_path, char *notice,
                           size_t size, AppSavePath *resolved)
{
    AppSavePath chosen;
    bool found = resolve_load_path(&chosen, save_path, notice, size);
    if (resolved != NULL) {
        resolved->path[0] = '\0';
    }
    if (!found) {
        return false;
    }
    const char *path = chosen.path;
    /* An explicit --save file may not exist yet. A dated file that vanished
     * after resolution instead gets its read error, like an unreadable save. */
    struct stat info;
    if (save_path != NULL && stat(path, &info) != 0 && errno == ENOENT) {
        snprintf(notice, size, "no saves yet: press s in the world to save one");
        return false;
    }
    char err[sizeof(chosen.path) + 512];
    if (!save_read(fresh, path, err, sizeof(err))) {
        /* save_read prefixes the reason with "cannot load/open PATH: ". */
        size_t at = strlen("cannot load ") + strlen(path);
        const char *why = err;
        if (strlen(err) >= at + 2 && err[at] == ':' && err[at + 1] == ' ') {
            why = err + at + 2;
        }
        snprintf(notice, size, "cannot load %s: %s", file_name(path), why);
        return false;
    }
    if (resolved != NULL) {
        strcpy(resolved->path, path);
    }
    snprintf(notice, size, "loaded %s", file_name(path));
    return true;
}

bool app_load_now(Sim *fresh, const char *save_path, char *notice, size_t size)
{
    return app_load_now_resolved(fresh, save_path, notice, size, NULL);
}
