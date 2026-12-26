#!/bin/sh
# Runs the window program on SDL's dummy video driver, which needs no screen.
# Usage: tests/window_smoke.sh build/test
OUT=$1
export SDL_VIDEODRIVER=dummy
# And nothing the tests start may play through the speakers.
export SDL_AUDIODRIVER=dummy
# SDL's drivers keep some memory on purpose, for the life of the program; the
# leak checker would report that as ours. Bad accesses are still caught.
export ASAN_OPTIONS=detect_leaks=0
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
failed=0

# Cross-built for Windows on Linux (make check-windows): RUN names the program
# that starts a Windows program here (wine). A stand-in veredas-window in the
# temporary folder starts the .exe through it, so every line below runs as is.
if [ -n "$RUN" ]; then
    exe="$(cd "$OUT" && pwd)/veredas-window.exe"
    mkdir "$TMP/run"
    printf '#!/bin/sh\nexec %s "%s" "$@"\n' "$RUN" "$exe" >"$TMP/run/veredas-window"
    chmod +x "$TMP/run/veredas-window"
    OUT=$TMP/run
fi

# True when two files hold the same bytes. cksum, not cmp: Windows' MSYS2 has
# coreutils (cksum) but not diffutils (cmp). Read from stdin, so the file's
# name is not part of the line.
same_file() {
    [ "$(cksum <"$1")" = "$(cksum <"$2")" ]
}

fail() {
    echo "window_smoke: FAILED: $1" >&2
    failed=1
}

# Windows has no terminal program, so the checks against it have a stand-in.
if [ -x "$OUT/veredas" ]; then
    HAVE_VEREDAS=1
else
    HAVE_VEREDAS=0
fi

# 1. The window's own path gives the same world as a plain run. Without one to
# compare with: the same world as a second run of itself.
window=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 --checksum)
if [ $HAVE_VEREDAS -eq 1 ]; then
    plain=$("$OUT/veredas" --once --seed 3 --size 64x32 --ticks 500 --checksum | grep '^checksum')
else
    plain=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 --checksum)
fi
[ -n "$window" ] && [ "$window" = "$plain" ] ||
    fail "checksums differ: window '$window', plain '$plain'"

# 2. Quitting saves, by the same path as the window's X button. Twice, because
# replacing an existing file is what Windows does differently.
for attempt in 1 2; do
    "$OUT/veredas-window" --seed 3 --size 64x32 --frames 10 --save "$TMP/w.save" ||
        fail "the run with --save failed (attempt $attempt)"
done
if [ $HAVE_VEREDAS -eq 1 ]; then
    "$OUT/veredas" --load "$TMP/w.save" --once --ticks 0 >/dev/null ||
        fail "the saved world did not load"
else
    "$OUT/veredas-window" --load "$TMP/w.save" --frames 1 >/dev/null ||
        fail "the saved world did not load"
fi

# 3. --once is refused, with the command-line mistake exit code.
"$OUT/veredas-window" --once >/dev/null 2>&1
[ $? -eq 2 ] || fail "--once was not refused with exit code 2"

# 4. And the terminal program refuses the window's options.
if [ $HAVE_VEREDAS -eq 1 ]; then
    "$OUT/veredas" --frames 5 >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --frames"
fi

# 5. Every zoom step draws, and writes a picture of the right size.
for zoom in close normal far world; do
    "$OUT/veredas-window" --seed 3 --size 64x32 --frames 5 --zoom "$zoom" \
        --screenshot "$TMP/$zoom.ppm" || fail "the run at $zoom failed"
    [ "$(head -c 16 "$TMP/$zoom.ppm" | tr '\n' ' ')" = "P6 1280 720 255 " ] ||
        fail "the screenshot at $zoom has the wrong header"
done
"$OUT/veredas-window" --zoom sideways >/dev/null 2>&1
[ $? -eq 2 ] || fail "a bad --zoom was not refused"

# 5b. --window sets the size the picture is drawn at (the store page wants
# 1920x1080), and only the picture: the world is the same as at 1280x720.
small=$("$OUT/veredas-window" --seed 3 --size 64x32 --frames 50 --checksum)
big=$("$OUT/veredas-window" --seed 3 --size 64x32 --frames 50 --checksum \
    --window 1920x1080 --screenshot "$TMP/full_hd.ppm") ||
    fail "the run at 1920x1080 failed"
[ "$(head -c 17 "$TMP/full_hd.ppm" | tr '\n' ' ')" = "P6 1920 1080 255 " ] ||
    fail "the 1920x1080 screenshot has the wrong header"
[ "$small" = "$big" ] || fail "--window changed the world"
"$OUT/veredas-window" --window 1920 >/dev/null 2>&1
[ $? -eq 2 ] || fail "a bad --window was not refused"
if [ $HAVE_VEREDAS -eq 1 ]; then
    "$OUT/veredas" --window 1920x1080 >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --window"
fi

# 5c. A --frames run moves its clock a fixed thirtieth of a second a frame, so
# the same command draws the same picture, byte for byte: bodies, water and all.
for run in a b; do
    "$OUT/veredas-window" --seed 3 --size 64x32 --frames 60 --zoom close \
        --screenshot "$TMP/same_$run.ppm" || fail "the run for the same picture failed"
done
same_file "$TMP/same_a.ppm" "$TMP/same_b.ppm" || fail "the same run drew two pictures"

# 5d. --until giant goes on after --frames until a giant is announced, then
# follows it and stops: the frame is printed, the same on a second run, and so is
# the picture. A young world announces one soon (frame 375 here).
for run in a b; do
    "$OUT/veredas-window" --seed 3 --size 64x32 --ancestors 1 --frames 10 \
        --until giant --screenshot "$TMP/giant_$run.ppm" >"$TMP/giant_$run.txt" ||
        fail "the --until giant run failed"
done
grep -q '^until frame [0-9]*$' "$TMP/giant_a.txt" ||
    fail "--until giant printed no frame"
