"""A build's weapon hurts an enemy the other player's game runs once (history/PLAN.md Known gaps F13).

    python tools/coop/part_hit_check.py A B        (the two games' record folders: totk.log; B has the devices, A runs the enemy)
    python tools/coop/part_hit_check.py --self-test

The run: survey.ps1 -Moves -Families Bokoblin -Setup part-hit -Spawn -Records build/part-hit. What is asked of the two logs:
 1. B's devices struck its copies: "contact on the copy of ... kept: ... striking object SpObj_" or what one shot (RAY), or
    B sent a loss of the copy ("this player took N life from the copy of"). Else NOT JUDGED (exit 2): nothing struck.
 2. The devices' copies struck in A: "run here, by another player's part". Else NOT JUDGED: the copies struck nothing there, so
    nothing could count twice, and the run says nothing of the rule.
 3. Each such line says "taken out". A "kept" one is a blow counted in A too: FAIL (with B's Link beside the enemy).
 4. Of each enemy the life A's lines say B's hits took ("another player's hits take N life from NAME KEY: X -> Y"): each X is
    the Y of the line before, but for a blow of A's own Link or another cause, which is printed and not judged.
    And B sent a loss at least once, else the blow was lost altogether: FAIL.
"""
import re
import sys
from pathlib import Path

KEPT = re.compile(r'contact on the copy of \S+ kept: attacker \S+ \([^)]*\), striking object (SpObj_\S+|\S*Beam\S*|\S*Ray\S*)')
SENT = re.compile(r'this player took (\d+) life from the copy of (\S+) (\S+) \(hit')
PART = re.compile(r"contact on (\S+), run here, by another player's part \([^)]*\): (taken out|kept)")
TAKE = re.compile(r"another player's hits take (\d+) life from (\S+) (\S+): (-?\d+) -> (-?\d+)")


def judge(a, b):
    """[lines], exit code"""
    out = []
    struck = [m for m in map(KEPT.search, b) if m]
    sent = [m for m in map(SENT.search, b) if m]
    part = [m for m in map(PART.search, a) if m]
    if not struck and not sent:
        return ['NOT JUDGED: no device of B struck its copy'], 2
    if not part:
        return ["NOT JUDGED: no copy of B's devices struck an enemy A runs"], 2
    kept = sum(m[2] == 'kept' for m in part)
    out.append(f"B: {len(struck)} blows of devices kept on copies, {len(sent)} losses sent ({sum(int(m[1]) for m in sent)} life); "
               f"A: {len(part) - kept} blows of the devices' copies taken out, {kept} kept")
    bad = 0
    if kept:
        out.append('FAIL: A counted a blow of a copy of B\'s part')
        bad = 1
    if not sent:
        out.append('FAIL: B struck its copy and sent no loss: the blow counted in no game')
        bad = 1
    last = {}
    for m in map(TAKE.search, a):
        if not m:
            continue
        k, x, y = m[3], int(m[4]), int(m[5])
        if k in last and last[k] != x:
            out.append(f'  {m[2]} {k}: {last[k]} after the hit before, {x} at this one: another cause, look at it')
        last[k] = y
    out.append('FAIL' if bad else 'PASS')
    return out, 1 if bad else 0


def read(d):
    with open(Path(d) / 'totk.log', encoding='utf8', errors='replace') as f:
        return f.readlines()


def self_test():
    k = 'coop: contact on the copy of Enemy_Bokoblin_Middle kept: attacker - (none), striking object SpObj_Beamos_A_01'
    s = 'coop: en: hit: this player took 8 life from the copy of Enemy_Bokoblin_Middle 12ab (hit 1): sent to its owner (x)'
    p = "coop: contact on Enemy_Bokoblin_Middle, run here, by another player's part (- with Beam): taken out, that (1 so far)"
    t = "coop: en: hit: another player's hits take 8 life from Enemy_Bokoblin_Middle 12ab: 72 -> 64"
    want = [([p, t], [k, s], 0), ([p.replace('taken out', 'kept'), t], [k, s], 1), ([p], [k], 1), ([t], [k, s], 2), ([p, t], [], 2)]
    bad = [i for i, (a, b, w) in enumerate(want) if judge(a, b)[1] != w]
    print('self-test:', 'ok' if not bad else f'cases {bad} wrong')
    return 1 if bad else 0


if __name__ == '__main__':
    if sys.argv[1:] == ['--self-test']:
        sys.exit(self_test())
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    lines, code = judge(read(sys.argv[1]), read(sys.argv[2]))
    print('\n'.join(lines))
    sys.exit(code)
