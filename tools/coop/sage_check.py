"""The other player's Sages (docs/coop/sages.md): each is shown beside its player's stand-in, once, and takes nobody's place.

    python tools/coop/sage_check.py A B [C ...]     (each game's record folder: audit.jsonl in each)
    python tools/coop/sage_check.py --selftest      (made records: what it must fail, and must pass)

Judged by the actors each game has (audit "sages": of 0 its own in its follower slots, of N a copy of player N's):
  shown    a player's Sage out (no vow, drawn) for START_S, within NEAR_M of the other game's Link, whose stand-in of that
           player is shown: its copy is there, within PLACE_M (PLACE_FAST_M while it moves).
  gone     END_S after a player has no Sage out, or is no longer here, the other game has no copy of it.
  own      a game's own Sage, out before a copy of the same kind came, is still out MISS_S after, while its player has it
           (it must not be taken for the copy, nor deleted for it).
  alive    a game's record does not end within CRASH_S of a copy's coming while the other's goes on for CRASH_S more.
Exit 1 with anything found, 2 when no game had a Sage out beside the other's Link.
"""
import sys

from left_check import dist, load

START_S, NEAR_M, PLACE_M, PLACE_FAST_M, END_S, MISS_S, CRASH_S = 4.0, 60.0, 2.0, 6.0, 5.0, 6.0, 8.0


def own(a):
    return {s['k']: s for s in a.get('sages', []) if s['of'] == 0 and not s.get('vow')}


def near_t(g, t):
    b = min(g, key=lambda a: abs(a['t'] - t), default=None)
    return b if b and abs(b['t'] - t) <= 0.8 else None


def busy(a):
    return a.get('loading') or a.get('paused') or not a.get('me')


def check(G):
    bad, judged, said = [], 0, set()

    def find(key, text):
        if key not in said:
            said.add(key)
            bad.append(text)
    for x, X in enumerate(G):
        since = {}
        for i, a in enumerate(X):
            mine = own(a)
            for k in list(since):
                if k not in mine or mine[k].get('hid'):
                    del since[k]
            for k, s in mine.items():
                if not s.get('hid'):
                    since.setdefault(k, a['t'])
            for y, Y in enumerate(G):
                b = near_t(Y, a['t']) if y != x else None
                if not b or busy(a) or busy(b):
                    continue
                cp = {c['k']: c for c in b.get('sages', []) if c['of'] == a['id']}
                for k, s in mine.items():
                    if s.get('hid') or a['t'] - since[k] < START_S or dist(s['p'], b['me']['p']) > NEAR_M or not any(l['owner'] == a['id'] for l in b.get('links', [])):
                        continue
                    judged += 1
                    before = own(X[i - 1]).get(k) if i else None
                    fast = before and dist(before['p'], s['p']) > 1.5
                    c = cp.get(k)
                    if not c:
                        n = near_t(Y, a['t'] + 3)
                        if not n or not any(q['of'] == a['id'] and q['k'] == k for q in n.get('sages', [])):
                            find(('miss', x, k, y), f"shown: player {a['id']}'s Sage {k} at {a['t']:.1f}: no copy in game {y + 1}")
                    elif dist(c['p'], s['p']) > (PLACE_FAST_M if fast else PLACE_M):
                        n, m = near_t(X, a['t'] + 1), near_t(Y, a['t'] + 1)   # (two seconds running)
                        cn = [q for q in (m or {}).get('sages', []) if q['of'] == a['id'] and q['k'] == k]
                        if n and cn and k in own(n) and dist(cn[0]['p'], own(n)[k]['p']) > PLACE_FAST_M:
                            find(('place', x, k, y), f"shown: player {a['id']}'s Sage {k} at {a['t']:.1f}: its copy in game {y + 1} stands {dist(c['p'], s['p']):.1f} m off")
                for k in cp:
                    had = [l for l in X if a['t'] - END_S <= l['t'] <= a['t']]
                    if had and all(k not in own(l) for l in had) and had[-1]['t'] - had[0]['t'] > END_S - 1.5:
                        find(('stale', x, k, y), f"gone: game {y + 1} still has a copy of player {a['id']}'s Sage {k} at {a['t']:.1f}, {END_S:.0f} s after it went")
        for y, Y in enumerate(G):   # what a copy's coming did to this game's own, and to its record
            for i in range(1, len(X)):
                new = [(c['of'], c['k']) for c in X[i].get('sages', []) if c['of'] and not any(q['of'] == c['of'] and q['k'] == c['k'] for q in X[i - 1].get('sages', []))]
                for of, k in new:
                    t = X[i]['t']
                    if y != x and X[-1]['t'] - t < CRASH_S and Y[-1]['t'] - X[-1]['t'] > CRASH_S:
                        find(('crash', x), f"alive: game {x + 1}'s record ends {X[-1]['t'] - t:.1f} s after a copy of player {of}'s Sage {k} came, game {y + 1}'s goes on")
                    if k in own(X[i - 1]):
                        after = near_t(X, t + MISS_S)
                        if after and not busy(after) and k not in own(after) and not any(k in own(l) for l in X if t <= l['t'] <= t + MISS_S):
                            find(('own', x, k), f"own: game {x + 1}'s own Sage {k} is gone after a copy of player {of}'s came at {t:.1f}")
    return bad, judged


