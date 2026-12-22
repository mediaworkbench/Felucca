#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Part of Felucca: free software under the GNU General Public License, version 3 only (see LICENSE)
"""DrumBrain's genre styles: a model of DrumBrain's form (assets/drumbrain/model.js) from our pattern files, for
tools/gen_dbrain.py. A port of DrumBrain's trainer, model.csx (Michael Ganss, github.com/mganss/DrumBrain at 95a7cb4,
MIT: LICENSES/MIT-DrumBrain.txt), as it is but for its input:

- per pattern and instrument (AC BD SD LT MT HT RS CP CB CY OH CH) that plays at all: the text is ^ and the steps in
  beat blocks of 4 joined by -, at the pattern's own length (16 or 32 steps);
- IPMotif: the incremental parse of each text into one dictionary per style and instrument, phrase -> count;
- IPContinuation: every phrase that does not end in - or ^ is its prefix's continuation by its last symbol, with the
  phrase's count; the odds are the counts over their sum.

One style per genre, from that genre's patterns alone (model.csx's "all" of them; no house / breaks split). An
instrument no pattern of the genre plays has no text, so no dictionary: it gets {"": {"0": 1.0}} (never plays), the
lookup (C and generator) needing the empty context.

The pattern files (assets/drumbrain/grooves.txt ours, grooves_uma.txt U-MA's): # a comment; a pattern is a line
STYLE NAME, then a row per instrument that plays, KEY STEPS (16 or 32, all rows of a pattern alike): . rest, x a hit,
X a high hit, f a flam (DrumBrain's 0 1 2 5); a blank line ends it.

  train_dbrain.py --test      the self-test (tests/run_tests.sh)
  train_dbrain.py [--dump]    the counts per style (--dump: the model as JSON)
"""
import json
import sys
from pathlib import Path

DIR = Path(__file__).resolve().parent.parent / "assets" / "drumbrain"
FILES = [DIR / "grooves_uma.txt", DIR / "grooves.txt"]
GENRES = ["HOUSE", "TECHNO", "HIPHOP", "BREAKS"]     # dbrain.c DB_HOUSE .. in this order
KEYS = ["AC", "BD", "SD", "LT", "MT", "HT", "RS", "CP", "CB", "CY", "OH", "CH"]   # model.js's instrument order
SYM = {".": "0", "x": "1", "X": "2", "f": "5"}


def load(paths=FILES):
    """[(style, name, {key: text of 0 1 2 5})] in file order"""
    pats = []
    for path in paths:
        cur = None
        for no, line in enumerate(path.read_text().splitlines() + [""], 1):
            line = line.split("#", 1)[0].rstrip()
            where = f"{path.name}:{no}"
            if not line:
                if cur:
                    assert len(cur[2]) > 0, f"{where}: an empty pattern"
                    pats.append(cur)
                cur = None
                continue
            w = line.split()
            assert len(w) == 2, f"{where}: {line!r}"
            if cur is None:
                assert w[0] in GENRES, f"{where}: style {w[0]}"
                cur = (w[0], w[1], {})
                continue
            k, s = w
            assert k in KEYS and k not in cur[2], f"{where}: row {k}"
            assert len(s) in (16, 32) and set(s) <= set(SYM), f"{where}: steps {s!r}"
            assert all(len(v) == len(s) for v in cur[2].values()), f"{where}: rows of unlike length"
            cur[2][k] = "".join(SYM[c] for c in s)
    return pats


def ip_motif(text, d):
    motif = ""
    for c in text:
        motif += c
        if motif in d:
            d[motif] += 1
        else:
            d[motif] = 1
            motif = ""


def ip_continuation(d1):
    d2 = {}
    for key, n in d1.items():
        k = key[-1]
        if k not in "-^":
            v = d2.setdefault(key[:-1], {})
            v[k] = v.get(k, 0) + n
    return {w: {k: c / sum(v.values()) for k, c in v.items()} for w, v in d2.items()}


def text_of(steps):
    return "^" + "-".join(steps[i:i + 4] for i in range(0, len(steps), 4))


def train(pats):
    """12 continuation dictionaries (model.js's form) from patterns of one style"""
    dicts = [{} for _ in KEYS]
    for _, _, rows in pats:
        for i, k in enumerate(KEYS):
            s = rows.get(k, "")
            if any(c != "0" for c in s):
                ip_motif(text_of(s), dicts[i])
    return [ip_continuation(d) if d else {"": {"0": 1.0}} for d in dicts]


def model(paths=FILES):
    """{genre: 12 dictionaries} in GENRES order"""
    pats = load(paths)
    return {g: train([p for p in pats if p[0] == g]) for g in GENRES}


def self_test():
    # ^1000-1000-1000-1000, parsed by hand: ^ 1 0 00 - 10 00- 100 0- 1000 (1 0 x4, 00 10 100 x2 or 3, the rest once)
    d = {}
    ip_motif(text_of("1000100010001000"), d)
    assert d == {"^": 1, "1": 4, "0": 4, "00": 2, "-": 1, "10": 3, "00-": 1, "100": 2, "0-": 1, "1000": 1}, d
    c = ip_continuation(d)
    assert c == {"": {"1": 0.5, "0": 0.5}, "0": {"0": 1.0}, "1": {"0": 1.0}, "10": {"0": 1.0},
                 "100": {"0": 1.0}}, c
    # a second text goes on with the same dictionary; the motif starts empty
    ip_motif(text_of("1010"), d)       # ^1010: ^ (2) then ^1 new; 0 (5) then 01 new; 0 (6), the text ends
    assert d["^"] == 2 and d["^1"] == 1 and d["01"] == 1 and d["0"] == 6 and len(d) == 12, d
    m = train([("HOUSE", "a", {"BD": "1000100010001000"})])
    assert m[1] == c and all(m[i] == {"": {"0": 1.0}} for i in range(12) if i != 1), m
    assert text_of("1" * 32).count("-") == 7 and len(text_of("1" * 32)) == 40
    pats = load()
    for g in GENRES:                   # every genre has patterns and every kick table a start
        assert any(p[0] == g for p in pats), g
    for g, ds in model().items():
        assert len(ds) == 12 and all("" in x for x in ds), g
        assert all(set(v) <= set("0125") and abs(sum(v.values()) - 1) < 1e-9 for x in ds for v in x.values()), g
    print("train_dbrain: self-test OK")


def main():
    if "--test" in sys.argv:
        self_test()
        return
    m = model()
    if "--dump" in sys.argv:
        print(json.dumps(m, indent=1))
        return
    pats = load()
    for g in GENRES:
        n = sum(p[0] == g for p in pats)
        print(f"{g}: {n} patterns, {sum(len(x) for x in m[g])} contexts")


if __name__ == "__main__":
    main()
