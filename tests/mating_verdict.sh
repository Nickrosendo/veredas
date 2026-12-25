#!/bin/bash
# The mating verdict: the pass bars of the same-species mating plan
# (notes plans/2026-12-18-veredas-same-species-mating.md, section 7), with
# "the same species" meaning the same drawn animal (Nicolas, 2026-12-18).
# Runs build/release/mating_report on seeds 1 to SEEDS to year 23 and reads
# each world's SUMMARY line: births in the seen years (3 to 23, after the
# 2-year prelude) by kind of pair, and the world at year 23. The bars:
#   1. strangers drawn as different animals have few young: such births at
#      most 5 % of the seen years' births (summed over the worlds);
#   2. the worlds hold: animals alive at year 23, summed, within 10 % of the
#      baseline's; walkers alive in 15 of 15, sea animals and flyers each in
#      at least 12 of 15;
#   3. births go on: the seen years' births, summed, at least 80 % of the
#      baseline's;
#   4. evolution still crosses over: an animal of a line that took to the sea
#      or the air by itself alive at year 23 in at least 2 of 15 (the sea
#      check's rescaled bar);
#   5. variety: drawn animals on show at year 23, summed, at least 90 % of
#      the baseline's.
# Main before the rule fails bar 1 by design: the baseline
# (tests/mating_baseline.txt, the SUMMARY lines of main 045513a's probe) is
# what the rule is measured against.
#
# Usage: [KEEP=DIR] [SAVED=DIR] [JOBS=N] bash tests/mating_verdict.sh [CONFIG]
#   KEEP    a folder to copy each world's report into.
#   SAVED   judge the outputs a KEEP=DIR run saved, without running.
#   JOBS    worlds run at once (default: all of them).
#   CONFIG  a settings file passed to every world, for trying a change.
set -eu

CONFIG=${1:-}
SEEDS=15
TICKS=$((23 * 600))
TOOL=build/release/mating_report
BASELINE=tests/mating_baseline.txt

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

EXTRA=""
if [ -n "$CONFIG" ]; then
    EXTRA="--config $CONFIG"
fi

if [ -n "${SAVED:-}" ]; then
    cp "$SAVED"/*.txt "$TMP"/
else
    make -s mating >/dev/null
    seq 1 "$SEEDS" | xargs -P "${JOBS:-$SEEDS}" -I{} sh -c \
        "$TOOL --seed {} --ticks $TICKS $EXTRA > $TMP/{}.txt"
fi
if [ -n "${KEEP:-}" ]; then
    mkdir -p "$KEEP"
    cp "$TMP"/*.txt "$KEEP"/
fi

# Sums of a SUMMARY field (by name) over the lines read on standard input.
sum_field() {
    awk -v f="$1" '{ for (i = 1; i < NF; i++) if ($i == f) s += $(i + 1) } END { print s + 0 }'
}

for seed in $(seq 1 "$SEEDS"); do
    grep '^SUMMARY ' "$TMP/$seed.txt"
done > "$TMP/summary"

echo "mating verdict: $SEEDS seeds to year 23, births counted from year 3${CONFIG:+, config $CONFIG}"
echo
printf "%4s %7s %6s %5s %9s %8s %6s %7s %4s %6s %7s %6s\n" seed births same kin strangers neither \
    alive walkers sea flyers animals lines
walkers_ok=0 sea_ok=0 flyers_ok=0 lines_ok=0
while read -r line; do
    # _rest takes any fields after these (rule_cross, from the rule's slice).
    read -r _ _ seed _ births _ same _ kin _ strangers _ neither _ alive _ walkers \
        _ sea _ flyers _ animals _ lines _rest <<< "$line"
    printf "%4s %7s %6s %5s %9s %8s %6s %7s %4s %6s %7s %6s\n" "$seed" "$births" "$same" \
        "$kin" "$strangers" "$neither" "$alive" "$walkers" "$sea" "$flyers" "$animals" "$lines"
    [ "$walkers" -gt 0 ] && walkers_ok=$((walkers_ok + 1))
    [ "$sea" -gt 0 ] && sea_ok=$((sea_ok + 1))
    [ "$flyers" -gt 0 ] && flyers_ok=$((flyers_ok + 1))
    [ "$lines" -gt 0 ] && lines_ok=$((lines_ok + 1))
done < "$TMP/summary"

births=$(sum_field seen_births < "$TMP/summary")
strangers=$(sum_field stranger_cross < "$TMP/summary")
alive=$(sum_field alive < "$TMP/summary")
animals=$(sum_field drawn_animals < "$TMP/summary")
base_births=$(grep '^SUMMARY ' "$BASELINE" | sum_field seen_births)
base_alive=$(grep '^SUMMARY ' "$BASELINE" | sum_field alive)
base_animals=$(grep '^SUMMARY ' "$BASELINE" | sum_field drawn_animals)

# Percentages with one decimal; the bars compare these. The parentheses in
# pct matter: in awk, "printf ..., b > 0 ..." writes to a file named by what
# follows the ">".
pct() { awk -v a="$1" -v b="$2" 'BEGIN { printf "%.1f", (b > 0 ? 100 * a / b : 0) }'; }
at_most() { awk -v a="$1" -v b="$2" 'BEGIN { exit !(a <= b) }'; }
at_least() { awk -v a="$1" -v b="$2" 'BEGIN { exit !(a >= b) }'; }
say() { if eval "$3"; then echo "PASS  $1: $2"; else echo "FAIL  $1: $2"; fi; }
count() {
    if [ "$2" -ge "$3" ]; then echo "PASS  $1: $2 of $SEEDS (needs $3)"
    else echo "FAIL  $1: $2 of $SEEDS (needs $3)"; fi
}

share=$(pct "$strangers" "$births")
alive_pct=$(pct "$alive" "$base_alive")
births_pct=$(pct "$births" "$base_births")
animals_pct=$(pct "$animals" "$base_animals")
echo
say "1 strangers drawn differently have young" "$share % of $births births (at most 5 %)" \
    "at_most $share 5"
say "2 animals alive at year 23" "$alive_pct % of the baseline's $base_alive (90 to 110 %)" \
    "at_least $alive_pct 90 && at_most $alive_pct 110"
count "2 walkers alive at year 23" "$walkers_ok" 15
count "2 sea animals alive at year 23" "$sea_ok" 12
count "2 flyers alive at year 23" "$flyers_ok" 12
say "3 births in the seen years" "$births_pct % of the baseline's $base_births (at least 80 %)" \
    "at_least $births_pct 80"
count "4 a line that took to the sea or air alive at year 23" "$lines_ok" 2
say "5 drawn animals on show at year 23" "$animals_pct % of the baseline's $base_animals (at least 90 %)" \
    "at_least $animals_pct 90"

# Not bars, for reading the result: the same strangers by the rule's own
# reading (reports from the rule on carry it; the baseline was made while a small
# elephant was still drawn as another animal),
# and the sea animals and flyers at year 23 against the baseline's.
if grep -q ' rule_cross ' "$TMP/summary"; then
    rule=$(sum_field rule_cross < "$TMP/summary")
    echo "info  strangers by the rule's reading: $(pct "$rule" "$births") % of $births births"
fi
for f in walkers sea flyers; do
    now=$(sum_field "$f" < "$TMP/summary")
    base=$(grep '^SUMMARY ' "$BASELINE" | sum_field "$f")
    echo "info  $f at year 23: $now, $(pct "$now" "$base") % of the baseline's $base"
done
