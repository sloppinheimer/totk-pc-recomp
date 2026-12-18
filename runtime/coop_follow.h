// coop_follow.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_net.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

float coop_follow_orbit_yaw(void);
// the follower's free camera kept at the leader's pitch: degrees to add to its final pitch (limits low, high), 0 none
float coop_follow_orbit_pitch(float pitch, float low, float high);
// the follower's Link, as in contacts_filter
// one gamepad, two games: the follower's Link takes no hit (no outcome told)
int coop_follow_shields(void);
void coop_follow_pack(uint64_t me, NetState *st);
void coop_follow_tick(Cpu *c, uint64_t me, const NetState *st);
uint64_t coop_follow_link(void);
// (follow mode: the two Links stand as one, coop_follow.c)
// the two Links stand as one, the stand-in not drawn: nor is its name
int coop_follow_hides(int net_id, uint64_t standin);
int coop_follow_stands_by(void);

#ifdef __cplusplus
}
#endif
