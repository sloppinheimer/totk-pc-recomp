"""A Zonai device fused to one player's weapon or shield is on in both games, and acts in its player's game alone.

    python tools/coop/fuse_dev_check.py A B    (two games' record folders, with totk.log in each)
    python tools/coop/fuse_dev_check.py --self-test    (made records: each rule fails on the record made to break it)

Judged by the "coop: fdev:" lines (runtime/coop_ent_fuse.c, "The record"), which are what each game has and not what the
sync says it did: the on state as the device's own on/off node holds it, with whose gear it is on, and the contacts left on
something by what a stand-in has fused, found by the game's own walk from a thing to its owner.
  on      each time a player's own device is on for ON_S, that player's stand-in in the other game has the same device on
          within SHOW_S of it, or had it on already.
  off     and off again within SHOW_S of its going off (unless it goes on again before).
  struck  nothing in a game is struck by what a stand-in has fused.
  ice     each game that had a stand-in's frost emitter on did not run its look ahead then (it makes ice of its own; the line
          "a stand-in's frost emitter's look ahead is not run" within SHOW_S of its going on, or before).
Times: the record's t, the PC's clock, so the two games must have run on one PC. Not judged here, for the eye: a flame's
burning of the ground or of a thing, ice, and the look itself.
Exit 1 with anything found, 2 when a record is missing or neither game has a fused device's line to judge.
"""
import re
import sys
from pathlib import Path

ON_S, SHOW_S = 1.0, 2.0
STATE = re.compile(r'coop: fdev: t ([\d.]+) player (\d+) (own|standin) (\S+) on (\S+): (on|off)')
AHEAD = re.compile(r"coop: fdev: t ([\d.]+) a stand-in's frost emitter's look ahead is not run")
FROST = 'SpObj_SnowMachine_A_01'
STRUCK = re.compile(r'coop: fdev: t ([\d.]+) struck (.*)')


def read(lines):
    own, shown, struck, ahead = {}, {}, [], []
    for ln in lines:
        m = STATE.search(ln)
        if m:
            (own if m[3] == 'own' else shown).setdefault((int(m[2]), m[4]), []).append((float(m[1]), m[6] == 'on'))
            continue
        m = AHEAD.search(ln)
        if m:
            ahead.append(float(m[1]))
            continue
        m = STRUCK.search(ln)
        if m:
            struck.append((float(m[1]), m[2].strip()))
    return own, shown, struck, ahead


def spells(ev):
    """(from, to or None) each time it was on."""
    out, start = [], None
    for t, on in ev:
        if on and start is None:
            start = t
        elif not on and start is not None:
            out.append((start, t))
            start = None
    if start is not None:
        out.append((start, None))
    return out


def judge(a, b):
    """The faults; None when there is nothing to judge."""
    found, seen = [], 0
    for name, mine, other in (('A', a, b), ('B', b, a)):
        for key, ev in mine[0].items():
            theirs = spells(other[1].get(key, []))
            runs = spells(ev)
            for k, (t0, t1) in enumerate(runs):
                if t1 is not None and t1 - t0 < ON_S:
                    continue
                seen += 1
                hit = [s for s in theirs if s[0] <= t0 + SHOW_S and (s[1] is None or s[1] > t0)]
                if not hit:
                    found.append(f"on: t {t0:.1f}: player {key[0]}'s {key[1]} is on in game {name} and not on its stand-in in the other game")
                    continue
                nxt = runs[k + 1][0] if k + 1 < len(runs) else None
                if t1 is not None and (nxt is None or nxt > t1 + SHOW_S) and (hit[-1][1] is None or hit[-1][1] > t1 + SHOW_S):
                    found.append(f"off: t {t1:.1f}: player {key[0]}'s {key[1]} went off in game {name} and stayed on on its stand-in")
        seen += sum(len(v) for v in mine[1].values())
        for (who, dev), ev in mine[1].items():
            for t0, t1 in spells(ev):
                if dev == FROST and not any(t <= t0 + SHOW_S for t in mine[3]):
                    found.append(f"ice: t {t0:.1f}: game {name}: player {who}'s stand-in has its frost emitter on and its look ahead runs")
        for t, what in mine[2]:
            found.append(f"struck: t {t:.1f}: game {name}: {what}")
    return found if seen or found else None


def self_test():
    def st(t, who, kind, on, dev='SpObj_FlameThrower_A_01'):
        return f'[host] coop: fdev: t {t:.3f} player {who} {kind} {dev} on Weapon_Sword_021: {"on" if on else "off"}'
    good_a, good_b = [st(10, 1, 'own', 0), st(20, 1, 'own', 1), st(25, 1, 'own', 0)], [st(11, 1, 'standin', 0), st(20.2, 1, 'standin', 1), st(25.3, 1, 'standin', 0)]
    hit = '[host] coop: fdev: t 21.000 struck Barrel_A at 1.00 2.00 3.00 by player 1\'s fused SpObj_FlameThrower_A_01 (SpObj_FlameThrower_A_01)'
    AHEAD_LN = "[host] coop: fdev: t 20.250 a stand-in's frost emitter's look ahead is not run (1 so far)"
    cases = [
        ('both on, both off', good_a, good_b, []),
        ('never shown (before this fix)', good_a, good_b[:1], ['on']),
        ('shown three seconds late', good_a, [good_b[0], st(23, 1, 'standin', 1), good_b[2]], ['on']),
        ('left on', good_a, good_b[:2], ['off']),
        ('another kind shown', good_a, [st(20.2, 1, 'standin', 1, 'SpObj_FlashLight_A_01')], ['on']),
        ('something struck', good_a, good_b + [hit], ['struck']),
        ("a frost emitter, its look ahead not run", [st(20, 1, 'own', 1, 'SpObj_SnowMachine_A_01')], [st(20.2, 1, 'standin', 1, 'SpObj_SnowMachine_A_01'), AHEAD_LN], []),
        ('a frost emitter, its look ahead run', [st(20, 1, 'own', 1, 'SpObj_SnowMachine_A_01')], [st(20.2, 1, 'standin', 1, 'SpObj_SnowMachine_A_01')], ['ice']),
        ('a swing of half a second', [st(20, 1, 'own', 1), st(20.5, 1, 'own', 0)], [st(10, 1, 'standin', 0)], []),
        ('no fused device', ['[host] coop: nothing'], [], None),
    ]
    bad = 0
    for name, a, b, want in cases:
        got = judge(read(a), read(b))
        kinds = None if got is None else [g.split(':')[0] for g in got]
        ok = kinds == want
        bad += not ok
        print(f'  {"ok" if ok else "WRONG"}: {name}: {kinds}')
    return 1 if bad else 0


def main():
    if sys.argv[1:] == ['--self-test']:
        return self_test()
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    games = []
    for d in sys.argv[1:]:
        p = Path(d) / 'totk.log'
        if not p.is_file():
            print(f'{p}: no such record')
            return 2
        with open(p, encoding='utf8', errors='replace') as f:
            games.append(read(ln for ln in f if 'coop: fdev:' in ln))
    found = judge(*games)
    if found is None:
        print('neither game has a fused device to judge')
        return 2
    for f in found:
        print(f)
    print(f'{len(found)} found' if found else 'on and off in both games, nothing struck by a stand-in\'s')
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
