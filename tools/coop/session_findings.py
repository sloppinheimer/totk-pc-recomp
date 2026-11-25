"""A hand-play session's sync misses as rows for the builders, each with a guess at whose they are.

    .venv\\Scripts\\python.exe tools\\coop\\session_findings.py <build\\sessions\\<start time>>

Reads the mismatch checker's whole report kept beside the session (census_report.txt, written by
tools/coop/session_report.py, which tools/coop/play_two.ps1 runs as a session closes) and writes its shots, uses, census
and players findings, in docs/coop/move-tour-findings.md's three tables, to build/session-findings-<start time>.md, then
prints one line: how many rows, and how many each owner has. session_report.py calls it at its end, so a play's misses
reach the builders without anyone starting the report.

The owner is a guess from the name, as the move tour's list was routed (docs/coop/move-tour-findings.md): net
(net-builder: shots, pooled projectiles, arrows' fruit and fields), parts (parts-builder: an enemy's parts, armour,
weapons, made-twice objects), moblin (moblin-builder: enemy effects and voices, the Act slot, an enemy's own made
things), pose (pose-pack: physics effects, a Link against its stand-in), animal (animal-builder: horses and animals),
spawn (a whole enemy made in one game: the spawn sync), ? (none of these). The effects rows are the checker's counts:
coverage2's count-based recheck sees them first. Left out as the tour's list left them out: a Link's own gear and
Purification waves, the start area's fire fruit and its fields, footsteps, drag and ragdoll effects, the wild animals'
census (animal-builder reads that itself).
"""
import os
import re
import sys
from collections import Counter

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SKIP = re.compile(r'FootStep|\bjump\b|v_noise|Footprint|Drag:|RagdollLand|GrassTrack|Heron|Fox_|Animal_|Bird|Insect|'
                  r'Accessory_|Expand\w*_Player|PurificationWave|FireFruit|ExpandFruitFireField|left out as|copies made \d+ %')


def owner(name, line):
    """the guess for a thing's name in a finding line"""
    n = name or ''
    if re.search(r'GameRomHorse|Horse_|Animal', n):
        return 'animal'
    if re.search(r'_(Arm|Rib|Chin|Head|WeakPoint|Block|CoreBlock|Greave)(_|$)|^Armor_|^Weapon_|Shield|Barrel|Kibako|'
                 r'^Obj_Tree|^DgnObj_|^SpObj_', n):
        return 'parts'
    if re.search(r'Arrow|Bullet|Beam|Thunder|Lightning|IceBall|Fruit|Expand\w*Field|Rock_Weapon|Bomb', n):
        return 'moblin' if 'DungeonBoss' in n else 'net'
    if n.startswith('Enemy_') or n.startswith('Miasma'):
        return 'spawn'
    if re.search(r'Miasma|LikeLikeRock|Assassin|AttackGrave|ShockWave|Phantom', n):
        return 'moblin'
    return '?'


def maker(line):
    """the enemy a finding line names as its maker, shooter or nearest enemy"""
    for pat in (r'effects (?:made|by key) on (\S+)', r'its shooter (\S+)', r'first made by (\S+)', r'first from (\S+)',
                r'nearest enemy (?:then|at its make) (\S+)', r'^(Enemy_\S+?):'):
        m = re.search(pat, line)
        if m:
            return m.group(1)
    return ''


def family(name):
    n = re.sub(r'^Enemy_', '', name or '')
    if not n:
        return '(no maker known)'
    p = n.split('_')
    return '_'.join(p[:2]) if p[0] in ('Zonau', 'DungeonBoss') and len(p) > 1 else p[0]


def sections(text):
    """{head word: [lines]} of the checker report's sections the list is made from"""
    out, cur = {}, None
    for l in text.splitlines():
        if l and not l.startswith(' '):
            cur = next((k for k in ('Shots of pooled', 'Uses of pooled', 'Census', 'Players') if l.startswith(k)), None)
            if cur:
                out[cur] = []
            continue
        if cur and l.strip():
            out[cur].append(l.rstrip())
    return out