same_file "$TMP/giant_a.txt" "$TMP/giant_b.txt" &&
    same_file "$TMP/giant_a.ppm" "$TMP/giant_b.ppm" ||
    fail "--until giant stopped differently the second time"
"$OUT/veredas-window" --frames 5 --until sunrise >/dev/null 2>&1
[ $? -eq 2 ] || fail "a bad --until was not refused"
"$OUT/veredas-window" --frames 5 --until fight:unicorn >/dev/null 2>&1
[ $? -eq 2 ] || fail "--until with an unknown species was not refused"
"$OUT/veredas-window" --frames 5 --until giant:wolf >/dev/null 2>&1
[ $? -eq 2 ] || fail "--until giant with a species was not refused"
"$OUT/veredas-window" --until giant >/dev/null 2>&1
[ $? -eq 2 ] || fail "--until without --frames was not refused"
if [ $HAVE_VEREDAS -eq 1 ]; then
    "$OUT/veredas" --until giant >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --until"
fi

# 5e. --record writes every frame of a --frames run, PPM after PPM, for a video
# tool: three frames at 320x180 are three headers and three pictures' bytes,
# the same both times; without --frames it is refused, and so by veredas.
for run in a b; do
    "$OUT/veredas-window" --seed 3 --size 64x32 --frames 3 --window 320x180 \
        --record "$TMP/clip_$run.ppms" || fail "the --record run failed"
done
frame_bytes=$((15 + 320 * 180 * 3)) # the header "P6\n320 180\n255\n" is 15 bytes
[ "$(wc -c <"$TMP/clip_a.ppms")" -eq $((3 * frame_bytes)) ] ||
    fail "--record did not write three whole frames"
same_file "$TMP/clip_a.ppms" "$TMP/clip_b.ppms" ||
    fail "--record wrote two different clips"
# --after goes on that many frames past --until's moment: the giant run above
# stops on the moment; with --after 4 the clip holds 4 frames more than the
# frame it printed, and without --until --after is refused.
"$OUT/veredas-window" --seed 3 --size 64x32 --ancestors 1 --frames 10 \
    --window 320x180 --until giant --after 4 --record "$TMP/after.ppms" \
    >"$TMP/after.txt" || fail "the --after run failed"
moment=$(sed -n 's/^until frame //p' "$TMP/after.txt")
[ -n "$moment" ] || fail "--after: --until printed no frame"
[ "$(wc -c <"$TMP/after.ppms")" -eq $(((moment + 4) * frame_bytes)) ] ||
    fail "--after did not go on 4 frames past the moment"
"$OUT/veredas-window" --frames 5 --after 4 >/dev/null 2>&1
[ $? -eq 2 ] || fail "--after without --until was not refused"
"$OUT/veredas-window" --record "$TMP/live.ppms" >/dev/null 2>&1
[ $? -eq 2 ] || fail "--record without --frames was not refused"
if [ $HAVE_VEREDAS -eq 1 ]; then
    "$OUT/veredas" --record "$TMP/x.ppms" >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --record"
fi

# 6. A world that dies. A small world has too few founders to last: all six seeds
# tried at 40x20 were empty by tick 5,000. The world stops on the tick it ended,
# so more frames must not change it, and its save loads to the same dead world.
# Under rules 5 (2026-11-23) seed 1 lives longer: on Linux it ends between
# frames 3,500 and 4,000 (it ended before 2,500 under rules 4), and on Windows,
# whose maths rounds differently, it was still alive at 3,000. 5,000 leaves room.
# Under soaring (2026-12-09) seed 1 lasts past tick 20,000 (one plant-eater
# lives on), so the dying world is seed 6, empty by tick 1,113 (frame ~280) on
# Linux; seeds 4 and 2 end at ticks 5,928 and 18,983.
dead_a=$("$OUT/veredas-window" --seed 6 --size 40x20 --speed 120 --frames 5000 \
    --save "$TMP/dead.save" --screenshot "$TMP/dead.ppm" --checksum) ||
    fail "the dying world's run failed"
dead_b=$("$OUT/veredas-window" --seed 6 --size 40x20 --speed 120 --frames 6000 --checksum) ||
    fail "the longer dying world's run failed"
[ -n "$dead_a" ] && [ "$dead_a" = "$dead_b" ] ||
    fail "a dead world went on changing: '$dead_a', then '$dead_b'"
dead_c=$("$OUT/veredas-window" --load "$TMP/dead.save" --frames 3 --checksum) ||
    fail "the dead save did not load"
[ "$dead_a" = "$dead_c" ] ||
    fail "the dead save came back different: '$dead_a', then '$dead_c'"
if [ $HAVE_VEREDAS -eq 1 ]; then
    text=$("$OUT/veredas" --load "$TMP/dead.save" --once --ticks 100 | tail -6)
    [ $? -eq 0 ] || fail "--once on a dead world did not exit 0"
    case "$text" in
    *"game over"*"last creature died"*"most alive"*"oldest"*"largest"*) ;;
    *) fail "--once did not print the game over lines: $text" ;;
    esac
fi

# 7. The life story page and jumping to a giant are only looking, but for the
# follow help (rules 15): j follows the giant, a follow is an action in the
# world's log, and the one followed is quietly helped. With the help off,
# pressing l, j, Esc and l again leaves the world exactly as a run without
# keys; with it on (the default), j changes the world. Each run's keys come in
# its last frames, so the screenshot shows the page open.
printf 'follow_help = 0\n' > "$TMP/no_help.conf"
unhelped=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 \
    --config "$TMP/no_help.conf" --checksum) ||
    fail "the run without the follow help failed"
keyed=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 \
    --config "$TMP/no_help.conf" --keys "ljlj" --screenshot "$TMP/page.ppm" \
    --checksum) ||
    fail "the run with --keys failed"
[ -n "$keyed" ] && [ "$keyed" = "$unhelped" ] ||
    fail "pressing l and j changed the world: '$keyed' against '$unhelped'"
helped=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 \
    --keys "ljlj" --checksum) ||
    fail "the run with --keys and the follow help failed"
