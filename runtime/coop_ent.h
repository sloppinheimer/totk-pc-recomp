// Co-op: entities (docs/coop/entity-sync.md, cited as S). Shared by coop_ent.c (the table, identity,
// reading the world, the passes), coop_ent_own.c (ownership and the messages), coop_ent_rec.c (reconcile, bonds, the
// glue across owners) and coop_ctn.c (what was kept of the v3 code: the drive, the devices, the copy maker, the gates).
// TotK 1.4.3 main offsets. Every timer is wall-clock milliseconds (ent_ms) unless a name ends in _us (world clock).
#pragma once
#include <stdatomic.h>
#include <stdint.h>

#include "coop_ctr.h"
#include "cpu.h"
#include "platform/platform.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ENT_N 768
#define ISL_N 768
#define BOND_N 1024
#define STATED_N 128
#define REQ_N 64
#define OP_N 16
#define SERVE_N 8
#define ASK_N 16
#define ANS_N 64
#define ENT_PEND_N 64
#define EV_N 1024
#define GRP_N 512
#define REC_N 64
#define ENT_PEERS 8              // per-peer arrays are indexed by relay id - 1
#define ENT_MEMBERS 21           // the game's group limit: a glue is refused at 22
#define ENT_BONDS 48             // bonds of one statement (S 6.2)
#define BP_SIZE 0x1818           // a CmbAct: header, 21 parts of 0x118 from +0xc, 21 bonds of 12 from +0x1704, the tail

// inc 0: a map actor, serial its 31-bit key (S 4.3). Hashed and compared field by field, never as bytes.
typedef struct { uint64_t inc; uint32_t serial; } Eid;
static inline int eid_eq(Eid a, Eid b) { return a.inc == b.inc && a.serial == b.serial; }
static inline int eid_lt(Eid a, Eid b) { return a.inc != b.inc ? a.inc < b.inc : a.serial < b.serial; }
static inline int eid_zero(Eid a) { return !a.inc && !a.serial; }
static inline uint64_t eid_hash(Eid a) {
    uint64_t h = (a.inc ^ ((uint64_t)a.serial << 32 | a.serial)) * 0x9e3779b97f4a7c15ull;
    return h ^ h >> 29;
}

enum { LIFE_LIVE, LIFE_DEAD, LIFE_GONE, LIFE_FREE };
enum { CLS_IDLE, CLS_HOLD, CLS_RIDE };
enum { ENT_GREEN = 1, ENT_MAP = 2, ENT_PREVIEW = 4, ENT_COPY = 8, ENT_HELD = 16 };   // only GREEN is sent
#define ENT_UNTOLD (ENT_PREVIEW | ENT_HELD)   // nothing is told of it: a hologram; a thing that stood here before (coop_ent_saved.c)
enum { ST_AGREE, ST_FAR, ST_WAIT_MAKER, ST_MAKING, ST_DIFFER, ST_NOT_SHOWN };
enum { WHY_NONE, WHY_CREATE_FAILED, WHY_BOND_NOT_READY, WHY_BOND_POSE, WHY_FULL22, WHY_NO_RECIPE, WHY_MAP_MEMBER,
       WHY_OWN_MEMBER, WHY_MAKER_FAILED, WHY_TABLE_FULL };

