"""The shot replay's judge for step6_run.ps1: every Shooter prepare, shoot and sleep an owner's game states must be made
on its copy in the other game (coop_enemy_shot.c), judged shot by shot.

- Each line names its enemy's id, the shot's number among its enemy's stated shots (a sleep: the number of the shot
  before it) and its time on this PC's counter ("pc", coop_sess_frame_pc_ns, which TOTK_COOP_TEST_CLOCK's skew leaves
  alone). Under TOTK_COOP_DEBUG, which the run scripts set, every line is written, not only the first few.
- A stated prepare or shoot is paired with the copy's line of the same enemy, kind, record and number, from a second
  before to 5 s after it (a prepare waits up to 150 frames for its projectile); a sleep with the copy's of the same
  enemy, call and arguments, a second before to 2 s after, the same shot number first (a copy that does not know its
  owner's numbering clears it). Of the copy's lines that fit, one whose call answered 1 (bit 0, as the copy's own test)
  is taken first; a stated shot whose only line answered 0 made nothing, but for one case: a shoot whose owner's call
  answered 0 too (a Lizalfos's water spit, a Moblin's shockwave) is judged by its projectile's flight (flew, below).
  A stated line from before the owner's answer was on it (2026-11-26) takes it from its game's own answer line, which
  that game wrote for its first 16 calls only; a shoot past them whose copy answered 0 is not judged.
- A stated shot is judged only while its enemy stood within check.py's MISS_NEAR (horizontal) of the copy's game's own
  Link: a copy farther off may be a reduced body or no actor at all, and its game makes no projectile for it (survey's
  beh-e1b-one-hand: B's copies 117 to 178 m off, or deleted far after a paused offer, made 0 of A's 6). The enemy's
  place is on its owner's line, the Link's is the copy's game's audit.jsonl second nearest it (the PC's counter too). A
  shot whose distance is not known (no audit within 1.5 s) is judged, and the verdict line says how many.
- A stated shot whose projectile the owner's flight line names a field is each game's own, not asked of the copy. A
  dragon's is replayed by its own lines (coop: dragon: shot:), not judged here.
- Lines of a build before these fields (no number, no pc) cannot be paired: such a record is NOT JUDGED.
- A shoot judged by its flight and left not judged (its owner's projectile not sampled or not flying, its copy's
  velocity not known) is counted on its verdict line by reason. Over NJ_SHARE of the record's shoots within reach, or
  over NJ_KEY of one game's of one record, the record is NOT JUDGED: a judge that skips what it cannot see must not
  pass it.

Usage: shot_replay.py <A totk.log> <B totk.log> [--each: a line per stated prepare and shoot with its verdict and why]. Prints the shot replay lines; exits 1 with a "  FAIL" line when a shot
within reach was not made, 2 with a "  NOT JUDGED" line when no shot within reach was judged or too many shoots were
left not judged, 0 otherwise.
"""
import json
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check import MISS_NEAR, PAUSE_LEAD_S, audit_links, game_pauses, link_near  # noqa: E402  (the checker's one distance and its Links by the audit (the reach rule), not copies of them)

TAIL = r'number (\d+), pc ([\d.]+)'
SAID = re.compile(r'coop: en: shot: (Enemy_\S+) ([0-9a-f]{16}) (prepares|shoots) its projectile ([0-9a-f]+)/(\d+) \(shooter \d+, ' + TAIL + r', at (-?[\d.]+) (-?[\d.]+)\): stated(?: \(\d+ bytes; answered (\d)\))?')
STOOD = re.compile(r'coop: en: shot: the copy \S+\'s (prepare|shoot) of ([0-9a-f]+)/(\d+) dropped: due while this game\'s world stood, (.*)\(enemy ([0-9a-f]{16}), ' + TAIL + r'\)')
LATE = re.compile(r'coop: en: shot: the copy \S+\'s shoot of ([0-9a-f]+)/(\d+) not made: ([\d.]+) s past due, a miss .*\(enemy ([0-9a-f]{16}), ' + TAIL + r'\)')
LATE_S = 1.25   # s: a copy's shoot made this long after its owner's stated line is late: the runtime makes none over a second
                # past its due time, and it comes due 0.06 to 0.15 s after the owner's line (nb-water's copies' lines)
