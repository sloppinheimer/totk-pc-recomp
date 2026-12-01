"""One row of PLAN.md's Known gaps answered on one record: is the thing the row names still there.

    python tools/coop/gap_check.py ROW A B            (two games' record folders; runs check.py on them)
    python tools/coop/gap_check.py ROW A B --text F   (check.py's output already there, as a survey's check.txt)
    python tools/coop/gap_check.py --self-test

ROW is one of ROWS below. FAIL (1): check.py's own findings, the lines under its FAIL:, name the row's thing, or (E4) a game's
log does. NOT JUDGED (2): nothing in either record shows the thing was there to go wrong, or check.py gave no verdict. PASS
(0): it was there, and nothing names it. Other findings of the record are check.py's to report, not this row's.
"""
import os
import re
import subprocess
import sys

JUDGED = r'(?m)^  %s\S* \S+ \(run by [AB]\): '   # (check.py's own line of a copy it judged: a name in a log is not enough)
# row: (what in a finding is this row's, what in either game's record shows it was there to judge, both as regexes)
ROWS = {
    'D7': (r'SharkFin|held projectile over|Gerudo_Underground.*(error p95|largest step)|swarm ', r'SharkFin|DungeonBoss_Gerudo|Enemy_Miasma'),
    'D34': (r'Bokoblin_Bone.*effects made (found in|its owner made)', JUDGED % 'Enemy_Bokoblin_Bone'),
    'D70': (r'^(uses|census): (NormalArrow|Rock_Weapon)', r'NormalArrow|Rock_Weapon'),
    'D72': (r'^(uses|census): BeamosBeam', r'BeamosBeam'),
    'D73': (r'Enemy_Giant_Bone_Rib.*(armed|made|asleep)|^census: Enemy_(Giant_Bone_Rib|\w+_Head)', r'Enemy_Giant_Bone_Rib'),
    'D74': (r'Zonau_BlockMaster_Block', r'Zonau_BlockMaster_Block'),
    'D77': (r'Move_Water|Vo_Damage_S|JumpTurn', JUDGED % 'Enemy_(Treant|Moriblin_Bone|Bokoblin_Bone|Mogurudo)'),
    'D81': (r'^carried .*(shakes|do not follow)', r'Enemy_Giant_Bone_Rib'),
    'D82': (r"ran past its owner's end", JUDGED % 'Enemy_(Bokoblin_Bone|Moriblin_Bone|Zonau_Robot)'),
    'D84': (r'PowerStedy|ZonauPower_Steady', r'PowerStedy|ZonauPower_Steady'),
    'D85': (r'Wait_Suck', r'Wait_Suck'),
    'E26': (r'^drawn-pose |drawn pose p95', JUDGED % 'Enemy_(Bokoblin|Zonau_BlockMaster)'),
    'E40': (r"Enemy_Bokoblin.*(effects made the owner had not|ran past its owner's end|attacks armed without the owner)|^census: Item_Meat", JUDGED % 'Enemy_Bokoblin'),
    'O16': (r"clip nodes stood|landed after its owner's attack|drawn pose p95", r'nodes (?:\d+ put on and \d+ back, )?[1-9]\d* paired'),
    'E4': (None, None),   # (by the logs: e4)
}
# (a switch refused at the adopter cut the attack only where the module's raise stood as its tick began: a sequence that ended by
# itself asks the adopter too. A build before 2026-11-30 does not say, and nothing took a raise off there)
E4_CUT = re.compile(r"coop: en: two: (\S+) \S+: the game's switch to player \d refused at its adopter .*key 8, (?!raise stood 0)")
E4_OFF = re.compile(r"coop: en: two: (\S+) \S+: the game's switch to player \d, not the owner's choice .*taken off at its node's end")


def findings(text):
    """the lines under check.py's FAIL:, None when it has no verdict at all"""
    L = text.splitlines()
    if any(x.startswith('Traceback (most recent call last)') for x in L):
        return None
    at = next((i for i, x in enumerate(L) if x.strip() == 'FAIL:'), None)
    if at is None:
        return [x.strip() for x in L if x.startswith('  drawn-pose ')] if any(x.startswith('PASS') for x in L) else None
    return [x.strip() for x in L[at + 1:] if x.startswith('  ')] + [x.strip() for x in L[:at] if x.startswith('  drawn-pose ')]


