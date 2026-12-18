r"""Cases for tools/coop/check.py's element freezes: frozen_of (when an enemy in a game was frozen, from coop_elem.c's
condition lines), frozen_for (whose they are, by the enemy's key) and not_frozen_both with clip_uneven (a copy's clip standing in a freeze its owner's game had too is not
"held"), on made-up records (no game data). The case behind them is the survey of 2026-12-18, Chuchu: a
Zonau_Golem_Dark frozen 30 s in both games across a change of owner.
Run: .venv\Scripts\python.exe tests\coop_check_freeze.py"""
import os
import sys
import tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
import check  # noqa: E402


def cond(nm, a, b, role, ms, extra='', key=None):
    k = f' {key}' if key else ''
    return f'[host] coop: elem: enemy {nm}{k} condition {a:x} -> {b:x} (burn 1, shock 2, wet 4, frozen 8; {role}{extra}), at {ms} ms\n'


def frozen(lines):
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, 'totk.log'), 'w', encoding='utf-8') as f:
            f.writelines(lines)
        return dict(check.frozen_of(d))


G = 'Enemy_Zonau_Golem_Dark'
OWN_L = '[host] coop: en: own: '
END = 1e12
# (two enemies of one name, as the record's ids give them, both listed from second 100 to 110: P1 the one a game took
# over and that stood, P2 the other, still a copy there, frozen from 101 on)
BJ, K1, K2 = 'Enemy_Bokoblin_Junior', '1111aaaa2222bbbb', '3333cccc4444dddd'
P1, P2 = 'p' + K1, 'p' + K2
BOTH = {BJ: {P1: list(range(100, 111)), P2: list(range(100, 111))}}
ALONE = {BJ: {P1: list(range(100, 111))}}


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
     frozen([cond(G, 0, 8, 'mine', 6954358), cond(G, 8, 0, 'a copy', 6984509)]), {(G, None): [(6954.358, 6984.509)]}),
    ('frozen as a copy, thawed as owner (game B of the survey)',
     frozen([cond(G, 0, 8, 'a copy', 6954419), cond(G, 8, 0, 'mine', 6984418)]), {(G, None): [(6954.419, 6984.418)]}),
    ('frozen and wet (c), shock taken off: read in hex, the suffix kept apart',
     frozen([cond(G, 0, 0xc, 'mine', 1000, ', shock taken off'), cond(G, 0xc, 4, 'mine', 3000)]), {(G, None): [(1.0, 3.0)]}),
    ('frozen to the record\'s end', frozen([cond(G, 2, 0xa, 'mine', 5000)]), {(G, None): [(5.0, END)]}),
    ('two of one name with keys: each its own freeze',
     frozen([cond(BJ, 0, 8, 'a copy', 101000, key=K2), cond(BJ, 0, 8, 'mine', 102000, key=K1), cond(BJ, 8, 0, 'mine', 103000, key=K1)]),
     {(BJ, K1): [(102.0, 103.0)], (BJ, K2): [(101.0, END)]}),
    # (the regression of Codex's review, 2026-12-18: the other one's freeze exempted the stood one by name)
    ('two of one name, the other one frozen (keyed): none for this one',
     check.frozen_for(frozen([cond(BJ, 0, 8, 'a copy', 101000, key=K2)]), P1, BJ, BOTH), []),
    ('two of one name, the other one frozen (keyed): its own for it',
     check.frozen_for(frozen([cond(BJ, 0, 8, 'a copy', 101000, key=K2)]), P2, BJ, BOTH), [(101.0, END)]),
    ('two of one name listed, a freeze line with no key (older build): not used',
     check.frozen_for(frozen([cond(BJ, 0, 8, 'a copy', 101000)]), P1, BJ, BOTH), []),
    ('one of that name listed, a freeze line with no key: used',
     check.frozen_for(frozen([cond(BJ, 0, 8, 'a copy', 101000)]), P1, BJ, ALONE), [(101.0, END)]),
    ('the other of that name listed only before the freeze: used',
     check.frozen_for(frozen([cond(BJ, 0, 8, 'a copy', 105500), cond(BJ, 8, 0, 'a copy', 108000)]), P1, BJ,
                      {BJ: {P1: list(range(100, 111)), P2: list(range(100, 105))}}), [(105.5, 108.0)]),
    ('two of one name: the stood one\'s 180 frames stay judged (the take-over stand\'s count)',
     sum(1 for k in range(180) if any(t0 <= 102 + k / 60 <= t1 for t0, t1 in
         check.frozen_for(frozen([cond(BJ, 0, 8, 'a copy', 101000, key=K2)]), P1, BJ, BOTH))), 0),
    ('wet alone is no freeze', frozen([cond(G, 0, 4, 'mine', 1000), cond(G, 4, 0, 'mine', 2000)]), {}),
    ('a copy frozen midway with its owner: not held', held(COPY, OWN, FZ_COPY, FZ_OWN), 0.0),
    ('the same, no freeze lines: held (the survey\'s 44.9 %)', held(COPY, OWN, [], []) > 0.5, True),
    ('a copy frozen while its owner is not: held', held(COPY, OWN_RUNS, FZ_COPY, []) > 0.5, True),
    ('a copy standing unfrozen while its owner is frozen: held', held(COPY, OWN, [], FZ_OWN) > 0.5, True),
    ('a copy frozen with its owner, the freezes another enemy\'s of its name: held',
     held(COPY, OWN, check.frozen_for({(BJ, K2): FZ_COPY}, P1, BJ, BOTH), check.frozen_for({(BJ, K2): FZ_OWN}, P1, BJ, BOTH)) > 0.5, True),
    # (a copy standing through its owner's deliberate hold: holds_of, the Gloom tour of 2026-12-18, a hand in B
    # through A's stand at 9075)
    ('a hold through a stand, ended',
     dict(check.holds_of([OWN_L + "MiasmaTentacle 00000000f3f36c04/2147483649 epoch 2 held through this game's stand (one of its hands holds someone) at 9075673126017",
                          OWN_L + "MiasmaTentacle 00000000f3f36c04/2147483649 epoch 2 stand hold ended (this game runs again) at 9077456409481"])),
     {'00000000f3f36c04': [(9075.673126017, 9077.456409481, 'one of its hands holds someone')]}),
    ('a menu hold to the record\'s end',
     dict(check.holds_of([OWN_L + "Enemy_Golem_A 1111aaaa2222bbbb/1 epoch 1 held through this game's menu (this game's Link stands on or climbs it) at 5000000000"])),
     {'1111aaaa2222bbbb': [(5.0, float('inf'), "this game's Link stands on or climbs it")]}),
    ('a stand inside its owner\'s hold: kept', check.hold_covers([(9075.67, 9077.46, 'x')], 9075.0, 9077.5), 'x'),
    ('a stand past its hold\'s end: judged (Codex\'s review)', check.hold_covers([(95.0, 99.5, 'x')], 100.0, 104.0), None),
    ('a stand running on 2 s past its hold: judged', check.hold_covers([(95.0, 102.0, 'x')], 100.0, 110.0), None),
    ('an end with no start: nothing', dict(check.holds_of([OWN_L + "MiasmaSwarm 81b64a1d67fcdf40/1 epoch 2 stand hold ended (this game runs again) at 9077456409481"])), {}),
]
bad = [(n, got, want) for n, got, want in CASES if got != want]
for n, got, want in bad:
    print(f'FAIL {n}: {got}, not {want}')
print(f'{len(CASES) - len(bad)} of {len(CASES)} cases')
sys.exit(1 if bad else 0)
