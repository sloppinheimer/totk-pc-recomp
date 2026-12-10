// coop_enemy_fx.c: what it gives other files.
#pragma once
#include <stdint.h>
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "cpu.h"
#include <stddef.h>

// ---- A copy's material animations (ENM_MATPH; the lead's Zonai items, 2026-11-26) ----------------------------------
// The XLink poll's part main+0x2b80360 names and moves the users' Mat slots (their index after the AS and Skl groups)
// from the model's animation player: main+0x2be374 (the actor's [+0x228]+8 model unit, its +0x28) +0x40, its material
// animations' count the u16 at +0xfa, their entries at +0x50 (0x20 bytes each, +0x48 of them at most), each one's
// animation id at +0 (its name by main+0x2836f8c) and its frame the float at [[[[entry+0x10]]+8]]; a changed id is named
// (main+0x2b7b308), an unchanged one's frame moved (main+0x2b7b374) [read: Ghidra; main+0x1b5707c reads the same frame
// for its query]. That float is the animation's own frame, which its player steps and wraps at the loop's end [guess:
// the chain has the shape of an animation object's frame-control pointer at +8; no symbol names it]. Each game plays a
// copy's material animations on its own clock, so a looping one runs at its own phase: the Zonai constructs'
// Mat[0]/StringLoop (its frame-0 PowerStedy, ZonauPower_Steady) wrapped 1.8 s from its owner's on a Flux Construct and
// about 10 s on a Zonai Golem in build/night-moves/Zonau_Robot and Zonau_Golem, the copies' glow pulsing apart with it.
// Each game keeps, per entry, its frame's rate (frames a second, from its steps between pre-calcs) and its loop length,
// known once two wraps in a row gave the same length (a wrap from frame f0 to f1 after dt is a loop of f0 + rate*dt - f1
// frames: a one-shot restarted midway under its id gives another length, which forgets it). Both games keep this
// (mat_track), so the record's "mph" carries each entry's id, frame, rate and loop for check.py's mph judge.
// The owner tells each entry's id, frame, rate and loop with its frame's stamp every 10 frames; the copy's game, on an
// entry of the same id, moves the frame to its owner's at the time this game shows that owner at (coop_enemy_shot.c
// en_shot_T_of, the time its actions and poses are shown at: the frame told plus its rate times that time less the
// stamp) when it is more than 0.1 s behind, through the loop's end when it is ahead by more and the loop is known (one
// wrap, as its own would make). With no loop known it is only moved forward: a frame lower than the record's last is
// the action gone back to the trigger pass, which fires the slot's frame-0 triggers again.
// Where it is moved (PLAN.md D84): that float is an output. Each AS update the slot setter (main+0x441970) puts the material
// node's frame into it, so a frame written there was gone by the next: of a copy's four Constructs in build/rune2-1201/
// Zonau_Robot_D none was moved in 90 s, 19 to 95 frames behind its owner, but for the seconds its game stood in a menu,
// and those were taken back as it ran again (A's 187.8 at 39029, 128.5 at 39030). So the node's own time is put there
// (coop_enemy_copy.c en_mat_node), and the loop is the node's length, known at once.
// On by default since build/matph-zr (Zonau_Robot_D, 2026-11-26): the four Construct copies owned in A at -0.14 to
// -0.27 s from their owner's glow phase over 35 pairs each, against +4.63 to +4.69 s without it (build/zr-fan).
#define MATPH_N 4

#ifdef __cplusplus
extern "C" {
#endif

void en_fx_precalc(Cpu *c, uint64_t actor, EnCell *m);
void en_fx_phase0(Cpu *c);
void en_fx_owned(uint64_t actor, EnCell *m);
void en_fx_owned_late(Cpu *c, uint64_t actor, EnCell *m);
// the one roll (another game holds its members for this one only when this is set)
int coop_enemy_roll_on(void);
int en_roll_confirm(Cpu *c);
void coop_enemy_roll_create(Cpu *c);
// the sky drops (another game holds its own for this one only when this is set)
int coop_sky_on(void);
void coop_sky_copy_came(void);
int coop_sky_mgr_hook(Cpu *c);
void coop_sky_create(Cpu *c);
// the stars' sync: these reaches only while it is on
// the shooting stars (the same)
int coop_star_on(void);
void coop_star_copy_came(void);
int coop_star_roll_hook(Cpu *c);
int coop_star_choose_hook(Cpu *c);
void coop_star_create(Cpu *c);
int en_fx_hook(Cpu *c, uint64_t off);
void en_jav_sweep(Cpu *c);
int en_jav_held(uint64_t client);
int en_fx_msg(const CoopCtrMsg *m);
int en_fx_cc_dump(uint64_t actor, char *out, int n);
int en_actpart_hook(Cpu *c);
int en_fx_owner_act_interrupt(uint64_t actor, int cell0, char *nm, size_t n);
int en_rag_hook(Cpu *c);
int en_read_mat(uint64_t actor, const EnCell *m, uint32_t id[MATPH_N], float fr[MATPH_N], float rate[MATPH_N], float loop[MATPH_N]);
int en_liftxl_hook(Cpu *c, int name);
void en_speed_give(uint64_t x, uint64_t actor);
int en_asbridge_hook(Cpu *c);

#ifdef __cplusplus
}
#endif
