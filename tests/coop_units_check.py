"""Host tests of co-op files with the game and the net stubbed: each tests/coop_<x>_test.c below includes its runtime file
whole (or the functions named of it), is built with MSYS2's clang and run.

    python tests/coop_units_check.py              (today's files: every case must hold)
    python tests/coop_units_check.py --rev <rev>  (the runtime files as of that commit: says which cases then fail)

Exit 1 when one fails, 2 when the compiler is not there.
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
clang = Path('C:/msys64/ucrt64/bin/clang.exe')
# test: its file, and the functions taken out of it by name (none: the whole file is included)
TESTS = {
    'coop_star_test': ('coop_star.c', []),
    'coop_korok_test': ('coop_korok.c', []),
    'coop_switch_test': ('coop_switch.c', []),
    'coop_carry_test': ('coop_enemy_carry.c', ['carry_leave']),
    'coop_dragon_test': ('coop_dragon.c', ['dr_hold_left', 'dr_items_decide']),
    'coop_moon_test': ('coop_enemy.c', ['=MOON_ASK_NS', 'moon_day', 'moon_ask', 'moon_watch', 'en_moon_local']),
    'coop_thrown_test': ('coop_enemy_loot.c', ['=HOLD_F', '=END_AGAIN_F', '=thrown', 'coop_enemy_loot_thrown_hold', 'coop_enemy_loot_thrown_spent', 'thrown_taken_up', 'thrown_end', 'thrown_watch', 'coop_enemy_loot_thrown_tick', 'coop_enemy_loot_thrown_word']),
    'coop_spawn_gone_test': ('coop_spawn_sync.c', ['=spawned_mine', '=made_held', 'coop_spawn_made_here', 'gone_sender_ok']),
    'coop_key_test': ('coop_world.c', ['coop_world_enemy_key', 'place_key', 'coop_world_actor_key', 'name_ok', 'acts_walk', 'coop_actor_world_key']),
    'coop_props_test': ('coop_players.c', ['=KEY_S', '=ADOPT_AT', '=ADOPT_NEXT', '=ADOPT_GIVE', 'link_lifts', 'props_stays_moved', 'undrive', 'key_reported', 'key_yields', 'key_rests', 'key_adopt']),
    'coop_notices_test': ('coop_notices.c', ['shrine_own', 'travel_send', 'coop_notices_tick']),
    'coop_players_parts_test': ('coop_players.c', ['left_slot', 'left_msg', '=GONE_KIDS', '=gone_kid', '=gone_kid_at', 'gone_kid_back', 'gone_kids_answer', 'gone_kids_tick', 'gone_children', '=my_trunks', '=cut_in', '=cut_in_n', 'trunk_note', 'trunk_tick', '=glog', 'glog_add_locked']),
}


def functions(src, names):
    """The named functions' text, each from its line at the margin to the brace that ends it there. "=name": the line at the
    margin that declares (or #defines) it."""
    out, missing = [], []
    for n in names:
        if n.startswith('='):
            m = re.search(r'^(?:#define ' + n[1:] + r'\b|static .*\b' + n[1:] + r'(?:\[|;| =)).*$', src, re.M)
            out += [m.group()] if m else []
            continue
        m = re.search(r'^(?:static )?[\w][\w \*]*?\b' + n + r'\([^;{]*\) \{', src, re.M)
        if not m:
            missing.append(n)
            continue
        one = src[m.start():src.find('\n', m.start())]
        code = re.sub(r'//.*|"(?:\\.|[^"\\])*"', '', one)
        out.append(one if code.count('{') == code.count('}') else src[m.start():src.index('\n}', m.start()) + 2])
    return '\n'.join(out), missing


def main():
    rev = sys.argv[sys.argv.index('--rev') + 1] if '--rev' in sys.argv else ''
    if not clang.exists():
        print('no clang at', clang)
        return 2
    bad = 0
    with tempfile.TemporaryDirectory() as d:
        for t, (name, parts) in TESTS.items():
            if not (root / 'tests' / (t + '.c')).exists():
                continue
            src = subprocess.run(['git', 'show', f'{rev}:runtime/{name}'], cwd=root, capture_output=True).stdout.decode('utf-8') if rev else (root / 'runtime' / name).read_text(encoding='utf-8')
            src = src.replace('\r\n', '\n')
            missing, whole = [], src
            if parts:
                src, missing = functions(src, parts)
            p = Path(d) / (t + '_src.c')
            p.write_text(src, encoding='utf-8')
            exe = Path(d) / (t + '.exe')
            defs = ['-DOLD'] if rev else []
            defs += [f'-DNO_{m}' for m in missing]
            r = subprocess.run([str(clang), '-std=gnu11', '-O1', '-w', '-I', str(root / 'runtime'), '-I', 'C:/Dev/totkCoop/generated/v143', f'-DSRC="{p.as_posix()}"', *defs,
                                str(root / 'tests' / (t + '.c')), '-o', str(exe)], capture_output=True, text=True, env={'PATH': str(clang.parent), 'TEMP': d, 'TMP': d, 'SYSTEMROOT': 'C:/Windows'})
            if r.returncode:
                print('FAIL', t, 'does not build:', r.stderr[:1500])
                bad = 1
                continue
            if name == 'coop_players.c':   # an OBJS packet of a kind this build does not know is no listing
                f = re.search(r'^static void objs_receive\(Cpu \*c\) \{\n.*?^\}', whole, re.S | re.M).group()
                i, j = f.find('if (h[1]) {'), f.find('slot_for(SRC_NET, from)')
                ok = 0 <= i < j and 'continue;' in f[i:j]
                print('ok  ' if ok else 'FAIL', 'an OBJS packet of a kind not known is no listing')
                bad |= not ok
                f = re.search(r'^static void tree_tell\(uint64_t me\) \{\n.*?^\}', whole, re.S | re.M).group()
                ok = 'o[0].life = !f[k].low && f[k].pulled' in f and re.search(r'g->o = \*o, g->o\.flags = fl, g->o\.life = 0;', whole) and 'trunk_note(o->id & ~COOP_OBJ_KEYED, from, o->life == 1)' in whole
                print('ok  ' if ok else 'FAIL', 'a pulled tree is told as one, taken as one, and the log of destroys keeps nothing of it')
                bad |= not ok
            o = subprocess.run([str(exe), *(["loud"] if "--loud" in sys.argv else [])], capture_output=True, text=True, timeout=60)
            print(f'== {t}' + (f' ({rev})' if rev else ''))
            print(o.stdout.rstrip(), o.stderr.rstrip()[:400])
            if o.returncode:
                bad = 1
    return bad


if __name__ == '__main__':
    sys.exit(main())