def rows(text):
    """[(table, family, finding, owner)]"""
    sec, out = sections(text), []
    for l in sec.get('Shots of pooled', []):
        s = l.strip()
        m = re.search(r'shot (\d+) times, replayed (\d+)', s)
        if not m or m.group(1) == m.group(2):
            continue
        out.append(('uses', family(maker(s) or s.split()[0]), s, 'net'))
    for l in sec.get('Uses of pooled', []):
        s = l.strip()
        if 'paired ' in s[:12] or 'no wake lines' in s or SKIP.search(s):
            continue
        m = re.match(r'(\S+)', s)
        thing = m.group(1).rstrip(':') if m else ''
        out.append(('uses', family(maker(s)), s, owner(thing, s)))
    for l in sec.get('Census', []):
        s = l.strip()
        if 'paired ' in s[:12] or SKIP.search(s):
            continue
        m = re.match(r'effects (?:made|by key) on (\S+)', s)
        if m:
            on = m.group(1)
            phys = re.search(r'Land:|Roll:|BlownOff|Ragdoll', s)
            who = 'animal' if 'GameRomHorse' in on else 'parts' if owner(on, s) == 'parts' else 'pose' if phys else 'moblin'
            out.append(('effects', family(on), s, who))
            continue
        m = re.match(r'(\S+?): made (\d+) times in game A and (\d+) in game B', s)
        if m:
            out.append(('census', family(maker(s)), s, owner(m.group(1), s)))
    for l in sec.get('Players', []):
        s = l.strip()
        m = re.search(r'effects and sounds (\d+) and (\d+), (\d+) paired; clips started (\d+) and (\d+), (\d+) paired', s)
        if m:
            e1, e2, ep, c1, c2, cp = map(int, m.groups())
            if ep < max(e1, e2) or cp < max(c1, c2):
                out.append(('effects', 'a Link', s, 'pose'))
    return out


TABLES = (('uses', 'Pooled shots and wakes (uses / shots)', 'owner'),
          ('census', 'Made in one game (census)', 'owner'),
          ('effects', 'Effects and voices one game only, or counts apart (coverage2\'s count recheck first)', 'owner after'))


def write(ses, rs):
    stamp = os.path.basename(os.path.normpath(ses))
    path = os.path.join(ROOT, 'build', 'session-findings-%s.md' % stamp)
    cell = lambda t: t.replace('|', '/')
    lines = ['# Hand-play findings, session %s' % stamp, '',
             'From %s (the checker\'s whole report); tools/coop/session_findings.py. Owner: a guess from the name '
             '(the docstring says how). Game 1 is A, game 2 is B.' % os.path.join(ses, 'census_report.txt'), '']
    for key, head, col in TABLES:
        lines += ['## ' + head, '| family | finding | %s |' % col, '| --- | --- | --- |']
        mine = sorted((r for r in rs if r[0] == key), key=lambda r: (r[1], r[3]))
        lines += ['| %s | %s | %s |' % (cell(f), cell(s[:220]), o) for _, f, s, o in mine] or ['| - | none | - |']
        lines.append('')
    try:   # (each new feature: acted, refused or failed, or never reached: tools/coop/session_features.py)
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import session_features
        lines += ['## ' + session_features.HEAD, '```'] + [l.strip() for l in session_features.table(ses)[1:]] + ['```', '']
    except Exception as ex:   # (the findings are written whatever this part does)
        lines += ['## New features', 'not read: %s' % ex, '']
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    return path


def summary(ses, rs, path):
    by = Counter(r[3] for r in rs)
    return 'session %s: %d sync misses (%s) in %s' % (
        os.path.basename(os.path.normpath(ses)), len(rs),
        ', '.join('%s %d' % (k, v) for k, v in by.most_common()) or 'none', os.path.relpath(path, ROOT))


def run(ses):
    rep = os.path.join(ses, 'census_report.txt')
    if not os.path.exists(rep):
        return None, '%s: no census_report.txt (session_report.py writes it)' % ses
    with open(rep, encoding='utf-8', errors='replace') as fh:
        rs = rows(fh.read())
    path = write(ses, rs)
    return path, summary(ses, rs, path)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    path, line = run(sys.argv[1])
    print(line)
    sys.exit(0 if path else 1)
