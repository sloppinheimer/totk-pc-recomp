"""Build Pack/Actor/PlayerPuppet.pack.zs, a stand-in actor for the other players, into the RomFS overlay.

TotK Online (read for behaviour only; none of its files are used) shows each other player as an actor of its own
named PlayerPuppet: Link's model, animation set, equipment user and physics, but no Player component, so no player
state machine and no AI. Its game copies the owner's animation slots onto it and draws its gear with the game's own
in-hand calls; nothing in the actor fights them (docs/coop/facts/player.md, section 7).

This pack is made here from the player's own Player.pack.zs: every member kept, plus
Actor/PlayerPuppet.engine__actor__ActorParam.bgyml, the Player's actor parameters with the category Enemy (as the
mod's) and without the components that make a Player act or that only one Link may have (PLAYER_ONLY below), and
its own chemical parameters, the Player's with the gear it holds kept from lightning (CHEMICAL below).
Enemies do not fight the stand-in, as in TotK Online: each enemy runs in the game of the player nearest it (the
hand-over, coop_world.c). --game-fields DefaultAffiliation (a test, off) lets an enemy's terror notice take it (the
row below). --target-fix (a test, off) makes enemies see it: see EMITTER below.

    .venv\\Scripts\\python tools\\coop\\make_puppet_pack.py [--version v143]

Input: build/extracted/<version>/romfs. Output: build/<version>/romfs-patches/Pack/Actor/PlayerPuppet.pack.zs and its
line in that folder's manifest.tsv (an added file: original "-"), and the actor tables RSDB/ActorInfo and GameActorInfo with the
row of an unused test actor made PlayerPuppet's (REPLACED). Run after tools/make_romfs_patches.py, which writes
the manifest anew.
"""
import argparse
import hashlib
import json
import sys
from pathlib import Path

import oead
import zstandard

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import byml  # noqa: E402

NAME = 'PlayerPuppet'
PACK = f'Pack/Actor/{NAME}.pack.zs'
# Components of the Player's actor parameters left out: the Player component and what drives it (its state machine,
# camera, riding, lifting, the special powers, its brain), what assumes the one Link (world info, game balance,
# events, path finding), and its life: the Player's life parameters crashed the stand-in's damage update
# (main+0x3185b0 from the hit update main+0x300a30, reading 0x30; 2026-11-07). TotK Online's gives it an NPC's.
PLAYER_ONLY = ('PlayerRef', 'PlayerCameraTargetRef', 'RiderRef', 'LifterRef', 'SpecialPowerRef', 'BSARef',
               'WorldInfoRef', 'GameBalanceClientRef', 'EventPerformerRef', 'PathFindingRef', 'PerimeterAnalyserRef',
               'ActiveCameraAlphaRef', 'AttentionReceiverRef', 'LifeRef')

ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
ap.add_argument('--version', choices=('v121', 'v143'), default='v143')
ap.add_argument('--out', type=Path, help='default build/<version>/romfs-patches')
ap.add_argument('--romfs', type=Path, help='the extracted RomFS (default build/extracted/<version>/romfs)')
ap.add_argument('--fields', default='InstanceHeapSize,DisplayRadius,LoadRadius',
                help='(a test) the fields of the Player ActorInfo row put on the stand-in')
ap.add_argument('--keep', default='RiderRef',
                help="components of PLAYER_ONLY kept on the stand-in after all, comma separated: RiderRef by default (the "
                     "Gloom hands' hold of a stand-in, docs/coop/history/PLAN.md \"The Gloom Hands\" step 5); \"\" keeps none")
ap.add_argument('--drop', default='', help='(a test) more components of the actor parameters left out, comma separated')
ap.add_argument('--target-fix', action='store_true',
                help="(a test) the stand-in's perception emitter not resident and the Player's DefaultAffiliation in its "
                     "GameActorInfo row: enemies notice it, but then fight this game's own Link (EMITTER below)")
ap.add_argument('--game-fields', default='',
                help="the fields of the Player's GameActorInfo row put on the stand-in's (comma separated; default none; "
                     "DefaultAffiliation lets enemies take its terror, a test until its benefit is seen; --target-fix "
                     "puts DefaultAffiliation)")
ap.add_argument('--category', default='Enemy', help="(a test) the stand-in's actor category (TotK Online's: Enemy)")
ap.add_argument('--emitter-sublayer', default='',
                help="(a test, with --target-fix) the stand-in emitter's SubLayerSensor instead of the Player's PerceptionPlayer")
