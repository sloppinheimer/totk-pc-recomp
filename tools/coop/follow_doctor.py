"""Doctored follow records for follow_check.py --hit, made with no game, each a judged case of the check
(docs/coop/follow-mode.md, "How it is measured"); they go to build/follow-hit-doctored-<case>:
    python tools/coop/follow_doctor.py
From build/follow-hit-new3 (records with no hook count of their own: one is made up, rising all along):
  held:      B's camera held 100 degrees off A's from B-relative 40 to 41.5 s, camturn flat: must fail
From build/follow-hit-new4:
  long-ok:   game A's reaction bit held 6 s from B-relative 8 s, B's Link put nowhere in it: must pass
  long-put:  the same with one small put of B's Link 4 s into it: must fail
  wrongway:  at B-relative 30 s B's camera 100 degrees off A's, then a snap turning it 100 the other way: must fail
"""
import json
import shutil
import sys
from pathlib import Path

sys.path.insert(0, 'tools/coop')
import follow_check as fc

src = Path('build/follow-hit-new4')
A = [json.loads(l) for l in open(src / 'A-logs' / 'follow.jsonl')]
B = [json.loads(l) for l in open(src / 'B-logs' / 'follow.jsonl')]
t0 = B[0]['t']
rel = lambda s: (s['t'] - t0) / 1e9


def write(name, a, b):
    d = Path('build') / f'follow-hit-doctored-{name}'
    if d.exists():
        shutil.rmtree(d)
    for g, recs in (('A', a), ('B', b)):
        (d / f'{g}-logs').mkdir(parents=True)
        shutil.copy(src / f'{g}-logs' / 'totk.log', d / f'{g}-logs' / 'totk.log')
        with open(d / f'{g}-logs' / 'follow.jsonl', 'w') as f:
            for s in recs:
                f.write(json.dumps(s) + '\n')


def long_hold(put_at):
    a = [dict(s) for s in A]
    b = [dict(s) for s in B]
    S, E = 8.0, 14.0
    for s in a:
        if S <= rel(s) <= E:
            s['react'] = 1
    first = next(s for s in b if rel(s) >= S)
    last = max((s for s in b if rel(s) <= E), key=lambda s: s['t'])
    dp, df = last['puts'] - first['puts'], last['far'] - first['far']
    for s in b:
        if S <= rel(s) <= E:
            s['puts'], s['far'] = first['puts'], first['far']
        elif rel(s) > E:
            s['puts'] -= dp
            s['far'] -= df
        if put_at is not None and rel(s) >= S + put_at:
            s['puts'] += 1
    return a, b


write('long-ok', *long_hold(None))
write('long-put', *long_hold(4.0))

b = [dict(s) for s in B]
Ai = A
i = next(k for k, s in enumerate(b) if rel(s) >= 30.0)
a0, a1 = fc.at(Ai, b[i]['t']), fc.at(Ai, b[i + 1]['t'])
b[i]['cam'] = fc.wrap(a0['cam'] - 100)               # 100 off before the snap
b[i + 1]['cam'] = fc.wrap(a1['cam'] - 200)           # turned 100 the wrong way: 200 off, 160 wrapped
for s in b[i + 1:]:
    s['snaps'] = s.get('snaps', 0) + 1
write('wrongway', [dict(s) for s in A], b)
# held (from new3)
src3 = Path('build/follow-hit-new3')
A3 = fc.load(src3 / 'A-logs')
B3 = [json.loads(l) for l in open(src3 / 'B-logs' / 'follow.jsonl')]
turn = None
for k, s in enumerate(B3):
    s['hook'] = k * 5
    x = (s['t'] - B3[0]['t']) / 1e9
    if 40.0 <= x <= 41.5:
        s['cam'] = fc.wrap(fc.at(A3, s['t'])['cam'] + 100)
        turn = s['camturn'] if turn is None else turn
        s['camturn'] = turn
d = Path('build/follow-hit-doctored-held')
if d.exists():
    shutil.rmtree(d)
for g, recs in (('A', [json.loads(l) for l in open(src3 / 'A-logs' / 'follow.jsonl')]), ('B', B3)):
    (d / f'{g}-logs').mkdir(parents=True)
    shutil.copy(src3 / f'{g}-logs' / 'totk.log', d / f'{g}-logs' / 'totk.log')
    with open(d / f'{g}-logs' / 'follow.jsonl', 'w') as f:
        for s in recs:
            f.write(json.dumps(s) + chr(10))
print('written: held, long-ok, long-put, wrongway')
