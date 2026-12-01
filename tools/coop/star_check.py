"""A shooting star for both players, and its Star Fragment for whoever comes to it, once (docs/coop/sky-drops.md).

    python tools/coop/star_check.py A B [C ...] [--wait S] [--untouched]     (each game's record folder: audit.jsonl in each)
    python tools/coop/star_check.py --selftest      (made records: what it must fail, and must pass)

Judged by what each game sent and showed, never by what the record of it (coop_star.c) says:
  star      one game runs a star at a time while the players stand within SHARE_M: no star of another game's own beside it.
  shown     a star one game sends is shown as a copy in each game whose Link is within SEE_M of it, SEE_S after it was made.
  fragment  when a star that lay still (the same place two lines running), or one a Link stood within REACH_M of on the
            ground as it went (put beside it, so no second line), is no longer sent, and a Link of either game stood
            within REACH_M (x and z) of it then, MAKE_S on exactly one Star Fragment (Item_Ore_J) lies within NEAR_M of it,
            in one game, and each game with a Link within SEE_FRAG_M shows it. None: lost. Two: doubled.
  stays     a fragment that is no longer sent with no Link within PICK_M of it is there again, KEEP_S after a Link has come
            within REACH_M of its place. One that a Link stood at counts as picked up (no record says
            it was; said in the last line), and must not come back. With --untouched nobody pressed A: such a one is lost.
  alone     a star that lay still is sent until a Link is within REACH_M of it, for as long as one is within SENT_M: one that is
            no longer sent, its game in no load, ended by itself. With --wait S a star must have lain S seconds so, every Link
            over ALONE_M off (nearer, the game looks for what stands on it), before one came: else not judged.
Exit 1 with anything found, 2 when no star was reached (or, with --wait, none waited that long).
"""
import sys

from left_check import dist, load

STAR, FRAG, AWAY = 'FldObj_ShootingStar', 'Item_Ore_J', 128
SHARE_M, SEE_M, SEE_S, REACH_M, NEAR_M, MAKE_S, SEE_FRAG_M, PICK_M, KEEP_S = 600.0, 900.0, 3.0, 25.0, 10.0, 8.0, 60.0, 3.5, 8.0
SENT_M, ALONE_M = 1450.0, 350.0


def me(a):
    return a['me']['p'] if a.get('me') and not a.get('loading') else None


def xz(a, b):
    return ((a[0] - b[0]) ** 2 + (a[2] - b[2]) ** 2) ** 0.5


def sent(a, n):
    return [s for s in a['sent'] if s['name'] == n and s['id'] < 1 << 31 and not s.get('flags', 0) & AWAY]


def at(g, t):
    return next((a for a in g if a['t'] >= t), None)


def near_t(g, t):   # a game's line of about that moment
    b = min(g, key=lambda a: abs(a['t'] - t), default=None)
    return b if b and abs(b['t'] - t) <= 1.5 else None


def shows(a, n, p, m):
    return sum(dist(s['p'], p) <= m for s in sent(a, n)) + sum(c['name'] == n and c['owner'] != a['id'] and dist(c['p'], p) <= m for c in a.get('copies', []))


def lies(G, p, t):   # (how many games' own fragments lie there, the games that show one)
    ls = [at(g, t) for g in G]
    return sum(dist(s['p'], p) <= NEAR_M for l in ls if l for s in sent(l, FRAG)), [bool(l) and shows(l, FRAG, p, NEAR_M) > 0 for l in ls], ls


picked = []   # (fragments that went with a Link at them: when)


