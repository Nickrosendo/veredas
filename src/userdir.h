#ifndef USERDIR_H
#define USERDIR_H

/*
 * userdir: where the player's own files go when no path was given, so the s
 * key saves even when the game was started without --save and its program
 * sits in a folder the player cannot write to (an install in /opt, Program
 * Files). The folder is the one each system keeps for a program's data:
 *
 *   Linux and the like: $XDG_DATA_HOME/veredas/saves, and when that is unset
 *                       (or not a full path), ~/.local/share/veredas/saves,
 *                       beside the playlogs the installed launcher keeps in
 *                       ~/.local/share/veredas/playlogs;
 *   Windows:            %APPDATA%\veredas\saves.
 *
 * The choice is split from the reading of the environment, so a test can give
 * any environment on any machine.
 */

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <time.h>   /* struct tm */

/* Which rules the folder follows: the program's own system by default, both
 * in tests. */
typedef enum {
    USERDIR_UNIX,
    USERDIR_WINDOWS
} UserdirSystem;

/* The saves folder for these environment values (NULL or "" for unset) into
 * out. False when the environment names no home at all, or the folder does
 * not fit in size; out is then "". */
bool userdir_saves_folder(char *out, size_t size, UserdirSystem system,
                          const char *xdg_data_home, const char *home,
                          const char *appdata);

/* A file of the program's own called name, in the folder that holds the saves
 * folder (~/.local/share/veredas/sound.txt), as above. */
bool userdir_data_file(char *out, size_t size, UserdirSystem system,
                       const char *xdg_data_home, const char *home,
                       const char *appdata, const char *name);

/* A save's file in folder, named by the moment: world-2026-12-14-153012.save.
 * False when it does not fit in size. */
bool userdir_save_name(char *out, size_t size, UserdirSystem system,
                       const char *folder, const struct tm *when);

/* Makes folder and every folder above it that is missing, like mkdir -p. True
 * when it is there at the end; otherwise false with the reason in err. */
bool userdir_make_folder(const char *folder, char *err, size_t errlen);

/* The newest save in folder: of the files named world-*.save, the one whose
 * name sorts last, which is the newest since the names are dates and times
 * written biggest unit first. Into out, with the system's separator. On
 * failure, errno says why (zero for an empty saves folder). */
bool userdir_newest_save(char *out, size_t size, UserdirSystem system,
                         const char *folder);

/* The saves folder for this machine, as userdir_saves_folder gives it from
 * the real environment; it is not made. */
bool userdir_saves_folder_here(char *out, size_t size);

/* userdir_data_file for this machine; with make_folder, its folder is made too,
 * for a file about to be written. */
bool userdir_data_file_here(char *out, size_t size, const char *name, bool make_folder);

/* All of the above for this machine and this moment: reads the environment,
 * makes the saves folder and names a new file in it. False with the reason
 * in err (a sentence the screen can show) when there is nowhere to save. */
bool userdir_new_save_path(char *out, size_t size, char *err, size_t errlen);

#endif
