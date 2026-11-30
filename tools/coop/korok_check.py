"""A Korok one player finds is found for another only when they were there ("Only if there", 2026-11-30).

    python tools/coop/korok_check.py A B [C ...] [--idle]     (each game's record folder: audit.jsonl in each)
    python tools/coop/korok_check.py --selftest      (made records: what it must fail, and must pass)

Judged by each game's own Koroks (audit "koroks": those found there this session, those loaded there and whether each reads
found), never by what the sync says it gave:
  given    a player within NEAR_M of a Korok another finds, in its map and not in a load: theirs comes out within GIVEN_S by
           its own event (its logic's Appear, which its brain sets once the save has it; IsChecked is what the sync itself
           writes, so that alone is none), or it was found in their save already, or is not calculated there (asleep).
  kept     a player beyond FAR_M of it, in another map or in a load then, or who came to the session later: theirs does not
           read found by another's word ever; nor while they are beyond FAR_M of it; nor within UNDER_S of its being
           loaded with them within NEAR_M of it (its puzzle was left solved under them); with --idle (a run whose other
           player does nothing) nor at any time, nor then its puzzle solved (Found), its event asked for or playing.
Between NEAR_M and FAR_M nothing is judged: the two games' places are a second apart.
Exit 1 with anything found, 2 when no Korok was found while another player's game ran.
"""
import sys

from left_check import dist, load

NEAR_M, FAR_M, GIVEN_S, UNDER_S = 190.0, 215.0, 40.0, 15.0


def at(g, t):
    b = min(g, key=lambda a: abs(a['t'] - t), default=None)
    return b if b and abs(b['t'] - t) <= 1.5 else None


def busy(a):
    return a.get('koroks', {}).get('load') or not a.get('me')


def finds(g):   # {hash: (its first line's time, the entry)}
    out = {}
    for a in g:
        for k in a.get('koroks', {}).get('found', []):
            out.setdefault(k['h'], (a['t'], k))
    return out


def reads(a, h):   # 1 found, 0 not, None not loaded there
    for k in a.get('koroks', {}).get('here', []):
        if k['h'] == h:
            return int(k['a'] == 1)


def runs(a, h):   # it is calculated there, so its brain can ask for its event
    return any(k['h'] == h and k.get('st', 4) == 4 for k in a.get('koroks', {}).get('here', []))


def stirs(a, h):   # its puzzle solved there, its event asked for or playing
    return bool(a['koroks'].get('play')) or any(k['h'] == h and (k.get('f') == 1 or k.get('req') == 1) for k in a['koroks']['here'])
    return None


def came_out(later, h):   # its own event ran there
    return any(reads(l, h) == 1 for l in later)


def check(G, idle=False):
    bad, n_given, n_kept = [], 0, 0
    F = [finds(g) for g in G]
    for x, X in enumerate(G):
        for h, (t, k) in F[x].items():
            if k['set'] or k.get('carry'):
                continue
            a = at(X, t)
            for y, Y in enumerate(G):
                if y == x or not Y or Y[-1]['t'] < t + 3:
                    continue
                if h in F[y] and not F[y][h][1]['set'] and F[y][h][0] < t:
                    continue   # (their own find, before)
                b = at(Y, t)
                same = b and not busy(b) and a and b['koroks']['map'] == a['koroks']['map']
                d = dist(b['me']['p'], k['p']) if b and b.get('me') else None
                if any(reads(l, h) == 1 for l in Y if l['t'] < t - 1):
                    continue   # (found in their save already)
                if same and d <= NEAR_M:
                    later = [l for l in Y if t <= l['t'] <= t + GIVEN_S]
                    if not any(runs(l, h) for l in later) or later[-1]['t'] < t + GIVEN_S - 3:
                        continue   # (not loaded there, or the record ends)
                    n_given += 1
                    if not came_out(later, h):
                        bad.append(f'given: Korok {h} found by game {x + 1} at {t:.1f} with player {y + 1} {d:.0f} m off: its own event did not run in theirs within {GIVEN_S:.0f} s')
                    continue
                if same and d < FAR_M:
                    continue
                n_kept += 1
                if h in F[y] and F[y][h][1]['set']:
                    bad.append(f'kept: Korok {h} found by game {x + 1} at {t:.1f}: given to player {y + 1}, who was not there, at {F[y][h][0]:.1f}')
                    continue
                came = None
                for l in Y:
                    if l['t'] < t or busy(l):
                        continue
                    d = dist(l['me']['p'], k['p']) if l['koroks']['map'] == a['koroks']['map'] else 1e9
                    came = (came or l['t']) if d <= NEAR_M and reads(l, h) is not None else None   # (near it, and it is loaded)
                    if reads(l, h) == 1 or (idle and came and stirs(l, h)):
                        if d > FAR_M:
                            bad.append(f'kept: Korok {h}, found by game {x + 1} at {t:.1f}, reads found in game {y + 1} at {l["t"]:.1f} with its player {d:.0f} m off')
                        elif came and (idle or l['t'] - came <= UNDER_S):
                            bad.append(f'kept: Korok {h}, found by game {x + 1} at {t:.1f}, is solved under player {y + 1} as they come to it at {came:.1f}')
                        break
    return bad, n_given, n_kept


