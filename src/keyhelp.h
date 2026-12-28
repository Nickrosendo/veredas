/*
 * keyhelp: the window's key list, the page the ? key opens: every key by what
 * it is for, in two columns. Plain text, no drawing, so a test can check it
 * without a window. The window draws the lines (window_main.c, draw_keys).
 */
#ifndef VEREDAS_KEYHELP_H
#define VEREDAS_KEYHELP_H

#include <stdbool.h>

/* What the list is for, as bits to combine with |: in Sandbox mode, in the
 * browser demo (fewer tools), in a browser page (no saving, no quitting). */
enum {
    KEYHELP_SANDBOX = 1u << 0,
    KEYHELP_DEMO = 1u << 1,
    KEYHELP_PAGE = 1u << 2,
    KEYHELP_SOUND = 1u << 3, /* a build that has sounds (content.h) */
};

/* The most lines a column has in any language, the widest a line is, in
 * letters, and the bytes a line takes (an accented letter is two). */
#define KEYHELP_MAX_LINES 38
#define KEYHELP_WIDTH 62
#define KEYHELP_LINE_BYTES 160

/* Puts column 0 (watching and following) or column 1 (modes, codes and the
 * Sandbox tools) in lines, at most max of them, and returns how many. In the
 * language in use; long descriptions wrap under themselves. */
int keyhelp_column(unsigned flags, int column, char lines[][KEYHELP_LINE_BYTES], int max);

#endif
