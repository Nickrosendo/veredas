#!/bin/bash
# The window played like a person would, on a virtual screen: for a playtest
# by an agent (or anyone) on a machine with no display. It starts the real
# veredas-window under Xvfb, presses keys and clicks with xdotool, and takes
# screenshots with ImageMagick, so whoever runs it looks at the same pictures
# a player would see. docs/playtest.md says what to do and what to look for.
#
# Usage: bash tests/playtest.sh COMMAND [ARGS]
#   auto [SEED]          both modes, scripted (about 5 minutes): every
#                        screenshot and frame report in OUT/auto
#   start [OPTIONS]      a window to drive by hand, one at a time:
#       --sandbox        start in Sandbox (default Documentary)
#       --seed N         the world's seed (default 4)
#       --name NAME      names its screenshots and frame log (default play)
#       any other option is passed to veredas-window (--zoom far, ...)
#   key KEY...           presses keys, xdotool names: space Escape plus minus
#                        bracketleft bracketright period comma a-z 0-9 ...
#   click X Y            clicks the window at X, Y (the screen is 1280x720)
#   shot NAME            the whole screen to OUT/NAME.png; prints the path
#   crop NAME WxH+X+Y    part of the screen, e.g. the card: 160x400+1120+20
#   wait SECONDS         sleeps (for agents that cannot)
#   settle [SECONDS]     waits until the ancestors have stopped evolving and no
#                        skip is running (at most SECONDS, default 300): keys
#                        pressed before then are used up by those (see below)
#   report               how smooth it ran so far (tests/frame_report.sh)
#   stop                 closes the window and the virtual screen
#
# OUT is build/playtest (or $PLAYTEST_OUT). The program played is
# build/release-content/veredas-window when it exists (the paid art, built with
# make window MODE=release CONTENT=../veredas-content), else
# build/release/veredas-window (make window MODE=release); $VEREDAS_WINDOW
# names another. Needs Xvfb, xdotool and ImageMagick (import, montage):
#   apt-get install -y xvfb xdotool imagemagick
# Run from the repository's root.
# A build with sounds plays them to nobody, unless told to use another driver.
export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-dummy}"
set -u

OUT=${PLAYTEST_OUT:-build/playtest}
STATE=$OUT/state
DISPLAY_NUM=${PLAYTEST_DISPLAY:-:77}

die() { echo "playtest: $*" >&2; exit 2; }

program() {
    if [ -n "${VEREDAS_WINDOW:-}" ]; then
        echo "$VEREDAS_WINDOW"
    elif [ -x build/release-content/veredas-window ]; then
        echo build/release-content/veredas-window
    elif [ -x build/release/veredas-window ]; then
        echo build/release/veredas-window
    else
        die "no window program: make window MODE=release (add CONTENT=../veredas-content for the paid art)"
    fi
}

need_tools() {
    for t in Xvfb xdotool import; do
        command -v $t >/dev/null || die "$t is missing: apt-get install -y xvfb xdotool imagemagick"
    done
}

# The running window's state, written by start: display, pids, window id, name.
load_state() {
    [ -f "$STATE" ] || die "nothing running: bash tests/playtest.sh start first"
    # shellcheck disable=SC1090
    . "$STATE"
    export DISPLAY=$PT_DISPLAY
    kill -0 "$PT_GAME" 2>/dev/null || die "the window has closed (see $OUT/$PT_NAME.out)"
}