OWN_ANS = re.compile(r"coop: en: shot: this game's shoot \(shooter (\d+)\) answered ([0-9a-f]+);")
ANS_LINES = 60   # (build/beh-moblin-two-hand: 8 and 10 lines from the answer to its stated line)
MADE = re.compile(r'coop: en: shot: the copy \S+ (prepares|shoots) its projectile ([0-9a-f]+)/(\d+) as its owner\'s did: [^(]*\(the call answered ([0-9a-f]+); enemy ([0-9a-f]{16}), ' + TAIL + r'\)')
SLEPT = re.compile(r'coop: en: shot: (Enemy_\S+) ([0-9a-f]{16}) puts its Shooter\'s shots to sleep \(main\+(0x[0-9a-f]+), ([0-9a-f]+), (\d+); ' + TAIL + r', at (-?[\d.]+) (-?[\d.]+)\): told to its copies')
CSLEPT = re.compile(r'coop: en: shot: the copy \S+ puts its Shooter\'s shots to sleep as its owner\'s did \(main\+(0x[0-9a-f]+), ([0-9a-f]+), (\d+); enemy ([0-9a-f]{16}), ' + TAIL + r'\)')
OLD = re.compile(r'coop: en: shot: (?:Enemy_\S+ .*(?:prepares|shoots) its projectile [0-9a-f]+/\d+ \(shooter \d+\): stated|Enemy_\S+ .*puts its Shooter\'s shots to sleep \(main\+0x[0-9a-f]+, [0-9a-f]+, \d+\): told)')
FIELD = re.compile(r'coop: en: shot: flight of (ElectricWaterBall|Expand\S*|IceWall_Piece|SmokeBomb_Smoke) ([0-9a-f]+) ')


def read_log(path):
    """(the stated shots, the copies' made shots, the count of lines of an older build, the field projectiles' keys)"""
    said, made, old, fields = [], [], 0, set()
    if not os.path.exists(path):
        return None
    answers = []   # (an older record's owner's answers to its shoots: [line number, shooter, answer], each taken once)
    with open(path, encoding='utf-8', errors='replace') as f:
        for ln, line in enumerate(f):
            if 'coop: en: shot:' not in line:
                continue
            m = OWN_ANS.search(line)
            if m:
                answers.append([ln, m.group(1), int(m.group(2), 16) & 1])
                continue
            m = SAID.search(line)
            if m:
                # (a line before its owner's answer was on it, 2026-11-26: a stated prepare answered 1, as no refused
                # prepare is stated; a shoot's answer is its game's "this game's shoot (shooter N) answered" line, the
                # first of its shooter's not yet taken within ANS_LINES lines before it. Its game writes only its first
                # 16: past them it is not known, and such a shoot whose copy answered 0 is not judged)
                ans = int(m.group(10)) if m.group(10) else None
                if ans is None and m.group(3) == 'prepares':
                    ans = 1
                elif ans is None:
                    via = re.search(r'\(shooter (\d+),', line).group(1)
                    a = next((a for a in answers if a[1] == via and ln - ANS_LINES <= a[0] < ln), None)
                    if a:
                        answers.remove(a)
                        ans = a[2]
                said.append(dict(kind=m.group(3), name=m.group(1), id=m.group(2), key=m.group(4), idx=m.group(5), no=m.group(6), t=float(m.group(7)), x=float(m.group(8)), z=float(m.group(9)),
                                 ans=ans))
                continue
            m = SLEPT.search(line)
            if m:
                said.append(dict(kind='sleeps', name=m.group(1), id=m.group(2), key=(m.group(3), m.group(4), m.group(5)), idx='', no=m.group(6), t=float(m.group(7)), x=float(m.group(8)), z=float(m.group(9))))
                continue
            m = STOOD.search(line)
            if m:
                # (its wait: "X s of its Y s wait" from f01c4375a on, "and Y s old" before)
                w = re.search(r'of its ([\d.]+) s wait', m.group(4)) or re.search(r'and ([\d.]+) s old', m.group(4))
                made.append(dict(kind=m.group(1) + 's', key=m.group(2), idx=m.group(3), ok=0, stood=True, wait=float(w.group(1)) if w else None, id=m.group(5), no=m.group(6), t=float(m.group(7))))
                continue
            m = LATE.search(line)
            if m:
                made.append(dict(kind='shoots', key=m.group(1), idx=m.group(2), ok=0, late=float(m.group(3)), id=m.group(4), no=m.group(5), t=float(m.group(6))))
                continue
            m = MADE.search(line)
            if m:
                made.append(dict(kind=m.group(1), key=m.group(2), idx=m.group(3), ok=int(m.group(4), 16) & 1, id=m.group(5), no=m.group(6), t=float(m.group(7))))
                continue
            m = CSLEPT.search(line)
            if m:
                made.append(dict(kind='sleeps', key=(m.group(1), m.group(2), m.group(3)), idx='', ok=1, id=m.group(4), no=m.group(5), t=float(m.group(6))))
                continue
            if OLD.search(line):
                old += 1
                continue
            m = FIELD.search(line)
            if m:
                fields.add(m.group(2))
    return said, made, old, fields


