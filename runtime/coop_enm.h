// The message numbers of the co-op channel's enemy reader (ENM_*, through coop_msg.c), each with what it carries and
// who sends and reads it. Its own header, so the files that only send or read one need not include the enemy sync's.
#pragma once

// Message types from 60 up, through coop_msg.c, the horse and animal sync's (coop_mount.c) among them. A number used
// twice is a compile error (ENM_ALL, below).
// ENM_LIFT (73): a lifter of the sender's game would lift this game's enemy; it is offered to the sender (own_pass).
#define ENM_LIFT 73
// ENM_BLOW (81): a blow of the sender's player on its copy of this game's enemy, whole (coop_enemy_hit.c, "Blows whole").
#define ENM_BLOW 81
// ENM_AIM (108, routed to the enemy reader by coop_msg.c): a held shot's aim, its owner's to its copies (coop_enemy_shot.c,
// "A held shot's aim"). It was 81 beside ENM_BLOW from 4857778f, and the aim's reader took every blow sent whole and
// dropped it for its length: no blow of a copy's player reached its owner's damage step, so a weak-point hit took its
// life by number with no stun or critical (the tester's King Gleeok, 2026-11-24).
#define ENM_AIM 108
// ENM_SWARM (95, outside the enemy range: 90 to 94 are the element sync's; coop_msg.c routes 95 to the enemy reader): a
// Gloom Hands swarm's hand died (coop_enemy_swarm.c "A swarm's hands die in every game").
#define ENM_SWARM 95
enum {
    ENM_STATE = 60, ENM_ARM = 61, ENM_DECL = 62, ENM_PLAY = 63, ENM_SHS = 64, ENM_HIT = 65, ENM_ACT = 66,
    ENM_OUTCOME = 67, ENM_DEATH = 68, ENM_DEATH_END = 69, ENM_MOUNT = 70, ENM_TOMBS = 71, ENM_CLAIM = 72,
    ENM_REST = 74, ENM_OFFER = 75, ENM_GONE = 76, ENM_NEED = 77, ENM_INDEX = 78, ENM_SYNC_END = 79,
    ENM_PROJ = 80, ENM_EQUIP = 82, ENM_MOON = 83, ENM_UNSYNCED = 84, ENM_SWEEP = 85, ENM_POSE = 86, ENM_ATTN = 87, ENM_FX = 88, ENM_PICK = 89,
};
// ENM_KACK (98), latest-only: the pose and state keys a copy holds, to its owner (coop_enemy_pose.c, "Keys the copies hold").
#define ENM_KACK 98
// ENM_SEQS (100), latest-only: the steps of an owner's Element_Sequential nodes, for its copies' (coop_enemy_seq.c).
#define ENM_SEQS 100
// ENM_HOLD (99), latest-only: a Gloom hand's hold, the owner's word and the held player's game's answer (coop_enemy_swarm.c).
#define ENM_HOLD 99
// ENM_SEEN (107), latest-only: a copy's game has its copy inside its camera's view, to its owner (coop_enemy_view.c "Any
// player's camera").
#define ENM_SEEN 107
// ENM_ACTXL (112), latest-only: the AI's Act slot action of an enemy, from its owner to the copies' games, which give it
// to the copy's XLink users (coop_enemy_fx.c "A copy's Skl and Act slots")
#define ENM_ACTXL 112
// ENM_KOROK (113), reliable: a hidden Korok found in the sender's game, by its placement hash, and where (coop_korok.c);
// this game sets its own of that placement found when its player was there, so its own discovery event gives them the seed.
#define ENM_KOROK 113
// ENM_SAGE (115), latest-only: a player's Sages near its Link, for their copies in the other games (coop_sage.c).
#define ENM_SAGE 115
// ENM_SLOW (116), latest-only: this game's own slow motion on a copy (its rate against real time under 0.9), to the
// enemy's owner, which slows its own enemy to it while asked (coop_enemy_copy.c "A slow asked of the owner")
#define ENM_SLOW 116
// ENM_RECALL (117), latest-only, one per sender (key RECALL_KEY): an enemy's projectile this game's Link rewinds with
// Recall, its record and pose, for every other game to drive its own to (coop_enemy_shot.c "A recalled projectile").
#define ENM_RECALL 117
// ENM_GONELOG (118), reliable: the session's destroyed placed objects and cut trees, to a player in the burst
// (coop_destroys.c "The session's destroys").
#define ENM_GONELOG 118
// ENM_FLUXSHOT (119), reliable: a Flux Construct's block shot its owner's AI made, the call and its arguments, for its
// copies to make the same call on their own blocks (coop_enemy_shot.c "A Flux Construct's block shots").
#define ENM_FLUXSHOT 119
// ENM_RAGXL (120), reliable: a change of an enemy's XLink RagdollReaction slot (a reaction's start by its name, or its
// end), from its owner to the copies' games, which name their copy's slot so its triggers fire (coop_enemy_fx.c "A
// copy's RagdollReaction slot"). A start told while the owner's death has begun is marked as its death's.
#define ENM_RAGXL 120
// ENM_DYNBODY (121), retired: was a death's dynamic pieces, owner to copies; the copy now draws its owner's pose
// instead (coop_enemy_pose.c dynb_own). The number stays reserved.
#define ENM_DYNBODY 121
// ENM_ASBACK (122), reliable: an owner's AS[k] XLink record whose frame stepped back under the same name (its users'
// one-shots fire again), for the copies' games to let their copy's own step back on that slot through
// (coop_enemy_fx.c "An owner's AS slot frame stepping back").
#define ENM_ASBACK 122
// ENM_HOLDKID (123), reliable: a child an owner's graph made in its ActorHolder (an item: a camp member's meal meat),
// live or gone, for the copies' games to make or delete their copy's own under that key (coop_enemy_rel.c "A holder
// child its owner's graph makes, carried").
#define ENM_HOLDKID 123
// ENM_XLREQ (124), latest-only, one key per slot: the action an enemy's owner asked of a request slot of its XLink
// component (an AI's setter, main+0x1b95a58), for the copies' games to ask the same of their copy's component
// (coop_enemy_fx.c "A copy's request slots").
#define ENM_XLREQ 124
// ENM_TESTSHOT (125), reliable, test only (TOTK_COOP_TEST_STEP_SHOTS, never sent in play): a behaviour tour's attack
// step started in its owner's game (its number there, that game's player id, the start on the PC clock), for the other
// game to take its pictures of it at the same PC times (coop_enemy_act_test.c "A tour step's pictures in both games").
#define ENM_TESTSHOT 125
// ENM_MATPH (126), latest-only: an enemy's material animations' ids and frames (the XLink users' Mat slots), from its
// owner to the copies' games, which move their copy's to its phase (coop_enemy_fx.c "A copy's material animations").
#define ENM_MATPH 126
// ENM_ZSTUCK (127, the lead's number), reliable: a Gibdo's stuck item per slot (its name, record, bone, local matrix
// and scale; held, let go of or gone), from its owner to the copies' games, which make, attach, let go of or delete
// their copy's own, and at a take-over move it into the new owner's node (coop_enemy_zstuck.c).
#define ENM_ZSTUCK 127
// ENM_STARFRAG (128, the lead's number), reliable: a landed shooting star or its Star Fragment, where it is and which
// game holds it, to every game and again in the burst (coop_star.c).
#define ENM_STARFRAG 128
// ENM_BEAM (129), latest-only: the sender's Link's Ultrahand beam, its hand and end in that Link's frame and the cord's
// floats, every frame while it shows (coop_standin_beam.c), drawn at its stand-in here.
#define ENM_BEAM 129
// ENM_WPK (130), reliable: a keyed weak point's break (a Frox's back rock), a copy's game's claim to the enemy's owner
// or the owner's broken set to every game (coop_enemy_rel.c "A keyed weak point's break, carried").
#define ENM_WPK 130
// ENM_AN_LEFT (104), reliable: a horse or an animal its owner's own AI deleted, gone in every game with no death
// (coop_animal.c).
#define ENM_AN_LEFT 104
// ENM_AN_CATCH (114), reliable (105 is left unused: older builds may still give it an old meaning; the lead, 2026-11-25): a bird or fish copy this game's Link caught, to the game that runs it, which ends its own
// as ENM_AN_LEFT does (coop_animal.c "A catch on a copy").
#define ENM_AN_CATCH 114
// Every enemy-reader message number, once. coop_msg.c reader_of routes these to the enemy reader and coop_enemy.c
// enm_numbers_once refuses a number taken twice (a duplicate case is a compile error), both from this one list: a new
// ENM_* is added here and nowhere else. (ENM_KOROK, 113, was added to enm_numbers_once and not to reader_of's own list
// of numbers, so it went to the entity reader and no game heard a find: the lead's review of f019f0d2a.)
#define ENM_ALL(X) \
    X(ENM_STATE) X(ENM_ARM) X(ENM_DECL) X(ENM_PLAY) X(ENM_SHS) X(ENM_HIT) X(ENM_ACT) X(ENM_OUTCOME) X(ENM_DEATH) \
    X(ENM_DEATH_END) X(ENM_MOUNT) X(ENM_TOMBS) X(ENM_CLAIM) X(ENM_LIFT) X(ENM_REST) X(ENM_OFFER) X(ENM_GONE) X(ENM_NEED) \
    X(ENM_INDEX) X(ENM_SYNC_END) X(ENM_PROJ) X(ENM_BLOW) X(ENM_EQUIP) X(ENM_MOON) X(ENM_UNSYNCED) X(ENM_SWEEP) X(ENM_POSE) \
    X(ENM_ATTN) X(ENM_FX) X(ENM_PICK) X(ENM_SWARM) X(ENM_ARMS) X(ENM_ACTL) X(ENM_KACK) X(ENM_HOLD) X(ENM_SEQS) X(ENM_FLOCK) \
    X(ENM_CARRY) X(ENM_MODE) X(ENM_AN_LEFT) X(ENM_HITFX) X(ENM_SEEN) X(ENM_AIM) X(ENM_DRAGON) X(ENM_LINKFX) X(ENM_PHYSFX) \
    X(ENM_ACTXL) X(ENM_KOROK) X(ENM_AN_CATCH) X(ENM_SAGE) X(ENM_SLOW) X(ENM_RECALL) X(ENM_GONELOG) X(ENM_FLUXSHOT) X(ENM_RAGXL) X(ENM_DYNBODY) X(ENM_ASBACK) X(ENM_HOLDKID) X(ENM_XLREQ) \
    X(ENM_TESTSHOT) X(ENM_MATPH) X(ENM_ZSTUCK) X(ENM_STARFRAG) X(ENM_BEAM) X(ENM_WPK)
