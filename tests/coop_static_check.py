"""Static checks of the co-op runtime that need no game (docs/coop/README.md, rule 7 and the review of 2026-11-17).

    python tests/coop_static_check.py

1. Every reader of the transport's inbox (runtime/coop_msg.h COOP_MSG_*) is opened somewhere (coop_msg_open): an
   unopened reader's messages are taken and dropped by the other reader, which is how the entity sync lost every
   reliable message once the enemy sync was on by default.
2. Every hooked address in runtime/coop_hooks.h is main+offset written as 0x70 and eight hex digits, and none is listed
   twice (an extra digit never matches; three hooks were dead that way), and some co-op code names it.
3. Each test setting (TOTK_COOP_TEST_*, EN_TEST_*, ELEM_TEST_*) the runtime reads is set by a script in tools/coop (rule 6), apart from a known list.
4. No co-op function calls rt_call without keeping the caller's registers: rt_call sets x0..x(n-1), leaves its answer in
   x0 and restores only x30 and pc, so a hook that called it and then let the original run gave the original its
   arguments overwritten (the lead's review, 2026-11-25). Each rt_call( in runtime/coop_*.c is in a function that copies
   c->x away before it and back after it (memcpy(..., c->x / memcpy(c->x, ...); coop_guest_call and coop_guest_call6
   (runtime/coop_game.c) do so for their callers.
5. Every message type a co-op file sends has a reader: a reliable one is handled by the reader coop_msg.c routes it
   to, an unreliable (latest-only) one is read by coop_ctr_latest or coop_ctr_slot_next; each miss with its file, line
   and type. A type sent with its flags in a variable is noted, not checked.
6. Every count line tools/coop/session_features.py reads (a play session's "new features" table) is still an rt_log
   format in runtime/*.c, word for word, with as many field specs as conversions: a changed count line is fixed in its
   FEATURES entry there, or the morning's table reads that feature as never reached.
7. The net version is one number in the game and the relay script.
8. Every TOTK_COOP_* setting that is off when nothing sets it (test settings apart) is named in docs/coop/PLAN.md "Left
   off", and no row there names one that is on: a fix left off is not forgotten (the tester, 2026-11-30).
9. No co-op file reads a TOTK_COOP_* setting that tests/coop_settings.txt does not have (test and log settings apart): a
   fix is on, with no setting (the tester, 2026-11-30). A name there that nothing reads any more fails too.
10. Every row of PLAN.md "Known gaps" has an owner and a next step in tests/coop_owners.txt, and nothing open stands elsewhere
   in PLAN.md: a gap with nobody on it is forgotten (the tester, 2026-11-30).
11. The relay script speaks the game's protocol. 12. Every EnCell field is reset when its cell starts again for a new
   actor (coop_enemy.c en_cell_fresh) or listed as kept across actors in tests/coop_cell_kept.txt.
Exit 1 when any check fails.
"""
import re
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
rt = root / 'runtime'
fail = 0

src = {p: p.read_text(encoding='utf-8', errors='replace') for p in list(rt.glob('coop_*.c')) + list((rt / 'ui').glob('coop_*.cpp'))}

readers = re.findall(r'\b(COOP_MSG_[A-Z]+)\b', (rt / 'coop_msg.h').read_text(encoding='utf-8'))
readers = sorted({r for r in readers if r != 'COOP_MSG_READERS'})
for r in readers:
    if not any(re.search(r'coop_msg_open\(\s*' + r + r'\s*\)', s) for s in src.values()):
        print(f'FAIL reader {r} is never opened (coop_msg_open)')
        fail = 1
print(f'readers: {len(readers)} checked')

hooks = (rt / 'coop_hooks.h').read_text(encoding='utf-8')
addrs = re.findall(r'\(a\) == (0x[0-9a-fA-F]+)ull', hooks)
bad = [a for a in addrs if not re.fullmatch(r'0x70[0-9a-f]{8}', a)]
dups = sorted({a for a in addrs if addrs.count(a) > 1})
for a in bad:
    print(f'FAIL hook address {a} is not 0x70 and eight hex digits (main+0 to main+0xffffffff)')
for a in dups:
    print(f'FAIL hook address {a} is listed twice')
