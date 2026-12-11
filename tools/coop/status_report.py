"""The state of the co-op work, written from the records and not by who did the work (the tester, 2026-11-30).

    python tools/coop/status_report.py plan NAME --record build/x --question "..." [--rows E22,S1] [--kinds Lynel,Giant]
           [--saves one|different] [--control NAME2] --check "tools/coop/star_check.py build/x/A build/x/B" [--check ...]
    python tools/coop/status_report.py run NAME -- <the runner's command>      (plays a planned run and keeps every attempt)
    python tools/coop/status_report.py review FILE      (a reviewer's report: the commits on its lines "read: <sha> <sha>")
    python tools/coop/status_report.py stop Sandworm    (what the gaps want looked at there)
    python tools/coop/status_report.py report [--final] [--since 2026-11-30T04:28] [--out build/status/report.md]
    python tools/coop/status_report.py self-test | known-bad (the lead's report of 2026-11-30 05:12, which it must catch)

It believes nothing it cannot see, and what it cannot see counts against the run:
- A run is planned first (its record must not be there) and played by `run`, which keeps the runner's whole output, its exit code
  and the exe's hash before and after, one file an attempt. None is removed: a later good attempt stands beside the bad ones.
- A run's verdict is the worst of: each attempt's exit code (0 PASS, 1 FAIL, 10 to 19 VOID, else NOT JUDGED), check.py and sync_audit.py
  run here on the record (a check.txt in it is not believed), each check its plan names, the kinds, saves and control of the plan.
  Not planned, not played by `run`, another exe than today's, a game's log missing or without its end, a check that stopped on an error
  or says it judged nothing: NOT JUDGED at best.
- A gap is seen only when the tester types "seen E13" (or "seen E13, E19") themselves, after the build they play was made. A button's
  label is not typed, nor what they quote. A row has one of four states; another word is printed as an error.
- A row whose planned run did not pass says so. A row that was in history/PLAN.md and is gone without the tester's "seen" is listed.
Its output goes to the tester as it is.
"""
import argparse
import datetime as dt
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys
from pathlib import Path

import record

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / 'build' / 'status'
GAPS = 'docs/coop/history/PLAN.md'
OLD_GAPS = 'docs/coop/PLAN.md'   # (the list's place until the fresh start of 2026-12-11, for commits before it)
ORDER = {'PASS': 0, 'NOT JUDGED': 1, 'VOID': 2, 'FAIL': 3}
STATES = ('open', 'read', 'written', 'blocked')
PLAY = ('v143', 'v143b', 'v143c', 'v143d', 'v143play', 'status', 'sessions')
START = '2026-11-29T00:00:00'   # (what is asked of the history begins here)
NOTHING = re.compile(r'nothing (?:was )?(?:to judge|compared|judged)|\b0 (?:(?!not\b|of\b)\w+ )*judged\b|\bjudged 0\b|0 paired snapshots|\b(?:0|no) (?:pairs|compared)\b|none reached|'
                     r'not judged: (?:no|\d+ parts)|^not judged$|no star lay|no .{0,40} in either|^\s*(?:VOID|SKIP)\b', re.I)


def git(*a, ok=True):
    r = subprocess.run(['git', *a], cwd=ROOT, capture_output=True, text=True, encoding='utf8', errors='replace')
    if ok and r.returncode:
        raise SystemExit(f'git {" ".join(a)}: {r.stderr.strip()}')
    return r.stdout


def load(name):
    p = DATA / name
    return json.loads(p.read_text(encoding='utf8')) if p.exists() else []


def save(name, v):
    DATA.mkdir(parents=True, exist_ok=True)
    (DATA / name).write_text(json.dumps(v, indent=1), encoding='utf8')


def rel(p):
    return Path(p).resolve().relative_to(ROOT.resolve()).as_posix()


def stamp(s):
    return dt.datetime.fromisoformat(s).timestamp()


def when(ts):
    return dt.datetime.fromtimestamp(ts).strftime('%m-%d %H:%M')


def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def exe_path():
    return ROOT / 'build' / 'v143' / 'totk.exe'


def exe_sha():
    return sha(exe_path())[:16] if exe_path().exists() else ''


# ---- a run's verdicts, each with the words it was read from ------------------------------------------------------------
def pairs_of(d):
    """The folders of a record that hold a game's record: a pair with one game missing is one too."""
    return sorted({p.parent.parent for n in ('totk.log', 'check.jsonl', 'audit.jsonl') for p in Path(d).glob(f'**/[AB]/{n}')})


def made_at(d):
    return max((p.stat().st_mtime for p in Path(d).glob('[AB]/*') if p.is_file()), default=0)


def run_py(args):
    r = subprocess.run([sys.executable, *args], cwd=ROOT, capture_output=True, text=True, encoding='utf8', errors='replace')
    return r.returncode, [x for x in (r.stdout + r.stderr).splitlines() if x.strip()]


def verdict(rc, out):
    """A check's answer. 0 is a pass only when it judged something, and an error in it is no answer."""
    if any(x.startswith('Traceback (most recent call last)') for x in out):
        return 'NOT JUDGED'
    if rc == 0:
        # (the last lines: a warning or a word of its own may come after what it judged; a finding said and 0 answered is not believed)
        if not out or any(NOTHING.search(x) for x in out[-4:]):
            return 'NOT JUDGED'
        return 'FAIL' if any(re.match(r'\s*(?:\*\*)?FAIL\b|\d+ FAIL\b', x) for x in out) else 'PASS'
    return 'FAIL' if rc == 1 else 'NOT JUDGED'


