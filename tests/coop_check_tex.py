r"""Cases for tools/coop/check.py texture_check (the ground's texture a Talus's model shows), on made-up two-game records
(no game data). The case that must fail is the one the tester saw on 2026-11-20 and 2026-11-30: painted with the ground's
texture in the game that runs it, its model's own in the other.
Run: .venv\Scripts\python.exe tests\coop_check_tex.py"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
sys.argv = ['check.py']
import check  # noqa: E402


def run(ta, tb, name='Enemy_Golem_Junior', st=4):
    S = [[{'k': 's', 't': 1000.0 + t, 'a': [dict({'id': 'p1', 'n': name, 'st': st}, **({'tx': x} if x else {}))]} for t in range(5)] for x in (ta, tb)]
    seen = []
    none = check.texture_check(S[0], S[1], {}, lambda kind, i, sec, text: seen.append((kind, i, sec)))
    return len(seen), dict(none)


brown, gray = [[17, 41.0]] * 3, [[0, 3.0]] * 3
CASES = [
    ('brown and gray (the plays)', run(brown, gray), (5, {})),
    ('both brown', run(brown, brown), (0, {})),
    ('one arm material apart', run(brown, brown[:2] + [[0, 3.0]]), (5, {})),
    ('the same number at another place of the array', run(brown, [[17, 52.0]] * 3), (0, {})),
    ('numbers unknown, the same value', run([[-1, 2.5]], [[-1, 2.5]], 'Enemy_Golem_Little'), (0, {})),
    ('numbers unknown, another value', run([[-1, 2.5]], [[-1, 0.0]], 'Enemy_Golem_Little'), (5, {})),
    ('an arm in flight apart', run([[17, 41.0]], [[0, 3.0]], 'Enemy_Golem_Upper_Arm_L'), (5, {})),
    ('an arm asleep apart', run([[17, 41.0]], [[0, 3.0]], 'Enemy_Golem_Upper_Arm_L', 6), (0, {})),
    ('an ore is no Talus', run(brown, gray, 'Enemy_Golem_WeakPoint'), (0, {})),
    ('no texture in one record', run(brown, None), (0, {'p1': 5})),
]
bad = [(n, got, want) for n, got, want in CASES if got != want]
for n, got, want in bad:
    print(f'FAIL {n}: {got}, not {want}')
print(f'{len(CASES) - len(bad)} of {len(CASES)} cases')
sys.exit(1 if bad else 0)
