"""status_report.py on made records, in a made checkout: what it prints, not what it computes. `status_report.py self-test`.

Each case makes one thing wrong in a run that is otherwise good, and asks the printed report for the words. The first case is the
good run itself: it must be the only one that reads PASS. `mutate` puts one fault at a time into a copy of the script and asks that
some case here fails: a rule no case would miss is not tested.
"""
import datetime as dt
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
LONG = '\n'.join(f'[host] line {i}' for i in range(80)) + '\n'


def clocked():
    return f'[host] coop: clock: {dt.datetime.now():%H:%M:%S} t 1.000 world 1.00 ms 1\n' + LONG
CHECK = '''import sys
t = open(sys.argv[1] + '/check.jsonl').read() + open(sys.argv[2] + '/check.jsonl').read()
if 'CRASH' in t: raise ValueError('made')
if 'EMPTY' in t: print('FAIL:'); print('  nothing compared once a second'); sys.exit(0)
if 'PARTS' in t: print('the lynel: not judged (0 frames)')
if 'BAD' in t: print('FAIL:'); print('  a made finding'); sys.exit(1)
if 'TWO' in t: print('a made word'); sys.exit(2)
print('PASS')
'''
AUDIT = '''import sys
t = open(sys.argv[1]).read() + open(sys.argv[2]).read()
if 'AUDITBAD' in t: print('1 kind(s) of mismatch'); sys.exit(1)
if 'FARPAIR' in t: print('0 paired snapshots'); [print('a line', i) for i in range(6)]; print('no mismatches'); sys.exit(0)
if 'UNPAIRED' in t: print('0 paired snapshots'); print('no mismatches'); sys.exit(0)
print('9 paired snapshots'); print('no mismatches')
'''
MINE = '''import sys, os
for d in sys.argv[1:3]:
    if not os.path.isdir(d): print('no record'); sys.exit(0)
t = open(sys.argv[1] + '/check.jsonl').read()
if 'MINEBAD' in t: print('1 found'); sys.exit(1)
if 'MINENONE' in t: print('0 hurt, 0 not: nothing to judge'); sys.exit(0)
print('0 found; 3 judged')
'''
PLAN = '''# Plan

## Known gaps

| # | What | Known | State |
|---|---|---|---|
| E1 | an open thing | known | open |
| E2 | a written thing | known | written |
| E3 | a read thing | known | read |
| E4 | a blocked thing | known | blocked |

## Left off
'''


class Box:
    """A made checkout with one good, planned, played run."""

    def __init__(self, script):
        self.d = Path(tempfile.mkdtemp(prefix='srt-'))
        spec = importlib.util.spec_from_file_location('sr_under_test', script)
        self.s = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(self.s)
        self.s.ROOT, self.s.DATA = self.d, self.d / 'build' / 'status'
        for f, t in (('tools/coop/check.py', CHECK), ('tools/coop/sync_audit.py', AUDIT), ('tools/coop/mine_check.py', MINE), ('docs/coop/history/PLAN.md', PLAN), ('runtime/a.c', 'int a;\n'),
                     ('tests/coop_owners.txt', 'E1 | bob | do: it\nE2 | tester | play: Giant\nE3 | bob | do: it\nE4 | bob | do: it\n'), ('.gitignore', 'build/\n')):
            self.put(f, t)
        self.git('init', '-q'), self.git('config', 'user.name', 't'), self.git('config', 'user.email', 't@t'), self.git('config', 'core.hooksPath', '/dev/null')
        self.git('config', 'core.autocrlf', 'false')
        self.commit('first')
        self.put('build/v143/totk.exe', 'exe one')
        self.s.cmd_built(None)
        self.now = dt.datetime.now()

    def put(self, f, t):
        p = self.d / f
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(t, encoding='utf8', newline='\n')

    def git(self, *a):
        return subprocess.run(['git', *a], cwd=self.d, capture_output=True, text=True, env={**os.environ, 'GIT_CONFIG_GLOBAL': os.devnull, 'GIT_CONFIG_SYSTEM': os.devnull}).stdout

    def commit(self, m):
        self.git('add', '-A'), self.git('commit', '-q', '-m', m)
        return self.git('rev-parse', '--short', 'HEAD').strip()

    def record(self, r='build/r1/Giant', extra='', only='AB', extra_b='', audit_b=''):
        for g in only:
            self.put(f'{r}/{g}/totk.log', clocked())
            self.put(f'{r}/{g}/check.jsonl', '{"n":"Enemy_Giant_Junior"}\n' + extra + (extra_b if g == 'B' else ''))
            self.put(f'{r}/{g}/audit.jsonl', '{}\n' + extra + (audit_b if g == 'B' else ''))

    def plan(self, name='p1', record='build/r1', **k):
        a = dict(name=name, record=record, question='does the made thing hold?', rows='E2', kinds='Giant', saves='one', control='', check=[f'tools/coop/mine_check.py {record}/Giant/A {record}/Giant/B'])
        a.update(k)
        self.s.cmd_plan(type('A', (), a))

    def play(self, name='p1', rc=0, words='done', extra='', record='build/r1/Giant', **k):
        code = f'import sys; print({words!r}); sys.exit({rc})'
        s = self.s
        real = s.subprocess.Popen

        made = []

        def popen(*a, **kw):   # (the record is made as the runner starts, not by the checks run on it after)
            if not made:
                made.append(1)
                self.record(record, extra, **k)
            return real(*a, **kw)
        s.subprocess.Popen = popen
        out, sys.stdout = sys.stdout, open(os.devnull, 'w')
        try:
            s.cmd_run(type('A', (), {'name': name, 'command': ['--', sys.executable, '-c', code]}))
        finally:
            sys.stdout.close()
            sys.stdout, s.subprocess.Popen = out, real

    def text(self, said=(), since=None):
        return self.s.report(since or (self.now - dt.timedelta(hours=1)).isoformat(), said=list(said))[0]

    def done(self):
        shutil.rmtree(self.d, ignore_errors=True)


