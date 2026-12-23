#!/bin/bash
# The grudge verdict: the pass bars of the grudges plan (section 5, 2026-12-23),
# fixed before the first run with grudges on. Runs build/release/grudge_report
# on seeds 1 to 15 to year 23 with CONFIG and judges years 20 to 23 against
# BASE, a folder the same build wrote with grudges off:
#   1. it happens, by PART:
#      herds:   at least 5 killers driven off a year in at least 10 of 15;
#      hunters: at least 1 hunt for a grudge a year in at least 10 of 15;
#   2. the worlds hold: animals alive at year 23, all worlds together, within
#      10 % of the baseline; walkers in 15 of 15, sea animals and flyers each
#      in at least 12 of 15;
#   3. hunters hold: hunters by genes alive at year 23 at least 90 % of the
#      baseline, all worlds together, and at least 5 meat-eaters in every world;
#   4. hunting holds: hunting kills per walker within 15 % of the baseline, all
#      worlds together, and killers killed by a holder at most 10 % of all
#      deaths by wounds;
#   5. holders live: the mean age at death of those that held a grudge at least
#      85 % of the baseline's, where the same animals would have held one.
# The other bars (the six 15-world checks, speed) are run on their own.
#
# Usage: BASE=DIR [PART=herds|hunters] [KEEP=DIR] [SAVED=DIR] [JOBS=3]
#        bash tests/grudge_verdict.sh CONFIG
#   To write a baseline: KEEP=DIR PART=none bash tests/grudge_verdict.sh OFF.conf
set -u
CONFIG=${1:-}
SEEDS=15
TOOL=build/release/grudge_report
PART=${PART:-herds}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
if [ -n "${SAVED:-}" ]; then
    cp "$SAVED"/*.txt "$TMP"/
else
    make -s grudge >/dev/null
    seq 1 "$SEEDS" | xargs -P "${JOBS:-3}" -I{} sh -c \
        "$TOOL --seed {} ${CONFIG:+--config $CONFIG} > $TMP/{}.txt"
fi
if [ -n "${KEEP:-}" ]; then
    mkdir -p "$KEEP"
    cp "$TMP"/*.txt "$KEEP"/
fi
[ "$PART" = none ] && exit 0

# One line a world: the END and RULE fields by name, in a fixed order.
fields() {
    for seed in $(seq 1 "$SEEDS"); do
        awk -v seed="$seed" '/^(RULE|END) / { for (i = 2; i < NF; i += 2) v[$i] = $(i + 1) }
            END { print seed, v["alive"] + 0, v["walkers"] + 0, v["sea"] + 0, v["flyers"] + 0,
                  v["hunters"] + 0, v["meat_eaters"] + 0, v["wound_deaths"] + 0,
                  v["hunting_kills"] + 0, v["holders_dead"] + 0, v["holders_age"] + 0,
                  v["driven_off"] + 0, v["hunts"] + 0, v["avenged"] + 0, v["herds"] + 0,
                  v["cells_gained"] + 0 }' "$1/$seed.txt"
    done
}
fields "$BASE" > "$TMP/base"
fields "$TMP" > "$TMP/now"
echo "grudge verdict ($PART): $SEEDS seeds, years 20 to 23${CONFIG:+, config $CONFIG}"
awk -v part="$PART" -v seeds="$SEEDS" '
    function pct(a, b) { return b > 0 ? 100 * a / b : 0 }
    function say(ok, text) { print (ok ? "PASS  " : "FAIL  ") text }
    NR == 1 { printf "%4s %11s %7s %4s %6s %11s %5s %11s %7s %6s %7s %6s\n", "seed", "alive",
              "walkers", "sea", "flyers", "hunters", "meat", "hunt_kills", "driven", "hunts",
              "avenged", "cells" }
    NR == FNR { for (i = 2; i <= NF; i++) b[$1, i] = $i
        ba += $2; bw += $3; bh += $6; bk += $9; bd += $10; bg += $10 * $11; next }
    { printf "%4d %5d/%-5d %7d %4d %6d %5d/%-5d %5d %5d/%-5d %7d %6d %7d %6.1f\n", $1, $2,
          b[$1, 2], $3, $4, $5, $6, b[$1, 6], $7, $9, b[$1, 9], $12, $13, $14, $16
      a += $2; w += $3; h += $6; wd += $8; k += $9; d += $10; g += $10 * $11; av += $14
      wok += $3 > 0; sok += $4 > 0; fok += $5 > 0; mok += $7 >= 5
      dok += $12 >= 15; hok += $13 >= 3 }
    END {
        print "(now/baseline; driven, hunts and avenged are over the three years)\n"
        if (part == "herds")
            say(dok >= 10, "1 at least 5 killers driven off a year: " dok " of " seeds " (needs 10)")
        else
            say(hok >= 10, "1 at least 1 hunt for a grudge a year: " hok " of " seeds " (needs 10)")
        x = pct(a, ba); say(x >= 90 && x <= 110, sprintf("2 animals alive: %.1f %% of the baseline (90 to 110)", x))
        say(wok == seeds, "2 walkers alive: " wok " of " seeds " (needs " seeds ")")
        say(sok >= 12, "2 sea animals alive: " sok " of " seeds " (needs 12)")
        say(fok >= 12, "2 flyers alive: " fok " of " seeds " (needs 12)")
        x = pct(h, bh); say(x >= 90, sprintf("3 hunters alive: %.1f %% of the baseline (at least 90)", x))
        say(mok == seeds, "3 at least 5 meat-eaters: " mok " of " seeds " (needs " seeds ")")
        x = pct(k / w, bk / bw); say(x >= 85 && x <= 115, sprintf("4 hunting kills per walker: %.1f %% of the baseline (85 to 115)", x))
        x = pct(av, wd); say(x <= 10, sprintf("4 killers killed for a grudge: %.1f %% of deaths by wounds (at most 10)", x))
        x = pct(g / d, bg / bd); say(x >= 85, sprintf("5 age at death of holders: %.1f %% of the baseline (at least 85)", x))
    }' "$TMP/base" "$TMP/now"
