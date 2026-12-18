// An enemy's physics and contact effects and sounds, and those its components make by their own timers, carried from
// its owner to its copies.
//
// A copy makes almost none of what its owner's physics and contact paths make on it: the ragdoll's and the body's
// contact sounds (RagdollLand, Drag:Mt, Drag:Obj, from the contact sound player's family, every emit returning into
// main+0x7ca7e0 through main+0x7cb600, main+0x7cb91c or main+0x7cbbbc), and the foot component's landing and grass
// trails (FootStep_Land from main+0x32b448, GrassTrackLoop from main+0x32a998 and main+0x329e70, each through the
// search-and-emit wrapper's call that returns to main+0x340ab8). The survey's move batch (step2-refusals worktree,
// build/moves-b1, four Moblin and Bokoblin families) counted, by caller, the owners' 512, 89 and 16 contact emits
// against the copies' 14, 2 and 0, and 478, 235 and 97 foot ones against 14, 12 and 2: a copy runs no ragdoll contact of
// its owner's, and its foot component lands and treads its own way. Its footsteps (main+0x32a5e8) and the AS's
// triggers (the trigger pass, returning to main+0x3ab168) pair 98 % and more and are left to the copy.
//
// So at the one place an XLink event is set up (main+0x340b94: x0 the user, x1 the call-table entry whose first word is
// the key, x2 the handle out), an emit of those callers on an enemy of the sync is, as for a Link (coop_players.c, "A
// Link's effects and sounds, carried to its stand-in"):
// - run here (this game runs it): made, then told by key (ENM_PHYSFX, reliable, queued at phase 0 through en_send_all,
//   whose queue out_flush sends in order and keeps what the link could not take), and one still alive after its make
//   (its handle {pool u8, index s16 at +2, generation s32 at +4} names a live event, as main+0x7c44f8 checks it) is told
//   again when it ends, always after its make: an end is queued only once its make has been, and an event whose make
//   was not queued is not tracked. Its end is told at the game's stop of it, not at its free after the fade (phx_over). A frame queues at most PHX_SEND_MAX and leaves PHX_SEND_KEEP places free in each
//   player's queue (coop_enemy.c en_out_room_of, which en_send drops past), per player: a player whose queue has not
//   PHX_PEER_MIN places past those is skipped for the frame and counted, the others still served, and only when every
//   player is so stalled does the frame wait (the lead's review: one stalled player held every other's back). A stalled
//   player's missed ends are kept for it (PHX_MISS) and sent first when it has room again; its missed makes are not,
//   and both are counted. With no player ready (alone, before a join) the queue is drained, counted, so a later one
//   gets no stale backlog. The ends
//   first, then the makes, and what does not fit waits for the next frame; a make whose event has ended is dropped once it waited PHX_OUT_WAIT_NS (counted),
//   one still alive (a loop) and an end never, as a lost end leaves the other game's held loop running until
//   PHX_HELD_MAX_NS (code review, 2026-11-25);
// - a copy here: refused, so each effect has one source. A refused emit returns as the emit's own guard does
//   (main+0x340bc8: before any store, x0 the user, the caller's handle untouched) [read].
// The hook reads no actor but a gone copy's (below): the users it compares are read once a frame at phase 0
// (phx_cache_tick), under en_lock, for each enemy of the sync this game runs or holds a copy of. An owner changed within the frame is seen at the next one.
// The copy's game makes each told one on its copy's user of the same kind (the effect user [[comps+0x68]+0x70], the
// sound user +0x78) by key (main+0xa98cf8, main+0xa98d00), and stops a held one (main+0x6e34e8, the pair: the
// effect's handle at +0, the sound's at +8) when its end comes, when it is kept past PHX_HELD_MAX_NS, when its place
// in the table is needed (a free or ended place first, then the oldest short one; a loop only when every place holds
// a live loop), or when the enemy is no longer a copy here. Not carried: where the effect is placed after its emit (a
// contact's point): it is made at the copy's user's own place. Every drop is counted in the log
// lines.
// The chemical element's emits (main+0x18d895c) are carried from the owner but a copy's own are not refused: the
// element reads its handle after the emit (main+0x18d8bf4, main+0x18d8c9c: an invalid one marks the try failed in
// +0x20 or +0x21 of its record, so it tries again at its next call) and returns that it failed, and its caller
// main+0x18d81d0 then skips what follows a made one (main+0x1934390 for Chemical_Explosion, state 6, and
// main+0x18d8f48 for states 6 and 7) [ghidra]: refusing it would change the copy's element, not only its effect. The
// copies' own are counted ("chemical kept"). The wing flap's caller main+0x1c00de0 gets its handle from main+0x342228,
// which writes the invalid form before the emit, and stores it in its record (main+0x1c00e48, main+0x1c00e78) and
// reads nothing else [ghidra]: a refused one leaves that record an invalid handle, as an emit that found nothing does.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_math.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_check.h"
#include "coop_enemy_physfx.h"
#include "coop_enemy_pose.h"
#include "coop_mount.h"

typedef struct { Enid id; uint32_t ev; uint8_t kind, mode, pad[2]; char key[48]; } MPhysFx;   // kind 1 effect, 2 sound; mode 1 made, 2 ended
#define PHX_OUT 1024
#define PHX_END 512
#define PHX_LIVE 512
#define PHX_IN 2048
#define PHX_SEND_MAX 192                   // (told per frame at most: a fight's burst is spread over frames)
#define PHX_SEND_KEEP 512                  // (places left free in a player's queue for the other enemy messages)
#define PHX_PEER_MIN 48                    // (a player with fewer places than this past PHX_SEND_KEEP is skipped for the frame)
#define PHX_MISS 512                       // (ends a stalled player missed, kept for it)
#define PHX_OUT_WAIT_NS 500000000ull       // (a make not sent this long after its emit is dropped: too late to show)
#define PHX_HELD 1024                      // (a fight of several copies, each with its held loops and short sounds)
#define PHX_HELD_MAX_NS 30000000000ull     // (a held one heard no end for this long is stopped here)
#define PHX_LOOP_NS 2000000000ull          // (a held one still alive this long after its make is taken as a loop)

