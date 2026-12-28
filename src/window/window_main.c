/*
 * veredas-window: the simulation in a window. One function, app_frame, does
 * one frame; platform_run calls it. There is no loop here, because a browser
 * has to own the loop.
 */
#include <inttypes.h> /* PRIx64 */
#include <stdio.h>    /* snprintf, printf, fputs */
#include <limits.h>   /* INT_MAX */
#include <math.h>     /* cosf, sinf, lroundf: the ring where an animal fell */
#include <stdlib.h>   /* abs, free */
#include <string.h>   /* strcmp */
#include <time.h>     /* time */

#include "achieve.h"
#include "app.h"
#include "ask.h"
#include "bars.h"
#include "branch.h"
#include "camera.h"
#include "canvas.h"
#include "card.h"
#include "cells.h"
#include "cells_canvas.h"
#include "family.h"
#include "files.h" /* files_args, files_open */
#include "fps.h"
#include "frame_log.h"
#include "font.h"
#include "ground_strip.h"
#include "inspect.h"
#include "levels.h"
#include "lifepage.h"
#include "kind.h"      /* kind_name */
#include "utf8.h"
#include "story_watch.h"
#include "death_card.h"
#include "doing.h" /* doing_remember_text */
#include "favourites.h"
#include "lookahead.h"
#include "lookthread.h"
#include "tickthread.h"
#include "userdir.h"
#include "preludethread.h"
#include "menus.h"
#include "notices.h"
#include "partners.h"
#include "options.h"
#include "palette.h"
#include "panel.h" /* panel_format_count */
#include "platform.h"
#include "rng.h"
#include "sandbox.h"
#include "sound_out.h"
#include "language_panel.h"
#include "sound_panel.h"
#include "compare.h"
#include "keyhelp.h"
#include "playlog.h"
#include "watch_store.h"
#include "worldcode.h"
#include "scene.h"
#include "fight.h" /* fight_grip_at, GRIP_ values: the --until fights */
#include "goal.h"  /* goal_cells: the --until route */
#include "settings.h"
#include "sim.h"
#include "text.h" /* text_draw, text_width */
#include "ui.h"
#include "weather_fx.h"
#include "years.h"
#include "anim.h" /* FIGHT_ON */
#include "pose.h" /* POSE_POUNCE_AT */
#include "species.h" /* SPECIES: the names --until takes after a colon */
#include "sprite.h" /* sprite_body: the species a body is drawn as */

/* The playlog numbers zooms and levels by itself (playlog.h), in the camera's
 * order; a zoom step or level added to one side but not the other stops the
 * build here, rather than putting time under the wrong name. */
_Static_assert((int)PLAYLOG_ZOOMS == (int)CAMERA_ZOOMS &&
                   (int)PLAYLOG_ZOOM_FAR == (int)CAMERA_FAR,
               "the playlog's zoom steps are the camera's");
/* The casts: two different unnamed enums compared straight away draw a
 * warning (-Wenum-compare), since that is usually a mix-up; here it is the
 * point, so each side is made a plain int first. */
_Static_assert((int)PLAYLOG_LEVELS == (int)LEVEL_COUNT &&
                   (int)PLAYLOG_LEVEL_SKY == (int)LEVEL_SKY &&
                   (int)PLAYLOG_LEVEL_UNDERWATER == (int)LEVEL_UNDERWATER,
               "the playlog's levels are levels.h's");

#define FRAMES_PER_SECOND 30
/* A --frames run's clock moves this many milliseconds a frame (a thirtieth of
 * a second, rounded down), so its pictures are the same every run. */
#define FIXED_FRAME_MS (1000 / FRAMES_PER_SECOND)
/* The longest a frame should take, in microseconds. A frame is 33 ms at 30
 * a second; the odd one of 38 looks no different (the next is shown on time),
 * while gaps over 40 are what reads as a stutter (tests/frame_report.sh). The
 * shown world's ticks get what is left of the 38 once the rest of the frame's
 * work (drawing, showing, the keys, measured as it goes) is set aside, which
 * lets two ticks of about 10 ms share a frame: measured 2026-11-25 at 60 ticks
 * a second on seed 4, 56 ticks a second at 30 frames, against 49 with a 33 ms
 * aim and, before any budget, 58 ticks at 29 frames with 2 gaps a second over
 * 40 ms. A tick costs about 10 ms with a thousand creatures, so at 120 ticks a
 * second (four a frame) the world cannot keep up on one core whatever is done:
 * past the budget the ticks wait for the next frame, and the world runs slower
 * than asked while the picture stays smooth (the top line says how fast it
 * really runs). Ticks are the world's own clock, so how they are spread over
 * frames changes nothing in it. --frames runs ignore the budget: their
 * pictures must be the same on every computer. */
#define FRAME_TARGET_US 38000u
/* --until: the moments that can be waited for, and how long to wait at most:
 * half an hour of frames, then the run gives up. */
/* --until's moments; the last four for the longer fights plan's pictures
 * (Tasks 5 and 6): a fight on land, one at sea held in jaws, one from the sky
 * held in talons, each just as a hit lands; and a body lying where it fell. */
enum { UNTIL_NONE, UNTIL_POUNCE, UNTIL_GIANT, UNTIL_FIGHT, UNTIL_SEA_FIGHT,
       UNTIL_SKY_FIGHT, UNTIL_FALL, UNTIL_STANCE, UNTIL_AIR_HURT,
       /* A new kind told (notices.h): its young followed. */
       UNTIL_NEW_KIND,
       /* The body tells the story (the engaging-animals plan, step 2). */
       UNTIL_HUNGRY, UNTIL_HURT, UNTIL_OLD, UNTIL_YOUNG, UNTIL_SLEEP, UNTIL_WAKE,
       UNTIL_ALERT, UNTIL_MATE,
       /* The goals that last plan's clips: a grown plant-eater walking; one
         * walking to a goal it holds 15 cells away or more; one walking to
         * its season's place 15 cells away or more with one of its family
         * name within 5 cells going there too (the season routes). */
       UNTIL_WALKER, UNTIL_GOAL, UNTIL_ROUTE,
       /* The same-species plan's card line: a grown animal wishing to mate
        * with nobody of its kind in sight (partners.h). */
       UNTIL_LONELY };
#define UNTIL_MAX_FRAMES (30L * 60 * FRAMES_PER_SECOND)
#define WINDOW_W 1280
#define WINDOW_H 720
/* A press that moves further than this, in pixels, is a drag, not a click. */
#define CLICK_SLOP 4
/* The Favourites panel reads its rows again at most this often while the
 * world moves: a pool pass or two, not one a frame. */
#define FAV_REFRESH_MS 250
#ifdef VEREDAS_DEMO
/* The browser demo's smaller map: its peak population (1,400-2,300 over 15
 * years, seeds 1-4) stays well inside the demo's pool of 3,000, where the full
 * map's (3,000-4,400) would not. */
#define DEFAULT_WORLD_W 192
#define DEFAULT_WORLD_H 108
#else
#define DEFAULT_WORLD_W 256
#define DEFAULT_WORLD_H 144
#endif
/* How often the view's water is looked for, for the shore's sound, and in how
 * many places across and down: enough to tell a pond from a coast. */
#define WATER_LOOK_MS 250
#define WATER_COLS 16
#define WATER_ROWS 9
#define NOTICE_FRAMES (2 * FRAMES_PER_SECOND)
/* A notice (notices.h) stays longer, so there is time to press j. */
#define RARE_NOTICE_FRAMES (10 * FRAMES_PER_SECOND)
/* How many notices the e list shows, newest first: one per number key. */
#define NOTICE_LIST_ROWS 9
/* How many screen pixels an arrow key pans by. */
#define ARROW_PAN 48
/* How long the look-ahead camera waits, with nobody followed and no key or
 * mouse touched, before it picks someone: a player who let go or panned is
 * looking at something, and the camera should not pull them away at once. */
#define LOOK_IDLE_FRAMES (10 * FRAMES_PER_SECOND)
/* j: how many animals back it does not return to, how long it waits for the
 * copy of the world it picks from, how long that copy is kept afterwards with
 * the camera off, and what the top line says meanwhile. */
#define JUMP_PAST 8
#define JUMP_WAIT_FRAMES (20 * FRAMES_PER_SECOND)
#define JUMP_KEEP_FRAMES (60 * FRAMES_PER_SECOND)
/* Documentary (the meaningful lives plan, A5): the speed a time-lapse through
 * the followed one's sleep runs at, as an index into APP_SPEEDS (15 a second);
 * how many ticks the camera's pick may idle awake before it may be left; and
 * how long after a fight the camera stays close before going back out. */
#define DOC_LAPSE_SPEED 4
#define DOC_DULL_TICKS 90
#define DOC_ZOOM_BACK_FRAMES (3 * FRAMES_PER_SECOND)
/* How many recent picks' families the camera remembers, and how long an
 * establishing shot lasts. */
#define DOC_FAMILIES 8
#define DOC_ESTABLISH_FRAMES (2 * FRAMES_PER_SECOND)

/* What the open question (ask.h) is about. */
typedef enum { ASK_NEW_WORLD, ASK_QUIT, ASK_CONTINUE, ASK_CODE } AskFor;

/* A world read aside, ready to take the place of the one on screen: the
 * latest save (d) or a code's (o). Read before the player is asked, so a file
 * or code that will not open is said at once, and saving the present world
 * first cannot change which save is opened. */
typedef struct {
    bool ready;  /* world is a whole world, ours to free */
    Sim world;
    bool replay; /* a code's: run again up to tick until */
    uint64_t until;
    /* A save's: its file, the view beside it, and the loader's line. */
    AppSavePath path;
    WatchStoreLoadResult view_read;
    WatchViewSnapshot view;
    char line[256];
} NextWorld;

/* The first-minute hints, one bit each in App.hints: after the ancestors,
 * after the first click on a creature, with the first notice. */
enum {
    HINT_START = 1u << 0,
    HINT_FOLLOW = 1u << 1,
    HINT_NOTICES = 1u << 2,
};

static const char WINDOW_USAGE[] =
    "usage: veredas-window [options]\n"
    "  --seed N          the world's seed\n"
    "  --size WxH        world size in cells (default 256x144)\n"
    "  --speed N         ticks per second (default 2)\n"
    "  --no-floor        turn off a floor a settings file set\n"
    "  --config PATH     read settings from a file\n"
    "  --save PATH       write the world there on quit and on the s key\n"
    "                    (without it, s saves to a new file in your saves\n"
    "                    folder, and the top line says where)\n"
    "  --load PATH       resume a saved world\n"
    "  --zoom NAME       start at close, normal, far or world\n"
    "  --checksum        print a fingerprint of the world on leaving\n"
    "  --frames N        stop after N frames, without waiting between them\n"
    "  --screenshot PATH write the last frame there as a PPM image\n"
    "  --window WxH      starting size in pixels (default 1280x720)\n"
    "  --until MOMENT    after --frames, wait for pounce (an animal mid-air),\n"
    "                    giant (one announced), fight (a hit landing on land),\n"
    "                    seafight (in jaws), skyfight (in talons) or fall (a\n"
    "                    body lying where it fell), then follow it and stop;\n"
    "                    fight:wolf and the like wait for that species only;\n"
    "                    stance (two fighters between hits) and airhurt (a\n"
    "                    flyer up in the air still flinching) take one too;\n"
    "                    hungry, hurt, old and young (a land animal walking\n"
    "                    that shows it fully), sleep and wake (one lying\n"
    "                    down or getting up), alert (one standing that fears\n"
    "                    an attack), mate (one courting), walker (a grown\n"
    "                    plant-eater walking), goal (one walking to a goal\n"
    "                    15 cells away or more) and route (one walking to\n"
    "                    its season's place with family) and lonely (one\n"
    "                    wishing to mate, nobody of its kind in sight)\n"
    "                    follow the largest; newkind waits for a new kind's\n"
    "                    first young (a notice) and follows it\n"
    "  --after N         with --until: go on N frames more, following it\n"
    "  --record PATH     with --frames: write every frame there, PPM pictures\n"
    "                    one after another, for a video tool to read\n"
    "  --paused          start paused, as if space were pressed first\n"
    "  --no-art          draw the animals from the skeleton, not their drawn frames\n"
    "  --fps             start with the frames a second on the top line, and how\n"
    "                    long each one's work took (the F3 key switches)\n"
    "  --no-sound        play nothing and open no sound device\n"
    "  --sound           with --frames, which is silent otherwise: play sound\n"
    "  --sandbox         start in Sandbox mode, with the tools (the m key switches)\n"
    "  --code TEXT       open this world code (or a link holding one) and replay\n"
    "                    it up to where it was copied, instead of a new world\n"
    "  --playlog PATH    on leaving, write a record of the sitting there: time in\n"
    "                    each mode, zoom and level, following, how often each key\n"
    "                    was used, and how smoothly the window ran, with its size\n"
    "                    and the computer's core count (for playtests; nothing\n"
    "                    about the world or who you are, nothing is sent anywhere)\n"
    "  --frame-log PATH  write each frame's times there, one line a frame: how\n"
    "                    long the ticks, the camera's look-ahead, drawing and\n"
    "                    showing took (for finding stutter)\n"
    "  --keys TEXT       with --frames: press these keys, one a frame, in the\n"
    "                    last frames (\"l\" shows the life story page, \"~\" presses\n"
    "                    nothing for a frame, the character 3 is F3)\n"
    "  --hits            on leaving, print where the last frame drew each button,\n"
    "                    and a line on whom the window watches\n"
    "                    and the key it presses (for tests)\n"
    "  --earned          print a line as each achievement is earned (for tests)\n";

/* The last options and the keys, apart from the rest: ISO C promises only
 * 4095 characters in one string literal, and the two together are longer. */
static const char WINDOW_KEYS[] =
    "  --language CODE   speak en, pt-BR or es-419 this time, whatever was\n"
    "                    chosen in the game\n"
    "  -h, --help        this text\n"
    "  --version         the version\n"
    "keys: space pause, +/- speed, r new world, s save, q quit, arrows move,\n"
    "      (r, q, d, o and closing the window ask first when a world would be\n"
    "      lost: Enter goes on, s saves and goes on, Esc keeps watching)\n"
    "      [ and ] zoom, Esc lets go of a creature, n new world after game over,\n"
    "      < and > (or , and ., Page Up and Page Down) go up and down the\n"
    "      levels: the sky, the surface and underwater; at Close, ] or the\n"
    "      wheel over water dives, and [ or the wheel out comes back up.\n"
    "      Following a sea animal takes the view under the water with it, and a\n"
    "      flyer up in the air takes it to the sky, until a level key.\n"
    "      l opens the life story of the followed creature (or of the most\n"
    "      notable life) and closes it again, j follows who the newest notice\n"
    "      is about (or, with the story open, the creature it tells of).\n"
    "      y shows living children in Story or on a death card. Arrows move\n"
    "      between choices and pages, 1-5 or Enter follows, and Esc goes back.\n"
    "      After a chosen animal dies, Enter follows the named child and Esc\n"
    "      returns to the world. Space: time then goes on, or waits for you.\n"
    "      e lists the notices (rare bodies, giants, tactics first seen, big\n"
    "      families gone, a given trait spreading or gone); 1 to 9 or a\n"
    "      click on one follows who it is about.\n"
    "      Continue latest save (d) works on the ancestors screen or from\n"
    "      World. It opens --save if given, or the newest in your saves folder.\n"
    "      f switches the camera that looks a season ahead and, when nobody is\n"
    "      followed for 10 seconds, follows whoever\n"
    "      has the most coming (on in Documentary, off in Sandbox).\n"
    "      m switches between Documentary (watching) and Sandbox. In Sandbox,\n"
    "      g gives the followed creature a trait (1 to 7 pick it, , and . set\n"
    "      its value, Enter gives), w starts a weather event for a season and\n"
    "      k skips 1, 5 or 20 years ahead (Esc stops), then says what happened.\n"
    "      x splits the world in two from now, Tab shows the other branch,\n"
    "      and x twice keeps the one shown. A skip moves both branches.\n"
    "      v compares the two branches side by side (and opens by itself\n"
    "      when a skip ends while split).\n"
    "      u opens a new start: how wildly bodies change from parent to young\n"
    "      and which traits may jump; Enter starts the world again with them.\n"
    "      c copies the world's code (seed, settings and everything done to\n"
    "      it) to the clipboard, in either mode; o opens a code from the\n"
    "      clipboard and replays it up to where it was copied.\n"
    "      p, or the sound button, opens the volumes, with a mute for music\n"
    "      and one for effects, kept for the next time; b turns all sound off\n"
    "      or on. Only in a build with sounds.\n"
    "      F3 shows or hides the frames a second on the top line, on every\n"
    "      screen.\n"
    "mouse: wheel zooms, dragging moves, clicking a creature follows it,\n"
    "       clicking bare ground lets go. On the panel, clicking \"top hunter\",\n"
    "       \"oldest\" or the largest family's body follows that creature.\n"
    "       Every button (the bar along the bottom, the boxes along the top,\n"
    "       the menus and the card) presses a key, which its hover label names.\n";

/* What the title line, the weather's fade and the frame's bookkeeping read
 * of the world: a handful of numbers, taken from a->sim while it is this
 * thread's, or from the glance while the ancestors' thread has it. */
typedef struct {
    uint64_t tick;
    int ticks_per_year;
    int animals;
    bool over; /* sim_is_over */
    Weather weather;
} WorldTop;

/*
 * Everything the prelude's screen shows of the world while the world is on
 * the ancestors' thread (preludethread.h): filled there by glance_fill after
 * each tick, copied here under its lock. Plain values and no pointers into
 * the world, so nothing read from it can change while it is drawn. About
 * 1.5 KB, copied once a frame.
 */
typedef struct {
    WorldTop top;
    PanelFacts panel;
    /* The largest family and its strip (family_largest, family_strip). */
    uint32_t lineage;
    int strip_n;
    FamilySample strip[FAMILY_STRIP];
} Glance;

/* Everything a frame needs, passed through platform_run as a void *. */
typedef struct {
    Sim sim;
    Scene scene;
    Families families;
    Canvas canvas;
    Camera camera;
    Layout layout;
    Inspect inspect;
    WatchSelection selection;
    WatchPendingDeath death;
    /* The starred animals and families (watch.h) of the world shown, and of
     * the other branch while split: each branch keeps its own, as with the
     * notices. Saved beside the world (watch_store.h). */
    WatchFavourites favourites, other_favourites;
    /* A subject a skip lost (it died during the skip): kept until the skip's
     * summary closes, then offered as a death once (update_following). */
    WatchSelection skip_lost;
    /* The death's words, and the event they are made from (death_words), kept
     * so that a change of language can make them again. */
    LifeEvent death_event;
    bool death_told; /* how it died is known: death_event says it */
    char death_caption[200], death_how[200];
    bool children_open;
    int child_page, child_focus;
    int child_rows_cached, child_page_cached;
    uint32_t child_parent_cached;
    uint64_t child_tick_cached;
    WatchChildPage child_cache;
    WatchFavouriteResult family_cache;
    StoryWatchDraw shown_watch;
    WatchAnimalId pressed_parent, pressed_child;
    /* The Favourites panel (favourites.h): open or not, its page and the row
     * Enter acts on, and what the last frame drew of it (shown_fav), which a
     * button press checks against. The panel stays open, hidden, while a
     * Story opened from it is up, so Esc comes back to the same page.
     * fav_rows: every favourite resolved in list order, read again at most
     * every FAV_REFRESH_MS of a moving world (or at once, fav_valid false). */
    bool favourites_open;
    int fav_page, fav_focus;
    FavPanelDraw shown_fav;
    FavRow fav_rows[WATCH_FAVOURITE_MAX];
    int fav_rows_n;
    bool fav_valid;
    uint64_t fav_tick, fav_ms;
    LifePage page;     /* the L page, drawn over the world while open */
    /* The followed animal's story, kept while it lives and read once a tick,
     * so a death the chronicle never recorded still opens a story. */
    LifePage kept_story;
    uint64_t kept_tick;
    LifePage death_story; /* kept_story as it was when the subject died */
    /* The dead animal's body as it fell, made from death.body (when that is
     * kept), for the death card's picture, its life line and the body lying
     * in the pool of light; and the level it lies on. Without one (its fall
     * not in the pool's ring, nor in the save), its family's sample stands
     * in. */
    Creature death_body;
    /* Whoever killed it, when that animal lived as the death was told. */
    WatchKiller death_killer;
    int death_spot_level;
    /* When the death card first showed, on the window's clock (last_ms), for
     * its short entrance; death_card_up while it shows. */
    uint64_t death_card_since;
    bool death_card_up;
    /* Rare things as they happen (notices.h): for the world shown, and for
     * the other branch while split. The screen's, not the world's. */
    Notices notices, other_notices;
    /* What the achievements watch for (achieve.h), a world each as the
     * notices, and those already told of since the program started. */
    AchieveWatch achieve, other_achieve;
    uint32_t earned;
    /* The card's look for a partner of the followed animal's kind, kept
     * between frames so its line holds steady (partners.h). */
    PartnersWatch partners;
    bool notices_open; /* the e list, drawn over the world */
    const Options *opt;
    Rng seed_source;
    int speed;
    int ticks_due; /* ticks owed, in thirtieths, as in the terminal program */
    /* What a tick of the shown world has been costing, in microseconds, a
     * running average: whether one more still fits in the frame. */
    uint64_t tick_us;
    /* When this frame began, the ticks' share of it, and a running average
     * of the frame's other work, all in microseconds of platform_now_us. */
    uint64_t frame_start_us, ticks_spent_us, rest_us;
    /* The ticks the shown world really ran over the last whole second, and
     * the count and start of the second under way; ticks_rate is 0 until a
     * second has been counted. */
    int ticks_rate, rate_ticks;
    uint64_t rate_start_ms;
    /* The speed the rate is being counted at, and when ticks last ran: a new
     * speed, or a gap (paused, a menu, a skip), starts the count afresh. */
    int rate_speed;
    uint64_t rate_last_ms;
    bool paused, running, failed;
    bool redraw;    /* while paused: something happened that would show */
    int last_ambient; /* the scenery's step in the last frame drawn, paused or running */
    bool pressed;  /* the left button went down over the world */
    bool dragging; /* and has moved far enough not to be a click */
    int press_x, press_y;
    int mouse_x, mouse_y;
    long frames_done;
    /* --until: the moment waited for after --frames (UNTIL_NONE: none), and
     * whether this frame's notices told of a giant. */
    int until;
    /* With --until fight, seafight, skyfight or fall followed by ":NAME":
     * the SPECIES_ value the moment must be about (the one hit, or the body
     * that fell), any habitat; -1 for any species. */
    int until_species;
    bool giant_told;
    /* When giant_told: how many places back from the newest the giant's
     * notice is (another notice of the same check may be newer). */
    uint32_t giant_back;
    /* The same for a new kind's notice, for --until newkind. */
    bool kind_told;
    uint32_t kind_back;
    bool until_missed; /* waited UNTIL_MAX_FRAMES and it never came */
    /* --after: the frame count to stop at, set when --until's moment came;
     * 0 while there is none. */
    long stop_at;
    /* --record: the open file every frame is written to; NULL when not
     * recording. record_failed: a write went wrong, said once on leaving. */
    FILE *record;
    bool record_failed;
    int notice_frames;
    char notice[400];
    bool save_available; /* checked on startup and when opening World */
    uint64_t body_ms;  /* a clock that stops while paused */
    uint64_t last_ms;
    /* A new world's ancestors evolving, shown fast-forwarded (app.h), and how
     * many years each new world gets. */
    Prelude prelude;
    int prelude_years;
    /* The ancestors' ticks on a thread of their own (preludethread.h). While
     * prelude_thread.away, a->sim and a->families are that thread's, and
     * the screen draws from glance, the last one it published. */
    PreludeThread prelude_thread;
    Glance glance;
    /* The mode, Documentary or Sandbox, and the Sandbox menus (sandbox.h).
     * The screen's, not the world's: never saved. */
    Sandbox sandbox;
    /* A world split in two (branch.h): a->sim is always the one on screen,
     * branches.other the one behind it. keep_asked: x was pressed once while
     * split, and a second x keeps the world shown. */
    Branches branches;
    bool keep_asked;
    /* The question before this world ends (ask.h): open or not, what for, and
     * whether the last frame drew it, since Enter answers only a question that
     * has been seen. While it is open the world waits (time_held). ask_line is
     * its second line: what would be lost, or why the save asked for failed.
     * ask_can_save: whether it offers to save this world first. */
    bool asking, ask_shown, ask_can_save;
    AskFor ask_for;
    char ask_line[480]; /* a notice (400) and "Could not save: " */
    /* The world d or o will open, read before the question about it. */
    NextWorld next;
    /* Quitting with --save failed to write it: the next yes quits anyway. */
    bool leave_unsaved;
    bool left_saved; /* the --save file is written: app_leave need not */
    /* The look-ahead camera (lookahead.h): a copy a season ahead, stepped on
     * a thread of its own (lookthread.h), and whether the camera may pick who
     * to follow. On by default in Documentary, off in Sandbox; f switches it.
     * idle_frames counts frames with no key or mouse; look_now asks for a
     * pick at once (the followed creature died). */
    LookThread look;
    /* The shown world's ticks on a thread of their own (tickthread.h). The
     * screen reads the world only through its shown snapshot (view, below);
     * a->sim itself is this thread's only while it is not away, and every
     * change to it is followed by world_changed. */
    TickThread tick;
    bool look_on;
    bool look_now;
    /* The camera's last two reasons (LookReason), newest first, so its next
     * pick leans to something else. 0 is LOOK_QUIET, a fine start. */
    int look_last[2];
    /* Whether the camera's last hunt pick was a dive or a hunt at sea, so the
     * next hunt pick alternates (lookahead_pick). false, "no hunt pick yet",
     * is the start: the static App starts as zeros, and forget_old_world sets
     * it again for a new world. */
    bool look_sea_sky_last;
    /* The camera's own last pick and the world's tick when it was made, so it
     * may pick again once that life has been quiet for a while
     * (lookahead_repick_due); a creature the player chose is never left. */
    uint32_t look_id;
    uint64_t look_picked_at;
    /* The followed animal died by wounds: the camera stays on its falling
     * body until the fall is over (the longer fights plan, Task 6), and only
     * then may it pick again. fall_watch is that animal's id. */
    bool fall_watching;
    uint32_t fall_watch;
    int idle_frames;
    /* j, the next interesting animal (jump, below). It is picked from the same
     * copy of the world as the camera's, which takes a moment to make when the
     * camera is off: jump_wait counts down the frames j still waits for it, 0
     * when j is not waiting. jump_card: j was pressed on a death card.
     * jump_keep: frames the copy is kept after a pick, so the next j is quick.
     * jump_past: whom j passed over or chose lately, the newest at
     * jump_past[(jump_past_n - 1) % JUMP_PAST], so it does not go back and
     * forth between two. */
    int jump_wait, jump_keep;
    bool jump_card;
    uint32_t jump_past[JUMP_PAST];
    uint32_t jump_past_n;
    /* Documentary telling the followed life (the meaningful lives plan, A5).
     * told_id and told_events: whose events have been told, up to which;
     * lapse_from: the speed before a time-lapse through the followed one's
     * sleep, -1 for none; zoom_auto_from: the zoom before the camera came in
     * close on a fight, -1 for none, and calm_frames since it ended; dull_ticks:
     * ticks the camera's pick has idled awake, counted at dull_tick. */
    uint32_t told_id, told_events;
    int lapse_from;
    int zoom_auto_from;
    int calm_frames;
    uint32_t dull_ticks;
    uint64_t dull_tick;
    /* The families of the camera's recent picks, newest at
     * look_families[(look_families_n - 1) % DOC_FAMILIES], to come back to. */
    uint32_t look_families[DOC_FAMILIES];
    uint32_t look_families_n;
    /* A new pick is first seen from one zoom further out (an establishing
     * shot), then the zoom it had: establish_from, -1 for none, for
     * establish_frames more frames. */
    int establish_from;
    int establish_frames;
    bool keys_open; /* the ? page, every key, drawn over the world */
    /* v: the two branches side by side, while split; it opens by itself when
     * a skip ends while split. was_skipping: a skip was running last frame. */
    bool compare_open;
    bool was_skipping;
    /* Sound (sound_out.h): its box open or not, the row the arrow keys change,
     * how many buttons were pressed, and the share of the view that is water,
     * looked at again every WATER_LOOK_MS. */
    SoundOut sound;
    bool sound_open;
    int sound_row;
    uint32_t button_clicks;
    float water_share;
    uint64_t water_ms;
    /* The language box (the language itself is lang.h's): open or not, whether a
     * choice is kept for the next sitting, and the row Enter
     * chooses. Not kept in a file while there is only one to choose. */
    bool language_open, language_kept;
    int language_row;
    Playlog playlog; /* counted always, written only with --playlog */
    FrameLog frame_log; /* off unless --frame-log */
    /* The panel's facts as last counted from the world (panel_now), and what
     * they were counted from. Counting them walks every creature and every
     * cell, about half a millisecond at Far on a crowded world, yet they can
     * only change with a tick, a new world or something the player did
     * (input_serial counts every event and pretend key). */
    PanelFacts panel_cache;
    bool panel_valid;
    uint64_t panel_tick, panel_seed;
    int panel_count;
    uint32_t panel_refused;
    unsigned long input_serial, panel_serial;
    /* The one-time hints already given this run, as HINT_ bits: each is said
     * once, the first time it would help. */
    unsigned hints;
    /* The buttons (ui.h): where the last frame drew them, the mouse over them.
     * world_menu_open: the world button's small menu is showing. */
    Ui ui;
    bool world_menu_open;
    /* The weather drawn over the map (weather_fx.h): how strong, 0..1, the
     * last event's kind, so its fade-out still draws it after it ends, and
     * the effect's own clock, at half speed while paused. */
    float weather_fx;
    int weather_fx_kind;
    uint64_t weather_fx_ms;
    /* The frames-a-second counter (fps.h): always measuring, drawn on the top
     * line only while fps_on (F3, or --fps at the start). Off by default, so
     * screenshots, the trailer and the pinned pictures never show it. */
    FpsMeter fps;
    bool fps_on;
    /* The levels (levels.h): the one shown is a->camera.level; this holds
     * whether a level key won over the followed animal's level, and the fade
     * of a camera's cut between levels. */
    LevelFollow levels;
    /* Whom this window last told the world it follows (actions_follow), or
     * FOLLOW_UNSENT when the world on screen is new and has not been told. */
    uint32_t follow_sent;
} App;

/* App.follow_sent before the shown world has been told anything: no id, and
 * not NOBODY_FOLLOWED either, so the next frame tells it. */
#define FOLLOW_UNSENT (UINT32_MAX - 1u)

static WorldTop top_of(const Sim *s)
{
    return (WorldTop){.tick = s->tick,
                      .ticks_per_year = s->set.ticks_per_year,
                      .animals = s->pool.count,
                      .over = sim_is_over(s),
                      .weather = s->weather};
}

/*
 * The glance (Glance, above): run by the ancestors' thread after each tick,
 * while the world is its alone, and once on this thread when the world is
 * given. ctx is a->families, whose look every FAMILY_PASS_TICKS runs here
 * too, so the family strip goes on growing through the ancestors' years as
 * it did when they ran on this thread. The function pointer type,
 * PreludeGlanceFn, is why ctx and out come as void *.
 */
static void glance_fill(void *ctx, const Sim *s, void *out)
{
    Families *f = ctx;
    Glance *g = out;
    family_update(f, s);
    g->top = top_of(s);
    panel_facts(s, &g->panel);
    g->lineage = family_largest(f, s);
    g->strip_n = family_strip(f, g->lineage, g->strip);
}

/* Whether the world is on the ancestors' thread now. Only this thread
 * changes away, so it reads it without the lock. */
static bool world_away(const App *a)
{
    return a->prelude_thread.away;
}

/* The world as the screen reads it this frame: the shown snapshot
 * (tickthread.h), a copy of the world after its last tick shown. Never the
 * world itself, which may be ticking on the world's own thread meanwhile. */
static const Sim *screen_world(const App *a)
{
    return tickthread_view(&a->tick);
}

/* The world's top numbers, from wherever they may be read this frame. */
static WorldTop world_top(const App *a)
{
    return world_away(a) ? a->glance.top : top_of(screen_world(a));
}

/* The world back from the ancestors' thread, before anything that reads or
 * changes it: a key, a click, a quit. Waits for the tick under way, at most
 * one. The prelude stays on unless that tick was its last; the next frame
 * gives the world back to the thread if nothing then needs it here. */
static void world_changed(App *a, bool whole);

static void take_world(App *a)
{
    if (!world_away(a)) {
        return;
    }
    preludethread_take(&a->prelude_thread);
    app_prelude_settle(&a->prelude, &a->sim);
    world_changed(a, false); /* its ticks ran there: the snapshot catches up */
}


