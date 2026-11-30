"""Does any animal stand under another animal's key? python tools/coop/spawnkey_check.py <game A's record> <game B's>

The spawn sync names an animal made at run time by a key and sends it once. A new animal at a freed animal's address that
keeps the old one's key is never sent: the other game has none, or the old one's entry. Fails on each make of an animal
(check.jsonl "mk", not by the spawn sync) that is listed within 2.5 s under a key which the same game sent for an actor
over 15 m away ("made here at x y z: sent"), never sent for this place, and that was listed nowhere near it in the 3 s
before. A fox made again at its own place cannot be told from its own key by this, and is not judged.
Exit 0 none, 1 some, 2 nothing to judge (no animal's make under a key this game sent)."""
import os
import re
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
dirs = sys.argv[1:3]
sys.argv = ['check.py']
import check  # noqa: E402

FAR, NEAR = 15.0, 30.0
judged = bad = 0
for g, d in enumerate(dirs):
    mk, _, _, _, listed = check.census_lines(d)
    sent = {}   # key -> the places this game sent it for
    said = 0
    with open(check.logf(d, 'totk.log'), encoding='utf-8', errors='replace') as f:
        for line in f:
            if 'stood: not that one' in line:
                said += 1
            m = re.search(r'spawn sync: Animal_\w+ ([0-9a-f]{8}) made here at (\S+) (\S+) (\S+): sent', line)
            if m:
                sent.setdefault(m[1], []).append([float(m[k]) for k in (2, 3, 4)])
    for r in mk:
        if not r['n'].startswith('Animal_') or r.get('by') == 'spawn':
            continue
        p = r.get('p0') or r['p']
        c = [(check.dist(q, p), i) for i, (n, ts) in listed.items() if n == r['n'] and i[0] == 'r' for t, q in ts if 0 <= t - r['t'] <= 2.5]
        if not c or min(c)[0] > FAR:
            continue
        i = min(c)[1]
        if i[-8:] not in sent:
            continue
        judged += 1
        if min(check.hdist(x, p) for x in sent[i[-8:]]) <= FAR or any(-3 <= t - r['t'] < 0 and check.dist(q, p) < NEAR for t, q in listed[i][1]):
            continue
        bad += 1
        print(f'  game {"AB"[g]}: {r["n"]} made at {r["t"]:.1f} at {p[0]:.0f} {p[1]:.0f} {p[2]:.0f} (address {r["id"]}) stands under {i[-8:]}, '
              f'sent for one {min(check.hdist(x, p) for x in sent[i[-8:]]):.0f} m off: the other game was never sent this one')
    print(f'  game {"AB"[g]}: {len(sent)} animals\' keys sent; told apart by its id at an address ("not that one"): {said} lines')
print(f'{"FAIL" if bad else "PASS" if judged else "NOT JUDGED"}: {bad} of {judged} animals made here under a key this game sent stand under another\'s')
sys.exit(1 if bad else 0 if judged else 2)
