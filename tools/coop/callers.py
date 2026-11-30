"""Which functions of the lifted code call main+0x<offset>, or name it: Ghidra's list alone leaves some out (2026-11-30: it has
main+0xb008e8's callers without main+0x2a1ba4, the one that was a fault's cause).

    python tools/coop/callers.py b008e8 [more offsets]

Reads generated/v143. A call in the text of a function is found whatever Ghidra made of it. A call through a pointer (a vtable,
a table of functions) is in no text: the line "taken as a pointer" says where the address stands in the code; a vtable in the
data is not looked at.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2] / 'generated' / 'v143'
HEAD = re.compile(r'^void (f_[0-9a-f]+)\(Cpu \*c\) \{|FN_ENTER\(0x([0-9a-f]+)ull\)')


def main():
    sys.stdout.reconfigure(encoding='utf8')
    want = {int(a, 16): set() for a in sys.argv[1:]}
    if not want:
        print(__doc__)
        return 2
    names = {f'f_{0x7000000000 + a:x}': a for a in want}
    ptr = {a: set() for a in want}
    n = 0
    for f in sorted(ROOT.glob('*/*.c')):
        t = f.read_text(encoding='utf8', errors='replace')
        n += 1
        if not any(k in t for k in names) and not any(f'0x{0x7000000000 + a:x}ull' in t for a in want):
            continue
        cur = '?'
        for ln in t.splitlines():
            m = HEAD.match(ln) or re.search(r'FN_ENTER\(0x([0-9a-f]+)ull\)', ln)
            if m:
                cur = int(m.group(1)[2:] if m.group(1) and m.group(1).startswith('f_') else (m.group(m.lastindex)), 16) - 0x7000000000
            for k, a in names.items():
                if k in ln:
                    if re.search(re.escape(k) + r'\(c\)', ln) and cur != a:
                        want[a].add(cur)
            for a in want:
                if f'0x{0x7000000000 + a:x}ull' in ln and 'FN_ENTER' not in ln and cur != a:
                    ptr[a].add(cur)
    for a, c in want.items():
        print(f'main+0x{a:x}: {len(c)} calling functions in {n} files: ' + ' '.join(f'{x:x}' if isinstance(x, int) else x for x in sorted(c, key=str)))
        if ptr[a]:
            print('  named as an address in: ' + ' '.join(f'{x:x}' if isinstance(x, int) else x for x in sorted(ptr[a], key=str)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