[ -n "$helped" ] && [ "$helped" != "$window" ] ||
    fail "following with the help on left the world unchanged: '$helped'"
[ "$(head -c 16 "$TMP/page.ppm" | tr '\n' ' ')" = "P6 1280 720 255 " ] ||
    fail "the screenshot with the page open has the wrong header"
if [ $HAVE_VEREDAS -eq 1 ]; then
    "$OUT/veredas" --keys l >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --keys"
fi

# 8. The frames-a-second counter (--fps) is only looking, and in a --frames run
# it counts on the fixed clock, so two runs draw the very same picture.
for take in 1 2; do
    shown=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 \
        --fps --screenshot "$TMP/fps$take.ppm" --checksum) ||
        fail "the run with the counter on failed"
    [ -n "$shown" ] && [ "$shown" = "$window" ] ||
        fail "the counter changed the world: '$shown' against '$window'"
done
same_file "$TMP/fps1.ppm" "$TMP/fps2.ppm" ||
    fail "two runs with the counter on drew different pictures"
"$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 \
    --screenshot "$TMP/nofps.ppm" >/dev/null || fail "the run without the counter failed"
same_file "$TMP/fps1.ppm" "$TMP/nofps.ppm" &&
    fail "--fps drew nothing: the picture is the same as without it"

# 8a. F3 (the character 3 in --keys) shows the counter: the same world, and the
# very picture of --fps; with --fps it hides it again, the picture without it.
f3=$(printf '\003')
shown=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 \
    --keys "$f3" --screenshot "$TMP/f3.ppm" --checksum) || fail "the run with F3 failed"
[ -n "$shown" ] && [ "$shown" = "$window" ] ||
    fail "F3 changed the world: '$shown' against '$window'"
same_file "$TMP/f3.ppm" "$TMP/fps1.ppm" ||
    fail "F3 drew another picture than --fps"
"$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 --fps \
    --keys "$f3" --screenshot "$TMP/f3off.ppm" >/dev/null || fail "the run with --fps and F3 failed"
same_file "$TMP/f3off.ppm" "$TMP/nofps.ppm" ||
    fail "F3 after --fps did not hide the counter"

# 8b. The keys of the debugging views taken away on 2026-12-20 (a the skeletons,
# b the species lab, p its parts, and the lab's 1 to 6) do nothing: the same
# world and the very same picture as a run without keys. b and p are the sound's
# since 2026-12-24, in a build that has sounds (a content pack); the public
# build has none, and there they still do nothing.
if "$OUT/veredas-window" --seed 3 --size 64x32 --frames 5 --keys p --hits |
    grep -q ' 3200$'; then # the sound box's close button
    HAVE_SOUND=1
    freed_keys="aA123456"
else
    HAVE_SOUND=0
    freed_keys="aAbBpP123456b"
fi
freed=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 \
    --keys "$freed_keys" --screenshot "$TMP/freed.ppm" --checksum) ||
    fail "the run with the freed keys failed"
[ -n "$freed" ] && [ "$freed" = "$window" ] ||
    fail "a freed key changed the world: '$freed' against '$window'"
same_file "$TMP/freed.ppm" "$TMP/nofps.ppm" ||
    fail "a freed key ($freed_keys) changed the picture"

# 8c. The level keys only look too: > goes under the water, a picture of its
# own and the same world; > then < comes back to the very picture of the
# surface (the ground kept between frames knows which level it shows). That
# last check runs paused: running, the one frame drawn underwater kicks up no
# dust, so a puff can be missing from the picture after.
under=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 500 \
    --keys ">" --screenshot "$TMP/under.ppm" --checksum) || fail "the run underwater failed"
[ -n "$under" ] && [ "$under" = "$window" ] ||
    fail "going underwater changed the world: '$under' against '$window'"
same_file "$TMP/under.ppm" "$TMP/nofps.ppm" &&
    fail "> drew nothing new: the picture is the surface's"
"$OUT/veredas-window" --seed 3 --size 64x32 --frames 500 --paused \
    --screenshot "$TMP/still.ppm" >/dev/null || fail "the paused run failed"
"$OUT/veredas-window" --seed 3 --size 64x32 --frames 500 --paused \
    --keys "><" --screenshot "$TMP/back.ppm" >/dev/null || fail "the run down and up failed"
same_file "$TMP/back.ppm" "$TMP/still.ppm" ||
    fail "down and back up did not draw the surface as before"

# 9. --paused only looks: the world stays at tick 0, and the terminal program
# refuses the option.
paused=$("$OUT/veredas-window" --seed 3 --size 64x32 --frames 50 --paused --checksum) ||
    fail "the run with --paused failed"
if [ $HAVE_VEREDAS -eq 1 ]; then
    zero=$("$OUT/veredas" --once --seed 3 --size 64x32 --ticks 0 --checksum | grep '^checksum')
    "$OUT/veredas" --paused >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --paused"
    "$OUT/veredas" --no-art >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --no-art"
    "$OUT/veredas" --fps >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --fps"
else
    zero=$("$OUT/veredas-window" --seed 3 --size 64x32 --frames 1 --paused --checksum)
fi
[ -n "$paused" ] && [ "$paused" = "$zero" ] ||
    fail "--paused did not stay at tick 0: '$paused' against '$zero'"

# 10. A world code opens the same world: c prints the code after a year of
# ancestors (paused, so the world stays at that tick), and --code, given the
# code alone or inside a link to the browser page, replays it to the same
# fingerprint. A text that is not a code, and --code with --load, are refused.
copied=$("$OUT/veredas-window" --seed 5 --size 64x32 --ancestors 1 --paused \
    --frames 3 --keys c --checksum) || fail "the run that copies a code failed"
code=$(echo "$copied" | sed -n 's/^world code: //p')
want=$(echo "$copied" | grep '^checksum')
[ -n "$code" ] || fail "c printed no world code"
for given in "$code" "https://example.org/veredas/?seed=9&code=$code#top"; do
    got=$("$OUT/veredas-window" --code "$given" --paused --frames 3 --checksum)
    [ -n "$want" ] && [ "$got" = "$want" ] ||
        fail "--code opened another world: '$got' against '$want'"