// The callers carried, by the emit's return (x30 at its entry) and its caller's ([x29 + 8]), main+ offsets: every emit
// of the contact sound player main+0x7cb438 (body main+0x7cb438 to main+0x7cbd9b [ghidra]: its RagdollLand, Drag and
// Roll at main+0x7cb600, main+0x7cb91c and main+0x7cbbbc), and every one the foot component main+0x3291a0 (to
// main+0x32c33b) makes through the search-and-emit wrapper main+0x340980 (its call returns to main+0x340ab8; the
// component calls it through a pointer, so no direct reference lists its sites): FootStep_Land, GrassTrackLoop,
// BushTrack, WetTrack, WaterTrack, WaterTrackLoop, all the records show. Not its FootStep (its own direct call) nor its
// Footprint and FootEffect (other wrappers), which a copy makes itself. And the wing flap's: main+0x1c00ce8 (called
// through a pointer) emits Flap by main+0x1c00de0 (to main+0x1c00e93, its emit returning to main+0x1c00e90) when its
// own countdown (+0x24 or +0x28 of its record) runs out while the flapping amount is above 0 [ghidra], a timer each
// game ran for itself: an Aerocuda's Flap told apart in both directions (moblin-builder's read of survey-builder's
// build/moves-b2), and a Moth Gibdo's the same way (build/moves-b3-Zombie_Boss: the owners' 307 against the copies'
// 316, all from main+0x1c00e90). And the chemical element's: main+0x18d895c (to main+0x18d8d9b) emits an enemy's
// Chemical_Fire, Chemical_Electricity and the rest itself [ghidra]; build/moves-b2 counted the owners' 9
// Chemical_Electricity against the copies' 0.
#define PHX_CHEM(f) ((f) >= 0x18d895c && (f) < 0x18d8d9c)
// And the reaction system's: main+0x2b53610 walks up to three entries of a reaction (two of its own and the request's)
// and has each emit its asset through main+0x2b53918, whose emit main+0x2b4f2b0 calls its user's virtual with its
// handle out on its own stack as the returned value (x8, sp+8 there), the call returning to main+0x2b4f2e0, which copies
// that handle into its record and returns 2 [ghidra]. With x30 still main+0x2b4f2e0 here, the virtual came to
// main+0x340b94 by a branch, not a call: the thunk main+0x342228 does so, moving x8 to x2 and writing the invalid handle
// there first [ghidra], so x2 here is that handle out [guess: that thunk is this virtual; the other branches to
// main+0x340b94 are not read]. A Talus's ReactionEffect (a container of contact smoke gated on its contact-speed property, its ELink
// user's: on no AS slot or property trigger) comes so, at a body press and the ragdoll's landings, and a copy, whose
// body is posed and not simulated, never made it: build/moves-r2's three Talus runs had the owner A's 4, 5 and 9 and none
// in the copies' game, and over every moves-* run of the survey this caller made only ReactionEffect and an Octorok's
// ReactionWaterOut (build/moves-b11-Octarock_D) [read: their records]. A copy's own is refused with the invalid handle
// written to x2 first (pool 0xff, index -1, generation 0, as main+0x342228 writes it before its emit), so its record
// gets no stale stack word.
#define PHX_REACT 0x2b4f2e0
static int phx_from(uint32_t from) {   // (the emit's return alone: no read)
    return from == 0x340ab8 || (from >= 0x7cb438 && from < 0x7cbd9c) || (from >= 0x1c00de0 && from < 0x1c00e94) || PHX_CHEM(from) || from == PHX_REACT;
}
// And an enemy's ChemicalAttack (a Chuchu's burst): the action node main+0x233fc3c emits it through the by-key helper
// main+0x6d24a4 (its call returning to main+0x233fdc0), which calls the search-and-emit wrapper for the effect (returning
// to main+0x6d24e4) and the sound (main+0x6d2538) [ghidra]. The helper has 116 calling functions (178 sites), so the node's own return, one
// frame further up the stack, picks this one. build/phx-b2: the owners' ChemicalAttack 6 and 4 more than their copies'.
// The node reads its handle pair (+0x40 of the node) after the emit only to place and size the event (main+0x28e33e8,
// main+0x18d91ac, main+0x233fdf0), each of which checks the index for -1 and the generation first [ghidra]: a refused
// one leaves the copy's node an invalid or ended handle, and nothing of its own. The carried one is made at the copy's
// user's own place, at its key's own size: the owner's place and size are not carried.
// And a Gloom hand's MiasmaGround: its action main+0x2375b00 (a MiasmaTentacle's, the one coop_enemy_swarm.c en_swarm_hand_tinfo
// names) loads the key at main+0x2376574 (no other code loads it) and emits it through the by-key helper main+0x4f4e40
// (its call returning to main+0x2376590), whose effect and sound calls return to main+0x4f4ea4 and main+0x4f4ed8; the
// helper has 75 callers, a Link's voices among them. The helper writes the invalid pair before its emits, and the
// action stores the pair at +0x98 of its node, tests it alive (main+0xb9b684) to emit only when none is, and stops it
// (main+0x6e34e8) as it leaves, each checking the index and generation first [ghidra; the code read in build/extracted
// with capstone]: a refused one leaves the copy's node no event, so the copy's action asks again at its next update,
// refused again (counted with the refusals). moblin-builder's build/tseq-gloom: A made 10 and B 24 over the run, and
// after the take-overs the new owners 19 against the old owners' 5.
// And a ridden mount's own: its trigger pass's emits (returning to main+0x3ab168, the XLink user's action and property
// triggers, main+0x3ab0bc, its callers returning to main+0x3916e0 in main+0x390670 and to main+0x2890c0) and its foot
// component's FootStep (main+0x32a5e8).
// A rider's input drives them on its owner's horse (ReinBridle, SpursWeak, Vo_Breath_ShortWeak, Vo_Angry), which the
// copy's horse, ridden by a stand-in, never gets: build/survey-horse-mount3, B's horse ridden by B's Link made 45
// ReinBridle, 42 SpursWeak, 34 Vo_Breath_ShortWeak and 162 FootStep after the mount, A's copy 2, 0, 0 and 0. Carried,
// and the copy's own refused, while a player's Link rides it (coop_mount.c coop_mount_has_rider), and for a horse at any
// time (KIND_HORSE: a wild one, a Stal Bokoblin's, one an enemy rides): its copy makes almost none of them unridden
// either. The move tour records of 2026-11-26 (build/night-moves): Bokoblin_Bone's two wild herd horses run by B (its
// "herd: a wild horse tag" line; one ridden by a Bokoblin from the tour's forced HorseRide move, Move_Ridden), 87 and
// 89 ReinBridle and 180 and 178 FootStep by B against A's copies' 0 and 0, and 1 Vo_WaitSnort; Giant_Bone_Night's wild
// GameRomHorse12 b082939b, never ridden (Move_Normal, Wait), 29 ReinBridle and 64 FootStep while A ran it, B's copy
// none, and 18 ReinBridle, 8 SpursWeak, 7 Vo_Breath_ShortWeak while B ran it, A's copy none of them; the copies' AS ran
// every frame near (AS_update 60 a second, ours). [inferred: the horse's triggers follow its own horse control, its
// gear and speed, which a copy's switched-off AI does not run.] An enemy's AS triggers and footsteps pair 98 % and more
// and stay each game's own (above).
#define PHX_RIDE_FROM(f) ((f) == 0x3ab168 || (f) == 0x32a5e8)
// And a Zonai construct's ScraBuild_WaitEquipment, a held effect of its equipment user ([comps+0x230]): main+0x2ff1b0
// emits it by key while that user's thing in build waits (its +0x3ee4 0 or 8 through the by-key helper main+0x4f4e40 on
// the enemy's XLink, the call returning to main+0x2ff5bc; 3 through main+0x6d24a4 on the thing's own, returning to
// main+0x2ff550), only when none is alive (main+0xb9b684 on its pair at +0x4478), and stops it (main+0x6e34e8) when the
// wait ends [ghidra]. A copy's user never waits so, as its owner's equipment state is not run there: the night tour's
// build/night-moves/Zonau_Golem had each owner's (4 in B, 2 in A, every one from 0x2ff5bc) and none in the copies'
// game. No ELink or SLink trigger names the key [read: the users' tables]. Carried by the first path, the enemy's own
// users: the second emits on the thing's users, which are not the sync's (not seen in the records).
#define PHX_SCRA_VIA_ENEMY 0x2ff5bc
// And the AI node ExecuteGenericEmitEffectInputActorUpdateMtx's: main+0x231eec8 (beside the class's name, registered at
// main+0x231f0ec) emits its ELinkKeyName input on its Actor input's XLink through the by-key helper main+0x6d24a4 (the
// call returning to main+0x231ef30), its handle pair at +0x20 of the node [ghidra; the class's enter by its vtable at
// main+0x3770810, whose update main+0x231ef48 only sets the matrix and whose leave main+0x231ef98 stops the effect]. The Lynel's SpecialAttack03 module has one with the key
// Roar on the Lynel itself [read: AI/Lynel.action.SpecialAttack03.module.ainb node 1], and a copy runs no AI: in
// build/night-moves/Lynel and Lynel_D the owner B's Roar from this helper (155141.49, 165881.47) came on neither copy,
// the Roar its slot's trigger makes paired in both.
#define PHX_EMIT_NODE 0x231ef30
// And Colgera's own AI nodes (Enemy_DungeonBoss_Rito and its rematch, Rito_Underground), whose effect and sound keys are
// written in the code, not in any graph or user table: no AINB of its pack or the global AI pack holds "WarpBall" or
// "Fly_00" [read: the packs' bytes]. A copy runs no AI, so none came in its game: the enemy tour of 2026-12-18 had the
// owner A's WarpBall_Disappear 2, WarpBall 2, RushAttack 1 and Fly_00 1 on none of B's copy, and the owner B's WarpBall 2
// on none of A's (build/survey-2026-12-18/Rito_Underground, check.jsonl and check.txt) [seen].
// - ExecuteDungeonBossRitoWarpEffect: its update main+0x22af76c (beside the class's name getter main+0x22afc4c) emits
//   WarpBall (and, with its second bool input, RushAttack) through the XLink by-key hold main+0x2b7b4dc on both users
//   (its fourth argument 2), its calls returning to main+0x22af7e0, 0x22af81c, 0x22af878 and 0x22af8a4, and
//   with its first bool input clear WarpBall_Disappear through the by-key helper main+0x6d24a4, returning to
//   main+0x22af9dc; each handle is then placed at the node's +0x24 (main+0x28e33e8) [read: its code, capstone]. That the
//   update is the class's is inferred from where it lies; its keys are read.
// - ExecuteDungeonBossRitoFlySound: main+0x22a0cb4 emits Fly_00, Fly_01 and Fly_02 (its fourth argument 1: the sound user alone) through
//   main+0x2b7b4dc while each of the body shapes Spine_5, Spine_12 and Spine_19 holds, its calls returning to
//   main+0x22a0d6c, 0x22a0e0c and 0x22a0eac, and stops each (main+0x6e34e8) once its shape is gone: held loops, whose ends are
//   told as any other's [read: the code; the factory main+0x22a0b70 writes the keys and the class's vtable, whose
//   name getter main+0x22a1030 returns the class's name].
// main+0x2b7b4dc calls searchAndHold main+0x4db2c0 for each user (returning to main+0x2b7b538 and main+0x2b7b5a4); it looks
// the key up in the same table as searchAndEmit main+0x340980, which the carried one is made by, and emits only when the
// held event does not live yet [read]. Its
// call of main+0x340b94 returns to main+0x4db480; both keep a frame record (x29), so the node's own return is
// two records up the stack [read: their prologues]. main+0x2b7b4dc has 18 calling sites, main+0x4db2c0 two more
// callers: only these nodes' are taken.
// The warp's are told with their place. The node holds it as a matrix at +0x24, unit axes and a point its graph gives
// (main+0x22af71c), and gives it to the event at once after the emits returning to 0x22af7e0, 0x22af81c and 0x22af9dc
// (main+0x28e33e8, which sets the event's own matrix) [read]. Made at the copy's body instead, the exit's ball would
// show at the entrance: a carried effect comes 10 to 27 ms after its owner's, and the copy takes the warp, 122 m in that
// tour, about 80 ms after its owner [measured: the same records]. The node's handle pair, which reaches the emit as its
// x2 (the sound's 8 bytes on), tells where the node is: phx_rito_place.
#define PHX_BYNAME 0x4db480
#define PHX_XL_BYNAME(f2) ((f2) == 0x2b7b538 || (f2) == 0x2b7b5a4)
#define PHX_RITO_WARP(f3) ((f3) == 0x22af7e0 || (f3) == 0x22af81c || (f3) == 0x22af878 || (f3) == 0x22af8a4 || (f3) == 0x22af9dc)
// The place travels in the last 12 bytes of the key's field, behind a short key and its end, with pad[1] set: the word
// keeps its size, so a build that does not know it makes the effect at the copy's body.
#define PHX_F_PLACE 1
#define PHX_AT 36                          // (the place's offset in the key's field)
static int phx_rito_place(uint32_t from3, int kind, uint64_t hp, float at[3]) {   // (1: that emit's place in the world)
    uint32_t off = from3 == 0x22af7e0 ? 0x54 : from3 == 0x22af81c ? 0x74 : from3 == 0x22af9dc ? 0x64 : 0;
    if (!off || hp < 0x10000) return 0;
    uint64_t node = hp - off - (kind == 2 ? 8 : 0);
    return coop_rd(node + 0x30, &at[0], 4) && coop_rd(node + 0x40, &at[1], 4) && coop_rd(node + 0x50, &at[2], 4) && coop_finite_within(at, 3, 1e5f);
}
#define PHX_RITO_FLY(f3) ((f3) == 0x22a0d6c || (f3) == 0x22a0e0c || (f3) == 0x22a0eac)
static _Atomic uint8_t phx_c_rid[EN_N + 32];   // (32: PHX_GONE, below; the cache's horses and ridden mounts: phx_cache_tick)
static _Atomic uint32_t n_ride_sent, n_ride_refused;
static int phx_caller(uint32_t from, uint32_t from2, uint32_t from3) {
    if (from == PHX_BYNAME) return PHX_XL_BYNAME(from2) && (PHX_RITO_WARP(from3) || PHX_RITO_FLY(from3));   // (Colgera's warp and wing sounds)
    if (from != 0x340ab8) return phx_from(from);
    if (from2 == 0x6d24e4 || from2 == 0x6d2538) return from3 == 0x233fdc0 || from3 == PHX_EMIT_NODE || PHX_RITO_WARP(from3);   // (the ChemicalAttack node; the generic emit node; Colgera's WarpBall_Disappear)
    if (from2 == 0x4f4ea4 || from2 == 0x4f4ed8) return from3 == 0x2376590 || from3 == PHX_SCRA_VIA_ENEMY;   // (a Gloom hand's MiasmaGround; ScraBuild_WaitEquipment)
    return from2 >= 0x3291a0 && from2 < 0x32c33c;   // (the foot component's landing and trails)
}
static uint32_t main_off(uint64_t a) { return a >= MOD_MAIN_BASE && a - MOD_MAIN_BASE < 0x10000000ull ? (uint32_t)(a - MOD_MAIN_BASE) : 0; }
static int users_of(uint64_t actor, uint64_t *eu, uint64_t *su) {
    uint64_t xl = actor ? coop_rd_ptr(coop_actor_comps(actor) + 0x68) : 0;
    *eu = xl ? coop_rd_ptr(xl + 0x70) : 0, *su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    return xl != 0;
}
// 1 only when the memory clearly holds another actor: its generation (actor+0x10) read and another, or its name read and
// another than the one kept (aname, "" not kept). An actor being taken apart, whose users or name cannot be read, is
// still the one kept (the lead's review of ecbc471a1: users_of fails at a swarm's sleep).
static int phx_other_actor(uint64_t actor, uint32_t gen, const char *aname) {
    uint32_t g = 0;
    if (actor <= 1) return 1;
    if (coop_rd(actor + 0x10, &g, 4) && g != gen) return 1;
    if (!aname || !aname[0]) return 0;
    char nm[48];
    coop_actor_name(actor, nm, sizeof nm);
    return nm[0] && strcmp(nm, aname) != 0;
}
// A live event the game has asked to stop: the stops main+0xab5b6c (the foot component's, its trails' own when the
// speed falls) and main+0x6e34e8 (the pair's) set bit 0x10 of the event's +8, then have each of its playing assets fade
// out with the fade given (-1: each asset's own) [read]; the event is freed by its system's calc once they have, about
// 0.5 s later for a GrassTrackLoop. Its end is told here at that bit, so the copy's game stops its own with the same
// fade at the same time: told at the free, the copy began its fade about 0.54 s after its owner's ended (beh-live-one-hand,
// -two-hand and -bow, moblin-builder 2026-11-26; the copy's own fade is the same stop's, main+0x6e34e8 with -1).
static int phx_over(const uint8_t h[8]) {   // (1: gone, or asked to stop)
    if (!coop_fx_alive(h)) return 1;
    int8_t pool = (int8_t)h[0];
    int16_t ix;
    memcpy(&ix, h + 2, 2);
    uint64_t b = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395f388) + 8ull * (uint64_t)pool), st = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395f390) + 8ull * (uint64_t)pool);
    uint32_t fl = 0;
    return b && st && coop_rd(b + st * (uint64_t)ix + 8, &fl, 4) && (fl & 0x10);
}

