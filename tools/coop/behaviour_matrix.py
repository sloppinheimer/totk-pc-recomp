"""The behaviour tour's matrix for one run: each row of its setup (tools/coop/behaviour_setups.txt) looked for in both
games' logs, as coop_enemy_act_test.c en_test_behave writes them ("coop: test: beh: ..."), and marked performed (the enemy's
own pick made it), shown on the copy or not, missing (not picked), setup unproven, or not set up. Every row is printed,
whatever happened.

    python tools/coop/behaviour_matrix.py <run folder with A\\totk.log and B\\totk.log> <setups file> <family> <setup>

The last line is "BEHAVIOURS: ...", which survey.ps1 puts in the batch line.
"""
import bisect
import record
import json
import math
import os
import re
import sys

PERF_S = 0.5      # a sequence or a verb counts once it ran this long (the move tour's rule, coop_enemy_act_test.c PERF_US)
PRE_S, LAG_S = 0.1, 0.6   # the copy's window around its owner's (check.py's step judge: TOUR_PRE_S, TOUR_LAG_S)

WATCHED = re.compile(r'coop: test: beh: (\S+) ([0-9a-f]+) id ([0-9a-f]{16}) \((run here|a copy)\) watched')
T_LINE = re.compile(r'coop: test: beh: t ([\d.]+) (\S+) ([0-9a-f]+)(?: \((run here|a copy)\))?: (.*)$')
AS = re.compile(r'AS (\S+) \(after')
PICK_ON = re.compile(r'own pick seq (-?\d+) of brain verb (\d+) \(record')
OWN_NAME = re.compile(r'coop: en: own: (\S+) ([0-9a-f]{16})/')
POS = re.compile(r'coop: en: pos: (\d+) ([0-9a-f]{16}) \S+ (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) ')
PICK_H = re.compile(r'the nearest Link ([\d.]+) m across, h ([+-][\d.]+) m')
PICK_END = re.compile(r'own pick seq (-?\d+) of brain verb (-?\d+) ended after ([\d.]+) s \(its graph\'s status (-?\d+)\)')   # (-1: its graph already gone, not read)
VERB_ON = re.compile(r'slot ([01]) verb (\d+) started')   # (slot 1's as 1000 + its verb: a Lynel's bow plays on slot 1, row key v1:<N>)
VERB_RAN = re.compile(r'slot ([01]) verb (\d+) ran ([\d.]+) s')
EQ = re.compile(r'equipment slot (\d) (\S+) -> (\S+)')
ROW = re.compile(r'equipment row (\d): (valid|empty or not valid), (in hand|not in hand)')
LIFT = re.compile(r'lifter state (-?\d+) -> (\d+)')
RELEASE = re.compile(r'lifter released: how (\d+)')
THROWN = re.compile(r'thrown actor (\S+) ([0-9a-f]+) ([\d.]+) s after the release: at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+), rigid body layer ([0-9a-f]+)')
LAYER = re.compile(r'rigid body layer ([0-9a-f]+) -> ([0-9a-f]+)')
GIVEN = re.compile(r'coop: test: beh: t [\d.]+ \S+ [0-9a-f]+: given (\S+) by the equipment create, kind (\d+) \(it answered ([0-9a-f]+)\)')
SYNC_ID = re.compile(r'^sync id [0-9a-f]{16} -> ([0-9a-f]{16})')
TARGET = re.compile(r'target slot (\d+) \((\w+)\) type (-?\d+) -> (\d+).*\(actor id ([0-9a-f]+), perception id ([0-9a-f]+)\)')
CAND = re.compile(r'Sub candidate list: (\d+) entries:(.*)$')
DEATH = re.compile(r'coop: test: beh: t ([\d.]+) death request cause (\d+) \((\w+)\) on (\S+) ([0-9a-f?]+) \(\+0x3f0 ([0-9a-f]+)\), from main\+([0-9a-f]+)')
STEP_OF = re.compile(r'coop: test: moves: (\S+) ([0-9a-f]+): step (\d+) started')
ATT_LINE = re.compile(r'coop: test: beh: t [\d.]+ (\S+) ([0-9a-f]+) \((run here|a copy)\): equipment row \d+\'s attachment \S+ -> (\S+)')   # (the device by its full actor name, as coop_actor_name gives it and the setup names it)
SPAWN = re.compile(r'coop: spawn (\S+) at [-\d.]+ [-\d.]+ [-\d.]+ \(Link.*request (queued|refused)')


def setup_line(path, family, setup):
    with open(path, encoding='utf-8') as f:
        for l in f:
            if l.lstrip().startswith('#') or '|' not in l:
                continue
            p = [x.strip() for x in l.rstrip('\n').split('|')]
            if len(p) >= 9 and p[0] == family and p[1] == setup:
                return p
    return None


def rows_of(text):
    out = []
    for r in [x.strip() for x in text.split(';') if x.strip()]:
        label, _, key = r.rpartition('=')
        unproven = key.endswith('?')
        key = key.rstrip('?').strip()
        key, _, link = key.partition('&')   # ("s12:7&tgt3": the pick row's target slot, to tell "never chosen" from "chosen, never ran")
        out.append({'label': label.strip(), 'key': key, 'unproven': unproven, 'link': link})
    return out


def read_game(path):
    """per actor pointer: {'id', 'name', 'own', 'as': [(t, cmd)], 'picks': [(t0, t1|None, seq, verb, status)],
    'verbs': [(t0, t1|None, verb)], 'eq': [(t, slot, new)]}; and the log's last stamp"""
    acts, last_t, given, spawns = {}, 0.0, [], []
    extra = {'deaths': [], 'steps': {}}   # (death requests of causes 6 to 8; step number -> the actor it was said for)
    if not os.path.exists(path):
        return acts, last_t, given, spawns, extra
    with open(path, encoding='utf-8', errors='replace') as f:
        for l in f:
            if 'coop: spawn ' in l:
                m = SPAWN.search(l)
                if m:
                    spawns.append((m.group(1), m.group(2)))
            if 'coop: en: own: ' in l:
                m = OWN_NAME.search(l)
                if m and m.group(1) != '?':   # (the sync's name for an id: the pos lines carry animals and insects too)
                    extra.setdefault('names', {})[m.group(2)] = m.group(1)
            if 'coop: en: pos: ' in l:
                m = POS.search(l)
                if m:   # (each synced enemy's place about once a second: who else came near the toured one)
                    extra.setdefault('pos', {}).setdefault(m.group(2), []).append((int(m.group(1)) / 1e9, float(m.group(3)), float(m.group(4)), float(m.group(5))))
                continue
            if 'test: moves: ' in l and ': step ' in l and ' started' in l:
                m = STEP_OF.search(l)
                if m:
                    extra['steps'][int(m.group(3))] = m.group(2)
                    extra.setdefault('step_t', {})[int(m.group(3))] = last_t   # (the step line has no stamp: the last one before it)
                continue
            if 'test: beh:' not in l:
                continue
            m = DEATH.search(l)
            if m:
                extra['deaths'].append((float(m.group(1)), int(m.group(2)), m.group(4), m.group(5), m.group(7)))
                continue
            m = GIVEN.search(l)
            if m:
                given.append((m.group(1), int(m.group(2)), m.group(3)))
            m = WATCHED.search(l)
            if m:
                acts.setdefault(m.group(2), {'id': m.group(3), 'name': m.group(1), 'own': m.group(4) == 'run here',
                                             'as': [], 'picks': [], 'verbs': [], 'eq': [], 'lift': [], 'rel': [], 'layer': []})
                continue
            m = T_LINE.search(l)
            if not m:
                continue
            t, ptr, rest = float(m.group(1)), m.group(3), m.group(5)
            last_t = max(last_t, t)
            a = acts.setdefault(ptr, {'id': None, 'name': m.group(2), 'own': True, 'as': [], 'picks': [], 'verbs': [], 'eq': [], 'lift': [], 'rel': [], 'layer': []})
            if m.group(4):
                a['own'] = m.group(4) == 'run here'
                ot = a.setdefault('own_t', [])   # (each change of who runs it: the sync hands an enemy over to the nearer game)
                if not ot or ot[-1][1] != a['own']:
                    ot.append((t, a['own']))
            x = AS.search(rest)
            if x and rest.startswith('AS '):
                a['as'].append((t, x.group(1)))
                continue
            x = PICK_END.search(rest)
            if x:
                for p in reversed(a['picks']):
                    if p[1] is None and p[2] == int(x.group(1)):
                        p[1], p[4] = t, int(x.group(4))
                        break
                continue
            x = PICK_ON.search(rest)
            if x:
                a['picks'].append([t, None, int(x.group(1)), int(x.group(2)), -1])
                y = PICK_H.search(rest)
                if y:   # (the nearest Link's distance across and height over it at the pick: R76 point 1's height windows)
                    a.setdefault('pick_h', {})[t] = (float(y.group(1)), float(y.group(2)))
                continue
            x = VERB_RAN.search(rest)
            if x:
                for v in reversed(a['verbs']):
                    if v[1] is None and v[2] == 1000 * int(x.group(1)) + int(x.group(2)):
                        v[1] = t
                        break
                continue
            x = VERB_ON.search(rest)
            if x:
                a['verbs'].append([t, None, 1000 * int(x.group(1)) + int(x.group(2))])
                y = PICK_H.search(rest)
                if y:   # (the same height at a verb's start: the attacks are verb rows)
                    a.setdefault('pick_h', {})[t] = (float(y.group(1)), float(y.group(2)))
                continue
            x = LAYER.search(rest)
            if x:   # (research enemy R75: a thrown actor's rigid body layer 0x10; a candidate judge)
                a['layer'].append((t, int(x.group(2), 16)))
                continue
            x = THROWN.search(rest)
            if x:   # (the actor its Lifter let go, followed for 1 s in both games: its place and layer)
                a.setdefault('fly', []).append((t, float(x.group(3)), float(x.group(4)), float(x.group(5)), float(x.group(6)), int(x.group(7), 16), x.group(1), x.group(2)))
                continue
            x = RELEASE.search(rest)
            if x:   # (research enemy R75: L+0x174 at the release, 2 throw, 3 ThrowObjectByKey)
                a['rel'].append((t, int(x.group(1))))
                continue
            x = LIFT.search(rest)
            if x:   # (L+0x98: 3 held)
                a['lift'].append((t, int(x.group(2))))
                continue
            x = SYNC_ID.search(rest)
            if x:   # (the sync's id, said when it changes: a placed enemy is watched before the sync gives it one)
                a['id'] = x.group(1)
                continue
            x = TARGET.search(rest)
            if x:   # (the target table's slot 2 Sub, 3 Throw, 11 Chemical; type 2 = an actor taken: research enemy R75)
                a.setdefault('tgt', []).append((t, int(x.group(1)), int(x.group(4)), x.group(5)))
                continue
            x = CAND.search(rest)
            if x:   # (the Sub search's candidate list, R75 point 5)
                a.setdefault('cand', []).append((t, int(x.group(1)), x.group(2).strip()))
                continue
            x = ROW.search(rest)
            if x:   # (research enemy R75 point 4: the row valid as the game reads it, and the in-hand byte)
                a.setdefault('rows', []).append((t, int(x.group(1)), x.group(2) == 'valid', x.group(3) == 'in hand'))
                continue
            x = EQ.search(rest)
            if x:
                a['eq'].append((t, int(x.group(1)), x.group(3)))
    return acts, last_t, given, spawns, extra


