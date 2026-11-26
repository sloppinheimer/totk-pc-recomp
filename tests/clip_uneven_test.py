"""tools/coop/check.py clip_uneven, the share of a clip's frame steps held or jumped, on made-up rows: a standing clip
its copy entered a frame or two late (a unit of run-on in its first steps, then standing, as the Lynel's 7baf43ae in
build/beh-night-lynel-own-gear) is left out, as its owner's stand at 0 is; a clip that runs, holds for a stretch and
runs on is still counted; a thinned clip moving one frame in four is still counted. No game files.

Run with .venv: python tests/clip_uneven_test.py
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools' / 'coop'))
import check  # noqa: E402


def rows(clocks, cmd='7baf43ae', t0=100.0):
    # (t, place, unused, command, clock), one frame apart at 60 a second
    return [(t0 + n / 60.0, (0.0, 0.0, 0.0), None, cmd, c) for n, c in enumerate(clocks)]


def run(n, step=0.5, start=0.0):
    return [start + step * q for q in range(n)]


class ClipUneven(unittest.TestCase):
    def test_standing_clip_entered_late_is_left_out(self):
        # (a moving clip, then the standing one under another command: its first steps move a unit and a drift, then 300
        # frames at 1.5)
        moving = rows(run(80), cmd='6917315e')
        stand = rows([0.49, 0.99, 0.992, 0.996, 1.496] + [1.496] * 300, t0=moving[-1][0] + 1 / 60.0)
        share, n = check.clip_uneven(moving + stand)
        self.assertEqual(n, 79)   # (the moving clip's steps only)
        self.assertEqual(share, 0.0)

    def test_hold_inside_a_running_clip_counts(self):
        clocks = run(40) + [19.5] * 30 + run(40, start=20.0)
        share, n = check.clip_uneven(rows(clocks, cmd='0bd501c0'))
        self.assertEqual(n, 109)
        self.assertAlmostEqual(share, 30 / 109, places=3)

    def test_thinned_clip_counts(self):
        clocks = [0.5 * (q // 4) for q in range(120)]   # (its clock moves one frame in four)
        share, n = check.clip_uneven(rows(clocks, cmd='0bd501c0'))
        self.assertEqual(n, 119)
        self.assertGreater(share, 0.5)


if __name__ == '__main__':
    unittest.main()
