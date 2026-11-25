"""What one game made that the other did not, in a finished hand-play session, by enemy family.

    .venv\\Scripts\\python.exe tools\\coop\\session_report.py [build\\sessions\\<start time>]   (the newest when left out)

A session is kept by tools\\coop\\play_two.ps1 in build\\sessions\\<start time>\\1 and \\2 (each game's check.jsonl,
totk.log, audit.jsonl). This runs the mismatch checker (tools\\coop\\check.py) on the two and prints its census section
(docs/coop/census.md: every actor made near a Link, paired with the other game's, and the effects made by one game
only), the shots and pooled actors used in one game only, and each Link against its stand-in, grouped by the enemy family that made each thing, so after every play the list of what one window had and the
other did not comes without the tester spotting it. The checker's whole report is written beside the session as
census_report.txt.
"""
import os
import re
import subprocess
import sys
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def family(name):
    """an enemy's family from its actor name: Enemy_Drake_Ice -> Drake, Enemy_Zonau_Robot_Middle -> Zonau_Robot"""
    n = re.sub(r'^Enemy_', '', name or '')
    if not n:
        return 'no maker known'
    parts = n.split('_')
    if parts[0] in ('Zonau', 'Treant', 'Golem', 'Giant', 'Lizalfos', 'Bokoblin', 'Moriblin', 'Lynel', 'Drake', 'Keese', 'Octarock', 'Assassin'):
        return '_'.join(parts[:2]) if parts[0] == 'Zonau' and len(parts) > 1 else parts[0]
    return parts[0]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    if args:
        ses = args[0]
    else:
        base = os.path.join(ROOT, 'build', 'sessions')
        stamps = sorted(d for d in os.listdir(base) if os.path.isdir(os.path.join(base, d))) if os.path.isdir(base) else []
        if not stamps:
            print('no session in build\\sessions')
            return 2
        ses = os.path.join(base, stamps[-1])
    a, b = os.path.join(ses, '1'), os.path.join(ses, '2')
    if not os.path.isdir(a) or not os.path.isdir(b):
        print(f'{ses}: no 1 and 2 folders (a session kept by play_two.ps1)')
        return 2
    # (play_two.ps1 has run the checker on the same records as the session closed and kept its report beside them,
    # check_report.txt: taken when it is newer than both games' records and has its census, so the checker does not run
    # twice, some 5 minutes on a long play; run here only for a session without it)
    kept = os.path.join(ses, 'check_report.txt')
    recs = [os.path.join(d, 'check.jsonl') for d in (a, b)]
    out = None
    if os.path.exists(kept) and all(os.path.exists(r) and os.path.getmtime(kept) >= os.path.getmtime(r) for r in recs):
        with open(kept, encoding='utf-8-sig', errors='replace') as f:
            text = f.read()
        if any(l.startswith('Census') for l in text.splitlines()):
            out = text
    if out is None:
        py = os.path.join(ROOT, '.venv', 'Scripts', 'python.exe')
        out = subprocess.run([py if os.path.exists(py) else sys.executable, os.path.join(ROOT, 'tools', 'coop', 'check.py'), a, b],
                             capture_output=True, text=True, encoding='utf-8', errors='replace').stdout
    with open(os.path.join(ses, 'census_report.txt'), 'w', encoding='utf-8') as f:
        f.write(out)
    lines = out.splitlines()

    def section(head):   # (a checker section's lines: its head's line to the next unindented one)
        i = next((k for k, l in enumerate(lines) if l.startswith(head)), None)
        if i is None:
            return None
        sec = []
        for l in lines[i + 1:]:
            if not l.startswith('  '):
                break
            sec.append(l.strip())
        return sec
    sect = section('Census')
    if sect is None:
        print(f'{ses}: the checker printed no census (see census_report.txt there)')
        return 1
    uses, players = section('Uses of pooled actors') or [], section('Players') or []
    groups, rest = defaultdict(list), []
    for l in sect:
        m = re.search(r'first from (\S+)', l) or re.search(r' on (Enemy_\S+) ', l)
        if m and (l.startswith('Enemy_') or ' made in game ' in l or ' times in game ' in l):
            groups[family(m.group(1))].append(l)
        elif ' times in game ' in l:
            groups['no maker known'].append(l)
        else:
            rest.append(l)
    # (check.py's verdict first, with its FAIL lines: the census below is one of its sections, and a play whose copies
    # stood in the wrong place or died wrongly showed nothing of it here before; research enemy R77 4)
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import session_findings
    word, fails, nj = session_findings.verdict(out)
    print(f'Session {os.path.basename(ses.rstrip(os.sep))}: {session_findings.verdict_line(out)}')
    for f in fails:
        print(f'  {f}')
    print(f'Session {os.path.basename(ses.rstrip(os.sep))}: what one game made that the other did not, by family (game 1 = A, game 2 = B)')
    for fam in sorted(groups, key=lambda k: (k == 'no maker known', k)):
        print(f'{fam}:')
        for l in groups[fam]:
            print(f'  {l}')
    if not groups:
        print('  nothing unpaired')
    for l in rest:
        print(l)
    # (the shots and impacts woken in one game only: the King Gleeok's rain is a pool's, made at the load; and each Link
    # against its stand-in: docs/coop/census.md)
    print('Shots and impacts used in one game only (each shoot and each wake of a pooled actor):')
    for l in uses or ['(no section)']:
        print(f'  {l}')
    print('Each Link against its stand-in in the other game:')
    for l in players or ['(no section)']:
        print(f'  {l}')
    print(f"(the checker's whole report: {os.path.join(ses, 'census_report.txt')})")
    # (the same misses as rows for the builders, each with an owner guess, in build\session-findings-<start time>.md:
    # tools\coop\session_findings.py; play_two.ps1 runs this report as a session closes, so nobody has to start it)
    # (and each feature new since net 48: acted, refused or failed, or never reached, by its own count lines)
    import session_features
    print('\n'.join(session_features.table(ses)))
    _, line = session_findings.run(ses)
    print(line)
    return {'PASS': 0, 'FAIL': 1, 'NOT JUDGED': 2}.get(word, 2)   # (check.py's verdict, as run_pair.ps1 exits)


if __name__ == '__main__':
    sys.exit(main())
