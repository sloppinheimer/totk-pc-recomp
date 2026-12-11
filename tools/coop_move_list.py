"""The moves of an enemy, for the move tour (TOTK_COOP_TEST_MOVES, tools/coop/survey.ps1 -Moves; history/PLAN.md "The move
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
prints "<id>[@<slot>]|...|s<brain verb>:<index>:<count>|..." (the setting's list: the action verbs, a move on slot 0, Main,
with no "@", then the battle containers' action sequences, below), and with <out file> writes it there with one line per
move and per sequence.
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'coop'))
from coop_mode_keys import RomFS, u32   # (the RomFS and its packs, as the mode keys read them)
import byml   # noqa: E402 (tools/coop/byml.py)

# A move: a verb whose name holds one of these. Locomotion, waits, searches, sleeps, the reactions a hit chooses
# (Interrupt*, *Damage) and the equipment's draws are left out: the tour forces what a plain fight rarely reaches.
MOVE_WORDS = ('Attack', 'Special', 'Rush', 'Spin', 'Throw', 'Eat', 'Dive', 'Summon', 'Ranged', 'Horn', 'Breath', 'Shoot',
              'Shot', 'Bomb', 'Lift', 'Warp', 'Charge', 'Bite', 'Tackle', 'Fire', 'Beam', 'Laser', 'Roar', 'Bow', 'Magic',
              'Spell', 'Wind', 'Swallow', 'Press', 'Slam', 'Stamp', 'Tornado', 'Rain', 'Consecutive', 'Angry', 'Burrow',
              'Ceiling', 'Struggle')
# The verbs that bring a hidden enemy out (a Chuchu or Yiga under the ground, the Gloom's hands, a ceiling Keese), asked
# first: such an enemy shows only when a Link comes close, and the tour's Links stand 12 m or more off (the dry runs saw
# no Chuchu at 24 m, build/dry-stands1; the Chuchu tour at 20 m started none, build/moves-b4-Chuchu).
APPEAR_VERBS = ('Appear', 'PreparePopup', 'JumpOffCeiling')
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
    # The actor's own name too: the Yiga rider's root is AI/Enemy_Assassin_Junior_Rider.action.root.ainb, named with
    # underscores, which the family-word pattern alone left out (its list came out empty).
    # Every leading run of its words is tried, not the first word alone: a Flux Construct (Enemy_Zonau_BlockMaster_Middle,
    # its pack's roots Zonau_BlockMaster_UFOBattle.actionseq and Enemy_Zonau_BlockMaster.interruptseq) has its root as
    # AI/Zonau_BlockMaster.action.root.ainb, and its list had no move, only its battle sequences (build/moves-b14-Zonau_BlockMaster_D).
    def heads(s):
        w = (s[len('Enemy_'):] if s.startswith('Enemy_') else s).split('_')
        return {'_'.join(w[:i]) for i in range(1, len(w) + 1)}
    names = {actor} | heads(actor)
    if key in romfs.files:
        for name in romfs.pack(key):
            m = re.search(r'/([A-Za-z0-9_]+)\.(?:actionseq|interruptseq)\.root\.ainb$', name)
            if m:
                names |= heads(m.group(1)) | {m.group(1)}
    glob = next((p for p in romfs.files if p.startswith('Pack/AI.Global.Product.') and p.endswith('.pack.zs')), None)
    have = {n for _, n, _ in out}
    for name, b in (romfs.pack(glob).items() if glob else ()):
        m = re.search(r'/([A-Za-z0-9_]+?)(?:\.(sub|sp|sp2|sp3))?\.action\.root\.ainb$', name)
        if m and m.group(1) in names and name not in have:
            out.append((SLOTS[m.group(2) or ''], name, b))
    return sorted(out, key=lambda r: (r[0], r[1]))


def moves(romfs, verbs, actor):
    """(the root files read, [(id, name, slot)]): each verb once per slot."""
    if actor.endswith('*') or 'Pack/Actor/%s.pack.zs' % actor not in romfs.files:   # (a prefix: the first of its actor
        # packs that has an action root; Enemy_Giant_* begins with Enemy_Giant_Bone_..., which had none found, build/moves-four1)
        pre = 'Pack/Actor/' + actor.rstrip('*')
        packs = sorted(p for p in romfs.files if p.startswith(pre) and p.endswith('.pack.zs'))
        names = [p[len('Pack/Actor/'):-len('.pack.zs')] for p in packs]
        actor = next((n for n in names if action_roots(romfs, n)), names[0] if names else actor)
    roots, out = action_roots(romfs, actor), []
    seen = set()   # ((slot, verb): once per slot over all its roots: a family's root and its base's answer the same verbs,
    #                and the first Bokoblin tour asked each of its 16 twice, build/moves-bokoblin1)
    for slot, _, d in roots:
        for c in commands(d):
            verb = c.split(':')[0].split('_')[-1]   # ("<FormKey>_<Verb>:<variation>" -> Verb)
            if (slot, verb) in seen or verb not in verbs:
                continue
            seen.add((slot, verb))
            if verb in APPEAR_VERBS:
                out.insert(sum(1 for m in out if m[1] in APPEAR_VERBS), (verbs[verb], verb, slot))
            elif any(w in verb for w in MOVE_WORDS) and not any(w in verb for w in NOT_MOVES):
                out.append((verbs[verb], verb, slot))
    return ', '.join(n for _, n, _ in roots) or 'no action root found', out


# ---- Action sequences: what the scheduler starts (history/PLAN.md "The move tour", the sequences) -------------------------
# A brain verb's scheduler container is the actor's Game/BSA/ActionSeqContainer/<Family>_<BrainVerb>.bgyml: its
# ActionSeqs in order, each an action sequence graph (AinPath) or a Simple one (ActionVerb, ActionVerbVariation), with
# the conditions the picker tests (ConditionsRef). The runtime's container for brain verb v holds the same records in the
# same order [inference from the names; the tour checks the count at run time and skips a container whose count differs].
# Only the battle verbs' containers are toured (the brain verb table's attributes hold "Battle"): the fight's moves.
def sequences(romfs, actor, brain):
    """[(brain verb id, index, name, count)] of the actor's battle containers."""
    key = 'Pack/Actor/%s.pack.zs' % actor
    out = []
    if key not in romfs.files:
        return out
    names = set()   # (a record in two battle containers, a Gleeok's LandBattle and ConfuseBattle, asked once: under LandBattle first)
    files = sorted(romfs.pack(key).items(), key=lambda kv: ('_LandBattle.' not in kv[0], kv[0]))
    for name, b in files:
        m = re.search(r'ActionSeqContainer/([^/.]+)\.game__bsa__ActionSeqContainer\.bgyml$', name)
        if not m:
            continue
        stem = m.group(1)
        verb = next((brain[v] for v in sorted(brain, key=len, reverse=True) if stem.endswith('_' + v[0])), None)
        if not verb or not verb[1]:
            continue
        try:
            seqs = byml.read(b).get('ActionSeqs') or []
        except Exception:
            continue
        for i, q in enumerate(seqs):
            ain = (q.get('AinPath') or '').rsplit('/', 1)[-1].replace('.actionseq.root.ain', '')
            nm = ain if ain and ain != 'Simple' else '%s%s' % (q.get('ActionVerb', '?'), (':' + q['ActionVerbVariation']) if q.get('ActionVerbVariation') else '')
            if nm in names:
                continue
            names.add(nm)
            out.append((verb[0], i, '%s/%s' % (stem, nm), len(seqs)))
    return out


