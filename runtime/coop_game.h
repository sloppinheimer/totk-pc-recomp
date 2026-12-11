// Co-op: one copy of each game layout and call the co-op files read or make.
// Addresses are TotK 1.4.3 main offsets; docs/coop/facts/engine.md says how each was found.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "cpu.h"
#include "host.h"
#include "coop_bb.h"   // (the actor blackboard's reads, coop_bb.c)

// Whether co-op runs in this build: every address the mod hooks, reads or calls is 1.4.3's, and in another build it is
// some other function or field. coop_net_join says so to the player; the hooks and the tick stay off.
static inline int coop_game_supported(void) { return rt_game_version == 143; }

#ifdef __cplusplus
extern "C" {
#endif

#define COOP_SCENE_SLOT 0x3add238      // [main+] -> +0x1e8 scene; scene component 13 = resident actors
#define COOP_ACTOR_MGR_SLOT 0x395e008  // [[main+]] = the actor manager requestCreateActor takes
#define COOP_REQUEST_CREATE 0x599670   // ActorMgr requestCreateActor
#define COOP_CLAIM_ACTOR 0x1877160     // (handle, link out, 1, 0) once the handle reads 3
#define COOP_SET_DEPENDENCY 0x5b811c   // (actor system, parent, child)
#define COOP_ACTOR_SYSTEM_SLOT 0x3ad6d80
#define COOP_EDGE_TABLE_SLOT 0x395da68
#define COOP_INPUT_MGR_SLOT 0x3960150  // [[main+]] = controller manager; [mgr+0xa0] controller 0
#define COOP_GEAR_IN_HAND 0x3e322c    // (eq, 0 weapon / 3 bow / 4 shield): 1 when out; c4a5f4 passes 1 for it, else 2
#define COOP_GEAR_SET_IN_HAND 0x4f5700
#define COOP_GEAR_REMOVE_IN_HAND 0x4f5194
#define COOP_GEAR_TABLE 0x28   // EquipmentUser: its rows, 0x18 bytes each, the actor link of row k at +0x20 + 0x18k
#define COOP_SET_LINEAR_VELOCITY 0x567750   // SetLinearVelocity (body, const float v[3])
#define COOP_BRAIN_VERB_ASK 0xad9844   // (brain, verb, 1 force): an enemy brain asked for a verb
#define COOP_RIDER_RIDE 0x502e60   // (rider component, mount link, claim kind, seat): seat a rider (research R20, H3)
#define COOP_RIDER_GET_OFF 0xc448c8   // (rider component, flag, flags*): take a rider off
#define COOP_WM_SLOT 0x3a83968   // [main+]: the world manager (its clock and weather)
// (model): a model's own update: its body bones' world matrices from the pose and the model's world matrix (+0x1f8,
// with its dirty bit), and the parts hung on body bones (items) put on them
#define COOP_MODEL_PUSH 0x24cc30
#define COOP_DEATH_COMPONENT 0x1b4b738   // (death component, cause, second cause, flag): a death request
#define COOP_PLACE_SET_DEAD 0x195321c   // placementSetDead(actor, flag): the placement stays away; flag bit 0 writes the save
#define COOP_SEQUENTIAL_VT 0x3923910   // Element_Sequential's vtable
#define COOP_BB_SET_BOOL 0xb37cc0   // (bb, index, &value): the game's blackboard bool setter
#define COOP_EQUIP_CREATE 0xc48ac0     // (equipment user, slot, &name, dye, 0, 1): makes an armour or tack piece
#define COOP_FORCE_MATRIX 0x45ce70     // (actor, const float m[12] rows rotation | position, 0): teleport
#define COOP_ACTOR_CALC 0x41bb20       // per-actor update, x0 = actor
#define COOP_MODEL_PHASE 0x245030     // an actor's model phase, x0 = actor (after its calc)
#define COOP_LINK_FREE 0x1aff9c       // (actor link): lets go of what an ActorLink holds
#define COOP_NODE_ACTOR 0x6bc918      // (node): the actor a behaviour node runs on
#define COOP_FORM_SET 0x88d524        // (scheduler, &key, force): an enemy's form key set, its brain verbs' containers picked again
#define COOP_FORM_DEFAULT 0x88d794    // (BSA): the default attribute sets of an enemy's form
#define COOP_REQUEST_DELETE 0x63baa8   // (actor, reason): ignored once the actor is going away (state 7..11)
#define COOP_REQUEST_DEATH 0x1953184   // (actor, kind): the game's death request; kind 8 sets an object off, 16 a kill
#define COOP_SET_ANGULAR_VELOCITY 0x25a1f0   // SetAngularVelocity (body, const float w[3])
#define COOP_SET_TRANSFORM 0x25a450   // SetTransform (body, const float m[12], ...)
#define COOP_SET_MOTION_TYPE 0xae4300   // a body's motion type set (body, type): 0 static, 1 keyframed, 2 dynamic (coop_body_type reads it)
#define COOP_PLAYER_EQ_GLOBAL 0x39601e8   // [[main+]] the player's equipment object
#define COOP_COMP_LIST_SLOT 0x395dc70   // [[main+]] the component list
#define COOP_DELETE_REASON 3           // what OneShotGenericDeleteThisActor passes
#define COOP_ACTOR_NAME 0x218
#define COOP_ACTOR_POS 0x2b4
#define COOP_ACTOR_ROT 0x2c0
#define COOP_ACTOR_STATE 0x24          // under 2 not ready, 7..11 going away

int coop_rd(uint64_t a, void *out, size_t n);
static inline void coop_wr32(uint64_t a, uint32_t v) { memcpy((void *)(uintptr_t)a, &v, 4); }   // a word into guest memory, unchecked
uint64_t coop_rd_ptr(uint64_t a);
int coop_actors_teardown(void);                // the game is deleting all its actors (a load's teardown)
void coop_model_mark(uint64_t model);          // its next push makes its finals (coop_game.c)
void coop_model_push(Cpu *c, uint64_t model);  // marked and pushed now
uint64_t coop_node_actor(uint64_t node);       // an AI node's actor (coop_game.c)
// An actor's component table (+0x228; component k at +8k): 0 for no actor.
static inline uint64_t coop_actor_comps(uint64_t a) { return a ? coop_rd_ptr(a + 0x228) : 0; }
// An actor's animation player (its slots at +0x20, their count +0x18) and that player's blackboard (+0x40); 0 none.
static inline uint64_t coop_anim_player(uint64_t a) { return coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_actor_comps(a) + 0x40) + 0x18) + 0x18); }
static inline uint64_t coop_anim_bb(uint64_t a) { uint64_t g = coop_anim_player(a); return g ? coop_rd_ptr(g + 0x40) : 0; }
void coop_rd_fail_report(void);   // logs failed reads per calling site every 5 s (call once per tick)
const char *coop_actor_name(uint64_t actor, char *buf, size_t n);
// An actor's own id (+0x10, engine.md 1.1), what an ActorLink's +0x10 is compared with; 0: no actor. The game uses a
// gone actor's memory again, also for one of the same name, so a kept pointer is still that actor only while this matches.
uint32_t coop_actor_id(uint64_t actor);
// How many times a reader of a seqlocked copy (its count odd while a writer is in it, changed when the writer is done)
// reads again before giving up for this call; what each reader does then follows its loop.
#define COOP_SEQ_TRIES 4
// An actor's state (COOP_ACTOR_STATE) in the world: 2 to 6, past its making and not going away; of those, 3 and 6 are
// asleep (the game's own test of a holder slot's actor takes them as asleep: main+0x1b129f0, research
// parts-and-rain.md 1).
#define COOP_STATE_LIVE(st) ((st) >= 2 && (st) <= 6)
#define COOP_STATE_ASLEEP(st) ((st) == 3 || (st) == 6)
int coop_actor_live(uint64_t actor);
int coop_actor_is(uint64_t a, uint32_t gen);   // the actor a of that generation, still in the world
int coop_actor_gen_is(uint64_t a, uint32_t gen);   // a still carries that generation (+0x10)
uint64_t coop_link_actor(uint64_t link);        // an ActorLink's actor, 0 when it no longer names one
uint64_t coop_link_actor_live(uint64_t link);   // ... and in the world
uint64_t coop_rider_of(uint64_t actor);         // its Rider component
uint64_t coop_rider_mount(uint64_t rider, uint32_t *seat, uint32_t *type);   // what a Rider sits on, 0 nothing
uint64_t coop_actor_ref(uint64_t a);   // the actor's link reference, what its ActorLinks point at
uint64_t coop_contact_attacker(uint64_t entry);   // a received-hit entry's attacker (main+0x1cd263c's rule)
int coop_actor_imaginary(uint64_t a);   // an Autobuild preview's actor
// A placed actor's placement hash ([actor+0x370]+0x88), the same in every game; 0: none (made at run time).
uint64_t coop_actor_hash(uint64_t actor);
// MurmurHash3 x86 32-bit, seed 0: the game's hash of names (blackboard keys, game data, an Enum's values, logic plugs).
uint32_t coop_murmur3(const char *s);
// An effect handle (pool, -, index, generation) still names its live effect: the pools' bases and strides at
// main+0x395f388 / +0x395f390, the entry's generation at +0x20.
int coop_fx_alive(const uint8_t h[8]);
// The distance from the nearest Link at which the game unloads the actor: its delete distance plus its offset
// ([[[actor+0x370]+0x18]+0xc8] +0xac and +0xa8). 0: not readable.
int coop_actor_delete_range(uint64_t actor, float *range);
// A physics body's last transform (+0x98, 3x4 rows): its place and rotation rows. 0: none, or not finite.
int coop_body_pose(uint64_t body, float p[3], float r[9]);
// An actor's main physics body, [[[[actor+0x228]+0x50]+0x20]+0x150] (the components, physics, its controller), as
// main+0x98b050 reads it; 0: none.
uint64_t coop_main_body(uint64_t actor);
uint64_t coop_attention_comp(uint64_t actor);     // the AttentionSender component (comps+0x130) unchecked: its bytes at +0x24 are the reason masks; 0 none
uint64_t coop_attention_sender(uint64_t actor);   // its AttentionSender component (comps+0x130), whose +0x18 is the actor; 0 none
int coop_create_refused(const char *name);   // a name never made on another game's word (coop_game.c)
uint64_t coop_resident_named(const char *name, uint64_t *ref_out);   // actor (and its reference object) or 0
int coop_is_resident(uint64_t actor);
uint64_t coop_player_actor(void);                                    // the resident "Player": this PC's Link
uint64_t coop_guest_call(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);
uint64_t coop_guest_call5(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4);
uint64_t coop_guest_call6(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5);   // (the same, six arguments)
uint64_t coop_guest_call7(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6);