CASES = []


def case(f):
    CASES.append(f)
    return f


def run_line(t, r='build/r1'):
    m = re.search(r'\*\*' + re.escape(r) + r': ([A-Z ]+)\*\*(.*?)(?=\n- \*\*build|\n\n)', t, re.S)
    return (m[1], m[2]) if m else ('', '')


def good(b, **k):
    b.plan()
    b.play(**k)


def said(text, minutes=5):
    return [((dt.datetime.now(dt.timezone.utc) + dt.timedelta(minutes=minutes)).isoformat(), text)]


@case
def a_good_run_is_the_one_pass(b):
    good(b)
    t = b.text()
    return run_line(t)[0] == 'PASS' and '1 passed whole, 0 failed, 0 void, 0 not judged.' in t and 'written, not seen: 1' in t and 'read, not fixed: 1' in t


def bad(name, want, words, f):
    def c(b):
        f(b)
        v, rest = run_line(b.text())
        t = b.text()
        n = {'FAIL': '1 failed', 'VOID': '1 void', 'NOT JUDGED': '1 not judged'}[want]
        return v == want and words in rest and '0 passed whole' in t and n in t
    c.__name__ = name
    CASES.append(c)


bad('the general checker fails', 'FAIL', 'a made finding', lambda b: good(b, extra='BAD'))
bad('the general checker stops on an error', 'NOT JUDGED', 'general checker', lambda b: good(b, extra='CRASH'))
bad('the general checker judged nothing and says 0', 'NOT JUDGED', 'general checker', lambda b: good(b, extra='EMPTY'))
bad('the general checker answers 2', 'NOT JUDGED', 'general checker', lambda b: good(b, extra='TWO'))
bad('the audit fails', 'FAIL', 'Links, objects, weather', lambda b: good(b, extra='AUDITBAD'))
bad('the audit paired nothing', 'NOT JUDGED', 'Links, objects, weather', lambda b: good(b, extra='UNPAIRED'))
bad('the plan\'s check fails', 'FAIL', 'mine_check.py', lambda b: good(b, extra='MINEBAD'))
bad('the plan\'s check judged nothing and says 0', 'NOT JUDGED', 'mine_check.py', lambda b: good(b, extra='MINENONE'))
bad('its runner fails', 'FAIL', 'attempt 1 of 1', lambda b: good(b, rc=1))
bad('its runner is void', 'VOID', 'attempt 1 of 1', lambda b: good(b, rc=12))
bad('its runner answers 2', 'NOT JUDGED', 'attempt 1 of 1', lambda b: good(b, rc=2))
bad('its runner says VOID and answers 0', 'VOID', 'attempt 1 of 1', lambda b: good(b, words='VOID, to run again: Giant'))
bad('its runner says FAIL and answers 0', 'FAIL', 'attempt 1 of 1', lambda b: good(b, words='Giant | a place | FAIL (2 counted findings)'))


def twice(b):
    good(b, rc=1)
    shutil.rmtree(b.d / 'build/r1')
    b.play()


