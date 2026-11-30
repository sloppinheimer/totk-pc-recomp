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


def bounce(copy60, own60=(0.6, 0.4, 1.5), copy30=(-9.3, -4.1, -4.5)):
    """a thrown rock, its owner's struck the ground after frame 30; the copy's velocity at frames 30 and 60"""
    fly = (-9.35, 5.5, -4.54)
    rows = lambda c, vs, t: [{'k': 'e', 'w': 'j', 't': t + f / 60.0, 'a': 'p1', 'rec': 'r/0', 'no': 3, 'c': c, 'fr': f, 'p': [v[0] * f / 60, 0.0, v[2] * f / 60],
                              'aim': [0.0, 0.0, 0.0], 'vel': list(v)} for f, v in vs]
    fail = []
    check.shots_aim(rows(0, [(1, fly), (10, fly), (30, copy30), (60, own60)], 1000.0), rows(1, [(1, fly), (10, fly), (30, copy30), (60, copy60)], 1000.08), {}, {'p1': 'Enemy_Bokoblin_Dark'}, fail)
    return len(fail)


def drawn(step):
    """a copy 2.5 clip units behind its owner in a clip whose arm swings two metres in that time; step: the copy's arm off its own clock's place"""
    def snap(t, r, clk, off):
        return {'k': 's', 't': float(t), 'links': [[0, 0, 0]], 'a': [{'id': 'p1', 'n': 'Enemy_Bokoblin_Middle', 'st': 4, 'r': r, 'p': [0, 0, 0], 'vw': 3, 'anim': [['BeNoisy', clk]],
                'b0': [1, 1, 1], 'bn': [[0, 1, 0], [0.8 * clk + off, 1, 0], [0, 2, 0]]}]}
    S = [[snap(t, 'c', 20 - 0.5 * (t - 1000), step) for t in range(1000, 1012)], [snap(t, 'o', 22.5 - 0.5 * (t - 1000), 0) for t in range(1000, 1012)]]
    found = []
    check.parts_check(S[0], S[1], {}, lambda *x: found.append(x[2]))
    return 1 if len([x for x in found if x >= 1005]) > 1 else 0


CASES += [
    ('a rock judged after its owner\'s struck the ground: each world\'s own bounce', bounce((-0.9, 0.2, -1.4)), 0),
    ('the same, its copy off while its owner\'s still flew', bounce((-0.9, 0.2, -1.4), own60=(-9.35, -13.0, -4.54)), 1),
    ('a copy 2.5 units behind in a fast swing, its arm where its owner\'s is at that clock', drawn(0.0), 0),
    ('the same, its arm 2.5 m off that', drawn(-2.5), 1),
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


def taken(off_until, stood):
    """an Octorok's copy 0.41 m off at one bone after a change of owner at 1005, till off_until; stood: its game's stands. The FAILs"""
    E = 'p1'
    S = [[{'t': float(t), 'a': [{'id': E, 'n': 'Enemy_Octarock_Forest', 'r': 'oc'[(t >= 1005) ^ g]}]} for t in range(1000, 1010)] for g in (0, 1)]
    F = [[], []]
    for g in (0, 1):
        for f in range(600):
            t = 1000 + f / 60.0
            off = 0.41 if g == 0 and 1005 <= t < off_until else 0.0
            p = [0.0, 2.87 - off, 0.0, 0.0, 1.0, 0.0, 0.0, 0.5, 0.0, 3, 0.0, 33.0, 0.0, 1]
            F[g].append({'t': t, 'a': [[E, 0.0, 0.0, 0.0, 0, 0, 0, 1, 'cmd', f * 0.5, 0, 0, p]]})
    check.own_masked_of, was = (lambda d: {}), check.own_masked_of
    check.stood_of, was_s = (lambda d: stood if d == 'A' else []), check.stood_of
    check.log_lines, was_l = (lambda d: []), check.log_lines
    fail = []
    try:
        check.takeovers_judged(['A', 'B'], S[0], S[1], F[0], F[1], fail)
    finally:
        check.own_masked_of, check.stood_of, check.log_lines = was, was_s, was_l
    return sum('drawn pose p95' in x for x in fail)


CASES += [
    ('a copy off in the menu of its own game alone', taken(1006.8, [(1004.0, 1007.0)]), 0),
    ('the same, off after the menu too', taken(1010.0, [(1004.0, 1007.0)]), 1),
    ('the same, no stand about it', taken(1006.8, []), 1),
    ('the same, all of it in a stand: too little left to excuse it', taken(1006.8, [(1004.0, 1009.9)]), 1),
]
bad = [(n, got, want) for n, got, want in CASES if got != want]
for n, got, want in bad:
    print(f'FAIL {n}: {got}, not {want}')
print(f'{len(CASES) - len(bad)} of {len(CASES)} cases')
sys.exit(1 if bad else 0)