/* The shown world moved on by moved ticks: those are owed no longer. */
static void shown_moved(App *a, uint64_t moved)
{
    /* Compared before subtracting: ticks_due is an int, and moved is never
     * more than a frame's few ticks, but a claim may show one more. */
    uint64_t owed = (uint64_t)a->ticks_due;
    uint64_t paid = moved * FRAMES_PER_SECOND;
    a->ticks_due = paid >= owed ? 0 : (int)(owed - paid);
}

/* After this thread changed the world (or took it back changed): the shown
 * snapshot filled again from it. whole: what a plain fill takes as fixed may
 * have changed (snapshot_whole). */
static void world_changed(App *a, bool whole)
{
    if (whole) {
        a->follow_sent = FOLLOW_UNSENT; /* another world: tell it afresh */
    }
    uint64_t before = screen_world(a)->tick;
    if (!tickthread_refresh(&a->tick, whole)) {
        platform_error("out of memory for the picture of the world");
        a->failed = true;
        a->running = false;
        return;
    }
    if (screen_world(a)->tick > before) {
        shown_moved(a, screen_world(a)->tick - before);
    }
}

/* The world itself, on this thread: back from the ancestors' thread and from
 * the world's own thread (waiting for the tick under way, at most one), and
 * the shown snapshot brought level with it, so what this thread reads and
 * what the screen shows are the same world. For whatever needs the world
 * itself: a change to it, a save, a code, a split, the camera's copy. */
static void claim_world(App *a)
{
    take_world(a);
    tickthread_take(&a->tick);
    if (screen_world(a)->tick != a->sim.tick) {
        world_changed(a, false);
    }
}

static void apply_window_size(App *a, int w, int h)
{
    /* If memory runs out the old canvas stays, and is simply stretched. */
    if (canvas_resize(&a->canvas, w, h)) {
        scene_layout(&a->layout, w, h);
        camera_resize(&a->camera, a->layout.view_w, a->layout.view_h);
    }
}

/* True when this window pixel is on the world's part of the window. */
static bool over_view(const App *a, int x, int y)
{
    const Layout *l = &a->layout;
    return x >= l->view_x && x < l->view_x + l->view_w && y >= l->view_y &&
           y < l->view_y + l->view_h;
}

static bool manual_death(const App *a)
{
    return a->death.subject.animal.present &&
           a->death.subject.origin == WATCH_FOLLOW_PLAYER;
}

/* Whether something the player opened hides the map's middle, where the death
 * card goes: a Sandbox menu, a skip or its summary, the ? page. The card then
 * waits until that is closed. */
static bool card_covered(const App *a)
{
    return a->sandbox.menu != SANDBOX_MENU_NONE || sandbox_skipping(&a->sandbox) ||
           a->keys_open;
}

/* Whether a death's card holds the world: once the fall has been seen, and
 * only while the card can be seen too. Held under an open menu, the animals
 * stood still with nothing on screen to say why, and m, which a menu takes
 * like every key, did nothing (the owner's report, 2026-12-23). */
static bool death_holds(const App *a)
{
    return manual_death(a) && !a->fall_watching && !card_covered(a);
}

static bool time_held(const App *a)
{
    return a->paused || a->asking || death_holds(a);
}

static void release_follow(App *a)
{
    inspect_stop(&a->inspect);
    a->selection = (WatchSelection){0};
    a->fall_watching = false;
    a->jump_wait = 0; /* letting go takes back a j still waiting */
}

static void close_children(App *a)
{
    a->children_open = false;
    a->child_page = 0;
    a->child_focus = 0;
}

static void clear_death(App *a)
{
    a->death = (WatchPendingDeath){0};
    a->death_killer = (WatchKiller){0};
    a->death_card_up = false;
    close_children(a);
}

static void close_story(App *a)
{
    life_page_close(&a->page);
    close_children(a);
}

static void reset_watch_ui(App *a)
{
    clear_death(a);
    close_story(a);
    a->shown_watch = (StoryWatchDraw){0};
    a->pressed_parent.present = a->pressed_child.present = false;
    a->ui.down_key = UI_NONE;
    a->pressed = a->dragging = false;
    a->child_rows_cached = 0;
    a->kept_story = (LifePage){0};
    a->death_story = (LifePage){0};
    a->skip_lost = (WatchSelection){0};
}

static bool story_is_death(const App *a)
{
    return a->page.open && a->death.subject.animal.present &&
           a->page.id == a->death.subject.animal.id;
}

/* Panning means looking elsewhere, which following would undo next frame. */
static void pan(App *a, int dx, int dy)
{
    if (manual_death(a)) {
        return;
    }
    release_follow(a);
    camera_pan(&a->camera, dx, dy);
}

/* True when the world under view pixel (sx, sy) is water, deep or shallow:
 * where a wheel tick in at Close dives. */
static bool water_under(const App *a, int sx, int sy)
{
    if (!camera_on_world(&a->camera, sx, sy)) {
        return false;
    }
    float wx, wy;
    camera_to_world(&a->camera, sx, sy, &wx, &wy);
    const World *w = &screen_world(a)->world;
    /* wx and wy are inside the world, never negative: (int) rounds down. */
    int terrain = w->terrain[(int)wy * w->w + (int)wx];
    return terrain == TERRAIN_WATER || terrain == TERRAIN_SHALLOW;
}

/* The wheel or ] and [, steps closer (negative: further), at view pixel
 * (sx, sy): past Close over water it dives, and from underwater at Close it
 * comes up (levels.h); otherwise it zooms. */
static void zoom_or_dive(App *a, int steps, int sx, int sy)
{
    a->zoom_auto_from = -1; /* the player's zoom stays */
    a->establish_from = -1;
    take_world(a); /* water_under reads the map */
    if (levels_dive(&a->camera, steps, water_under(a, sx, sy))) {
        levels_dived(&a->levels, a->inspect.following);
        return;
    }
    camera_zoom(&a->camera, steps, sx, sy);
}

/* A level key: one level up (dir -1) or down (+1), stopping at the ends. */
static void level_key(App *a, int dir)
{
    levels_key(&a->levels, &a->camera, dir, a->inspect.following);
}

/* The achievements in got are earned: each is told once a run, to the content
 * pack, and with --earned on a line of its own (achieve.h). */
static void earn(App *a, uint32_t got)
{
    achieve_tell(&a->earned, got, content_get()->earned, a->opt->earned ? stdout : NULL);
}

static int notice_box(const App *a, int *x, int *y, int *w, int *h);
static void follow_notice(App *a, const Notice *x);
/* Declared here, defined further down: the new-world functions use it. */
static void say(App *a, const char *text, int frames);
static void end_lapse(App *a);

static void select_follow(App *a, int slot, WatchFollowOrigin origin)
{
    const Sim *s = screen_world(a);
    const Creature *c = &s->pool.items[slot];
    inspect_follow(&a->inspect, s, slot);
    a->selection = (WatchSelection){
        .animal = {.present = true, .id = c->id},
        .last_lineage = c->lineage,
        .origin = origin,
    };
    a->fall_watching = false;
}

static void player_select(App *a, int slot, bool cut)
{
    if (manual_death(a)) {
        a->ticks_due = 0;
    }
    clear_death(a);
    a->look_now = false;
    a->jump_wait = 0;
    /* A deliberate follow is the end of choosing: the Favourites panel,
     * waiting behind a Story opened from it, does not come back over the
     * animal now followed. */
    a->favourites_open = false;
    a->fav_focus = 0;
    if (cut) {
        a->levels.cut_next = true;
        a->levels.cut_level = -1;
    }
    select_follow(a, slot, WATCH_FOLLOW_PLAYER);
    playlog_follow(&a->playlog, platform_now_ms());
}

static void click(App *a, int x, int y)
{
    playlog_click(&a->playlog);
    if (manual_death(a)) {
        return;
    }
    take_world(a); /* what is under the click is in the world */
    /* The pages and menus over the map are buttons now (ui.h): a click on
     * one never gets here, so whatever is under this point is the world. */
    int sx = x - a->layout.view_x;
    int sy = y - a->layout.view_y;
    if (!camera_on_world(&a->camera, sx, sy)) {
        release_follow(a);
        return;
    }
    float wx, wy;
    camera_to_world(&a->camera, sx, sy, &wx, &wy);
    Inspect picked = {0};
    scene_click(&picked, screen_world(a), wx, wy);
    int slot = picked.following ? life_find_slot(screen_world(a), picked.id) : -1;
    if (slot < 0) {
        release_follow(a);
        return;
    }
    player_select(a, slot, false);
    if ((a->hints & HINT_FOLLOW) == 0 && inspect_creature(&a->inspect, screen_world(a)) != NULL) {
        a->hints |= HINT_FOLLOW;
#ifdef VEREDAS_DEMO
        bool can_give = false; /* the demo has weather only */
#else
        bool can_give = a->sandbox.on;
#endif
        say(a, can_give ? T(ITS_CARD_IS_ON_THE_RIGHT_STORY)
                        : T(ITS_CARD_IS_ON_THE_RIGHT_STORY_AND),
            3 * NOTICE_FRAMES);
    }
}

/* A click on one of the world panel's lines: follow who it names. */
static void follow_from_panel(App *a, int key)
{
    int slot;
    switch (key) {
    case UI_KEY_FOLLOW_TOP_HUNTER:
        slot = inspect_highest_level(screen_world(a));
        break;
    case UI_KEY_FOLLOW_OLDEST:
        slot = inspect_oldest(screen_world(a));
        break;
    default: /* UI_KEY_FOLLOW_LARGEST_FAMILY */
        slot = inspect_largest_of_family(screen_world(a),
                                         family_largest(&a->families, screen_world(a)));
        break;
    }
    if (slot >= 0) {
        player_select(a, slot, false);
    } else {
        say(a, T(NOBODY_TO_FOLLOW), NOTICE_FRAMES);
    }
}

/* Closes the question, if one is open, and drops the world it was about to
 * open. */
static void close_ask(App *a)
{
    a->asking = a->ask_shown = false;
    a->leave_unsaved = false;
    if (a->next.ready) {
        sim_free(&a->next.world);
        a->next.ready = false;
    }
}

/* Everything on the screen that was about the old world, made fresh for a new
 * one in a->sim: the drawing, the followed creature, the pages, the menus, the
 * branch and the look-ahead copy. */
static void forget_old_world(App *a)
{
    a->panel_valid = false;
    scene_reset(&a->scene);
    release_follow(a);
    /* Ids start again in a new world: an old id would name a stranger. */
    reset_watch_ui(a);
    a->favourites = (WatchFavourites){0};
    a->other_favourites = (WatchFavourites){0};
    a->favourites_open = false;
    a->fav_page = a->fav_focus = 0;
    a->fav_valid = false;
    a->look_now = false;
    notices_reset(&a->notices);
    a->achieve = (AchieveWatch){0};
    a->other_achieve = (AchieveWatch){0};
    a->notices_open = false;
    family_reset(&a->families);
    a->ticks_due = 0;
    /* A menu or a summary was about the old world. */
    a->sandbox.menu = SANDBOX_MENU_NONE;
    a->world_menu_open = false;
    skip_free(&a->sandbox.skip);
    /* r replaces the world on screen; its other branch goes with it. */
    branch_free(&a->branches);
    a->keep_asked = false;
    close_ask(a);
    a->compare_open = false;
    sandbox_weather_forget(&a->sandbox);
    /* The copy was of the old world; the new one gets picked for at once.
     * Waits for the worker's step, at most one tick. */
    lookthread_reset(&a->look, a->look.look.lead);
    a->idle_frames = LOOK_IDLE_FRAMES;
    a->look_id = LOOKAHEAD_NOBODY;
    a->look_sea_sky_last = false; /* a new watch: no hunt pick yet */
    end_lapse(a);
    /* Back to the player's zoom from any the camera chose. */
    if (a->establish_from >= 0) {
        a->camera.zoom = a->establish_from;
    } else if (a->zoom_auto_from >= 0) {
        a->camera.zoom = a->zoom_auto_from;
    }
    a->zoom_auto_from = -1;
    a->establish_from = -1;
    a->dull_ticks = 0;
    a->look_families_n = 0; /* families of another world */
    a->jump_keep = 0;
    a->jump_past_n = 0;
    /* Nobody followed any more; the level shown stays. */
    levels_follow_init(&a->levels);
}

/* Builds a->sim again from seed with its own settings, and starts its
 * ancestors. */
static void start_world(App *a, uint64_t seed)
{
    if (!sim_reseed(&a->sim, seed)) {
        a->failed = true; /* the brain could not be reopened */
        a->running = false;
        return;
    }
    forget_old_world(a);
    app_prelude_start(&a->prelude, &a->sim, a->prelude_years);
    if (a->opt->frames > 0) {
        app_prelude_finish(&a->prelude, &a->sim); /* as at the start */
    }
    world_changed(a, true);
}

static void new_world(App *a)
{
    start_world(a, rng_next(&a->seed_source));
}

/* Whether the branch behind the one on screen is there and alive. */
static bool other_lives(const App *a)
{
    return a->branches.split && !sim_is_over(&a->branches.other);
}

/* Whether there is anything on screen to lose. Not on the ancestors' screen,
 * and not once the world has died out, unless it is one of two branches and
 * the other still lives. */
static bool world_to_lose(const App *a)
{
    return !a->prelude.active && (!sim_is_over(screen_world(a)) || other_lives(a));
}

/* The question's second line as it opens: what going on would cost. Every one
 * fits a window 480 pixels wide. */
static const char *ask_first_line(const App *a, AskFor what)
{
    bool save_file = a->opt->save_path != NULL;
    if (PLATFORM_IS_PAGE) {
        return T(ITS_TIME_SO_FAR_IS_LOST);
    }
    if (what == ASK_CONTINUE && save_file) {
        return T(SAVING_FIRST_IS_OFF_IT_WOULD_REPLACE);
    }
    if (sim_is_over(screen_world(a)) && other_lives(a)) {
        return T(THIS_BRANCH_HAS_DIED_OUT_THE_OTHER);
    }
    if (what == ASK_QUIT && save_file) {
        return T(THE_BRANCH_SHOWN_GETS_SAVED_THE_OTHER);
    }
    if ((what == ASK_CODE || what == ASK_NEW_WORLD) && save_file) {
        return T(QUITTING_LATER_SAVES_THE_NEW_WORLD_OVER);
    }
    if (a->branches.split) {
        return T(SAVING_KEEPS_ONLY_THE_BRANCH_SHOWN);
    }
    return T(ANY_TIME_YOU_HAVE_NOT_SAVED_IS);
}

/* Opens the question about what; one already open is replaced. */
static void open_ask(App *a, AskFor what)
{
    a->asking = true;
    a->ask_shown = false;
    a->ask_for = what;
    /* With --save, d would open the very file s writes, and quitting writes
     * it anyway. */
    a->ask_can_save = !PLATFORM_IS_PAGE &&
                      !(a->opt->save_path != NULL &&
                        (what == ASK_CONTINUE || what == ASK_QUIT));
    utf8_copy(a->ask_line, sizeof(a->ask_line), ask_first_line(a, what));
    a->world_menu_open = false;
    /* A press or drag under way on the map ends here. */
    a->pressed = a->dragging = false;
    a->ui.down_key = UI_NONE;
    a->redraw = true;
}

/* r, and n once the world shown has died out: the question first, when there
 * is a world to lose; else the next starts at once. */
static void ask_new_world(App *a)
{
    if (world_to_lose(a)) {
        open_ask(a, ASK_NEW_WORLD);
    } else {
        new_world(a);
    }
}

/* The shown world's ticks owed this frame, within what the frame has left
 * (FRAME_TARGET_US): at least one, so the world always moves, and then more
 * only while the next is expected to fit. What does not fit waits for the
 * next frame, but no more than a frame's worth is kept waiting: a world that
 * cannot keep up runs slower than asked, rather than ever further behind. */
static void after_ticks(App *a, int ran);

static void run_due_ticks(App *a)
{
    bool budgeted = a->opt->frames == 0;
    uint64_t start = platform_now_us();
    /* The frame's end, less its other work. Unsigned: a frame whose other
     * work alone fills it leaves the deadline at its start. */
    uint64_t room = a->rest_us < FRAME_TARGET_US ? FRAME_TARGET_US - a->rest_us : 0;
    uint64_t deadline = a->frame_start_us + room;
    int ran = 0;
    /* Checked on every tick: at high speed a frame runs several, and the
     * world may end during the first. */
    while (a->ticks_due >= FRAMES_PER_SECOND && !sim_is_over(&a->sim)) {
        uint64_t before = platform_now_us();
        if (budgeted && ran > 0 && before + a->tick_us > deadline) {
            break;
        }
        sim_step(&a->sim);
        a->ticks_due -= FRAMES_PER_SECOND;
        ran++;
        uint64_t took = platform_now_us() - before;
        /* A quarter of each new tick: steady, yet a crowding world shows
         * within a few frames. */
        a->tick_us = a->tick_us == 0 ? took : (3u * a->tick_us + took) / 4u;
    }
    a->ticks_spent_us = platform_now_us() - start;
    if (ran > 0) {
        world_changed(a, false);
    }
    after_ticks(a, ran);
}

/* After a frame's ticks, run here or shown from the world's thread: what is
 * still owed is cut to a frame's worth, and the real rate is counted. */
static void after_ticks(App *a, int ran)
{
    /* A frame's worth on top of the part of a tick on its way: at 2 a second
     * the part alone takes 15 frames to grow into a tick, and must not be
     * cut. */
    int keep = APP_SPEEDS[a->speed] + FRAMES_PER_SECOND - 1;
    if (a->ticks_due > keep) {
        a->ticks_due = keep;
    }
    /* The real rate, counted over whole seconds of wall clock. */
    uint64_t now = platform_now_ms();
    if (a->rate_speed != a->speed || now - a->rate_last_ms > 250u) {
        a->rate_speed = a->speed;
        a->ticks_rate = 0;
        a->rate_ticks = 0;
        a->rate_start_ms = 0;
    }
    a->rate_last_ms = now;
    a->rate_ticks += ran;
    if (a->rate_start_ms == 0) {
        a->rate_start_ms = now;
    } else if (now - a->rate_start_ms >= 1000u) {
        a->ticks_rate = (int)((uint64_t)a->rate_ticks * 1000u / (now - a->rate_start_ms));
        a->rate_ticks = 0;
        a->rate_start_ms = now;
    }
}

/* How far the drawing is into the next tick, 0 to just under 1. A world that
 * is behind owes more than a tick; it is drawn as far as a tick goes. */
static float tick_fraction(const App *a)
{
    int due = a->ticks_due < FRAMES_PER_SECOND ? a->ticks_due : FRAMES_PER_SECOND - 1;
    return (float)due / (float)FRAMES_PER_SECOND;
}

/* The setup screen's Enter: the same seed again, with its settings, so the
 * new start can be told apart from the old by the settings alone. */
static void restart_with_setup(App *a)
{
    bool first = a->prelude.active; /* the setup screen held the start */
    sandbox_setup_apply(&a->sandbox, &a->sim.set);
    start_world(a, a->sim.seed);
    say(a, first ? T(THE_WORLD_STARTS_WITH_THE_BODIES_NEW)
                 : T(A_NEW_START_THE_SAME_SEED_WITH),
        2 * NOTICE_FRAMES);
}

/* Where a copied world code is also printed: in a terminal, except in the
 * browser (no terminal) and on Windows (its clipboard keeps the text after
 * veredas closes, and the window program may have no terminal). A plain 0 or 1,
 * so it works both in #if and as a value in C. */
#if defined(__EMSCRIPTEN__) || defined(_WIN32)
#define CODE_IN_TERMINAL 0
#else
#define CODE_IN_TERMINAL 1
#endif

/*
 * In the browser, c copies a link to this page with the code in it: whoever
 * opens the link sees the world replayed (web/shell.html hands the code= field
 * to --code). Returns the link as a new string, or NULL outside a browser or
 * when memory ran out; then the bare code is copied.
 */
static char *page_link(const char *code)
{
    char *address = platform_page_address();
    if (address == NULL) {
        return NULL;
    }
    /* "?" and the field's name, then the code; + 2 for the '?' and the '\0'. */
    size_t room = strlen(address) + strlen(WORLDCODE_LINK_FIELD) + strlen(code) + 2;
    char *link = malloc(room);
    if (link != NULL) {
        snprintf(link, room, "%s?%s%s", address, WORLDCODE_LINK_FIELD, code);
    }
    free(address);
    return link;
}

/* c: the world shown, as a code on the clipboard (a link in the browser). */
static void copy_code(App *a)
{
    char *text = NULL;
    if (!worldcode_write(&a->sim, &text)) {
        say(a, T(NO_MEMORY_LEFT_TO_MAKE_THE_WORLD), NOTICE_FRAMES);
        return;
    }
    char *link = page_link(text);
    if (link != NULL) {
        if (platform_clipboard_set(link)) {
            say(a, T(LINK_TO_THIS_WORLD_COPIED_WHOEVER_OPENS),
                2 * NOTICE_FRAMES);
        } else {
            say(a, T(COULD_NOT_PUT_THE_LINK_ON_THE), NOTICE_FRAMES);
        }
        free(link);
        free(text);
        return;
    }
    /* Also in the terminal veredas was started from. On Linux with X11 the
     * clipboard is not a store: the program that copied keeps the text and
     * hands it over when another one pastes, so without a clipboard manager
     * the code is gone once veredas closes. The printed line stays. And in a
     * --frames run (a test or a screenshot) on every system, Windows too,
     * so the window smoke test can read the code back. fflush: stdout into
     * a pipe or file is written in blocks, and this line should be there at
     * once. */
    if (CODE_IN_TERMINAL || a->opt->frames > 0) {
        printf("world code: %s\n", text);
        fflush(stdout);
    }
    if (platform_clipboard_set(text)) {
        char line[200];
        if (CODE_IN_TERMINAL) {
            lang_write(line, sizeof(line), WORLD_CODE_COPIED_N_CHARACTERS_ALSO_IN,
                       strlen(text));
        } else {
            lang_write(line, sizeof(line), WORLD_CODE_COPIED_N_CHARACTERS_O_OPENS,
                       strlen(text));
        }
        say(a, line, 2 * NOTICE_FRAMES);
    } else {
        say(a, CODE_IN_TERMINAL ? T(COULD_NOT_USE_THE_CLIPBOARD_THE_WORLD)
                                : T(COULD_NOT_PUT_THE_WORLD_CODE_ON),
            NOTICE_FRAMES);
    }
    free(text);
}

/*
 * The browser demo's memory is fixed at 128 MB, and it holds two worlds (the
 * one shown and the look-ahead copy), the drawing and, while a copy is made,
 * the copy's bytes. A world's size is mostly its creature pool: every slot is
 * kept whether a creature is in it or not, about 4.5 kB each, so the pool, not
 * the map, is what the demo cuts. Measured on a 192 by 108 world after three
 * years: 15.4 MB a world, 28.9 MB of drawing, about 60 MB in all (8,000 slots
 * would be 37 MB a world and 106 MB in all). The demo opens a code only up to
 * these. On 2026-11-21 the picture cache (sprite.h) doubled, 13.6 MB more of
 * drawing, which the browser takes in full: about 74 MB in all, worked out,
 * not measured.
 */
#ifdef VEREDAS_DEMO
#define DEMO_POOL_CAPACITY 3000
#define CODE_MAX_CELLS (DEFAULT_WORLD_W * DEFAULT_WORLD_H)
#define CODE_MAX_POOL DEMO_POOL_CAPACITY
#else
#define CODE_MAX_CELLS (OPTIONS_MAX_SIDE * OPTIONS_MAX_SIDE)
#define CODE_MAX_POOL INT_MAX
#endif

/* Reads text's code, alone or inside a link, into *code; false with one line
 * in err and nothing to free. */
static bool read_code(const char *text, WorldCode *code, char *err, size_t len)
{
    if (!worldcode_read(text, code, err, len)) {
        return false;
    }
    /* Converted before multiplying, so a 4096 by 4096 code cannot overflow
     * an int. */
    if ((long)code->w * (long)code->h > (long)CODE_MAX_CELLS ||
        code->set.pool_capacity > CODE_MAX_POOL) {
        utf8_copy(err, len, T(THAT_WORLD_IS_TOO_BIG_FOR_THE));
        worldcode_free(code);
        return false;
    }
    return true;
}

/*
 * fresh, a whole world built aside, becomes the world on screen in place of
 * the old one, which is freed. Its size and creature pool may differ from the
 * old one's, so the drawing and the families, which are sized by them, are
 * made again. Called with the world here (claim_world): the world's thread
 * holds a pointer to a->sim, which stays where it is; only its contents
 * change. False when memory ran out, which ends the program.
 */
static bool adopt_world(App *a, Sim *fresh)
{
    forget_old_world(a);
    sim_free(&a->sim);
    /* A struct assignment copies every field, the pointers included: fresh's
     * memory now belongs to a->sim, and fresh must not be freed. */
    a->sim = *fresh;
    *fresh = (Sim){0};
    bool art = a->scene.sprites.art;
    scene_free(&a->scene);
    family_free(&a->families);
    if (!scene_init(&a->scene, &a->sim) ||
        !family_init(&a->families, a->sim.pool.capacity)) {
        platform_error("out of memory");
        a->failed = true;
        a->running = false;
        return false;
    }
    sprite_cache_set_art(&a->scene.sprites, art);
    int zoom = a->camera.zoom, level = a->camera.level;
    camera_init(&a->camera, a->sim.world.w, a->sim.world.h, a->layout.view_w,
                a->layout.view_h);
    a->camera.zoom = zoom;
    a->camera.level = level;
    lookthread_reset(&a->look, (uint64_t)(a->sim.set.ticks_per_year / 4));
    return true;
}

/* Declared here, defined with the death card further down. */
static void note_death(App *a, WatchSelection subject, const WatchDeadBody *saved);
static void open_death_story(App *a);
static bool zoom_from_name(const char *name, int *level);

/* How the window is watching the world shown, for the file beside a save
 * (watch_store.h): the player's own choices, not the camera's passing ones
 * (a time-lapse's speed, an establishing shot's zoom, a fade under way). */
static WatchViewSnapshot view_snapshot(const App *a)
{
    WatchViewSnapshot v = {
        .pending_death = a->death,
        .mode = a->sandbox.on ? WATCH_SANDBOX : WATCH_DOCUMENTARY,
        .camera_enabled = a->look_on,
        .cx = a->camera.cx,
        .cy = a->camera.cy,
        .zoom = a->establish_from >= 0 ? a->establish_from
                : a->zoom_auto_from >= 0 ? a->zoom_auto_from : a->camera.zoom,
        .level = a->levels.fading ? a->levels.fade_to : a->camera.level,
        .level_held = a->inspect.following && a->levels.held,
        .requested_speed = a->lapse_from >= 0 ? a->lapse_from : a->speed,
        .paused = a->paused,
        .story_open = a->page.open,
        .story_subject = {.present = a->page.open, .id = a->page.open ? a->page.id : 0},
        .favourites = a->favourites,
        .achieve = a->achieve.kept,
    };
    if (a->inspect.following && a->selection.animal.present &&
        a->selection.animal.id == a->inspect.id) {
        v.selection = a->selection;
    }
    /* camera_centre_on wraps into the world, but a float a hair below 0
     * wraps to the width itself, which the store refuses as outside. */
    if (v.cx >= (float)a->sim.world.w) {
        v.cx = 0;
    }
    if (v.cy >= (float)a->sim.world.h) {
        v.cy = 0;
    }
    /* A death's cause is read again from the chronicle, or the body kept, on
     * loading. */
    v.pending_death.cause_known = false;
    v.pending_death.cause = 0;
    return v;
}

/* The options given on the command line win over a saved view. */
static void restore_options(App *a)
{
    const Options *o = a->opt;
#ifndef VEREDAS_DEMO
    if (o->sandbox && !a->sandbox.on) {
        a->sandbox.on = true;
        a->look_on = false; /* Sandbox's own camera: off, as at its start */
    }
#endif
    if (o->paused) {
        a->paused = true;
    }
    if (o->speed > 0) {
        a->speed = app_speed_step(o->speed);
    }
    int zoom;
    if (o->zoom_name != NULL && zoom_from_name(o->zoom_name, &zoom)) {
        a->camera.zoom = zoom;
    }
}

/* The followed animal of a saved view, found again by its id in this world
 * (the view was saved with this very world: watch_store_load checked both
 * fingerprints, so the id names the same animal). Living, it is followed as
 * it was, by the same origin and on the same level; gone, its death is
 * offered as when it is seen (note_death). Not a click: the playlog is not
 * told, and the world is told by sync_follow, as for any follow. */
static void restore_selection(App *a, const WatchViewSnapshot *v)
{
    WatchSelection chosen = v->selection;
    if (!chosen.animal.present) {
        return;
    }
    const Sim *s = screen_world(a);
    int slot = life_find_slot(s, chosen.animal.id);
    if (slot < 0) {
        note_death(a, chosen, NULL);
        return;
    }
    select_follow(a, slot, chosen.origin);
    /* Known to the levels as followed already, so the view stays on the level
     * it was saved on, and a level key's hold over it stays too. */
    a->levels.known = true;
    a->levels.id = chosen.animal.id;
    a->levels.held = v->level_held;
    if (chosen.origin == WATCH_FOLLOW_AUTOMATIC) {
        a->look_id = chosen.animal.id;
        a->look_picked_at = s->tick;
    }
}

/* A saved view, put back over a world just adopted, after every reset of
 * forget_old_world and before the next tick, look-ahead or sync_follow.
 * Returns true when the Story it had open could not be shown. */
static bool apply_view(App *a, const WatchViewSnapshot *v)
{
#ifndef VEREDAS_DEMO
    a->sandbox.on = v->mode == WATCH_SANDBOX;
#endif
    /* --frames runs keep the camera off, as they start: their pictures are
     * pinned. f still turns it on. */
    if (a->opt->frames == 0) {
        a->look_on = v->camera_enabled;
    }
    a->speed = v->requested_speed;
    a->paused = v->paused;
    a->camera.zoom = v->zoom;
    a->camera.level = levels_built(v->level) ? v->level : LEVEL_SURFACE;
    camera_centre_on(&a->camera, v->cx, v->cy);
    a->favourites = v->favourites;
    a->achieve.kept = v->achieve;
    a->fav_valid = false; /* the panel reads the restored stars afresh */
    restore_selection(a, v);
    /* A pending death saved with its card or link showing comes back as the
     * same decision. A selection found gone above has made one already. */
    if (v->pending_death.subject.animal.present && !a->death.subject.animal.present) {
        note_death(a, v->pending_death.subject, &v->pending_death.body);
    }
    if (manual_death(a)) {
        a->ticks_due = 0;
    }
    if (!v->story_open || !v->story_subject.present) {
        return false;
    }
    if (a->death.subject.animal.present &&
        a->death.subject.animal.id == v->story_subject.id) {
        open_death_story(a);
    } else {
        life_page_open(&a->page, screen_world(a), v->story_subject.id);
    }
    if (!a->page.known) {
        close_story(a);
        return true;
    }
    return false;
}

/* One line on what came back, from the world itself: when, and whom. */
static void restored_line(const App *a, char *out, size_t size)
{
    const Sim *s = screen_world(a);
    int year = years_whole(s->tick, s->set.ticks_per_year);
    const char *season = years_season(s->tick, s->set.ticks_per_year);
    char name[16];
    if (a->inspect.following) {
        name_from_id(a->inspect.id, name, sizeof(name));
        char whom[64];
        bar_follow_text(name, a->selection.origin == WATCH_FOLLOW_AUTOMATIC,
                        whom, sizeof(whom));
        lang_write(out, size, YEAR_SEASON_WHOM, year, season, whom);
    } else if (a->death.subject.animal.present) {
        name_from_id(a->death.subject.animal.id, name, sizeof(name));
        lang_write(out, size, YEAR_N_X_X_HAS_DIED, year, season, name);
    } else {
        lang_write(out, size, YEAR_N_X_WATCHING_FREELY, year, season);
    }
}

/*
 * The one way a saved world comes back to the screen, for Continue (d, the
 * World menu's row, the ancestors' button) and desktop --load alike: called
 * once the world is adopted and its resets have run. got and view are what
 * watch_store_load read beside it, before it was adopted. Valid viewing
 * details are put back; none is normal and adds nothing; damaged ones, or
 * another world's, leave the view fresh and say so. The command line's own
 * choices (--paused, --speed, --zoom, --sandbox) win either way. loaded: the
 * loader's line ("loaded ..."), or NULL.
 */