// Spawning: a request fills handle (0x40 bytes, kept alive until claimed); coop_handle_status reads 3 when the actor
// exists; coop_claim puts it in the world and returns its actor, with its reference object in *ref.
int coop_request_create(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle);
// The same with an instance-parameter list at the create argument's +0x58, as an enemy's drop makes a chest (coop_game.c).
int coop_request_create_params(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle, uint64_t list);
// The same with a parent actor at the create argument's +0x68 (coop_game.c).
int coop_request_create_parent(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle, uint64_t parent);
// The same, made as an autobuild makes its devices: the create argument's +0x80 (the create information's +0x78 the
// actor's constructor reads) holds the autobuild's type object (coop_game.c).
int coop_request_create_autobuilt(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle);
int coop_handle_status(const uint8_t *handle);
// A request given up: its record released as the game does with one (main+0x5557e0: a failed one, status 4, freed; a
// pending one cancelled and freed) and the handle cleared. Every handle not claimed must go through this: the actor
// manager's request records run out otherwise, and then no actor can be made at all.
void coop_handle_release(Cpu *c, uint8_t *handle);
uint64_t coop_claim(Cpu *c, uint8_t *handle, uint8_t *link, uint64_t *ref);
// Gives a new Player the first Player's update links to the resident helpers (ThrowBox, CarryBox, ...).
void coop_copy_dependencies(Cpu *c, uint64_t model, uint64_t copy, int verbose);


