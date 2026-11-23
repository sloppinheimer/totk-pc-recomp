"""The King Gleeok test's judge (tools/coop/gleeok_test.ps1, docs/coop/PLAN.md "A fight's owner held steady").
Prints and judges:
  - every change of owner of the Gleeok (f337052fe9b2958d) in either game, by its cause (a stand's, by distance, by a
    blow, other); at most 4 beyond the four pauses' own;
  - each offer line's attack state: none while an attack was armed or a shot prepared or shot (under 60 frames);
  - no offer to a farther Link by distance while the owner's player was in the fight;
  - every blow sent whole by one game is taken by the other ("blow N sent whole" against "is its blow N's");
  - no FATAL; both games at 58 fps or more ("coop: perf" mean frame time).
The eye-hit stun is printed (lines naming a stun or LargeDamage), not judged.

    python tools/coop/gleeok_check.py <A totk.log> <B totk.log>
"""
import re
import sys

KEY = 'f337052fe9b2958d'


def lines(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read().replace('\x00', '').splitlines()


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    logs = {'A': lines(argv[0]), 'B': lines(argv[1])}
    fail, nj = [], []
    changes, offers = [], []  # (a first claim, 'nobody had it', is no change)
    for g, ls in logs.items():
        for x in ls:
            if f'{KEY}/' not in x:
                continue
            m = re.search(r'epoch (\d+) (taken over by this game|claimed by this game) \((.*)\)', x)
            if m and 'nobody had it' not in m.group(3):
                changes.append((g, int(m.group(1)), m.group(3)))
            if ' offered' in x:
                offers.append((g, x.split('own: ', 1)[-1]))
    stand = [c for c in changes if 'offered it' in c[2]]
    print(f'changes of owner: {len(changes)}')
    for c in changes:
        print(f'  {c[0]} epoch {c[1]}: {c[2]}')
    for g, x in offers:
        print(f'  offer in {g}: {x[:220]}')
    n_stand = sum(1 for g, x in offers if "world stands" in x)
    other = len(changes) - n_stand
    print(f'offers by a stand: {n_stand}; changes beyond them: {other}')
    if not changes:
        nj.append('the Gleeok never changed hands (no fight?)')
    if other > 4:
        fail.append(f'{other} changes beyond the pauses\' own (4 allowed)')
    for g, x in offers:
        m = re.search(r'attack armed (-?\d+) frames ago, shot prepared (-?\d+), shot (-?\d+)', x)
        if m:
            a, p, s = (int(v) for v in m.groups())
            if (0 <= a < 60) or (0 <= s < 60) or (p >= 0 and (s < 0 or p < s) and p < 300):
                fail.append(f'an offer mid-attack in {g}: {x[:160]}')
        if 'by distance' in x and "in its fight" in x and 'out of its fight' not in x:
            fail.append(f'a distance offer while its owner\'s player was in the fight, in {g}')
    # blows sent whole and taken
    for src, dst in (('A', 'B'), ('B', 'A')):
        sent = set(int(n) for x in logs[src] for n in re.findall(r'Drake_Mix f337052fe9b2958d \(hit \d+\).*blow (\d+) sent whole', x))
        taken = set(int(n) for x in logs[dst] for n in re.findall(r"blow (\d+)'s, (?:added|still)", x) if 'Drake_Mix' in x)
        taken |= set(int(n) for x in logs[dst] for n in re.findall(r"blow (\d+) took \d+ life from Enemy_Drake_Mix", x))
        lost = sorted(sent - taken)
        print(f'blows of {src} sent whole: {len(sent)}, taken by {dst}: {len(sent & taken)}' + (f', not taken {lost}' if lost else ''))
        if lost:
            fail.append(f'{len(lost)} blows of {src} not taken by its owner: {lost[:10]}')
    for g, ls in logs.items():
        st = [x for x in ls if 'Drake_Mix' in x and re.search(r'LargeDamage|Stun|Faint', x)]
        print(f'{g}: {len(st)} lines of the Gleeok in a stun or large damage')
        if any('FATAL' in x for x in ls):
            fail.append(f'FATAL in {g}')
        for x in ls:
            m = re.search(r'coop: perf: \d+ frames in 10 s: mean ([\d.]+) ms', x)
            if m and 1000 / float(m.group(1)) < 58:
                nj.append(f'{g} at {1000 / float(m.group(1)):.1f} fps')
                break
    if fail:
        print('FAIL:\n  ' + '\n  '.join(fail))
        return 1
    if nj:
        print('NOT JUDGED: ' + '; '.join(nj))
        return 1
    print('PASS')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