static void restore_watch(App *a, WatchStoreLoadResult got, const WatchViewSnapshot *view,
                          const char *loaded)
{
    /* Pages over the map start closed on a world just loaded. */
    a->keys_open = false;
    bool story_gone = got == WATCH_STORE_VALID && apply_view(a, view);
    restore_options(a);
    const char *prefix = loaded != NULL ? loaded : "";
    const char *gap = loaded != NULL ? ": " : "";
    char when[200];
    restored_line(a, when, sizeof(when));
    char line[sizeof(a->notice)];
    switch (got) {
    case WATCH_STORE_VALID:
        snprintf(line, sizeof(line), "%s%s%s%s", prefix, gap, when,
                 story_gone ? T(ITS_STORY_IS_NO_LONGER_AVAILABLE) : "");
        break;
    case WATCH_STORE_INVALID:
        snprintf(line, sizeof(line), "%s%s%s", prefix, gap,
                 T(VIEWING_DETAILS_WERE_DAMAGED_THE_VIEW_STARTS));
        break;
    case WATCH_STORE_MISMATCH:
        snprintf(line, sizeof(line), "%s%s%s", prefix, gap,
                 T(VIEWING_DETAILS_BELONG_TO_ANOTHER_SAVE_THE));
        break;
    default: /* WATCH_STORE_ABSENT: a world on its own, as always */
        snprintf(line, sizeof(line), "%s", prefix);
        break;
    }
    if (line[0] != '\0') {
        say(a, line, got == WATCH_STORE_ABSENT ? NOTICE_FRAMES : 2 * NOTICE_FRAMES);
    }
    a->redraw = true;
}

/* The world read aside (a->next) becomes the one on screen: a save as it was
 * saved, with no ancestors, no replay and the view saved beside it
 * (restore_watch); a code's replayed from its first tick in slices (the
 * prelude's run) up to where it was copied. */
static void open_next(App *a)
{
    NextWorld *next = &a->next;
    Sim fresh = next->world;
    next->ready = false; /* adopt_world owns it now; the rest stays readable */
    if (!adopt_world(a, &fresh)) {
        return; /* out of memory: the frame loop ends */
    }
    if (next->replay) {
        app_prelude_replay(&a->prelude, &a->sim, next->until);
        if (a->opt->frames > 0) {
            app_prelude_finish(&a->prelude, &a->sim);
        }
        world_changed(a, true);
    } else {
        app_prelude_start(&a->prelude, &a->sim, 0); /* a saved world has lived */
        world_changed(a, true);
        restore_watch(a, next->view_read, &next->view, next->line);
    }
    a->redraw = true;
}

/* d: the newest save (the --save file, if one was given, else the newest in
 * the player's saves folder) is read aside, so one that cannot be read leaves
 * the old world and its view running and the top line says why. Then it is
 * opened, after the question when there is a world to lose. */
static void continue_newest(App *a)
{
    NextWorld *next = &a->next;
    if (!app_load_now_resolved(&next->world, a->opt->save_path, next->line,
                               sizeof(next->line), &next->path)) {
        a->save_available = app_continue_available(a->opt->save_path);
        say(a, next->line, 2 * NOTICE_FRAMES);
        return;
    }
    next->ready = true;
    next->replay = false;
    a->save_available = true;
    next->view_read = watch_store_load(next->path.path, &next->world, &next->view);
    if (world_to_lose(a)) {
        open_ask(a, ASK_CONTINUE);
    } else {
        open_next(a);
    }
}

/* Both S and the explicit --save on exit write through this path: the
 * world, then the viewing details beside it (watch_store_save), to one file
 * name chosen once. True when the world was saved, even if its viewing
 * details were not (the notice then says so). */
static bool save_current_world(App *a, char *notice, size_t size)
{
    AppSavePath chosen;
    if (!app_save_path(a->opt->save_path, &chosen, notice, size)) {
        return false;
    }
    /* A new save is named by the second: one made in the same second as the
     * save about to be opened would replace it. */
    if (a->next.ready && !a->next.replay &&
        strcmp(chosen.path, a->next.path.path) == 0) {
        utf8_copy(notice, size, T(CANNOT_SAVE_OVER_THE_SAVE_TO_OPEN));
        return false;
    }
    WatchViewSnapshot view = view_snapshot(a);
    if (watch_store_save(chosen.path, &a->sim, &view, notice, size) ==
        WATCH_STORE_WORLD_FAILED) {
        return false;
    }
    a->save_available = true;
    return true;
}

/* text's world (a code, or a link holding one) is built aside into a->next,
 * so a code that cannot be built leaves the old one running and says why in
 * err. */
static bool read_code_world(App *a, const char *text, char *err, size_t len)
{
    WorldCode code;
    if (!read_code(text, &code, err, len)) {
        return false;
    }
    a->next.ready = worldcode_start(&a->next.world, &code, err, len);
    a->next.replay = true;
    a->next.until = code.until;
    worldcode_free(&code);
    return a->next.ready;
}

/* --code: text's world becomes the one on screen, with nothing to ask. */
static bool open_code_text(App *a, const char *text, char *err, size_t len)
{
    if (!read_code_world(a, text, err, len)) {
        return false;
    }
    open_next(a);
    return true;
}

/* o: the clipboard's code (or a link holding one) becomes the world shown,
 * after the question when there is a world to lose. */
static void open_code(App *a)
{
    char *text = platform_clipboard_get();
    if (text == NULL) {
        say(a, T(COPY_A_WORLD_CODE_FIRST_THEN_O), NOTICE_FRAMES);
        return;
    }
    char err[128];
    if (!read_code_world(a, text, err, sizeof(err))) {
        say(a, err, 2 * NOTICE_FRAMES);
    } else if (world_to_lose(a)) {
        open_ask(a, ASK_CODE);
    } else {
        open_next(a);
    }
    free(text);
}

static void say(App *a, const char *text, int frames)
{
    utf8_copy(a->notice, sizeof(a->notice), text);
    a->notice_frames = frames;
}


/* l: the followed creature's story, else the most notable one; again, closed. */
static void toggle_page(App *a)
{
    if (a->children_open) {
        close_children(a);
    } else if (a->page.open) {
        close_story(a);
    } else if (manual_death(a)) {
        open_death_story(a);
    } else if (a->inspect.following) {
        life_page_open(&a->page, screen_world(a), a->inspect.id);
    } else if (!life_page_open_most_notable(&a->page, screen_world(a))) {
        say(a, T(NO_LIFE_RECORDED_YET), NOTICE_FRAMES);
    }
}

/* The slot of the living animal the notice still on the top line is about, or
 * -1. The line begins with the notice's own words (update_notices), so any
 * other line said since shows that it is gone. */
static int slot_on_top_line(const App *a)
{
    const Notice *x = notices_newest(&a->notices);
    if (a->notice_frames == 0 || x == NULL || x->creature == NOTICE_NOBODY) {
        return -1;
    }
    const char *words = notice_text(x);
    if (strncmp(a->notice, words, strlen(words)) != 0) {
        return -1;
    }
    return life_find_slot(screen_world(a), x->creature);
}

/* Follows who notice x is about, or says why not. */
static void follow_notice(App *a, const Notice *x)
{
    int slot = x != NULL && x->creature != NOTICE_NOBODY
                   ? life_find_slot(screen_world(a), x->creature) : -1;
    if (slot >= 0) {
        player_select(a, slot, true);
        a->notices_open = false;
    } else {
        say(a, x == NULL ? T(NO_NOTICE_THERE)
               : x->creature == NOTICE_NOBODY ? T(THAT_NOTICE_IS_ABOUT_NOBODY_TO_FOLLOW)
                                  : T(THAT_CREATURE_IS_DEAD),
            NOTICE_FRAMES);
    }
}

/* One more animal j does not go back to for a while. */
static void jump_pass(App *a, uint32_t id)
{
    if (a->jump_past_n > 0 && a->jump_past[(a->jump_past_n - 1) % JUMP_PAST] == id) {
        return; /* the newest already: j chose it, and now leaves it */
    }
    a->jump_past[a->jump_past_n % JUMP_PAST] = id;
    a->jump_past_n++;
}

/*
 * j: follow the creature the open page tells of; else the one the notice still
 * on the top line is about; else the next interesting one, never the one
 * followed now. That last is only asked for here: jump_pick follows it, in
 * this same frame when the copy of the world it reads is ready, or some frames
 * later, with a line saying so meanwhile. Nothing here waits.
 */
static void jump(App *a)
{
    if (a->page.open) {
        int slot = life_find_slot(screen_world(a), a->page.id);
        if (slot >= 0) {
            player_select(a, slot, true);
        } else {
            say(a, T(THAT_CREATURE_IS_DEAD), NOTICE_FRAMES);
        }
        return;
    }
    int told = slot_on_top_line(a);
    if (told >= 0 && !(a->inspect.following &&
                       screen_world(a)->pool.items[told].id == a->inspect.id)) {
        player_select(a, told, true);
        a->notices_open = false;
        jump_pass(a, a->inspect.id);
        return;
    }
    if (sim_is_over(screen_world(a))) {
        say(a, T(NOBODY_IS_ALIVE_TO_FOLLOW), NOTICE_FRAMES);
        return;
    }
    a->notices_open = false;
    a->jump_card = manual_death(a);
    a->jump_wait = JUMP_WAIT_FRAMES;
    say(a, T(LOOKING_A_SEASON_AHEAD_FOR_WHO_TO), JUMP_WAIT_FRAMES);
}

static StoryWatchKind watch_kind(const App *a)
{
    if (a->prelude.active || a->fall_watching ||
        a->sandbox.menu != SANDBOX_MENU_NONE || sandbox_skipping(&a->sandbox) ||
        (manual_death(a) && card_covered(a))) {
        return STORY_WATCH_NONE;
    }
    if (a->children_open) {
        return STORY_WATCH_LIST;
    }
    if (manual_death(a) || story_is_death(a)) {
        return STORY_WATCH_DEATH;
    }
    if (a->page.open) {
        return STORY_WATCH_CHILDREN;
    }
    return a->death.subject.animal.present ? STORY_WATCH_LINK : STORY_WATCH_NONE;
}

static WatchAnimalId watch_parent(const App *a)
{
    if (manual_death(a) || story_is_death(a) || !a->page.open) {
        return a->death.subject.animal;
    }
    return (WatchAnimalId){.present = true, .id = a->page.id};
}

static bool same_animal(WatchAnimalId a, WatchAnimalId b)
{
    return a.present && b.present && a.id == b.id;
}

static void dismiss_death(App *a)
{
    bool manual = manual_death(a);
    if (story_is_death(a)) {
        close_story(a);
    }
    clear_death(a);
    if (manual) {
        a->fall_watching = false;
        a->ticks_due = 0;
        a->look_now = true;
    }
}

/* The camera's stay on a fall is over: the card, with time held on the tick
 * shown, or for the camera's own pick, a new one. */
static void end_fall_watch(App *a)
{
    a->fall_watching = false;
    a->look_now = !manual_death(a);
    if (manual_death(a)) {
        a->ticks_due = 0;
    }
}

static void open_death_story(App *a)
{
    WatchSelection subject = a->death.subject;
    if (!subject.animal.present) {
        return;
    }
    close_children(a);
    life_page_open_kept(&a->page, &a->death_story, screen_world(a), subject.animal.id);
}

/* The death card (a player's choice) or the small link (the camera's) for
 * subject, gone from the world shown: its cause from the chronicle when it
 * was recorded, the story kept while it was followed, and its body from its
 * fall. saved: the body a save kept with its death, or NULL; used when the
 * world shown does not have the fall, as a loaded one never does. */
/* The death's two texts, in the language in use: its caption ("Varo was killed
 * by Doru"), and how it died, to go under the name on its card. */
static void death_words(App *a)
{
    char name[16];
    name_from_id(a->death.subject.animal.id, name, sizeof(name));
    if (a->death_told) {
        chronicle_caption(&a->death_event, name, a->death_caption, sizeof(a->death_caption));
        chronicle_death(&a->death_event, a->death_how, sizeof(a->death_how));
    } else {
        lang_write(a->death_caption, sizeof(a->death_caption), X_DIED, name);
        utf8_copy(a->death_how, sizeof(a->death_how), T(DIED));
    }
}

static void note_death(App *a, WatchSelection subject, const WatchDeadBody *saved)
{
    const Sim *s = screen_world(a);
    LifeEvent event;
    bool known = life_death_event(s, subject.animal.id, &event);
    a->child_rows_cached = 0;
    a->death_story = a->kept_story;
    a->death = (WatchPendingDeath){
        .subject = subject,
        .cause_known = known,
        .cause = known ? (DeathCause)event.value : DEATH_COUNT,
    };
    /* Its body as it fell, from the pool's ring of falls, newest first. */
    a->death_card_up = false;
    const FallNote *fall = NULL;
    for (uint32_t back = 0; s->pool.falls != NULL && back < FALLS_KEPT &&
                            back < s->pool.falls_total; back++) {
        const FallNote *f = &s->pool.falls[(s->pool.falls_total - 1 - back) % FALLS_KEPT];
        if (f->body.id == subject.animal.id) {
            fall = f;
            break;
        }
    }
    if (fall != NULL) {
        a->death.body = watch_dead_body(fall); /* a copy: the entry is reused */
    } else if (saved != NULL) {
        a->death.body = *saved;
    }
    const WatchDeadBody *body = &a->death.body;
    if (body->kept) {
        /* Live or restored, the same way: the card is then the same card. */
        a->death_body = watch_dead_creature(body, subject.animal.id);
        a->death_spot_level = levels_home(&a->death_body);
    }
    /* From the same source as the caption below, so both name one animal. */
    a->death_killer = known ? watch_killer(s, (DeathCause)event.value, event.other_id)
                      : body->kept ? watch_killer(s, body->cause, body->by)
                                   : (WatchKiller){0};
    a->death_told = known || body->kept;
    if (known) {
        a->death_event = event;
    } else if (body->kept) {
        /* Not in the chronicle, but the fall says how: told the same way. */
        a->death_event = (LifeEvent){.tick = body->tick, .kind = LIFE_DIED,
                                     .other_id = body->by, .value = (int32_t)body->cause};
    }
    death_words(a);
    if (manual_death(a)) {
        /* An open Story gives way, or it would cover the map the card stands
         * over; l on the card opens the dead animal's (the owner's decision,
         * 2026-12-23). A restored view opens its Story after this. */
        close_story(a);
    }
}

static WatchAnimalId shown_target(const App *a, int key)
{
    if (key == UI_KEY_WATCH_FAMILY && a->shown_watch.family.state == WATCH_LIVING) {
        return (WatchAnimalId){.present = true, .id = a->shown_watch.family.target_id};
    }
    if (key == UI_KEY_WATCH_KILLER && a->shown_watch.killer.present) {
        return (WatchAnimalId){.present = true, .id = a->shown_watch.killer.id};
    }
    int row = key - UI_KEY_WATCH_CHILD_FIRST;
    if (row < 0 || row >= a->shown_watch.children.count ||
        (a->shown_watch.kind != STORY_WATCH_LIST &&
         a->shown_watch.kind != STORY_WATCH_DEATH)) {
        return (WatchAnimalId){0};
    }
    return (WatchAnimalId){.present = true, .id = a->shown_watch.children.children[row].id};
}

static void child_stale(App *a, bool missing)
{
    a->child_rows_cached = 0;
    say(a, missing ? T(THAT_CHILD_IS_NO_LONGER_AVAILABLE_CHOOSE)
                   : T(THOSE_CHILDREN_CHANGED_CHOOSE_AGAIN), 2 * NOTICE_FRAMES);
}

static void killer_stale(App *a)
{
    say(a, T(THE_KILLER_IS_NO_LONGER_ALIVE_CHOOSE), 2 * NOTICE_FRAMES);
}

static bool watch_action(App *a, int key)
{
    const StoryWatchDraw *shown = &a->shown_watch;
    if (shown->kind == STORY_WATCH_NONE || shown->kind != watch_kind(a) ||
        !same_animal(shown->parent, watch_parent(a))) {
        return false;
    }
    int row = key - UI_KEY_WATCH_CHILD_FIRST;
    if (row >= 0 && row < STORY_CHILD_ROWS) {
        WatchAnimalId child = shown_target(a, key);
        if (child.present) {
            int slot = life_child_slot(screen_world(a), shown->parent.id, child.id);
            if (slot >= 0) {
                close_story(a);
                player_select(a, slot, true);
            } else {
                child_stale(a, true);
            }
        }
        return true;
    }
    switch (key) {
    case UI_KEY_WATCH_FAMILY:
        if (shown->kind == STORY_WATCH_DEATH && shown->family.state == WATCH_LIVING) {
            const Sim *s = screen_world(a);
            int slot = life_find_slot(s, shown->family.target_id);
            if (slot >= 0 && s->pool.items[slot].lineage == shown->family.lineage) {
                close_story(a);
                player_select(a, slot, true);
            } else {
                a->child_rows_cached = 0;
                say(a, T(THAT_FAMILY_MEMBER_IS_NO_LONGER_AVAILABLE),
                    2 * NOTICE_FRAMES);
            }
        }
        return true;
    case UI_KEY_WATCH_KILLER:
        if (shown->kind == STORY_WATCH_DEATH && shown->killer.present) {
            /* Looked for again: it may have died since the card was drawn. */
            int slot = watch_killer_slot(screen_world(a), shown->killer);
            if (slot >= 0) {
                earn(a, achieve_followed_killer(&a->achieve, a->death.subject.animal.id));
                close_story(a);
                player_select(a, slot, true);
            } else {
                killer_stale(a);
            }
        }
        return true;
    case UI_KEY_WATCH_DISMISS:
        if (shown->kind == STORY_WATCH_DEATH || shown->kind == STORY_WATCH_LINK) {
            dismiss_death(a);
        }
        return true;
    case UI_KEY_WATCH_STORY:
        if (shown->kind == STORY_WATCH_LINK) {
            open_death_story(a);
        }
        return true;
    case UI_KEY_WATCH_CHILDREN:
        if (shown->kind != STORY_WATCH_LIST && shown->children.living_count > 0) {
            a->children_open = true;
        }
        return true;
    case UI_KEY_WATCH_BACK:
        close_children(a);
        return true;
    case UI_KEY_WATCH_NEXT:
    case UI_KEY_WATCH_PREV:
        if (shown->kind == STORY_WATCH_LIST && a->child_page == shown->page &&
            (key == UI_KEY_WATCH_NEXT ? shown->children.has_more : shown->page > 0)) {
            a->child_page += key == UI_KEY_WATCH_NEXT ? 1 : -1;
            a->child_focus = 0;
        }
        return true;
    default:
        return false;
    }
}

static bool watch_key(App *a, int key)
{
    if (a->keys_open || a->world_menu_open || a->compare_open || a->notices_open ||
        a->sandbox.menu != SANDBOX_MENU_NONE || sandbox_skipping(&a->sandbox)) {
        return false;
    }
    StoryWatchKind kind = watch_kind(a);
    switch (key) {
    case 'y': case 'Y':
        return watch_action(a, kind == STORY_WATCH_LIST ? UI_KEY_WATCH_BACK
                                                       : UI_KEY_WATCH_CHILDREN);
    case 'a': case 'A': /* the attacker */
        return kind == STORY_WATCH_DEATH && watch_action(a, UI_KEY_WATCH_KILLER);
    case '\r':
        if (kind == STORY_WATCH_DEATH && a->shown_watch.family.state == WATCH_LIVING) {
            return watch_action(a, UI_KEY_WATCH_FAMILY);
        }
        if (kind == STORY_WATCH_LINK) {
            return watch_action(a, UI_KEY_WATCH_STORY);
        }
        if (kind == STORY_WATCH_DEATH || kind == STORY_WATCH_LIST) {
            return watch_action(a, UI_KEY_WATCH_CHILD_FIRST +
                                   (kind == STORY_WATCH_LIST ? a->shown_watch.focus : 0));
        }
        return false;
    case KEY_ESCAPE:
        if (kind == STORY_WATCH_LIST) {
            close_children(a);
            return true;
        }
        if (manual_death(a) && a->fall_watching) {
            /* Still falling: there is no card yet to close, so the key brings
             * it, rather than dropping a death the player was not told of. */
            end_fall_watch(a);
            return true;
        }
        if (manual_death(a) || kind == STORY_WATCH_LINK || kind == STORY_WATCH_DEATH) {
            dismiss_death(a);
            return true;
        }
        return false;
    case KEY_LEFT: case KEY_RIGHT:
        return kind == STORY_WATCH_LIST &&
               watch_action(a, key == KEY_RIGHT ? UI_KEY_WATCH_NEXT : UI_KEY_WATCH_PREV);
    case KEY_UP: case KEY_DOWN:
        if (kind == STORY_WATCH_LIST && a->shown_watch.kind == kind) {
            int focus = a->child_focus + (key == KEY_DOWN ? 1 : -1);
            if (focus >= 0 && focus < a->shown_watch.children.count) {
                a->child_focus = focus;
            }
            return true;
        }
        return false;
    default:
        return kind == STORY_WATCH_LIST && key >= '1' && key < '1' + STORY_CHILD_ROWS &&
               watch_action(a, UI_KEY_WATCH_CHILD_FIRST + key - '1');
    }
}

/* ---- Favourites (the attachment plan, C) ------------------------------ */

/* Whether the Favourites panel is on screen and takes its keys: open, and
 * nothing in front of it. A Story opened from it hides it until closed. */
static bool fav_active(const App *a)
{
    return a->favourites_open && !a->page.open && !manual_death(a) &&
           !a->prelude.active && !a->keys_open && !a->compare_open &&
           !a->world_menu_open && a->sandbox.menu == SANDBOX_MENU_NONE &&
           !sandbox_skipping(&a->sandbox);
}

/* The rows read again at the next draw: after a change to the list, a new
 * world or a stale button. */
static void fav_refresh(App *a)
{
    a->fav_valid = false;
}

static void fav_close(App *a)
{
    a->favourites_open = false;
    a->fav_focus = 0;
}

/* i, or the World menu's row: opens the panel over the map, closing the
 * pages it would cover. It moves no camera and follows nobody. */
static void fav_toggle_panel(App *a)
{
    if (a->favourites_open && fav_active(a)) {
        fav_close(a);
        return;
    }
    if (manual_death(a)) {
        say(a, T(CHOOSE_A_CHILD_OR_RETURN_TO_THE), NOTICE_FRAMES);
        return;
    }
    a->favourites_open = true;
    close_story(a);
    a->notices_open = a->keys_open = a->compare_open = false;
    a->world_menu_open = false;
    fav_refresh(a);
}

/* Every favourite resolved in list order, at most every FAV_REFRESH_MS of a
 * moving world. Two passes over the pool for the whole list. */
static void fav_read(App *a)
{
    const Sim *s = screen_world(a);
    uint64_t now = platform_now_ms();
    if (a->fav_valid && (s->tick == a->fav_tick || now - a->fav_ms < FAV_REFRESH_MS)) {
        return;
    }
    int order[WATCH_FAVOURITE_MAX];
    int n = fav_order(&a->favourites, order);
    WatchFavourite entries[WATCH_FAVOURITE_MAX];
    WatchFavouriteResult results[WATCH_FAVOURITE_MAX];
    /* fav_order puts the animals first: their IDs are the parents asked
     * about, the first `animals` rows. A family has no children of its own. */
    uint32_t parents[WATCH_FAVOURITE_MAX];
    int counts[WATCH_FAVOURITE_MAX];
    int animals = 0;
    for (int i = 0; i < n; i++) {
        entries[i] = a->favourites.entries[order[i]];
        if (entries[i].key.kind == WATCH_ANIMAL) {
            parents[animals++] = entries[i].key.id;
        }
    }
    watch_favourites_resolve(s, entries, n, results);
    watch_children_counts(s, parents, animals, counts);
    for (int i = 0; i < n; i++) {
        a->fav_rows[i] = (FavRow){
            .entry = entries[i],
            .result = results[i],
            .children = i < animals ? counts[i] : 0,
        };
    }
    a->fav_rows_n = n;
    a->fav_valid = true;
    a->fav_tick = s->tick;
    a->fav_ms = now;
}

/* A star on the animal the camera picked itself is the player choosing it (the
 * owner's decision, 2026-12-23): from here it is followed like one clicked, so
 * the camera stays, its death waits for the player, and a save keeps it so.
 * True when that changed anything. */
static bool star_chooses(App *a, uint32_t id)
{
    if (!a->inspect.following || a->inspect.id != id ||
        a->selection.origin != WATCH_FOLLOW_AUTOMATIC) {
        return false;
    }
    a->selection.origin = WATCH_FOLLOW_PLAYER;
    a->look_now = false;
    playlog_follow(&a->playlog, platform_now_ms());
    return true;
}

/* Adds or removes one favourite, saying which, so the change is never
 * silent: a full list says how to make room, and a removal never stops the
 * follow under way, nor gives the animal back to the camera. */
static void star_toggle(App *a, WatchFavouriteKind kind, uint32_t id, uint32_t lineage)
{
    WatchFavouriteKey key = {kind, id};
    char name[16], line[200];
    name_from_id(id, name, sizeof(name));
    bool family = kind == WATCH_FAMILY;
    if (watch_favourites_remove(&a->favourites, key)) {
        if (family) {
            lang_write(line, sizeof(line), THE_X_FAMILY_IS_NO_LONGER_A, name);
        } else {
            lang_write(line, sizeof(line), X_IS_NO_LONGER_A_FAVOURITE_ANIMAL, name);
        }
    } else {
        WatchAddResult added = watch_favourites_add(
            &a->favourites, (WatchFavourite){.key = key, .last_lineage = lineage});
        if (added == WATCH_FAVOURITE_ADDED && kind == WATCH_ANIMAL) {
            earn(a, ACHIEVE_BIT(ACHIEVE_NAME_TO_REMEMBER));
        }
        if (added == WATCH_FAVOURITE_FULL) {
            lang_write(line, sizeof(line), FAVOURITES_ARE_FULL_N_REMOVE_A_FAVOURITE,
                       WATCH_FAVOURITE_MAX);
        } else if (kind == WATCH_ANIMAL && star_chooses(a, id)) {
            lang_write(line, sizeof(line), X_IS_A_FAVOURITE_ANIMAL_THE_CAMERA, name);
        } else if (family) {
            lang_write(line, sizeof(line), THE_X_FAMILY_IS_A_FAVOURITE_I, name);
        } else {
            lang_write(line, sizeof(line), X_IS_A_FAVOURITE_ANIMAL_I_LISTS, name);
        }
    }
    say(a, line, 2 * NOTICE_FRAMES);
    fav_refresh(a);
}

/* t and z: about the open Story's animal, else the followed one, else the
 * death being decided. False when there is nobody. */
static bool star_subject(const App *a, uint32_t *id, uint32_t *lineage, bool *known)
{
    *known = true;
    if (a->page.open) {
        *id = a->page.id;
        *lineage = a->page.lineage;
        *known = a->page.known;
        return true;
    }
    const Creature *followed = inspect_creature(&a->inspect, screen_world(a));
    if (followed != NULL) {
        *id = followed->id;
        *lineage = followed->lineage;
        return true;
    }
    if (a->death.subject.animal.present) {
        *id = a->death.subject.animal.id;
        *lineage = a->death.subject.last_lineage;
        return true;
    }
    return false;
}

static void star_key(App *a, WatchFavouriteKind kind)
{
    uint32_t id = 0, lineage = 0;
    bool known;
    if (!star_subject(a, &id, &lineage, &known)) {
        say(a, T(FOLLOW_AN_ANIMAL_OR_OPEN_A_STORY),
            2 * NOTICE_FRAMES);
        return;
    }
    if (kind == WATCH_FAMILY && !known) {
        say(a, T(NOTHING_IS_KNOWN_OF_THIS_ANIMALS_FAMILY), NOTICE_FRAMES);
        return;
    }
    star_toggle(a, kind, kind == WATCH_FAMILY ? lineage : id, lineage);
}

/* The card's toggles are about the followed animal, the Story's about the
 * Story's animal, whatever else is open. */
static void star_button(App *a, int key)
{
    WatchFavouriteKind kind = key == UI_KEY_FAV_CARD_FAMILY || key == UI_KEY_FAV_STORY_FAMILY
                                  ? WATCH_FAMILY : WATCH_ANIMAL;
    uint32_t id, lineage;
    if (key == UI_KEY_FAV_CARD_ANIMAL || key == UI_KEY_FAV_CARD_FAMILY) {
        const Creature *followed = inspect_creature(&a->inspect, screen_world(a));
        if (followed == NULL) {
            return;
        }
        id = followed->id;
        lineage = followed->lineage;
    } else {
        if (!a->page.open || !a->page.known) {
            return;
        }
        id = a->page.id;
        lineage = a->page.lineage;
    }
    star_toggle(a, kind, kind == WATCH_FAMILY ? lineage : id, lineage);
}

/* A drawn row, if row is on the page the last frame showed. */
static const FavRow *fav_shown_row(const App *a, int row)
{
    return row >= 0 && row < a->shown_fav.count ? &a->shown_fav.rows[row] : NULL;
}

/* Follow: the animal the row named when drawn, if it still lives (and, for
 * a family, is still of it). Otherwise the rows are read again and the
 * player chooses again: never whoever took the old slot. */
static void fav_follow(App *a, const FavRow *row)
{
    if (!fav_row_can_follow(row)) {
        return;
    }
    const Sim *s = screen_world(a);
    int slot = life_find_slot(s, row->result.target_id);
    if (slot < 0 || (row->entry.key.kind == WATCH_FAMILY &&
                     s->pool.items[slot].lineage != row->entry.key.id)) {
        char name[16], line[200];
        name_from_id(row->result.target_id, name, sizeof(name));
        lang_write(line, sizeof(line), X_IS_NO_LONGER_THERE_THE_LIST, name);
        say(a, line, 2 * NOTICE_FRAMES);
        fav_refresh(a);
        return;
    }
    player_select(a, slot, true); /* closes the panel */
}

/* Children or Story: the animal's Story, from its living body, the
 * chronicle or the copy kept while it was followed, with its children's
 * list open when it has living children. The panel waits behind it. */
static void fav_open(App *a, const FavRow *row)
{
    if (!fav_row_can_open(row)) {
        return;
    }
    close_children(a);
    life_page_open_kept(&a->page, &a->kept_story, screen_world(a), row->entry.key.id);
    if (row->children > 0) {
        a->children_open = true;
    }
}

static void fav_remove(App *a, const FavRow *row)
{
    WatchFavouriteKey key = row->entry.key;
    if (!watch_favourites_remove(&a->favourites, key)) {
        return;
    }
    char name[16], line[96];
    name_from_id(key.id, name, sizeof(name));
    if (key.kind == WATCH_FAMILY) {
        lang_write(line, sizeof(line), REMOVED_THE_X_FAMILY_FROM_FAVOURITES, name);
    } else {
        lang_write(line, sizeof(line), REMOVED_X_FROM_FAVOURITES, name);
    }
    say(a, line, 2 * NOTICE_FRAMES);
    fav_refresh(a);
}

/* A row's first button: Follow when someone lives to follow, else its
 * Children or Story. */
static void fav_primary(App *a, const FavRow *row)
{
    if (fav_row_can_follow(row)) {
        fav_follow(a, row);
    } else if (fav_row_can_open(row)) {
        fav_open(a, row);
    } else {
        say(a, T(NOBODY_OF_IT_LIVES_TO_FOLLOW_REMOVE),
            2 * NOTICE_FRAMES);
    }
}

/* A press on one of the panel's buttons, checked against what was drawn. */
static bool fav_action(App *a, int key)
{
    if (key < UI_KEY_FAV_CLOSE || key >= UI_KEY_FAV_REMOVE_FIRST + FAV_ROWS_MAX) {
        return false;
    }
    if (key == UI_KEY_FAV_CARD_ANIMAL || key == UI_KEY_FAV_CARD_FAMILY ||
        key == UI_KEY_FAV_STORY_ANIMAL || key == UI_KEY_FAV_STORY_FAMILY) {
        star_button(a, key);
        return true;
    }
    if (!fav_active(a)) {
        return true; /* a button no longer shown: nothing */
    }
    const FavPanelDraw *shown = &a->shown_fav;
    switch (key) {
    case UI_KEY_FAV_CLOSE:
        fav_close(a);
        return true;
    case UI_KEY_FAV_PREV:
    case UI_KEY_FAV_NEXT:
        if (a->fav_page == shown->page &&
            (key == UI_KEY_FAV_NEXT ? shown->page < shown->pages - 1 : shown->page > 0)) {
            a->fav_page += key == UI_KEY_FAV_NEXT ? 1 : -1;
            a->fav_focus = 0;
        }
        return true;
    default:
        break;
    }
    const FavRow *row = NULL;
    if (key >= UI_KEY_FAV_REMOVE_FIRST) {
        if ((row = fav_shown_row(a, key - UI_KEY_FAV_REMOVE_FIRST)) != NULL) {
            fav_remove(a, row);
        }
    } else if (key >= UI_KEY_FAV_OPEN_FIRST) {
        if ((row = fav_shown_row(a, key - UI_KEY_FAV_OPEN_FIRST)) != NULL) {
            fav_open(a, row);
        }
    } else if (key >= UI_KEY_FAV_FOLLOW_FIRST) {
        if ((row = fav_shown_row(a, key - UI_KEY_FAV_FOLLOW_FIRST)) != NULL) {
            fav_follow(a, row);
        }
    }
    return true;
}

