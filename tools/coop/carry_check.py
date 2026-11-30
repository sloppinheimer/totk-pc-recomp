"""A carry pair's Korok brought to its friend by one player, the other waiting at the friend without a passenger of their own
(docs/coop/puzzles-and-shrines.md "Koroks, only if there"; run: tools/coop/carry_test.ps1). Does the pair's event play there too?

    python tools/coop/carry_check.py A B [--press S]     (each game's record folder: totk.log in each)
    python tools/coop/carry_check.py --selftest          (made records: what it must fail, and must pass)

Judged by the game's own events ("coop: story: this Link's event"), never by what the Korok sync says it did:
  the pair's event is the first event that is no talk in game A after its passenger was cleared there (or was put, else a talk);
  PASS: game B plays an event of that name after its own "look" has begun and before B presses anything (--press, 55 s), as a
  press at the friend starts a talk and would read as an event.
VOID (exit 11): the passenger was not cleared in game A, A played no event for it, B has no look lines, B's own passenger was
loaded, or B played that event before A's passenger was put.
Exit 0 PASS, 1 FAIL (with what B had of the pair around then), 11 VOID.
"""
import re
import sys

EV = re.compile(r"story: this Link's event: (a cutscene|another event|a talk) '([^']+)'")
LOOK = re.compile(r"test: carry: look ([\d.]+) s: (.*)")


def judge(a, b, press=55.0):
    """(exit code, what to say) from the two games' log lines"""
    put = next((i for i, l in enumerate(a) if 'test: carry: the passenger' in l), None)
    cl = next((i for i, l in enumerate(a) if put is not None and i > put and re.search(r'korok: carry: .* cleared here', l)), None)
    if put is None or cl is None:
        return 11, ['VOID: the passenger was not delivered in game A']
    found = [m.groups() for l in a[cl:] + a[put:cl] for m in [EV.search(l)] if m]
    kind, ev = next((e for e in found if e[0] != 'a talk'), found[0] if found else ('', ''))
    if not ev:
        return 11, ['VOID: game A cleared the pair and played no event for it']
    looks = [(i, float(m.group(1)), m.group(2)) for i, l in enumerate(b) for m in [LOOK.search(l)] if m]
    if not looks:
        return 11, ['VOID: game B has no look lines: TOTK_COOP_TEST_CARRY was not set there']
    said = [f"the pair's event is '{ev}'; game B's parts of the pair, each first and last second seen and how it changed:"]
    parts = {}
    for _, t, w in looks:
        m = re.match(r"(\S+ [0-9a-f]{16}( ANOTHER GAME'S)?)", w)
        k = m.group(1) if m else 'nothing'
        v = re.sub(r' at [-\d. ]+, [\d.]+ m from this Link', '', w[m.end():]) if m else ''
        parts.setdefault(k, []).append((t, v, w))
    for k, rows in sorted(parts.items()):
        last = None
        for t, v, w in rows:
            if v != last:
                said.append(f'  {t:.1f} s: {w}')
            last = v
        said.append(f'  {rows[-1][0]:.1f} s, the last: {rows[-1][2]}')
    # (its own is the map's, with a placement hash; a copy has none, whatever else the line says of it)
    if any(k.startswith('KorokCarryPassenger_Pair') and 'ANOTHER' not in k and not k.endswith(' ' + '0' * 16) for k in parts):
        return 11, ["VOID: game B had a passenger of its own loaded"] + said
    start, end = looks[0][0], next((i for i, t, _ in looks if t >= press), len(b))
    hits = [i for i, l in enumerate(b) for m in [EV.search(l)] if m and m.group(2) == ev and (m.group(1) == 'a talk') == (kind == 'a talk')]
    if any(i < start for i in hits):
        return 11, [f"VOID: game B played '{ev}' before its first look"] + said
    if any(start <= i < end for i in hits):
        return 0, [f"PASS: game B played '{ev}' too, before anything was pressed there"] + said
    copy = any(('ANOTHER' in k or k.endswith(' ' + '0' * 16)) and k.startswith('KorokCarryPassenger') for k in parts)
    friend = any(k.startswith('KorokCarry_Destination') for k in parts)
    why = ('game A\'s passenger was never shown in game B' if not copy else 'the friend was not loaded in game B' if not friend else
           'the passenger\'s copy and the friend were both there')
    other = sorted({m.group(1) + ' ' + m.group(2) for l in b[start:] for m in [EV.search(l)] if m})
    return 1, [f"FAIL: the pair's event did not play in game B, whose Link stood at the friend: {why}; events B played since its first look: {', '.join(other) or 'none'}"] + said


