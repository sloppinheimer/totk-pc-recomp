"""Doctored follow records for follow_check.py --hit, made with no game: each is a judged case of the check
(docs/coop/follow-mode.md, "How it is measured"). Each goes to build/follow-hit-doctored-<case>, is checked with
follow_check.py --hit, and the script exits 1 when a verdict is not the one expected (0 pass, 1 fail):
    python tools/coop/follow_doctor.py
It needs the hit runs' records it starts from, build/follow-hit-new3 and build/follow-hit-new4, which are not in the
repository (build/ is ignored): made by tools/coop/follow_test.ps1 -Hit -Tag follow-hit-new3 / -new4. Without them it
says so and exits 2.
From follow-hit-new3 (its records have no free or hook count of their own: both are made up, flat where its own lock-on
held the free camera off, 36.9 to 38.8 s):
  dead-follow  B's camera held 100 degrees off A's from B-relative 40 to 41.5 s, camturn flat, the free camera running
               (free rising) and the follow turning nothing (hook flat): fails
  own-mode     the same with the free camera not running (free flat: B's camera in a mode of its own): passes
From follow-hit-new4:
  long-ok      game A's reaction bit held 6 s from B-relative 8 s, B's Link put nowhere in it: passes
  long-put     the same with one small put of B's Link 4 s into it: fails
  wrongway     at B-relative 30 s B's camera 100 degrees off A's, then a snap turning it 100 the other way: fails
"""
import json
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import follow_check as fc

ROOT = HERE.parent.parent
BUILD = ROOT / 'build'


def read(src, g):
    return [json.loads(l) for l in open(src / f'{g}-logs' / 'follow.jsonl', encoding='utf-8')]


def write(name, src, a, b):
    d = BUILD / f'follow-hit-doctored-{name}'
    if d.exists():
        shutil.rmtree(d)
    for g, recs in (('A', a), ('B', b)):
        (d / f'{g}-logs').mkdir(parents=True)
        shutil.copy(src / f'{g}-logs' / 'totk.log', d / f'{g}-logs' / 'totk.log')
        with open(d / f'{g}-logs' / 'follow.jsonl', 'w', encoding='utf-8') as f:
            for s in recs:
                f.write(json.dumps(s) + '\n')
    return d


def held(src, free_runs):
    """B's camera 100 degrees off A's from B-relative 40 to 41.5 s, camturn flat; hook flat there, free rising or not"""
    A, B = read(src, 'A'), read(src, 'B')
    t0 = B[0]['t']
    turn = hook = free = None
    calls = 0
    for k, s in enumerate(B):
        x = (s['t'] - t0) / 1e9
        # (the made-up counts rise 5 a sample, but not from 36.9 to 38.8 s, where new3's own free camera was not
        # updated: B's own lock-on, its camturn and camfix flat)
        if not 36.9 <= x <= 38.8:
            calls += 5
        s['hook'], s['free'] = calls, calls
        if 40.0 <= x <= 41.5:
            s['cam'] = fc.wrap(fc.at(A, s['t'])['cam'] + 100)
            turn = s['camturn'] if turn is None else turn
            hook = s['hook'] if hook is None else hook
            free = s['free'] if free is None else free
            s['camturn'], s['hook'] = turn, hook
            if not free_runs:
                s['free'] = free
    return A, B


def long_hold(src, put_at):
    A, B = read(src, 'A'), read(src, 'B')
    t0 = B[0]['t']
    rel = lambda s: (s['t'] - t0) / 1e9
    S, E = 8.0, 14.0
    for s in A:
        if S <= rel(s) <= E:
            s['react'] = 1
    first = next(s for s in B if rel(s) >= S)
    last = max((s for s in B if rel(s) <= E), key=lambda s: s['t'])
    dp, df = last['puts'] - first['puts'], last['far'] - first['far']
    for s in B:
        if S <= rel(s) <= E:
            s['puts'], s['far'] = first['puts'], first['far']
        elif rel(s) > E:
            s['puts'] -= dp
            s['far'] -= df
        if put_at is not None and rel(s) >= S + put_at:
            s['puts'] += 1
    return A, B


def wrong_way(src):
    A, B = read(src, 'A'), read(src, 'B')
    t0 = B[0]['t']
    i = next(k for k, s in enumerate(B) if (s['t'] - t0) / 1e9 >= 30.0)
    a0, a1 = fc.at(A, B[i]['t']), fc.at(A, B[i + 1]['t'])
    B[i]['cam'] = fc.wrap(a0['cam'] - 100)          # 100 off before the snap
    B[i + 1]['cam'] = fc.wrap(a1['cam'] - 200)      # turned 100 the wrong way: 200 off, 160 wrapped
    for s in B[i + 1:]:
        s['snaps'] = s.get('snaps', 0) + 1
    return A, B


def main():
    n3, n4 = BUILD / 'follow-hit-new3', BUILD / 'follow-hit-new4'
    missing = [str(p) for p in (n3, n4) if not (p / 'B-logs' / 'follow.jsonl').is_file()]
    if missing:
        print('follow_doctor: the records it starts from are missing: ' + ', '.join(missing))
        return 2
    cases = [('dead-follow', n3, held(n3, True), 1), ('own-mode', n3, held(n3, False), 0),
             ('long-ok', n4, long_hold(n4, None), 0), ('long-put', n4, long_hold(n4, 4.0), 1),
             ('wrongway', n4, wrong_way(n4), 1)]
    bad = 0
    for name, src, (a, b), want in cases:
        d = write(name, src, a, b)
        r = subprocess.run([sys.executable, str(HERE / 'follow_check.py'), str(d / 'A-logs'), str(d / 'B-logs'), '--hit'],
                           capture_output=True, text=True)
        # (the exit code and the verdict line both: a crash of the check also exits 1, and must not count as its FAIL)
        line = next((l for l in r.stdout.splitlines() if l.startswith(('follow_check: --hit PASS', 'follow_check: --hit FAIL'))), None)
        verdict = line or ('no verdict line: ' + (r.stdout + r.stderr).strip()[-200:])
        ok = r.returncode == want and line is not None and line.startswith('follow_check: --hit ' + ('PASS' if want == 0 else 'FAIL'))
        bad += not ok
        print(f"follow_doctor: {name}: exit {r.returncode}, {'as expected' if ok else 'expected %d' % want}: {verdict[:160]}")
    print(f"follow_doctor: {'all' if not bad else len(cases) - bad} of {len(cases)} cases as expected")
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
