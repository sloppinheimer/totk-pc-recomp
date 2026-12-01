r"""Cases for tools/coop/check.py shots_aim (an enemy's shot on its copy against its owner's) and flies_by_place, on made-up
two-game records (no game data). A copy shot put by its owner's states has no body velocity: it flies by its places; one left
lying where its owner's was thrown still fails.
Run: .venv\Scripts\python.exe tests\coop_check_shot.py"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'coop'))
sys.argv = ['check.py']
import check  # noqa: E402


def run(copy, frs=(1, 3, 10, 30), v=40.0, vel=(0.0, 0.0, 0.0), owner=None):
    """the owner's shot flies along x at v m/s from frame 0; copy(fr) is the copy's place along x"""
    own = owner or (lambda f: v * f / 60.0)
    e = lambda f, p, c, vv, t: {'k': 'e', 'w': 'j', 't': t + f / 60.0, 'a': 'p1', 'rec': 'r/0', 'no': 3, 'c': c, 'fr': f, 'p': [p, 0.0, 0.0],
                                'aim': [0.0, 0.0, 0.0], 'vel': list(vv)}
    A = [e(f, own(f), 0, (v, 0.0, 0.0), 1000.0) for f in frs]
    B = [e(f, copy(f), 1, vel, 1000.05) for f in frs]
    fail = []
    check.shots_aim(A, B, {}, {'p1': 'Enemy_Golem_Junior'}, fail)
    return len(fail)


at = lambda f: 40.0 * f / 60.0
CASES = [
    ('put on its owner\'s path, body velocity 0 (the play)', run(at), 0),
    ('the same, 30 ms behind', run(lambda f: max(0.0, at(f - 1.8))), 0),
    ('left lying where it was thrown', run(lambda f: 0.0), 1),
    ('left in the hand, carried a little', run(lambda f: 0.02 * f), 1),
    ('flying by its body', run(at, vel=(40.0, 0.0, 0.0)), 0),
    ('its owner\'s come to rest after 30 frames, the copy there', run(lambda f: at(min(f, 30)), frs=(1, 10, 30, 60, 90), owner=lambda f: at(min(f, 30))), 0),
    ('one sample only, no velocity: judged by it', run(at, frs=(3,)), 1),
]
def rest(dead_s):
    """a thrown part's copy that comes to rest at 1004.4 in a moment its owner's game stands; its owner's death word is in
    the seconds' lines from second dead_s on (None: never)"""
    row = lambda t: (t, (5.0, 0, 0), (0, 0, 0, 1), 'x', 0.0)
    ser = [{'p1': [row(1004.4 + k / 60.0) for k in range(300)]}, {}]
    S = [[], []]
    for t in range(1000, 1012):
        for g, r in ((0, 'c'), (1, 'o')):
            ds = 37647 if dead_s is not None and t >= dead_s else 0
            S[g].append({'k': 's', 't': float(t), 'links': [[0, 0, 0]],
                         'a': [{'id': 'p1', 'n': 'Enemy_Golem_Upper_Arm_R', 'st': 6 if ds else 4, 'r': r, 'p': [5.0, 0, 0], 'ds': ds}]})
    fail = []
    return check.freezes(ser, S, {'p1': {t: 1 for t in range(1000, 1012)}}, [[], [(1004.0, 1004.5)]], [[], []], {}, [check.defaultdict(list), check.defaultdict(list)],
                         {'p1': 'Enemy_Golem_Upper_Arm_R'}, fail)


CASES += [
    ('a copy that stands on after a stand of its owner, alive', rest(None), 1),
    ('its owner dead and asleep in its reserve by the next line (the play)', rest(1005), 0),
    ('its owner dead already', rest(1003), 0),
    ('its owner dead seconds later', rest(1008), 1),
]
def bow(undone, copy_at=1000.0):
    """a Lynel's put-away of its bow 12 ms before its game heard the other's claim: its own sync drew the bow again 33 ms on, or not"""
    p = lambda w, t, src: {'w': w, 't': t, 'a': 'p1', 'key': '3', 'src': src}
    E = [p('p', 1000.0, '')] + ([p('d', 1000.033, 'sync')] if undone else [])
    return int(check.given_up(E, E[0], [copy_at] if copy_at else []))


