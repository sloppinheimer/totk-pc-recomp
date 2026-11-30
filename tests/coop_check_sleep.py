r"""Cases for tools/coop/check.py sleeps_judged (a sleeper wakes when its game's Link comes near), on made-up two-game
records (no game data). The case that must fail is the one the tester saw on 2026-11-30: Pebblits asleep with the Link of
the game that runs them 1.1 m off.
Run: .venv\Scripts\python.exe tests\coop_check_sleep.py"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
sys.argv = ['check.py']
import check  # noqa: E402


def run(d, clip='SleepForward_A', role='o', name='Enemy_Golem_Little', world=1.0, other=None, grs=None):
    """one game with a Pebblit d[t] m from its Link in second t, the other with none; the lines that failed"""
    S = [{'k': 's', 't': 1000.0 + t, 'world': 50.0 + t * world, 'links': [[0, 0, 0], [other if other is not None else x, 0, 0]],
          'a': [dict({'id': 'p1', 'n': name, 'st': 4, 'ds': 0, 'r': role, 'p': [x, 0, 0], 'anim': [[clip[t] if isinstance(clip, list) else clip, 1.0]]},
                     **({'grs': grs} if grs else {}))]} for t, x in enumerate(d)]
    fail = []
    check.sleeps_judged(S, [], fail)
    return len(fail)


CASES = [
    ('the Link 1.1 m off for 5 s (the play)', run([1.1] * 5), 1),
    ('the same, its controller in the air', run([1.1] * 5, grs=[1, 0]), 1),
    ('7.9 m off', run([7.9] * 5), 1),
    ('8.1 m off, at the edge of its range', run([8.1] * 5), 0),
    ('passing by, two seconds', run([20, 5, 5, 20, 20]), 0),
    ('two passes of two seconds', run([5, 5, 20, 5, 5]), 0),
    ('woken in the third second', run([5] * 5, clip=['SleepForward_A', 'SleepForward_A', 'GetUp', 'Run', 'Run']), 0),
    ('awake', run([2] * 5, clip='Wait'), 0),
    ('a copy: its owner wakes it', run([2] * 5, role='c'), 0),
    ('the world standing (a menu)', run([2] * 5, world=0.0), 0),
    ('only the other player near: that game runs no search of it', run([20] * 5, other=20), 0),
    ('another kind', run([2] * 5, name='Enemy_Bokoblin_Junior'), 0),
]
bad = [(n, got, want) for n, got, want in CASES if got != want]
for n, got, want in bad:
    print(f'FAIL {n}: {got}, not {want}')
print(f'{len(CASES) - len(bad)} of {len(CASES)} cases')
sys.exit(1 if bad else 0)
