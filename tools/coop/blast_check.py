"""The other player's bomb hurts an enemy this game runs (PLAN.md Known gaps E18).

    python tools/coop/blast_check.py DIR [DIR ...]     (a game's record folder: totk.log and check.jsonl)
    python tools/coop/blast_check.py --ore DIR        (the same folder: a part of an enemy, a Talus's ore)
    python tools/coop/blast_check.py --self-test

Each bomb set off here on its owner's word ("... went off in its owner's game: set off here"): every enemy this game runs
within NEAR_M of the place, standing a second before and not of a kind no bomb hurts (NEVER), has less life a second after (by the blast here, or by the life its
copy lost in the other game: the log's "another player's hits take" is printed beside it). Exit 1 when one kept all its life, 2 with
nothing to judge. Farther than NEAR_M is printed and not judged: a bomb's blast reaches 4.6 m (build/bomb1130: 25 to 22), less with what stands between.

--ore: each blast on a part of an enemy this game runs ("e17: this game's X, PART: a blast ... on another game's word"): X loses life
by it, and nothing of X is told by the other player within a second and a half: the owner's blast counts, the copy's does not. No loss
is a bomb that did nothing; a loss told is the copy's, counted beside it or in its place. (Aim no other blow at X then.)

The run that asks it (one pair; its question: does game A's bomb, made 1.5 m above its copy of a Bokoblin, hurt game B's own?):
  tools/coop/step6_run.ps1 -Place west -ScriptA tools/coop/survey_a_bomb.txt -ScriptB tools/coop/survey_b_bomb.txt
      -ExtraA "TOTK_COOP_TEST_BOMB=60,BombFruit,Enemy_Bokoblin"
then this on both games' records; "coop: contact: e17:" in the log (TOTK_COOP_DEBUG=1, set by run_pair.ps1) says what the blast met.
"""
import json
import re
import sys
from pathlib import Path

NEAR_M, SHOW_M = 2.2, 5.0
# The bodies a bomb never hurts, with another player there or not: DamageRates Bomb 0 in their Life/DamageParameters (the RomFS of 1.4.3,
# all 272 Enemy_ packs read). A Talus's is 0 (its ore, an actor of its own, is 1): a bomb at its body is not judged.
NEVER = re.compile(r'Enemy_(Golem_(?!Little|WeakPoint|Fort_WeakPoint)|Dragon_Darkness|DungeonBoss_(Goron|Rito)|MiddleBoss_Goron)')
OFF = re.compile(r"the (?:fused|made) (\S*(?:Bomb|CannonBall)\S*) \(\d+\) went off in its owner's game: set off here \(.* at ([-\d.]+) ([-\d.]+) ([-\d.]+); wall (\d+) ms\)")
HIT = re.compile(r"another player's hits take (\d+) life from (\S+) (\S+):")


def read(d):
    offs, hits = [], []
    with open(Path(d) / 'totk.log', encoding='utf8', errors='replace') as f:
        for ln in f:
            m = OFF.search(ln)
            if m:
                offs.append((int(m[5]) / 1000, m[1], tuple(float(x) for x in m.group(2, 3, 4))))
                hits.append('')
                continue
            m = HIT.search(ln)
            if m and hits:
                hits[-1] += f' {m[1]} from {m[3]}'
    snaps = []
    with open(Path(d) / 'check.jsonl', encoding='utf8', errors='replace') as f:
        for ln in f:
            if ln.startswith('{"k":"s"'):
                try:
                    s = json.loads(ln)
                except ValueError:
                    continue
                snaps.append((s['t'], s['a']))
    return offs, hits, snaps


def judge(offs, hits, snaps):
    """[(text, None not judged, 1 hurt, 0 not hurt)]"""
    out = []
    for (t, nm, p), h in zip(offs, hits):
        before = [s for s in snaps if s[0] <= t - 0.05][-1:]
        after = [s for s in snaps if s[0] >= t + 0.9][:1]
        if not before or not after or after[0][0] - t > 3:
            continue
        end = {e['id']: e for e in after[0][1]}
        for e in before[0][1]:
            hp, f = e.get('hp'), end.get(e['id'])
            d = sum((x - y) ** 2 for x, y in zip(e['p'], p)) ** 0.5
            if not e['n'].startswith('Enemy_') or e.get('r') != 'o' or not hp or hp <= 0 or d > SHOW_M:
                continue
            hp2 = f.get('hp') if f else 0
            hurt = hp2 is not None and hp2 < hp
            out.append((f"t {t:.1f}: {nm} {d:.1f} m from {e['n']} {e['id']}: {hp} to {hp2}" + (f'; the other player told:{h}' if h else '') + ('; a body no bomb hurts' if NEVER.match(e['n']) else ''),
                        int(hurt) if d <= NEAR_M and not NEVER.match(e['n']) else None))
    return out


ORE = re.compile(r"e17: this game's (\S+), (?!itself)(\S+): a blast of (\S+) at ([-\d.]+) ([-\d.]+) ([-\d.]+) \(on another game's word\)")
NOW = re.compile(r'(?: t |: wall | at )(\d{4,7}\.\d{3})\b')


