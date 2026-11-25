"""tools/coop/net_summary.py <record folder> [...]: one pair run's figures for internet play (docs/coop/internet-play.md).

A record folder is a survey family's (build/<records>/<family>: A/, B/, check.txt) or any folder with A/totk.log,
B/totk.log, A/check.jsonl, B/check.jsonl and check.txt. Printed per folder, read from what the run already writes:
  link      each game's test link lines (coop_net.c netsim_flush): datagrams sent, lost, the most in flight
  fps       each game's "coop: perf" windows: the mean fps and the least window's
  owners    check.txt's owner changes, all enemies summed, a minute of the compared span (the "s" lines' first to last)
  blows     check.txt's "Hits of a Link on the other game's enemies": blows sent whole against added by the owner
            (lost: sent and not added; doubled: added more than sent)
  census    check.txt's census: names made in one game with no match in the other, and how many makes
  copies    check.txt's copy against owner per enemy: the root's error p95 (at its lag), its lag, the drawn pose's p95
  stand-ins each game's stand-in of the other's Link against that Link's own place at the same PC second (the "s"
            lines, once a second, the owner's place linearly between its seconds), only in seconds its Link moved over
            1 m/s (a Link standing still shows no delay): what a player sees, the delay in it; and at the shift from 0
            to 500 ms that fits best (the error left once the delay is taken out)
  reliable  each game's contraption channel: resends ("coop: ctr: ... resent N", the last, all since the start; 0 when
            no such line) and its streams' 5 s lines (the most in flight and waiting for the window in one stream, the
            longest first send to ACK); and the enemy sync's own queue in front of it ("coop: en: reliable: ... at most
            N waiting", which fills only once a stream's window and its waiting room are full)
"""
import json, math, re, statistics, sys
from pathlib import Path


def pct(xs, p):
    if not xs: return float('nan')
    xs = sorted(xs)
    return xs[min(len(xs) - 1, int(p / 100 * len(xs)))]


def read_log(p):
    r = {'perf': [], 'link': [], 'resent': 0, 'refused': 0, 'inbox_full': 0, 'en_wait': [], 'en_rate': [], 'link_set': '', 'st': []}
    if not p.exists(): return r
    for l in p.read_text(encoding='utf-8', errors='replace').splitlines():
        m = re.search(r'coop: perf: (\d+) frames in 10 s: mean ([0-9.]+) ms', l)
        if m: r['perf'].append(1000.0 / float(m.group(2)) if float(m.group(2)) > 0 else 0.0); continue
        m = re.search(r'test link: in 10 s (\d+) datagrams sent, (\d+) lost, (\d+) dropped for a full queue, at most (\d+) in flight', l)
        if m: r['link'].append(tuple(int(x) for x in m.groups())); continue
        m = re.search(r'test link: every datagram sent (.*) \(TOTK_COOP_TEST_NET\)', l)
        if m: r['link_set'] = m.group(1); continue
        m = re.search(r'coop: ctr: net drops out \d+ in \d+, resent (\d+), refused (\d+)', l)
        if m:
            r['resent'], r['refused'] = int(m.group(1)), int(m.group(2))
            m = re.search(r'messages held for a full inbox (\d+)', l)
            if m: r['inbox_full'] = int(m.group(1))
            continue
        m = re.search(r'coop: ctr: streams the last 5 s: (\d+) reliable messages, at most (\d+) in flight \(of \d+\) and (\d+) waiting .*? ACK (\d+) ms, the most sends of one (\d+)(?:, \d+ sent again .*?, (\d+) sent twice)?; srtt (\d+) ms(?:; heard: (\d+) held behind an earlier one, the longest (\d+) ms)?', l)
        if m: r['st'].append(tuple(int(x) if x else 0 for x in m.groups()[:5]) + (int(m.group(7)), int(m.group(6) or 0), int(m.group(8) or 0), int(m.group(9) or 0))); continue
        m = re.search(r'coop: en: reliable: the last [0-9.]+ s, (\d+) messages a second .* at most (\d+) waiting', l)
        if m: r['en_rate'].append(int(m.group(1))); r['en_wait'].append(int(m.group(2)))
    return r


