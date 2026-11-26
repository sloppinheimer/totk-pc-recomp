"""The shot replay's judge for step6_run.ps1: every Shooter prepare, shoot and sleep an owner's game states must be made
on its copy in the other game (coop_enemy_shot.c), judged shot by shot.

- A stated shot is judged only while its enemy stood within MISS_NEAR (check.py's, 60 m, horizontal) of the copy's
  game's own Link: a copy farther off may be a reduced body or no actor at all, and its game makes no projectile for it
  (survey's beh-e1b-one-hand: B's copies 117 to 178 m off, or deleted far after a paused offer, made 0 of A's 6). The
  enemy's place is its owner's "pos:" line nearest the shot, the Link's its game's audit.jsonl second nearest it. A
  shot whose distance is not known (no id on the line, no place) is judged.
- A prepare or shoot is made when its copy's line for the same projectile key and record says the call answered 1,
  from a second before the stated line to 5 s after it (a prepare waits up to 150 frames for its projectile). A call
  that answered 0 made nothing and is not counted (it was: "made (the call answered 0)"). A sleep's copy line names
  no record: it is paired by time, a second before to 2 s after. A sleep stated with no enemy id (a build before
  coop_enemy_shot.c named it) is taken as the enemy's of the stated prepare or shoot of the same name nearest it.
- A stated shot whose projectile the owner's flight line names a field is each game's own, not asked of the copy.

Usage: shot_replay.py <A totk.log> <B totk.log>. Prints the shot replay lines; a "  FAIL" line when one is not made.
"""
import json
import os
import re
import sys

MISS_NEAR = 60.0
POS = re.compile(r'coop: en: pos: (\d+) ([0-9a-f]{16}) o (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) ')
STAMP = re.compile(r'coop: en: pos: (\d+) ')
KINDS = (
    ('prepares', re.compile(r'coop: en: shot: Enemy_\S+ (?:([0-9a-f]{16}) )?prepares its projectile ([0-9a-f]+)/(\d+) \(shooter \d+\): stated'),
     re.compile(r'coop: en: shot: the copy \S+ prepares its projectile ([0-9a-f]+)/(\d+) as its owner\'s did: made \(the call answered (\d+)\)')),
    ('shoots', re.compile(r'coop: en: shot: Enemy_\S+ (?:([0-9a-f]{16}) )?shoots its projectile ([0-9a-f]+)/(\d+) \(shooter \d+\): stated'),
     re.compile(r'coop: en: shot: the copy \S+ shoots its projectile ([0-9a-f]+)/(\d+) as its owner\'s did: made \(the call answered (\d+)\)')),
    ('sleeps', re.compile(r'coop: en: shot: (?:Enemy_\S+) (?:([0-9a-f]{16}) )?puts its Shooter\'s shots to sleep \(main\+0x[0-9a-f]+, ([0-9a-f]+), (\d+)\): told to its copies'),
     re.compile(r'coop: en: shot: the copy \S+ puts its Shooter\'s shots to sleep as its owner\'s did()()()')),
)
SHOT_ID = re.compile(r'coop: en: shot: (Enemy_\S+) ([0-9a-f]{16}) (?:prepares|shoots) its projectile')
NAME = re.compile(r'coop: en: shot: (Enemy_\S+) ')
FIELD = re.compile(r'coop: en: shot: flight of (ElectricWaterBall|Expand\S*|IceWall_Piece|SmokeBomb_Smoke) ([0-9a-f]+) ')


def read_log(path):
    """(lines with their session seconds, enemy places by id): each line stamped by the last "pos:" line before it"""
    out, places, t = [], {}, None
    if not os.path.exists(path):
        return out, places
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = STAMP.search(line)
            if m:
                t = int(m.group(1)) / 1e9
                p = POS.search(line)
                if p:
                    places.setdefault(p.group(2), []).append((t, float(p.group(3)), float(p.group(5))))
                continue
            if 'coop: en: shot:' in line:
                out.append((t, line))
    return out, places


