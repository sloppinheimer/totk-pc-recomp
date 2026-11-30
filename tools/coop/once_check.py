"""A tree that goes in one game goes in the other, and a broken thing leaves its drop in one game alone.

    python tools/coop/once_check.py A B        (two games' record folders: audit.jsonl and check.jsonl in each)

Judged by what both games recorded, not by what the sync says of itself:
  tree  a tree pulled up or cut in a game (its _Stump made there, and after it the trunk an enemy holds, or the trunk
        shown as a made object) has its stump in the other game too, when that game's Link was within NEAR_M.
  drop  no thing that is no enemy has its drop asked for in both games (audit "loot": one name, one dropper's name,
        within DROP_S and DROP_M). An arrow is never sent, so each game keeps its own: not judged. Two players breaking
        two like things at once, so near, would be named too.
  trees no whole tree is sent as a Link's made object.
Exit 1 with anything found, 2 when a record is missing or has no loot and no makes to judge.
"""
import json
import sys
from pathlib import Path

NEAR_M, DROP_S, DROP_M = 60.0, 2.0, 25.0


def dist(a, b):
    return sum((x - y) ** 2 for x, y in zip(a, b)) ** 0.5


def lines(p, want):
    with open(p, encoding='utf8', errors='replace') as f:
        for ln in f:
            if want(ln):
                try:
                    yield json.loads(ln)
                except ValueError:   # (the last line of a game that was closed)
                    pass


class Game:
    def __init__(s, d):
        d = Path(d)
        s.audit = list(lines(d / 'audit.jsonl', lambda l: l.startswith('{"t"')))
        s.mk = [m for m in lines(d / 'check.jsonl', lambda l: l.startswith('{"k":"mk"') and 'Obj_Tree' in l)]
        s.loot = {}
        for a in s.audit:
            for e in a.get('loot', []):
                if e.get('ev') == 'noted' and not e.get('letgo') and not e.get('by', '').startswith('Enemy_') and 'Arrow' not in e['name']:
                    s.loot.setdefault(e['n'], e)

    def link_near(s, t, p):
        at = [a['me']['p'] for a in s.audit if abs(a['t'] - t) < 3]
        return any(dist(q, p) < NEAR_M for q in at)

    def made(s):   # {(number, name): (first time, place)} of what this game sends by number
        out = {}
        for a in s.audit:
            for x in a.get('sent', []):
                if x['id'] < 1 << 31:
                    out.setdefault((x['id'], x['name']), (a['t'], x['p']))
        return out


def check(A, B):
    bad = []
    for x, y, X, Y in ((1, 2, A, B), (2, 1, B, A)):
        for m in X.mk:
            if not m['n'].endswith('_Stump'):
                continue
            tree = m['n'][:-6]
            gone = any(n['n'] == tree + '_Trunk_Aligned' and 0 < n['t'] - m['t'] < 15 and dist(n['p'], m['p']) < 6 for n in X.mk) or \
                any(k[1] == tree + '_Trunk' and 0 < v[0] - m['t'] < 60 and dist(v[1], m['p']) < 6 for k, v in X.made().items())
            if not gone or not Y.link_near(m['t'], m['p']):
                continue
            if not any(n['n'] == m['n'] and -30 < n['t'] - m['t'] < 20 and dist(n['p'], m['p']) < 1 for n in Y.mk):
                bad.append(f"tree: {tree} went in game {x} at {m['t']:.1f} ({m['p'][0]:.1f} {m['p'][1]:.1f} {m['p'][2]:.1f}) and game {y} never had its stump")
        for (no, nm), (t, p) in X.made().items():
            if nm.startswith('Obj_Tree') and '_Trunk' not in nm:
                bad.append(f"trees: game {x} sent the tree {nm} as its made object {no} at {t:.1f} ({p[0]:.1f} {p[1]:.1f} {p[2]:.1f})")
    for e in A.loot.values():
        twin = [f for f in B.loot.values() if f['name'] == e['name'] and f['by'] == e['by'] and abs(f['t'] - e['t']) < DROP_S and dist(f['p'], e['p']) < DROP_M]
        if twin:
            bad.append(f"drop: {e['by']}'s {e['name']} asked for in game 1 at {e['t']:.2f} (number {e['n']}) and in game 2 at "
                       + ', '.join(f"{f['t']:.2f} (number {f['n']}, {dist(f['p'], e['p']):.1f} m off)" for f in twin))
    return bad


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    try:
        A, B = Game(sys.argv[1]), Game(sys.argv[2])
    except OSError as e:
        print('not judged:', e)
        return 2
    if not (A.audit and B.audit) or not (A.mk or B.mk or A.loot or B.loot):
        print('not judged: no audit, or no tree made and nothing but enemies dropped')
        return 2
    bad = check(A, B)
    for b in bad:
        print('FAIL', b)
    print(f'{len(bad)} found; trees made {len(A.mk)} and {len(B.mk)}, drops of things that are no enemies {len(A.loot)} and {len(B.loot)}')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
