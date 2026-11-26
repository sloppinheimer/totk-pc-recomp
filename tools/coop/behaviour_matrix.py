"""The behaviour tour's matrix for one run: each row of its setup (tools/coop/behaviour_setups.txt) looked for in both
games' logs, as coop_enemy_act.c en_test_behave writes them ("coop: test: beh: ..."), and marked performed (the enemy's
own pick made it), shown on the copy or not, missing (not picked), setup unproven, or not set up. Every row is printed,
whatever happened.

    python tools/coop/behaviour_matrix.py <run folder with A\\totk.log and B\\totk.log> <setups file> <family> <setup>

The last line is "BEHAVIOURS: ...", which survey.ps1 puts in the batch line.
"""
import math
import os
import re
import sys

PERF_S = 0.5      # a sequence or a verb counts once it ran this long (the move tour's rule, coop_enemy_act.c PERF_US)
PRE_S, LAG_S = 0.1, 0.6   # the copy's window around its owner's (check.py's step judge: TOUR_PRE_S, TOUR_LAG_S)

WATCHED = re.compile(r'coop: test: beh: (\S+) ([0-9a-f]+) id ([0-9a-f]{16}) \((run here|a copy)\) watched')
T_LINE = re.compile(r'coop: test: beh: t ([\d.]+) (\S+) ([0-9a-f]+)(?: \((run here|a copy)\))?: (.*)$')
AS = re.compile(r'AS (\S+) \(after')
PICK_ON = re.compile(r'own pick seq (-?\d+) of brain verb (\d+) \(record')
OWN_NAME = re.compile(r'coop: en: own: (\S+) ([0-9a-f]{16})/')
POS = re.compile(r'coop: en: pos: (\d+) ([0-9a-f]{16}) \S+ (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) ')
PICK_H = re.compile(r'the nearest Link ([\d.]+) m across, h ([+-][\d.]+) m')
PICK_END = re.compile(r'own pick seq (-?\d+) of brain verb (-?\d+) ended after ([\d.]+) s \(its graph\'s status (-?\d+)\)')   # (-1: its graph already gone, not read)
VERB_ON = re.compile(r'slot 0 verb (\d+) started')
VERB_RAN = re.compile(r'slot 0 verb (\d+) ran ([\d.]+) s')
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
                    if v[1] is None and v[2] == int(x.group(1)):
                        v[1] = t
                        break
                continue
            x = VERB_ON.search(rest)
            if x:
                a['verbs'].append([t, None, int(x.group(1))])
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
                a.setdefault('fly', []).append((t, float(x.group(3)), float(x.group(4)), float(x.group(5)), float(x.group(6)), int(x.group(7), 16), x.group(1)))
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