def links_of(log_path):
    """the game's own Link by its audit's seconds: [(t, x, z)]"""
    path = os.path.join(os.path.dirname(log_path), 'audit.jsonl')
    out = []
    if not os.path.exists(path):
        return out
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            try:
                r = json.loads(line)
            except json.JSONDecodeError:
                continue
            p = (r.get('me') or {}).get('p')
            if 't' in r and p and len(p) == 3:
                out.append((r['t'], p[0], p[2]))
    return out


def nearest(rows, t, within):
    best = None
    for r in rows:
        if abs(r[0] - t) <= within and (best is None or abs(r[0] - t) < abs(best[0] - t)):
            best = r
    return best


def main():
    logs = {'A': sys.argv[1], 'B': sys.argv[2]}
    data = {g: read_log(p) for g, p in logs.items()}
    links = {g: links_of(p) for g, p in logs.items()}
    fail = False
    for own, cp in (('A', 'B'), ('B', 'A')):
        lines, places = data[own]
        clines = data[cp][0]
        fields = {m.group(2): m.group(1) for _, l in lines for m in [FIELD.search(l)] if m}
        for kind, said, made in KINDS:
            stated = [(t, m) for t, l in lines for m in [said.search(l)] if m]
            # (a sleep stated by a build that named no id: its enemy taken as that of the stated prepare or shoot of the
            # same enemy name nearest it, within 5 s, as its own Shooter's record was last prepared or shot)
            named = [(t, nm.group(1), nm.group(2)) for t, l in lines for nm in [SHOT_ID.search(l)] if nm and t is not None]
            got = [(t, m) for t, l in clines for m in [made.search(l)] if m and t is not None]
            used = set()
            n = nf = far = unmade = answered0 = 0
            for t, m in stated:
                eid, key, idx = m.group(1), m.group(2), m.group(3)
                if not eid and kind == 'sleeps' and t is not None:
                    nm = NAME.search(m.string)
                    near = [x for x in named if nm and x[1] == nm.group(1) and abs(x[0] - t) <= 5.0]
                    if near:
                        eid = min(near, key=lambda x: abs(x[0] - t))[2]
                if kind != 'sleeps' and key in fields:
                    nf += 1
                    continue
                if t is not None and eid:
                    e = nearest(places.get(eid, []), t, 2.0)
                    k = nearest(links[cp], t, 1.5)
                    if e and k and ((e[1] - k[1]) ** 2 + (e[2] - k[2]) ** 2) ** 0.5 > MISS_NEAR:
                        far += 1
                        continue
                n += 1
                hit = None
                for j, (tc, mc) in enumerate(got):
                    if j in used or t is None or not (t - 1.0 <= tc <= t + (2.0 if kind == 'sleeps' else 5.0)):
                        continue
                    if kind != 'sleeps' and (mc.group(1) != key or mc.group(2) != idx):
                        continue
                    hit = j
                    break
                if hit is None:
                    unmade += 1
                    continue
                used.add(hit)
                if kind != 'sleeps' and got[hit][1].group(3) != '1':
                    answered0 += 1
                    unmade += 1
            extra = []
            if nf:
                extra.append(f'{nf} stated of a field, each game makes its own, not asked of the copy')
            if far:
                extra.append(f'{far} while the enemy stood beyond {MISS_NEAR:.0f} m of {cp}\'s Link, not judged')
            if answered0:
                extra.append(f'{answered0} whose call answered 0, not made')
            print(f"  shot replay, {own}'s owners' {kind} against {cp}'s copies: {n} stated, {n - unmade} made" + (f" ({'; '.join(extra)})" if extra else ''))
            if unmade:
                fail = True
                print(f"  FAIL a refused Shooter call of a copy whose owner's result was not all made: {own} stated {n} {kind} within reach, {cp} made {n - unmade}")
    return 1 if fail else 0


if __name__ == '__main__':
    sys.exit(main())
