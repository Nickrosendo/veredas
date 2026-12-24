#include "platform.h"

#include <stdio.h>  /* snprintf, fprintf */
#include <stdlib.h> /* malloc */
#include <string.h> /* memcpy, strlen */

/* Without this, SDL renames main on some systems to wrap its own around it.
 * Must come before the include: it changes what the header says. */
#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "keylayout.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h> /* GetStdHandle */
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h> /* emscripten_set_main_loop_arg */
#endif

/* static at file level: private to this file. There is only one window. */
static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static int texture_w, texture_h;
static bool stop_requested;
static SDL_AudioDeviceID audio; /* 0: none open */
static void (*audio_fill)(void *arg, int16_t *out, int frames);
static void *audio_arg;

bool platform_open(const char *title, int w, int h, char *err, size_t errlen)
{
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        snprintf(err, errlen, "could not start SDL: %s", SDL_GetError());
        return false;
    }
    window = SDL_CreateWindow(title, SDL_WINDOWPOS_UNDEFINED,
                              SDL_WINDOWPOS_UNDEFINED, w, h,
                              SDL_WINDOW_RESIZABLE);
    if (window != NULL) {
        renderer = SDL_CreateRenderer(window, -1, 0);
    }
    if (renderer == NULL) {
        snprintf(err, errlen, "could not open a window: %s", SDL_GetError());
        platform_close();
        return false;
    }
    return true;
}

void platform_close(void)
{
    platform_audio_close();
    /* Each SDL_Destroy refuses NULL with an error, so check first. */
    if (texture != NULL) {
        SDL_DestroyTexture(texture);
        texture = NULL;
    }
    if (renderer != NULL) {
        SDL_DestroyRenderer(renderer);
        renderer = NULL;
    }
    if (window != NULL) {
        SDL_DestroyWindow(window);
        window = NULL;
    }
    SDL_Quit();
}

/* Whether the keyboard layout in use types Latin letters. Asked at each key
 * press, since a player may switch layouts at any time; SDL answers from a
 * table it keeps. */
static bool layout_is_latin(void)
{
    int typed[KEYLAYOUT_LETTERS];
    for (int i = 0; i < KEYLAYOUT_LETTERS; i++) {
        typed[i] = (int)SDL_GetKeyFromScancode((SDL_Scancode)(KEYLAYOUT_FIRST_LETTER + i));
    }
    return keylayout_is_latin(typed);
}

/* SDL's key to ours; 0 for a key we do not use. sym is what the key types,
 * place where it is on the keyboard. */
static int key_code(SDL_Keycode sym, SDL_Scancode place)
{
    switch (sym) {
    case SDLK_UP: return KEY_UP;
    case SDLK_DOWN: return KEY_DOWN;
    case SDLK_LEFT: return KEY_LEFT;
    case SDLK_RIGHT: return KEY_RIGHT;
    case SDLK_ESCAPE: return KEY_ESCAPE;
    case SDLK_F3: return KEY_F3;
    case SDLK_PAGEUP: return KEY_PAGE_UP;
    case SDLK_PAGEDOWN: return KEY_PAGE_DOWN;
    case SDLK_KP_PLUS: return '+';
    case SDLK_KP_MINUS: return '-';
    default:
        return keylayout_char((int)sym, (int)place, layout_is_latin());
    }
}

/* Fills *e from one SDL event; false for an event we do not use. */
static bool convert_event(const SDL_Event *in, Event *e)
{
    *e = (Event){.kind = EV_QUIT};
    switch (in->type) {
    case SDL_QUIT:
        return true;
    case SDL_KEYDOWN:
        e->kind = EV_KEY;
        e->key = key_code(in->key.keysym.sym, in->key.keysym.scancode);
        return e->key != 0;
    case SDL_MOUSEWHEEL:
        e->kind = EV_WHEEL;
        e->delta = in->wheel.y;
        /* The wheel event has no position: ask where the mouse is. */
        SDL_GetMouseState(&e->x, &e->y);
        return true;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (in->button.button != SDL_BUTTON_LEFT) {
            return false;
        }
        e->kind = in->type == SDL_MOUSEBUTTONDOWN ? EV_DOWN : EV_UP;
        e->x = in->button.x;
        e->y = in->button.y;
        return true;
    case SDL_MOUSEMOTION:
        e->kind = EV_MOVE;
        e->x = in->motion.x;
        e->y = in->motion.y;
        return true;
    case SDL_WINDOWEVENT:
        if (in->window.event != SDL_WINDOWEVENT_SIZE_CHANGED) {
            return false;
        }
        e->kind = EV_RESIZE;
        e->w = in->window.data1;
        e->h = in->window.data2;
        return true;
    default:
        return false;
    }
}