/* The panel's keys while it is up: arrows choose a row or a page, 1-8 and
 * Enter act on a row, Delete or Backspace removes the chosen row, Esc and
 * i close. Another page's key (e, ?, v) closes it and goes on to open that
 * page. Every other key keeps its meaning: space, + and -, t and z. */
static bool fav_key(App *a, int key)
{
    if (!fav_active(a)) {
        return false;
    }
    const FavPanelDraw *shown = &a->shown_fav;
    switch (key) {
    case KEY_ESCAPE:
    case 'i': case 'I':
        fav_close(a);
        return true;
    case 'e': case 'E': case '/': case '?': case 'h': case 'H':
    case 'v': case 'V':
        fav_close(a);
        return false;
    case KEY_UP: case KEY_DOWN: {
        int focus = a->fav_focus + (key == KEY_DOWN ? 1 : -1);
        if (focus >= 0 && focus < shown->count) {
            a->fav_focus = focus;
        }
        return true;
    }
    case KEY_LEFT: case KEY_RIGHT:
        fav_action(a, key == KEY_RIGHT ? UI_KEY_FAV_NEXT : UI_KEY_FAV_PREV);
        return true;
    case '\r':
        if (fav_shown_row(a, a->fav_focus) != NULL) {
            fav_primary(a, fav_shown_row(a, a->fav_focus));
        }
        return true;
    case '\b': case 127: /* Backspace and Delete */
        if (fav_shown_row(a, a->fav_focus) != NULL) {
            fav_remove(a, fav_shown_row(a, a->fav_focus));
        }
        return true;
    default:
        if (key >= '1' && key < '1' + FAV_ROWS_MAX) {
            const FavRow *row = fav_shown_row(a, key - '1');
            if (row != NULL) {
                fav_primary(a, row);
            }
            return true;
        }
        return false;
    }
}

/* The panel over the map, at the Story's place, as wide as fits up to
 * FAV_PANEL_WIDTH: its page and focus kept in range of a list that may
 * have shrunk since. */
static void draw_favourites(App *a)
{
    if (!fav_active(a)) {
        return;
    }
    const Layout *l = &a->layout;
    int x = l->view_x + FONT_W, y = l->view_y + FONT_H / 2;
    int w = l->view_w - 2 * FONT_W, available = l->view_h - FONT_H;
    if (w > FAV_PANEL_WIDTH) {
        w = FAV_PANEL_WIDTH;
    }
    fav_read(a);
    FavPanelDraw d = {0};
    d.total = a->fav_rows_n;
    for (int i = 0; i < d.total; i++) {
        d.animals += a->fav_rows[i].entry.key.kind == WATCH_ANIMAL;
    }
    d.families = d.total - d.animals;
    int rows = fav_panel_rows(available);
    /* Whole pages: (total + rows - 1) / rows rounds up in integers. */
    d.pages = d.total == 0 ? 1 : (d.total + rows - 1) / rows;
    if (a->fav_page >= d.pages) {
        a->fav_page = d.pages - 1;
    }
    if (a->fav_page < 0) {
        a->fav_page = 0;
    }
    d.page = a->fav_page;
    d.first = d.page * rows;
    d.count = d.total - d.first < rows ? d.total - d.first : rows;
    if (a->fav_focus >= d.count) {
        a->fav_focus = d.count > 0 ? d.count - 1 : 0;
    }
    d.focus = a->fav_focus;
    for (int r = 0; r < d.count; r++) {
        d.rows[r] = a->fav_rows[d.first + r];
    }
    int h = fav_panel_height(&d, available);
    fav_panel_draw(&a->ui, &a->canvas, x, y, w, h, &d);
    a->shown_fav = d;
}

/* The e list's box: where draw_notices puts it, and where a click finds a row.
 * Returns the number of rows, 0 when there is nothing to show or no room. */
static int notice_box(const App *a, int *x, int *y, int *w, int *h)
{
    const Layout *l = &a->layout;
    int rows = (int)(a->notices.total < NOTICE_LIST_ROWS ? a->notices.total
                                                         : NOTICE_LIST_ROWS);
    *x = l->view_x + FONT_W;
    *y = l->view_y + FONT_H / 2;
    *w = l->view_w - 2 * FONT_W;
    /* A heading row, the rows, and half a row of margin above and below. */
    *h = (rows + 2) * FONT_H;
    if (*w < FONT_W * 20 || *h > l->view_h) {
        return 0;
    }
    return rows;
}

/* Whether the animal with this id is alive in both worlds and is one animal,
 * not two. The branches go on counting ids from the same number, so once they
 * part, two animals born after the split can share an id. What never changes in
 * a life tells them apart: its family, its parents and the tick it was born. */
static bool same_in_both(const Sim *a, const Sim *b, uint32_t id)
{
    int slot_a = life_find_slot(a, id), slot_b = life_find_slot(b, id);
    if (slot_a < 0 || slot_b < 0) {
        return false;
    }
    const Creature *x = &a->pool.items[slot_a], *y = &b->pool.items[slot_b];
    return x->lineage == y->lineage &&
           x->tally.parents[0] == y->tally.parents[0] &&
           x->tally.parents[1] == y->tally.parents[1] &&
           a->tick - x->age == b->tick - y->age;
}

/* Puts the other branch on screen. What the window remembers about the old
 * world's bodies and families is about different creatures now, so it starts
 * again, as for a new world; the camera keeps following the same animal, if it
 * is alive on this side too, and lets go when its id is a stranger's here. */
static void switch_branch(App *a)
{
    if (!a->branches.split) {
        say(a, T(ONE_WORLD_ONLY_X_SPLITS_IT_IN), NOTICE_FRAMES);
        return;
    }
    if (!branch_switch(&a->branches, &a->sim)) {
        say(a, T(THE_OTHER_BRANCH_IS_STILL_CATCHING_UP), NOTICE_FRAMES);
        return;
    }
    world_changed(a, true); /* the other world is the one shown now */
    scene_reset(&a->scene);
    family_reset(&a->families);
    /* The world just left is the other branch now. */
    if (a->inspect.following &&
        !same_in_both(screen_world(a), &a->branches.other, a->inspect.id)) {
        release_follow(a);
    }
    a->fall_watching = false;
    a->jump_wait = 0;
    a->jump_past_n = 0; /* an id may be a stranger's here */
    /* j's copy was of the world just left, which can look the same to it (the
     * same tick, as many actions). Waits for its tick, at most one. */
    lookthread_reset(&a->look, a->look.look.lead);
    reset_watch_ui(a);
    /* The event watched was the other branch's, from that branch's start. */
    sandbox_weather_forget(&a->sandbox);
    /* Each branch keeps its own list. A struct assignment copies every byte,
     * the arrays inside included, and Notices points at nothing, so this is
     * a whole swap. */
    Notices shown = a->notices;
    a->notices = a->other_notices;
    a->other_notices = shown;
    /* The stars too: an id in one branch may be another animal in the other
     * once they part, so each branch keeps the stars given in it. */
    WatchFavourites stars = a->favourites;
    a->favourites = a->other_favourites;
    a->other_favourites = stars;
    a->fav_valid = false;
    /* And what is watched for in it. The branch now shown ran unseen until
     * now: the next look takes it as it is. */
    AchieveWatch watch = a->achieve;
    a->achieve = a->other_achieve;
    a->other_achieve = watch;
    achieve_rest(&a->achieve);
    a->achieve.notices_seen = a->notices.total;
    say(a, a->branches.shown == 0 ? T(BRANCH_A) : T(BRANCH_B), NOTICE_FRAMES);
}

/* x: splits the world in two; while split, x twice keeps the one shown. */
static void branch_key(App *a)
{
    char err[160];
    if (!a->branches.split) {
        if (branch_make(&a->branches, &a->sim, err, sizeof(err))) {
            a->other_notices = a->notices; /* the same past on both sides */
            a->other_favourites = a->favourites; /* copied by value */
            a->other_achieve = a->achieve;
            playlog_verb(&a->playlog, PLAYLOG_VERB_SPLIT, platform_now_ms());
            say(a, T(SPLIT_IN_TWO_THIS_IS_A_TAB), 2 * NOTICE_FRAMES);
        } else {
            say(a, err, NOTICE_FRAMES);
        }
    } else if (!a->keep_asked) {
        a->keep_asked = true;
        say(a, T(X_AGAIN_KEEPS_THIS_BRANCH_AND_DROPS), NOTICE_FRAMES);
    } else {
        branch_keep_shown(&a->branches);
        a->other_favourites = (WatchFavourites){0}; /* the dropped branch's */
        a->other_achieve = (AchieveWatch){0};
        a->keep_asked = false;
        say(a, T(KEPT_THIS_BRANCH_ONE_WORLD_AGAIN), NOTICE_FRAMES);
    }
}

/* The Sandbox tool the last key used, if any, into the playlog. The two
 * modules keep their own numbers, so neither header needs the other. */
static void record_verb(App *a)
{
    switch (a->sandbox.did) {
    case SANDBOX_DID_TRAIT: playlog_verb(&a->playlog, PLAYLOG_VERB_TRAIT, platform_now_ms()); break;
    case SANDBOX_DID_WEATHER: playlog_verb(&a->playlog, PLAYLOG_VERB_WEATHER, platform_now_ms()); break;
    case SANDBOX_DID_SKIP: playlog_verb(&a->playlog, PLAYLOG_VERB_SKIP, platform_now_ms()); break;
    default: break;
    }
}

/* Every key, from the keyboard or a button. The playlog counts keyboard keys
 * where they arrive (EV_KEY, --keys) and buttons in press_button, so a button's
 * click is not counted as its key as well. */
/*
 * Whether a key only changes the screen (the camera, the pages, the speed),
 * reading the world through its snapshot: then the world may stay on its
 * own thread. Every other key takes the world back first (claim_world), which
 * may wait for the tick under way: a Sandbox tool, a new world, a save, a
 * code, a split. An open Sandbox menu or a skip takes every key.
 */
static bool screen_key(const App *a, int key)
{
    if (a->sandbox.menu != SANDBOX_MENU_NONE || sandbox_skipping(&a->sandbox)) {
        return false;
    }
    switch (key) {
    case ' ': case '+': case '=': case '-': case ']': case '[':
    case ',': case '<': case KEY_PAGE_UP: case '.': case '>': case KEY_PAGE_DOWN:
    case KEY_LEFT: case KEY_RIGHT: case KEY_UP: case KEY_DOWN:
    case 'l': case 'L': case 'j': case 'e': case 'E':
    case 'y': case 'Y': case 'a': case 'A': case '\r':
    case '/': case '?': case 'h': case 'H':
    case 'f': case 'F': case KEY_ESCAPE:
    /* The favourites are the window's, never the world's. */
    case 'i': case 'I': case 't': case 'T': case 'z': case 'Z': case '\b': case 127:
    case '1': case '2': case '3': case '4': case '5': case '6':
    case '7': case '8': case '9':
        return true;
    case 'v': case 'V': /* the comparison page reads both worlds' snapshots */
        return true;
    default:
        return false;
    }
}

/* The question's line after a save that failed, its reason in a->notice: only
 * the reason, since the file's whole path before it would push it off the
 * box. The top line has both. */
static void ask_not_saved(App *a)
{
    const char *why = a->notice;
    for (const char *c = strstr(why, ": "); c != NULL; c = strstr(why, ": ")) {
        why = c + 2;
    }
    lang_write(a->ask_line, sizeof(a->ask_line), COULD_NOT_SAVE_X, why);
}

/* Leaves the program. With --save the world is written first, while there is
 * still a world to go back to: when that fails, the question says why, and
 * only a yes to that quits without it. The ancestors' screen and a world that
 * has died out leave at once, and app_leave writes the file. */
static void leave(App *a)
{
    if (a->opt->save_path != NULL && !a->leave_unsaved && world_to_lose(a)) {
        claim_world(a);
        if (!save_current_world(a, a->notice, sizeof(a->notice))) {
            a->notice_frames = NOTICE_FRAMES;
            open_ask(a, ASK_QUIT);
            a->ask_can_save = true; /* to try again */
            a->leave_unsaved = true;
            ask_not_saved(a);
            return;
        }
        a->left_saved = true;
    }
    a->running = false;
}

/* q: the question first, when quitting loses something. With --save nothing
 * is, unless the world is split: only the branch shown is saved. */
static void ask_quit(App *a)
{
    close_ask(a); /* another question, and the world it was to open */
    if (world_to_lose(a) && (a->opt->save_path == NULL || other_lives(a))) {
        open_ask(a, ASK_QUIT);
    } else {
        leave(a);
    }
}

/* The window's X, Alt+F4, a logout or a signal. The first asks, as q does,
 * also in place of another question; one that comes while the quit question
 * is open quits, so the window can always be closed. A --frames run is never
 * asked: its own end arrives here too. */
static void close_request(App *a)
{
    if (PLATFORM_IS_PAGE || a->opt->frames > 0 ||
        (a->asking && a->ask_for == ASK_QUIT)) {
        a->running = false;
    } else {
        ask_quit(a);
    }
}

/* Enter in the question: what it asked about happens. */
static void ask_go_on(App *a)
{
    claim_world(a);
    switch (a->ask_for) {
    /* These three close the question too (forget_old_world). */
    case ASK_NEW_WORLD: new_world(a); break;
    case ASK_CONTINUE:
    case ASK_CODE: open_next(a); break;
    case ASK_QUIT: leave(a); break;
    }
}

/* s in the question: the world is saved, and then what was asked about
 * happens. A save that failed leaves the question open, saying why. */
static void ask_save(App *a)
{
    claim_world(a);
    bool saved = save_current_world(a, a->notice, sizeof(a->notice));
    a->notice_frames = NOTICE_FRAMES;
    if (!saved) {
        ask_not_saved(a);
    } else if (a->ask_for == ASK_QUIT) {
        a->left_saved = true;
        a->running = false;
    } else {
        ask_go_on(a);
    }
}

/* Every key and click while the question is open. The key that opened it is
 * not an answer, so a held or doubled key never ends a world; nor is any key
 * not named here. q in another question asks about quitting instead. */
static void ask_key(App *a, int key)
{
    a->redraw = true;
    switch (key) {
    case '\r':
        if (a->ask_shown) {
            ask_go_on(a);
        }
        break;
    case KEY_ESCAPE:
    case UI_KEY_ASK_KEEP:
        close_ask(a);
        break;
    case 's':
        /* It ends this world, so the question must have been seen, as for
         * Enter. */
        if (a->ask_can_save && a->ask_shown) {
            ask_save(a);
        }
        break;
    case 'q':
        if (!PLATFORM_IS_PAGE && a->ask_for != ASK_QUIT) {
            ask_quit(a);
        }
        break;
    default: break;
    }
}

/* The box's rows as the mixer's two groups. */
static const int SOUND_PART[SOUND_ROWS] = {[SOUND_ROW_MUSIC] = MIXER_MUSIC,
                                           [SOUND_ROW_EFFECTS] = MIXER_EFFECTS};

/* One row muted or unmuted, its volume kept. */
static void mute_row(App *a, int row)
{
    SoundSettings s = a->sound.settings; /* a copy, given back whole */
    sound_toggle_part(&s, SOUND_PART[row]);
    a->sound_row = row;
    sound_out_set(&a->sound, s);
}

/* One volume a step up or down. */
static void change_volume(App *a, int row, int by)
{
    SoundSettings s = a->sound.settings;
    int *volume = row == SOUND_ROW_MUSIC ? &s.music : &s.effects;
    int to = *volume + by;
    if (to >= 0 && to <= SOUND_VOLUME_MAX) {
        *volume = to;
    }
    sound_hear_part(&s, SOUND_PART[row]); /* whoever turns a volume wants to hear it */
    a->sound_row = row;
    sound_out_set(&a->sound, s);
}

/* The sound's keys, on every screen: p its box, b all off or on, and with the
 * box open the arrows, Enter and Esc. False for a key that is not theirs; in a build
 * with no sounds that is every key. */
static bool sound_key(App *a, int key)
{
    if (!sound_out_any()) {
        return false;
    }
    if (key == 'b' || key == 'B') {
        SoundSettings s = a->sound.settings;
        sound_toggle_all(&s);
        sound_out_set(&a->sound, s);
        if (!a->sound_open) { /* the box shows it */
            say(a, sound_silent(&s) ? T(SOUND_OFF_B) : T(SOUND_ON_B), NOTICE_FRAMES);
        }
    } else if (key == 'p' || key == 'P') {
        a->sound_open = !a->sound_open;
        a->language_open = false; /* the two boxes share the middle */
    } else if (!a->sound_open) {
        return false;
    } else if (key == KEY_ESCAPE) {
        a->sound_open = false;
    } else if (key == KEY_UP || key == KEY_DOWN) {
        a->sound_row = (a->sound_row + 1) % SOUND_ROWS; /* two rows: the other */
    } else if (key == KEY_LEFT || key == KEY_RIGHT) {
        change_volume(a, a->sound_row, key == KEY_RIGHT ? 1 : -1);
    } else if (key == '\r') {
        mute_row(a, a->sound_row);
    } else {
        return false;
    }
    a->redraw = true;
    return true;
}

/* The box's buttons. */
static bool sound_button(App *a, int key)
{
    if (key == UI_KEY_SOUND_CLOSE) {
        a->sound_open = false;
    } else if (key >= UI_KEY_SOUND_LESS_FIRST && key < UI_KEY_SOUND_LESS_FIRST + SOUND_ROWS) {
        change_volume(a, key - UI_KEY_SOUND_LESS_FIRST, -1);
    } else if (key >= UI_KEY_SOUND_MORE_FIRST && key < UI_KEY_SOUND_MORE_FIRST + SOUND_ROWS) {
        change_volume(a, key - UI_KEY_SOUND_MORE_FIRST, 1);
    } else if (key >= UI_KEY_SOUND_MUTE_FIRST && key < UI_KEY_SOUND_MUTE_FIRST + SOUND_ROWS) {
        mute_row(a, key - UI_KEY_SOUND_MUTE_FIRST);
    } else {
        return false;
    }
    return true;
}

/* The file the language is kept in, beside the sound's. */
#define LANGUAGE_FILE "language.txt"

/* From here on the screen speaks this language. Almost every word on it is
 * made afresh each frame; the few that are kept are made again here, and the
 * message on the top line, said in the old one, goes. */
static void choose_language(App *a, int language)
{
    a->language_open = false;
    if (language == lang_current()) {
        return;
    }
    lang_use(language);
    a->notice[0] = '\0';
    a->notice_frames = 0;
    if (a->death.subject.animal.present) {
        death_words(a);
    }
    char path[4096];
    if (a->language_kept && userdir_data_file_here(path, sizeof(path), LANGUAGE_FILE, true)) {
        (void)lang_setting_write(language, path); /* or next time as before */
    }
}

/* The language to start in: --language, else the one kept from last time,
 * else English. A --frames run neither reads nor keeps one, so that tests and
 * screenshots are the same on every computer. */
static void start_language(App *a, int asked)
{
    a->language_kept = a->opt->frames == 0;
    int language = asked;
    char path[4096];
    if (language < 0 && a->language_kept &&
        userdir_data_file_here(path, sizeof(path), LANGUAGE_FILE, false)) {
        language = lang_setting_read(path);
    }
    lang_use(language >= 0 ? language : LANGUAGE_ENGLISH);
}

/* The language box's keys while it is open, on every screen: up and down,
 * Enter and Esc. False for a key that is not its own. */
static bool language_key(App *a, int key)
{
    if (!a->language_open) {
        return false;
    }
    if (key == KEY_ESCAPE) {
        a->language_open = false;
    } else if (key == KEY_UP || key == KEY_DOWN) {
        int by = key == KEY_DOWN ? 1 : LANGUAGES - 1; /* up: round to the row before */
        a->language_row = (a->language_row + by) % LANGUAGES;
    } else if (key == '\r') {
        choose_language(a, a->language_row);
    } else {
        return false;
    }
    a->redraw = true;
    return true;
}

/* The World menu's language row, and the box's buttons. */
static bool language_button(App *a, int key)
{
    if (key == UI_KEY_LANGUAGE) {
        a->world_menu_open = a->sound_open = false;
        a->language_open = true;
        a->language_row = lang_current();
    } else if (key == UI_KEY_LANGUAGE_CLOSE) {
        a->language_open = false;
    } else if (key >= UI_KEY_LANGUAGE_FIRST && key < UI_KEY_LANGUAGE_FIRST + LANGUAGES) {
        choose_language(a, key - UI_KEY_LANGUAGE_FIRST);
    } else {
        return false;
    }
    return true;
}

static void handle_key(App *a, int key)
{
    /* F3 first: it only shows or hides the counter, so it works on every
     * screen, a question's box included, and must not also end the prelude,
     * answer a question or reach a menu. */
    if (key == KEY_F3) {
        a->fps_on = !a->fps_on;
        a->redraw = true;
        return;
    }
    if (a->asking) {
        ask_key(a, key);
        return;
    }
    /* Before the prelude, which most keys end, and the menus, which take
     * every key: sound and the language have nothing to do with either. */
    if (sound_key(a, key) || language_key(a, key)) {
        return;
    }
    bool resume = !PLATFORM_IS_PAGE && (key == UI_KEY_CONTINUE || key == 'D');
    bool in_setup = a->sandbox.menu == SANDBOX_MENU_SETUP;
    /* A key may read or change the world, so it comes back from
     * the ancestors' thread first: this waits for the tick under way. A key
     * that ends the prelude (below) then ends it where that tick left it. */
    take_world(a);
    if (!screen_key(a, key)) {
        claim_world(a);
    }
#ifndef VEREDAS_DEMO
    /* m while the ancestors evolve: Sandbox, and its setup screen, since a new
     * start is cheapest before anything has been watched. From Sandbox, back
     * to Documentary: the setup screen, which holds the ancestors, closes as
     * with Esc, and they go on with the rules they had. */
    if (a->prelude.active && !a->prelude.replay && a->sandbox.on &&
        (key == 'm' || key == 'M')) {
        a->sandbox.on = false;
        a->sandbox.menu = SANDBOX_MENU_NONE;
        a->look_on = true;
        a->redraw = true;
        return;
    }
    if (a->prelude.active && !a->prelude.replay && !in_setup &&
        (key == 'm' || key == 'M')) {
        a->sandbox.on = true;
        a->look_on = false;
        sandbox_open_setup(&a->sandbox, &a->sim.set);
        a->redraw = true;
        return;
    }
#endif
    /* Ordinary desktop ancestors accept Continue. Other dismissal keys
     * stop the wait where it got to, without also acting on the world. */
    if (a->prelude.active && key != 'q' && !in_setup &&
        (!resume || a->prelude.replay)) {
        app_prelude_stop(&a->prelude);
        a->notice[0] = '\0';
        a->redraw = true;
        return;
    }
    if (fav_key(a, key)) {
        a->redraw = true;
        return;
    }
    if (watch_key(a, key)) {
        a->redraw = true;
        return;
    }
    if (manual_death(a) && a->sandbox.menu == SANDBOX_MENU_NONE &&
        (key == 'e' || key == 'E' || key == 'k' || key == 'K' ||
         key == 'g' || key == 'G' || key == 'w' || key == 'W' ||
         key == 'u' || key == 'U')) {
        say(a, T(CHOOSE_A_CHILD_OR_RETURN_TO_THE), NOTICE_FRAMES);
        return;
    }
    /* The open notice list takes the number keys: each follows a row. */
    if (a->notices_open && key >= '1' && key <= '9') {
        follow_notice(a, notices_get(&a->notices, (uint32_t)(key - '1')));
        a->redraw = true;
        return;
    }
    /* The mode and the Sandbox tools first: an open menu takes every key.
     * q always reaches the switch. */
    /* A screen key is never a Sandbox tool's (screen_key), so the tools are
     * asked only when the world is here. */
    if (key != 'q' && !a->tick.away) {
        char line[256] = "";
        const Creature *followed = inspect_creature(&a->inspect, screen_world(a));
        bool was_sandbox = a->sandbox.on;
        int took = sandbox_key(&a->sandbox, &a->sim, key, followed,
                               platform_now_ms(), line, sizeof(line));
        if (took != 0 && !a->tick.away) {
            /* A tool may have changed the world: a gift, the weather. */
            world_changed(a, true);
        }
        record_verb(a);
        if (took == SANDBOX_RESTART) {
            restart_with_setup(a);
            a->redraw = true;
            return;
        }
        if (took == SANDBOX_TAKEN) {
            /* A new mode brings its own camera: on in Documentary. */
            if (a->sandbox.on != was_sandbox) {
                a->look_on = !a->sandbox.on;
            }
            if (line[0] != '\0') {
                say(a, line, 2 * NOTICE_FRAMES);
            }
            a->redraw = true;
            return;
        }
    }
    if (resume) {
        continue_newest(a);
        return;
    }
    /* Any key but a second x takes back a first x's question. */
    if (key != 'x' && key != 'X') {
        a->keep_asked = false;
    }
    /* Branching is a Sandbox tool; Documentary never changes a world. */
#ifdef VEREDAS_DEMO
    if (a->sandbox.on &&
        (key == 'x' || key == 'X' || key == '\t' || key == 'v' || key == 'V')) {
        say(a, T(NOT_IN_THE_BROWSER_DEMO_WEATHER_ONLY), NOTICE_FRAMES);
        return;
    }
#endif
    if (a->sandbox.on && (key == 'x' || key == 'X')) {
        branch_key(a);
        a->redraw = true;
        return;
    }
    if (a->sandbox.on && key == '\t') {
        switch_branch(a);
        a->redraw = true;
        return;
    }
    if (a->sandbox.on && (key == 'v' || key == 'V')) {
        if (a->branches.split) {
            a->compare_open = !a->compare_open;
        } else {
            say(a, T(NOTHING_TO_COMPARE_X_SPLITS_THE_WORLD),
                NOTICE_FRAMES);
        }
        a->redraw = true;
        return;
    }
    switch (key) {
    case 'q':
        if (!PLATFORM_IS_PAGE) { /* stopping a page would only freeze it */
            ask_quit(a);
        }
        break;
    case ' ':
        a->paused = !a->paused;
        if (manual_death(a) && a->fall_watching) {
            say(a, a->paused ? T(TIME_WILL_STAY_PAUSED) : T(TIME_WILL_RESUME_AFTER_CHOOSING),
                NOTICE_FRAMES);
        }
        break;
    case '+':
    case '=': /* the same key as + on most keyboards, without shift */
        end_lapse(a); /* the player's own speed, from where it was */
        if (a->speed < APP_SPEED_COUNT - 1) {
            a->speed++;
        }
        break;
    case '-':
        end_lapse(a);
        if (a->speed > 0) {
            a->speed--;
        }
        break;
    case 'r':
        ask_new_world(a);
        break;
    case 'n': /* only here, where it cannot end a living world by a slip */
        if (sim_is_over(screen_world(a))) {
            ask_new_world(a); /* the other branch may still live */
        }
        break;
    case 's':
        if (!PLATFORM_IS_PAGE) {
            (void)save_current_world(a, a->notice, sizeof(a->notice));
            a->notice_frames = NOTICE_FRAMES;
        }
        break;
    case ']':
        zoom_or_dive(a, 1, a->camera.view_w / 2, a->camera.view_h / 2);
        break;
    case '[':
        zoom_or_dive(a, -1, a->camera.view_w / 2, a->camera.view_h / 2);
        break;
    /* The level keys. SDL reports the key, not the character shift makes, so
     * < and > arrive as , and . on most keyboards; --keys can send < and >. */
    case ',':
    case '<':
    case KEY_PAGE_UP:
        level_key(a, -1);
        break;
    case '.':
    case '>':
    case KEY_PAGE_DOWN:
        level_key(a, 1);
        break;
    case KEY_LEFT: pan(a, -ARROW_PAN, 0); break;
    case KEY_RIGHT: pan(a, ARROW_PAN, 0); break;
    case KEY_UP: pan(a, 0, -ARROW_PAN); break;
    case KEY_DOWN: pan(a, 0, ARROW_PAN); break;
    case 'l':
    case 'L':
        toggle_page(a);
        break;
    case 'j':
        jump(a);
        break;
    case 'e':
    case 'E':
        a->notices_open = !a->notices_open;
        if (a->notices_open && a->notices.total == 0) {
            a->notices_open = false;
            say(a, T(NO_NOTICES_YET), NOTICE_FRAMES);
        }
        break;
    case '/': /* the ? key: SDL gives the key, not the character shift makes */
    case '?':
    case 'h':
    case 'H':
        a->keys_open = !a->keys_open;
        break;
    case 'i':
    case 'I':
        fav_toggle_panel(a);
        break;
    case 't':
    case 'T':
        star_key(a, WATCH_ANIMAL);
        break;
    case 'z':
    case 'Z':
        star_key(a, WATCH_FAMILY);
        break;
    case 'c':
    case 'C':
        copy_code(a);
        break;
    case 'o':
    case 'O':
        open_code(a);
        break;
    case 'f':
    case 'F':
        a->look_on = !a->look_on;
        say(a, a->look_on ? T(CAMERA_ON_IT_PICKS_WHO_TO_FOLLOW)
                          : T(CAMERA_OFF_FOLLOW_BY_HAND), NOTICE_FRAMES);
        break;
    case KEY_ESCAPE:
        /* The pages first, so Esc never lets go of a creature behind them. */
        if (a->world_menu_open) {
            a->world_menu_open = false;
        } else if (a->keys_open) {
            a->keys_open = false;
        } else if (a->compare_open) {
            a->compare_open = false;
        } else if (a->notices_open) {
            a->notices_open = false;
        } else if (a->page.open) {
            close_story(a);
        } else {
            release_follow(a);
        }
        break;
    default: break;
    }
}

/* A click on a button: the key it stands for, as if pressed; the world
 * button opens or closes its menu, and a row of that menu closes it. */
static void press_button(App *a, int key)
{
    playlog_click(&a->playlog);
    if (key == UI_KEY_BLOCK) {
        return; /* a box's background: nothing, and not the world behind */
    }
    /* After the background test: a click on a box beside its buttons is a
     * click, but not on a button. */
    playlog_button(&a->playlog, key);
    a->button_clicks++;
    if (sound_button(a, key) || language_button(a, key)) {
        return;
    }
    if (key == UI_KEY_WORLD_MENU) {
        a->world_menu_open = !a->world_menu_open;
        if (!PLATFORM_IS_PAGE && a->world_menu_open) {
            a->save_available = app_continue_available(a->opt->save_path);
        }
        return;
    }
    a->world_menu_open = false;
    /* Every other button reads or changes the world (following someone from
     * the panel), or is a key, which handle_key would take it back for. */
    take_world(a);
    if (fav_action(a, key) || watch_action(a, key)) {
        return;
    }
    switch (key) {
    case UI_KEY_FOLLOW_TOP_HUNTER:
    case UI_KEY_FOLLOW_OLDEST:
    case UI_KEY_FOLLOW_LARGEST_FAMILY:
        if (!manual_death(a)) {
            follow_from_panel(a, key);
        }
        break;
    /* Each page's x closes that page, whatever else is open. */
    case UI_KEY_CLOSE_STORY: close_story(a); break;
    case UI_KEY_CLOSE_NOTICES: a->notices_open = false; break;
    case UI_KEY_CLOSE_COMPARE: a->compare_open = false; break;
    case UI_KEY_CLOSE_KEYS: a->keys_open = false; break;
    case UI_KEY_LET_GO: release_follow(a); break;
    case UI_KEY_MENU_FIRST:
        say(a, sandbox_skipping(&a->sandbox) ? T(SKIPPING_AHEAD_ESC_STOPS_IT)
                                             : T(CLOSE_THE_MENU_FIRST_ESC),
            NOTICE_FRAMES);
        break;
    default: handle_key(a, key); break;
    }
}

