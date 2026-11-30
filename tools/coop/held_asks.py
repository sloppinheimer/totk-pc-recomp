"""Which asks of a held brain were turned away, and did an enemy then stay in the state it asked to leave?
usage: held_asks.py <folder with both games' totk.log, or one log> [--limit <s>]
A taken-over enemy's brain is held for a while (runtime/coop_enemy_copy.c, "An enemy's brain at a change of owner"): what
its own start asks is turned away. Nearly every verb setter asks once, so an ask turned away that was not the start's
leaves the enemy in the state it asked to leave. This lists every ask turned away, per enemy, with the state it was in
and how long it stayed in it (its "brain verb" lines, once a second).
FAIL: an ask that was not the brain's own start, the enemy then --limit seconds (10) or more in the state it asked to
leave, under this game: turned away, or (newer logs) let through and without effect. Newer logs ("coop: en: held: ask ...") name the enemy and say whether it was the start; older ones name
no enemy, so each enemy the ask may be of is judged: the one whose hold it ended ("is let go, N frames", N under 600), or
each taken over in the 60 lines before it in another state than the verb asked. An older log's ask is the brain's start
only when it was not forced and the enemy had never run in that game ("running record 0 of verb 0").
FAIL too (newer logs): an enemy taken over in its fight that its brain's start has put to sleep: within --limit seconds of
the take-over an ask of an idle verb let through, or of 36 (ReturnFromDamage) after the start's own ask was turned away
(a line that names its form passes when that is no idle one and its senses are open), or a fight's verb in an idle form
("N s after its take-over ... form 'Sleep'").
FAIL too: an enemy taken over in its fight that gives it up at once: within GIVE_UP_S of the take-over an ask of 29
(GiveUp), 46 (EnemyLost) or 47 (ForceReturnHome), let through (a Molduga's EnemyDiscovered with no one in slot 6).
Exit 0 pass, 1 fail, 2 nothing to judge (no log, no ask met a hold, or asks missing from the log: its line cap)."""
import os
import re
import sys

VERBS = {1: 'Wait', 2: 'WaitAtCamp', 4: 'Sleep', 5: 'Alerted', 6: 'EnemyDiscovered', 7: 'EnemySearch', 8: 'Lookout',
         11: 'Investigate', 12: 'LandBattle', 13: 'UnderWaterBattle', 14: 'FlyingBattle', 15: 'HangingBattle',
         16: 'ReturnToHome', 18: 'Wander', 19: 'Patrol', 20: 'Escape', 21: 'ToArms', 26: 'Rodeo', 29: 'GiveUp',
         33: 'AttackAnchor', 35: 'SpringOut', 36: 'ReturnFromDamage', 40: 'Hiding', 42: 'Confuse', 43: 'FrozenInIce',
         44: 'Inaccessible', 45: 'SightDown', 46: 'EnemyLost', 47: 'ForceReturnHome', 51: 'SuspiciousDiscovered',
         52: 'ConfuseBattle', 53: 'TerrorDiscovered', 54: 'SuspiciousNotice', 56: 'SpringOutAppear'}
