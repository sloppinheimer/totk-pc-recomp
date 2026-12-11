// coop_players.c, coop_objects.c and coop_destroys.c: what each gives the others (the stand-ins, the objects the players make and move, and what is destroyed).
// Private to coop_players.c, coop_objects.c and coop_destroys.c (tests/coop_static_check.py rule 13).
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
// A Korok balloon or target on a pinwheel or a rail moves, and one made at run time is known by its name and the place each game
// first saw it (coop_world.c coop_world_actor_key; a placed one by its placement), so the two games' keys differ for it. A told break whose
// key is not here sets off the nearest live one of that name within TARGET_NEAR_M of the told place instead, one not
// already set off: a pinwheel's balloons are told apart by place, not by which one, so each told break takes one here and
// the Korok's count of them holds.
#define TARGET_NEAR_M 8.0f
typedef struct { const char *name; float p[3], best; uint64_t actor; } TargetNear;
#define TWATCH_N 2048
#define TWATCH_LIVE 1024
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
void fuse_find_fn(uint64_t a, const char *nm, uint32_t key, void *arg);
int fuse_on_held(uint64_t a);
int old_item(uint64_t a);
int players_audit_on(void);
uint64_t fix_board_of(uint32_t id);
int report_props(uint64_t me, CoopObj *out, int max);
void force_to(Cpu *c, uint64_t a, const float pos[3], const float q[4]);
void gone_tick(Cpu *c);
void cut_tick(Cpu *c);
void glog_tick(Cpu *c, uint64_t me);
void destroy_watch_timed(uint64_t me);
void fuse_names(uint64_t eq);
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
void audit_vec(FILE *f, const char *key, const float *p);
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