JUDGE = re.compile(r'^  step (\d+) \((.*?)\) in ([AB])(?: on [^:]*)?: (?:shown on the copy: (yes|no)(?:, missing (\[[^\]]*\]))?|(not judged|its owner made no effect))')


def judge_of(run):
    """check.py's step judge (moblin's, in main's tools/coop/check.py): [(game, what, 'yes'|'no'|'none', missing)]"""
    # (check.txt, or check-main.txt where a record made before the merge was judged again by main's check.py)
    for name in ('check.txt', 'check-main.txt'):
        out = []
        p = os.path.join(run, name)
        if not os.path.exists(p):
            continue
        with open(p, encoding='utf-8', errors='replace') as f:
            for l in f:
                m = JUDGE.match(l.rstrip('\n'))
                if m:
                    out.append((m.group(3), m.group(2), m.group(4) or 'none', m.group(5) or '', int(m.group(1))))
        if out:
            return out
    return []


DISTURB_M = 20.0   # (another enemy this near the toured one disturbs the place)
SUMMON_S = 5.0   # (a summon's product: taken up by the sync this soon after the summon verb began)
SUMMON_NEAR_M = 8.0   # (a product with no relation: first framed this near its summoner)
SUMMON_PLACE_M = 2.0   # (its two games' places, frame by frame at the same PC time, within this at the median)
# (the "nearer" row: a swap is the other Link nearer the owner's enemy by NEAR_MARGIN_M or more for NEAR_HOLD_S, the
# owner's own rule for turning to the nearer player (coop_enemy_copy.c TWO_MARGIN_M and its 3 s); the owner turned when
# its facing came within FACE_DEG of that Link within NEAR_S of the swap and held there FACE_HOLD_S)
NEAR_MARGIN_M, NEAR_HOLD_S, NEAR_S, FACE_DEG, FACE_HOLD_S = 4.0, 3.0, 10.0, 30.0, 1.0
NEAR_TURN_S = 3.0   # (the owner's battle target (slot 0) names the newly nearer player within this of the swap, or it did not
# turn: a turn 9.8 s on is no follow, the lead, 2026-11-26. All times here are the PC session clock both records share)
KID_BY = re.compile(r'"by":"rel:([0-9a-f]{16})"')
KID_RK = re.compile(r'"rk":"([0-9a-f]{8})"')
HAND_S = 1.0   # (a window starting this near a change of owner is "at a hand-over")


def flights(a):
    """[(release t, moved m, layer 0x10 seen, name)]: each 1 s the actor its Lifter let go was followed. Moved is
    across the ground (x and z; y is up), so an actor let fall from the hands in place does not count as thrown"""
    out, cur = [], []
    for f in a.get('fly', []) + [None]:
        if f is None or (cur and f[1] <= cur[-1][1]):
            if cur:
                t_rel = cur[0][0] - cur[0][1]
                moved = max(math.dist((cur[0][2], cur[0][4]), (g[2], g[4])) for g in cur)
                out.append((t_rel, moved, any(g[5] == 0x10 for g in cur), cur[0][6]))
            cur = []
        if f is not None:
            cur.append(f)
    return out


PROP_NOT_REC = "a prop's flight isn't recorded (frames list enemy cells only)"


def let_go_props(a, t0, t1=None):
    """the names of the non-enemies a's Lifter let go within 1 s of t0 (or between t0 and t1): a prop's place is in
    no frame of either game (coop_check.c coop_check_frame writes the enemy cells), so its flight on the copy can't be
    judged, the lead, 2026-11-26"""
    lo, hi = t0 - 1.0, (t1 if t1 is not None else t0) + 1.0
    return sorted({str(f[3]) for f in flights(a) if lo <= f[0] <= hi and f[3] and not str(f[3]).startswith('Enemy_')})


FLY_M = 1.0   # (a let-go actor that moved this far across the ground within its second flew: a throw, not a drop)
RISE_M = 0.3   # (and rose this far over its place at the release: an arc. A thrown character's rigid body layer stays 0,
# never R75's 0x10, through its whole flight: beh-p4b-unarmed-bokoblin's Bokoblins rose 1.1 m and crossed 11 m in 1 s)
HOLD_M = 0.3   # (the held actor's place from its lifter's on the copy within this of the owner's, p90: held on the copy)
HOLD_AFTER_S = 0.3   # (the hold judged on into the throw's first 0.3 s: the copy's actor leaving the hand late shows there)


def flight_info(a):
    """[{t, moved, rise, ptr}] of each 1 s the actor its Lifter let go was followed: the release time, the move across
    the ground, the rise over the release's height and the let-go actor's pointer in that game"""
    out, cur = [], []
    for f in a.get('fly', []) + [None]:
        if f is None or (cur and f[1] <= cur[-1][1]):
            if cur:
                out.append({'t': cur[0][0] - cur[0][1], 'ptr': cur[0][7],
                            'moved': max(math.dist((cur[0][2], cur[0][4]), (g[2], g[4])) for g in cur),
                            'rise': max(g[3] for g in cur) - cur[0][3]})
            cur = []
        if f is not None:
            cur.append(f)
    return out


_no_record_said = set()


def no_record(path):
    """A record a run should have left is missing: said once on stderr, so the matrix's "not seen" is not mistaken for the
    game's."""
    if path not in _no_record_said:
        _no_record_said.add(path)
        print(f'behaviour_matrix: no record: {path}', file=sys.stderr)


def frames_of(path):
    """check.jsonl's frame lines: [(t, {sync id: (x, y, z)})], every synced actor the game shows, run here or a copy"""
    out = []
    try:
        for d in record.rows(path, prefix='{"k":"f"'):
            out.append((d['t'], {e[0][1:]: (e[1], e[2], e[3]) for e in d.get('a', []) if isinstance(e, list) and len(e) > 3}))
    except OSError as e:
        no_record(e.filename)
    return out


def world_of(path):
    """check.jsonl's snapshot lines: [(t, world s)], the clock the shots are named by (shots/<g>/w<world ms>.png)"""
    out = []
    try:
        with open(path, encoding='utf-8', errors='replace') as f:
            for l in f:
                if l.startswith('{"k":"s"'):
                    m = re.search(r'"t":([\d.]+),.*?"world":([\d.]+)', l)
                    if m:
                        out.append((float(m.group(1)), float(m.group(2))))
    except OSError as e:
        no_record(e.filename)
    return out


def shot_near(run, g, wl, t):
    """(the shot of game g nearest time t, how far from t in s) by its world clock, else None"""
    if not wl:
        return None
    t0, w0 = min(wl, key=lambda x: abs(x[0] - t))
    w = w0 + (t - t0)
    try:
        names = [x for x in os.listdir(os.path.join(run, 'shots', g)) if re.match(r'w\d+\.png$', x)]
    except OSError:
        return None
    if not names:
        return None
    best = min(names, key=lambda x: abs(int(x[1:-4]) / 1000.0 - w))
    return f"shots/{g}/{best}", int(best[1:-4]) / 1000.0 - w


def frame_near(fr, ts, t, tol=0.034):
    """the frame of fr (times ts) nearest t, within tol s (two frames at 60 fps), else None"""
    i = bisect.bisect_left(ts, t)
    best = min((j for j in (i - 1, i) if 0 <= j < len(fr)), key=lambda j: abs(ts[j] - t), default=None)
    return fr[best] if best is not None and abs(ts[best] - t) <= tol else None


def track(fr, ts, aid, t0, t1):
    """[(t, place)] of actor aid in frames fr from t0 to t1"""
    i = bisect.bisect_left(ts, t0)
    out = []
    while i < len(fr) and ts[i] <= t1:
        if aid in fr[i][1]:
            out.append((ts[i], fr[i][1][aid]))
        i += 1
    return out


def p90(xs):
    xs = sorted(xs)
    return xs[min(len(xs) - 1, int(0.9 * len(xs)))] if xs else None