typedef struct {
    uint8_t used;
    Eid id;
    uint64_t owner; uint32_t epoch;      // a pair from a message through ent_apply_owner (S 5.0); own_claim, the id table, the saves and an owner's own let-go (stmt_apply) write it too
    uint8_t life, death_kind, flags;     // death_kind 0xff: a plain delete
    char name[48]; float scale[3], radius;
    uint64_t actor; uint32_t gen;        // this game's actor (0: not here) and actor +0x10 when taken
    uint64_t main_body;                  // cached while gen matches
    float m[12];                         // its main body's matrix as last read (phase 0 step 3)
    int64_t moved_ms;
    uint8_t handle[0x40], link[0x40]; uint8_t making; int64_t make_ms;   // our own create of a copy (S 4.1)
    uint8_t mir_owner; uint32_t mir_id;  // the object mirror's name for it at entry (S 4.4), 0: none
    uint8_t mir_asked, mir_known;        // the mirror was asked / has answered
    uint64_t mir_actor; uint8_t mir_resolved, mir_copy;   // a pair received: the actor the mirror has for it (0 none)
    int64_t pass_ms, unload_ms, death_ms;   // an island of one: its last reconcile pass; an owned unload; a death replayed
    uint8_t batch;                       // the maker run it came from (PREVIEW, S 4.6)
    uint8_t holo_seen; int64_t preview_ms;   // PREVIEW: a part of its run has shown the hologram bit; when it was minted
    uint8_t end_hold, end_ride, death_due;   // world changes noted for phase 0
    int16_t isl, st;                     // owned: its Island; foreign in a statement of two or more: its Stated; else -1
    // a foreign island of one keeps here what a Stated keeps for a build:
    float root_m[12]; int64_t pose_ms, pose_us;   // pose_us: the owner's clock of the last POSE taken (a slot is read every frame)
    uint8_t state, why, passes; int64_t backoff_until, backoff; uint32_t digest, st_digest;
    uint8_t cls, offer; int64_t cls_ms;  // the owner's class and OFFER flag from POSE
    uint8_t named;                       // an ISLAND, GRANT or POSE named it since the last NEED(0, 0) to its owner
    uint8_t far_seen;                    // listed as a far end by a statement this pass
    int64_t stated_ms, dead_ms, entered_ms;
    int64_t fused_until;                 // (a copy this Link fused) its owner's statement does not bring it back here before then
    uint8_t asked;                       // a request of this game is open on it (S 5.2)
    uint8_t bond_wanted;                 // out of the drive: a bond is being made (S 7.3 step 1)
    int64_t left_ms;                     // when its owner's word of it was last left (a Korok's puzzle this player is not at: coop_ent_rec.c rec_left)
    uint8_t saved_left;                  // ENT_HELD and looked at: it stays in this game (coop_ent_saved.c)
} Ent;

// a < b by (inc, serial). sa, sb: body keys. rel = inverse(Wa) * Wb: b's body in the frame of a's body (S 3.2).
// edge: this world's edge; ed: a glue by edge +0xed alone; ea: entity a is the edge's end A (local, not sent).
typedef struct { Eid a, b; uint8_t sa, sb; float rel[12]; uint64_t edge; uint8_t ed, ea; } Bond;

typedef struct { uint8_t used; uint8_t rec[BP_SIZE], n; Eid member[ENT_MEMBERS]; uint32_t digest; int64_t tried_ms; } Recipe;

typedef struct {            // an island this game owns (S 3.3)
    uint8_t used;
    Eid root; uint16_t n; int16_t m[ENT_MEMBERS];           // Ent indexes, ascending by Eid
    uint32_t digest, epoch; uint8_t cls, has_far;
    uint32_t stated_digest; uint8_t owed[ENT_PEERS];
    struct { uint32_t digest; uint8_t state, why; int64_t ms, diff_since, owed_ms; } peer[ENT_PEERS];
    int64_t moved_ms, class_ms, pose_ms; uint8_t class_sends;
    uint32_t dev_sig;                                       // what the last POSE said of its devices: a change is sent at once
    uint8_t frozen; int64_t offer_ms;
    int16_t rec;                                            // its Recipe, -1 none
} Island;

typedef struct {            // a statement of two or more members, or of one member with a bond (S 6.2)
    uint8_t used;
    uint64_t from; Eid root; uint32_t counter, digest; uint16_t n, nb, nf;
    uint8_t cls, offer; int64_t cls_ms;
    struct { Eid id; uint8_t life, death_kind, green; float rel_root[12], radius; } m[ENT_MEMBERS];
    Bond bond[ENT_BONDS];
    struct { Eid id; uint64_t owner; uint32_t epoch; } foreign[ENT_MEMBERS];
    float root_m[12]; int64_t pose_ms;
    uint8_t rec[BP_SIZE], rec_n; Eid rec_member[ENT_MEMBERS];
    int64_t ms; uint8_t state, why, passes, rung2_done; int64_t backoff_until, backoff, diff_ms, layout_ms;
    uint32_t my_digest;
    uint8_t bond_step; int64_t bond_ms, pass_ms;   // a bond being made over several frames (S 7.3 steps 1 to 5)
    Bond bond_now;                                 // the stated bond that make is for
    uint8_t mk_fail;                               // the copy maker's runs for it that failed, one after another (coop_ent_rec.c)
} Stated;

