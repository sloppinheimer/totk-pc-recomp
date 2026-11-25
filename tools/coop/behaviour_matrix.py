"""The behaviour tour's matrix for one run: each row of its setup (tools/coop/behaviour_setups.txt) looked for in both
games' logs, as coop_enemy_act.c en_test_behave writes them ("coop: test: beh: ..."), and marked performed (the enemy's
own pick made it), shown on the copy or not, missing (not picked), setup unproven, or not set up. Every row is printed,
whatever happened.

    python tools/coop/behaviour_matrix.py <run folder with A\\totk.log and B\\totk.log> <setups file> <family> <setup>

The last line is "BEHAVIOURS: ...", which survey.ps1 puts in the batch line.
"""
import os
import re
import sys

PERF_S = 0.5      # a sequence or a verb counts once it ran this long (the move tour's rule, coop_enemy_act.c PERF_US)
PRE_S, LAG_S = 0.1, 0.6   # the copy's window around its owner's (check.py's step judge: TOUR_PRE_S, TOUR_LAG_S)

WATCHED = re.compile(r'coop: test: beh: (\S+) ([0-9a-f]+) id ([0-9a-f]{16}) \((run here|a copy)\) watched')
T_LINE = re.compile(r'coop: test: beh: t ([\d.]+) (\S+) ([0-9a-f]+)(?: \((run here|a copy)\))?: (.*)$')
AS = re.compile(r'AS (\S+) \(after')
PICK_ON = re.compile(r'own pick seq (-?\d+) of brain verb (\d+) \(record')
PICK_END = re.compile(r'own pick seq (-?\d+) of brain verb (-?\d+) ended after ([\d.]+) s \(its graph\'s status (\d+)\)')
VERB_ON = re.compile(r'slot 0 verb (\d+) started')
VERB_RAN = re.compile(r'slot 0 verb (\d+) ran ([\d.]+) s')
EQ = re.compile(r'equipment slot (\d) (\S+) -> (\S+)')
ROW = re.compile(r'equipment row (\d): (valid|empty or not valid), (in hand|not in hand)')
LIFT = re.compile(r'lifter state (-?\d+) -> (\d+)')
RELEASE = re.compile(r'lifter released: how (\d+)')
LAYER = re.compile(r'rigid body layer ([0-9a-f]+) -> ([0-9a-f]+)')
GIVEN = re.compile(r'coop: test: beh: t [\d.]+ \S+ [0-9a-f]+: given (\S+) by the equipment create, kind (\d+) \(it answered ([0-9a-f]+)\)')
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
        out.append({'label': label.strip(), 'key': key.rstrip('?').strip(), 'unproven': unproven})
    return out


def read_game(path):
    """per actor pointer: {'id', 'name', 'own', 'as': [(t, cmd)], 'picks': [(t0, t1|None, seq, verb, status)],
    'verbs': [(t0, t1|None, verb)], 'eq': [(t, slot, new)]}; and the log's last stamp"""
    acts, last_t, given, spawns = {}, 0.0, [], []
    if not os.path.exists(path):
        return acts, last_t, given, spawns
    with open(path, encoding='utf-8', errors='replace') as f:
        for l in f:
            if 'coop: spawn ' in l:
                m = SPAWN.search(l)
                if m:
                    spawns.append((m.group(1), m.group(2)))
            if 'test: beh:' not in l:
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
                continue
            x = LAYER.search(rest)
            if x:   # (research enemy R75: a thrown actor's rigid body layer 0x10; a candidate judge)
                a['layer'].append((t, int(x.group(2), 16)))
                continue
            x = RELEASE.search(rest)
            if x:   # (research enemy R75: L+0x174 at the release, 2 throw, 3 ThrowObjectByKey)
                a['rel'].append((t, int(x.group(1))))
                continue
            x = LIFT.search(rest)
            if x:   # (L+0x98: 3 held)
                a['lift'].append((t, int(x.group(2))))
                continue
            x = ROW.search(rest)
            if x:   # (research enemy R75 point 4: the row valid as the game reads it, and the in-hand byte)
                a.setdefault('rows', []).append((t, int(x.group(1)), x.group(2) == 'valid', x.group(3) == 'in hand'))
                continue
            x = EQ.search(rest)
            if x:
                a['eq'].append((t, int(x.group(1)), x.group(3)))
    return acts, last_t, given, spawns


JUDGE = re.compile(r'^  step (\d+) \((.*?)\) in ([AB])(?: on [^:]*)?: (?:shown on the copy: (yes|no)(?:, missing (\[[^\]]*\]))?|(not judged|its owner made no effect))')