CLOCK = re.compile(r'coop: clock: [\d:]+ t ([\d.]+) ')
TAKEN = re.compile(r'coop: en: brain: ([0-9a-f]{6,}) taken over: verb (\d+) .*running record ([0-9a-f]+) of verb (\d+)')
OLD = re.compile(r'coop: en: brain: a verb asked of a held brain: (\d+) \(force (\d)\).*: (turned away|let through)')
NEW = re.compile(r'coop: en: held: ask (\d+): (\S+) ([0-9a-f]{6,}) in verb (\d+) asks verb (\d+) \(force (\d)\).*: (turned away|let through|its owner)')
NEW_ANY = re.compile(r'coop: en: held: ask (\d+): ')
FIGHT = {6, 7, 12, 13, 14, 15, 21, 22, 23, 33, 44, 52, 57}   # the verbs of the Battle attribute (facts/enemies.md 3.1)
IDLE = {1, 2, 4, 8, 18, 19}   # what a start asks
GIVE_UP = {29, 46, 47}
GIVE_UP_S = 1.5   # (the clock lines are a second apart)
IDLE_FORMS = {'Sleep', 'Mimic', 'WallMimic', 'SleepMode', 'SearchMode'}   # coop_enemy_copy.c idle_form
FORM = re.compile(r"form '([^']*)', senses (open|shut)")
AFTER = re.compile(r"coop: en: brain: ([0-9a-f]{6,}) (\d+) s after its take-over: verb (\d+),.*form '([^']*)', senses (open|shut)")
LETGO = re.compile(r'coop: en: brain: ([0-9a-f]{6,}) is let go, (\d+) frames')
STATES = (re.compile(r'coop: en: clip: [0-9a-f]+ ([0-9a-f]{6,}) \(run here\).*brain verb (\d+),'),
          re.compile(r'coop: en: brain: ([0-9a-f]{6,}) \d+ s after its take-over: verb (\d+),'),
          re.compile(r'coop: en: brain: \S+ ([0-9a-f]{6,}) [^:]*: verb \d+ -> (\d+) '))
COPY = re.compile(r'coop: en: (?:clip: [0-9a-f]+ ([0-9a-f]{6,}): AS_update|brain: \S+ ([0-9a-f]{6,}) a copy: )')


def name(v):
    return f'{v} {VERBS[v]}' if v in VERBS else str(v)


def read(path):   # [(world time, the line when it is one this reads, else '')]
    lines, t = [], 0.0
    with open(path, encoding='utf-8', errors='replace') as f:
        for s in f:
            m = CLOCK.search(s)
            if m:
                t = float(m.group(1))
            lines.append((t, s if 'coop: en: brain' in s or 'coop: en: held' in s or 'coop: en: clip' in s else ''))
    return lines


def stayed(lines, at, actor, verb):   # how long this game, running it, still showed it in that verb; the verb after it
    t0 = last = lines[at][0]
    for t, s in lines[at + 1:]:
        if actor not in s:
            continue
        m = COPY.search(s)
        if m and actor in m.groups():
            break
        m = TAKEN.search(s)
        if m and m.group(1) == actor:
            break
        for r in STATES:
            m = r.search(s)
            if m and m.group(1) == actor:
                if int(m.group(2)) != verb:
                    return last - t0, int(m.group(2))
                last = t
                break
    return last - t0, None


