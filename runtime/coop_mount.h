// coop_mount.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_enemy.h"
#include "cpu.h"

#define GAIT_N 12   // (KIND_HORSE and KIND_ANIMAL: coop_enemy.h)

#ifdef __cplusplus
extern "C" {
#endif

// horses and animals, which the spawn sync takes too
int coop_mount_kind(const char *nm);
// another game's, sat on by this game's actor: claimed
int coop_mount_claim(const En *e);
// this game's actor sits on it
// owned, sat on by this game's actor: not handed over
int coop_mount_keep(const En *e);
int coop_mount_place(int net_id, float out[3]);
int coop_mount_msg_bytes(void);
int coop_mount_gait_read(Cpu *c, uint64_t actor, const char *nm, float out[GAIT_N]);
// an entry freed (cell) or changing owner (cell -1)
void coop_mount_forget(int i, int cell);
uint64_t coop_mount_link_on(void);
uint64_t coop_mount_copy_rider_of(uint64_t a);
// coop_mount.c (horses and animals: docs/coop/facts/horses-animals.md)
// under en_lock, at the top of the ownership pass
void coop_mount_scan(void);
// (seated on this game's copy of its mount: the seat bone's, whole)
// on this game's copy of its mount's seat bone, whole
int coop_mount_seat(int net_id, float out[12]);
void coop_mount_take(En *e, int from);
// an owned entry's MOUNT, with its STATE
void coop_mount_owner(Cpu *c, En *e, int due);
int coop_mount_has_rider(int i);
int coop_mount_player_ridden(int i);
int coop_mount_enemy_rider(int i);
// another game's, stated ridden: not taken for a pause
int coop_mount_ridden(const En *e);
int coop_mount_other_rider(const En *e);
void coop_mount_owner_changes(const En *e, uint64_t owner);
int coop_horse_look(uint64_t a, int *coat, int *feet);
int coop_mount_owned_horse(uint64_t a);
int coop_mount_own_back(const En *e, uint64_t now);
// this game's player's own horse
int coop_mount_own_keep(const En *e);
int coop_mount_bind_matrix(uint64_t rider_actor, float out[12]);
void coop_mount_phase0(Cpu *c);
// the gait values and the tack
void coop_mount_precalc(Cpu *c, uint64_t actor, EnCell *cell);
// 1: it sits on a horse here, its pose is not written
int coop_mount_precalc_ride(Cpu *c, uint64_t actor, EnCell *cell);
int coop_mount_held_place_on(void);
// the actor of this game's copy of the mount its owner states that player on
// this game's copy of the mount that player's game states it on, 0 none
uint64_t coop_mount_rides(int net_id);
void coop_mount_seat_placed(int net_id, const float put[12], uint64_t standin);
int coop_mount_ride_hook(Cpu *c);
int coop_mount_herd_hook(Cpu *c);

#ifdef __cplusplus
}
#endif
