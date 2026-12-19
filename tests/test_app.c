#include "test.h"

#include <stdio.h>  /* remove */
#include <stdlib.h> /* setenv */
#include <string.h> /* strstr, strncmp, strlen */

#ifdef _WIN32
#include <direct.h> /* _getcwd, _rmdir */
#define getcwd _getcwd
#define remove_folder _rmdir
#else
#include <unistd.h> /* getcwd, rmdir */
#define remove_folder rmdir
#endif

#include "app.h"
#include "options.h"
#include "save.h"
#include "settings.h"
#include "sim.h"

/* A small world, built fresh: the prelude tests run whole years of it. */
static void small_world(Sim *s, const Settings *set)
{
    CHECK(sim_init(s, set, 5, 48, 32));
}

static void test_who_gets_a_prelude(void)
{
    Settings set = settings_default();
    set.ancestor_years = 30;
    Options o = {.ancestors = -1};
    CHECK(app_prelude_years(&o, &set, true) == 30);
    CHECK(app_prelude_years(&o, &set, false) == 0); /* --once, --frames */
    o.ancestors = 4;
    CHECK(app_prelude_years(&o, &set, true) == 4);
    CHECK(app_prelude_years(&o, &set, false) == 4);
    o.ancestors = 0;
    CHECK(app_prelude_years(&o, &set, true) == 0);
    o.ancestors = -1;
    o.load_path = "world.save"; /* a saved world has lived already */
    CHECK(app_prelude_years(&o, &set, true) == 0);
    o.ancestors = 7;
    CHECK(app_prelude_years(&o, &set, true) == 0);
}

static void test_prelude_is_the_same_world(void)
{
    /* Two years of prelude reach the same world as 1,200 plain steps. */
    Settings set = settings_default();
    static Sim a, b; /* static: too large for the stack */
    small_world(&a, &set);
    small_world(&b, &set);
    Prelude p;
    app_prelude_start(&p, &a, 2);
    CHECK(p.active);
    app_prelude_finish(&p, &a);
    CHECK(!p.active);
    for (int k = 0; k < 2 * set.ticks_per_year && !sim_is_over(&b); k++) {
        sim_step(&b);
    }
    CHECK(a.tick == b.tick);
    CHECK(sim_checksum(&a) == sim_checksum(&b));
    /* No years: no prelude, the world untouched. */
    app_prelude_start(&p, &b, 0);
    CHECK(!p.active);
    sim_free(&a);
    sim_free(&b);
}

/* A clock for the tests: each reading is 1 ms later than the last. */
static uint64_t fake_ms = 0;
static uint64_t fake_clock(void)
{
    return fake_ms++;
}

static void test_prelude_steps_within_its_budget(void)
{
    Settings set = settings_default();
    static Sim s;
    small_world(&s, &set);
    Prelude p;
    app_prelude_start(&p, &s, 1);
    /* Each tick reads the clock once after the start: a 5 ms budget runs 5. */
    CHECK(app_prelude_step(&p, &s, fake_clock, 5));
    CHECK(s.tick == 5);
    char text[128];
    app_prelude_text(&p, &s, text, sizeof(text));
    CHECK(strstr(text, "year 1 of 1") != NULL);
    /* A key ends it where it got to. */
    app_prelude_stop(&p);
    CHECK(!p.active);
    CHECK(!app_prelude_step(&p, &s, fake_clock, 5));
    CHECK(s.tick == 5);
    sim_free(&s);
}

/* Sets an environment variable for this program; Windows spells it its own
 * way. "" unsets it in effect: userdir treats empty as unset. */
