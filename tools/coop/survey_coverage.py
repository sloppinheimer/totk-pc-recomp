"""The enemy kinds no survey place covers (docs/coop/survey-coverage.md says why each is left out).

    .venv\\Scripts\\python tools\\coop\\survey_coverage.py <romfs dir>

Every Enemy_* actor pack in the romfs is matched against the families of tools/coop/survey_places.ps1, by
tour_precheck.py own (a name, or a trailing wildcard or counted name as a prefix). Shrine_Enter is left out of the
match: its names are Enemy_*, every enemy. Prints one line per pack no family matches: its name, how many times the
map's Banc files place it, and in which of their folders."""
import sys
from collections import Counter, defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent)); sys.path.insert(0, str(HERE))
from coop_mode_keys import RomFS   # noqa: E402
import record   # noqa: E402
import tour_precheck as tp   # noqa: E402


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    rom = RomFS(Path(sys.argv[1]))
    packs = sorted(p[len('Pack/Actor/'):-len('.pack.zs')] for p in rom.files if p.startswith('Pack/Actor/Enemy_') and p.endswith('.pack.zs'))
    tests = [tp.own(x) for f, x in tp.places(HERE / 'survey_places.ps1').items() if f != 'Shrine_Enter']
    banc = tp.banc_enemies(rom, Path(record.main_checkout()) / 'build' / 'tour_precheck_banc.tsv')
    placed, where = Counter(n for n, *_ in banc), defaultdict(set)
    for n, _, _, f in banc:
        where[n].add(f.split('/')[1])
    out = [a for a in packs if not any(t(a) for t in tests)]
    print('%d Enemy_ packs; %d covered by no family' % (len(packs), len(out)))
    for a in out:
        print('%s\t%d\t%s' % (a, placed.get(a, 0), ','.join(sorted(where.get(a, ())))))


if __name__ == '__main__':
    main()
