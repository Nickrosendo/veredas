/*
 * The real window program inside a test: this header takes in window_main.c
 * whole and stands in for platform_sdl.c, so the keys and clicks a test pushes
 * go through the same code as a player's, with no SDL and no screen. For a
 * wtest_ program with one .c file: it defines functions, so it is included
 * once.
 */
#ifndef VEREDAS_WINDOW_RIG_H
#define VEREDAS_WINDOW_RIG_H

/* #include pastes text, a .c file as well as a .h: every static function and
 * the App struct of the window program are then visible here. Its main would
 * clash with this test's, so while it is pasted the word main means another
 * name. */
#define main veredas_window_main
#include "../src/window/window_main.c"
#undef main
/* It calls the platform too, so it can only be linked where the stand-in is. */
#include "../src/window/sound_out.c"

#include <sys/stat.h> /* stat */
#ifdef _WIN32
#include <direct.h> /* _rmdir, _getcwd */
#define remove_folder _rmdir
#define getcwd _getcwd
#else
#include <unistd.h> /* getcwd, rmdir */
#define remove_folder rmdir
#endif

#include "test.h"

/* ---- The stand-in platform: events from a list, no window. ----------- */

#define MAX_EVENTS 32
static Event queue[MAX_EVENTS];
static int queued, taken;
static bool stopped;
static App *app; /* the program's own App, while it runs */
/* What the test does before each frame: n counts them from 0. */
static void (*script)(long n);

/* The frame the last run ended in, and its world's checksum on leaving. */
static long last_frame;
static uint64_t last_sum;

static void push(Event e)
{
    if (queued < MAX_EVENTS) {
        queue[queued++] = e;
    }
}

static void key(int k)
{
    push((Event){.kind = EV_KEY, .key = k});
}

bool platform_open(const char *title, int w, int h, char *err, size_t errlen)
{
    (void)title, (void)w, (void)h, (void)err, (void)errlen;
    return true;
}
void platform_close(void) {}
bool platform_poll(Event *e)
{
    if (taken == queued) {
        taken = queued = 0;
        return false;
    }
    *e = queue[taken++];
    return true;
}
void platform_present(const Canvas *c) { (void)c; }
void platform_error(const char *message) { fprintf(stderr, "%s\n", message); }
uint64_t platform_now_us(void)
{
    struct timespec t;
    /* Not C11's timespec_get: mingw-w64's msvcrt, the Windows check's, has none. */
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
uint64_t platform_now_ms(void) { return platform_now_us() / 1000u; }
void platform_stop(void) { stopped = true; }
void platform_post_quit(void) { push((Event){.kind = EV_QUIT}); }
int platform_cpu_cores(void) { return 1; }
/* The pretend sound device: open or not, and what it would call. A test calls
 * audio_fill itself, on the only thread there is, so the lock has nothing to
 * keep apart. no_audio: a computer without one. */
static bool audio_open, no_audio;
static void (*audio_fill)(void *arg, int16_t *out, int frames);
static void *audio_arg;
bool platform_audio_open(int rate, void (*fill)(void *arg, int16_t *out, int frames),
                         void *arg)
{
    (void)rate;
    audio_open = !no_audio;
    audio_fill = fill;
    audio_arg = arg;
    return audio_open;
}
void platform_audio_lock(void) {}
void platform_audio_unlock(void) {}
void platform_audio_close(void) { audio_open = false; }
bool platform_clipboard_set(const char *text) { (void)text; return true; }
/* What o finds; NULL for an empty clipboard. */
static const char *clipboard;
char *platform_clipboard_get(void)
{
    char *copy = clipboard != NULL ? malloc(strlen(clipboard) + 1) : NULL;
    return copy != NULL ? strcpy(copy, clipboard) : NULL;
}
char *platform_page_address(void) { return NULL; }
void platform_page_note(const char *text) { (void)text; }

void platform_run(void (*frame)(void *), void *arg, int frames_per_second)
{
    app = arg;
    for (long n = 0; !stopped; n++) {
        uint64_t start = platform_now_ms();
        script(n);
        frame(arg);
        last_frame = n;
        if (!app->running) {
            claim_world(app);
            last_sum = sim_checksum(&app->sim);
        }
        /* The live run (frames_per_second above 0) goes at about 200 frames a
         * second, so the world's own thread has time to work between them. */
        while (frames_per_second > 0 && platform_now_ms() - start < 5u) {
        }
    }
}

/* Runs the program with these options (one string, spaces between) and this
 * script to its end, which must give this exit code. */
static void run_to(const char *options, void (*what)(long n), int exit_code)
{
    static char text[256];
    static char name[] = "veredas-window";
    char *argv[32] = {name};
    int argc = 1;
    snprintf(text, sizeof(text), "%s", options);
    for (char *w = strtok(text, " "); w != NULL && argc < 31; w = strtok(NULL, " ")) {
        argv[argc++] = w;
    }
    queued = taken = 0;
    stopped = false;
    script = what;
    CHECK(veredas_window_main(argc, argv) == exit_code);
    /* The App is static, zeros only when a program starts: again here, for
     * the next run in this same program. */
    memset(app, 0, sizeof(*app));
}

static void run(const char *options, void (*what)(long n))
{
    run_to(options, what, EXIT_FINE);
}

#endif
