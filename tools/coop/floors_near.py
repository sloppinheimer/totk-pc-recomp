"""The recorded floors near a place, for the strike test's puts (coop_notices.c strike_test,
TOTK_COOP_TEST_STRIKE_FLOORS): every place a game's own Link stood still on in some run's record (tour_precheck.py
floors, the same the pre-check trusts) within <radius> m of any of the points, "x y z" a line.

    .venv\\Scripts\\python tools\\coop\\floors_near.py <x,y,z>[;<x,y,z>...] <radius m> <out file>"""
import math, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent)); sys.path.insert(0, str(HERE))
import record   # noqa: E402
import tour_precheck as tp   # noqa: E402


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    pts = [tuple(float(v) for v in s.split(',')) for s in sys.argv[1].split(';') if s]
    r = float(sys.argv[2])
    main_dir = Path(record.main_checkout())
    fl = tp.floors(main_dir, main_dir / 'build' / 'tour_precheck_floors2.json')
    near = {(round(f[0], 1), round(f[1], 1), round(f[2], 1)) for f in fl if any(math.dist(f[:3], p) <= r for p in pts)}
    Path(sys.argv[3]).write_text(''.join('%.1f %.1f %.1f\n' % f for f in sorted(near)), encoding='ascii')
    print('%d recorded floors within %.0f m: %s' % (len(near), r, sys.argv[3]))


if __name__ == '__main__':
    main()