def near_frames(run, tid):
    """For the "nearer" row, from both games' check.jsonl: each Link's place from its own game's "lk" lines
    ({1: [(t, x, y, z)], 2: ...}, player 1 in game A), and the enemy tid's place and facing in each game's own frames
    ([[(t, x, y, z, fx, fz)] for A, for B]: its "r<id>" entry, which a game writes whether it runs it or shows it; the
    facing is its rotation's forward axis, +z turned by the quaternion)"""
    key = '"r' + tid + '"'
    links, pose = {1: [], 2: []}, [[], []]
    for gi, g in enumerate('AB'):
        try:
            with open(os.path.join(run, g, 'check.jsonl'), encoding='utf-8', errors='replace') as f:
                for l in f:
                    if l.startswith('{"k":"lk"'):
                        try:
                            r = json.loads(l)
                        except ValueError:
                            continue
                        for e in r.get('lk', []):
                            if e[0] == f'L{gi + 1}':
                                links[gi + 1].append((r['t'], e[1], e[2], e[3]))
                    elif l.startswith('{"k":"f"') and key in l:
                        mt = re.match(r'\{"k":"f","t":([\d.]+)', l)
                        i = l.index(key)
                        v = l[i:l.index(']', i)].split(',')
                        try:
                            x, y, z, qx, qy, qz, qw = (float(s) for s in v[1:8])
                        except ValueError:
                            continue
                        pose[gi].append((float(mt.group(1)), x, y, z, 2 * (qx * qz + qw * qy), 1 - 2 * (qx * qx + qy * qy)))
        except OSError as e:
            no_record(e.filename)
    return links, pose


def near_targets(run, tid):
    """[[(t, target, noticed)] for A, for B]: the enemy tid's brain's choice in each game's frames ("tg" in its "k":"f"
    lines, coop_check.c: each a player's net id as "L<id>" names it, -1 no one, -2 another actor), a sample for every
    frame (none written: -1, -1); [] for a game whose record has no "tg" line at all (made before that block)"""
    key = '"r' + tid + '":['
    out = [[], []]
    for gi, g in enumerate('AB'):
        any_tg, rows = False, []
        try:
            with open(os.path.join(run, g, 'check.jsonl'), encoding='utf-8', errors='replace') as f:
                for l in f:
                    if not l.startswith('{"k":"f"'):
                        continue
                    t = float(re.match(r'\{"k":"f","t":([\d.]+)', l).group(1))
                    j = l.find('"tg":{')
                    any_tg |= j >= 0
                    e = l.find('}', j) if j >= 0 else -1   # (the tg object holds arrays only: its first '}' closes it)
                    i = l.find(key, j, e) if j >= 0 and e > j else -1
                    if i >= 0:
                        a, b = l[i + len(key):l.index(']', i)].split(',')[:2]
                        rows.append((t, int(a), int(b)))
                    else:
                        rows.append((t, -1, -1))
        except OSError as e:
            no_record(e.filename)
        out[gi] = rows if any_tg else []
    return out


def near_at(series, t, tol=0.2):
    """the sample of a time-sorted series nearest t, within tol s; None if none"""
    if not series:
        return None
    i = bisect.bisect_left(series, (t,))
    best = min((j for j in (i - 1, i) if 0 <= j < len(series)), key=lambda j: abs(series[j][0] - t))
    return series[best] if abs(series[best][0] - t) <= tol else None


def face_deg(p, L):
    """the angle in degrees between the enemy sample p's facing and the line from it to the Link sample L (across)"""
    dx, dz = L[1] - p[1], L[3] - p[3]
    n = math.hypot(dx, dz) * math.hypot(p[4], p[5])
    return math.degrees(math.acos(max(-1.0, min(1.0, (p[4] * dx + p[5] * dz) / n)))) if n > 1e-6 else 180.0


OWN_AT = re.compile(r'coop: en: own: \S+ ([0-9a-f]{16})/\S+ epoch \d+ .*? at (\d{12,})\s*$')


def claims_of(run):
    """{sync id: the earliest stamped change of who runs it in either game's log, in s on the PC clock}: when the sync
    first took an enemy up (a holder child the game made asleep long before has its start here)"""
    out = {}
    for g in 'AB':
        try:
            with open(os.path.join(run, g, 'totk.log'), encoding='utf-8', errors='replace') as f:
                for l in f:
                    if 'coop: en: own: ' in l and ' epoch ' in l:
                        m = OWN_AT.search(l)
                        if m:
                            t = int(m.group(2)) / 1e9
                            if t < out.get(m.group(1), 1e30):
                                out[m.group(1)] = t
        except OSError as e:
            no_record(e.filename)
    return out


def frames_by_id(run):
    """([{sync id: [(t, x, y, z)]} of game A's frames, of B's], [{sync id: [(t, life)]} of A's snapshots, of B's]): every
    enemy the game has, run there or a copy ("r<id>" or a placed one's "p<hash>" in its "k":"f" lines, the same with "hp" in its "s"
    lines; keyed by the 16 digits)"""
    fr, hp = [{}, {}], [{}, {}]
    ent = re.compile(r'\["[rp]([0-9a-f]{16})",(-?[\d.]+),(-?[\d.]+),(-?[\d.]+),')   # (a placed one is "p<hash>", a made one "r<id>")
    for gi, g in enumerate('AB'):
        try:
            with open(os.path.join(run, g, 'check.jsonl'), encoding='utf-8', errors='replace') as f:
                for l in f:
                    if l.startswith('{"k":"f"'):
                        t = float(re.match(r'\{"k":"f","t":([\d.]+)', l).group(1))
                        for m in ent.finditer(l):
                            fr[gi].setdefault(m.group(1), []).append((t, float(m.group(2)), float(m.group(3)), float(m.group(4))))
                    elif l.startswith('{"k":"s"'):
                        try:
                            r = json.loads(l)
                        except ValueError:
                            continue
                        for a in r.get('a', []):
                            if str(a.get('id', ''))[:1] in ('r', 'p') and 'hp' in a:
                                hp[gi].setdefault(a['id'][1:], []).append((r['t'], a['hp']))
        except OSError as e:
            no_record(e.filename)
        for d in (fr[gi], hp[gi]):   # (in time order: near_at bisects them, and a product's first frame is the earliest)
            for xs in d.values():
                xs.sort()
    return fr, hp


def own_at(a, t):
    """whether the game ran the actor itself at t (its watcher lines say it; before the first, the first said)"""
    ot = a.get('own_t')
    if not ot:
        return a['own']
    o = ot[0][1]
    for t1, o1 in ot:
        if t1 > t:
            break
        o = o1
    return o


def ever_own(a):
    return a['own'] or any(o for _, o in a.get('own_t', []))


