"""Follow mode's check (docs/coop/follow-mode.md): how close game B's Link and camera kept to game A's.

    python tools/coop/follow_check.py <game A's folder or logs folder> <game B's> [--level=0.5] [--yaw=5] [--from=10 --to=22]

Each game writes logs/follow.jsonl with TOTK_COOP_DEBUG=1 (runtime/coop_follow.c, record): ten times a second its own
Link's place and facing and its camera's yaw as the PlayerCamera actor has it, stamped with the PC's performance
counter, which two games on one PC share. Each of B's samples is paired with A's at the same moment (A's two samples
around it, interpolated), so what is compared is what both windows showed then, not what the follow logged about itself.

The walk is judged: game A's world seconds --from to --to (10 to 22: tools/coop/follow_a.txt walks from 10 s to 21 s),
seconds of A's script clock when the scripts ran in step (TOTK_COOP_TEST_SCRIPT_SYNC=1: its zero, from A's totk.log,
added; a run whose two games' script clocks started apart is void), or with --from=-1 from A's Link's first step after B began to follow to 1 s after its last (a step: more than 0.5 m/s
between samples). It passes when B's Link stayed within --level metres of A's (level) and the two cameras'
yaws within --yaw degrees, and B 1.5 m or less above or below A (not fallen through the ground), at every sample of
it. Exit 0 pass, 1 fail, 2 nothing to judge.
"""
import json
import math
import re
import sys
from pathlib import Path


def load(arg):
    p = Path(arg)
    for f in (p / 'logs' / 'follow.jsonl', p / 'follow.jsonl', p):
        if f.is_file():
            out = []
            for line in f.read_text(encoding='utf-8', errors='replace').splitlines():
                try:
                    out.append(json.loads(line))
                except ValueError:
                    pass
            return sorted(out, key=lambda s: s['t'])
    sys.exit(f'follow_check: no follow.jsonl in {arg}')


def script_clock(arg):
    """The script clock's moment and its zero in world seconds (runtime/coop_sess.c, TOTK_COOP_TEST_SCRIPT_SYNC=1),
    from the game's totk.log beside its follow.jsonl: (None, None) without the test."""
    p = Path(arg)
    start = zero = None
    for f in (p / 'logs' / 'totk.log', p / 'totk.log'):
        if f.is_file():
            for line in f.read_text(encoding='utf-8', errors='replace').splitlines():
                m = re.search(r'script clock: the timed lines start at the counter\'s ([0-9.]+) s', line)
                if m:
                    start = m.group(1)
                m = re.search(r'script clock: zero at world (-?[0-9.]+) s', line)
                if m:
                    zero = float(m.group(1))
            break
    return start, zero


def wrap(a):
    return (a + 180.0) % 360.0 - 180.0


