"""A save gets only what its own player did, or was there for (the tester, 2026-11-30: "Only if there").

    python tools/coop/gamedata_check.py A B [--lit CheckPoint086=AB] [--still C D]
    python tools/coop/gamedata_check.py --self-test

A and B: two games' record folders, each with gamedata-first.bin and gamedata-last.bin (TOTK_COOP_TEST_GAMEDATA=1,
coop_gamedata.c dump_test: every bool, number, state and flag key of that game's data). C and D, the same of a run in which
nobody did anything: what changed there by itself (clocks, weather) is not judged.
  took   no entry ended in both games with one new value, unless it is a named lightroot's, both were told to be there, or it
         changed by itself in the still run.
  root   each lightroot and shrine whose state changed is one the run names for that game; each named one did change.
  back   no shrine or lightroot went from cleared or lit back.
Exit 1 with anything found, 2 with nothing to judge.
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
# what a lightroot's own event writes besides its state (Event/EventFlow/DmF_SY_CheckPoint): its foliage flag, the event's
# own "played" mark, the map's mask. Only the first has a name here; the others are found by the still run or are named.
OWN = {}
for _i in range(200):
    OWN[(0, mm3(f'CheckPoint_IsDisplayFoliage.CheckPoint{_i:03d}'))] = f'CheckPoint{_i:03d}'


def dump(p):
    b = Path(p).read_bytes()
    return {(t, i): v for t, v, i in struct.iter_unpack('<IIQ', b[:len(b) // 16 * 16])}


def changed(d):
    first, last = dump(Path(d) / 'gamedata-first.bin'), dump(Path(d) / 'gamedata-last.bin')
    return {k: (first[k], v) for k, v in last.items() if k in first and first[k] != v}


def judge(a, b, lit, still):
    """a, b: {entry: (before, after)}; lit: {name: 'A', 'B' or 'AB'}; still: entries that change by themselves."""
    found = []
    for who, ch in (('A', a), ('B', b)):
        for k, (x, y) in sorted(ch.items()):
            if k in STATE:
                if x in DONE:
                    found.append(f'back: game {who}: {STATE[k]} went from done to {y:08x}')
                elif y in DONE and who not in lit.get(STATE[k], ''):
                    found.append(f'root: game {who}: {STATE[k]} is done, and its player neither did it nor was there')
        done = {STATE[k] for k, (x, y) in ch.items() if k in STATE and y in DONE}
        for n, w in sorted(lit.items()):
            if who in w and n not in done:
                found.append(f'root: game {who}: {n} was to be done and is not')
    for k in sorted(a.keys() & b.keys()):
        if a[k][1] != b[k][1] or k in still:
            continue
        n = STATE.get(k) or OWN.get(k)
        if n and lit.get(n) == 'AB':
            continue
        found.append(f'took: type {k[0]} {k[1]:08x}{" (" + n + ")" if n else ""} ended as {a[k][1]:08x} in both games (A had {a[k][0]:08x}, B {b[k][0]:08x})')
    return found


def self_test():
    root, shrine, quest, clock = (ENUM, mm3('ArrivalPointState.CheckPoint086')), (ENUM, mm3('DungeonState.Dungeon010')), (0, 0x1234), (2, 0x77)
    op, cl = mm3('Open'), mm3('Clear')
    both = {'CheckPoint086': 'AB'}
    cases = [
        ('both there', {root: (0, op)}, {root: (0, op)}, both, set(), []),
        ('B was far, and has it', {root: (0, op)}, {root: (0, op)}, {'CheckPoint086': 'A'}, set(), ['root', 'took']),
        ('B was there, and has it not', {root: (0, op)}, {}, both, set(), ['root']),
        ('a quest flag came with it', {root: (0, op), quest: (0, 1)}, {root: (0, op), quest: (0, 1)}, both, set(), ['took']),
        ("A's load taken for B's changes", {}, {shrine: (0, cl)}, {}, set(), ['root']),
        ('a shrine taken back', {}, {shrine: (cl, 0)}, {}, set(), ['back']),
        ('the clock', {clock: (1, 5)}, {clock: (2, 5)}, {}, {clock}, []),
        ('the clock, with no still run', {clock: (1, 5)}, {clock: (2, 5)}, {}, set(), ['took']),
    ]
    bad = 0
    for name, a, b, lit, still, want in cases:
        got = sorted({f.split(':')[0] for f in judge(a, b, lit, still)})
        bad += got != want
        print(f'  {"ok" if got == want else "WRONG"}: {name}: {got}')
    return 1 if bad else 0


def main():
    args = sys.argv[1:]
    if args == ['--self-test']:
        return self_test()
    lit, still, dirs = {}, set(), []
    while args:
        x = args.pop(0)
        if x == '--lit' and args:
            n, _, w = args.pop(0).partition('=')
            lit[n] = w
        elif x == '--still' and len(args) > 1:
            try:
                still = set(changed(args[0])) | set(changed(args[1]))
            except OSError as e:
                print(e)
                return 2
            args = args[2:]
        else:
            dirs.append(x)
    if len(dirs) != 2:
        print(__doc__)
        return 2
    try:
        a, b = changed(dirs[0]), changed(dirs[1])
    except OSError as e:
        print(e)
        return 2
    found = judge(a, b, lit, still)
    for f in found[:60]:
        print(f)
    print(f'{len(a)} entries changed in A, {len(b)} in B, {len(still)} change by themselves: ' + (f'{len(found)} found' if found else 'each save has its own'))
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
