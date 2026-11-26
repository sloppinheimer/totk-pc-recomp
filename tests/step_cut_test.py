"""tools/coop/check.py steps_judged, its cuts by the copy game's frame rows, on made-up records. An owner B begins a
command and makes a key near the time the copy game A's frame rows of that enemy stop. A part is cut (not judged) only
when A's once-a-second line taken while A wrote no frame row of it (the first after the stop; with no row near the
part, the nearest such) places the copy beyond the frame line's 40 m of A's Links, within 3 m of its owner's place
then. Else it is missing: a copy lost or gone while near, one misplaced far off while its owner stands near, one back
near and then dead or frozen, a line listing no Link, a copy at exactly 40 m. Planted for the lead's reviews of
ef019cc06, a5adbb627 and 10b0c2290.

The made-up records keep to what a real one can hold: each game writes frame rows of an enemy only within 40 m of its
own Link, and no line of A has the copy beyond 40 m while A writes rows of it. No game files.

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


def rows(t0, t1, at, cmd_at=None, near=None):
    """series rows (t, place, quat, command, clock, armed, frame number) one frame apart, the enemy at at(t) on x;
    near(x): written only where it holds"""
    out, t, n = [], t0, 0
    while t <= t1 + 1e-9:
        x = at(t)
        if x is not None and (near is None or near(x)):
            cmd = 'cmd2' if cmd_at is not None and t >= cmd_at else 'cmd1'
            out.append((t, [x, 0.0, 0.0], [0, 0, 0, 1], cmd, 0.5 * n, 0, n))
        t += 1 / 60.0
        n += 1
    return out


def line(t, x, link_x, links=True):   # (a once-a-second line: its Link at link_x, the enemy at x, or not named)
    return {'k': 's', 't': t, 'links': [[link_x, 0.0, 0.0]] if links else [],
            'a': [] if x is None else [{'id': 'r' + SID, 'p': [x, 0.0, 0.0]}]}


def judge(copy_x, owner_x=None, link_b=0.0, key_at=10.60, cmd_at=10.60, spans=((9.0, 10.25),), links=True, out_at=None, owner_walk=0.0, third=False, pauses_a=()):
    """B owns the enemy, A has its copy, A's Link at x 0 and B's at link_b. copy_x: the copy's place in A, at 10.0 and
    from 10.5 (A's lines at 10.0 and 11.0 name it so); A's rows of it run over spans, where it is within 40 m. owner_x
    (as copy_x when None): the owner's place in B, likewise; B's rows of it run 9 to 12 where it is within 40 m of B's
    Link, beginning cmd2 at cmd_at; its key at key_at. out_at: the time both leave copy_x[0] (default 10.5), their
    place before it 10 m. owner_walk: the owner's m/s along x from 10.5; third: lines at 12 too. The lines name each
    where its rows have it"""
    owner_x = copy_x if owner_x is None else owner_x
    step = {'n': 7, 'name': 'Enemy_Planted', 'actor': '1', 't0': 10.0, 't1': 11.0, 'what': 'AS Planted', 'of0': True, 'id': SID}
    saved = check.log_lines, check.tour_steps, check.game_pauses
    check.log_lines = lambda d: LOG[d]
    check.tour_steps = lambda lines: [step] if lines is LOG['B'] else []
    check.game_pauses = lambda d: list(pauses_a) if d == 'A' else []   # (pauses_a: the copy game A's (start, end))
    try:
        pre = (lambda t, x: 10.0 if out_at is not None and t < out_at else x)
        c_at = lambda t: pre(t, copy_x[0] if t < 10.5 else copy_x[1])
        o_at = lambda t: pre(t, owner_x[0] if t < 10.5 else owner_x[1] + owner_walk * (t - 10.5))
        cop = [r for a, b in spans for r in rows(a, b, c_at)]
        assert all(abs(r[1][0]) <= check.FRAME_NEAR for r in cop), 'a copy row beyond 40 m of its Link'
        # (and another enemy's rows in A running on, so A's record has not ended)
        ser = [{'r' + SID: cop, 'r00000000beefbeef': rows(9.0, 12.0, lambda t: 5.0)},
               {'r' + SID: rows(9.0, 12.0, o_at, cmd_at, near=lambda x: abs(x - link_b) <= check.FRAME_NEAR)}]
        own_ev = [{'k': 'e', 'w': 't', 'a': 'r' + SID, 'key': KEY, 't': key_at}]
        ts = (10.0, 11.0, 12.0) if third else (10.0, 11.0)
        snaps = ([line(t, c_at(t), 0.0, links) for t in ts], [line(t, o_at(t), link_b, links) for t in ts])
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
        self.assertIn("frame rows of the copy stopped", out)
        self.assertFalse(miss, out)

    def test_far_copy_its_owner_by_the_other_link_is_not_judged(self):
        # (the lead's review of 10b0c2290: the copy rightly 46 m from A's Link, its owner at the same place fighting by
        # B's Link, B writing its rows and its new command; not a miss of the key, the command or anything)
        out, miss = judge((10.0, 46.0), link_b=46.0)
        self.assertIn("frame rows of the copy stopped", out)
        self.assertFalse(miss, out)

    def test_no_row_near_the_part_is_not_judged(self):
        # (A's rows end at 10.05, over 0.5 s before the part, with no stop near it: far(), its own message)
        out, miss = judge((10.0, 46.0), link_b=46.0, spans=((9.0, 10.05),))
        self.assertIn("wrote no frame row of the copy within 0.5 s", out)
        self.assertFalse(miss, out)

    def test_part_just_after_the_stop(self):
        # (the copy leaves at 10.25, its owner's part at 10.4: the line nearest the part, at 10.0, was taken while A's
        # rows ran, so has it near; the first after the stop, at 11.0, has it beyond at its owner's place)
        out, miss = judge((10.0, 50.0), link_b=50.0, key_at=10.4, cmd_at=10.4)
        self.assertFalse(miss, out)
        self.assertIn("frame rows of the copy stopped", out)
        self.missing(*judge((10.0, 10.0), key_at=10.4, cmd_at=10.4))

    def test_vanished_near_is_missing(self):
        self.missing(*judge((10.0, 10.0)))

    def test_gone_from_the_line_is_missing(self):
        self.missing(*judge((10.0, None), owner_x=(10.0, 10.0)))   # (the copy gone: its game's line no longer names it)

    def test_copy_misplaced_far_while_its_owner_is_near_is_missing(self):
        # (the copy thrown 60 m off, its owner fighting 10 m from B's Link: a wrong place is a miss)
        self.missing(*judge((10.0, 60.0), owner_x=(10.0, 10.0)))

    def test_copy_beyond_but_away_from_its_owner_is_missing(self):
        # (both beyond 40 m of their Links, the copy 8 m from its owner)
        self.missing(*judge((10.0, 58.0), owner_x=(10.0, 50.0)))

    def test_stop_resume_and_die_near_is_missing(self):
        # (out at 9.8, A's line at 10.0 having it 50 m off; back from 10.8 and its rows gone again from 11.2, dead
        # near: no line after that stop, and A's line at 11.0 has it 10 m off)
        self.missing(*judge((50.0, 10.0), key_at=10.9, cmd_at=10.9, spans=((9.0, 9.8), (10.8, 11.2)), out_at=9.81))

    def test_part_half_a_second_after_the_stop(self):
        out, miss = judge((10.0, 50.0), key_at=10.75, cmd_at=10.75)
        self.assertFalse(miss, out)
        self.missing(*judge((10.0, 10.0), key_at=10.75, cmd_at=10.75))

    def test_line_with_no_links_is_missing(self):
        self.missing(*judge((10.0, 50.0), links=False))

    def test_copy_at_exactly_40_m_is_missing(self):
        self.missing(*judge((10.0, 40.0)))

    def test_far_key_with_near_line_is_missing(self):
        # (no copy row near the key at 10.9, the rows having stopped at 10.25, and its line at 11 naming it near)
        self.missing(*judge((10.0, 10.0), key_at=10.9))

    def test_frozen_copy_at_its_owners_place_is_missing(self):
        # (the lead's review of b2db79728: the copy leaves A's line at 10.3 for 50 m and stands there on A's lines at 11
        # and 12, while its owner walks on from 50 at 2 m/s, within 3 m of it at 11; frozen, not out of the line)
        self.missing(*judge((50.0, 50.0), link_b=50.0, out_at=10.3, owner_walk=2.0, third=True))

    def test_still_copy_by_its_still_owner_is_not_judged(self):
        # (both standing beyond 40 m: the owner moved 0.4 m between the lines, under 1 m, so the copy's standing is its owner's)
        out, miss = judge((50.0, 50.0), link_b=50.0, out_at=10.3, owner_walk=0.4, third=True)
        self.assertFalse(miss, out)
        self.assertIn("frame rows of the copy stopped", out)

    def test_command_after_the_copys_resume_is_judged(self):
        # (the lead's review of e2b4521c7: A paused 9.6 to 10.3, its rows of the copy back from 10.35; its owner's cmd2
        # at 10.6 is in the pause's 0.6 s tail but after the copy was shown again, so judged, and the copy never shows it.
        # The key at 10.6 stays out, made in the tail)
        out, miss = judge((10.0, 10.0), key_at=10.6, cmd_at=10.6, spans=((9.0, 9.55), (10.35, 12.0)), pauses_a=((9.6, 10.3),))
        self.assertTrue(miss and 'cmd2' in miss[0], out)

    def test_command_in_the_tail_before_the_resume_is_not_judged(self):
        # (the same, the copy's rows not back until 10.7: cmd2 at 10.6 is lag, not looked for)
        out, miss = judge((10.0, 10.0), key_at=10.6, cmd_at=10.6, spans=((9.0, 9.55), (10.7, 12.0)), pauses_a=((9.6, 10.3),))
        self.assertFalse([f for f in miss if 'cmd2' in f], out)

    def test_far_key_beyond_the_line_is_not_looked_for(self):
        out, miss = judge((10.0, 74.0), key_at=10.9)
        self.assertFalse([f for f in miss if KEY in f], out)


if __name__ == '__main__':
    unittest.main()
