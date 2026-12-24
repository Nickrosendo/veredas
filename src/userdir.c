#include "userdir.h"

#include <dirent.h> /* opendir, readdir: POSIX, and MinGW has it too */
#include <errno.h>
#include <stdio.h>  /* snprintf */
#include <stdlib.h> /* getenv */
#include <string.h> /* strlen, strerror, memcpy, strcmp, strncmp */

#ifdef _WIN32
#include <direct.h> /* _mkdir: Windows' mkdir takes no permissions */
#else
#include <sys/stat.h> /* mkdir, mode bits */
#endif

/* An environment value that names something: unset and empty both do not. */
static bool given(const char *value)
{
    return value != NULL && value[0] != '\0';
}

/* The program's own system, for the parts that read the real machine. */
static UserdirSystem this_system(void)
{
#ifdef _WIN32
    return USERDIR_WINDOWS;
#else
    return USERDIR_UNIX;
#endif
}

/* snprintf into out, false when it was cut (or failed): snprintf returns the
 * length it wanted, so a result at or above size means the end is missing. A
 * cut path names another folder, so it must never be used. */
static bool fits(int wanted, size_t size)
{
    return wanted >= 0 && (size_t)wanted < size;
}

bool userdir_data_file(char *out, size_t size, UserdirSystem system,
                       const char *xdg_data_home, const char *home,
                       const char *appdata, const char *name)
{
    int wanted = -1;
    if (system == USERDIR_WINDOWS) {
        if (given(appdata)) {
            wanted = snprintf(out, size, "%s\\veredas\\%s", appdata, name);
        }
    } else if (given(xdg_data_home) && xdg_data_home[0] == '/') {
        /* The XDG rules say a relative XDG_DATA_HOME is to be ignored: it
         * would follow wherever the game happened to be started from. */
        wanted = snprintf(out, size, "%s/veredas/%s", xdg_data_home, name);
    } else if (given(home)) {
        wanted = snprintf(out, size, "%s/.local/share/veredas/%s", home, name);
    }
    if (!fits(wanted, size)) {
        if (size > 0) {
            out[0] = '\0';
        }
        return false;
    }
    return true;
}

bool userdir_saves_folder(char *out, size_t size, UserdirSystem system,
                          const char *xdg_data_home, const char *home,
                          const char *appdata)
{
    return userdir_data_file(out, size, system, xdg_data_home, home, appdata, "saves");
}

bool userdir_save_name(char *out, size_t size, UserdirSystem system,
                       const char *folder, const struct tm *when)
{
    char stamp[32];
    /* strftime returns 0 when the text did not fit: never here, as the
     * fields have fixed widths, but a 0 would leave stamp undefined. */
    if (strftime(stamp, sizeof(stamp), "%Y-%m-%d-%H%M%S", when) == 0) {
        return false;
    }
    char sep = system == USERDIR_WINDOWS ? '\\' : '/';
    return fits(snprintf(out, size, "%s%cworld-%s.save", folder, sep, stamp),
                size);
}

/* One mkdir. A folder that is already there is not a failure. */
static bool make_one(const char *path)
{
#ifdef _WIN32
    int result = _mkdir(path);
#else
    /* 0755 is asked for, and the user's umask may take more away. */
    int result = mkdir(path, 0755);
#endif
    return result == 0 || errno == EEXIST;
}

static bool is_separator(char c)
{
#ifdef _WIN32
    return c == '/' || c == '\\'; /* Windows takes both */
#else
    return c == '/';
#endif
}

