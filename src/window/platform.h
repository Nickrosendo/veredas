/*
 * platform: the window, its input and its clock. The rest of the window
 * program sees only this header, and platform_sdl.c is the only file that
 * includes SDL, so another library or system would mean replacing one file.
 */
#ifndef VEREDAS_PLATFORM_H
#define VEREDAS_PLATFORM_H

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <stdint.h>

#include "canvas.h"

typedef enum { EV_QUIT, EV_KEY, EV_WHEEL, EV_DOWN, EV_UP, EV_MOVE, EV_RESIZE }
    EventKind;

/* Not every field means something for every kind: key for EV_KEY, x and y
 * for the mouse events, delta for EV_WHEEL (positive is away from you),
 * w and h for EV_RESIZE. */
typedef struct {
    EventKind kind;
    int key, x, y, delta, w, h;
} Event;

/* Keys without a character of their own. Others use their ASCII code. F3
 * comes last so the others keep the numbers they had while it was away. */
enum { KEY_UP = 1000, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_ESCAPE, KEY_PAGE_UP, KEY_PAGE_DOWN,
       KEY_F3 };

/* True when this program is a browser page: it has no disk to save to, and
 * leaving means closing the tab. An ordinary constant, so the code that uses it
 * is still compiled and checked in every build. */
#ifdef __EMSCRIPTEN__
#define PLATFORM_IS_PAGE 1
#else
#define PLATFORM_IS_PAGE 0
#endif

/* Opens a resizable window. False with a message in err. */
bool platform_open(const char *title, int w, int h, char *err, size_t errlen);
void platform_close(void);
/* The next waiting event, into *e; false when there are none. */
bool platform_poll(Event *e);
/* Shows the canvas. An empty canvas shows nothing. */
void platform_present(const Canvas *c);
/* Tells the user about a failure: a message box on Windows, where a window
 * program has no console, and standard error elsewhere. */
void platform_error(const char *message);
/* Milliseconds from a fixed but arbitrary starting point. */
uint64_t platform_now_ms(void);
/* Microseconds, from another fixed starting point: for timing parts of a
 * frame (--frame-log), where a millisecond is too coarse. */
uint64_t platform_now_us(void);
/*
 * Calls frame(arg) over and over, frames_per_second times a second, until
 * platform_stop; with 0, as fast as it can. The only loop in the program,
 * because a browser insists on owning the loop itself: there, this function
 * hands frame to the browser and never returns, and the caller's local variables
 * are gone, so arg and everything it points to must not live on the stack. frame
 * is a pointer to a function, and arg a pointer to anything: void * says only "an
 * address", and frame casts it back to what it really is.
 */
void platform_run(void (*frame)(void *), void *arg, int frames_per_second);
void platform_stop(void);
/* Puts an EV_QUIT in the queue, exactly what the window's X button does. */
void platform_post_quit(void);

/*
 * The sound device: rate frames a second, each a 16-bit sample for the left
 * and one for the right. fill(arg, out, frames) is called on a thread of the
 * device's own whenever it wants more, and writes 2 * frames samples. False
 * when there is no device or it will not open. Whatever fill reads may be
 * changed only between platform_audio_lock and platform_audio_unlock, which
 * keep fill waiting; both do nothing with no device open.
 */
bool platform_audio_open(int rate, void (*fill)(void *arg, int16_t *out, int frames),
                         void *arg);
void platform_audio_lock(void);
void platform_audio_unlock(void);
/* Stops the calls to fill for good; none is under way when this returns. */
void platform_audio_close(void);

/* How many logical cores the computer has (a core running two threads counts
 * twice), for the playlog's machine line; at least 1. */
int platform_cpu_cores(void);

/* Puts text on the system clipboard; false when that failed. In a browser
 * page the browser may ask the player first, and the answer comes later, so
 * true there means only "asked". */
bool platform_clipboard_set(const char *text);
/* The clipboard's text as a new string the caller frees with free, or NULL
 * when it holds no text or memory ran out. In a browser page, where a page may
 * not read the clipboard without asking, the player pastes into a box
 * instead. */
char *platform_clipboard_get(void);
/* In a browser page, the page's own address without its fields or '#' part
 * ("https://example.org/veredas/"), as a new string the caller frees with free.
 * NULL outside a browser, or when memory ran out. */
char *platform_page_address(void);
/* In a browser page, replaces the line of text under the world (the page's
 * "note") with text; does nothing outside a browser. */
void platform_page_note(const char *text);

#endif