static void set_env(const char *name, const char *value)
{
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

/* The s key with no --save: a new file in the player's saves folder, made if
 * missing, that loads back as the same world. The playtest kit starts the
 * game without --save, and its folder may be read-only (an install in /opt). */
static void test_save_key_without_a_path(void)
{
    char here[2048];
    CHECK(getcwd(here, sizeof(here)) != NULL);
    char data[2200];
    snprintf(data, sizeof(data), "%s/app-test-data", here);
#ifdef _WIN32
    set_env("APPDATA", data);
#else
    set_env("XDG_DATA_HOME", data);
#endif
    Settings set = settings_default();
    static Sim s, back;
    small_world(&s, &set);
    sim_step(&s);
    char notice[512] = "";
    AppSavePath saved;
    CHECK(app_save_now_resolved(&s, NULL, notice, sizeof(notice), &saved));
    const char *said = "saved to ";
    CHECK(strncmp(notice, said, strlen(said)) == 0);
    const char *path = saved.path;
    CHECK(strcmp(path, notice + strlen(said)) == 0);
    CHECK(strncmp(path, data, strlen(data)) == 0);
    CHECK(strstr(path, "veredas") != NULL && strstr(path, "saves") != NULL);
    CHECK(strstr(path, "world-") != NULL);
    char err[256];
    CHECK(save_read(&back, path, err, sizeof(err)));
    CHECK(sim_checksum(&back) == sim_checksum(&s));
    sim_free(&back);
    remove(path);
#ifdef _WIN32
    remove_folder("app-test-data\\veredas\\saves");
    remove_folder("app-test-data\\veredas");
#else
    remove_folder("app-test-data/veredas/saves");
    remove_folder("app-test-data/veredas");
#endif
    remove_folder("app-test-data");

    /* A folder that cannot be made: the reason is on the screen, and the
     * world goes on. A plain file stands where the folder should be. */
    FILE *f = fopen("app-test-file", "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fclose(f);
        snprintf(data, sizeof(data), "%s/app-test-file", here);
#ifdef _WIN32
        set_env("APPDATA", data);
#else
        set_env("XDG_DATA_HOME", data);
#endif
        CHECK(!app_save_now_resolved(&s, NULL, notice, sizeof(notice), &saved));
        CHECK(saved.path[0] == '\0');
        CHECK(strncmp(notice, "cannot make the saves folder", 28) == 0);
        remove("app-test-file");
    }
    sim_free(&s);
}

/* Points the saves folder at name in the working folder. */
static void saves_in(const char *name)
{
    char here[2048];
    CHECK(getcwd(here, sizeof(here)) != NULL);
    char data[2200];
    snprintf(data, sizeof(data), "%s/%s", here, name);
#ifdef _WIN32
    set_env("APPDATA", data);
#else
    set_env("XDG_DATA_HOME", data);
#endif
}

static bool starts_with(const char *text, const char *start)
{
    if (strncmp(text, start, strlen(start)) != 0) {
        printf("got '%s', expected it to start with '%s'\n", text, start);
        return false;
    }
    return true;
}

/* The load key: nothing saved yet, then the newest save back as the same
 * world, then the --save file, a file that is not a save and a save from
 * another version, each with its line for the screen. */
static void test_load_key(void)
{
    saves_in("app-load-data");
    static Sim s, back;
    char notice[512] = "";
    CHECK(!app_continue_available(NULL));
    CHECK(!app_load_now(&back, NULL, notice, sizeof(notice)));
    CHECK(starts_with(notice, "no saves yet"));

    Settings set = settings_default();
    small_world(&s, &set);
    sim_step(&s);
    AppSavePath saved, loaded;
    CHECK(app_save_now_resolved(&s, NULL, notice, sizeof(notice), &saved));
    CHECK(app_continue_available(NULL));
    CHECK(app_load_now_resolved(&back, NULL, notice, sizeof(notice), &loaded));
    CHECK(strcmp(saved.path, loaded.path) == 0);
    CHECK(starts_with(notice, "loaded world-"));
    CHECK(sim_checksum(&back) == sim_checksum(&s));
    CHECK(back.tick == s.tick);
    sim_free(&back);
    /* A newer filename is authoritative, including when it becomes invalid.
     * A second timestamped save still reports the file it actually wrote. */
#ifdef _WIN32
    const char *newest = "app-load-data\\veredas\\saves\\world-9999-12-31-235959.save";
#else
    const char *newest = "app-load-data/veredas/saves/world-9999-12-31-235959.save";
#endif
    sim_step(&s);
    uint64_t newest_checksum = sim_checksum(&s);
    CHECK(save_write(&s, newest, notice, sizeof(notice)));
    sim_step(&s);
    AppSavePath other;
    CHECK(app_save_now_resolved(&s, NULL, notice, sizeof(notice), &other));
    CHECK(app_load_now_resolved(&back, NULL, notice, sizeof(notice), &loaded));
    CHECK(sim_checksum(&back) == newest_checksum);
    CHECK(strcmp(other.path, loaded.path) != 0);
    CHECK(strstr(loaded.path, "world-9999-12-31-235959.save") != NULL);
    sim_free(&back);

    FILE *bad = fopen(newest, "wb");
    CHECK(bad != NULL);
    if (bad != NULL) {
        fputs("invalid", bad);
        fclose(bad);
    }
    CHECK(!app_load_now_resolved(&back, NULL, notice, sizeof(notice), &loaded));
    CHECK(loaded.path[0] == '\0');
    CHECK(starts_with(notice, "cannot load world-9999-12-31-235959.save: "));
    remove(newest);
    remove(saved.path);
    if (strcmp(saved.path, other.path) != 0) {
        remove(other.path);
    }
#ifdef _WIN32
    remove_folder("app-load-data\\veredas\\saves");
    remove_folder("app-load-data\\veredas");
#else
    remove_folder("app-load-data/veredas/saves");
    remove_folder("app-load-data/veredas");
#endif
    remove_folder("app-load-data");

    /* --save given: its file, and before its first save, nothing yet. */
    const char *explicit_path = "app load given.save";
    CHECK(!app_continue_available(explicit_path));
    CHECK(!app_load_now(&back, explicit_path, notice, sizeof(notice)));
    CHECK(starts_with(notice, "no saves yet"));
    CHECK(app_save_now_resolved(&s, explicit_path, notice, sizeof(notice), &saved));
    CHECK(strcmp(explicit_path, saved.path) == 0);
    CHECK(app_continue_available(explicit_path));
    CHECK(app_load_now_resolved(&back, explicit_path, notice, sizeof(notice),
                                &loaded));
    CHECK(strcmp(explicit_path, loaded.path) == 0);
    CHECK(starts_with(notice, "loaded app load given.save"));
    CHECK(sim_checksum(&back) == sim_checksum(&s));
    sim_free(&back);
    Options startup = {.load_path = explicit_path, .save_path = "unused.save"};
    CHECK(app_open_world(&back, &startup, &set, 1, 48, 32, notice, sizeof(notice)));
    CHECK(sim_checksum(&back) == sim_checksum(&s));
    sim_free(&back);
    remove(explicit_path);
    CHECK(!app_open_world(&back, &startup, &set, 1, 48, 32, notice, sizeof(notice)));
    CHECK(starts_with(notice, "cannot open app load given.save: "));

    /* Not a save: the file's name and why, without the whole path. */
    FILE *f = fopen("app-load-junk.save", "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fputs("not a world at all", f);
        fclose(f);
    }
    CHECK(!app_load_now(&back, "app-load-junk.save", notice, sizeof(notice)));
    CHECK(starts_with(notice, "cannot load app-load-junk.save: this is not"));
    remove("app-load-junk.save");

    /* A save from another version: the right mark, then version 1. */
    f = fopen("app-load-old.save", "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        const unsigned char head[] = {'V', 'E', 'R', 'E', 'D', 'A', 'S', 'V',
                                      1, 0, 0, 0};
        fwrite(head, 1, sizeof(head), f);
        fclose(f);
    }
    CHECK(!app_load_now(&back, "app-load-old.save", notice, sizeof(notice)));
    CHECK(starts_with(notice, "cannot load app-load-old.save: the file is save "
                              "version 1"));
    remove("app-load-old.save");
    sim_free(&s);
}