static void handle_event(App *a, const Event *e)
{
    a->redraw = true;
    /* Only the player's own doing counts; a resize or a quit does not. */
    if (e->kind == EV_KEY || e->kind == EV_DOWN || e->kind == EV_WHEEL ||
        (e->kind == EV_MOVE && a->pressed)) {
        a->idle_frames = 0;
    }
    /* The mouse against a question no frame has drawn yet: what is on screen
     * is still the picture without it, whose buttons must not answer. */
    if (a->asking && !a->ask_shown &&
        (e->kind == EV_DOWN || e->kind == EV_UP || e->kind == EV_WHEEL)) {
        return;
    }
    switch (e->kind) {
    case EV_QUIT:
        close_request(a);
        break;
    case EV_KEY:
        playlog_key(&a->playlog, e->key);
        handle_key(a, e->key);
        break;
    case EV_WHEEL:
        /* Not over a menu, page or button drawn on the map: the wheel there
         * belongs to the box, as a press does, not to the world behind it. */
        if (over_view(a, e->x, e->y) && ui_key_at(&a->ui, e->x, e->y) == UI_NONE) {
            /* The camera counts from the view's own corner. */
            zoom_or_dive(a, e->delta, e->x - a->layout.view_x, e->y - a->layout.view_y);
        }
        break;
    case EV_DOWN:
        a->dragging = false;
        a->pressed_child.present = a->pressed_parent.present = false;
        a->press_x = a->mouse_x = e->x;
        a->press_y = a->mouse_y = e->y;
        /* A press on a button is the button's alone: the world and the panel
         * behind it never see it. */
        if (ui_mouse_down(&a->ui, e->x, e->y)) {
            a->pressed_child = shown_target(a, a->ui.down_key);
            a->pressed_parent = a->shown_watch.parent;
            a->pressed = false;
            break;
        }
        /* Anywhere else, the world menu closes, as menus do. */
        a->world_menu_open = false;
        a->pressed = over_view(a, e->x, e->y);
        break;
    case EV_UP: {
        /* Braces: a case may declare a variable only inside a block of its own. */
        int down_key = a->ui.down_key;
        int over_key = ui_key_at(&a->ui, e->x, e->y);
        int key = ui_mouse_up(&a->ui, e->x, e->y);
        bool stayed = abs(e->x - a->press_x) <= CLICK_SLOP &&
                      abs(e->y - a->press_y) <= CLICK_SLOP;
        if (a->pressed_child.present && !world_away(a) &&
            (over_key == down_key || stayed) &&
            (!same_animal(a->pressed_parent, a->shown_watch.parent) ||
             !same_animal(a->pressed_child, shown_target(a, key)))) {
            if (down_key == UI_KEY_WATCH_FAMILY) {
                a->child_rows_cached = 0;
                say(a, T(THE_FAMILY_CHOICE_CHANGED_CHOOSE_AGAIN), 2 * NOTICE_FRAMES);
            } else if (down_key == UI_KEY_WATCH_KILLER) {
                killer_stale(a);
            } else {
                child_stale(a, life_child_slot(screen_world(a), a->pressed_parent.id,
                                               a->pressed_child.id) < 0);
            }
        } else if (key != UI_NONE) {
            press_button(a, key);
        } else if (a->pressed && !a->dragging) {
            click(a, e->x, e->y);
        }
        a->pressed_child.present = a->pressed_parent.present = false;
        a->pressed = false;
        a->dragging = false;
        break;
    }
    case EV_MOVE:
        ui_mouse_move(&a->ui, e->x, e->y, platform_now_ms());
        if (a->pressed && !a->dragging &&
            (abs(e->x - a->press_x) > CLICK_SLOP ||
             abs(e->y - a->press_y) > CLICK_SLOP)) {
            a->dragging = true;
        }
        if (a->dragging) {
            /* Dragging pulls the world along: the view moves the other way. */
            pan(a, a->mouse_x - e->x, a->mouse_y - e->y);
            a->mouse_x = e->x;
            a->mouse_y = e->y;
        }
        break;
    case EV_RESIZE:
        apply_window_size(a, e->w, e->h);
        break;
    }
}

/* The top line: boxes for the mode, the date, the animals, the speed, the
 * branch, the weather and who is followed, with the message of the moment. */
static void draw_title(App *a, const Creature *followed)
{
    /* static: a TopState holds 300 bytes of text, and this keeps it off the
     * frame's stack, which the browser keeps small. Filled anew every frame. */
    static TopState st;
    memset(&st, 0, sizeof(st));
    /* From the world, or from the glance while the ancestors' thread has it. */
    WorldTop w = world_top(a);
    int tpy = w.ticks_per_year;
    st.sandbox = a->sandbox.on;
    st.paused = time_held(a);
    st.game_over = w.over;
    st.split = a->branches.split;
    st.branch = a->branches.shown == 0 ? 'A' : 'B';
    st.year = years_whole(w.tick, tpy);
    st.season = years_season_of(w.tick, tpy);
    st.animals = w.animals;
    st.speed = APP_SPEEDS[a->speed];
    /* Said only when the world falls clearly short of the speed asked, and
     * while it is running: a tenth under is the clock's own wobble. Never in
     * a --frames run, whose frames are not paced by the clock: its pictures
     * must be the same on every computer. */
    if (a->opt->frames == 0 && a->ticks_rate > 0 && !time_held(a) &&
        platform_now_ms() - a->rate_last_ms <= 250u &&
        a->ticks_rate * 10 < st.speed * 9) {
        st.real_speed = a->ticks_rate;
    }
    if (weather_active(&w.weather, w.tick)) {
        st.weather_kind = w.weather.kind;
        /* An event lasts a season (actions.c). The cast: ticks_per_year is a
         * positive int, the length a tick count. */
        st.weather_left = weather_left(&w.weather, w.tick, (uint64_t)tpy / 4u);
        weather_label(&w.weather, w.tick, tpy, st.weather_label,
                      sizeof(st.weather_label));
    }
    if (followed != NULL) {
        name_from_id(followed->id, st.following, sizeof(st.following));
        st.by_camera = a->selection.origin == WATCH_FOLLOW_AUTOMATIC;
    }
    snprintf(st.level, sizeof(st.level), "%s", levels_name(a->camera.level));
    utf8_copy(st.notice, sizeof(st.notice), a->notice);
    if (a->fps_on) {
        fps_text(&a->fps, st.fps, sizeof(st.fps));
    }
    bar_top_draw(&a->ui, &a->canvas, a->canvas.w, &st);
}

/* The bar of buttons along the bottom, and the world menu above its right end
 * while open. */
static void draw_bottom(App *a)
{
    BottomState st = {0}; /* every field not set below is 0 or false */
    st.paused = a->paused;
    st.sandbox = a->sandbox.on;
    st.split = a->branches.split;
#ifdef VEREDAS_DEMO
    st.demo = true;
#endif
    st.following = a->inspect.following;
    st.level_up = levels_step(a->camera.level, -1) != a->camera.level;
    st.level_down = levels_step(a->camera.level, 1) != a->camera.level;
    st.look_on = a->look_on;
    st.speed = APP_SPEEDS[a->speed];
    st.has_sound = sound_out_any();
    st.silent = sound_silent(&a->sound.settings);
    st.sound_open = a->sound_open;
    st.world_menu_open = a->world_menu_open;
    st.menu_open = a->sandbox.menu != SANDBOX_MENU_NONE || sandbox_skipping(&a->sandbox);
    bar_bottom_draw(&a->ui, &a->canvas, a->layout.help_y, a->canvas.w, &st);
    if (a->world_menu_open && !st.menu_open) {
        bar_world_menu_draw(&a->ui, &a->canvas, a->canvas.w - 2,
                            a->layout.help_y - 2, PLATFORM_IS_PAGE,
                            a->prelude.active && a->prelude.replay,
                            a->save_available, sound_out_any());
    }
}

/* The enlarged body, with a caption above it. */
static void draw_enlarged(App *a, uint32_t lineage, const FamilySample *newest)
{
    const Layout *l = &a->layout;
    char caption[64];
    if (lineage != FAMILY_NONE) {
        lang_write(caption, sizeof(caption), LARGEST_N, (unsigned)lineage);
    } else {
        utf8_copy(caption, sizeof(caption), T(NO_FAMILY_YET));
    }
    cells_canvas_set(&a->canvas, l->panel_x, l->family_y);
    render_text(0, 0, caption, PANEL_COLS);
    /* In the middle of the panel's width, below the caption. */
    int x = l->panel_x + (SCENE_PANEL_W - SCENE_ENLARGED_W) / 2;
    int y = l->family_y + FONT_H;
    if (newest != NULL) {
        scene_draw_sample(&a->scene, &a->canvas, newest, lineage, a->body_ms, x, y);
    }
}

/* The family's bodies over time, with a caption above them. A family outside the
 * recorded ones has no strip, and the caption says so. */
static void draw_strip(App *a, uint32_t lineage, const FamilySample *samples, int n)
{
    const Layout *l = &a->layout;
    int y = l->family_y + (SCENE_ENLARGED_ROWS * FONT_H);
    cells_canvas_set(&a->canvas, l->panel_x, y);
    char caption[64];
    /* The longest id, 10 digits, would still only lose the end of the words. */
    if (n == 0) {
        lang_write(caption, sizeof(caption), N_NO_RECORD, (unsigned)lineage);
    } else {
        lang_write(caption, sizeof(caption), PANEL_FAMILY_NUMBER, (unsigned)lineage);
    }
    render_text(0, 0, lineage != FAMILY_NONE ? caption : "", PANEL_COLS);
    scene_draw_strip_samples(&a->scene, &a->canvas, samples, n, lineage, l->panel_x,
                             y + FONT_H, SCENE_PANEL_W);
}

/* The bottom of the world panel: the largest family and its newest body.
 * (A followed creature's own family is on its card.) */
static void draw_family(App *a)
{
    if (!a->layout.show_enlarged) {
        return;
    }
    /* While the ancestors' thread has the families too, their last glance. */
    uint32_t lineage;
    FamilySample own[FAMILY_STRIP];
    const FamilySample *samples = own;
    int n;
    if (world_away(a)) {
        lineage = a->glance.lineage;
        samples = a->glance.strip;
        n = a->glance.strip_n;
    } else {
        lineage = family_largest(&a->families, screen_world(a));
        n = family_strip(&a->families, lineage, own);
    }
    draw_enlarged(a, lineage, n > 0 ? &samples[n - 1] : NULL);
    if (a->layout.show_strip) {
        draw_strip(a, lineage, samples, n);
    }
}

/* The panel's facts for this frame: counted afresh only when the world may
 * have changed since they were last counted (a tick, another seed, a birth or
 * death, a refused birth, any event or pretend key; a new world clears
 * panel_valid in forget_old_world). Otherwise the same facts as a count now
 * would give, so the same panel. */
static const PanelFacts *panel_now(App *a)
{
    const Sim *s = screen_world(a);
    if (!a->panel_valid || a->panel_tick != s->tick || a->panel_seed != s->seed ||
        a->panel_count != s->pool.count || a->panel_refused != s->pool.births_refused ||
        a->panel_serial != a->input_serial) {
        panel_facts(s, &a->panel_cache);
        a->panel_valid = true;
        a->panel_tick = s->tick;
        a->panel_seed = s->seed;
        a->panel_count = s->pool.count;
        a->panel_refused = s->pool.births_refused;
        a->panel_serial = a->input_serial;
    }
    return &a->panel_cache;
}

/* The world panel's lines that follow someone, as buttons. A line that did
 * not fit is not on screen, so it gets none. While following, the panel
 * lists that creature instead, and these lines are not there. */
static void panel_hits(App *a)
{
    const Layout *l = &a->layout;
    if (PANEL_ROW_TOP_HUNTER < l->panel_rows) {
        ui_add_hit_tip(&a->ui, l->panel_x, l->panel_y + PANEL_ROW_TOP_HUNTER * FONT_H,
                       SCENE_PANEL_W, FONT_H, UI_KEY_FOLLOW_TOP_HUNTER,
                       T(FOLLOW_THE_TOP_HUNTER));
    }
    if (PANEL_ROW_OLDEST < l->panel_rows) {
        ui_add_hit_tip(&a->ui, l->panel_x, l->panel_y + PANEL_ROW_OLDEST * FONT_H,
                       SCENE_PANEL_W, FONT_H, UI_KEY_FOLLOW_OLDEST,
                       T(FOLLOW_THE_OLDEST));
    }
    if (l->show_enlarged) {
        ui_add_hit_tip(&a->ui, l->panel_x, l->family_y, SCENE_PANEL_W,
                       SCENE_ENLARGED_ROWS * FONT_H, UI_KEY_FOLLOW_LARGEST_FAMILY,
                       T(FOLLOW_ONE_OF_THE_LARGEST_FAMILY));
    }
}

static void draw_panel(App *a, const Creature *followed)
{
    const Layout *l = &a->layout;
    if (!l->has_panel) {
        return;
    }
    /* Rows are whole; this clears what is left below the last of them. */
    canvas_rect(&a->canvas, l->panel_x, l->panel_y, SCENE_PANEL_W, l->view_h,
                canvas_rgb(PALETTE_TEXT_BACKGROUND.r, PALETTE_TEXT_BACKGROUND.g,
                           PALETTE_TEXT_BACKGROUND.b));
    if (followed != NULL) {
        /* While following, the panel is that animal's card. */
        CardStars stars = {
            .animal = watch_favourites_contains(
                &a->favourites, (WatchFavouriteKey){WATCH_ANIMAL, followed->id}),
            .family = watch_favourites_contains(
                &a->favourites, (WatchFavouriteKey){WATCH_FAMILY, followed->lineage}),
        };
        /* Asked of the world drawn, once per tick of it (partners.h). */
        bool lonely = partners_lonely(&a->partners, screen_world(a), followed);
        card_draw(&a->ui, &a->scene, &a->canvas, l->panel_x, l->panel_y,
                  SCENE_PANEL_W, l->view_h, screen_world(a), &a->families, followed,
                  a->body_ms, a->sandbox.on, &stars, lonely);
        return;
    }
    cells_canvas_set(&a->canvas, l->panel_x, l->panel_y);
    if (world_away(a)) {
        panel_draw_facts(&a->glance.panel, 0, 0, l->panel_rows);
    } else {
        panel_draw_facts(panel_now(a), 0, 0, l->panel_rows);
    }
    panel_hits(a);
    draw_family(a);
}

/* A page's box over the map: its background, and a hit over all of it so a
 * click on the page never reaches the world behind. The page's x goes on
 * after its text (ui_close_button_key), so it is drawn over the text and,
 * added later, wins over this hit. */
static void page_box(App *a, int x, int y, int w, int h)
{
    canvas_rect(&a->canvas, x, y, w, h,
                canvas_rgb(PALETTE_TEXT_BACKGROUND.r, PALETTE_TEXT_BACKGROUND.g,
                           PALETTE_TEXT_BACKGROUND.b));
    ui_add_hit(&a->ui, x, y, w, h, UI_KEY_BLOCK);
}

/* Columns of a page's first line the x leaves free: its 16 pixels and the 2
 * of air beside it are 3 characters of 8. */
#define CLOSE_COLUMNS 3

/* The L page over the world's area, inset by a character all round, so the
 * world keeps showing (and running) at its edges. */
static void draw_page(App *a, int reserved)
{
    const Layout *l = &a->layout;
    int x = l->view_x + FONT_W, y = l->view_y + FONT_H / 2;
    int w = l->view_w - 2 * FONT_W, h = l->view_h - FONT_H;
    if (w < FONT_W * 12 || h < FONT_H * 2) {
        return; /* too small to read; the world shows instead */
    }
    int cols = w / FONT_W;
    int rows = (h - reserved) / FONT_H;
    if (rows > LIFE_PAGE_MAX_LINES) {
        rows = LIFE_PAGE_MAX_LINES;
    }
    /* static: about 7 KB, kept off the stack, which is small in the web
     * build. Only this function uses it, one frame at a time. */
    static char lines[LIFE_PAGE_MAX_LINES][LIFE_PAGE_LINE_BYTES];
    int n = life_page_text(&a->page, screen_world(a)->set.ticks_per_year, cols, lines,
                           rows);
    page_box(a, x, y, w, h);
    cells_canvas_set(&a->canvas, x, y);
    /* The first line stops short of the x. */
    for (int r = 0; r < n; r++) {
        render_text(0, r, lines[r], r == 0 ? cols - CLOSE_COLUMNS : cols);
    }
    ui_close_button_key(&a->ui, &a->canvas, x, y, w, UI_KEY_CLOSE_STORY,
                        T(CLOSE_THE_STORY_L));
}

static WatchChildPage children_read(App *a, uint32_t parent, int rows, int *page)
{
    const Sim *s = screen_world(a);
    if (a->child_rows_cached != rows || a->child_tick_cached != s->tick ||
        a->child_parent_cached != parent || a->child_page_cached != *page) {
        a->child_cache = life_children_page(s, parent, rows, page);
        a->family_cache = (WatchFavouriteResult){0};
        if (a->child_cache.living_count == 0 && a->death.subject.animal.present &&
            a->death.subject.animal.id == parent) {
            a->family_cache = watch_family(s, a->death.subject.last_lineage);
        }
        a->child_rows_cached = rows;
        a->child_tick_cached = s->tick;
        a->child_parent_cached = parent;
        a->child_page_cached = *page;
    }
    return a->child_cache;
}

/* ---- The death card (made larger 2026-12-22) ------------------------ */

/* How long the card takes to come in: it slides down a little while the
 * map around the place the animal fell dims. A fraction of a second. */
#define DEATH_CARD_ENTER_MS 240
#define DEATH_CARD_SLIDE 16 /* pixels it slides down */
#define DEATH_CARD_DIM 72   /* 256ths the map darkens by, at the end */

/* 0 as the card appears, 256 once it is in, eased: fast, then slowing. */
static int death_card_entered(const App *a)
{
    if (!a->death_card_up) {
        return 0;
    }
    uint64_t since = a->last_ms - a->death_card_since;
    if (since >= DEATH_CARD_ENTER_MS) {
        return 256;
    }
    int t = (int)(since * 256 / DEATH_CARD_ENTER_MS); /* under 256: fits an int */
    int left = 256 - t;
    return 256 - left * left / 256;
}

/* True while the card is coming in: every frame is drawn until it is in,
 * though time is held. */
static bool death_card_entering(const App *a)
{
    return a->death_card_up && death_card_entered(a) < 256;
}

/* Where the animal fell, on screen: the foot of its body, as the fall was
 * drawn (scene.c, add_falls). False when its body was not kept, when it fell
 * on another level than the one shown, or at the World zoom's squares. */
static bool death_spot(const App *a, int *x, int *y)
{
    if (!a->death.body.kept || a->death_spot_level != a->camera.level ||
        camera_sprite_size(&a->camera) == 0) {
        return false;
    }
    int ppc = camera_ppc(&a->camera), sx, sy;
    camera_to_screen(&a->camera, (float)a->death_body.x, (float)a->death_body.y, &sx, &sy);
    *x = a->layout.view_x + sx + ppc / 2;
    *y = a->layout.view_y + sy + ppc * 13 / 16;
    return over_view(a, *x, *y);
}

/* The line from its life under how it died: its kind of body, its age and its
 * young ("gazelle, 7.9 y, 3 young"), from the body kept, else from the story
 * kept while it was followed; "" when neither is known. */
static void death_life(const App *a, char *out, size_t len)
{
    const Sim *s = screen_world(a);
    char age[32];
    uint32_t young;
    const char *kind = NULL;
    if (a->death.body.kept) {
        SpriteBody b = sprite_body(&a->death_body, &s->set, SPRITE_BASE_DETAIL);
        kind = kind_name(b.species);
        years_format(age, sizeof(age), a->death_body.age, s->set.ticks_per_year);
        young = a->death_body.tally.children;
    } else if (a->death_story.known && a->death_story.id == a->death.subject.animal.id) {
        years_format(age, sizeof(age), a->death_story.age, s->set.ticks_per_year);
        young = a->death_story.tally.children;
    } else if (s->chronicle.lives != NULL &&
               chronicle_find(&s->chronicle, a->death.subject.animal.id) != NULL) {
        /* A restored decision: the chronicle's table, when it kept the life. */
        const NotableLife *life = chronicle_find(&s->chronicle, a->death.subject.animal.id);
        years_format(age, sizeof(age), life->age, s->set.ticks_per_year);
        young = life->tally.children;
    } else {
        out[0] = '\0';
        return;
    }
    char count[48];
    if (young == 0) {
        utf8_copy(count, sizeof(count), T(NO_YOUNG));
    } else {
        lang_write(count, sizeof(count), A_COUNT_OF_YOUNG, (unsigned)young);
    }
    if (kind != NULL) {
        snprintf(out, len, "%s, %s, %s", kind, age, count);
    } else {
        snprintf(out, len, "%s, %s", age, count);
    }
}

/* Half a ring of light dots on the ground where it fell, breathing out a pixel
 * or two with the paused scenery's steps: the far half (front false) goes
 * behind the body lying there, the near half in front of it. */
static void death_ring(App *a, int cx, int cy, bool front)
{
    int ppc = camera_ppc(&a->camera);
    int dot = ppc >= 32 ? 3 : 2;
    int step = scene_paused_frame(a->last_ms) % 4;
    int rx = (ppc * 5 / 4 > 14 ? ppc * 5 / 4 : 14) + (step == 3 ? 1 : step) * dot / 2;
    int ry = rx / 2;
    uint32_t ink = canvas_rgb(PALETTE_TEXT.r, PALETTE_TEXT.g, PALETTE_TEXT.b);
    enum { DOTS = 24 };
    /* y grows downwards: the first half of the turn is the near one. */
    for (int i = front ? 0 : DOTS / 2; i < (front ? DOTS / 2 : DOTS); i++) {
        float angle = 6.2831853f * (float)i / (float)DOTS;
        /* Rounded to the nearest pixel; the casts take whole pixels. */
        int x = cx + (int)lroundf(cosf(angle) * (float)rx) - dot / 2;
        int y = cy + (int)lroundf(sinf(angle) * (float)ry) - dot / 2;
        if (over_view(a, x, y)) {
            canvas_rect(&a->canvas, x, y, dot, dot, ink);
        }
    }
}

/* The death card where the eye goes: across the middle of the map, above the
 * place the animal fell (the camera stays on it), with the map dimmed around
 * that place, the dead animal lying in it and a ring around it. The full card with its pictures when it fits
 * above the place, else the compact one, above it or else below. */
static void draw_death_card(App *a, const StoryWatchDraw *watch)
{
    const Layout *l = &a->layout;
    const Sim *s = screen_world(a);
    if (!a->death_card_up) {
        a->death_card_up = true;
        a->death_card_since = a->last_ms;
    }
    int entered = death_card_entered(a);
    CanvasClip view = {l->view_x, l->view_y, l->view_w, l->view_h};
    int sx = 0, sy = 0;
    bool spot = death_spot(a, &sx, &sy);
    int ppc = camera_ppc(&a->camera);
    int keep = 256 - DEATH_CARD_DIM * entered / 256;
    if (spot) {
        /* Two steps, half the dimming each, so the light's edge is soft. */
        int rx = 3 * ppc > 40 ? 3 * ppc : 40;
        int half = 256 - (256 - keep) / 2;
        canvas_darken_outside_ellipse(&a->canvas, sx, sy - ppc / 2, rx, rx * 2 / 3, half, view);
        canvas_darken_outside_ellipse(&a->canvas, sx, sy - ppc / 2, rx * 4 / 3, rx * 8 / 9,
                                      half, view);
        /* The dead animal itself, over whoever stands there now, so the light
         * points at the one the card is about. */
        death_ring(a, sx, sy, false);
        scene_draw_fallen(&a->scene, &a->canvas, &a->camera, s, &a->death_body, l->view_x,
                          l->view_y);
        death_ring(a, sx, sy, true);
    } else {
        canvas_darken_clip(&a->canvas, keep, view);
    }

    int w = death_card_width(l->view_w);
    int x = l->view_x + (l->view_w - w) / 2;
    int top = l->view_y + 8, bottom = l->view_y + l->view_h - 8;
    /* The card's bottom stays this far above the place: room for a body as
     * tall as three cells, or 40 pixels, and the ring's top. */
    int clear_above = spot ? sy - (3 * ppc > 40 ? 3 * ppc : 40) - 6 : bottom;
    int clear_below = spot ? sy + ppc / 2 + 10 : bottom;
    DeathCardSize size = DEATH_CARD_FULL;
    bool killer = watch->killer.present;
    int h = death_card_height(size, killer);
    int y;
    if (!spot) {
        /* Nowhere to keep clear: a fifth of the way down, as high as it fits. */
        y = l->view_y + l->view_h / 5;
        if (y + h > bottom) {
            size = DEATH_CARD_COMPACT;
            h = death_card_height(size, killer);
            y = top;
        }
    } else if (clear_above - h >= top) {
        y = clear_above - h;
    } else if (clear_above - death_card_height(DEATH_CARD_COMPACT, killer) >= top) {
        size = DEATH_CARD_COMPACT;
        h = death_card_height(size, killer);
        y = clear_above - h;
    } else {
        size = DEATH_CARD_COMPACT;
        h = death_card_height(size, killer);
        y = clear_below + h <= bottom ? clear_below : top;
    }
    /* Never above the top of the view, nor too far down it: near the middle. */
    if (spot && y > l->view_y + l->view_h / 3 && clear_above - h >= top) {
        int third = l->view_y + l->view_h / 3;
        y = third + h <= clear_above ? third : y;
    }
    y -= DEATH_CARD_SLIDE * (256 - entered) / 256;
    if (y < l->view_y) {
        y = l->view_y;
    }

    char name[16], life[160];
    name_from_id(a->death.subject.animal.id, name, sizeof(name));
    death_life(a, life, sizeof(life));
    /* Its picture: the body, else the family's newest sample. */
    FamilySample samples[FAMILY_STRIP];
    int n_samples = 0;
    if (!a->death.body.kept) {
        n_samples = family_strip(&a->families, a->death.subject.last_lineage, samples);
    }
    /* The animal Follow offers, for its picture. Id 0 is a legal id. */
    const Creature *heir = NULL;
    int heir_slot = -1;
    if (watch->children.count > 0) {
        heir_slot = life_find_slot(s, watch->children.children[0].id);
    } else if (watch->family.state == WATCH_LIVING) {
        heir_slot = life_find_slot(s, watch->family.target_id);
    }
    if (heir_slot >= 0) {
        heir = &s->pool.items[heir_slot];
    }
    char grudge[64] = "";
    if (killer) {
        doing_remember_text(doing_remembering(s, a->death.subject.animal.id),
                            watch->killer.id, grudge, sizeof(grudge));
    }
    DeathCard card = {
        .watch = watch,
        .grudge = grudge,
        .name = name,
        .how = a->death_how, /* "died of hunger", the name being above it */
        .life = life,
        .body = a->death.body.kept ? &a->death_body : NULL,
        .sample = n_samples > 0 ? &samples[n_samples - 1] : NULL,
        .lineage = a->death.subject.last_lineage,
        .heir = heir,
        .body_ms = a->body_ms,
    };
    death_card_draw(&a->ui, &a->scene, &a->canvas, s, x, y, w, size, &card);
}

/* What time does once the player has chosen, said on the card; space changes
 * it. */
static const char *death_time_words(const App *a)
{
    return a->paused ? T(TIME_WAITS_FOR_YOU) : T(THEN_TIME_GOES_ON);
}

static void draw_watch(App *a)
{
    const Layout *l = &a->layout;
    bool page = a->page.open && !(a->fall_watching && story_is_death(a));
    if (a->page.open) {
        life_page_update(&a->page, screen_world(a));
    }
    StoryWatchDraw watch = {.kind = watch_kind(a), .parent = watch_parent(a)};
    if (watch.kind == STORY_WATCH_NONE) {
        a->death_card_up = false;
        if (page) {
            draw_page(a, 0);
        }
        return;
    }
    int available = l->view_h - 8;
    if (available < 48) {
        available = l->view_h;
    }
    if (watch.kind != STORY_WATCH_LINK) {
        int first = 0;
        bool list = watch.kind == STORY_WATCH_LIST;
        watch.children = children_read(a, watch.parent.id,
                                       list ? story_watch_rows(available) : 1,
                                       list ? &a->child_page : &first);
        if (list) {
            watch.page = a->child_page;
            if (a->child_focus >= watch.children.count) {
                a->child_focus = 0;
            }
            watch.focus = a->child_focus;
        }
    }
    char status[160];
    int count = watch.children.living_count;
    if (count > 0) {
        lang_write(status, sizeof(status), N_LIVING_CHILD, count);
    } else {
        utf8_copy(status, sizeof(status), T(NO_LIVING_CHILDREN));
    }
    if (manual_death(a)) {
        size_t used = strlen(status);
        snprintf(status + used, sizeof(status) - used, "  |  %s", death_time_words(a));
    }
    if (watch.kind == STORY_WATCH_DEATH) {
        watch.family = a->family_cache;
        if (watch_killer_slot(screen_world(a), a->death_killer) >= 0) {
            watch.killer = a->death_killer;
        }
    }
    if (watch.kind == STORY_WATCH_CHILDREN && a->page.known) {
        watch.stars = true;
        watch.star_animal = watch_favourites_contains(
            &a->favourites, (WatchFavouriteKey){WATCH_ANIMAL, a->page.id});
        watch.star_family = watch_favourites_contains(
            &a->favourites, (WatchFavouriteKey){WATCH_FAMILY, a->page.lineage});
    }
    watch.status = status;
    watch.heading = a->death_caption;
    int height = story_watch_height(&watch, available);
    bool in_story = page && (watch.kind == STORY_WATCH_CHILDREN || story_is_death(a));
    if (page && watch.kind != STORY_WATCH_LIST) {
        draw_page(a, in_story ? height : 0);
    }
    if (watch.kind == STORY_WATCH_DEATH && !in_story) {
        draw_death_card(a, &watch);
        watch.heading = watch.status = NULL;
        a->shown_watch = watch;
        return;
    }
    a->death_card_up = false;
    int width = l->view_w - 8;
    if (width > STORY_WATCH_WIDTH) {
        width = STORY_WATCH_WIDTH;
    }
    int x = l->view_x + (in_story ? FONT_W : 4);
    int y = l->view_y + (available == l->view_h ? 0 : 4);
    if (in_story && watch.kind != STORY_WATCH_LIST) {
        y = l->view_y + l->view_h - height - (available == l->view_h ? 0 : FONT_H / 2);
    }
    story_watch_draw(&a->ui, &a->canvas, screen_world(a), x, y, width, height, &watch);
    /* The hit table becomes visible at ui_end. Its identities are values
     * from the same draw and remain fixed until the next picture. */
    watch.heading = watch.status = NULL;
    a->shown_watch = watch;
}

/* The open Sandbox menu, a skip's progress or its summary, in a box at the
 * top left of the world. */
static void draw_sandbox(App *a)
{
    const Layout *lay = &a->layout;
    if (menu_is_drawn(&a->sandbox)) {
        /* The four tool menus as buttons; the skip under way and its summary
         * stay lines of text, below. */
        menu_draw(&a->ui, &a->canvas, lay->view_x, lay->view_y, lay->view_w,
                  lay->view_h, &a->sandbox, screen_world(a), PLATFORM_IS_PAGE);
        return;
    }
    static char lines[SKIP_LINES][SKIP_COLS]; /* static: off the small web stack */
    int n = sandbox_menu_lines(&a->sandbox, screen_world(a), platform_now_ms(), lines,
                               SKIP_LINES);
    if (n == 0) {
        return;
    }
    const Layout *l = &a->layout;
    int cols = 0;
    for (int r = 0; r < n; r++) {
        int len = utf8_count(lines[r]);
        cols = len > cols ? len : cols;
    }
    /* A margin of a character each side, and room for the x on the right. */
    int w = (cols + 2 + CLOSE_COLUMNS) * FONT_W, h = (n + 1) * FONT_H;
    if (w > l->view_w) {
        w = l->view_w;
    }
    int x = l->view_x + FONT_W, y = l->view_y + FONT_H / 2;
    page_box(a, x, y, w, h);
    cells_canvas_set(&a->canvas, x + FONT_W, y + FONT_H / 2);
    for (int r = 0; r < n; r++) {
        utf8_cut(lines[r], w / FONT_W - 1);
        render_utf8(0, r, lines[r]); /* utf8: the skip summary's chart */
    }
    /* Escape stops a skip under way and closes its summary: the x is Escape. */
    ui_close_button_key(&a->ui, &a->canvas, x, y, w, KEY_ESCAPE,
                        sandbox_skipping(&a->sandbox) ? T(STOP_THE_SKIP_ESC)
                                                      : T(CLOSE_ESC));
}

/* Too small for anything else: a minimised window lands here too. */
static void draw_too_small(App *a)
{
    canvas_fill(&a->canvas, canvas_rgb(0, 0, 0));
    cells_canvas_set(&a->canvas, 0, 0);
    render_too_small(a->canvas.w / FONT_W, a->canvas.h / FONT_H, SCENE_MIN_COLS,
                     SCENE_MIN_ROWS);
}

/* Back to the speed the player had before a time-lapse, if one runs. */
static void end_lapse(App *a)
{
    if (a->lapse_from >= 0) {
        a->speed = a->lapse_from;
        a->lapse_from = -1;
    }
}

/* The followed creature's newest event, told on the title line as it happens,
 * and with a word when the camera foresaw it. Not in --frames runs, whose
 * title lines tests read. */
