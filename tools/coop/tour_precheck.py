"""The move tour's pre-check (tools/coop/survey.ps1 -Moves runs it before it starts a pair): for each survey place, that
an enemy the tour can act on is placed where the tour reaches it, and that the tour has moves for it. Rule 4 ("the enemy
the run needs is placed and the script reaches it") checked before a run, not found by one.

    .venv\\Scripts\\python tools\\coop\\tour_precheck.py <romfs dir> <verbs tsv> <survey_places.ps1> <family,...>
        [A=x,y,z] [B=x,y,z] [W=x,y,z] | [@<puts file>]

For each family:
  - the enemy the tour is for: one of the place's own enemies (a name its names match, a trailing wildcard as a
    prefix, or one beginning with one of its counted names) within REACH m of either Link's spot (the tour acts on the
    enemies of its prefix its game runs within 40 m of its Link, coop_enemy_act.c). The name the games ran there, the
    one seen in the most run records (every check.jsonl "s" line of the main checkout's and the worktrees' build
    folders), as the tour matches the running enemy's name: the map places the Treant as Enemy_Treant_Broadleaf_Dummy
    and the games run Enemy_Treant_Broadleaf. Else, at a place no record has, the nearest the map's Banc files place
    (the field, sky, Depths, caves and dungeons; their merged static objects left out);
  - its moves and battle sequences, as tools/coop_move_list.py reads them for that name: at least one;
  - each Link's put (the place's own spot, or A=/B= as survey.ps1 -PutA/-PutB give it, or a puts file's line
    "family|A x,y,z or -|B x,y,z or -") on a recorded floor: a place a game's own Link came to rest on in some run's
    record (still 2 s or more; links[0] of its "s" lines) within FLOOR_XZ m across and FLOOR_DY m in height, so the
    put lands on ground a Link has stood on, not on a map coordinate. A cave's or the Depths' floor is one a Link stood on
    there, after the load (a Link still 2 s on nothing falls). 13 of the day's 19 void runs were a Link that moved off its put
    (place) or fell (fall): puts 3 m above a guessed floor (build/moves-b5-*, b6-*) and spots a fight pushed a Link from;
  - each put 12 m or more from the place's own enemies (their map placements and first places in the records): the
    Lynel, Moblin and Fort Talus pushed a Link off a put 1 to 6 m from them (build/moves-four1, b1, b2, b3).
The tour's prefix is taken from the names found there. A prefix taken from the place's names missed the enemy twice: the Moblin
place's counted list begins with Enemy_Moriblin_Junior and the place has Enemy_Moriblin_Middle (build/moves-moriblin2),
and the Depths Hinox place's the same (Enemy_Giant_Junior first, Enemy_Giant_Middle placed).
Prints one line per family, "OK" or "REFUSE" with the reason, then "PREFIX <family> <prefix> <name>" for each one passed:
the tour's prefix, what the names of all the place's own enemies found there begin with, and the name its move list is
read for (what survey.ps1 -Moves gives the tour); exits 1 when any is refused. The Banc enemies are cached in
build/tour_precheck_banc.tsv of the main checkout (made once from the RomFS; delete it to read the map again)."""
import json, math, os, re, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent)); sys.path.insert(0, str(HERE))
from coop_mode_keys import RomFS   # noqa: E402
import byml   # noqa: E402
import coop_move_list as ml   # noqa: E402

REACH = 40.0
FLOOR_XZ, FLOOR_DY, CLEAR = 0.6, 1.0, 12.0
BANC_DIRS = ('Banc/MainField/', 'Banc/MinusField/', 'Banc/SmallDungeon/', 'Banc/LargeDungeon/', 'Banc/NormalStage/')
CACHE_V = '# tour_precheck banc v1'


def repo_main():
    out = subprocess.run(['git', 'rev-parse', '--path-format=absolute', '--git-common-dir'], capture_output=True,
                         text=True, cwd=HERE).stdout.strip()
    return Path(out).parent


