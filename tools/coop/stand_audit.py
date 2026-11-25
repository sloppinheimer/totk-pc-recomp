"""tools/coop/stand_audit.py <survey_places.ps1> <family,...>: for each family's place, game B's spot against its enemies' first
places in the records at that place, and the recorded Link stands nearby that are at least 12 m from every one of them.

A stand: a game's own Link (links[me-1] of the "s" lines) still (under 0.3 m) for 2 s or more, then walking 1 m or more
with no jump of over 6 m between two lines (a put). Records: every check.jsonl under the main checkout's build folder and every
worktree's build folder. Written for the move tour, whose B spots put near an enemy that moved on it voided three runs."""
import json, math, re, sys
from pathlib import Path

places_ps1, fams = Path(sys.argv[1]), sys.argv[2].split(',')
MIN = 12.0
txt = places_ps1.read_text(encoding='utf-8')
ent = {}
for m in re.finditer(r"@\{f = '([^']+)';(.*?)\}\s*$", txt, re.M):
    f, body = m.group(1), m.group(2)
    g = lambda k: (re.search(r"\b%s = '([^']*)'" % k, body) or [None, None])[1]
    ent.setdefault(f, {'a': g('a'), 'b': g('b'), 'counted': g('counted') or g('names'), 'place': g('place')})

def v3(s): return [float(x) for x in s.split(',')]
def d(p, q): return math.dist(p, q)
def dl(p, q): return math.hypot(p[0] - q[0], p[2] - q[2])

want = {f: ent[f] for f in fams if f in ent}
for f in fams:
    if f not in ent: print(f'{f}: not in survey_places')
cent = {f: v3(e['b']) for f, e in want.items() if e['b']}

import subprocess
main = Path(subprocess.run(['git', 'rev-parse', '--path-format=absolute', '--git-common-dir'], capture_output=True, text=True,
                         cwd=Path(__file__).parent).stdout.strip()).parent   # (the main checkout, from a worktree too)
roots = [main / 'build'] + list((main / '.claude' / 'worktrees').glob('*/build'))
stands = []           # (pos, file, line)
enemies = {f: {} for f in want}   # id -> (name, first pos, file, line)
for root in roots:
    for fp in root.rglob('check.jsonl'):
        try: fh = open(fp, encoding='utf-8', errors='replace')
        except OSError: continue
        prev = None; still_since = None; still_pos = None; still_line = 0; seen_here = set()
        with fh:
            for ln, line in enumerate(fh, 1):
                if not line.startswith('{"k":"s"'): continue
                try: r = json.loads(line)
                except ValueError: continue
                L = r.get('links') or []; me = r.get('me', 1)
                if len(L) < me: continue
                p, t = L[me - 1], r['t']
                near = [f for f, c in cent.items() if d(p, c) < 150]
                for f in near:
                    pre = want[f]['counted'].rstrip('*').split(',')[0]
                    for a in r.get('a') or []:
                        if a.get('n', '').startswith(pre) and a['id'] not in seen_here and d(a['p'], cent[f]) < 80:
                            seen_here.add(a['id'])
                            enemies[f].setdefault((str(fp), a['id']), (a['n'], a['p'], str(fp), ln))
                if prev is not None and d(p, prev) > 6:          # a put
                    still_since = None
                if still_since is None or d(p, still_pos) > 0.3:
                    if still_since is not None and t - still_since >= 2 and d(p, still_pos) >= 1:
                        stands.append((still_pos, str(fp), still_line))
                    still_since, still_pos, still_line = t, p, ln
                prev = p

for f, e in want.items():
    b = cent.get(f)
    print(f'=== {f}: {e["place"][:120] if e["place"] else ""}')
    if not b: print('  no b spot'); continue
    es = list(enemies[f].values())
    # one per distinct place (enemies within 1 m are the same placement across runs)
    uniq = []
    for n, p, fp, ln in es:
        if all(d(p, q[1]) > 1.0 for q in uniq): uniq.append((n, p, fp, ln))
    if not uniq: print('  no enemy of its names seen near B in the records'); continue
    nb = min(uniq, key=lambda q: d(q[1], b))
    print(f'  B {b}: nearest enemy {nb[0]} at {[round(x,1) for x in nb[1]]}, {d(nb[1], b):.1f} m'
          f' ({len(uniq)} enemy places seen); {"NEAR" if d(nb[1], b) < MIN else "ok"}')
    if d(nb[1], b) >= MIN: continue
    a = v3(e['a']) if e['a'] else b
    cand = [s for s in stands if d(s[0], b) < 45 and abs(s[0][1] - b[1]) < 8
            and all(d(s[0], q[1]) >= MIN for q in uniq) and d(s[0], nb[1]) <= 30]
    cand.sort(key=lambda s: d(s[0], b))
    for s in cand[:3]:
        print(f'  stand {[round(x,2) for x in s[0]]}: {d(s[0], b):.1f} m from B, {d(s[0], a):.1f} m from A, '
              f'{min(d(s[0], q[1]) for q in uniq):.1f} m from the nearest enemy; {s[1]} line {s[2]}')
    if not cand: print('  no recorded stand 12-30 m from its enemies within 45 m of B')
