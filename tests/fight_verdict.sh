#!/bin/bash
# The fight verdict: the pass bars of the longer fights plan, section 4, agreed
# before running. Runs build/release/fight_report on seeds 1 to SEEDS and
# applies:
#   1. deaths by one hit (hits in the victim's last 20 ticks): 15 % or less;
#   2. median length of a deadly fight between near-equal sizes (within 25 %):
#      4 to 10 ticks;
#   3. fights the target escapes (10 ticks alive with no hit), counting only
#      fights of at least two landed hits: 15 to 60 % (Nicolas, 2026-12-04:
#      a single nip nobody follows up is not a fight a viewer sees; the plan
#      counted every fight, and that share is still printed beside it);
#   4. deadly fights won by the smaller animal: 5 to 30 %;
#   5. walkers alive at the end: in every world;
#   6. meat-eaters still get enough to eat: hunting kills (a meat-eater's
#      chosen strike killed) summed over the worlds within 30 % of the
#      baseline's sum (tests/fight_baseline.txt, the same window and seeds,
#      measured on the rules before the fight state, engine 59cdca5), and the
#      stop rule holds in every world (Nicolas, 2026-12-04: this replaced the
#      plan's "walkers' wound deaths within 30 %", which fewer deaths failed;
#      walkers' wound deaths are still printed beside it).
#      Rescaled (Nicolas, 2026-12-09): the worlds now hold about 1,000 animals
#      by default (room for animals 0.45), half as many land animals, so a sum
#      of kills is no longer comparable with the big worlds'. Bar 6 now judges
#      hunting kills per land animal (walker) alive at the end, all worlds
#      together (sum of kills / sum of walkers), within 30 % of the baseline
#      in tests/fight_baseline_1000.txt: engine 17b97ca's own 15 worlds, the
#      agreed state after rules 15. The old sums against 59cdca5's baseline
#      (tests/fight_baseline.txt) are still printed beside it, as totals and
#      per walker.
# The first four are judged on all the worlds' fights together: the mean of
# the per-world shares, and the median of the per-world medians.
# Also printed, not judged here: the share of plant-eaters' ticks spent afraid
# (kept under 15 % by the plan's review).
# The other bars are their own scripts: tests/hunting_verdict.sh,
# tests/air_verdict.sh, tests/sea_verdict.sh, and the speed tool (make speed).
#
# Usage: [SEEDS=15] [FROM=12000] [TICKS=13800] [JOBS=4] [KEEP=DIR]
#        bash tests/fight_verdict.sh [CONFIG]
#   The default window is years 20 to 23, as the hunting verdict's. The short
#   runs of the plan's stop rule are SEEDS=5 FROM=5000 TICKS=20000.
#   JOBS    worlds run side by side, one core each (default 4). One world to
#           year 23 takes about 6 minutes on the owner's machine, so 15 seeds
#           at 4 side by side take about 25 minutes.
#   BASELINE=write   measure and write the baseline lines for this window
#           instead of judging, on the rules you check out (the 1,000-animal
#           baseline was measured on 17b97ca at the default room).
#           The old big-world baseline was written on 06836de with the tool of
#           Nickrosendo/longer-fights (rules 13).
#   OLD_BASEFILE  the big-world baseline printed beside (59cdca5's sums).
#   SAVED=DIR  judge the outputs a KEEP=DIR run saved, without running.
#   CONFIG  a settings file passed to every world, for trying a change.
set -eu

CONFIG=${1:-}
SEEDS=${SEEDS:-15}
FROM=${FROM:-12000}
TICKS=${TICKS:-13800}
JOBS=${JOBS:-4}
TOOL=build/release/fight_report
BASEFILE=${BASEFILE:-tests/fight_baseline_1000.txt}
OLD_BASEFILE=${OLD_BASEFILE:-tests/fight_baseline.txt}

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

EXTRA=""
if [ -n "$CONFIG" ]; then
    EXTRA="--config $CONFIG"
fi

