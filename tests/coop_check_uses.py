"""Cases for tools/coop/check.py uses_judged's throw rule and census_judged's map-placed rule, on made-up two-game
records (no game data).

A wake one game logs alone is excused as its own game's paired throw's use only when the other game's paired throw had a
wake of its own, tied to that throw: the wake its shot took, or one whose line names its shooter. Only the nearest throw
is asked, within USE_THROW_S and USE_PAIR_M. A thing no enemy made, made at the other game's no-maker make of its name,
is left out as map-placed only while its game holds no more of them live there than the other game ever did.
Run: .venv\\Scripts\\python.exe tests\\coop_check_uses.py"""
import contextlib, io, json, os, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
sys.argv = ['check.py']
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


def game(d, wakes=(), throws=(), makes=(), inside=(), meat=(), came=None):
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, 'check.jsonl'), 'w', encoding='utf-8') as f:
        line = lambda r: f.write(json.dumps(r, separators=(',', ':')) + '\n')
        for t in range(0, 41):
            line({'k': 's', 'v': 2, 't': 1000.0 + t, 'me': 1, 'world': t, 'links': [[15.0, 0.0, 10.0], [10.0, 0.0, 15.0]], 'a': []})
        for w in wakes:
            line(wake(w))
        for t in throws:   # (a throw: its time, or (time, its shooter's key; '-' not known))
            t, a = (t, ENEMY[1:]) if isinstance(t, float) else t
            line({'k': 'e', 't': t, 'w': 'u', 'a': a, 'key': N, 'byn': 'Enemy_X', 'p': P})
        for i, (t, gone) in enumerate(makes):   # (a no-maker make of PLACED at Q, and its rm when it went)
            line({'k': 'mk', 't': t, 'n': PLACED, 'p': Q, 'id': f'a{i}', 'st': 4})
            if gone is not None:
                line({'k': 'rm', 't': gone, 'n': PLACED, 'id': f'a{i}'})
        for i, (t, p) in enumerate(inside):   # (a make of PLACED at p by a tree the sync has no line of, its relation known)
            line({'k': 'mk', 't': t, 'n': PLACED, 'p': p, 'id': f'b{i}', 'st': 4, 'by': 'rel:p00000000cccccccc', 'byn': 'Obj_Tree'})
        for i, (t, gone) in enumerate(meat):   # (a make of PLACED near ENEMY, and its rm when it went)
            line({'k': 'mk', 't': t, 'n': PLACED, 'p': Q, 'id': f'c{i}', 'st': 4, 'by': 'near:p' + ENEMY[1:], 'byn': 'Enemy_X'})
            line({'k': 'rm', 't': gone, 'n': PLACED, 'id': f'c{i}'})
    with open(os.path.join(d, 'totk.log'), 'w') as f:
        if came is not None:
            f.write(f"[host] coop: en: own: Enemy_X {'0' * 8}{ENEMY[-8:]}/1 epoch 1 this game's actor is its copy (the actor appeared) at {int(came * 1e9)}\n")


def judge(a, b, census=False):
    with tempfile.TemporaryDirectory() as td:
        args = [os.path.join(td, 'A'), os.path.join(td, 'B')]
        game(args[0], **a)
        game(args[1], **b)
        for g, x in enumerate(args):
            check.COPY_AT[g] = check.copies_of(check.log_lines(x))
        check.REACH['L'] = [[(1000.0 + t, 15.0, 10.0) for t in range(41)] for _ in (0, 1)] if a.get('inside') else [[], []]   # (each game's own Link, by second)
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
    ("the evidence near the throw's own shooter, unabsorbed", T(wakes=[(1010.6, '')], throws=[1011.0]), T(wakes=[(1009.2, 'near:' + ENEMY)], throws=[1010.6]), '', 0),
    # (census: a map-placed thing loaded again and again in one game, one live at a time, is left out; five live at once
    # in one game against one in the other fail)
    ('map-placed: B loads and unloads it three times, A once', T(makes=[(1001.0, None)]), T(makes=[(1002.0, 1009.0), (1012.0, 1019.0), (1030.0, None)]), '', 1),
    ('map-placed count mismatch: five at once in A, one in B', T(makes=[(1001.0 + i / 10, None) for i in range(5)]), T(makes=[(1030.0, None)]), 'A', 1),
    # (a tree's child, its tree no enemy of the sync: judged by the child's own place, made inside it. The other game's Link
    # at 15 0 10)
    ('a child of a tree 77 m from the other game\'s Link', T(inside=[(1010.0, [92.0, 0.0, 10.0])]), T(), '', 1),
    ('a child of a tree 20 m from it', T(inside=[(1010.0, [35.0, 0.0, 10.0])]), T(), 'A', 1),
    # (a thing an enemy of game A had in hand, two of them, gone before game B had that enemy's actor, or after)
    ('meat gone before the other game had its enemy', T(meat=[(1010.0, 1010.4), (1010.1, 1010.4)]), T(came=1010.6), '', 1),
    ('meat in hand as the other game had its enemy', T(meat=[(1010.0, 1010.4), (1010.1, 1010.4)]), T(came=1010.2), 'A', 1),
    ('meat, and no line of the enemy in the other game', T(meat=[(1010.0, 1010.4), (1010.1, 1010.4)]), T(), 'A', 1),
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