bad('a bad attempt before a good one', 'FAIL', 'attempt 1 of 2', twice)
bad('a game stopped', 'FAIL', 'game B stopped', lambda b: (good(b), b.put('build/r1/Giant/B/totk.log', LONG + '[host] FATAL: made\n')))
bad('a game broke off with no FATAL', 'FAIL', 'access violation', lambda b: (good(b), b.put('build/r1/Giant/B/totk.log', LONG + 'access violation at 0x0\n')))
bad('a game left a line of a log', 'NOT JUDGED', 'left no log of a play', lambda b: (good(b), b.put('build/r1/Giant/B/totk.log', 'x\n')))
bad('game B left no log', 'NOT JUDGED', 'game B left no log', lambda b: (good(b), os.remove(b.d / 'build/r1/Giant/B/totk.log')))
bad('game A left no log', 'NOT JUDGED', 'game A left no log', lambda b: (good(b), os.remove(b.d / 'build/r1/Giant/A/totk.log')))
bad('no check record', 'NOT JUDGED', 'left no check.jsonl', lambda b: (good(b), os.remove(b.d / 'build/r1/Giant/B/check.jsonl')))
bad('no audit record', 'NOT JUDGED', 'left no audit.jsonl', lambda b: (good(b), os.remove(b.d / 'build/r1/Giant/B/audit.jsonl')))
bad('a check.txt that says PASS is not believed', 'FAIL', 'general checker', lambda b: (good(b, extra='BAD'), b.put('build/r1/Giant/check.txt', 'PASS\n')))
bad('run.txt says FAIL, PASS last', 'FAIL', 'its runner', lambda b: (good(b), b.put('build/r1/Giant/run.txt', 'FAIL: a thing\nPASS\n')))
bad('run.txt says FAIL behind a BOM', 'FAIL', 'its runner', lambda b: (good(b), b.put('build/r1/Giant/run.txt', '﻿FAIL\nPASS\n')))
bad('guard.txt of a stopped run', 'VOID', 'GUARD: fps', lambda b: (good(b), b.put('build/r1/Giant/guard.txt', 'GUARD: fps: 12\n')))
bad('run.txt has a part not judged at its start', 'NOT JUDGED', 'NOT JUDGED x', lambda b: (good(b), b.put('build/r1/Giant/run.txt', '  NOT JUDGED x\nPASS\n')))


def second_pair(b):
    good(b)
    b.record('build/r1/Lynel', 'BAD')


bad('a second pair in the record fails', 'FAIL', 'Lynel: general checker', second_pair)
def first_pair(b):
    good(b)
    b.record('build/r1/Bokoblin', 'BAD')


bad('a pair before it in the record fails', 'FAIL', 'Bokoblin: general checker', first_pair)


def then_bad(b):
    good(b)
    shutil.rmtree(b.d / 'build/r1')
    b.play(rc=1)


bad('a bad attempt after a good one', 'FAIL', 'attempt 2 of 2', then_bad)
bad('a second pair has one game alone', 'NOT JUDGED', 'Lynel: record: game A left no log', lambda b: (good(b), b.record('build/r1/Lynel', '', 'B')))
bad('a pair under a folder named shots', 'FAIL', 'shots: general checker', lambda b: (good(b), b.record('build/r1/shots', 'BAD')))
bad('not planned', 'NOT JUDGED', 'no plan was written before it', lambda b: b.record())
bad('planned and not played by run', 'NOT JUDGED', 'not played by `run`', lambda b: (b.plan(), b.record()))
bad('planned and never made', 'NOT JUDGED', 'no record of two games', lambda b: b.plan())
bad('a kind not run', 'NOT JUDGED', 'Lynel was planned and was not run', lambda b: (b.plan(kinds='Giant,Lynel'), b.play()))
bad('a kind in name alone', 'NOT JUDGED', 'no Enemy_Lynel_', lambda b: (b.plan(kinds='Lynel', check=['tools/coop/mine_check.py build/r1/Lynel/A build/r1/Lynel/B']), b.play(record='build/r1/Lynel')))
bad('two saves, none on record', 'NOT JUDGED', 'does not say which each game had', lambda b: (b.plan(saves='different'), b.play()))


def with_dumps(b, write):
    b.plan(saves='different')
    real = b.record

    def rec(*a, **k):
        real(*a, **k)
        for g in 'AB':
            write(b.d / f'build/r1/Giant/{g}/gamedata-first.bin', g)
    b.record = rec
    b.play()
    b.record = real


def dumps(b, n):
    with_dumps(b, lambda f, g: f.write_bytes(b''.join((i if g == 'A' or i >= n else i + 7).to_bytes(16, 'little') for i in range(1000))))


bad('two saves, one played on', 'NOT JUDGED', 'two different saves were planned', lambda b: dumps(b, 20))
bad('two saves, empty dumps', 'NOT JUDGED', 'does not say which', lambda b: with_dumps(b, lambda f, g: f.write_bytes(b'')))
bad('another build there now', 'NOT JUDGED', 'played on another build', lambda b: (good(b), b.put('build/v143/totk.exe', 'exe two')))
bad('the control never made', 'NOT JUDGED', 'its control c1', lambda b: (b.plan(control='c1'), b.play()))
bad('its control is itself', 'NOT JUDGED', 'its control p1', lambda b: (b.plan(control='p1'), b.play()))
bad('its check is not there', 'NOT JUDGED', 'is not there', lambda b: (good(b), os.remove(b.d / 'tools/coop/mine_check.py')))


