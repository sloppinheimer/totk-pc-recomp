"""When a player travels away from its game's drops, they stay for a player who is beside them, once ("It stays", 2026-11-30).

    python tools/coop/away_check.py A B [C ...]     (each game's record folder: audit.jsonl in each)
    python tools/coop/away_check.py --look 4 A B    (looked at so many seconds on: a follower that comes after its leader
                                                     counts as one who stayed until then, play-20261129-hinox)
    python tools/coop/away_check.py --selftest      (made records: what it must fail, and must pass)

Judged by what each game sent and showed. A travel is this game's Link over FAR_M from where it was a line before (or in
another map's load). Each drop of it (flag 64 or 32, or a made Item_ or Weapon_ of an older game) that lay at rest within
NEAR_LINK of a player who stayed, and which that player's game showed as a copy then:
  stays    LOOK_S on it is sent by exactly one game, not marked unloaded (128), and shown to the one who stayed once: its
           name, within NEAR_M, with its weapon's life, modifier and material. In none: lost. In two: doubled.
  back     when the traveller is within BACK_M of it again, BACK_S on, neither game shows more of it than there were.
  flipped  in a travel of both together (the other's Link went as well), neither sends the other's drop at the old place.
Not judged: one the stayer's Link stood within PICK_M of in between (it may have picked it up).
Exit 1 with anything found, 2 when nothing could be judged.
"""
import sys

from left_check import dist, load

DROP, STAYS, AWAY = 64, 32, 128
FAR_M, NEAR_LINK, NEAR_M, PICK_M, BACK_M, LOOK_S, BACK_S = 150.0, 60.0, 2.5, 2.0, 60.0, 8.0, 6.0


def ours(s):
    f = s.get('flags', 0)
    return s['id'] < 1 << 31 and not f & AWAY and (f & (DROP | STAYS) or f & 31 == 0 and s['name'].startswith(('Item_', 'Weapon_')))


def like(s, d):
    return s['name'] == d['name'] and dist(s['p'], d['p']) <= NEAR_M


def same(s, d):
    return all(s.get(k) == d.get(k) for k in ('life', 'ex', 'att'))


def at(g, t):
    return next((a for a in g if a['t'] >= t), None)


def span(g, a, b):
    return [x for x in g if a <= x['t'] <= b]


def me(a):
    return a['me']['p']


def travels(g):
    last = None   # (the last line that ran: a load's lines say nothing)
    for a in g:
        if a.get('loading') or not a.get('me'):
            continue
        if last and dist(me(a), me(last)) > FAR_M:
            yield last, a
        last = a


def check(G):
    bad, judged, seen = [], 0, set()
    for x, X in enumerate(G):
        for a, b in travels(X):
            before = [l for l in X if l['t'] <= a['t']][-4:]
            for y, Y in enumerate(G):
                if y == x:
                    continue
                w0, w1 = span(Y, a['t'] - 1.2, a['t'] + 0.2), at(Y, b['t'] + LOOK_S)
                if not w0 or not w1 or w1['t'] > b['t'] + LOOK_S + 3:
                    continue
                stayed = all(dist(me(l), me(w0[-1])) < FAR_M for l in span(Y, w0[-1]['t'], w1['t']) if l.get('me') and not l.get('loading'))
                for d in filter(ours, a['sent']):
                    if not any(ours(s) and s['id'] == d['id'] and dist(s['p'], d['p']) < 0.5 for l in before[:-1] for s in l['sent']):
                        continue   # (not at rest there yet)
                    if dist(me(w0[-1]), d['p']) > NEAR_LINK or (x, d['id'], a['t']) in seen:
                        continue
                    if not any(c['owner'] == a['id'] and c['id'] == d['id'] for l in w0 for c in l.get('copies', [])):
                        continue
                    if not stayed:
                        seen.add((x, d['id'], a['t']))
                        got = [s for s in w1['sent'] if s.get('flags', 0) & (DROP | STAYS) and like(s, d)]
                        own = [s for l in w0 for s in l['sent'] if like(s, d)]
                        if got and not own:
                            bad.append(f"flipped: {d['name']} of player {a['id']}: both travelled at {a['t']:.1f}, and game {y + 1} has it now")
                        continue
                    if any(dist(me(l), d['p']) <= PICK_M for l in span(Y, a['t'] - 1, w1['t']) if l.get('me')):
                        continue
                    seen.add((x, d['id'], a['t']))
                    judged += 1
                    there = [o for o in a['sent'] + w0[-1]['sent'] if ours(o) and o['name'] == d['name'] and dist(o['p'], d['p']) <= 2 * NEAR_M]
                    what = f"{d['name']} ({d['p'][0]:.1f} {d['p'][1]:.1f} {d['p'][2]:.1f}) of player {a['id']}, who travelled at {a['t']:.1f}"
                    got = []
                    for g, Z in enumerate(G):
                        l = at(Z, b['t'] + LOOK_S)
                        got += [(g, s) for s in (l or {}).get('sent', []) if ours(s) and like(s, d)]
                    shown = sum(ours(s) and like(s, d) for s in w1['sent']) + sum(like(c, d) for c in w1.get('copies', []) if c['owner'] != w1['id'])
                    if not got:
                        bad.append(f'stays: {what}: in no game')
                    elif len(got) > len(there) or shown > len(there):
                        bad.append(f'stays: {what}: {len(got)} of it sent, {shown} shown to the one who stayed, for {len(there)}')
                    elif not any(same(s, d) for _, s in got):
                        bad.append(f"stays: {what}: is another weapon in game {got[0][0] + 1}")
                    if len(got) and shown < 1:
                        bad.append(f'stays: {what}: not shown to the one who stayed')
                    back = next((l for l in X if l['t'] > b['t'] and l.get('me') and not l.get('loading') and dist(me(l), d['p']) < BACK_M), None)
                    for g in (x, y) if back else ():
                        l = at(G[g], back['t'] + BACK_S)
                        if not l:
                            continue
                        n = sum(ours(s) and like(s, d) for s in l['sent']) + sum(like(c, d) for c in l.get('copies', []) if c['owner'] != l['id'])
                        if n > len(there):
                            bad.append(f"back: {what}, is there again at {back['t']:.1f}: game {g + 1} shows {n} of it for {len(there)}")
    return bad, judged