static void tell_events(App *a, const Creature *c)
{
    if (c == NULL || a->opt->frames > 0) {
        return;
    }
    if (c->id != a->told_id) {
        /* Someone newly followed: what happened before is on the card. */
        a->told_id = c->id;
        a->told_events = c->events_noted;
        return;
    }
    if (c->events_noted == a->told_events) {
        return;
    }
    a->told_events = c->events_noted;
    const LifeEvent *e = &c->events[(c->events_noted - 1) % CREATURE_EVENTS];
    char name[16], line[200];
    name_from_id(c->id, name, sizeof(name));
    if (!chronicle_caption(e, name, line, sizeof(line))) {
        return;
    }
    /* The camera's promise kept: a kill it picked this life for. */
    int why = a->look_last[0];
    bool foreseen = a->selection.origin == WATCH_FOLLOW_AUTOMATIC &&
                    ((e->kind == LIFE_KILL &&
                      (why == LOOK_FIRST_KILL || why == LOOK_MORE_KILLS ||
                       why == LOOK_DIVE || why == LOOK_SEA_HUNT)) ||
                     (e->kind == LIFE_KILL_HUNTER && why == LOOK_HUNTER_KILL) ||
                     (e->kind == LIFE_CHILD && why == LOOK_YOUNG) ||
                     (e->kind == LIFE_GIANT && why == LOOK_GIANT) ||
                     (e->kind == LIFE_WOUNDED && why == LOOK_WOUND) ||
                     (e->kind == LIFE_SCATTERED && why == LOOK_SCATTER) ||
                     (e->kind == LIFE_KIN_LOST && why == LOOK_KIN_LOST));
    if (foreseen) {
        char whole[sizeof(a->notice)];
        lang_write(whole, sizeof(whole), X_AS_THE_CAMERA_FORESAW, line);
        say(a, whole, 2 * NOTICE_FRAMES);
        return;
    }
    say(a, line, 2 * NOTICE_FRAMES);
}

/* Time passes faster while the camera's subject sleeps, and back to the
 * player's speed when it wakes, dies or is let go. Documentary only, and only
 * from a slower speed: a player who runs faster already has what they want. */
static void time_lapse(App *a, const Creature *c)
{
    bool asleep = c != NULL && c->current.kind == ACT_SLEEP;
    if (a->lapse_from >= 0) {
        if (!asleep || !a->look_on || a->paused) {
            end_lapse(a);
        }
        return;
    }
    if (asleep && a->look_on && !a->paused && a->opt->frames == 0 &&
        a->speed < DOC_LAPSE_SPEED) {
        a->lapse_from = a->speed;
        a->speed = DOC_LAPSE_SPEED;
        char name[16], line[200];
        name_from_id(c->id, name, sizeof(name));
        if (c->hibernating) {
            lang_write(line, sizeof(line), X_SLEEPS_OUT_THE_WINTER_TIME_PASSES, name);
        } else {
            lang_write(line, sizeof(line), X_SLEEPS_TIME_PASSES, name);
        }
        say(a, line, NOTICE_FRAMES);
    }
}

/* In a fight the camera comes in close, the player idle and the view at
 * Normal or Far on the surface; some seconds after, it goes back out. A zoom
 * by the player keeps theirs (zoom_or_dive). */
static void fight_zoom(App *a, const Creature *c, int slot)
{
    int goal = c != NULL ? intents_goal(&screen_world(a)->intents, slot, c->id, screen_world(a)->tick)
                         : -1;
    bool fighting = goal == GOAL_FIGHT || goal == GOAL_HIT;
    if (a->zoom_auto_from >= 0) {
        a->calm_frames = fighting ? 0 : a->calm_frames + 1;
        if (c == NULL || a->calm_frames >= DOC_ZOOM_BACK_FRAMES) {
            a->camera.zoom = a->zoom_auto_from;
            a->zoom_auto_from = -1;
        }
        return;
    }
    if (fighting && a->look_on && a->idle_frames >= LOOK_IDLE_FRAMES &&
        a->camera.level == LEVEL_SURFACE &&
        (a->camera.zoom == CAMERA_NORMAL || a->camera.zoom == CAMERA_FAR)) {
        a->zoom_auto_from = a->camera.zoom;
        a->camera.zoom = CAMERA_CLOSE;
        a->calm_frames = 0;
    }
}

/* Ticks the camera's own pick spends idling awake (resting, looking round,
 * wandering) since anything else: past DOC_DULL_TICKS the camera may leave it
 * (look_may_pick). Sleep neither adds nor clears: it is time-lapsed. */
static void count_dull(App *a, const Creature *c, int slot)
{
    uint64_t now = screen_world(a)->tick;
    uint64_t passed = now > a->dull_tick ? now - a->dull_tick : 0;
    a->dull_tick = now;
    if (c == NULL || a->selection.origin != WATCH_FOLLOW_AUTOMATIC) {
        a->dull_ticks = 0;
        return;
    }
    int goal = intents_goal(&screen_world(a)->intents, slot, c->id, now);
    if (goal == GOAL_REST || goal == GOAL_LOOK || goal == GOAL_WANDER) {
        a->dull_ticks += (uint32_t)passed;
    } else if (goal != GOAL_SLEEP) {
        a->dull_ticks = 0;
    }
}

/* Documentary's work on the followed life, once a frame after the ticks. */
static void update_documentary(App *a)
{
    const Creature *c = NULL;
    int slot = -1;
    if (a->inspect.following) {
        slot = life_find_slot(screen_world(a), a->inspect.id);
        c = slot >= 0 ? &screen_world(a)->pool.items[slot] : NULL;
    }
    tell_events(a, c);
    time_lapse(a, c);
    if (a->establish_from >= 0) {
        /* The establishing shot first; then back in, and a fight may zoom. */
        if (--a->establish_frames <= 0 || c == NULL) {
            a->camera.zoom = a->establish_from;
            a->establish_from = -1;
        }
    } else {
        fight_zoom(a, c, slot);
    }
    count_dull(a, c, slot);
}

/* Called after scene_update so a newly missing flyer still has its fall. */
/* A subject a skip lost, once the skip and its summary are over: the death
 * card or link, as for a death seen (B's recovery), offered once. */
static void skip_recovery(App *a)
{
    if (!a->skip_lost.animal.present || a->sandbox.menu != SANDBOX_MENU_NONE ||
        sandbox_skipping(&a->sandbox)) {
        return;
    }
    /* Someone followed since (the camera's next pick, or the player's own
     * choice), or a death already waiting: that is the story now. */
    if (a->inspect.following || a->death.subject.animal.present) {
        a->skip_lost = (WatchSelection){0};
        return;
    }
    a->kept_story = (LifePage){0}; /* the skip's years were not kept */
    note_death(a, a->skip_lost, NULL);
    a->skip_lost = (WatchSelection){0};
    if (manual_death(a)) {
        a->ticks_due = 0;
        a->look_now = false;
    }
}

static const Creature *update_following(App *a, float fraction)
{
    const Sim *s = screen_world(a);
    skip_recovery(a);
    if (a->fall_watching) {
        float x, y;
        bool down = false;
        bool shows = scene_fall_of(&a->scene, s, a->fall_watch, &x, &y, NULL, &down);
        if (shows) {
            camera_centre_on(&a->camera, x + 0.5f, y + 0.5f);
        }
        /* A chosen animal's card comes when the body is down, and shows it
         * lying there; without a card the camera stays until it has faded. */
        if (!shows || (down && manual_death(a))) {
            end_fall_watch(a);
        }
    }
    bool was_following = a->inspect.following;
    const Creature *followed = scene_follow(&a->scene, &a->camera, &a->inspect, s,
                                             fraction);
    if (followed != NULL) {
        a->selection.last_lineage = followed->lineage;
        if (a->kept_story.id != followed->id || !a->kept_story.known ||
            a->kept_tick != s->tick) {
            life_page_keep(&a->kept_story, s, followed->id);
            a->kept_tick = s->tick;
        }
    } else if (was_following) {
        WatchSelection subject = a->selection;
        uint32_t id = a->inspect.id;
        int waiting = a->jump_wait; /* dying is not letting go */
        release_follow(a);
        a->jump_wait = waiting;
        /* The skip's own summary has priority: the lost subject is kept,
         * and offered once the summary closes (skip_recovery). */
        if (a->sandbox.menu == SANDBOX_MENU_SUMMARY || sandbox_skipping(&a->sandbox)) {
            if (subject.origin != WATCH_FOLLOW_NONE) {
                a->skip_lost = subject;
            }
            /* The camera may pick anew after a pick of its own, not over a
             * subject the player chose. */
            a->look_now = subject.origin != WATCH_FOLLOW_PLAYER;
            return NULL;
        }
        if (subject.origin != WATCH_FOLLOW_NONE) {
            note_death(a, subject, NULL);
        }
        end_lapse(a);
        float x, y;
        int level;
        a->fall_watch = id;
        a->fall_watching = scene_fall_of(&a->scene, s, id, &x, &y, &level, NULL);
        if (a->fall_watching) {
            /* A flyer crashes onto the surface. Its final frames are drawn
             * there, even if the living creature was followed in the sky. */
            a->camera.level = level;
            a->levels.fading = false;
            camera_centre_on(&a->camera, x + 0.5f, y + 0.5f);
        } else if (manual_death(a)) {
            a->ticks_due = 0;
        }
        a->look_now = !a->fall_watching && !manual_death(a);
    }
    return followed;
}

/* Takes a look for new notices and puts the newest in the title line. While
 * the ancestors evolve, the list stays empty: its first look after them takes
 * the world as it is then as known, so their years are not news. */
/* Among the fresh newest notices, the one about the body that set the record:
 * its size is the record, exactly, since both were worked out by
 * creature_size from the same creature on the same tick. Its place back from
 * the newest goes into *back. False when none is (it died at once). */
static bool giant_notice(const App *a, uint32_t fresh, uint32_t *back)
{
    for (uint32_t b = 0; b < fresh; b++) {
        const Notice *x = notices_get(&a->notices, b);
        int slot = x != NULL && x->creature != NOTICE_NOBODY
                       ? life_find_slot(screen_world(a), x->creature) : -1;
        /* Floats compared with == on purpose: the same sum, not a nearby one. */
        if (slot >= 0 &&
            creature_size(&screen_world(a)->pool.items[slot], &screen_world(a)->set) ==
                a->notices.record_size) {
            *back = b;
            return true;
        }
    }
    return false;
}

static void update_notices(App *a)
{
    a->giant_told = false;
    a->kind_told = false;
    if (a->prelude.active) {
        notices_reset(&a->notices);
        return;
    }
    uint32_t before = a->notices.total;
    float record_before = a->notices.record_size;
    /* Its starred animals' revenge is always told (notices.h). */
    a->notices.starred_count = 0;
    for (int i = 0; i < a->favourites.count; i++) {
        const WatchFavouriteKey *key = &a->favourites.entries[i].key;
        if (key->kind == WATCH_ANIMAL && a->notices.starred_count < NOTICE_STARRED) {
            a->notices.starred[a->notices.starred_count++] = key->id;
        }
    }
    notices_check(&a->notices, screen_world(a));
    uint32_t fresh = a->notices.total - before;
    if (fresh == 0) {
        return;
    }
    /* The largest body told of moves only with "the first giant" and "the
     * largest yet" notices, so a move plus a notice is a giant announced.
     * Floats compared with != on purpose: any change at all counts. */
    a->giant_told = false;
    for (uint32_t b = 0; b < fresh && b < NOTICES_KEPT; b++) {
        if (notices_get(&a->notices, b)->what == NOTICE_KIND) {
            a->kind_told = true;
            a->kind_back = b;
        }
    }
    if (a->notices.record_size != record_before) {
        a->giant_told = giant_notice(a, fresh, &a->giant_back);
    }
    char line[NOTICE_TEXT + 80];
    const Notice *x = notices_newest(&a->notices);
    if (fresh > 1) {
        lang_write(line, sizeof(line), X_AND_N_MORE_E_LISTS, notice_text(x),
                   (unsigned)(fresh - 1));
    } else {
        /* The first notice of the run also tells where the others will be. */
        bool first = (a->hints & HINT_NOTICES) == 0;
        bool someone = x->creature != NOTICE_NOBODY;
        static const int HINTS[2][2] = {
            {T_X_E_LISTS, T_X_E_LISTS_EVERY_NOTICE},
            {T_X_J_FOLLOWS, T_X_J_FOLLOWS_E_LISTS_EVERY_NOTICE},
        };
        lang_write_any(line, sizeof(line), HINTS[someone][first], notice_text(x));
    }
    a->hints |= HINT_NOTICES;
    say(a, line, RARE_NOTICE_FRAMES);
    a->redraw = true;
}

/* What this frame's ticks and the player's choices earned (achieve.h). counts
 * is false when they were the ancestors' or a skip's. After update_notices,
 * which it reads. */
static void update_achievements(App *a, bool counts)
{
    AchieveView v = {
        .counts = counts,
        .following = a->inspect.following && a->selection.origin == WATCH_FOLLOW_PLAYER,
        .followed = a->inspect.id,
        .story_open = a->page.open,
        .story = a->page.id,
        .mourning = manual_death(a),
        .mourned = a->death.subject.animal.id,
    };
    earn(a, achieve_look(&a->achieve, screen_world(a), &a->notices, &v));
    if (a->compare_open && a->branches.split) {
        earn(a, achieve_compared(screen_world(a), &a->branches.other));
    }
}

/* Whether the look-ahead camera has work this frame. Not while the world is
 * split (it would be a third world), nor while the ancestors evolve or a skip
 * runs: those move the world too fast to follow, and the copy is made again
 * afterwards, which is quicker than running it after them. */
static bool look_wanted(const App *a)
{
    /* j may ask for it with the camera off, and even in a split world: only
     * until it has picked there, since that is a third world. */
    bool asked = a->jump_wait > 0 ||
                 ((a->look_on || a->jump_keep > 0) && !a->branches.split);
    return asked && !a->prelude.active &&
           !sandbox_skipping(&a->sandbox) && !sim_is_over(screen_world(a));
}

/* Nothing on screen the player is reading that a new pick would change, and
 * the player idle (or the followed creature just died). While following, only
 * the camera's own pick may be left, once it has been quiet for a while (the
 * livelier hunting design, section 9): one the player chose stays. */
static bool look_may_pick(const App *a, const Lookahead *look)
{
    bool idle = !a->paused && !a->asking && !manual_death(a) && !a->page.open &&
                !a->notices_open && !a->fall_watching &&
                a->sandbox.menu == SANDBOX_MENU_NONE &&
                (a->look_now || a->idle_frames >= LOOK_IDLE_FRAMES);
    if (!idle) {
        return false;
    }
    if (!a->inspect.following) {
        return true;
    }
    if (a->selection.origin != WATCH_FOLLOW_AUTOMATIC ||
        inspect_creature(&a->inspect, screen_world(a)) == NULL) {
        return false;
    }
    /* Idling awake for long, the camera's pick is left whatever its season
     * holds: what is coming may be far off (the meaningful lives plan, A5). */
    if (a->dull_ticks >= DOC_DULL_TICKS) {
        return true;
    }
    return lookahead_repick_due(look, screen_world(a), a->look_id, a->look_picked_at);
}

/* Keeps the copy a season ahead and, when the camera may, follows the best
 * coming life. The copy only reads a->sim, so the world shown is the same with
 * the camera on or off. */
/* Declared ahead of its definition, below update_look, which calls it: C
 * reads a file top to bottom and needs a function's type before its first
 * call. */
static void pick_from(App *a, const Lookahead *look);
static void jump_pick(App *a, const Lookahead *look);

/* j stops waiting, and its line goes with it if it is still there. */
static void jump_stop(App *a, const char *why)
{
    a->jump_wait = 0;
    if (why != NULL) {
        say(a, why, 2 * NOTICE_FRAMES);
        a->redraw = true;
    } else if (strcmp(a->notice, T(LOOKING_A_SEASON_AHEAD_FOR_WHO_TO)) == 0) {
        a->notice[0] = '\0';
        a->notice_frames = 0;
        a->redraw = true;
    }
}

/* Once a frame, before the copy: j's waiting and the copy's keeping count
 * down, and a j still waiting is dropped when the player has opened something
 * since, or when a death card has come or gone, which has its own choices. */
static void jump_count(App *a)
{
    if (a->jump_keep > 0) {
        a->jump_keep--;
    }
    if (a->jump_wait == 0) {
        jump_stop(a, NULL); /* let go of since: the line goes too */
        return;
    }
    if (a->asking || a->page.open || a->notices_open || a->prelude.active ||
        a->sandbox.menu != SANDBOX_MENU_NONE || sandbox_skipping(&a->sandbox) ||
        sim_is_over(screen_world(a)) || manual_death(a) != a->jump_card) {
        jump_stop(a, NULL);
    } else if (--a->jump_wait == 0) {
        jump_stop(a, T(COULD_NOT_LOOK_AHEAD_IN_TIME_GO));
    }
}

/* What lookthread_sync reads: the snapshot, unless it is to make a new copy,
 * which needs the world itself (sim_copy), taken back for it. */
static const Sim *look_source(App *a)
{
    if (!lookthread_wants_copy(&a->look, screen_world(a))) {
        return screen_world(a);
    }
    claim_world(a);
    return &a->sim;
}

static void update_look(App *a)
{
    jump_count(a);
    if (manual_death(a) && a->jump_wait == 0) {
        return;
    }
    if (!look_wanted(a)) {
        /* Its memory back: a whole second world is not small. */
        lookthread_drop(&a->look);
        a->look_now = false;
        return;
    }
    char err[160];
    if (a->opt->frames > 0) {
        /* Tests and screenshots: to the end, so each run is the same. No
         * worker was started for these runs, so the copy is this thread's. */
        lookahead_sync_all(&a->look.look, &a->sim);
    } else if (!lookthread_sync(&a->look, look_source(a), platform_now_ms,
                                APP_PRELUDE_FRAME_MS / 2, err, sizeof(err))) {
        if (a->jump_wait > 0) {
            jump_stop(a, T(NO_MEMORY_TO_LOOK_AHEAD_FOR_WHO));
        }
        a->jump_keep = 0;
        if (a->look_on) {
            a->look_on = false;
            say(a, T(CAMERA_OFF_NO_MEMORY_FOR_ITS_COPY), NOTICE_FRAMES);
        }
        return;
    }
    /* The copy to read, unless the worker is stepping it: then the pick
     * waits for a later frame. The copy cannot be ready meanwhile anyway when
     * the worker is stepping towards a new target. */
    const Lookahead *look = lookthread_borrow(&a->look);
    if (look == NULL) {
        return;
    }
    if (a->jump_wait > 0) {
        jump_pick(a, look);
    } else if (a->look_on) {
        pick_from(a, look);
    }
    lookthread_return(&a->look);
}

/* The slot of the life with the best coming season but for the n_skip in skip,
 * by the camera's rules: its LookReason in *reason, its line in why. -1 when
 * the copy is not ready or nobody is left. */
static int look_best(const App *a, const Lookahead *look, const uint32_t *skip,
                     int n_skip, int *reason, char why[LOOKAHEAD_WHY])
{
    /* The kinds of the last two picks, one bit each: the camera turns to
     * another kind of story when one has something coming. */
    unsigned tired = (1u << lookahead_kind(a->look_last[0])) |
                     (1u << lookahead_kind(a->look_last[1]));
    int n_families = a->look_families_n < DOC_FAMILIES ? (int)a->look_families_n
                                                         : DOC_FAMILIES;
    uint32_t id = lookahead_pick_other(look, screen_world(a), tired, a->look_sea_sky_last,
                                       a->look_families, n_families, skip, n_skip,
                                       reason, why, LOOKAHEAD_WHY);
    return id == LOOKAHEAD_NOBODY ? -1 : life_find_slot(screen_world(a), id);
}

/* What the next pick, the camera's or j's, turns away from or comes back to:
 * the kind of story and the family of this one. */
static void look_remember(App *a, int picked, int reason)
{
    a->look_sea_sky_last = lookahead_sea_sky_last(a->look_sea_sky_last, reason);
    a->look_last[1] = a->look_last[0];
    a->look_last[0] = reason;
    uint32_t lineage = screen_world(a)->pool.items[picked].lineage;
    int n_families = a->look_families_n < DOC_FAMILIES ? (int)a->look_families_n
                                                         : DOC_FAMILIES;
    bool known = false;
    for (int k = 0; k < n_families; k++) {
        known = known || a->look_families[k] == lineage;
    }
    if (!known) {
        a->look_families[a->look_families_n % DOC_FAMILIES] = lineage;
        a->look_families_n++;
    }
}

/*
 * j's pick, once the copy is ready: the camera's, but never the one followed
 * now nor the last few j went to, and the player's own choice from then on (it
 * is followed like an animal clicked: the camera does not leave it, and its
 * death waits for the player).
 */
static void jump_pick(App *a, const Lookahead *look)
{
    if (!lookahead_ready(look, screen_world(a))) {
        return; /* a later frame picks */
    }
    if (a->inspect.following) {
        jump_pass(a, a->inspect.id);
    }
    char why[LOOKAHEAD_WHY];
    int reason;
    int n = a->jump_past_n < JUMP_PAST ? (int)a->jump_past_n : JUMP_PAST;
    int picked = look_best(a, look, a->jump_past, n, &reason, why);
    if (picked < 0) {
        /* So few are alive that all were seen lately: any but this one. */
        picked = look_best(a, look, &a->inspect.id, a->inspect.following ? 1 : 0,
                           &reason, why);
    }
    if (picked < 0) {
        jump_stop(a, T(NOBODY_ELSE_IS_ALIVE_TO_FOLLOW));
        return;
    }
    look_remember(a, picked, reason);
    player_select(a, picked, true);
    jump_pass(a, a->inspect.id);
    a->jump_keep = JUMP_KEEP_FRAMES;
    char line[LOOKAHEAD_WHY + 64];
    lang_write(line, sizeof(line), X_J_ANOTHER, why);
    say(a, line, 3 * NOTICE_FRAMES);
}

/* The camera's pick, from a copy the worker is not touching (update_look holds
 * the lock while this runs). */
static void pick_from(App *a, const Lookahead *look)
{
    if (!look_may_pick(a, look)) {
        return;
    }
    char why[LOOKAHEAD_WHY];
    int reason;
    int picked = look_best(a, look, NULL, 0, &reason, why);
    if (picked < 0) {
        return; /* not ready yet: look_now stays, and a later frame picks */
    }
    look_remember(a, picked, reason);
    a->look_now = false;
    a->look_id = screen_world(a)->pool.items[picked].id;
    a->look_picked_at = screen_world(a)->tick;
    a->dull_ticks = 0;
    /* The establishing shot: the new place from one zoom further out, the
     * player idle and on the surface, unless a fight's close-up is on. */
    if (a->opt->frames == 0 && a->zoom_auto_from < 0 && a->establish_from < 0 &&
        a->camera.level == LEVEL_SURFACE && a->camera.zoom <= CAMERA_NORMAL) {
        a->establish_from = a->camera.zoom;
        a->camera.zoom++;
        a->establish_frames = DOC_ESTABLISH_FRAMES;
    }
    /* Documentary cutting to its new pick: if it lives on another level, the
     * view fades there (levels.h). */
    a->levels.cut_next = true;
    /* A dive is seen where it ends, on the ground: the view goes to the
     * surface and waits there for the flyer to come down. */
    a->levels.cut_level = reason == LOOK_DIVE ? LEVEL_SURFACE : -1;
    select_follow(a, picked, WATCH_FOLLOW_AUTOMATIC);
    char line[LOOKAHEAD_WHY + 64];
    lang_write(line, sizeof(line), CAMERA_X_F_CAMERA_OFF, why);
    say(a, line, 3 * NOTICE_FRAMES);
}

/* The e list, newest first, numbered for the keys that follow. */
static void draw_notices(App *a)
{
    int x, y, w, h;
    int rows = notice_box(a, &x, &y, &w, &h);
    if (!a->notices_open || rows == 0) {
        return;
    }
    page_box(a, x, y, w, h);
    int cols = w / FONT_W - 1;
    cells_canvas_set(&a->canvas, x + FONT_W, y + FONT_H / 2);
    render_text(0, 0, T(NOTICES_NEWEST_FIRST_1_9_OR_A),
                cols - CLOSE_COLUMNS);
    for (int r = 0; r < rows; r++) {
        /* Each row a button pressing its number, the key that follows it.
         * Row r sits below the heading and the half row of margin. r is 0
         * to 8, so '1' + r is a digit character, and a character is an int. */
        char tip[UI_TIP_LEN];
        lang_write(tip, sizeof(tip), FOLLOW_WHO_IT_IS_ABOUT_N, r + 1);
        ui_add_hit_tip(&a->ui, x, y + FONT_H / 2 + (r + 1) * FONT_H, w, FONT_H,
                       '1' + r, tip);
        const Notice *n = notices_get(&a->notices, (uint32_t)r);
        char line[NOTICE_TEXT + 32];
        /* Counted as the title line counts, from year 0. */
        int year = years_whole(n->tick, screen_world(a)->set.ticks_per_year);
        lang_write(line, sizeof(line), NOTICE_ROW, r + 1, year, notice_text(n),
                 n->creature != NOTICE_NOBODY && life_find_slot(screen_world(a), n->creature) < 0
                     ? T(DEAD_AFTER_A_NOTICE) : "");
        render_text(0, r + 1, line, cols);
    }
    ui_close_button_key(&a->ui, &a->canvas, x, y, w, UI_KEY_CLOSE_NOTICES,
                        T(CLOSE_THE_NOTICES_E));
}

/* v: the two branches side by side, in a box at the bottom of the view, so
 * the skip summary at the top stays readable above it. */
static void draw_compare(App *a)
{
    if (!a->compare_open || !a->branches.split) {
        return;
    }
    /* static: about 4 KB, kept off the small web stack. */
    static char lines[COMPARE_LINES][COMPARE_COLS];
    char me = a->branches.shown == 0 ? 'A' : 'B';
    char them = a->branches.shown == 0 ? 'B' : 'A';
    int n = compare_lines(screen_world(a), me, &a->branches.other, them,
                          a->branches.split_at, lines, COMPARE_LINES);
    const Layout *l = &a->layout;
    int cols = 0;
    for (int r = 0; r < n; r++) {
        int len = utf8_count(lines[r]);
        cols = len > cols ? len : cols;
    }
    /* A last row for the keys; a margin each side and room for the x. */
    int w = (cols + 2 + CLOSE_COLUMNS) * FONT_W, h = (n + 2) * FONT_H;
    if (n == 0 || h > l->view_h || w > l->view_w - 2 * FONT_W) {
        return; /* too small to read */
    }
    int x = l->view_x + FONT_W, y = l->view_y + l->view_h - h - FONT_H / 2;
    page_box(a, x, y, w, h);
    cells_canvas_set(&a->canvas, x + FONT_W, y + FONT_H / 2);
    for (int r = 0; r < n; r++) {
        render_utf8(0, r, lines[r]); /* utf8: the charts' blocks */
    }
    render_text(0, n, T(TAB_SHOWS_THE_OTHER_BRANCH_V_OR), cols);
    ui_close_button_key(&a->ui, &a->canvas, x, y, w, UI_KEY_CLOSE_COMPARE,
                        T(CLOSE_THE_COMPARISON_V));
}

/* What the ? page lists for the window as it is now. */
static unsigned key_flags(const App *a)
{
    unsigned flags = 0;
    if (a->sandbox.on) {
        flags |= KEYHELP_SANDBOX;
    }
#ifdef VEREDAS_DEMO
    flags |= KEYHELP_DEMO;
#endif
    if (PLATFORM_IS_PAGE) {
        flags |= KEYHELP_PAGE;
    }
    if (sound_out_any()) {
        flags |= KEYHELP_SOUND;
    }
    return flags;
}

/* The ? page: every key, two columns side by side when the view is wide
 * enough, else one under the other as far as there is room. */
static void draw_keys(App *a)
{
    if (!a->keys_open) {
        return;
    }
    const Layout *l = &a->layout;
    int x = l->view_x + FONT_W, y = l->view_y + FONT_H / 2;
    int w = l->view_w - 2 * FONT_W, h = l->view_h - FONT_H;
    if (w < FONT_W * 20 || h < FONT_H * 4) {
        return; /* too small to read; the world shows instead */
    }
    page_box(a, x, y, w, h);
    int cols = w / FONT_W - 2;
    int rows = h / FONT_H - 1;
    /* A column's width with a gap of 4 after it. */
    bool side_by_side = cols >= 2 * (KEYHELP_WIDTH + 4);
    cells_canvas_set(&a->canvas, x + FONT_W, y + FONT_H / 2);
    render_text(0, 0, T(EVERY_KEY_OR_ESC_CLOSES_THIS), cols);
    int row = 2;
    for (int column = 0; column < 2; column++) {
        static char lines[KEYHELP_MAX_LINES][KEYHELP_LINE_BYTES]; /* off the small web stack */
        int n = keyhelp_column(key_flags(a), column, lines, KEYHELP_MAX_LINES);
        int left = side_by_side ? column * (KEYHELP_WIDTH + 4) : 0;
        int top = side_by_side ? 2 : row;
        for (int i = 0; i < n && top + i < rows; i++) {
            render_text(left, top + i, lines[i], cols - left);
        }
        row = top + n + 1; /* one empty row before the second column */
    }
    ui_close_button_key(&a->ui, &a->canvas, x, y, w, UI_KEY_CLOSE_KEYS,
                        T(CLOSE_THE_KEY_LIST));
}

/* A palette colour as a canvas pixel. */
static uint32_t colour_pixel(Colour k)
{
    return canvas_rgb(k.r, k.g, k.b);
}

/* A palette colour times keep / 256, for the spinner's fading dots. The
 * casts: each channel times at most 256, shifted back, stays under 256. */
static uint32_t colour_faded(Colour k, int keep)
{
    return canvas_rgb((uint8_t)((k.r * keep) >> 8), (uint8_t)((k.g * keep) >> 8),
                      (uint8_t)((k.b * keep) >> 8));
}

/* The eight dots of the loading ring, round a circle of radius 7 pixels from
 * the top, clockwise: whole numbers worked out once, so no sinf a frame. */
static const int SPINNER_DOTS[8][2] = {{0, -7}, {5, -5}, {7, 0},  {5, 5},
                                       {0, 7},  {-5, 5}, {-7, 0}, {-5, -5}};

/* A ring of dots round (cx, cy) with a bright one going round every 0.72 s
 * and a fading tail behind it: the sign, known from every loading screen,
 * that work is under way. ms is the wall clock. */
static void draw_spinner(Canvas *c, int cx, int cy, uint64_t ms)
{
    /* The cast: % 8 is 0..7. */
    int head = (int)((ms / 90u) % 8u);
    for (int i = 0; i < 8; i++) {
        /* How many steps behind the head this dot is: 0 is the head. + 8
         * before the %, which keeps a minus sign in C. */
        int behind = (head - i + 8) % 8;
        int keep = 256 - behind * 28;
        canvas_rect(c, cx + SPINNER_DOTS[i][0] - 1, cy + SPINNER_DOTS[i][1] - 1, 3, 3,
                    colour_faded(PALETTE_TEXT, keep));
    }
}

/*
 * The map while a world's first years run (the ancestors, or a code's
 * replay): not the world, which changes too fast to watch and cost a whole
 * frame to draw on top of the 28 ms of ticks, so a busy machine stuttered.
 * The name; a turning ring and "Growing a new world..." saying that work is
 * going on; a bar of how far it has got, the year under it; and a few
 * animals walking. A millisecond or two in all.
 */