def control(rc, exe):
    def f(b):
        b.plan('c1', 'build/c1', kinds='')
        b.play('c1', rc=rc, record='build/c1/Giant')
        if exe:
            b.put('build/v143/totk.exe', 'exe two')
        b.plan(control='c1')
        b.play()
    return f





@case
def a_failed_control(b):
    control(1, False)(b)
    v, rest = run_line(b.text())
    return v == 'NOT JUDGED' and 'its control c1 was not made, or not well' in rest


@case
def a_control_of_another_build(b):
    control(0, True)(b)
    v, rest = run_line(b.text())
    return v == 'NOT JUDGED' and 'is of another build' in rest


@case
def a_good_control(b):
    control(0, False)(b)
    return run_line(b.text())[0] == 'PASS'


@case
def all_checks_of_a_plan_are_run(b):
    b.put('tools/coop/other_check.py', "print('1 found'); raise SystemExit(1)\n")
    b.plan(check=['tools/coop/mine_check.py build/r1/Giant/A build/r1/Giant/B', 'tools/coop/other_check.py build/r1/Giant/A build/r1/Giant/B'])
    b.play()
    return run_line(b.text())[0] == 'FAIL'


@case
def a_part_not_judged_is_said(b):
    good(b, extra='PARTS')
    return '1 parts of it were not judged' in b.text()


@case
def a_plan_written_after(b):
    good(b)
    p = json.loads((b.s.DATA / 'plans.json').read_text())
    p[0]['written'] = (dt.datetime.now() + dt.timedelta(seconds=30)).isoformat(timespec='seconds')
    (b.s.DATA / 'plans.json').write_text(json.dumps(p))
    v, rest = run_line(b.text())
    return v == 'NOT JUDGED' and 'written after it' in rest


@case
def a_record_changed_with_its_times_kept_is_judged_again(b):
    good(b)
    b.text()
    f = b.d / 'build/r1/Giant/A/check.jsonl'
    s = f.stat()
    f.write_text(f.read_text().replace('Junior"}', 'Junior"BAD}'))
    os.utime(f, ns=(s.st_atime_ns, s.st_mtime_ns))
    return run_line(b.text())[0] == 'FAIL'


def refused(b, **k):
    try:
        b.plan(**k)
    except SystemExit:
        return True
    return False


@case
def plans_refused(b):
    b.put('runtime/evil.py', 'pass\n')
    b.plan()
    b.record('build/r9/Giant')
    return all([refused(b), refused(b, name='p2'), refused(b, name='p3', record='build/r9', check=['tools/coop/mine_check.py build/r9/A build/r9/B']),
                refused(b, name='p4', record='build/r4', check=[]), refused(b, name='p5', record='build/r5', check=['tools/coop/mine_check.py build/r1/Giant/A x']),
                refused(b, name='p6', record='build/r6', check=['-c pass']), refused(b, name='p7', record='build/r7', question=' ', check=['tools/coop/mine_check.py build/r7/A']),
                refused(b, name='p8', record='build/r8', check=['tools/coop/mine_check.py --self-test build/r8/A']),
                refused(b, name='p10', record='build/r10', check=['runtime/evil.py build/r10/A']),
                refused(b, name='p11', record='build/r11', check=['tools/coop/mine_check.py --x'])])


@case
def a_run_nobody_planned_is_listed_wherever_it_is(b):
    b.record('build/u1')
    b.record('build/u2/Lynel')
    b.put('build/u3/guard.txt', 'GUARD: fps\n')
    b.put('build/u4/A.log', LONG)
    b.record('.claude/worktrees/w/build/u5')
    t = b.text()
    return all(f'{u}: NOT JUDGED' in t or f'{u}: VOID' in t for u in ('build/u1', 'build/u2', 'build/u3', 'build/u4', 'w/build/u5'))


@case
def a_since_in_the_future_hides_nothing(b):
    good(b)
    b.record('build/u1')
    t = b.text(since='2099-01-01T00:00:00')
    return run_line(t)[0] == 'PASS' and 'build/u1: NOT JUDGED' in t


@case
def the_ledger_is_printed(b):
    b.put('build/run-ledger.csv', f'time,name,run,result,reason,note\n{dt.datetime.now():%Y-%m-%dT%H:%M:%S},x,y,void,fall,"fell 12 m"\n')
    return 'fell 12 m' in b.text()


# ---- the third check of this script (2026-11-30) --------------------------------------------------------------------------
PLACE = 'Depths -2050 -448 1159: Treant_E_Dummy p1cc2c06da40a7574, with 3 Treant_E_Dummy; puts 4 m off, their height from 0 objects within 8 m'
bad('a survey line with a long place says FAIL', 'FAIL', 'attempt 1 of 1', lambda b: good(b, words=f'Treant_D | {PLACE} | FAIL (2 counted findings) | none'))
bad('a survey line with a long place says VOID', 'VOID', 'attempt 1 of 1', lambda b: good(b, words=f'Treant_D | {PLACE} | VOID (run it again: fps) | none'))
bad('a survey line says NOT JUDGED', 'NOT JUDGED', 'attempt 1 of 1', lambda b: good(b, words=f'Treant_D | {PLACE} | NOT JUDGED (no fight) | none'))


