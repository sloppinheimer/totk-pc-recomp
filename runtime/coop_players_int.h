// coop_players.c and coop_objects.c: what each gives the other (the stand-ins and the objects the players make and move).
// Private to those two files.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include "coop_state.h"
#include "cpu.h"

typedef struct Slot Slot;   // a stand-in slot (coop_players.c): the object code reads it through the slot_* functions
enum { FREE, WANTED, REQUESTED, LIVE, LET_GO };
enum { SRC_NET = 1 };
typedef struct {                       // a copy here of an object another player sent (arrow_copies)
    uint32_t id;
    int state;                     // 0 free, 1 wanted, 2 requested, 3 live
    char name[48];
    uint8_t flags;                 // the owner's CoopObj.flags
    uint8_t blowing;               // set off here (its life taken): runs its own update to do so
    uint8_t launched;              // a beam's copy (beam_copy): 0 new, 1 its start known, 2 flying on its own
    float b0[3], bv[3];            // ... its start, and its speed
    float lpos[3], lrot[9];        // with COOP_OBJ_LOCAL: its place in the owner's bow's frame
    float pos[3], rot[9];
    _Alignas(16) uint8_t handle[0x40], link[0x40];
    uint64_t actor, ref;
    int ticks;
    int keep_until;                // (taken_tick) an object handed over to its new owner: kept while its first report comes
    uint8_t adopted;               // a copy enemy's own drop, paired with this object (adopt_for)
    int pick_wait;                 // (taken_tick) an adopted one no longer listed: kept until then for its pick-up here
    uint8_t trail;                 // an arrow's copy (arrow_trail): 0 not flown, 1 its trail made and flying, 2 ended
    int tstill;                    // ... ticks it has not moved
    float tlast[3];                // ... its place the tick before
    uint32_t gen;                  // its actor's own id (coop_actor_id) when it became the copy (0 not read: fuse_take_copy)
    char att_name[COOP_FUSE_NAME]; // what its owner's has fused to it, as this one was made ("A fused object lying in the world")
    int32_t life, att_life;        // ... and its owner's lives, 0 not known
    int32_t ex;                    // ... and its weapon's modifier (CoopObj.ex)
    int att_off;                   // (taken_tick) since when its owner's has something else fused to it, 0 not
    uint8_t life_set;              // bit 0: the weapon's put, bit 1: the material's
    uint8_t att;                   // its attachment state as last logged (fuse_take_copy)
    int fuse_until;                // (taken_tick) unlisted while a Fuse of it is under way here: kept until then
    int fuse_ticks;                // ticks its attachment state stood at 2 or 3 while its steps could run (copy_fuse_busy)
} ObjCopy;
// What a stand-in slot's player said of its objects (OBJS packets), by slot: kept apart from the slot, with its copies
// (mir_of), so the object code reads no stand-in field (PEER(s) is slot s's).
typedef struct {
    CoopObj objs_want[COOP_OBJS];      // the owner's objects, as its OBJS packets last said (objs_receive)
    int objs_heard[COOP_OBJS];         // when each was last heard of
    int objs_first[COOP_OBJS];         // ... and first (taken_tick)
    uint64_t world;                    // its game's world (OBJS kind 9), 0 not stated yet: "What a leaving player's enemies dropped"
} ObjPeer;
#define COOP_RIDE_ENTITY 0xfd                            // ride_owner of an entity (COOP_RIDE_MOUNT is a horse)
#define COOP_RIDE_LIFT 0xfb                              // ride_owner of a placed lift the game moves (coop_story.c; ride_id its placement hash, folded)
#define EHOLD_N 32

