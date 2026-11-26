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
build/tour_precheck_banc.tsv of the main checkout (made once from the RomFS; delete it to read the map again). The
records are read once each: their still Links in the main checkout's build/tour_precheck_floors2.json, their enemies'
sightings in this checkout's build/tour_precheck_seen.json, each record again only when its size or time changes."""
import json, math, os, re, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent)); sys.path.insert(0, str(HERE))
from coop_mode_keys import RomFS   # noqa: E402
import byml   # noqa: E402
import coop_move_list as ml   # noqa: E402
from check import PARTS   # noqa: E402  (an enemy's parts made at run time, by name: check.py's own list)

REACH = 40.0
FLOOR_XZ, FLOOR_DY, CLEAR = 0.6, 1.0, 12.0
# (a put may stand up to FLOOR_BELOW over its floor: the Link drops onto it, as a strike put's 2.5 m does, and the run's fall
# guard voids only a drop of over 5 m from where it lands (run_pair.ps1). survey_places.ps1's spots were checked so, a stand
# within 0.5 m level and up to 3.5 m below; held to FLOOR_DY both ways, 44 of the 85 places were refused, most of them puts
# 1.0 to 1.6 m over their floors, the lead's pre-check count of 2026-11-26)
FLOOR_BELOW = 2.5
# The spawn tour (survey.ps1 -Moves -Spawn): the family's enemy made by game A's test spawn (TOTK_COOP_TEST_SPAWN at
# 30 s, announced and copied in game B as any run-time enemy, coop_spawn_sync.c) on an open floor, both Links on recorded
# stands 13 to 16 m from it, for a family whose own place gives no stand (no recorded floor 12 m clear of its enemies,
# an enemy that walks up to every rest, or one hidden until a Link is close). An arena per realm, from the recorded
# floors (build/tour_precheck_floors2.json): every floor a Link stood still on within 30 m of the stands lies within 3 m
# of their height, so a pushed Link has no drop to fall (a fall of 15 m voids a run, step6_run.ps1), and no enemy is
# placed within 50 m of the spawn [read: the records and the map's Banc files, 2026-11-25]. The sky families' enemies
# are the surface's actors (Chuchu_Junior, Keese_AllDay, Toby_Junior), made on the surface arena; the Depths families'
# on the Depths one (the Stals there are out by day).
#   surface: see the move below; Depths: the floor by build/moves-b9-Giant_D's stands, 24 floors within 30 m over 0.6 m of height,
#   the nearest placed enemy a Hinox 138 m off, the nearest boss a Frox 433 m off.
# No boss-class actor (BOSS) placed, or run in any record, within BOSS_REACH of an arena's spawn either: a flying one
# comes from farther than the 50 m rule. The first Depths arena (336 -515 -3121) had a King Gleeok placed 51 m off that
# joined every fight there, its boss bar up and its beam on the arena (the tester, the re-tour of 2026-11-25), so its
# runs' Drake_Mix lines were the arena's own.
#   The surface arena moved 2026-11-26 from (-42.1 131.4 546.3), 56 to 100 m from a Bokoblin camp (ARENA_CLEAR), to the
#   recorded floor tools/coop/arena_spots.py finds with no enemy placed within 100 m. Its only other candidates lie in the
#   Lynel place's fighting ground near -1554 215 -139 (the place's own Lynel_Junior ran within 4 m of them in 135 records). The
#   nearest placed enemy a Bokoblin_Junior 105 m off, 323 floors within 80 m. The records saw the camp's Bokoblins
#   within 48 m of it once (build/step4a/fixed), a night Keese 46 m off, a Yiga ambush 57 m off.
ARENAS = {
    'surface': {'a': (-2.3, 131.5, 454.2), 'b': (-5.2, 131.4, 453.8), 's': (0.1, 131.1, 440.9)},
    'depths': {'a': (-4283.1, -387.8, 3350.3), 'b': (-4271.8, -387.7, 3322.4), 's': (-4275.1, -388.0, 3337.0)},
}
# (the Frox, Mogurudo_Junior to _Senior, but not Mogurudo_Baby_Junior: a small one the game places by itself around
# the Depths, made at run time as the swarms are (36 in build/moves-r7 Bokoblin_D, one 148 m from the Depths arena), so
# every Depths spawn tour was refused for it; the 50 m rule for placed enemies is the one that fits it)
BOSS = re.compile(r'^Enemy_(Drake|DungeonBoss|Sandworm|Ganondorf|PhantomGanon|\w+_Underground|Mogurudo(?!_Baby)|Assassin_Senior)')
BOSS_REACH = 300.0
# No enemy of any name placed within ARENA_CLEAR m of an arena's spawn. The 50 m rule let the surface arena sit 56 to
# 100 m from a Bokoblin camp: the Lynel one-hand pair's Lynel walked 53 m from its spawn after the Links' puts and five
# camp Bokoblins came within 2 to 12 m of it, so every window of four attack rows read "place disturbed" (another enemy
# within 20 m, behaviour_matrix.py), build/beh-lynel-one-hand2; the swap-nearer pair lost its rows to the same camp.
# 100 m is the 53 m walk plus the 20 m disturbed rule plus a camp's own spread of about 25 m.
ARENA_CLEAR = 100.0
def realm(spots):
    return 'depths' if min(s[1] for s in spots) < -150 else 'surface'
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


