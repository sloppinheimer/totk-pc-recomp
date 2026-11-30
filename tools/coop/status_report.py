"""The state of the co-op work, written from the records and not by who did the work (the tester, 2026-11-30).

    python tools/coop/status_report.py plan NAME --record build/x --question "..." [--rows E22,S1] [--kinds Lynel,Giant]
           [--saves one|different] [--control build/y] [--check "tools/coop/star_check.py build/x/A build/x/B"]...
    python tools/coop/status_report.py seen ROW "the tester's own words"
    python tools/coop/status_report.py review FILE      (a reviewer's report: the commits it names by sha count as read)
    python tools/coop/status_report.py report [--since 2026-11-30T04:28] [--out build/status/report.md]
    python tools/coop/status_report.py stop Sandworm        (what the gaps want looked at there)
    python tools/coop/status_report.py known-bad        (the report of 2026-11-30 05:12, which it must catch)

- plan is written before its run: it refuses a record that is there already, and is never changed after. A run without one, or
  with one written after it, counts for nothing and is listed as that.
- A run's verdict is every verdict it has: its own runner's (run.txt), the general checker's (check.txt, or check.py run here),
  the audit's, and each check its plan named, run here, by exit code (0 PASS, 1 FAIL, else NOT JUDGED). The worst one is its.
  A planned kind with no record, a missing control, one save where two different ones were planned: NOT JUDGED.
- A row of PLAN.md's Known gaps is never better than "not seen", until `seen` has the tester's words for it. The words are
  looked for in this checkout's conversations, in a message the tester typed (no session's, no tool's, no summary's).
- A row that was in PLAN.md once and is gone with no such words is listed.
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

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / 'build' / 'status'
GAPS = 'docs/coop/PLAN.md'
ORDER = {'PASS': 0, 'NOT JUDGED': 1, 'FAIL': 2}
BY_RC = {0: 'PASS', 1: 'FAIL'}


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
    return Path(p).resolve().relative_to(ROOT).as_posix()


def when(ts):
    return dt.datetime.fromtimestamp(ts).strftime('%m-%d %H:%M')


# ---- a run's verdicts, each with the words it was read from ------------------------------------------------------------
def pairs_of(d):
    """The folders of a record that hold two games' records."""
    return sorted({p.parent.parent for p in Path(d).glob('**/A/totk.log') if 'shots' not in p.parts})


def made_at(d):
    return max((p.stat().st_mtime for p in Path(d).glob('*/totk.log')), default=0)


def run_py(args):
    r = subprocess.run([sys.executable, *args], cwd=ROOT, capture_output=True, text=True, encoding='utf8', errors='replace')
    return r.returncode, [x for x in (r.stdout + r.stderr).splitlines() if x.strip()]


def cached(d, what, args):
    logs = [p for p in Path(d).glob('[AB]/*') if p.is_file()] + [ROOT / args[0]]
    key = hashlib.sha256('|'.join(f'{p} {p.stat().st_mtime_ns}' for p in sorted(logs)).encode() + ' '.join(args).encode()).hexdigest()[:24]
    c = DATA / 'cache' / f'{what}-{key}.json'
    if not c.exists():
        rc, out = run_py(args)
        c.parent.mkdir(parents=True, exist_ok=True)
        c.write_text(json.dumps([rc, out]), encoding='utf8')
    return json.loads(c.read_text(encoding='utf8'))


