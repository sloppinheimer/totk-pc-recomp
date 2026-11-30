"""Riding, judged from the two games' records (check.py runs it too): one mount, one rider, one owner, and smooth.

    python tools/coop/ride_check.py <game 1's record folder> <game 2's>

A folder holds a game's check.jsonl and totk.log. Reads nothing but the frame lines that name a rider and the log's
owner and brain lines, so it takes seconds on an hour's play. The judged things, per mount:

1. Owner changes: over CHANGES_S of one actor in any one second.
2. Two riders: both games' own Link on one mount ("rd", "me") for over TWO_S in one stretch.
3. The ridden state: this game runs it, its own Link sits on it, and the brain is in a fighting verb for over VERB_S.
   Only a Lynel's: its ridden state is a brain verb, 26 (facts/horses-animals.md); a horse's is its scheduler's.
4. Backward steps: a moving mount's frame steps against its own way, over BACK_SHARE of its ridden frames in any BACK_S
   seconds and over twice the other game's there (a turn on the spot is in both).
5. Snaps: the rider's stand-in leaves its place on the mount by over SNAP_M for SNAP_FRAMES frames at most and comes
   back to it, over SNAP_SHARE of its frames.

The stand-in's place against its owner's Link is check.py's own (mount_riders_judged).
"""
import bisect
import json
import math
import re
import sys
from collections import defaultdict
from pathlib import Path

CHANGES_S = 5
TWO_S = 1.0
VERB_S = 5.0
FIGHT = (6, 10, 12, 22)
BACK_SHARE, BACK_MIN, BACK_SPEED, BACK_S = 0.02, 5, 1.0, 10   # (a step over BACK_SPEED m/s the other way counts; under BACK_MIN in all, none)
SNAP_M, SNAP_FRAMES, SNAP_SHARE, SNAP_MIN = 0.08, 3, 0.01, 5

OWN = re.compile(r"en: own: (\S+) ([0-9a-f]{16})/\d+ epoch (\d+) (?:taken over by this game|another game's|claimed by this game).* at (\d+)\s*$")
POS = re.compile(r'en: pos: (\d{6,}) ')
VERB = re.compile(r'en: clip: ([0-9a-f]{16}) \S+ \(run here\): .*brain verb (\d+),')


def short(mid):
    return mid[1:] if mid[:1] in 'pr' else mid


def frames_of(d):
    out = []
    with open(Path(d) / 'check.jsonl', encoding='utf8', errors='replace') as f:
        for ln in f:
            if ln.startswith('{"k":"f"') and '"rd":' in ln:
                try:
                    out.append(json.loads(ln))
                except ValueError:
                    pass   # (the file's last line may be cut)
    return out


def log_of(lines):
    """A log's owner changes [(t, name, id, epoch)] and its brain lines {id: [(t, verb)]}, t the last place line's clock."""
    own, verbs, t = [], defaultdict(list), None
    for ln in lines:
        m = POS.search(ln)
        if m:
            t = int(m.group(1)) / 1e9
            continue
        m = OWN.search(ln)
        if m:
            own.append((int(m.group(4)) / 1e9, m.group(1), m.group(2), int(m.group(3))))
            continue
        if t is not None and 'brain verb' in ln:
            m = VERB.search(ln)
            if m:
                verbs[m.group(1)].append((t, int(m.group(2))))
    return own, verbs


def riders(F):
    """Per mount: who ('me' or 'L<id>') -> [(t, place in the mount's frame, the mount's place or None)]."""
    out = defaultdict(lambda: defaultdict(list))
    for r in F:
        for x in r.get('rd', []):
            if len(x) < 5:
                continue
            a = next((a for a in r.get('a', []) if a[0] == x[1]), None)
            out[x[1]][x[0]].append((r['t'], x[2:5], a[1:4] if a else None))
    return out


def stretches(ts, gap=0.5):
    out = []
    for t in sorted(ts):
        if out and t - out[-1][1] <= gap:
            out[-1][1] = t
        else:
            out.append([t, t])
    return out


