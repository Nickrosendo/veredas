#include "test.h"

#include <errno.h>
#include <stdio.h>  /* fopen, remove */
#include <string.h> /* strcmp, strncmp, strstr */

#ifdef _WIN32
#include <direct.h> /* _rmdir */
#include <stdlib.h> /* _wputenv_s */
#include <wchar.h>  /* _wfopen, _wrmdir */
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

/* A file of the program's own, beside the saves folder. */
static void test_data_file(void)
{
    char out[256];
    CHECK(userdir_data_file(out, sizeof(out), USERDIR_UNIX, "/x/data", "/home/ana",
                            NULL, "sound.txt"));
    CHECK(text_is(out, "/x/data/veredas/sound.txt"));
    CHECK(userdir_data_file(out, sizeof(out), USERDIR_UNIX, NULL, "/home/ana", NULL,
                            "sound.txt"));
    CHECK(text_is(out, "/home/ana/.local/share/veredas/sound.txt"));
    CHECK(userdir_data_file(out, sizeof(out), USERDIR_WINDOWS, NULL, NULL, "C:\\r",
                            "sound.txt"));
    CHECK(text_is(out, "C:\\r\\veredas\\sound.txt"));
    CHECK(!userdir_data_file(out, sizeof(out), USERDIR_UNIX, NULL, NULL, NULL,
                             "sound.txt"));
    CHECK(text_is(out, ""));
    CHECK(!userdir_data_file(out, 30, USERDIR_UNIX, NULL, "/home/ana", NULL,
                             "sound.txt"));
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

/* Writes an empty file, for the folder listings below. */
static void touch(const char *path)
{
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fclose(f);
    }
}

/* The newest save is the world-*.save whose name sorts last; other files
 * are passed over, and a missing or empty folder has none. */
static void test_newest_save(void)
{
    char out[256];
    CHECK(!userdir_newest_save(out, sizeof(out), USERDIR_UNIX,
                               "userdir-test-none"));
    char err[256];
    CHECK(userdir_make_folder("userdir-test-list", err, sizeof(err)));
    CHECK(!userdir_newest_save(out, sizeof(out), USERDIR_UNIX,
                               "userdir-test-list"));
    CHECK(errno == 0);
    const char *files[] = {
        "userdir-test-list/world-2026-01-01-000000.save",
        "userdir-test-list/world-2026-12-14-090000.save",
        "userdir-test-list/world-2026-03-01-120000.save",
        "userdir-test-list/zz-notes.save", /* not ours: no world- */
        "userdir-test-list/world-2027-01-01-000000.txt", /* not a save */
    };
    int count = (int)(sizeof(files) / sizeof(files[0]));
    for (int i = 0; i < count; i++) {
        touch(files[i]);
    }
    CHECK(userdir_newest_save(out, sizeof(out), USERDIR_UNIX,
                              "userdir-test-list"));
    CHECK(text_is(out, "userdir-test-list/world-2026-12-14-090000.save"));
    /* Too small for the path: refused, never cut. */
    CHECK(!userdir_newest_save(out, 20, USERDIR_UNIX, "userdir-test-list"));
    CHECK(errno == ENAMETOOLONG);
    for (int i = 0; i < count; i++) {
        remove(files[i]);
    }
    remove_folder("userdir-test-list");
}

/* A Windows user name with letters the machine's code page lacks (Cyrillic on
 * an English Windows): the folder comes out of the environment whole, as
 * UTF-8, and is made under its true name. The \x and \u spell out the same
 * four letters, Ivan in Russian, so this file stays plain ASCII. */
static void test_windows_user_name(void)
{
#ifdef _WIN32
    char out[256];
    char err[256] = "";
    CHECK(_wputenv_s(L"APPDATA", L"userdir-\u0418\u0432\u0430\u043d") == 0);
    CHECK(userdir_saves_folder_here(out, sizeof(out)));
    CHECK(text_is(out, "userdir-\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd\\veredas\\saves"));
    CHECK(userdir_make_folder(out, err, sizeof(err)));
    CHECK(text_is(err, ""));
    char volumes[256];
    CHECK(userdir_data_file_here(volumes, sizeof(volumes), "sound.txt", true));
    CHECK(text_is(volumes, "userdir-\xd0\x98\xd0\xb2\xd0\xb0\xd0\xbd\\veredas\\sound.txt"));
    /* Looked for with Windows' own wide calls, which cannot mistake it. */
    const wchar_t *file = L"userdir-\u0418\u0432\u0430\u043d\\veredas\\saves\\"
                          L"world-2026-12-24-090000.save";
    FILE *f = _wfopen(file, L"wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fclose(f);
    }
    char newest[256];
    CHECK(userdir_newest_save(newest, sizeof(newest), USERDIR_WINDOWS, out));
    CHECK(strstr(newest, "world-2026-12-24-090000.save") != NULL);
    _wremove(file);
    _wrmdir(L"userdir-\u0418\u0432\u0430\u043d\\veredas\\saves");
    _wrmdir(L"userdir-\u0418\u0432\u0430\u043d\\veredas");
    _wrmdir(L"userdir-\u0418\u0432\u0430\u043d");
#endif
}

int main(void)
{
    test_unix_folder();
    test_windows_folder();
    test_data_file();
    test_too_long();
    test_save_name();
    test_make_folder();
    test_make_folder_fails();
    test_newest_save();
    test_windows_user_name();
    TEST_SUMMARY();
}
