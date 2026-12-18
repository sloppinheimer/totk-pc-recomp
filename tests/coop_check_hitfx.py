r"""Cases for tools/coop/check.py's hit reactions (hitfx_judged): a blow whose enemy the other game has unloaded, its Link
far off, is left out; the same loss near that Link still fails; and two Links' blows within 40 ms are each their own. On
made-up records (no game data). The cases behind them are the survey of 2026-12-18, Bokoblin_Bone_D and Lynel_D.
Run: .venv\Scripts\python.exe tests\coop_check_hitfx.py"""
import contextlib
import io
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
import check  # noqa: E402

EN = 'p1'


def r(t, key):
    return {'t': t, 'w': 'r', 'a': EN, 'key': key}


def h(t, by):
    return {'t': t, 'w': 'h', 'a': EN, 'by': by}


def frames(t0, t1):
    return [{'t': t0 + k * 0.1, 'a': [[EN, 0.0, 0.0, 0.0]]} for k in range(int((t1 - t0) * 10) + 1)]


def secs(x, a=()):
    return [{'t': float(t), 'links': [[x, 0.0, 0.0]], 'a': list(a)} for t in range(0, 40)]


def run(EA, EB, FB, bx, ab=()):
    fail = []
    with contextlib.redirect_stdout(io.StringIO()):
        check.hitfx_judged(EA, EB, fail, FA=frames(0, 39), FB=FB, me_ids=(1, 2), SA=secs(0.0), SB=secs(bx, ab))
    return fail


blows = [r(20.0 + 2 * k, 'G1:0') for k in range(5)]
both_a, both_b = [], []
for k in range(5):   # (A's blow, B's post for it 14 ms later, B's own hit-stop and post after that; A's post for B's)
    t = 5.0 + 2 * k
    both_a += [h(t - 0.006, 'L1'), r(t, 'G0:0'), r(t + 0.16, 'S0:0'), r(t + 0.27, 'G0:0')]
    both_b += [r(t + 0.014, 'T0:0'), h(t + 0.022, 'L2'), r(t + 0.029, 'G0:0'), r(t + 0.284, 'T0:0')]
shock_a = [r(5.0 + 2 * k, 'S0:0') for k in range(5)]   # (B's shockwave: its post says a stand-in's, its hit-stop B's Link)
shock_b = [e for k in range(5) for e in (h(4.9 + 2 * k, 'L2'), r(4.907 + 2 * k, 'T0:0'))]
CASES = [
    ('unloaded there, its Link 400 m off: left out', run(blows, [], frames(0, 10), 400.0), 0),
    ('no actor there, its Link 20 m off: a loss', run(blows, [], frames(0, 10), 20.0), 1),
    ('its Link 400 m off, the actor there: a loss', run(blows, [], frames(0, 39), 400.0), 1),
    ('its Link 80 m off, the actor in its seconds alone: a loss', run(blows, [], frames(0, 10), 80.0, [{'id': EN}]), 1),
    ('both Links within 40 ms, all posted', run(both_a, both_b, frames(0, 39), 5.0), 0),
    ('a shockwave of its own, posted in the other game', run(shock_a, shock_b, frames(0, 39), 5.0), 0),
    ('a shockwave of its own, not posted there', run([], shock_b, frames(0, 39), 5.0), 1),
]
# (three arrows of one volley, one reaction: one of three, not three)
volley = [dict(h(5.0 + k * 0.001, EN), a='L1', shot=1, ty=6) for k in range(3)] + [r(5.006, 'G1:0')]
for e in volley[:3]:
    e['by'] = EN
told = io.StringIO()
with contextlib.redirect_stdout(told):
    check.hitfx_judged(volley, [], [], me_ids=(1, 2))
CASES.append(('a volley of three with one reaction', [] if 'type 6: 1 of 3' in told.getvalue() else [told.getvalue()], 0))
bad = [(n, f) for n, f, want in CASES if len(f) != want]
for n, f in bad:
    print('FAILED:', n, f)
print(f'{len(CASES) - len(bad)} of {len(CASES)} cases right')
sys.exit(bool(bad))
