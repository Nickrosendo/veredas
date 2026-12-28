CC = gcc
# -I adds a folder to where #include "x.h" looks, so a file in one folder
# can include a header from another by its bare name.
CFLAGS = -std=c11 -D_POSIX_C_SOURCE=200809L \
				 -Wall -Wextra -Wpedantic -Wshadow -Wconversion \
				 -Isrc -Isrc/gfx -Isrc/audio -Isrc/window

LDLIBS = -lm

MODE ?=  debug
OUT = build/$(MODE)

# linux or windows. On Windows the memory checkers do not exist in this
# compiler, programs end in .exe, and only the window program is built: the
# terminal program is POSIX.
PLATFORM ?= linux
SANITIZE = -fsanitize=address,undefined
EXE =
TERM_PROGRAM = $(OUT)/veredas
# Keeps a window program from opening a console, and links gcc's support code
# into the program rather than needing one more DLL beside it.
WINDOW_LDFLAGS =
ifeq ($(PLATFORM), windows)
SANITIZE =
EXE = .exe
TERM_PROGRAM =
WINDOW_LDFLAGS = -mwindows -static-libgcc
endif

# Building for Windows on Linux (make check-windows, tools/check_windows.sh): the
# mingw cross-compiler, SDL's Windows files through their own sdl2-config, and
# RUN, what starts each test program here: wine, through tools/wine_run.sh,
# which makes it behave as MSYS2's shell does. The tools come from
# tools/windows_toolchain.sh, which also writes the env.sh that puts them on
# the PATH. In MSYS2 on Windows none of this applies and RUN stays empty.
ifeq ($(PLATFORM), windows)
ifeq ($(shell uname -s), Linux)
# Objects of its own, so they never mix with the Linux build's in build/test.
OUT = build/windows-$(MODE)
CC = x86_64-w64-mingw32-gcc
SDL2_CONFIG ?= x86_64-w64-mingw32-sdl2-config
RUN ?= $(CURDIR)/tools/wine_run.sh
endif
endif
RUN ?=

ifeq ($(PLATFORM), web)
# make web sets these; the objects stay apart so build/web holds only the page.
# The page is the browser demo (VEREDAS_DEMO): Sandbox has the weather only, and
# the creature pool is smaller, so two worlds fit its fixed memory (window_main.c).
OUT = build/web-objects
CFLAGS += -DVEREDAS_DEMO
endif

# The camera's look-ahead runs on a thread of its own (lookthread.h): -pthread
# compiles and links with POSIX threads. Not in the browser, which has none.
ifneq ($(PLATFORM), web)
CFLAGS += -pthread
endif

# The debug build keeps every static const variable, used or not, by default.
# lang.h has one per phrase in each file that includes it, only for the
# compiler to check blanks against: this drops the unused ones, as -O2 does.
ifneq ($(PLATFORM), web)
CFLAGS += -fno-keep-static-consts
endif

# make test-threads: the thread checker (ThreadSanitizer) in place of the
# memory checkers, which it cannot run beside. It watches every memory access
# from two threads and reports any pair not ordered by a lock (a data race).
ifeq ($(MODE), tsan)
SANITIZE = -fsanitize=thread
CFLAGS += -O1
endif

ifeq ($(MODE), release)
CFLAGS += -O2
else
CFLAGS += -g $(SANITIZE)
endif

# A content pack (content.h): make CONTENT=../veredas-content builds the same
# programs with the pack's src/*.c in place of content_none.c. Its objects go
# to a folder of their own (build/debug-content, ...), so a build with the
# pack and one without never mix their files.
# RELEASE_OUT is where the release build's programs land, for the rules below
# that start a release build from a debug one (balance, install).
RELEASE_OUT = build/release
ifdef CONTENT
OUT := $(OUT)-content
RELEASE_OUT = build/release-content
# -Wa hands the assembler its own -I: where the pack's .incbin lines, which
# paste a sound file into the program as it is, look for their files.
CFLAGS += -I$(CONTENT)/include -Wa,-I$(CONTENT)
endif

# The test build is the debug build with every warning turned into an error.
ifeq ($(MODE), test)
CFLAGS += -Werror
endif