def line(t, pid, p, sent=(), copies=(), loading=0):
    return {'t': float(t), 'id': pid, 'me': {'p': p}, 'loading': loading, 'sent': list(sent), 'copies': list(copies)}


def made(fate, back=None, together=False):
    """Game 1 drops two things, travels 900 m at 20 (loading to 25) and is back at 45; game 2 stays 10 m from them."""
    sw = {'id': 7, 'name': 'Weapon_Sword_103', 'flags': DROP, 'p': [10, 0, 0], 'life': 12, 'ex': 3 << 24 | 5}
    it = {'id': 8, 'name': 'Item_Enemy_07', 'flags': STAYS, 'p': [12, 0, 0]}
    cp = [{'owner': 1, 'id': s['id'], 'name': s['name'], 'p': s['p']} for s in (sw, it)]
    n = {'kept': [dict(sw, id=31), dict(it, id=32)], 'old': [], 'twice': [dict(sw, id=31), dict(it, id=32), dict(it, id=33)],
         'plain': [dict(sw, id=31, life=40, ex=None), dict(it, id=32)], 'ghost': [], 'both': [dict(sw, id=31), dict(it, id=32)]}[fate]
    ncp = [{'owner': 2, 'id': s['id'], 'name': s['name'], 'p': s['p']} for s in n]
    g1 = {'ghost': [dict(sw, flags=DROP | AWAY), dict(it, flags=STAYS | AWAY)], 'both': [sw, it]}.get(fate, [])
    a, b = [], []
    for t in range(0, 60):
        here = t <= 20 or t >= 45
        a.append(line(t, 1, [0, 0, 0] if here else [900, 0, 0], [sw, it] if t <= 20 else (n if back == 'own' and t >= 45 else g1), ncp if t > 22 else [], int(20 < t < 25)))
        b.append(line(t, 2, [0, 0, 0] if t <= 20 or not together else [900, 0, 0], n if t > 20 else [], cp if t <= 20 else (cp if g1 else [])))
    return [a, b]


def selftest():
    ok = True
    for what, g, want in (('both stay', made('kept'), 0), ('they go with the traveller (before the fix)', made('old'), 1),
                          ('one is there twice', made('twice'), 1), ('the sword is a plain one', made('plain'), 1),
                          ('only listed as unloaded, never taken', made('ghost'), 1), ('both games have them', made('both'), 1),
                          ('the traveller, back, has its own again beside the copy', made('kept', 'own'), 1),
                          ('both travelled, nothing flipped', made('old', together=True), 2), ('both travelled, and it flipped', made('kept', together=True), 1),
                          ('nobody travelled', [[l for l in made('kept')[0] if l['t'] <= 20], made('kept')[1]], 2)):
        bad, n = check(g)
        got = 1 if bad else 0 if n else 2
        ok &= got == want
        print('ok  ' if got == want else 'FAIL', f'{what}: exit {got}, wanted {want}', bad[:2] if got != want else '')
    return 0 if ok else 1


def main():
    global LOOK_S
    if sys.argv[1:] == ['--selftest']:
        return selftest()
    args = sys.argv[1:]
    if args[:1] == ['--look'] and len(args) > 1:
        LOOK_S, args = float(args[1]), args[2:]
    if len(args) < 2:
        print(__doc__)
        return 2
    try:
        G = [load(d) for d in args]
    except OSError as e:
        print('not judged:', e)
        return 2
    bad, n = check(G)
    for b in bad:
        print('FAIL', b)
    print(f'{len(bad)} found; {n} drops of a player who travelled away judged')
    if not n and not bad:
        print('not judged: nobody travelled while another stayed beside a drop that game showed')
    return 1 if bad else 0 if n else 2


if __name__ == '__main__':
    sys.exit(main())