fail |= bool(bad or dups)
# ... and each is named by some co-op code outside comments (its offset, or a #define of it): a hook with no handler
# costs a call into coop_hook at every entry of a game function and does nothing (two were, in 2026-12).
code_all = re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', '', '\n'.join(
    p.read_text(encoding='utf-8') for p in sorted(rt.glob('coop_*.[ch]')) if p.name != 'coop_hooks.h'), flags=re.S).lower()
named = {int(v, 16) for v in re.findall(r'(?<![\w.])(0x[0-9a-f]+)(?![\w.])', code_all)}
for a in addrs:
    if int(a, 16) - 0x7000000000 not in named:
        print(f'FAIL hook address {a} (main+{int(a, 16) - 0x7000000000:#x}) has no handler: no co-op code names it')
        fail = 1
print(f'hook addresses: {len(addrs)} checked')

nrt = 0
for p, s in src.items():
    lines = s.split('\n')
    for i, l in enumerate(lines):
        if 'rt_call(' not in l or l.lstrip().startswith('//') or re.match(r'\s*uint64_t rt_call\(', l):
            continue
        j = i
        while j > 0 and not re.match(r'^[A-Za-z].*\)\s*\{\s*$', lines[j]):
            j -= 1
        k = i
        while k < len(lines) - 1 and lines[k] != '}':
            k += 1
        before, after = '\n'.join(lines[j:i + 1]), '\n'.join(lines[i:k + 1])
        nrt += 1
        if not (re.search(r'memcpy\(\s*\w+\s*,\s*c->x\s*,', before) and re.search(r'memcpy\(\s*c->x\s*,', after)):
            print(f"FAIL {p.name}:{i + 1}: rt_call without the caller's registers kept around it (use coop_guest_call, or save c->x)")
            fail = 1
print(f'rt_call sites in co-op code: {nrt} checked')

read = set()
for s in src.values():   # (every test setting: TOTK_COOP_TEST_*, and the enemy and element syncs' TOTK_COOP_EN_TEST_*, ELEM_TEST_*)
    read |= set(re.findall(r'cfg_get\("(TOTK_COOP_(?:[A-Z]+_)?TEST_[A-Z0-9_]+)"\)', s))
scripts = ''.join(p.read_text(encoding='utf-8', errors='replace') for p in (root / 'tools' / 'coop').iterdir() if p.is_file())
# (an input script names the settings its run takes in its header, so a name anywhere in tools/coop counts as set)
unset = sorted(n for n in read if not re.search(re.escape(n) + r'(?![A-Z0-9_])', scripts))
# Settings no script sets that wait for the tester's decision (the 13 TOTK_COOP_TEST_* of 2026-12-10 were removed; these
# were outside the check's prefix until 2026-12-11)
UNSCRIPTED = {f'TOTK_COOP_ELEM_TEST_{n}' for n in 'CONTACTS DEAF ENEMY IGNITE LINK LOG STRIKE THING'.split()} | \
    {f'TOTK_COOP_EN_TEST_{n}' for n in ('BLIND BLOW_WAIT COND_OFF EYE GMC GRASS_DROP HAND_STRUCK KEYDROP OFFER_HELD OFFER_HOLD '
                                         'OFFER_IN OUTCOME POSEROOT REBUILD SHADOW SHOTS').split()}
for name in unset:
    if name not in UNSCRIPTED:
        print(f'FAIL {name} is read by the runtime and set by no script in tools/coop (rule 6)')
        fail = 1
for name in sorted(UNSCRIPTED - set(unset)):
    print(f'FAIL {name} is in UNSCRIPTED but a script sets it now, or nothing reads it: take it off the list')
    fail = 1
print(f'test settings read: {len(read)}; set by no script in tools/coop: {len(unset)}')

# ---- 4. Every message type a co-op file sends has a reader ------------------------------------------------------------
# A reliable type goes to the reader coop_msg.c reader_of routes it to (the enemy sync's for the types in ENM_ALL,
# coop_enm.h; the entity sync's for every other), and must be handled there: a case or a comparison of that type in a
# function its reader reaches with the message (from take_msg in coop_enemy.c, from own_receive in coop_ent_own.c,
# through every function that takes a CoopCtrMsg). An unreliable type is kept only as the latest per (sender, type, key)
# and must be read somewhere by coop_ctr_latest or coop_ctr_slot_next with that type. Twice on 2026-11-25 a type was sent
# that nothing read: ENM_KOROK (113), reliable and routed to the entity reader, which had no case for it, and ENM_SAGE's
# states, unreliable into latest-only slots nothing polled.
def c_strip(s):
    """the source with comments and string literals blanked (their length kept, so offsets and lines stay)"""
    def blank(m):
        return re.sub(r'[^\n]', ' ', m.group(0))
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])\'', blank, s, flags=re.S)