def judge_of(run):
    """check.py's step judge (moblin's, in main's tools/coop/check.py): [(game, what, 'yes'|'no'|'none', missing)]"""
    out = []
    p = os.path.join(run, 'check.txt')
    if not os.path.exists(p):
        return out
    with open(p, encoding='utf-8', errors='replace') as f:
        for l in f:
            m = JUDGE.match(l.rstrip('\n'))
            if m:
                out.append((m.group(3), m.group(2), m.group(4) or 'none', m.group(5) or ''))
    return out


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
    # (the toured enemy: the first prefix's, in whichever game ran it; its copy is the other game's actor of that id)
    owners = [(gi, ptr, a) for gi, g in enumerate(games) for ptr, a in g[0].items() if a['own'] and a['name'].startswith(first)]
    copies = {}
    for gi, g in enumerate(games):
        for ptr, a in g[0].items():
            if not a['own'] and a['id']:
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
    print(f"  the toured enemy: {', '.join(sorted({a['name'] + ' ' + (a['id'] or '?') + ' run by ' + 'AB'[gi] for gi, _, a in owners})) or 'none'}; held: {', '.join(held_names) or 'nothing'}")
    n = {'performed': 0, 'copy': 0, 'missing': 0, 'unproven': 0, 'notset': 0, 'nocopy': 0}
    for r in rows:
        k = r['key']
        if k.startswith('-'):
            n['notset'] += 1
            print(f"  {r['label']}: not set up ({k[1:]})")
            continue
        wins = []   # (game, t0, t1, actor) of each time the row's move ran long enough
        if k == 'thrown':
            for gi, g in enumerate(games):
                for ptr, a in g[0].items():
                    if a['own']:
                        wins += [(gi, t, t + 1.0, a) for t, ly in a['layer'] if ly == 0x10]
        for gi, _, a in owners:
            if k.startswith('s') and ':' in k:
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
            elif k == 'throw':   # (released as a throw)
                for t, how in a['rel']:
                    if how in (2, 3):
                        wins.append((gi, t, t + 1.0, a))
            elif k.startswith('eq'):
                s = int(k[2:])
                if a.get('rows'):   # (held = the row valid; whether it was ever drawn, said beside it)
                    wins += [(gi, t, t, a) for t, sl, ok, _ in a['rows'] if sl == s and ok][:1]
                else:
                    for t, sl, new in a['eq']:
                        if sl == s and new != '-':
                            wins.append((gi, t, t, a))
        if wins and k.startswith('eq') and wins[0][3].get('rows'):
            s = int(k[2:])
            drawn = [t for t, sl, ok, ih in wins[0][3]['rows'] if sl == s and ok and ih]
            r['label'] += f" (drawn: {'yes, first at %.1f' % drawn[0] if drawn else 'NO, held in its row but never in hand'})"
        if not wins:
            if r['unproven']:
                n['unproven'] += 1
                print(f"  {r['label']}: setup unproven (not picked in {last_t and 'the run' or 'no logged time'}; its partner or object may not be one the enemy's search takes)")
            else:
                n['missing'] += 1
                print(f"  {r['label']}: missing (not picked)")
            continue
        n['performed'] += 1
        if k == 'thrown':   # (any watched actor run here whose body went to layer 0x10; shown when its copy's did too)
            pass
        gi, t0, t1, a = wins[0]
        cp = copies.get((1 - gi, a['id']))
        if not cp:
            n['nocopy'] += 1
            print(f"  {r['label']}: performed {len(wins)}x (first in {'AB'[gi]} at {t0:.1f}, {t1 - t0:.2f} s); on the copy: not judged (game {'AB'[1 - gi]} logged no copy of {a['id']})")
            continue
        if k == 'thrown':
            ok = any(ly == 0x10 and t0 - PRE_S <= t <= t1 + LAG_S for t, ly in cp['layer'])
            miss = [] if ok else ["its copy's layer 0x10"]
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
        if k.startswith('s') and ':' in k and judged:
            v, s = (int(x) for x in k[1:].split(':'))
            js = [j for j in judged if j[1] == f'own pick seq {s} of brain verb {v}' and j[2] in ('yes', 'no')]
            if js:
                nos = [j for j in js if j[2] == 'no']
                jv = f"NO, missing {nos[0][3]} ({len(nos)} of {len(js)} windows)" if nos else f"yes ({len(js)} windows)"
                if bool(nos) != bool(miss):
                    disagree.append(f"{r['label']}: the step judge {'NO' if nos else 'yes'}, the AS check {'NO' if miss else 'yes'}")
        ok = not miss and not jv.startswith('NO')
        say = (f"the step judge {jv}; the AS check {'NO, missing ' + str(miss) if miss else 'yes'}" if jv
               else (f"the AS check NO, missing {miss}" if miss else 'the AS check yes'))
        if ok:
            n['copy'] += 1
        print(f"  {r['label']}: performed {len(wins)}x (first in {'AB'[gi]} at {t0:.1f}, {t1 - t0:.2f} s); on the copy: {'yes' if ok else 'NO'} ({say})")
    for d in disagree:
        print(f"  disagreement: {d}")
    if judged:
        nj = [j for j in judged if j[2] == 'no']
        print(f"  the step judge over all windows: {len([j for j in judged if j[2] == 'yes'])} shown, {len(nj)} with keys missing"
              + ''.join(f"; {j[0]} ({j[1]}) missing {j[3]}" for j in nj[:12]))
    tot = len(rows)
    print(f"BEHAVIOURS: setup {setup}; held: {', '.join(held_names) or 'nothing'}; rows {tot}: performed {n['performed']} (shown on the copy {n['copy']}, not on the copy {n['performed'] - n['copy'] - n['nocopy']}, not judged {n['nocopy']}),"
          f" missing (not picked) {n['missing']}, setup unproven {n['unproven']}, not set up {n['notset']}" + (f"; VOID: {'; '.join(void)}" if void else ''))


if __name__ == '__main__':
    main()