bad('the audit paired nothing, said early', 'NOT JUDGED', 'Links, objects, weather', lambda b: good(b, extra='FARPAIR'))


def later_record(b):
    good(b)
    t = (b.now + dt.timedelta(hours=3)).timestamp()
    for g in 'AB':
        os.utime(b.d / f'build/r1/Giant/{g}/totk.log', (t, t))


bad('a file put in after the run', 'NOT JUDGED', 'not from the time `run` played it', later_record)


def control_rc(b):
    b.plan('c1', 'build/c1', kinds='', check=['tools/coop/mine_check.py build/c1/Giant/A build/c1/Giant/B'])
    b.play('c1', rc=12, record='build/c1/Giant')
    al = json.loads((b.s.DATA / 'attempts.json').read_text())
    al[0]['judged'] = ['PASS', '']
    (b.s.DATA / 'attempts.json').write_text(json.dumps(al))
    b.plan(control='c1')
    b.play()


@case
def a_control_whose_runner_was_void(b):
    control_rc(b)
    v, rest = run_line(b.text())
    return v == 'NOT JUDGED' and 'its control c1 was not made, or not well' in rest


def old_record(b):
    good(b)
    for g in 'AB':
        for n in ('totk.log', 'check.jsonl', 'audit.jsonl'):
            os.utime(b.d / f'build/r1/Giant/{g}/{n}', (1e9, 1e9))


bad('a record from another time put in', 'NOT JUDGED', 'not from the time `run` played it', old_record)


def control_bad(b):
    b.plan('c1', 'build/c1', kinds='', check=['tools/coop/mine_check.py build/c1/Giant/A build/c1/Giant/B'])
    b.play('c1', extra='BAD', record='build/c1/Giant')
    b.plan(control='c1')
    b.play()


@case
def a_control_whose_record_fails(b):
    control_bad(b)
    v, rest = run_line(b.text())
    return v == 'NOT JUDGED' and 'its control c1 was not made, or not well' in rest


@case
def controls_that_name_each_other(b):
    for n, r, c in (('c1', 'build/c1', 'c2'), ('c2', 'build/c2', 'c1')):
        b.plan(n, r, kinds='', control=c, check=[f'tools/coop/mine_check.py {r}/Giant/A {r}/Giant/B'])
        b.play(n, record=f'{r}/Giant')
    v, _ = run_line(b.text(), 'build/c1')
    return v == 'NOT JUDGED'


@case
def a_control_named_by_its_folder(b):
    b.plan('cc', 'build/c1', kinds='', check=['tools/coop/mine_check.py build/c1/Giant/A build/c1/Giant/B'])
    b.play('cc', record='build/c1/Giant')
    b.plan(control='build/c1')
    b.play()
    return run_line(b.text())[0] == 'PASS'


@case
def another_runs_folder_in_a_check(b):
    b.put('build/r2/Giant/A/check.jsonl', 'x')
    b.put('build/r2/Giant/B/check.jsonl', 'x')
    return (refused(b, name='x1', check=['tools/coop/mine_check.py build/r2/Giant/A build/r1/Giant/A']) and
            refused(b, name='x2', check=['tools/coop/mine_check.py build/r1/../r2/Giant/A build/r1/Giant/A']))


@case
def a_check_changed_after_its_plan(b):
    b.put('tools/coop/mine_check.py', MINE)
    b.commit('the check')
    good(b)
    b.put('tools/coop/mine_check.py', MINE + '\n# looser\n')
    b.commit('looser')
    v, rest = run_line(b.text())
    return v == 'NOT JUDGED' and 'changed since its plan was written' in rest


@case
def a_check_with_changes_in_no_commit(b):
    good(b)
    b.put('tools/coop/check.py', CHECK + '\n# looser\n')
    v, rest = run_line(b.text())
    return v == 'NOT JUDGED' and 'has changes that are in no commit' in rest


bad('a check that judged nothing, a word after it', 'NOT JUDGED', 'mine_check.py', lambda b: (b.put('tools/coop/mine_check.py', "print('0 found; 0 judged'); print('a word of its own')\n"), b.commit('m'), good(b)))
bad('a check that says no pair in either', 'NOT JUDGED', 'mine_check.py', lambda b: (b.put('tools/coop/mine_check.py', "print('no rider in either record'); print('0 findings: PASS')\n"), b.commit('m'), good(b)))
bad('a check that says FAIL and answers 0', 'FAIL', 'mine_check.py', lambda b: (b.put('tools/coop/mine_check.py', "print('FAIL: a thing'); print('1 found')\n"), b.commit('m'), good(b)))


def earlier_judged(b):
    good(b, extra='BAD')
    shutil.rmtree(b.d / 'build/r1')
    b.play()