FLIGHT1 = re.compile(r'coop: en: shot: flight of \S+ ([0-9a-f]{8}) \((copy|run here)\) \+1 frames: at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+), .*body velocity (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)')
LAG = (-0.01, 0.04)  # s: a shot's frame-1 sample from its stated (owner) or made (copy) line, in a record before the
                     # samples carried the shot's number: build/nb-water and beh-night-lizalfos-one-hand-low, the
                     # owner's -1 to +4 ms (the stated line is written in the sample's frame), the copy's 16 to 19 ms
                     # (the frame after): a window no second shot of one record falls in
FRAME_S = 1 / 60     # a session frame: those records' frame-10 samples 0.143 to 0.156 s after their frame 1
FLY_MIN = 1.0        # m/s: a copy's projectile slower than this did not fly
FLY_RATIO = 0.5      # and at least this share of its owner's speed
FLY_COS = 0.7        # and its direction within about 45 degrees of its owner's: falling, sliding or the wrong way is not
                     # the owner's shot
FLY_MAX = 300.0      # m/s: a move between samples faster than this is a pool's projectile put back and woken elsewhere
                     # (beh-moblin-two-hand's shockwave be25741f "moved" at 3683 m/s), no flight: its frame's velocity then
NJ_SHARE = 0.2       # the share of a record's shoots within reach that may be left not judged
NJ_KEY = 2           # and how many of one game's of one record