done
"$OUT/veredas-window" --code hello --frames 1 >/dev/null 2>&1
[ $? -eq 2 ] || fail "a --code that is not a code was not refused"
"$OUT/veredas-window" --code "$code" --load "$TMP/w.save" --frames 1 >/dev/null 2>&1
[ $? -eq 2 ] || fail "--code with --load was not refused"

# 11. --playlog writes the sitting's record on leaving: keys counted, the
# Sandbox reached, no button clicked (--keys are keys, not buttons); and the
# terminal program refuses it.
"$OUT/veredas-window" --seed 3 --size 64x32 --frames 20 --keys "mgg" \
    --playlog "$TMP/play.txt" >/dev/null || fail "the run with --playlog failed"
grep -q '^key g 2$' "$TMP/play.txt" && grep -q '^key m 1$' "$TMP/play.txt" &&
    ! grep -q '^first_sandbox_second -1$' "$TMP/play.txt" &&
    grep -q '^button other 0$' "$TMP/play.txt" && ! grep -q '^button g' "$TMP/play.txt" &&
    grep -q '^version ' "$TMP/play.txt" && grep -q '^first_verb_second -1$' "$TMP/play.txt" ||
    fail "the playlog is not as expected: $(tr '\n' '|' < "$TMP/play.txt")"
# A verb: m, then w 1 starts a drought; and x splits the world. Both are
# counted, with the moment each was first done.
"$OUT/veredas-window" --seed 3 --size 64x32 --frames 30 --keys "mw1x" \
    --playlog "$TMP/verb.txt" >/dev/null || fail "the run with a verb failed"
grep -q '^verb weather 1 ' "$TMP/verb.txt" && grep -q '^verb split 1 ' "$TMP/verb.txt" &&
    ! grep -q '^first_verb_second -1$' "$TMP/verb.txt" ||
    fail "the playlog missed the verbs: $(tr '\n' '|' < "$TMP/verb.txt")"
if [ $HAVE_VEREDAS -eq 1 ]; then
    "$OUT/veredas" --playlog "$TMP/x.txt" >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --playlog"
fi

# 12. Every page drawn over the map has a close button at its top right, and
# the world panel's lines are buttons. At 1280x720 the map is x 0-1119 and
# y 24-695; a page is inset 8 pixels, so its 16-pixel x sits 2 pixels inside
# its corner, at (1094, 34). --hits prints "hit x y w h key" per button.
# Keys: 3001 follow the top hunter, 3020 close the story, 3021 the notices,
# 3022 the comparison, 3023 the key list (ui.h).
hits() {
    "$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --hits "$@"
}
hits --frames 20 | grep -q '^hit 1120 120 160 16 3001$' ||
    fail "the panel's top hunter line is not a button"
hits --frames 20 --keys l | grep -q '^hit 1094 34 16 16 3020$' ||
    fail "the story page has no close button at its top right"
hits --frames 20 --keys '?' | grep -q '^hit 1094 34 16 16 3023$' ||
    fail "the key list has no close button at its top right"
# Sandbox opens on its setup screen: Escape keeps the world, x splits it.
hits --frames 20 --sandbox --keys "$(printf '\033')xv" | grep -q '^hit [0-9]* [0-9]* 16 16 3022$' ||
    fail "the comparison has no close button"
hits --frames 3000 --speed 120 --keys e | grep -q '^hit 1094 34 16 16 3021$' ||
    fail "the notice list has no close button at its top right"
# While following (l opens the most notable life, j follows it, Esc closes
# the page), the panel is the animal's card: story (l, 108) and, in Sandbox,
# give trait (g, 103) are buttons on it, right of the map's 1120 pixels.
esc=$(printf '\033')
card=$(hits --frames 500 --sandbox --keys "${esc}lj${esc}~")
echo "$card" | grep -q '^hit 11[2-9][0-9] [0-9]* [0-9]* 20 108$' &&
    echo "$card" | grep -q '^hit 1[12][0-9][0-9] [0-9]* [0-9]* 20 103$' ||
    fail "the card has no story or give trait button"
if [ $HAVE_VEREDAS -eq 1 ]; then
    "$OUT/veredas" --hits >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --hits"
fi

# 13. Continue in the live map. Scripted frames finish the ancestors before
# drawing, so the startup button and menu clicks are checked interactively.
# With a world to lose, d asks first and Enter opens the save (17, below).
enter=$(printf '\r')
data="$TMP/continue profile"
saves_dir="$data/veredas/saves"
continue_window() {
    XDG_DATA_HOME="$data" APPDATA="$data" "$OUT/veredas-window" \
        --size 64x32 --frames 20 --checksum "$@"
}
control=$(continue_window --seed 3 --speed 30) || fail "Continue control failed"
empty=$(continue_window --seed 3 --speed 30 --keys d) || fail "empty Continue failed"
[ -n "$control" ] && [ "$empty" = "$control" ] ||
    fail "Continue without a save changed the running world"
continue_window --seed 3 --keys "sd${enter}++--" >/dev/null || fail "s then d failed"
saves=$(ls "$saves_dir" 2>/dev/null | grep -c '^world-.*\.save$')
[ "$saves" = 1 ] || fail "s made $saves saves in the saves folder, not 1"

# Dated fixtures are isolated from the timestamped save above.
data="$TMP/dated profile"
saves_dir="$data/veredas/saves"
mkdir -p "$saves_dir" || fail "could not create the isolated saves folder"
older="$saves_dir/world-2026-01-01-000000.save"
newer="$saves_dir/world-2026-12-15-160000.save"
old_sum=$(continue_window --seed 4 --speed 30 --save "$older") || fail "older fixture failed"
new_sum=$(continue_window --seed 5 --speed 30 --save "$newer") || fail "newer fixture failed"

loaded=$(continue_window --seed 3 --paused --keys "d${enter}") || fail "latest Continue failed"
[ -n "$new_sum" ] && [ "$old_sum" != "$new_sum" ] && [ "$loaded" = "$new_sum" ] ||
    fail "Continue did not load the newest dated file"