// The other player's stand-in is TotK Online's kind (read for behaviour only), an actor of its own, PlayerPuppet
// (tools/coop/make_puppet_pack.py: Link's model, animations, equipment user and body, no Player component, so nothing
// of its own moves it or its gear).
// A copy the game would not make (handle status 4: in a play session, four fans of player 1's left 647 m behind
// when this Link fast travelled; their area was no longer loaded here). Each failure is released (coop_handle_release)
// and the copy asked for again only after 2 s, then 4, 8 ... up to 60 s; before, it was asked for every tick (1498
// failed requests in that session, each one's record leaked, until the game could make no actor at all).
#define FAIL_N 64
// ---- A fused object lying in the world ---------------------------------------------------------------------------------
// A weapon or shield dropped or thrown with its fusion, this Link's or an enemy's. The owner's listing names what is fused
// to it (CoopObj.att, the item's own link) and gives both lives; the copy is made with the instance parameter
// Equipment_Attachment, as the game's own equipping and an Autobuild make theirs: the item's equipment component makes the
// material and puts it on (main+0xaaa240) [read]. So the copy shows fused, and a pick-up of it is the game's own pick-up
// of a fused weapon. The lives are put into the copies' own life cells, the ones the owner's were read from, and only
// lowered. Deleted, a copy leaves its material behind: orphan_note takes that too, once it is loose.
typedef struct {   // (an instance parameter list, as coop_chest.c's: main+0x1c78060 builds it, main+0x59ec50 reads it)
    uint32_t type, pad0;
    uint64_t name_p;
    int32_t cap;
    char name[0x80];
    uint8_t pad1[0x98 - 0x14 - 0x80];
    uint64_t value;
    uint8_t rest[200 - 0xa0];
} FuseParam;
// ---- A dropped weapon, once (coop_enemy_copy.c, the end of the file) ------------------------------------------------
// A weapon a copy enemy dropped by its owner's word, kept 10 s for the owner's object of it: the first wanted copy of that
// name within 3 m of it takes it as its copy instead of a make by name. One this game's Link picked up first is told to
// the owner as a pick-up of that object (take_note), so its enemy cannot pick up a second. Not paired in 10 s and in no
// hand: deleted (its owner's game had none to send).
#define ADOPT_N 16
int coop_korok_left(const char *nm, const float p[3], int made), coop_korok_piece(const char *nm, const float p[3]), coop_korok_left_of(uint64_t actor, const char *nm, const float p[3], int made);   // coop_korok.c
// ---- The other players' arrow trails (facts/player.md, "Arrows": Trail; the lead's item, 2026-11-25) ----
// A shot arrow makes its trail once, as its flight starts: the flight object at [[arrow+0x228]+0x3d8]+0x340 (vtable
// main+0x3693970), whose start main+0x1d24498 emits "ArrowTail" (or "LongThrow_ArrowTail" and "LongThrow_SonicWave")
// on the arrow's XLink user through main+0x4f4e40 and keeps the handles at +0x1b0 and +0x1c0, +0x1ed set once made
// [read]. An arrow's copy is placed, never shot, so it made none. And its actor is kept 300 m under the place it is
// drawn at (place_copy, so it cannot be picked up), so an effect made on it would be made there, where nothing shows it
// [guess: the two flag words in which net-builder found such an emit's pool entry different from a shot arrow's,
// +0x8 0x2 against 0x402 and +0x34 0x3 against 0xf, are taken here for its being out of view; not read]. So while its
// owner's arrow flies (it moves over ARROW_FLY_M a tick, and is neither nocked, nor fused, nor on the Link), the copy's
// actor is left at its place, where a flying arrow is not picked up, and the game's own flight start is run once on
// the copy's flight object; once it has stood ARROW_STILL ticks (stuck), the trail is stopped by its handles
// (main+0x6e34e8, which checks each half first) and the copy goes under again. Counted.
// Its physics body is not moved with it: place_copy still sets the body 300 m under it every tick (SetTransform on the
// body, the arrow branch), so nothing in this game is touched, pushed or set off by the copy in flight; its calc is
// frozen, so its flight update casts no hits either [read: place_copy]. Only the actor's place is its own then: a
// pick-up goes by it, so for the moment it flies a Link standing in its path could be offered it (a nocked or stuck
// one, which is how a copy was taken before, stays under).
#define ARROW_FLY_M 0.3f
#define ARROW_STILL 6
// LOOT_SEND_M of a Link, not 20 m: a drop exists in both games wherever it lies within the enemy sync's reach (PLAN.md
// "Drops in both games wherever they lie": an archer's bow let go 35 m from both Links was never sent, net-builder's
// build\net-stop). said_why: the reason it was not sent, said once.
#define LOOT_SEND_M 100.0f
// A sky drop's block (coop_enemy_fx.c "The sky drops"), and a shooting star ("The shooting stars"): made about 150 m from its Link and 600 m up, and seen falling from far, so sent within
// SKY_SEND_M (3D) of a Link from its make on, not from when it is 100 m off: made then, it would appear in the other game in
// mid-fall near the ground.
#define SKY_SEND_M 800.0f   // (STAR_SEND_M, a shooting star's alone, is defined above, at the far rule)
// A weapon of that name a player drops from the pouch while they hold its like: a new actor, as the one for a hand is, which is
// in its slot a moment later. So one first seen new, still in nobody's gear LOOSE_TICKS on, is new here as any other thing is (1).
#define LOOSE_TICKS 45
// An old item deleted, and the material fused to it: an actor of its own stuck to the item, which a delete of the item
// alone left lying in the world, where it could be picked up in that game only (a Silver Moblin Horn off a stand-in's
// stick when its owner went unarmed). Its fused part is the actor of that material's name
// within 1 m of the item.
typedef struct { float at[3]; const char *name; uint64_t found[4]; int n; float r2; uint64_t item; } FuseFind;   // item: the old item
typedef struct { float me[3]; int cand[32], n_cand, n_first_near; uint8_t cand_loot[32]; } PropScan;   // cand_loot: a noted drop (coop_enemy_loot.c), made past the new-objects gate
#define AFX_N 24
// The objects every game has that co-op players move: this game's own goes where theirs is.
typedef struct { uint32_t key[COOP_MAX_PLAYERS * COOP_OBJS]; uint64_t actor[COOP_MAX_PLAYERS * COOP_OBJS]; const char *name[COOP_MAX_PLAYERS * COOP_OBJS]; int n; } KeyFind;