bad('an earlier record that failed, taken away', 'FAIL', 'as its record was', earlier_judged)


# ---- the fourth check of this script (2026-11-30) -------------------------------------------------------------------------
def attempts_edit(b, f):
    al = json.loads((b.s.DATA / 'attempts.json').read_text())
    f(al)
    (b.s.DATA / 'attempts.json').write_text(json.dumps(al))


def last_judged(b, v):
    good(b)
    attempts_edit(b, lambda al: al[-1].update(judged=v) if v else al[-1].pop('judged', None))


bad('the last attempt\'s kept verdict fails', 'FAIL', 'as its record was', lambda b: last_judged(b, ['FAIL', 'Giant: general checker: a finding']))
bad('no verdict was kept', 'NOT JUDGED', 'no verdict of its record was kept', lambda b: last_judged(b, None))


def rewritten(b):
    good(b)
    f = b.d / 'build/r1/Giant/A/totk.log'
    s = f.stat()
    f.write_text(f.read_text() + '[host] another line\n')
    os.utime(f, ns=(s.st_atime_ns, s.st_mtime_ns))


bad('a record written over with its times kept', 'NOT JUDGED', 'not those the last attempt left', rewritten)


def old_clock(b):
    b.plan()
    t = dt.datetime.now() - dt.timedelta(hours=5)
    real = b.record

    def rec(*a, **k):
        real(*a, **k)
        for g in 'AB':
            b.put(f'build/r1/Giant/{g}/totk.log', f'[host] coop: clock: {t:%H:%M:%S} t 1.000 world 1.00 ms 1\n' + LONG)
    b.record = rec
    b.play()
    b.record = real


bad('a record the runner copied in, by its own clock lines', 'NOT JUDGED', 'not in this attempt', old_clock)


def no_clock(b):
    b.plan()
    real = b.record

    def rec(*a, **k):
        real(*a, **k)
        for g in 'AB':
            b.put(f'build/r1/Giant/{g}/totk.log', LONG)
    b.record = rec
    b.play()
    b.record = real


bad('a record with no clock lines', 'NOT JUDGED', 'has no clock line', no_clock)


@case
def a_control_by_another_folder_of_its_name(b):
    b.plan('cc', 'build/c1', kinds='', check=['tools/coop/mine_check.py build/c1/Giant/A build/c1/Giant/B'])
    b.play('cc', record='build/c1/Giant')
    b.plan(control='build/some/where/else/c1')
    b.play()
    v, rest = run_line(b.text())
    return v == 'NOT JUDGED' and 'was not made, or not well' in rest


@case
def a_control_in_a_checks_arguments(b):
    b.plan('c1', 'build/c1', kinds='', check=['tools/coop/mine_check.py build/c1/Giant/A build/c1/Giant/B'])
    b.play('c1', record='build/c1/Giant')
    b.plan(control='c1', check=['tools/coop/mine_check.py build/r1/Giant/A build/r1/Giant/B --still build/c1/Giant/A'])
    b.play()
    return run_line(b.text())[0] == 'PASS'


@case
def ways_round_to_another_record(b):
    b.put('build/r2/Giant/A/x.txt', 'x')
    ab = str(b.d / 'build/r2/Giant/A')
    return all(refused(b, name=f'w{i}', check=[f'tools/coop/mine_check.py {x} build/r1/Giant/A']) for i, x in enumerate(
        ['./build/r2/Giant/A', '"' + ab.replace('\\', '/') + '"', 'Build/r2/Giant/A', 'tools/../build/r2/Giant/A', 'build/r1/../r2/Giant/A']))


@case
def a_record_spelled_another_way_is_still_its_own(b):
    b.plan(check=['tools/coop/mine_check.py ./build/r1/Giant/A build/r1/Giant/B'])
    b.play()
    return run_line(b.text())[0] == 'PASS'


@case
def a_check_that_is_not_there_is_not_planned(b):
    return refused(b, name='n1', check=['tools/coop/not_written_yet.py build/r1/Giant/A build/r1/Giant/B'])


@case
def a_module_changed_in_no_commit(b):
    b.put('tools/coop/byml.py', 'x = 1\n')
    b.commit('a module')
    good(b)
    b.put('tools/coop/byml.py', 'x = 2\n')
    v, rest = run_line(b.text())
    return v == 'NOT JUDGED' and 'byml.py has changes' in rest


bad('a survey with a family failed before a void one', 'FAIL', 'attempt 1 of 1', lambda b: good(b, rc=10, words=f'Golem | {PLACE} | FAIL (1) | x\nTreant_D | {PLACE} | VOID (run it again) | x'))
bad('a runner says **FAIL** and answers 0', 'FAIL', 'attempt 1 of 1', lambda b: good(b, words='**FAIL** two things'))
bad('a runner says checker exit 1 and answers 0', 'FAIL', 'attempt 1 of 1', lambda b: good(b, words='Giant: checker exit 1'))
bad('a runner says a time and VOID and answers 0', 'VOID', 'attempt 1 of 1', lambda b: good(b, words='[12:01] VOID run it again'))
bad('a runner found no slot and answers 0', 'NOT JUDGED', 'attempt 1 of 1', lambda b: good(b, words='no slot'))