bool platform_poll(Event *e)
{
    SDL_Event in;
    while (SDL_PollEvent(&in)) {
        if (convert_event(&in, e)) {
            return true;
        }
    }
    return false;
}

void platform_present(const Canvas *c)
{
    if (c->w == 0 || c->h == 0) {
        return;
    }
    /* A texture has a fixed size, so a new canvas size needs a new one. */
    if (texture == NULL || texture_w != c->w || texture_h != c->h) {
        if (texture != NULL) {
            SDL_DestroyTexture(texture);
        }
        /* ARGB8888 is SDL's name for a 32-bit number 0xAARRGGBB: exactly
         * how canvas pixels are stored. */
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                    SDL_TEXTUREACCESS_STREAMING, c->w, c->h);
        if (texture == NULL) {
            return; /* try again next frame */
        }
        texture_w = c->w;
        texture_h = c->h;
    }
    /* The pitch is the bytes from one row to the next. */
    SDL_UpdateTexture(texture, NULL, c->px, c->w * (int)sizeof(c->px[0]));
    SDL_RenderCopy(renderer, texture, NULL, NULL);
    SDL_RenderPresent(renderer);
}

void platform_error(const char *message)
{
#ifdef _WIN32
    /* A program started by double-click has no standard error at all, so it
     * gets a box. One whose errors go somewhere (a pipe, a file, the automated
     * build) writes there: a box would wait for a click nobody will make. */
    HANDLE errors = GetStdHandle(STD_ERROR_HANDLE);
    if (errors == NULL || errors == INVALID_HANDLE_VALUE) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Veredas", message, NULL);
        return;
    }
#endif
    fprintf(stderr, "veredas-window: %s\n", message);
}

uint64_t platform_now_ms(void)
{
    return SDL_GetTicks64();
}

uint64_t platform_now_us(void)
{
    /* The performance counter ticks counter_hz times a second, a rate that
     * differs between computers (often 1e9 on Linux). Whole seconds and the
     * rest are converted apart, so the multiplication by a million cannot
     * overflow a uint64_t however long the computer has been on. */
    uint64_t count = SDL_GetPerformanceCounter();
    uint64_t counter_hz = SDL_GetPerformanceFrequency();
    return count / counter_hz * 1000000u + count % counter_hz * 1000000u / counter_hz;
}

/* SDL counts bytes: a frame is two samples of two bytes. */
static void SDLCALL audio_callback(void *arg, Uint8 *stream, int bytes)
{
    (void)arg;
    /* SDL hands the buffer over as bytes, aligned for the samples it asked
     * for; going through void * says the change of type is meant. */
    audio_fill(audio_arg, (int16_t *)(void *)stream, bytes / 4);
}

bool platform_audio_open(int rate, void (*fill)(void *arg, int16_t *out, int frames),
                         void *arg)
{
    platform_audio_close();
    /* Apart from SDL_Init in platform_open: a computer with no sound must
     * still get its window. */
    SDL_SetHint(SDL_HINT_APP_NAME, "Veredas"); /* the name in the desktop's volumes */
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        return false;
    }
    audio_fill = fill;
    audio_arg = arg;
    /* 1024 frames is a fortieth of a second between a bite and its sound. The
     * 0 at the end lets SDL change nothing: a device of another rate is its
     * business to convert for. */
    SDL_AudioSpec want = {.freq = rate, .format = AUDIO_S16SYS, .channels = 2,
                          .samples = 1024, .callback = audio_callback};
    audio = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (audio == 0) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    SDL_PauseAudioDevice(audio, 0); /* devices open paused */
    return true;
}

void platform_audio_lock(void)
{
    if (audio != 0) {
        SDL_LockAudioDevice(audio);
    }
}

void platform_audio_unlock(void)
{
    if (audio != 0) {
        SDL_UnlockAudioDevice(audio);
    }
}

