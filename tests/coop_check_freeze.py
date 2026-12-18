r"""Cases for tools/coop/check.py's element freezes: frozen_of (when an enemy in a game was frozen, from coop_elem.c's
condition lines) and not_frozen_both with clip_uneven (a copy's clip standing in a freeze its owner's game had too is not
"held"), on made-up records (no game data). The case behind them is the survey of 2026-12-18, Chuchu: a
Zonau_Golem_Dark frozen 30 s in both games across a change of owner.
Run: .venv\Scripts\python.exe tests\coop_check_freeze.py"""
import os
import sys
import tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
import check  # noqa: E402


def cond(nm, a, b, role, ms, extra=''):
    return f'[host] coop: elem: enemy {nm} condition {a:x} -> {b:x} (burn 1, shock 2, wet 4, frozen 8; {role}{extra}), at {ms} ms\n'


def frozen(lines):
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, 'totk.log'), 'w', encoding='utf-8') as f:
            f.writelines(lines)
        return dict(check.frozen_of(d))


G = 'Enemy_Zonau_Golem_Dark'
END = 1e12


def clip(t0, n, steps, cmd='66bbee92', clock=0.0):
    """n frames 1/60 s apart from t0, slot 0's clock stepping by steps(k) at frame k"""
    rows = []
    for k in range(n):
        clock += steps(k) if k else 0.0
        rows.append((t0 + k / 60.0, [0, 0, 0], [0, 0, 0, 1], cmd, clock, None, None, None, None, None))
    return rows


# (a clip that runs 40 frames and then stands 600, a freeze half a second in; its owner's the same 80 ms earlier)
COPY = clip(100.08, 640, lambda k: 0.5 if k < 40 else 0.0)
OWN = clip(100.0, 640, lambda k: 0.5 if k < 40 else 0.0)
FZ_OWN = [(100.0 + 40 / 60.0, END)]
FZ_COPY = [(100.08 + 41 / 60.0, END)]
# (and a copy standing in the same way while its owner's runs on, unfrozen)
OWN_RUNS = clip(100.0, 640, lambda k: 0.5)


def held(cop, own, fz_copy, fz_own):
    v, n = check.clip_uneven(check.not_frozen_both(cop, fz_copy, fz_own, 0.08), own, 0.08)
    return round(v or 0.0, 3)


CASES = [
    ('frozen as owner, thawed as a copy (game A of the survey)',
     frozen([cond(G, 0, 8, 'mine', 6954358), cond(G, 8, 0, 'a copy', 6984509)]), {G: [(6954.358, 6984.509)]}),
    ('frozen as a copy, thawed as owner (game B of the survey)',
     frozen([cond(G, 0, 8, 'a copy', 6954419), cond(G, 8, 0, 'mine', 6984418)]), {G: [(6954.419, 6984.418)]}),
    ('frozen and wet (c), shock taken off: read in hex, the suffix kept apart',
     frozen([cond(G, 0, 0xc, 'mine', 1000, ', shock taken off'), cond(G, 0xc, 4, 'mine', 3000)]), {G: [(1.0, 3.0)]}),
    ('frozen to the record\'s end', frozen([cond(G, 2, 0xa, 'mine', 5000)]), {G: [(5.0, END)]}),
    ('wet alone is no freeze', frozen([cond(G, 0, 4, 'mine', 1000), cond(G, 4, 0, 'mine', 2000)]), {}),
    ('a copy frozen midway with its owner: not held', held(COPY, OWN, FZ_COPY, FZ_OWN), 0.0),
    ('the same, no freeze lines: held (the survey\'s 44.9 %)', held(COPY, OWN, [], []) > 0.5, True),
    ('a copy frozen while its owner is not: held', held(COPY, OWN_RUNS, FZ_COPY, []) > 0.5, True),
    ('a copy standing unfrozen while its owner is frozen: held', held(COPY, OWN, [], FZ_OWN) > 0.5, True),
]
bad = [(n, got, want) for n, got, want in CASES if got != want]
for n, got, want in bad:
    print(f'FAIL {n}: {got}, not {want}')
print(f'{len(CASES) - len(bad)} of {len(CASES)} cases')
sys.exit(1 if bad else 0)
