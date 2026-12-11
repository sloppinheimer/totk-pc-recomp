"""The behaviour tour's height cells: a spawn spot E for the enemy and stands S_A, S_B for the two Links with the stands'
height over E near h (research enemy R76 point 1: the Lizalfos' picks need |h| over 5 or under 5, the Horriblin's spin
within 1). Every point is a floor a Link stood still on in some run record (tools/coop/tour_precheck.py floors), and
held: 3 or more such floors within 1.5 m of it at its height, so a Link put there lands on ground and a short push does
not drop it. E has no placed enemy within tour_precheck.py ARENA_CLEAR (100 m) and no boss within 300 m (the arenas' rules, tour_precheck.py ARENAS);
S_B is a second held floor 0.8 to 2.5 m from S_A at its height. Prints the best few by support, with the record each
point came from.
    python tools/coop/height_stands.py 8 [-8 ...]    (uses the main checkout's build/tour_precheck_floors2.json and
                                                      build/tour_precheck_banc.tsv, which the pre-check writes)"""
import json
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import record   # noqa: E402
import tour_precheck as tp   # noqa: E402  (its arenas' rules and its cache names)

HOLD_N, HOLD_XZ, HOLD_DY = 3, 1.5, 0.5
ACROSS = (5.0, 9.0)


def load():
    main = record.main_dir()
    d = json.loads((main / 'build' / 'tour_precheck_floors2.json').read_text(encoding='utf-8'))
    pts = []
    for rec, (_, rows) in d.items():
        for r in rows:
            if r[3] >= 2:
                pts.append((r[0], r[1], r[2], rec, r[4] if len(r) > 4 else 0))
    banc = []
    for l in (main / 'build' / 'tour_precheck_banc.tsv').read_text(encoding='utf-8').splitlines()[1:]:
        n, x, y, z, _, _ = l.split('\t')
        banc.append((n, (float(x), float(y), float(z))))
    return pts, banc


def grid(pts, cell=10.0):
    g = {}
    for p in pts:
        g.setdefault((int(p[0] // cell), int(p[2] // cell)), []).append(p)
    return g


def near(g, p, r, cell=10.0):
    cx, cz, k = int(p[0] // cell), int(p[2] // cell), int(r // cell) + 1
    for dx in range(-k, k + 1):
        for dz in range(-k, k + 1):
            for q in g.get((cx + dx, cz + dz), []):
                if math.hypot(q[0] - p[0], q[2] - p[2]) <= r:
                    yield q



def main():
    global ACROSS
    args = sys.argv[1:]
    if '--across' in args:   # (--across 3:5: the stands that near across; a +7 stand 7.7 m across was 10.4 m off the
        # Lizalfos, past its 10 m inverse-tongue window, and build/beh-h1-one-hand-high picked nothing, R76 point 1)
        i = args.index('--across')
        ACROSS = tuple(float(x) for x in args[i + 1].split(':'))
        del args[i:i + 2]
    hs = [float(a) for a in args] or [8.0, -8.0]
    pts, banc = load()
    cells = {}   # (one point per 0.5 m cell: the records repeat the same stands thousands of times)
    for p in pts:
        cells.setdefault((round(p[0] * 2), round(p[1] * 2), round(p[2] * 2)), p)
    pts = list(cells.values())
    g = grid(pts)
    hn = {id(p): sum(1 for q in near(g, p, HOLD_XZ) if abs(q[1] - p[1]) <= HOLD_DY) for p in pts}

    def held(p):
        return hn[id(p)]
    bg = grid([(p[0], p[1], p[2], n) for n, p in banc], 50.0)
    for h in hs:
        best = {}
        for e in pts:
            if held(e) < HOLD_N or e[1] < -150 and h == 0:
                continue
            if any(math.dist((q[0], q[1], q[2]), e[:3]) < tp.ARENA_CLEAR for q in near(bg, e, tp.ARENA_CLEAR, 50.0)):
                continue
            if any(tp.BOSS.match(q[3]) for q in near(bg, e, tp.BOSS_REACH, 50.0)):
                continue
            for s in near(g, e, ACROSS[1]):
                hd = math.hypot(s[0] - e[0], s[2] - e[2])
                if hd < ACROSS[0] or abs((s[1] - e[1]) - h) > 1.0 or held(s) < HOLD_N:
                    continue
                sb = [q for q in near(g, s, 2.5) if 0.8 <= math.hypot(q[0] - s[0], q[2] - s[2]) and abs(q[1] - s[1]) <= HOLD_DY and held(q) >= HOLD_N]
                if not sb:
                    continue
                key = (int(e[0] // 30), int(e[2] // 30))
                score = held(e) + held(s)
                if key not in best or score > best[key][0]:
                    best[key] = (score, e, s, sb[0], hd)
        out = sorted(best.values(), key=lambda b: -b[0])
        print(f'h {h:+.0f}: {len(out)} places')
        for score, e, s, sb, hd in out[:6]:
            print('  E %.1f,%.1f,%.1f  S_A %.1f,%.1f,%.1f  S_B %.1f,%.1f,%.1f  (%.1f m across, h %+.1f, support %d; %s line %s)'
                  % (*e[:3], *s[:3], *sb[:3], hd, s[1] - e[1], score, Path(e[3]).parent.parent.name + '/' + Path(e[3]).parent.name, e[4]))


if __name__ == '__main__':
    main()
