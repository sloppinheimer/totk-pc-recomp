"""tools/coop/check.py steps_judged, its cuts by the copy game's frame rows, on made-up records. An owner B begins a
command and makes a key near the time the copy game A's frame rows of that enemy stop. A part is cut (not judged) only
when both games' once-a-second lines nearest the part's time place the enemy beyond the frame line's 40 m of their
Links: the copy in A's line, the owner in B's. Else it is missing: a copy lost or gone while near, one stuck far off
while its owner stands near, one whose nearest line has it near (back from far, then dead or frozen), a line listing no
Link, an enemy at exactly 40 m. Planted for the lead's reviews of ef019cc06 and a5adbb627. No game files.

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


def line(t, dist, links=True):   # (a once-a-second line: its Link at the origin, the enemy dist m off, or absent)
    return {'k': 's', 't': t, 'links': [[0.0, 0.0, 0.0]] if links else [],
            'a': [] if dist is None else [{'id': 'r' + SID, 'p': [dist, 0.0, 0.0]}]}


def judge(copy_d, owner_d=None, key_at=10.60, cmd_at=10.60, spans=((9.0, 10.25),), links=True):
    """B owns the enemy: its rows run 9 to 12 and begin cmd2 at cmd_at, its key at key_at; A's rows of the copy run over
    spans. copy_d and owner_d: the enemy's distance in A's and B's lines at 10.0 and 11.0 (owner_d: as copy_d)"""
    owner_d = copy_d if owner_d is None else owner_d
    step = {'n': 7, 'name': 'Enemy_Planted', 'actor': '1', 't0': 10.0, 't1': 11.0, 'what': 'AS Planted', 'of0': True, 'id': SID}
    saved = check.log_lines, check.tour_steps, check.game_pauses
    check.log_lines = lambda d: LOG[d]
    check.tour_steps = lambda lines: [step] if lines is LOG['B'] else []
    check.game_pauses = lambda d: []
    try:
        cop = [r for a, b in spans for r in rows(a, b)]
        # (and another enemy's rows in A running on, so A's record has not ended)
        ser = [{'r' + SID: cop, 'r00000000beefbeef': rows(9.0, 12.0)}, {'r' + SID: rows(9.0, 12.0, cmd_at=cmd_at)}]
        own_ev = [{'k': 'e', 'w': 't', 'a': 'r' + SID, 'key': KEY, 't': key_at}]
        snaps = ([line(10.0, copy_d[0], links), line(11.0, copy_d[1], links)], [line(10.0, owner_d[0], links), line(11.0, owner_d[1], links)])
        fail, out = [], io.StringIO()
        with contextlib.redirect_stdout(out):
            check.steps_judged(['A', 'B'], [], own_ev, ser, {}, fail, snaps)
        return out.getvalue(), [f for f in fail if 'did not show' in f]
    finally:
        check.log_lines, check.tour_steps, check.game_pauses = saved


class StepCuts(unittest.TestCase):
    def missing(self, out, miss):
        self.assertTrue(miss and KEY in miss[0], out)

    def test_left_the_line_is_not_judged(self):
        out, miss = judge((10.0, 50.0))
        self.assertIn("out of that game's frame line", out)
        self.assertFalse(miss, out)

    def test_vanished_near_is_missing(self):
        self.missing(*judge((10.0, 10.0)))

    def test_gone_from_the_line_is_missing(self):
        self.missing(*judge((10.0, None)))   # (the copy gone: its game's line no longer names it)

    def test_copy_far_while_its_owner_is_near_is_missing(self):
        # (the copy stuck or misplaced far off, its owner fighting 10 m from its Link: a wrong place is a miss)
        self.missing(*judge((60.0, 60.0), owner_d=(10.0, 10.0)))

    def test_stop_resume_and_die_near_is_missing(self):
        # (out at 10.25, back from 10.8 and its rows gone again from 11.2, dead near: the line nearest the part at 10.9,
        # 11.0, has it 10 m off, though the one at 10.0 had it at 50)
        self.missing(*judge((50.0, 10.0), owner_d=(50.0, 10.0), key_at=10.9, cmd_at=10.9, spans=((9.0, 10.25), (10.8, 11.2))))

    def test_part_half_a_second_after_the_stop(self):
        out, miss = judge((50.0, 50.0), key_at=10.75, cmd_at=10.75)
        self.assertFalse(miss, out)
        self.missing(*judge((10.0, 10.0), key_at=10.75, cmd_at=10.75))

    def test_line_with_no_links_is_missing(self):
        self.missing(*judge((50.0, 50.0), links=False))

    def test_enemy_at_exactly_40_m_is_missing(self):
        self.missing(*judge((40.0, 40.0)))

    def test_far_key_with_near_line_is_missing(self):
        # (no copy row near the key at 10.9, the rows having stopped at 10.25, and its line at 11 naming it near)
        self.missing(*judge((10.0, 10.0), key_at=10.9))

    def test_far_key_beyond_the_line_is_not_looked_for(self):
        out, miss = judge((10.0, 74.0), key_at=10.9)
        self.assertFalse([f for f in miss if KEY in f], out)


if __name__ == '__main__':
    unittest.main()