def one_pair(d):
    """[(who, verdict, why)] of one pair of records."""
    d, v = Path(d), []
    for g in 'AB':
        f = d / g / 'totk.log'
        t = f.read_text(encoding='utf8', errors='replace') if f.exists() else ''
        if not t:
            v.append(('record', 'NOT JUDGED', f'game {g} left no log'))
        elif 'FATAL: ' in t:
            v.append(('record', 'FAIL', f'game {g} stopped: ' + next(x for x in t.splitlines() if 'FATAL: ' in x)[:160]))
    f = d / 'run.txt'
    if f.exists():
        ls = [x.rstrip() for x in f.read_text(encoding='utf8', errors='replace').replace('\0', '').splitlines() if x.strip()]
        last = ls[-1].strip() if ls else ''
        got = next((k for k in ('PASS', 'FAIL', 'NOT JUDGED') if last.startswith(k)), 'NOT JUDGED')
        i = next((k for k, x in enumerate(ls) if "(counted): " in x and not x.endswith(': 0')), None)
        why = [x.strip() for x in ls[i + 1:] if x.startswith('    ')][:int(ls[i].rsplit(' ', 1)[1])] if i is not None else []
        v.append(('its own runner', got, '; '.join(why) or last[:160]))
        for x in ls:
            if x.strip().startswith('NOT JUDGED'):
                v.append(('its own runner, a part', 'NOT JUDGED', x.strip()[11:160]))
    for who, name, args, good in (('general checker', 'check.txt', ['tools/coop/check.py', rel(d / 'A'), rel(d / 'B')], r'^PASS'),
                                  ('Links, objects, weather', 'audit.txt', ['tools/coop/sync_audit.py', rel(d / 'A') + '/audit.jsonl', rel(d / 'B') + '/audit.jsonl'], r'^no mismatches')):
        f = d / name
        if f.exists():
            ls = [x for x in f.read_text(encoding='utf8', errors='replace').replace('\0', '').splitlines() if x.strip()]
            if any(re.match(r'^FAIL', x) or re.match(r'^\d+ kind\(s\) of mismatch', x) for x in ls):
                got = 'FAIL'
            else:
                got = 'PASS' if any(re.match(good, x) for x in ls) else 'NOT JUDGED'
        else:
            rc, ls = cached(d, who.split()[0], args)
            got = BY_RC.get(rc, 'NOT JUDGED')
        i = next((k for k, x in enumerate(ls) if x.startswith('FAIL')), None)
        why = [x.strip() for x in ls[i + 1:] if x.startswith('  ')] if i is not None else [x.strip() for x in ls[-1:]]
        v.append((who, got, '; '.join(x[:150] for x in why[:4]) + (f' (and {len(why) - 4} more)' if len(why) > 4 else '')))
    return v


def saves_of(d):
    """How alike the two games' saves were as they started: what the game data dumps say, or None."""
    a, b = (Path(d) / g / 'gamedata-first.bin' for g in 'AB')
    if not a.exists() or not b.exists():
        return None
    a, b = a.read_bytes(), b.read_bytes()
    n = min(len(a), len(b)) // 16
    return sum(a[i * 16:i * 16 + 16] != b[i * 16:i * 16 + 16] for i in range(n)) + abs(len(a) - len(b)) // 16, n