# The code comes in groups, by what it may depend on.
# TERM: the terminal program's own files. CORE: everything shared by both
# programs (it never touches the terminal or SDL). GFX: pure drawing into a
# block of pixels. AUDIO: mixing and choosing sounds, which never touches SDL
# either. WIN: the window program's own files.
TERM_SRC = src/main.c src/term.c src/render.c src/cells_term.c
CORE_SRC = $(filter-out $(TERM_SRC), $(wildcard src/*.c))
GFX_SRC = $(wildcard src/gfx/*.c)
AUDIO_SRC = $(wildcard src/audio/*.c)
WIN_SRC = $(wildcard src/window/*.c)

CORE_OBJ = $(CORE_SRC:src/%.c=$(OUT)/%.o)
ifdef CONTENT
# The pack's files join the core: both programs and every test link them.
CONTENT_SRC = $(wildcard $(CONTENT)/src/*.c)
CORE_OBJ := $(filter-out $(OUT)/content_none.o, $(CORE_OBJ)) \
	$(CONTENT_SRC:$(CONTENT)/src/%.c=$(OUT)/content/%.o)
endif
TERM_OBJ = $(TERM_SRC:src/%.c=$(OUT)/%.o)
GFX_OBJ = $(GFX_SRC:src/%.c=$(OUT)/%.o)
AUDIO_OBJ = $(AUDIO_SRC:src/%.c=$(OUT)/%.o)
WIN_OBJ = $(WIN_SRC:src/%.c=$(OUT)/%.o)
OBJ = $(CORE_OBJ) $(TERM_OBJ)
# What a test program links against: everything except main.o. Windows has no
# terminal files, so panel.c's drawing calls link to the window's version.
LIB_OBJ = $(filter-out $(OUT)/main.o, $(OBJ)) $(GFX_OBJ) $(AUDIO_OBJ)
TEST_SRC = $(wildcard tests/test_*.c)
ifeq ($(PLATFORM), windows)
LIB_OBJ = $(CORE_OBJ) $(GFX_OBJ) $(AUDIO_OBJ) $(OUT)/window/cells_canvas.o
# It checks the characters the terminal program sends, which Windows lacks.
TEST_SRC := $(filter-out tests/test_render.c, $(TEST_SRC))
endif

TEST_BIN = $(TEST_SRC:tests/%.c=$(OUT)/tests/%$(EXE))
# Tests too slow for every run: built the same way, run by test-slow.
SLOW_SRC = $(wildcard tests/slow_*.c)
SLOW_BIN = $(SLOW_SRC:tests/%.c=$(OUT)/tests/%$(EXE))
# Code only the tests use, linked into every test program: the scripted
# brain. The program itself never contains it.
TEST_SUPPORT_OBJ = $(OUT)/tests/brain_script.o
# Tests of the window's own cells, linked with its version of them. None of
# these see SDL: cells_canvas.c draws into a block of pixels and nothing more.
WTEST_SRC = $(wildcard tests/wtest_*.c)
WTEST_BIN = $(WTEST_SRC:tests/%.c=$(OUT)/tests/%$(EXE))
WTEST_OBJ = $(CORE_OBJ) $(GFX_OBJ) $(AUDIO_OBJ) $(OUT)/window/cells_canvas.o

ifeq ($(PLATFORM), windows)
all: $(OUT)/veredas-window$(EXE)
else
all: $(OUT)/veredas
endif

release:
	$(MAKE) MODE=release

# The window program is built only when asked for: everything else builds and
# tests with no SDL installed. = (not :=) means sdl2-config runs only when a
# rule actually uses these. -isystem is -I for headers that are not ours, so
# our strict warnings are not applied to SDL's own code.
SDL2_CONFIG ?= sdl2-config
SDL_CFLAGS = $(patsubst -I%,-isystem %,$(shell $(SDL2_CONFIG) --cflags))
SDL_LIBS = $(shell $(SDL2_CONFIG) --libs)

ifeq ($(PLATFORM), web)
# Emscripten carries its own SDL: this flag fetches and links it.
SDL_CFLAGS = -sUSE_SDL=2
SDL_LIBS = -sUSE_SDL=2
endif

window: $(OUT)/veredas-window$(EXE)

$(OUT)/veredas-window$(EXE): $(CORE_OBJ) $(GFX_OBJ) $(AUDIO_OBJ) $(WIN_OBJ)
	$(CC) $(CFLAGS) $(WINDOW_LDFLAGS) $^ -o $@ $(SDL_LIBS) $(LDLIBS)

# The browser page: emcc turns the same objects into WebAssembly. Its memory is
# fixed, so nothing can grow without limit: enough for the 4,000-creature pool and
# a canvas up to 4K. The stack gets 1 MB rather than Emscripten's 64 KB: veredas has
# some large local variables, and Linux gives programs 8 MB without asking.
web:
	$(MAKE) PLATFORM=web MODE=release CC=emcc build/web/index.html

WEB_LDFLAGS = -sALLOW_MEMORY_GROWTH=0 -sINITIAL_MEMORY=128MB -sSTACK_SIZE=1MB

build/web/index.html: $(CORE_OBJ) $(GFX_OBJ) $(AUDIO_OBJ) $(WIN_OBJ) web/shell.html
	@mkdir -p build/web
	$(CC) $(CFLAGS) $(WEB_LDFLAGS) $(CORE_OBJ) $(GFX_OBJ) $(AUDIO_OBJ) $(WIN_OBJ) \
		--shell-file web/shell.html -o $@ $(SDL_LIBS) $(LDLIBS)

# Only this one file sees SDL's headers.
$(OUT)/window/platform_sdl.o: CFLAGS += $(SDL_CFLAGS)

# Runs both programs on SDL's dummy video driver: no screen needed.
test-window:
	$(MAKE) MODE=test run-window-smoke

run-window-smoke: $(TERM_PROGRAM) $(OUT)/veredas-window$(EXE)
	RUN='$(RUN)' sh tests/window_smoke.sh $(OUT)

$(OUT)/veredas: $(OBJ)
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

# -MMD also writes a .d file next to each object listing the headers the
# .c file included; -MP adds an empty rule per header so deleting one does
# not break the build. Including the .d files makes an object rebuild when
# any header it uses changes.
$(OUT)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# The pack's own files, compiled with the engine's flags and warnings.
$(OUT)/content/%.o: $(CONTENT)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# .incbin pastes files the compiler never sees, so -MMD does not list them.
$(OUT)/content/content_sounds.o: $(wildcard $(CONTENT)/audio/*.ogg)

$(OUT)/tests/brain_script.o: tests/brain_script.c | $(OUT)/tests
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# Each rule names the programs it builds ("static pattern rules": targets,
# then the pattern), so the two can never be confused. Two plain pattern rules
# that both matched wtest_ programs relied on make preferring the shorter
# stem, and the CI's make took the general one on 2026-11-18.
$(WTEST_BIN): $(OUT)/tests/%$(EXE): tests/%.c $(WTEST_OBJ) | $(OUT)/tests
	$(CC) $(CFLAGS) -MMD -MP $< $(WTEST_OBJ) -o $@ $(LDLIBS)

# One program per test file.
$(TEST_BIN) $(SLOW_BIN): $(OUT)/tests/%$(EXE): tests/%.c $(LIB_OBJ) $(TEST_SUPPORT_OBJ) | $(OUT)/tests
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) $(TEST_SUPPORT_OBJ) \
		-o $@ $(LDLIBS)

-include $(OBJ:.o=.d) $(GFX_OBJ:.o=.d) $(AUDIO_OBJ:.o=.d) $(WIN_OBJ:.o=.d) $(TEST_BIN:$(EXE)=.d) $(WTEST_BIN:$(EXE)=.d) $(SLOW_BIN:$(EXE)=.d) \
	$(TEST_SUPPORT_OBJ:.o=.d)

$(OUT)/tests:
	mkdir -p $@

test:
	$(MAKE) MODE=test run-tests

# Runs every test program, even after one fails, and fails if any did; then
# the art converter's rules (tests/test_art_tools.py, no Pillow needed) where
# python3 is installed.
run-tests: $(TEST_BIN) $(WTEST_BIN)
	@failed=0; \
	for t in $(TEST_BIN) $(WTEST_BIN); do $(RUN) ./$$t || failed=1; done; \
	if command -v python3 >/dev/null 2>&1; then \
		python3 tests/test_art_tools.py || failed=1; \
	else echo "test_art_tools.py skipped: no python3"; fi; \
	exit $$failed

# The threaded tests again under the thread checker, which is slower and
# cannot run with the memory checkers, so it has a build of its own.
THREAD_TESTS = $(OUT)/tests/test_lookthread$(EXE) $(OUT)/tests/test_preludethread$(EXE) \
	$(OUT)/tests/test_tickthread$(EXE)

test-threads:
	$(MAKE) MODE=tsan run-thread-tests

run-thread-tests: $(THREAD_TESTS)
	@failed=0; \
	for t in $(THREAD_TESTS); do $(RUN) ./$$t || failed=1; done; \
	exit $$failed

test-slow:
	$(MAKE) MODE=test run-slow-tests

run-slow-tests: $(SLOW_BIN)
	@failed=0; \
	for t in $(SLOW_BIN); do $(RUN) ./$$t || failed=1; done; \
	exit $$failed

# The measuring tool for balance runs: optimised, because a run is 20,000 ticks
# on a large world, and never part of "make test". It is one more program over
# the same objects as the tests, so it cannot run different rules from the real thing.
balance:
	$(MAKE) MODE=release $(RELEASE_OUT)/balance_report

$(OUT)/balance_report$(EXE): tests/balance_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The speed bar's tool: seconds per million creature-ticks on one headless world.
speed:
	$(MAKE) MODE=release $(RELEASE_OUT)/speed_report

$(OUT)/speed_report$(EXE): tests/speed_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The tick timer: how long one tick of a saved world takes, and one number for
# the world after every tick, to compare two builds tick for tick.
ticks:
	$(MAKE) MODE=release $(RELEASE_OUT)/tick_report

$(OUT)/tick_report$(EXE): tests/tick_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The hunting verdict's camera tool: the Documentary camera's picks on a
# headless world, by the window's rule.
snapshots:
	$(MAKE) MODE=release $(RELEASE_OUT)/snapshot_report

$(OUT)/snapshot_report$(EXE): tests/snapshot_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

camera:
	$(MAKE) MODE=release $(RELEASE_OUT)/camera_picks

$(OUT)/camera_picks$(EXE): tests/camera_picks.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# Where the land's hunters are lost as the room shrinks (rules 15).
hunters:
	$(MAKE) MODE=release $(RELEASE_OUT)/hunter_report

$(OUT)/hunter_report$(EXE): tests/hunter_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The follow help's paired measure (rules 15).
follow:
	$(MAKE) MODE=release $(RELEASE_OUT)/follow_report

$(OUT)/follow_report$(EXE): tests/follow_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The notice and run design's targets: how the animals round an attack behave.
alarm:
	$(MAKE) MODE=release $(RELEASE_OUT)/alarm_report

$(OUT)/alarm_report$(EXE): tests/alarm_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The longer fights plan's bars: how long fights last and how they end.
fight:
	$(MAKE) MODE=release $(RELEASE_OUT)/fight_report

$(OUT)/fight_report$(EXE): tests/fight_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The engaging animals plan, step 3: whether plant-eaters keep together.
herd:
	$(MAKE) MODE=release $(RELEASE_OUT)/herd_report

$(OUT)/herd_report$(EXE): tests/herd_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The goals that last plan (step 5): how long goals hold, how much animals walk.
goal:
	$(MAKE) MODE=release $(RELEASE_OUT)/goal_report

$(OUT)/goal_report$(EXE): tests/goal_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The steadier facing work: how often walking animals' drawn facing changes,
# and how much they zigzag on the grid.
facing:
	$(MAKE) MODE=release $(RELEASE_OUT)/facing_report

$(OUT)/facing_report$(EXE): tests/facing_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The same-species mating plan (slice 0): who has young with whom, by drawn
# animal and kinship, and how their young fare.
mating:
	$(MAKE) MODE=release $(RELEASE_OUT)/mating_report

$(OUT)/mating_report$(EXE): tests/mating_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The same-species plan (slice 4): how often the card's line, the life page's
# partners and the new-kind notice come up.
showing:
	$(MAKE) MODE=release $(RELEASE_OUT)/showing_report

$(OUT)/showing_report$(EXE): tests/showing_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The grudges plan (slice 0): how often a killed animal's young, once grown,
# come within reach of the killer.
grudge:
	$(MAKE) MODE=release $(RELEASE_OUT)/grudge_report

$(OUT)/grudge_report$(EXE): tests/grudge_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# The achievements (achieve.h): how often each would be earned.
achieve:
	$(MAKE) MODE=release $(RELEASE_OUT)/achieve_report

$(OUT)/achieve_report$(EXE): tests/achieve_report.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -MMD -MP $< $(LIB_OBJ) -o $@ $(LDLIBS)

# Where make install puts things: PREFIX is the usual setting, and DESTDIR
# (empty unless a packager sets it) goes in front of it, to build a package
# without touching the real system.
PREFIX ?= /usr/local

install: release
	install -d $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/share/doc/veredas
	install -m 755 $(RELEASE_OUT)/veredas $(DESTDIR)$(PREFIX)/bin/veredas
	install -m 644 veredas.conf.example $(DESTDIR)$(PREFIX)/share/doc/veredas/

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/veredas
	rm -f $(DESTDIR)$(PREFIX)/share/doc/veredas/veredas.conf.example
	-rmdir $(DESTDIR)$(PREFIX)/share/doc/veredas

# The Windows check on Linux, as the windows-latest CI job did it: cross-built,
# tested under wine, packaged as the zip players get and started from it
# (tools/check_windows.sh; the tools set themselves up on first use). With
# CONTENT=, the pack's build and the playtest kit's launcher.
check-windows:
	sh tools/check_windows.sh $(if $(CONTENT),--content $(CONTENT))

clean:
	rm -rf build

# Make deletes "intermediate" files it had to build on the way to something
# else; a bare .SECONDARY: keeps them, so objects survive between runs.
.SECONDARY:

.PHONY: all release balance speed ticks snapshots camera follow hunters alarm fight herd goal facing mating showing grudge achieve window web test-window run-window-smoke test run-tests test-threads run-thread-tests test-slow run-slow-tests install uninstall \
	check-windows clean