enum { RQ_FREE, RQ_OPEN, RQ_GRANTED, RQ_REFUSED, RQ_EXPIRED };
enum { TAKE_GRAB = 1, TAKE_RIDE };
typedef struct { uint32_t id; uint8_t state, reason, forwarded; Eid member; uint64_t to; int64_t opened, sent, closed; } Req;

enum { OP_FREE, OP_WAIT_GRANT_X, OP_SENT, OP_BREAKING };
typedef struct {
    uint32_t op; uint8_t state; Eid x, t; uint8_t sx, st; float rel[12];
    uint64_t edge, to; int64_t opened, sent; uint8_t forwards, break_tries;
} Op;

typedef struct { uint8_t used; uint64_t from; uint32_t op; Eid x, t; uint8_t sx, st; uint32_t epoch_x; float rel[12]; int64_t since; uint8_t made; } Serve;
typedef struct { uint8_t used; uint32_t id; Eid e; uint8_t kind; uint32_t value; int64_t opened, sent; } Ask;

enum { ANS_TAKE = 1, ANS_BOND, ANS_REQ };
typedef struct {            // the owner's memory of an answer, stored as fields and built again when sent
    uint8_t used; uint64_t from; uint32_t id; uint8_t kind, type, reason, send, n; int64_t ms, until, sent;
    uint64_t owner, asker; uint32_t epoch; Eid m[2 * ENT_MEMBERS]; uint32_t sw, on; uint64_t payer;
} Ans;

typedef struct { uint32_t sent_counter, taken_counter; uint8_t index_miss; int64_t need_ms, ok_ms; uint32_t need_number; } EntPeer;   // ok_ms: when its index last agreed with this table

enum { DEC_NONE, DEC_MINT, DEC_MINT_PREVIEW, DEC_ASK_MIRROR };

enum { EV_NONE, EV_GLUE, EV_STRUCT, EV_DELETE, EV_DEATH, EV_CREATED, EV_GRAB, EV_TOGGLE, EV_SWITCH };
typedef struct {            // (the ring is under a mutex)
    uint8_t kind, flag, decision, batch; uint32_t gen, reason; uint64_t actor, a2, lr, edge;
} Ev;

// ---- The group view: one island as the kept code of coop_ctn.c sees it, rebuilt by coop_ent.c each frame ---------------
struct FollowState;
typedef struct {
    uint8_t used, mine, agree, asked, teleport;
    uint8_t cls;                          // a follower: its owner's class (CLS_*), IDLE once aged; the drive does not rest a held or ridden one
    Eid root; uint64_t key64; uint64_t owner;
    int n; uint64_t parts[ENT_MEMBERS]; uint32_t gen[ENT_MEMBERS]; Eid id[ENT_MEMBERS];
    uint32_t no_write;                    // bit r: member r is behind a body other than the main one (S 3.5): not written
    float rel_root[ENT_MEMBERS][12];
    int64_t stamp_ms;                     // when phase 0 last wrote this row
    // a follower: the owner's last three root samples (newest last, its clock), the clock offset, the drive
    float hm[3][12]; int64_t hus[3], clock_off, clock_off_at, heard_us; struct FollowState *fs;
    float hv[3]; uint8_t hv_ok;           // the newest sample's root velocity as its owner read it (hv_ok 0: not sent)
    // devices: at the owner computed here, at a follower from POSE (used only when agree)
    uint32_t sw, on, fp, burn, fw, fk, fb; float pf[ENT_MEMBERS][4];
    uint64_t payer; int64_t toggled_us, payer_us;
} Grp;