void platform_audio_close(void)
{
    if (audio != 0) {
        SDL_CloseAudioDevice(audio);
        audio = 0;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
}

int platform_cpu_cores(void)
{
    int n = SDL_GetCPUCount(); /* SDL says 1 when it cannot tell */
    return n > 0 ? n : 1;
}

void platform_stop(void)
{
    stop_requested = true;
#ifdef __EMSCRIPTEN__
    emscripten_cancel_main_loop();
#endif
}

void platform_post_quit(void)
{
    SDL_Event quit = {.type = SDL_QUIT};
    SDL_PushEvent(&quit);
}

void platform_run(void (*frame)(void *), void *arg, int frames_per_second)
{
    stop_requested = false;
#ifdef __EMSCRIPTEN__
    /* A page must give control back to the browser between frames, or nothing
     * is drawn and the tab hangs. So the browser calls frame, on its own timer.
     * The last argument, true, makes this call never return: it abandons main
     * where it stands, and main's local variables with it. */
    emscripten_set_main_loop_arg(frame, arg, frames_per_second, true);
    return; /* not reached; keeps the loop below out of this build's way */
#endif
    uint64_t start = SDL_GetTicks64();
    uint64_t count = 0;
    while (!stop_requested) {
        frame(arg);
        if (frames_per_second <= 0) {
            continue;
        }
        count++;
        /* Each deadline from the start, not from the last frame, so
         * 1000 / 30 rounding down does not build up into a drift. */
        uint64_t due = start + count * 1000u / (uint64_t)frames_per_second;
        uint64_t now = SDL_GetTicks64();
        if (now < due) {
            SDL_Delay((uint32_t)(due - now));
        } else if (now > due + 1000u / (uint64_t)frames_per_second) {
            /* Fell far behind: do not try to catch up. */
            start = now;
            count = 0;
        }
    }
}

#ifdef __EMSCRIPTEN__
/*
 * EM_JS writes a C function in JavaScript: Emscripten pastes the body into
 * the page's script, and C calls it like any other function. A C string is
 * only an address in the page's memory, so the JavaScript side turns it into
 * a JavaScript string with UTF8ToString; going the other way, stringToNewUTF8
 * copies one into memory taken with malloc, which C then frees with free.
 * EM_JS is a macro that makes a whole function, so no ';' follows it.
 */
EM_JS(void, page_copy, (const char *text), {
    const value = UTF8ToString(text);
    if (navigator.clipboard) {
        navigator.clipboard.writeText(value).catch(() => window.prompt("Copy this world code:", value));
    } else {
        window.prompt("Copy this world code:", value);
    }
})

/* origin is "https://example.org", pathname "/veredas/": the address up to its
 * fields (after '?') and its place on the page (after '#'). */
EM_JS(char *, page_address, (void), {
    return stringToNewUTF8(location.origin + location.pathname);
})

EM_JS(void, page_note, (const char *text), {
    document.getElementById("note").textContent = UTF8ToString(text);
})

EM_JS(char *, page_paste, (void), {
    const value = window.prompt("Paste a world code:", "");
    return value ? stringToNewUTF8(value) : 0;
})
#endif

bool platform_clipboard_set(const char *text)
{
#ifdef __EMSCRIPTEN__
    page_copy(text);
    return true;
#else
    return SDL_SetClipboardText(text) == 0;
#endif
}

char *platform_clipboard_get(void)
{
#ifdef __EMSCRIPTEN__
    return page_paste();
#else
    /* SDL's string must go back with SDL_free, not free: it may come from
     * another allocator. So it is copied into one of ours, and the rest of
     * the program only ever sees memory free can take back. */
    char *sdl = SDL_GetClipboardText();
    if (sdl == NULL) {
        return NULL;
    }
    size_t n = strlen(sdl);
    char *copy = n > 0 ? malloc(n + 1) : NULL;
    if (copy != NULL) {
        memcpy(copy, sdl, n + 1);
    }
    SDL_free(sdl);
    return copy;
#endif
}

char *platform_page_address(void)
{
#ifdef __EMSCRIPTEN__
    return page_address();
#else
    return NULL;
#endif
}

void platform_page_note(const char *text)
{
#ifdef __EMSCRIPTEN__
    page_note(text);
#else
    (void)text; /* nothing to write it on */
#endif
}
