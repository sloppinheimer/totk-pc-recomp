"""A save gets only what its own player did, or was there for (the tester, 2026-11-30: "Only if there").

    python tools/coop/gamedata_check.py A B --still C D [--lit CheckPoint086=AB] [--own E] [--differ 1000]
    python tools/coop/gamedata_check.py --saves A B [--differ 1000 | --alike 1000]   (the saves line alone; 2 when it is not so)
    python tools/coop/gamedata_check.py --self-test

A and B: two games' record folders, each with gamedata-first.bin and gamedata-last.bin (TOTK_COOP_TEST_GAMEDATA=1,
coop_gamedata.c dump_test: every bool, number, state and flag key of that game's data). C and D, the control: the same of a run
of the same saves and the same travel in which nobody lit anything. What changed there by itself is not judged; without a
control there is no verdict (2). E: the record of a game that lit the root with the other player far: what its own event writes
there is the own write of each game that lit the root (a root's state apart: that is named): a value of 'into' such a game came to
by it is not judged, when it is the same value E's record came to.
  saves  how many entries the two saves differ in as the run begins. Under --differ they are one save: no verdict (2).
  took   no entry ended in both games with one new value, unless it is of a lightroot both were to be at, by its own event (--own).
  into   no entry of a game took the value the other's save had all along (2026-11-07: a load's 1,300 values of one save in the
         other). With one save in both games this can find nothing: that is what --differ is for.
  root   each lightroot and shrine whose state changed is one the run names for that game; each named one did change.
  back   no shrine or lightroot went from cleared or lit back.
Exit 1 with anything found, 2 with nothing to judge by.
"""
import struct
import sys
from pathlib import Path