cmd_start() {
    need_tools
    local seed=4 name=play
    local args=()
    while [ $# -gt 0 ]; do
        case $1 in
        --seed) seed=$2; shift 2 ;;
        --name) name=$2; shift 2 ;;
        *) args+=("$1"); shift ;;
        esac
    done
    [ -f "$STATE" ] && die "one is running already: bash tests/playtest.sh stop first"
    local prog
    prog=$(program)
    mkdir -p "$OUT"
    Xvfb "$DISPLAY_NUM" -screen 0 1280x720x24 >/dev/null 2>&1 &
    local xvfb=$!
    sleep 2
    kill -0 $xvfb 2>/dev/null || die "Xvfb did not start on $DISPLAY_NUM (another on it? set PLAYTEST_DISPLAY)"
    export DISPLAY=$DISPLAY_NUM
    "$prog" --seed "$seed" --frame-log "$OUT/$name-frames.log" "${args[@]}" \
        >"$OUT/$name.out" 2>&1 &
    local game=$!
    local wid=""
    for _ in $(seq 1 30); do
        wid=$(xdotool search --pid $game 2>/dev/null | tail -1)
        [ -n "$wid" ] && break
        sleep 0.5
    done
    if [ -z "$wid" ]; then
        kill $game $xvfb 2>/dev/null
        die "no window appeared (see $OUT/$name.out)"
    fi
    printf 'PT_DISPLAY=%s\nPT_XVFB=%s\nPT_GAME=%s\nPT_WID=%s\nPT_NAME=%s\n' \
        "$DISPLAY_NUM" $xvfb $game "$wid" "$name" >"$STATE"
    sleep 2
    echo "started $prog (seed $seed) on $DISPLAY_NUM; screenshots in $OUT"
}

cmd_key() {
    load_state
    for k in "$@"; do
        xdotool key --window "$PT_WID" "$k"
        sleep 0.15
    done
}