def judge(d, plan, exe_t):
    """(verdict, [lines]) of one run."""
    v, prs = [], pairs_of(d)
    if not prs:
        v.append(('record', 'NOT JUDGED', 'no record of two games'))
    for p in prs:
        n = '' if p == Path(d) else p.name + ': '
        v += [(n + who, got, why) for who, got, why in one_pair(p)]
    if plan:
        for k in plan.get('kinds') or []:
            if not any(p.name == k for p in prs):
                v.append(('plan', 'NOT JUDGED', f'{k} was planned and was not run'))
        if plan.get('saves') == 'different':
            for p in prs:
                s = saves_of(p)
                if s is None:
                    v.append(('plan', 'NOT JUDGED', 'two different saves were planned; the record does not say which each game had'))
                elif s[0] * 100 < s[1]:
                    v.append(('plan', 'NOT JUDGED', f'two different saves were planned; both games had one save ({s[0]} of {s[1]} entries differ as they start)'))
        if plan.get('control') and not pairs_of(ROOT / plan['control']):
            v.append(('plan', 'NOT JUDGED', f"its control run {plan['control']} was not made"))
        for c in plan.get('checks') or []:
            a = shlex.split(c)
            if a[0].lower().startswith('python'):
                a = a[1:]
            # (a check given a folder that is not there may judge the last run's records in its place: check.py does)
            gone = [x for x in a[1:] if '/' in x and not x.startswith('-') and not (ROOT / x).exists()]
            if gone or not (ROOT / a[0]).exists():
                v.append((Path(a[0]).name, 'NOT JUDGED', f'{(gone or a)[0]} is not there'))
                continue
            if any((ROOT / x).is_dir() and not list((ROOT / x).glob('*.log')) + list((ROOT / x).glob('*/*.log')) for x in a[1:] if '/' in x and (ROOT / x).is_dir()):
                v.append((Path(a[0]).name, 'NOT JUDGED', 'a folder it was given has no log of a game'))
                continue
            rc, out = run_py(a)
            # (a check that stopped on an error has judged nothing, whatever its exit code says)
            if any(x.startswith('Traceback (most recent call last)') for x in out):
                rc = 99
            v.append((Path(a[0]).name, BY_RC.get(rc, 'NOT JUDGED'), (out or ['no output'])[-1][:170]))
        if not plan.get('checks'):
            v.append(('plan', 'NOT JUDGED', 'its plan names no check of its question'))
    worst = max((x[1] for x in v), key=ORDER.get)
    t = max((made_at(p) for p in prs), default=0)
    notes = []
    if exe_t and t and t < exe_t:
        notes.append(f'played on an older build than the one there now (run {when(t)}, build {when(exe_t)})')
    if not plan:
        notes.append('nothing says what it was to answer: no plan was written before it, so it counts for nothing')
    elif t and dt.datetime.fromisoformat(plan['written']).timestamp() > t:
        notes.append('its plan was written after it, so it counts for nothing')
    return worst, v, notes


# ---- the tester's words ------------------------------------------------------------------------------------------------
def typed_by_tester():
    """[(time, text)] of what the tester typed in this checkout's conversations."""
    key = re.sub(r'[^A-Za-z0-9]', '-', str(ROOT))
    out = []
    for f in sorted((Path.home() / '.claude' / 'projects' / key).glob('*.jsonl')):
        for ln in open(f, encoding='utf8', errors='replace'):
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
                p = re.sub(r'<system-reminder>.*?</system-reminder>', '', p, flags=re.S).strip()
                if p and not p.startswith('<'):
                    out.append((d.get('timestamp', ''), p))
    return out


def words_there(quote, said, after=0.0):
    """The time of the last message with these words, typed after a moment (a build's: nothing is seen before it is built)."""
    q, got = re.sub(r'\s+', ' ', quote).strip().lower(), None
    for ts, s in said:
        if len(q) >= 8 and q in re.sub(r'\s+', ' ', s).lower() and dt.datetime.fromisoformat(ts.replace('Z', '+00:00')).timestamp() > after:
            got = max(got or '', ts)
    return got


# ---- rows --------------------------------------------------------------------------------------------------------------
def rows_of(text):
    k = text.find('## Known gaps')
    k = text[k:] if k >= 0 else ''
    e = k.find('\n## ', 5)
    r = {}
    for ln in k[:e if e > 0 else None].splitlines():
        m = re.match(r'\| ([A-Z]+\d+) \| (.*?) \| (.*) \| ([^|]*?) \|\s*$', ln)
        if m:
            r[m[1]] = (m[2], m[4].strip())
    return r


def owners():
    f = ROOT / 'tests' / 'coop_owners.txt'
    return {m[1]: (m[2], m[3]) for m in re.finditer(r'^([A-Z]+\d+) \| (\S+) \| (.+)$', f.read_text(encoding='utf8') if f.exists() else '', re.M)}


