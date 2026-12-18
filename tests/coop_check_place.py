r"""Cases for tools/coop/check.py's place error (motion, off_path, report_motion): a copy a few milliseconds early or late
on a fast owner's path is not off it, one beside the path is, and a slow one keeps the plain 0.3 m. On made-up records
(no game data). The case behind them is the survey of 2026-12-18, Rito_Underground: its boss at 30 to 64 m/s, its copy
0.01 to 0.03 m off the path and 66 to 86 ms behind, failed at p95 0.36 and 0.40 m.
Run: .venv\Scripts\python.exe tests\coop_check_place.py"""
import contextlib
import io
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
import check  # noqa: E402

LAG = 0.08
N = 1200   # frames, 1/120 s apart as the record writes them


def row(t, p):
    return (t, p, [0, 0, 0, 1], '00000000', 0.0, None, None, None, None, None)


def circle(speed, radius):
    """a place at t on a circle flown at speed, off metres outside it"""
    def at(t, off=0.0):
        a = speed * t / radius
        return [(radius + off) * math.cos(a), 0.0, (radius + off) * math.sin(a)]
    return at


def run(path, late=lambda k: 0.0, off=0.0, jump=None):
    """(whether the place error failed, motion()'s result, the printed line) of a copy LAG + late(k) s behind, off m beside
    the path; jump: the owner's place from 5 s on is moved by this many metres, its copy's a tenth of a second later"""
    def moved(p, t, t0):
        return [p[0], p[1] + (jump if jump and t >= t0 else 0.0), p[2]]
    own = [row(k / 120, moved(path(k / 120), k / 120, 5.0)) for k in range(N)]
    cop = [row(k / 120, moved(path(k / 120 - LAG - late(k), off), k / 120, 5.0 + LAG + 0.1)) for k in range(24, N)]
    r = check.motion(own, cop, [])
    fail, out = [], io.StringIO()
    with contextlib.redirect_stdout(out):
        check.report_motion('p0', 0, r, {'p0': 'Enemy_Test'}, fail)
    return any('error p95 over' in f for f in fail), r, out.getvalue().splitlines()[0]


def jitter(s):
    return lambda k: s if k // 20 % 2 else -s


FAST, SLOW = circle(50.0, 60.0), circle(2.0, 5.0)
# (smooth, so the fitted lag is its middle, as a record's is: with two values alone every lag between them fits as well)
def sway(k):
    return 0.012 * math.sin(k / 7.0)


fast_f, fast_r, fast_line = run(FAST, sway)
slow_f, slow_r, _ = run(SLOW, jitter(0.35 / 2.0))     # (0.35 m along the path, ahead and behind in turn)
side_f, side_r, _ = run(FAST, off=0.5)
both_f, both_r, _ = run(FAST, sway, off=0.5)
late_f, late_r, _ = run(FAST, jitter(0.030))          # (two frames early and late in turn: more than one is allowed)
# (an owner that jumps 6 m between two frames: a point half way is on no path of it)
OWN_J = [row(k / 120, [0.0, 6.0 if k >= 60 else 0.0, 0.0]) for k in range(120)]
TS_J = [r[0] for r in OWN_J]

CASES = [
    ('fast, timing jitter alone: its plain p95 is over the limit', fast_r['err_p95'] > 0.3, True),
    ('fast, timing jitter alone: passes', fast_f, False),
    ('fast, timing jitter alone: off the path by next to nothing', fast_r['err_judged'] < 0.05, True),
    ('fast: allowed one frame of its speed', round(fast_r['err_allow'], 2), round(50 / 60, 2)),
    ('fast: the line keeps the plain error and its max first, then says what was allowed',
     f"p95 {fast_r['err_p95']:.2f} max {fast_r['err_max']:.2f} m, off its owner's path p95 {fast_r['err_judged']:.2f} m "
     '(one frame along it allowed, 0.83 m), stutter' in fast_line, True),
    ('slow, 0.35 m off along its path: fails', (slow_f, slow_r['err_judged'] > 0.3), (True, True)),
    ('fast, 0.5 m beside the path: fails', (side_f, round(side_r['err_judged'], 1)), (True, 0.5)),
    ('fast, 0.5 m beside the path with timing jitter: fails', (both_f, round(both_r['err_judged'], 1)), (True, 0.5)),
    ('fast, 30 ms early and late: fails', (late_f, late_r['err_judged'] > 0.3), (True, True)),
    ('a teleport is no path: just before it', check.off_path(OWN_J, TS_J, 58.5 / 120, [0.0, 3.0, 0.0]), (3.0, 0.0)),
    ('a teleport is no path: within it', check.off_path(OWN_J, TS_J, 59.5 / 120, [1.0, 3.0, 0.0])[1], 0.0),
    ('a fast owner with a jump its copy takes 0.1 s late: passes, its max kept',
     (lambda f, r, _: (f, r['err_max'] > 5.0))(*run(FAST, jump=6.0)), (False, True)),
]
bad = [(n, got, want) for n, got, want in CASES if got != want]
for n, got, want in bad:
    print(f'FAIL {n}: {got}, not {want}')
print(f'{len(CASES) - len(bad)} of {len(CASES)} cases')
sys.exit(1 if bad else 0)
