#!/bin/bash
# Same pictures: runs a set of --window 480x270 --frames scenes in this tree's window program
# and in another commit's (default 5d090f1, main before the world's own
# thread), every frame written with --record, and compares the two byte for
# byte, with each run's --checksum. The scenes press keys (--keys) for the
# card, the life page, the notices, the Sandbox's weather and gift, the split
# and the comparison, so every screen that reads the world is drawn. A skip is
# left out: it runs as many ticks a frame as fit in a time budget, so even one
# build gives a different world each run (5d090f1 too, checked 2026-12-06).
# The new world is asked for once the old one has died out: r starts it at once
# there, and asks first anywhere else since 2026-12-21, which older commits do not.
#
# Usage: bash tests/same_pictures.sh [COMMIT]
#   CONTENT set: both builds with that pack (make CONTENT=...), else public.
# Prints one line per scene, SAME or DIFFERENT, and exits 1 if any differ.
cd "$(dirname "$0")/.." || exit 2
BASE=${1:-5d090f1}
TMP=$(mktemp -d)
cleanup() {
    git worktree remove --force "$TMP/base" >/dev/null 2>&1
    rm -rf "$TMP"
}
trap cleanup EXIT
export SDL_VIDEODRIVER=dummy

if [ -n "$CONTENT" ]; then
    CONTENT=$(cd "$CONTENT" && pwd) || exit 2
    BUILD=build/release-content
else
    BUILD=build/release
fi
make -s MODE=release CONTENT="$CONTENT" window || exit 1
git worktree add --detach "$TMP/base" "$BASE" >/dev/null 2>&1 || exit 1
(cd "$TMP/base" && nice make -s -j4 MODE=release CONTENT="$CONTENT" window) || exit 1

# name, then the options. Keys go one a frame over the last frames; ~ is a
# frame with no key, and $'\e' is Escape.
ESC=$'\e'
SCENES=(
    "watch|--seed 3 --size 96x54 --speed 30 --window 480x270 --frames 400"
    "watch-far|--seed 3 --size 96x54 --speed 30 --window 480x270 --frames 300 --zoom far"
    "card-story-notices|--seed 5 --size 96x54 --speed 30 --window 480x270 --frames 400 --keys j~~~~~~l~~~~~~${ESC}~~e~~~~${ESC}~~~"
    "sandbox-weather-gift|--seed 6 --size 96x54 --speed 30 --window 480x270 --frames 400 --sandbox --keys ${ESC}~~j~~w~1~~~~~~g~1~~~~~~~~"
    "sandbox-split-compare|--seed 6 --size 96x54 --speed 30 --window 480x270 --frames 500 --sandbox --keys ${ESC}~~x~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~v~~~~~~"
    "new-world|--seed 8 --size 20x10 --speed 120 --window 480x270 --frames 400 --keys r~~~~~~~~~~~~~~~~~~~~~~~~~~~~~"
)
failed=0
for scene in "${SCENES[@]}"; do
    name=${scene%%|*}
    opts=${scene#*|}
    # shellcheck disable=SC2086 # the options are words on purpose
    new_sum=$("$BUILD/veredas-window" $opts --record "$TMP/new.ppm" --checksum 2>&1)
    # shellcheck disable=SC2086
    old_sum=$("$TMP/base/$BUILD/veredas-window" $opts --record "$TMP/old.ppm" --checksum 2>&1)
    if [ "$new_sum" = "$old_sum" ] && cmp -s "$TMP/new.ppm" "$TMP/old.ppm"; then
        echo "SAME       $name ($(wc -c <"$TMP/new.ppm") bytes of frames, $new_sum)"
    else
        echo "DIFFERENT  $name: checksums '$new_sum' / '$old_sum'"
        failed=1
    fi
done
exit $failed