CASES += [
    ('a put-away undone as its game became the copy', bow(True), 1),
    ('the same, not undone: the other game must make it', bow(False), 0),
    ('the same, undone, but no change of owner about it', bow(True, None), 0),
]


def late(armed_to, frames=True):
    """a blow at 1002.0 of a copy whose clip ran through its game's stand; its owner's attack armed from 1000.5 to armed_to"""
    rows = [(1000 + k / 60.0, None, None, None, None, int(1000.5 <= 1000 + k / 60.0 <= armed_to)) for k in range(180)] if frames else []
    v = check.stood_late(rows, 1002.0)
    return None if v is None else round(v, 1)


CASES += [
    ("a blow through a stand while its owner's attack is armed", late(1002.5), 0),
    ('the same just after it', late(1001.7), 0),
    ("the same a second after its owner's attack ended", late(1001.0), 1.0),
    ("the same with no frames of it in its owner's game", late(1001.0, False), None),
]


def nodes(errs, name='Enemy_Treant_E', stood=()):
    """a copy's motion lines, one a second, with its nodes' largest error and how many were within half a unit"""
    L = []
    for k, (e, w) in enumerate(errs):
        L += ['[host] coop: clock: 22:14:13 t %.3f world 1.0 ms 1' % (1000 + k),
              '[host] coop: en: motion: 000000004898f97a %s: delay 51 ms, x; nodes 120 paired (%d within half a unit), 0 with none or another length, the largest node error %.2f units; controller weights off by 0.00' % (name, w, e)]
    return len(check.nodes_off(L, list(stood)))


CASES += [
    ('a copy whose clip nodes stood 44 units off for two seconds', nodes([(44.5, 4)] * 2), 1),
    ('the same for one', nodes([(44.5, 4)]), 0),
    ('three seconds with one of two nodes on its place', nodes([(44.5, 60)] * 3), 0),
    ('three seconds while its game sat in a menu', nodes([(44.5, 4)] * 3, stood=[(999, 1003)]), 0),
    ('an animal', nodes([(44.5, 4)] * 3, name='Animal_Fox_A'), 0),
]

def bounce(copy60, end, own60=(0.6, 0.4, 1.5), copy30=(-9.3, -4.1, -4.5)):
    """a thrown rock, its owner's struck the ground after frame 30; the copy's velocity at frames 30 and 60 and how far from its owner's it lies at 90"""
    fly, rest = (-9.35, 5.5, -4.54), (0.0, 0.0, 0.0)
    rows = lambda c, vs, t, e: [{'k': 'e', 'w': 'j', 't': t + f / 60.0, 'a': 'p1', 'rec': 'r/0', 'no': 3, 'c': c, 'fr': f,
                                 'p': [e, 0.0, 0.0] if f == 90 else [v[0] * f / 60, 0.0, v[2] * f / 60],
                                 'aim': [0.0, 0.0, 0.0], 'vel': list(v)} for f, v in vs]
    fail = []
    check.shots_aim(rows(0, [(1, fly), (10, fly), (30, copy30), (60, own60), (90, rest)], 1000.0, 0.0),
                    rows(1, [(1, fly), (10, fly), (30, copy30), (60, copy60), (90, rest)], 1000.08, end), {}, {'p1': 'Enemy_Bokoblin_Dark'}, fail)
    return len(fail)


CASES += [
    ("a rock judged after both games' struck the ground, the two at one place at the end", bounce((-0.9, 0.2, -1.4), 0.4), 0),
    ('the same, five metres apart at the end', bounce((-0.9, 0.2, -1.4), 5.0), 1),
    ("the same, its copy's flying on", bounce((-9.35, -13.0, -4.54), 0.4), 1),
    ("the same, its owner's still flying and the copy's struck", bounce((-0.9, 0.2, -1.4), 0.4, own60=(-9.35, -13.0, -4.54)), 1),
]