args = ap.parse_args()
if args.target_fix and not args.game_fields: args.game_fields = 'DefaultAffiliation'
src = args.romfs or root / 'build' / 'extracted' / args.version / 'romfs'
out_dir = args.out or root / 'build' / args.version / 'romfs-patches'
files = {f['path']: f for f in json.load(open(src / 'index.json'))['files']}
image = open(src / 'romfs.bin', 'rb')


def read(path):
    f = files[path]
    image.seek(f['offset'])
    return image.read(f['size'])


dicts = {}
for f in oead.Sarc(zstandard.ZstdDecompressor().decompress(read('Pack/ZsDic.pack.zs'), max_output_size=1 << 28)).get_files():
    d = zstandard.ZstdCompressionDict(bytes(f.data))
    dicts[d.dict_id()] = d
raw = read('Pack/Actor/Player.pack.zs')
dic = dicts[zstandard.get_frame_parameters(raw).dict_id]
pack = oead.Sarc(zstandard.ZstdDecompressor(dict_data=dic).decompress(raw, max_output_size=1 << 28))

param = byml.read(bytes(pack.get_file('Actor/Player.engine__actor__ActorParam.bgyml').data))
param['Category'] = args.category
keep = [x for x in args.keep.split(',') if x]
assert all(k in PLAYER_ONLY for k in keep), f'--keep takes names from PLAYER_ONLY: {PLAYER_ONLY}'
gone = [k for k in tuple(x for x in PLAYER_ONLY if x not in keep) + tuple(x for x in args.drop.split(',') if x) if param['Components'].pop(k, None) is not None]
w = oead.SarcWriter(endian=oead.Endianness.Little)
for f in pack.get_files():
    w.files[f.name] = bytes(f.data)
# The perception emitter (--target-fix only). The Player's (and a Sage's) is resident (IsResidentEmitter), and an
# enemy never notices a second actor with that emitter (a second Player, a pigeon with the Player's or a Sage's
# emitter: facts/player.md). Enemies and horses have resident false (EnemyCommon) and are sensed through their emitter's
# sensor sublayer. With --target-fix the stand-in gets the Player's emitter with resident false, and its GameActorInfo
# row the Player's DefaultAffiliation: a Bokoblin 3 m away then notices it (awareness c882), but fights this game's
# own Link 30 m off, as if "the player" were always that one (docs/coop/facts/player.md, section 6,
# 2026-11-07). So it is off: an enemy that saw a stand-in would run at this game's Link.
EMITTER = f'Component/PerceptionEmitterParam/{NAME}.game__component__PerceptionEmitterParam.bgyml'
if args.target_fix:
    ref = param['Components']['PerceptionEmitterRef']
    em = byml.read(bytes(pack.get_file(ref.lstrip('?')).data))
    assert em.get('IsResidentEmitter') is True, em
    em['IsResidentEmitter'] = False
    if args.emitter_sublayer: em['SubLayerSensor'] = args.emitter_sublayer
    new = byml.write(em)
    assert byml.same(byml.read(new), em)
    w.files[EMITTER] = new
    param['Components']['PerceptionEmitterRef'] = '?' + EMITTER
# Its chemical parameters: the Player's with IsEquipmentAvoidLightningTarget true, as the Lynels', Ganondorf's and
# the Sage golem's (the only three in 1.4.3 that set it): a thunderstorm in this game does not take the metal the
# stand-in holds for a lightning target. Only its owner's game builds the static on that player and strikes it
# (docs/coop/facts/elements.md, section 6).
CHEMICAL = f'Component/ChemicalParam/{NAME}.game__component__ChemicalParam.bgyml'
ref = param['Components']['ChemicalRef']
chem = byml.read(bytes(pack.get_file(ref.lstrip('?')).data))
assert len(chem['Object']) == 1 and chem['Object'][0].get('IsEquipmentAvoidLightningTarget') is False, chem
chem['Object'][0]['IsEquipmentAvoidLightningTarget'] = True
new = byml.write(chem)
assert byml.same(byml.read(new), chem)
w.files[CHEMICAL] = new
param['Components']['ChemicalRef'] = '?' + CHEMICAL
new = byml.write(param)
assert byml.same(byml.read(new), param)
w.files[f'Actor/{NAME}.engine__actor__ActorParam.bgyml'] = new
_, data = w.write()
data = bytes(data)


def zs(data, like):
    """data compressed as the original file like was (with its dictionary, if any)."""
    d = dicts.get(zstandard.get_frame_parameters(like).dict_id)
    c = zstandard.ZstdCompressor(level=19, dict_data=d) if d else zstandard.ZstdCompressor(level=19)
    out = c.compress(data)
    assert (zstandard.ZstdDecompressor(dict_data=d) if d else zstandard.ZstdDecompressor()).decompress(out) == data
    return out