def shot_samples(log):
    """(the game's "j" shot samples by (enemy id, record, copy): [dict t, fr, p, vel, no]; its flight lines' first
    frames by (record key, copy): [(place, velocity)], for records before the samples gave a velocity; the time of its
    record's last line)"""
    js = {}
    end = 0.0
    path = os.path.join(os.path.dirname(log), 'check.jsonl')
    if os.path.exists(path):
        with open(path, encoding='utf-8', errors='replace') as f:
            for line in f:
                m = re.search(r'"t":([\d.]+)', line)
                if m:
                    end = max(end, float(m.group(1)))
                if '"w":"j"' not in line:
                    continue
                try:
                    r = json.loads(line)
                except ValueError:
                    continue
                js.setdefault((r['a'][1:], r['rec'], bool(r.get('c', 0))), []).append(dict(t=r['t'], fr=r['fr'], p=r['p'], vel=r.get('vel'), no=r.get('no')))
    fl = {}
    with open(log, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = FLIGHT1.search(line) if 'flight of' in line else None
            if m:
                fl.setdefault((m.group(1), m.group(2) == 'copy'), []).append(([float(m.group(k)) for k in (3, 4, 5)], [float(m.group(k)) for k in (6, 7, 8)]))
    return js, fl, end


def tied(rows, t0, no, taken):
    """a shot's own samples, by frame: those carrying its number; in a record before the samples had one, the first
    frame-1 sample not yet taken within LAG of its line, and its later frames by their time from that one"""
    if any(r['no'] is not None for r in rows):
        return sorted((r for r in rows if str(r['no']) == no and t0 - 1.0 <= r['t'] <= t0 + 5.0), key=lambda r: r['fr'])
    ones = [r for r in rows if r['fr'] == 1 and id(r) not in taken and t0 + LAG[0] <= r['t'] <= t0 + LAG[1]]
    if not ones:
        return []
    r1 = min(ones, key=lambda r: r['t'])
    taken.add(id(r1))
    return [r1] + sorted((r for r in rows if r['fr'] > 1 and abs(r['t'] - r1['t'] - (r['fr'] - 1) * FRAME_S) <= 0.03), key=lambda r: r['fr'])


def motion(group, flights):
    """a projectile's velocity over its first samples: its move from frame 1 to the next sample, or (a single sample, or
    a move past FLY_MAX) its frame-1 body velocity, read from the sample or, before the samples had it, from its game's
    flight line at that place (the line prints the place to the centimetre, the sample to the millimetre); None not
    known"""
    r1 = group[0]
    if len(group) > 1 and group[1]['t'] > r1['t']:
        dt = group[1]['t'] - r1['t']
        d = [(group[1]['p'][k] - r1['p'][k]) / dt for k in range(3)]
        if math.sqrt(sum(x * x for x in d)) <= FLY_MAX:
            return d
    if r1['vel'] is not None:
        return r1['vel']
    near = [v for p, v in flights if all(abs(p[k] - r1['p'][k]) <= 0.006 for k in range(3))]
    return near[0] if len(near) == 1 else None


def norm(v):
    return math.sqrt(sum(x * x for x in v))


def flew(samples, taken, own, cp, s, c):
    """a stated shoot whose copy's and owner's calls both answered 0: (True, '') when the copy's projectile moved as its
    owner's (FLY_MIN, FLY_RATIO of its speed, within FLY_COS of its direction), (False, why) when it did not or no
    projectile of the copy's was sampled where the owner's was, (None, why) not judged"""
    rk = f"{s['key']}/{s['idx']}"
    go = tied(samples[own][0].get((s['id'], rk, False), []), s['t'], s['no'], taken[own])
    gc = tied(samples[cp][0].get((s['id'], rk, True), []), c['t'], c['no'], taken[cp])
    if not go:
        return None, "its owner's projectile not sampled"
    vo = motion(go, samples[own][1].get((s['key'], False), []))
    if vo is None:
        return None, "its owner's projectile's velocity not known"
    so = norm(vo)
    if so < FLY_MIN:
        return None, "its owner's projectile not flying either"
    if not gc:
        if c['t'] + 0.1 > samples[cp][2]:
            return None, "its copy's game's record ended before its first sample"
        return False, "no projectile of its copy's record sampled"
    vc = motion(gc, samples[cp][1].get((s['key'], True), []))
    if vc is None:
        return None, "its copy's projectile's velocity not known"
    sc = norm(vc)
    if sc < FLY_MIN or sc < FLY_RATIO * so:
        return False, "its copy's projectile standing"
    if sum(a * b for a, b in zip(vo, vc)) / (so * sc) < FLY_COS:
        if len(go) == 1:
            # (an owner's projectile gone before its second sample (frame 3; 10 before 2026-11-26) may have hit something at once, and its
            # one frame's velocity is the one after: build/nb-water's spit no 4 at 13.7 15.4 -12.0, its copy's -34.8
            # 2.3 -44.4 as the other spits flew. Its direction then tells nothing; a copy's agreeing with it still does)
            return None, "its owner's projectile gone before its second sample, its one velocity not its copy's direction"
        return False, "its copy's projectile moving away from its owner's direction"
    return True, ''


def main():
    logs = {'A': sys.argv[1], 'B': sys.argv[2]}
    data = {g: read_log(p) for g, p in logs.items()}
    for g, d in data.items():
        if d is None:
            print(f'  FAIL the shot replay: no log of game {g} ({logs[g]})')
            return 1
    links = {g: audit_links(os.path.dirname(p)) for g, p in logs.items()}
    samples = {g: shot_samples(p) for g, p in logs.items()}
    taken = {g: set() for g in logs}
    fail, judged, old = False, {'prepares': 0, 'shoots': 0, 'sleeps': 0}, 0
    asked = {'prepares': 0, 'shoots': 0, 'sleeps': 0}   # (within reach and asked of the copy, by kind: NJ_SHARE's base)
    njn = {'prepares': 0, 'shoots': 0, 'sleeps': 0}     # (of those, not judged: the flight's, a stand's, a record's end)
    nj_key = {}
    every = '--each' in sys.argv
    pauses = {g: game_pauses(os.path.dirname(p)) for g, p in logs.items()}

    def stood_by_record(g, t0, t1):
        """the share of [t0, t1] its game's own record shows it standing: check.py game_pauses, its frame rows' "ps",
        each span without the PAUSE_LEAD_S game_pauses puts before it (that lead widens a pause for other judges).
        The frame rows' "t" and the shot lines' "pc" are one clock: both coop_sess_frame_pc_ns, this PC's counter at
        the frame (coop_check.c coop_check_frame, coop_enemy_shot.c)"""
        sp = [(a + PAUSE_LEAD_S, b) for a, b in pauses[g]]
        if t1 <= t0:
            return 1.0 if any(a <= t0 <= b for a, b in sp) else 0.0
        return sum(max(0.0, min(b, t1) - max(a, t0)) for a, b in sp) / (t1 - t0)

    def standing_at(g, t):
        """its game's record shows it standing at t, or ending a stand up to 0.1 s before it (a drop at the frame the world
        runs again: the stand's last interval)"""
        return any(a + PAUSE_LEAD_S <= t <= b + 0.1 for a, b in pauses[g])

    def each(own, s, verdict, why=''):   # (--each: one line per stated prepare and shoot, in time order)
        if every and s['kind'] != 'sleeps':
            print(f"    {own} {s['name']} {s['id'][-8:]} {s['kind'][:-1]} {s['key']}/{s['idx']} no {s['no']} at {s['t']:.2f} (owner answered "
                  f"{'-' if s.get('ans') is None else s['ans']}): {verdict}" + (f': {why}' if why else ''))
    for own, cp in (('A', 'B'), ('B', 'A')):
        said, _, o, fields = data[own]
        made = data[cp][1]
        old += o
        used = set()
        for kind in ('prepares', 'shoots', 'sleeps'):
            n = unmade = answered0 = flown = nf = far = unknown = dragon = 0
            nj, still = {}, {}

            def not_judged(s, why):
                nj[why] = nj.get(why, 0) + 1
                nj_key[(own, kind, s['key'])] = nj_key.get((own, kind, s['key']), 0) + 1
                each(own, s, 'not judged', why)

            def not_made(s, why):
                still[why] = still.get(why, 0) + 1
                each(own, s, 'UNMADE', why)
            for s in sorted((s for s in said if s['kind'] == kind), key=lambda s: s['t']):
                if s['name'].startswith('Enemy_Dragon_'):
                    dragon += 1
                    each(own, s, 'left out', "a dragon's, replayed by coop_dragon.c's own lines")
                    continue
                if kind != 'sleeps' and s['key'] in fields:
                    nf += 1
                    each(own, s, 'left out', 'a field: each game makes its own')
                    continue
                k = link_near(links[cp], s['t'], 1.5)
                if k is None:
                    unknown += 1
                elif ((s['x'] - k[1]) ** 2 + (s['z'] - k[2]) ** 2) ** 0.5 > MISS_NEAR:
                    far += 1
                    each(own, s, 'left out', f"the enemy beyond {MISS_NEAR:.0f} m of {cp}'s Link")
                    continue
                n += 1
                hi = 2.0 if kind == 'sleeps' else 5.0
                fit = [j for j, c in enumerate(made) if j not in used and c['kind'] == kind and c['id'] == s['id'] and c['key'] == s['key'] and c['idx'] == s['idx']
                       and s['t'] - 1.0 <= c['t'] <= s['t'] + hi and (kind == 'sleeps' or c['no'] == s['no'])]
                # (a call that answered 1 first, then the same shot number, then the nearest in time)
                fit.sort(key=lambda j: (-made[j]['ok'], made[j]['no'] != s['no'], abs(made[j]['t'] - s['t'])))
                if not fit:
                    if s['t'] + 1.0 > samples[cp][2]:
                        # (its copy's game's record ended before its copy's line could come: beh-night-lizalfos-one-hand-low,
                        # B's Bokoblin prepare no 20 stated 9 ms after A's last line)
                        not_judged(s, f"stated within a second of the end of {cp}'s record, with no copy's line")
                        continue
                    unmade += 1
                    not_made(s, f"no copy's line in {cp}")
                    continue
                used.add(fit[0])
                c = made[fit[0]]
                if c.get('late') is not None:
                    unmade += 1
                    not_made(s, f"not made on {cp}'s copy, {c['late']:.2f} s past due")
                    continue
                if c.get('stood'):
                    # (dropped by the copy as due while its game's world stood, a menu or a load: coop_enemy_shot.c. Taken
                    # only where that game's own record shows it standing at the drop (or up to 0.1 s before) and for most
                    # of the shot's wait as the copy's line gives it, on the copy's own clock, and the wait the runtime's
                    # rule asks (a shoot 1 s, a prepare 3 s): else a miss, never excused by the line alone. The lead's
                    # reviews of 631283642 and f01c4375a)
                    wait = c.get('wait')
                    lo = 1.0 if kind == 'shoots' else 3.0
                    share = stood_by_record(cp, c['t'] - wait, c['t']) if wait else 0.0
                    if wait is None or wait + 0.02 < lo:
                        unmade += 1
                        not_made(s, f"dropped on {cp}'s copy as due while its world stood, {wait if wait is not None else '?'} s into its wait, under the {lo:.0f} s its drop asks")
                    elif not standing_at(cp, c['t']):
                        unmade += 1
                        not_made(s, f"dropped on {cp}'s copy as due while its world stood, but its record shows no stand at the drop")
                    elif share <= 0.5:
                        unmade += 1
                        not_made(s, f"dropped on {cp}'s copy as due while its world stood, but its record shows it standing {share:.0%} of the wait")
                    else:
                        not_judged(s, f"dropped on {cp}'s copy as due while its world stood, its record showing that stand ({share:.0%} of its {wait:.2f} s wait)")
                    continue
                if kind == 'shoots' and c['t'] - s['t'] > LATE_S:
                    # (made, but late: the runtime makes no shoot over a second past due, f01c4375a on; an older build's
                    # late one reads so too)
                    unmade += 1
                    not_made(s, f"made on {cp}'s copy {c['t'] - s['t']:.2f} s after its owner's, late")
                    continue
                if c['ok']:
                    each(own, s, 'made', "the copy's call answered 1")
                    continue
                # (a copy's call that answered 0 made nothing, but for a shoot whose owner's answered 0 too: a Lizalfos's
                # water spit 65dd3315 and a Moblin's shockwave be25741f answer 0 to their SHOOT in the owner's game, so
                # the answer tells nothing, and in build/nb-water B's copy of the first spit stayed asleep at its
                # shooter's feet while the other 23 flew as their owners'. Such a shoot is judged by its flight. A
                # prepare stated has always answered 1 (coop_enemy_shot.c states no refused prepare): its copy's 0 is
                # a refusal)
                if kind != 'shoots' or s['ans'] == 1:
                    answered0 += 1
                    unmade += 1
                    each(own, s, 'UNMADE', "the copy's call answered 0, its owner's 1 (a refusal)")
                    continue
                if s['ans'] is None:
                    not_judged(s, "both calls answered 0, its owner's answer not known (an older record, past its game's first 16 answer lines)")
                    continue
                v, why = flew(samples, taken, own, cp, s, c)
                if v is None:
                    not_judged(s, 'both calls answered 0; ' + why)
                elif v:
                    flown += 1
                    each(own, s, 'made', "both calls answered 0; its projectile seen flying as its owner's")
                else:
                    unmade += 1
                    not_made(s, 'both calls answered 0; ' + why)
            n_nj = sum(nj.values())
            judged[kind] += n - n_nj
            if kind in asked:
                asked[kind] += n
                njn[kind] += n_nj
            left = []
            if nf:
                left.append(f'{nf} of a field, each game makes its own')
            if dragon:
                left.append(f"{dragon} of a dragon, replayed by coop_dragon.c's own lines")
            if far:
                left.append(f"{far} while the enemy stood beyond {MISS_NEAR:.0f} m of {cp}'s Link")
            extra = []
            if unknown:
                extra.append(f"{unknown} judged with the distance not known (no audit second of {cp}'s Link near it)")
            if answered0:
                extra.append(f'{answered0} whose call answered 0, its owner\'s 1, not made')
            if flown:
                extra.append(f"{flown} whose call answered 0 as its owner's did, its projectile seen flying as its owner's, made")
            for why, m in sorted(still.items()):
                extra.append(f"{m} not made: {why}")
            for why, m in sorted(nj.items()):
                extra.append(f"{m} not judged: {why}")
            print(f"  shot replay, {own}'s owners' {kind} against {cp}'s copies: {n} stated within reach, {n - n_nj} judged, {n - n_nj - unmade} made, {n_nj} not judged"
                  + (f"; left out: {', '.join(left)}" if left else '') + (f" ({'; '.join(extra)})" if extra else ''))
            if unmade:
                fail = True
                print(f"  FAIL a refused Shooter call of a copy whose owner's result was not all made: {own} stated {n} {kind} within reach, {n - n_nj} judged, {cp} made {n - n_nj - unmade}")
    if old:
        print(f'  shot replay: {old} shot lines of a build before they named their enemy, number and time, not paired')
    if fail:
        return 1
    if old and not sum(judged.values()):
        print(f'  NOT JUDGED the shot replay: {old} shot lines of a build before they named their enemy, number and time, which cannot be paired')
        return 2
    if not sum(judged.values()):
        print("  NOT JUDGED the shot replay: no owner's shot was stated within reach of the other game's Link")
        return 2
    # (not judged, prepares and shoots each against their own count: a prepare's not judged are a stand's or a record's
    # end, a shoot's the flight's too; and per game, kind and record)
    # (a share from 2 not judged: one of a record's 4 shoots, night-moves/Lynel's one shockwave, is no sign of a judge
    # skipping what it cannot see; NJ_KEY still takes 3 of one record)
    over = [f"{kind}: {njn[kind]} of {asked[kind]}" for kind in asked if njn[kind] >= 2 and njn[kind] > NJ_SHARE * asked[kind]]
    over += sorted(f"{g}'s {kind} of {key}: {m}" for (g, kind, key), m in nj_key.items() if m > NJ_KEY)
    if over:
        print(f"  NOT JUDGED the shot replay: too many within reach not judged (at most {NJ_SHARE:.0%} of each kind, and {NJ_KEY} of one game's kind of one record): "
              + ', '.join(over))
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
