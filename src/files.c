#include "files.h"

#include <errno.h>
#include <fcntl.h>    /* open's O_ flags: O_EXCL, the exclusive create */
#include <stdlib.h>   /* getenv, malloc, free */
#include <string.h>   /* strlen, memcpy */
#include <sys/stat.h> /* lstat, mkdir, mode bits */

#ifdef _WIN32

/* Asks the huge windows.h for its core only. Must come before the include:
 * it changes what the header says. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>   /* _wmkdir */
#include <dirent.h>   /* _wopendir: MinGW's own */
#include <io.h>       /* _wopen, _close */
#include <shellapi.h> /* CommandLineToArgvW */
#include <wchar.h>    /* _wfopen, _wremove, _wgetenv */

enum { PATH_UNITS = 4096 };

/* UTF-8 into wide text. wchar_t is 16 bits on Windows, one "unit"; a
 * character needs one or two. False, with errno, when text is not UTF-8 or
 * does not fit. The -1 says text ends at its '\0', which is converted too. */
static bool widen(const char *text, wchar_t *out, int units)
{
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, out, units) > 0) {
        return true;
    }
    errno = GetLastError() == ERROR_INSUFFICIENT_BUFFER ? ENAMETOOLONG : EINVAL;
    return false;
}

/* Wide text into UTF-8; false when it does not fit. */
static bool narrow(const wchar_t *text, char *out, size_t size)
{
    return WideCharToMultiByte(CP_UTF8, 0, text, -1, out, (int)size, NULL, NULL) > 0;
}

FILE *files_open(const char *path, const char *mode)
{
    wchar_t wide[PATH_UNITS], wide_mode[8];
    if (!widen(path, wide, PATH_UNITS) || !widen(mode, wide_mode, 8)) {
        return NULL;
    }
    return _wfopen(wide, wide_mode);
}

FILE *files_create_new(const char *path)
{
    /* C11's fopen mode "wbx" says the same, but the Windows C library MSYS2's
     * MINGW64 links against (msvcrt) does not know the x, and there every
     * companion write failed (the Windows CI, 2026-12-19). So the file is made
     * with open and O_EXCL, and then wrapped in a FILE. */
    wchar_t wide[PATH_UNITS];
    if (!widen(path, wide, PATH_UNITS)) {
        return NULL;
    }
    int fd = _wopen(wide, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
    if (fd < 0) {
        return NULL;
    }
    /* From here the FILE owns the descriptor: fclose closes both. */
    FILE *f = _fdopen(fd, "wb");
    if (f == NULL) {
        _close(fd);
    }
    return f;
}

bool files_remove(const char *path)
{
    wchar_t wide[PATH_UNITS];
    return widen(path, wide, PATH_UNITS) && _wremove(wide) == 0;
}

bool files_replace(const char *from, const char *to)
{
    /* Standard C leaves open what rename does when the new name is taken:
     * Linux replaces the old file, and Windows refuses. So Windows gets its
     * own call. */
    wchar_t wide_from[PATH_UNITS], wide_to[PATH_UNITS];
    if (!widen(from, wide_from, PATH_UNITS) || !widen(to, wide_to, PATH_UNITS)) {
        return false;
    }
    if (MoveFileExW(wide_from, wide_to, MOVEFILE_REPLACE_EXISTING)) {
        return true;
    }
    /* Windows calls report through GetLastError, and leave errno alone.
     * Callers print errno, so it needs a meaningful value. */
    errno = EACCES;
    return false;
}

bool files_make_folder(const char *path)
{
    wchar_t wide[PATH_UNITS];
    /* Windows' mkdir takes no permissions. */
    return widen(path, wide, PATH_UNITS) && _wmkdir(wide) == 0;
}

FilesKind files_kind(const char *path)
{
    wchar_t wide[PATH_UNITS];
    if (!widen(path, wide, PATH_UNITS)) {
        return errno == ENAMETOOLONG ? FILES_OTHER : FILES_UNKNOWN;
    }
    DWORD attributes = GetFileAttributesW(wide);
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        DWORD other = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT |
                      FILE_ATTRIBUTE_DEVICE;
        return (attributes & other) == 0 ? FILES_FILE : FILES_OTHER;
    }
    DWORD problem = GetLastError();
    if (problem == ERROR_FILE_NOT_FOUND || problem == ERROR_PATH_NOT_FOUND) {
        return FILES_MISSING;
    }
    return problem == ERROR_FILENAME_EXCED_RANGE ? FILES_OTHER : FILES_UNKNOWN;
}