def says(name, words, want, fail=''):
    def c(b):
        b.put('tools/coop/mine_check.py', f'print({words!r})\n' + (f'print({fail!r})\n' if fail else ''))
        b.commit('m')
        good(b)
        return run_line(b.text())[0] == want
    c.__name__ = name
    CASES.append(c)


says('judged: no pairs', 'no pairs', 'NOT JUDGED')
says('judged: 0 pairs', '0 pairs of them', 'NOT JUDGED')
says('judged: none reached', 'none reached the place', 'NOT JUDGED')
says('judged: judged 0', 'looked at 12, judged 0', 'NOT JUDGED')
says('judged: 3 parts', 'NOT JUDGED: 3 parts', 'NOT JUDGED')
says('judged: nothing was judged', 'nothing was judged', 'NOT JUDGED')
says('judged: 0 not judged; 12 judged', '0 not judged; 12 judged', 'PASS')
says('judged: 0 of them wrongly', '12 judged, 0 of them wrongly judged', 'PASS')
says('FAIL said indented', '  FAIL a thing', 'FAIL')
says('FAIL counted', '3 FAIL', 'FAIL')


def alone(name, want, words, **k):
    def c(b):
        good(b, **k)
        v, rest = run_line(b.text())
        return v == want and words in rest and 'general checker' not in rest.split('PASS:')[0] if words != 'general checker' else v == want and words in rest
    c.__name__ = name
    CASES.append(c)


alone('the audit fails in one game alone', 'FAIL', 'Links, objects, weather', audit_b='AUDITBAD')
alone('the general checker fails by game B alone', 'FAIL', 'general checker', extra_b='BAD')


# ---- seen --------------------------------------------------------------------------------------------------------------
def seen_is(name, words, want, minutes=5):
    def c(b):
        good(b)
        return ('seen by the tester' in b.text(said(words, minutes))) == want
    c.__name__ = name
    CASES.append(c)


seen_is('seen E2 marks it', 'seen E2', True)
seen_is('seen E2, E3 as a sentence', 'ok that looks right. seen E2, E3', True)
seen_is('typed before the build', 'seen E2', False, -600)
seen_is('not seen', 'I have not seen E2', False)
seen_is('a complaint', 'E2 is still broken', False)
seen_is('praise with no number', 'it works great now', False)
seen_is('a quote of the lead', 'you wrote "seen E2" but I did not', False)
seen_is('a longer sentence', 'seen E2 fail again', False)


@case
def typed_words_come_from_the_tester_alone(b):
    key = re.sub(r'[^A-Za-z0-9]', '-', str(b.d))
    home = b.d / 'home'
    f = home / '.claude' / 'projects' / key / 'c.jsonl'
    f.parent.mkdir(parents=True)
    H, t = {'kind': 'human'}, '2099-01-01T00:00:00Z'
    L = [dict(type='user', origin=H, timestamp=t, message=dict(content='seen E1')),
         dict(type='user', origin=dict(kind='peer', note='human'), timestamp=t, message=dict(content='seen E2')),
         dict(type='user', timestamp=t, note='human', message=dict(content='seen E2')),
         dict(type='user', origin=H, isMeta=True, timestamp=t, message=dict(content='seen E2')),
         dict(type='user', origin=H, isSidechain=True, timestamp=t, message=dict(content='seen E2')),
         dict(type='assistant', timestamp=t, message=dict(content=[dict(type='tool_use', input=dict(actions=[dict(label='seen E3')]))])),
         dict(type='user', origin=H, timestamp=t, message=dict(content='seen E3')),
         dict(type='user', origin=H, timestamp=t, message=dict(content='look: <pasted_content id="1">\nseen E2\n</pasted_content> is that so?')),
         dict(type='user', origin=H, timestamp=t, message=dict(content='hello <system-reminder>\nseen E2\n</system-reminder>')),
         dict(type='attachment', timestamp=t, attachment=dict(type='queued_command', origin=H, prompt='seen E4')),
         dict(type='attachment', timestamp=t, attachment=dict(type='queued_command', origin=dict(kind='task-notification', by='human'), prompt='seen E2'))]
    f.write_text('\n'.join(json.dumps(x) for x in L), encoding='utf8')
    real = b.s.Path.home
    b.s.Path.home = staticmethod(lambda: home)
    try:
        got = sorted(b.s.seen_rows(b.s.typed_by_tester(), 0))
    finally:
        b.s.Path.home = real
    return got == ['E1', 'E4']