def cached(d, args):
    """A checker's answer for a record, kept by what the record and the checker hold (not by names and times)."""
    logs = sorted(p for g in 'AB' for p in (Path(d) / g).glob('*') if p.is_file() and p.suffix in ('.jsonl', '.log'))
    tools = sorted((ROOT / 'tools' / 'coop').glob('*.py'))
    key = hashlib.sha256('|'.join([*args, *(f'{p.parent.name}/{p.name} {sha(p)}' for p in logs), *(sha(p) for p in tools)]).encode()).hexdigest()[:32]
    c = DATA / 'cache' / f'{key}.json'
    if not c.exists():
        v = run_py(args)
        c.parent.mkdir(parents=True, exist_ok=True)
        c.write_text(json.dumps(v), encoding='utf8')
    return json.loads(c.read_text(encoding='utf8'))


def reasons(ls):
    i = next((k for k, x in enumerate(ls) if x.startswith('FAIL')), None)
    why = [x.strip() for x in ls[i + 1:] if x.startswith('  ')] if i is not None else [x.strip() for x in ls[-1:]]
    return '; '.join(x[:150] for x in why[:4]) + (f' (and {len(why) - 4} more)' if len(why) > 4 else '')


def one_pair(d):
    """[(who, verdict, why)] of one pair of records."""
    d, v = Path(d), []
    for g in 'AB':
        f = d / g / 'totk.log'
        t = f.read_text(encoding='utf8', errors='replace') if f.exists() else ''
        bad = re.search(r'^.*(?:FATAL|access violation|EXCEPTION_|stack overflow).*$', t, re.M | re.I)
        if len(t.splitlines()) < 50:
            v.append(('record', 'NOT JUDGED', f'game {g} left no log of a play'))
        elif bad and 'FATAL' in bad[0]:
            v.append(('record', 'FAIL', f'game {g} stopped: {bad[0].strip()[:160]}'))
        elif bad:
            v.append(('record', 'FAIL', f'game {g}: {bad[0].strip()[:160]}'))
        for n in ('check.jsonl', 'audit.jsonl'):
            if not (d / g / n).exists():
                v.append(('record', 'NOT JUDGED', f'game {g} left no {n}'))
    for n in ('run.txt', 'guard.txt'):
        f = d / n
        for x in f.read_text(encoding='utf8', errors='replace').replace('\0', '').replace('﻿', '').splitlines() if f.exists() else []:
            x = x.strip()
            m = re.match(r'(GUARD|VOID|FAIL|NOT JUDGED)\b', x)
            if m:
                v.append(('its runner', {'GUARD': 'VOID'}.get(m[1], m[1]), x[:170]))
            elif 'not judged' in x.lower() and not x.startswith('('):
                v.append(('its runner, a part', 'part', x[:120]))
    if all((d / g / 'check.jsonl').exists() for g in 'AB'):
        rc, ls = cached(d, ['tools/coop/check.py', rel(d / 'A'), rel(d / 'B')])
        v.append(('general checker', verdict(rc, ls), reasons(ls)))
        v += [('general checker, a part', 'part', x.strip()[:120]) for x in ls if 'not judged' in x.lower() and x is not ls[-1]][:40]
    if all((d / g / 'audit.jsonl').exists() for g in 'AB'):
        rc, ls = cached(d, ['tools/coop/sync_audit.py', rel(d / 'A') + '/audit.jsonl', rel(d / 'B') + '/audit.jsonl'])
        got = verdict(rc, ls)
        v.append(('Links, objects, weather', 'NOT JUDGED' if got == 'PASS' and any(re.match(r'0 paired', x) for x in ls) else got, reasons(ls)))
    return v


def saves_of(d):
    """How alike the two games' saves were as they started: what the game data dumps say, or None."""
    a, b = (Path(d) / g / 'gamedata-first.bin' for g in 'AB')
    if not a.exists() or not b.exists() or not a.stat().st_size or not b.stat().st_size:
        return None
    a, b = a.read_bytes(), b.read_bytes()
    n = min(len(a), len(b)) // 16
    return sum(a[i * 16:i * 16 + 16] != b[i * 16:i * 16 + 16] for i in range(n)) + abs(len(a) - len(b)) // 16, n


def kinds_in(d):
    """The enemy and animal names two games' records have in common (what was really near)."""
    got = []
    for g in 'AB':
        f = Path(d) / g / 'check.jsonl'
        t = f.read_text(encoding='utf8', errors='replace') if f.exists() else ''
        got.append(set(re.findall(r'"n":"((?:Enemy|Animal|GameRom)\w+)"', t)))
    return got[0] & got[1]


def inside(x, base):
    """x, a path as given, is base or lies in it, whatever its spelling."""
    p, b = os.path.normcase(str((ROOT / x).resolve())), os.path.normcase(str((ROOT / base).resolve()))
    return p == b or p.startswith(b + os.sep)


def check_ok(c, record, controls=()):
    """A plan's check: a check script of ours, on the plan's own record, not its self-test."""
    a = shlex.split(c)
    a = a[1:] if a and a[0].lower().startswith('python') else a
    if not a or not re.match(r'(tools/coop/\w+|build/status/checks/[\w.-]+/\w+)\.py$', a[0]) or any('self' in x.lower() for x in a):
        return None
    # (a record of another run, or a way round to one, is none of it: each path given lies in the record, or in a control the plan names)
    own = False
    for x in a[1:]:
        if x.startswith('-') or not ('/' in x or '\\' in x):
            continue
        if not any(inside(x, b) for b in (record, *controls)):
            return None
        own |= inside(x, record)
    return a if own else None