def judge(log_lines, FA, FB, fail, names=None):
    names = names or {}
    logs = [log_of(x) for x in log_lines]
    R = (riders(FA), riders(FB))
    mids = sorted(set(R[0]) | set(R[1]))
    nm = lambda i: names.get(i) or next((n for lg in logs for _, n, j, _ in lg[0] if j == short(i) and n != '?'), i)
    print('Riding (one mount, one rider, one owner; the copy and the rider on it smooth):')

    def bad(text):
        print(f'  FAIL: {text}')
        fail.append(text)

    worst = {}
    for g, (own, _) in enumerate(logs):
        per = defaultdict(set)
        for t, n, i, ep in own:
            per[(i, int(t))].add(ep)
        for (i, sec), eps in per.items():
            if len(eps) > worst.get(i, (0,))[0]:
                worst[i] = (len(eps), sec, 'AB'[g])
    for i, (n, sec, g) in sorted(worst.items(), key=lambda x: -x[1][0]):
        if n > CHANGES_S:
            bad(f'{nm(i)} {i}: {n} changes of owner in one second (at {sec}, game {g}); over {CHANGES_S} fail')

    for mid in mids:
        tA, tB = ([x[0] for x in R[g][mid].get('me', [])] for g in (0, 1))
        both = [t for t in tA if tB and abs(tB[min(max(bisect.bisect_left(tB, t), 0), len(tB) - 1)] - t) < 0.05]
        two = [s for s in stretches(both, 0.2) if s[1] - s[0] > TWO_S]
        if two:
            bad(f'{nm(mid)} {mid}: both games\' Links sat on it at once for {max(b - a for a, b in two):.1f} s (from {two[0][0]:.1f}); over {TWO_S} s fails')

        for g in (0, 1):
            mine = [x[0] for x in R[g][mid].get('me', [])]
            if 'Lynel' not in nm(mid) or not mine:
                continue
            runs, cur = [], None
            for t, v in logs[g][1].get(short(mid), []):
                k = bisect.bisect_left(mine, t)
                sat = any(abs(mine[j] - t) < 0.1 for j in (k - 1, k) if 0 <= j < len(mine))
                if sat and v in FIGHT and cur and t - cur[1] < 2.5:
                    cur[1] = t
                elif sat and v in FIGHT:
                    cur = [t, t]
                    runs.append(cur)
                else:
                    cur = None
            long = max(runs, key=lambda r: r[1] - r[0], default=None)
            if long and long[1] - long[0] > VERB_S:
                bad(f"{nm(mid)} {mid}: game {'AB'[g]}'s Link sat on it, run there, its brain in a fighting verb for {long[1] - long[0]:.0f} s (from {long[0]:.1f}); over {VERB_S:.0f} s fails")

        # (steps are taken against the way the mount goes: its place 0.25 s before and after)
        back = ({}, {})   # game -> window -> [frames, backward steps, the worst]
        for g in (0, 1):
            S = {t: p for xs in R[g][mid].values() for t, _, p in xs if p}
            ts = sorted(S)
            for k in range(1, len(ts)):
                dt = ts[k] - ts[k - 1]
                if not 0.004 < dt < 0.05:
                    continue
                a, b = bisect.bisect_left(ts, ts[k] - 0.25), min(bisect.bisect_left(ts, ts[k] + 0.25), len(ts) - 1)
                if ts[b] - ts[a] > 0.6:
                    continue
                way = [S[ts[b]][j] - S[ts[a]][j] for j in range(3)]
                ln = math.hypot(*way)
                w = back[g].setdefault(int(ts[k] // BACK_S), [0, 0, 0.0])
                w[0] += 1
                if ln < 0.1:
                    continue
                step = sum((S[ts[k]][j] - S[ts[k - 1]][j]) * way[j] for j in range(3)) / ln / dt
                if step < -BACK_SPEED:
                    w[1], w[2] = w[1] + 1, min(w[2], step)
        for g in (0, 1):
            if back[g]:
                print(f"  {nm(mid)} {mid} in {'AB'[g]}: {sum(w[0] for w in back[g].values())} ridden frames, {sum(w[1] for w in back[g].values())} steps backward")
            over = [(w[1], sec, w) for sec, w in back[g].items() if w[1] >= BACK_MIN and w[1] > BACK_SHARE * w[0] and w[1] > 2 * back[1 - g].get(sec, [0, 0, 0])[1]]
            if over:
                _, sec, w = max(over)
                bad(f"{nm(mid)} {mid} in {'AB'[g]}: {w[1]} of {w[0]} ridden frames from {sec * BACK_S} to {sec * BACK_S + BACK_S} stepped backward (worst {w[2]:.1f} m/s), {back[1 - g].get(sec, [0, 0, 0])[1]} in the other game")

        for g in (0, 1):
            for who, xs in R[g][mid].items():
                if who == 'me' or len(xs) < 60:
                    continue
                n, k = 0, 1
                big = 0.0
                while k < len(xs) - 1:
                    was = xs[k - 1][1]
                    out = math.dist(xs[k][1], was)
                    m = k
                    while m < len(xs) and m - k < SNAP_FRAMES and math.dist(xs[m][1], was) > SNAP_M:
                        m += 1
                    if out > SNAP_M and m < len(xs) and math.dist(xs[m][1], was) <= SNAP_M:
                        n, big, k = n + m - k, max(big, out), m
                    k += 1
                print(f"  {who} on {mid} in {'AB'[g]}: {len(xs)} frames, {n} of them snapped off its place and back (the largest {big:.2f} m)")
                if n >= SNAP_MIN and n > SNAP_SHARE * len(xs):
                    bad(f"{who}'s stand-in on {mid} in {'AB'[g]}: {n} of {len(xs)} frames snapped off its place on the mount and back; over {SNAP_SHARE:.0%} fails")
    if not mids:
        print('  no rider in either record')


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    fail = []
    logs = [open(Path(d) / 'totk.log', encoding='utf8', errors='replace') for d in sys.argv[1:]]
    judge(logs, frames_of(sys.argv[1]), frames_of(sys.argv[2]), fail)
    print(f"{len(fail)} findings: {'FAIL' if fail else 'PASS'}")
    return 1 if fail else 0


if __name__ == '__main__':
    sys.exit(main())
