r"""Cases for tools/coop/check.py sky_judged's landing places, on made-up two-game records (no game data): two that went in their
flight are compared over the tenth of a second between two samples; two that landed, or one of each, by the place alone.
Run: .venv\\Scripts\\python.exe tests\\coop_check_sky.py"""
import contextlib
import io
import json
import os
import sys
import tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
sys.argv = ['check.py']
import check  # noqa: E402


def game(d, off=0.0, side=0.0, land=False, v=142.0, late=0.0):
    """a star down one slope at v m/s, its samples 0.1 s apart, the last `off` s of flight before the other's; gone there, or landed"""
    os.makedirs(d)
    with open(os.path.join(d, 'check.jsonl'), 'w', encoding='utf-8') as f:
        line = lambda r: f.write(json.dumps(r, separators=(',', ':')) + '\n')
        line({'k': 'f', 't': 999.0, 'fr': 1})
        n = 60
        p = None
        for i in range(n):
            s = (i / 10.0 - off) * v
            p = [round(s * 0.6, 2), round(700.0 - s * 0.8, 2), round(side if i > 20 else 0.0, 2)]
            line({'k': 'sk', 't': 1000.0 + late + i / 10.0, 'n': 'FldObj_ShootingStar', 'id': 'a1', 'g': 7, 'p': p, 'rest': 0, 'st': 4})
        line({'k': 'sk', 't': 1000.0 + late + n / 10.0, 'n': 'FldObj_ShootingStar', 'id': 'a1', 'g': 7, 'p': p, 'rest': 1, **({} if land else {'gone': 1})})
        if land:
            line({'k': 'sk', 't': 1000.0 + late + n / 10.0 + 0.1, 'n': 'FldObj_ShootingStar', 'id': 'a1', 'g': 7, 'p': p, 'rest': 1})
        line({'k': 'f', 't': 1020.0, 'fr': 2})
    open(os.path.join(d, 'totk.log'), 'w').close()


CASES = [   # (name, game A's, game B's, FAIL lines)
    ('one path, gone a sample apart (build/star-wait)', {}, dict(off=0.095), 0),
    ('gone at one place', {}, {}, 0),
    ('gone 0.3 s of flight apart', {}, dict(off=0.3), 2),
    ('gone 30 m to the side', {}, dict(side=30.0), 2),
    ('gone 10 m to the side', {}, dict(side=10.0), 2),
    ('gone 10 m to the side and a sample apart', {}, dict(side=10.0, off=0.095), 2),
    ('gone a sample of flight apart, 0.8 s after it', {}, dict(off=0.095, late=0.8), 2),
    ('gone 5 s apart', {}, dict(late=5.0), 2),
    ('landed 13 m apart', dict(land=True), dict(land=True, off=0.095), 2),
    ('one landed, the other gone in flight 13 m off', dict(land=True), dict(off=0.095), 2),
    ('a slow one gone 6 m apart', dict(v=8.0), dict(v=8.0, side=6.0), 2),
]
bad = 0
for name, a, b, want in CASES:
    with tempfile.TemporaryDirectory() as td:
        args = [os.path.join(td, 'A'), os.path.join(td, 'B')]
        game(args[0], **a), game(args[1], **b)
        fail, out = [], io.StringIO()
        with contextlib.redirect_stdout(out):
            check.sky_judged(args, fail)
    fail = [f for f in fail if f.startswith('sky drop')]
    ok = len(fail) == want
    bad += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {name}: {len(fail)} found, expected {want}")
print('all cases pass' if not bad else f'{bad} cases fail')
sys.exit(1 if bad else 0)