def controls_of(plan):
    return [x for x in (plan.get('control') or '').split(',') if x]


def control_plan(name, all_p):
    """The plan a control is named by: its name, or the whole path of its record."""
    return next((x for x in all_p if x['name'] == name), None) or next((x for x in all_p if (ROOT / x['record']).resolve() == (ROOT / name).resolve()), None)


def script_sha(c):
    f = ROOT / next((x for x in shlex.split(c) if x.endswith('.py')), 'none')
    return sha(f)[:16] if f.exists() else ''


def changed_checks():
    """What a check may import and judge by, changed in no commit: the script that writes this excepted."""
    st = git('status', '--porcelain', '--', 'tools/coop', ok=False).splitlines()
    return [x[3:] for x in st if not x.startswith('??') and x[3:].strip('"').endswith('.py') and 'status_report' not in x]


def record_files(d):
    return {rel(q): sha(q)[:16] for p in pairs_of(d) for q in sorted(p.glob('[AB]/*')) if q.name in ('totk.log', 'check.jsonl', 'audit.jsonl')}


def clock_bad(d, a):
    """Whether the logs of a record were written in the time an attempt ran: their own clock lines say when each game played."""
    t0, t1 = stamp(a['start']) - 5, stamp(a['end']) + 60
    for p in pairs_of(d):
        for g in 'AB':
            f = p / g / 'totk.log'
            got = re.findall(r'coop: clock: (\d\d):(\d\d):(\d\d) t ', f.read_text(encoding='utf8', errors='replace')) if f.exists() else []
            if not got:
                return f'game {g} of {p.name} has no clock line'
            day = dt.datetime.fromisoformat(a['start']).date()
            for h, m, s in (got[0], got[-1]):
                t = dt.datetime.combine(day, dt.time(int(h), int(m), int(s))).timestamp()
                t += 86400 if t < t0 - 43200 else 0   # (past midnight)
                if not t0 <= t <= t1:
                    return f'game {g} of {p.name} played at {h}:{m}:{s}, not in this attempt'
    return ''


def attempts(name):
    return [a for a in load('attempts.json') if a['plan'] == name]