def read_s(p):
    out = []   # (t, me, own link, stand-in or None)
    if not p.exists(): return out
    for l in p.open(encoding='utf-8', errors='replace'):
        if not l.startswith('{"k":"s"'): continue
        try: d = json.loads(l)
        except ValueError: continue
        lk = d.get('links') or []
        if not lk or d.get('world', 0) < 1: continue
        out.append((d['t'], d.get('me'), lk[0], lk[1] if len(lk) > 1 else None))
    return out


def at(track, t):   # the owner's own place at PC second t, linearly between its seconds (None out of range or over a 2 s gap)
    lo, hi = 0, len(track) - 1
    if not track or t < track[0][0] or t > track[-1][0]: return None
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if track[mid][0] <= t: lo = mid
        else: hi = mid
    (t0, p0), (t1, p1) = track[lo], track[hi]
    if t1 - t0 > 2.0: return None
    f = 0.0 if t1 == t0 else (t - t0) / (t1 - t0)
    return [p0[i] + (p1[i] - p0[i]) * f for i in range(3)]


def standin_err(viewer, owner):
    track = [(t, own) for t, _, own, _ in owner]
    best = None
    res = {}
    for shift_ms in range(0, 501, 20):
        e = []
        for t, _, _, si in viewer:
            if si is None: continue
            o = at(track, t - shift_ms / 1000.0)
            if o is None: continue
            a1, a2 = at(track, t - 0.5), at(track, t + 0.5)
            if a1 is None or a2 is None or math.dist(a1, a2) < 1.0: continue   # (its Link moved under 1 m/s about then)
            d = math.dist(si, o)
            if d < 30: e.append(d)   # (over 30 m: a put or a load, not the link)
        if len(e) < 10: continue
        res[shift_ms] = e
        if best is None or statistics.median(e) < statistics.median(res[best]): best = shift_ms
    if 0 not in res: return None
    return (pct(res[0], 50), pct(res[0], 95), best, pct(res[best], 50), pct(res[best], 95), len(res[0]))


