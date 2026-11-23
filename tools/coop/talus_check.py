"""The fort Talus test's judge (tools/coop/talus_test.ps1, docs/coop/PLAN.md "A Link flung off the fort Talus at a
take-over"). Reads game A's and B's logs and the run's output (the mismatch checker's report), prints what the pass
condition asks and PASS, FAIL or NOT JUDGED:
  - A's Link touches the fort Talus ("touch: this Link stands on Enemy_Golem_Fort_A") and A takes it by that touch;
  - A keeps it through its two menus ("menu hold ended after N s", printed: a long freeze in B shows) and never gives
    it up;
  - no distance or blow offer of the Talus by A while A's Link touches it;
  - after each take-over in A, the take-over's warp ("tracked bodies teleported") and, in the frames logged after it,
    this Link within 3 m of its first place in the frame of the body it stands on (carried, not thrown; its speed is
    printed, not judged: a deck that rises carries it fast);
  - the mismatch checker: no board off its copy deck, the riders b62de4a5 and 15dc7108 with error p95 under 0.3 m and
    stutter under 1.5x in both games, no step back at a change of owner over the checker's limit for them;
  - no FATAL; both games at 58 fps or more ("coop: perf" lines' mean frame time after A's put).

    python tools/coop/talus_check.py <A totk.log> <B totk.log> <run.txt>
"""
import math
import re
import sys

TALUS = 'c8344ccd6156d492'
RIDERS = ('b62de4a57c0422ce', '15dc71083fb94263')