def made(fate, dy=20.0, come=None, own=None, slow=0):   # game 1 finds K at 10 s, game 2's player dy off, at K from come on
    a, b = [], []
    for t in range(0, 80):
        p2 = [0.0 if come is not None and t >= come else dy, 0, 0]
        near = p2[0] <= 170
        got = (fate in ('given', 'mute') and t >= 12) or (fate == 'under' and come is not None and t >= come + slow + 3) or (own is not None and t >= own) or (fate == 'saved')
        k = {'h': 'ab', 'set': 0, 'carry': 0, 'p': [0.0, 0, 0]}
        a.append({'t': float(t), 'id': 1, 'me': {'p': [0.0, 0, 0]}, 'koroks': {'map': 0, 'load': 0, 'ev': 0, 'found': [k] if t >= 10 else [], 'here': [{'h': 'ab', 'a': int(t >= 10), 'c': 0}], 'left': []}})
        kb = dict(k, set=int(fate in ('given', 'mute') and own is None))
        b.append({'t': float(t), 'id': 2, 'me': {'p': p2}, 'koroks': {'map': 0, 'load': 0, 'ev': 0, 'found': [kb] if got and fate != 'saved' else [], 'here': [{'h': 'ab', 'a': int(bool(got) and fate != 'mute'), 'c': int(fate == 'mute' and bool(got))}] if (near and (come is None or t >= come + slow)) or fate == 'far' else [], 'left': []}})
        if fate == 'far' and t >= 12:
            b[-1]['koroks']['here'] = [{'h': 'ab', 'a': 1, 'c': 0}]
    return [a, b]


def selftest():
    ok = True
    late = made('none', 400.0, 30)
    late[1] = late[1][20:]
    cases = (('there, and given', made('given'), 0), ('there, not given', made('none'), 1), ('far, and nothing', made('none', 400.0), 0),
             ('far, and given', made('given', 400.0), 1), ('far, and reads found there', made('far', 400.0), 1), ('far, comes later, not found', made('none', 400.0, 30), 0),
             ('far, comes later, solved under them', made('under', 400.0, 30), 1), ('far, comes later, finds it themselves', made('none', 400.0, 30, 50), 0),
             ('joins later, not found', late, 0), ('there, found in their save already', made('saved'), 2), ('between the two distances', made('none', 200.0), 2),
             ('nobody found one', [[dict(l, koroks=dict(l['koroks'], found=[])) for l in g] for g in made('none')], 2))
    cases += (('there, set and no event', made('mute'), 1), ('far, comes later, solved under them once it has loaded', made('under', 400.0, 30, None, 25), 1))
    stir = made('none', 400.0, 25)
    for l in stir[1][50:]:
        for k in l['koroks']['here']:
            k['f'] = 1
    asleep = made('none', 150.0)
    for l in asleep[1]:
        for k in l['koroks']['here']:
            k['st'] = 6
    cases += (('there, but it is asleep in theirs', asleep, 2), )
    cases = tuple((w, g, e, False) for w, g, e in cases) + (('idle: far, comes later, found after a while', made('none', 400.0, 25, 55), 1, True), ('idle: far, comes later, its puzzle reads solved', stir, 1, True),)
    for what, g, want, idle in cases:
        bad, n, m = check(g, idle)
        got = 1 if bad else 0 if n + m else 2
        ok &= got == want
        print('ok  ' if got == want else 'FAIL', f'{what}: exit {got}, wanted {want}', bad[:2] if got != want else '')
    return 0 if ok else 1


def main():
    if sys.argv[1:] == ['--selftest']:
        return selftest()
    idle = '--idle' in sys.argv
    if idle:
        sys.argv.remove('--idle')
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    try:
        G = [load(d) for d in sys.argv[1:]]
    except OSError as e:
        print('not judged:', e)
        return 2
    if not all(G) or not all('koroks' in l for g in G for l in g[:1]):
        print('not judged: a game has no record, or one without its Koroks')
        return 2
    bad, n, m = check(G, idle)
    for b in bad:
        print('FAIL', b)
    print(f'{len(bad)} found; {n} finds with the other player there judged, {m} with them away or not here yet')
    if not n + m and not bad:
        print('not judged: no Korok was found while another game ran')
    return 1 if bad else 0 if n + m else 2


if __name__ == '__main__':
    sys.exit(main())