// ---- coop_ent.c ----------------------------------------------------------------------------------------------------------
extern PlatMutex ent_lock;                 // the table; other takers than phase 0 wait with coop_lock_wait
extern Ent ents[ENT_N];
extern Bond bonds[BOND_N]; extern int bond_n;
extern Island isls[ISL_N];
extern Stated stated[STATED_N];
// An entity's class: its owner's stated one while it has a statement, else its own (the class from POSE).
static inline uint8_t ent_class(const Ent *e) { return e->st >= 0 ? stated[e->st].cls : e->cls; }
extern Recipe recipes[REC_N];
extern Grp grps[GRP_N]; extern PlatMutex grp_lock;
extern EntPeer ent_peers[ENT_PEERS];
int64_t ent_ms(void);                      // wall clock, ms
Ent *ent_by_id(Eid id);
int ent_is_loose(uint64_t a, char nm[48], float p[3]);   // a Zonai device that is no entity, its name and place
Ent *ent_by_actor(uint64_t actor);         // checked against gen
Ent *ent_new(Eid id);                      // NULL: the table is full (counted, logged)
Ent *ent_new_mine(uint64_t actor);         // one this game made: a new id, bound, its own at epoch 1, no mirror to ask; NULL: full
void ent_drop(Ent *e);
void ent_bind(Ent *e, uint64_t actor);     // takes the actor: gen, name, the actor hash
void ent_unbind(Ent *e);
static inline int ent_i(const Ent *e) { return (int)(e - ents); }
uint32_t ent_mint_serial(void);
void ent_full(const char *table);          // a full table: counted, one log line per 10 s
const char *ent_eid_str(Eid id, char *buf);   // "inc16.serial" (S 12.3); buf of 24
uint32_t ent_digest(const Eid *members, const uint8_t *life, int n, const Bond *b, int nb);   // S 3.4
int ent_island_members(const Ent *e, Ent **out, int max);          // the connected set e is in here, ascending by Eid
int ent_island_bonds(Ent **members, int n, Bond *out, int max);    // bonds with an end among them
uint32_t ent_digest_of(Ent **members, int n);                      // over this game's world
int ent_this_link_holds(const Ent *e);     // the island of e is the one this Link's Ultrahand holds (S 3.6)
int ent_this_link_rides(const Ent *e);
uint64_t ent_held_actor(void);             // the actor this Link's Ultrahand holds (0 none), as of this frame
void ent_mark_due(Ent *e);                 // its island is read this frame (S 3)
void ent_post(const Ev *ev);               // append to the ring (any thread)
void ent_delete_actor(Cpu *c, Ent *e);     // our own delete: the flag `ours`, the mirror row freed first (S 7.2)
int ent_peer_i(uint64_t inc);              // relay id - 1 of an incarnation, -1 none
int ent_peer_paused(uint64_t inc); int ent_peer_loading(uint64_t inc); int ent_peer_here(uint64_t inc);
void coop_ent_phase0(Cpu *c);
void coop_ent_net(void);                   // beside coop_ctr_tick
void coop_ent_drive(Cpu *c);               // (the co-op tick: coop_ent_hooks.c coop_ent_tick)

// ---- coop_ent_own.c: ownership and the messages (S 5, 6) -------------------------------------------------------------------

// ---- coop_ent_rec.c: reconcile, bonds, the glue across owners (S 7, 8) -----------------------------------------------------

// ---- coop_ctn.c: the kept code ---------------------------------------------------------------------------------------------
typedef struct { uint64_t edge, other; uint8_t key, okey, end_a, ed; } CtnEdge;          // end_a: `actor` is the edge's end A

// ---- The published sets (S 11): rebuilt by phase 0 each frame, read lock-free from any thread ---------------------------------
enum { ENT_SET_ENT, ENT_SET_OWNED, ENT_SET_FOLLOWER, ENT_SET_DRIVEN, ENT_SET_DRIVEN_BODY, ENT_SET_FOLLOWER_BODY, ENT_SET_COPY,
       ENT_SET_NOCHARGE, ENT_SET_PART, ENT_SET_REFUSE_STICK, ENT_SET_SHOOTER, ENT_SET_FOLLOW_GROUP, ENT_SET_COUNT };
int ent_set_has(int which, uint64_t key);
int ent_set_list(int which, uint64_t *out, int max);
int coop_ent_ours_delete(void);                 // the thread is inside a delete this code asked

// ---- declared here by their owner, coop_ent.c
uint32_t ent_ring_lost(void);
int ent_ring_take(Ev *out);
void ent_held_hint(uint64_t actor);
// an entity as the riders name it
int coop_ent_ride_name(uint64_t actor, uint32_t *id);

#ifdef __cplusplus
}
#endif
