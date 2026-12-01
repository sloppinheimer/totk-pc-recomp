"""A carry pair's Korok brought to its friend by one player, the other waiting at the friend without a passenger of their own
(docs/coop/puzzles-and-shrines.md "Carry pairs"; run: tools/coop/carry_test.ps1). Does the one who waits get theirs by a talk?

    python tools/coop/carry_check.py A B      (each game's record folder: totk.log in each)
    python tools/coop/carry_check.py --selftest          (made records: what it must fail, and must pass)

Judged by the game's own words, never by what the Korok sync says it did: the pair's keeper (its logic output IsClear, 0 to 1, in
the log's "look" lines, a second apart) and the talk that clears it, by name: KorokCarry_Destination_D_T with the friend,
KorokCarryPassenger_Pair_D_T with the passenger (the flows' own; every talk with them has that name, so the talk alone is not enough).
  PASS: game A's keeper turned in or after such a talk, then game B's keeper of the same placement in or after its talk with the friend.
VOID (exit 11): no look lines, A's keeper never turned (not told that its passenger is there, or not talked to), or B had a passenger of its own loaded, or
B's keeper read clear before A's turned (the save has that pair done, or B's own game cleared it).
Exit 0 PASS, 1 FAIL (with what B had of the pair), 11 VOID.
"""
import re
import sys

EV = re.compile(r"story: this Link's event: [a-z ]+ '([^']+)'")
LOOK = re.compile(r"test: carry: look ([\d.]+) s: (.*)")
KEEP = re.compile(r"KorokCarryProgressKeeper ([0-9a-f]{16}) .*its IsClear (-?\d)")
TALK = ('KorokCarry_Destination_D_T', 'KorokCarryPassenger_Pair_D_T')


def read(lines):
    """each keeper's [(line, second, IsClear)], the talks' lines with the pair, the look rows"""
    keep, talks, looks = {}, [], []
    for i, l in enumerate(lines):
        m = LOOK.search(l)
        if m:
            t, w = float(m.group(1)), m.group(2)
            k = KEEP.search(w)
            if k:
                keep.setdefault(k.group(1), []).append((i, t, int(k.group(2))))
            else:
                looks.append((i, t, w))
            continue
        m = EV.search(l)
        if m and m.group(1) in TALK:
            talks.append((i, m.group(1)))
    return keep, talks, looks


def turned(rows):
    """(line, second) where a keeper went from 0 to 1"""
    return next(((b[0], b[1]) for a, b in zip(rows, rows[1:]) if a[2] == 0 and b[2] == 1), None)


def judge(a, b):
    """(exit code, what to say) from the two games' log lines"""
    (ka, ta, _), (kb, tb, lb) = read(a), read(b)
    if not ka or not (kb or lb):
        return 11, ['VOID: no look lines in game ' + ('B' if ka else 'A') + ': TOTK_COOP_TEST_CARRY was not set there']
    got = [(h, *turned(r)) for h, r in ka.items() if turned(r)]
    got = [(h, i, t) for h, i, t in got if any(j < i for j, _ in ta)]
    if not got:
        return 11, ["VOID: game A's keeper never turned to clear after a talk with the pair: the friend not told, or not talked to; talks "
                    + (', '.join(n for _, n in ta) or 'none')]
    h, _, at = got[0]
    said = [f"game A cleared the pair of keeper {h} at {at:.0f} s; what game B had of the pair, as it changed:"]
    last = {}
    for _, t, w in lb:
        m = re.match(r"(\S+ [0-9a-f]{16}( ANOTHER GAME'S)?)", w)
        k = m.group(1) if m else 'nothing'
        v = re.sub(r' at [-\d. ]+, [\d.]+ m from this Link', '', w[m.end():]) if m else ''
        if last.get(k) != v:
            said.append(f'  {t:.0f} s: {w}')
            last[k] = v
    said.append('  talks of game B with the pair: ' + (', '.join(n for _, n in tb) or 'none'))
    if any(k.startswith('KorokCarryPassenger_Pair') and 'ANOTHER' not in k and not k.endswith(' ' + '0' * 16) for k in last):
        return 11, ['VOID: game B had a passenger of its own loaded'] + said
    rb = kb.get(h, [])
    if not rb:
        return 1, [f'FAIL: keeper {h} was not loaded in game B'] + said
    if any(t < at and v == 1 for _, t, v in rb):
        return 11, ["VOID: game B's keeper read clear before game A's turned"] + said
    r = turned(rb)
    if r and any(j < r[0] and n == TALK[0] for j, n in tb):
        return 0, [f"PASS: game B's keeper {h} turned to clear at {r[1]:.0f} s, in its talk with the friend"] + said
    return 1, [f"FAIL: game B's keeper {h} " + (f'turned to clear at {r[1]:.0f} s with no talk with the friend' if r else 'never turned to clear')] + said


