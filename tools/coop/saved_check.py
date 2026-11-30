"""The Zonai devices near the players are one set in both games, and none of a game's own is lost when the players meet.

    python tools/coop/saved_check.py A B     (two games' record folders: audit.jsonl in each)
    python tools/coop/saved_check.py --self-test

Judged by what each game's world has (audit.jsonl "ents" with an actor, and "loose"), never by what the sync says of itself.
  one set   at the last second both games run with both Links within NEAR_M: every device of one game has one of its name
            within SAME_M in the other. A device is judged within NEAR_M of both Links.
  lost      a device that stood in a game at the first second both were there is still there SETTLE_S later: no name has
            fewer within MOVED_M of its place. (One a player takes away in that time is named too: read the record.)
A run of saved_test.ps1 (each game's totk.log says when its things were made): both are judged from that second on, and a game
that made fewer than it was asked gives nothing to judge. --want N: the devices both games must end with, of each game's own
that stood there and the other's (a run in which nothing is told has each game's own alone).
Exit 1 with anything found, 2 with nothing to judge.
"""
import json
import re
import sys
from pathlib import Path

NEAR_M, SAME_M, MOVED_M, SETTLE_S = 60.0, 1.5, 3.0, 40.0


def dist(a, b):
    return sum((x - y) ** 2 for x, y in zip(a, b)) ** 0.5


def devices(a):
    out = [(e['name'], e['p']) for e in a.get('ents', []) if e.get('actor') and e.get('p') and e['name'].startswith('SpObj_')]
    return out + [(d['name'], d['p']) for d in a.get('loose', [])]


def lines(d):
    out = []
    with open(Path(d) / 'audit.jsonl', encoding='utf8', errors='replace') as f:
        for ln in f:
            try:
                a = json.loads(ln)
            except ValueError:
                continue
            if 'ents' in a and a.get('me', {}).get('p'):
                out.append(a)
    return out


def runs(a):
    return not (a.get('menu') or a.get('loading') or a.get('paused')) and a.get('links')


def both(x, y):
    """The pairs of lines, one of each game, of one second, with both games running."""
    out, j = [], 0
    for a in x:
        while j + 1 < len(y) and abs(y[j + 1]['t'] - a['t']) <= abs(y[j]['t'] - a['t']):
            j += 1
        if y and abs(y[j]['t'] - a['t']) < 0.7 and runs(a) and runs(y[j]):
            out.append((a, y[j]))
    return out


MADE = re.compile(r'coop: ent: saved: test: (\d+) of (\d+) things made here; looked at what stood from t ([\d.]+)')


def made(d):
    """(when, all made) of a run of saved_test.ps1, None of another"""
    try:
        with open(Path(d) / 'totk.log', encoding='utf8', errors='replace') as f:
            m = MADE.search(f.read())
    except OSError:
        return None
    return (float(m[3]), m[1] == m[2]) if m else None


def judge(x, y, since=0.0, want=0):
    pairs = [p for p in both(x, y) if p[0]['t'] >= since]
    if not pairs:
        return None
    found, seen = [], 0
    near = [p for p in pairs if dist(p[0]['me']['p'], p[1]['me']['p']) <= NEAR_M]
    if near:
        a, b = near[-1]
        close = [[d for d in devices(g) if dist(d[1], a['me']['p']) <= NEAR_M and dist(d[1], b['me']['p']) <= NEAR_M] for g in (a, b)]
        seen += len(close[0]) + len(close[1])
        for who, mine, other in (('A', close[0], close[1]), ('B', close[1], close[0])):
            left = list(other)
            for n, p in mine:
                at = sorted((dist(p, q), k) for k, (m, q) in enumerate(left) if m == n)
                if at and at[0][0] <= SAME_M:
                    left.pop(at[0][1])
                else:
                    found.append(f"one set: t {a['t']:.1f}: game {who} has a {n} at {p[0]:.1f} {p[1]:.1f} {p[2]:.1f} and the other has none there")
        for who, got in (('A', close[0]), ('B', close[1])):
            if want and len(got) != want:
                found.append(f"one set: t {a['t']:.1f}: game {who} has {len(got)} devices and {want} were to be in each: {', '.join(n for n, _ in got)}")
    for who, k in (('A', 0), ('B', 1)):
        first = pairs[0][k]
        later = [p[k] for p in pairs if p[k]['t'] >= first['t'] + SETTLE_S]
        if not later or dist(later[0]['me']['p'], first['me']['p']) > NEAR_M:
            continue
        end = devices(later[0])
        for n, p in devices(first):
            seen += 1
            was = sum(1 for m, q in devices(first) if m == n and dist(p, q) <= MOVED_M)
            now = sum(1 for m, q in end if m == n and dist(p, q) <= MOVED_M)
            if now < was:
                found.append(f"lost: game {who} had {was} {n} within {MOVED_M:.0f} m of {p[0]:.1f} {p[1]:.1f} {p[2]:.1f} as the players met and has {now} {SETTLE_S:.0f} s later")
    return found if seen else None


