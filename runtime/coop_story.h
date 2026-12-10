// coop_story.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_net.h"
#include "coop_state.h"

#ifdef __cplusplus
extern "C" {
#endif

int coop_story_event_playing(void);
int coop_story_event_name(char *name, int n);
int coop_story_owner(const CoopAnim *anim);
void coop_story_hidden(int slot, int was, int now);
uint32_t coop_lift_id(uint64_t a);
int coop_lifts_near(const float p[3], uint64_t *out, int max);
float coop_lift_reach(void);
float coop_lift_top(void);
uint64_t coop_lift_find(uint32_t id, const float near[3]);
void coop_lift_contact(int on_it);
int coop_lift_ride_ok(int slot, uint32_t id, const float on_lift[3], const float owner_at[3]);

#ifdef __cplusplus
}
#endif