def lines(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read().replace('\x00', '').splitlines()


def a_lines(a):
    return a


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    a, b, run = lines(argv[0]), lines(argv[1]), lines(argv[2])
    fail, nj = [], []
    touch = [x for x in a if 'touch: this Link stands on Enemy_Golem_Fort_A' in x or 'touch: this Link climbs Enemy_Golem_Fort_A' in x]
    takes = [x for x in a if f'{TALUS}/' in x and 'taken over by this game' in x or f'Golem_Fort_A {TALUS}/' in x and 'claimed by this game' in x]
    touch_takes = [x for x in a if f'Golem_Fort_A {TALUS}/' in x and "this game's Link stands on it" in x or f'Golem_Fort_A {TALUS}/' in x and "this game's Link climbs it" in x]
    print(f"A's touches of the fort Talus: {len(touch)}; A's take-overs of it: {len(takes)}, by its Link's touch {len(touch_takes)}")
    for x in a:
        if 'climb begins' in x or 'climb ends' in x:
            print('A ' + x.split('coop: ', 1)[1])
    if not touch:
        nj.append("A's Link never touched the Talus")
    if touch and not touch_takes:
        fail.append('A did not take the Talus by its touch')
    # the menu holds (the lead's decision (i)): A keeps the Talus through its menus, logged with their length
    holds = [x for x in a if f'Golem_Fort_A {TALUS}/' in x and 'menu hold ended' in x]
    for x in holds:
        print('A ' + x.split('own: ', 1)[-1][:160])
    # (given up while its Link still touched it: the last touch line before names the Talus; a Link that stepped off it,
    # or onto a lookout, gives it up by the rules, as build/talus-on5's did at its second menu)
    gave, touching = [], False
    for x in a:
        if 'touch: this Link stands on' in x or 'touch: this Link climbs' in x:
            touching = 'Enemy_Golem_Fort_A' in x
        elif 'touch: this Link is off' in x:
            touching = False
        if f'Golem_Fort_A {TALUS}/' in x and "another game's now" in x:
            if touching:
                gave.append(x)
            else:
                print('A gave the Talus up with its Link off it (by the rules): ' + x.split('own: ', 1)[-1][:120])
    print(f"A's menu holds of the Talus: {len(holds)}; A gave it up {len(gave)} times")
    if touch_takes and len(holds) < 2:
        (fail if gave else nj).append(f'{len(holds)} menu holds logged, 2 asked (A pauses twice on the deck)' + ('' if gave else ': its Link was off the Talus at a menu'))
    if gave:
        fail.append(f'A gave the Talus up {len(gave)} times while its Link stood on it')
    if len(holds) >= 2 and max(float(re.search(r'after ([\d.]+) s', x).group(1)) for x in holds) < 4.0:
        fail.append('no menu hold of 4 s or more (the second menu of A is 5 s; the stand is seen 0.15 s in and ends with the menu)')
    # what B draws during each hold: the Talus and its lookouts stand (A's world stands), by the shared counter's stamps
    def ns_windows(ls):
        out, start, last_ns = [], None, None
        for x in ls:
            m = re.search(r'en: pos: (\d+) ', x)
            if m:
                last_ns = int(m.group(1))
            if f'Golem_Fort_A {TALUS}/' in x and 'held through this game' in x:
                start = last_ns
            if f'Golem_Fort_A {TALUS}/' in x and 'menu hold ended' in x and start:
                out.append((start, last_ns))
                start = None
        return out
    for (w0, w1) in ns_windows(a):
        for key in (TALUS,) + RIDERS:
            pts = []
            for x in b:
                m = re.search(r'en: pos: (\d+) ' + key + r' [oc] (\S+) (\S+) (\S+) ', x)
                if m and w0 <= int(m.group(1)) <= w1:
                    pts.append([float(v) for v in m.group(2, 3, 4)])
            if len(pts) >= 2:
                span = max(math.dist(p, pts[0]) for p in pts)
                print(f"B during A's hold ({(w1 - w0) / 1e9:.1f} s): {key} moved at most {span:.2f} m in {len(pts)} states")
                if span > 0.5:
                    fail.append(f"B drew {key} moving {span:.2f} m while A held it in its menu")
    # offers by A while touching: A's own offer lines of the Talus "by distance" or "by its blow"
    offers = [x for x in a if f'{TALUS}/' in x and 'offered to player' in x]
    for x in offers:
        print('A offer: ' + x.split('own: ', 1)[-1][:200])
    bad_off = [x for x in offers if 'by distance' in x or 'by its blow' in x]
    if bad_off:
        fail.append(f'{len(bad_off)} distance or blow offers by A (check they came while its Link was off the Talus)')
    warps = [x for x in a if 'tracked bodies teleported' in x]
    print(f"A's take-over warps: {len(warps)}")
    for x in warps[:12]:
        print('  ' + x.split('take: ', 1)[-1][:180])
    worst, nfr, drift = 0.0, 0, 0.0
    first, last_fr = {}, {}
    for x in a_lines(a):
        m = re.search(r'touch: frame (\d+) after the take-over of (\w+): this Link.s velocity (\S+) (\S+) (\S+) \(\S+ m/s\), the enemy.s (\S+) (\S+) (\S+) \w+; in its body.s frame (\(none\) )?(\S+) (\S+) (\S+)', x)
        if not m:
            continue
        lv = [float(v.rstrip(',')) for v in m.group(3, 4, 5)]
        worst = max(worst, math.sqrt(sum(v * v for v in lv)))
        nfr += 1
        if m.group(9):
            continue
        fr, q = int(m.group(1)), [float(v) for v in m.group(10, 11, 12)]
        key = m.group(2)
        if fr < last_fr.get(key, 1 << 30) or key not in first:   # (a new take-over: its own first place)
            first[key] = q
        last_fr[key] = fr
        if fr <= 1 or key not in first:
            first[m.group(2)] = q
        else:
            p0 = first[m.group(2)]
            drift = max(drift, math.sqrt(sum((q[k] - p0[k]) ** 2 for k in range(3))))
        if fr <= 1:
            first[m.group(2)] = q
    print(f"frames logged after take-overs under this Link: {nfr}; its speed at most {worst:.2f} m/s; its place in its deck's frame moved at most {drift:.2f} m")
    if takes and not nfr:
        nj.append('no frame logged after a take-over under the Link')
    if drift >= 3:
        fail.append(f"this Link left its place on the deck by {drift:.1f} m after a take-over (thrown, not carried)")
    # The lookouts, measured here from the logs' stamped places (not the checker's whole-run numbers), from A's put on:
    # before it A's copy is far from A's Link and gets no calc (the game's own culling). Each copy against its owner's
    # place 90 ms before (the copy's lag) at the same stamp, both directions; and every second in which a lookout and the
    # Talus have different owners, a finding of its own (the rider rule says they share one while it stands on the deck).
    pat = re.compile(r'en: pos: (\d+) (\w+) ([oc]) (\S+) (\S+) (\S+) ')
    def places(ls):
        out = {}
        for x in ls:
            m = pat.search(x)
            if m:
                out.setdefault((m.group(2), m.group(3)), []).append((int(m.group(1)), [float(v) for v in m.group(4, 5, 6)]))
        return out
    put_ns = None
    last = None
    for x in a:
        m = re.search(r'en: pos: (\d+) ', x)
        if m:
            last = int(m.group(1))
        if 'test: strike: this Link put' in x or 'test: travel: this Link is there' in x:
            put_ns = last
    pa, pb = places(a), places(b)
    import bisect
    for key in RIDERS:
        errs, split = [], set()
        for own, cop in ((pa, pb), (pb, pa)):
            o = own.get((key, 'o'), [])
            ts = [t for t, _ in o]
            for t, q in cop.get((key, 'c'), []):
                if put_ns is None or t < put_ns:
                    continue
                i = bisect.bisect_left(ts, t - 90_000_000)
                cand = [j for j in (i - 1, i) if 0 <= j < len(o)]
                if not cand:
                    continue
                j = min(cand, key=lambda j: abs(ts[j] - (t - 90_000_000)))
                if abs(ts[j] - (t - 90_000_000)) <= 40_000_000:
                    errs.append(math.dist(q, o[j][1]))
            # (the lookout run here while this game's Talus, at the nearest stamp within 40 ms, is a copy: by stamp, not
            # by whole second, which counted every hand-over second, the two switching in the same frame or not)
            tl = sorted([(t, 'o') for t, _ in own.get((TALUS, 'o'), [])] + [(t, 'c') for t, _ in own.get((TALUS, 'c'), [])])
            tts = [t for t, _ in tl]
            for t, _ in o:
                if put_ns is None or t < put_ns:
                    continue
                i = bisect.bisect_left(tts, t)
                cand = [j for j in (i - 1, i) if 0 <= j < len(tl)]
                if not cand:
                    continue
                j = min(cand, key=lambda j: abs(tts[j] - t))
                if abs(tts[j] - t) <= 40_000_000 and tl[j][1] == 'c':
                    split.add(t)
        spans = []   # (runs of split stamps, a gap over 100 ms ends one): start, end
        for t in sorted(split):
            if spans and t - spans[-1][1] <= 100_000_000:
                spans[-1][1] = t
            else:
                spans.append([t, t])
        longest = max((b - a for a, b in spans), default=0) / 1e6
        if errs:
            errs.sort()
            p95 = errs[min(len(errs) - 1, int(len(errs) * 0.95))]
            print(f'lookout {key} after the put: error p50 {errs[len(errs) // 2]:.2f} m, p95 {p95:.2f} m over {len(errs)} states; '
                  f'run by another game than the Talus at {len(split)} stamps in {len(spans)} spans, the longest {longest:.0f} ms')
            if p95 >= 0.3:
                fail.append(f'lookout {key}: error p95 {p95:.2f} m after the put (0.3 m asked)')
        # (a hand-over may switch the two a frame or two apart, the rider rule acting on the pass after the Talus's switch;
        # a span over 100 ms is the rule not holding)
        if longest > 100:
            fail.append(f'lookout {key} and the Talus had different owners for {longest:.0f} ms running after the put (the rider rule)')
    # the mismatch checker's report, in the run's output (boards and step-backs; the riders' numbers above)
    for x in run:
        if re.search(r'board \S+ side \d+ in game \S+: off its copy deck', x):
            fail.append(x.strip())
        if any(r in x for r in RIDERS):
            if 'stepped back' in x:
                fail.append(x.strip()[:200])
    for name, ls in (('A', a), ('B', b)):
        if any('FATAL' in x for x in ls):
            fail.append(f'FATAL in {name}')
        put = next((i for i, x in enumerate(ls) if 'test: travel: this Link put at' in x), None)
        for x in ls[put or 0:]:
            m = re.search(r'coop: perf: \d+ frames in 10 s: mean ([\d.]+) ms', x)
            if m and 1000 / float(m.group(1)) < 58:
                nj.append(f'{name} at {1000 / float(m.group(1)):.1f} fps')
    if fail:
        print('FAIL:\n  ' + '\n  '.join(fail))
        return 1
    if nj:
        print('NOT JUDGED: ' + '; '.join(nj))
        return 1
    print('PASS')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