// ENM_DRAGON (109), latest-only: a sky dragon's rail state and each game's Link's distance to it (coop_dragon.c).
#define ENM_DRAGON 109
// ENM_ARMS (96) and ENM_ACTL (97), outside the enemy range as ENM_SWARM is, both latest-only: an owner's node-armed
// attacks with their runs' stamps (coop_enemy_arm.c, "The node arms streamed"), and a repeat of its Main action request
// (coop_enemy_act.c, "Main's repeats streamed").
#define ENM_ARMS 96
#define ENM_ACTL 97
// ENM_MODE (103, outside the enemy range as ENM_SWARM is), reliable: an owner's mode, the actor-blackboard keys its
// brain and its scheduler's conditions decide on (coop_enemy_mode.c, "A take-over carries the owner's mode"), sent when
// they change, every 10 s and before each offer; a take-over writes them into the new owner's actor.
#define ENM_MODE 103
// ENM_FLOCK (101), latest-only, outside the enemy range as ENM_ARMS is (95 to 100 are taken): an owner's swarm members
// (coop_enemy_flock.c), every other frame.
#define ENM_FLOCK 101
// ENM_CARRY (102), latest-only, as ENM_FLOCK: the parts an enemy drives, in its frame (coop_enemy_carry.c).
#define ENM_CARRY 102
// ENM_HITFX (106), reliable, routed to the enemy reader: a blow's "Hit" reaction request, for the other game to post
// (coop_enemy_hitfx.c).
#define ENM_HITFX 106
// ENM_LINKFX (110), reliable: an effect or sound made on the sender's Link, by key, or its end (coop_players.c, "A Link's
// effects and sounds, carried to its stand-in"), made on its stand-in here.
#define ENM_LINKFX 110
// ENM_PHYSFX (111), reliable: an effect or sound an owned enemy's physics or contact path made on it, by key, or its
// end (coop_enemy_physfx.c), made on its copy here.
#define ENM_PHYSFX 111