def split_args(s, i):
    """the arguments of the call whose '(' is at s[i], and the index past its ')'"""
    depth, start, out, k = 0, i + 1, [], i
    while k < len(s):
        ch = s[k]
        if ch in '([{':
            depth += 1
        elif ch in ')]}':
            depth -= 1
            if depth == 0:
                out.append(s[start:k].strip())
                return out, k + 1
        elif ch == ',' and depth == 1:
            out.append(s[start:k].strip())
            start = k + 1
        k += 1
    return out, k


code = {p: c_strip(s) for p, s in src.items()}
funcs = []   # (name, file, params, body start, body end): every definition, as a static name can be in several files
sigs, defs = {}, set()   # name -> its parameter list's text; (file, offset) of each definition's name
for p, s in code.items():
    for m in re.finditer(r'^[A-Za-z_][\w \t\*]*?\b([A-Za-z_]\w*)\s*\(([^;{}()]*(?:\([^()]*\)[^;{}()]*)*)\)\s*\{', s, re.M):
        name = m.group(1)
        if name in ('if', 'for', 'while', 'switch', 'return', 'sizeof'):
            continue
        depth, k = 0, m.end() - 1
        while k < len(s):
            depth += {'{': 1, '}': -1}.get(s[k], 0)
            if depth == 0:
                break
            k += 1
        sigs[name] = sigs.get(name, '') + m.group(2)
        defs.add((p, m.start(1)))
        params = [re.findall(r'([A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*$', a.strip()) for a in m.group(2).split(',')]
        funcs.append((name, p, [x[0] if x else '' for x in params], m.end(), k))


def line_of(p, at):
    return code[p].count('\n', 0, at) + 1


# The primitive senders and readers: (type's argument, flags' argument or a fixed reliability)
send_prim = {'coop_ctr_send': (1, 2), 'en_send': (1, 'reliable'), 'en_send_all': (0, 'reliable')}
read_prim = {'coop_ctr_latest': 1, 'coop_ctr_slot_next': 0}
TYPE_RE = re.compile(r'^[A-Z][A-Z0-9_]*$')


def calls(name, text):
    for m in re.finditer(r'\b' + name + r'\s*\(', text):
        yield m.start(), split_args(text, m.end() - 1)[0]


# Wrappers: a function that hands one of its own parameters on as a sender's or reader's type is a sender or reader
# itself (own_send_to, send_all, send_pages, the readers of a paged list)
changed = True
while changed:
    changed = False
    for name, p, params, b0, b1 in funcs:
        body = code[p][b0:b1]
        for prim, (ti, fi) in list(send_prim.items()):
            if name == prim or name in send_prim:
                continue
            for _, a in calls(prim, body):
                if len(a) > ti and a[ti] in params:
                    f = fi if not isinstance(fi, int) else (params.index(a[fi]) if len(a) > fi and a[fi] in params
                                                           else ('reliable' if len(a) > fi and 'COOP_CTR_RELIABLE' in a[fi] else 'unreliable'))
                    send_prim[name] = (params.index(a[ti]), f)
                    changed = True
                    break
        for prim, ti in list(read_prim.items()):
            if name == prim or name in read_prim:
                continue
            for _, a in calls(prim, body):
                if len(a) > ti and a[ti] in params:
                    read_prim[name] = params.index(a[ti])
                    changed = True
                    break

sends, unknown = [], []   # (file, line, type, reliable)
for p, s in code.items():
    for name, (ti, fi) in send_prim.items():
        for at, a in calls(name, s):
            if (p, at) in defs:
                continue   # (its definition, not a call)
            if len(a) <= ti or not TYPE_RE.match(a[ti]):
                continue   # (a type in a variable: its wrapper's callers are the sends)
            if fi == 'reliable':
                rel = True
            elif fi == 'unreliable':
                rel = False
            elif isinstance(fi, int) and len(a) > fi:
                rel = True if 'COOP_CTR_RELIABLE' in a[fi] else (False if re.match(r'^(0|COOP_CTR_[A-Z_| ]+)$', a[fi]) else None)
            else:
                rel = None
            (sends if rel is not None else unknown).append((p, line_of(p, at), a[ti], rel))