def summary(d):
    d = Path(d)
    ck = (d / 'check.txt').read_text(encoding='utf-8', errors='replace') if (d / 'check.txt').exists() else ''
    print(f'== {d}')
    logs = {g: read_log(d / g / 'totk.log') for g in 'AB'}
    for g in 'AB':
        r = logs[g]
        lk = r['link']
        sent, lost, full, inflight = (sum(x[0] for x in lk), sum(x[1] for x in lk), sum(x[2] for x in lk), max((x[3] for x in lk), default=0))
        print(f"  {g}: link {r['link_set'] or 'off'}" + (f": {sent} sent, {lost} lost ({100.0 * lost / max(1, sent + lost):.2f} %), {full} full, at most {inflight} in flight" if lk else '') +
              f"; fps mean {statistics.mean(r['perf']) if r['perf'] else float('nan'):.1f}, least window {min(r['perf']) if r['perf'] else float('nan'):.1f}" +
              f"; ctr resent {r['resent']}, refused {r['refused']}, held for a full inbox {r['inbox_full']}" +
              (f"; streams: {sum(x[0] for x in r['st']) / (5.0 * len(r['st'])):.0f} msgs/s, at most {max(x[1] for x in r['st'])} in flight and {max(x[2] for x in r['st'])} waiting, "
               f"longest send to ACK {max(x[3] for x in r['st'])} ms, most sends of one {max(x[4] for x in r['st'])}, srtt median {statistics.median(x[5] for x in r['st']):.0f} ms, "
               f"windows with a stall over 1.8 srtt {sum(1 for x in r['st'] if x[3] > 1.8 * x[5])} of {len(r['st'])}, copies sent {sum(x[6] for x in r['st'])}; heard: {sum(x[7] for x in r['st'])} held behind an earlier one, the longest {max(x[8] for x in r['st'])} ms, windows with a hold over srtt {sum(1 for x in r['st'] if x[8] > x[5])}" if r['st'] else '; no streams lines') +
              f"; en reliable at most {max(r['en_wait'], default=0)} waiting, {statistics.mean(r['en_rate']) if r['en_rate'] else 0:.0f} msgs/s mean")
    sA, sB = read_s(d / 'A' / 'check.jsonl'), read_s(d / 'B' / 'check.jsonl')
    span = 0.0
    if sA and sB: span = min(sA[-1][0], sB[-1][0]) - max(sA[0][0], sB[0][0])
    fam = re.search(r'^  by family: (.*)$', ck, re.M)   # (enemy families only: "Bokoblin 29 changes of 11 enemies, ...")
    pairs = re.findall(r'(\S+) (\d+) changes of (\d+) enemies', fam.group(1)) if fam else []
    ch = sum(int(c) for f, c, e in pairs if not f.startswith('Animal_'))
    en = sum(int(e) for f, c, e in pairs if not f.startswith('Animal_'))
    near = sum(int(m.group(1)) for m in re.finditer(r'^  Enemy_\S+ p[0-9a-f]+: \d+ changes, (\d+) of them by a hand-over to a nearer player', ck, re.M))
    print(f'  owners: {ch} changes of {en} enemies over {span:.0f} s: {60.0 * ch / span if span > 0 else float("nan"):.1f} a minute; '
          f'{near} of them by the distance hand-over, the rest the pauses\' and claims')
    sent = added = lost = doubled = 0
    for m in re.finditer(r'(\d+) blows sent whole, (\d+) added', ck):
        s, a = int(m.group(1)), int(m.group(2)); sent += s; added += a; lost += max(0, s - a); doubled += max(0, a - s)
    ls = lt = 0
    for m in re.finditer(r'^  Enemy_\S+ [0-9a-f]+: (\d+) sent, (\d+) taken$', ck, re.M): ls += int(m.group(1)); lt += int(m.group(2))
    print(f'  blows: {sent} sent whole, {added} added by the owner; lost {lost}, doubled {doubled}; life sent {ls}, taken by its owner {lt}')
    cen = re.search(r'^Census .*?(?=^\S)', ck, re.M | re.S)
    if cen:
        rows = re.findall(r'^  (\S+): made (\d+) times in game \S+ and (\d+) in game \S+ with no match', cen.group(0), re.M)
        pr = re.search(r'^  paired (\d+)', cen.group(0), re.M)
        print(f"  census: {len(rows)} names unpaired ({sum(int(a) + int(b) for _, a, b in rows)} makes), paired {pr.group(1) if pr else '?'}" +
              (': ' + ', '.join(f'{n} {a}/{b}' for n, a, b in rows[:8]) if rows else ''))
    else: print('  census: no census section')
    errs, lags, drawn = [], [], []
    for m in re.finditer(r'^  (Enemy_\S+) (p[0-9a-f]+) \(run by (\w)\): lag (\d+) ms(?: \(least error at \d+\))?, error p50 ([0-9.]+) p95 ([0-9.]+) max ([0-9.]+) m', ck, re.M):
        lags.append(int(m.group(4))); errs.append(float(m.group(6)))
    for m in re.finditer(r'drawn pose \(three bones .*?p95 ([0-9.]+) m over (\d+) frames', ck):
        drawn.append(float(m.group(1)))
    if errs:
        print(f'  copies: {len(errs)} judged; root error p95 median {statistics.median(errs):.2f} m, worst {max(errs):.2f} m; lag median {statistics.median(lags):.0f} ms, '
              f'max {max(lags)} ms; drawn pose p95 median {statistics.median(drawn) if drawn else float("nan"):.2f} m, worst {max(drawn) if drawn else float("nan"):.2f} m')
    else: print('  copies: none judged for lag')
    for viewer, owner, vn, on in ((sB, sA, 'B', 'A'), (sA, sB, 'A', 'B')):
        r = standin_err(viewer, owner)
        if r: print(f"  stand-in of {on}'s Link in {vn}: same second p50 {r[0]:.2f} p95 {r[1]:.2f} m ({r[5]} s); best at {r[2]} ms late: p50 {r[3]:.2f} p95 {r[4]:.2f} m")
        else: print(f"  stand-in of {on}'s Link in {vn}: too few seconds")
    v = re.search(r'^(PASS|FAIL|NOT JUDGED)[^\n]*', ck, re.M)
    print(f"  check.py: {v.group(0)[:120] if v else '?'}")


for a in sys.argv[1:]: summary(a)