_RECORDS = {}


def record_files(main):
    """[(path, [size, mtime])] of every run record (check.jsonl) under the main checkout's and the worktrees' build
    folders: one os.walk shared by both scans (two pathlib rglob walks took 45 s of a 130 s run, 2026-11-26)"""
    # (and the walk itself kept in this checkout's build/tour_precheck_dirs.json: a folder is listed again only when its
    # own time changed, which an entry made or removed in it changes; else its subfolders and whether it holds a record
    # are the cache's. The full walk lists 4.2 million entries, 9 s of a cached run, most in folders of frames and shots)
    if main not in _RECORDS:
        cache = HERE.parents[1] / 'build' / 'tour_precheck_dirs.json'
        try:
            old = json.loads(cache.read_text(encoding='utf-8')) if cache.exists() else {}
        except ValueError:
            old = {}
        new, out = {}, []
        todo = [str(r) for r in reversed([main / 'build'] + list((main / '.claude' / 'worktrees').glob('*/build')))]
        while todo:
            d = todo.pop()
            try:
                mt = os.stat(d).st_mtime_ns
            except OSError:
                continue
            e = old.get(d)
            if not e or e[0] != mt:
                subs, has = [], False
                try:
                    with os.scandir(d) as it:
                        for x in it:
                            if x.is_dir(follow_symlinks=False):
                                subs.append(x.name)
                            elif x.name == 'check.jsonl':
                                has = True
                except OSError:
                    continue
                e = [mt, subs, has]
            new[d] = e
            todo += [os.path.join(d, s) for s in reversed(e[1])]   # (os.walk's order: which record is "first" stays)
            if e[2]:
                fp = os.path.join(d, 'check.jsonl')
                try:
                    st = os.stat(fp)
                except OSError:
                    continue
                out.append((fp, [st.st_size, int(st.st_mtime)]))
        cache.parent.mkdir(parents=True, exist_ok=True)
        cache.write_text(json.dumps(new), encoding='utf-8')
        _RECORDS[main] = out
    return _RECORDS[main]


SEEN_CELL = 2.0   # (a record's enemy sightings kept one per 2 m cell: a reach is judged on that cell's first sighting, at most 1.4 m off the original)


