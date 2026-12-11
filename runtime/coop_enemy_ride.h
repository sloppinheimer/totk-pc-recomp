// coop_enemy_ride.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"
#include "coop_enemy.h"

void en_rider_say(Cpu *c, En *e, uint64_t plat, int k, Enid pid, int copy);
void en_rider_owner(Cpu *c, En *e, EnState *s, uint32_t frame);
int en_rider_copy(Cpu *c, En *e, const EnState *a, const EnState *b, double t, float pos[3], float quat[4]);
uint64_t en_support_any(void);
void en_touch_scan(Cpu *c, uint64_t now);
uint64_t en_touch_body(uint64_t now);
uint64_t en_touch_raw(uint64_t now, uint64_t *run_ns, int *climb);
int en_rider_platform(const En *p, Enid *pid);
int coop_enemy_deck_frame(uint64_t talus, const float near[3], float p[3], float r[9]);
int coop_enemy_deck_frame_now(uint64_t talus, float pe[3], float re[9], float pn[3], float rn[9]);
void en_take_warp_hook(Cpu *c);
void coop_enemy_fort_bodies(Cpu *c, uint64_t talus);   // a fort Talus's boards, cached for this frame
void en_take_warp_arm(EnCell *m);   // a take-over's first frames, watched for a throw ("A take-over throws no one")