bool userdir_make_folder(const char *folder, char *err, size_t errlen)
{
    char path[4096];
    size_t len = strlen(folder);
    if (len == 0 || len >= sizeof(path)) {
        snprintf(err, errlen, "cannot make the saves folder: bad path");
        return false;
    }
    /* A copy, since the walk below cuts it short in place: folder itself is
     * const, and may be text the program must not change. */
    memcpy(path, folder, len + 1);
    /* Each separator ends a folder above the last: cut the text there (a
     * '\0' ends a C string), make that folder, put the separator back. The
     * first character is skipped, so "/" itself is never made; a separator
     * straight after "C:" ends a drive, which is never made either. */
    for (size_t i = 1; i < len; i++) {
        if (!is_separator(path[i]) || path[i - 1] == ':') {
            continue;
        }
        char kept = path[i];
        path[i] = '\0';
        bool ok = make_one(path);
        int why = errno;
        path[i] = kept;
        if (!ok) {
            snprintf(err, errlen, "cannot make the saves folder %s: %s", folder,
                     strerror(why));
            return false;
        }
    }
    if (!make_one(path)) {
        snprintf(err, errlen, "cannot make the saves folder %s: %s", folder,
                 strerror(errno));
        return false;
    }
    return true;
}

/* Whether name is one of ours: world-, then anything, then .save. */
static bool is_save_name(const char *name)
{
    const char *start = "world-", *end = ".save";
    size_t len = strlen(name), s = strlen(start), e = strlen(end);
    return len > s + e && strncmp(name, start, s) == 0 &&
           strcmp(name + len - e, end) == 0;
}

bool userdir_newest_save(char *out, size_t size, UserdirSystem system,
                         const char *folder)
{
    DIR *dir = opendir(folder);
    if (dir == NULL) {
        return false;
    }
    char best[256] = "";
    /* readdir hands back each entry in turn, in no promised order, and NULL
     * at the end. The struct it points at is reused by the next call, so the
     * name is copied out before reading on. */
    errno = 0;
    for (struct dirent *e = readdir(dir); e != NULL; e = readdir(dir)) {
        size_t len = strlen(e->d_name);
        if (is_save_name(e->d_name) && len < sizeof(best) &&
            strcmp(e->d_name, best) > 0) {
            /* memcpy with the length just checked, '\0' included. snprintf
             * here made Windows' compiler warn: its d_name holds up to 260
             * bytes, more than best, and it cannot see the check above. */
            memcpy(best, e->d_name, len + 1);
        }
    }
    int problem = errno;
    closedir(dir);
    if (problem != 0 || best[0] == '\0') {
        errno = problem;
        return false;
    }
    char sep = system == USERDIR_WINDOWS ? '\\' : '/';
    if (!fits(snprintf(out, size, "%s%c%s", folder, sep, best), size)) {
        errno = ENAMETOOLONG;
        return false;
    }
    return true;
}

bool userdir_saves_folder_here(char *out, size_t size)
{
    return userdir_saves_folder(out, size, this_system(), getenv("XDG_DATA_HOME"),
                                getenv("HOME"), getenv("APPDATA"));
}

bool userdir_data_file_here(char *out, size_t size, const char *name, bool make_folder)
{
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    const char *appdata = getenv("APPDATA");
    if (!userdir_data_file(out, size, this_system(), xdg, home, appdata, name)) {
        return false;
    }
    if (!make_folder) {
        return true;
    }
    char folder[4096], why[512];
    /* A file with no name is its folder; mkdir takes the separator left. */
    return userdir_data_file(folder, sizeof(folder), this_system(), xdg, home, appdata, "") &&
           userdir_make_folder(folder, why, sizeof(why));
}

bool userdir_new_save_path(char *out, size_t size, char *err, size_t errlen)
{
    char folder[4096];
    UserdirSystem system = this_system();
    if (!userdir_saves_folder_here(folder, sizeof(folder))) {
        snprintf(err, errlen,
                 system == USERDIR_WINDOWS
                     ? "cannot save: APPDATA is not set; start with --save PATH"
                     : "cannot save: HOME is not set; start with --save PATH");
        return false;
    }
    if (!userdir_make_folder(folder, err, errlen)) {
        return false;
    }
    /* localtime hands back a pointer to one struct shared by every caller,
     * so it is copied at once; only the main thread asks for it. */
    time_t now = time(NULL);
    const struct tm *shared = localtime(&now);
    if (shared == NULL) {
        snprintf(err, errlen, "cannot save: the clock gave no local time");
        return false;
    }
    struct tm when = *shared;
    if (!userdir_save_name(out, size, system, folder, &when)) {
        snprintf(err, errlen, "cannot save: the saves folder's path is too long");
        return false;
    }
    return true;
}