def seen_index(main, cache):
    """{record: [[name, [[x, y, z, line], ...]], ...]}: every Enemy_ actor each record's "s" lines list, its sightings in
    the record's order, the first in each SEEN_CELL m cell kept, cached per record by its size and time like floors()
    (the full read took 60 s of every run, 2026-11-26)"""
    try:
        old = json.loads(cache.read_text(encoding='utf-8')) if cache.exists() else {}
    except ValueError:
        old = {}
    if old.get('v') != 1:
        old = {}
    new, changed = {'v': 1}, False
    for fp, sig in record_files(main):
        if fp in old and old[fp][0] == sig:
            new[fp] = old[fp]
            continue
        changed = True
        names, cells = {}, set()
        try:
            fh = open(fp, encoding='utf-8', errors='replace')
        except OSError:
            continue
        with fh:
            for ln, line in enumerate(fh, 1):
                if not line.startswith('{"k":"s"') or '"a":[{' not in line:
                    continue
                try:
                    r = json.loads(line)
                except ValueError:
                    continue
                for a in r.get('a') or []:
                    n, p = a.get('n', ''), a.get('p')
                    if not n.startswith('Enemy_') or not p:
                        continue
                    c = (n, int(p[0] // SEEN_CELL), int(p[1] // SEEN_CELL), int(p[2] // SEEN_CELL))
                    if c not in cells:
                        cells.add(c)
                        names.setdefault(n, []).append([round(p[0], 2), round(p[1], 2), round(p[2], 2), ln])
        new[fp] = [sig, list(names.items())]
    if changed or len(new) != len(old):
        cache.parent.mkdir(parents=True, exist_ok=True)
        cache.write_text(json.dumps(new), encoding='utf-8')
    del new['v']
    return {fp: v[1] for fp, v in new.items()}


def own_tour(fp, n):
    r"""whether boss n, seen in record file fp (...\<family folder>\A|B\<file>), is not a boss that came to the arena on
    its own: the arena's boss rule is for those. The King Gleeok's spawn tours of 2026-11-26 made their boss on the
    surface arena, and their own records then made the arena refuse every later spawn tour (CaveMaster_S, the
    Lizalfos_PopUp fallback, queue3's setups). So a record whose own toured family is a boss family (its folder's name
    after a last '-' or space, less a _S/_D/_Dummy suffix, matching BOSS as Enemy_<family>) owns every boss name in it,
    its parts and bullets too (Rito_Underground: Enemy_DungeonBoss_Rito_SpreadBullet); and a game's working logs folder
    (build\v143*\logs) is the last run's copy, judged by its record, not a record of its own"""
    parts = re.split(r'[\\/]', fp)
    if len(parts) < 3:
        return False
    if parts[-2].lower() == 'logs':
        return True
    fam = re.sub(r'_(S|D|Dummy)$', '', re.split(r'[- ]', parts[-3])[-1])
    return bool(fam) and bool(BOSS.match('Enemy_' + fam))


def seen_in_records(main, wants):
    """{family: {name: [records, place, record, line]}}: the family's enemies the games ran within REACH of its spots,
    by name, each counted once a record (its first sighting's place, record and line, from seen_index). wants: {family:
    (test of a name, spots[, reach in m, REACH if left out])}."""
    wants = {f: (w[0], w[1], w[2] if len(w) > 2 else REACH) for f, w in wants.items()}
    seen = {f: {} for f in wants}
    idx = seen_index(main, HERE.parents[1] / 'build' / 'tour_precheck_seen.json')   # (this checkout's own build folder)
    for fp, names in idx.items():
        for n, ps in names:
            for f, (is_own, spots, reach) in wants.items():
                if not is_own(n):
                    continue
                if isinstance(f, tuple) and f[0] == 'boss' and own_tour(fp, n):
                    continue
                q = next((q for q in ps if min(math.dist(q[:3], s) for s in spots) <= reach), None)
                if q is not None:
                    e = seen[f].setdefault(n, [0, q[:3], fp, q[3]])
                    e[0] += 1
    return seen


def floors(main, cache):
    """[(x, y, z, still seconds, record, line)]: every place a game's own Link stayed still 2 s or more in any run record
    (links[0] of the "s" lines; within 0.3 m) and did not then drop, cached per record by its size and time."""
    old = json.loads(cache.read_text(encoding='utf-8')) if cache.exists() else {}
    new, out = {}, []
    for fp, sig in record_files(main):   # (the records from record_files' one walk)
        if fp in old and old[fp][0] == sig:
            rows = old[fp][1]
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
        new[fp] = [sig, rows]
        out += [(x, y, z, dur, fp, ln) for x, y, z, dur, ln in rows]
    cache.parent.mkdir(parents=True, exist_ok=True)
    cache.write_text(json.dumps(new), encoding='utf-8')
    return out


def burns(main, cache):
    """[(x, y, z, record, line)]: every place a game's own Link burned on and on in any run record: a "Chemical_Fire"
    effect on its own Link (the record's "e" lines) followed by its burn voice PV303 for BURN_S or more with no gap over
    BURN_GAP_S, at the place of its "s" line at the burn's start; cached per record by its size and time.
    night-moves/Moriblin_D: both Links caught fire at their puts in the Depths 28 to 33 s in and burned to the run's end,
    537 and 541 s of PV303, "just the links in an empty arena on fire forever" (the tester, 2026-11-26). A blow of fire
    is not one: PV303 is the Link's damage voice too, and no other night record's own Link has a spell over 51 s. Nor a
    fire that came with a blow on the Link (an "h" row on it within BURN_HIT_S before): an enemy's fire, not the
    ground's. build/moves-b1/Bokoblin_Bone's 120 s burn was a Stal Bokoblin's (p611e5d4135541238) fire arrows, a shot
    on B's Link 0.02 s before each fire and every 3 s, the lead's review of d5727d421. Only that fire is passed over:
    an earlier fire with no blow before it still starts a spell, so a Link knocked into a floor fire counts. An "h" row
    on the Link ("a" the Link) is a blow it took; its own blows name it as "by" (check.py cause_at), and they do not
    count. The cache holds BURN_RULES: a
    change of the rules reads every record again"""
    raw = json.loads(cache.read_text(encoding='utf-8')) if cache.exists() else {}
    old = raw.get('recs', {}) if raw.get('rules') == BURN_RULES else {}
    new, out = {}, []
    for fp, sig in record_files(main):
        if fp in old and old[fp][0] == sig:
            rows = old[fp][1]
        else:
            rows, me, here, fire, spell, hit = [], None, None, None, None, None   # (spell: [start t, last t, place, line])
            try:
                fh = open(fp, encoding='utf-8', errors='replace')
            except OSError:
                continue
            with fh:
                for ln, line in enumerate(fh, 1):
                    if line.startswith('{"k":"s"'):
                        try:
                            r = json.loads(line)
                        except ValueError:
                            continue
                        me = r.get('me', me)
                        if r.get('links'):
                            here = r['links'][0]
                        continue
                    if not line.startswith('{"k":"e"') or me is None or here is None or ('Chemical_Fire' not in line and 'PV303' not in line and '"w":"h"' not in line):
                        continue
                    try:
                        r = json.loads(line)
                    except ValueError:
                        continue
                    if r.get('a') != 'L%d' % me:
                        continue
                    t = r.get('t', 0)
                    if r.get('w') == 'h':
                        hit = t
                    elif r.get('key') == 'Chemical_Fire':
                        if hit is None or t - hit > BURN_HIT_S:   # (one after a blow is passed over; an earlier fire stays)
                            fire = t
                    elif r.get('key') == 'PV303' and r.get('w') == 't':
                        if spell and t - spell[1] <= BURN_GAP_S:
                            spell[1] = t
                            continue
                        if spell and spell[1] - spell[0] >= BURN_S:
                            rows.append([round(spell[2][0], 2), round(spell[2][1], 2), round(spell[2][2], 2), spell[3]])
                        spell = [t, t, list(here), ln] if fire is not None and 0 <= t - fire <= BURN_GAP_S else None
            if spell and spell[1] - spell[0] >= BURN_S:
                rows.append([round(spell[2][0], 2), round(spell[2][1], 2), round(spell[2][2], 2), spell[3]])
        new[fp] = [sig, rows]
        out += [(x, y, z, fp, ln) for x, y, z, ln in rows]
    cache.parent.mkdir(parents=True, exist_ok=True)
    cache.write_text(json.dumps({'rules': BURN_RULES, 'recs': new}), encoding='utf-8')
    return out


BURN_S, BURN_GAP_S, BURN_HIT_S = 120.0, 6.0, 3.0
BURN_RULES = 'burns 3:spell %g s, gap %g s, no blow %g s before' % (BURN_S, BURN_GAP_S, BURN_HIT_S)


# (no put where a Link caught fire: a recorded burn within BURN_XZ across and BURN_DY in height, burns above)
BURN_XZ, BURN_DY = 10.0, 5.0


def burn_near(bu, put):
    """the recorded burn nearest the put within BURN_XZ and BURN_DY, or None"""
    c = [b for b in bu if math.hypot(b[0] - put[0], b[2] - put[2]) <= BURN_XZ and abs(b[1] - put[1]) <= BURN_DY]
    return min(c, key=lambda b: math.hypot(b[0] - put[0], b[2] - put[2])) if c else None


def rules_of(bad):
    """A refusal's rules, named first on its line ("REFUSE [floor, clear]: ..."): the lead could not tell which rule
    refused the Boss place from its line, 2026-11-26. The rules: place (in survey_places.ps1 with names and spots),
    actor (the spawn tour has one to make), moves (a move or a battle sequence), reach (one of its enemies within REACH
    of a spot), put (each Link has one), floor (each put or stand on a recorded floor, from FLOOR_DY under it to FLOOR_BELOW over it),
    clear (each put CLEAR or more from its enemies, an arena's stands that far from its spawn), drop (drop_near), fire
    (no put or stand where a Link burned on and on, burns), arena (no enemy of its
    name within REACH of the arena), boss (no boss near the arena)"""
    return '[%s]' % ', '.join(dict.fromkeys(r for r, _ in bad))


def floor_ok(put, fo):
    """whether the put stands from FLOOR_DY under its floor fo to FLOOR_BELOW over it"""
    return -FLOOR_DY <= put[1] - fo[1] <= FLOOR_BELOW


# (no cliff near a put: a recorded floor DROP_M or more below it within DROP_XZ across, and at least as far down as across.
# The tour leaves a Link where it stands while it is within 30 m of its enemy (TOTK_COOP_TEST_STRIKE_FAR), and the fight
# pushes it: Horablin's A Link went 2 to 5 m west at its 59, 73, 85 and 106 s with no blow taken and over a 42 m drop
# 15 m from its spot, so the checker judged only the record before it and 15 steps read "no copy", build/night-moves/
# Horablin. A slope less steep than that is walked, not fallen)
DROP_XZ, DROP_M = 20.0, 8.0


def drop_near(fl, put):
    """the recorded floor of the steepest drop near the put (DROP_XZ, DROP_M above), or None"""
    # (a low floor with a recorded floor at the put's level above it, within 3 m across and 3 m of the put's height, is
    # a level under the ground, a cave's, not the foot of a cliff: Horablin's spots have one 115 m down 7 m off)
    near = [f for f in fl if math.hypot(f[0] - put[0], f[2] - put[2]) <= DROP_XZ + 3.0]
    level = [f for f in near if abs(f[1] - put[1]) <= 3.0]
    def open_below(f):
        return not any(math.hypot(g[0] - f[0], g[2] - f[2]) <= 3.0 for g in level)
    c = [f for f in near if put[1] - f[1] >= DROP_M and put[1] - f[1] >= math.hypot(f[0] - put[0], f[2] - put[2])
         and math.hypot(f[0] - put[0], f[2] - put[2]) <= DROP_XZ and open_below(f)]
    return max(c, key=lambda f: put[1] - f[1]) if c else None


def floor_at(fl, put):
    """The recorded floor under a put: the still place within FLOOR_XZ m across that floor_ok takes, nearest it in
    height; else the nearest in height at all (for the refusal's line), or None."""
    c = [f for f in fl if math.hypot(f[0] - put[0], f[2] - put[2]) <= FLOOR_XZ]
    ok = [f for f in c if floor_ok(put, f)]
    return min(ok or c, key=lambda f: abs(put[1] - f[1])) if c else None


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


def run_name(rom, n):
    """The name a made actor runs under: a *_Dummy actor runs without its "_Dummy" when that actor's pack exists, as
    the map's Enemy_Treant_Broadleaf_Dummy runs as Enemy_Treant_Broadleaf. night-moves/Treant_D's spawn tour made
    Enemy_Treant_E_Dummy, which ran as "Enemy_Treant_E 15f5cb590 (run here)"; asked of Enemy_Treant_E_Dummy*, the tour
    found no living one, 0 of 4 steps (the lead, 2026-11-26). The running actor's pack is also the one its moves are
    read from: Enemy_Treant_E has 4 moves and 2 battle sequences, its Dummy's pack 4 and none."""
    r = n[:-len('_Dummy')] if n.endswith('_Dummy') else n
    return r if 'Pack/Actor/%s.pack.zs' % r in rom.files else n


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
    spawn = 'SPAWN' in sys.argv[5:]   # (the spawn tour: ARENAS)
    for arg in sys.argv[5:]:
        if arg == 'SPAWN':
            continue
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
    bu = burns(main_dir, main_dir / 'build' / 'tour_precheck_burns.json')
    res, need_rec, found, mapped = {}, {}, {}, {}
    for f in fams:
        x = pl.get(f)
        if not x:
            res[f] = 'REFUSE [place]: no place of that name in survey_places.ps1'
            continue
        spots = [tuple(float(v) for v in s.split(',')) for s in (x['a'], x['b']) if s]
        if not (x['names'] or x['counted']) or not spots:
            res[f] = 'REFUSE [place]: the place has no names or no spots'
            continue
        is_own = own(x)
        near = sorted((min(math.dist(p, s) for s in spots), n, p, h) for n, p, h, _ in banc if is_own(n))
        near = [q for q in near if q[0] <= REACH]
        mapped[f] = ('%s p%s placed %.1f m from the nearer spot (%d of its enemies within %d m)' % (
            near[0][1], near[0][3], near[0][0], len(near), REACH), near[0][1], {q[1] for q in near}) if near else None
        need_rec[f] = (is_own, spots)
    # (the spawn tour's arenas: the boss-class actors the records ran within BOSS_REACH of each, in the same pass)
    boss_rec = {('boss', rn): (BOSS.match, [ar['s']], BOSS_REACH) for rn, ar in ARENAS.items()} if spawn else {}
    seen = seen_in_records(main_dir, {**need_rec, **boss_rec}) if need_rec else {}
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
    made = {}   # family -> (actor, arena name, arena): the spawn tour's
    for f in fams:
        if f in res or not spawn:
            continue
        # (the actor: the name the games ran at the family's own place, else the map's there, else its first exact name)
        x = pl[f]
        exact = [n for n in (x['names'] or '').split(',') if n and not n.endswith('*')]
        n = found[f][0] if f in found else (exact[0] if exact else None)
        if not n or 'Pack/Actor/%s.pack.zs' % n not in rom.files:
            res[f] = 'REFUSE [actor]: the spawn tour has no actor to make (%s; names %s)' % (n or 'none found', x['names'])
            continue
        spots = need_rec[f][1]
        rn = realm(spots)
        ar = ARENAS[rn]
        nm, ns = move_count(rom, verbs, brain, run_name(rom, n))
        if nm + ns == 0:
            res[f] = 'REFUSE [moves]: the move list for %s is empty (no move and no battle sequence)' % run_name(rom, n)
            continue
        bad = []
        for k in 'ab':
            pt = ar[k]
            fo = floor_at(fl, pt)
            if not fo or not floor_ok(pt, fo):
                bad.append(('floor', "the %s arena's %s stand %s: %s" % (rn, k.upper(), pt, 'no recorded floor' if not fo else 'its floor %.1f m off' % (pt[1] - fo[1]))))
            if math.dist(pt, ar['s']) < CLEAR:
                bad.append(('clear', "the %s arena's %s stand is %.1f m from the spawn" % (rn, k.upper(), math.dist(pt, ar['s']))))
            bn = burn_near(bu, pt)
            if bn:
                bad.append(('fire', "the %s arena's %s stand %s: a Link caught fire %.1f m from it (%s line %d)" % (rn, k.upper(), pt, math.hypot(bn[0] - pt[0], bn[2] - pt[2]), bn[3], bn[4])))
        # (an enemy of the tour's prefix placed within its reach of the arena would be asked the moves too)
        other = [q for q in banc if q[0].startswith(n) and math.dist(q[1], ar['s']) <= REACH]
        if other:
            bad.append(('arena', '%d %s placed within %d m of the %s arena' % (len(other), n, REACH, rn)))
        # (and no enemy of any name placed within ARENA_CLEAR: it joins the toured enemy's fight, ARENA_CLEAR says why)
        camp = sorted((math.dist(q[1], ar['s']), q[0]) for q in banc if math.dist(q[1], ar['s']) <= ARENA_CLEAR)
        if camp:
            bad.append(('arena', '%d enemies placed within %d m of the %s arena, the nearest %s %.0f m' % (
                len(camp), ARENA_CLEAR, rn, camp[0][1], camp[0][0])))
        # (a boss-class actor near: it joins the fight from farther than an enemy walks, ARENAS says why)
        bosses = sorted((math.dist(q[1], ar['s']), q[0]) for q in banc if BOSS.match(q[0]) and math.dist(q[1], ar['s']) <= BOSS_REACH)
        if bosses:
            bad.append(('boss', '%s placed %.0f m from the %s arena (a boss: %d m or more)' % (bosses[0][1], bosses[0][0], rn, BOSS_REACH)))
        for bn, (k, p, fp, ln) in sorted(seen.get(('boss', rn), {}).items()):
            bad.append(('boss', '%s run %.0f m from the %s arena in %d records (%s line %d)' % (bn, math.dist(p, ar['s']), rn, k, fp, ln)))
        if bad:
            res[f] = 'REFUSE %s: spawn tour of %s: %s' % (rules_of(bad), n, '; '.join(t for _, t in bad))
            continue
        made[f] = (n, rn, ar)
        res[f] = 'OK: spawn tour: %s made by game A at 30 s on the %s arena (%s), both Links %.0f and %.0f m from it on recorded stands; %d moves and %d sequences for it' % (
            n, rn, ','.join('%.1f' % v for v in ar['s']), math.dist(ar['a'], ar['s']), math.dist(ar['b'], ar['s']), nm, ns)
    for f in fams:
        if f in res:
            continue
        if f not in found:
            res[f] = 'REFUSE [reach]: none of its enemies (%s) is placed within %d m of either spot, nor seen there in any record' % (
                pl[f]['names'], REACH)
            continue
        n, where = found[f][:2]
        nm, ns = move_count(rom, verbs, brain, n)
        if nm + ns == 0:
            res[f] = 'REFUSE [moves]: %s; the move list for %s is empty (no move and no battle sequence)' % (where, n)
            continue
        # (the puts: on a recorded floor, and clear of the place's own enemies. Not of their parts: a Talus's arm thrown
        # at a Link lies where it landed, and the night's move tour's own record of Golem_D saw its Lower_Arm_R first
        # 6.4 m from the B put, which refused the next tour at the same puts; check.py PARTS names an enemy's parts
        # made at run time (a Talus's arms, a Stal head, a Stalnox's eye and thrown bones), and a Talus's weak point is
        # one too)
        x = pl[f]
        part = lambda n2: 'WeakPoint' in n2 or any(pt.match(n2) for _, pt in PARTS)
        ens = [p for n2, p, h, _ in banc if own(x)(n2) and not part(n2)] + [v[1] for n2, v in seen.get(f, {}).items() if not part(n2)]
        bad = []
        for k in 'AB':
            ps = puts.get(f, {}).get(k) or x[k.lower()]
            if not ps:   # (a place with no spot for this Link and no put given: the run would have nowhere to put it)
                bad.append(('put', '%s: no put given and the place has no %s spot' % (k, k.lower())))
                continue
            pt = tuple(float(v) for v in ps.split(','))
            fo = floor_at(fl, pt)
            if not fo:
                bad.append(('floor', '%s put %s: no recorded floor within %.1f m across' % (k, ps, FLOOR_XZ)))
            elif not floor_ok(pt, fo):
                bad.append(('floor', '%s put %s: its recorded floor %.2f is %.1f m off its height (%s line %d)' % (k, ps, fo[1], pt[1] - fo[1], fo[4], fo[5])))
            near_en = min((math.dist(pt, q) for q in ens), default=None)
            if near_en is not None and near_en < CLEAR:
                bad.append(('clear', '%s put %s: %.1f m from one of its enemies' % (k, ps, near_en)))
            dr = drop_near(fl, pt)
            if dr:
                bad.append(('drop', '%s put %s: a recorded floor %.0f m below it %.0f m across (%s line %d)' % (k, ps, pt[1] - dr[1], math.hypot(dr[0] - pt[0], dr[2] - pt[2]), dr[4], dr[5])))
            bn = burn_near(bu, pt)
            if bn:
                bad.append(('fire', '%s put %s: a Link caught fire %.1f m from it (%s line %d)' % (k, ps, math.hypot(bn[0] - pt[0], bn[2] - pt[2]), bn[3], bn[4])))
        if puts.get(f, {}).get('W'):
            ps = puts[f]['W']
            pt = tuple(float(v) for v in ps.split(','))
            fo = floor_at(fl, pt)
            if not fo or not floor_ok(pt, fo):
                bad.append(('floor', 'wake put %s: %s' % (ps, 'no recorded floor' if not fo else 'its floor %.1f m off' % (pt[1] - fo[1]))))
        res[f] = ('REFUSE %s: %s; %s' % (rules_of(bad), where, '; '.join(t for _, t in bad)) if bad
                  else 'OK: %s; %d moves and %d sequences for it; both puts on recorded floors, %d m or more from its enemies' % (
                      where, nm, ns, CLEAR))
    bad = 0
    for f in fams:
        print('%s: %s' % (f, res[f]))
        bad += res[f].startswith('REFUSE')
    for f in fams:
        if res[f].startswith('OK') and f in made:   # (the spawn tour: the made actor alone is asked; where to make it and stand)
            n, rn, ar = made[f]
            run = run_name(rom, n)
            print('PREFIX %s %s %s' % (f, run, run))
            print('SPAWN %s %s %s %s %s' % (f, n, *(','.join('%.1f' % v for v in ar[k]) for k in 'sab')))
        elif res[f].startswith('OK'):
            # (a place no record has: the map's *_Dummy name, run without its "_Dummy", run_name)
            print('PREFIX %s %s %s' % (f, tour_prefix([run_name(rom, q) for q in found[f][2]]), run_name(rom, found[f][0])))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