def ore(log, snaps):
    """log: the lines of the owner's log; snaps as read's. [(text, 1 once, 0 not)]"""
    out, t, seen = [], None, []
    for i, ln in enumerate(log):
        m = NOW.search(ln)
        t = float(m[1]) if m else t
        m = ORE.search(ln)
        if not m or t is None or any(m[1] == n and abs(t - u) < 2 for n, u in seen):
            continue
        seen.append((m[1], t))
        near = [x for s in snaps if abs(s[0] - t) < 1.6 for x in s[1] if x['n'] == m[1] and x.get('r') == 'o']
        for eid in sorted({x['id'] for x in near}):
            hp = [(s[0], x['hp']) for s in snaps for x in s[1] if x['id'] == eid and x.get('hp') is not None]
            before, after = [h for u, h in hp if u <= t - 0.1], [h for u, h in hp if t + 0.9 <= u <= t + 3]
            if not before or not after:
                continue
            told = sum(int(k[1]) for k in map(HIT.search, log[max(0, i - 100):i + 300]) if k and k[3] == eid.lstrip('pr'))
            lost = before[-1] - after[0]
            out.append((f't {t:.1f}: {m[3]} on {m[1]} {eid}, {m[2]}: {before[-1]} to {after[0]}, the other player told {told}', int(lost > 0 and not told)))
    return out


def self_test():
    def e(x, hp, r='o', n='Enemy_Bokoblin_Junior'):
        return {'n': n, 'id': 'a', 'r': r, 'hp': hp, 'p': [x, 0, 0]}
    off = [(10.0, 'BombFruit', (0.0, 1.0, 0.0))]
    cases = [('hurt', [(9.5, [e(0, 25)]), (11.0, [e(0, 0)])], [1]), ('killed and gone', [(9.5, [e(0, 25)]), (11.0, [])], [1]),
             ('kept its life', [(9.5, [e(0, 25)]), (11.0, [e(0, 25)])], [0]), ('a copy', [(9.5, [e(0, 25, 'c')]), (11.0, [e(0, 25, 'c')])], []),
             ('3 m off', [(9.5, [e(3, 25)]), (11.0, [e(3, 25)])], [None]), ('no record after', [(9.5, [e(0, 25)])], []),
             ("a Talus's body", [(9.5, [e(0, 380, 'o', 'Enemy_Golem_Junior')]), (11.0, [e(0, 380, 'o', 'Enemy_Golem_Junior')])], [None]),
             ('a Pebblit keeps its life', [(9.5, [e(0, 20, 'o', 'Enemy_Golem_Little')]), (11.0, [e(0, 20, 'o', 'Enemy_Golem_Little')])], [0])]
    e17 = "coop: contact: e17: this game's Enemy_Golem_Junior, Enemy_Golem_WeakPoint: a blast of BombFruit at 0.00 1.00 0.00 (on another game's word), first byte 00"
    took = "another player's hits take 40 life from Enemy_Golem_Junior 61ad: 380 -> 340"

    def g(t, hp):
        return (t, [{'n': 'Enemy_Golem_Junior', 'id': 'r61ad', 'r': 'o', 'hp': hp, 'p': [0, 0, 0]}])
    ores = [('the ore, the sent loss alone', ['x t 1000.000 x', e17, took], [g(999.5, 380), g(1001.2, 340)], [0]),
            ('the ore, twice (build/ore-bomb)', ['x t 1000.000 x', e17, took], [g(999.5, 380), g(1001.2, 300)], [0]),
            ('the ore, not at all', ['x t 1000.000 x', e17], [g(999.5, 380), g(1001.2, 380)], [0]),
            ("the ore, the owner's own blast alone", ['x t 1000.000 x', e17], [g(999.5, 380), g(1001.2, 340)], [1])]
    bad = 0
    for name, log, snaps, want in ores:
        got = [v for _, v in ore(log, snaps)]
        bad += got != want
        print(f'  {"ok" if got == want else "WRONG"}: {name}: {got}')
    for name, snaps, want in cases:
        got = [v for _, v in judge(off, [''], snaps)]
        bad += got != want
        print(f'  {"ok" if got == want else "WRONG"}: {name}: {got}')
    return 1 if bad else 0


def main():
    if sys.argv[1:] == ['--self-test']:
        return self_test()
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    n = [0, 0]
    parts = sys.argv[1] == '--ore'
    for d in sys.argv[2 if parts else 1:]:
        try:
            offs, hits, snaps = read(d)
            res = ore((Path(d) / 'totk.log').read_text(encoding='utf8', errors='replace').splitlines(), snaps) if parts else judge(offs, hits, snaps)
        except OSError as x:
            print(x)
            continue
        for text, v in res:
            print(f"{'not judged' if v is None else 'hurt' if v else 'FAIL, not hurt' if not parts else 'FAIL, not once'}: {d}: {text}")
            if v is not None:
                n[v] += 1
    print(f'{n[1]} hurt, {n[0]} not' if sum(n) else 'nothing to judge')
    return 1 if n[0] else 0 if n[1] else 2


if __name__ == '__main__':
    sys.exit(main())
