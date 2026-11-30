"""The other player's bomb hurts an enemy this game runs (PLAN.md Known gaps E18).

    python tools/coop/blast_check.py DIR [DIR ...]     (a game's record folder: totk.log and check.jsonl)
    python tools/coop/blast_check.py --self-test

Each bomb set off here on its owner's word ("... went off in its owner's game: set off here"): every enemy this game runs
within NEAR_M of the place, standing a second before and not of a kind no bomb hurts (NEVER), has less life a second after (by the blast here, or by the life its
copy lost in the other game: the log's "another player's hits take" is printed beside it). Exit 1 when one kept all its life, 2 with
nothing to judge. Farther than NEAR_M is printed and not judged: a bomb's blast reaches 4.6 m (build/bomb1130: 25 to 22), less with what stands between.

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


def self_test():
    def e(x, hp, r='o', n='Enemy_Bokoblin_Junior'):
        return {'n': n, 'id': 'a', 'r': r, 'hp': hp, 'p': [x, 0, 0]}
    off = [(10.0, 'BombFruit', (0.0, 1.0, 0.0))]
    cases = [('hurt', [(9.5, [e(0, 25)]), (11.0, [e(0, 0)])], [1]), ('killed and gone', [(9.5, [e(0, 25)]), (11.0, [])], [1]),
             ('kept its life', [(9.5, [e(0, 25)]), (11.0, [e(0, 25)])], [0]), ('a copy', [(9.5, [e(0, 25, 'c')]), (11.0, [e(0, 25, 'c')])], []),
             ('3 m off', [(9.5, [e(3, 25)]), (11.0, [e(3, 25)])], [None]), ('no record after', [(9.5, [e(0, 25)])], []),
             ("a Talus's body", [(9.5, [e(0, 380, 'o', 'Enemy_Golem_Junior')]), (11.0, [e(0, 380, 'o', 'Enemy_Golem_Junior')])], [None]),
             ('a Pebblit keeps its life', [(9.5, [e(0, 20, 'o', 'Enemy_Golem_Little')]), (11.0, [e(0, 20, 'o', 'Enemy_Golem_Little')])], [0])]
    bad = 0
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
    for d in sys.argv[1:]:
        try:
            res = judge(*read(d))
        except OSError as x:
            print(x)
            continue
        for text, v in res:
            print(f"{'not judged' if v is None else 'hurt' if v else 'FAIL, not hurt'}: {d}: {text}")
            if v is not None:
                n[v] += 1
    print(f'{n[1]} hurt, {n[0]} not' if sum(n) else 'nothing to judge')
    return 1 if n[0] else 0 if n[1] else 2


if __name__ == '__main__':
    sys.exit(main())