static PlatMutex phx_lk;
static MPhysFx phx_out[PHX_OUT], phx_end[PHX_END];
static uint64_t phx_out_ns[PHX_OUT];   // (when each queued make was emitted)
static int phx_out_n, phx_end_n;
static struct { Enid id; uint32_t ev; uint8_t kind, used, told; uint8_t h[8]; char key[48]; } phx_live[PHX_LIVE];   // this game's held ones (told: its make queued to the players)
static struct { uint64_t from; MPhysFx m; } phx_in[PHX_IN];
static _Atomic uint32_t phx_in_w, phx_in_r, phx_ev;
static _Atomic uint32_t n_sent, n_made, n_ended, n_refused, n_drop_out, n_drop_end, n_untracked, n_drop_in, n_evicted, n_evicted_loop, n_aged, n_no_copy, n_unmade, n_chem_kept, n_hand_asked, n_ho_own, n_ho_carried, n_gone_refused, n_gone_dropped, n_gone_other, n_peer_skipped, n_miss_kept, n_miss_sent, n_miss_dropped, n_drop_alone;
static __thread int phx_inside;
// One chemical event (survey's build/moves-r3, Bokoblin_D): a copy's own chemical element is let make its emits (above),
// and its owner's were carried too, so a burning copy showed Chemical_Fire twice: its owner's carried one about 20 ms
// after the owner's, and its own element's about 80 ms after that, at each of the three burns [seen: the emits'
// callers, 0x340ab8 for the carried one and the element's 0x18d823c]. Its element runs its own way and does not always
// make one: build/moves-b2's copies made none of their owners' 9 Chemical_Electricity. So the owner marks a chemical
// one it tells (PHX_F_CHEM in the word's pad, 0 from an older build: made at once as before), and the copy's game
// makes it only when its copy's own element made none of that key and kind within PHX_CHEM_PAIR_NS of it: a carried one
// that finds such an own one is not made, else it waits that long for one, and is made when none came (late by that
// much). Each own one pairs one carried one. One whose end came while it waited was dropped, as a burn started after its
// end would run on until PHX_HELD_MAX_NS (the reviewer, 2026-11-25); it is now made and stopped after its owner's own
// length ("A chemical event shorter than its wait", below). Counted on the "made on its copy" line.
#define PHX_F_CHEM 1
#define PHX_CHEM_N 64
#define PHX_CHEM_PAIR_NS 300000000ull
static struct { Enid id; uint64_t ns; uint8_t kind, used; char key[48]; } chem_own[PHX_CHEM_N];   // (a copy's own chemical emits, under phx_lk)
static struct { uint64_t from, ns, end_ns; MPhysFx m; uint8_t used, ended; } chem_wait[PHX_CHEM_N];   // (end_ns: when its end was heard)   // (carried ones waiting for the copy's own; phase 0 only)
static _Atomic uint32_t n_chem_paired, n_chem_waited, n_chem_late, n_chem_ended, n_chem_full;
static int phx_make(Cpu *c, uint64_t from, const MPhysFx *mp, uint64_t now);   // (below: a told one made on its copy; its held place, -1 none)
static int chem_own_take(Enid id, uint8_t kind, const char *key, uint64_t since) {   // (an own one of that key at or after since, taken: 1)
    int hit = 0;
    plat_mutex_lock(&phx_lk);
    for (int q = 0; q < PHX_CHEM_N && !hit; q++)
        if (chem_own[q].used && chem_own[q].ns >= since && chem_own[q].kind == kind && enid_eq(chem_own[q].id, id) && !strcmp(chem_own[q].key, key)) chem_own[q].used = 0, hit = 1;
    plat_mutex_unlock(&phx_lk);
    return hit;
}