latest = set()
for p, s in code.items():
    for name, ti in read_prim.items():
        for at, a in calls(name, s):
            if len(a) > ti and TYPE_RE.match(a[ti]):
                latest.add(a[ti])

enm_all = set(re.findall(r'X\((ENM_\w+)\)', re.search(r'#define ENM_ALL\(X\)(?:[^\n]*\\\n)*[^\n]*', (rt / 'coop_enm.h').read_text(encoding='utf-8')).group(0)))


def reached(start):
    """the functions a reader reaches with a message: from its dispatcher, every called function taking a CoopCtrMsg"""
    takes = {n for n, sg in sigs.items() if 'CoopCtrMsg' in sg}
    seen, todo = set(), [start]
    while todo:
        f = todo.pop()
        if f in seen:
            continue
        seen.add(f)
        for name, p, _, b0, b1 in funcs:
            if name == f:
                body = code[p][b0:b1]
                for g in re.findall(r'\b([A-Za-z_]\w*)\s*\(', body):
                    if g in takes and g not in seen:
                        todo.append(g)
                # (and a function handed the message's type, as coop_enemy_fx.c hands coop_linkfx_msg m->type)
                for c in re.finditer(r'\b([A-Za-z_]\w*)\s*\(', body):
                    g = c.group(1)
                    if g in seen or g in ('if', 'switch', 'while', 'for', 'return', 'sizeof'):
                        continue
                    if any(re.search(r'\b\w+->type\b', x) for x in split_args(body, c.end() - 1)[0]):
                        todo.append(g)
    return seen


handled = {}
for rdr, start in (('enemy', 'take_msg'), ('entity', 'own_receive')):
    hs, reached_set = set(), reached(start)
    for name, p, _, b0, b1 in funcs:
        if name not in reached_set:
            continue
        body = code[p][b0:b1]
        hs |= set(re.findall(r'\bcase\s+([A-Z][A-Z0-9_]*)\s*:', body))
        hs |= set(re.findall(r'[!=]=\s*([A-Z][A-Z0-9_]*)\b', body)) | set(re.findall(r'\b([A-Z][A-Z0-9_]*)\s*[!=]=', body))   # (a handler's own test, if (m->type != ENM_PLAY) return 0, counts)
    handled[rdr] = hs
    if not any(n == start for n, *_ in funcs):
        print(f'FAIL message readers: the dispatcher {start} was not found (this check reads the readers from it)')
        fail = 1

bad_msgs = []
for p, ln, t, rel in sorted(sends, key=lambda x: (x[0].name, x[1])):
    where = f'{p.relative_to(root).as_posix()}:{ln}'
    if t.startswith('COOP_CTR_'):
        continue   # (the transport's own: coop_ctr.c)
    if rel:
        to = 'enemy' if t in enm_all else 'entity'
        other = 'entity' if to == 'enemy' else 'enemy'
        if t not in handled[to]:
            why = (f'routed to the {to} reader, which has no case for it; the {other} reader handles it'
                   if t in handled[other] else f'routed to the {to} reader, and no reader handles it')
            if t.startswith('ENM_') and t not in enm_all:
                why += ' (it is not in ENM_ALL)'
            bad_msgs.append(f'FAIL {where}: {t} sent reliable: {why}')
    elif t not in latest:
        bad_msgs.append(f'FAIL {where}: {t} sent unreliable (latest-only), and nothing reads it with coop_ctr_latest or coop_ctr_slot_next')
for l in dict.fromkeys(bad_msgs):
    print(l)
fail |= bool(bad_msgs)
for p, ln, t, _ in unknown:
    print(f'note {p.relative_to(root).as_posix()}:{ln}: {t} sent with flags in a variable: not checked')
print(f'message types: {len({t for _, _, t, _ in sends})} sent at {len(sends)} places checked '
      f'({len(send_prim)} senders, {len(read_prim)} latest-only readers; the enemy reader handles {len(handled["enemy"])} types, '
      f'the entity reader {len(handled["entity"])})')

