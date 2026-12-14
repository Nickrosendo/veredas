#include "test.h"

#include <stdio.h>  /* fopen, remove */
#include <string.h> /* strcmp, strncmp, strstr */

#ifdef _WIN32
#include <direct.h> /* _rmdir */
#define remove_folder _rmdir
#else
#include <unistd.h> /* rmdir */
#define remove_folder rmdir
#endif

#include "userdir.h"

static bool text_is(const char *got, const char *expected)
{
    if (strcmp(got, expected) != 0) {
        printf("got '%s', expected '%s'\n", got, expected);
        return false;
    }
    return true;
}

/* Linux and the like: XDG_DATA_HOME first, then the home folder. */
static void test_unix_folder(void)
{
    char out[256];
    CHECK(userdir_saves_folder(out, sizeof(out), USERDIR_UNIX, "/x/data",
                               "/home/ana", NULL));
    CHECK(text_is(out, "/x/data/veredas/saves"));
    /* Unset or empty: the XDG default under the home folder, beside the
     * installed launcher's playlogs. */
    CHECK(userdir_saves_folder(out, sizeof(out), USERDIR_UNIX, NULL,
                               "/home/ana", NULL));
    CHECK(text_is(out, "/home/ana/.local/share/veredas/saves"));
    CHECK(userdir_saves_folder(out, sizeof(out), USERDIR_UNIX, "",
                               "/home/ana", NULL));
    CHECK(text_is(out, "/home/ana/.local/share/veredas/saves"));
    /* A relative XDG_DATA_HOME is ignored, as the XDG rules say. */
    CHECK(userdir_saves_folder(out, sizeof(out), USERDIR_UNIX, "data",
                               "/home/ana", NULL));
    CHECK(text_is(out, "/home/ana/.local/share/veredas/saves"));
    /* APPDATA means nothing here. */
    CHECK(userdir_saves_folder(out, sizeof(out), USERDIR_UNIX, NULL,
                               "/home/ana", "C:\\nope"));
    CHECK(text_is(out, "/home/ana/.local/share/veredas/saves"));
    /* No home at all: nowhere, and out is left empty. */
    CHECK(!userdir_saves_folder(out, sizeof(out), USERDIR_UNIX, NULL, NULL,
                                NULL));
    CHECK(text_is(out, ""));
}

/* Windows: %APPDATA%\veredas\saves, and nothing without APPDATA. */
static void test_windows_folder(void)
{
    char out[256];
    const char *roaming = "C:\\Users\\ana\\AppData\\Roaming";
    CHECK(userdir_saves_folder(out, sizeof(out), USERDIR_WINDOWS, "/x/data",
                               "/home/ana", roaming));
    CHECK(text_is(out, "C:\\Users\\ana\\AppData\\Roaming\\veredas\\saves"));
    CHECK(!userdir_saves_folder(out, sizeof(out), USERDIR_WINDOWS, "/x/data",
                                "/home/ana", NULL));
    CHECK(text_is(out, ""));
}

/* A folder that does not fit is refused, never cut into another folder. */
static void test_too_long(void)
{
    char out[20];
    CHECK(!userdir_saves_folder(out, sizeof(out), USERDIR_UNIX, NULL,
                                "/home/someone-long", NULL));
    CHECK(text_is(out, ""));
    struct tm when = {.tm_year = 126, .tm_mon = 11, .tm_mday = 14};
    CHECK(!userdir_save_name(out, sizeof(out), USERDIR_UNIX, "/saves", &when));
}

/* The file is named by the moment, with the system's separator. */
static void test_save_name(void)
{
    /* struct tm counts years from 1900 and months from 0. */
    struct tm when = {.tm_year = 126, .tm_mon = 11, .tm_mday = 14,
                      .tm_hour = 9, .tm_min = 5, .tm_sec = 7};
    char out[256];
    CHECK(userdir_save_name(out, sizeof(out), USERDIR_UNIX, "/s", &when));
    CHECK(text_is(out, "/s/world-2026-12-14-090507.save"));
    CHECK(userdir_save_name(out, sizeof(out), USERDIR_WINDOWS, "C:\\s", &when));
    CHECK(text_is(out, "C:\\s\\world-2026-12-14-090507.save"));
}

/* Missing folders are made all the way down, and a second time is fine. */
static void test_make_folder(void)
{
    const char *deep = "userdir-test-tmp/a/b";
    char err[256] = "";
    CHECK(userdir_make_folder(deep, err, sizeof(err)));
    CHECK(text_is(err, ""));
    CHECK(userdir_make_folder(deep, err, sizeof(err)));
    FILE *f = fopen("userdir-test-tmp/a/b/probe", "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fclose(f);
        remove("userdir-test-tmp/a/b/probe");
    }
    remove_folder("userdir-test-tmp/a/b");
    remove_folder("userdir-test-tmp/a");
    remove_folder("userdir-test-tmp");
}

/* A folder that cannot be made says why, for the screen. */
static void test_make_folder_fails(void)
{
    /* A plain file where a folder should be: mkdir under it fails on every
     * system, root included, unlike a folder without write permission. */
    FILE *f = fopen("userdir-test-file", "wb");
    CHECK(f != NULL);
    if (f == NULL) {
        return;
    }
    fclose(f);
    char err[256] = "";
    CHECK(!userdir_make_folder("userdir-test-file/saves", err, sizeof(err)));
    CHECK(strncmp(err, "cannot make the saves folder", 28) == 0);
    remove("userdir-test-file");
}

int main(void)
{
    test_unix_folder();
    test_windows_folder();
    test_too_long();
    test_save_name();
    test_make_folder();
    test_make_folder_fails();
    TEST_SUMMARY();
}