// The enemies of the sync with their users, read at phase 0 (phx_cache_tick, under en_lock and phx_lk) for the hook,
// which compares a user with them unlocked and takes phx_lk only on a match, to read the rest.
// A copy whose entry has just left the table stays in it for PHX_GONE_NS more as a copy, gone: a Gloom swarm's copy
// hands still asked for their MiasmaGround as the swarm went to sleep, after their entries had left (build/phx-b5, 3 at
// 34010.1 in B, none in A), and those asks are refused and counted as such ("gone copies' own refused"). Its actor and
// that actor's generation (actor+0x10, as coop_actor_is reads it) and name are kept with it: another actor in its memory
// (another generation or name read there) drops it at the next frame, and the hook reads the generation again before
// it refuses one, so an actor out of the sync that takes the memory within the frame runs its own. What cannot be read
// keeps it: at the swarm's sleep its users may not be readable while its late asks come (the lead's review).
#define PHX_GONE 32
#define PHX_GONE_NS 1000000000ull
static _Atomic uint64_t phx_c_eu[EN_N + PHX_GONE], phx_c_su[EN_N + PHX_GONE];
static _Atomic int phx_c_n;
static struct { Enid id; uint8_t mine, gone; uint64_t actor; uint32_t gen; char name[48]; } phx_c[EN_N + PHX_GONE];   // (under phx_lk)
// The enemies whose owner changed, here or away (phx_cache_tick, read by en_physfx_phase0). The owner last seen is kept
// per enemy id (phx_own) for PHX_OWN_NS after it was last in the table, so a change is seen even when the enemy was not
// listed in between (its users not read for a frame, its actor bound again) (code review, 2026-11-25).
#define PHX_CHG 32
#define PHX_OWN_NS 10000000000ull
static struct { Enid id; uint8_t mine; } phx_chg[PHX_CHG];
static int phx_chg_n;
static struct { Enid id; uint8_t mine; uint64_t ns; } phx_own[2 * EN_N];
static int phx_own_n;
static void phx_owners(uint64_t me, uint64_t now) {   // (under phx_lk)
    static int16_t hint[EN_N];   // (the en_tab row's place in phx_own last frame: checked, else searched)
    phx_chg_n = 0;
    for (int i = 0; i < EN_N; i++) {
        if (!en_tab[i].used || !en_tab[i].owner) continue;
        Enid id = en_tab[i].id;
        uint8_t mine = en_tab[i].owner == me;
        int q = hint[i];
        if (q < 0 || q >= phx_own_n || !enid_eq(phx_own[q].id, id)) for (q = 0; q < phx_own_n && !enid_eq(phx_own[q].id, id); q++) {}
        if (q == phx_own_n) {
            if (q == 2 * EN_N) continue;
            phx_own[q].id = id, phx_own[q].mine = mine, phx_own_n++;
        } else if (phx_own[q].mine != mine && phx_chg_n < PHX_CHG) {   // (no room this frame: seen at the next)
            phx_chg[phx_chg_n].id = id, phx_chg[phx_chg_n++].mine = mine;
            phx_own[q].mine = mine;
        }
        phx_own[q].ns = now, hint[i] = (int16_t)q;
    }
    for (int q = 0; q < phx_own_n; q++) if (now - phx_own[q].ns > PHX_OWN_NS) phx_own[q--] = phx_own[--phx_own_n];
}
static void phx_cache_tick(void) {
    uint64_t me = coop_ctr_me();
    int n = 0;
    static struct { Enid id; uint8_t mine; uint64_t eu, su, actor; uint32_t gen; char name[48]; } prev[EN_N];
    static int prev_n;
    static struct { Enid id; uint64_t eu, su, ns, actor; uint32_t gen; char name[48], aname[48]; } gone[PHX_GONE];
    static int gone_n;
    uint64_t now = plat_now_ns();
    plat_mutex_lock(&phx_lk);
    if (me) phx_owners(me, now); else phx_chg_n = 0;
    for (int i = 0; i < EN_N && me; i++) {
        uint64_t a = en_tab[i].used && en_tab[i].cell >= 0 && en_tab[i].owner ? en_tab[i].actor : 0, eu = 0, su = 0;
        if (a < 0x10000 || !users_of(a, &eu, &su) || (!eu && !su)) continue;
        phx_c[n].id = en_tab[i].id, phx_c[n].mine = en_tab[i].owner == me, phx_c[n].gone = 0, phx_c[n].actor = a, phx_c[n].gen = en_tab[i].gen;
        atomic_store_explicit(&phx_c_rid[n], (uint8_t)((coop_mount_has_rider(i) || en_tab[i].kind == KIND_HORSE)), memory_order_relaxed);
        snprintf(phx_c[n].name, sizeof phx_c[n].name, "%s", en_tab[i].name);
        atomic_store_explicit(&phx_c_eu[n], eu, memory_order_relaxed), atomic_store_explicit(&phx_c_su[n], su, memory_order_relaxed);
        n++;
    }
    int live_n = n;
    for (int q = 0; q < prev_n; q++) {   // (a copy listed last frame and not now: gone, kept PHX_GONE_NS)
        if (prev[q].mine) continue;
        int still = 0;
        for (int k = 0; k < live_n && !still; k++) still = enid_eq(phx_c[k].id, prev[q].id);
        if (still || gone_n >= PHX_GONE) continue;
        gone[gone_n].id = prev[q].id, gone[gone_n].eu = prev[q].eu, gone[gone_n].su = prev[q].su, gone[gone_n].ns = now;
        gone[gone_n].actor = prev[q].actor, gone[gone_n].gen = prev[q].gen;
        coop_actor_name(prev[q].actor, gone[gone_n].aname, sizeof gone[gone_n].aname);   // ("" when not read: the generation alone)
        memcpy(gone[gone_n].name, prev[q].name, sizeof gone[gone_n].name);
        gone_n++;
    }
    for (int q = 0; q < gone_n; q++) {
        int back = 0;   // (listed again, or its users another listed enemy's now: dropped)
        for (int k = 0; k < live_n && !back; k++) back = enid_eq(phx_c[k].id, gone[q].id) || (gone[q].eu && phx_c_eu[k] == gone[q].eu) || (gone[q].su && phx_c_su[k] == gone[q].su);
        int other = phx_other_actor(gone[q].actor, gone[q].gen, gone[q].aname);   // (another actor in its memory: dropped, counted)
        if (!back && other) atomic_fetch_add_explicit(&n_gone_dropped, 1, memory_order_relaxed);
        if (back || other || now - gone[q].ns > PHX_GONE_NS) { gone[q] = gone[--gone_n]; q--; continue; }
        phx_c[n].id = gone[q].id, phx_c[n].mine = 0, phx_c[n].gone = 1, phx_c[n].actor = gone[q].actor, phx_c[n].gen = gone[q].gen;
        atomic_store_explicit(&phx_c_rid[n], 0, memory_order_relaxed);
        memcpy(phx_c[n].name, gone[q].name, sizeof phx_c[n].name);
        atomic_store_explicit(&phx_c_eu[n], gone[q].eu, memory_order_relaxed), atomic_store_explicit(&phx_c_su[n], gone[q].su, memory_order_relaxed);
        n++;
    }
    for (int k = n; k < atomic_load_explicit(&phx_c_n, memory_order_relaxed); k++)
        atomic_store_explicit(&phx_c_eu[k], 0, memory_order_relaxed), atomic_store_explicit(&phx_c_su[k], 0, memory_order_relaxed);
    atomic_store(&phx_c_n, n);
    for (int k = 0; k < live_n; k++) {
        prev[k].id = phx_c[k].id, prev[k].mine = phx_c[k].mine, prev[k].eu = phx_c_eu[k], prev[k].su = phx_c_su[k];
        prev[k].actor = phx_c[k].actor, prev[k].gen = phx_c[k].gen;
        memcpy(prev[k].name, phx_c[k].name, sizeof prev[k].name);
    }
    prev_n = live_n;
    plat_mutex_unlock(&phx_lk);
}

static int put(MPhysFx *q, int *n, int cap, _Atomic uint32_t *drops, Enid id, uint32_t ev, uint8_t kind, uint8_t mode, const char *key) {   // (under phx_lk) 1: queued
    if (*n >= cap) { atomic_fetch_add_explicit(drops, 1, memory_order_relaxed); return 0; }
    MPhysFx *m = &q[(*n)++];
    memset(m, 0, sizeof *m);
    m->id = id, m->ev = ev, m->kind = kind, m->mode = mode;
    snprintf(m->key, sizeof m->key, "%s", key);
    return 1;
}