def banc_enemies(rom, cache):
    """[(name, (x, y, z), hash hex, file)] of every Enemy_ actor the Banc files place."""
    if cache.exists():
        lines = cache.read_text(encoding='utf-8').splitlines()
        if lines and lines[0] == CACHE_V:
            out = []
            for l in lines[1:]:
                n, x, y, z, h, f = l.split('\t')
                out.append((n, (float(x), float(y), float(z)), h, f))
            return out
    out = []
    for p in sorted(rom.files):
        if not p.startswith(BANC_DIRS) or not p.endswith('.bcett.byml.zs') or '/Merged/' in p:
            continue
        try:
            d = byml.read(rom.unzs(rom.read(p)))
        except Exception:   # (a file the reader can't take is left out)
            continue
        for a in d.get('Actors') or []:
            g = a.get('Gyaml', '')
            if g.startswith('Enemy_') and a.get('Translate'):
                t = a['Translate']
                out.append((g, (float(t[0]), float(t[1]), float(t[2])), '%x' % (a.get('Hash', 0) & (2 ** 64 - 1)), p))
    cache.parent.mkdir(parents=True, exist_ok=True)
    cache.write_text(CACHE_V + '\n' + ''.join('%s\t%.2f\t%.2f\t%.2f\t%s\t%s\n' % (n, *xyz, h, f) for n, xyz, h, f in out),
                     encoding='utf-8')
    return out


def seen_in_records(main, wants):
    """{family: {name: [records, place, record, line]}}: the family's enemies the games ran within REACH of its spots,
    by name, each counted once a record (its first sighting's place, record and line). wants: {family: (test of a
    name, spots)}."""
    seen = {f: {} for f in wants}
    roots = [main / 'build'] + list((main / '.claude' / 'worktrees').glob('*/build'))
    for root in roots:
        for fp in root.rglob('check.jsonl'):
            try:
                fh = open(fp, encoding='utf-8', errors='replace')
            except OSError:
                continue
            here = set()
            with fh:
                for ln, line in enumerate(fh, 1):
                    if not line.startswith('{"k":"s"') or '"a":[{' not in line:
                        continue
                    try:
                        r = json.loads(line)
                    except ValueError:
                        continue
                    for a in r.get('a') or []:
                        n = a.get('n', '')
                        for f, (is_own, spots) in wants.items():
                            if (f, n) not in here and is_own(n) and min(math.dist(a['p'], s) for s in spots) <= REACH:
                                here.add((f, n))
                                e = seen[f].setdefault(n, [0, a['p'], str(fp), ln])
                                e[0] += 1
    return seen


def floors(main, cache):
    """[(x, y, z, still seconds, record, line)]: every place a game's own Link stayed still 2 s or more in any run record
    (links[0] of the "s" lines; within 0.3 m) and did not then drop, cached per record by its size and time."""
    old = json.loads(cache.read_text(encoding='utf-8')) if cache.exists() else {}
    new, out = {}, []
    roots = [main / 'build'] + list((main / '.claude' / 'worktrees').glob('*/build'))
    for root in roots:
        for fp in root.rglob('check.jsonl'):
            try:
                st = fp.stat()
            except OSError:
                continue
            key, sig = str(fp), [st.st_size, int(st.st_mtime)]
            if key in old and old[key][0] == sig:
                rows = old[key][1]
            else:
                rows, s0 = [], None
                try:
                    fh = open(fp, encoding='utf-8', errors='replace')
                except OSError:
                    continue
                with fh:
                    for ln, line in enumerate(fh, 1):
                        if not line.startswith('{"k":"s"'):
                            continue
                        try:
                            r = json.loads(line)
                        except ValueError:
                            continue
                        if not r.get('links'):
                            continue
                        p, t = r['links'][0], r.get('world', r['t'])
                        if s0 is None or math.dist(p, s0[0]) > 0.3:
                            # (a spell that ends in a drop of more than 0.8 m was a put held in the air, not a floor:
                            # the dry runs' puts 3 m up were held still 2 s, then fell, build/dry-stands2)
                            if s0 is not None and s0[2] - s0[1] >= 2 and p[1] > s0[0][1] - 0.8:
                                rows.append([round(s0[0][0], 2), round(s0[0][1], 2), round(s0[0][2], 2), round(s0[2] - s0[1], 1), s0[3]])
                            s0 = [p, t, t, ln]
                        else:
                            s0[2] = t
                    if s0 is not None and s0[2] - s0[1] >= 2:
                        rows.append([round(s0[0][0], 2), round(s0[0][1], 2), round(s0[0][2], 2), round(s0[2] - s0[1], 1), s0[3]])
            new[key] = [sig, rows]
            out += [(x, y, z, dur, key, ln) for x, y, z, dur, ln in rows]
    cache.parent.mkdir(parents=True, exist_ok=True)
    cache.write_text(json.dumps(new), encoding='utf-8')
    return out


