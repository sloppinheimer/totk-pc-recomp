"""The shot replay's judge for step6_run.ps1: every Shooter prepare, shoot and sleep an owner's game states must be made
on its copy in the other game (coop_enemy_shot.c), judged shot by shot.

- Each line names its enemy's id, the shot's number among its enemy's stated shots (a sleep: the number of the shot
  before it) and its time on this PC's counter ("pc", coop_sess_frame_pc_ns, which TOTK_COOP_TEST_CLOCK's skew leaves
  alone). Under TOTK_COOP_DEBUG, which the run scripts set, every line is written, not only the first few.
- A stated prepare or shoot is paired with the copy's line of the same enemy, kind, record and number, from a second
  before to 5 s after it (a prepare waits up to 150 frames for its projectile); a sleep with the copy's of the same
  enemy, call and arguments, a second before to 2 s after, the same shot number first (a copy that does not know its
  owner's numbering clears it). Of the copy's lines that fit, one whose call answered 1 (bit 0, as the copy's own test)
  is taken first; a stated shot whose only line answered 0 made nothing.
- A stated shot is judged only while its enemy stood within check.py's MISS_NEAR (horizontal) of the copy's game's own
  Link: a copy farther off may be a reduced body or no actor at all, and its game makes no projectile for it (survey's
  beh-e1b-one-hand: B's copies 117 to 178 m off, or deleted far after a paused offer, made 0 of A's 6). The enemy's
  place is on its owner's line, the Link's is the copy's game's audit.jsonl second nearest it (the PC's counter too). A
  shot whose distance is not known (no audit within 1.5 s) is judged, and the verdict line says how many.
- A stated shot whose projectile the owner's flight line names a field is each game's own, not asked of the copy. A
  dragon's is replayed by its own lines (coop: dragon: shot:), not judged here.
- Lines of a build before these fields (no number, no pc) cannot be paired: such a record is NOT JUDGED.

Usage: shot_replay.py <A totk.log> <B totk.log>. Prints the shot replay lines; exits 1 with a "  FAIL" line when a shot
within reach was not made, 2 with a "  NOT JUDGED" line when no shot within reach was judged, 0 otherwise.
"""
import json
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check import MISS_NEAR, audit_links, link_near  # noqa: E402  (the checker's one distance and its Links by the audit (the reach rule), not copies of them)

TAIL = r'number (\d+), pc ([\d.]+)'
SAID = re.compile(r'coop: en: shot: (Enemy_\S+) ([0-9a-f]{16}) (prepares|shoots) its projectile ([0-9a-f]+)/(\d+) \(shooter \d+, ' + TAIL + r', at (-?[\d.]+) (-?[\d.]+)\): stated(?: \(\d+ bytes; answered (\d)\))?')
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
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            if 'coop: en: shot:' not in line:
                continue
            m = SAID.search(line)
            if m:
                said.append(dict(kind=m.group(3), name=m.group(1), id=m.group(2), key=m.group(4), idx=m.group(5), no=m.group(6), t=float(m.group(7)), x=float(m.group(8)), z=float(m.group(9)),
                                 ans=int(m.group(10)) if m.group(10) else None))
                continue
            m = SLEPT.search(line)
            if m:
                said.append(dict(kind='sleeps', name=m.group(1), id=m.group(2), key=(m.group(3), m.group(4), m.group(5)), idx='', no=m.group(6), t=float(m.group(7)), x=float(m.group(8)), z=float(m.group(9))))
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
FLY_MIN = 1.0      # m/s: a copy's projectile slower than this at its first sample did not fly
FLY_RATIO = 0.5    # and at least this share of its owner's speed (its direction is check.py shot-aim's: an owner's
                   # first-frame velocity is sometimes the frame after a point-blank hit, build/nb-water's spit no 4 at
                   # 13.65 15.42 -12.02 against its copy's usual -34.83 2.27 -44.36)


