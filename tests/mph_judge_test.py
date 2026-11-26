"""tools/coop/check.py mph_judged on made-up records: a copy's looping material animation against its owner's phase.
A owns the enemy, B has its copy; both games' once-a-second lines carry "mph" [id, frame, rate, loop]. In step (the copy
0.1 s behind, as the sync shows it) passes; half a loop off fails; an owner that knows no loop is not judged. Planted
for the lead's review of b895612b2. No game files.

Run with .venv: python tests/mph_judge_test.py
"""
import contextlib
import io
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools' / 'coop'))
import check  # noqa: E402

RATE, LOOP = 30.0, 90.0   # frames a second, frames: a 3 s loop


def lines(role, off_s, loop=LOOP, t0=100.0, n=8, dt=0.0):
    out = []
    for k in range(n):
        t = t0 + k + dt
        f = ((t - off_s) * RATE) % LOOP
        out.append({'k': 's', 't': t, 'a': [{'id': 'pc1', 'n': 'Enemy_Planted', 'r': role, 'mph': [[7, f, RATE, loop]]}]})
    return out


def judge(copy_off, loop=LOOP):
    fail, out = [], io.StringIO()
    with contextlib.redirect_stdout(out):
        check.mph_judged(lines('o', 0.0, loop), lines('c', copy_off, dt=0.2), fail)
    return out.getvalue(), fail


class MatPhase(unittest.TestCase):
    def test_in_step_passes(self):
        out, fail = judge(0.1)
        self.assertFalse(fail, out)
        self.assertIn('1 looping material animations judged', out)

    def test_wrapping_in_step_passes(self):
        out, fail = judge(-0.15)   # (a little ahead, the difference across the loop's end)
        self.assertFalse(fail, out)

    def test_half_a_loop_off_fails(self):
        out, fail = judge(1.5)
        self.assertTrue(fail and 'material phase' in fail[0], out)

    def test_owner_with_no_loop_is_not_judged(self):
        out, fail = judge(1.5, loop=0.0)
        self.assertFalse(fail, out)
        self.assertIn('0 looping material animations judged', out)


if __name__ == '__main__':
    unittest.main()