def self_test():
    def line(t, devs, loose=()):
        return {'t': t, 'me': {'p': [0, 0, 0]}, 'links': [1], 'ents': [{'name': n, 'p': list(p), 'actor': 1} for n, p in devs],
                'loose': [{'name': n, 'p': list(p)} for n, p in loose]}

    def game(t, first, last):   # first, last: (entities, loose)
        return [line(t, *first), line(t + 50, *last)]
    fan, fan2, wheel = ('SpObj_WindGenerator_A_01', (5, 0, 0)), ('SpObj_WindGenerator_A_01', (5.3, 0, 0)), ('SpObj_FastWheel_A_01', (9, 0, 0))
    cases = [
        ('one set, nothing lost', game(0, ([], [fan, wheel]), ([fan, wheel], [])), game(0.1, ([], [fan2]), ([fan2, wheel], [])), None, []),
        ('each kept its own (before)', game(0, ([], [fan, wheel]), ([], [fan, wheel])), game(0.1, ([], [fan2]), ([], [fan2])), None, ['one set']),
        ('a thing shown twice', game(0, ([], [fan]), ([fan], [])), game(0.1, ([], [fan2]), ([fan, fan2], [])), None, ['one set']),
        ("the second player's own deleted", game(0, ([], [fan]), ([fan], [])), game(0.1, ([], [wheel]), ([fan], [])), None, ['lost']),
        ('no device', game(0, ([], []), ([], [])), game(0.1, ([], []), ([], [])), True, []),
        ('both came out with one and two were wanted', game(0, ([], [fan]), ([fan], [])), game(0.1, ([], [fan2]), ([fan2], [])), None, ['one set'], 2),
        ('what stood before the meeting is not judged', game(0, ([], [fan, wheel]), ([fan], [])), game(0.1, ([], [fan2]), ([fan2], [])), None, [], 0, 40.0),
    ]
    bad = 0
    for name, x, y, nothing, want, *more in cases:
        got = judge(x, y, more[1] if len(more) > 1 else 0.0, more[0] if more else 0)
        kinds = [] if got is None else sorted(set(g.split(':')[0] for g in got))
        ok = (got is None) == bool(nothing) and kinds == want
        bad += not ok
        print(f'  {"ok" if ok else "WRONG"}: {name}: {kinds}')
    return 1 if bad else 0


def main():
    if sys.argv[1:] == ['--self-test']:
        return self_test()
    args, want = sys.argv[1:], 0
    if '--want' in args[:-1]:
        i = args.index('--want')
        want = int(args[i + 1])
        del args[i:i + 2]
    if len(args) != 2:
        print(__doc__)
        return 2
    at = [made(d) for d in args]
    if any(at) and not all(at):
        print('nothing to judge: only one game made its things')
        return 2
    if any(a and not a[1] for a in at):
        print('nothing to judge: a game made fewer things than it was asked')
        return 2
    try:
        found = judge(lines(args[0]), lines(args[1]), max(a[0] for a in at) if all(at) else 0.0, want)
    except OSError as e:
        print(e)
        return 2
    if found is None:
        print('no device stood where both games could be judged')
        return 2
    for f in found:
        print(f)
    print(f'{len(found)} found' if found else 'one set, nothing lost')
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