// A copy's refused landing, kept as a landing for its feet (the lead's Bokoblin items, 2026-11-26). The foot component
// main+0x3291a0 makes FootStep_Land through the wrapper (its call returning to main+0x32b448) and only when that emit
// gives back a live handle sets +0x98, the clock of its last step, and +0xac to its clock +0xa8; each foot's FootStep
// then comes only when the clock is more than 2.0 past +0x98, so a landing's touch-down makes no step [read: that
// function, its land test and its foot loop]. A copy's own landing is refused here, its owner's carried, so its feet
// stepped at the touch-down: in beh-night-bokoblin-one-hand-chase and -swap-nearer every Land a copy played was
// followed 65 to 100 ms later by two FootSteps in one frame, the owners' own Lands never, and those were all of the
// copies' "effects made the owner had not" (FootStep 59 against 70, 77 against 87, 46 against 52, 41 against 47)
// [seen]. So the refusal writes both as the live handle would. Not done: the rest of that path (BushTrack, carried
// from the owner anyway, and main+0x1c011e0's call with 2.0, not read). The component is the copy's own
// ([comps+0x468]), in the update that called this emit on its own thread.
#define PHX_FOOT_LAND 0x32b448
static _Atomic uint32_t n_foot_land;
static void phx_foot_landed(uint64_t actor) {
    if (actor < 0x10000) return;
    uint64_t F = coop_rd_ptr(coop_actor_comps(actor) + 0x468);
    float clk = 0;
    if (F < 0x10000 || !coop_rd(F + 0xa8, &clk, 4) || !isfinite(clk)) return;
    mem_guest_write(F + 0x98, &clk, 4), mem_guest_write(F + 0xac, &clk, 4);
    uint32_t q = atomic_fetch_add_explicit(&n_foot_land, 1, memory_order_relaxed);
    if (q < 5 || !((q + 1) % 200)) rt_log("coop: en: physfx: a copy's own landing refused, kept for its feet: %llx's foot component's last step set to its clock %.2f (%u so far)", (unsigned long long)actor, clk, q + 1);
}
// Its owner's landing made on the copy (history/PLAN.md E40). No copy's own landing came in any kept record (the line above is in
// none): its body is not a falling one, so its feet knew of no landing, and the two steps came all the same. The carried one
// comes ahead of the copy's own touch-down by what the copy trails its owner (build/pose58b/Bokoblin, pb7e0b287bfe7c1d8,
// copy in A: the owner's Land at 11741.77, made here at 11741.78, the copy's two FootSteps at 11741.86; the same at every
// landing of six Bokoblins, all of the 5 to 13 % of effects their owners had not). A foot's step comes only when the clock
// is more than 2.0 from +0x98, either side [read: the foot loop takes the absolute difference], the clock's units 30 a
// second, so +0x98 is put at the clock of the touch-down, that much ahead, and no further than FOOT_AHEAD: a copy's clock
// stands at times (its update returns before it steps it; 76 of 225 looks at the copies of build/run2-1130/Bokoblin B read it
// under 28 a second, down to 3.7), and +0x98 put 2.3 ahead of one that stood through the fall was itself more than 2.0 off:
// 31 of 61 landings carried to the Bokoblins' copies in both games there were followed by the two steps all the same, every one of the jump
// attack's (85be04c4), at 64 to 83 ms.
static _Atomic uint32_t n_foot_carried;
static void phx_foot_carried(uint64_t actor, int cell) {
    uint64_t F = actor > 0x10000 ? coop_rd_ptr(coop_actor_comps(actor) + 0x468) : 0;
    int64_t T = en_pose_T_of(cell), lag = T ? (int64_t)coop_sess_frame_ns() - T : 80000000ll;
    float clk = 0;
    if (lag < 0) lag = 0;
    if (lag > 500000000ll) lag = 500000000ll;
    if (F < 0x10000 || !coop_rd(F + 0xa8, &clk, 4) || !isfinite(clk)) return;
    #define FOOT_AHEAD 1.9f
    float at = clk + (float)(lag / 1e9 * 30.0);
    if (at > clk + FOOT_AHEAD) at = clk + FOOT_AHEAD;
    mem_guest_write(F + 0x98, &at, 4);
    uint32_t q = atomic_fetch_add_explicit(&n_foot_carried, 1, memory_order_relaxed);
    if (q < 5 || !((q + 1) % 200)) rt_log("coop: en: physfx: a landing carried to a copy, its feet's last step put at its touch-down: %llx, clock %.2f, %.0f ms on (%u so far)", (unsigned long long)actor, clk, lag / 1e6, q + 1);
}
// From coop_spawn.c at main+0x340b94's entry. 1: handled here (the emit made, or refused); 0: run on.
int coop_physfx_emit(Cpu *c) {
    if (phx_inside || !atomic_load_explicit(&en_active, memory_order_relaxed)) return 0;   // (the setting first: off reads nothing)
    uint64_t u = c->x[0];
    if (u < 0x10000 || c->x[1] < 0x10000) return 0;
    uint32_t from = main_off(c->x[30]);
    int ride_from = PHX_RIDE_FROM(from);
    if (!phx_from(from) && from != PHX_BYNAME && !ride_from) return 0;   // (the registers first: every actor's foot, contact and chemical emits come here)
    int n = atomic_load_explicit(&phx_c_n, memory_order_acquire), k = 0, kind = 0;
    for (; k < n && !kind; k++) kind = u == atomic_load_explicit(&phx_c_eu[k], memory_order_relaxed) ? 1 : u == atomic_load_explicit(&phx_c_su[k], memory_order_relaxed) ? 2 : 0;
    if (!kind) return 0;   // (no enemy of the sync's: nothing read)
    k--;
    if (ride_from && !atomic_load_explicit(&phx_c_rid[k], memory_order_relaxed)) return 0;   // (not a ridden mount: each game's own)
    uint64_t fp = (from == 0x340ab8 || from == PHX_BYNAME) && c->x[29] > 0x10000 ? c->x[29] : 0;   // (the stack's frame records: the wrapper's, then its caller's)
    uint32_t from2 = fp ? main_off(coop_rd_ptr(fp + 8)) : 0, from3 = 0;
    if (from2 == 0x6d24e4 || from2 == 0x6d2538 || from2 == 0x4f4ea4 || from2 == 0x4f4ed8 || (from == PHX_BYNAME && PHX_XL_BYNAME(from2))) { uint64_t up = coop_rd_ptr(fp); from3 = up > 0x10000 ? main_off(coop_rd_ptr(up + 8)) : 0; }
    if (!ride_from && !phx_caller(from, from2, from3)) return 0;
    char key[48] = "";
    uint64_t entry = coop_rd_ptr(c->x[1]), kp = entry > 0x10000 ? coop_rd_ptr(entry) : 0;
    if (kp > 0x10000) coop_rd(kp, key, sizeof key - 1);
    key[sizeof key - 1] = 0;
    for (char *q = key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    if (!key[0]) return 0;
    plat_mutex_lock(&phx_lk);
    int ok = k < atomic_load_explicit(&phx_c_n, memory_order_relaxed) && (kind == 1 ? phx_c_eu[k] : phx_c_su[k]) == u;   // (still the one compared)
    Enid id = phx_c[k].id;
    int mine = phx_c[k].mine, gone_copy = phx_c[k].gone;
    uint64_t g_actor = phx_c[k].actor;
    uint32_t g_gen = phx_c[k].gen;
    char name[48];
    snprintf(name, sizeof name, "%s", phx_c[k].name);
    plat_mutex_unlock(&phx_lk);
    if (!ok) return 0;   // (the cache was rebuilt meanwhile: left to the game this once)
    if (mine) {   // (run here: made, then told)
        uint64_t hp = c->x[2];
        float at[3];
        int placed = phx_rito_place(from3, kind, hp, at) && strlen(key) < PHX_AT;   // (read before the emit changes the registers)
        phx_inside = 1, c->pc = MOD_MAIN_BASE + 0x340b94;
        rt_dispatch(c);
        phx_inside = 0;
        uint8_t h[8] = {0};
        uint32_t ev = atomic_fetch_add_explicit(&phx_ev, 1, memory_order_relaxed) + 1;
        int live = hp > 0x10000 && coop_rd(hp, h, 8) && coop_fx_alive(h);
        plat_mutex_lock(&phx_lk);
        int queued = put(phx_out, &phx_out_n, PHX_OUT, &n_drop_out, id, ev, (uint8_t)kind, 1, key);
        if (queued) phx_out_ns[phx_out_n - 1] = plat_now_ns(), phx_out[phx_out_n - 1].pad[0] = PHX_CHEM(from) ? PHX_F_CHEM : 0;
        if (queued && placed) phx_out[phx_out_n - 1].pad[1] = PHX_F_PLACE, memcpy(phx_out[phx_out_n - 1].key + PHX_AT, at, sizeof at);
        if (queued && live) {   // (a live event whose make is queued: kept, to tell its end; none free: counted, the copy's game stops it by age)
            int j = 0;
            while (j < PHX_LIVE && phx_live[j].used) j++;
            if (j < PHX_LIVE) phx_live[j].used = 1, phx_live[j].told = 0, phx_live[j].id = id, phx_live[j].ev = ev, phx_live[j].kind = (uint8_t)kind, memcpy(phx_live[j].h, h, 8), snprintf(phx_live[j].key, sizeof phx_live[j].key, "%s", key);
            else atomic_fetch_add_explicit(&n_untracked, 1, memory_order_relaxed);
        }
        plat_mutex_unlock(&phx_lk);
        if (ride_from) {
            uint32_t q = atomic_fetch_add_explicit(&n_ride_sent, 1, memory_order_relaxed);
            if (q < 5 || !((q + 1) % 200)) rt_log("coop: en: physfx: ride: %s %016llx, a horse or ridden, run here: its '%s' told to its copies (%u so far; %u copies' own refused)", name, (unsigned long long)id.a, key, q + 1, atomic_load(&n_ride_refused));
        }
        return 1;
    }
    if (from == PHX_REACT && c->x[2] > 0x10000) {   // (a reaction's emit refused below or run on: its handle invalid first, above)
        static const uint8_t inv[8] = {0xff, 0, 0xff, 0xff, 0, 0, 0, 0};
        mem_guest_write(c->x[2], inv, sizeof inv);
    }
    if (ride_from && !gone_copy) {   // (a ridden mount's copy: its own trigger and foot emits refused, its owner's carried)
        uint32_t q = atomic_fetch_add_explicit(&n_ride_refused, 1, memory_order_relaxed);
        if (q < 5 || !((q + 1) % 200)) rt_log("coop: en: physfx: ride: the copy of %s %016llx, ridden: its own '%s' not made: its owner's are carried (%u so far)", name, (unsigned long long)id.a, key, q + 1);
        return 1;
    }
    if (PHX_CHEM(from)) {   // (the element reads its handle: not refused, above; kept for its owner's carried one, "One chemical event")
        atomic_fetch_add_explicit(&n_chem_kept, 1, memory_order_relaxed);
        if (!gone_copy) {
            uint64_t t = plat_now_ns();
            plat_mutex_lock(&phx_lk);
            int j = 0;
            for (int q = 0; q < PHX_CHEM_N; q++) {   // (a free place, else the oldest)
                if (!chem_own[q].used) { j = q; break; }
                if (chem_own[q].ns < chem_own[j].ns) j = q;
            }
            chem_own[j].used = 1, chem_own[j].id = id, chem_own[j].kind = (uint8_t)kind, chem_own[j].ns = t;
            snprintf(chem_own[j].key, sizeof chem_own[j].key, "%s", key);
            plat_mutex_unlock(&phx_lk);
        }
        return 0;
    }
    // (a copy here: its own refused, its owner's carried instead)
    if (gone_copy) {   // (a copy whose entry has just left the table: above)
        if (phx_other_actor(g_actor, g_gen, NULL)) { atomic_fetch_add_explicit(&n_gone_other, 1, memory_order_relaxed); return 0; }   // (another actor in its memory since the frame began: its own)
        uint32_t q = atomic_fetch_add_explicit(&n_gone_refused, 1, memory_order_relaxed);
        if (q < 10 || (q & 1023) == 0) rt_log("coop: en: physfx: the copy of %s %016llx, gone from the table just now: its own '%s' not made (%u gone copies' own refused; %u gone ones dropped as another actor took their place, %u emits of such left to run)", name, (unsigned long long)id.a, key, q + 1, atomic_load(&n_gone_dropped), atomic_load(&n_gone_other));
        return 1;
    }
    if (from3 == 0x2376590) {   // (a copy hand's MiasmaGround: asked again at each update while its action runs, counted apart)
        uint32_t q = atomic_fetch_add_explicit(&n_hand_asked, 1, memory_order_relaxed);
        if (q < 3 || (q & 4095) == 0) rt_log("coop: en: physfx: the copy hand %s %016llx: its own '%s' not made: its owner's are carried (%u asks refused so far)", name, (unsigned long long)id.a, key, q + 1);
        return 1;
    }
    if (from2 == PHX_FOOT_LAND && !strcmp(key, "FootStep_Land")) phx_foot_landed(g_actor);   // (its foot component's own landing kept)
    uint32_t r = atomic_fetch_add_explicit(&n_refused, 1, memory_order_relaxed);
    if (r < 10 || (r & 4095) == 0) rt_log("coop: en: physfx: the copy of %s %016llx: its own '%s' not made: its owner's are carried (%u refused so far)", name, (unsigned long long)id.a, key, r + 1);
    return 1;
}

// From coop_enemy_fx.c en_fx_msg: one heard, kept for phase 0. 1: it was one.
int coop_physfx_msg(const CoopCtrMsg *msg) {
    if (msg->type != ENM_PHYSFX) return 0;
    const MPhysFx *m = (const MPhysFx *)msg->d;
    if (msg->len != (int)sizeof *m || !memchr(m->key, 0, sizeof m->key) || (m->kind != 1 && m->kind != 2) || (m->mode != 1 && m->mode != 2)) return 1;
    uint32_t w = atomic_load(&phx_in_w);
    if (w - atomic_load(&phx_in_r) >= PHX_IN) { atomic_fetch_add_explicit(&n_drop_in, 1, memory_order_relaxed); return 1; }
    phx_in[w % PHX_IN].from = msg->from, phx_in[w % PHX_IN].m = *m;
    atomic_store(&phx_in_w, w + 1);
    return 1;
}

// The copies' made ones: a held one is stopped at its end.
static struct { uint64_t from, actor, ns, stop_at; Enid id; uint32_t ev; uint8_t kind, loop; _Alignas(16) uint8_t h[16]; } held[PHX_HELD];   // (stop_at: a made one to stop then, 0 at its end word: "A chemical event shorter than its wait")
static void stop(Cpu *c, int j) {
    if (held[j].actor) coop_fx_stop(c, (uint64_t)(uintptr_t)held[j].h);
    held[j].ev = 0, held[j].actor = 0;
}
static int held_alive(int j) { return coop_fx_alive(held[j].h + (held[j].kind == 1 ? 0 : 8)); }
// A place for a new one: a free place, else one whose event ended by itself, else the oldest short one, else the oldest.
static int held_place(Cpu *c) {
    static int next;
    for (int k = 0; k < PHX_HELD; k++, next = (next + 1) % PHX_HELD) if (!held[next].actor) return next;
    int old = -1, old_loop = -1;
    for (int j = 0; j < PHX_HELD; j++) {
        if (!held_alive(j)) { held[j].ev = 0, held[j].actor = 0; return j; }   // (ended: nothing to stop)
        int *o = held[j].loop ? &old_loop : &old;
        if (*o < 0 || held[j].ns < held[*o].ns) *o = j;
    }
    int j = old >= 0 ? old : old_loop;
    stop(c, j);   // (stopped before its place is reused)
    atomic_fetch_add_explicit(old >= 0 ? &n_evicted : &n_evicted_loop, 1, memory_order_relaxed);
    return j;
}
// The table entry of a copy here of that enemy, run by that game (-1 none).
static int copy_entry(Enid id, uint64_t owner) {
    uint64_t me = coop_ctr_me();
    for (int i = 0; i < EN_N; i++)
        if (en_tab[i].used && enid_eq(en_tab[i].id, id) && en_tab[i].owner == owner && owner != me && en_tab[i].cell >= 0 && en_tab[i].actor) return i;
    return -1;
}

// At a hand-over each side's held events of that enemy end at once, so the new owner's own make is the only one: the
// game that let it go stops its own still running (a Gloom hand's MiasmaGround, held by its action until the action
// leaves, a GrassTrackLoop) by the game's stop main+0x6e34e8, and its end is told as any other's (the live scan below);
// the game that took it stops the carried ones it held from the old owner, which the once-a-second pass would stop
// only up to a second later. The emitter that held a stopped one finds it ended (a Gloom hand's action tests its pair
// alive, main+0xb9b684) and, a copy now, is refused if it asks again.
static void phx_handover(Cpu *c) {
    static _Alignas(16) uint8_t pair[16];
    for (int k = 0; k < phx_chg_n; k++) {
        Enid id = phx_chg[k].id;
        if (phx_chg[k].mine) {   // (taken here: the old owner's carried ones stopped)
            for (int j = 0; j < PHX_HELD; j++) if (held[j].actor && enid_eq(held[j].id, id)) stop(c, j), atomic_fetch_add_explicit(&n_ho_carried, 1, memory_order_relaxed);
            continue;
        }
        for (int j = 0; j < PHX_LIVE; j++) {   // (let go: this game's own still running stopped)
            plat_mutex_lock(&phx_lk);
            int hit = phx_live[j].used && enid_eq(phx_live[j].id, id) && coop_fx_alive(phx_live[j].h);
            uint8_t kind = phx_live[j].kind;
            if (hit) {
                coop_fx_pair_blank(pair);
                memcpy(pair + (kind == 1 ? 0 : 8), phx_live[j].h, 8);
            }
            plat_mutex_unlock(&phx_lk);
            if (!hit) continue;
            coop_fx_stop(c, (uint64_t)(uintptr_t)pair);
            uint32_t q = atomic_fetch_add_explicit(&n_ho_own, 1, memory_order_relaxed);
            if (q < 10 || (q & 1023) == 0) rt_log("coop: en: physfx: %016llx handed over: this game's own '%s' still running stopped (%u so far; %u carried ones stopped where taken)",
                                                  (unsigned long long)id.a, phx_live[j].key, q + 1, atomic_load(&n_ho_carried));
        }
    }
}

// Phase 0 (coop_enemy_copy.c en_copy_phase0, under en_lock): the users the hook compares; what was queued, then this
// game's held ones that ended, told; the other games' told ones made or ended on the copies here.
static uint32_t snd_peak, snd_wait_frames, snd_ends_waited, snd_makes_waited;   // (the send budget's numbers: en_physfx_phase0's line)
static int snd_budget;
void en_physfx_phase0(Cpu *c) {
    phx_cache_tick();
    phx_handover(c);
    static MPhysFx out[PHX_SEND_MAX];
    // (the ends a stalled player missed, kept for it alone and sent first once it has room again; a player not ready
    // any more has its own dropped, counted: the lead's review of 8a3bcbd9b)
    static struct { MPhysFx m[PHX_MISS]; int n; } miss[COOP_MAX_PLAYERS + 1];
    int served[COOP_MAX_PLAYERS + 1] = {0}, ready[COOP_MAX_PLAYERS + 1] = {0}, rooms[COOP_MAX_PLAYERS + 1] = {0}, nready = 0, nserve = 0, room = PHX_SEND_MAX, n = 0, e = 0;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {   // (each ready player's own room: a stalled one skipped, the others served)
        int r = en_out_room_of(id);
        if (r < 0) {
            if (miss[id].n) atomic_fetch_add_explicit(&n_miss_dropped, (uint32_t)miss[id].n, memory_order_relaxed), miss[id].n = 0;
            continue;
        }
        nready++, rooms[id] = r, ready[id] = 1;
        if (r - PHX_SEND_KEEP >= PHX_PEER_MIN) served[id] = 1, nserve++, room = r - PHX_SEND_KEEP < room ? r - PHX_SEND_KEEP : room;
    }
    int budget = nserve ? room : 0;   // (every ready player stalled: the frame waits)
    plat_mutex_lock(&phx_lk);
    uint64_t t0 = plat_now_ns();   // (under the lock: every queued make's time is before it)
    if (!nready) {   // (no player to tell, alone or before a join: the queue drained as before, no stale backlog for a later one; counted)
        uint32_t d = (uint32_t)(phx_out_n + phx_end_n);
        for (int j = 0; j < PHX_LIVE; j++) phx_live[j].used = 0;
        phx_out_n = phx_end_n = 0;
        plat_mutex_unlock(&phx_lk);
        if (d) atomic_fetch_add_explicit(&n_drop_alone, d, memory_order_relaxed);
        goto told;
    }
    for (int j = 0; j < PHX_LIVE; j++) if (phx_live[j].used && phx_live[j].told && phx_over(phx_live[j].h)) {   // (an end only once its make has gone; at the stop, phx_over)
        if (phx_end_n >= PHX_END) { atomic_fetch_add_explicit(&n_drop_end, 1, memory_order_relaxed); continue; }   // (kept, told when there is room)
        phx_live[j].used = 0;
        put(phx_end, &phx_end_n, PHX_END, &n_drop_end, phx_live[j].id, phx_live[j].ev, phx_live[j].kind, 2, phx_live[j].key);
    }
    e = phx_end_n < budget ? phx_end_n : budget;   // (the ends first: each one's make went in an earlier frame)
    memcpy(out, phx_end, sizeof *out * (size_t)e), n = e;
    memmove(phx_end, phx_end + e, sizeof *phx_end * (size_t)(phx_end_n - e)), phx_end_n -= e;
    int w = 0;
    for (int q = 0; q < phx_out_n; q++) {   // (then the makes, in order; a one-shot that waited too long dropped, and its end with it; a live one, a loop, kept)
        int stale = t0 - phx_out_ns[q] > PHX_OUT_WAIT_NS;
        for (int j = 0; j < PHX_LIVE && stale; j++) if (phx_live[j].used && !phx_live[j].told && phx_live[j].ev == phx_out[q].ev) stale = !coop_fx_alive(phx_live[j].h);
        if (!stale && n < budget) {
            out[n++] = phx_out[q];
            for (int j = 0; j < PHX_LIVE; j++) if (phx_live[j].used && !phx_live[j].told && phx_live[j].ev == phx_out[q].ev) { phx_live[j].told = 1; break; }
            continue;
        }
        if (stale) {
            atomic_fetch_add_explicit(&n_drop_out, 1, memory_order_relaxed);
            for (int j = 0; j < PHX_LIVE; j++) if (phx_live[j].used && !phx_live[j].told && phx_live[j].ev == phx_out[q].ev) { phx_live[j].used = 0; break; }
            continue;
        }
        phx_out[w] = phx_out[q], phx_out_ns[w++] = phx_out_ns[q];   // (kept for the next frame)
    }
    phx_out_n = w;
    int left_e = phx_end_n, left_m = w;
    plat_mutex_unlock(&phx_lk);
    if ((uint32_t)n > snd_peak) snd_peak = (uint32_t)n;
    if (left_e || left_m) snd_wait_frames++, snd_ends_waited += (uint32_t)left_e, snd_makes_waited += (uint32_t)left_m;
    snd_budget = budget;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        if (served[id] && miss[id].n) {   // (its missed ends first, as its room allows past this frame's)
            int k = rooms[id] - PHX_SEND_KEEP - n;
            if (k > miss[id].n) k = miss[id].n;
            for (int q = 0; q < k; q++) en_send(id, ENM_PHYSFX, &miss[id].m[q], (int)sizeof miss[id].m[q]);
            if (k > 0) memmove(miss[id].m, miss[id].m + k, sizeof *miss[id].m * (size_t)(miss[id].n - k)), miss[id].n -= k, atomic_fetch_add_explicit(&n_miss_sent, (uint32_t)k, memory_order_relaxed);
        }
        if (!served[id] && ready[id] && n) {   // (stalled: this frame's ends kept for it, its makes not sent, both counted)
            for (int q = 0; q < e; q++) {
                if (miss[id].n < PHX_MISS) miss[id].m[miss[id].n++] = out[q], atomic_fetch_add_explicit(&n_miss_kept, 1, memory_order_relaxed);
                else atomic_fetch_add_explicit(&n_miss_dropped, 1, memory_order_relaxed);
            }
            atomic_fetch_add_explicit(&n_peer_skipped, (uint32_t)(n - e), memory_order_relaxed);
        }
    }
    if (n) {
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) if (served[id]) for (int k = 0; k < n; k++) en_send(id, ENM_PHYSFX, &out[k], (int)sizeof out[k]);
        uint32_t s = atomic_fetch_add_explicit(&n_sent, (uint32_t)n, memory_order_relaxed);
        if (s < 5 || (s & ~0x3ffu) != ((s + (uint32_t)n) & ~0x3ffu))
            rt_log("coop: en: physfx: this game's enemies' physics and contact effects told to the other games: %u so far (dropped: %u makes, %u ends held back, %u held ones untracked; %u of the copies' own chemical ones kept, %u copy hands' MiasmaGround asks refused)",
                   s + (uint32_t)n, atomic_load(&n_drop_out), atomic_load(&n_drop_end), atomic_load(&n_untracked), atomic_load(&n_chem_kept), atomic_load(&n_hand_asked));
    }