def check(G, wait=0, untouched=False):
    picked.clear()
    bad, judged, said, waited, lay = [], 0, set(), 0.0, {}
    for x, X in enumerate(G):
        first = {}
        for i, a in enumerate(X):
            for s in sent(a, STAR):
                first.setdefault(s['id'], a['t'])
                for y, Y in enumerate(G):
                    b = near_t(Y, a['t'])
                    if y == x or not b or not me(a) or not me(b):
                        continue
                    if y > x and sent(b, STAR) and xz(me(a), me(b)) < SHARE_M and ('two', int(a['t'] / 30)) not in said:
                        said.add(('two', int(a['t'] / 30)))
                        bad.append(f"star: at {a['t']:.1f} games {x + 1} and {y + 1} each run one, their Links {xz(me(a), me(b)):.0f} m apart")
                    if a['t'] - first[s['id']] > SEE_S and dist(me(b), s['p']) < SEE_M and not any(c['name'] == STAR for c in b.get('copies', [])) and ('seen', x, s['id'], y) not in said:
                        c = at(Y, b['t'] + 1.5)
                        if not c or not any(k['name'] == STAR for k in c.get('copies', [])) and any(k['id'] == s['id'] for k in sent(near_t(X, c['t']) or a, STAR)):
                            said.add(('seen', x, s['id'], y))
                            bad.append(f"shown: game {x + 1}'s star at {a['t']:.1f} is not in game {y + 1}, its Link {dist(me(b), s['p']):.0f} m off")
            if i < 2 or i + 1 >= len(X):
                continue
            for s in sent(a, STAR):   # reached: it lay still, and is gone from the next line on
                still = [o for o in sent(X[i - 1], STAR) if o['id'] == s['id'] and dist(o['p'], s['p']) < 0.5]
                off = [dist(me(l), s['p']) for Z in G for l in [near_t(Z, a['t'])] if l and me(l)]
                if still and len(off) == len(G) and min(off) > ALONE_M:
                    lay.setdefault((x, s['id']), X[i - 1]['t'])
                    waited = max(waited, a['t'] - lay[x, s['id']])
                else:
                    lay.pop((x, s['id']), None)
                if any(o['id'] == s['id'] for l in X[i + 1:i + 3] for o in sent(l, STAR)):
                    continue
                by = sorted({g for g, Z in enumerate(G) for l in Z if a['t'] - 0.1 <= l['t'] <= a['t'] + 2.1 and me(l) and
                             (xz if still else dist)(me(l), s['p']) <= REACH_M + 3})
                if not by and still and off and min(off) < SENT_M and not any(l.get('loading') or not l.get('me') for l in X[i + 1:i + 3]):
                    judged += 1
                    bad.append(f"alone: the star of game {x + 1} at {s['p'][0]:.0f} {s['p'][1]:.0f} {s['p'][2]:.0f} is no longer there from {X[i + 1]['t']:.1f}, the nearest Link {min(off):.0f} m off")
                if not by or at(X, a['t'] + MAKE_S) is None:
                    continue
                judged += 1
                n, sh, ls = lies(G, s['p'], a['t'] + MAKE_S)
                what = f"the star of game {x + 1} at {s['p'][0]:.0f} {s['p'][1]:.0f} {s['p'][2]:.0f}, reached by game {', '.join(str(g + 1) for g in by)} at {a['t']:.1f}"
                took = any(l and me(l) and dist(me(l), s['p']) <= PICK_M for Z in G for l in Z if a['t'] + 1 <= l['t'] <= a['t'] + MAKE_S)
                if n > 1:
                    bad.append(f'fragment: {what}: {n} of it lie there')
                elif n == 0 and (untouched or not (took and any(dist(o['p'], s['p']) < NEAR_M for Z in G for l in Z if a['t'] <= l['t'] <= a['t'] + MAKE_S for o in sent(l, FRAG)))):
                    bad.append(f'fragment: {what}: none lies there')
                elif n:
                    for g, l in enumerate(ls):
                        if l and me(l) and dist(me(l), s['p']) <= SEE_FRAG_M and not sh[g]:
                            bad.append(f'fragment: {what}: game {g + 1} does not show it')
            for s in sent(a, FRAG):   # no longer sent here
                if any(dist(o['p'], s['p']) < NEAR_M for l in X[i + 1:i + 3] for o in sent(l, FRAG)) or (round(s['p'][0]), round(s['p'][2]), int(a['t'] / 5)) in said:
                    continue
                said.add((round(s['p'][0]), round(s['p'][2]), int(a['t'] / 5)))
                span = [l for Z in G for l in Z if a['t'] - 1.1 <= l['t'] <= a['t'] + 2.1 and me(l)]
                if any(dist(o['p'], s['p']) < NEAR_M for l in span if l['t'] > a['t'] + 1 for o in sent(l, FRAG)):
                    continue   # (another game has it on)
                taken = any(dist(me(l), s['p']) <= PICK_M for l in span)
                later = [l for Z in G for l in Z if l['t'] > a['t'] + 4 and me(l)]
                if taken:
                    again = next((l for l in later if any(dist(o['p'], s['p']) < NEAR_M for o in sent(l, FRAG))), None)
                    judged += 1
                    if not untouched:
                        picked.append(a['t'])
                    else:
                        bad.append(f"stays: the fragment gone at {a['t']:.1f} with a Link at it, and nobody picked it up")
                    if again:
                        bad.append(f"stays: the fragment picked up at {a['t']:.1f} lies there again at {again['t']:.1f}")
                    continue
                for Z in G:
                    come = next((l for l in Z if l['t'] > a['t'] + 4 and me(l) and xz(me(l), s['p']) <= REACH_M), None)
                    end = come and at(Z, come['t'] + KEEP_S)
                    if not end or not me(end) or xz(me(end), s['p']) > REACH_M:
                        continue
                    judged += 1
                    n, _, _ = lies(G, s['p'], end['t'])
                    if n != 1 and not any(dist(me(l), s['p']) <= PICK_M and come['t'] <= l['t'] <= end['t'] for l in later):
                        bad.append(f"stays: the fragment unloaded at {a['t']:.1f}: {n} of it lie there {KEEP_S:.0f} s after a Link came at {come['t']:.1f}")
    if wait and waited < wait and not bad:
        print(f'no star lay {wait:.0f} s with every Link over {ALONE_M:.0f} m off ({waited:.0f} s at most)')
        judged = 0
    return bad, judged


def line(t, pid, p, sent=(), copies=()):
    return {'t': float(t), 'id': pid, 'me': {'p': p}, 'loading': 0, 'sent': list(sent), 'copies': list(copies)}