bool files_exists(const char *path)
{
    wchar_t wide[PATH_UNITS];
    struct _stat64 info;
    return widen(path, wide, PATH_UNITS) && _wstat64(wide, &info) == 0;
}

bool files_list(const char *folder, void (*visit)(const char *name, void *arg), void *arg)
{
    wchar_t wide[PATH_UNITS];
    if (!widen(folder, wide, PATH_UNITS)) {
        return false;
    }
    _WDIR *dir = _wopendir(wide);
    if (dir == NULL) {
        return false;
    }
    errno = 0;
    for (struct _wdirent *e = _wreaddir(dir); e != NULL; e = _wreaddir(dir)) {
        char name[1024]; /* 260 units are at most 780 bytes */
        if (narrow(e->d_name, name, sizeof(name))) {
            visit(name, arg);
        }
        errno = 0;
    }
    int problem = errno;
    _wclosedir(dir);
    errno = problem;
    return problem == 0;
}

const char *files_env(const char *name, char *out, size_t size)
{
    wchar_t wide[256];
    const wchar_t *value = widen(name, wide, 256) ? _wgetenv(wide) : NULL;
    return value != NULL && narrow(value, out, size) ? out : NULL;
}

void files_args(int *argc, char ***argv)
{
    int count = 0;
    /* The command line as typed, split by Windows' own rules. */
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (wide == NULL) {
        return; /* the plain ones are better than none */
    }
    /* One more than count: argv ends with a NULL, in C's own rules. */
    char **texts = calloc((size_t)count + 1, sizeof(texts[0]));
    bool ok = texts != NULL;
    for (int i = 0; ok && i < count; i++) {
        /* Asked with no room, the call only says how many bytes it wants. */
        int bytes = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, NULL, 0, NULL, NULL);
        texts[i] = bytes > 0 ? malloc((size_t)bytes) : NULL;
        ok = texts[i] != NULL && narrow(wide[i], texts[i], (size_t)bytes);
    }
    LocalFree(wide);
    if (ok) {
        *argc = count;
        *argv = texts;
        return;
    }
    for (int i = 0; texts != NULL && i < count; i++) {
        free(texts[i]);
    }
    free(texts);
}

#else

#include <dirent.h> /* opendir, readdir */
#include <unistd.h> /* close */

FILE *files_open(const char *path, const char *mode)
{
    return fopen(path, mode);
}

FILE *files_create_new(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) {
        return NULL;
    }
    /* From here the FILE owns the descriptor: fclose closes both. */
    FILE *f = fdopen(fd, "wb");
    if (f == NULL) {
        close(fd);
    }
    return f;
}

bool files_remove(const char *path)
{
    return remove(path) == 0;
}

bool files_replace(const char *from, const char *to)
{
    return rename(from, to) == 0;
}

bool files_make_folder(const char *path)
{
    /* 0755 is asked for, and the user's umask may take more away. */
    return mkdir(path, 0755) == 0;
}

FilesKind files_kind(const char *path)
{
    struct stat info;
    if (lstat(path, &info) == 0) {
        return S_ISREG(info.st_mode) ? FILES_FILE : FILES_OTHER;
    }
    if (errno == ENOENT) {
        return FILES_MISSING;
    }
    return errno == ENAMETOOLONG ? FILES_OTHER : FILES_UNKNOWN;
}

bool files_exists(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0;
}

bool files_list(const char *folder, void (*visit)(const char *name, void *arg), void *arg)
{
    DIR *dir = opendir(folder);
    if (dir == NULL) {
        return false;
    }
    /* readdir hands back each entry in turn, and NULL both at the end and on
     * a failure: only errno tells them apart, so it is cleared before each. */
    errno = 0;
    for (struct dirent *e = readdir(dir); e != NULL; e = readdir(dir)) {
        visit(e->d_name, arg);
        errno = 0;
    }
    int problem = errno;
    closedir(dir);
    errno = problem;
    return problem == 0;
}

const char *files_env(const char *name, char *out, size_t size)
{
    const char *value = getenv(name);
    size_t len = value != NULL ? strlen(value) : size;
    if (len >= size) {
        return NULL;
    }
    memcpy(out, value, len + 1);
    return out;
}

void files_args(int *argc, char ***argv)
{
    (void)argc;
    (void)argv;
}

#endif
