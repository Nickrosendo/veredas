#!/bin/bash
# The herd check: the engaging animals plan, step 3 (herds, flocks and
# schools). Runs seeds 1 to SEEDS to year 23, watched from year 20, with
# build/release/herd_report (do plant-eaters keep together) and
# build/release/balance_report (the hunting, sky and sea numbers), and prints
# one row per world and the means. The fight bars and the plant-eaters'
# afraid time come from tests/fight_verdict.sh, run apart with the same SEEDS.
#
# Usage: [SEEDS=5] [JOBS=4] [KEEP=DIR] [SAVED=DIR] bash tests/herd_check.sh [CONFIG]
#   KEEP   a folder to copy each world's reports into.
#   SAVED  judge the reports a KEEP=DIR run saved, without running.
set -eu

CONFIG=${1:-}
SEEDS=${SEEDS:-5}
JOBS=${JOBS:-4}
FROM=12000
TICKS=13800
WATCH=$((TICKS - FROM))

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
EXTRA=""
if [ -n "$CONFIG" ]; then
    EXTRA="--config $CONFIG"
fi

if [ -n "${SAVED:-}" ]; then
    cp "$SAVED"/*.txt "$TMP"/
else
    make -s balance herd >/dev/null
    {
        seq 1 "$SEEDS" | sed 's/^/h /'
        seq 1 "$SEEDS" | sed 's/^/b /'
    } | xargs -P "$JOBS" -L 1 sh -c '
        if [ "$0" = h ]; then
            nice -n 15 build/release/herd_report --seed "$1" --from '"$FROM"' --watch '"$WATCH"' '"$EXTRA"' > '"$TMP"'/herd"$1".txt
        else
            nice -n 15 build/release/balance_report --seed "$1" --ticks '"$TICKS"' --sea '"$FROM"' '"$EXTRA"' > '"$TMP"'/bal"$1".txt
        fi'
fi
if [ -n "${KEEP:-}" ]; then
    mkdir -p "$KEEP"
    cp "$TMP"/*.txt "$KEEP"/
fi

echo "herd check: $SEEDS seeds to year 23, watched from year 20${CONFIG:+, config $CONFIG}"
printf "%4s %6s %6s %6s %6s %6s %4s %6s %6s %6s %7s %6s %6s %5s %6s %7s %6s %7s\n" \
    seed mate5% kin5% close5% line5% group med 3+% hold flee% tog/1k alive hunt crowd walk kills/w dive% sea_h
for seed in $(seq 1 "$SEEDS"); do
    read -r _ _ _ _ mate _ kin _ close _ line _ gmean _ gmed _ in3 _ hold _ _ _ tog _ per _ alive _ _ _ hunters _ crowd \
        <<< "$(grep '^HERD ' "$TMP/herd$seed.txt")"
    air=$(grep '^AIR ' "$TMP/bal$seed.txt")
    hunt=$(grep '^HUNT ' "$TMP/bal$seed.txt")
    read -r _ _ walkers _ <<< "$air"
    read -r _ _ wounds _ dives _ _ _ _ _ _ _ _ _ _ _ _ _ sea_h <<< "$hunt"
    printf "%4s %6s %6s %6s %6s %6s %4s %6s %6s %6s %7s %6s %6s %5s %6s %7s %6s %7s\n" "$seed" "$mate" "$kin" "$close" "$line" \
        "$gmean" "$gmed" "$in3" "$hold" "$tog" "$per" "$alive" "$hunters" "$crowd" "$walkers" \
        "$(awk -v k="$wounds" -v w="$walkers" 'BEGIN { printf "%.3f", (w > 0 ? k / w : 0) }')" \
        "$(awk -v d="$dives" -v w="$walkers" 'BEGIN { printf "%.2f", (w > 0 ? d * 100 / w : 0) }')" "$sea_h"
done | tee "$TMP/rows"
awk '{ for (i = 2; i <= NF; i++) sum[i] += $i; n++ }
     END { printf "%4s", "mean"; for (i = 2; i <= NF; i++) printf " %6.2f", sum[i] / n; print "" }' "$TMP/rows"
echo "mate5%: plant-eaters with a herd-mate (a relative, or body likeness 0.75 or more) within 5 cells;"
echo "kin5%: with a relative (kinship 0.2, the family line); close5%: close"
echo "family (kinship 0.5); line5%: one of the same family name. Below, groups count herd-mates;"
echo "group: the group the typical plant-eater is in (relatives within 3 cells, chained), med its median;"
echo "hold: ticks a herd-mate stays within 5 cells; flee%: of fleeing ticks, with a herd-mate fleeing the"
echo "same way; tog/1k: such ticks per 1,000 plant-eater ticks; kills/w: walkers' wound deaths per walker;"
echo "dive%: dive kills of walkers per 100 walkers; sea_h: sea hunters at the end."
