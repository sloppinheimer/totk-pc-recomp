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

    def test_drifting_frozen_copy_against_a_running_owner_fails(self):
        # (the lead's review of 6069030e5: 8 moving steps, then 20 standing with a 0.003 drift every third, while its
        # owner runs; clip_uneven's standing-clip skip leaves it out, so copy_frozen must find it)
        clocks = run(9)
        for q in range(20):
            clocks.append(clocks[-1] + (0.003 if q % 3 == 2 else 0.0))
        cop = rows(clocks, cmd='0bd501c0')
        own = rows(run(len(clocks) + 10), cmd='0bd501c0', t0=100.0 - 5 / 60.0)
        frozen = check.copy_frozen(cop, own, 0.0)
        self.assertTrue(frozen)
        self.assertGreaterEqual(max(n for _, n, _ in frozen), 15)

    def test_exactly_frozen_copy_fails(self):
        clocks = run(9) + [4.0] * 20
        frozen = check.copy_frozen(rows(clocks, cmd='0bd501c0'), rows(run(40), cmd='0bd501c0', t0=100.0 - 5 / 60.0), 0.0)
        self.assertTrue(frozen)

    def test_standing_clip_with_a_standing_owner_is_no_freeze(self):
        # (the Lynel's 7baf43ae: the copy runs on a unit, drifts and stands; its owner stands at 0 all the while)
        cop = rows([0.49, 0.99, 0.992, 0.996, 1.496] + [1.496] * 60)
        own = rows([0.0] * 80, t0=100.0 - 5 / 60.0)
        self.assertEqual(check.copy_frozen(cop, own, 0.0), [])

    def test_slow_clip_on_both_sides_is_no_freeze(self):
        # (a clip at rate 0.01, its clock stepping 0.005 a frame on the copy and its owner alike: below COPY_DRIFT, but its
        # own step; neither a freeze nor held)
        cop = rows(run(80, step=0.005), cmd='5105c11b')
        own = rows(run(90, step=0.005), cmd='5105c11b', t0=100.0 - 5 / 60.0)
        self.assertEqual(check.copy_frozen(cop, own, 0.0), [])
        share, n = check.clip_uneven(cop)
        self.assertEqual((share, n), (0.0, 79))

    def test_copy_standing_while_its_thinned_owner_runs_counts(self):
        # (the lead's review of e2b4521c7: the copy runs 9 steps and stands 60 while its owner, thinned to a step in 8
        # (under COPY_FROZEN_STEPS steps in copy_frozen's window), runs on: measured, as its owner did not stand)
        cop = rows(run(9) + [4.0] * 60, cmd='0bd501c0')
        own = rows([0.5 * (q // 8) for q in range(90)], cmd='0bd501c0', t0=100.0 - 5 / 60.0)
        share, n = check.clip_uneven(cop, own, 0.0)
        self.assertEqual(n, 68)
        self.assertGreater(share, 0.8)
        self.assertEqual(check.clip_uneven(cop), (None, 0))   # (alone, as before: left out)

    def test_copy_standing_with_its_standing_owner_is_left_out(self):
        cop = rows(run(9) + [4.0] * 60, cmd='0bd501c0')
        own = rows(run(9) + [4.0] * 70, cmd='0bd501c0', t0=100.0 - 5 / 60.0)
        self.assertEqual(check.clip_uneven(cop, own, 0.0), (None, 0))

    def test_thinned_clip_counts(self):
        clocks = [0.5 * (q // 4) for q in range(120)]   # (its clock moves one frame in four)
        share, n = check.clip_uneven(rows(clocks, cmd='0bd501c0'))
        self.assertEqual(n, 119)
        self.assertGreater(share, 0.5)


if __name__ == '__main__':
    unittest.main()