# 6: the session table's count lines
sys.path.insert(0, str(root / 'tools' / 'coop'))
import session_features
try:
    bad_fmt = session_features.check_formats()
except ValueError as ex:   # (an entry whose field specs do not match its conversions)
    bad_fmt = [('(field count)', str(ex))]
for name, fmt in bad_fmt:
    print(f'FAIL session_features.py, {name}: not an rt_log format in runtime/*.c: {fmt[:100]}')
fail |= bool(bad_fmt)
print(f'session table count lines: {sum(len(f) for _, _, f in session_features.FEATURES)} formats of '
      f'{len(session_features.FEATURES)} features checked')

# 7: the net version: the game's COOP_NET_VERSION and the relay script's VERSION are one number (a branch that raised the
# game's alone left its pair unable to join: build/zstuck-drop/Zombie_D, void, 2026-11-26)
gv = re.search(r'#define\s+COOP_NET_VERSION\s+(\d+)', (root / 'runtime' / 'coop_net.h').read_text(encoding='utf-8'))
rv = re.search(r"MAGIC,\s*VERSION\s*=\s*b'TKCO',\s*(\d+)", (root / 'server' / 'coop_relay.py').read_text(encoding='utf-8'))
if not gv or not rv:
    print('FAIL net version: COOP_NET_VERSION (runtime/coop_net.h) or the relay\'s VERSION (server/coop_relay.py) not found')
    fail = True
elif gv.group(1) != rv.group(1):
    print(f'FAIL net version: the game\'s COOP_NET_VERSION is {gv.group(1)}, the relay script\'s VERSION {rv.group(1)}: raise both')
    fail = True
else:
    print(f'net version: {gv.group(1)} in the game and the relay script')
# 8: the settings left off. Off when nothing sets it: the first test after the read is "set and 1" (or "set and not 0");
# "!(set and 0)" is on. One read in another way (a number, a list, a name) is not judged here; a variable named off is
# the other way round.
OFF_PATS = ((r"=\s*!\s*\(?\s*\w+\s*&&\s*\*\w+\s*==\s*'[01]'", 0), (r'=\s*!\s*\(\s*\w+\s*&&\s*!strcmp\(', 0), (r"\boff\s*=\s*\w+\s*&&", 0),
            (r"=\s*\w+\s*&&\s*\*\w+\s*==\s*'0'", 0), (r"=\s*\w+\s*&&\s*\*\w+\s*==\s*'1'", 1),
            (r"=\s*\w+\s*&&\s*\*\w+\s*(?:&&\s*\*\w+\s*)?!=\s*'0'", 1))


def off_by_default(c):
    c = re.split(r'\n\s*\n', c)[0]
    found = [(m.start(), v) for pat, v in OFF_PATS for m in [re.search(pat, c)] if m]
    return bool(found) and min(found)[1] == 1


off = set()
for s in src.values():
    for m in re.finditer(r'\(\s*"(TOTK_COOP_[A-Z0-9_]+)"', s):
        if not re.search(r'TEST|FAKE|TRACE|_LOG$|DEBUG|RECORD|PROF|BENCH|WATCH$', m.group(1)) and off_by_default(s[m.end():m.end() + 260]):
            off.add(m.group(1))
m = re.search(r'^## Left off\s*$(.*?)^## ', (root / 'docs' / 'coop' / 'PLAN.md').read_text(encoding='utf-8'), re.M | re.S)
left = m.group(1) if m else ''
named = set(re.findall(r'TOTK_COOP_[A-Z0-9_]+', left))
for n in sorted(off - named):
    print(f'FAIL left off: {n} is off when nothing sets it and is not in PLAN.md "Left off"')
    fail = True
for n in sorted(named - off):
    print(f'FAIL left off: {n} is named in PLAN.md "Left off" and is not off in the code')
    fail = True