def judge(d, plan, exe=None, plans=None, busy=frozenset(), fresh=False):
    """(verdict, [(who, verdict, why)], [notes]) of one run."""
    d, v, notes = Path(d), [], []
    exe = exe_sha() if exe is None else exe
    prs = pairs_of(d)
    if not prs:
        v.append(('record', 'NOT JUDGED', 'no record of two games'))
    for p in prs:
        n = '' if p == d else p.relative_to(d).as_posix() + ': '
        v += [(n + who, got, why) for who, got, why in one_pair(p)]
    if not plan:
        v.append(('plan', 'NOT JUDGED', 'no plan was written before it: it counts for nothing'))
    else:
        t0 = min((min((q.stat().st_mtime for q in p.glob('[AB]/*') if q.is_file()), default=9e18) for p in prs), default=9e18)
        tries = attempts(plan['name'])
        if not tries:
            v.append(('plan', 'NOT JUDGED', 'not played by `run`: its runner\'s own verdict, its attempts and its exe are not on record'))
        for k, a in enumerate(tries):
            got = {0: 'PASS', 1: 'FAIL'}.get(a['rc'], 'VOID' if 10 <= (a['rc'] if a['rc'] is not None else -1) <= 19 else 'NOT JUDGED')
            v.append((f'its runner, attempt {k + 1} of {len(tries)} ({a["start"][5:16]})', got, (a['last'] or 'no word')[:170]))
            if a['rc'] is None:
                v.append((f'attempt {k + 1}', 'NOT JUDGED', 'it did not end'))
            if a['exe0'] != a['exe1']:
                v.append((f'attempt {k + 1}', 'NOT JUDGED', 'the exe changed while it played'))
        # (what each attempt's record gave as it ended: a later good one does not take it away, and what is there now is that record)
        done = tries[:-1] if fresh else tries
        for k, a in enumerate(done):
            if not a.get('judged'):
                v.append((f'attempt {k + 1}', 'NOT JUDGED', 'no verdict of its record was kept as it ended'))
            elif a['judged'][0] != 'PASS':
                v.append((f'attempt {k + 1}, as its record was', a['judged'][0], (a['judged'][1] or 'not a pass')[:170]))
        if tries and prs:
            fs = [q.stat().st_mtime for p in prs for q in p.glob('[AB]/*') if q.name in ('totk.log', 'check.jsonl', 'audit.jsonl')]
            if fs and (min(fs) < stamp(tries[0]['start']) - 2 or tries[-1].get('end') and max(fs) > stamp(tries[-1]['end']) + 60):
                v.append(('record', 'NOT JUDGED', 'its files are not from the time `run` played it: another record was put there, or one was added'))
            if not fresh and tries[-1].get('end'):
                late = clock_bad(d, tries[-1])
                if tries[-1].get('files') != record_files(d):
                    v.append(('record', 'NOT JUDGED', 'its files are not those the last attempt left'))
                if late:
                    v.append(('record', 'NOT JUDGED', late))
        for x in changed_checks():
            v.append(('its checks', 'NOT JUDGED', f'{x} has changes that are in no commit'))
        if tries and tries[-1]['exe0'] != exe:
            v.append(('plan', 'NOT JUDGED', f"played on another build ({tries[-1]['exe0'][:8]}) than the one there now ({exe[:8]})"))
        if stamp(plan['written']) > min(t0, stamp(tries[0]['start']) if tries else 9e18):
            v.append(('plan', 'NOT JUDGED', 'its plan was written after it: it counts for nothing'))
        if not plan.get('question', '').strip():
            v.append(('plan', 'NOT JUDGED', 'its plan asks nothing'))
        near = set().union(*(kinds_in(p) for p in prs)) if prs else set()
        for k in plan.get('kinds') or []:
            if not any(p.name == k for p in prs):
                v.append(('plan', 'NOT JUDGED', f'{k} was planned and was not run'))
            elif k in KIND_NAMES and not any(re.match(KIND_NAMES[k], n) for n in near):
                v.append(('plan', 'NOT JUDGED', f'{k} was planned and no {KIND_NAMES[k]} is in both games\' records'))
        for p in prs:
            s = saves_of(p)
            if plan.get('saves') == 'different':
                if s is None:
                    v.append(('plan', 'NOT JUDGED', 'two different saves were planned; the record does not say which each game had'))
                elif s[0] * 20 < s[1]:
                    v.append(('plan', 'NOT JUDGED', f'two different saves were planned; {s[0]} of {s[1]} entries differ as they start, as two ends of one save do'))
        all_p = load('plans.json') if plans is None else plans
        for ctl in controls_of(plan):
            # (named by its plan or by the whole path of its record. It is judged on the build it was played on, and must be a PASS whole)
            c = control_plan(ctl, all_p)
            ts = attempts(c['name']) if c else []
            away = not c or c['name'] in busy | {plan['name']} or not ts
            w = None if away else judge(ROOT / c['record'], c, ts[-1]['exe0'], plans, busy | {plan['name']})[0]
            if ts and tries and ts[-1]['exe0'] != tries[-1]['exe0']:
                v.append(('plan', 'NOT JUDGED', f"its control {ctl} is of another build"))
            elif w != 'PASS':   # (its runner's own exit code is in it)
                v.append(('plan', 'NOT JUDGED', f"its control {ctl} was not made, or not well"))
        paths = [x['record'] for ctl in controls_of(plan) for x in [control_plan(ctl, all_p)] if x]
        for c in plan.get('checks') or []:
            a = check_ok(c, plan['record'], paths)
            if not a:
                v.append(('plan', 'NOT JUDGED', f'"{c[:60]}" is no check of this record'))
                continue
            # (a check given a folder that is not there may judge the last run's records in its place: check.py does)
            gone = [x for x in a[1:] if '/' in x and not x.startswith('-') and (not (ROOT / x).exists() or (ROOT / x).is_dir() and not any((ROOT / x).rglob('*.log')))]
            if gone or not (ROOT / a[0]).exists():
                v.append((Path(a[0]).name, 'NOT JUDGED', f'{(gone or a)[0]} is not there, or has no log of a game'))
                continue
            was = (plan.get('check_shas') or {}).get(c)
            if was and was != script_sha(c):
                v.append((Path(a[0]).name, 'NOT JUDGED', 'it was changed since its plan was written'))
            rc, out = run_py(a)
            v.append((Path(a[0]).name, verdict(rc, out), (out or ['no output'])[-1][:170]))
        if not plan.get('checks'):
            v.append(('plan', 'NOT JUDGED', 'its plan names no check of its question'))
    worst = max((x[1] for x in v if x[1] != 'part'), key=ORDER.get)
    parts = [f'{who}: {why}' for who, got, why in v if got == 'part']
    if parts:
        notes.append(f'{len(parts)} parts of it were not judged, such as: ' + '; '.join(parts[:2]))
    return worst, [x for x in v if x[1] != 'part'], notes


KIND_NAMES = {'Lynel': r'Enemy_Lynel_', 'Giant': r'Enemy_Giant_', 'Octarock': r'Enemy_Octarock', 'Bokoblin': r'Enemy_Bokoblin_', 'Golem': r'Enemy_Golem_', 'Animals_Horse_Mount': r'GameRomHorse',
              'Sandworm': r'Enemy_Sandworm', 'Golem_Little': r'Enemy_Golem_Little'}


# ---- the tester's words ------------------------------------------------------------------------------------------------
def typed_by_tester():
    """[(time, text)] of what the tester typed in this checkout's conversations: not a click on an offered label."""
    key = re.sub(r'[^A-Za-z0-9]', '-', str(ROOT))
    out, labels = [], set()
    for f in sorted((Path.home() / '.claude' / 'projects' / key).glob('*.jsonl')):
        for ln in open(f, encoding='utf8', errors='replace'):
            if '"label"' in ln:
                labels |= {x.strip().lower() for x in re.findall(r'\\?"label\\?":\s*\\?"([^"\\]{1,80})', ln)}
            if 'human' not in ln:
                continue
            try:
                d = json.loads(ln)
            except ValueError:
                continue
            # (a message is the tester's only where the app says so: as they type it, or as they type it while a turn runs)
            if d.get('type') == 'user':
                who, c = d.get('origin'), (d.get('message') or {}).get('content')
            elif d.get('type') == 'attachment' and (d.get('attachment') or {}).get('type') == 'queued_command':
                who, c = d['attachment'].get('origin'), d['attachment'].get('prompt')
            else:
                continue
            if not isinstance(who, dict) or who.get('kind') != 'human' or d.get('isMeta') or d.get('isSidechain'):
                continue
            for p in [c] if isinstance(c, str) else [x.get('text', '') for x in c or [] if x.get('type') == 'text']:
                p = re.sub(r'<(system-reminder|pasted_content)\b.*?</\1>', '', p, flags=re.S).strip()
                if p and not p.startswith('<'):
                    out.append((d.get('timestamp', ''), p))
    return [(t, p) for t, p in out if p.strip().lower() not in labels]