def unreviewed(since):
    names = load('reviews.json')
    out = []
    for ln in git('log', '--format=%h%x09%s', '--no-merges', f'--since={since}', '--', 'runtime', 'recomp', 'server').splitlines():
        h, s = ln.split('\t', 1)
        if not any(re.search(rf'\b{h[:7]}', Path(ROOT / f).read_text(encoding='utf8', errors='replace')) for f in names if Path(ROOT / f).exists()):
            out.append((h, s))
    return out


# ---- commands ----------------------------------------------------------------------------------------------------------
def cmd_plan(a):
    plans = load('plans.json')
    if any(p['name'] == a.name or p['record'] == rel(ROOT / a.record) for p in plans):
        raise SystemExit('refused: a plan of that name or record is there, and a plan is not changed')
    if (ROOT / a.record).exists():
        raise SystemExit(f'refused: {a.record} is there already: a plan is written before its run')
    if not a.check:
        raise SystemExit('refused: no --check: a run whose question no check can answer is not planned')
    plans.append({'name': a.name, 'record': rel(ROOT / a.record), 'question': a.question, 'rows': [x for x in a.rows.split(',') if x],
                  'kinds': [x for x in a.kinds.split(',') if x], 'saves': a.saves, 'control': a.control, 'checks': a.check,
                  'written': dt.datetime.now().isoformat(timespec='seconds'), 'head': git('rev-parse', '--short', 'HEAD').strip()})
    save('plans.json', plans)
    print('planned', a.name)


def cmd_seen(a):
    rows = rows_of((ROOT / GAPS).read_text(encoding='utf8'))
    if a.row not in rows:
        raise SystemExit(f'refused: no row {a.row} in {GAPS}')
    exe_t = (ROOT / 'build' / 'v143' / 'totk.exe').stat().st_mtime
    t = words_there(a.quote, typed_by_tester(), exe_t)
    if not t:
        raise SystemExit(f'refused: the tester typed no such words since the build of {when(exe_t)}')
    s = load('seen.json')
    s.append({'row': a.row, 'quote': a.quote, 'typed': t})
    save('seen.json', s)
    print(f'{a.row}: the tester, {t}: "{a.quote}"')


def cmd_stop(a):
    """What is to be looked at where the hand play stands, so no gap that waits for a stop is forgotten at it."""
    rows, n = rows_of((ROOT / GAPS).read_text(encoding='utf8')), 0
    for r, (who, nxt) in owners().items():
        if nxt.startswith('play:') and (a.family.lower() in nxt.lower() or re.match(r'play: (any|a )', nxt)) and r in rows:
            n += 1
            print(f'{r}: {rows[r][0][:160]} ({nxt[6:]})')
    print(f'{n} to look at')


def cmd_review(a):
    if not (ROOT / a.file).exists():
        raise SystemExit('refused: no such file')
    r = load('reviews.json')
    save('reviews.json', sorted({*r, a.file}))