if [ -n "${SAVED:-}" ]; then
    cp "$SAVED"/*.txt "$TMP"/
else
    make -s fight >/dev/null
    seq 1 "$SEEDS" | xargs -P "$JOBS" -I{} sh -c \
        "nice -n 15 $TOOL --seed {} --from $FROM --ticks $TICKS $EXTRA > $TMP/{}.txt"
fi

if [ -n "${KEEP:-}" ]; then
    mkdir -p "$KEEP"
    cp "$TMP"/*.txt "$KEEP"/
fi

if [ "${BASELINE:-}" = write ]; then
    for seed in $(seq 1 "$SEEDS"); do
        read -r _ _ _ _ _ _ _ _ _ _ _ _ wounds _ walkers _ _ _ hunts \
            <<< "$(grep '^FIGHT ' "$TMP/$seed.txt")"
        echo "$FROM $TICKS $seed $wounds $walkers $hunts"
    done
    echo "(add these lines to $BASEFILE)"
    exit 0
fi

echo "fight verdict: $SEEDS seeds, ticks $FROM to $TICKS${CONFIG:+, config $CONFIG}"
echo
printf "%4s %6s %6s %6s %6s %6s %7s %6s %6s %7s %6s %6s %5s\n" seed one_hit median \
    esc2 esc_all underdog walkers wounds hunts base change afraid stop
SUMS=$TMP/sums.txt
: > "$SUMS"
walk_ok=0 stop_ok=0 hunt_sum=0 base_sum=0 wound_sum=0 wound_base=0 missing=0
walk_sum=0 base_walk=0 old_hunts=0 old_walk=0 old_wounds=0 old_missing=0
for seed in $(seq 1 "$SEEDS"); do
    read -r _ _ _ _ one _ median _ escape _ under _ wounds _ walkers _ escape2 _ hunts \
        <<< "$(grep '^FIGHT ' "$TMP/$seed.txt")"
    read -r _ _ afraid _ <<< "$(grep '^AFRAID ' "$TMP/$seed.txt")"
    read -r _ stop _ <<< "$(grep '^STOP ' "$TMP/$seed.txt")"
    read -r wbase walkbase base <<< "$(awk -v f="$FROM" -v t="$TICKS" -v s="$seed" \
        '$1 == f && $2 == t && $3 == s { print $4, $5, $6 }' "$BASEFILE")"
    read -r owounds owalk ohunts <<< "$(awk -v f="$FROM" -v t="$TICKS" -v s="$seed" \
        '$1 == f && $2 == t && $3 == s { print $4, $5, $6 }' "$OLD_BASEFILE")"
    if [ -n "${ohunts:-}" ]; then
        old_hunts=$((old_hunts + ohunts))
        old_walk=$((old_walk + owalk))
        old_wounds=$((old_wounds + owounds))
    else
        old_missing=$((old_missing + 1))
    fi
    change="-"
    if [ -n "${base:-}" ]; then
        change="$(( (hunts - base) * 100 / base ))%"
        base_sum=$((base_sum + base))
        hunt_sum=$((hunt_sum + hunts))
        wound_base=$((wound_base + wbase))
        wound_sum=$((wound_sum + wounds))
        base_walk=$((base_walk + walkbase))
        walk_sum=$((walk_sum + walkers))
    else
        base="-"
        missing=$((missing + 1))
    fi
    printf "%4s %6s %6s %6s %6s %6s %7s %6s %6s %7s %6s %6s %5s\n" "$seed" "$one" "$median" \
        "$escape2" "$escape" "$under" "$walkers" "$wounds" "$hunts" "$base" "$change" \
        "$afraid%" "$stop"
    echo "$one $median $escape2 $under $escape" >> "$SUMS"
    [ "$walkers" -gt 0 ] && walk_ok=$((walk_ok + 1))
    [ "$stop" = ok ] && stop_ok=$((stop_ok + 1))
done

# Means of the shares and the median of the medians, by awk (bash has no
# fractions). The medians are sorted first: plain awk (mawk) cannot sort.
read -r one escape2 under escape <<< "$(awk '
    { one += $1; esc2 += $3; und += $4; esc += $5 }
    END { printf "%.3f %.3f %.3f %.3f\n", one / NR, esc2 / NR, und / NR, esc / NR }' "$SUMS")"
median=$(cut -d' ' -f2 "$SUMS" | sort -n | awk '
    { m[NR] = $1 }
    END { printf "%.1f\n", NR % 2 ? m[(NR + 1) / 2] : (m[NR / 2] + m[NR / 2 + 1]) / 2 }')

bar() { # name, value, low, high
    if awk -v v="$2" -v lo="$3" -v hi="$4" 'BEGIN { exit !(v >= lo && v <= hi) }'; then
        echo "PASS  $1: $2 (needs $3 to $4)"
    else
        echo "FAIL  $1: $2 (needs $3 to $4)"
    fi
}
echo
bar "1 deaths by one hit, share" "$one" 0 0.15
bar "2 median ticks of a deadly fight, equal sizes" "$median" 4 10
bar "3 fights of 2+ hits the target escapes, share" "$escape2" 0.15 0.60
echo "      (all fights, the plan's first count: $escape)"
bar "4 deadly fights won by the smaller, share" "$under" 0.05 0.30
if [ "$walk_ok" -eq "$SEEDS" ]; then
    echo "PASS  5 walkers alive at the end: $walk_ok of $SEEDS"
else
    echo "FAIL  5 walkers alive at the end: $walk_ok of $SEEDS"
fi
if [ "$missing" -gt 0 ] || [ "$base_sum" -eq 0 ] || [ "$walk_sum" -eq 0 ]; then
    echo "----  6 hunting kills: no baseline for $missing seed(s) in this window"
else
    # Kills per walker alive at the end, all worlds together, by awk (bash has
    # no fractions); the change is a whole percentage.
    read -r per base_per per_change <<< "$(awk -v h="$hunt_sum" -v w="$walk_sum" \
        -v bh="$base_sum" -v bw="$base_walk" 'BEGIN {
            p = h / w; b = bh / bw
            printf "%.3f %.3f %d\n", p, b, (p - b) * 100 / b }')"
    if [ "$per_change" -ge -30 ] && [ "$per_change" -le 30 ] && [ "$stop_ok" -eq "$SEEDS" ]; then
        verdict=PASS
    else
        verdict=FAIL
    fi
    echo "$verdict  6 meat-eaters fed: hunting kills per walker alive at the end, $per" \
        "($hunt_sum / $walk_sum) against $base_per, $per_change% (needs within 30%)," \
        "stop rule held in $stop_ok of $SEEDS (needs all)"
    if [ "$old_missing" -eq 0 ] && [ "$old_hunts" -gt 0 ]; then
        echo "      (old big-world bar, 59cdca5's sums: hunting kills $hunt_sum against" \
            "$old_hunts, $(( (hunt_sum - old_hunts) * 100 / old_hunts ))%; per walker" \
            "$(awk -v a="$hunt_sum" -v b="$walk_sum" -v c="$old_hunts" -v d="$old_walk" \
                'BEGIN { printf "%.3f against %.3f, %d%%", a / b, c / d, (a / b - c / d) * 100 / (c / d) }'))"
        echo "      (walkers' wound deaths, the plan's first bar: $wound_sum against" \
            "$old_wounds, $(( (wound_sum - old_wounds) * 100 / old_wounds ))%)"
    fi
fi
