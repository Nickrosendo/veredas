/*
 * files: the C library's file calls, for paths in any language. Everywhere in
 * the program a path is UTF-8 text, as Linux has it anyway. Windows' plain
 * calls (fopen, getenv, main's argv) instead read it in the computer's own
 * code page, a table of 256 characters at most: on an English Windows the user
 * name Ivan written in Russian became ????, and nothing could be saved there
 * (2026-12-24). So on Windows these turn UTF-8 into the 16-bit text its
 * "wide" calls take, which hold every character. Elsewhere each is the plain
 * call and nothing more. All keep the plain call's errno.
 */
#ifndef VEREDAS_FILES_H
#define VEREDAS_FILES_H

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <stdio.h>  /* FILE */

/* fopen. */
FILE *files_open(const char *path, const char *mode);
/* fopen for writing bytes, but NULL when anything is already at path. */
FILE *files_create_new(const char *path);
/* remove: true when the file is gone. */
bool files_remove(const char *path);
/* Moves the file from over the one at to, as one step: anyone looking sees
 * the whole old file or the whole new one. */
bool files_replace(const char *from, const char *to);
/* One mkdir; a folder that is already there is false with EEXIST. */
bool files_make_folder(const char *path);

typedef enum {
    FILES_MISSING,
    FILES_FILE,   /* an ordinary file */
    FILES_OTHER,  /* a folder, a link or a device, or a path too long */
    FILES_UNKNOWN /* the system would not say */
} FilesKind;
/* What is at path, links not followed. */
FilesKind files_kind(const char *path);

/* Whether anything is at path, links followed; when not, errno says why
 * (ENOENT: nothing there). */
bool files_exists(const char *path);

/* The names in folder, in no promised order: each is handed to visit with
 * arg, whatever the caller needs there. False, with errno, when the folder
 * could not be read to its end. */
bool files_list(const char *folder, void (*visit)(const char *name, void *arg), void *arg);

/* getenv, copied into out; NULL when unset or longer than size. */
const char *files_env(const char *name, char *out, size_t size);
/* main's arguments as UTF-8: call it first thing. On Windows it points *argv
 * at texts of its own, kept until the program ends; elsewhere they already
 * are. */
void files_args(int *argc, char ***argv);

#endif
