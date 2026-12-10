// coop_contact.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

void coop_contact_link_blow(void);
void coop_contact_kept_note(uint64_t copy);
uint64_t coop_contact_link_blow_ns(void);
uint64_t coop_contact_kept_ns(uint64_t copy);
void coop_hit_update(Cpu *c);

#ifdef __cplusplus
}
#endif