def made(b_turn=120, b_talk='KorokCarry_Destination_D_T', a_turn=80, a_talk='KorokCarry_Destination_D_T', own=False, look=True, before=False, other='Dm_SY_0035', keeper='3' * 16):
    a, b = [], []
    for t in range(20, 160):
        for g, turn, talk, at, l in (('A', a_turn, a_talk, 70, a), ('B', b_turn, b_talk, 115, b)):
            if t == 21 and other:
                l.append(f"[host] coop: story: this Link's event: a cutscene '{other}' (4 changes")
            if t == at and talk:
                l.append(f"[host] coop: story: this Link's event: another event '{talk}' (6 changes")
            if not look and g == 'B':
                continue
            v = 1 if (turn and t >= turn) or (before and g == 'B') else 0
            l.append(f"[host] coop: test: carry: look {t}.0 s: KorokCarryProgressKeeper {'3' * 16 if g == 'A' else keeper} at 1.0 2.0 3.0: its IsClear {v}")
            if g == 'B':
                l.append(f'[host] coop: test: carry: look {t}.0 s: KorokCarry_Destination 2222222222222222 state 4 at 1 2 3, 2.0 m from this Link, object 2/80000001, IsInProgress -1, IsClear -1, IsInClearDist {int(t > 82)}, its pair')
                if own:
                    l.append(f'[host] coop: test: carry: look {t}.0 s: KorokCarryPassenger_Pair 1111111111111111 state 4 at 1 2 3, 2.0 m from this Link, object 2/80000002, IsInProgress 0, IsClear 0')
                elif t >= 66:
                    l.append(f"[host] coop: test: carry: look {t}.0 s: KorokCarryPassenger_Pair 0000000000000000{'' if t == 66 else ' ANOTHER GAME' + chr(39) + 'S, shown here,'} state 4 at 1 2 3, 2.0 m from this Link, object 1/80000002, IsInProgress -1, IsClear -1")
    return a, b


def selftest():
    ok = True
    for what, g, want in (('cleared in both, each by its talk', made(), 0), ('A talked to its passenger', made(a_talk='KorokCarryPassenger_Pair_D_T'), 0),
                          ('Dm_SY_0035 alone, in both', made(a_turn=0, a_talk=None, b_turn=0, b_talk=None), 11),
                          ('A cleared it, B had Dm_SY_0035 alone', made(b_turn=0, b_talk=None), 1),
                          ('B talked, and it was not cleared (main, before 2026-11-30)', made(b_turn=0), 1),
                          ("B's keeper turned with no talk", made(b_talk=None), 1), ("B's keeper turned, its talk with a passenger", made(b_talk='KorokCarryPassenger_Pair_D_T'), 1),
                          ('another pair cleared in B', made(keeper='4' * 16), 1), ('A did not deliver it', made(a_turn=0, b_turn=0), 11),
                          ('A delivered it, and no talk', made(a_talk=None), 11), ('B had its own passenger', made(own=True), 11),
                          ("B's keeper read clear before", made(before=True), 11), ('no look in B', made(look=False), 11)):
        rc, said = judge(*g)
        ok &= rc == want
        print('ok  ' if rc == want else 'FAIL', f'{what}: exit {rc}, wanted {want}', said[0] if rc != want else '')
    return 0 if ok else 1


def main():
    if sys.argv[1:] == ['--selftest']:
        return selftest()
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    rc, said = judge(*[open(d + '/totk.log', encoding='utf8', errors='replace').read().splitlines() for d in sys.argv[1:]])
    print('\n'.join(said))
    return rc


if __name__ == '__main__':
    sys.exit(main())
