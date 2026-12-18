"""Cases for tools/coop/check.py uses_judged's throw rule and census_judged's map-placed rule, on made-up two-game
records (no game data).

A wake one game logs alone is excused as its own game's paired throw's use only when the other game's paired throw had a
wake of its own, tied to that throw: the wake its shot took, or one whose line names its shooter. Only the nearest throw
is asked, within USE_THROW_S and USE_PAIR_M. A thing no enemy made, made at the other game's no-maker make of its name,
is left out as map-placed only while its game holds no more of them live there than the other game ever did.
Run: .venv\\Scripts\\python.exe tests\\coop_check_uses.py"""
import contextlib, io, json, os, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
import check  # noqa: E402

N = 'Rock_Weapon'
ENEMY = 'r00000000aaaaaaaa'
OTHER = 'r00000000bbbbbbbb'   # (another enemy, its own rock)
P = [10.0, 0.0, 10.0]   # (every throw at one spot; both Links 5 m from it)
FAR = [19.0, 0.0, 10.0]   # (9 m from it: beyond USE_PAIR_M)
PLACED = 'Obj_PlacedThing'
Q = [12.0, 0.0, 12.0]


def wake(w):   # (a wake: its time, or (time, its line's "by", its place))
    t, by, p = (w, 'near:' + ENEMY, P) if isinstance(w, float) else (w + (P,))[:3]
    return {'k': 'wk', 't': t, 'n': N, 'p': p, 'id': '1', 'by': by, 'byn': 'Enemy_X'}


def game(d, wakes=(), throws=(), makes=(), me=1, sleeps=(), links=None, lk=()):
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, 'check.jsonl'), 'w', encoding='utf-8') as f:
        line = lambda r: f.write(json.dumps(r, separators=(',', ':')) + '\n')
        for t in range(0, 41):
            line({'k': 's', 'v': 2, 't': 1000.0 + t, 'me': me, 'world': t, 'links': links or [[15.0, 0.0, 10.0], [10.0, 0.0, 15.0]], 'a': []})
        for t0, t1, at, ps in lk:   # (Link lines, one a frame from t0 to t1: each player's place, and whether the world stood)
            for i in range(int(round((t1 - t0) * 60)) + 1):
                line({'k': 'lk', 't': t0 + i / 60, 'fr': i, 'ps': ps, 'lk': [[f'L{n}'] + list(p) + [0, 0, 0, 1, 0] for n, p in at.items()]})
        for w in wakes:
            line(wake(w))
        for t in throws:   # (a throw: its time, or (time, its shooter's key; '-' not known[, its place]))
            t, a, p = (t, ENEMY[1:], P) if isinstance(t, float) else (t + (P,))[:3]
            byn = 'Enemy_X' if a[0] != 'L' else 'Player' if a == f'L{me}' else 'PlayerPuppet_LnkV'
            line({'k': 'e', 't': t, 'w': 'u', 'a': a, 'key': N, 'byn': byn, 'p': p})
        for t, p in sleeps:   # (a pooled thing going to sleep)
            line({'k': 'sl', 't': t, 'n': N, 'p': p, 'id': '1', 'by': '', 'byn': ''})
        for i, (t, gone) in enumerate(makes):   # (a no-maker make of PLACED at Q, and its rm when it went)
            line({'k': 'mk', 't': t, 'n': PLACED, 'p': Q, 'id': f'a{i}', 'st': 4})
            if gone is not None:
                line({'k': 'rm', 't': gone, 'n': PLACED, 'id': f'a{i}'})
    open(os.path.join(d, 'totk.log'), 'w').close()