def judge(row, text, records, logs):
    """(0, 1 or 2, why): the row on check.py's output, the records' text and the logs' lines"""
    if row == 'E4':
        cut = [m.group(1) for l in logs for m in [E4_CUT.search(l)] if m]
        off = sum(bool(E4_OFF.search(l)) for l in logs)
        if cut:
            return 1, f"{len(cut)} switches refused only after the enemy's attack was asked to end ({', '.join(sorted(set(cut))[:4])}); {off} taken off in time"
        return (0, f"{off} refused switches taken off in time, none after the attack was asked to end") if off else (2, 'no switch was refused in this record')
    rx, need = ROWS[row]
    F = findings(text)
    if F is None:
        return 2, 'check.py gave no verdict on this record'
    hit = [x for x in F if re.search(rx, x)]
    if hit:
        return 1, f'{len(hit)} findings: ' + '; '.join(x[:160] for x in hit[:4])
    if not any(re.search(need, t) for t in records + [text]):
        return 2, f'nothing of it in either record ({need})'
    return 0, f'in the record, and none of check.py\'s {len(F)} findings is of it'


def text_of(p):
    for q in (p, os.path.join(os.path.dirname(p), 'logs', os.path.basename(p))):
        if os.path.exists(q):
            return open(q, encoding='utf-8', errors='replace').read()
    return ''


def self_test():
    bad = "x\nFAIL:\n  uses: NormalArrow (woken) woken 3 times in game A with none in game B\n  5 differences held two seconds\n"
    cut = ["[host] coop: en: two: Enemy_Giant_Junior 1d09629a0: the game's switch to player 1 refused at its adopter (the owner's choice is player 2): code 0, step 2, handler -1, key 8, from main+0x1866a98"]
    off = ["[host] coop: en: two: Enemy_Giant_Junior 1d09629a0: the game's switch to player 1, not the owner's choice (player 2), taken off at its node's end, its attack not asked to end (1 so far, of 9 ticks of such nodes run from here)"]
    cases = [
        ('an arrow in one game alone', judge('D70', bad, ['NormalArrow'], [])[0], 1),
        ("the same record, another row's thing", judge('D72', bad, ['BeamosBeam'], [])[0], 0),
        ("the same, and that thing not in the record", judge('D72', bad, ['x'], [])[0], 2),
        ('a check that stopped on an error', judge('D70', 'Traceback (most recent call last):\nFAIL:\n', ['NormalArrow'], [])[0], 2),
        ('no output at all', judge('D70', '', ['NormalArrow'], [])[0], 2),
        ('a pass', judge('D70', 'PASS\n', ['NormalArrow'], [])[0], 0),
        ("a switch refused after the attack was asked to end (build/play-20261130-hinox-sit's line)", judge('E4', '', [], cut)[0], 1),
        ('taken off in time', judge('E4', '', [], off)[0], 0),
        ('both', judge('E4', '', [], cut + off)[0], 1),
        ('refused with a raise standing', judge('E4', '', [], [cut[0].replace('key 8,', 'key 8, raise stood 1,')] + off)[0], 1),
        ('refused after a sequence that ended by itself', judge('E4', '', [], [cut[0].replace('key 8,', 'key 8, raise stood 0,')] + off)[0], 0),
        ('a body off at one limb', judge('E26', '  drawn-pose Enemy_Bokoblin_Junior p5: 4 s from 150852: bones from bone 0 up to 1.60 m apart\nFAIL:\n  1 differences held two seconds\n', [], [])[0], 1),
        ('another difference held two seconds', judge('E26', '  Enemy_Bokoblin_Junior p5 (run by A): lag 50 ms\nFAIL:\n  1 differences held two seconds\n', [], [])[0], 0),
        ("another family's record", judge('E40', '  Enemy_Octarock_Forest p5 (run by A): lag 50 ms\nFAIL:\n  x\n', ['Enemy_Bokoblin_Junior'], [])[0], 2),
        ('no switch refused', judge('E4', '', [], [])[0], 2),
    ]
    for n, got, want in cases:
        print(('ok   ' if got == want else 'FAIL ') + f'{n}: {got}, want {want}')
    return int(any(g != w for _, g, w in cases))


def main():
    a = [x for x in sys.argv[1:] if not x.startswith('--')]
    if '--self-test' in sys.argv:
        return self_test()
    at = sys.argv.index('--text') if '--text' in sys.argv else None
    path = sys.argv[at + 1] if at is not None else None
    a = [x for x in a if x != path]
    if len(a) != 3 or a[0] not in ROWS:
        print(__doc__)
        return 2
    row, A, B = a
    logs = [l for d in (A, B) for l in text_of(os.path.join(d, 'totk.log')).splitlines()]
    out = ''
    if row != 'E4':
        out = open(path, encoding='utf-8', errors='replace').read() if path else subprocess.run(
            [sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'check.py'), A, B], capture_output=True, text=True,
            encoding='utf-8', errors='replace', env=dict(os.environ, PYTHONIOENCODING='utf-8')).stdout
    records = [text_of(os.path.join(d, f)) for d in (A, B) for f in ('check.jsonl', 'totk.log')] if row != 'E4' else []
    rc, why = judge(row, out, records, logs)
    print(f"{row}: {('PASS', 'FAIL', 'NOT JUDGED')[rc]}: {why}")
    return rc


if __name__ == '__main__':
    sys.exit(main())
