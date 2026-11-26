"""tools/coop/check.py loop_ends, the held effects' and trails' ends, on made-up records: an owner that ends a spell and
restarts it 12 ms later, its copy ending each spell about 0.54 s after it (its end told at the owner's end, then its
own fade), is no finding, with event numbers ("ev") and without; with them, a copy's spell ended 2 s or more before its
owner's, and one left on 2 s or more after its owner's, are findings. Without them (an older record, judged by key) an
end within 2 s of any of the other side's matches, so neither is told from an end just after a restart: the reason the
records carry the numbers. No game files.

Run with .venv: python tests/loop_ends_test.py
"""
import contextlib
import io
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools' / 'coop'))
import check  # noqa: E402

ACTOR = 'r00000000e966f2ee'
KEY = 'GrassTrackLoop'


def start(t, ev=None):
    e = {'k': 'e', 't': t, 'w': 't', 'a': ACTOR, 'key': KEY, 'from': '0x340ab8', 'from2': '0'}
    if ev:
        e['ev'] = ev
    return e


def end(t, ev=None):
    e = {'k': 'e', 't': t, 'w': 'q', 'a': ACTOR, 'key': KEY, 'of': 't', 'from': '0x3914ec'}
    if ev:
        e['ev'] = ev
    return e


def judge(owner_spells, copy_spells, numbered):
    """owner_spells, copy_spells: [(start, end or None)], game A runs the enemy; returns the findings"""
    E = [[], []]
    for g, sp in ((0, owner_spells), (1, copy_spells)):
        for n, (a, b) in enumerate(sp):
            ev = 100 * (g + 1) + n if numbered else None
            E[g].append(start(a, ev))
            if b is not None:
                E[g].append(end(b, ev))
        E[g].sort(key=lambda e: e['t'])
    shown = [{ACTOR: [90 + 0.1 * k for k in range(400)]} for _ in (0, 1)]   # (both games list it near a Link throughout)
    check.LOOP_STATE['q_noact'] = [0, 0]
    fail = []
    with contextlib.redirect_stdout(io.StringIO()):
        check.loop_ends(E, lambda g, e: 0, shown, ([], []), {ACTOR: 'Enemy_Bokoblin_Middle'}, fail)
    return fail


# The owner's spells: one ended at 103.0 and restarted at 103.012, which ran to 110.0.
OWNER = [(100.0, 103.0), (103.012, 110.0)]


class LoopEnds(unittest.TestCase):
    def check_both(self, copy, want, numbered_only=False):
        for numbered in ((True,) if numbered_only else (True, False)):
            with self.subTest(numbered=numbered):
                fail = judge(OWNER, copy, numbered)
                self.assertEqual(len(fail), len(want), fail)
                for f, w in zip(fail, want):
                    self.assertIn(w, f)

    def test_copy_end_after_owner_restart_is_no_finding(self):
        # (the copy's end of the first spell at 103.54, after the owner's restart: beh-live-one-hand at 137126.43)
        self.check_both([(100.02, 103.54), (103.03, 110.54)], [])

    def test_copy_ended_early_is_a_finding(self):
        # (the copy's second spell ended at 104.5 while its owner's ran to 110.0)
        self.check_both([(100.02, 103.54), (103.03, 104.5)], ['ended 2 s or more before its owner'], numbered_only=True)

    def test_copy_left_on_is_a_finding(self):
        # (the copy's second spell still on at 113.0, 3 s past its owner's end)
        self.check_both([(100.02, 103.54), (103.03, 113.0)], ['still on 2 s after its owner'], numbered_only=True)

    def test_start_that_made_no_event_shifts_nothing(self):
        # (a numbered record's start line with no "ev": its emit made no event, as B's two after the hand-over at
        # 137081 in beh-live-one-hand; it has no end and pairs with nothing)
        fail = judge(OWNER, [(100.02, 103.54), (103.03, 110.54)], True)
        self.assertEqual(fail, [])
        E_extra = start(99.5)
        orig = check.loop_ends
        try:
            def with_extra(E, *a, **k):
                E[1].insert(0, E_extra)
                return orig(E, *a, **k)
            check.loop_ends = with_extra
            self.assertEqual(judge(OWNER, [(100.02, 103.54), (103.03, 110.54)], True), [])
        finally:
            check.loop_ends = orig

    def test_copy_ended_early_with_no_restart_is_a_finding_without_numbers(self):
        # (a lone spell the copy ended at 102.0 while its owner's ran to 110.0: no end of the owner's near it)
        for numbered in (True, False):
            with self.subTest(numbered=numbered):
                fail = judge([(100.0, 110.0)], [(100.02, 102.0)], numbered)
                self.assertEqual(len(fail), 1, fail)
                self.assertIn('ended 2 s or more before its owner', fail[0])


if __name__ == '__main__':
    unittest.main()