/* The s key's choice of file on its own, for the window's writer of the
 * world and its viewing details: an explicit path as given (spaces and all),
 * an overlong one refused, and no path a dated name in the saves folder,
 * with nothing written yet. */
static void test_save_path_alone(void)
{
    AppSavePath chosen;
    char notice[256] = "";
    CHECK(app_save_path("a folder/my world.save", &chosen, notice, sizeof(notice)));
    CHECK(strcmp(chosen.path, "a folder/my world.save") == 0);
    static char overlong[sizeof(chosen.path) + 8];
    memset(overlong, 'x', sizeof(overlong) - 1);
    overlong[sizeof(overlong) - 1] = '\0';
    CHECK(!app_save_path(overlong, &chosen, notice, sizeof(notice)));
    CHECK(starts_with(notice, "cannot save: the path is too long"));
    saves_in("app-path-data");
    CHECK(app_save_path(NULL, &chosen, notice, sizeof(notice)));
    CHECK(strstr(chosen.path, "world-") != NULL && strstr(chosen.path, ".save") != NULL);
    FILE *f = fopen(chosen.path, "rb");
    CHECK(f == NULL); /* named, not written */
    if (f != NULL) {
        fclose(f);
    }
#ifdef _WIN32
    remove_folder("app-path-data\\veredas\\saves");
    remove_folder("app-path-data\\veredas");
#else
    remove_folder("app-path-data/veredas/saves");
    remove_folder("app-path-data/veredas");
#endif
    remove_folder("app-path-data");
}

int main(void)
{
    test_who_gets_a_prelude();
    test_prelude_is_the_same_world();
    test_prelude_steps_within_its_budget();
    test_save_key_without_a_path();
    test_load_key();
    test_save_path_alone();
    TEST_SUMMARY();
}