def judge(path, limit):
    lines = read(path)
    met, bad, rows, seen = 0, 0, [], set()
    taken = []   # (line, actor, verb, whether it had run in this game)
    gave = []   # (the third rule's lines)
    last, slept = {}, []   # actor: [time taken over, its verb, its start's ask turned away since]; the lines of the second rule
    for i, (t, s) in enumerate(lines):
        if not s:
            continue
        m = TAKEN.search(s)
        if m:
            taken.append((i, m.group(1), int(m.group(2)), m.group(4) != '0'))
            last[m.group(1)] = [t, int(m.group(2)), None]
            continue
        m = AFTER.search(s)
        if m and int(m.group(3)) in FIGHT and m.group(4) in IDLE_FORMS:
            slept.append((t, i + 1, f'{m.group(1)} in verb {name(int(m.group(3)))}, {m.group(2)} s after its take-over, in the form {m.group(4)}'))
            continue
        m = NEW_ANY.search(s)
        if m:
            seen.add(int(m.group(1)))
        m = NEW.search(s)
        if m:
            met += 1
            tk, ask, fm = last.get(m.group(3)), int(m.group(5)), FORM.search(s)
            if (tk and tk[1] in FIGHT or not tk and int(m.group(4)) in FIGHT) and ask in GIVE_UP and m.group(7) == 'let through' and (not tk or t - tk[0] <= GIVE_UP_S):
                gave.append((t, i + 1, f'{m.group(2)} {m.group(3)}, ' + (f'taken over in verb {name(tk[1])} {t - tk[0]:.1f} s before, ' if tk else f'held in verb {name(int(m.group(4)))}, ')
                             + f'asks verb {name(ask)}, let through'))
            if tk and tk[1] in FIGHT and t - tk[0] <= limit:
                if "its brain's own start" in s:
                    tk[2] = ask
                elif m.group(7) == 'let through' and (ask in IDLE or (ask == 36 and tk[2] is not None and not (fm and fm.group(1) not in IDLE_FORMS and fm.group(2) == 'open'))):
                    slept.append((t, i + 1, f'{m.group(2)} {m.group(3)}, taken over in verb {name(tk[1])} {t - tk[0]:.1f} s before, asks verb {name(ask)}, let through'
                                  + (f'; its start had asked {name(tk[2])}, turned away' if tk[2] is not None else '') + (f'; form {fm.group(1)!r}, senses {fm.group(2)}' if fm else '')))
            if m.group(7) != 'its owner':
                verb = int(m.group(4))
                d, nxt = stayed(lines, i, m.group(3), verb)
                fail = "its brain's own start" not in s and d >= limit
                bad += fail
                rows.append((t, i + 1, [(f'{m.group(2)} {m.group(3)}', verb, d, nxt, fail)], int(m.group(5)), m.group(6) == '1', m.group(7)))
            continue
        m = OLD.search(s)
        if not m:
            continue
        met += 1
        v, force = int(m.group(1)), m.group(2) == '1'
        if m.group(3) != 'turned away':
            continue
        who = None
        for _, s2 in lines[i + 1:i + 200]:   # (a narrow hold it ended names the enemy)
            g = LETGO.search(s2) if s2 else None
            if g and int(g.group(2)) < 600:
                who = g.group(1)
                break
        if who:
            cand = [x for x in taken if x[1] == who][-1:]
        else:
            cand = [x for x in taken if i - 60 <= x[0] < i and x[2] != v]
        out = []
        for _, a, verb, ran in cand:
            d, nxt = stayed(lines, i, a, verb)
            out.append((a, verb, d, nxt, (force or ran) and d >= limit))
        bad += any(x[4] for x in out)
        rows.append((t, i + 1, out, v, force, 'turned away'))
    for t, ln, out, v, force, word in rows:
        what = f't {t:.1f}, line {ln}: asked verb {name(v)}{" with force" if force else ""}, {word}'
        if not out:
            print(f'       {what}; of no enemy the log names')
        for k, (a, verb, d, nxt, fail) in enumerate(out):
            tail = f'then {name(nxt)}' if nxt is not None else 'to the end of its lines here'
            print(f'  {"FAIL" if fail else "    "} {"     or of" if k else what + ":"} {a} in {name(verb)}, {d:.0f} s more in it, {tail}')
    for t, ln, what in slept:
        print(f'  FAIL t {t:.1f}, line {ln}: {what}: its brain put it to sleep in its fight')
    for t, ln, what in gave:
        print(f'  FAIL t {t:.1f}, line {ln}: {what}: it gave its fight up at its take-over')
    bad += len(slept) + len(gave)
    print(f'{path}: {len(taken)} take-overs logged, {met} asks met a hold, {sum(r[5] == "turned away" for r in rows)} turned away, {bad} no start of a brain and the enemy {limit:g} s or more in its state, or put to sleep in its fight ({len(slept)})')
    gap = max(seen) - len(seen) if seen else 0
    if gap:
        print(f'{path}: {gap} asks are missing from the log')
    return met, bad, gap


def main(argv):
    limit = 10.0
    if '--limit' in argv:
        k = argv.index('--limit')
        limit = float(argv[k + 1])
        argv = argv[:k] + argv[k + 2:]
    if len(argv) != 1:
        print(__doc__)
        return 2
    logs = [argv[0]] if os.path.isfile(argv[0]) else sorted(os.path.join(r, f) for r, _, fs in os.walk(argv[0]) for f in fs if f == 'totk.log')
    got = [judge(p, limit) for p in logs]
    if any(b for _, b, _ in got):
        return 1
    if not any(m for m, _, _ in got) or any(g for _, _, g in got):
        print('nothing to judge')
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