def report(since, plans=None, runs=None, seen=None):
    L = []
    exe = ROOT / 'build' / 'v143' / 'totk.exe'
    exe_t = exe.stat().st_mtime if exe.exists() else 0
    L.append(f'# Where the co-op work stands, {dt.datetime.now():%Y-%m-%d %H:%M}')
    L.append('Written by tools/coop/status_report.py from the records. "Seen" is the tester\'s word alone.\n')
    L.append('## The build')
    L.append(f'- build/v143/totk.exe, built {when(exe_t)}, {hashlib.sha256(exe.read_bytes()).hexdigest()[:12]}' if exe_t else '- there is no build')
    after = [x for x in git('log', '--format=%ct %h %s', '--no-merges', f'--since={int(exe_t)}', '--', 'runtime', 'recomp').splitlines() if int(x.split()[0]) > exe_t]
    L.append(f'- {len(after)} code commits are newer than the build' + (': ' + '; '.join(x.split(' ', 1)[1][:80] for x in after[:5]) if after else ''))
    up = git('rev-list', '--count', '@{u}..HEAD', ok=False).strip()
    L.append(f'- {up or "?"} commits not pushed')

    plans = load('plans.json') if plans is None else plans
    t0 = dt.datetime.fromisoformat(since).timestamp()
    if runs is None:
        runs = set()
        for p in (ROOT / 'build').glob('*/A/totk.log'):
            if p.stat().st_mtime > t0 and p.parents[1].name not in ('v143', 'v143b', 'v143c', 'v143d', 'v143play'):
                runs.add(p.parents[1])
        for p in (ROOT / 'build').glob('*/*/A/totk.log'):
            if p.stat().st_mtime > t0 and p.parents[2].name != 'sessions':
                runs.add(p.parents[2])
        runs |= {ROOT / p['record'] for p in plans if dt.datetime.fromisoformat(p['written']).timestamp() > t0}
    L.append(f'\n## Test runs since {since}')
    tally = {'PASS': 0, 'NOT JUDGED': 0, 'FAIL': 0}
    counts = {}
    for d in sorted(runs, key=lambda d: max([made_at(p) for p in pairs_of(d)] or [0])):
        plan = next((p for p in plans if ROOT / p['record'] == d), None)
        worst, v, notes = judge(d, plan, exe_t)
        tally[worst] += 1
        counts[rel(d)] = (worst, v, notes)
        L.append(f'- **{rel(d)}: {worst}**' + (f' ({plan["question"]})' if plan else ''))
        L += [f'  - {got}, {who}: {why}' for who, got, why in v if got != 'PASS']
        ok = [who for who, got, _ in v if got == 'PASS']
        if ok:
            L.append('  - PASS: ' + ', '.join(ok))
        L += [f'  - {n}' for n in notes]
    L.append(f'\n{tally["PASS"]} passed whole, {tally["FAIL"]} failed, {tally["NOT JUDGED"]} not judged.')

    rows, seen = rows_of((ROOT / GAPS).read_text(encoding='utf8')), load('seen.json') if seen is None else seen
    said, own = typed_by_tester(), owners()
    L.append('\n## The gaps, each with who has it and what comes next')
    group = {}
    for r, (what, state) in rows.items():
        q = next((s for s in seen if s['row'] == r and words_there(s['quote'], said)), None)
        st = f'seen by the tester ("{q["quote"]}")' if q else 'written, not seen' if state.startswith('written') else state.split(' ')[0].rstrip(',')
        group.setdefault(st, []).append((r, what))
    for st in sorted(group, key=lambda s: (not s.startswith('open'), not s.startswith('blocked'), s)):
        L.append(f'\n**{st}: {len(group[st])}**')
        L += [f'- {r}: {what[:150]}' + (f' [{own[r][0]}, {own[r][1]}]' if r in own else ' [NOBODY HAS THIS]') for r, what in group[st]]
    ever = set()
    for h in git('log', '--format=%h', '--since=2026-11-29', '--', GAPS).split():
        ever |= set(rows_of(git('show', f'{h}:{GAPS}', ok=False)))
    lost = sorted(r for r in ever - set(rows) if not any(s['row'] == r for s in seen))
    L.append(f'\nRows taken out of the list without the tester\'s word: {", ".join(lost) if lost else "none"}.')
    un = unreviewed(since)
    L.append(f'\n## Code nobody but its writer has read, since {since}: {len(un)} commits')
    L += [f'- {h} {s[:110]}' for h, s in un[:12]] + ([f'- and {len(un) - 12} more'] if len(un) > 12 else [])
    return '\n'.join(L) + '\n', counts


def cmd_report(a):
    text, _ = report(a.since)
    out = ROOT / a.out
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(text, encoding='utf8')
    print(text)