print(f'settings left off: {len(off)}, {len(off & named)} of them in PLAN.md "Left off"')
# 9: no new settings
SKIP = r'TOTK_COOP_(?:\w*TEST\w*|\w*FAKE\w*|\w*TRACE\w*|\w*_LOG|DEBUG|RECORD|\w*PROF\w*|BENCH|WATCH)$'
have = {n for s in src.values() for n in re.findall(r'"(TOTK_COOP_[A-Z0-9_]+)"', s) if not re.match(SKIP, n)}
known = {l.strip() for l in (root / 'tests' / 'coop_settings.txt').read_text(encoding='utf-8').splitlines() if l.startswith('TOTK_')}
for n in sorted(have - known):
    print(f'FAIL setting: {n} is new: a fix is on, with no setting (docs/coop/PLAN.md, Decisions 2026-11-30)')
    fail = True
for n in sorted(known - have):
    print(f'FAIL setting: {n} is read nowhere any more: take it out of tests/coop_settings.txt')
    fail = True
print(f'settings: {len(have)} read, none of them new' if have <= known else f'settings: {len(have)} read')
# 10: every gap has an owner and a next step, and none stands outside the gaps
plan = (root / 'docs' / 'coop' / 'PLAN.md').read_text(encoding='utf-8')
gaps = plan[plan.index('## Known gaps'):plan.index('## Left off')]
rows = re.findall(r'^\| ([A-Z]+\d+) \|', gaps, re.M)
own = dict(re.findall(r'^([A-Z]+\d+) \| \S+ \| ((?:do|play|ask|run): \S.*)$', (root / 'tests' / 'coop_owners.txt').read_text(encoding='utf-8'), re.M))
for r in rows:
    if r not in own:
        print(f'FAIL gap: {r} has no owner and next step in tests/coop_owners.txt (row | owner | do: / play: / ask: / run: what)')
        fail = True
for r in sorted(set(own) - set(rows)):
    print(f'FAIL gap: {r} is in tests/coop_owners.txt and not in PLAN.md "Known gaps"')
    fail = True
for r in sorted(r for r in set(rows) if rows.count(r) > 1):
    print(f'FAIL gap: {r} is there twice')
    fail = True
for ln in (plan[:plan.index('## Known gaps')] + plan[plan.index('## Left off'):]).splitlines():
    if re.search(r'^## Open|\b[Pp]arked\b(?! as not working)|(?<!\w)(?:Open|Left|Missing|Not covered): ', ln):
        print(f'FAIL gap: something open outside Known gaps, where nobody works from it: {ln.strip()[:100]}')
        fail = True
print(f'gaps: {len(rows)} rows, {sum(r in own for r in rows)} with an owner and a next step')
# 11: the Python relay speaks the game's protocol (the version: check above): packet kinds, silence and player limit as coop_net.h says
neth = (root / 'runtime' / 'coop_net.h').read_text(encoding='utf-8')
relay = (root / 'server' / 'coop_relay.py').read_text(encoding='utf-8')
want = {k: int(v) for k, v in re.findall(r'COOP_PKT_(\w+) = (\d+)', neth)}
want['MAX_PLAYERS'] = int(re.search(r'#define COOP_MAX_PLAYERS (\d+)', neth).group(1))
silence = int(re.search(r'#define COOP_RELAY_SILENCE_NS (\d+)ull', neth).group(1)) / 1e9
names, values = re.search(r'^HELLO, ([A-Z, ]+) = ([\d, ]+)$', relay, re.M).groups()
have = dict(zip(['HELLO'] + names.split(', '), map(int, values.split(', '))))
mp, to = re.search(r'^MAX_PLAYERS, TIMEOUT = (\d+), ([\d.]+)$', relay, re.M).groups()
have['MAX_PLAYERS'] = int(mp)
for k, v in want.items():
    if k != 'HEADER' and have.get(k) != v:
        print(f'FAIL relay: server/coop_relay.py {k} is {have.get(k)}, coop_net.h says {v}')
        fail = True
if float(to) != silence:
    print(f'FAIL relay: server/coop_relay.py TIMEOUT is {to}, coop_net.h COOP_RELAY_SILENCE_NS says {silence}')
    fail = True
print(f'relay: {len(want) - 1} protocol values the same in server/coop_relay.py')
# ... and the port: coop_net.h COOP_PORT, the relay's default and every port the Co-op tab's texts name
port = int(re.search(r'#define COOP_PORT (\d+)', neth).group(1))
rport = int(re.search(r"add_argument\('--port', type=int, default=(\d+)\)", relay).group(1))
if rport != port:
    print(f'FAIL relay: server/coop_relay.py --port defaults to {rport}, coop_net.h COOP_PORT is {port}')
    fail = True