def mm3(s):
    """MurmurHash3 x86 32 bit, seed 0: the game's hash of a game data name."""
    p, h, m = s.encode(), 0, 0xffffffff

    def mix(k):
        k = k * 0xcc9e2d51 & m
        k = (k << 15 | k >> 17) & m
        return k * 0x1b873593 & m
    for i in range(len(p) // 4):
        h ^= mix(struct.unpack_from('<I', p, 4 * i)[0])
        h = (h << 13 | h >> 19) & m
        h = (h * 5 + 0xe6546b64) & m
    tail = p[len(p) // 4 * 4:]
    if tail:
        h ^= mix(int.from_bytes(tail, 'little'))
    h ^= len(p)
    h ^= h >> 16
    h = h * 0x85ebca6b & m
    h ^= h >> 13
    h = h * 0xc2b2ae35 & m
    return h ^ h >> 16


ENUM = 6
STATE = {}
for _i in range(200):
    for _n in (f'ArrivalPointState.CheckPoint{_i:03d}', f'DungeonState.Dungeon{_i:03d}'):
        STATE[(ENUM, mm3(_n))] = _n.split('.')[1]
DONE = {mm3('Open'), mm3('Clear')}


def dump(p):
    b = Path(p).read_bytes()
    return {(t, i): v for t, v, i in struct.iter_unpack('<IIQ', b[:len(b) // 16 * 16])}


def changed(d):
    first, last = dump(Path(d) / 'gamedata-first.bin'), dump(Path(d) / 'gamedata-last.bin')
    return {k: (first[k], v) for k, v in last.items() if k in first and first[k] != v}


def judge(a, b, lit, still, own={}, afirst=None, bfirst=None):
    """a, b: {entry: (before, after)}; lit: {name: 'A', 'B' or 'AB'}; still: entries that change by themselves; own: those a
    root's own event changes, each with its value after; afirst, bfirst: each save as the run begins."""
    found = []
    shared = any(w == 'AB' for w in lit.values())
    for who, ch, other, theirs in (('A', a, bfirst or {}, b), ('B', b, afirst or {}, a)):
        for k, (x, y) in sorted(ch.items()):
            if k in STATE:
                if x in DONE:
                    found.append(f'back: game {who}: {STATE[k]} went from done to {y:08x}')
                elif y in DONE and who not in lit.get(STATE[k], ''):
                    found.append(f'root: game {who}: {STATE[k]} is done, and its player neither did it nor was there')
            elif k not in still and not (own.get(k) == y and any(who in w for w in lit.values())) and k not in theirs and other.get(k) == y:
                found.append(f'into: game {who}: type {k[0]} {k[1]:08x} went from {x:08x} to {y:08x}, which the other save had all along')
        done = {STATE[k] for k, (x, y) in ch.items() if k in STATE and y in DONE}
        for n, w in sorted(lit.items()):
            if who in w and n not in done:
                found.append(f'root: game {who}: {n} was to be done and is not')
    for k in sorted(a.keys() & b.keys()):
        if a[k][1] != b[k][1] or k in still or (shared and k in own and k not in STATE):
            continue
        n = STATE.get(k)
        if n and lit.get(n) == 'AB':
            continue
        found.append(f'took: type {k[0]} {k[1]:08x}{" (" + n + ")" if n else ""} ended as {a[k][1]:08x} in both games (A had {a[k][0]:08x}, B {b[k][0]:08x})')
    return found


def self_test():
    root, shrine, quest, clock, mark = (ENUM, mm3('ArrivalPointState.CheckPoint086')), (ENUM, mm3('DungeonState.Dungeon010')), (0, 0x1234), (2, 0x77), (0, 0x99)
    op, cl = mm3('Open'), mm3('Clear')
    both, one, ev = {'CheckPoint086': 'AB'}, {'CheckPoint086': 'A'}, {'own': {root: op, mark: 1}}
    cases = [
        ('both there', {root: (0, op)}, {root: (0, op)}, both, {}, []),
        ("both there, the event's own mark", {root: (0, op), mark: (0, 1)}, {root: (0, op), mark: (0, 1)}, both, ev, []),
        ("the same, nothing says it is the event's", {root: (0, op), mark: (0, 1)}, {root: (0, op), mark: (0, 1)}, both, {}, ['took']),
        ('B was far, and has the mark', {root: (0, op), mark: (0, 1)}, {mark: (0, 1)}, one, ev, ['took']),
        ('B was far, and has it', {root: (0, op)}, {root: (0, op)}, one, {}, ['root', 'took']),
        ('B was there, and has it not', {root: (0, op)}, {}, both, {}, ['root']),
        ('a quest flag came with it', {root: (0, op), quest: (0, 1)}, {root: (0, op), quest: (0, 1)}, both, ev, ['took']),
        ("A's old shrine taken for B's", {}, {shrine: (0, cl)}, {}, {}, ['root']),
        ("A's old quest flag in B", {}, {quest: (0, 1)}, {}, {'afirst': {quest: 1}, 'bfirst': {quest: 0}}, ['into']),
        ("B's old quest flag in A", {quest: (0, 1)}, {}, {}, {'afirst': {quest: 0}, 'bfirst': {quest: 1}}, ['into']),
        ("A's event's own mark, which B's save had", {root: (0, op), mark: (0, 1)}, {}, one, {'own': {root: op, mark: 1}, 'afirst': {mark: 0}, 'bfirst': {mark: 1}}, []),
        ("the same mark in B, who lit nothing", {root: (0, op)}, {mark: (0, 1)}, one, {'own': {root: op, mark: 1}, 'afirst': {mark: 1}, 'bfirst': {mark: 0}}, ['into']),
        ("the event's entry, with another value than the event's", {root: (0, op), mark: (0, 2)}, {}, one, {'own': {root: op, mark: 1}, 'afirst': {mark: 0}, 'bfirst': {mark: 2}}, ['into']),
        ('a change to what neither had', {quest: (0, 2)}, {}, {}, {'afirst': {quest: 0}, 'bfirst': {quest: 1}}, []),
        ('a shrine taken back', {}, {shrine: (cl, 0)}, {}, {}, ['back']),
        ('the clock', {clock: (1, 5)}, {clock: (2, 5)}, {}, {'still': {clock}}, []),
        ('the clock, not in the control', {clock: (1, 5)}, {clock: (2, 5)}, {}, {}, ['took']),
    ]
    bad = 0
    for name, a, b, lit, kw, want in cases:
        kw = dict(kw)
        got = sorted({f.split(':')[0] for f in judge(a, b, lit, kw.pop('still', set()), **kw)})
        bad += got != want
        print(f'  {"ok" if got == want else "WRONG"}: {name}: {got}')
    return 1 if bad else 0


def main():
    args = sys.argv[1:]
    if args == ['--self-test']:
        return self_test()
    lit, still, own, dirs, control, least, most, saves = {}, set(), {}, [], False, 0, None, False
    try:
        while args:
            x = args.pop(0)
            if x == '--lit' and args:
                n, _, w = args.pop(0).partition('=')
                lit[n] = w
            elif x == '--still' and len(args) > 1:
                c, d = changed(args[0]), changed(args[1])
                done = sorted({STATE[k] for ch in (c, d) for k in ch if k in STATE})
                if done:
                    print(f'no verdict: the control is none: {", ".join(done)} changed in it')
                    return 2
                still, control, args = set(c) | set(d), True, args[2:]
            elif x == '--own' and args:
                own = {k: v[1] for k, v in changed(args.pop(0)).items()}
            elif x == '--differ' and args:
                least = int(args.pop(0))
            elif x == '--alike' and args:
                most = int(args.pop(0))
            elif x == '--saves':
                saves = True
            else:
                dirs.append(x)
        if len(dirs) != 2:
            print(__doc__)
            return 2
        if not control and not saves:
            print('no verdict: no control (--still)')
            return 2
        af, bf = dump(Path(dirs[0]) / 'gamedata-first.bin'), dump(Path(dirs[1]) / 'gamedata-first.bin')
        a, b = ({}, {}) if saves else (changed(dirs[0]), changed(dirs[1]))
    except OSError as e:
        print(f'no verdict: {e}')
        return 2
    diff = sum(1 for k in af if k in bf and af[k] != bf[k])
    n = [sum(1 for k in STATE if f.get(k) in DONE) for f in (af, bf)]
    print(f'the saves: they differ in {diff} of {len(af)} entries as the run begins (shrines and lightroots done: A {n[0]}, B {n[1]})')
    if diff < least:
        print(f'no verdict: that is not two different saves (at least {least} asked)')
        return 2
    if most is not None and diff >= most:
        print(f'no verdict: that is not one save in both games (under {most} asked)')
        return 2
    if saves:
        return 0
    found = judge(a, b, lit, still, own, af, bf)
    for f in found[:60]:
        print(f)
    print(f'{len(a)} entries changed in A, {len(b)} in B, {len(still)} in the control: ' + (f'{len(found)} found' if found else 'each save has its own'))
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