explicit="$TMP/explicit save.save"
cp "$older" "$explicit" || fail "could not copy the explicit fixture"
loaded=$(continue_window --seed 3 --paused --save "$explicit" --keys "D${enter}") ||
    fail "explicit Continue failed"
[ -n "$old_sum" ] && [ "$loaded" = "$old_sum" ] && same_file "$older" "$explicit" ||
    fail "Continue did not use the explicit path without changing the saved world"

loaded=$(continue_window --seed 3 --paused --sandbox --keys d) ||
    fail "Continue with Sandbox setup open failed"
initial=$(continue_window --seed 3 --paused) || fail "paused control failed"
[ -n "$initial" ] && [ "$loaded" = "$initial" ] ||
    fail "Continue loaded a world through the Sandbox setup"

printf 'invalid save' > "$saves_dir/world-2027-01-01-000000.save"
kept=$(continue_window --seed 3 --speed 30 --keys ld --hits) ||
    fail "invalid Continue failed"
loaded=$(printf '%s\n' "$kept" | grep '^checksum')
[ -n "$control" ] && [ "$loaded" = "$control" ] ||
    fail "Continue failed to preserve the running world when the newest save was invalid"
printf '%s\n' "$kept" | grep -q '^hit .* 3020$' ||
    fail "Continue closed the current Story on a failed read"

# 14. The watch comes back with the world (the attachment plan's restore):
# s and --save on leaving write the viewing details beside the world
# (<save>.view), and --load at startup and Continue in place both put them
# back before any input: the same animal, origin, mode, Story, pause, speed
# and stars, on the same tick and the same world. The zoom and level are left
# out of the comparison: a fade under way is saved as where it was going.
# --hits ends with a "watch" line saying whom the window watches.
watched() {
    "$OUT/veredas-window" --checksum --hits "$@" | grep -v '^hit '
}
core() {
    printf '%s\n' "$1" | grep '^watch' | sed 's/ zoom [0-9-]* level [0-9-]* held [01]//'
}
sum_of() {
    printf '%s\n' "$1" | grep '^checksum'
}
saved=$(watched --size 64x32 --seed 3 --speed 30 --frames 300 --keys "lj " --save "$TMP/watch.save") ||
    fail "the run that saves a watch failed"
[ -f "$TMP/watch.save.view" ] || fail "--save wrote no viewing details beside the world"
case "$(core "$saved")" in
*"following -1"* | *"story -1"* | *"paused 0"* | "")
    fail "the watch fixture is not following, with its Story open and paused: $saved" ;;
esac
fresh=$(watched --load "$TMP/watch.save" --frames 3) || fail "--load of a watch failed"
[ -n "$(core "$fresh")" ] && [ "$(core "$fresh")" = "$(core "$saved")" ] &&
    [ "$(sum_of "$fresh")" = "$(sum_of "$saved")" ] ||
    fail "--load did not bring the watch back: '$saved', then '$fresh'"
cp "$TMP/watch.save" "$TMP/in place.save" && cp "$TMP/watch.save.view" "$TMP/in place.save.view" ||
    fail "could not copy the watch fixture"
placed=$(watched --size 64x32 --seed 5 --speed 30 --frames 20 --save "$TMP/in place.save" --keys "D${enter}~") ||
    fail "Continue in place of a watch failed"
[ "$(core "$placed")" = "$(core "$fresh")" ] && [ "$(sum_of "$placed")" = "$(sum_of "$saved")" ] ||
    fail "Continue in place and --load differ: '$placed', then '$fresh'"

# A running round trip: the followed animal is kept, so the world goes on as
# if never saved. The control is the terminal program, which plays the
# world's own follow log: 100 ticks on, both are the same world. Without its
# viewing details the window lets go, as a world on its own always has.
"$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 300 --keys "lj" \
    --save "$TMP/running.save" >/dev/null || fail "the running watch fixture failed"
later=$(watched --load "$TMP/running.save" --frames 100) || fail "the running reload failed"
printf '%s\n' "$later" | grep -q '^watch tick 400 following [0-9]' ||
    fail "the running reload did not keep following for 100 ticks: $later"
if [ $HAVE_VEREDAS -eq 1 ]; then
    played=$("$OUT/veredas" --load "$TMP/running.save" --once --ticks 100 --checksum |
        grep '^checksum')
    [ -n "$played" ] && [ "$(sum_of "$later")" = "$played" ] ||
        fail "the restored follow changed the world: '$later' against '$played'"
fi
cp "$TMP/running.save" "$TMP/alone.save" || fail "could not copy the running fixture"
alone=$(watched --load "$TMP/alone.save" --frames 3) || fail "the world-only load failed"
printf '%s\n' "$alone" | grep -q '^watch .* following -1 ' ||
    fail "a world without viewing details followed someone: $alone"

# Damaged details, or another world's, load the world with a fresh view.
cp "$TMP/watch.save" "$TMP/damaged.save" && printf 'VEREDASW broken' > "$TMP/damaged.save.view"
damaged=$(watched --load "$TMP/damaged.save" --frames 3) || fail "the damaged load failed"
printf '%s\n' "$damaged" | grep -q '^watch .* following -1 .* story -1 ' &&
    [ "$(sum_of "$damaged")" = "$(sum_of "$saved")" ] ||
    fail "damaged viewing details were used, or changed the world: $damaged"
cp "$TMP/watch.save" "$TMP/other.save" && cp "$TMP/running.save.view" "$TMP/other.save.view"
other=$(watched --load "$TMP/other.save" --frames 3) || fail "the mismatched load failed"
printf '%s\n' "$other" | grep -q '^watch .* following -1 .* story -1 ' ||
    fail "another world's viewing details were used: $other"

# A death the player was deciding about comes back as the same decision: the
# card with its children and the dead animal's Story, time held on the same
# tick. Seed 6 empties quickly; the animal followed there has id 0, a legal id.
"$OUT/veredas-window" --seed 6 --size 40x20 --speed 30 --frames 100 --keys "lj" \
    --save "$TMP/death.save" >/dev/null || fail "the death fixture failed"