cmd_click() {
    load_state
    [ $# -eq 2 ] || die "click X Y"
    xdotool mousemove --window "$PT_WID" "$1" "$2" click 1
}

cmd_shot() {
    load_state
    [ $# -eq 1 ] || die "shot NAME"
    import -window root "$OUT/$1.png"
    echo "$OUT/$1.png"
}

cmd_crop() {
    load_state
    [ $# -eq 2 ] || die "crop NAME WxH+X+Y"
    import -window root -crop "$2" +repage "$OUT/$1.png"
    echo "$OUT/$1.png"
}

cmd_report() {
    [ -f "$STATE" ] || die "nothing running"
    . "$STATE"
    sh tests/frame_report.sh "$OUT/$PT_NAME-frames.log" 200
}

# The window's frame log says whether the ancestors are still evolving: its
# prelude column is 1 while they are. Until they stop, any key only ends that
# phase (handle_key, src/window/window_main.c), so an x pressed then does not
# split. A skip has no column of its own, but it runs ticks in every frame,
# however slow the world, while a world at the speeds the auto pass uses has
# frames with none; while it runs every key but Escape does nothing, and
# Escape stops it and opens its summary, which the next key only closes.
# settle waits for frames that show neither. The log is written through a
# buffer of about 50 lines, so only frames at least 64 lines after the call
# count: they surely began after it. Then a summary may be open (a skip that
# ended by itself leaves one): Escape closes it, and does no harm if none is.
# A world run fast enough to tick in every frame looks like a skip here; then
# settle gives up after SECONDS and says so.
cmd_settle() {
    load_state
    local limit=${1:-300}
    local log=$OUT/$PT_NAME-frames.log
    local from end=$((SECONDS + limit))
    from=$(( $(wc -l <"$log") + 64 ))
    while [ $SECONDS -lt $end ]; do
        # The last 30 frames after from: none with the prelude, one or more
        # with no tick.
        if tail -n +"$from" "$log" | tail -n 30 | awk '
            { n++; if ($13 != 0) p = 1; if ($9 == 0) idle = 1 }
            END { exit !(n == 30 && !p && idle) }'; then
            return 0
        fi
        sleep 0.5
        kill -0 "$PT_GAME" 2>/dev/null || die "the window has closed (see $OUT/$PT_NAME.out)"
    done
    die "not settled after $limit s: the ancestors or a skip still running, the start screen open, or a speed that ticks every frame"
}

cmd_stop() {
    [ -f "$STATE" ] || { echo "nothing running"; return 0; }
    . "$STATE"
    # Twice: the first may only open the question about quitting (ask.h).
    kill "$PT_GAME" 2>/dev/null
    sleep 1
    kill "$PT_GAME" 2>/dev/null
    sleep 1
    kill "$PT_XVFB" 2>/dev/null
    rm -f "$STATE"
    echo "stopped; frame log in $OUT/$PT_NAME-frames.log"
}

# The scripted pass: what a first look by a player touches, in each mode.
cmd_auto() {
    local seed=${1:-4}
    local base=$OUT
    OUT=$base/auto
    STATE=$OUT/state
    mkdir -p "$OUT"
    rm -f "$OUT"/*.png

    # Documentary: the camera picks; zoom, the life story, the levels, the
    # notices.
    cmd_start --seed "$seed" --name doc --fps
    k() { cmd_key "$@"; }
    s() { cmd_shot "doc-$1" >/dev/null; }
    sleep 6; s 01-start
    sleep 15; s 02-running
    k plus plus plus; sleep 15; s 03-faster
    k bracketright; sleep 6; s 04-close
    k bracketleft bracketleft bracketleft; sleep 6; s 05-far
    k bracketright l; sleep 3; s 06-life-story; k l
    k period; sleep 4; s 07-underwater; k comma comma; sleep 4; s 08-sky; k period
    k e; sleep 2; s 09-notices; k Escape
    sleep 20; s 10-end
    cmd_report >"$OUT/doc-report.txt"
    cmd_stop >/dev/null

    # Sandbox: the start screen, weather, a skip, a split; a gift needs a
    # creature clicked, which only someone looking can do (start ... --sandbox).
    cmd_start --seed "$seed" --name sandbox --sandbox --fps
    s() { cmd_shot "sandbox-$1" >/dev/null; }
    sleep 6; s 01-start-screen; k Escape; sleep 1
    sleep 15; s 02-running
    k plus plus plus; sleep 15; s 03-faster
    k w; sleep 1; s 04-weather-menu; k 2; sleep 12; s 05-weather
    # The 5-year skip takes 40 s to a minute or more since rules 14. An x
    # pressed while it runs, or into its summary, is used up and v finds one
    # world, so settle waits for it to end; Escape then closes the summary.
    k k; sleep 1; s 06-skip-menu; k 2; sleep 3; s 07-skipping
    cmd_settle; sleep 1; s 08-after-skip
    k Escape; k x; sleep 15; k v; sleep 3; s 09-compare; k Escape
    sleep 10; s 10-end
    cmd_report >"$OUT/sandbox-report.txt"
    cmd_stop >/dev/null

    if command -v montage >/dev/null; then
        montage "$OUT"/doc-*.png -tile 4x -geometry 640x360+4+4 "$OUT/doc-sheet.png"
        montage "$OUT"/sandbox-*.png -tile 4x -geometry 640x360+4+4 "$OUT/sandbox-sheet.png"
    fi
    echo "screenshots, contact sheets and frame reports in $OUT:"
    ls "$OUT"
    echo "== Documentary"; head -3 "$OUT/doc-report.txt"
    echo "== Sandbox"; head -3 "$OUT/sandbox-report.txt"
}

[ $# -ge 1 ] || die "usage: bash tests/playtest.sh auto|start|key|click|shot|crop|wait|settle|report|stop"
command=$1
shift
case $command in
auto) cmd_auto "$@" ;;
start) cmd_start "$@" ;;
key) cmd_key "$@" ;;
click) cmd_click "$@" ;;
shot) cmd_shot "$@" ;;
crop) cmd_crop "$@" ;;
wait) sleep "${1:-1}" ;;
settle) cmd_settle "$@" ;;
report) cmd_report ;;
stop) cmd_stop ;;
*) die "unknown command $command" ;;
esac
