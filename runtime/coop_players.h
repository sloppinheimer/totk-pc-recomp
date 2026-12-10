// coop_players.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_net.h"
#include "cpu.h"
#include <stddef.h>

// ---- name tags over the other players' Links (drawn by ui/coop_tags.cpp with the overlay).
// The camera: PlayerCamera's position is the eye, its rotation's columns right, up and back (it looks along -Z);
// the vertical field of view is TOTK_COOP_TAG_FOV degrees (50 until it is found in the game).
// x, y: 0..1 of the screen (the overlay's guess, TOTK_COOP_TAG_FOV); world: the anchor (vk_tags.c projects it with the
// frame's own camera); id: the player's net id
typedef struct { float x, y, dist, world[3]; int id; char name[17]; } CoopTag;

#ifdef __cplusplus
extern "C" {
#endif

// another update phase of a co-op Link
int coop_players_phase(Cpu *c, uint64_t addr);
void coop_players_phase0(void);
int coop_players_gear(Cpu *c, uint64_t addr);
int coop_player_layer(int net_id);
int coop_player_actors(uint64_t *actors, int *net_ids, int max);
// a puppet put at its owner after its physics step
int coop_puppet_place(Cpu *c, uint64_t addr);
void coop_local_input(uint64_t buttons, int32_t lx, int32_t ly, int32_t rx, int32_t ry);
int coop_name_tags(CoopTag *out, int max, float aspect);
// the EquipmentUser slots they are (coop_players.c)
extern const int coop_gear_slot[COOP_GEAR_SLOTS];
int coop_weather_now(void);
void coop_players_tick(Cpu *c);
int coop_world_role(void);
// the remote Links' positions
int coop_player_positions(float (*out)[3], int max);
// ... and their players' ids
int coop_player_positions_ids(float (*out)[3], int *ids, int max);
int coop_player_places(float (*pos)[3], float (*rot)[9], int *ids, uint64_t *actors, int max);
// TOTK_COOP_PROF=3: every function entered on a thread inside a co-op Link's calc, with a sample x0, for finding
// what such a calc changes outside its own actor (HUD prompts). Reported every 10 s with the x0s that a global of
// main holds (a singleton), and cleared.
int coop_in_remote_calc(void);
int coop_players_any(void);
int coop_players_calc(Cpu *c, uint64_t addr);
void coop_present_seen(void);
int coop_player_unshown(int net_id);
int64_t coop_player_t_ns(int net_id);
int coop_link_arrow_user(uint64_t user);
// The group views (S 12.1) and the sets, from the table. A view is the members of one connected set that have one
// owner and an actor here; the kept code (coop_ctn.c) drives and reads devices from them.
// fused to this Link's gear
int coop_fuse_mine(uint64_t a);
// paired with the owner's object of it when that comes
void coop_obj_adoptable(uint64_t a);
// not told to the others as destroyed
// this code's delete, not told to the others as destroyed
void coop_deleted_here(uint64_t a);
// fused to what a stand-in holds
// ("A Link's fused Zonai device", below)
int coop_fuse_standin_dev(uint64_t a);
int coop_my_arrow_fuse(uint64_t a, char *name, size_t n);
// an actor that is an entity now (the tick's tables)
void coop_obj_entity(uint64_t actor);
// the material of a co-op Link's old item, still watched (below)
int old_fuse_name(const char *nm);
int coop_standin_item(uint64_t actor);
// the mirror's own test of "made by this game"
int coop_obj_made_here(uint64_t actor);
uint64_t coop_link_held(uint64_t actor, int k);
// ("The Earthwake" and "The shockwave", below)
int coop_players_standin_shot(uint64_t a);
uint64_t coop_players_ew_channel(void);
int coop_link_lift_holds(uint64_t a);
// a name the object mirror sends
int coop_players_obj_sent_name(const char *nm);
int coop_is_copy(uint64_t a);
void coop_players_tree_delete(uint64_t a, uint32_t reason, uint64_t ret);
// a tree, crate, barrel, ore deposit or breakable boulder
int coop_obj_breakable(const char *nm);
void coop_players_struck_by_mine(uint64_t a);
int coop_players_set_off_here(uint64_t a);
int coop_players_set_off_by(uint64_t a, uint64_t *tag);
int coop_players_gone_delete(Cpu *c, uint64_t a, const char *why);
void coop_players_death_seen(uint64_t a, uint32_t kind);
void coop_gone_burst(int id);
int coop_gone_msg(const CoopCtrMsg *m);
int coop_obj_name_sent(const char *nm);
int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);
void coop_players_broke(uint64_t a);
// this game's own view of that player
// (below: for coop_enemy_rel.c's weak-point breaks)
int coop_players_near_sender(int from, const float p[3], float m);
void coop_players_follow_release(Cpu *c, uint64_t a);
void coop_players_follow_pose(Cpu *c, uint64_t a, const float pos[3], const float rot[9]);
int coop_players_others_object(uint64_t a);
int coop_players_blast_others(uint64_t src);
void coop_players_hold_calc(Cpu *c, uint64_t actor);
int coop_fuse_shown_att(uint64_t a);
// (what a stand-in has fused: its owner's game has the same reaction)
int coop_fuse_held_att(uint64_t a);
int coop_fuse_held_shot(uint64_t a);
void coop_players_drop_deleted(uint64_t a, uint32_t reason, int ours);
void coop_left_make(const char *name, const float pos[3], uint64_t w, uint32_t n, int owner);
int coop_left_first(void);
int coop_left_listed(int from, const char *name, const float p[3], float m, int ticks);
// unloaded here, its taker not known yet: its record goes on)
// unloaded here, not yet another's
int coop_away_has(uint32_t id);
int coop_riders(uint64_t *ridden, float (*at)[3], int max);
int coop_own_sent_objects(uint64_t *out, int max);
uint64_t coop_player_standin(int net_id);
int coop_player_standin_vel(int net_id, float out[3]);
int coop_standin_holds(uint64_t actor);
// this game's made object of that name
uint64_t coop_made_named(const char *nm);
// another game's, its copy here
uint64_t coop_mirror_named(const char *nm, const float p[3], float m);
// this game's drop n was picked up or broken
int coop_drop_taken(uint32_t n);
uint64_t coop_left_world(void);
uint64_t coop_obj_find(int owner, uint32_t id, const char *name);
uint64_t coop_link_gear(uint64_t actor, int kind);
uint64_t coop_eq_row_ref(uint64_t actor, int row);
// a live weapon-kind item, not row 0's leftover
uint64_t coop_eq_weapon(uint64_t actor);
// -1 while this game sits in a menu (nothing moves then)
// how long this game has run since its last pause, -1 while it stands
// -1 while this game sits in a menu or a load
// -1 while this game's clock and Link stand (a menu)
int coop_runs_for_ms(void);
int coop_stood_for_ms(void);
void coop_players_grave_msg(uint64_t channel, uint32_t id);
int coop_linkfx_emit(Cpu *c);
int coop_linkfx_msg(int from, int type, const void *d, int len);
void coop_players_shot_seen(Cpu *c);
// every live stand-in actor
int coop_players_all(uint64_t *out, int max);
void coop_props_carry_put(Cpu *c, uint64_t a, const float pos[3], const float rot[9]);
void coop_props_carry_hold(uint64_t a);
int coop_props_carry_speed(Cpu *c, uint64_t a, const float v[3], const float w[3]);
uint64_t coop_props_carry_place(Cpu *c, uint64_t a, const float pos[3], const float rot[9]);

#ifdef __cplusplus
}
#endif
