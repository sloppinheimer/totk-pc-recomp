"""Host tests of co-op files with the game and the net stubbed: each tests/coop_<x>_test.c below includes its runtime file
whole (or the functions named of it), is built with MSYS2's clang and run; then the self-tests of the judging
scripts in tools/coop (*_check.py) and of check.py (tests/coop_check_*.py).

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
    'coop_korok_test': ('coop_korok.c+coop_bb.c', []),
    'coop_switch_test': ('coop_switch.c', []),
    'coop_carry_test': ('coop_enemy_carry.c', ['=CARRY_KID_F', 'carry_leave']),
    'coop_dragon_test': ('coop_dragon.c', ['dr_hold_left', 'dr_items_decide']),
    'coop_asb_words_test': ('coop_enemy_fx.c', ['=ASB_WIN', '=ASBW_N', '=asbw', 'asbw_find', 'asbw_use', 'asbw_age', 'asbw_add', '=ASB_Q', '=asb_q', '=asb_qhead', 'asb_own_cmp', 'asb_push', 'asb_take_ring']),
    'coop_held_test': ('coop_enemy_shot.c', ['=HS_GRACE', '=HS_HOLD', '=HC_N', '=hc', '=hc_next', '=hc_lk', 'hc_put', 'hc_get', '=HS_OUT_N', '=hs_out', 'hs_owner_scan', '=HS_IN_N', '=hs_in', '=hs_lk', 'hs_take', 'hs_busy', 'restate_due', 'hs_precalc']),
    'coop_shot_own_test': ('coop_enemy_shot.c', ['=TEXT_CELL', '=SHOT_MAKING', '=SHSQ', '=shsq', '=BONE_N', '=BONE_NEW', '=bone_tab', '=bone_lk', 'bone_text', 'shot_take', 'cells_at', 'params_read', 'in_image', 'texts_foreign', 'shoot_table', 'block_here', '=OWN_END_N', '=OWN_END_KEEP', '=own_end', '=own_end_lost', '=own_end_lk', 'own_end_put', 'own_ended', '=cseq', '=cseq_lk', 'cseq_taken', 'cseq_get', 'seq_due', 'shs_make', '=OWNER_LATE', '=EARLY_N', '=n_not_owner', '=shot_own', 'shot_own_see', 'en_shot_claimed', 'shot_owner_ok', '=OWN_WAIT', 'en_shot_owned_precalc', 'drop_unhold', 'en_shot_precalc', 'en_shot_msg', 'en_shs_msg']),
    'coop_hitfx_test': ('coop_enemy_hitfx.c+coop_enemy_shot.c', ['rec_at', 'via_live', 'proj_rec', 'proj_rec_held', 'coop_enemy_shot_path', 'coop_enemy_shot_proj', 'path_ok', 'path_same', '=SHOT_HN', '=shot_hlk', '=shot_h', '=shot_hw', 'shot_note', 'shot_met', 'enemy_of_blow']),
    'coop_mount_test': ('coop_mount.c', ['=MOUNT_RIDES_UNSYNCED', 'mount_rides', '=OFF_AGAIN', '=OFF_SLOW', '=OFF_GAP_NS', '=OFF_REFRESH_NS', '=off_left', '=off_ns', '=rode', 'ride_off_due', '=in_serial', '=in_off', '=in_inc', '=MOUNT_RODE', 'mount_pass_over', 'coop_mount_owner', 'mount_take_in', 'coop_mount_forget']),
    'coop_moon_test': ('coop_enemy.c', ['=MOON_ASK_NS', 'moon_day', 'moon_ask', 'moon_watch', 'en_moon_local']),
    'coop_thrown_test': ('coop_enemy_loot.c', ['=HOLD_F', '=END_AGAIN_F', '=thrown', 'coop_enemy_loot_thrown_hold', 'coop_enemy_loot_thrown_spent', 'thrown_taken_up', 'thrown_end', 'thrown_watch', 'coop_enemy_loot_thrown_tick', 'coop_enemy_loot_thrown_word']),
    # (these three include runtime/coop_ctr.c whole, as SRC)
    'coop_ctr_loss_test': ('coop_ctr.c', []),
    'coop_ctr_gen_test': ('coop_ctr.c', []),
    'coop_ctr_fair_test': ('coop_ctr.c', []),
    'coop_spawn_gone_test': ('coop_spawn_sync.c', ['=spawned_mine', '=made_held', 'coop_spawn_made_here', 'gone_sender_ok']),
    'coop_spawn_ack_test': ('coop_spawn_sync.c', ['=KEYED_N', '=keyed', 'entry_take', 'entry_drop', 'keyed_drop', 'actor_id', 'coop_world_spawn_key', 'keyed_reserve', 'keyed_unreserve', '=keyed_lk', 'keyed_lock', 'keyed_unlock', 'keyed_give', 'keyed_set', '=spawned_mine', '=made_held', 'coop_spawn_made_here', 'gone_sender_ok', '=SP_OUT_N', '=sp_out', '=sp_n_given_up', '=sp_rev', 'sp_send', 'sp_acked', 'sp_resend', 'sp_answer', '=REV_IN_N', '=rev_in', 'rev_cmp', 'rev_note', '=RUN_OLD_NS', '=RUN_OLD_N', '=seat_run', 'run_ok', 'run_note', 'made_is', 'sp_taken', 'del_taken', 'made_here', 'spawn_make', '=ASLEEP_N', '=asleep', '=n_asleep_gone', 'asleep_keep', 'asleep_gone', '=n_asleep_dropped', 'asleep_drop', 'asleep_prune', 'asleep_tick', 'spawn_take']),
    'coop_key_test': ('coop_world.c+coop_game.c', ['coop_actor_hash', 'coop_world_enemy_key', 'place_key', 'coop_world_actor_key', 'name_ok', 'acts_walk', 'coop_actor_world_key']),
    'coop_props_test': ('coop_players_int.h+coop_objects.c+coop_players.c+coop_game.c', ['coop_link_actor', '=KEY_S', '=ADOPT_AT', '=ADOPT_NEXT', '=ADOPT_GIVE', 'coop_link_lifts', 'props_stays_moved', 'undrive', 'key_reported', 'key_yields', 'key_rests', 'key_adopt']),
    'coop_arrow_still_test': ('coop_objects.c', ['=ARROW_FLY_M', '=ARROW_STILL', 'arrow_report_moved']),
    'coop_notices_test': ('coop_notices.c', ['=TRAVEL_POINT_M', '=TRAVEL_NEAR_M', '=SHRINE_ENTRY_M', '=TEMPLE_LOST_US', '=IN_SHRINE_STAND_US', '=SHRINE_WAIT_US', '=TRAVEL_JUMP_M', '=TRAVEL_SETTLE_US', 'shrine_own', 'travel_send', 'coop_notices_tick']),
    'coop_players_parts_test': ('coop_players_int.h+coop_objects.c+coop_destroys.c+coop_players.c+coop_game.c', ['coop_link_actor', 'left_slot', 'left_msg', '=GONE_KIDS', '=gone_kid', '=gone_kid_at', 'gone_kid_back', 'gone_kids_answer', 'gone_kids_tick', 'gone_children', '=my_trunks', '=cut_in', '=cut_in_n', 'trunk_note', 'trunk_tick', '=glog', 'glog_add_locked']),
}


def functions(src, names):
    """The named functions' text, each from its line at the margin to the brace that ends it there. "=name": the line at the
    margin that declares (or #defines) it."""
    out, missing = [], []
    for n in names:
        if n.startswith('='):
            m = re.search(r'^(?:#define ' + n[1:] + r'\b|static .*\b' + n[1:] + r'(?:\[|;| =)).*$', src, re.M)
            if m:
                out.append(m.group())
            else:
                missing.append(n)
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
    # (the generated headers of this checkout, a worktree's own when it has them, else the main checkout's)
    gen = root / 'generated' / 'v143'
    if not gen.is_dir():
        gen = Path(subprocess.run(['git', 'rev-parse', '--path-format=absolute', '--git-common-dir'], cwd=root, capture_output=True, text=True).stdout.strip()).parent / 'generated' / 'v143'
    bad = 0
    with tempfile.TemporaryDirectory() as d:
        for t, (name, parts) in TESTS.items():
            if not (root / 'tests' / (t + '.c')).exists():
                print('FAIL', t, 'is listed in TESTS but tests/' + t + '.c is missing')
                bad = 1
                continue
            # (name: one runtime file, or several joined with '+', read one after another)
            src = ''.join(subprocess.run(['git', 'show', f'{rev}:runtime/{n}'], cwd=root, capture_output=True).stdout.decode('utf-8') if rev else (root / 'runtime' / n).read_text(encoding='utf-8')
                          for n in name.split('+'))
            src = src.replace('\r\n', '\n')
            missing = []
            if parts:
                src, missing = functions(src, parts)
            p = Path(d) / (t + '_src.c')
            p.write_text(src, encoding='utf-8')
            exe = Path(d) / (t + '.exe')
            defs = ['-DOLD'] if rev else []
            defs += [f'-DNO_{m}' for m in missing if not m.startswith('=')]
            # (against today's files a name that is gone is a test lost without a word: a rename drops the cases
            # its #ifndef NO_<name> guards, and the run still passed; against an older revision it is expected)
            if missing and not rev:
                print('FAIL', t, 'reads names runtime/' + name + ' no longer has:', ', '.join(missing))
                bad = 1
            r = subprocess.run([str(clang), '-std=gnu11', '-O1', '-w', '-I', str(root / 'runtime'), '-I', str(gen), f'-DSRC="{p.as_posix()}"', *defs,
                                str(root / 'tests' / (t + '.c')), '-o', str(exe)], capture_output=True, text=True, env={'PATH': str(clang.parent), 'TEMP': d, 'TMP': d, 'SYSTEMROOT': 'C:/Windows'})
            if r.returncode:
                print('FAIL', t, 'does not build:', r.stderr[:1500])
                bad = 1
                continue
            o = subprocess.run([str(exe), *(["loud"] if "--loud" in sys.argv else [])], capture_output=True, text=True, timeout=60)
            print(f'== {t}' + (f' ({rev})' if rev else ''))
            print(o.stdout.rstrip(), o.stderr.rstrip()[:400])
            if o.returncode:
                bad = 1
    # the judging scripts' own tests: each tools/coop/*_check.py with a self-test runs it (its made-up records)
    for t in sorted((root / 'tools' / 'coop').glob('*_check.py')):
        flag = re.search(r"'(--self-?test)'", t.read_text(encoding='utf-8', errors='replace'))
        if not flag:
            continue
        o = subprocess.run([sys.executable, str(t), flag.group(1)], cwd=root, capture_output=True, text=True, timeout=300)
        print(f'== {t.stem} {flag.group(1)}')
        print(o.stdout.rstrip()[-600:], o.stderr.rstrip()[-400:])
        if o.returncode:
            bad = 1
    # the checker's own tests (tools/coop/check.py's judges against made-up records)
    for t in sorted((root / 'tests').glob('coop_check_*.py')):
        o = subprocess.run([sys.executable, str(t)], cwd=root, capture_output=True, text=True, timeout=300)
        print(f'== {t.stem}')
        print(o.stdout.rstrip()[-1500:], o.stderr.rstrip()[-400:])
        if o.returncode:
            bad = 1
    return bad


if __name__ == '__main__':
    sys.exit(main())
