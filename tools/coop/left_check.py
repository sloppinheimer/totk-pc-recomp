"""When a player leaves, what the enemies their game ran dropped stays for the players who go on, once (2026-11-30).

    python tools/coop/left_check.py A B [C ...]     (each game's record folder: audit.jsonl in each)
    python tools/coop/left_check.py --selftest      (made records: what it must fail, and must pass)

Judged by what each game sent and showed, never by what the sync says of the leave:
  stays    each drop (flag 64) the leaver sent at its last line heard, which a game that went on showed as a copy then, is
           sent by exactly one of the games that went on, 3 s on: its name, within NEAR_M, with its weapon's life, modifier
           and material. In none: lost. In two, or twice in one: doubled.
  back     when that player is here again, 10 s on every such drop is sent by at most one game, theirs included, and shown
           by none of them as two.
A drop picked up meanwhile is in no list any more: that is no loss past the first look, 3 s after the leave.
Exit 1 with anything found, 2 when no game left while another went on for 12 s, or none of its drops was shown there.
"""
import json
import sys
from pathlib import Path

DROP, NEAR_M, LOOK_S, BACK_S, ON_S = 64, 2.5, 3.0, 10.0, 12.0


def dist(a, b):
    return sum((x - y) ** 2 for x, y in zip(a, b)) ** 0.5


def load(d):
    out = []
    with open(Path(d) / 'audit.jsonl', encoding='utf8', errors='replace') as f:
        for ln in f:
            if ln.startswith('{"t"'):
                try:
                    out.append(json.loads(ln))
                except ValueError:   # (the last line of a game that was closed)
                    pass
    return out


def drops(line):
    return [s for s in line.get('sent', []) if s.get('flags', 0) & DROP and s['id'] < 1 << 31]


def at(g, t):   # the first line of a game at or after t
    return next((a for a in g if a['t'] >= t), None)


def spans(g, pid):   # [(first, last)] the stretches of a game's lines in which player pid's Link is shown
    out, on = [], None
    for a in g:
        if any(k['owner'] == pid for k in a.get('links', [])):
            on = (on[0] if on else a['t'], a['t'])
        elif on:
            out.append(on)
            on = None
    if on:
        out.append(on)
    return out


def like(s, n, p):
    return s['name'] == n and dist(s['p'], p) <= NEAR_M


def same(s, o):
    return all(s.get(k) == o.get(k) for k in ('life', 'ex', 'att'))


def leaves(G):   # (leaver index, its last moment shown everywhere, when it is back or None, the games that went on)
    for x, X in enumerate(G):
        if not X:
            continue
        pid = X[0]['id'] or next((a['id'] for a in X if a['id']), 0)
        sp = {y: spans(Y, pid) for y, Y in enumerate(G) if y != x and Y}
        ends = {}
        for y, ss in sp.items():
            for i, (_, e) in enumerate(ss):
                if G[y][-1]['t'] - e >= ON_S:
                    ends.setdefault(i, []).append((y, e, ss[i + 1][0] if i + 1 < len(ss) else None))
        for i, ys in ends.items():
            yield x, max(e for _, e, _ in ys), min((b for _, _, b in ys if b), default=None), [y for y, _, _ in ys]


def check(G):
    bad, judged = [], 0
    for x, t, back, ys in leaves(G):
        last = [a for a in G[x] if a['t'] <= t + 0.05]
        if not last:
            continue
        pid, kept = last[-1]['id'], []
        for d in drops(last[-1]):
            if any(c['owner'] == pid and c['id'] == d['id'] for y in ys for a in G[y] if t - 1.5 <= a['t'] <= t + 0.05 for c in a.get('copies', [])):
                kept.append(d)
        judged += len(kept)
        used = set()
        for d in kept:
            got = []
            for y in ys:
                a = at(G[y], t + LOOK_S)
                for k, s in enumerate(a.get('sent', []) if a else []):
                    if (y, k) not in used and s.get('flags', 0) & DROP and like(s, d['name'], d['p']):
                        got.append((y, k, s))
            what = f"{d['name']} of player {pid} ({d['p'][0]:.1f} {d['p'][1]:.1f} {d['p'][2]:.1f}), who left at {t:.1f}"
            # (the same name side by side: one each for the things there were)
            there = [o for o in kept if o['name'] == d['name'] and dist(o['p'], d['p']) <= 2 * NEAR_M]
            if not got:
                bad.append(f'stays: {what}: in no game that went on')
            elif len(got) > len(there):
                bad.append(f'stays: {what}: {len(got)} of it for {len(there)}, in games ' + ', '.join(str(g[0] + 1) for g in got))
            if got:
                y, k, s = min(got, key=lambda g: (not same(g[2], d), dist(g[2]['p'], d['p'])))
                used.add((y, k))
                if not same(s, d):
                    bad.append(f"stays: {what}: is another weapon in game {y + 1}: " + ', '.join(f'{q} {d.get(q)} now {s.get(q)}' for q in ('life', 'ex', 'att') if d.get(q) != s.get(q)))
            if back:
                tb, n = back + BACK_S, 0
                for g in [x] + ys:
                    a = at(G[g], tb)
                    own = a['id'] if a else 0
                    mine = [s for s in (a or {}).get('sent', []) if s.get('flags', 0) & DROP and like(s, d['name'], d['p'])]
                    n += len(mine)
                    shown = len(mine) + sum(like(c, d['name'], d['p']) for c in (a or {}).get('copies', []) if c['owner'] != own)
                    if shown > len(there):
                        bad.append(f'back: {what}, is here again at {back:.1f}: game {g + 1} shows {shown} of it for {len(there)}')
                if n > len(there):
                    bad.append(f'back: {what}, is here again at {back:.1f}: {n} of it sent for {len(there)}')
    return bad, judged


