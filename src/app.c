#include "app.h"

#include <errno.h>    /* errno, ENOENT */
#include <inttypes.h> /* PRIx64 */
#include <stdio.h>    /* snprintf */
#include <string.h>   /* strncmp, strlen */

#include "files.h" /* files_exists */
#include "panel.h" /* panel_format_count */
#include "save.h"
#include "userdir.h" /* userdir_new_save_path, userdir_newest_save */
#include "years.h"
#include "lang.h"
#include "utf8.h"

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
        lang_write(err, errlen, COULD_NOT_START_OUT_OF_MEMORY_OR, settings->brain_name);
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
    year = year < p->years ? year : p->years;
    if (p->replay) {
        lang_write(out, size, REPLAYING_THE_WORLD_CODE_YEAR_N_OF, year, p->years);
    } else {
        lang_write(out, size, EVOLVING_ANCESTORS_YEAR_N_OF_N_ANY, year, p->years);
    }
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
    utf8_copy(lines[n++], APP_OVER_COLS, T(GAME_OVER));
    if (r->peak_population == 0) {
        utf8_copy(lines[n++], APP_OVER_COLS, T(NOBODY_EVER_LIVED_IN_THIS_WORLD));
    } else {
        lang_write(lines[n++], APP_OVER_COLS, THE_LAST_CREATURE_DIED_IN_YEAR_X, when);
    }
    lang_write(lines[n++], APP_OVER_COLS, SEED_0X_N, (unsigned long long)sim->seed);
    lang_write(lines[n++], APP_OVER_COLS, MOST_ALIVE_AT_ONCE_X, peak);
    if (r->peak_population == 0) {
        utf8_copy(lines[n++], APP_OVER_COLS, T(OLDEST_NOBODY));
        utf8_copy(lines[n++], APP_OVER_COLS, T(LARGEST_NOBODY));
    } else {
        lang_write(lines[n++], APP_OVER_COLS, OLDEST_N_X, (unsigned)r->oldest_id, age);
        lang_write(lines[n++], APP_OVER_COLS, LARGEST_N_SIZE_N, (unsigned)r->largest_id,
                   (double)r->largest_size);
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
        utf8_copy(notice, size, T(CANNOT_SAVE_THE_PATH_IS_TOO_LONG));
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
        lang_write(notice, size, SAVED_TO_X, chosen.path);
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
            utf8_copy(notice, size, T(CANNOT_LOAD_THE_PATH_IS_TOO_LONG));
            return false;
        }
        strcpy(chosen->path, save_path);
        return true;
    }
    char folder[sizeof(chosen->path)];
    if (!userdir_saves_folder_here(folder, sizeof(folder))) {
        utf8_copy(notice, size, T(CANNOT_LOAD_NO_SAVES_FOLDER_HOME_OR));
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
            utf8_copy(notice, size, T(NO_SAVES_YET_PRESS_S_IN_THE));
        } else {
            lang_write(notice, size, CANNOT_FIND_THE_LATEST_SAVE_X, strerror(problem));
        }
        return false;
    }
    return true;
}

bool app_continue_available(const char *save_path)
{
    AppSavePath chosen;
    return resolve_load_path(&chosen, save_path, NULL, 0) &&
           (save_path == NULL || files_exists(chosen.path));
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
    if (save_path != NULL && !files_exists(path) && errno == ENOENT) {
        utf8_copy(notice, size, T(NO_SAVES_YET_PRESS_S_IN_THE));
        return false;
    }
    char err[sizeof(chosen.path) + 512];
    if (!save_read(fresh, path, err, sizeof(err))) {
        /* save_read's error is "cannot load PATH: " and the reason, in every
         * language: the reason is what follows the path and ": ". */
        const char *why = err, *named = strstr(err, path);
        if (named != NULL && strncmp(named + strlen(path), ": ", 2) == 0) {
            why = named + strlen(path) + 2;
        }
        lang_write(notice, size, CANNOT_LOAD_X_X, file_name(path), why);
        return false;
    }
    if (resolved != NULL) {
        strcpy(resolved->path, path);
    }
    lang_write(notice, size, LOADED_X, file_name(path));
    return true;
}

bool app_load_now(Sim *fresh, const char *save_path, char *notice, size_t size)
{
    return app_load_now_resolved(fresh, save_path, notice, size, NULL);
}