def made(clear=True, a_ev="a cutscene 'KorokCarry_Clear'", b_ev="a cutscene 'KorokCarry_Clear'", at=44, own=False, copy=True, look=True):
    a = ["[host] coop: story: this Link's event: another event 'DefaultBootEvent' (1 changes"]
    b = list(a)
    for t in range(20, 70):
        if t == 40:
            a.append('[host] coop: test: carry: the passenger 1111111111111111, 2.0 m from this Link, is put at 1 2 3 (1 loaded)')
        if t == 42 and clear:
            a.append('[host] coop: korok: carry: KorokCarryPassenger_Pair_F 1111111111111111 cleared here at 1 2 3 (1 so far)')
        if t == 43 and a_ev:
            a.append(f"[host] coop: story: this Link's event: {a_ev} (3 changes")
        if t == at and b_ev:
            b.append(f"[host] coop: story: this Link's event: {b_ev} (3 changes")
        if look:
            b.append(f'[host] coop: test: carry: look {t}.0 s: KorokCarry_Destination 2222222222222222 state 4 at 1 2 3, 2.0 m from this Link, object 2/80000001, IsInProgress -1, IsClear 0')
            if copy and t >= 40:
                b.append(f"[host] coop: test: carry: look {t}.0 s: KorokCarryPassenger_Pair_F 0000000000000000 ANOTHER GAME'S, shown here, state 4 at 1 2 3, 2.0 m from this Link, object 1/80000002, IsInProgress 1, IsClear 0")
            if own:
                b.append(f'[host] coop: test: carry: look {t}.0 s: KorokCarryPassenger_Pair_F 1111111111111111 state 4 at 1 2 3, 2.0 m from this Link, object 2/80000002, IsInProgress 0, IsClear 0')
    return a, b


def selftest():
    ok = True
    for what, g, want in (('it plays in both', made(), 0), ('it plays in A alone', made(b_ev=None), 1), ('B plays another cutscene', made(b_ev="a cutscene 'Dm_Other'"), 1),
                          ('a talk, by a press', made(b_ev="a talk 'KorokCarry_Clear'"), 1), ('that event, after B pressed', made(at=60), 1),
                          ('B had played it before its first look', made(at=0), 1), ('no copy in B', made(b_ev=None, copy=False), 1),
                          ('not delivered in A', made(clear=False), 11), ('A played no event', made(a_ev=None), 11), ("the pair's event is a talk, in both", made(a_ev="a talk 'X'", b_ev="a talk 'X'"), 0), ('it is a talk, B had a cutscene', made(a_ev="a talk 'X'"), 1),
                          ('B had its own passenger', made(own=True), 11), ('its copy not named as one for a second', (made()[0], [l.replace(" ANOTHER GAME'S, shown here,", '', 1) if 'look 40.0' in l else l for l in made()[1]]), 0), ('no look in B', made(look=False), 11)):
        rc, said = judge(*g)
        ok &= rc == want
        print('ok  ' if rc == want else 'FAIL', f'{what}: exit {rc}, wanted {want}', said[0] if rc != want else '')
    return 0 if ok else 1


def main():
    if sys.argv[1:] == ['--selftest']:
        return selftest()
    press = float(sys.argv.pop(sys.argv.index('--press') + 1)) if '--press' in sys.argv else 55.0
    args = [x for x in sys.argv[1:] if x != '--press']
    if len(args) != 2:
        print(__doc__)
        return 2
    rc, said = judge(*[open(d + '/totk.log', encoding='utf8', errors='replace').read().splitlines() for d in args], press)
    print('\n'.join(said))
    return rc


if __name__ == '__main__':
    sys.exit(main())
