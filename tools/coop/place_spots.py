"""New Link spots for survey places the move tour's pre-check refuses (tools/coop/tour_precheck.py, its "clear" and
"floor" rules): for each family, two recorded floors (a place a game's own Link stood still on in some run) that the
pre-check takes, CLEAR m or more from every one of the place's own enemies (their map placements and their first places
in the records, as the pre-check reads them) and within NEAR_M of the nearest of them, at its height within LEVEL_M,
SPREAD_M apart, nearest the old
spots. Each spot is the floor 0.3 m up. The pre-check refused 57 of the 85 places by "clear" on 2026-11-26: their spots
were set 4 to 10 m from the enemy, before the 12 m rule.

    .venv\\Scripts\\python tools\\coop\\place_spots.py <romfs dir> <survey_places.ps1> <family,...> > puts.txt

Prints "family|A x,y,z|B x,y,z" for each family given new spots (tour_precheck.py takes the file as @puts.txt), and
"# family: none (<why>)" for one with no pair."""
import math, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent)); sys.path.insert(0, str(HERE))
import record   # noqa: E402
import tour_precheck as tp   # noqa: E402
from coop_mode_keys import RomFS   # noqa: E402

NEAR_M = 25.0        # (the nearer spot within this of its nearest enemy: the tour's leash brings the Links in from there)
SPREAD_M = (3.0, 8.0)   # (the two spots this far apart, as the places' own were)
UP_M = 0.3
LEVEL_M = 2.5   # (each spot within this of its nearest enemy's height: strike_test passes over an enemy more than 2.5 m above the
# Link, coop_notices.c; the first pass set 11 places' spots 3 to 11 m under or over their enemy, the lead's review)


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    rom = RomFS(Path(sys.argv[1]))
    pl = tp.places(Path(sys.argv[2]))
    fams = [f for f in sys.argv[3].split(',') if f]
    main_dir = Path(record.main_checkout())
    banc = tp.banc_enemies(rom, main_dir / 'build' / 'tour_precheck_banc.tsv')
    need = {}
    for f in fams:
        x = pl.get(f)
        if not x or not x['a'] or not x['b']:
            print('# %s: none (no place or no spots)' % f)
            continue
        need[f] = (tp.own(x), [tuple(float(v) for v in s.split(',')) for s in (x['a'], x['b'])])
    seen = tp.seen_in_records(main_dir, need)
    fl = tp.floors(main_dir, main_dir / 'build' / 'tour_precheck_floors2.json')
    for f, (is_own, spots) in need.items():
        # (its enemies as the pre-check counts them: those placed within its reach of a spot, and their records' places)
        ens = [p for n, p, h, _ in banc if is_own(n) and min(math.dist(p, s) for s in spots) <= tp.REACH + 40]
        ens += [v[1] for v in seen.get(f, {}).values()]
        if not ens:
            print('# %s: none (no enemy of its own placed or seen near it)' % f)
            continue
        cand = []
        for q in fl:
            put = (q[0], q[1] + UP_M, q[2])
            if min(math.dist(put, s) for s in spots) > tp.REACH:
                continue
            de = min(math.dist(put, e) for e in ens)
            ne = min(ens, key=lambda e: math.dist(put, e))
            if abs(ne[1] - put[1]) > LEVEL_M:
                continue
            if de < tp.CLEAR + 1.0 or de > NEAR_M or tp.floor_at(fl, put) is None or not tp.floor_ok(put, tp.floor_at(fl, put)):
                continue
            if tp.drop_near(fl, put):   # (no cliff within the pre-check's drop rule: a pushed Link falls, build/night-moves/Horablin)
                continue
            cand.append(put)
        best = None
        for i, a in enumerate(cand):
            da = math.dist(a, spots[0])
            if best and da >= best[0]:
                continue
            for b in cand[i + 1:]:
                sp = math.dist(a, b)
                if not SPREAD_M[0] <= sp <= SPREAD_M[1]:
                    continue
                for pa, pb in ((a, b), (b, a)):
                    c = math.dist(pa, spots[0]) + math.dist(pb, spots[1])
                    if not best or c < best[0]:
                        best = (c, pa, pb)
        if not best:
            print('# %s: none (%d floors %d to %d m from its enemies within %d m of its spots, no two %d to %d m apart)' % (
                f, len(cand), tp.CLEAR + 1, NEAR_M, tp.REACH, *SPREAD_M))
            continue
        fmt = lambda p: '%.1f,%.1f,%.1f' % p
        print('%s|%s|%s' % (f, fmt(best[1]), fmt(best[2])))


if __name__ == '__main__':
    main()