def judge(a, b, census=False):
    with tempfile.TemporaryDirectory() as td:
        args = [os.path.join(td, 'A'), os.path.join(td, 'B')]
        game(args[0], **a)
        game(args[1], **b)
        for g, x in enumerate(args):
            check.COPY_AT[g] = check.copies_of(check.log_lines(x))
        check.REACH['L'] = [[], []]
        check.REACH['n'].clear(); check.REACH['copy'].clear()
        check.REACH['owner'] = {}
        check.REACH['subj'] = check.record_subject(args)
        fail, out = [], io.StringIO()
        with contextlib.redirect_stdout(out):
            if census:
                check.census_judged(args, fail)
            else:
                check.uses_judged(args, fail, stood=[[], []])
        want = 'census: ' + PLACED if census else 'uses: ' + N
        return [f for f in fail if f.startswith(want)], out.getvalue()


T = dict   # (a game's wakes, throws or makes)
# (a Link's shot in game A, its stand-in's in game B: the Links 1,500 m from 0 0 0, as build/pose58b's Giant and build/pose1130's
# Lynel, where each line's own place is 0 0 0 and the stand-in's thing is seen waking or going to sleep beside it)
L1, L2 = [-742.0, 187.0, -1265.0], [-742.0, 187.0, -1275.0]
O = [0.0, 0.0, 0.0]


def LA(*ts, **k):
    return T(throws=[(t, 'L1', O) for t in ts], me=1, links=[L1, L2], **k)


def LB(*ts, shown=(), wakes=(), **k):
    return T(throws=[(t, 'L1', O) for t in ts], me=2, links=[L2, L1], wakes=[(t, '', p) for t, p in wakes], sleeps=[(t, p) for t, p in shown], **k)