def cmd_known_bad(_):
    """The lead's report of 2026-11-30 05:12 said the copies' bodies match, the bomb works, the lightroot and the star work.
    What those runs were to answer is taken from what stood in the tree before them, not from here."""
    B = 'deba0f924'   # main as the runs began
    fam = re.search(r'survey\.ps1 -Families ([\w,]+) with TOTK_COOP_EN_TEST_POSE=1', git('show', f'{B}:{GAPS}'))[1].split(',')
    gd = git('show', f'{B}:tools/coop/gamedata_test.ps1')
    still = 'root-still' if '--still' in gd else ''
    saves = 'different' if 'two saves that differ in nearly everything' in gd else 'one'
    w = '2026-11-30T04:28:00'
    # (the checks as they were that night: one changed since must not change what this has to catch)
    D = DATA / 'checks' / 'known-bad'
    D.mkdir(parents=True, exist_ok=True)
    for n in ('blast_check.py', 'star_check.py', 'left_check.py', 'gamedata_check.py'):
        (D / n).write_text(git('show', f'{B}:tools/coop/{n}'), encoding='utf8')
    K = rel(D)
    plans = [{'record': 'build/pose1130', 'question': 'E22', 'kinds': fam, 'written': w, 'checks': ['tools/coop/check.py build/pose1130/Giant/A build/pose1130/Giant/B']},
             {'record': 'build/bomb1130', 'question': 'E18', 'written': w, 'checks': [f'{K}/blast_check.py build/bomb1130/A build/bomb1130/B']},
             {'record': 'build/star1130', 'question': 'W16', 'written': w, 'checks': [f'{K}/star_check.py build/star1130/A build/star1130/B']},
             {'record': 'build/root-both', 'question': 'S1', 'written': w, 'saves': saves, 'control': f'build/{still}' if still else '',
              'checks': [f'{K}/gamedata_check.py build/root-both/A build/root-both/B --lit CheckPoint086=AB --still build/root-still/A build/root-still/B']}]
    _, c = report('2026-11-30T04:28', plans, {ROOT / p['record'] for p in plans})

    def has(run, want, text):
        return any(got == want and text in f'{who}: {why}' for who, got, why in c[run][1])
    cases = [('the Lynel run failed', has('build/pose1130', 'FAIL', 'Lynel: its own runner')),
             ('the Octorok run failed', has('build/pose1130', 'FAIL', 'Octarock: its own runner')),
             ('the Octorok run\'s audit failed', has('build/pose1130', 'FAIL', 'Octarock: Links, objects, weather')),
             ('Bokoblin was planned and not run', has('build/pose1130', 'NOT JUDGED', 'Bokoblin was planned')),
             ('the ridden horse was planned and not run', has('build/pose1130', 'NOT JUDGED', 'Animals_Horse_Mount was planned')),
             ('the bodies\' run is no pass', c['build/pose1130'][0] == 'FAIL'),
             ('the bomb run failed', has('build/bomb1130', 'FAIL', 'general checker')),
             ('the bomb\'s own question passed', has('build/bomb1130', 'PASS', 'blast_check.py')),
             ('the star\'s check judged nothing', has('build/star1130', 'NOT JUDGED', 'star_check.py')),
             ('the lightroot had no control', has('build/root-both', 'NOT JUDGED', 'control run')),
             ('the lightroot had one save', has('build/root-both', 'NOT JUDGED', 'both games had one save')),
             ('the lightroot\'s check judged nothing', has('build/root-both', 'NOT JUDGED', 'gamedata_check.py')),
             ('the runs were on an older build', all(any('older build' in n for n in c[r][2]) for r in c)),
             ('a Korok run without a plan counts for nothing', any('no plan' in n for n in judge(ROOT / 'build/korok3', None, 0)[2])),
             ('a plan written after its run counts for nothing', any('after it' in n for n in judge(ROOT / 'build/korok3', {'written': '2026-12-30T00:00:00', 'checks': []}, 0)[2]))]
    # (a run whose every verdict is good is a pass, and one check's answer alone changes that)
    global one_pair, run_py
    real = one_pair, run_py
    one_pair = lambda d: [('made', 'PASS', '')]
    p0 = {'written': w, 'checks': ['tools/coop/check.py build/korok3/A build/korok3/B']}
    for rc, want in ((0, 'PASS'), (1, 'FAIL'), (2, 'NOT JUDGED'), (3, 'NOT JUDGED')):
        run_py = lambda a, rc=rc: (rc, ['made'])
        cases.append((f'a good run whose check answers {rc} is {want}', judge(ROOT / 'build/korok3', p0, 0)[0] == want))
    run_py = lambda a: (0, [])
    cases += [('a good run whose plan names no check is not judged', judge(ROOT / 'build/korok3', {'written': w, 'checks': []}, 0)[0] == 'NOT JUDGED'),
              ('a good run with a kind missing is not judged', judge(ROOT / 'build/korok3', {**p0, 'kinds': ['Nobody']}, 0)[0] == 'NOT JUDGED'),
              ('a good run with its control missing is not judged', judge(ROOT / 'build/korok3', {**p0, 'control': 'build/nowhere'}, 0)[0] == 'NOT JUDGED')]
    run_py = lambda a: (1, ['Traceback (most recent call last):', 'X'])
    cases.append(('a check that stopped on an error judged nothing', judge(ROOT / 'build/korok3', p0, 0)[0] == 'NOT JUDGED'))
    run_py = lambda a: (0, ['PASS'])
    cases += [('a check of a record that is not there is not run', judge(ROOT / 'build/korok3', {'written': w, 'checks': ['tools/coop/check.py build/korok3/X build/korok3/B']}, 0)[0] == 'NOT JUDGED'),
              ('a check that is not there is not judged', judge(ROOT / 'build/korok3', {'written': w, 'checks': ['tools/coop/nowhere.py build/korok3/A build/korok3/B']}, 0)[0] == 'NOT JUDGED'),
              ('a check of a folder with no log is not run', judge(ROOT / 'build/korok3', {'written': w, 'checks': ['tools/coop/check.py build/status build/korok3/B']}, 0)[0] == 'NOT JUDGED')]
    one_pair, run_py = real
    said = typed_by_tester()
    cases += [("the tester's own words are found", bool(words_there('the taluses are STILL different colors', said))),
              ('words typed before the build are not taken for it', not words_there('the taluses are STILL different colors', said, dt.datetime(2026, 11, 30, 5, 6).timestamp())),
              ('words the tester never typed are not found', not words_there('the molduga is fixed now, I saw it', said)),
              ("the lead's own words are not", not words_there("The copies' bodies match", said)),
              ("the lead's words to a session are not", not words_there('Merge main (47398cf07, net 57) into your branch first', said)),
              ("a session's words are not", not words_there('compiled, not seen', said))]
    r = next(iter(rows_of((ROOT / GAPS).read_text(encoding='utf8'))))
    for q, want in (('the molduga is fixed now, I saw it', False), ('the taluses are STILL different colors', True)):
        got = f'seen by the tester ("{q}")' in report('2026-11-30T04:28', plans, set(), [{'row': r, 'quote': q}])[0]
        cases.append((f'a row with words that {"were" if want else "were never"} typed is {"" if want else "not "}seen', got == want))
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
    p = sp.add_parser('seen')
    p.add_argument('row')
    p.add_argument('quote')
    p = sp.add_parser('review')
    p.add_argument('file')
    p = sp.add_parser('report')
    p.add_argument('--since', default='2026-11-30T04:28')
    p.add_argument('--out', default='build/status/report.md')
    sp.add_parser('known-bad')
    p = sp.add_parser('stop')
    p.add_argument('family')
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding='utf8')
    return {'plan': cmd_plan, 'seen': cmd_seen, 'review': cmd_review, 'report': cmd_report, 'known-bad': cmd_known_bad, 'stop': cmd_stop}[a.c](a)


if __name__ == '__main__':
    sys.exit(main())
