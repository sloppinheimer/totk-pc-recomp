// coop_enemy_act_test.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

uint64_t coop_beh_record_since(void);
int coop_enemy_spawn_ahead(const char *prefix, float d, const char *cmd, float at[3]);
int coop_enemy_spawn_at(const char *prefix, float side, const char *cmd, int peek, float at[3]);
int coop_moves_done(void);
int coop_test_zl(void);
void en_test_behave(Cpu *c, uint64_t actor, EnCell *m);
void en_test_death_seen(Cpu *c);
int en_test_eat_hook(Cpu *c, uint64_t off);
void en_test_verb(Cpu *c, uint64_t actor, EnCell *m);
void en_test_verb_req(Cpu *c);
int en_testshot_msg(const CoopCtrMsg *m);
int moves_seq_pick(Cpu *c);

#ifdef __cplusplus
}
#endif