AWAY = [-242.0, 187.0, -1265.0]
OFF = [-742.0, 187.0, -1253.0]
CASES = [
    # (name, A, B, the FAILs expected: a game letter per one, census or uses)
    ('hand-over: B woke after its throw', T(wakes=[1010.0], throws=[1010.5]), T(wakes=[1010.9], throws=[1010.6]), '', 0),
    ('ground throw: B never woke', T(wakes=[1010.0], throws=[1010.5]), T(throws=[1010.6]), 'A', 0),
    ('hand-over: A picked its rock up 0.6 s before its throw, its line naming no one', T(wakes=[(1009.9, '')], throws=[1010.5]), T(wakes=[1010.9], throws=[1010.6]), '', 0),
    ('two close throws, the first a ground throw', T(wakes=[1010.0, 1011.0], throws=[1010.5, 1011.5]), T(wakes=[1011.9], throws=[1010.6, 1011.6]), 'A', 0),
    # (must FAIL: the other game's evidence is another enemy's rock, unpaired before its throw, or taken by the throw's
    # window but its line naming another shooter by the relation)
    # (A's wake and B's evidence 1.4 s apart, so they do not pair with each other)
    ("another shooter's wake, alone, as the evidence", T(wakes=[1010.6], throws=[1011.0]), T(wakes=[(1009.2, 'near:' + OTHER)], throws=[1010.6]), 'AB', 0),
    ("another shooter's wake by the relation, in the throw's window", T(wakes=[1010.0], throws=[1010.5]), T(wakes=[(1010.9, 'rel:' + OTHER)], throws=[1010.6]), 'A', 0),
    ('the evidence 1.7 s before its throw (beyond USE_THROW_S)', T(wakes=[1010.0], throws=[1010.5]), T(wakes=[1008.9], throws=[1010.6]), 'AB', 0),
    ('the evidence 9 m from its throw (beyond USE_PAIR_M)', T(wakes=[1010.6], throws=[1011.0]), T(wakes=[(1009.2, 'near:' + ENEMY, FAR)], throws=[1010.6]), 'AB', 0),
    # (an unpaired evidence wake is its own game's throw's use too, one wake of each game: judged once, not again; a
    # second unpaired wake beside it still fails)
    # (the two wakes 1.4 s apart: they do not pair with each other)
    ('unpaired evidence: each game picked its rock up before its throw', T(wakes=[1010.6], throws=[1011.0]), T(wakes=[1009.2], throws=[1010.6]), '', 0),
    ('unpaired evidence, and a second wake in B', T(wakes=[1010.6], throws=[1011.0]), T(wakes=[1009.2, 1009.3], throws=[1010.6]), 'B', 0),
    # (the lead's re-review of 494fa03aa: the evidence in game A, judged before game B's wake claims it in one pass; an excused
    # wake naming another enemy; throws whose shooter is not known, a labelled wake not excused there; a near: line naming the
    # throw's own shooter as the evidence)
    ("evidence in A: B picked its rock up unlabelled, A's wake names the shooter", T(wakes=[(1009.2, 'near:' + ENEMY)], throws=[1010.6]), T(wakes=[(1010.6, '')], throws=[1011.0]), '', 0),
    ('the excused wake names another enemy (Bokoblin_Bone_D)', T(wakes=[(1010.0, 'near:' + OTHER)], throws=[1010.5]), T(wakes=[1010.9], throws=[1010.6]), 'A', 0),
    ('throws whose shooter is not known: the labelled wake is judged', T(wakes=[1010.0], throws=[(1010.5, '-')]), T(wakes=[1010.9], throws=[(1010.6, '-')]), 'A', 0),
    ("two wakes at one shot in B, the other the replay of A's dropped prepare (Bokoblin_Boss 2026-12-18): a shot takes one",
     T(wakes=[1009.5, 1011.0], throws=[1011.1]), T(wakes=[1010.4, 1010.4], throws=[1010.6]), '', 0),
    ("the evidence near the throw's own shooter, unabsorbed", T(wakes=[(1010.6, '')], throws=[1011.0]), T(wakes=[(1009.2, 'near:' + ENEMY)], throws=[1010.6]), '', 0),
    # (census: a map-placed thing loaded again and again in one game, one live at a time, is left out; five live at once
    # in one game against one in the other fail)
    ("a Link's three shots, its stand-in's first seen going to sleep alone (pose58b Giant)", LA(1010.0, 1011.6, 1013.2), LB(1010.03, 1011.63, 1013.23, shown=[(1010.25, L1), (1011.85, L1), (1013.45, L1)], wakes=[(1011.66, L1), (1013.26, L1)]), '', 0),
    ("a Link's shot its stand-in does not shoot, one of three", LA(1010.0, 1011.6, 1013.2), LB(1010.03, 1013.23, shown=[(1010.25, L1), (1013.45, L1)], wakes=[(1013.26, L1)]), 'A', 0),
    ("a stand-in's shot no Link shot", LA(1010.0), LB(1010.03, 1014.0, shown=[(1010.25, L1), (1014.25, L1)], wakes=[(1014.03, L1)]), 'B', 0),
    ("a stand-in's shot that shows nothing, one of two", LA(1010.0, 1012.0), LB(1010.03, 1012.03, shown=[(1010.25, L1)]), 'B', 0),
    ("a stand-in's shot whose thing wakes 500 m off", LA(1010.0, 1012.0), LB(1010.03, 1012.03, shown=[(1010.25, L1), (1012.25, AWAY)], wakes=[(1012.06, AWAY)]), 'B', 0),
    ("a stand-in's thing woken again, 3 s after its shot", LA(1010.0), LB(1010.03, shown=[(1010.25, L1)], wakes=[(1010.06, L1), (1013.0, L1)]), 'B', 0),
    ("a stand-in's thing woken again, 0.1 s after its shot", LA(1010.0), LB(1010.03, shown=[(1010.25, L1)], wakes=[(1010.06, L1), (1010.16, L1)]), 'B', 0),
    # (FAIL on the check before 2026-11-30 too, each at what the change excuses: a wake near a Link's own place by its shot)
    ("two wakes at the stand-in and no shot of it", LA(), LB(shown=[], wakes=[(1010.0, L1), (1012.0, L1)]), 'B', 0),
    ("three shots and five wakes", LA(1010.0, 1012.0, 1014.0), LB(1010.03, 1012.03, 1014.03, shown=[(1010.25, L1), (1012.25, L1), (1014.25, L1)], wakes=[(1010.06, L1), (1012.06, L1), (1012.5, L1), (1014.06, L1), (1014.5, L1)]), 'B', 0),
    ("two wakes, each 1.4 s after its shot", LA(1010.0, 1014.0), LB(1010.03, 1014.03, shown=[(1010.25, L1), (1014.25, L1)], wakes=[(1011.43, L1), (1015.43, L1)]), 'B', 0),
    ("two wakes, each 0.6 s after its shot", LA(1010.0, 1014.0), LB(1010.03, 1014.03, shown=[(1010.25, L1), (1014.25, L1)], wakes=[(1010.63, L1), (1014.63, L1)]), 'B', 0),
    ("two wakes, each 12 m from the Link that shot", LA(1010.0, 1014.0), LB(1010.03, 1014.03, shown=[(1010.25, L1), (1014.25, L1)], wakes=[(1010.06, OFF), (1014.06, OFF)]), 'B', 0),
    # (a Link's shot is placed by its Link line, one a frame, not by the once-a-second sample: build/survey-2026-12-18
    # Lynel, a stand-in in a jump attack 14 m from its sample, its wave woken beside it read "not seen there")
    ("a stand-in's shot 12 m from its sample, its Link line beside its wave", LA(1010.0, lk=[(1009.9, 1010.1, {1: OFF, 2: L2}, 0)]),
     LB(1010.03, shown=[(1010.25, OFF)], wakes=[(1010.06, OFF)], lk=[(1009.9, 1010.2, {1: OFF, 2: L2}, 0)]), '', 0),
    ("a stand-in's shot by its Link line, its wave 12 m off", LA(1010.0, lk=[(1009.9, 1010.1, {1: L1, 2: L2}, 0)]),
     LB(1010.03, shown=[(1010.25, OFF)], wakes=[(1010.06, OFF)], lk=[(1009.9, 1010.2, {1: L1, 2: L2}, 0)]), 'B', 0),
    # (a shot's wake after its game's stand: the stand is left out of the time between them. build/survey-2026-12-18
    # Giant: A's copy's EnemyShockWave shoot at 3231.23, its world stood to 3233.65, the wave woke then)
    ("a wake 2.4 s after its shot, its game stood 2.3 s between", T(wakes=[1012.4], throws=[1010.0], lk=[(1010.05, 1012.35, {1: L1}, 1)]), T(wakes=[1010.03], throws=[1010.0]), '', 0),
    ("a wake 2.4 s after its shot, its game stood 0.5 s between", T(wakes=[1012.4], throws=[1010.0], lk=[(1010.05, 1010.55, {1: L1}, 1)]), T(wakes=[1010.03], throws=[1010.0]), 'A', 0),
    ("two wakes after its shot's stand: one is its use", T(wakes=[1012.4, 1012.5], throws=[1010.0], lk=[(1010.05, 1012.35, {1: L1}, 1)]), T(wakes=[1010.03], throws=[1010.0]), 'A', 0),
    ("a wake 1.45 s after its shot, the other game stood 1.26 s between (Golem_Fort)", T(wakes=[1011.45], throws=[1010.0]),
     T(wakes=[1012.7], throws=[1010.0], lk=[(1010.2, 1012.55, {2: L2}, 1)]), '', 0),
    ('map-placed: B loads and unloads it three times, A once', T(makes=[(1001.0, None)]), T(makes=[(1002.0, 1009.0), (1012.0, 1019.0), (1030.0, None)]), '', 1),
    ('map-placed count mismatch: five at once in A, one in B', T(makes=[(1001.0 + i / 10, None) for i in range(5)]), T(makes=[(1030.0, None)]), 'A', 1),
]
bad = 0
for name, a, b, want, census in CASES:
    fails, out = judge(a, b, census)
    got = ''.join(sorted(f.split(' in game ')[1][0] for f in fails))
    ok = got == want
    bad += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {name}: FAIL lines in game(s) '{got}', expected '{want}'")
    if not ok:
        print(out)
print('all cases pass' if not bad else f'{bad} cases fail')
sys.exit(1 if bad else 0)