def main():
    run, setups, family, setup = sys.argv[1:5]
    p = setup_line(setups, family, setup)
    if not p:
        print(f"BEHAVIOURS: no setup '{setup}' for {family} in {setups}")
        return
    first = p[4].split(',')[0] if p[4] else family
    rows = rows_of(p[8])
    # (a height cell's stand, the setup's eleventh field stand:E:S_A:S_B: its rows not picked are said "not picked at h"
    # and counted apart from missing: a cell where the enemy could not act is a setup gap, not a sync miss, the lead)
    stand_h = None
    if len(p) > 10 and p[10].startswith('stand:'):
        sp3 = [[float(v) for v in x.split(',')] for x in p[10][6:].split(':')]
        stand_h = sp3[1][1] - sp3[0][1]
    judged = judge_of(run)   # (the step judge's lines, when this run's check.py has it)
    disagree = []
    games = [read_game(os.path.join(run, g, 'totk.log')) for g in 'AB']
    last_t = max(g[1] for g in games)
    fr = [frames_of(os.path.join(run, g, 'check.jsonl')) for g in 'AB']   # (each frame's places: the copy's own view)
    fts = [[t for t, _ in f] for f in fr]

    def thrown_id(gi, a, t):
        """the sync id of the actor a's Lifter let go within 1 s of t in game gi (its follow said its pointer)"""
        fi = [f for f in flight_info(a) if abs(f['t'] - t) <= 1.0]
        if not fi:
            return None
        o = games[gi][0].get(min(fi, key=lambda f: abs(f['t'] - t))['ptr'])
        return o['id'] if o and synced(o) else None

    def copy_flight(gi, aid, t0):
        """(moved across, rise) of actor aid's copy in the other game's frames from t0 - PRE_S to t0 + 1 + LAG_S"""
        tr = track(fr[1 - gi], fts[1 - gi], aid, t0 - PRE_S, t0 + 1.0 + LAG_S)
        if len(tr) < 2:
            return None
        p0 = tr[0][1]
        return (max(math.dist((p0[0], p0[2]), (p[0], p[2])) for _, p in tr), max(p[1] for _, p in tr) - p0[1])
    # (the toured enemy: the first prefix's, in whichever game ran it; its copy is the other game's actor of that id.
    # With a spawn list only the first spawn's own name counts, and only with a sync id: the arena's camp enemies share
    # its prefix, and records before the watcher said a changed id show them with id 0 in both games (watched before
    # the sync gave them one), so they were taken as the toured enemy and paired with no real copy: beh-e1b-one-hand's
    # Bokoblin rows were all "NO", the lead, 2026-11-25)
    sp_first = (p[2].split('+')[0].split('~')[0] if p[2] else '')
    def synced(a):
        return bool(a['id']) and a['id'].strip('0?') != ''
    owners = [(gi, ptr, a) for gi, g in enumerate(games) for ptr, a in g[0].items()
              if ever_own(a) and synced(a) and (a['name'] == sp_first if sp_first else a['name'].startswith(first))]
    copies = {}
    for gi, g in enumerate(games):
        for ptr, a in g[0].items():
            if synced(a):   # (any game's actor of that id: one run here some of the time is the copy the rest of it)
                copies.setdefault((gi, a['id']), a)
    void = []
    # (the setup itself: each equipment taken, each spawn made)
    for gi, g in enumerate(games):
        for nm, kind, r in g[2]:
            # (a "<holder>+<device>" setup: the slot holds the holder, the device being its fused attachment)
            held = any(e[1] == {0: 0, 7: 3, 8: 4}.get(kind, -1) and e[2] == nm.split('+')[0] for _, _, a in owners for e in a['eq'])
            print(f"  setup: {nm} given in {'AB'[gi]} by the create, kind {kind} (it answered {r}): {'held' if held else 'never in its slot'}")
            if not held:
                void.append(f"{nm} never in its slot")
    # (a "<holder>+<device>" item: the device seen fused on the toured enemy's item, on the game that ran it and on the
    # copy: coop_enemy_act_test.c en_test_behave's "equipment row N's attachment" lines. Only the toured enemy's lines count,
    # by its sync id through each game's address of it, and owner and copy must be the same enemy; the device is matched by
    # its full actor name, the setup's text after '+', e.g. SpObj_FlameThrower_A_01)
    toured = {a['id'] for _, _, a in owners}
    for it in [x for x in (p[3].split(';') if p[3] else []) if '+' in x]:
        dev = it.split('+', 1)[1].strip()
        seen = {}   # (sync id -> {(game, who)})
        for gi, g in enumerate('AB'):
            ids = {ptr: a['id'] for ptr, a in games[gi][0].items()}
            try:
                with open(os.path.join(run, g, 'totk.log'), encoding='utf-8', errors='replace') as f:
                    for l in f:
                        m = ATT_LINE.search(l)
                        if m and m.group(4) == dev and ids.get(m.group(2)) in toured:
                            seen.setdefault(ids[m.group(2)], set()).add((gi, m.group(3)))
            except OSError as e:
                no_record(e.filename)
        good = [i for i, s in seen.items() if {w for _, w in s} >= {'run here', 'a copy'}]
        where = '; '.join(f"{i}: " + ', '.join(f"{'AB'[gi]} {w}" for gi, w in sorted(s)) for i, s in seen.items())
        print(f"  setup: {dev} fused: {where or 'never seen on the toured enemy'}{'' if good else ' (not on one enemy as both its owner and its copy)'}")
        if not good:
            void.append(f"{dev} not seen fused on the toured enemy as both its owner and its copy")
    want_eq = [x for x in p[3].split(';') if x.strip()] if p[3] else []
    if want_eq and not any(g[2] for g in games):
        void.append('no equipment create was made')
    sp_names = [x for x in p[2].split('+') if x]
    made = {s for g in games for s, st in g[3] if st == 'queued'}
    for s in sp_names:
        if s not in made:
            void.append(f"spawn {s} not made")
    if not owners and sp_names:
        void.append(f"no {first}* watched as run by either game")
    held_names = sorted({e[2] for _, _, a in owners for e in a['eq'] if e[2] != '-'})
    print(f"Behaviour matrix: {family}, setup {setup} (rows from research enemy/behaviours.md, tools/coop/behaviour_setups.txt)")
    ho = max([len(a.get('own_t', [])) - 1 for _, _, a in owners] or [0])   # (each game logs every change: the most one game saw)
    print(f"  the toured enemy: {', '.join(sorted({a['name'] + ' ' + (a['id'] or '?') + ' run by ' + 'AB'[gi] for gi, _, a in owners})) or 'none'}{'; handed over %d times (each game judged while it ran it)' % ho if ho else ''}; held: {', '.join(held_names) or 'nothing'}")
    n = {'performed': 0, 'copy': 0, 'missing': 0, 'unproven': 0, 'notset': 0, 'nocopy': 0, 'na': 0, 'hand': 0, 'stood': 0, 'dist': 0, 'prop': 0}
    # (a missing window that began within 1 s of a change of owner is said "at a hand-over" and still counted as
    # missing: a cluster of them points at the hand-over, the lead, 2026-11-25)
    # (each change: when, and whether the old owner's world stood then (its audit says paused, loading or a menu within
    # 1 s): a hand-over on a paused offer leaves the old owner's copy with no AS_update while its world stands, so its
    # keys are missing there, moblin's finding, main adf81fdb7; such a window is "while the copy's game stood", a change
    # between two running games "at a hand-over", the lead, 2026-11-25)
    stood_t = []
    for gi, g in enumerate('AB'):
        try:
            with open(os.path.join(run, g, 'audit.jsonl'), encoding='utf-8', errors='replace') as fa:
                for la in fa:
                    if '"paused":1' in la or '"loading":1' in la or '"menu":1' in la:
                        mt = re.match(r'\{"t":([\d.]+)', la)
                        if mt:
                            stood_t.append((gi, float(mt.group(1))))
        except OSError as e:
            no_record(e.filename)
    changes = []
    for gi, _, a in owners:
        ot = a.get('own_t', [])
        for (t0c, o0), (tc, o1) in zip(ot, ot[1:]):
            if o0 and not o1:   # (this game gave it up: the old owner)
                changes.append((tc, any(sg == gi and abs(st - tc) <= HAND_S for sg, st in stood_t)))
    # (the place disturbed: another enemy, not one the setup watches, within DISTURB_M of the toured one. A window it
    # overlaps is "place disturbed" and not judged, neither shown nor missing: an enemy of the place can bring on or
    # cut off a move, as the first Depths arena's King Gleeok did, the lead, 2026-11-25. Whether it targeted a Link is
    # not read: no line says another enemy's target)
    tids = {a['id'] for _, _, a in owners}
    # (the setup's own: the toured enemy and the run-time spawns of its spawn list, ids with a zero top half; the place's
    # own enemies of the same names, placed with a full hash, disturb it as any other)
    sp_all = {x.split('~')[0] for x in sp_names}
    watched = tids | {a['id'] for g in games for a in g[0].values() if synced(a) and a['id'].startswith('00000000') and a['name'] in sp_all}
    dist_t = []
    names = {i: n for g in games for i, n in g[4].get('names', {}).items()}
    # (nor the toured enemy's own parts: a Talus's four arm actors, Enemy_Golem_{Upper,Lower}_Arm_{L,R}, stand at its
    # body and are thrown at the Link, and they disturbed every window of build/beh-t2b-arm-bomb-far, its throws left
    # "not judged". A part is a name of the toured enemy's family, Enemy_<Family>_..., with the parts' marks the sync's
    # spawn sync uses for part actors (coop_enemy.h en_talus_body, coop_enemy_spawn_synced))
    fams = {'_'.join(a['name'].split('_')[:2]) + '_' for _, _, a in owners if a.get('name', '').startswith('Enemy_')}
    PART = ('_Arm_', 'WeakPoint', 'Weakpoint', 'Dummy', 'Bullet')

    def own_part(n):
        return any(n.startswith(f) for f in fams) and any(p in n for p in PART)
    # (nor what the toured enemy made: its children by relation, each game's create record "by":"rel:<its id>" with
    # the child's key "rk" (the sync's id 00000000<rk>, coop_spawn.c), and any enemy first seen within SUMMON_S of the
    # start of one of its summons and within DISTURB_M of it. A Wizzrobe's summoned Keese disturbed both its Summon
    # and its LargeAttack in build/beh-night-wizzrobe-summon, so a summon could never be judged, the lead, 2026-11-26)
    kids = {}   # (child id: its key, or how it was taken for the summon's product)
    for g in 'AB':
        try:
            with open(os.path.join(run, g, 'check.jsonl'), encoding='utf-8', errors='replace') as fc:
                for lc in fc:
                    if '"by":"rel:' in lc:
                        mb, mr = KID_BY.search(lc), KID_RK.search(lc)
                        if mb and mr and mb.group(1) in tids:
                            kids['00000000' + mr.group(1)] = mr.group(1)
                            mn = re.match(r'\{"k":"mk[a-z]*","t":[\d.]+,"n":"([^"]+)"', lc)   # (its name from its own create record, the sync's lines aside)
                            if mn and not names.get('00000000' + mr.group(1)):
                                names['00000000' + mr.group(1)] = mn.group(1)
        except OSError as e:
            no_record(e.filename)
    # (a summon row, "v<N>&child[:<kind>,...]": its products, from both games' frames (frames_by_id, made and placed
    # ids). A child by relation is a product of each summon it stands in a frame after: a Wizzrobe's Keese stood as its
    # holder child, asleep, from the Wizzrobe's make on, and the summon woke it; its start is the sync's first stamped
    # claim of it (claims_of) when the log has one, else the summon's. One with no relation only when it is of a kind
    # the row names, made at run time (a sync id with a zero top half: a camp's own Keese is placed, "p<hash>"), and its
    # first frame in either game, within SUMMON_S of the summon, stands within SUMMON_NEAR_M of the summoner at that
    # moment (the lead's reviews of 6dda519b2 and 0e4f0623d: a camp enemy that wandered in was taken as the product)
    sum_rows = [r for r in rows if r['link'].startswith('child') and r['key'].startswith('v')]
    sum_t = sorted(t0 for r in sum_rows for _, _, a in owners for t0, _, v in a['verbs'] if v == int(r['key'][1:]))
    sum_kinds = tuple(x for r in sum_rows for x in r['link'].partition(':')[2].split(',') if x)
    claim_t = claims_of(run) if sum_rows else {}
    sframes = frames_by_id(run) if sum_rows else ([{}, {}], [{}, {}])
    first_fr = {}
    for fr in sframes[0]:
        for i, xs in fr.items():
            if xs and (i not in first_fr or xs[0][0] < first_fr[i][0]):
                first_fr[i] = xs[0]
    for i, first in first_fr.items():
        if i in kids or i in tids or not sum_kinds or not i.startswith('00000000') or not names.get(i, '').startswith(sum_kinds):
            continue
        st = [s for s in sum_t if s - 0.5 <= first[0] <= s + SUMMON_S]
        sp = [p for p in (near_at(fr.get(t, []), first[0], 0.5) for fr in sframes[0] for t in tids) if p]
        if st and sp and math.dist(first[1:4], sp[0][1:4]) <= SUMMON_NEAR_M:
            kids[i] = '(a %s made at run time, first framed %.1f m from its summoner %.1f s after its summon)' % (names[i], math.dist(first[1:4], sp[0][1:4]), first[0] - st[0])
    if kids:
        print(f"  its own made enemies (left out of the place's): {', '.join(sorted(names.get(i, '?') + ' ' + i + (' key ' + k if not k.startswith('(') else ' ' + k) for i, k in kids.items()))}")
    watched |= set(kids)
    for g in games:
        ps = g[4].get('pos', {})
        tour = sorted(x for i in tids for x in ps.get(i, []))
        if not tour:
            continue
        for i, xs in ps.items():
            if i in watched or i.strip('0') == '' or not names.get(i, '').startswith('Enemy_') or own_part(names.get(i, '')):
                continue   # (an enemy only: the sync's pos lines carry its animals and insects as well)
            for t, x, y, z in xs:
                k = min(range(len(tour)), key=lambda j: abs(tour[j][0] - t))
                if abs(tour[k][0] - t) <= 1.5 and math.dist((x, y, z), tour[k][1:]) <= DISTURB_M:
                    dist_t.append((t, i))
    dist_ids = sorted({f"{names.get(i, '?')} {i}" for _, i in dist_t})
    print(f"  the place: {'disturbed: ' + ', '.join(dist_ids) + ' within %.0f m of the toured enemy, %d samples from %.1f to %.1f' % (DISTURB_M, len(dist_t), min(t for t, _ in dist_t), max(t for t, _ in dist_t)) if dist_t else 'no other enemy within %.0f m of the toured one' % DISTURB_M} (whether one targeted a Link is not read)")

    def disturbed(t0, t1):
        return any(t0 - 1.0 <= t <= t1 + 1.0 for t, _ in dist_t)

    nrun = sum(1 for _, sd in changes if not sd)
    print(f"  hand-overs: {len(changes)} said by the old owners, {nrun} between two running games, {len(changes) - nrun} while the old owner's game stood")

    def at_handover(t):
        """'' none near; 'stood' a change while the old owner's world stood; 'running' between two running games"""
        near = [sd for c, sd in changes if t is not None and abs(t - c) <= HAND_S]
        return '' if not near else 'stood' if any(near) else 'running'
    for r in rows:
        k = r['key']
        if k.startswith('-'):
            n['notset'] += 1
            print(f"  {r['label']}: not set up ({k[1:]})")
            continue
        if k == 'nearer':   # (the target to the nearer Link: judged by facing, frame by frame, both games' own frames)
            # (the sync's target lines, "en: two: ... turns from player" and the copies' "target slot 0 filled with",
            # carry no time, so the owner's turn is read from its facing: each swap of the nearer Link (NEAR_MARGIN_M,
            # held NEAR_HOLD_S), the owner game's enemy facing the new one within FACE_DEG inside NEAR_S, held
            # FACE_HOLD_S; on the copy, the other game's copy facing it too within the step judge's window (PRE_S, LAG_S).
            # build/beh-night-bokoblin-swap-nearer had no row of its purpose, the lead, 2026-11-26)
            tid = next((a['id'] for _, _, a in owners if a.get('id')), None)
            links, pose = near_frames(run, tid) if tid else ({1: [], 2: []}, [[], []])
            own_g = [(gi, a) for gi, _, a in owners]

            def owner_g(t):
                return next((gi for gi, a in own_g if own_at(a, t)), None)
            ta = max(pose[0][0][0], pose[1][0][0]) if pose[0] and pose[1] else 0
            tb = min(pose[0][-1][0], pose[1][-1][0]) if pose[0] and pose[1] else 0
            ts = [x / 4 for x in range(int(ta * 4) + 1, int(tb * 4))] if tb > ta else []   # (every 0.25 s while both games show it)
            side = []   # (t, the nearer Link with the margin, or 0 within it)
            for t in ts:
                og = owner_g(t)
                p = near_at(pose[og], t) if og is not None else None
                L1, L2 = near_at(links[1], t), near_at(links[2], t)
                if p and L1 and L2:
                    d1, d2 = math.dist(p[1:4], L1[1:]), math.dist(p[1:4], L2[1:])
                    side.append((t, 1 if d1 + NEAR_MARGIN_M <= d2 else 2 if d2 + NEAR_MARGIN_M <= d1 else 0))
                    if len(side) == 1:   # (the side it starts on: the plainly nearer one, its fight's first target)
                        first = 1 if d1 <= d2 else 2
            swaps, cur, since = [], (first if side else 0), None
            for t, s in side:   # (a side held NEAR_HOLD_S, after another held side: a swap at its start)
                if s and s != cur:
                    if since is None or since[1] != s:
                        since = (t, s)
                    if t - since[0] >= NEAR_HOLD_S:
                        if cur:
                            swaps.append(since)
                        cur, since = s, None
                elif s == cur:
                    since = None
            if not swaps:
                n['unproven'] += 1
                print(f"  {r['label']}: setup unproven (the nearer Link never changed by {NEAR_MARGIN_M:.0f} m or more for {NEAR_HOLD_S:.0f} s or more{'' if tid and pose[0] and pose[1] else '; no frames of the toured enemy in both games'})")
                continue
            # (the owner's turn is a change of its brain's choice, not a facing: the copy's facing comes from its owner's
            # pose sync whatever its own target slot holds, and a walk or an attack's aim can face a Link too, the lead's
            # review of db445d9f7. So: performed, each swap where the game running it names the newly nearer player in
            # its battle target, slot 0 ("tg", coop_check.c; slot 6, the noticed one, a copy takes from its owner) within NEAR_TURN_S of the swap, having named the other one
            # before it; on the copy, the other game's copy names that player within the step window (PRE_S before to
            # LAG_S after the owner's change, not before it already), and its facing comes onto that Link within the
            # step window of its owner's facing doing so, if the owner's does within NEAR_S. All times on the PC clock)
            tgs = near_targets(run, tid) if tid else [[], []]
            if not (tgs[0] and tgs[1]):   # (counted with the unproven: nothing says the owner turned)
                n['unproven'] += 1
                print(f"  {r['label']}: not judged (the record has no target lines, \"tg\" in its frames, in {' and '.join(g for g, s in zip('AB', tgs) if not s) or 'either game'}: made by an exe before them)")
                continue

            def names_at(g, t, who, tol=0.05):   # (the battle target, slot 0: the brain's own choice. Slot 6, the noticed one,
                # is written on a copy from its owner's by noticed_hold whatever its brain chose, the lead's review of 27a58111e)
                s = near_at(tgs[g], t, tol)
                return bool(s) and s[1] == who

            def face_on(p, L, O):
                return p and L and O and face_deg(p, L) <= FACE_DEG < face_deg(p, O)
            done, missed = [], []
            for t0, who in swaps:
                other = 2 if who == 1 else 1
                turn = None
                cands = sorted(set(round(x[0], 3) for x in tgs[0] + tgs[1] if t0 <= x[0] <= t0 + NEAR_TURN_S))
                prev = None
                for t in cands:
                    og = owner_g(t)
                    if og is None:
                        continue
                    if names_at(og, t, who):
                        if prev is not None and prev[1] and not names_at(prev[0], prev[2], who):
                            turn = (t, og)
                        break
                    prev = (og, names_at(og, t, other), t)
                if not turn:
                    continue
                tt, og = turn
                cg = 1 - og
                cn = [x[0] for x in tgs[cg] if x[0] >= t0 and x[1] == who]
                tgt_ok = bool(cn) and tt - PRE_S <= cn[0] <= tt + LAG_S
                ft = next((t for t in [tt + i * 0.05 for i in range(int(NEAR_S / 0.05))]
                           if face_on(near_at(pose[og], t), near_at(links[who], t), near_at(links[other], t))), None)
                if ft is None:
                    face = 'its owner never faced it'
                else:
                    cf = next((t for t in [ft - 1.0 + i * 0.05 for i in range(int((1.0 + LAG_S + 0.5) / 0.05))]
                               if face_on(near_at(pose[cg], t), near_at(links[who], t), near_at(links[other], t))), None)
                    face = 'yes' if cf is not None and ft - PRE_S <= cf <= ft + LAG_S else ('already' if cf is not None and cf < ft - PRE_S else 'no')
                done.append((t0, who, tt, og, tgt_ok, face))
                if not tgt_ok or face in ('no', 'already'):
                    missed.append(done[-1])
            if not done:
                n['unproven'] += 1
                print(f"  {r['label']}: setup unproven (the owner never turned: {len(swaps)} swaps of the nearer Link, first at {swaps[0][0]:.1f} to player {swaps[0][1]}, its battle target (slot 0) never changed to that player within {NEAR_TURN_S:.0f} s)")
                continue
            n['performed'] += 1
            say = f"{len(done)} of {len(swaps)} swaps turned to (first at {done[0][0]:.1f} to player {done[0][1]}, its battle target changed {done[0][2] - done[0][0]:.1f} s later in {'AB'[done[0][3]]})"
            if missed:
                m0 = missed[0]
                print(f"  {r['label']}: performed {say}; on the copy: NO ({len(missed)} of {len(done)}: first at {m0[2]:.1f}, player {m0[1]}, the copy in {'AB'[1 - m0[3]]}: "
                      + ', '.join(x for x in ("its battle target (slot 0) did not name that player within %.1f s before to %.1f s after its owner's" % (PRE_S, LAG_S) if not m0[4] else '',
                                             "its facing did not follow its owner's" if m0[5] == 'no' else "it faced that Link before its owner did" if m0[5] == 'already' else '') if x) + ')')
            else:
                n['copy'] += 1
                nf = sum(1 for d in done if d[5] != 'yes')
                print(f"  {r['label']}: performed {say}; on the copy: yes (its battle target named that player in all {len(done)}, its facing followed in {len(done) - nf}{'; facing not judged in %d: its owner never faced it' % nf if nf else ''})")
            continue
        if k.startswith('noticed:'):   # ("noticed:<m>": the toured enemy first noticed a Link beyond <m> across)
            # (a Lynel draws its bow, not its weapon, when its first target is more than 35 m off across (ToArms [2]
            # LynelFarDrawnBow, research enemy/behaviours-data/Enemy_Lynel_Middle.bsa.txt); a run where it never noticed a
            # Link that far is a setup gap, not a sync miss, the lead, 2026-11-26. The first frame, in the game running it,
            # whose "tg" names a player in its battle target (slot 0) or its noticed one (slot 6); the across distance from
            # its own frame to that Link's own place)
            far_m = float(k.split(':')[1])
            tid = next((a['id'] for _, _, a in owners if a.get('id')), None)
            tgs = near_targets(run, tid) if tid else [[], []]
            links, pose = near_frames(run, tid) if tid else ({1: [], 2: []}, [[], []])
            if not (tgs[0] or tgs[1]):
                n['unproven'] += 1
                print(f"  {r['label']}: not judged (the record has no target lines, \"tg\" in its frames: made by an exe before them)")
                continue
            hit = None
            for gi, _, a in owners:
                for t, t0s, t6 in tgs[gi]:
                    who = t0s if t0s in (1, 2) else t6 if t6 in (1, 2) else 0
                    if who and own_at(a, t) and (hit is None or t < hit[0]):
                        hit = (t, gi, who)
                        break
            if hit is None:
                n['unproven'] += 1
                print(f"  {r['label']}: setup unproven: not noticed beyond {far_m:.0f} m (it named no Link as its target or noticed one in the run)")
                continue
            t, gi, who = hit
            p, L = near_at(pose[gi], t, 0.5), near_at(links[who], t, 0.5)
            d = math.hypot(L[1] - p[1], L[3] - p[3]) if p and L else None
            if d is None:
                n['unproven'] += 1
                print(f"  {r['label']}: not judged (it noticed player {who} first at {t:.1f} in {'AB'[gi]}, no place of it or that Link then)")
            elif d < far_m:
                n['unproven'] += 1
                print(f"  {r['label']}: setup unproven: not noticed beyond {far_m:.0f} m (it noticed player {who} first at {t:.1f} in {'AB'[gi]}, {d:.1f} m across)")
            else:
                n['performed'] += 1
                n['na'] += 1
                print(f"  {r['label']}: performed (it noticed player {who} first at {t:.1f} in {'AB'[gi]}, {d:.1f} m across); on the copy: not applicable (the owner's choice)")
            continue
        wins = []   # (game, t0, t1, actor) of each time the row's move ran long enough
        tgt_slot = int(k[3:]) if k.startswith('tgt') else -1
        if k.startswith('@'):   # (a partner's row, "@<prefix>:as<command>": its own AS command played 0.2 s or more)
            pp, _, cmd = k[1:].partition(':as')
            for gi, g in enumerate(games):
                for ptr, a in g[0].items():
                    if ever_own(a) and synced(a) and a['name'].startswith(pp):   # (with a sync id only: see the toured enemy above)
                        for i, (t, c) in enumerate(a['as']):
                            t1 = a['as'][i + 1][0] if i + 1 < len(a['as']) else last_t
                            if c == cmd and t1 - t >= 0.2 and own_at(a, t):
                                wins.append((gi, t, t1, dict(a, ptr=ptr)))
        if k == 'eat':   # (the food's death request with cause 6, Eaten: research enemy R75 point 2)
            for gi, g in enumerate(games):
                wins += [(gi, t, t + 1.0, {'id': None, 'name': nm, 'ptr': ap, 'as': []}) for t, cause, nm, ap, _ in g[4]['deaths'] if cause == 6]
        if k == 'thrown':
            for gi, g in enumerate(games):
                for ptr, a in g[0].items():
                    if ever_own(a):
                        wins += [(gi, t, t + 1.0, a) for t, ly in a['layer'] if ly == 0x10 and own_at(a, t)]
                        wins += [(gi, tr, tr + 1.0, a) for tr, _, l10, _ in flights(a) if l10 and own_at(a, tr)]   # (the let-go actor's own layer)
                        # (or its arc: across FLY_M and up RISE_M within its second, the sign for a thrown character)
                        wins += [(gi, f['t'], f['t'] + 1.0, a) for f in flight_info(a)
                                 if f['moved'] >= FLY_M and f['rise'] >= RISE_M and own_at(a, f['t'])]
        for gi, _, a in (owners if not k.startswith('@') and k != 'eat' else []):
            if tgt_slot >= 0:   # (the owner's target table took an actor in that slot: the search chose its target)
                wins += [(gi, t, t, a) for t, sl, ty, _ in a.get('tgt', []) if sl == tgt_slot and ty == 2]
            elif k.startswith('s') and ':' in k:
                v, s = (int(x) for x in k[1:].split(':'))
                for t0, t1, seq, bv, sts in a['picks']:
                    dur = (t1 if t1 is not None else last_t) - t0
                    if seq == s and bv == v and (dur >= PERF_S or sts == 2):
                        wins.append((gi, t0, t1 if t1 is not None else last_t, a))
            elif k.startswith('v'):
                vb = 1000 + int(k[3:]) if k.startswith('v1:') else int(k[1:])
                for t0, t1, v in a['verbs']:
                    dur = (t1 if t1 is not None else last_t) - t0
                    if v == vb and dur >= PERF_S:
                        wins.append((gi, t0, t1 if t1 is not None else last_t, a))
            elif k == 'lift':   # (held an actor: from state 3 to its next change)
                for i, (t, st) in enumerate(a['lift']):
                    if st == 3:
                        t1 = a['lift'][i + 1][0] if i + 1 < len(a['lift']) else last_t
                        wins.append((gi, t, t1, a))
            elif k == 'throw':   # (released as a throw: the release's word 2 or 3, or the let-go actor moving FLY_M within 1 s)
                for t, how in a['rel']:
                    if how in (2, 3):
                        wins.append((gi, t, t + 1.0, a))
                wins += [(gi, tr, tr + 1.0, a) for tr, mv, _, _ in flights(a) if mv >= FLY_M and own_at(a, tr)]
            elif k.startswith('eq'):
                s = int(k[2:])
                if a.get('rows'):   # (held = the row valid; whether it was ever drawn, said beside it)
                    wins += [(gi, t, t, a) for t, sl, ok, _ in a['rows'] if sl == s and ok and own_at(a, t)][:1]
                else:
                    for t, sl, new in a['eq']:
                        if sl == s and new != '-' and own_at(a, t):
                            wins.append((gi, t, t, a))
        if k in ('throw', 'thrown') and wins:   # (one release can give both a word and a flight: in time order, one per second)
            ws, wins = sorted(wins, key=lambda w: w[1]), []
            for w in ws:
                if not wins or w[0] != wins[-1][0] or w[3] is not wins[-1][3] or w[1] - wins[-1][1] >= 1.0:
                    wins.append(w)
        if wins and k.startswith('eq') and wins[0][3].get('rows'):
            s = int(k[2:])
            drawn = [t for t, sl, ok, ih in wins[0][3]['rows'] if sl == s and ok and ih]
            r['label'] += f" (drawn: {'yes, first at %.1f' % drawn[0] if drawn else 'NO, held in its row but never in hand'})"
        if not wins:
            why = ''
            if r.get('link', '').startswith('tgt'):   # (the pick row's target slot: never chosen, or chosen and the behaviour never ran)
                ls = int(r['link'][3:])
                ch = [t for _, _, a in owners for t, sl, ty, _ in a.get('tgt', []) if sl == ls and ty == 2]
                logged = any(a.get('tgt') for _, _, a in owners)
                why = (f"; its target was chosen (slot {ls} taken first at {min(ch):.1f}), the behaviour never ran" if ch
                       else f"; its target was never chosen (slot {ls} never took an actor)" if logged else '; the target table was not logged')
            if tgt_slot == 2:   # (the Sub search's candidates: a weapon never flagged is "not a candidate")
                cl = [c for _, _, a in owners for c in a.get('cand', [])]
                why += ("; candidate list never logged" if not cl else
                        "; setup unproven: not a candidate (no entry with flag bit 2; last list: %d entries:%s)" % (cl[-1][1], ' ' + cl[-1][2] if cl[-1][2] else '')
                        if not any('(candidate)' in c[2] for c in cl) else "; a candidate was listed, the range check never passed")
            if k.startswith('@'):   # (a partner's command never played 0.2 s: what was done to it never brought it on)
                n['unproven'] += 1
                print(f"  {r['label']}: setup unproven (the partner never played it 0.2 s or more){why}")
                continue
            if r['unproven']:
                n['unproven'] += 1
                print(f"  {r['label']}: setup unproven (not picked in {last_t and 'the run' or 'no logged time'}; its partner or object may not be one the enemy's search takes){why}")
            elif stand_h is not None:
                n['unproven'] += 1
                print(f"  {r['label']}: not picked at h {stand_h:+.0f} (the stand cell){why}")
            else:
                n['missing'] += 1
                print(f"  {r['label']}: missing (not picked){why}")
            continue
        n['performed'] += 1
        if r['link'].startswith('child') and k.startswith('v'):
            # (a summon, "v<N>&child[:<kind>,...]": judged on what it made, not on the summoner's clip. Its products (kids,
            # above) of each window: a child by relation that stands in a frame of either game after its start (its claim
            # when that falls in the window, else the window's start; one claimed outside it is no product of it), one
            # with no relation whose first frame falls in the window. Each must stand in both games' own frames after its
            # start, at one place (SUMMON_PLACE_M at the median of their frames at the same PC time), and alive in both
            # games' snapshots; in one game only, or dead in one, it is a miss; alive but never sampled after its start
            # is not judged. None made at all is the owner's summon making nothing, not a copy's miss)
            fr, hp = sframes
            pstart = {}
            for _, w0, _, _ in wins:
                for i, kk in kids.items():
                    # (a child by relation too must be of a kind the row names, and starts at its claim, or with no
                    # claim line at its first frame, within the window: with the summon's own start it was a product of
                    # every summon window, the lead's review of ab85b9c38)
                    if sum_kinds and not names.get(i, '').startswith(sum_kinds):
                        continue
                    c0 = None if kk.startswith('(') else claim_t.get(i)
                    s0 = c0 if c0 is not None else (first_fr[i][0] if i in first_fr else None)
                    if s0 is not None and not w0 - 0.5 <= s0 <= w0 + SUMMON_S:
                        s0 = None
                    if s0 is not None and any(x[0] >= s0 for g in (0, 1) for x in fr[g].get(i, [])):
                        pstart.setdefault(i, s0)
            prods = sorted(pstart)
            gi, t0 = wins[0][0], wins[0][1]
            head = f"  {r['label']}: performed {len(wins)}x (first in {'AB'[gi]} at {t0:.1f}); on the copy: "
            if not prods:
                n['nocopy'] += 1
                print(head + f"not judged (the owner's summon made nothing: no enemy of its own in either game's frames within {SUMMON_S:.0f} s of it)")
                continue
            desc = lambda i: f"{names.get(i, '?')} {i}{' key ' + kids[i] if not kids[i].startswith('(') else ' ' + kids[i]}"
            bad, unsampled = [], []
            for i in prods:
                ct = pstart[i]
                inn = [bool([x for x in fr[g].get(i, []) if x[0] >= ct]) for g in (0, 1)]
                if not all(inn):
                    bad.append(f"summoned enemy in one game only: {desc(i)} in {'A' if inn[0] else 'B'} only")
                    continue
                fb = [x for x in fr[1].get(i, []) if x[0] >= ct]
                ds = sorted(math.dist(p[1:4], q[1:4]) for p in fr[0][i] if p[0] >= ct for q in [near_at(fb, p[0], 0.05)] if q)
                med = ds[len(ds) // 2] if ds else None
                if med is None:
                    bad.append(f"{desc(i)}: no frame of it at the same time in both games")
                elif med > SUMMON_PLACE_M:
                    bad.append(f"{desc(i)}: its two games' places {med:.1f} m apart at the median")
                for g in (0, 1):
                    hs = [h for t, h in hp[g].get(i, []) if t >= ct]
                    if not hs:
                        unsampled.append(f"{desc(i)}: alive not sampled in game {'AB'[g]}")
                    elif not any(h > 0 for h in hs):
                        bad.append(f"{desc(i)}: dead in game {'AB'[g]}'s snapshots")
            if bad:
                print(head + 'NO (' + '; '.join(bad) + ')')
            elif unsampled:
                n['nocopy'] += 1
                print(head + 'not judged (' + '; '.join(unsampled) + '; in both games at one place)')
            else:
                n['copy'] += 1
                print(head + f"yes (summoned {', '.join(desc(i) for i in prods)} in both games, at one place and alive)")
            continue
        if k == 'thrown':   # (any watched actor run here whose body went to layer 0x10; shown when its copy's did too)
            pass
        clean = [w for w in wins if not disturbed(w[1], w[2])]
        if dist_t and not clean:
            n['dist'] += 1
            print(f"  {r['label']}: performed {len(wins)}x (first in {'AB'[wins[0][0]]} at {wins[0][1]:.1f}); on the copy: not judged (place disturbed: every window had another enemy within {DISTURB_M:.0f} m)")
            continue
        if len(clean) < len(wins):
            wins = clean   # (the windows the place left alone; the rest said beside the row)
            r['label'] += f" ({len(wins)} windows the place left alone judged)"
        gi, t0, t1, a = wins[0]
        if tgt_slot >= 0:   # (the owner's own choice: its brain's table, not a thing the copy shows)
            n['na'] += 1
            aid = [x for x in a['tgt'] if x[1] == tgt_slot and x[2] == 2][0][3]
            print(f"  {r['label']}: performed {len(wins)}x (first in {'AB'[gi]} at {t0:.1f}, actor id {aid}); on the copy: not applicable (the owner's choice)")
            continue
        if k == 'eat':   # (the food's death on the copy: the other game's request of cause 6 on the same name within 3 s)
            od = [d for d in games[1 - gi][4]['deaths'] if d[1] == 6 and d[2] == a['name'] and abs(d[0] - t0) <= 3.0]
            if od:
                n['copy'] += 1
            print(f"  {r['label']}: performed {len(wins)}x ({a['name']} in {'AB'[gi]} at {t0:.1f}); on the copy: {'yes' if od else 'NO (no cause-6 request on ' + a['name'] + ' in ' + 'AB'[1 - gi] + ' within 3 s)'}")
            continue
        cp = copies.get((1 - gi, a['id']))
        if not cp:
            n['nocopy'] += 1
            print(f"  {r['label']}: performed {len(wins)}x (first in {'AB'[gi]} at {t0:.1f}, {t1 - t0:.2f} s); on the copy: not judged (game {'AB'[1 - gi]} logged no copy of {a['id']})")
            continue
        if k in ('throw', 'thrown'):
            # (every window, each on the copy game's own frames (check.jsonl) of the let-go actor's copy: moved FLY_M
            # across within the release's second (a throw), and for "flew" rose RISE_M too. The copy's Lifter never
            # holds while it only plays Lift, so a follow there says nothing: beh-p4b-unarmed-bokoblin's copy followed
            # nothing in any window, and the old judge took A's own throw at 107141.9 for the copy of B's at 107131.0)
            per = []
            for wgi, w0, w1, wa in wins:
                tid = thrown_id(wgi, wa, w0) or (wa['id'] if k == 'thrown' and not wa.get('lift') and synced(wa) else None)
                per.append(copy_flight(wgi, tid, w0) if tid else None)
            jd = [x for x in per if x is not None]
            if not jd:
                n['nocopy'] += 1
                pr = sorted({nm for _, w0, _, wa in wins for nm in let_go_props(wa, w0)})
                print(f"  {r['label']}: performed {len(wins)}x (first in {'AB'[gi]} at {t0:.1f}); on the copy: not judged ("
                      + (f"{PROP_NOT_REC}; let go: {', '.join(pr)})" if pr else "no let-go actor's copy in the other game's frames)"))
                if pr:
                    n['prop'] += 1
                continue
            if len(jd) < len(per):
                r['label'] += f" ({len(jd)} of {len(per)} windows judged: the rest had no let-go actor's copy in the frames)"
            bad = [i for i, x in enumerate(per) if x is not None and (x[0] < FLY_M or (k == 'thrown' and x[1] < RISE_M))]
            ok = not bad
            r['label'] += f" (the copy: {min(x[0] for x in jd):.1f} to {max(x[0] for x in jd):.1f} m across, up {min(x[1] for x in jd):.1f} to {max(x[1] for x in jd):.1f} m)"
            miss = [] if ok else [f"its copy's let-go actor not {'thrown' if k == 'throw' else 'in an arc'} in {len(bad)} of {len(jd)} windows (first at {wins[bad[0]][1]:.1f}: {per[bad[0]][0]:.1f} m across, up {per[bad[0]][1]:.1f} m)"]
        elif k.startswith('eq'):
            s = int(k[2:])
            ok = (any(sl == s and v for _, sl, v, _ in cp['rows']) if cp.get('rows')
                  else any(sl == s and new != '-' for _, sl, new in cp['eq']))
            miss = [] if ok else [f'row {s} valid']
        else:
            own_cmds = sorted({c for t, c in a['as'] if t0 <= t <= t1 and c != '-'})
            if not own_cmds:   # (the move's own clip began before the window: the owner's command at the window's start)
                before = [c for t, c in a['as'] if t <= t0 and c != '-']
                own_cmds = before[-1:]
            cp_cmds = {c for t, c in cp['as'] if t0 - PRE_S <= t <= t1 + LAG_S}
            if not cp_cmds:   # (the copy's command held from before the window)
                before = [c for t, c in cp['as'] if t <= t0 - PRE_S]
                cp_cmds = set(before[-1:])
            miss = [c for c in own_cmds if c not in cp_cmds]
        # (a sequence row: the step judge's verdict over its own-pick windows in either game decides; the AS check beside
        # it as a second opinion, a disagreement listed. Other rows have no window of the judge's: the AS check alone)
        jv = ''
        js = []
        if k.startswith('s') and ':' in k and judged:
            v, s = (int(x) for x in k[1:].split(':'))
            # (only the toured enemy's own windows: the judge's step is said for an actor, and the other game's own picks
            # of that sequence are the arena's camp enemies, not the toured one)
            ops = {('AB'[gi], ptr) for gi, ptr, _ in owners}
            js = [j for j in judged if j[1] == f'own pick seq {s} of brain verb {v}' and j[2] in ('yes', 'no')
                  and (j[0], games['AB'.index(j[0])][4]['steps'].get(j[4])) in ops]
        elif k.startswith('@') and judged:   # (a partner's AS windows: the judge's steps said for that actor)
            cmd = k.partition(':as')[2]
            ptrs = {('AB'[w[0]], w[3].get('ptr')) for w in wins}
            js = [j for j in judged if j[1] == f'AS {cmd}' and j[2] in ('yes', 'no')
                  and (j[0], games['AB'.index(j[0])][4]['steps'].get(j[4])) in ptrs]
        if js and dist_t:   # (the judge's windows the place disturbed are left out, as the row's own are)
            js = [j for j in js if not disturbed(*(games['AB'.index(j[0])][4].get('step_t', {}).get(j[4], -1e9),) * 2)]
        if js:
            nos = [j for j in js if j[2] == 'no']
            kinds = [at_handover(games['AB'.index(j[0])][4].get('step_t', {}).get(j[4])) for j in nos]
            hn, sn = kinds.count('running'), kinds.count('stood')
            jv = (f"NO, missing {nos[0][3]} ({len(nos)} of {len(js)} windows{', %d of them at a hand-over' % hn if hn else ''}{', %d of them while the copy' % sn + chr(39) + 's game stood' if sn else ''})" if nos
                  else f"yes ({len(js)} windows)")
            n['hand'] += hn
            n['stood'] += sn
            if bool(nos) != bool(miss):
                disagree.append(f"{r['label']}: the step judge {'NO' if nos else 'yes'}, the AS check {'NO' if miss else 'yes'}")
        ok = not miss and not jv.startswith('NO')
        hk = at_handover(t0) if miss else ''
        ah = ' (at a hand-over)' if hk == 'running' else " (while the copy's game stood)" if hk == 'stood' else ''
        if hk:
            n['hand' if hk == 'running' else 'stood'] += 1
        say = (f"the step judge {jv}; the AS check {'NO, missing ' + str(miss) + ah if miss else 'yes'}" if jv
               else (f"the AS check NO, missing {miss}{ah}" if miss else 'the AS check yes'))
        if ok:
            n['copy'] += 1
        hs = sorted(w[3].get('pick_h', {}).get(w[1]) for w in wins if w[3].get('pick_h', {}).get(w[1]))
        hw = (f", at h {min(h for _, h in hs):+.1f} to {max(h for _, h in hs):+.1f} m, {min(d for d, _ in hs):.1f} to {max(d for d, _ in hs):.1f} m across" if hs else '')
        print(f"  {r['label']}: performed {len(wins)}x (first in {'AB'[gi]} at {t0:.1f}, {t1 - t0:.2f} s{hw}); on the copy: {'yes' if ok else 'NO'} ({say})")
    # (held on the copy: each hold of the toured enemy's Lifter (state 3, in the game that ran it) from its start to the
    # throw's first HOLD_AFTER_S, frame by frame: the held actor's place less the lifter's in the owner's game, and the
    # same of their copies in the copy game's nearest frame. The copy's lifter does not hold (its Lifter stays out of
    # state 3 while it plays Lift), so its held actor is placed by its own stream: a lag shows as a drift from the hand,
    # the lead, 2026-11-25. Each hold "yes" when the difference's p90 is within HOLD_M)
    wl = [world_of(os.path.join(run, g, 'check.jsonl')) for g in 'AB']
    nh = {'yes': 0, 'no': 0, 'none': 0}
    for gi, _, a in owners:
        for i, (t3, st) in enumerate(a['lift']):
            if st != 3 or not own_at(a, t3):
                continue
            tr = a['lift'][i + 1][0] if i + 1 < len(a['lift']) else last_t
            hid, mid = thrown_id(gi, a, tr), a['id']
            if not hid:
                nh['none'] += 1
                pr = let_go_props(a, tr)
                print(f"  held on the copy: hold in {'AB'[gi]} {t3:.1f} to {tr:.1f}: not judged ("
                      + (f"{PROP_NOT_REC}; held: {', '.join(pr)})" if pr else "no follow said the held actor at its release)"))
                continue
            hold, thr, mdr, far = [], [], [], []
            j = bisect.bisect_left(fts[gi], t3)
            while j < len(fr[gi]) and fts[gi][j] <= tr + HOLD_AFTER_S:
                t, pl = fr[gi][j]
                j += 1
                c = frame_near(fr[1 - gi], fts[1 - gi], t)
                if not (c and hid in pl and mid in pl and hid in c[1] and mid in c[1]):
                    continue
                o = [pl[hid][q] - pl[mid][q] for q in range(3)]
                cc = [c[1][hid][q] - c[1][mid][q] for q in range(3)]
                (hold if t <= tr else thr).append(math.dist(o, cc))
                mdr.append(math.dist(pl[mid], c[1][mid]))
                far.append(math.dist(pl[hid], pl[mid]))
            al = hold + thr
            if len(al) < 3:
                nh['none'] += 1
                print(f"  held on the copy: hold in {'AB'[gi]} {t3:.1f} to {tr:.1f} ({tr - t3:.2f} s), {hid}: not judged ({len(al)} frames with both actors in both games)")
                continue
            # (the copy's path against the owner's shifted later by 0 to 300 ms: the shift that fits best is the
            # stream's lag; a fit within HOLD_M at it says the copy is late, not off the hand. beh-p4b-unarmed-bokoblin:
            # A's copy traced B's swing about 100 ms behind, 3 m at the swing's speed)
            fit = []
            for sh_ms in range(0, 301, 17):
                es = []
                j = bisect.bisect_left(fts[gi], t3)
                while j < len(fr[gi]) and fts[gi][j] <= tr + HOLD_AFTER_S:
                    t, pl = fr[gi][j]
                    j += 1
                    c = frame_near(fr[1 - gi], fts[1 - gi], t + sh_ms / 1000.0)
                    if c and hid in pl and mid in pl and hid in c[1] and mid in c[1]:
                        es.append(math.dist([pl[hid][q] - pl[mid][q] for q in range(3)], [c[1][hid][q] - c[1][mid][q] for q in range(3)]))
                if len(es) >= 3:
                    fit.append((p90(es), sh_ms))
            bf = min(fit) if fit else None
            # (the copy lifter's own clip lag: its commands from the hold's start to the throw's end, each against the
            # owner's same command's start. The held one's lag matching it within two frames means the copy's pair
            # is late together, so the hand and the held one still meet in the copy's own frames)
            cpl = copies.get((1 - gi, mid))
            cl = []
            for t, c in a['as']:
                if t3 - 0.5 <= t <= tr + 1.0 and c != '-' and cpl:
                    m2 = [tt - t for tt, cc in cpl['as'] if cc == c and -PRE_S <= tt - t <= 0.5]
                    if m2:
                        cl.append(min(m2, key=abs))
            clag = sorted(cl)[len(cl) // 2] * 1000 if cl else None
            together = bf is not None and clag is not None and bf[0] <= HOLD_M and abs(bf[1] - clag) <= 34
            lag_s = (f"; best fit at the copy {bf[1]} ms late: p90 {bf[0]:.2f} m" if bf else '') + \
                    (f"; the lifter's clips on the copy {clag:.0f} ms late (median of {len(cl)})" if clag is not None else "; the lifter's clips on the copy: none matched")
            verdict = 'yes' if p90(al) <= HOLD_M else 'yes, late together' if together else 'NO'
            nh['no' if verdict == 'NO' else 'yes'] += 1
            tm = (t3 + tr) / 2
            sh = [shot_near(run, g, wl[q], tm) for q, g in enumerate('AB')]
            shs = ', '.join(f"{s[0]} ({s[1]:+.2f} s)" for s in sh if s) or 'no shot'
            print(f"  held on the copy: hold in {'AB'[gi]} {t3:.1f} to {tr:.1f} ({tr - t3:.2f} s), {hid} {sorted(far)[len(far) // 2]:.1f} m from the lifter (median): "
                  f"{verdict} (the held one's place from the lifter's, copy less owner: p90 {p90(al):.2f} m, max {max(al):.2f} m over {len(al)} frames; "
                  f"in the hold p90 {p90(hold) if hold else float('nan'):.2f} m, in the throw's first {HOLD_AFTER_S:.1f} s p90 {p90(thr) if thr else float('nan'):.2f} m; "
                  f"the lifter's own place copy less owner p90 {p90(mdr):.2f} m{lag_s}); mid-hold shots: {shs}")
    if sum(nh.values()):
        print(f"  held on the copy over all holds: {nh['yes']} within {HOLD_M:.1f} m (p90, at the same time or late together with the lifter's clips), {nh['no']} not, {nh['none']} not judged")
    for d in disagree:
        print(f"  disagreement: {d}")
    if judged:
        nj = [j for j in judged if j[2] == 'no']
        print(f"  the step judge over all windows: {len([j for j in judged if j[2] == 'yes'])} shown, {len(nj)} with keys missing"
              + ''.join(f"; {j[0]} ({j[1]}) missing {j[3]}" for j in nj[:12]))
    tot = len(rows)
    # (a setup that spawns a non-enemy to throw: its throw rows can never be shown on the copy, so its line says so
    # whether or not a throw was made)
    props = sorted({s.split('~')[0] for s in sp_names[1:] if not s.startswith('Enemy_')}) if any(r['key'] in ('throw', 'thrown') for r in rows) else []
    print(f"BEHAVIOURS: setup {setup}; held: {', '.join(held_names) or 'nothing'}; rows {tot}: performed {n['performed']} (shown on the copy {n['copy']}, not on the copy {n['performed'] - n['copy'] - n['nocopy'] - n['na'] - n['dist']}, not judged {n['nocopy'] + n['dist']}, the owner's choice only {n['na']}),"
          f" missing (not picked) {n['missing']}, setup unproven {n['unproven']}, not set up {n['notset']}"
          + (f"; missing windows at a hand-over {n['hand']}" if n['hand'] else '')
          + (f"; missing windows while the copy's game stood {n['stood']}" if n['stood'] else '')
          + (f"; place disturbed (another enemy within {DISTURB_M:.0f} m): {n['dist']} rows not judged, {', '.join(dist_ids)}" if dist_t else '')
          + (f"; THIS SETUP CAN'T JUDGE A PROP THROW ON THE COPY (its {', '.join(props)}: {PROP_NOT_REC}): {n['prop']} rows not judged for it" if props or n['prop'] else '')
          + (f"; VOID: {'; '.join(void)}" if void else ''))


if __name__ == '__main__':
    main()