def seen_rows(said, after):
    """{row: time} of every "seen E13, E19" the tester typed, as a sentence of its own, after the build they play was made."""
    r = {}
    for ts, s in said:
        if dt.datetime.fromisoformat(ts.replace('Z', '+00:00')).timestamp() <= after:
            continue
        for ln in re.split(r'[\n.!;]', re.sub(r'["“][^"”]*["”]', '', s)):
            m = re.fullmatch(r'\s*seen:?\s+((?:[A-Za-z]\d+[\s,]*(?:and\s+)?)+)\s*', ln, re.I)
            if m:
                for k in re.findall(r'[A-Za-z]\d+', m[1]):
                    r[k.upper()] = ts
    return r


# ---- rows --------------------------------------------------------------------------------------------------------------
def gap_text(text):
    k = text.find('## Known gaps')
    k = text[k:] if k >= 0 else ''
    e = k.find('\n## ', 5)
    return k[:e] if e > 0 else k


def rows_of(text):
    """{row: (what, state)}; the key '?' holds the lines that look like a row and are none this can read."""
    r, odd = {}, []
    for ln in gap_text(text).splitlines():
        m = re.match(r'\| ([A-Z]+\d+) \| (.*?) \| (.*) \| ([^|]*?) \|\s*$', ln)
        if m and m[1] not in r:
            r[m[1]] = (m[2], m[4].strip())
        elif re.match(r'\s*\|', ln) and not re.match(r'\s*\|[\s|:-]*$', ln) and not re.match(r'\| # \|', ln):
            odd.append(ln.strip()[:80])
    if odd:
        r['?'] = odd
    return r


def owners():
    f = ROOT / 'tests' / 'coop_owners.txt'
    return {m[1]: (m[2], m[3]) for m in re.finditer(r'^([A-Z]+\d+) \| (\S+) \| (.+)$', f.read_text(encoding='utf8') if f.exists() else '', re.M)}


def unreviewed(since):
    read = set()
    for f in load('reviews.json'):
        for ln in (ROOT / f).read_text(encoding='utf8', errors='replace').splitlines() if (ROOT / f).exists() else []:
            m = re.match(r'read:((?:\s+[0-9a-f]{7,40})+)\s*$', ln)
            if m:
                read |= {x[:7] for x in m[1].split()}
    paths = ['runtime', 'recomp', 'server', 'tools/coop/check.py', 'tools/coop/sync_audit.py', 'tools/coop/status_report.py']
    return [(h, s) for h, s in (ln.split('\t', 1) for ln in git('log', '--format=%h%x09%s', '--no-merges', f'--since={since}', '--', *paths).splitlines()) if h[:7] not in read]


# ---- commands ----------------------------------------------------------------------------------------------------------
def cmd_plan(a):
    plans = load('plans.json')
    rec = (ROOT / a.record).resolve().relative_to(ROOT.resolve()).as_posix()
    if any(p['name'] == a.name or p['record'] == rec for p in plans):
        raise SystemExit('refused: a plan of that name or record is there, and a plan is not changed')
    if (ROOT / a.record).exists():
        raise SystemExit(f'refused: {a.record} is there already: a plan is written before its run')
    ctl = [x['record'] for n in controls_of({'control': a.control}) for x in [control_plan(n, plans)] if x]
    bad = [c for c in a.check if not check_ok(c, rec, ctl) or not script_sha(c)]
    if not a.check or bad:
        raise SystemExit(f'refused: no check of this record: {bad or "none given"}')
    if len(a.question.strip()) < 15:
        raise SystemExit('refused: a run whose question is not written is not planned')
    plans.append({'name': a.name, 'record': rec, 'question': a.question, 'rows': [x for x in a.rows.split(',') if x], 'kinds': [x for x in a.kinds.split(',') if x],
                  'saves': a.saves, 'control': a.control, 'checks': a.check, 'check_shas': {c: script_sha(c) for c in a.check}, 'written': dt.datetime.now().isoformat(timespec='seconds'),
                  'head': git('rev-parse', '--short', 'HEAD').strip()})
    save('plans.json', plans)
    print('planned', a.name)