for t in sorted(rt.glob('coop_text_*.inc')):
    for p in sorted(set(re.findall(r'(?<![\d.])(4\d{4})(?![\d.])', t.read_text(encoding='utf-8'))) - {str(port)}):
        print(f'FAIL port: {t.name} names port {p}, coop_net.h COOP_PORT is {port}')
        fail = True
# the checker's mirrors of the game's distances (tools/coop/check.py), each beside the C value it copies
chk = (root / 'tools' / 'coop' / 'check.py').read_text(encoding='utf-8')
bm = (root / 'tools' / 'coop' / 'behaviour_matrix.py').read_text(encoding='utf-8')
for py, cfile, cname, src, scale in (('TRAVEL_M', 'coop_notices.c', 'TRAVEL_JUMP_M', chk, 1), ('FRAME_NEAR', 'coop_check.c', 'CHECK_NEAR', chk, 1),
                                     ('PERF_S', 'coop_enemy_act_test.c', 'PERF_US', bm, 1e6)):
    pv = float(re.search(r'^%s = ([\d.]+)' % py, src, re.M).group(1))
    cv = float(re.search(r'#define %s ([\d.]+)f?' % cname, (rt / cfile).read_text(encoding='utf-8')).group(1)) / scale
    if pv != cv:
        print(f'FAIL mirror: tools/coop {py} is {pv}, {cfile} {cname} gives {cv}')
        fail = True
# 12: every EnCell field is set when its cell starts again for a new actor (coop_enemy.c en_cell_fresh and the
# en_<file>_cell_fresh resets it calls), or listed in
# tests/coop_cell_kept.txt as kept across actors: a field added to the cell and to neither carried one actor's state
# into the next actor at that address (coop_enemy.c map_touch's comments name three such bugs).
def cell_fields():
    h = (rt / 'coop_enemy.h').read_text(encoding='utf-8')
    body = h[h.index('\n', h.rindex('typedef struct {', 0, h.index('} EnCell;'))):h.index('} EnCell;')]
    body = re.sub(r'//[^\n]*', '', body)
    body = re.sub(r'\{[^{}]*\}', '', body)
    out = set()
    for d in body.split(';'):
        d = re.sub(r'\[[^\]]*\]', '', d.strip())
        if not d or d.startswith('#'):
            continue
        parts = d.split(',')
        out.add(parts[0].split()[-1].lstrip('*'))
        out |= {p.split('=')[0].strip().lstrip('*') for p in parts[1:] if re.fullmatch(r'\s*\**\w+\s*', p.split('=')[0])}
    return out
en_c = (rt / 'coop_enemy.c').read_text(encoding='utf-8')
fresh = re.search(r'^static void en_cell_fresh\(EnCell \*m[^)]*\) \{\n.*?^\}', en_c, re.S | re.M).group()
# (and the feature files' own resets it calls: en_<file>_cell_fresh(m), each in its coop_enemy_*.c)
for fn in re.findall(r'\b(en_\w+_cell_fresh)\(m\)', fresh):
    for p in rt.glob('coop_enemy_*.c'):
        d = re.search(r'^void ' + fn + r'\(EnCell \*m\) \{\n.*?^\}', p.read_text(encoding='utf-8'), re.S | re.M)
        if d:
            fresh += d.group()
            break
    else:
        print(f'FAIL cell: en_cell_fresh calls {fn}, which no coop_enemy_*.c defines')
        fail = True
fields = cell_fields()
set_there = {f for f in fields if re.search(r'm->' + f + r'\b', fresh)}
kept = {ln.split('|')[0].strip() for ln in (root / 'tests' / 'coop_cell_kept.txt').read_text(encoding='utf-8').splitlines()
        if ln.strip() and not ln.startswith('#')}
for f in sorted(fields - set_there - kept):
    print(f'FAIL cell: EnCell.{f} is neither set by coop_enemy.c en_cell_fresh nor listed in tests/coop_cell_kept.txt')
    fail = True
for f in sorted(kept - fields):
    print(f'FAIL cell: tests/coop_cell_kept.txt names {f}, which EnCell no longer has')
    fail = True
for f in sorted(kept & set_there):
    print(f'FAIL cell: {f} is set by en_cell_fresh and listed as kept in tests/coop_cell_kept.txt')
    fail = True