def floor_at(fl, put):
    """The recorded floor under a put: the still place within FLOOR_XZ m across nearest it in height, or None."""
    c = [f for f in fl if math.hypot(f[0] - put[0], f[2] - put[2]) <= FLOOR_XZ]
    return min(c, key=lambda f: abs(put[1] - f[1])) if c else None


def places(ps1):
    txt = ps1.read_text(encoding='utf-8')
    out = {}
    for m in re.finditer(r"@\{f = '([^']+)';(.*?)\}\s*$", txt, re.M):
        g = lambda k: (re.search(r"\b%s = '([^']*)'" % k, m.group(2)) or [None, None])[1]
        out.setdefault(m.group(1), {k: g(k) for k in ('a', 'b', 'names', 'counted', 'place')})
    return out


def own(x):
    """A test of a name: one of the place's enemies (its names, a trailing wildcard as a prefix; its counted names,
    each a prefix as check.py counts them)."""
    pats = [n for n in (x['names'] or '').split(',') if n] + [n for n in (x['counted'] or '').split(',') if n]
    exact = {p for p in pats if not p.endswith('*')}
    pres = [p.rstrip('*') for p in pats]
    return lambda n: n in exact or any(n.startswith(p) for p in pres)


def tour_prefix(names):
    """The tour's prefix: what all the place's own enemies' names found there begin with (the Horablin place has a
    Junior and a Dark, the Lizalfos place several kinds), cut back to a whole word of the name."""
    pre = os.path.commonprefix(sorted(names))
    if pre not in names and '_' in pre:
        pre = pre[:pre.rindex('_') + 1]
    return pre


def move_count(rom, verbs, brain, actor):
    """(moves, sequences) of the list survey.ps1 hands the tour for that actor (tools/coop_move_list.py's main)."""
    _, found = ml.moves(rom, verbs, actor)
    a = actor
    if a.endswith('*') or 'Pack/Actor/%s.pack.zs' % a not in rom.files:
        first = sorted(p for p in rom.files if p.startswith('Pack/Actor/' + a.rstrip('*')) and p.endswith('.pack.zs'))
        a = first[0][len('Pack/Actor/'):-len('.pack.zs')] if first else a
    seqs = ml.sequences(rom, a, brain) if brain else []
    return len(found), len(seqs)