FLY_M = 1.0   # (a let-go actor that moved this far across the ground within its second flew: a throw, not a drop)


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
    judged = judge_of(run)   # (the step judge's lines, when this run's check.py has it)
    disagree = []
    games = [read_game(os.path.join(run, g, 'totk.log')) for g in 'AB']
    last_t = max(g[1] for g in games)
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
            held = any(e[1] == {0: 0, 7: 3, 8: 4}.get(kind, -1) and e[2] == nm for _, _, a in owners for e in a['eq'])
            print(f"  setup: {nm} given in {'AB'[gi]} by the create, kind {kind} (it answered {r}): {'held' if held else 'never in its slot'}")
            if not held:
                void.append(f"{nm} never in its slot")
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
    n = {'performed': 0, 'copy': 0, 'missing': 0, 'unproven': 0, 'notset': 0, 'nocopy': 0, 'na': 0, 'hand': 0, 'stood': 0, 'dist': 0}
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
        except OSError:
            pass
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
    for g in games:
        ps = g[4].get('pos', {})
        tour = sorted(x for i in tids for x in ps.get(i, []))
        if not tour:
            continue
        for i, xs in ps.items():
            if i in watched or i.strip('0') == '' or not names.get(i, '').startswith('Enemy_'):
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
                vb = int(k[1:])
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
        if k == 'throw' and wins:   # (one release can give both a word and a flight: in time order, one per second)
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
            else:
                n['missing'] += 1
                print(f"  {r['label']}: missing (not picked){why}")
            continue
        n['performed'] += 1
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
        if k == 'thrown':
            ok = (any(ly == 0x10 and t0 - PRE_S <= t <= t1 + LAG_S for t, ly in cp['layer'])
                  or any(l10 and t0 - PRE_S <= tr <= t1 + LAG_S for tr, _, l10, _ in flights(cp)))
            miss = [] if ok else ["its copy's layer 0x10"]
        elif k == 'throw':   # (on the copy: the same enemy's let-go actor moved FLY_M within the window)
            # (every window, each against the other game's follows made while that game held the copy: a follow made
            # while it ran the enemy itself is its own throw, not the copy's. beh-p4b-unarmed-bokoblin took A's own throw
            # at 107141.9 for the copy of B's at 107131.0, and judged the first window only)
            per = []
            for wgi, w0, w1, wa in wins:
                wcp = copies.get((1 - wgi, wa['id']))
                cfl = [f for f in flights(wcp) if not own_at(wcp, f[0])] if wcp else []
                if not cfl:
                    per.append(None)
                    continue
                fl = [mv for tr, mv, _, _ in cfl if w0 - PRE_S <= tr <= w1 + LAG_S]
                per.append(max(fl) if fl else -1.0)
            jd = [x for x in per if x is not None]
            if not jd:   # (only a followed actor tells a throw on the copy; the release's word reads 0 there)
                n['nocopy'] += 1
                print(f"  {r['label']}: performed {len(wins)}x (first in {'AB'[gi]} at {t0:.1f}); on the copy: not judged (no copy's Lifter held an actor while its game was the copy, so no thrown actor's copy was followed)")
                continue
            if len(jd) < len(per):
                r['label'] += f" ({len(jd)} of {len(per)} windows judged: in the rest the copy's Lifter held nothing)"
            bad = [i for i, x in enumerate(per) if x is not None and x < FLY_M]
            ok = not bad
            miss = [] if ok else [f"its copy's thrown actor not thrown in {len(bad)} of {len(jd)} windows (first at {wins[bad[0]][1]:.1f}: "
                                  + ('moved %.1f m at most' % per[bad[0]] if per[bad[0]] >= 0 else 'let go only outside the window') + ')']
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
    for d in disagree:
        print(f"  disagreement: {d}")
    if judged:
        nj = [j for j in judged if j[2] == 'no']
        print(f"  the step judge over all windows: {len([j for j in judged if j[2] == 'yes'])} shown, {len(nj)} with keys missing"
              + ''.join(f"; {j[0]} ({j[1]}) missing {j[3]}" for j in nj[:12]))
    tot = len(rows)
    print(f"BEHAVIOURS: setup {setup}; held: {', '.join(held_names) or 'nothing'}; rows {tot}: performed {n['performed']} (shown on the copy {n['copy']}, not on the copy {n['performed'] - n['copy'] - n['nocopy'] - n['na'] - n['dist']}, not judged {n['nocopy'] + n['dist']}, the owner's choice only {n['na']}),"
          f" missing (not picked) {n['missing']}, setup unproven {n['unproven']}, not set up {n['notset']}"
          + (f"; missing windows at a hand-over {n['hand']}" if n['hand'] else '')
          + (f"; missing windows while the copy's game stood {n['stood']}" if n['stood'] else '')
          + (f"; place disturbed (another enemy within {DISTURB_M:.0f} m): {n['dist']} rows not judged, {', '.join(dist_ids)}" if dist_t else '') + (f"; VOID: {'; '.join(void)}" if void else ''))


if __name__ == '__main__':
    main()