static void draw_prelude(App *a)
{
    const Layout *l = &a->layout;
    int x = l->view_x, y = l->view_y, w = l->view_w, h = l->view_h;
    uint64_t ms = a->last_ms; /* the wall clock: the prelude runs paused or not */
    canvas_rect(&a->canvas, x, y, w, h, colour_pixel(PALETTE_TEXT_BACKGROUND));
    bool resume = !PLATFORM_IS_PAGE && !a->prelude.replay &&
                  !a->sandbox.before_start;
    int button_space = resume ? UI_BUTTON_H + FONT_H / 2 : 0;
    int strip_h = ground_strip_parade_height(w);
    /* Centre the progress, Continue button and parade as one block.
     * At short heights the button stays visible. */
    int block = 6 * FONT_H + strip_h + button_space;
    if (resume && block > h) {
        block -= strip_h;
    }
    bool compact = resume && block > h;
    if (compact) {
        block = FONT_H + button_space;
    }
    int top = y + (h - block) / 2;
    const char *title = "Veredas";
    text_draw(&a->canvas, x + (w - text_width(title)) / 2, top, title,
              colour_pixel(PALETTE_TEXT));
    if (compact) {
        bar_continue_draw(&a->ui, &a->canvas, x, top + FONT_H + 4, w,
                          a->save_available);
        return;
    }

    /* The working line. Its place is worked out with all three dots, so the
     * words stay still while the dots come and go. */
    const char *doing = a->prelude.replay ? T(REPLAYING_THE_WORLD_CODE)
                                          : T(GROWING_A_NEW_WORLD);
    if (a->sandbox.before_start) {
        /* Held by the setup screen: no ring and no bar, since nothing is
         * being worked on, and a line on what starts it. */
        const char *wait = T(WAITING_TO_START);
        const char *how = T(CHOOSE_HOW_BODIES_CHANGE_THEN_START_ENTER);
        text_draw(&a->canvas, x + (w - text_width(wait)) / 2, top + 2 * FONT_H,
                  wait, colour_pixel(PALETTE_TEXT));
        text_draw(&a->canvas, x + (w - text_width(how)) / 2, top + 4 * FONT_H, how,
                  colour_faded(PALETTE_TEXT, 170));
        ground_strip_parade(&a->scene.sprites, &a->canvas, ms, x, top + 6 * FONT_H, w,
                            y + h - (top + 6 * FONT_H));
        return;
    }
    char line[128];
    snprintf(line, sizeof(line), "%s...", doing);
    int spinner_w = 16 + 10; /* the ring and the gap after it */
    int line_x = x + (w - spinner_w - text_width(line)) / 2;
    int line_y = top + 2 * FONT_H;
    draw_spinner(&a->canvas, line_x + 8, line_y + FONT_H / 2, ms);
    int dots = (int)((ms / 400u) % 4u); /* 0 to 3, a step every 0.4 s */
    snprintf(line, sizeof(line), "%s%.*s", doing, dots, "...");
    text_draw(&a->canvas, line_x + spinner_w, line_y, line, colour_pixel(PALETTE_TEXT));

    /* The share of the run done, in 0..1. until is above the start tick
     * while the prelude is on, so there is no division by zero; a double,
     * since a tick count is a uint64_t. */
    WorldTop now = world_top(a);
    double done = a->prelude.until > 0
                      ? (double)now.tick / (double)a->prelude.until
                      : 0.0;
    done = done > 1.0 ? 1.0 : done;
    int bar_w = w / 3, bar_h = 6;
    int bar_x = x + (w - bar_w) / 2, bar_y = top + 3 * FONT_H + FONT_H / 2;
    canvas_rect(&a->canvas, bar_x, bar_y, bar_w, bar_h, colour_pixel(PALETTE_BLACK));
    canvas_rect(&a->canvas, bar_x, bar_y, (int)(done * (double)bar_w), bar_h,
                colour_pixel(PALETTE_TEXT));

    /* "evolving ancestors: year 3 of 8, any key to stop", dimmed. */
    char year[200];
    app_prelude_line(&a->prelude, now.tick, now.ticks_per_year, year, sizeof(year));
    text_draw(&a->canvas, x + (w - text_width(year)) / 2, top + 4 * FONT_H, year,
              colour_faded(PALETTE_TEXT, 170));

    int parade_y = top + 6 * FONT_H;
    if (resume) {
        bar_continue_draw(&a->ui, &a->canvas, x, parade_y - 4, w,
                          a->save_available);
        parade_y += button_space;
    }
    ground_strip_parade(&a->scene.sprites, &a->canvas, ms, x, parade_y, w,
                        y + h - parade_y);
}

/* The question's words, by AskFor. ends[0] is for one world, ends[1] for one
 * split in two. */
static const struct {
    int ends[2], go, go_tip, save; /* T_ values (lang.h) */
} ASK_WORDS[] = {
    [ASK_NEW_WORLD] = {{T_START_A_NEW_WORLD_THIS_ONE_ENDS,
                        T_START_A_NEW_WORLD_BOTH_BRANCHES_END},
                       T_START_ENTER, T_START_A_NEW_WORLD_ENTER,
                       T_SAVE_THEN_START_S},
    [ASK_QUIT] = {{T_QUIT_VEREDAS, T_QUIT_VEREDAS_BOTH_BRANCHES_END},
                  T_QUIT_ENTER, T_QUIT_ENTER, T_SAVE_THEN_QUIT_S},
    [ASK_CONTINUE] = {{T_OPEN_YOUR_LATEST_SAVE_THIS_WORLD_ENDS,
                       T_OPEN_YOUR_LATEST_SAVE_BOTH_BRANCHES_END},
                      T_OPEN_ENTER, T_OPEN_THE_LATEST_SAVE_ENTER,
                      T_SAVE_THIS_THEN_OPEN_S},
    [ASK_CODE] = {{T_OPEN_THE_COPIED_WORLD_CODE_THIS_WORLD,
                   T_OPEN_THE_COPIED_WORLD_CODE_BOTH_BRANCHES},
                  T_OPEN_ENTER, T_OPEN_THE_CODES_WORLD_ENTER,
                  T_SAVE_THIS_THEN_OPEN_S},
};

/* The question, over everything else, the bars too: only it can be answered. */
static void draw_ask(App *a)
{
    if (!a->asking) {
        return;
    }
    AskBox box = {.title = lang_text(ASK_WORDS[a->ask_for].ends[a->branches.split ? 1 : 0]),
                  .line = a->ask_line,
                  .go = lang_text(ASK_WORDS[a->ask_for].go),
                  .go_tip = lang_text(ASK_WORDS[a->ask_for].go_tip),
                  .save = lang_text(ASK_WORDS[a->ask_for].save),
                  .can_save = a->ask_can_save};
    ask_draw(&a->ui, &a->canvas, &box);
    a->ask_shown = true;
}

/* The volumes' box, over everything but the question. */
static void draw_sound(App *a)
{
    if (!a->sound_open) {
        return;
    }
    const Layout *l = &a->layout;
    const SoundSettings *s = &a->sound.settings;
    SoundPanelState st = {
        .volume = {[SOUND_ROW_MUSIC] = s->music, [SOUND_ROW_EFFECTS] = s->effects},
        .most = SOUND_VOLUME_MAX,
        .focus = a->sound_row,
        .row_muted = {[SOUND_ROW_MUSIC] = sound_part_silent(s, MIXER_MUSIC),
                      [SOUND_ROW_EFFECTS] = sound_part_silent(s, MIXER_EFFECTS)},
        .muted = sound_silent(s),
        .device = a->sound.open,
    };
    sound_panel_draw(&a->ui, &a->canvas, l->view_x, l->view_y, l->view_w, l->view_h, &st);
}

/* The language box, in the same place. */
static void draw_language(App *a)
{
    if (!a->language_open) {
        return;
    }
    const Layout *l = &a->layout;
    LanguagePanelState st = {.current = lang_current(), .focus = a->language_row};
    language_panel_draw(&a->ui, &a->canvas, l->view_x, l->view_y, l->view_w, l->view_h, &st);
}

static void draw_frame(App *a, float fraction)
{
    /* Every frame records its buttons afresh; ui_end makes them the ones a
     * click is tested against, so a click lands on what was last shown. */
    ui_begin(&a->ui);
    a->shown_watch = (StoryWatchDraw){0};
    a->shown_fav = (FavPanelDraw){0};
    a->ask_shown = false;
    /* Nobody is followed while the world is on the ancestors' thread: it is
     * given only then (prelude_frame). */
    const Creature *followed = world_away(a) ? NULL : update_following(a, fraction);
    /* The view goes to the followed animal's level (levels.h), now that the
     * camera is on it. */
    levels_follow(&a->levels, &a->camera, followed != NULL,
                  followed != NULL ? followed->id : 0,
                  followed != NULL ? levels_home(followed) : a->camera.level, a->last_ms);
    if (a->layout.too_small) {
        draw_too_small(a);
        draw_ask(a); /* or q would wait for an answer nobody can see */
        ui_end(&a->ui);
        return;
    }
    const Layout *l = &a->layout;
    /* Before the world has started, the setup screen stands over the
     * prelude's screen, not over a still map that would look stuck. */
    a->sandbox.before_start =
        a->prelude.active && a->sandbox.menu == SANDBOX_MENU_SETUP;
    if (a->prelude.active) {
        draw_prelude(a);
        draw_keys(a);
        draw_title(a, followed);
        draw_panel(a, followed);
        draw_bottom(a);
        if (a->sandbox.before_start) {
            draw_sandbox(a);
        }
        draw_sound(a);
        draw_language(a);
        ui_tip(&a->ui, &a->canvas, platform_now_ms());
        ui_end(&a->ui);
        return;
    }
    scene_draw_world(&a->scene, &a->canvas, &a->camera, screen_world(a), fraction,
                     a->last_ms, a->body_ms, l->view_x, l->view_y);
    /* Over the ground and the bodies, under the names and the cursor, so
     * those stay as clear in a snowstorm as without one. */
    weather_fx_draw(&a->canvas, l->view_x, l->view_y, l->view_w, l->view_h,
                    a->weather_fx_kind, a->weather_fx, a->weather_fx_ms);
    scene_draw_cursor(&a->scene, &a->canvas, &a->camera, screen_world(a), followed,
                      fraction, l->view_x, l->view_y);
    /* The life story page's creature is named too, followed or not (the
     * most notable life, say, while following nobody); while it lives. */
    const Creature *storied = NULL;
    if (a->page.open && !world_away(a)) {
        int story_slot = life_find_slot(screen_world(a), a->page.id);
        storied = story_slot >= 0 ? &screen_world(a)->pool.items[story_slot] : NULL;
    }
    scene_draw_names(&a->scene, &a->canvas, &a->camera, screen_world(a), followed,
                     storied, fraction, l->view_x, l->view_y);
    /* A camera's cut to another level: the map darkens, and lightens again. */
    int fade = levels_fade_keep(&a->levels, a->last_ms);
    if (fade < 256) {
        canvas_darken_clip(&a->canvas, fade,
                           (CanvasClip){l->view_x, l->view_y, l->view_w, l->view_h});
    }
    if (sim_is_over(screen_world(a))) {
        scene_draw_game_over(&a->canvas, screen_world(a),
                             PLATFORM_IS_PAGE ? T(N_NEW_WORLD)
                                              : T(N_NEW_WORLD_Q_QUIT),
                             l->view_x, l->view_y, l->view_w, l->view_h);
    }
    draw_watch(a);
    draw_sandbox(a);
    draw_notices(a);
    draw_compare(a);
    draw_favourites(a);
    draw_keys(a);
    /* After the world: a body near the edge may have been drawn over these. */
    draw_title(a, followed);
    draw_panel(a, followed);
    draw_bottom(a);
    draw_sound(a);
    draw_language(a);
    draw_ask(a);
    ui_tip(&a->ui, &a->canvas, platform_now_ms());
    ui_end(&a->ui);
}

/* The weather's fade and clock, by the wall-clock time since the last frame. */
static void advance_weather_fx(App *a, uint64_t elapsed)
{
    WorldTop w = world_top(a);
    bool active = weather_active(&w.weather, w.tick);
    if (active) {
        a->weather_fx_kind = w.weather.kind;
    }
    float was = a->weather_fx;
    weather_fx_fade(&a->weather_fx, active, elapsed);
    bool still = time_held(a) || w.over;
    a->weather_fx_ms += still ? elapsed / 2 : elapsed;
    /* A paused window draws only when something changed: a fade under way
     * is a change, so it is seen to its end. Floats compared with != on
     * purpose: any step at all, however small, is a reason to draw. */
    if (a->weather_fx != was) {
        a->redraw = true;
    }
}

/* The share of the view's middle and sides that is water, looked for in
 * WATER_COLS by WATER_ROWS places. */
static float water_in_view(const App *a)
{
    int wet = 0;
    for (int row = 0; row < WATER_ROWS; row++) {
        for (int col = 0; col < WATER_COLS; col++) {
            int sx = (2 * col + 1) * a->camera.view_w / (2 * WATER_COLS);
            int sy = (2 * row + 1) * a->camera.view_h / (2 * WATER_ROWS);
            wet += water_under(a, sx, sy); /* a bool counts as 0 or 1 */
        }
    }
    return (float)wet / (float)(WATER_COLS * WATER_ROWS);
}

/* Tells the sound what this frame shows. It only reads: the screen's snapshot
 * of the world, never the world itself, so with sound or without a world goes
 * the same way. */
static void sound_frame(App *a)
{
    if (!a->sound.open) {
        return;
    }
    SoundFacts f = {.now_ms = a->last_ms, .clicks = a->button_clicks};
    f.world = !a->prelude.active && !world_away(a) && !sandbox_skipping(&a->sandbox) &&
              !world_top(a).over;
    if (f.world) {
        const Sim *s = screen_world(a);
        if (a->last_ms - a->water_ms >= WATER_LOOK_MS) {
            a->water_ms = a->last_ms;
            a->water_share = water_in_view(a);
        }
        f.still = time_held(a);
        f.zoom = a->camera.zoom;
        f.level = a->camera.level;
        f.speed = APP_SPEEDS[a->speed];
        f.light = years_light(s->tick, s->set.ticks_per_day);
        f.season = years_season_of(s->tick, s->set.ticks_per_year);
        f.ticks_per_year = s->set.ticks_per_year;
        f.ticks_per_day = s->set.ticks_per_day;
        f.weather = a->weather_fx_kind;
        f.weather_strength = a->weather_fx;
        f.water = a->water_share;
        f.notices = a->notices.total;
        f.loss = a->death_card_up;
    }
    for (int k = 0; k < VFX_KINDS; k++) {
        f.effects[k] = a->scene.vfx.plays[k];
    }
    sound_out_frame(&a->sound, &f);
}

static void advance_clocks(App *a)
{
    /* --frames: a fixed thirtieth of a second a frame instead of the real
     * clock, which depends on how fast this computer draws. The ticks were
     * already counted by frames; now the bodies' poses, the water and the
     * weather are too, so the same run draws the same picture every time. */
    uint64_t now = a->opt->frames > 0 ? a->last_ms + FIXED_FRAME_MS
                                      : platform_now_ms();
    if (a->fall_watching || (!time_held(a) && !world_top(a).over)) {
        a->body_ms += now - a->last_ms;
    }
    advance_weather_fx(a, now - a->last_ms);
    a->last_ms = now;
    if (a->notice_frames > 0 && --a->notice_frames == 0) {
        a->notice[0] = '\0';
        a->redraw = true;
    }
}

/*
 * Whether this frame looks different from the last. Bodies stop moving while
 * paused and only the water, grass and trees go on, and they step only every
 * fifth of a second while paused, so a paused window draws five times a second
 * instead of thirty. Events are still read every frame.
 */
static bool frame_needs_drawing(App *a)
{
    /* A dead world is as still as a paused one, so it costs as little. */
    bool still = !a->fall_watching && (time_held(a) || world_top(a).over);
    /* Running, every frame is drawn anyway; the step only matters when still.
     * Switching between the two clocks can cost one extra frame, no more. */
    int ambient = still ? scene_paused_frame(a->last_ms)
                        : scene_ambient_frame(a->last_ms);
    /* A fade runs on the water's clock: seen to its end even while paused. */
    bool needed = !still || a->redraw || ambient != a->last_ambient || a->levels.fading ||
                  death_card_entering(a);
    if (needed) {
        a->last_ambient = ambient;
        a->redraw = false;
    }
    return needed;
}

/* The moments of the body (step 2), which name no species: the UNTIL_ value
 * of `name` in *until, or false. */
static bool body_moment(const char *name, int *until)
{
    static const struct {
        const char *name;
        int until;
    } MOMENTS[] = {{"hungry", UNTIL_HUNGRY}, {"hurt", UNTIL_HURT}, {"old", UNTIL_OLD},
                   {"young", UNTIL_YOUNG},   {"sleep", UNTIL_SLEEP}, {"wake", UNTIL_WAKE},
                   {"alert", UNTIL_ALERT},   {"mate", UNTIL_MATE},
                   {"walker", UNTIL_WALKER}, {"goal", UNTIL_GOAL},
                   {"route", UNTIL_ROUTE},   {"lonely", UNTIL_LONELY}};
    for (size_t k = 0; k < sizeof MOMENTS / sizeof MOMENTS[0]; k++) {
        if (strcmp(name, MOMENTS[k].name) == 0) {
            *until = MOMENTS[k].until;
            return true;
        }
    }
    return false;
}

/* The --until moment with this name; false when there is none. A fight or a
 * fall may name a species after a colon, "fight:wolf", put in *species (-1
 * when none is named): for pictures of one species' fight clips. */
static bool until_from_name(const char *text, int *until, int *species)
{
    char name[16];
    const char *colon = strchr(text, ':');
    size_t len = colon != NULL ? (size_t)(colon - text) : strlen(text);
    if (len >= sizeof name) {
        return false;
    }
    memcpy(name, text, len);
    name[len] = '\0';
    *species = -1;
    if (colon != NULL) {
        for (int i = 0; i < SPECIES_COUNT; i++) {
            if (strcmp(colon + 1, SPECIES[i].name) == 0) {
                *species = i;
            }
        }
        int body;
        if (*species < 0 || strcmp(name, "pounce") == 0 || strcmp(name, "giant") == 0 ||
            body_moment(name, &body)) {
            return false;
        }
    }
    if (strcmp(name, "pounce") == 0) {
        *until = UNTIL_POUNCE;
    } else if (strcmp(name, "giant") == 0) {
        *until = UNTIL_GIANT;
    } else if (strcmp(name, "fight") == 0) {
        *until = UNTIL_FIGHT;
    } else if (strcmp(name, "seafight") == 0) {
        *until = UNTIL_SEA_FIGHT;
    } else if (strcmp(name, "skyfight") == 0) {
        *until = UNTIL_SKY_FIGHT;
    } else if (strcmp(name, "fall") == 0) {
        *until = UNTIL_FALL;
    } else if (strcmp(name, "stance") == 0) {
        *until = UNTIL_STANCE;
    } else if (strcmp(name, "airhurt") == 0) {
        *until = UNTIL_AIR_HURT;
    } else if (strcmp(name, "newkind") == 0) {
        *until = UNTIL_NEW_KIND;
    } else if (!body_moment(name, until)) {
        return false;
    }
    return true;
}

/* The largest animal in the air right now, as a pool slot, or -1: its attack
 * between the pounce and the bite (pose.h). Searched over the whole world, not
 * the view: at 2 ticks a second a fight of one tick ends before the pounce and
 * jumps to the bite (anim.c), so one animal's pounces are rare, while the
 * world has one about every tenth frame. The largest grown hunter, so the
 * picture shows a body big enough to read. anim's slots are the pool's: the same index. */
static int pounce_slot(const App *a)
{
    int best = -1;
    float best_size = 0.0f;
    for (int i = 0; i < a->scene.anim.capacity; i++) {
        const AnimSlot *m = &a->scene.anim.slots[i];
        const Creature *c = &screen_world(a)->pool.items[i];
        /* A hunter's leap, not a grazer fighting back; and grown, a year old
         * or more: a young body is drawn too small for its leap to read. */
        if (!c->alive || m->id != c->id || m->fight != FIGHT_ON ||
            m->fight_c < POSE_POUNCE_AT || m->fight_c >= POSE_IMPACT_AT ||
            !creature_is_hunter(c) ||
            c->age < (uint32_t)screen_world(a)->set.ticks_per_year) {
            continue;
        }
        float size = creature_size(c, &screen_world(a)->set);
        if (size > best_size) {
            best_size = size;
            best = i;
        }
    }
    return best;
}

/* The species this body is drawn as. */
static int drawn_species(const Creature *c, const Settings *set)
{
    return sprite_body(c, set, SPRITE_BASE_NORMAL).species;
}

/* For --until fight, seafight and skyfight: the largest animal hit within
 * the last 200 body ms in a fight of that kind, as a pool slot, or -1. A
 * fight on land: two grown land animals, nobody gripped; at sea: held in a
 * sea hunter's jaws; from the sky: held in a flyer's talons. With a species
 * named ("fight:eagle"), a fight hits one of that species, of any kind. */
static int fight_slot(const App *a)
{
    const Sim *s = screen_world(a);
    uint64_t now = a->scene.body_ms;
    int best = -1;
    float best_size = 0.0f;
    for (int i = 0; i < a->scene.anim.capacity; i++) {
        const AnimSlot *m = &a->scene.anim.slots[i];
        const Creature *c = &s->pool.items[i];
        int o = m->opponent;
        if (!c->alive || m->id != c->id || o < 0 || m->hurt_ms == 0 ||
            now < m->hurt_ms || now - m->hurt_ms > 200) {
            continue;
        }
        int grip = fight_grip_at(&s->pool, o, i);
        bool fits;
        if (a->until_species >= 0) {
            fits = drawn_species(c, &s->set) == a->until_species &&
                   (a->until != UNTIL_SEA_FIGHT || grip == GRIP_JAWS) &&
                   (a->until != UNTIL_SKY_FIGHT || grip == GRIP_TALONS);
        } else if (a->until == UNTIL_SEA_FIGHT) {
            fits = grip == GRIP_JAWS;
        } else if (a->until == UNTIL_SKY_FIGHT) {
            fits = grip == GRIP_TALONS;
        } else {
            const Creature *other = &s->pool.items[o];
            fits = grip == GRIP_NONE && creature_habitat(c) == HABITAT_LAND &&
                   creature_habitat(other) == HABITAT_LAND &&
                   c->age >= (uint32_t)s->set.ticks_per_year &&
                   other->age >= (uint32_t)s->set.ticks_per_year;
        }
        float size = creature_size(c, &s->set);
        if (fits && size > best_size) {
            best_size = size;
            best = i;
        }
    }
    return best;
}

/* For --until stance: the largest animal standing in a fight between hits
 * (engaged, hit at least once, standing still, and neither hit nor striking
 * within the last ANIM_EXCHANGE_MS), of the named species if one is, as a
 * pool slot, or -1. */
static int stance_slot(const App *a)
{
    const Sim *s = screen_world(a);
    uint64_t now = a->scene.body_ms;
    int best = -1;
    float best_size = 0.0f;
    for (int i = 0; i < a->scene.anim.capacity; i++) {
        const AnimSlot *m = &a->scene.anim.slots[i];
        const Creature *c = &s->pool.items[i];
        int o = m->opponent;
        if (!c->alive || m->id != c->id || o < 0 ||
            (float)(s->tick - m->moved_tick) < m->move_ticks ||
            (a->until_species >= 0 && drawn_species(c, &s->set) != a->until_species)) {
            continue;
        }
        /* Hit at least once (a real fight), but neither flinching nor
         * striking now: what anim.c draws as the stance. */
        uint64_t last = m->hurt_ms > m->landed_ms ? m->hurt_ms : m->landed_ms;
        if (m->hurt_ms == 0 || now < last || now - last < ANIM_EXCHANGE_MS) {
            continue;
        }
        float size = creature_size(c, &s->set);
        if (size > best_size) {
            best_size = size;
            best = i;
        }
    }
    return best;
}

/* For --until airhurt: the largest flyer up in the air while the flinch of a
 * hit still shows (within ANIM_EXCHANGE_MS), of the named species if one is,
 * as a pool slot, or -1. Nothing strikes a body up in the air: this is one
 * hit on the ground that took off before its flinch was over. */
static int air_hurt_slot(const App *a)
{
    const Sim *s = screen_world(a);
    uint64_t now = a->scene.body_ms;
    int best = -1;
    float best_size = 0.0f;
    for (int i = 0; i < a->scene.anim.capacity; i++) {
        const AnimSlot *m = &a->scene.anim.slots[i];
        const Creature *c = &s->pool.items[i];
        if (!c->alive || m->id != c->id || c->up == 0 || m->hurt_ms == 0 ||
            now < m->hurt_ms || now - m->hurt_ms >= ANIM_EXCHANGE_MS ||
            (a->until_species >= 0 && drawn_species(c, &s->set) != a->until_species)) {
            continue;
        }
        float size = creature_size(c, &s->set);
        if (size > best_size) {
            best_size = size;
            best = i;
        }
    }
    return best;
}

/* For --until route (body_fits): the creature in slot holds a goal to its
 * season's place 15 cells away or more, and one of its family name within 5
 * cells holds one too. */
static bool route_with_family(const Sim *s, int slot)
{
    const Creature *c = &s->pool.items[slot];
    if (c->aim.kind != AIM_SEASON || goal_cells(&s->world, c, c->aim.to.x, c->aim.to.y) < 15) {
        return false;
    }
    for (int j = 0; j < s->pool.capacity; j++) {
        const Creature *o = &s->pool.items[j];
        if (j != slot && o->alive && o->aim.kind == AIM_SEASON &&
            o->lineage == c->lineage && goal_cells(&s->world, c, o->x, o->y) <= 5) {
            return true;
        }
    }
    return false;
}

/* Whether the creature in `slot` fits the body moment a->until: a land
 * animal on dry ground (soil: one wading is half hidden), and then for
 * hungry, hurt, old and young walking (or running) and showing it fully (anim_hunger and the rest at 1); sleep and
 * wake, its sleep clip begun or ended within the last 100 body ms; alert,
 * standing still while an attack it noticed still frightens it (danger above
 * a half); mate, courting another (court_ticks above 0) or mating now. */
static bool body_fits(const App *a, int slot)
{
    const Sim *s = screen_world(a);
    const AnimSlot *m = &a->scene.anim.slots[slot];
    const Creature *c = &s->pool.items[slot];
    if (!c->alive || m->id != c->id || !m->seen || c->up > 0 ||
        creature_habitat(c) != HABITAT_LAND || creature_sea_body(c) ||
        s->world.terrain[c->y * s->world.w + c->x] != TERRAIN_SOIL) {
        return false;
    }
    uint64_t now = a->scene.body_ms;
    bool moving = (m->from_x != m->x || m->from_y != m->y) &&
                  (float)(s->tick - m->moved_tick) < m->move_ticks;
    bool clip_new = now >= m->clip_ms && now - m->clip_ms < 100;
    switch (a->until) {
    case UNTIL_HUNGRY:
        return moving && anim_hunger(c, &s->set) >= 1.0f;
    case UNTIL_HURT:
        return moving && anim_hurt(c, &s->set) >= 1.0f;
    case UNTIL_OLD:
        return moving && anim_old(c, &s->set) >= 1.0f;
    case UNTIL_YOUNG:
        return moving && anim_youth(c) >= 1.0f;
    case UNTIL_SLEEP:
        return clip_new && m->clip == ACTION_SLEEP;
    case UNTIL_WAKE:
        return clip_new && m->prev_clip == ACTION_SLEEP && m->clip != ACTION_SLEEP;
    case UNTIL_ALERT:
        return !moving && c->danger > 0.5f && c->current.kind != ACT_SLEEP;
    case UNTIL_MATE:
        return c->court_ticks > 0 || c->current.kind == ACT_MATE;
    case UNTIL_WALKER:
        return moving && !creature_is_hunter(c) && c->age >= (uint32_t)s->set.mate_age;
    case UNTIL_GOAL: {
        if (!moving || creature_is_hunter(c) || c->aim.kind == AIM_NONE) {
            return false;
        }
        int dx = abs(c->x - c->aim.to.x), dy = abs(c->y - c->aim.to.y);
        return (dx > dy ? dx : dy) >= 15;
    }
    case UNTIL_ROUTE:
        return moving && !creature_is_hunter(c) && route_with_family(s, slot);
    case UNTIL_LONELY:
        return partners_near(s, c) == PARTNERS_NONE;
    default:
        return false;
    }
}

/* For the body moments: the largest animal that fits (body_fits), as a pool
 * slot, or -1. */
static int body_slot(const App *a)
{
    const Sim *s = screen_world(a);
    int best = -1;
    float best_size = 0.0f;
    for (int i = 0; i < a->scene.anim.capacity && i < s->pool.capacity; i++) {
        if (!body_fits(a, i)) {
            continue;
        }
        float size = creature_size(&s->pool.items[i], &s->set);
        if (size > best_size) {
            best_size = size;
            best = i;
        }
    }
    return best;
}

/* For --until fall: a body on the ground lying still where it fell (not
 * falling, not fading), the largest; its place in *x, *y and who it was in
 * *id. */
static bool fall_place(const App *a, float *x, float *y, uint32_t *id)
{
    bool found = false;
    float best_size = 0.0f;
    for (int k = 0; k < FALLS_KEPT; k++) {
        AnimPose p;
        float fade;
        const Creature *c;
        if (!anim_fall(&a->scene.anim, screen_world(a), k, a->scene.body_ms, &p, &fade, &c) ||
            fade > 0.0f || p.eyes > 0.0f) {
            continue;
        }
        if (a->until_species >= 0 ? drawn_species(c, &screen_world(a)->set) != a->until_species
                                  : creature_habitat(c) != HABITAT_LAND) {
            continue;
        }
        float size = creature_size(c, &screen_world(a)->set);
        if (size > best_size) {
            best_size = size;
            *x = p.x;
            *y = p.y;
            *id = c->id;
            found = true;
        }
    }
    return found;
}

/* Whom --until waited for, as a pool slot, once it has come in the frame
 * just drawn; -1 until then. */
static int until_subject(const App *a)
{
    if (a->until == UNTIL_POUNCE) {
        return pounce_slot(a);
    }
    if (a->until == UNTIL_FIGHT || a->until == UNTIL_SEA_FIGHT ||
        a->until == UNTIL_SKY_FIGHT) {
        return fight_slot(a);
    }
    if (a->until == UNTIL_STANCE) {
        return stance_slot(a);
    }
    if (a->until == UNTIL_AIR_HURT) {
        return air_hurt_slot(a);
    }
    if (a->until >= UNTIL_HUNGRY) {
        return body_slot(a);
    }
    if (a->until == UNTIL_NEW_KIND) {
        return a->kind_told
                   ? life_find_slot(screen_world(a),
                                    notices_get(&a->notices, a->kind_back)->creature)
                   : -1;
    }
    if (!a->giant_told) {
        return -1;
    }
    const Notice *x = notices_get(&a->notices, a->giant_back);
    return life_find_slot(screen_world(a), x->creature);
}

/* At the end of every frame from the --frames'th on: stop there, or with
 * --until only once its moment has come. Then the camera follows whom it
 * came to and the same frame is drawn again around it: no tick runs in
 * between, so it is still the moment, now in the middle of the picture, with
 * its card on the right. The quit is seen at the start of the next frame,
 * before any tick, so this drawing is the one the screenshot keeps. With
 * --after the run goes on instead, the camera following whom it came to, and
 * stops that many frames later; the screenshot is then the last of those. */
static void check_stop(App *a)
{
    long extra = a->frames_done - a->opt->frames;
    if (a->stop_at > 0) {
        /* --after: the moment has come; go on following it until here. */
        if (a->frames_done >= a->stop_at) {
            platform_post_quit();
        }
        return;
    }
    if (a->until == UNTIL_NONE) {
        if (extra == 0) {
            platform_post_quit();
        }
        return;
    }
    float fx, fy;
    uint32_t fall_id;
    if (a->until == UNTIL_FALL && fall_place(a, &fx, &fy, &fall_id)) {
        /* Nobody to follow: the camera on the body, + 0.5f its cell's middle,
         * and held there while it shows (update_following), as for a
         * followed animal's death. With --after the run goes on, so the
         * body is seen lying and fading; until 2026-12-11 it stopped here
         * whatever --after said, and the recorded frames never showed it. */
        camera_centre_on(&a->camera, fx + 0.5f, fy + 0.5f);
        a->fall_watch = fall_id;
        a->fall_watching = true;
        draw_frame(a, tick_fraction(a));
        printf("until frame %ld\n", a->frames_done);
        a->until = UNTIL_NONE;
        if (a->opt->after > 0) {
            a->stop_at = a->frames_done + a->opt->after;
        } else {
            platform_post_quit();
        }
        return;
    }
    int slot = a->until == UNTIL_FALL ? -1 : until_subject(a);
    if (slot >= 0) {
        const AnimSlot *m = &a->scene.anim.slots[slot];
        select_follow(a, slot, WATCH_FOLLOW_NONE);
        if (a->until == UNTIL_GIANT) {
            /* The top line tells of the giant, whatever else came with it. */
            say(a, notice_text(notices_get(&a->notices, a->giant_back)),
                RARE_NOTICE_FRAMES);
        } else if (a->until == UNTIL_NEW_KIND) {
            say(a, notice_text(notices_get(&a->notices, a->kind_back)),
                RARE_NOTICE_FRAMES);
        }
        /* + 0.5f: the middle of its cell, not the corner. */
        camera_centre_on(&a->camera, (float)m->x + 0.5f, (float)m->y + 0.5f);
        draw_frame(a, tick_fraction(a));
        /* The frame count, to say how long the wait was; the same command
         * stops on the same frame again. */
        printf("until frame %ld\n", a->frames_done);
        a->until = UNTIL_NONE;
        if (a->opt->after > 0) {
            a->stop_at = a->frames_done + a->opt->after;
        } else {
            platform_post_quit();
        }
    } else if (extra >= UNTIL_MAX_FRAMES) {
        a->until_missed = true;
        a->until = UNTIL_NONE;
        platform_post_quit();
    }
}

