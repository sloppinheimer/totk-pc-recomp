"""A tree that goes in one game goes in the other, and a broken thing leaves its drop in one game alone.

    python tools/coop/once_check.py A B        (two games' record folders: audit.jsonl and check.jsonl in each)

Judged by what both games recorded, not by what the sync says of itself:
  tree  a tree pulled up or cut in a game (its _Stump made there, and after it the trunk an enemy holds, or the trunk
        shown as a made object) has its stump in the other game too, when that game's Link was within NEAR_M, and the
        tree itself is gone in both: the "pg" rows of its place in check.jsonl end with "gone" in each. A record
        without those rows does not pass: nothing in it says whether the tree stands.
  gone  every placed thing that went or was taken away in a game (a "pg" row "asked") is gone a second later and at five
        seconds: its rows end with "gone". "again" (the map made it again), "stands", or no word of it: found. "unloaded"
        (its area went meanwhile) is not judged.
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
        s.pg = list(lines(d / 'check.jsonl', lambda l: l.startswith('{"k":"pg"')))
        s.end = max([a['t'] for a in s.audit], default=0)
        s.loot = {}
        for a in s.audit:
            for e in a.get('loot', []):
                if e.get('ev') == 'noted' and not e.get('letgo') and not e.get('by', '').startswith('Enemy_') and 'Arrow' not in e['name']:
                    s.loot.setdefault(e['n'], e)
        # (the drop of a thing both games broke that this game took back: the lower player number's stays)
        for a in s.audit:
            for e in a.get('loot', []):
                if e.get('ev') == 'lost' and e.get('why', '').startswith('both games broke it'):
                    s.loot.pop(e['n'], None)

    def link_near(s, t, p):
        at = [a['me']['p'] for a in s.audit if abs(a['t'] - t) < 3]
        return any(dist(q, p) < NEAR_M for q in at)

    def placed(s):   # [(first row, what its rows end with)] of each placed thing that went here, a row "asked" starting one
        out = []
        for r in s.pg:
            if r['s'] == 'asked':   # (asked anew, as a tree whose life was taken and which is then deleted: one thing)
                out = [o for o in out if not (o[0]['h'] == r['h'] and o[1] in (None, 'stands') and r['t'] - o[0]['t'] < 10)]
                out.append([r, None])
            else:
                for o in reversed(out):
                    if o[0]['h'] == r['h']:
                        o[1] = r['s'] if r['s'] != 'asked again' else o[1]
                        break
        return out

    def tree_gone(s, name, t, p):   # what this game's rows say of the tree of that name at that place, from 30 s before to 30 s after
        st = [w for r, w in s.placed() if r['n'] == name and abs(r['t'] - t) < 30 and dist(r['p'], p) < 1]
        return st[-1] if st else 'no row'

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
            for k, G in ((x, X), (y, Y)):
                w = G.tree_gone(tree, m['t'], m['p'])
                if w not in ('gone', 'unloaded'):
                    bad.append(f"tree: {tree} cut in game {x} at {m['t']:.1f} ({m['p'][0]:.1f} {m['p'][1]:.1f} {m['p'][2]:.1f}): in game {k} "
                               + ('no row says it is gone' if w in ('no row', None) else f'the record ends with "{w}"'))
            if not any(n['n'] == m['n'] and -30 < n['t'] - m['t'] < 20 and dist(n['p'], m['p']) < 1 for n in Y.mk):
                bad.append(f"tree: {tree} went in game {x} at {m['t']:.1f} ({m['p'][0]:.1f} {m['p'][1]:.1f} {m['p'][2]:.1f}) and game {y} never had its stump")
        for (no, nm), (t, p) in X.made().items():
            if nm.startswith('Obj_Tree') and '_Trunk' not in nm:
                bad.append(f"trees: game {x} sent the tree {nm} as its made object {no} at {t:.1f} ({p[0]:.1f} {p[1]:.1f} {p[2]:.1f})")
    for x, X in ((1, A), (2, B)):
        for r, w in X.placed():
            if w in ('gone', 'unloaded') or (w is None and X.end - r['t'] < 8):
                continue
            bad.append(f"gone: {r['n']} ({r['why']}) in game {x} at {r['t']:.1f} ({r['p'][0]:.1f} {r['p'][1]:.1f} {r['p'][2]:.1f}): "
                       + ('no word of what became of it' if w is None else {'again': 'the map made it again', 'stands': 'it still stands'}.get(w, w)))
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
    if not (A.audit and B.audit) or not (A.mk or B.mk or A.loot or B.loot or A.pg or B.pg):
        print('not judged: no audit, or no tree made, nothing placed gone and nothing but enemies dropped')
        return 2
    bad = check(A, B)
    for b in bad:
        print('FAIL', b)
    print(f'{len(bad)} found; trees made {len(A.mk)} and {len(B.mk)}, drops of things that are no enemies {len(A.loot)} and {len(B.loot)}, '
          f'placed things gone {len(A.placed())} and {len(B.placed())}')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