# The Story open as it dies gives way to the large card (2026-12-23).
stood=$("$OUT/veredas-window" --load "$TMP/death.save" --speed 120 --frames 400 --hits) ||
    fail "the run to a death with its Story open failed"
printf '%s\n' "$stood" | grep -q '^watch .* following -1 .* story -1 death 0 ' &&
    printf '%s\n' "$stood" | grep -q '^hit [0-9]* [0-9]* 520 [0-9]* 3010$' ||
    fail "an open Story kept the large death card away: $stood"
# l on that card opens the dead animal's Story, which is saved with it.
died=$("$OUT/veredas-window" --load "$TMP/death.save" --speed 120 --frames 400 --keys "l" \
    --save "$TMP/death.save" --checksum --hits) || fail "the run to the death failed"
again=$("$OUT/veredas-window" --load "$TMP/death.save" --frames 3 --checksum --hits) ||
    fail "the load of a death failed"
printf '%s\n' "$died" | grep -q '^watch .* following -1 .* story 0 death 0 ' &&
    [ "$(core "$again")" = "$(core "$died")" ] && [ "$(sum_of "$again")" = "$(sum_of "$died")" ] &&
    printf '%s\n' "$again" | grep -q '^hit .* 3050$' ||
    fail "the death card did not come back: '$died', then '$again'"
# With Story closed the card stands over the map, the large one (2026-12-22):
# the whole card a block 520 wide (no click goes through), Follow the child
# (3050), all children (3041) and Back to world (3042) inside it.
esc0=$(printf '\033')
"$OUT/veredas-window" --seed 6 --size 40x20 --speed 30 --frames 100 --keys "lj$esc0" \
    --save "$TMP/card.save" >/dev/null || fail "the death card fixture failed"
card=$("$OUT/veredas-window" --load "$TMP/card.save" --speed 120 --frames 400 --hits) ||
    fail "the run to the death card failed"
printf '%s\n' "$card" | grep -q '^watch .* following -1 .* story -1 death 0 ' &&
    printf '%s\n' "$card" | grep -q '^hit [0-9]* [0-9]* 520 [0-9]* 3010$' &&
    printf '%s\n' "$card" | grep -q '^hit .* 3050$' &&
    printf '%s\n' "$card" | grep -q '^hit .* 3042$' ||
    fail "the large death card is not over the map: $card"

# Sandbox comes back as Sandbox, and --paused on the command line wins.
esc=$(printf '\033')
boxed=$(watched --size 64x32 --seed 3 --speed 30 --frames 300 --sandbox --keys "${esc}lj" \
    --save "$TMP/box.save") || fail "the Sandbox watch fixture failed"
reboxed=$(watched --load "$TMP/box.save" --frames 3 --paused) || fail "the Sandbox load failed"
printf '%s\n' "$reboxed" | grep -q '^watch .* mode sandbox .* paused 1 ' ||
    fail "the Sandbox watch came back as: $reboxed"

# 15. Favourites (the attachment plan, C). t and z star the followed (or
# Story's) animal and its family; i opens the Favourites panel, also with
# nobody followed. The panel's rows press 3110 + row (follow), 3120 + row
# (Children or Story) and 3130 + row (remove). Seed 30 at tick 300: the most
# notable life (l, j) is a father, whose first child is of its mother's family,
# so "y1" follows a child of another family. (Seed 25 until rules 25, when a
# child came to take its mother's family. Seed 3 until 2026-12-22: once
# the records counted only grown animals, no founder was the largest alive in
# its first 150 ticks, and seed 3's most notable life became a founder with
# no living child.)
del=$(printf '\177')
empty=$(watched --size 64x32 --seed 3 --paused --frames 20 --keys i) ||
    fail "the empty Favourites run failed"
plain=$(watched --size 64x32 --seed 3 --paused --frames 20) || fail "the paused control failed"
printf '%s\n' "$empty" | grep -q '^watch .* following -1 .* stars 0$' &&
    [ "$(sum_of "$empty")" = "$(sum_of "$plain")" ] ||
    fail "opening an empty Favourites changed the world or followed someone: $empty"
"$OUT/veredas-window" --size 64x32 --seed 3 --paused --frames 20 --keys i --hits |
    grep -q '^hit .* 3100$' || fail "the empty Favourites has no close button"
starred=$(watched --size 64x32 --seed 30 --speed 30 --frames 300 --keys "lj${esc}tz" \
    --save "$TMP/stars.save") || fail "the starring run failed"
parent=$(printf '%s\n' "$starred" | sed -n 's/^watch .* following \([0-9]*\) .*/\1/p')
[ -n "$parent" ] && printf '%s\n' "$starred" | grep -q " stars 2 a$parent f[0-9]*$" ||
    fail "t and z did not star the followed animal and its family: $starred"
panel=$("$OUT/veredas-window" --load "$TMP/stars.save" --frames 5 --keys i --hits) ||
    fail "the Favourites panel run failed"
for key in 3110 3111 3130 3131 3103 3104; do
    printf '%s\n' "$panel" | grep -q "^hit .* $key\$" ||
        fail "the Favourites panel or the card toggles lack button $key"
done
# Follow the child of another family, then come back by each star; remove
# the animal and the family stays.
child=$(watched --load "$TMP/stars.save" --frames 12 --keys "ly1")
back=$(watched --load "$TMP/stars.save" --frames 12 --keys "ly1~i1")
kin=$(watched --load "$TMP/stars.save" --frames 12 --keys "ly1~i2")
gone=$(watched --load "$TMP/stars.save" --frames 12 --keys "ly1~i${del}")
printf '%s\n' "$child" | grep -q "^watch .* following [0-9]" &&
    ! printf '%s\n' "$child" | grep -q "^watch .* following $parent " &&
    printf '%s\n' "$back" | grep -q "^watch .* following $parent " &&
    printf '%s\n' "$kin" | grep -q "^watch .* following [0-9]" &&
    printf '%s\n' "$gone" | grep -q ' stars 1 f[0-9]*$' &&
    ! printf '%s\n' "$gone" | grep -q "^watch .* following $parent " ||
    fail "the stars did not lead back, or removing one lost the other: $child / $back / $kin / $gone"