def at(samples, t):
    """A's sample interpolated at t (None outside its span or across a gap of over 0.5 s)."""
    lo, hi = 0, len(samples) - 1
    if not samples or t < samples[0]['t'] or t > samples[-1]['t']:
        return None
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if samples[mid]['t'] <= t:
            lo = mid
        else:
            hi = mid
    a, b = samples[lo], samples[hi]
    if b['t'] - a['t'] > 500_000_000:
        return None
    f = (t - a['t']) / (b['t'] - a['t']) if b['t'] > a['t'] else 0.0
    cam = None
    if a['cam'] > -999 and b['cam'] > -999:
        cam = a['cam'] + wrap(b['cam'] - a['cam']) * f
    return {'pos': [a['pos'][k] + (b['pos'][k] - a['pos'][k]) * f for k in range(3)], 'cam': cam,
            'face': a['face'] + wrap(b['face'] - a['face']) * f, 'w': a['w'], 'veto': a.get('veto', 0)}


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    opts = {a.split('=')[0]: float(a.split('=')[1]) for a in sys.argv[1:] if a.startswith('--') and '=' in a}
    if len(args) != 2:
        sys.exit(__doc__)
    max_level, max_yaw = opts.get('--level', 0.5), opts.get('--yaw', 5.0)
    A, B = load(args[0]), load(args[1])
    if not A or not B:
        print('follow_check: a game wrote no samples')
        return 2
    roles = (A[0].get('role'), B[0].get('role'))
    if roles == ('off', 'off'):
        print('follow_check: the control, no follow in either game')
    elif roles != ('lead', 'follow'):
        print(f'follow_check: the roles are {roles}, not lead and follow: is TOTK_COOP_FOLLOW the name of game A?')
    off = roles == ('off', 'off')   # (the control: follow_test.ps1 -Off)
    on = B[0]['t'] if off else next((s['t'] for s in B if s.get('on')), None)
    if on is None:
        print('follow_check: game B never followed')
        return 2
    # A's steps after B began to follow
    steps = [b['t'] for a, b in zip(A, A[1:]) if b['t'] > on and b['t'] > a['t'] and
             math.hypot(b['pos'][0] - a['pos'][0], b['pos'][2] - a['pos'][2]) / ((b['t'] - a['t']) / 1e9) > 0.5]
    if not steps:
        print('follow_check: game A\'s Link never walked after B began to follow')
        return 2
    t0, t1 = steps[0], steps[-1] + 1_000_000_000
    w0, w1 = opts.get('--from', 10.0), opts.get('--to', 22.0)
    # (with the scripts in step, tools/coop/follow_test.ps1's walk: both games' script clocks must have started at
    # one moment, and --from and --to are seconds of A's script clock, its zero added)
    (sa, za), (sb, zb) = script_clock(args[0]), script_clock(args[1])
    if sa or sb:
        if sa != sb or za is None or zb is None:
            print(f'follow_check: the scripts did not start in step: A at the counter\'s {sa} s, B at {sb} s '
                  f'(their zeros at world {za} and {zb} s): void')
            return 2
        print(f'follow_check: both scripts started at the counter\'s {sa} s (A\'s world {za:.3f} s, B\'s {zb:.3f} s)')
        if w0 >= 0:
            w0, w1 = w0 + za, w1 + za
    if w0 >= 0:   # (A's world seconds to the performance counter, by A's own samples)
        inside = [a['t'] for a in A if w0 * 1e6 <= a['w'] <= w1 * 1e6]
        if not inside:
            print(f'follow_check: game A\'s world never ran from {w0} to {w1} s')
            return 2
        t0, t1 = max(inside[0], on), inside[-1]
    rows = []
    for s in B:
        if not (t0 <= s['t'] <= t1):
            continue
        a = at(A, s['t'])
        if a is None:
            continue
        level = math.hypot(s['pos'][0] - a['pos'][0], s['pos'][2] - a['pos'][2])
        up = s['pos'][1] - a['pos'][1]
        yaw = abs(wrap(s['cam'] - a['cam'])) if a['cam'] is not None and s['cam'] > -999 else None
        rows.append((s, a, level, up, yaw, abs(wrap(s['face'] - a['face']))))
    if len(rows) < 20:
        print(f'follow_check: {len(rows)} paired samples in the walk: too few to judge')
        return 2
    lv = sorted(r[2] for r in rows)
    yw = sorted(r[4] for r in rows if r[4] is not None)
    fc = sorted(r[5] for r in rows)
    first, last = rows[0][0], rows[-1][0]

    def stat(v):
        return f'median {v[len(v) // 2]:.2f}, 95% {v[int(len(v) * 0.95)]:.2f}, max {v[-1]:.2f}' if v else 'none'
    print(f'follow_check: the walk, {(t1 - t0) / 1e9:.1f} s (B world {first["w"] / 1e6:.1f} to {last["w"] / 1e6:.1f} s), '
          f'{len(rows)} paired samples')
    print(f'  B\'s Link from A\'s, level (m): {stat(lv)}; up/down at the worst: '
          f'{max(rows, key=lambda r: r[2])[3]:+.2f} m')
    print(f'  the cameras\' yaw apart (degrees): {stat(yw)} ({len(rows) - len(yw)} samples without a camera)')
    print(f'  the Links\' facing apart (degrees): {stat(fc)}')
    print(f'  game B in the walk: {last["puts"] - first["puts"]} corrections of its Link, {last["far"] - first["far"]} '
          f'long ones, {last["camfix"] - first["camfix"]} frames its camera was turned')
    if 'veto' in last:   # (coop_life.c: contacts of each game's own Link with a stand-in refused, follow mode)
        print(f'  contacts of the own Link with a stand-in refused in the walk: B {last["veto"] - first["veto"]}, '
              f'A {rows[-1][1].get("veto", 0) - rows[0][1].get("veto", 0)}')
    worst = max(rows, key=lambda r: r[2])
    print(f'  the largest gap at B world {worst[0]["w"] / 1e6:.2f} s: B {worst[0]["pos"]}, A {[round(x, 3) for x in worst[1]["pos"]]}')
    # How fast B's camera turned, from its own samples (0.1 s apart): all of it, and the follow's share (camturn)
    spin = [abs(wrap(b['cam'] - a['cam'])) / ((b['t'] - a['t']) / 1e9) for a, b in zip(B, B[1:])
            if t0 <= b['t'] <= t1 and b['t'] > a['t'] and a['cam'] > -999 and b['cam'] > -999]
    fol = [(b.get('camturn', 0) - a.get('camturn', 0)) / ((b['t'] - a['t']) / 1e9) for a, b in zip(B, B[1:])
           if t0 <= b['t'] <= t1 and b['t'] > a['t']]
    if spin:
        print(f'  B\'s camera turned at most {max(spin):.0f} degrees a second (0.1 s steps), the follow\'s turns at most '
              f'{max(fol) if fol else 0:.0f} degrees a second')
    worst_up = max(abs(r[3]) for r in rows)
    ok = lv[-1] <= max_level and yw and yw[-1] <= max_yaw and len(yw) >= len(rows) * 0.9 and worst_up <= 1.5
    print(f'follow_check: {"PASS" if ok else "FAIL"} (level within {max_level} m, up or down within 1.5 m (most {worst_up:.2f}) '
          f'and yaw within {max_yaw} degrees at every sample)')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
