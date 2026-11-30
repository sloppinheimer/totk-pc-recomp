"""Cases for tools/coop/check.py charges_judged (the sparks of the fruit on an enemy's arrow as its bow is drawn), on
made-up two-game records (no game data).

Game A runs an archer, game B shows its copy. The case that must fail is the one the tester saw on 2026-11-29: both games
wake the fruit and shoot the arrow, and it sparks in A only.
Run: .venv\\Scripts\\python.exe tests\\coop_check_charges.py"""
import contextlib, io, json, os, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
sys.argv = ['check.py']
import check  # noqa: E402

E = 'p00000000aaaaaaaa'
NAMES = {E: 'Enemy_Archer'}
check.logf = lambda d, n: os.path.join(d, n)


def arrow(t, c, rec='669e0164/3', fruit='ElectricalFruit', evs=(('on', 1.0), ('full', 1.8), ('off', 1.8))):
    def row(dt, ev):
        return {'k': 'ac', 't': t + dt, 'a': E, 'n': fruit, 'rec': rec, 'c': c, 'ev': ev, 'r': 0.5}
    return [row(0, 'fruit')] + [row(dt, ev) for ev, dt in evs]


def run(A, B, copy_shown=True):
    """charges_judged on the two record lists: (its count, the FAIL texts, what it printed)"""
    with tempfile.TemporaryDirectory() as d:
        S = []
        for g, rows in enumerate((A, B)):
            os.makedirs(os.path.join(d, 'AB'[g]))
            S.append([{'k': 's', 't': 1000.0 + t, 'a': [{'id': E, 'r': 'oc'[g]}] if g == 0 or copy_shown else []} for t in range(40)])
            with open(os.path.join(d, 'AB'[g], 'check.jsonl'), 'w', encoding='utf-8') as f:
                for r in S[g] + rows:
                    f.write(json.dumps(r, separators=(',', ':')) + '\n')
        fail, out = [], io.StringIO()
        with contextlib.redirect_stdout(out):
            n = check.charges_judged([os.path.join(d, 'A'), os.path.join(d, 'B')], S[0], S[1], NAMES, fail)
        return n, fail, out.getvalue()


bad = 0


def want(what, got, n, text=''):
    global bad
    ok = got[0] == n and (n > 0) == bool(got[1]) and any(text in f for f in got[1] or [''] if text or not got[1])
    bad += not ok
    print(('ok    ' if ok else 'WRONG ') + f'{what}: {got[0]} (want {n})' + ('' if ok else f'\n{got[1]}\n{got[2]}'))


o = arrow(1010.0, 0)
want('sparks in both games', run(o, arrow(1010.1, 1)), 0)
got = run(o, arrow(1010.1, 1, evs=()))
want("the fruit in both, the sparks in its owner's only (2026-11-29)", got, 2, "the draw's sparks in its owner's game only")
print(got[2], end='')
want("the copy stays at the draw's sparks", run(o, arrow(1010.1, 1, evs=(('on', 1.0),))), 2, 'not ended')
want('the sparks begun twice on the copy', run(o, arrow(1010.1, 1, evs=(('on', 1.0), ('on', 1.2), ('full', 1.8), ('off', 1.8)))), 1, 'begun 2 times')
want('the sparks a second and a half late', run(o, arrow(1010.1, 1, evs=(('on', 2.5), ('full', 1.8), ('off', 2.6)))), 1, 'off its owner')
want('the sparks on the copy only', run(arrow(1010.0, 0, evs=()), arrow(1010.1, 1)), 2, 'on the copy only')
want('no fruit on the copy', run(o, []), 1, 'no fruit was woken')
want('the enemy not shown in the other game', run(o, [], copy_shown=False), 0)
want('its fruit a FireFruit, the same', run(arrow(1010.0, 0, fruit='FireFruit'), arrow(1010.1, 1, fruit='FireFruit', evs=())), 2, 'FireFruit')
want("a BombFruit, which has the end's only", run(arrow(1010.0, 0, fruit='BombFruit', evs=(('full', 1.8),)), arrow(1010.1, 1, fruit='BombFruit', evs=())), 1, "the sparks at the draw's end")
want('a draw given up, ended in both', run(arrow(1010.0, 0, evs=(('on', 1.0), ('off', 1.3))), arrow(1010.1, 1, evs=(('on', 1.0), ('off', 1.3)))), 0)
want('an arrow put away before its draw', run(arrow(1010.0, 0, evs=()), arrow(1010.1, 1, evs=())), 0)
want('a second arrow of the same record, 10 s on', run(o + arrow(1020.0, 0), arrow(1010.1, 1) + arrow(1020.1, 1, evs=())), 2, '(1 arrows)')
want('a change of owner near it', run(o, arrow(1010.1, 1, evs=()) + arrow(1012.0, 0, rec='669e0164/4', evs=())), 0)
want('a record of a build before the lines', run([], []), 0)
sys.exit(bad != 0)