told:;
    {   // (the send budget's numbers, a line every 10 s while any changed: the most told in a frame, the frames that left
        // some for the next and the ends and makes so left (each counted at every frame it waited), and the drops and
        // keeps of a stalled player's and of a game with no player to tell, which the drain path counts too: the lead's
        // review of 4c4df6c35)
        static uint64_t said_ns, said_sig;
        uint64_t tn = plat_now_ns();
        uint64_t sig = (uint64_t)snd_peak + snd_wait_frames * 3ull + snd_ends_waited * 5ull + snd_makes_waited * 7ull + atomic_load(&n_drop_out) * 11ull + atomic_load(&n_peer_skipped) * 13ull +
                       atomic_load(&n_miss_kept) * 17ull + atomic_load(&n_miss_sent) * 19ull + atomic_load(&n_miss_dropped) * 23ull + atomic_load(&n_drop_alone) * 29ull;
        if (tn - said_ns >= 10000000000ull && sig != said_sig) {
            said_ns = tn, said_sig = sig;
            rt_log("coop: en: physfx: sends: at most %u told in a frame (budget %d now, %d at most); %u frames left some for the next: ends waiting a frame %u, makes %u (frame-counts); %u makes dropped; a stalled player's makes not sent %u, its ends kept %u (sent later %u, dropped %u); dropped with no player to tell %u",
                   snd_peak, snd_budget, PHX_SEND_MAX, snd_wait_frames, snd_ends_waited, snd_makes_waited, atomic_load(&n_drop_out), atomic_load(&n_peer_skipped),
                   atomic_load(&n_miss_kept), atomic_load(&n_miss_sent), atomic_load(&n_miss_dropped), atomic_load(&n_drop_alone));
        }
    }
    uint64_t now = plat_now_ns();
    static uint64_t aged_at;
    if (now - aged_at > 1000000000ull) {   // (once a second: ended ones freed, live old ones taken as loops, and one heard no end for PHX_HELD_MAX_NS, or whose enemy is no longer a copy here, stopped)
        aged_at = now;
        for (int j = 0; j < PHX_HELD; j++) if (held[j].actor) {
            int i = copy_entry(held[j].id, held[j].from);
            if (i < 0 || en_tab[i].actor != held[j].actor) {   // (taken over, let go or gone: stopped if its actor is still this one)
                if (en_cell_of(held[j].actor)) stop(c, j); else held[j].ev = 0, held[j].actor = 0;
                atomic_fetch_add_explicit(&n_aged, 1, memory_order_relaxed);
            } else if (!held_alive(j)) held[j].ev = 0, held[j].actor = 0;
            else if (now - held[j].ns > PHX_HELD_MAX_NS) stop(c, j), atomic_fetch_add_explicit(&n_aged, 1, memory_order_relaxed);
            else if (now - held[j].ns > PHX_LOOP_NS) held[j].loop = 1;
        }
    }
    for (int j = 0; j < PHX_HELD; j++)   // (made ones with a length of their own: "A chemical event shorter than its wait")
        if (held[j].actor && held[j].stop_at && now >= held[j].stop_at) {
            held[j].stop_at = 0;
            if (held_alive(j)) stop(c, j); else held[j].ev = 0, held[j].actor = 0;
        }
    for (int q = 0; q < PHX_CHEM_N; q++) {   // (carried chemical ones waiting: "One chemical event")
        if (!chem_wait[q].used) continue;
        if (chem_own_take(chem_wait[q].m.id, chem_wait[q].m.kind, chem_wait[q].m.key, chem_wait[q].ns - PHX_CHEM_PAIR_NS)) { chem_wait[q].used = 0, atomic_fetch_add_explicit(&n_chem_paired, 1, memory_order_relaxed); continue; }
        if (now - chem_wait[q].ns <= PHX_CHEM_PAIR_NS) continue;
        chem_wait[q].used = 0;
        if (chem_wait[q].ended) {
            // A chemical event shorter than its wait (the lead's Fire Chuchu item, 2026-11-27): a wet Fire Chuchu's element
            // lit for one frame and went out the next (coop_elem's "normal -> burning (mine)" and back 16 ms later), its
            // Chemical_Fire's make and end both heard while the make waited here, and dropped: build/chuchufire-gen1's
            // copy game, "5 ended while waiting dropped", the 5 of its owner's 10 missing. So it is made after its wait
            // as one that ended late is, and stopped after its owner's own length (its end heard after its make, at least a
            // frame, at most the wait), as an effect only: the copy's element is not lit, so a burn its owner had for a
            // frame touches no Link here. Counted apart ("ended while waiting made for their length"). Known: the wait keeps no actor or generation, so an
            // enemy re-made under its Enid within the wait could show one such short flash (the lead's review of f32d81fec).
            uint64_t dur = chem_wait[q].end_ns > chem_wait[q].ns ? chem_wait[q].end_ns - chem_wait[q].ns : 0;
            if (dur < 16666667ull) dur = 16666667ull;
            if (dur > PHX_CHEM_PAIR_NS) dur = PHX_CHEM_PAIR_NS;
            atomic_fetch_add_explicit(&n_chem_ended, 1, memory_order_relaxed);   // (counted apart: ended while waiting, made and stopped at its length)
            int j = phx_make(c, chem_wait[q].from, &chem_wait[q].m, now);
            if (j >= 0) held[j].stop_at = now + dur;
            continue;
        }
        atomic_fetch_add_explicit(&n_chem_late, 1, memory_order_relaxed);
        phx_make(c, chem_wait[q].from, &chem_wait[q].m, now);
    }
    while (atomic_load(&phx_in_r) != atomic_load(&phx_in_w)) {
        uint32_t r = atomic_load(&phx_in_r);
        uint64_t from = phx_in[r % PHX_IN].from;
        MPhysFx m = phx_in[r % PHX_IN].m;
        atomic_store(&phx_in_r, r + 1);
        if (m.mode == 2) {
            int w = 0;
            for (int q = 0; q < PHX_CHEM_N && !w; q++) if (chem_wait[q].used && chem_wait[q].from == from && chem_wait[q].m.ev == m.ev && enid_eq(chem_wait[q].m.id, m.id)) chem_wait[q].ended = 1, w = 1;
            if (w) { for (int q = 0; q < PHX_CHEM_N; q++) if (chem_wait[q].used && chem_wait[q].ended && !chem_wait[q].end_ns && chem_wait[q].from == from && chem_wait[q].m.ev == m.ev && enid_eq(chem_wait[q].m.id, m.id)) chem_wait[q].end_ns = now; continue; }   // (its make still waits: made then, not held)
            for (int j = 0; j < PHX_HELD; j++) if (held[j].actor && held[j].from == from && held[j].ev == m.ev && enid_eq(held[j].id, m.id)) {
                stop(c, j);
                atomic_fetch_add_explicit(&n_ended, 1, memory_order_relaxed);
                break;
            }
            continue;
        }
        if (m.pad[0] & PHX_F_CHEM) {   // (a chemical one: made only if the copy's own element makes none, "One chemical event")
            if (chem_own_take(m.id, m.kind, m.key, now - PHX_CHEM_PAIR_NS)) { atomic_fetch_add_explicit(&n_chem_paired, 1, memory_order_relaxed); continue; }
            int q = 0;
            while (q < PHX_CHEM_N && chem_wait[q].used) q++;
            if (q < PHX_CHEM_N) {
                chem_wait[q].used = 1, chem_wait[q].ended = 0, chem_wait[q].end_ns = 0, chem_wait[q].from = from, chem_wait[q].ns = now, chem_wait[q].m = m;
                atomic_fetch_add_explicit(&n_chem_waited, 1, memory_order_relaxed);
                continue;
            }
            atomic_fetch_add_explicit(&n_chem_full, 1, memory_order_relaxed);   // (no place to wait: made now)
        }
        phx_make(c, from, &m, now);
    }
}
// A told one made on the copy of its enemy here, held to be stopped at its end.
static int phx_make(Cpu *c, uint64_t from, const MPhysFx *mp, uint64_t now) {
    static _Alignas(16) char key[48];
    MPhysFx m = *mp;
    {
        int i = copy_entry(m.id, from);
        uint64_t eu = 0, su = 0, actor = i >= 0 ? en_tab[i].actor : 0;
        if (!actor || !users_of(actor, &eu, &su) || !(m.kind == 1 ? eu : su)) { atomic_fetch_add_explicit(&n_no_copy, 1, memory_order_relaxed); return -1; }
        int j = held_place(c);
        coop_fx_pair_blank(held[j].h);
        held[j].from = from, held[j].id = m.id, held[j].ev = m.ev, held[j].actor = actor, held[j].ns = now, held[j].kind = m.kind, held[j].stop_at = 0;
        held[j].loop = strstr(m.key, "Loop") != NULL;   // (a loop by its name; others once they outlive PHX_LOOP_NS)
        snprintf(key, sizeof key, "%s", m.key);
        // (the effect's handle at +0 of the pair, the sound's at +8, as the stop reads them; the checker's record of an
        // emit by key not written, as its owner's emit was none: the made event's own record pairs it, coop_check.c)
        phx_inside = 1, coop_check_quiet = 1;
        coop_guest_call(c, MOD_MAIN_BASE + (m.kind == 1 ? COOP_EMIT_EFFECT : COOP_EMIT_SOUND), m.kind == 1 ? eu : su, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)(held[j].h + (m.kind == 1 ? 0 : 8)), 0);
        phx_inside = 0, coop_check_quiet = 0;
        if (!strcmp(m.key, "FootStep_Land")) phx_foot_carried(actor, en_tab[i].cell);
        int16_t hix;
        memcpy(&hix, held[j].h + (m.kind == 1 ? 2 : 10), 2);
        if (hix < 0) { atomic_fetch_add_explicit(&n_unmade, 1, memory_order_relaxed); held[j].actor = 0; return -1; }   // (no handle: a one-shot gone at once, or nothing found by its key; counted apart, not as made)
        float at[3];
        memcpy(at, m.key + PHX_AT, sizeof at);
        if (m.pad[1] == PHX_F_PLACE && strlen(m.key) < PHX_AT && coop_finite_within(at, 3, 1e5f)) {   // (put where its owner's is: Colgera's warp)
            static _Alignas(16) float mtx[12];
            memset(mtx, 0, sizeof mtx);
            mtx[0] = mtx[5] = mtx[10] = 1.0f, mtx[3] = at[0], mtx[7] = at[1], mtx[11] = at[2];
            coop_guest_call(c, MOD_MAIN_BASE + 0x28e33e8, (uint64_t)(uintptr_t)held[j].h, (uint64_t)(uintptr_t)mtx, 0, 0);
            static uint32_t n_at;
            if (n_at++ < 20) rt_log("coop: en: physfx: %s %016llx's '%s' (%s) put at its owner's place %.1f %.1f %.1f on its copy", en_tab[i].name, (unsigned long long)m.id.a, key, m.kind == 1 ? "effect" : "sound", at[0], at[1], at[2]);
        }
        uint32_t k = atomic_fetch_add_explicit(&n_made, 1, memory_order_relaxed);
        if (k < 10 || (k & 4095) == 0)
            rt_log("coop: en: physfx: %s %016llx's '%s' (%s) made on its copy (%u made, %u ended, %u of the copies' own refused; %u left no handle (a one-shot gone at once, or nothing found by its key); dropped heard %u, no copy here %u, held ones stopped to make room %u short and %u loops, stopped by age or hand-over %u; "
                   "chemical ones: %u not made as the copy's own element made it, %u waited for it, %u made after the wait, %u ended while waiting made for their length, %u made at once with no place to wait)",
                   en_tab[i].name, (unsigned long long)m.id.a, key, m.kind == 1 ? "effect" : "sound", k + 1, atomic_load(&n_ended), atomic_load(&n_refused), atomic_load(&n_unmade),
                   atomic_load(&n_drop_in), atomic_load(&n_no_copy), atomic_load(&n_evicted), atomic_load(&n_evicted_loop), atomic_load(&n_aged),
                   atomic_load(&n_chem_paired), atomic_load(&n_chem_waited), atomic_load(&n_chem_late), atomic_load(&n_chem_ended), atomic_load(&n_chem_full));
        return j;
    }
}