print(f'cell: {len(fields)} EnCell fields, {len(set_there)} set when a cell starts again, {len(kept)} kept across actors')
# 13: coop_players_int.h is coop_players.c's, coop_objects.c's and coop_destroys.c's own: what they give each other, no other file's
priv = sorted(p.name for p in rt.glob('**/*.[ch]*') if p.name not in ('coop_players.c', 'coop_objects.c', 'coop_destroys.c', 'coop_players_int.h')
              and '#include "coop_players_int.h"' in p.read_text(encoding='utf-8', errors='replace'))
for n in priv:
    print(f'FAIL private: {n} includes coop_players_int.h, which only coop_players.c, coop_objects.c and coop_destroys.c may')
    fail = True
print(f'private header: coop_players_int.h included by the three player files only' if not priv else 'private header: see above')
# 14: no co-op header is included inside an #if block: one inside "#ifdef _WIN32" was left out of the Linux build
# (coop_net.c, coop_relay.c, coop_upnp.c on 2026-12-10, from the header pass; a gcc check of the Linux side found it)
inside = []
for p in sorted(list(rt.glob('coop_*.c')) + list((rt / 'ui').glob('coop_*.cpp'))):
    depth = 0
    for n, ln in enumerate(p.read_text(encoding='utf-8').splitlines(), 1):
        if re.match(r'\s*#\s*if', ln):
            depth += 1
        elif re.match(r'\s*#\s*endif', ln):
            depth = max(0, depth - 1)
        elif depth and re.match(r'\s*#\s*include\s+"', ln):
            inside.append(f'{p.name}:{n}: {ln.strip()}')
for x in inside:
    print(f'FAIL include: {x} is inside an #if block, so one platform\'s build goes without it')
    fail = True
print(f'includes: no co-op header inside an #if block' if not inside else 'includes: see above')
# ---- A host test's copy of a runtime constant has the runtime's value -----------------------------------------------
# A test that #defines a name the runtime #defines with another value checks other numbers than the game runs (the notices
# test's travel radii were 12 and 1000 m, the game's 40 and 600). A test takes the runtime's by '=NAME' in
# coop_units_check.py, or names it alike; a stub's own layout (an offset into its fake actor) is its own and allowed
# when the runtime's value is not a plain number either file can compare. A table's size (a name ending _N) is the
# stub's own table, and a name under #ifndef stands in only for an older revision.
def num(v):
    v = v.strip().rstrip('fFuUlL')
    try:
        return float(int(v, 0)) if re.fullmatch(r'0[xX][0-9a-fA-F]+|\d+', v) else float(v)
    except ValueError:
        return None
rt_def = {}
for p in list(rt.glob('coop_*.c')) + list(rt.glob('coop_*.h')):
    for m in re.finditer(r'^#define (\w+) +([^\s/]+)', p.read_text(encoding='utf-8'), re.M):
        rt_def.setdefault(m.group(1), set()).add((p.name, m.group(2)))
LAYOUT = {'COOP_ACTOR_POS', 'COOP_ACTOR_NAME', 'MOD_MAIN_BASE'}   # (a stub's fake actor and image base: the test's own memory)
drift = []
for p in sorted((root / 'tests').glob('coop_*_test.c')):
    txt = p.read_text(encoding='utf-8')
    for m in re.finditer(r'^#define (\w+) +([^\s/]+)', txt, re.M):
        n, v = m.group(1), num(m.group(2))
        guarded = re.search(r'^#ifndef ' + n + r'\b', txt, re.M)   # (a stand-in for an older revision: '=NAME' gives today's)
        if n in LAYOUT or n.endswith('_N') or guarded or n not in rt_def or v is None:   # (_N: the size of the stub's own table)
            continue
        vals = {(f, num(x)) for f, x in rt_def[n]}
        if all(x is not None and x != v for f, x in vals):
            drift.append(f'{p.name}: {n} {m.group(2)}, the runtime\'s ' + ', '.join(f'{f} {x:g}' for f, x in sorted(vals)))
for x in drift:
    print(f'FAIL test constant: {x}')
    fail = True
print('test constants: every copy has the runtime\'s value' if not drift else 'test constants: see above')
sys.exit(fail)