def line(t, pid, sent=(), copies=(), links=()):
    return {'t': float(t), 'id': pid, 'sent': list(sent), 'copies': list(copies), 'links': [{'owner': o} for o in links]}


def made(fate, back=None):
    """Game 1 goes on; game 2 runs two drops and leaves at 20 (fate: what game 1 has after; back: what each has at 40)"""
    sw = {'id': 7, 'name': 'Weapon_Sword_103', 'flags': DROP, 'p': [1, 0, 0], 'life': 12, 'ex': 3 << 24 | 5}
    it = {'id': 8, 'name': 'Item_Enemy_07', 'flags': DROP, 'p': [2, 0, 0]}
    own = {'id': 9, 'name': 'Item_Fruit_A', 'flags': 0, 'p': [3, 0, 0]}   # (thrown down by the leaver: goes)
    cp = [{'owner': 2, 'id': s['id'], 'name': s['name'], 'p': s['p']} for s in (sw, it, own)]
    a, b = [], []
    for t in range(0, 21):
        a.append(line(t, 1, copies=cp, links=[2]))
        b.append(line(t, 2, sent=[sw, it, own], links=[1]))
    keep = {'kept': [dict(sw, id=31), dict(it, id=32)], 'old': [], 'twice': [dict(sw, id=31), dict(it, id=32), dict(it, id=33)],
            'plain': [dict(sw, id=31, life=40, ex=None), dict(it, id=32)]}[fate]
    for t in range(21, 40):
        a.append(line(t, 1, sent=keep))
        if back:
            b.append(line(t, 0, sent=[sw, it, own]))
    for t in range(40, 60) if back else ():
        a.append(line(t, 1, sent=keep if back == 'both' else [], copies=cp, links=[2]))
        b.append(line(t, 2, sent=[sw, it, own], links=[1], copies=[{'owner': 1, 'id': s['id'], 'name': s['name'], 'p': s['p']} for s in keep] if back == 'both' else []))
    return [a, b]


def selftest():
    ok = True
    for what, g, want in (('both drops stay, as they were', made('kept'), 0), ('they go with their owner (before the fix)', made('old'), 1),
                          ('one is there twice', made('twice'), 1), ('the sword is a plain one', made('plain'), 1),
                          ('back: the taker has none, theirs again', made('kept', 'owner'), 0), ('back: both have them', made('kept', 'both'), 1),
                          ('nobody left', [made('kept')[0][:20], made('kept')[1][:20]], 2)):
        bad, n = check(g)
        got = 1 if bad else 0 if n else 2
        ok &= got == want
        print('ok  ' if got == want else 'FAIL', f'{what}: exit {got}, wanted {want}')
    c3 = made('kept')   # (a third player: both who went on took it)
    c3.append([line(a['t'], 3, sent=[dict(s, id=s['id'] + 50) for s in a['sent']], copies=a['copies'], links=[k['owner'] for k in a['links']]) for a in c3[0]])
    bad, n = check(c3)
    ok &= bool(bad)
    print('ok  ' if bad else 'FAIL', 'two of those who went on both have them: found', len(bad))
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
    bad, n = check(G)
    for b in bad:
        print('FAIL', b)
    print(f'{len(bad)} found; {n} drops of a player who left judged')
    if not n:
        print('not judged: nobody left while another went on for 12 s, or none of their drops was shown there')
    return 1 if bad else 0 if n else 2


if __name__ == '__main__':
    sys.exit(main())
