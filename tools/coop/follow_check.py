"""Follow mode's check (docs/coop/follow-mode.md): how close game B's Link and camera kept to game A's.

    python tools/coop/follow_check.py <game A's folder or logs folder> <game B's> [--level=0.5] [--yaw=5] [--from=10 --to=22]
    python tools/coop/follow_check.py <A> <B> --hit   (the hit test, follow_hit.txt: see hit_check)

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


def life_losses(arg, samples):
    """The moments (counter ns) this game's Link lost life, from its totk.log's "coop: <world> s: my life a -> b" lines
    (coop_players.c, TOTK_COOP_DEBUG=1), its world seconds turned to the counter by its own samples."""
    p = Path(arg)
    out = []
    for f in (p / 'logs' / 'totk.log', p / 'totk.log'):
        if f.is_file():
            ws = [s['w'] for s in samples]
            for line in f.read_text(encoding='utf-8', errors='replace').splitlines():
                m = re.search(r'coop: ([0-9.]+) s: my life (-?\d+) -> (-?\d+)', line)
                if m and int(m.group(3)) < int(m.group(2)) and int(m.group(2)) >= 0:
                    w = float(m.group(1)) * 1e6
                    k = next((i for i, x in enumerate(ws) if x >= w), None)
                    if k is not None:
                        out.append(samples[k]['t'])
            break
    return out


def hit_check(A, B, args):
    """--hit (tools/coop/follow_test.ps1 -Hit, follow_hit.txt): the camp fights both Links. Judged, one rule for any
    game's records:
    - while either Link is in a hit reaction, game B's Link is put nowhere (no small put copying a Link the hit throws
      about, no long put), counted from B's first sample inside the reaction to its last;
    - (reported) within 2.5 s after it B stands within 0.5 m of A again;
    - no whip: B's camera 45 degrees or more off A's on two samples in a row (0.1 s apart) while the follow turned it
      between them by its capped turn (camturn rose by 0.5 to 30 degrees; a snap turns 45 or more): a large error swept back at the follow's rate cap, as in the tester's camp fight
      (build/sessions/20261128-025952, B world 28.0 to 28.7 and 37.05 to 37.36 s). Samples that far off with camturn
      flat (B's camera in a mode the follow does not turn: its own lock-on, aiming) are counted apart, not judged.
    - no hold: B's camera 45 degrees or more off for over 0.6 s while B followed and its camera was the free one (the
      record's free count of the free camera's hook calls rose; see the rule below for older records), no snap the wrong way
      (B's camera turned against the 45 to 150 degree turn that would have put it on A's), and no snap the follow judged
      not to stay (snapbad) with B still 45 degrees or more off 0.6 s later; with the hook flat (B's camera in a mode of
      its own) reported, not judged;
    - no small put in the 0.3 s after a reaction (records with the reaction signs);
    - (reported) throws the signs missed: either Link moving over 9 m/s level between two samples outside every reaction;
      the reaction bit in the guard hold (ZL at script 2 to 5 s, before the camp notices).
    The reactions are the records' react (the signs of runtime/coop_follow.c link_reacts, a mask) where they have it.
    An older game's records have none; there each life lost opens a 0.5 s window (a reaction lasts longer). Exit 0
    pass, 1 fail, 2 no hit."""
    losses = sorted(life_losses(args[0], A) + life_losses(args[1], B))
    win = []
    have_bit = any('react' in s for s in A + B)
    if have_bit:
        for g in (A, B):
            start = None
            for s in g:
                r = s.get('react', 0) if isinstance(s.get('react'), int) else 0
                if r & 9 and start is None:   # (1 the reaction bit, 8 a life of 4 or more: what the follow waits on; 16, any
                                              # life lost, only renews the bit's cap)
                    start = s['t']
                elif not r & 9 and start is not None:
                    win.append((start, s['t']))
                    start = None
            if start is not None:
                win.append((start, g[-1]['t']))
        how = 'the reaction bit'
    else:
        win = [(t, t + 500_000_000) for t in losses]
        how = 'life lost (0.5 s after each; these records have no reaction bit)'
    win.sort()
    merged = []
    for w in win:
        if merged and w[0] <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(merged[-1][1], w[1]))
        else:
            merged.append(w)
    on = next((s['t'] for s in B if s.get('on')), None)
    merged = [w for w in merged if on is not None and w[1] > on]
    if not merged:
        print('follow_check: --hit: neither Link was hit while game B followed: nothing to judge')
        return 2
    t_first = B[0]['t']
    bad_puts = bad_close = 0
    print(f'follow_check: --hit: {len(merged)} hit reactions ({how}), the longest {max(w[1] - w[0] for w in merged) / 1e9:.2f} s')
    near = lambda t, w: w[0] - 150_000_000 <= t <= w[1] + 150_000_000
    if have_bit:   # (for the record: which lives lost the game's own signs, not the life itself, covered)
        lost = [t for t in losses if t > on]
        own = []
        for g in (A, B):
            start = None
            for s in g:
                r = s.get('react', 0) if isinstance(s.get('react'), int) else 0
                if r & 1 and start is None:
                    start = s['t']
                elif not r & 1 and start is not None:
                    own.append((start, s['t']))
                    start = None
        cov = sum(1 for t in lost if any(near(t, w) for w in own))
        print(f'  lives lost within the reaction bit (not the life sign): {cov} of {len(lost)}')
    # Throws the signs missed (reported, not judged: a long put the game takes back right after a reaction jumps B back
    # as fast, build/follow-hit-new2): a Link moving over 9 m/s level between two samples outside every window (no
    # input of follow_hit.txt runs that fast; B's samples across one of its own puts not counted)
    uncovered = []
    for name, g in (('A', A), ('B', B)):
        for s0, s1 in zip(g, g[1:]):
            dt = (s1['t'] - s0['t']) / 1e9
            if s1['t'] < on or not 0.05 < dt < 0.3 or (name == 'B' and (s1['puts'] != s0['puts'] or s1['far'] != s0['far'])):
                continue
            if math.hypot(s1['pos'][0] - s0['pos'][0], s1['pos'][2] - s0['pos'][2]) / dt > 9 and not any(near(s1['t'], w) for w in merged):
                uncovered.append((name, s1['t']))
    if uncovered:
        print(f'  Links thrown (over 9 m/s) outside every reaction: ' + ', '.join(f'{n} at {(t - t_first) / 1e9:.2f} s' for n, t in uncovered[:12]))
    bad_settle = edge = 0
    for t0, t1 in merged:
        inside = [s for s in B if t0 <= s['t'] <= t1]
        puts = (inside[-1]['puts'] - inside[0]['puts'] + inside[-1]['far'] - inside[0]['far']) if inside else 0
        # (a put between the window's start and B's first sample in it is not seen above: the sample before the start
        # tells whether one may be, reported; and the 0.3 s settle after a reaction, judged where the records carry the
        # reaction signs: no small put there, the long put that closes a gap comes at its end)
        before = [s for s in B if s['t'] < t0]
        if before and inside and inside[0]['puts'] + inside[0]['far'] > before[-1]['puts'] + before[-1]['far']:
            edge += 1
        settle = [s for s in B if t1 < s['t'] <= t1 + 250_000_000]
        if have_bit and inside and settle and settle[-1]['puts'] > inside[-1]['puts']:
            bad_settle += 1
            print(f"  a small put of B's Link in the 0.3 s after the reaction at {(t0 - t_first) / 1e9:.2f} s")
        after = []
        for s in B:
            if t1 <= s['t'] <= t1 + 2_500_000_000:
                a = at(A, s['t'])
                if a:
                    after.append(math.hypot(s['pos'][0] - a['pos'][0], s['pos'][2] - a['pos'][2]))
        closed = bool(after) and min(after) <= 0.5
        bad_puts += puts > 0
        bad_close += not closed
        gap = ('closed to %.2f m' % min(after)) if closed else (('still %.2f m' % min(after)) if after else 'not measured')
        signs = 0
        for s in A + B:
            if t0 <= s['t'] <= t1 and isinstance(s.get('react'), int):
                signs |= s['react']
        sign = f" (signs {signs}: 1 the reaction bit, 8 a life of 4 or more lost)" if have_bit else ''
        print(f"  at {(t0 - t_first) / 1e9:6.2f} s for {(t1 - t0) / 1e9:.2f} s: {puts} puts of B's Link in it; after it the gap {gap} within 2.5 s{sign}")
    rows = []
    for s in B:
        a = at(A, s['t'])
        if s['t'] < on or not a or a['cam'] is None or s['cam'] <= -999:
            continue
        rows.append((s, abs(wrap(s['cam'] - a['cam']))))
    whips, held, worse = [], 0, []
    for (s0, e0), (s1, e1) in zip(rows, rows[1:]):
        if s1['t'] - s0['t'] >= 300_000_000:
            continue
        if e0 >= 45 and e1 >= 45:
            turned = s1.get('camturn', 0) - s0.get('camturn', 0)
            if 0.5 < turned < 30:   # (the capped turn: at most 18 degrees in 0.1 s; a snap turns 45 or more at once)
                whips.append((s1, max(e0, e1)))
            else:
                held += 1
        # (a snap between two samples the wrong way: B's camera turned against the turn that would have put it on A's
        # at the second sample, where that turn is 45 to 150 degrees, so its sense is plain; e1 against e0 alone would
        # pass a wrong-way snap on 170 degrees, which wraps to 20, and fail a right one while A turned)
        if s1.get('snaps', 0) > s0.get('snaps', 0):
            a1 = at(A, s1['t'])
            if a1 and a1['cam'] is not None:
                need, did = wrap(a1['cam'] - s0['cam']), wrap(s1['cam'] - s0['cam'])
                if 45 <= abs(need) <= 150 and abs(did) >= 30 and (need > 0) != (did > 0):
                    worse.append((s1, need, did))
    # Held off: B's camera 45 degrees or more off for over 0.6 s while B followed (its samples' on; a wait splits the
    # span) and B's camera was the free one: judged, whatever the follow did (a follow that never turns it, a snap that
    # never fires or never holds). Which camera B had is the record's free, the count of every call of the free camera's
    # hook (runtime/coop_follow.c coop_follow_orbit_yaw): rising, the free camera ran. Not the record's ctx: it says the
    # free camera (1) while B's own lock-on holds the free camera's update off (follow-hit-new3: 1.8 s, 130 to 163
    # degrees off, ctx 1, the hook not called). With free flat, B's camera was in a mode of its own: reported, not judged.
    # Records from before free (to a5c65650e) are judged by their hook count instead (its calls that may turn the camera
    # from 523a6dd21's review, every call before), and records with neither are not judged by this.
    stuck, own = [], []
    run = []
    key = 'free' if any('free' in x for x in B) else 'hook' if any('hook' in x for x in B) else None
    for s1, e1 in rows + [(None, 0)]:
        if s1 is not None and e1 >= 45 and s1.get('on') and (not run or s1['t'] - run[-1][0]['t'] < 300_000_000):
            run.append((s1, e1))
            continue
        if key and len(run) >= 2 and run[-1][0]['t'] - run[0][0]['t'] > 600_000_000 and key in run[0][0]:
            (stuck if run[-1][0][key] > run[0][0][key] else own).append((run[0][0], run[-1][0], max(e for _, e in run)))
        run = [(s1, e1)] if s1 is not None and e1 >= 45 and s1.get('on') else []
    worst = max(whips, key=lambda w: w[1]) if whips else None
    snaps = B[-1].get('snaps')
    print(f"  whips (B's camera 45 degrees or more off A's on two samples, the follow turning it between): {len(whips)}"
          + (f', the worst {worst[1]:.0f} degrees at {(worst[0]["t"] - t_first) / 1e9:.2f} s' if worst else '')
          + f"; sample pairs that far off with the follow not turning B's camera: {held}"
          + (f'; snaps {snaps}' if snaps is not None else ''))
    for a0, a1, e in stuck:
        print(f"  B's camera held {e:.0f} degrees off from {(a0['t'] - t_first) / 1e9:.2f} to {(a1['t'] - t_first) / 1e9:.2f} s, the free camera ({key} rising)")
    for a0, a1, e in own:
        print(f"  (not judged) B's camera {e:.0f} degrees off from {(a0['t'] - t_first) / 1e9:.2f} to {(a1['t'] - t_first) / 1e9:.2f} s in a mode of its own ({key} flat)")
    for s1, need, did in worse:
        print(f"  a snap turned B's camera the wrong way at {(s1['t'] - t_first) / 1e9:.2f} s: {did:+.0f} degrees where {need:+.0f} were needed")
    # A snap the follow judged not to stay (the record's snapbad, 60 ms after it, over 12 degrees off A's yaw then),
    # with B's camera still 45 degrees or more off 0.6 s later (the retry 0.25 s on did not hold either): judged
    unheld = []
    for i, (s1, e1) in enumerate(rows[1:], 1):
        s0 = rows[i - 1][0]
        if s1.get('snapbad', 0) > s0.get('snapbad', 0):
            later = [e for s, e in rows if s1['t'] + 500_000_000 <= s['t'] <= s1['t'] + 700_000_000]
            if later and min(later) >= 45:
                unheld.append((s1, min(later)))
    for s1, e in unheld:
        print(f"  a snap that did not stay at {(s1['t'] - t_first) / 1e9:.2f} s, B's camera still {e:.0f} degrees off 0.6 s later")
    if edge:
        print(f"  (not judged) {edge} reactions with a put of B's Link between the sample before them and the first in them")
    # The guard hold (follow_hit.txt, ZL from 2 to 5 s of the script clock, before the camp notices): the reaction bit
    # with a shield raised and no hit, reported
    (sa, za) = script_clock(args[0])
    if za is not None:
        g = [x for x in A if (za + 2.2) * 1e6 <= x['w'] <= (za + 4.8) * 1e6]
        if g:
            shield = any(x.get('hands', 0) & 4 for x in g)
            bit = sum(1 for x in g if isinstance(x.get('react'), int) and x['react'] & 1)
            print(f"  the guard hold (script 2 to 5 s): game A's shield {'in hand' if shield else 'not in hand (not exercised)' if 'hands' in g[0] else 'not recorded'}, "
                  f"the reaction bit set at {bit} of {len(g)} samples")
    ok = not bad_puts and not whips and not stuck and not worse and not unheld and not bad_settle   # (the gap after a reaction and the throws: reported)
    print(f"follow_check: --hit {'PASS' if ok else 'FAIL'} (no put of B's Link in a hit reaction: {len(merged) - bad_puts} of "
          f"{len(merged)}; small puts in the settle {bad_settle}; whips {len(whips)}; held off in the free camera {len(stuck)}; "
          f"snaps the wrong way {len(worse)}; snaps not held {len(unheld)}; not judged: the gap closed within 2.5 s after {len(merged) - bad_close} of {len(merged)}, "
          f"throws outside a reaction {len(uncovered)}, B's own camera mode {len(own)})")
    return 0 if ok else 1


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
    if '--hit' in sys.argv[1:]:
        return hit_check(A, B, args)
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
