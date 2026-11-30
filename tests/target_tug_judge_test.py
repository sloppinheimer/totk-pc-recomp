"""tools/coop/check.py targets_judged on made-up records: an enemy's battle target pulled to and fro between two players.
The storm is the one of the hand plays of 2026-11-29 (a write every 3 frames, slot 0 on the owner's own Link one frame in
three); a few writes spread over a fight, a copy with no player named and a record without the "tg" block pass.

Run with .venv: python tests/target_tug_judge_test.py
"""
import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools' / 'coop'))
import check  # noqa: E402

WRITE = ("[host] coop: en: brain: Enemy_Planted 1d204b7b8 {why}: verb 12 -> 12 (its owner's 0); target slot 0 filled with "
         "PlayerPuppet_LnkV (kind 2, emitter 43)\n")
POS = '[host] coop: en: pos: {ns} a1e96556a2b7a836 o 0.0 0.0 0.0 0.0 1.0 0.0 0.0 Run 1.00 hp 5\n'


def log(write_frames, n, why='its target put back'):
    """n frames of a fight at 60 a second, the target written in write_frames"""
    return ''.join(POS.format(ns=int((100 + k / 60) * 1e9)) + (WRITE.format(why=why) if k in write_frames else '') for k in range(n))


def frames(who):
    return [{'k': 'f', 't': 100 + k / 60, 'tg': {'pa': [w, -1]}} for k, w in enumerate(who)]


def judge(log_b='', fb=(), fa=()):
    fail, out = [], io.StringIO()
    with tempfile.TemporaryDirectory() as t:
        ds = [Path(t) / 'a', Path(t) / 'b']
        for d, s in zip(ds, ('', log_b)):
            (d / 'logs').mkdir(parents=True)
            (d / 'logs' / 'totk.log').write_text(s, encoding='utf-8')
        with contextlib.redirect_stdout(out):
            check.targets_judged([str(d) for d in ds], (list(fa), list(fb)), {}, fail)
    return out.getvalue(), fail


class Targets(unittest.TestCase):
    def test_the_storm_fails_by_the_log(self):
        out, fail = judge(log(set(range(0, 120, 3)), 120))
        self.assertEqual(len(fail), 1, out)

    def test_the_storm_fails_by_the_record(self):
        out, fail = judge(fb=frames([2 if k % 3 == 0 else 1 for k in range(120)]))
        self.assertEqual(len(fail), 1, out)

    def test_a_slow_tug_fails(self):   # (twice a second without end: the Cliff Bokoblins in verb 44)
        out, fail = judge(log(set(range(0, 900, 33)), 900, "the owner's choice"))
        self.assertEqual(len(fail), 1, out)

    def test_a_fight_passes(self):   # (a struck turn every few seconds, and the game's own switch)
        out, fail = judge(log({10, 250, 500}, 600, "the owner's choice"), frames([1] * 250 + [2] * 250 + [1] * 100))
        self.assertFalse(fail, out)

    def test_no_target_named_passes(self):
        out, fail = judge(fb=frames([1 if k % 2 else -1 for k in range(120)]))
        self.assertFalse(fail, out)

    def test_no_block_is_said(self):
        out, fail = judge(fb=[{'k': 'f', 't': 100.0}])
        self.assertFalse(fail, out)
        self.assertIn('not judged', out)


if __name__ == '__main__':
    unittest.main()
