"""The glide test's judge (tools/coop/glide_test.ps1, docs/coop/PLAN.md "The stand-in's glide stutter").

Reads game A's and game B's logs: A glides (tools/coop/glide_a.txt), B watches its stand-in. Prints what the pass
condition asks and PASS, FAIL or NOT JUDGED:
  - A opened its paraglider ("I made Parasail") and B showed its copy ("a copy of object N (Parasail) is here");
  - B's jerk lines for slot 0 (runtime/coop_players.c, coop_puppet_place: the second difference of the placed
    position over 60 placements) from 1.5 s to 11 s after that copy came: mean under 10 mm, max under 30 mm;
  - every placement in them at the owner's T (none on the world clock), with the frame clock on;
  - both games at 58 fps or more ("coop: perf" lines' mean frame time, the 10 s windows that begin after the opening).
With --expect-stutter (the frame clock off, TOTK_COOP_PUPPET_FRAME_CLOCK=0): passes when the glide shows the stutter
(mean 20 mm or more), so the test is seen to catch it.
Also prints the cause's check: the threads of the input poll, phase 0 and the presents, and how far the world clock
moved between two input polls ("coop: clock:" lines).

    python tools/coop/glide_check.py <A totk.log> <B totk.log> [--expect-stutter]
"""
import re
import sys


def lines(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read().splitlines()


def world_times(ls):
    """Each line with the latest world time known at it (from the lines that carry one)."""
    t = None
    out = []
    for line in ls:
        m = re.search(r'clock: \S+ t \S+ world ([\d.]+)', line) or re.search(r' at ([\d.]+) s\b', line)
        if m:
            t = float(m.group(1))
        out.append((t, line))
    return out


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    a, b = lines(argv[0]), lines(argv[1])
    expect_stutter = '--expect-stutter' in argv
    made = any('I made Parasail' in x for x in a)
    bt = world_times(b)
    t0 = next((t for t, x in bt if re.search(r'slot 0: a copy of object \d+ \(Parasail\) is here', x)), None)
    print(f"A opened its paraglider: {'yes' if made else 'no'}; B showed its copy: "
          f"{'at %.1f s' % t0 if t0 is not None else 'no'}")
    for name, ls in (('A', a), ('B', b)):
        for x in ls:
            if re.search(r'coop: clock: (the input poll|between two input polls)', x):
                print(name + ' ' + x.split('coop: ', 1)[1])
    if not made or t0 is None:
        print('NOT JUDGED: no glide shown')
        return 1
    jerk = []
    for t, x in bt:
        m = re.search(r'slot 0 jerk per frame: mean ([\d.]+) mm, max ([\d.]+) mm \(delay \d+ ms(?:; at its owner\'s T (\d+) '
                      r'between two reports, (\d+) past the newest, (\d+) before the oldest; (\d+) on the world clock\) at ([\d.]+) s)?', x)
        at = float(m.group(7)) if m and m.group(7) else t   # (a build before the ways were counted: the time of the lines before)
        if m and at is not None and t0 + 1.5 <= at <= t0 + 11:
            jerk.append([float(v) if v else 0.0 for v in m.groups()])
    if not jerk:
        print('NOT JUDGED: no jerk line in the glide window')
        return 1
    mean = sum(j[0] for j in jerk) / len(jerk)
    mx = max(j[1] for j in jerk)
    br = [int(sum(j[k] for j in jerk)) for k in (2, 3, 4, 5)]
    print(f"B's stand-in over the glide ({len(jerk)} lines, {t0 + 1.5:.1f} to {t0 + 11:.1f} s): jerk mean {mean:.1f} mm, "
          f"max {mx:.1f} mm; at T: {br[0]} between two reports, {br[1]} past the newest, {br[2]} before the oldest; "
          f"{br[3]} on the world clock")
    fps = []
    for name, ls in (('A', a), ('B', b)):
        for t, x in world_times(ls):
            m = re.search(r'coop: perf: (\d+) frames in 10 s: mean ([\d.]+) ms', x)
            if m and t is not None and t0 + 10 <= t <= t0 + 25:   # (a 10 s window that begins after the opening, so no put or load in it)
                fps.append((name, 1000.0 / float(m.group(2))))   # (the frames' own mean: a window that holds a load counts fewer frames)
    print('fps over the glide: ' + (', '.join(f'{n} {f:.1f}' for n, f in fps) or 'no perf line'))
    slow = [f for n, f in fps if f < 58]
    if not fps or slow:
        print('NOT JUDGED: under 58 fps' if slow else 'NOT JUDGED: no perf line over the glide')
        return 1
    if expect_stutter:
        ok = mean >= 20
        print(('PASS' if ok else 'FAIL') + ': the frame clock off ' + ('shows' if ok else 'does not show') + ' the stutter')
        return 0 if ok else 1
    ok = mean < 10 and mx < 30 and br[3] == 0
    print(('PASS' if ok else 'FAIL') + f': mean {mean:.1f} < 10 mm, max {mx:.1f} < 30 mm, {br[3]} on the world clock')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