#define TARGET_WATCH_M 120.0f
                                                       // by the nearest of the name, its key not found here: destroy_receive)
// A Korok balloon or target on a pinwheel or a rail moves, and one made at run time is known by its name and the place each game
// first saw it (coop_world.c coop_world_actor_key; a placed one by its placement), so the two games' keys differ for it. A told break whose
// key is not here sets off the nearest live one of that name within TARGET_NEAR_M of the told place instead, one not
// already set off: a pinwheel's balloons are told apart by place, not by which one, so each told break takes one here and
// the Korok's count of them holds.
#define TARGET_NEAR_M 8.0f
typedef struct { const char *name; float p[3], best; uint64_t actor; } TargetNear;
#define TWATCH_N 2048
#define TWATCH_LIVE 1024
// An actor's Lumbered component: the entry of its component table with that class's vtable, 0 none; the entry's place is
// the same for every actor, so it is looked for once.
#define LUMBER_VT (MOD_MAIN_BASE + 0x3676238)
// ---- A thing taken away here on another game's word --------------------------------------------------------------------
// The map's record of a placed thing (P = [actor+0x370]) decides whether the map makes it again [read: facts/engine.md
// 4.6]: the streamer (main+0x5945f0, main+0x5f0cf0, main+0x2b04654) makes none whose P+0x98 has a bit of 0xa48681, and
// bits 0, 7 and 9 are among them. A delete with reason 0, the game's own destroy, sets 7 and 9; reason 3, the far unload,
// clears 9 and sets neither, so the map made the thing again at once (the tester's Hinox trees, 2026-11-30: the owner's
// record 1008b2d1 with no actor, the other game's 5008b050 with a new tree on its stump). So a placed thing another game
// destroyed, cut, fused or took goes with reason 0.
// - Three paths look past 7 and 9 (main+0x2b046f0, main+0x2b04838, and the list in main+0x65b710); the first two stop at
//   bit 0, the dead mark main+0x195321c puts there as a thing dies whose death's row says so (IsSetRespawnFlagToFalse of its
//   class's DeathReasonProcedures: true for what is picked up, broken, burned or blown up by the common table, false for
//   the AlwaysRespawn and RespawnDungeonObject ones) [read: ResidentCommon, main+0x1b4f390]. The third clears bit 0 itself.
//   So what goes here is given bit 0 by its own class's row for the same end (picked up, or its life taken; flag 0: no save
//   written), and a whole tree always, whose owner's has it.
// - An area made again (a travel, a save load) reads its records anew. A thing with a saved flag stays gone: nearly every
//   weapon and item (coop_gamedata.c shares the flag, unless its reset type is 0x50, each player's own). One without
//   stands again, in single play too: 31096 of the map's 31314 trees, both Hinox trees among them [read: GameDataList].
// - A thing made at run time has no record: reason 3, as before. Reason 0 takes its fused material, what it holds and its
//   linked children with it, the last by a death that drops (main+0xd183c0, main+0x1b6d8fc, main+0x1b1f650) [read];
//   the callers do that themselves where they want it. A placed thing the entity sync runs goes as the others (until
//   2026-11-30 with 3: the map made it again, and where this game ran it the unload offered it on); where this game runs it,
//   its going is told by the entity sync as the destroy it is (coop_ent_id.c EV_DELETE).
// - The tree hook (coop_players_tree_delete) tells a reason-0 delete of a cut tree to the others: set_off is put first, so
//   this one is never told again. A thing's drops come from its death, or from a node of its AI, never from its delete [read; the
//   drop main+0x1c78060's callers, up: main+0x1b4cad0, 1b4cfac, 1b50c0c and five nodes: callers.py].
// What became of it: its record is looked at each tick for five seconds. A "pg" row in check.jsonl as it is asked, one a
// second later and one at five seconds ("gone", "stands", "again": another actor on the record, "unloaded": the record is
// another's now), for this game's own destroys too, so once_check.py sees the thing go in each game, or not. With `ask`,
// one that still stands is asked again each second, five times: a lane of its lock can refuse the request (engine.md 4.1).
#define GONEW_N 64
// 1: the game marks a's placement dead at that end (a kind of facts/engine.md 5): the row of its class's table, as RequestDeath
// main+0x1b4b738 takes it (the table [[D+0x78]+0x150], D = [comps+0x1c8]; the row's name the kind's, the column "Data"), and the
// row's IsSetRespawnFlagToFalse (main+0x1b260e0 finds the byte through its parents).
#define ROW_OF 0x1b4d1a0
#define ROW_DEAD 0x1b260e0
#define KIND_NAMES 0x366f8b0
#define COLUMN_DATA 0x2bfaf12
#define GLOG_MSG_N 8   // (one message: COOP_CTR_PAYLOAD)
#define CANNON_BALL "Obj_CannonBall_A_01"
// A cannon's ball goes the same way: a ball shot by a cannon fused to this Link's gear, or by one of a build this game runs, is in
// ---- Two games and one placed thing (a barrel, a crate, a boulder: every game has its own, its key alike). ----------------
// The game whose Link moved it states it (props[].touched) while it has it loaded and any Link is within 20 m, at rest too.
//   - Stated by two, the one in which it moves now has it: a thing one player moved and left could not be lifted or pushed by
//     the other, held at the first one's place each frame by the lower number's word. Both: the lower number at once. Neither:
//     the lower number after a second, so that a game which only kept it for its mover (below) has given it back by then.
//   - Lifted by this Link, it is put nowhere by another's word.
//   - At rest in its mover's game for 300 ticks (two and a half seconds) and here where it is there, this Link within 3 m of it and no other: it is
//     not held, so this Link can push it, and then this game states it.
//   - Its mover's game has no word of it any more and its Link is not near it, or is not heard (unloaded, loading, gone): the
//     game that still has it states it from then on, where it stands. The mover's own is made anew from the map [inferred:
//     main+0x5993d0's callers all take the placement] and is put where it was left as its Link comes back. One game at a time
//     takes it so (the lower number first, the next half a second on). For ADOPT_GIVE ticks after that its mover's word, however
//     the numbers are, is followed at once, unless this game's Link is at it: a stall of the link, or of its mover's game, is
//     over, the mover may have put it elsewhere meanwhile, and the place kept here must not win.
//   - Only a loose body (dynamic): a door or a lift one game's mechanism moved is not handed on.
#define KEY_S 120             // a second of ticks
#define ADOPT_AT 150          // ticks with no word of it
#define ADOPT_NEXT 60
#define ADOPT_GIVE (10 * KEY_S)
// ---- world objects on the network (OBJS packets, coop_net.c). In the 30-a-second state, 24 objects were already
// 1.8 KB a packet; now an object is sent when it moved (1 cm) or turned, again once a second while it rests, and
// once with an empty name when it is gone; up to 100 entries a tick, COOP_OBJS_PER_PACKET to a packet. A receiver
// forgets an object not heard of for 2.5 s (a lost "gone").
#define OBJS_REFRESH 30
#define OBJS_PER_TICK 100
enum { L_FREE, L_MINE, L_DONE, L_OTHER, L_WAIT, L_MAKE };   // taken over here; picked up or broken here since; another's; the claim waited for; being made
// ---- riding another player's object (play test: ride a flying Zonai contraption together, 2026-11-05). This Link
// rides an object a co-op player sends (a copy, or this game's own one moved to their report) when it stands on it:
// within 1.6 m of it across and 0-1.6 m above its origin. While it rides, each tick the object's move since the last
// tick (its turn about its origin and its shift) is put on this Link too (COOP_FORCE_MATRIX), so it goes along as on
// a moving floor and still walks on it. Where the game keeps what Link stands on was not found: no word in the
// Link's first 0x4000 bytes or one level down held the glider it stood on (a test that searched them).
// What it took (a ride test: A moves a glider along x and 0.3 m/s up for 10 s, B's Link is
// put on its copy): the copy moved by speed, not teleported, holds the Link up (teleported, it sank through); this
// runs once a frame (the tick ran twice at one world time, and the second undid the first: the Link fell behind at
// half the glider's speed); objects are sent within 20 m of any Link (a glider flown 20 m from its maker went away
// under its rider). At 5 m/s B rode the 50 m, 0.1-0.2 m from where it stood, and came down with the glider after.
// Seen in the other games the rider is put on their one of the object (ride_place).
// An entity of the entity sync is ridden by other rules than a loose copy (a play session, 2026-11-14, a car with one
// player at its stick and one on its deck):
// - A part of a build reaches 3.5 m across and 2.5 m up from its origin (reach, top): a Link on a long deck is further
//   than 1.6 m from every part's origin, rode nothing by that rule and sent no ride, and the driver's game placed its
//   stand-in from its state 60 ms old while the car was at its present (it trailed and shook).
// - It is never carried by ride_carry (native): a copy of an entity is moved by velocities, and its body carries the
//   Link by the game's own physics (the passenger above kept its place on the deck within 3 cm for 18 s at 5.9 m/s
//   while it rode nothing here). ride_carry's forced place is for copies that are put in place.
// - A part whose body collides with nothing is not ridden (ctn_part_solid): a battery that runs out leaves its build
//   and lies loose for about a second before it goes; the Link beside it rode it for that second by the 1.6 m rule,
//   and ride_carry put the battery's tumble on the Link (in one session it sank through the deck in that second).
typedef struct { uint64_t actor; float pos[3], rot[9]; int owner; uint32_t id; int native; float reach, top; } RideObj;   // native: its body carries the Link by itself

