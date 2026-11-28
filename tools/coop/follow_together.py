"""Follow mode, judged as the tester plays it: did game B's Link and camera stay with game A's through a fight?
usage: follow_together.py <dir holding both games' follow.jsonl>
A pass needs every rule; the limits were set before any record was judged:
- at least 3 hits on A's Link while B follows, or nothing is judged (exit 2);
- B's Link over 1 m off A's (level) for at most 3 % of the time, and never over 6 m;
- B's camera 45 degrees or more off A's, in whatever mode, for at most 1 % of the time and 0.5 s at a stretch;
- B's Link in no hit reaction, B following for at least 95 % of the time after it first did, and both cameras recorded
  for at least 95 % of what is judged; records with no sign of a hit (older games') never pass.
A's place is read between its two samples around each of B's. The first 5 s of following (the load's alignment) and the
5 s after B starts to follow again (a menu, a load) are not judged. Exit 0 pass, 1 fail, 2 nothing to judge."""
import bisect, json, math, os, sys


def rd(p):
    out = []
    with open(p, encoding='utf-8', errors='replace') as f:
        for line in f:
            try:
                out.append(json.loads(line))
            except ValueError:
                pass
    return out


def main(d):
    # (the pair by the records' own role, whatever the files are named)
    found = {}
    for root, _, files in os.walk(d):
        for f in files:
            if 'follow' in f and f.endswith('.jsonl'):
                r = rd(os.path.join(root, f))
                role = next((s['role'] for s in r if s.get('role') in ('lead', 'follow')), None)
                if role:
                    found.setdefault(role, r)
    if set(found) != {'lead', 'follow'}:
        print(f'follow_together: no leader and follower records under {d}')
        return 2
    A, B = found['lead'], found['follow']
    ta = [s['t'] for s in A]
    rows, since = [], None   # (t, gap, camera error or None)
    for s in B:
        if not s.get('on'):
            since = None
            continue
        since = since or s['t']
        if s['t'] - since < 5e9:
            continue
        j = bisect.bisect_left(ta, s['t'])
        if not 0 < j < len(A) or A[j]['t'] - A[j - 1]['t'] > 4e8:
            continue
        p, q = A[j - 1], A[j]
        k = (s['t'] - p['t']) / (q['t'] - p['t'])
        x, z = (p['pos'][i] + (q['pos'][i] - p['pos'][i]) * k for i in (0, 2))
        near = p if k < 0.5 else q
        cam = abs((near['cam'] - s['cam'] + 180) % 360 - 180) if near['cam'] > -999 and s['cam'] > -999 else None
        rows.append((s['t'], math.hypot(x - s['pos'][0], z - s['pos'][2]), cam))
    if not rows:
        print('follow_together: B never followed for over 5 s: nothing to judge')
        return 2
    spans = [(r[0] - 1.5e8, r[0] + 1.5e8) for r in rows]
    starts = [x[0] for x in spans]

    def judged(t):
        i = bisect.bisect_right(starts, t) - 1
        return i >= 0 and t <= spans[i][1]

    def hits(g):
        n, was = 0, 0
        for s in g:
            r = 1 if s.get('react', 0) & 9 else 0
            n += r and not was and judged(s['t'])
            was = r
        return n

    signs = any('react' in s for s in A + B)
    ha, hb = (hits(A), hits(B)) if signs else (None, None)
    n = len(rows)
    first = next(i for i, s in enumerate(B) if s.get('on'))
    held = 100 * sum(bool(s.get('on')) for s in B[first:]) / len(B[first:])
    off1, off6 = (sum(r[1] > m for r in rows) / n * 100 for m in (1, 6))
    far, cams = max(r[1] for r in rows), [r for r in rows if r[2] is not None]
    cam45, longest, st = 0, 0.0, None
    for t, _, c in cams:
        if c >= 45:
            cam45 += 1
            st = st if st is not None and t - last < 3e8 else t
            last = t
            longest = max(longest, (t - st) / 1e9)
        else:
            st = None
    camp = 100 * cam45 / max(1, len(cams))
    print(f'follow_together: {n / 10:.0f} s judged; hits on A {ha}, on B {hb} (None: these records have no sign of it)')
    print(f'  Link over 1 m off {off1:.1f} % (at most 3), over 6 m {off6:.1f} %, the most {far:.1f} m (at most 6)')
    print(f'  camera 45+ degrees off {camp:.1f} % (at most 1), {longest:.2f} s at a stretch (at most 0.5)')
    print(f'  B followed {held:.1f} % of the time after it first did (at least 95); cameras recorded in {100 * len(cams) / n:.1f} % (at least 95)')
    if signs and ha < 3:
        print('follow_together: NOTHING TO JUDGE: fewer than 3 hits on A')
        return 2
    bad = off1 > 3 or far > 6 or camp > 1 or longest > 0.5 or not signs or hb > 0 or held < 95 or len(cams) < 0.95 * n
    print('follow_together: ' + ('FAIL' if bad else 'PASS'))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1]))