void coop_fill_controller(uint64_t ctl, uint64_t buttons, const float stick[4], uint32_t *prev, float held[32]);

int coop_as_command_name(uint64_t me, char *out, int n);
uint64_t coop_gear_row_actor(uint64_t eq, int row);
uint64_t coop_guest_call6f(Cpu *c, uint64_t fn, float f0, float f1, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5);
uint64_t coop_shooter_row_actor(uint64_t sh, int row);
int coop_shooter_row_index(uint64_t sh, uint32_t key);

int coop_xlink_users(uint64_t actor, uint64_t *eu, uint64_t *su);
void coop_fx_stop(Cpu *c, uint64_t pair);
// An effect (ELink) or sound (SLink) started by key on its user, into a handle (main+0xa98cf8, main+0xa98d00)
#define COOP_EMIT_EFFECT 0xa98cf8
#define COOP_EMIT_SOUND 0xa98d00
// A held effect-and-sound handle pair made blank (both halves index -1), as the game's stop and "is it playing" read it.
static inline void coop_fx_pair_blank(uint8_t h[16]) {
    memset(h, 0, 16);
    h[0] = h[8] = 0xff, h[2] = h[3] = h[10] = h[11] = 0xff;
}

int coop_gear_kind(const char *n);
uint64_t coop_eq_field(uint64_t actor);
int coop_gear_in_hand(Cpu *c, uint64_t eq, uint64_t row);
void coop_eq_gear(uint64_t eq, char now[][32]);
uint64_t coop_gear_string(uint8_t st[0x60], const char *text);
int coop_eq_points_to(uint64_t eq, uint64_t actor);
uint64_t coop_eq_of_actor(uint64_t actor);
void coop_gear_hand(Cpu *c, uint64_t eq, int k, int in);
uint64_t coop_gear_attachment(uint64_t w);
uint64_t coop_eq_item(uint64_t eq, int kind);

int coop_actor_named(uint64_t a, const char *name);
uint64_t coop_att_comp(uint64_t a);
int coop_att_on_item(uint64_t a);
int coop_att_state(uint64_t a);
uint64_t coop_link_lifts(void);
int coop_body_type(uint64_t body);   // a physics body's motion type, 0 static, 1 keyframed, 2 dynamic; -1 no body

#ifdef __cplusplus
}
#endif