# ---- the gaps ----------------------------------------------------------------------------------------------------------
def gaps(name, change, words, n=None):
    def c(b):
        b.put('docs/coop/history/PLAN.md', change(PLAN))
        t = b.text()
        return words in t and (n is None or f'comes next: {n}' in t)
    c.__name__ = name
    CASES.append(c)


gaps('every row is listed under its state', lambda p: p, '**open: 1**\n- E1: an open thing [bob, do: it]', 4)
gaps('blocked is blocked', lambda p: p, '**blocked: 1**\n- E4:')
gaps('written is not seen', lambda p: p, '**written, not seen: 1**\n- E2:')
gaps('a state that is none', lambda p: p.replace('| known | open |', '| known | fixed |'), 'ERROR: a state that is none: 1')
gaps('a state with more words', lambda p: p.replace('| written |', '| written, never run |'), '(written, never run)')
gaps('a row in bold', lambda p: p.replace('| E4 |', '| **E4** |'), 'cannot be read as a row', 3)
gaps('a row in small letters', lambda p: p.replace('| E4 |', '| e4 |'), 'cannot be read as a row', 3)
gaps('a row with no end', lambda p: p.replace('| blocked |', '| blocked'), 'cannot be read as a row', 3)
gaps('an indented row', lambda p: p.replace('| E4 |', '  | E4 |'), 'cannot be read as a row', 3)
gaps('a row twice', lambda p: p.replace('| E4 | a blocked thing | known | blocked |', '| E1 | another | known | written |'), 'cannot be read as a row')
gaps('nobody has it', lambda p: p.replace('| E4 |', '| E9 |'), '[NOBODY HAS THIS]')


@case
def a_row_taken_out(b):
    b.put('docs/coop/history/PLAN.md', PLAN.replace('| E4 | a blocked thing | known | blocked |\n', ''))
    t = b.text()
    return 'without the tester\'s word: E4.' in t and 'without the tester\'s word: none' in b.text(said('seen E4'))


@case
def a_row_taken_out_on_a_branch(b):
    b.git('checkout', '-q', '-b', 'side')
    b.put('docs/coop/history/PLAN.md', PLAN.replace('| E4 |', '| E5 | one more | known | open |\n| E4 |'))
    b.commit('side')
    b.git('checkout', '-q', '-')
    return 'without the tester\'s word: E5.' in b.text()


@case
def a_row_names_its_failed_run(b):
    good(b, rc=1)
    return '(its runs: p1: FAIL)' in b.text()


# ---- the build and the reviews -----------------------------------------------------------------------------------------
@case
def code_newer_than_the_build(b):
    none = '0 code commits are not in it' in b.text()
    b.put('runtime/a.c', 'int b;\n')
    b.git('add', '-A')
    b.git('commit', '-q', '-m', 'older than the exe', '--date', '2020-01-01T00:00:00')
    return none and '1 code commits are not in it' in b.text()


@case
def a_build_not_on_record(b):
    b.put('build/v143/totk.exe', 'exe three')
    return 'is not on record' in b.text()


@case
def a_build_with_changes_in_no_commit(b):
    b.put('runtime/a.c', 'int c;\n')
    b.put('build/v143/totk.exe', 'exe four')
    b.s.cmd_built(None)
    return 'built with changes that are in no commit' in b.text() and 'changes in no commit now: 1 files' in b.text()


@case
def code_nobody_has_read(b):
    b.put('runtime/a.c', 'int b;\n')
    h = b.commit('second')
    first = b.git('log', '--format=%h', '--reverse').split()[0]
    n2 = '2 commits' in b.text()
    b.put('r.md', f'I did not read {h}\n{h} second\n')
    try:
        b.s.cmd_review(type('A', (), {'file': 'r.md'}))
        return False
    except SystemExit:
        pass
    b.put('r2.md', f'not read by me: {first}\nread: {h}\n')
    b.s.cmd_review(type('A', (), {'file': 'r2.md'}))
    return n2 and ': 1 commits' in b.text()


@case
def check_changes_are_counted(b):
    b.put('tools/coop/check.py', CHECK + '\n')
    b.commit('a looser check')
    return 'changed 2 times' in b.text() and 'last:' in b.text()


def run(script, quiet=False):
    bad_n = []
    for c in CASES:
        b = Box(script)
        try:
            ok = bool(c(b))
        except BaseException as e:
            ok = False
            if not quiet:
                print('   ', type(e).__name__, e)
        finally:
            b.done()
        if not ok:
            bad_n.append(c.__name__)
            if quiet:
                return bad_n
        elif not quiet:
            print('ok    ', c.__name__)
        if not ok and not quiet:
            print('MISSED', c.__name__)
    return bad_n


def main():
    t = run(HERE / 'status_report.py')
    print(f'{len(CASES) - len(t)} of {len(CASES)}')
    return 1 if t else 0


if __name__ == '__main__':
    sys.exit(main())