def made(reached_by=2, frag='one', back='kept', hold=True, quick=False, ends=20, at_it=False):
    """Game 1's star flies 0 to 10, lies at 900 from 10 on; a Link comes at 20; the fragment lies from 22; everybody leaves at
    40 (unloaded), and game 2's Link is back at 50."""
    at_p, a, b = [900.0, 0, 0], [], []
    star = lambda t: {'id': 7, 'name': STAR, 'flags': 64, 'p': at_p if t >= 10 else [t * 90.0, 600.0 - 60 * t, 0]}
    fr = {'id': 9, 'name': FRAG, 'flags': 64, 'p': at_p}
    for t in range(0, 70):
        if quick and 11 <= t <= 19:
            continue   # (the star's one line on the ground, then a Link put beside it)
        there = 20 <= t < 40 or t >= 50 or at_it is not False and t >= 20
        p1 = [900.0, 0, 10] if reached_by == 1 and there else [0.0, 0, 0]
        p2 = [900.0, 0, 0.5 if at_it else 12] if there else [5.0, 0, 0]
        s1 = [star(t)] if t <= (10 if quick else ends) else []
        s2 = []
        if not hold and 3 <= t <= 20:
            s2 = [dict(star(t), id=3, p=[0, 500, t])]
        lying = (t >= 22 and (not at_it or t < at_it)) if at_it is not False else 22 <= t < 40 or (t >= 52 and back == 'kept')
        if lying and frag != 'none':
            if frag != 'copy':
                (s1 if reached_by == 1 else s2).append(dict(fr))
            if frag == 'two':
                (s2 if reached_by == 1 else s1).append(dict(fr, id=11))
        cp = lambda src, o: [{'owner': o, 'id': s['id'], 'name': s['name'], 'p': s['p']} for s in src]
        a.append(line(t, 1, p1, s1, cp(s2, 2) + (cp([fr], 2) if frag == 'copy' and lying else [])))
        b.append(line(t, 2, p2, s2, cp(s1, 1) if frag != 'unshown' else [c for c in cp(s1, 1) if c['name'] != STAR]))
    if quick:
        for l in a + b:
            l['t'] -= 9.0 if l['t'] > 15 else 0
    return [a, b]


def selftest():
    ok = True
    for what, g, want, *w in (('the other player reaches it alone', made(), 0), ('its own game\'s Link reaches it', made(1), 0),
                          ('reached alone, no fragment (before the fix)', made(frag='none'), 1), ('two fragments', made(frag='two'), 1),
                          ('unloaded, and not there for who comes back', made(back='gone'), 1), ('each game has its own star', made(hold=False), 1),
                          ('the star is not shown in the other game', made(frag='unshown'), 1),
                          ('nobody reached it', [[l for l in h if l['t'] < 18] for h in made()], 2),
                          ('reached as it lands, the fragment there', made(quick=True), 0),
                          ('reached as it lands, no fragment', made(quick=True, frag='none'), 1),
                          ('it ends by itself, every Link far', [[l for l in h if l['t'] < 19] for h in made(ends=15)], 1),
                          ('it waits 8 s, every Link far, and is reached', made(), 0, 8),
                          ('it waits 8 s, 60 wanted', made(), 2, 60),
                          ('gone at once, a Link 0.5 m off, nobody pressed', made(at_it=23), 1, 0, True),
                          ('gone later, a Link 0.5 m off, nobody pressed', made(at_it=45), 1, 0, True),
                          ('never there, a Link 0.5 m off, the other game showing one', made(at_it=23, frag='copy'), 1, 0, False),
                          ('it stays, a Link 0.5 m off, nobody pressed', made(at_it=99), 0, 0, True),
                          ('picked up in a play, a Link 0.5 m off', made(at_it=45), 0)):
        bad, n = check(g, *w)
        got = 1 if bad else 0 if n else 2
        ok &= got == want
        print('ok  ' if got == want else 'FAIL', f'{what}: exit {got}, wanted {want}', bad[:2] if got != want else '')
    return 0 if ok else 1


def main():
    if sys.argv[1:] == ['--selftest']:
        return selftest()
    wait = 0
    if '--wait' in sys.argv:
        i = sys.argv.index('--wait')
        wait = float(sys.argv[i + 1])
        del sys.argv[i:i + 2]
    untouched = '--untouched' in sys.argv
    sys.argv = [a for a in sys.argv if a != '--untouched']
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    try:
        G = [load(d) for d in sys.argv[1:]]
    except OSError as e:
        print('not judged:', e)
        return 2
    bad, n = check(G, wait, untouched)
    for b in bad:
        print('FAIL', b)
    print(f'{len(bad)} found; {n} stars and fragments judged' + (f'; {len(picked)} went with a Link at them and count as picked up, which no record says' if picked else ''))
    if not n and not bad:
        print('not judged: no star that lay still was reached, and no fragment went')
    return 1 if bad else 0 if n else 2


if __name__ == '__main__':
    sys.exit(main())
