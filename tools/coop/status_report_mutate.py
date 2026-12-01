"""One fault at a time in a copy of status_report.py: status_report_test.py must fail on each. Prints the ones it does not notice."""
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = (HERE / 'status_report.py').read_text(encoding='utf8')
M = [  # (what is broken, the text, what stands in its place)
    ('FAIL is not the worst', "'VOID': 2, 'FAIL': 3}", "'VOID': 2, 'FAIL': -1}"),
    ('VOID is nothing', "'VOID': 2, 'FAIL': 3}", "'VOID': -1, 'FAIL': 3}"),
    ('NOT JUDGED is nothing', "'NOT JUDGED': 1, 'VOID'", "'NOT JUDGED': -1, 'VOID'"),
    ('an error in a check passes over', "if any(x.startswith('Traceback", "if False and any(x.startswith('Traceback"),
    ('nothing judged is a pass', 'if not out or any(NOTHING.search(x) for x in out[-4:]):', 'if False:'),
    ('exit 1 is not judged', "return 'FAIL' if rc == 1 else 'NOT JUDGED'", "return 'NOT JUDGED'"),
    ('exit 2 is a pass', "return 'FAIL' if rc == 1 else 'NOT JUDGED'", "return 'FAIL' if rc == 1 else 'PASS'"),
    ('the cache knows the record by name', "{sha(p)}' for p in logs)", "' for p in logs)"),
    ('a short log is a log', 'if len(t.splitlines()) < 50:', 'if False:'),
    ('FATAL is not looked for', '(?:FATAL|access', '(?:NEVERMORE|access'),
    ('a break off is not looked for', 'access violation|EXCEPTION_|stack overflow', 'NEVERMORE'),
    ('a missing check record', "for n in ('check.jsonl', 'audit.jsonl'):\n            if not", "for n in ('audit.jsonl',):\n            if not"),
    ('a missing audit record', "for n in ('check.jsonl', 'audit.jsonl'):\n            if not", "for n in ('check.jsonl',):\n            if not"),
    ('run.txt is not read', "for n in ('run.txt', 'guard.txt'):", "for n in ('guard.txt',):"),
    ('guard.txt is not read', "for n in ('run.txt', 'guard.txt'):", "for n in ('run.txt',):"),
    ('a BOM hides a verdict', ".replace('\ufeff', '')", ''),
    ('run.txt FAIL is not a verdict', '(GUARD|VOID|FAIL|NOT JUDGED)', '(GUARD|VOID|NOT JUDGED)'),
    ('run.txt NOT JUDGED is not a verdict', '(GUARD|VOID|FAIL|NOT JUDGED)', '(GUARD|VOID|FAIL)'),
    ('the general checker is not run', "v.append(('general checker', verdict(rc, ls), reasons(ls)))", 'pass'),
    ('the audit is not run', "v.append(('Links, objects, weather',", "('x', lambda *a: 0)[1](('Links, objects, weather',"),
    ('an audit of nothing', "'NOT JUDGED' if got == 'PASS' and any(", "'NOT JUDGED' if False and any("),
    ('parts not judged are not kept', "if 'not judged' in x.lower() and x is not ls[-1]", 'if False'),
    ('parts not judged are not printed', '    if parts:\n        notes', '    if False:\n        notes'),
    ('empty dumps are dumps', 'or not a.stat().st_size or not b.stat().st_size', ''),
    ('a pair with one game is none', "for p in Path(d).glob(f'**/[AB]/{n}')", "for p in Path(d).glob(f'**/A/{n}')"),
    ('only the first pair is judged', "    for p in prs:\n        n = '' if", "    for p in prs[:1]:\n        n = '' if"),
    ('only the last pair is judged', "    for p in prs:\n        n = '' if", "    for p in prs[-1:]:\n        n = '' if"),
    ('any command is a check', "if not a or not re.match(r'(tools", "if not a or False and not re.match(r'(tools"),
    ('a self-test is a check', "or any('self' in x.lower() for x in a)", ''),
    ('no plan counts', "v.append(('plan', 'NOT JUDGED', 'no plan was", "notes.append(('plan', 'NOT JUDGED', 'no plan was"),
    ('not played by run counts', '        if not tries:\n            v.append', '        if not tries:\n            notes.append'),
    ('only the last attempt', 'for k, a in enumerate(tries):', 'for k, a in list(enumerate(tries))[-1:]:'),
    ('only the first attempt', 'for k, a in enumerate(tries):', 'for k, a in list(enumerate(tries))[:1]:'),
    ('a runner that fails passes', "{0: 'PASS', 1: 'FAIL'}.get(a['rc']", "{0: 'PASS', 1: 'PASS'}.get(a['rc']"),
    ('a void runner passes', "'VOID' if 10 <=", "'PASS' if 10 <="),
    ('a runner of exit 2 passes', "<= 19 else 'NOT JUDGED')", "<= 19 else 'PASS')"),
    ('another build counts', "if tries and tries[-1]['exe0'] != exe:", 'if False:'),
    ('a plan written after counts', "if stamp(plan['written']) > min(", "if False and stamp(plan['written']) > min("),
    ('a kind not run is not asked', 'if not any(p.name == k for p in prs):', 'if False:'),
    ('a kind is its folder alone', 'elif k in KIND_NAMES and not any', 'elif False and not any'),
    ('two saves are not asked', "if plan.get('saves') == 'different':", 'if False:'),
    ('no dumps are two saves', 'if s is None:', 'if False:'),
    ('one save played on is two', 'elif s[0] * 20 < s[1]:', 'elif s[0] * 2000 < s[1]:'),
    ('a failed control counts', "elif w != 'PASS':   # (its", 'elif False:   # (its'),
    ('a control of another build', "if ts and tries and ts[-1]['exe0'] != tries[-1]['exe0']:", 'if False:'),
    ('a plan is its own control', "or c['name'] in busy | {plan['name']} or", 'or'),
    ('only the first check', "for c in plan.get('checks') or []:\n            a = check_ok", "for c in (plan.get('checks') or [])[:1]:\n            a = check_ok"),
    ('a check that is not there', 'if gone or not (ROOT / a[0]).exists():', 'if gone:'),
    ('clicks are typed', 'return [(t, p) for t, p in out if p.strip().lower() not in labels]', 'return out'),
    ('every origin is the tester', "or who.get('kind') != 'human' or", 'or'),
    ('no origin is the tester', 'if not isinstance(who, dict) or', 'if isinstance(who, dict) and'),
    ('meta is typed', "or d.get('isMeta')", ''),
    ('side chains are typed', "or d.get('isSidechain')", ''),
    ('what is pasted is typed', '|pasted_content)', ')'),
    ('reminders are typed', '(system-reminder|', '('),
    ('queued words are not heard', "elif d.get('type') == 'attachment'", "elif d.get('type') == 'nothing'"),
    ('words before the build count', '.timestamp() <= after:\n            continue', '.timestamp() <= 0:\n            continue'),
    ('quotes count', 're.sub(r\'["“][^"”]*["”]\', \'\', s)', 's.replace(chr(34), chr(10))'),
    ('any words mark a row', 'm = re.fullmatch(', 'm = re.search('),
    ('a state that is none', "'ERROR: a state that is none' if w not in STATES else ", ''),
    ('written is seen', "'written': 'written, not seen'", "'written': 'written, seen'"),
    ('blocked is written', "STATES = ('open', 'read', 'written', 'blocked')", "STATES = ('open', 'read', 'written')"),
    ("a state's words are left out", "(f' ({state})' if state != w else '')", "''"),
    ('E rows are not found', "(r'\\| ([A-Z]+\\d+) \\|", "(r'\\| ([A-DF-Z]+\\d+) \\|"),
    ('odd rows are not told', "        elif re.match(r'\\s*\\|', ln)", "        elif False and re.match(r'\\s*\\|', ln)"),
    ('a row twice is the last', 'if m and m[1] not in r:', 'if m:'),
    ('nobody has it is not told", ', "else '[NOBODY HAS THIS]')", "else '')"),
    ('lost rows are not told', 'lost = sorted(r for r in ever', 'lost = sorted(r for r in set()'),
    ('lost rows of branches', "git('log', '--all', '--format=%h'", "git('log', '--format=%h'"),
    ("a row's failed run is not told", "            if w != 'PASS':\n                bad_run", '            if False:\n                bad_run'),
    ('everything is read', 'if h[:7] not in read]', 'if False]'),
    ('any sha in a review is read', "m = re.match(r'read:(", "m = re.search(r'(?:read:)?("),
    ('a review with no list', "or not re.search(r'^read:(", "or False and not re.search(r'^read:("),
    ('nothing is newer than the build', 'git(\'log\', \'--format=%h %s\', \'--no-merges\', f\'{b["head"]}..HEAD\'', "git('log', '--format=%h %s', '--no-merges', 'HEAD..HEAD'"),
    ('a build not on record', '    if not b:\n', '    if False:\n'),
    ('a dirty build', "if b.get('dirty'):", 'if False:'),
    ('dirty now', '    if dirty:\n', '    if False:\n'),
    ('check changes are not told', "L.append(f'- the checks that judge", "str(f'- the checks that judge"),
    ('every run is printed PASS', "L.append(f'- **{rel(d)}: {worst}**'", "L.append(f'- **{rel(d)}: PASS**'"),
    ('every run is counted passed', 'tally[worst] += 1', "tally['PASS'] += 1"),
    ('the bad lines are left out', "L += [f'  - {got}, {who}: {why}' for who, got, why in v if got != 'PASS']", ''),
    ('notes are left out', "L += [f'  - {n}' for n in notes]", ''),
    ('runs are not looked for', 'runs = found_runs(t0, plans) if runs is None else runs', "runs = {ROOT / p['record'] for p in plans}"),
    ('planned runs never made', "return runs | {ROOT / p['record'] for p in plans}", 'return runs'),
    ('runs one folder deep', "'*/*/check.jsonl', '*/*/totk.log', ", ''),
    ('runs two folders deep', "'*/*/*/check.jsonl', '*/*/*/totk.log', ", ''),
    ('guard alone', ", '*/guard.txt'", ''),
    ('odd logs', ", '*/[AB]*.log'", ''),
    ('other worktrees', ", *(ROOT / '.claude' / 'worktrees').glob('*/build')", ''),
    ("since is the caller's", 'if t0 > now.timestamp():', 'if False:'),
    ('the ledger is not printed', "L += [f'- {x[:200]}' for x in led]", ''),
    ('a plan is rewritten', "if any(p['name'] == a.name or p['record'] == rec for p in plans):", 'if False:'),
    ('a plan for a record that is there', 'if (ROOT / a.record).exists():', 'if False:'),
    ('a plan with no check', 'if not a.check or bad:', 'if bad:'),
    ('a plan with bad checks', 'if not a.check or bad:', 'if not a.check:'),
    ('a plan that asks nothing', 'if len(a.question.strip()) < 15:', 'if False:'),
    ("a runner's VOID word", "elif 'VOID' in has or", "elif False and 'VOID' in has or"),
    ("a runner's FAIL word", "if 'FAIL' in has or", "if False and 'FAIL' in has or"),
    ('only the last line is asked', 'for x in out[-4:]):', 'for x in out[-1:]):'),
    ('a check changed since', 'if was and was != script_sha(c):', 'if False:'),
    ('a check in no commit', '    for x in changed_checks():\n', '    for x in []:\n'),
    ('a control is not judged', "elif w != 'PASS':   # (its", "elif ts[-1]['rc'] != 0:   # (its"),
    ('an old record put in', "if fs and (min(fs) < stamp(tries[0]['start']) - 2 or", 'if fs and (False or'),
    ('a record added after', "or tries[-1].get('end') and max(fs) >", 'or False and max(fs) >'),
    ('an earlier record is not judged', "    if (ROOT / plan['record']).exists():   # (as its", '    if False:   # (as its'),
    ('an attempt overwrites another', "x['log'] == e['log']", "x['plan'] == e['plan']"),
    ('a check of another record', 'return a if own else None', 'return a'),
    ('the control is not asked', 'for ctl in controls_of(plan):\n            # (named', 'for ctl in []:\n            # (named'),
    ("a runner's NOT JUDGED word", "elif 'NOT JUDGED' in has or", "elif False and 'NOT JUDGED' in has or"),
    ('no slot is nothing', "|^no slot\\b', x) for x in ls):", "|^zzz\\b', x) for x in ls):"),
    ("a survey's line is not read", "re.findall(r'(?:^|\\| |\\[\\d\\d:\\d\\d\\] )(?:\\*\\*)?(FAIL|VOID|NOT JUDGED)\\b', x)}", "re.findall(r'^(FAIL|VOID|NOT JUDGED)\\b', x)}"),
    ('a failed family beside a void', "elif 10 <= e['rc'] <= 19 and any(", 'elif False and any('),
    ('words of other runners', "or re.search(r'\\bFAILED\\b|checker exit [1-9]|pair exit: [1-9]', x) for x in ls):", 'or False for x in ls):'),
    ('FAIL said, 0 answered', "return 'FAIL' if any(re.match(r'\\s*(?:\\*\\*)?FAIL\\b|\\d+ FAIL\\b', x) for x in out) else 'PASS'", "return 'PASS'"),
    ('FAIL indented', "re.match(r'\\s*(?:\\*\\*)?FAIL\\b", "re.match(r'FAIL\\b"),
    ('FAIL counted', "|\\d+ FAIL\\b', x)", "|zzz', x)"),
    ('nothing of another word', '|none reached|', '|zzz|'),
    ('0 not judged is none', '(?!not\\b|of\\b)\\w+ )*judged', '\\w+ )*judged'),
    ('judged 0 is judged', '|\\bjudged 0\\b|', '|'),
    ('a way round to another record', "if '..' in x or not any(", 'if not any('),
    ('another record beside its own', "if '..' in x or not any(inside(x, b) for b in (record, *controls)):", "if '..' in x:"),
    ("the control's record in a check", '(record, *controls)):', '(record,)):'),
    ('a path that is elsewhere by its spelling', 'return p == b or p.startswith(b + os.sep)', "return x == base or x.startswith(str(base) + '/')"),
    ('a control by another folder of its name', "or next((x for x in all_p if (ROOT / x['record']).resolve() == (ROOT / name).resolve()), None)", "or next((x for x in all_p if Path(x['record']).name == Path(name).name), None)"),
    ('a check that is not there is planned', ' or not script_sha(c)]', ']'),
    ('a module changed in no commit', 'x[3:].strip(\'"\').endswith(\'.py\') and \'status_report\' not in x]', 'x[3:].strip(\'"\').endswith(\'check.py\')]'),
    ('an earlier record forgotten', "elif a['judged'][0] != 'PASS':", 'elif False:'),
    ('the last record forgotten', 'done = tries[:-1] if fresh else tries', 'done = tries[:-1]'),
    ('no verdict kept is fine', "if not a.get('judged'):", 'if False:'),
    ('a record written over', "if tries[-1].get('files') != record_files(d):", 'if False:'),
    ("a record's clock is not asked", '                if late:\n', '                if False:\n'),
    ('a log with no clock is in time', '            if not got:\n', '            if False:\n'),
    ('a clock of another hour', 'if not t0 <= t <= t1:', 'if False:'),
    ("the audit's FAIL is a PASS", 'got = verdict(rc, ls)', "got = 'PASS'"),
    ('game A against itself', "cached(d, ['tools/coop/check.py', rel(d / 'A'), rel(d / 'B')])", "cached(d, ['tools/coop/check.py', rel(d / 'A'), rel(d / 'A')])"),
]


def one(m):
    name, a, b = m
    if SRC.count(a) < 1:
        return name, 'its text is not there'
    with tempfile.TemporaryDirectory() as d:
        f = Path(d) / 'status_report.py'
        f.write_text(SRC.replace(a, b, 1), encoding='utf8')
        code = f'import sys; sys.path.insert(0, {str(HERE)!r}); import status_report_test as t; b = t.run({str(f)!r}, True); print("CAUGHT" if b else "NOT NOTICED")'
        r = subprocess.run([sys.executable, '-c', code], capture_output=True, text=True, encoding='utf8', errors='replace')
        return name, 'CAUGHT' if 'CAUGHT' in r.stdout else 'DID NOT RUN' if r.returncode else 'NOT NOTICED'


def main():
    with ThreadPoolExecutor(8) as ex:
        got = list(ex.map(one, M))
    for n, r in got:
        if r != 'CAUGHT':
            print(f'{r}: {n}')
    print(f'{sum(r == "CAUGHT" for _, r in got)} of {len(got)} faults caught')
    return 0 if all(r == 'CAUGHT' for _, r in got) else 1


if __name__ == '__main__':
    sys.exit(main())