# Viewing the list while paused: no follow, no change; the world written on
# leaving is the same bytes as without the panel (the follow log included).
watched --load "$TMP/stars.save" --paused --frames 12 --keys "~~~" --save "$TMP/look0.save" >/dev/null &&
    watched --load "$TMP/stars.save" --paused --frames 12 --keys "i~i" --save "$TMP/look1.save" >/dev/null &&
    same_file "$TMP/look0.save" "$TMP/look1.save" ||
    fail "viewing Favourites while paused changed the saved world"
# A dead favourite keeps its row: Children or Story, and Remove, no Follow.
"$OUT/veredas-window" --seed 6 --size 40x20 --speed 30 --frames 100 --keys "ljtz" \
    --save "$TMP/dead.save" >/dev/null || fail "the dead favourite fixture failed"
"$OUT/veredas-window" --load "$TMP/dead.save" --speed 120 --frames 400 \
    --save "$TMP/dead.save" >/dev/null || fail "the run to the favourite's death failed"
dead=$("$OUT/veredas-window" --load "$TMP/dead.save" --frames 6 --keys "${esc}~i" --hits) ||
    fail "the dead favourite's panel failed"
printf '%s\n' "$dead" | grep -q '^hit .* 3130$' &&
    printf '%s\n' "$dead" | grep -q '^hit .* 3120$' &&
    ! printf '%s\n' "$dead" | grep -q '^hit .* 3110$' &&
    printf '%s\n' "$dead" | grep -q ' stars 2 a0 f0$' ||
    fail "the dead favourite's row is wrong: $dead"

# 16. r asks before it ends the world (ask.h): with --keys the question is one
# frame long per key, the world waiting meanwhile, and only Enter starts a new
# one. Every way through it is in tests/wtest_ask.c.
asked() {
    "$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --window 480x270 --checksum "$@"
}
plain=$(asked --frames 40) || fail "the control for r's question failed"
kept=$(asked --frames 44 --keys "rr~~${esc}") || fail "r then Escape failed"
[ -n "$plain" ] && [ "$kept" = "$plain" ] ||
    fail "r then Escape changed the world: $kept, not $plain"
new=$(asked --frames 44 --keys "r${enter}~~") || fail "r then Enter failed"
[ -n "$new" ] && [ "$new" != "$plain" ] || fail "r then Enter kept the old world"
[ "$(asked --frames 44 --keys "r${enter}~~")" = "$new" ] ||
    fail "r then Enter gave two different worlds"
asked --frames 40 --keys r --hits | grep -c '^hit .* \(13\|115\|1004\|3030\)$' |
    grep -q '^4$' || fail "r's question lacks a button"

# 17. q asks too, and the run still ends at its last frame with nobody to
# answer; Enter quits early. A live window is asked once by SIGTERM and closed
# by the second (SDL turns the signal into the X button's quit). Not under
# wine, whose programs get no signals.
[ "$(asked --frames 44 --keys "qq~~${esc}")" = "$plain" ] ||
    fail "q then Escape changed the world"
held=$(asked --frames 40 --keys "q~~~") || fail "a run ending on q's question failed"
[ -n "$held" ] && [ "$held" != "$plain" ] || fail "q's question did not hold the world"
[ "$(asked --frames 44 --keys "q${enter}~~~~~~")" = "$(asked --frames 35)" ] ||
    fail "q then Enter did not quit there"
asked --frames 40 --keys q --hits | grep -c '^hit .* \(13\|115\|1004\|3030\)$' |
    grep -q '^4$' || fail "q's question lacks a button"
if [ -z "$RUN" ] && [ $HAVE_VEREDAS -eq 1 ]; then
    XDG_DATA_HOME=$TMP/data "$OUT/veredas-window" --seed 3 --size 64x32 --ancestors 0 \
        --window 480x270 >/dev/null 2>&1 &
    live=$!
    sleep 4
    kill -TERM $live 2>/dev/null || fail "the live window did not start"
    sleep 2
    kill -0 $live 2>/dev/null || fail "one SIGTERM closed a window with a world to lose"
    kill -TERM $live 2>/dev/null
    wait $live || fail "the second SIGTERM did not close the window properly"
fi

# 18. Sound. It only listens: the same world with it as without, on SDL's
# silent driver (dummy, which takes the samples in real time and plays
# nothing) and with no driver to be had at all, when the game starts anyway.
# A --frames run is silent unless --sound asks, and never touches the player's
# own volumes; with --sound they are read and kept, here in a folder of the
# test's. --hits prints "sound on" or "off" and how many of each kind started.
sound_home=$TMP/sound
heard() {
    XDG_DATA_HOME=$sound_home APPDATA=$sound_home "$OUT/veredas-window" --seed 3 \
        --size 64x32 --speed 30 --frames 500 --zoom close --checksum --hits "$@"
}
quiet=$(heard) || fail "the run without sound failed"
echo "$quiet" | grep -q '^sound off 0 0' || fail "a --frames run played sound unasked"
loud=$(SDL_AUDIODRIVER=dummy heard --sound) || fail "the run with sound failed"
none=$(SDL_AUDIODRIVER=no-such-driver heard --sound) ||
    fail "without a sound device the window did not start"
echo "$none" | grep -q '^sound off' || fail "a sound device that is not there opened"
for run in "$loud" "$none"; do
    [ "$(echo "$run" | grep '^checksum')" = "$(echo "$quiet" | grep '^checksum')" ] ||
        fail "sound changed the world"
done
[ "$(echo "$quiet" | grep '^checksum')" = "$window" ] ||
    fail "the sound test's world is not the one without a window"
