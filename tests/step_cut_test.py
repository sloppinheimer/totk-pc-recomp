"""tools/coop/check.py steps_judged, its cuts by the copy game's frame rows, on made-up records: an owner B begins a
command and makes a key just before the copy game A's frame rows of that enemy stop. With A's once-a-second line then
naming the enemy beyond the frame line's 40 m of its Links, the step is not judged (it left the line); with the line
naming it near, or not naming it at all (a copy lost or gone), the step is missing, as is a key made where A had no row
of it while its line had it near. Planted for the lead's review of ef019cc06. No game files.

Run with .venv: python tests/step_cut_test.py
"""
import contextlib
import io
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools' / 'coop'))
import check  # noqa: E402

SID = '00000000c0ffee01'
KEY = 'Vo_PlantedKey'
LOG = {'A': ['test: moves: step'], 'B': ['test: moves: step']}   # (told apart by identity: the step is B's)


def rows(t0, t1, cmd_at=None):
    # (series rows: t, place, quat, command, clock, armed, frame number)
    out, t, n = [], t0, 0
    while t <= t1 + 1e-9:
        cmd = 'cmd2' if cmd_at is not None and t >= cmd_at else 'cmd1'
        out.append((t, [0.0, 0.0, 0.0], [0, 0, 0, 1], cmd, 0.5 * n, 0, n))
        t += 1 / 60.0
        n += 1
    return out


def line(t, dist):   # (a once-a-second line of the copy's game: its Link at the origin, the enemy dist m off, or absent)
    return {'k': 's', 't': t, 'links': [[0.0, 0.0, 0.0]], 'a': [] if dist is None else [{'id': 'r' + SID, 'p': [dist, 0.0, 0.0]}]}


def judge(dist_after, key_at=10.30, copy_end=10.25):
    """B owns the enemy: its rows run on and begin cmd2 at 10.30; A's rows of the copy stop at copy_end; A's lines name
    it 10 m off at 10.0 and dist_after (None: not at all) at 11.0"""
    step = {'n': 7, 'name': 'Enemy_Planted', 'actor': '1', 't0': 10.0, 't1': 11.0, 'what': 'AS Planted', 'of0': True, 'id': SID}
    saved = check.log_lines, check.tour_steps, check.game_pauses
    check.log_lines = lambda d: LOG[d]
    check.tour_steps = lambda lines: [step] if lines is LOG['B'] else []
    check.game_pauses = lambda d: []
    try:
        # (and another enemy's rows in A running on, so A's record has not ended)
        ser = [{'r' + SID: rows(9.0, copy_end), 'r00000000beefbeef': rows(9.0, 12.0)}, {'r' + SID: rows(9.0, 12.0, cmd_at=10.30)}]
        own_ev = [{'k': 'e', 'w': 't', 'a': 'r' + SID, 'key': KEY, 't': key_at}]
        fail, out = [], io.StringIO()
        with contextlib.redirect_stdout(out):
            check.steps_judged(['A', 'B'], [], own_ev, ser, {}, fail, ([line(10.0, 10.0), line(11.0, dist_after)], []))
        return out.getvalue(), [f for f in fail if 'did not show' in f]
    finally:
        check.log_lines, check.tour_steps, check.game_pauses = saved


class StepCuts(unittest.TestCase):
    def test_left_the_line_is_not_judged(self):
        out, miss = judge(50.0)
        self.assertIn("out of that game's frame line", out)
        self.assertFalse(miss, out)

    def test_vanished_near_is_missing(self):
        out, miss = judge(10.0)
        self.assertTrue(miss and KEY in miss[0], out)

    def test_gone_from_the_line_is_missing(self):
        out, miss = judge(None)   # (the copy gone: its game's line no longer names it)
        self.assertTrue(miss and KEY in miss[0], out)

    def test_far_key_with_near_line_is_missing(self):
        # (no copy row near the key at 10.9, the rows having stopped at 10.25, and its line at 11 naming it near)
        out, miss = judge(10.0, key_at=10.9)
        self.assertTrue(miss and KEY in miss[0], out)

    def test_far_key_beyond_the_line_is_not_looked_for(self):
        out, miss = judge(74.0, key_at=10.9)
        self.assertFalse([f for f in miss if KEY in f], out)


if __name__ == '__main__':
    unittest.main()
