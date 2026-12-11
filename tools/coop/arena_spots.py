"""Candidate spawn-tour arenas (tools/coop/tour_precheck.py ARENAS) on recorded floors with no enemy placed near.

The surface arena (-42.1 131.4 546.3) lies 56 to 100 m from a Bokoblin camp: in the Lynel one-hand pair the Lynel
walked 53 m from its spawn toward the Links' puts and five camp Bokoblins came within 2 to 12 m of it, so every window
of four attack rows read "place disturbed" (build/beh-lynel-one-hand2, and the swap-nearer pair the same). This lists,
per realm, spawns S on a recorded floor (a place a game's own Link stood still on) where
  - no Enemy_ actor is placed in the map's Banc files within tour_precheck.ARENA_CLEAR m of S;
  - every recorded floor within 30 m of S lies within 3 m of its height (a pushed Link has no drop);
  - two stands A and B lie on recorded floors 13 to 16 m from S, 2.5 to 8 m apart;
  - no boss-class actor is placed within tour_precheck.BOSS_REACH m;
ranked by the recorded floors within 80 m (the strike puts land on them, coop_notices.c strike_test).

    .venv\\Scripts\\python tools\\coop\\arena_spots.py <romfs dir> [surface|depths|sky ...]

Prints one line per candidate, best first: realm, S, A, B, floors within 80 m, the nearest placed enemy."""
import math, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent)); sys.path.insert(0, str(HERE))
import record   # noqa: E402
import tour_precheck as tp   # noqa: E402
from coop_mode_keys import RomFS   # noqa: E402

UP_M = 0.3
REALMS = {'surface': lambda y: -150 <= y < 400, 'depths': lambda y: y < -150, 'sky': lambda y: y >= 400}
CELL = 25.0
FAR_M = 150.0


def candidates(rom, want):
    """[(realm, floors within 80 m, S, (A, B), (nearest placed enemy's distance, name))]"""
    main_dir = Path(record.main_checkout())
    banc = tp.banc_enemies(rom, main_dir / 'build' / 'tour_precheck_banc.tsv')
    fl = tp.floors(main_dir, main_dir / 'build' / 'tour_precheck_floors2.json')
    # (a grid of the floors and the placed enemies, so each candidate looks at its own cells only)
    grid, egrid = {}, {}
    key = lambda p: (int(p[0] // CELL), int(p[2] // CELL))
    for q in fl:
        grid.setdefault(key(q), []).append(q)
    for n, p, h, f in banc:
        egrid.setdefault(key(p), []).append((n, p))
    def around(g, p, r):
        k, c = key(p), int(r // CELL) + 1
        for i in range(k[0] - c, k[0] + c + 1):
            for j in range(k[1] - c, k[1] + c + 1):
                yield from g.get((i, j), ())
    out = []
    seen_s = set()
    for q in fl:
        rn = next(r for r, t in REALMS.items() if t(q[1]))
        if rn not in want:
            continue
        s = (q[0], q[1] + UP_M, q[2])
        c = (round(s[0] / 4), round(s[2] / 4))   # (one candidate per 4 m cell)
        if c in seen_s:
            continue
        seen_s.add(c)
        near_en = min(((math.dist(p, s), n) for n, p in around(egrid, s, tp.ARENA_CLEAR)), default=None)
        if near_en and near_en[0] <= tp.ARENA_CLEAR:
            continue
        f30 = [f for f in around(grid, s, 30) if math.dist(f[:3], s) <= 30]
        if any(abs(f[1] - q[1]) > 3 for f in f30):
            continue
        st = [(f[0], f[1] + UP_M, f[2]) for f in f30 if 13 <= math.dist((f[0], f[1] + UP_M, f[2]), s) <= 16]
        pair = next(((a, b) for i, a in enumerate(st) for b in st[i + 1:] if 2.5 <= math.dist(a, b) <= 8), None)
        if not pair:
            continue
        if any(tp.BOSS.match(n) and math.dist(p, s) <= tp.BOSS_REACH for n, p, h, f in banc):
            continue
        n80 = sum(1 for f in around(grid, s, 80) if math.dist(f[:3], s) <= 80)
        far = min(((math.dist(p, s), n) for n, p, h, f in banc), default=(0, '-'))
        out.append((rn, n80, s, pair, far))
    return out


def far_stands(s, lo, hi):
    """Two stands lo to hi m across from s on recorded floors within 3 m of its height, 2.5 to 8 m apart, the pair
    nearest lo: a setup's "far:<lo>:<hi>" (survey.ps1), so the enemy first sees its Links that far off. None if none."""
    fl = tp.floors(Path(record.main_checkout()), Path(record.main_checkout()) / 'build' / 'tour_precheck_floors2.json')
    st, seen = [], set()
    for f in fl:
        d = math.hypot(f[0] - s[0], f[2] - s[2])
        c = (round(f[0]), round(f[2]))
        if lo <= d <= hi and abs(f[1] - s[1]) <= 3 and c not in seen:
            seen.add(c)
            st.append((d, (f[0], f[1] + UP_M, f[2])))
    st.sort()
    for i, (da, a) in enumerate(st):
        for db, b in st[i + 1:]:
            if 2.5 <= math.dist(a, b) <= 8:
                return a, b
    return None


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    if sys.argv[1] == '--far':   # (--far x,y,z <lo> <hi>: prints "A B" as x,y,z each, or exits 1)
        s = tuple(float(v) for v in sys.argv[2].split(','))
        ab = far_stands(s, float(sys.argv[3]), float(sys.argv[4]))
        if not ab:
            sys.exit('no two recorded floors %s to %s m across from %s within 3 m of its height' % (sys.argv[3], sys.argv[4], sys.argv[2]))
        print(' '.join('%.1f,%.1f,%.1f' % p for p in ab))
        return
    rom = RomFS(Path(sys.argv[1]))
    want = sys.argv[2:] or list(REALMS)
    out = candidates(rom, want)
    fmt = lambda p: '%.1f,%.1f,%.1f' % p
    for rn in want:
        # (those with no enemy placed within FAR_M first: the best surface ones by floors had a placed Lynel 122 m off)
        rows = sorted((o for o in out if o[0] == rn), key=lambda o: (o[4][0] < FAR_M, -o[1]))
        print('# %s: %d candidates' % (rn, len(rows)))
        for o in rows[:8]:
            print('%s S %s A %s B %s; %d floors within 80 m; nearest placed enemy %s %.0f m' % (
                rn, fmt(o[2]), fmt(o[3][0]), fmt(o[3][1]), o[1], o[4][1], o[4][0]))


if __name__ == '__main__':
    main()