int slot_net_id(const Slot *s);
uint64_t slot_actor(const Slot *s);
int slot_state(const Slot *s);
int slot_source(const Slot *s);
int slot_live_ticks(const Slot *s);
Slot *slot_at(int i);
int slot_index(const Slot *s);
uint64_t players_buttons(void);
Slot *slot_for(int source, int net_id);
void snap(Cpu *c, Slot *s);
void copies_place_on(Cpu *c, Slot *ps);
void copies_slot_new(Slot *s);
uint64_t copy_actor_of(Slot *o, uint32_t id);
int coop_fuse_mine(uint64_t a);
void mir_release_all(Cpu *c, Slot *s);
int copy_of(uint64_t actor, Slot **out_s, int *out_k);
int players_paused(void);
int report_arrows(Cpu *c, uint64_t me, CoopObj *out);
void arrow_copies(Cpu *c, Slot *s);
int copy_place(Cpu *c, uint64_t actor, uint64_t addr, int calc);
int obj_tick(void);
int is_driven(uint64_t a);
void set_driven(uint64_t a);
int is_beam(const char *nm);
int deny_prefix(const char *nm);
int gear_name(const char *nm);
int fused_name(const char *nm);
int prop_skip_base(const char *nm);
void dkilled_put(uint64_t a);
int dkilled_has(uint64_t a);
void fuse_find_fn(uint64_t a, const char *nm, uint32_t key, void *arg);
int fuse_on_held(uint64_t a);
int coop_standin_item(uint64_t actor);
int old_item(uint64_t a);
int players_audit_on(void);
int coop_link_lift_holds(uint64_t a);
uint64_t fix_board_of(uint32_t id);
int report_props(uint64_t me, CoopObj *out, int max);
void force_to(Cpu *c, uint64_t a, const float pos[3], const float q[4]);
void gone_tick(Cpu *c);
void cut_tick(Cpu *c);
void glog_tick(Cpu *c, uint64_t me);
void destroy_watch_timed(uint64_t me);
int coop_players_near_sender(int from, const float p[3], float m);
void fuse_names(uint64_t eq);
int coop_fuse_standin_dev(uint64_t a);
int fuse_is_set_off(uint64_t a);
uint32_t fuse_dev_flags(uint64_t my_eq);
void fuse_tick(Cpu *c);
void lowfell_tick(Cpu *c);
void props_receive(Cpu *c);
void pickup_test(Cpu *c, uint64_t me);
void objs_send(const CoopObj *cur, int n);
int away_follows(void);
void left_tick(Cpu *c);
void objs_receive(Cpu *c);
int ride_objects(RideObj *out, int max, const float near[3]);
uint64_t prop_ridden(uint32_t ride_id);
int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);
void audit_vec(FILE *f, const char *key, const float *p);
void coop_audit_str(FILE *f, const char *s);
uint64_t made_actor(uint32_t id);
void obj_audit_fx(FILE *f);
void obj_audit_copies(FILE *f);
void obj_audit_held(FILE *f);
int coop_link_rides(uint64_t a, const char *nm);