def ended(missing, last):
    """an Octorok of game A that shoots twice, the second at `missing` not replayed in game B, whose last line is at `last`"""
    import contextlib
    import io
    import tempfile
    shot = lambda who, t: ('[host] coop: en: shot: arrow: %sEnemy_Octarock_Forest c2e93ce6ce141fac %sshoots c28fdcad/0\n' % (('the copy ', '') if who else ('', '(run here) ')))
    stated = lambda t: '[host] coop: en: shot: Enemy_Octarock_Forest c2e93ce6ce141fac shoots its projectile c28fdcad/0 (shooter 0, number 18, pc %.3f, at 1 2): stated (125 bytes; answered 1)\n' % t
    with tempfile.TemporaryDirectory() as td:
        d = [os.path.join(td, g) for g in 'AB']
        for x in d:
            os.makedirs(x)
            open(os.path.join(x, 'check.jsonl'), 'w').write('{"k":"s","v":2,"t":12300.0,"me":1,"world":1,"links":[[0,0,0]],"a":[]}\n')
        open(os.path.join(d[0], 'totk.log'), 'w').write(shot(0, 0) + stated(12310.0) + shot(0, 0) + stated(missing))
        open(os.path.join(d[1], 'totk.log'), 'w').write(shot(1, 0) + '[host] coop: en: pos: %d c2e93ce6ce141fac c 1 2 3\n' % int(last * 1e9))
        fail = []
        with contextlib.redirect_stdout(io.StringIO()):
            check.shots_judged(d, fail)
        return len([f for f in fail if 'shots:' in f])


CASES += [
    ("a shot as the other game's record ended", ended(12341.117, 12341.033), 0),
    ('a shot half a second before, never replayed', ended(12340.5, 12341.033), 1),
    ('a shot in the middle of the run, never replayed', ended(12320.0, 12341.033), 1),
]


def overrun(over, slow):
    """an owner's play of 24 frames at half a unit, its last `slow` at a tenth of that, then another command; its copy over its end by `over`"""
    t, c, own = 1000.0, 0.0, []
    for k in range(24):
        own.append((t, 0, 0, 'aa', c))
        t, c = t + 1 / 60.0, c + (0.5 if k < 23 - slow else 0.05)
    last = own[-1][4]
    own += [(t + k / 60.0, 0, 0, 'bb', 0.5 * k) for k in range(5)]
    cop = [(x[0] + 0.08, 0, 0, 'aa', x[4]) for x in own[:24]] + [(own[23][0] + 0.1, 0, 0, 'aa', last + over)]
    return len(check.copy_overrun(cop, own, 0.08))


CASES += [
    ('a copy a frame over the end of a play its owner was slowed in', overrun(0.52, 13), 0),
    ('the same by four frames', overrun(2.0, 13), 1),
]


def touch(ty, cnd, armed=False):
    """a copy's blow of entry kind ty on a Link in game A, its clip begun before A's stand; its owner's Condition bits, and whether its owner had an attack armed"""
    import contextlib
    import io
    row = lambda t, arm: (t, (0, 0, 0), (0, 0, 0, 1), 'aa', 0.0, arm, None, None, None, None)
    ser = [{'p1': [row(1000 + k / 60.0, 0) for k in range(200)]}, {'p1': [row(1000 + k / 60.0, int(1000.2 <= 1000 + k / 60.0 <= (1003 if armed else 1000.4))) for k in range(200)]}]
    e = {'k': 'e', 'w': 'h', 't': 1002.5, 'a': 'L1', 'by': 'p1', 'aid': 7, 'cls': 0, 'ty': ty, 'shot': 0, 'b92': 1, 'nam': ''}
    fail = []
    with contextlib.redirect_stdout(io.StringIO()):
        check.compare_events([e], [], {'p1': {t: 1 for t in range(995, 1010)}}, ser, {'p1': 'Enemy_Keese_Electric'}, fail, [1, 2], None, [[], []],
                             stood=([(1000.5, 1001.5)], []), cnd_by=({}, {('p1', t): 0x80000000 | 1 << 24 | cnd for t in range(1000, 1005)}))
    return len([f for f in fail if 'on a Link' in f])


CASES += [
    ("a Keese's shock on a Link through its game's stand, its owner's shock on", touch(12, 4), 0),
    ("the same, its owner's shock off", touch(12, 0), 1),
    ("a blow of its own through a stand, its owner's attack over two seconds before", touch(0, 0), 1),
]


bad = [(n, got, want) for n, got, want in CASES if got != want]
for n, got, want in bad:
    print(f'FAIL {n}: {got}, not {want}')
print(f'{len(CASES) - len(bad)} of {len(CASES)} cases')
sys.exit(1 if bad else 0)