def shot_samples(log):
    """(the game's "j" shot samples at frame 1 by (enemy id, record), [(t, copy, place, velocity or None)]; and its
    flight lines' first-frame velocities by (record key, place to the centimetre), for records before the samples had
    one: the flight line's place is the sample's, read in the same frame)"""
    js = {}
    end = 0.0
    path = os.path.join(os.path.dirname(log), 'check.jsonl')
    if os.path.exists(path):
        with open(path, encoding='utf-8', errors='replace') as f:
            for line in f:
                m = re.search(r'"t":([\d.]+)', line)
                if m:
                    end = max(end, float(m.group(1)))
                if '"w":"j"' not in line or '"fr":1,' not in line:
                    continue
                try:
                    r = json.loads(line)
                except ValueError:
                    continue
                js.setdefault((r['a'][1:], r['rec']), []).append((r['t'], r.get('c', 0), r['p'], r.get('vel')))
    fl = {}
    with open(log, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = FLIGHT1.search(line) if 'flight of' in line else None
            if m:
                fl[(m.group(1), tuple(round(float(m.group(k)), 2) for k in (3, 4, 5)))] = [float(m.group(k)) for k in (6, 7, 8)]
    return js, fl, end


def flew(samples, own, cp, s, c):
    """a stated shoot whose copy's call answered 0 and whose owner's answered 0 or is not stated: True when the copy's
    projectile moved at its first sample (FLY_MIN, FLY_RATIO of its owner's speed), False when it stood or no projectile
    of the copy's was sampled where the owner's was, None when the owner's was not sampled or the copy's velocity is not
    known"""
    key = (s['id'], f"{s['key']}/{s['idx']}")

    def first(g, copy, t0):
        js, fl, _ = samples[g]
        rows = [r for r in js.get(key, []) if bool(r[1]) == copy and t0 - 0.1 <= r[0] <= t0 + 0.5]
        if not rows:
            return False, None
        t, _, p, v = min(rows, key=lambda r: abs(r[0] - t0))
        if v is None:
            v = fl.get((s['key'], tuple(round(x, 2) for x in p)))
        return True, v

    (ho, vo), (hc, vc) = first(own, False, s['t']), first(cp, True, c['t'])
    so = math.sqrt(sum(x * x for x in vo)) if vo is not None else None
    if not ho or (so is not None and so < FLY_MIN):
        return None   # (the owner's shot not sampled, or not moving there either: a Moblin's shockwave be25741f, a field)
    if not hc:
        if c['t'] + 0.1 > samples[cp][2]:
            return None   # (the copy's game's record ended before its first sample)
        return False  # (the owner's projectile sampled, the copy's not: no projectile of its record awake there)
    if vc is None:
        return None   # (a record before the samples' velocity, past its game's 24 flight lines)
    sc = math.sqrt(sum(x * x for x in vc))
    return sc >= FLY_MIN and sc >= FLY_RATIO * (so or 0.0)


def main():
    logs = {'A': sys.argv[1], 'B': sys.argv[2]}
    data = {g: read_log(p) for g, p in logs.items()}
    for g, d in data.items():
        if d is None:
            print(f'  FAIL the shot replay: no log of game {g} ({logs[g]})')
            return 1
    links = {g: audit_links(os.path.dirname(p)) for g, p in logs.items()}
    samples = {g: shot_samples(p) for g, p in logs.items()}
    fail, judged, old = False, 0, 0
    for own, cp in (('A', 'B'), ('B', 'A')):
        said, _, o, fields = data[own]
        made = data[cp][1]
        old += o
        used = set()
        for kind in ('prepares', 'shoots', 'sleeps'):
            n = unmade = answered0 = both0 = both0_still = both0_nj = nf = far = unknown = dragon = 0
            for s in sorted((s for s in said if s['kind'] == kind), key=lambda s: s['t']):
                if s['name'].startswith('Enemy_Dragon_'):
                    dragon += 1
                    continue
                if kind != 'sleeps' and s['key'] in fields:
                    nf += 1
                    continue
                k = link_near(links[cp], s['t'], 1.5)
                if k is None:
                    unknown += 1
                elif ((s['x'] - k[1]) ** 2 + (s['z'] - k[2]) ** 2) ** 0.5 > MISS_NEAR:
                    far += 1
                    continue
                n += 1
                hi = 2.0 if kind == 'sleeps' else 5.0
                fit = [j for j, c in enumerate(made) if j not in used and c['kind'] == kind and c['id'] == s['id'] and c['key'] == s['key'] and c['idx'] == s['idx']
                       and s['t'] - 1.0 <= c['t'] <= s['t'] + hi and (kind == 'sleeps' or c['no'] == s['no'])]
                # (a call that answered 1 first, then the same shot number, then the nearest in time)
                fit.sort(key=lambda j: (-made[j]['ok'], made[j]['no'] != s['no'], abs(made[j]['t'] - s['t'])))
                if not fit:
                    unmade += 1
                    continue
                used.add(fit[0])
                # (a copy's call that answered 0 as its owner's did is made only when its projectile is seen flying: a
                # Lizalfos's water spit 65dd3315 and a Moblin's shockwave be25741f answer 0 to their SHOOT in the owner's
                # game too, so the answer tells nothing, and in build/nb-water B's copy of the first spit stayed asleep
                # at its shooter's feet while the other 23 flew as their owners'. The owner's answer is on its stated
                # line from 2026-11-26; an older line's, not known, is judged by the flight as a 0 is)
                if not made[fit[0]]['ok'] and s.get('ans') == 1:
                    answered0 += 1
                    unmade += 1
                elif not made[fit[0]]['ok']:
                    v = flew(samples, own, cp, s, made[fit[0]])
                    if v is None:
                        both0_nj += 1
                        n -= 1
                    elif v:
                        both0 += 1
                    else:
                        both0_still += 1
                        unmade += 1
            judged += n
            extra = []
            if nf:
                extra.append(f'{nf} stated of a field, each game makes its own, not asked of the copy')
            if dragon:
                extra.append(f"{dragon} of a dragon, replayed by coop_dragon.c's own lines, not judged here")
            if far:
                extra.append(f"{far} while the enemy stood beyond {MISS_NEAR:.0f} m of {cp}'s Link, not judged")
            if unknown:
                extra.append(f"{unknown} judged with the distance not known (no audit second of {cp}'s Link near it)")
            if answered0:
                extra.append(f'{answered0} whose call answered 0, not made')
            if both0:
                extra.append(f"{both0} whose call answered 0 (its owner's 0 or not stated), its projectile seen flying, made")
            if both0_still:
                extra.append(f"{both0_still} whose call answered 0 (its owner's 0 or not stated), its projectile not seen flying, not made")
            if both0_nj:
                extra.append(f"{both0_nj} whose call answered 0 (its owner's 0 or not stated) with no shot sample of the copy's projectile, not judged")
            print(f"  shot replay, {own}'s owners' {kind} against {cp}'s copies: {n} stated within reach, {n - unmade} made" + (f" ({'; '.join(extra)})" if extra else ''))
            if unmade:
                fail = True
                print(f"  FAIL a refused Shooter call of a copy whose owner's result was not all made: {own} stated {n} {kind} within reach, {cp} made {n - unmade}")
    if old:
        print(f'  shot replay: {old} shot lines of a build before they named their enemy, number and time, not paired')
    if fail:
        return 1
    if old and not judged:
        print(f'  NOT JUDGED the shot replay: {old} shot lines of a build before they named their enemy, number and time, which cannot be paired')
        return 2
    if not judged:
        print("  NOT JUDGED the shot replay: no owner's shot was stated within reach of the other game's Link")
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