// ---- Between coop_objects.c and coop_destroys.c
int fused_own_had(uint64_t a, uint32_t gen, const char *nm);
void fused_own_put(uint64_t a, uint32_t gen, const char *nm);
int fused_own_has(uint64_t a, const char *nm);
int is_preview(uint64_t a);
int my_arrow_is(uint64_t a);
int blown_recent(uint64_t key, uint64_t now_ms);
void blown_note(uint64_t key, uint64_t until_ms);
int fuse_busy(uint64_t a);
int in_my_gear(uint64_t a);
int copy_set_off_of(Cpu *c, int from, const CoopObj *o);
int deny_name(const char *nm);
int prop_skip_fixed(const char *nm);
int prop_skip(const char *nm);
int gear_loose(uint64_t a, const char *nm);
int tree_aligned(const char *nm);
int tree_stump(const char *nm);
void keyfind_fn(uint64_t a, const char *nm, uint32_t key, void *arg);
void dwatch_forget(uint64_t actor);
int tree_whole(const char *nm);
int cut_piece_made(uint64_t a);
void setoff_put(uint64_t a);
void mdied_put(const CoopObj *o);
void fuse_source_died(uint64_t a);
void glog_took(void);
int obj_finite(const CoopObj *o);
void glog_add(const CoopObj *o, int here, int from);
void worn_apply(Cpu *c, const CoopObj *o, int from);
void fuse_tell_keyed(uint32_t key, const char *name, const float pos[3], uint64_t a);
int dwatch_tell_fused(uint64_t a, const char *nm);
void fused_own_note(uint64_t a, const char *nm);
void fuse_died_tick(void);
void destroy_apply_from(Cpu *c, const CoopObj *o, int from);
