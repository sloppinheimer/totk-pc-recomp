"""The moves of an enemy, for the move tour (TOTK_COOP_TEST_MOVES, tools/coop/survey.ps1 -Moves; PLAN.md "The move
tour"): the action verbs its action root answers that are attacks or special moves, not locomotion, waits or
reactions, with their ids in the action verb enum.

An enemy's actions are named by a verb (and a variation and its form key), and the slot graph starts the root of that
name from its action root's command table (facts/enemies.md 3.3, main+0x50c36c). That command table is read here from
the RomFS: AI/<Family>.action.root.ainb, in the actor's pack or else the global AI pack (Pack/AI.Global.Product.*.pack.zs),
its commands at 0x74 (0x18 bytes each: a name offset, a GUID, the root node). A command name is "<Verb>",
"<FormKey>_<Verb>" or "<Verb>:<variation>"; the tour asks each verb once (the request names no variation, so the root's
own default is played). The verb ids are the action verb enum's, from the table the verb research made
(build/re/enemy/verbs/action_verbs_ids.tsv: id, hex, name).

    .venv\\Scripts\\python tools\\coop_move_list.py <romfs dir> <verbs tsv> <actor> [<out file>]
prints "<id>[@<slot>]|..." (the setting's list; a move on slot 0, Main, has no "@"), and with <out file> writes it there
with one "<id> <name> <slot>" line per move.
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coop_mode_keys import RomFS, u32   # (the RomFS and its packs, as the mode keys read them)

# A move: a verb whose name holds one of these. Locomotion, waits, searches, sleeps, the reactions a hit chooses
# (Interrupt*, *Damage) and the equipment's draws are left out: the tour forces what a plain fight rarely reaches.
MOVE_WORDS = ('Attack', 'Special', 'Rush', 'Spin', 'Throw', 'Eat', 'Dive', 'Summon', 'Ranged', 'Horn', 'Breath', 'Shoot',
              'Shot', 'Bomb', 'Lift', 'Warp', 'Charge', 'Bite', 'Tackle', 'Fire', 'Beam', 'Laser', 'Roar', 'Bow', 'Magic',
              'Spell', 'Wind', 'Swallow', 'Press', 'Slam', 'Stamp', 'Tornado', 'Rain', 'Consecutive', 'Angry', 'Burrow',
              'Ceiling', 'Struggle')
NOT_MOVES = ('Interrupt', 'Damage', 'Sheathe', 'Wait', 'Walk', 'Search', 'Sleep')


def commands(d):
    """The command names of an AINB file (version 0x407: the count at 0x0c, the commands at 0x74, 0x18 bytes each)."""
    assert d[:4] == b'AIB '
    sb, out = u32(d, 0x24), []
    for i in range(u32(d, 0xc)):
        o = sb + (u32(d, 0x74 + 0x18 * i) & 0x7fffffff)
        out.append(d[o:d.index(b'\0', o)].decode('latin1'))
    return out


# The slot an action root serves, by its file's name: <Family>.action.root (Main, 0), <Family>.sub.action.root (Sub,
# 1), .sp. (SP, 2), .sp2. (SP2, 3), .sp3. (SP3, 4), as the slot indices of the request (facts/enemies.md 3.3: +0x48).
# The King Gleeok's heads act on the SP slots [read: its action roots Drake.sp, sp2 and sp3].
SLOTS = {'': 0, 'sub': 1, 'sp': 2, 'sp2': 3, 'sp3': 4}


def action_roots(romfs, actor):
    """[(slot, file name, bytes)] of the actor's action roots: its pack's *.action.root.ainb files and the global AI
    pack's roots of its own graph names (below)."""
    out = []
    key = 'Pack/Actor/%s.pack.zs' % actor
    if key in romfs.files:
        for name, b in romfs.pack(key).items():
            m = re.search(r'([^/]+?)(?:\.(sub|sp|sp2|sp3))?\.action\.root\.ainb$', name)
            if m:
                out.append((SLOTS[m.group(2) or ''], name, b))
    # The global AI pack's roots of the actor's own graph names: the prefix of its pack's action-sequence roots
    # (AI/ForestGiant_Sleep.actionseq.root.ainb -> ForestGiant, the Hinox's) and its family's name (Enemy_Lynel_Junior
    # -> Lynel). A pack's own root can be a base the family's global root adds to (Enemy_Lynel_Junior's pack holds
    # AnimaloidEnemyBase.action.root, with no attacks), so the global ones are read as well.
    names = {actor.split('_')[1] if actor.startswith('Enemy_') else actor}
    if key in romfs.files:
        for name in romfs.pack(key):
            m = re.search(r'/([A-Za-z0-9]+)_[^/]*\.actionseq\.root\.ainb$', name)
            if m:
                names.add(m.group(1))
    glob = next((p for p in romfs.files if p.startswith('Pack/AI.Global.Product.') and p.endswith('.pack.zs')), None)
    have = {n for _, n, _ in out}
    for name, b in (romfs.pack(glob).items() if glob else ()):
        m = re.search(r'/([A-Za-z0-9]+)(?:\.(sub|sp|sp2|sp3))?\.action\.root\.ainb$', name)
        if m and m.group(1) in names and name not in have:
            out.append((SLOTS[m.group(2) or ''], name, b))
    return sorted(out, key=lambda r: (r[0], r[1]))


def moves(romfs, verbs, actor):
    """(the root files read, [(id, name, slot)]): each verb once per slot."""
    if actor.endswith('*') or 'Pack/Actor/%s.pack.zs' % actor not in romfs.files:   # (a prefix: its first actor pack)
        pre = 'Pack/Actor/' + actor.rstrip('*')
        first = sorted(p for p in romfs.files if p.startswith(pre) and p.endswith('.pack.zs'))
        if first:
            actor = first[0][len('Pack/Actor/'):-len('.pack.zs')]
    roots, out = action_roots(romfs, actor), []
    seen = set()   # ((slot, verb): once per slot over all its roots: a family's root and its base's answer the same verbs,
    #                and the first Bokoblin tour asked each of its 16 twice, build/moves-bokoblin1)
    for slot, _, d in roots:
        for c in commands(d):
            verb = c.split(':')[0].split('_')[-1]   # ("<FormKey>_<Verb>:<variation>" -> Verb)
            if (slot, verb) in seen or verb not in verbs:
                continue
            seen.add((slot, verb))
            if any(w in verb for w in MOVE_WORDS) and not any(w in verb for w in NOT_MOVES):
                out.append((verbs[verb], verb, slot))
    return ', '.join(n for _, n, _ in roots) or 'no action root found', out


def read_verbs(tsv):
    v = {}
    for line in Path(tsv).read_text(encoding='utf-8').splitlines()[1:]:
        f = line.split('\t')
        if len(f) >= 3 and f[0].isdigit():
            v[f[2]] = int(f[0])
    return v


if __name__ == '__main__':
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    root, found = moves(RomFS(Path(sys.argv[1])), read_verbs(sys.argv[2]), sys.argv[3])
    ids = '|'.join('%d%s' % (i, '@%d' % sl if sl else '') for i, _, sl in found)
    if len(sys.argv) == 5:
        out = Path(sys.argv[4])
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text('# %s: %s (%d moves)\n' % (sys.argv[3], root, len(found)) + ''.join('%d %s %d\n' % m for m in found), encoding='utf-8')
    print(ids)