volumes=$sound_home/veredas/sound.txt
if [ $HAVE_SOUND -eq 1 ]; then
    # The music, the wind and some animal were heard; not the night layer (the
    # second number), at 30 ticks a second.
    echo "$loud" | grep -q '^sound on 1 0 1 .*[1-9]' || fail "nothing was heard: $loud"
    [ ! -e "$volumes" ] || fail "volumes were written with nothing changed"
    heard --keys "b" >/dev/null && [ ! -e "$volumes" ] ||
        fail "a silent run wrote the player's volumes"
    # b turns it off, and the next sitting starts so.
    SDL_AUDIODRIVER=dummy heard --sound --keys "b" >/dev/null
    grep -q '^muted 1$' "$volumes" || fail "b was not remembered"
    SDL_AUDIODRIVER=dummy heard --sound --keys "b" >/dev/null
    grep -q '^muted 0$' "$volumes" || fail "the remembered b was not read back"
    # The music alone, muted with p and Enter: kept, its volume as it was.
    SDL_AUDIODRIVER=dummy heard --sound --keys "p$(printf '\r')" >/dev/null
    grep -q '^music_off 1$' "$volumes" && grep -q '^effects_off 0$' "$volumes" &&
        grep -q '^music 7$' "$volumes" || fail "muted music was not remembered"
    SDL_AUDIODRIVER=dummy heard --sound --keys "p$(printf '\r')" >/dev/null
    grep -q '^music_off 0$' "$volumes" || fail "the remembered mute was not read back"
    # The bar has the sound button: p.
    heard | grep -q '^hit .* 112$' || fail "the bar lacks the sound button"
    # p opens the box: less, more and mute for each, all on or off, close.
    [ "$(heard --keys p | grep -c '^hit .* \(98\|3200\|321[01]\|322[01]\|323[01]\)$')" = 8 ] ||
        fail "the sound box lacks a button"
    heard --keys "p$(printf '\033')" | grep -q ' 3200$' && fail "Esc did not close the sound box"
    [ "$(heard --keys "pbp" | grep '^checksum')" = "$window" ] ||
        fail "the sound keys changed the world"
else
    echo "$loud" | grep -q '^sound off' || fail "a build without sounds opened a device"
    [ ! -e "$volumes" ] || fail "a build without sounds wrote volumes"
    heard | grep -q '^hit .* 112$' && fail "a build without sounds shows its button"
fi
"$OUT/veredas-window" --help | grep -q -- '--no-sound' || fail "--help lacks --no-sound"
if [ $HAVE_VEREDAS -eq 1 ]; then
    "$OUT/veredas" --no-sound >/dev/null 2>&1
    [ $? -eq 2 ] || fail "veredas accepted --no-sound"
fi

# 19. --earned prints a line as each achievement is earned (achieve.h), once:
# a star given and taken back twice. Without it, nothing; the world is the same.
earned=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 40 --keys "ljttt" \
    --earned --checksum) || fail "the run with --earned failed"
[ "$(printf '%s\n' "$earned" | grep '^earned')" = "earned NAME_TO_REMEMBER (A Name to Remember)" ] ||
    fail "--earned printed: $earned"
quiet=$("$OUT/veredas-window" --seed 3 --size 64x32 --speed 30 --frames 40 --keys "ljttt" --checksum)
[ -n "$quiet" ] && [ "$quiet" = "$(printf '%s\n' "$earned" | grep '^checksum')" ] ||
    fail "without --earned: '$quiet'"

# 20. Folders whose letters are outside the computer's code page (a Russian user
# name on an English Windows): every file named on the command line, and s and d
# in the saves folder, work there as anywhere. Under wine the saves folder is
# reached through a link with a plain name (tools/wine_run.sh), so there s, d and
# the volumes prove less: tests/test_userdir.c checks that folder's name.
data="$TMP/Иван profile"
mkdir -p "$data" || fail "could not create the Cyrillic folder"
printf 'max_age = 2900\n' >"$data/my.conf"
cyrillic() {
    XDG_DATA_HOME="$data" APPDATA="$data" "$OUT/veredas-window" --checksum "$@"
}
first=$(cyrillic --seed 3 --size 64x32 --config "$data/my.conf" --frames 20 \
    --save "$data/w.save" --playlog "$data/play.txt" --frame-log "$data/log.txt" \
    --screenshot "$data/shot.ppm") || fail "a run writing into a Cyrillic folder failed"
for f in w.save play.txt log.txt shot.ppm; do
    [ -s "$data/$f" ] || fail "$f was not written in the Cyrillic folder"
done
again=$(cyrillic --frames 3 --paused --load "$data/w.save") ||
    fail "a save in a Cyrillic folder did not load"
[ -n "$first" ] && [ "$first" = "$again" ] || fail "the Cyrillic folder's save is another world"
cyrillic --seed 3 --size 64x32 --frames 20 --keys s >/dev/null ||
    fail "s with a Cyrillic saves folder failed"
ls "$data/veredas/saves" 2>/dev/null | grep -q '^world-.*\.save$' ||
    fail "s saved nothing in a Cyrillic saves folder"
rm -rf "$data/veredas/saves"
mkdir -p "$data/veredas/saves"
cp "$data/w.save" "$data/veredas/saves/world-2026-12-24-090000.save"
again=$(cyrillic --seed 5 --size 64x32 --frames 20 --paused --keys "d${enter}")
[ -n "$first" ] && [ "$first" = "$again" ] || fail "d did not load from a Cyrillic saves folder"
if [ $HAVE_SOUND -eq 1 ]; then
    SDL_AUDIODRIVER=dummy cyrillic --seed 3 --size 64x32 --frames 20 --sound --keys b >/dev/null
    grep -q '^muted 1$' "$data/veredas/sound.txt" || fail "the volumes were not kept in a Cyrillic folder"
    SDL_AUDIODRIVER=dummy cyrillic --seed 3 --size 64x32 --frames 20 --sound --keys b >/dev/null
    grep -q '^muted 0$' "$data/veredas/sound.txt" || fail "the volumes were not read in a Cyrillic folder"
fi

[ $failed -eq 0 ] && echo "window_smoke: all passed"
exit $failed