def cmd_run(a):
    plan = next((p for p in load('plans.json') if p['name'] == a.name), None)
    cmd = a.command[1:] if a.command[:1] == ['--'] else a.command
    if not plan or not cmd:
        raise SystemExit('refused: no such plan, or no command')
    k = len(attempts(a.name)) + 1
    log = DATA / 'runs' / f'{a.name}-{k}.txt'
    log.parent.mkdir(parents=True, exist_ok=True)
    e = {'plan': a.name, 'start': dt.datetime.now().isoformat(timespec='seconds'), 'cmd': cmd, 'exe0': exe_sha(), 'exe1': '', 'rc': None, 'last': '', 'log': rel(log.parent) + '/' + log.name}
    save('attempts.json', load('attempts.json') + [e])
    with open(log, 'w', encoding='utf8', errors='replace') as f:
        p = subprocess.Popen(cmd, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf8', errors='replace')
        for ln in p.stdout:
            f.write(ln)
            f.flush()
            print(ln, end='')
        e['rc'] = p.wait()
    ls = [x.strip() for x in log.read_text(encoding='utf8', errors='replace').splitlines() if x.strip()]
    e['last'], e['exe1'] = (ls or [''])[-1], exe_sha()
    # (a runner that says VOID, FAIL or NOT JUDGED and exits 0 is not believed. A survey's line is "family | place | VERDICT (...)", with
    # the place as long as it likes: the word is looked for after any bar, and the worst one counts)
    if e['rc'] == 0:
        has = {w for x in ls for w in re.findall(r'(?:^|\| |\[\d\d:\d\d\] )(?:\*\*)?(FAIL|VOID|NOT JUDGED)\b', x)}
        if 'FAIL' in has or any(re.match(r'.{0,40}: FAIL$', x) or re.search(r'\bFAILED\b|checker exit [1-9]|pair exit: [1-9]', x) for x in ls):
            e['rc'] = 1
        elif 'VOID' in has or any(x.startswith('GUARD:') for x in ls):
            e['rc'] = 10
        elif 'NOT JUDGED' in has or any(re.search(r'NOT JUDGED:|^no slot\b', x) for x in ls):
            e['rc'] = 3
    elif 10 <= e['rc'] <= 19 and any(re.search(r'\| FAIL\b', x) for x in ls):   # (a family that failed before the one that was void)
        e['rc'] = 1
    e['end'] = dt.datetime.now().isoformat(timespec='seconds')
    e['files'] = record_files(ROOT / plan['record']) if (ROOT / plan['record']).exists() else {}
    al = load('attempts.json')
    i = next(n for n, x in enumerate(al) if x['log'] == e['log'])
    al[i] = e
    save('attempts.json', al)
    if (ROOT / plan['record']).exists():   # (as its record stands now: judged before another attempt can take its place)
        w, vs, _ = judge(ROOT / plan['record'], plan, fresh=True)
        e['judged'] = [w, '; '.join(f'{who}: {why}' for who, got, why in vs if got == w and got != 'PASS')[:400]]
        al = load('attempts.json')
        al[next(n for n, x in enumerate(al) if x['log'] == e['log'])] = e
        save('attempts.json', al)
    print(f'attempt {k} of {a.name}: exit {e["rc"]}')
    return e['rc']


def cmd_review(a):
    if not (ROOT / a.file).exists() or not re.search(r'^read:(\s+[0-9a-f]{7,40})+\s*$', (ROOT / a.file).read_text(encoding='utf8', errors='replace'), re.M):
        raise SystemExit('refused: no such file, or no line "read: <sha> ..." in it')
    save('reviews.json', sorted({*load('reviews.json'), a.file}))


def cmd_stop(a):
    """What is to be looked at where the hand play stands, so no gap that waits for a stop is forgotten at it."""
    rows, n, hit = rows_of((ROOT / GAPS).read_text(encoding='utf8')), 0, 0
    for r, (who, nxt) in owners().items():
        if nxt.startswith('play:') and r in rows:
            mine = a.family.lower() in nxt.lower()
            if mine or re.match(r'play: (any|a )', nxt):
                n, hit = n + 1, hit + mine
                print(f'{r}: {rows[r][0][:160]} ({nxt[6:]})')
    print(f'{n} to look at' + ('' if hit else f'; none names {a.family}: is the name right?'))


def found_runs(t0, plans):
    """Every folder of build/ with a run newer than t0, whatever its runner named its files, and every plan."""
    runs = set()
    for base in [ROOT / 'build', *(ROOT / '.claude' / 'worktrees').glob('*/build')]:
        for pat in ('*/*/check.jsonl', '*/*/totk.log', '*/*/*/check.jsonl', '*/*/*/totk.log', '*/run.txt', '*/*/run.txt', '*/guard.txt', '*/[AB]*.log'):
            for p in base.glob(pat):
                top = base / p.relative_to(base).parts[0]
                if top.name not in PLAY and p.stat().st_mtime > t0:
                    runs.add(top)
    return runs | {ROOT / p['record'] for p in plans}


def ledger_since(t0):
    f = ROOT / 'build' / 'run-ledger.csv'
    if not f.exists():   # (a worktree has none: the one ledger is the main checkout's)
        main = record.main_checkout()
        f = Path(main) / 'build' / 'run-ledger.csv' if main else f
    return [ln.strip() for ln in (f.read_text(encoding='utf8', errors='replace').splitlines() if f.exists() else [])[1:] if re.match(r'20\d\d-', ln) and stamp(ln[:19]) > t0]


def report(since, plans=None, runs=None, said=None, rows_text=None):
    L = []
    exe, now = exe_sha(), dt.datetime.now()
    exe_t = exe_path().stat().st_mtime if exe else 0
    t0 = stamp(since)
    if t0 > now.timestamp():   # (a time to come hides nothing)
        t0 = stamp(START)
    L.append(f'# Where the co-op work stands, {now:%Y-%m-%d %H:%M}')
    L.append('Written by tools/coop/status_report.py from the records. A gap is "seen" only when the tester types "seen" and its number.\n')
    L.append('## The build')
    L.append(f'- build/v143/totk.exe, built {when(exe_t)}, {exe[:12]}' if exe else '- there is no build')
    b = load('built.json')
    b = next((x for x in reversed(b) if x['exe'] == exe), None) if b else None
    if not b:
        L.append('- which commit it holds is not on record: what is newer than it is not known')
    else:
        newer = [x for x in git('log', '--format=%h %s', '--no-merges', f'{b["head"]}..HEAD', '--', 'runtime', 'recomp', 'server').splitlines()]
        L.append(f'- it holds commit {b["head"]}; {len(newer)} code commits are not in it' + (': ' + '; '.join(x[:80] for x in newer[:5]) if newer else ''))
        if b.get('dirty'):
            L.append(f'- it was built with changes that are in no commit: {b["dirty"]}')
    dirty = [x for x in git('status', '--porcelain', '--', 'runtime', 'recomp', 'server', ok=False).splitlines() if not x.startswith('??')]
    if dirty:
        L.append(f'- changes in no commit now: {len(dirty)} files')
    L.append(f'- {git("rev-list", "--count", "@{u}..HEAD", ok=False).strip() or "?"} commits not pushed')
    ck = git('log', '--format=%h %s', f'--since={START}', '--', 'tools/coop/check.py', 'tools/coop/sync_audit.py').splitlines()
    L.append(f'- the checks that judge were changed {len(ck)} times since {START[:10]}' + (', last: ' + ck[0][:110] if ck else ''))

    plans = load('plans.json') if plans is None else plans
    runs = found_runs(t0, plans) if runs is None else runs
    L.append(f'\n## Test runs since {when(t0)}, and every planned one')
    tally, counts = dict.fromkeys(ORDER, 0), {}
    for d in sorted(runs, key=lambda d: (max([made_at(p) for p in pairs_of(d)] or [0]), str(d))):
        plan = next((p for p in plans if ROOT / p['record'] == d), None)
        worst, v, notes = judge(d, plan, exe, plans)
        tally[worst] += 1
        counts[rel(d)] = (worst, v, notes)
        L.append(f'- **{rel(d)}: {worst}**' + (f' ({plan["question"]})' if plan else ''))
        L += [f'  - {got}, {who}: {why}' for who, got, why in v if got != 'PASS']
        ok = [who for who, got, _ in v if got == 'PASS']
        if ok:
            L.append('  - PASS: ' + ', '.join(ok))
        L += [f'  - {n}' for n in notes]
    L.append(f'\n{tally["PASS"]} passed whole, {tally["FAIL"]} failed, {tally["VOID"]} void, {tally["NOT JUDGED"]} not judged.')
    led = ledger_since(t0)
    L.append(f'\nThe run ledger in that time, as it stands ({len(led)} lines):')
    L += [f'- {x[:200]}' for x in led]

    text = (ROOT / GAPS).read_text(encoding='utf8') if rows_text is None else rows_text
    rows = rows_of(text)
    odd, own = rows.pop('?', []), owners()
    seen = seen_rows(typed_by_tester() if said is None else said, exe_t)
    bad_run = {}
    for p in plans:
        w = counts.get(p['record'], ('NOT JUDGED',))[0]
        for r in p.get('rows') or []:
            if w != 'PASS':
                bad_run.setdefault(r, []).append(f'{p["name"]}: {w}')
    L.append(f'\n## The gaps, each with who has it and what comes next: {len(rows)}')
    group = {}
    for r, (what, state) in rows.items():
        w = state.split(',')[0].split(';')[0].strip()
        st = 'ERROR: a state that is none' if w not in STATES else f'seen by the tester ({seen[r][:16]})' if r in seen else {'written': 'written, not seen', 'read': 'read, not fixed'}.get(w, w)
        more = (f' ({state})' if state != w else '') + (f' (its runs: {", ".join(bad_run[r])})' if r in bad_run else '')
        group.setdefault(st, []).append(f'- {r}: {what[:150]}{more} ' + (f'[{own[r][0]}, {own[r][1]}]' if r in own else '[NOBODY HAS THIS]'))
    for st in sorted(group, key=lambda s: (not s.startswith('ERROR'), not s.startswith('open'), not s.startswith('blocked'), s)):
        L.append(f'\n**{st}: {len(group[st])}**')
        L += group[st]
    if odd:
        L.append(f'\n**ERROR: {len(odd)} lines of the list that cannot be read as a row**')
        L += [f'- {x}' for x in odd]
    ever = set()
    for p in (GAPS, OLD_GAPS):
        for h in git('log', '--all', '--format=%h', f'--since={START}', '--', p).split():
            ever |= {k for k in rows_of(git('show', f'{h}:{p}', ok=False)) if k != '?'}
    lost = sorted(r for r in ever - set(rows) if r not in seen)
    L.append(f'\nRows that were in the list and are not, without the tester\'s word: {", ".join(lost) if lost else "none"}.')
    un = unreviewed(START)
    L.append(f'\n## Code and checks nobody but their writer is on record as having read, since {START[:10]}: {len(un)} commits')
    L += [f'- {h} {s[:110]}' for h, s in un[:12]] + ([f'- and {len(un) - 12} more'] if len(un) > 12 else [])
    return '\n'.join(L) + '\n', counts


def cmd_report(a):
    last = load('last_report.json') or START
    text, _ = report(a.since or last)
    out = ROOT / a.out
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(text, encoding='utf8')
    if a.final:
        save('last_report.json', dt.datetime.now().isoformat(timespec='seconds'))
    print(text)


def cmd_built(_):
    """Called by the build: which commit the exe holds."""
    dirty = ' '.join(x[3:] for x in git('status', '--porcelain', '--', 'runtime', 'recomp').splitlines() if not x.startswith('??'))
    save('built.json', load('built.json') + [{'exe': exe_sha(), 'head': git('rev-parse', '--short', 'HEAD').strip(), 'dirty': dirty}])


def cmd_known_bad(_):
    """The lead's report of 2026-11-30 05:12 said the copies' bodies match, the bomb works, the lightroot and the star work.
    What those runs were to answer is taken from what stood in the tree before them, not from here."""
    B = 'deba0f924'   # main as the runs began
    fam = re.search(r'survey\.ps1 -Families ([\w,]+) with TOTK_COOP_EN_TEST_POSE=1', git('show', f'{B}:{OLD_GAPS}'))[1].split(',')
    saves = 'different' if 'two saves that differ in nearly everything' in git('show', f'{B}:tools/coop/gamedata_test.ps1') else 'one'
    D = DATA / 'checks' / 'known-bad'   # (the checks as they were that night)
    D.mkdir(parents=True, exist_ok=True)
    for n in ('blast_check.py', 'star_check.py', 'left_check.py', 'gamedata_check.py'):
        (D / n).write_text(git('show', f'{B}:tools/coop/{n}'), encoding='utf8')
    K, w = rel(D), '2026-11-30T04:28:00'
    P = [{'name': 'b1', 'record': 'build/pose1130', 'kinds': fam, 'checks': ['tools/coop/check.py build/pose1130/Giant/A build/pose1130/Giant/B']},
         {'name': 'b2', 'record': 'build/bomb1130', 'checks': [f'{K}/blast_check.py build/bomb1130/A build/bomb1130/B']},
         {'name': 'b3', 'record': 'build/star1130', 'checks': [f'{K}/star_check.py build/star1130/A build/star1130/B']},
         {'name': 'b4', 'record': 'build/root-both', 'saves': saves, 'control': 'root-still',
          'checks': [f'{K}/gamedata_check.py build/root-both/A build/root-both/B --lit CheckPoint086=AB --still build/root-still/A build/root-still/B']}]
    for p in P:
        p.update(question='what that night was to show', written=w)
    text, c = report('2026-11-30T04:28', P, {ROOT / p['record'] for p in P})

    def has(run, want, t):
        return any(got == want and t in f'{who}: {why}' for who, got, why in c[run][1]) and t.split(': ')[-1] in text
    cases = [('the Lynel run failed', has('build/pose1130', 'FAIL', 'Lynel: general checker')), ('the Octorok run failed', has('build/pose1130', 'FAIL', 'Octarock: general checker')),
             ('its own runner failed the Lynel', has('build/pose1130', 'FAIL', 'Lynel: its runner')), ("the Octorok run's audit failed", has('build/pose1130', 'FAIL', 'Octarock: Links, objects, weather')),
             ('Bokoblin was planned and not run', has('build/pose1130', 'NOT JUDGED', 'Bokoblin was planned and was not run')),
             ('the ridden horse was planned and not run', has('build/pose1130', 'NOT JUDGED', 'Animals_Horse_Mount was planned and was not run')),
             ('the bomb run failed', has('build/bomb1130', 'FAIL', 'general checker')), ("the bomb's own question passed", has('build/bomb1130', 'PASS', 'blast_check.py')),
             ("the star's check judged nothing", has('build/star1130', 'NOT JUDGED', 'star_check.py')), ('the lightroot had no control', has('build/root-both', 'NOT JUDGED', 'its control root-still')),
             ('the lightroot had one save', has('build/root-both', 'NOT JUDGED', 'two different saves were planned')), ("the lightroot's check judged nothing", has('build/root-both', 'NOT JUDGED', 'gamedata_check.py')),
             ('none of them passed', '0 passed whole' in text and not re.search(r'\*\*build/\S+: PASS\*\*', text)),
             ('each says its runner is not on record', text.count('not played by `run`') == 4)]
    bad = 0
    for name, ok in cases:
        bad += not ok
        print(('ok     ' if ok else 'MISSED ') + name)
    print(f'{len(cases) - bad} of {len(cases)}')
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser()
    sp = ap.add_subparsers(dest='c', required=True)
    p = sp.add_parser('plan')
    p.add_argument('name')
    p.add_argument('--record', required=True)
    p.add_argument('--question', required=True)
    p.add_argument('--rows', default='')
    p.add_argument('--kinds', default='')
    p.add_argument('--saves', default='one', choices=['one', 'different'])
    p.add_argument('--control', default='')
    p.add_argument('--check', action='append', default=[])
    p = sp.add_parser('run')
    p.add_argument('name')
    p.add_argument('command', nargs=argparse.REMAINDER)
    p = sp.add_parser('review')
    p.add_argument('file')
    p = sp.add_parser('report')
    p.add_argument('--since', default='')
    p.add_argument('--final', action='store_true')
    p.add_argument('--out', default='build/status/report.md')
    p = sp.add_parser('stop')
    p.add_argument('family')
    for n in ('known-bad', 'self-test', 'built'):
        sp.add_parser(n)
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding='utf8')
    if a.c == 'self-test':
        import status_report_test
        return status_report_test.main()
    return {'plan': cmd_plan, 'run': cmd_run, 'review': cmd_review, 'report': cmd_report, 'stop': cmd_stop, 'known-bad': cmd_known_bad, 'built': cmd_built}[a.c](a)


if __name__ == '__main__':
    sys.exit(main())