def unzs(raw):
    d = dicts.get(zstandard.get_frame_parameters(raw).dict_id)
    return (zstandard.ZstdDecompressor(dict_data=d) if d else zstandard.ZstdDecompressor()).decompress(raw, max_output_size=1 << 28)


# The actor tables (RSDB ActorInfo and GameActorInfo, one row per actor, the two in the same order: the game pairs
# their rows by place, so a row added to both crashed the load in the actor creator, main+0x514aac, 2026-11-07). An
# actor missing from them is refused at creation. So the rows of an unused test actor (REPLACED, in no map) become the
# stand-in's, in place: renamed, with the category of the actor parameters, the Player's instance heap size, display
# and load radii and an update radius that never ends (the
# whole Player row in ActorInfo crashed the same load). TotK Online turns a pigeon's row into its PlayerPuppet's the
# same way (read for behaviour only).
REPLACED = 'Npc_Hylia_TestTube_001'
outputs = {PACK: (zs(data, raw), '-')}
ver = args.version[1:]
for table in (f'RSDB/ActorInfo.Product.{ver}.rstbl.byml.zs', f'RSDB/GameActorInfo.Product.{ver}.rstbl.byml.zs'):
    traw = read(table)
    rows = byml.read(unzs(traw))
    ids = [r['__RowId'] for r in rows]
    row, player = dict(rows[ids.index(REPLACED)]), rows[ids.index('Player')]
    if 'GameActorInfo' not in table:
        for k in (x for x in args.fields.split(',') if x):
            if k in player: row[k] = player[k]
            else: row.pop(k, None)
        # Its update radius (CalcRadius): the test actor's 40 m would stop its update, and so its placing at its owner,
        # when its owner is 40 m from this game's Link. (The handover suite case's "went away (state 7)" was game A
        # falling off the island and reloading, 2026-11-07.) The stand-in is wherever its owner is: always updated.
        row['CalcRadius'] = 100000.0
    else:
        # Its affiliation. An actor's DefaultAffiliation is in this table too (1356 rows; the Player's "Player"), and the
        # test actor's row has none. With the Player's AffiliationParam alone and an emitter that is not resident, a
        # Bokoblin 3 m from the stand-in noticed something for a few seconds and never became aware (the stand-in foe
        # test, 2026-11-07): its perception filter (PerceptionFilterEnemy) takes its targets by affiliation, likely
        # from here.
        # --game-fields DefaultAffiliation puts the Player's on the stand-in's row, its emitter staying resident (a test,
        # off: its benefit is not seen yet, docs/coop/two-player-fight.md section 9, two-notice1). It is what an enemy's
        # terror notice filters by: ByAffiliationList state 8 takes a terror record only
        # when its emitter's affiliation (EmitterData+5, main+0x1879948) is among the enemy's TargetAffiliations
        # (main+0x442ea4; Player, 6, for a Bokoblin). Without the row the stand-ins' terror (coop_animal.c
        # coop_an_standin_terror) reached animals, whose filters do not test it, and no enemy (docs/coop/two-player-fight.md
        # section 8). The resident emitter keeps it out of every sight list but those of force-battle receivers
        # (IsReceiveResidentEmitter), whose search may now find it there as it finds this game's Link.
        for k in (x for x in args.game_fields.split(',') if x):
            if k in player: row[k] = player[k]
            else: row.pop(k, None)
    row['__RowId'] = NAME
    if 'Category' in row: row['Category'] = param['Category']
    rows[ids.index(REPLACED)] = row
    new = byml.write(rows)
    assert byml.same(byml.read(new), rows)
    outputs[table] = (zs(new, traw), hashlib.sha256(traw).hexdigest())

man = out_dir / 'manifest.tsv'
lines = [l for l in man.read_text(encoding='utf-8').splitlines() if l.split('\t')[0] not in outputs] if man.exists() else \
    ['# path\tsize\tsha256\toriginal_sha256 (tools/make_romfs_patches.py)']
for path, (z, orig) in outputs.items():
    target = out_dir / path
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(z)
    lines.append(f'{path}\t{len(z)}\t{hashlib.sha256(z).hexdigest()}\t{orig}')
man.write_text('\n'.join(lines) + '\n', encoding='utf-8')
print(json.dumps(dict(status='pass', files=list(outputs), members=len(w.files), left_out=gone,
                      emitter=EMITTER if args.target_fix else 'resident (Player)', chemical=CHEMICAL, game_fields=args.game_fields)))
