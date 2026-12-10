// coop_enemy_copy.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "cpu.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// the switch: nonzero, the function is not run
int en_copy_hook(Cpu *c, uint64_t off);
// states read and sent, states taken, what copies show
void en_copy_phase0(Cpu *c);
uint32_t en_cmd_hash(const char *s);
// the command names, to a peer that came
void en_copy_burst(int id);
void en_equip_event(uint64_t holder, int slot, int thrown, const uint8_t req[0x30], uint64_t x3, uint64_t x4);
// 1: the message was this file's
int en_copy_msg(const CoopCtrMsg *m, int from);
int coop_enemy_clip_trace(uint64_t a, uint32_t *d8, float *rate, uint8_t *g126);
uint64_t en_mat_node(uint64_t actor, int k, uint32_t id, float *t, float *len, int *loops);
float en_slot_clip_len(uint64_t actor, int slot);
void en_mat_node_put(uint64_t nd, float t, float nt, float len);
int coop_enemy_chg_bits(uint64_t actor);
// (its Condition slots' touch bits: coop_enemy_copy.c cnd_bits; check.py's element touches)
uint32_t coop_enemy_cnd_bits(uint64_t actor);
// (its slots its Condition update armed: cnd_armed)
uint32_t coop_enemy_cnd_armed(uint64_t actor);
int en_cond_phase(Cpu *c, uint64_t addr);
void en_slow_calc(Cpu *c, uint64_t actor, EnCell *m);
int coop_enemy_worn_list(uint64_t *obj, uint64_t *ha, uint8_t *rt, uint8_t *slot, int max);
int coop_enemy_worn_went(uint64_t ha, int rt, int slot, uint64_t obj);
uint64_t coop_enemy_worn_held(uint64_t ha, int rt, int slot, uint64_t *enemy, int *runs_here);
// for coop_check.c: reads only
int en_read_anim(uint64_t actor, char cmd[EN_SLOT_N][40], float clock[EN_SLOT_N]);
void en_read_equip(uint64_t actor, char held[EN_EQ_N][40], uint8_t eqs[EN_EQ_N], int8_t shown[EN_EQ_N]);
int coop_enemy_gait(Cpu *c, uint64_t actor, int *gear, int *req, float *stx);
int coop_enemy_mat_shown(const EnCell *m);
void en_ai_hide_calc(uint64_t node);
void en_nohit_calc(uint64_t node, int perception);
// the latest-only key of an enemy's messages
// (below: the latest-only key of an enemy's messages)
uint64_t en_state_key(Enid id);
void coop_cam_pack(Cpu *c, NetState *st);
extern _Atomic uint32_t en_view_place_asked;
extern _Atomic uint32_t en_view_place_yes;
int en_view_calc(Cpu *c);
int coop_enemy_ai_hidden(EnCell *m);
uint64_t coop_gohma_body(Cpu *c, uint64_t actor, int i);
int coop_gohma_leg(uint64_t actor, uint64_t body);
// coop_enemy_copy.c
// on the actor's update thread, before its calc
void en_copy_precalc(Cpu *c, uint64_t actor, EnCell *m);
uint32_t en_bb_hash(const char *name);
// its index in a section, or -1
int en_bb_idx(uint64_t bb, uint32_t sec, uint32_t hash);
uint64_t en_bb_of(uint64_t actor);
int coop_enemy_bb_peek(uint64_t actor, float out[9]);
// (the ground's texture a Talus's model shows; since 2026-11-30)
int coop_enemy_tex_shown(const EnCell *m, float place[3], int num[3]);
void cct_vt_report(void);
int en_take_resume_hook(Cpu *c);
int coop_enemy_target_players(uint64_t actor, int *tgt, int *ntc);
int en_two_adopt_hook(Cpu *c);
extern _Atomic uint32_t en_two_taken;
extern _Atomic uint32_t en_two_changes;
extern _Atomic uint32_t en_two_refused;
extern _Atomic uint32_t en_two_held;
extern _Atomic uint32_t en_two_written;
extern _Atomic uint32_t en_two_noticed;
extern _Atomic uint32_t en_two_calls;
extern _Atomic uint32_t en_two_calls_player;
extern _Atomic uint32_t en_two_struck;
extern _Atomic uint32_t en_two_struck_held;
extern _Atomic uint32_t en_two_struck_back;
void coop_enemy_two_own_blow(uint64_t actor, uint32_t aid);
int en_idle_here(uint64_t actor);
extern _Atomic uint32_t en_two_ppos_asked;
extern _Atomic uint32_t en_two_ppos_other;
int en_two_ppos_hook(Cpu *c);
extern _Atomic uint32_t en_two_cam_asked;
extern _Atomic uint32_t en_two_cam_other;
int en_two_campos_hook(Cpu *c);
int en_two_camdir_hook(Cpu *c);
// (its enemy's from now, not from the held set's next rebuild: a copy's
void en_held_add(uint64_t actor, uint64_t holder);
void en_held_keep_blocks(uint64_t construct);
int coop_enemy_in_hand(uint64_t actor, uint64_t enemy);
// The record: where a shot projectile is 1, 10, 30 and 60 frames after its shoot, in the game that shot it and on a copy
// (the first 24 shots of each kind), so the two games' flights can be laid side by side.
uint64_t coop_enemy_holder(uint64_t actor);
uint64_t coop_enemy_block_holder(uint64_t actor);
// (what an enemy has fused is its enemy's while it is: below)
int coop_enemy_holds(uint64_t actor);
int coop_enemy_young_near(const float p[3], float m);
int coop_test_name_match(const char *nm, const char *pat, size_t n);
uint64_t coop_enemy_nearest_named(const float p[3], const char *prefixes, float max_m, float max_up, float out[3], float *above);
int coop_enemy_list_named(const char *prefix, uint64_t *out, int max);
void en_dp_owner(Cpu *c);
extern __thread uint64_t tl_ev_actor;
int en_event_refuse(Cpu *c, uint64_t off);
void en_take_warp_hook(Cpu *c);
void en_touch_scan(Cpu *c, uint64_t now);
uint64_t en_support_any(void);
// what this Link touched in the last second
uint64_t en_touch_raw(uint64_t now, uint64_t *run_ns, int *climb);
uint64_t en_touch_body(uint64_t now);
int en_rider_platform(const En *p, Enid *pid);
void coop_enemy_fort_bodies(Cpu *c, uint64_t talus);
int coop_enemy_deck_frame(uint64_t talus, const float near[3], float p[3], float r[9]);
int coop_enemy_body_type(uint64_t body);
int coop_enemy_deck_frame_now(uint64_t talus, float pe[3], float re[9], float pn[3], float rn[9]);
void en_take_warp_arm(EnCell *m);
int en_horse_stop_hook(Cpu *c);
int en_horse_model_hook(Cpu *c);
void en_test_drop(Cpu *c, uint64_t actor);
void coop_enemy_drop_count(int k);
int en_owner_place(const En *e, float pos[3], float quat[4]);
// the state keys a copy holds)
int en_st_held(int ix, int peer, uint16_t *ids, uint32_t *epoch);
// states taken off the wire, and refused)
void en_st_counts(uint64_t *taken, uint64_t *refused);
// (in a hand, not only on a Shooter's list)
// (a weapon just let go of is still on its enemy's Shooter's list)
// (in a hand, not only on a Shooter's list: coop_enemy_copy.c)
uint64_t coop_enemy_hand_holder(uint64_t actor);

#ifdef __cplusplus
}
#endif