def read_brain(tsv):
    """{(name,): (id, battle)}: the brain verbs, a battle verb's attributes holding "Battle" (or its name)."""
    v = {}
    for line in Path(tsv).read_text(encoding='utf-8').splitlines()[1:]:
        f = line.split('\t')
        if len(f) >= 3 and f[0].isdigit():
            battle = 'Battle' in f[2] or 'Battale' in f[2]   # (the fights: LandBattle, FlyingBattle, ConfuseBattle...; not the
            #                                                       discovery, search and give-up verbs that carry the battle attribute)
            v[(f[2],)] = (int(f[0]), battle)
    return v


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
    rom = RomFS(Path(sys.argv[1]))
    root, found = moves(rom, read_verbs(sys.argv[2]), sys.argv[3])
    # (the brain verb table beside the action verb table; the actor as moves() resolved a prefix)
    actor = sys.argv[3]
    if actor.endswith('*') or 'Pack/Actor/%s.pack.zs' % actor not in rom.files:
        first = sorted(p for p in rom.files if p.startswith('Pack/Actor/' + actor.rstrip('*')) and p.endswith('.pack.zs'))
        actor = first[0][len('Pack/Actor/'):-len('.pack.zs')] if first else actor
    bt = Path(sys.argv[2]).with_name('brain_verbs_ids.tsv')
    seqs = sequences(rom, actor, read_brain(bt)) if bt.exists() else []
    ids = '|'.join(['%d%s' % (i, '@%d' % sl if sl else '') for i, _, sl in found] + ['s%d:%d:%d' % (v, i, n) for v, i, _, n in seqs])
    if len(sys.argv) == 5:
        out = Path(sys.argv[4])
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text('# %s: %s (%d moves, %d sequences)\n' % (sys.argv[3], root, len(found), len(seqs)) + ''.join('%d %s %d\n' % m for m in found)
                       + ''.join('s%d:%d %s (of %d)\n' % (v, i, nm, n) for v, i, nm, n in seqs), encoding='utf-8')
    print(ids)