def main():
    if len(sys.argv) < 5:
        sys.exit(__doc__)
    rom = RomFS(Path(sys.argv[1]))
    verbs = ml.read_verbs(sys.argv[2])
    bt = Path(sys.argv[2]).with_name('brain_verbs_ids.tsv')
    brain = ml.read_brain(bt) if bt.exists() else None
    pl = places(Path(sys.argv[3]))
    main_dir = repo_main()
    banc = banc_enemies(rom, main_dir / 'build' / 'tour_precheck_banc.tsv')
    fams = [f for f in sys.argv[4].split(',') if f]
    puts = {}   # family -> {A or B: x,y,z}
    for arg in sys.argv[5:]:
        if arg.startswith('@'):
            for l in Path(arg[1:]).read_text(encoding='utf-8-sig').splitlines():
                q = l.split('\t')[0].split('|')
                if len(q) >= 3:
                    puts.setdefault(q[0], {}).update({k: v for k, v in zip('AB', q[1:3]) if v != '-'})
        elif arg[:2] == 'W=':   # (a wake put, survey.ps1 -WakeA: a floor near the hidden enemy on purpose, not 12 m off)
            for f in fams:
                puts.setdefault(f, {})['W'] = arg[2:]
        elif arg[:2] in ('A=', 'B='):
            for f in fams:
                puts.setdefault(f, {})[arg[0]] = arg[2:]
    fl = floors(main_dir, main_dir / 'build' / 'tour_precheck_floors2.json')
    res, need_rec, found, mapped = {}, {}, {}, {}
    for f in fams:
        x = pl.get(f)
        if not x:
            res[f] = 'REFUSE: no place of that name in survey_places.ps1'
            continue
        spots = [tuple(float(v) for v in s.split(',')) for s in (x['a'], x['b']) if s]
        if not (x['names'] or x['counted']) or not spots:
            res[f] = 'REFUSE: the place has no names or no spots'
            continue
        is_own = own(x)
        near = sorted((min(math.dist(p, s) for s in spots), n, p, h) for n, p, h, _ in banc if is_own(n))
        near = [q for q in near if q[0] <= REACH]
        mapped[f] = ('%s p%s placed %.1f m from the nearer spot (%d of its enemies within %d m)' % (
            near[0][1], near[0][3], near[0][0], len(near), REACH), near[0][1], {q[1] for q in near}) if near else None
        need_rec[f] = (is_own, spots)
    seen = seen_in_records(main_dir, need_rec) if need_rec else {}
    for f, (is_own, spots) in need_rec.items():
        if seen.get(f):
            # (the most seen name that has moves: a Stalnox's bones are actors of their own, Enemy_Giant_Bone_Rib seen
            # in more records than the Enemy_Giant_Bone they make up, with no action root)
            ranked = sorted(seen[f].items(), key=lambda kv: -kv[1][0])
            n, (k, p, fp, ln) = next((kv for kv in ranked if sum(move_count(rom, verbs, brain, kv[0]))), ranked[0])
            m = mapped[f]
            found[f] = (n, '%s run there in %d records (first %.1f m from a spot, %s line %d); in the map: %s' % (
                n, k, min(math.dist(p, s) for s in spots), fp, ln, m[0] if m else 'none placed within %d m' % REACH),
                set(seen[f]))
        elif mapped[f]:
            found[f] = (mapped[f][1], mapped[f][0] + '; no record has it', mapped[f][2])
    for f in fams:
        if f in res:
            continue
        if f not in found:
            res[f] = 'REFUSE: none of its enemies (%s) is placed within %d m of either spot, nor seen there in any record' % (
                pl[f]['names'], REACH)
            continue
        n, where = found[f][:2]
        nm, ns = move_count(rom, verbs, brain, n)
        if nm + ns == 0:
            res[f] = 'REFUSE: %s; the move list for %s is empty (no move and no battle sequence)' % (where, n)
            continue
        # (the puts: on a recorded floor, and clear of the place's own enemies)
        x = pl[f]
        ens = [p for n2, p, h, _ in banc if own(x)(n2)] + [v[1] for v in seen.get(f, {}).values()]
        bad = []
        for k in 'AB':
            ps = puts.get(f, {}).get(k) or x[k.lower()]
            if not ps:   # (a place with no spot for this Link and no put given: the run would have nowhere to put it)
                bad.append('%s: no put given and the place has no %s spot' % (k, k.lower()))
                continue
            pt = tuple(float(v) for v in ps.split(','))
            fo = floor_at(fl, pt)
            if not fo:
                bad.append('%s put %s: no recorded floor within %.1f m across' % (k, ps, FLOOR_XZ))
            elif abs(pt[1] - fo[1]) > FLOOR_DY:
                bad.append('%s put %s: its recorded floor %.2f is %.1f m off its height (%s line %d)' % (k, ps, fo[1], pt[1] - fo[1], fo[4], fo[5]))
            near_en = min((math.dist(pt, q) for q in ens), default=None)
            if near_en is not None and near_en < CLEAR:
                bad.append('%s put %s: %.1f m from one of its enemies' % (k, ps, near_en))
        if puts.get(f, {}).get('W'):
            ps = puts[f]['W']
            pt = tuple(float(v) for v in ps.split(','))
            fo = floor_at(fl, pt)
            if not fo or abs(pt[1] - fo[1]) > FLOOR_DY:
                bad.append('wake put %s: %s' % (ps, 'no recorded floor' if not fo else 'its floor %.1f m off' % (pt[1] - fo[1])))
        res[f] = ('REFUSE: %s; %s' % (where, '; '.join(bad)) if bad
                  else 'OK: %s; %d moves and %d sequences for it; both puts on recorded floors, %d m or more from its enemies' % (
                      where, nm, ns, CLEAR))
    bad = 0
    for f in fams:
        print('%s: %s' % (f, res[f]))
        bad += res[f].startswith('REFUSE')
    for f in fams:
        if res[f].startswith('OK'):
            print('PREFIX %s %s %s' % (f, tour_prefix(found[f][2]), found[f][0]))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
