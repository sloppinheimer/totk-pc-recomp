// Co-op: contraptions, the gates and notes the hooks call (coop_ctn.c; the entity sync is coop_ent.h, and
// docs/coop/entity-sync.md is its specification).
#pragma once
#include <stdint.h>

#include "cpu.h"
#include "coop_ent.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif



// Read from any game thread: the sets coop_ent.c publishes each frame.
int coop_ent_is(uint64_t a);                 // an entity's actor (or a part of the batch being made)
int coop_contraption_made(uint64_t a);       // a copy this code made
int coop_contraption_follower(uint64_t a);   // a live entity another game owns, held under a request or not (G4)
int coop_ctn_driven(uint64_t a);             // a copy this game moves by the drive (not held under a request)
int coop_ctn_follows(uint64_t a);            // as the follower set: a hit's toggle goes to its owner
int coop_ctn_no_charge(uint64_t a);          // its devices are paid by another player
int coop_ctn_part(uint64_t a);               // a member of an island of two or more
int coop_ctn_runs_part(uint64_t a);          // an entity this game owns
int coop_ctn_parts_all(uint64_t *out, int max);   // every entity's actor here (the riders)
int coop_ctn_emitter_of_followed(uint64_t a);     // a device followed here, or a shot of one (its hits are the owner's to count)
int coop_ctn_sender_entry(uint64_t group);        // the entry of the group's on/off sender main+0x32eb90
int coop_g1(Cpu *c, uint64_t off);           // G1: writes kept off the bodies of copies
int coop_held_here(uint64_t a);              // this game's Link holds it with Ultrahand
int coop_rewound_here(uint64_t a);           // this game's Link rewinds it with Recall
int coop_hand_has(uint64_t a, int site);     // held or rewound here; site (RECALL_SITE_*, -1 none) counts a take by Recall
enum { RECALL_SITE_MIRROR, RECALL_SITE_KEYED, RECALL_SITE_HOLD, RECALL_SITE_ENT, RECALL_SITE_N };

// Notes from the hooks.
void coop_ctn_structure_event(void);         // a bond made or an edge removed here
void coop_ctn_toggle_asked(uint64_t comp, uint64_t actor);   // a hit here on a device another game owns
void coop_ctn_event_seen(uint64_t actor);
void coop_ctn_death_seen(uint64_t actor, uint32_t kind);
void coop_ctn_note_onoff(uint64_t node, uint64_t actor);
void coop_ctn_note_fuse(uint64_t node, uint64_t actor);
void coop_ctn_gauge_seen(uint64_t mgr);

// ---- declared here by their owner, coop_ctn.c
// devices and the drive, from the group views
// events_put, deaths_put, dev_flush, rider_weight, floats, springs, burning
void ctn_phase0_kept(Cpu *c);
// follow_rigid, dev_follow, floats_follow, events_out (the drive tick)
void ctn_drive(Cpu *c);
int coop_ctn_dev_on(uint64_t a);
void coop_ctn_dev_switch(Cpu *c, uint64_t a, int on);
void coop_ctn_dev_switch_from(Cpu *c, uint64_t holder, uint64_t d, int on, char *why, size_t n);
int ctn_alive(uint64_t a);
// a group view's drive state, for a row that is another island's now
void ctn_follow_reset(struct FollowState *fs);
// the drive lets this copy rest
int ctn_follow_rests(const struct FollowState *fs);
void ctn_follow_peek(const struct FollowState *fs, int *rest, int *no_rest, int *placed);
int ctn_part_solid(uint64_t a);
uint32_t ctn_gen_of(uint64_t a);
int ctn_alive_as(uint64_t a, uint32_t gen);
uint64_t ctn_main_body(uint64_t a);
uint64_t ctn_spr(uint64_t a);
uint64_t ctn_part_group(uint64_t a);
int ctn_part_green(uint64_t a);
uint64_t ctn_stick_rider(uint64_t a);
// the actor a rigid body is of
uint64_t ctn_body_actor(uint64_t body);
float ctn_delete_radius(uint64_t a);
int ctn_part_delete(Cpu *c, uint64_t a);
void ctn_m34_mul(float out[12], const float a[12], const float b[12]);
int ctn_m34_inv(float out[12], const float m[12]);
uint64_t ctn_call5(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4);
// the game's count of its group (1: none)
int ctn_group_count(uint64_t actor);
uint64_t ctn_body_by_key(Cpu *c, uint64_t actor, uint8_t key);
// S 3.2: the part's body list
int ctn_bodies(Cpu *c, uint64_t actor, uint64_t *body, uint8_t *key, int max);
int ctn_part_edges(Cpu *c, uint64_t actor, CtnEdge *out, int max);
int ctn_edge_held(Cpu *c, uint64_t edge, float held[12]);
// one SetTransform of a main body, exempt from G1
void ctn_place(Cpu *c, uint64_t actor, const float m[12]);
// one SetTransform of a foreign island to its newest pose (S 12.1)
void ctn_teleport(Cpu *c, Grp *g);
// the recipe (S 9.1) and the maker (S 9.2)
int ctn_recipe(Cpu *c, Ent **members, int n, uint8_t *rec_out, Eid *rec_member);
int ctn_make_busy(void);
extern const char *ctn_make_wait_why;
// a design selected, a preview open, the Link in the way
int ctn_make_waits(const float root_m[12], float reach);
int ctn_make_is(Eid root);
// 0: the maker is busy or waits
int ctn_make_start(Cpu *c, int st_i);
void ctn_make_pass(Cpu *c);
// (the asker pays for what it switches on)
extern uint64_t ctn_payer_hint;
void ctn_toggle_put(Cpu *c, uint64_t actor, int want);
// at the owner: sw, on, fw, fk, fb, fp, burn, pf, payer of an owned island
void ctn_owner_state(Cpu *c, Grp *g);
int ctn_part_on(uint64_t a);
void ctn_event_put(uint64_t actor, uint32_t gen, uint8_t bits);
void ctn_death_put(uint64_t actor, uint32_t gen, uint32_t kind);

#ifdef __cplusplus
}
#endif