def line(t, pid, p, sages):
    return {'t': float(t), 'id': pid, 'me': {'p': p}, 'loading': 0, 'paused': 0, 'links': [{'owner': 3 - pid}], 'sages': sages}


def made(fate='ok'):
    a, b = [], []
    for t in range(0, 40):
        out = 5 <= t < 25
        sa = [{'of': 0, 'k': 0, 'vow': 0, 'hid': 0, 'p': [2.0, 0, 0]}] if out else []
        cp = [{'of': 1, 'k': 0, 'p': [2.1, 0, 0]}] if 6 <= t < 27 else []
        mine = [{'of': 0, 'k': 0, 'vow': 0, 'hid': 0, 'p': [6.0, 0, 0]}] if t >= 1 else []
        if fate == 'none':
            cp = []
        if fate == 'far' and cp:
            cp = [dict(cp[0], p=[30.0, 0, 0])]
        if fate == 'stale' and t >= 6:
            cp = [{'of': 1, 'k': 0, 'p': [2.1, 0, 0]}]
        if fate == 'took' and t >= 6:
            mine = []
        a.append(line(t, 1, [0, 0, 0], sa))
        if fate == 'crash' and t > 9:
            continue
        b.append(line(t, 2, [4, 0, 0], mine + cp))
    for x in (a, b):   # (game 2's own Sage, shown in game 1)
        pass
    for l in a:
        o = [m for m in b if m['t'] == l['t']]
        if o and any(s['of'] == 0 for s in o[0]['sages']):
            l['sages'] = l['sages'] + [{'of': 2, 'k': 0, 'p': [6.0, 0, 0]}]
    return [a, b]


def selftest():
    ok = True
    empty = made('none')
    for l in empty[0] + empty[1]:
        l['sages'] = []
    for what, g, want in (('both players\' Sages shown', made(), 0), ('no copy of it', made('none'), 1), ('its copy stands far off', made('far'), 1),
                          ('its copy stays after it went', made('stale'), 1), ('this game\'s own Sage goes for the copy', made('took'), 1),
                          ('the game ends as a copy comes', made('crash'), 1), ('nobody has a Sage out', empty, 2)):
        bad, n = check(g)
        got = 1 if bad else 0 if n else 2
        ok &= got == want
        print('ok  ' if got == want else 'FAIL', f'{what}: exit {got}, wanted {want}', bad[:2] if got != want else '')
    return 0 if ok else 1


def main():
    if sys.argv[1:] == ['--selftest']:
        return selftest()
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    try:
        G = [load(d) for d in sys.argv[1:]]
    except OSError as e:
        print('not judged:', e)
        return 2
    if not all(G):
        print('not judged: a game has no record')
        return 2
    bad, n = check(G)
    for b in bad:
        print('FAIL', b)
    print(f'{len(bad)} found; {n} seconds of a Sage beside the other game\'s Link judged')
    if not n and not bad:
        print('not judged: no Sage was out beside the other game\'s Link')
    return 1 if bad else 0 if n else 2


if __name__ == '__main__':
    sys.exit(main())