/* --keys: in the last strlen(keys) frames of --frames, one key a frame, so the
 * frame the screenshot keeps comes after the last of them. A ~ presses
 * nothing: frames of waiting, say for a skip to end. The Escape character
 * (27, $'\e' in a shell) is the Escape key, which is KEY_ESCAPE here, and
 * the character 3 ($'\003') is F3, which has no character of its own. */
static void pretend_keys(App *a)
{
    const char *keys = a->opt->keys;
    if (keys == NULL || a->opt->frames <= 0) {
        return;
    }
    /* strlen gives a size_t; the cast is safe for any text a shell passes. */
    long len = (long)strlen(keys);
    long k = a->frames_done - (a->opt->frames - 1 - len);
    if (k >= 0 && k < len && keys[k] != '~') {
        int key = keys[k] == 27  ? KEY_ESCAPE
                  : keys[k] == 3 ? KEY_F3
                                 : keys[k];
        playlog_key(&a->playlog, key);
        handle_key(a, key);
        a->input_serial++;
        a->redraw = true;
    }
}

/*
 * A frame of the ancestors' years (or of a code's replay). With the worker
 * (preludethread.h) the world is given to it, and this frame only copies the
 * glance it last published: it never waits for a tick, so the screen turns
 * at 30 frames a second however long a tick takes. Once the worker has
 * finished, the world comes back here, without waiting. Without a worker
 * (the browser build), or while somebody is followed (their card reads the
 * world every frame), the ticks run here as before: as many as fit in 28 ms
 * of the frame's 33, so the window and the keys still keep up.
 */
static void prelude_frame(App *a)
{
    if (!world_away(a) && !a->inspect.following) {
        (void)preludethread_give(&a->prelude_thread, &a->sim, a->prelude.until);
    }
    if (world_away(a)) {
        if (preludethread_glance(&a->prelude_thread, &a->glance)) {
            take_world(a); /* finished, so nothing to wait for */
        } else {
            /* While the worker ticks, this thread has most of the frame to
             * itself: it works out a species' size cap (sprite.h, about
             * 10 ms each, the world not needed), so the world's first frame
             * need not. */
            (void)sprite_warm_caps(1);
        }
    } else {
        app_prelude_step(&a->prelude, &a->sim, platform_now_ms,
                         APP_PRELUDE_FRAME_MS);
        world_changed(a, false);
    }
    if (a->notice_frames == 0) {
        if (a->prelude.active) {
            WorldTop w = world_top(a);
            app_prelude_line(&a->prelude, w.tick, w.ticks_per_year, a->notice,
                             sizeof(a->notice));
        } else {
            a->notice[0] = '\0';
        }
    }
    a->redraw = true;
}

/*
 * Whom the window follows, told to the world as an action (actions_follow)
 * whenever it changes: a click, Tab, Esc, the Documentary camera's own pick
 * or a death alike, so the follow help (settings.h) is in the world's log and
 * a code or a save replays it. Taking the world back waits for the tick under
 * way, at most one; follows change a few times a minute.
 */
static void sync_follow(App *a)
{
    uint32_t want = a->inspect.following ? a->inspect.id : NOBODY_FOLLOWED;
    if (want == a->follow_sent) {
        return;
    }
    if (a->prelude.active && a->sandbox.menu == SANDBOX_MENU_SETUP) {
        return; /* the world has not started: nobody to follow yet */
    }
    claim_world(a);
    (void)actions_follow(&a->sim, want);
    a->follow_sent = want;
}

/*
 * The running world's ticks for this frame, on the world's own thread
 * (tickthread.h). The world is given to it (once, or again after this thread
 * took it back), a frame's worth is added to what is owed, and the newest
 * snapshot is shown once its tick is owed. The worker is then asked for what
 * is still owed and one tick more, so the next tick is usually ready before
 * it is due: at the default 2 a second, the tick is worked out in the half
 * second before it is shown, while the frames go on being drawn. Paused, it
 * is asked for nothing more. Never waits.
 */
static void thread_frame_ticks(App *a)
{
    if (!a->tick.away) {
        (void)tickthread_give(&a->tick, a->sim.tick);
    }
    bool over = sim_is_over(screen_world(a));
    if (!time_held(a) && !over) {
        a->ticks_due += APP_SPEEDS[a->speed];
    }
    uint64_t shown = screen_world(a)->tick;
    /* The question holds the world too; what was owed is kept for after. */
    bool held = a->asking || death_holds(a);
    uint64_t owed = held
                        ? 0 : (uint64_t)(a->ticks_due / FRAMES_PER_SECOND);
    uint64_t moved = tickthread_newest(&a->tick, shown + owed);
    shown_moved(a, moved);
    if (tickthread_failed(&a->tick)) {
        platform_error("out of memory for the picture of the world");
        a->failed = true;
        a->running = false;
        return;
    }
    over = sim_is_over(screen_world(a));
    /* A frame runs a handful of ticks: the cast is safe. */
    after_ticks(a, (int)moved);
    /* Let the frame see a manual death and decide whether there is a fall
     * before asking the worker to advance beyond the shown death. */
    bool lost = a->selection.origin == WATCH_FOLLOW_PLAYER &&
                inspect_creature(&a->inspect, screen_world(a)) == NULL;
    uint64_t ahead = time_held(a) || over || lost ? 0 : 1;
    uint64_t due = lost || held
                       ? 0 : (uint64_t)(a->ticks_due / FRAMES_PER_SECOND);
    tickthread_ask(&a->tick, screen_world(a)->tick + due + ahead);
    if (over) {
        a->ticks_due = 0; /* nothing is on its way any more */
        a->redraw = true;
    }
}

/* The world's thread hands the world back here, for a prelude or a skip,
 * which step it on this thread or the ancestors'. */
static void ticks_home(App *a)
{
    if (a->tick.away) {
        claim_world(a);
    }
}

/* The running world's ticks for this frame, on this thread: a frame's worth
 * is added to what is owed, and run as far as the frame has room
 * (run_due_ticks). For --frames runs and the browser, which have no thread
 * for the world. */
static void run_frame_ticks(App *a)
{
    if (time_held(a) || sim_is_over(screen_world(a))) {
        return;
    }
    a->ticks_due += APP_SPEEDS[a->speed];
    run_due_ticks(a);
    if (sim_is_over(screen_world(a))) {
        a->ticks_due = 0;  /* nothing is on its way any more */
        a->redraw = true;  /* the frame that shows the screen */
    }
}

/* One frame. void * because platform_run knows nothing about App. */
static void app_frame(void *arg)
{
    App *a = arg; /* in C, void * converts to any pointer without a cast */
    /* The frame's work starts here; platform_run's wait comes after it. */
    uint64_t work_start = platform_now_ms();
    a->frame_start_us = platform_now_us();
    a->ticks_spent_us = 0;
    frame_log_begin(&a->frame_log, platform_now_us());
    uint64_t tick_before = world_top(a).tick;
    bool ticks_after = false;
    /* What the window shows as this frame starts: the time since the last
     * frame goes to what it showed then (playlog.h). */
    PlaylogView view = {
        .sandbox = a->sandbox.on,
        .zoom = a->camera.zoom,
        .level = a->camera.level,
        .following = a->inspect.following,
        .timed = !a->prelude.active && !time_held(a),
    };
    playlog_frame(&a->playlog, platform_now_ms(), &view);
    Event e;
    /* Not past a quit: --save may have been written for it already. */
    while (a->running && platform_poll(&e)) {
        handle_event(a, &e);
        a->input_serial++;
    }
    pretend_keys(a);
    /* Before any ticks of this frame: a quit leaves the world as it stands.
     * (In the open window that is one frame's ticks on from the picture last
     * shown, since those ran after it: at most a tick or so.) */
    if (!a->running) {
        platform_stop();
        return;
    }
    if (!a->prelude.active && (a->hints & HINT_START) == 0) {
        /* The world is open for the first time: one line on where to start.
         * The camera waits 5 seconds more than it would, so its own line
         * does not replace this one at once. Apart from the chain below, so
         * this frame's ticks run as in any other. */
        a->hints |= HINT_START;
        if (a->notice_frames == 0) {
            say(a, a->sandbox.on ? T(BROWN_BUTTONS_CHANGE_THE_WORLD_HOVER_ONE)
                                 : T(BUTTONS_ALONG_THE_BOTTOM_HOVER_ONE_FOR),
                3 * NOTICE_FRAMES);
        }
        a->idle_frames = LOOK_IDLE_FRAMES - 5 * FRAMES_PER_SECOND;
    }
    sync_follow(a);
    /* Before the ticks: a prelude or a skip that ends in this frame ran in it. */
    bool watched = !a->prelude.active && !sandbox_skipping(&a->sandbox);
    if (a->prelude.active && a->sandbox.menu == SANDBOX_MENU_SETUP) {
        /* The setup screen holds the ancestors: Enter starts them with its
         * rules, Esc as they were. Said on the top line, every frame, so the
         * world is not taken for stuck. */
        utf8_copy(a->notice, sizeof(a->notice), T(THE_WORLD_WAITS_FOR_YOU_TO_START));
        a->notice_frames = 0;
    } else if (a->prelude.active) {
        /* Pausing does not hold it. */
        ticks_home(a);
        prelude_frame(a);
    } else if (sandbox_skipping(&a->sandbox)) {
        ticks_home(a);
        /* A skip runs like the prelude, a slice a frame, paused or not. */
        /* Split, the other branch gets half the frame (below), so both
         * move ahead together and the skip covers both. */
        if (!a->asking) { /* q can ask during a skip: it waits, too */
            sandbox_skip_step(&a->sandbox, &a->sim, platform_now_ms,
                              a->branches.split ? APP_PRELUDE_FRAME_MS / 2
                                                : APP_PRELUDE_FRAME_MS);
            world_changed(a, false);
        }
        a->ticks_due = 0;
        a->redraw = true;
    } else if (a->opt->frames > 0) {
        /* A --frames run ticks here, before drawing, as it always has: its
         * pictures and screenshots are pinned by the tests. */
        run_frame_ticks(a);
    } else if (a->tick.started) {
        /* The open window: its ticks run on the world's thread, beside the
         * frames, and this frame shows the newest that is due. */
        thread_frame_ticks(a);
    } else {
        ticks_after = true; /* the browser: after its picture (below) */
    }
    frame_log_part(&a->frame_log, FRAME_PART_WORLD, platform_now_us());
    /* The world behind the one on screen keeps level with it: the ticks the
     * shown world ran this frame, or as many as half a frame allows. */
    if (!world_away(a) && !branch_caught_up(&a->branches, screen_world(a))) {
        branch_catch_up(&a->branches, screen_world(a), platform_now_ms,
                        APP_PRELUDE_FRAME_MS / 2);
    }
    /* A skip that ended this frame while split: the comparison is what the
     * player skipped for. */
    bool skipping = sandbox_skipping(&a->sandbox);
    if (a->was_skipping && !skipping && a->branches.split) {
        a->compare_open = true;
    }
    a->was_skipping = skipping;
    frame_log_part(&a->frame_log, FRAME_PART_OTHER, platform_now_us());
    /* What the look-ahead copy was before, so the frame log can tell how far
     * it ran and whether it was made afresh. */
    bool look_had, look_has;
    uint64_t look_copied_at, look_tick, copied_at_now, tick_now;
    lookthread_progress(&a->look, &look_had, &look_copied_at, &look_tick);
    update_look(a);
    lookthread_progress(&a->look, &look_has, &copied_at_now, &tick_now);
    FrameFacts facts = {.zoom = a->camera.zoom, .prelude = a->prelude.active};
    facts.camera_copied = look_has && (!look_had || copied_at_now != look_copied_at);
    /* Only ticks of the copy run on this thread, in this frame's own time:
     * with the worker thread (a->look.started) they run beside the frames,
     * and the report must not put a late frame down to them. */
    if (look_has && !a->look.started) {
        /* From the copy's first tick when new, else from where it stood. The
         * cast: a frame runs a handful of ticks, far below INT_MAX. */
        uint64_t from = facts.camera_copied ? copied_at_now : look_tick;
        facts.camera_ticks = tick_now >= from ? (int)(tick_now - from) : 0;
    }
    frame_log_part(&a->frame_log, FRAME_PART_CAMERA, platform_now_us());
    /* Counted up to the wait and no further: an int that kept growing would
     * pass INT_MAX after about two years of frames, and signed overflow is
     * undefined behaviour, not a wrap round. */
    if (a->idle_frames < LOOK_IDLE_FRAMES) {
        a->idle_frames++;
    }
    /* While the world is away, the ancestors' thread looks at the families
     * itself, after each tick (glance_fill). */
    if (!world_away(a)) {
        family_update(&a->families, screen_world(a));
    }
    update_notices(a);
    update_achievements(a, watched);
    if (!world_away(a) && !a->prelude.active) {
        update_documentary(a);
    }
    char weather_line[300];
    if (!a->prelude.active &&
        sandbox_weather_check(&a->sandbox, screen_world(a), weather_line, sizeof(weather_line))) {
        say(a, weather_line, 3 * NOTICE_FRAMES);
    }
    /* The bodies' motion is worked out on the body clock as it was before
     * this frame's step, as it always has been. */
    uint64_t body_before = a->body_ms;
    advance_clocks(a);

    if (frame_needs_drawing(a)) {
        /* Only for a frame that is drawn: nothing else reads the motion.
         * Running, every frame is drawn, so this changes nothing there;
         * paused, it saves two updates in three. */
        frame_log_part(&a->frame_log, FRAME_PART_OTHER, platform_now_us());
        long tiles_before = a->scene.tiles.builds;
        long sprites_before = a->scene.sprites.builds;
        /* The bodies' motion, not drawn on the prelude's screen: not while
         * the world is away. The first update after it sees many ticks at
         * once, and the bodies jump to their places (anim.h). */
        if (!world_away(a)) {
            scene_update(&a->scene, screen_world(a), APP_SPEEDS[a->speed], body_before);
        }
        draw_frame(a, tick_fraction(a));
        frame_log_part(&a->frame_log, FRAME_PART_DRAW, platform_now_us());
        facts.tile_builds = a->scene.tiles.builds - tiles_before;
        facts.sprite_builds = a->scene.sprites.builds - sprites_before;
        platform_present(&a->canvas);
        frame_log_part(&a->frame_log, FRAME_PART_PRESENT, platform_now_us());
        facts.drawn = true;
        /* Counted when a picture is shown, so a paused window, which draws
         * five times a second, reads 5. A --frames run counts on its fixed
         * clock, with no work: the counter, if a test ever turns it on, then
         * draws the same "30 fps, 0.0 ms" on every computer. */
        if (a->opt->frames > 0) {
            fps_frame(&a->fps, a->last_ms, 0);
        } else {
            uint64_t now = platform_now_ms();
            fps_frame(&a->fps, now, now - work_start);
            /* The frame's work apart from the ticks, for the next frame's
             * tick budget (run_due_ticks): a quarter of each new frame. */
            uint64_t rest = platform_now_us() - a->frame_start_us - a->ticks_spent_us;
            a->rest_us = a->rest_us == 0 ? rest : (3u * a->rest_us + rest) / 4u;
        }
    }

    /* After the drawing, which starts the effects the short sounds follow. */
    sound_frame(a);
    /* The open window's ticks come after its picture is shown: a tick
     * changes what many animals do, so the frame after it draws many new
     * pictures (about 20 ms on a big world), and a tick of its own took
     * about 10 ms more (measured 2026-11-26), together more than a frame's
     * 33 ms on a slower computer. Run here, a tick shares its frame with
     * that frame's drawing, and the new pictures fall in the next. What is
     * shown is the same, one frame later. Only for the plain running world:
     * the prelude and a skip keep their places above. */
    if (ticks_after) {
        run_frame_ticks(a);
        frame_log_part(&a->frame_log, FRAME_PART_WORLD, platform_now_us());
    }
    /* The cast: the ticks of one frame, at most a speed's worth or a
     * prelude's 28 ms of them, far below INT_MAX. */
    facts.ticks = (int)(world_top(a).tick - tick_before);
    frame_log_part(&a->frame_log, FRAME_PART_OTHER, platform_now_us());
    frame_log_end(&a->frame_log, platform_now_us(), &facts);

    /* --record: every frame, drawn this time or not, so the video keeps
     * time: a paused frame shows the last picture again. */
    if (a->record != NULL && !a->record_failed &&
        !canvas_write_ppm_to(&a->canvas, a->record)) {
        a->record_failed = true;
    }

    /* The same way out as the window's X button, so --frames tests it. */
    a->frames_done++;
    if (a->opt->frames > 0 && a->frames_done >= a->opt->frames) {
        check_stop(a);
    }
}

/* The zoom step with this name; false when there is none. */
static bool zoom_from_name(const char *name, int *level)
{
    static const char *const NAMES[CAMERA_ZOOMS] = {"close", "normal", "far",
                                                     "world"};
    for (int i = 0; i < CAMERA_ZOOMS; i++) {
        if (strcmp(name, NAMES[i]) == 0) {
            *level = i;
            return true;
        }
    }
    return false;
}

/* A seed for when none is given: the clock, mixed. time() has only
 * seconds, which is enough for a program a person starts by hand. */
static uint64_t seed_from_clock(void)
{
    uint64_t state = (uint64_t)time(NULL);
    return rng_splitmix64(&state);
}

/* Settings from the file and options; false with err filled in. */
static bool read_settings(const Options *o, Settings *settings, char *err,
                          size_t errlen)
{
    *settings = settings_default();
    if (o->config_path != NULL &&
        !settings_load(settings, o->config_path, err, errlen)) {
        return false;
    }
    if (o->no_floor) {
        settings->min_creatures = 0;
    }
#ifdef VEREDAS_DEMO
    settings->pool_capacity = DEMO_POOL_CAPACITY;
#endif
    return true;
}

/* With --hits, one line more: whom the window watches as it ends, and how,
 * so a test can tell a restored view from a fresh one. Starts "watch", so a
 * test that looks for "hit " lines never mistakes it for a button. */
static void print_watch(const App *a)
{
    long long following = a->inspect.following ? (long long)a->inspect.id : -1;
    long long story = a->page.open ? (long long)a->page.id : -1;
    long long death = a->death.subject.animal.present
                          ? (long long)a->death.subject.animal.id : -1;
    printf("watch tick %llu following %lld origin %d mode %s camera %d story %lld"
           " death %lld paused %d speed %d zoom %d level %d held %d stars %d",
           (unsigned long long)a->sim.tick, following, (int)a->selection.origin,
           a->sandbox.on ? "sandbox" : "documentary", a->look_on ? 1 : 0, story, death,
           a->paused ? 1 : 0, a->speed, a->camera.zoom, a->camera.level,
           a->levels.held ? 1 : 0, a->favourites.count);
    for (int i = 0; i < a->favourites.count; i++) {
        const WatchFavourite *f = &a->favourites.entries[i];
        printf(" %c%u", f->key.kind == WATCH_FAMILY ? 'f' : 'a', (unsigned)f->key.id);
    }
    printf("\n");
}

/* What happens on leaving, in the order that keeps a failure visible. */
static int app_leave(App *a)
{
    int result = EXIT_FINE;
    char err[512];
    if (a->failed) {
        platform_error("out of memory while building a new world");
        result = EXIT_FAILED;
    }
    if (a->until_missed) {
        char message[160];
        snprintf(message, sizeof(message),
                 "--until: it did not happen within %ld frames after --frames",
                 UNTIL_MAX_FRAMES);
        platform_error(message);
        result = EXIT_FAILED;
    }
    /* A missed wait leaves no picture: it would not show the moment. */
    if (!a->until_missed && a->opt->screenshot_path != NULL &&
        !canvas_write_ppm(&a->canvas, a->opt->screenshot_path)) {
        platform_error("could not write the screenshot");
        result = EXIT_FAILED;
    }
    if (a->record != NULL) {
        /* fclose writes what the buffer still holds, so it can fail too. */
        bool closed = fclose(a->record) == 0;
        a->record = NULL;
        if (a->record_failed || !closed) {
            platform_error("--record: could not write every frame");
            result = EXIT_FAILED;
        }
    }
    if (!a->failed && a->opt->save_path != NULL && !a->left_saved &&
        !save_current_world(a, err, sizeof(err))) {
        platform_error(err);
        result = EXIT_FAILED;
    }
    /* The window's size as it ends: the canvas is the drawable area, pixel for
     * pixel (the window is not opened for high-density screens). */
    playlog_machine(&a->playlog, a->canvas.w, a->canvas.h, platform_cpu_cores());
    if (a->opt->playlog_path != NULL &&
        !playlog_write(&a->playlog, a->opt->playlog_path, VEREDAS_VERSION, err,
                       sizeof(err))) {
        platform_error(err);
        result = EXIT_FAILED;
    }
    if (a->opt->hits) {
        /* x y w h key, one button a line; the key as handle_key takes it. */
        for (int i = 0; i < a->ui.n_shown; i++) {
            const UiHit *h = &a->ui.shown[i];
            printf("hit %d %d %d %d %d\n", h->x, h->y, h->w, h->h, h->key);
        }
        print_watch(a);
        /* What was heard, by kind (sounds.h). */
        printf("sound %s", a->sound.open ? "on" : "off");
        for (int k = 0; k < SOUND_KINDS; k++) {
            printf(" %u", (unsigned)a->sound.heard[k]);
        }
        printf("\n");
    }
    if (a->opt->checksum) {
        printf("checksum 0x%016" PRIx64 "\n", sim_checksum(&a->sim));
    }
    return result;
}

/* The whole program, with its arguments as UTF-8. Apart from main so that the
 * tests can start it with arguments of their own (tests/window_rig.h). */
static int window_program(int argc, char **argv)
{
    /* static, like app below: in a browser page main never finishes and its
     * stack is reused, while frames keep reading the options through app.opt.
     * A plain local here would be a pointer to memory that changes under us. */
    static Options opt;
    char err[512];
    if (!options_parse(argc, argv, &opt, err, sizeof(err))) {
        char message[600];
        snprintf(message, sizeof(message), "%s (see veredas-window --help)", err);
        platform_error(message);
        return EXIT_USAGE;
    }
    if (opt.help) {
        fputs(WINDOW_USAGE, stdout);
        fputs(WINDOW_KEYS, stdout);
        return EXIT_FINE;
    }
    if (opt.version) {
        printf("veredas-window %s\n", VEREDAS_VERSION);
        return EXIT_FINE;
    }
    if (opt.once || opt.list_settings) {
        platform_error("--once and --settings are for veredas");
        return EXIT_USAGE;
    }
    if (PLATFORM_IS_PAGE && (opt.save_path != NULL || opt.load_path != NULL)) {
        platform_error("a browser page has nowhere to save or load from");
        return EXIT_USAGE;
    }
    if (PLATFORM_IS_PAGE && opt.playlog_path != NULL) {
        platform_error("a browser page has nowhere to write a playlog");
        return EXIT_USAGE;
    }
    if (opt.code != NULL && opt.load_path != NULL) {
        platform_error("--code and --load each choose the world: give one");
        return EXIT_USAGE;
    }
    int language = opt.language != NULL ? lang_from_code(opt.language) : -1;
    if (opt.language != NULL && language < 0) {
        platform_error("--language needs en, pt-BR or es-419");
        return EXIT_USAGE;
    }
    int zoom = CAMERA_NORMAL;
    if (opt.zoom_name != NULL && !zoom_from_name(opt.zoom_name, &zoom)) {
        platform_error("--zoom needs close, normal, far or world");
        return EXIT_USAGE;
    }
    int until = UNTIL_NONE;
    int until_species = -1;
    if (opt.until_name != NULL && !until_from_name(opt.until_name, &until, &until_species)) {
        platform_error("--until needs pounce, giant, fight, seafight, skyfight, fall"
                       ", stance, airhurt (the last six may end in :SPECIES), newkind, hungry,"
                       " hurt, old, young, sleep, wake, alert, mate, walker, goal, route or lonely");
        return EXIT_USAGE;
    }
    if (until != UNTIL_NONE && opt.frames == 0) {
        platform_error("--until waits after --frames: give both");
        return EXIT_USAGE;
    }
    if (opt.after > 0 && until == UNTIL_NONE) {
        platform_error("--after counts from --until's moment: give both");
        return EXIT_USAGE;
    }
    /* Only a --frames run has the fixed clock that makes every take of a
     * clip the same; a live window's frames come when the screen allows. */
    if (opt.record_path != NULL && opt.frames == 0) {
        platform_error("--record writes the frames of a --frames run: give both");
        return EXIT_USAGE;
    }
    Settings settings;
    if (!read_settings(&opt, &settings, err, sizeof(err))) {
        platform_error(err);
        return EXIT_USAGE;
    }

    /* static: this big struct lives for the whole program, not on main's
     * stack, and starts as all zeros. */
    static App app;
    app.opt = &opt;
    app.fps_on = opt.fps;
    start_language(&app, language);
    if (!PLATFORM_IS_PAGE && opt.frames == 0) {
        app.save_available = app_continue_available(opt.save_path);
    }
    app.follow_sent = FOLLOW_UNSENT;
    ui_init(&app.ui);
    app.paused = opt.paused;
    app.until = until;
    app.until_species = until_species;
    app.sandbox.on = opt.sandbox;
    /* --frames runs make pictures for tests, which a camera choosing whom to
     * follow would change; f still turns it on there. */
    app.look_on = !opt.sandbox && opt.frames == 0;
    /* Counted as idle from the start: the first pick comes as soon as the
     * copy has run its season ahead. */
    app.idle_frames = LOOK_IDLE_FRAMES;
    /* Not 0, which is a real creature's id: the camera has picked nobody. */
    app.look_id = LOOKAHEAD_NOBODY;
    app.lapse_from = -1;
    app.zoom_auto_from = -1;
    app.establish_from = -1;
    uint64_t seed = opt.seed_given ? opt.seed : seed_from_clock();
    int world_w = opt.size_given ? opt.width : DEFAULT_WORLD_W;
    int world_h = opt.size_given ? opt.height : DEFAULT_WORLD_H;
    if (!app_open_world(&app.sim, &opt, &settings, seed, world_w, world_h, err,
                        sizeof(err))) {
        platform_error(err);
        return EXIT_FAILED;
    }
    /* Read against the world just read; put back once the screen is set up. */
    WatchViewSnapshot start_details = {0};
    WatchStoreLoadResult start_view = WATCH_STORE_ABSENT;
    if (opt.load_path != NULL) {
        start_view = watch_store_load(opt.load_path, &app.sim, &start_details);
    }
    rng_seed(&app.seed_source, app.sim.seed);
    /* A season ahead. The cast: ticks_per_year is an int, the lead a tick
     * count (uint64_t); settings keep it positive, so nothing is lost. */
    lookthread_init(&app.look, (uint64_t)(app.sim.set.ticks_per_year / 4));
    /* The copy's ticks on a thread of their own, so they never land on the
     * frames that tick the shown world. Not with --frames: tests and
     * screenshots run the copy to its end on this thread (update_look), the
     * same on every run. When no thread can be had (the browser build), the
     * copy runs here, within a budget, as it always did. */
    if (opt.frames == 0) {
        (void)lookthread_start(&app.look);
    }
    /* The ancestors' ticks on a thread of their own too, and for the same
     * runs: --frames runs the prelude whole before the first frame (below),
     * and the browser build has no threads, so give always says no there. */
    preludethread_init(&app.prelude_thread, glance_fill, &app.families,
                       sizeof(Glance));
    if (opt.frames == 0) {
        (void)preludethread_start(&app.prelude_thread);
    }
    /* With --frames (tests and screenshots) the prelude runs whole before the
     * first frame, and only when --ancestors asks for it: a picture must come
     * out the same every time, which a prelude cut by a clock would not. */
    app.prelude_years = app_prelude_years(&opt, &settings, opt.frames == 0);
    /* With --code this first world is only a stand-in until the code's world
     * replaces it below, so its ancestors are not run. */
    if (opt.code == NULL) {
        app_prelude_start(&app.prelude, &app.sim, app.prelude_years);
    }
#ifndef VEREDAS_DEMO
    /* --sandbox opens on its setup screen: a new world's settings are chosen
     * before its ancestors run. Not for a loaded world, which has lived, nor
     * for a code's, whose settings come with it. */
    if (opt.sandbox && opt.load_path == NULL && opt.code == NULL) {
        sandbox_open_setup(&app.sandbox, &app.sim.set);
    }
#endif
    if (opt.frames > 0) {
        app_prelude_finish(&app.prelude, &app.sim);
    }
    app.speed = opt.speed > 0 ? app_speed_step(opt.speed) : APP_DEFAULT_SPEED;
    app.running = true;
    app.redraw = true;

    /* --window: the starting size; a store screenshot wants 1920x1080. The
     * player can still resize the window after it opens. */
    int window_w = opt.window_w > 0 ? opt.window_w : WINDOW_W;
    int window_h = opt.window_h > 0 ? opt.window_h : WINDOW_H;
    if (!scene_init(&app.scene, &app.sim) ||
        !family_init(&app.families, app.sim.pool.capacity) ||
        !canvas_init(&app.canvas, window_w, window_h)) {
        platform_error("out of memory");
        return EXIT_FAILED;
    }
    sprite_cache_set_art(&app.scene.sprites, !opt.no_art);
    scene_layout(&app.layout, window_w, window_h);
    camera_init(&app.camera, app.sim.world.w, app.sim.world.h,
                app.layout.view_w, app.layout.view_h);
    app.camera.zoom = zoom;
    levels_follow_init(&app.levels);
    /* The screen's first snapshot of the world, and the world's own thread:
     * not for --frames runs, whose pictures must be the same every time, and
     * not in the browser, which has no threads (tickthread.h). */
    if (!tickthread_init(&app.tick, &app.sim)) {
        platform_error("out of memory");
        return EXIT_FAILED;
    }
    /* --load: the view saved beside the world, as Continue puts it back,
     * before the first frame's tick, look-ahead or sync_follow. */
    if (opt.load_path != NULL) {
        restore_watch(&app, start_view, &start_details, NULL);
    }
    if (opt.frames == 0) {
        (void)tickthread_start(&app.tick);
    }
    if (opt.code != NULL && !open_code_text(&app, opt.code, err, sizeof(err))) {
#ifdef __EMSCRIPTEN__
        /* A link that will not open should not leave a dead page: the visitor
         * gets a new world, and the reason goes under it, on the page (the
         * ancestors' progress line would write over a line said on screen). */
        char message[200];
        lang_write(message, sizeof(message), THAT_LINK_DID_NOT_OPEN_X_SO, err);
        platform_page_note(message);
        app_prelude_start(&app.prelude, &app.sim, app.prelude_years);
#else
        char message[600];
        snprintf(message, sizeof(message), "--code: %s", err);
        platform_error(message);
        return EXIT_USAGE;
#endif
    }
    sound_out_init(&app.sound);
    if (!platform_open("Veredas", window_w, window_h, err, sizeof(err))) {
        platform_error(err);
        return EXIT_FAILED;
    }
    app.last_ms = opt.frames > 0 ? 0 : platform_now_ms();
    playlog_init(&app.playlog);
    frame_log_init(&app.frame_log);
    if (opt.frame_log_path != NULL &&
        !frame_log_open(&app.frame_log, opt.frame_log_path, err, sizeof(err))) {
        platform_error(err);
        platform_close();
        return EXIT_FAILED;
    }
    /* "wb": binary, as for a screenshot. Opened last, once nothing else can
     * fail before the frames, so no early return leaves it open. */
    if (opt.record_path != NULL) {
        app.record = files_open(opt.record_path, "wb");
        if (app.record == NULL) {
            platform_error("--record: could not open the file to write");
            frame_log_close(&app.frame_log);
            platform_close();
            return EXIT_FAILED;
        }
    }

    /* No device is no failure: the game is silent, and its box says why. The
     * cast keeps the clock's low half: any number will do. */
    if (!opt.no_sound && (opt.frames == 0 || opt.sound)) {
        (void)sound_out_start(&app.sound, (uint32_t)time(NULL));
    }

    platform_run(app_frame, &app, opt.frames > 0 ? 0 : FRAMES_PER_SECOND);

    /* A quit during the ancestors' years: the world comes back before it is
     * saved or fingerprinted, where the worker's last tick left it; and from
     * the world's own thread, where its last tick left it. */
    claim_world(&app);
    close_ask(&app); /* a window closed on the question about another world */
    int result = app_leave(&app);
    frame_log_close(&app.frame_log);
    sound_out_stop(&app.sound);
    platform_close();
    canvas_free(&app.canvas);
    family_free(&app.families);
    scene_free(&app.scene);
    sandbox_free(&app.sandbox);
    branch_free(&app.branches);
    lookthread_stop(&app.look);
    preludethread_stop(&app.prelude_thread);
    tickthread_stop(&app.tick);
    sim_free(&app.sim);
    return result;
}

int main(int argc, char **argv)
{
    files_args(&argc, &argv);
    return window_program(argc, argv);
}
