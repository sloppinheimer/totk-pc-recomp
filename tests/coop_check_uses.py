"""Cases for tools/coop/check.py uses_judged's throw rule, on made-up two-game records (no game data).

A wake one game logs alone is excused as its own game's paired throw's use only when the other game's paired throw had a
wake of its own; only the nearest throw is asked. Run: .venv\\Scripts\\python.exe tests\\coop_check_uses.py"""
import contextlib, io, json, os, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
sys.argv = ['check.py']
import check  # noqa: E402

N = 'Rock_Weapon'
ENEMY = 'r00000000aaaaaaaa'
P = [10.0, 0.0, 10.0]   # (every wake and throw at one spot; both Links 5 m from it)


def game(d, wakes, throws):
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, 'check.jsonl'), 'w', encoding='utf-8') as f:
        for t in range(0, 41):
            f.write(json.dumps({'k': 's', 'v': 2, 't': 1000.0 + t, 'me': 1, 'world': t, 'links': [[15.0, 0.0, 10.0], [10.0, 0.0, 15.0]], 'a': []}, separators=(',', ':')) + '\n')
        for t in wakes:
            f.write(json.dumps({'k': 'wk', 't': t, 'n': N, 'p': P, 'id': '1', 'by': 'near:' + ENEMY, 'byn': 'Enemy_X'}, separators=(',', ':')) + '\n')
        for t in throws:
            f.write(json.dumps({'k': 'e', 't': t, 'w': 'u', 'a': ENEMY[1:], 'key': N, 'byn': 'Enemy_X', 'p': P}, separators=(',', ':')) + '\n')
    open(os.path.join(d, 'totk.log'), 'w').close()


def judge(a, b):
    with tempfile.TemporaryDirectory() as td:
        args = [os.path.join(td, 'A'), os.path.join(td, 'B')]
        game(args[0], *a)
        game(args[1], *b)
        for g, x in enumerate(args):
            check.COPY_AT[g] = check.copies_of(check.log_lines(x))
        check.REACH['L'] = [[], []]
        check.REACH['n'].clear(); check.REACH['copy'].clear()
        check.REACH['owner'] = {}
        check.REACH['subj'] = check.record_subject(args)
        fail, out = [], io.StringIO()
        with contextlib.redirect_stdout(out):
            check.uses_judged(args, fail, stood=[[], []])
        return [f for f in fail if f.startswith('uses: ' + N)], out.getvalue()


CASES = [
    # (name, A (wakes, throws), B (wakes, throws), the FAILs expected: a game letter per one)
    ('hand-over: B woke after its throw', ([1010.0], [1010.5]), ([1010.9], [1010.6]), ''),
    ('ground throw: B never woke', ([1010.0], [1010.5]), ([], [1010.6]), 'A'),
    ('two close throws, the first a ground throw', ([1010.0, 1011.0], [1010.5, 1011.5]), ([1011.9], [1010.6, 1011.6]), 'A'),
]
bad = 0
for name, a, b, want in CASES:
    fails, out = judge(a, b)
    got = ''.join(sorted(f.split(' in game ')[1][0] for f in fails))
    ok = got == want
    bad += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {name}: FAIL lines in game(s) '{got}', expected '{want}'")
    if not ok:
        print(out)
print('all cases pass' if not bad else f'{bad} cases fail')
sys.exit(1 if bad else 0)
