// Co-op: the enemy sync's shared types (coop_enemy.c and its sibling files; docs/coop/enemy-sync.md).
#pragma once
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "coop_ctr.h"
#include "coop_game.h"
#include "cpu.h"
#include "platform/platform.h"

#define EN_N 256          // live entries
#define EN_MAP_N 4096     // actors of a listed kind this game has
#define EN_REST_N 1024    // resting records
#define EN_TOMB_N 2048    // tombstones
#define EN_SNAP_N 16      // states kept per copy
#define EN_SLOT_N 6       // animation slots stated
#define EN_PK_N 6         // random picks stated (coop_enemy_copy.c, "A random pick")
#define EN_PCMD_FR 2      // (frames: a slot-0 command that lasted this long or less is carried in the states after it, EnState pcmd0)
#define EN_PCMD_KEEP 6    // (frames: how long after it ended)
#define AS_FROM_START 8  // (an AS slot's frame, or a controller's clock, at or under this is a play from its start: at 30 a second, a play 12 frames of 60 late; coop_enemy_fx.c copy_as_make, coop_enemy_copy.c slots_apply)
typedef struct { uint16_t node; uint8_t slot, child, seq, pad; } EnPick;   // a random selector's pick: its node index in the slot's tree, the slot, the child, its game's pick count then
#define EN_LK_N 12        // look bones stated (a Like Like's Doubt look turns nine: research R63)
#define EN_BK_N 8         // actor-blackboard keys stated (coop_enemy_copy.c bk_keys; the Flux Construct uses seven, its four block keys and the three of every family; the Mucktorok six; the Boss Bokoblin, the Gibdo and the captain four: a ninth is dropped without a word, so raise this first, with KC_N in coop_enemy_copy.c; bkm is a byte, so past 8 it must grow too)
#define EN_AK_N 3         // node-written animation-blackboard floats stated (coop_enemy_copy.c ak_keys) (coop_enemy_pose.c, "An owner's looks")
#define EN_CTRL_N 4       // blend controllers of a slot
// The reach within which a player sees an enemy (horizontal, from a Link shown in a game: its own or another player's
// stand-in), one number for the four rules that keep an enemy whole there: its owner states it every frame
// (coop_enemy_copy.c, the send rule), the owner's LOD is held for another player's stand-in and a copy's for this game's
// Link (lod_hold), and a copy in the reduced body is stepped (clip_drive). It is check.py's MISS_NEAR, the reach its
// effect, use and shot rules judge in. At 40 m, in survey's beh-b1-spear, game B's copies of the camp's three Bokoblin
// Juniors and its Dark Bokoblin 50 to 62 m from B's Link were not held and took the reduced body on 60 of 60 calc
// entries a second from 105858 to 105876: their foot component's clock stood (+0xa8 6.638 in every foot line), so they
// made none of their owners' FootStep, and their drawn pose stood 1.6 to 2.6 m from their owners' (check.txt drawn-pose).
// Over both games of beh-b1-spear and beh-b1-spear-move no copy within 45 m of its game's Link took the reduced body in
// any second, and in B most copies past 50 m did. A held enemy costs one full calc a frame and a state a frame.
#define EN_SEEN_M 60.f
#define EN_SEEN_FAR_M 65.f   // (a hold, once made, is let go past this: the band keeps it from flickering at the edge, research R55)
#define EN_ND_N 10        // active clip nodes stated (coop_enemy_copy.c, "The drawn clip nodes")
typedef struct { uint16_t def; uint8_t slot, fl; float t, len; } EnNode;   // an active clip node: its definition's index in its ASB's node table (the same in both games), its slot, fl bit 0 looping, its own time (+4) and length (+0x14)

typedef struct { uint64_t a; uint32_t b, zero; } Enid;   // placed: (placement hash, life number); made at run time: (the spawn sync's key, EN_RT)
#define EN_RT 0x80000001u
// A sky dragon's id in the shots' messages (coop_dragon.c; no entry of the table): ("DRAG0" | its index, EN_DRAGON_B).
#define EN_DRAGON_B 0x80000002u
#define EN_DRAGON_A(i) (0x4452414730000000ull | (uint64_t)(i))
static inline int enid_eq(Enid x, Enid y) { return x.a == y.a && x.b == y.b; }

enum { EN_LIVE = 1, EN_DYING, EN_DEAD, EN_UNSYNCED };
// What this game does with an actor (a map cell's state): NEW held until phase 0 has looked at it; OWN the game's own
// (not synced, far, no session); HELD claimed, in the hold of its claim; OWNED this game runs it for all; COPY another
// game runs it and this actor shows it.
enum { EM_FREE, EM_NEW, EM_OWN, EM_HELD, EM_OWNED, EM_COPY };

typedef struct {
    int64_t ns;                       // the owner's frame stamp
    float pos[3], quat[4], vel[3];
    uint8_t teleports, flags, pad[2];
} EnSnap;
typedef struct {
    uint32_t cmd, play_no;            // the command's name hash, the number of the play that set it
    float rate;
    uint8_t cur, n, pace, trate;      // pace: how fast its owner's game moved the clock, 1 + 254 x a part of the rate (0 not stated);
                                      // trate: its actor's time rate against real time (actor+0x280 x layer 0's rate x the game
                                      // speed: hit-stop, bow and flurry-rush slow), 1 + 254 x the rate up to 1, 0 not stated
                                      // (coop_enemy_copy.c slots_pace; in the former pad byte)
    struct { float clock, weight; } c[EN_CTRL_N];
} EnSlot;
#define EN_EQ_N 8         // equipment slots
typedef struct { EnSnap s; int32_t hp; uint32_t dstate; uint8_t nslot, rag, hide, vis, mem, verb, tgt, wx; uint32_t eq[EN_EQ_N]; uint32_t att[EN_EQ_N]; uint8_t eqs[EN_EQ_N]; uint32_t binfo, binfo2; uint8_t blink, gb, arm[2]; uint8_t cct, lift, dp[2]; float cvel[3], cgrav[3]; float look[4]; uint8_t lk[4]; uint8_t mv, hsm, hsm_on, mat; int32_t ato; uint32_t ati; uint8_t gq[4], rgear, gon; int8_t sidx; uint8_t ntc; float g30, stx; Enid sup_id; float sp[3], sq[4]; int8_t sup_k, sup_on, suppad[2]; int16_t lkq[EN_LK_N][4]; uint8_t lkb[EN_LK_N], lkn, bkm; int8_t bkv[EN_BK_N]; uint8_t akm, swn, chg, akpad; float akv[EN_AK_N]; uint32_t swh[4]; uint8_t pkn, qev, slp, pkpad[1]; EnPick pk[EN_PK_N]; uint8_t bbn, hitb, devon, bur; float bbv[8][3]; int16_t brn; uint16_t tex; float brv[16]; uint8_t ndn, ndpad[3]; EnNode nd[EN_ND_N]; float fd[2]; uint32_t cdw; int8_t kst; uint8_t pfr0; uint16_t cseq0; uint32_t pcmd0; EnSlot sl[EN_SLOT_N]; } EnState;   // pfr0, cseq0, pcmd0: slot 0's command changes counted (cseq0, wrapping), and the command before the current one with the frames it lasted when that was EN_PCMD_FR or fewer, carried EN_PCMD_KEEP frames after it ended, 0 none (coop_enemy_copy.c "A command of a frame");   // cdw: its Condition slots' touch bits (coop_enemy_copy.c cnd_bits), 0 not stated;   // kst: a Gloom Hands swarm's kernel state + 1 (coop_enemy_copy.c swarm_state_of), 0 none;   // chg: not used, 0;   // ndn, nd: its slots' active clip nodes, slot 0's first; fd: slot 0's fade, its progress (S+0x180) and speed (S+0x188) (coop_enemy_copy.c, "The drawn clip nodes");   // swn, swh: 0x80 | how many of its sweep-out sets are on (not state 0), and their hashes (coop_enemy_arm.c), 0 not stated;   // akm, akv: its node-written animation-blackboard floats (coop_enemy_copy.c ak_keys), bit k of akm the k-th stated;   // akpad: a Mucktorok's shark, 0x80 | bit 0 asleep | bit 1 its model bind cleared, 0 not stated (coop_enemy_copy.c "The shark's sleep and bind": the pad byte is taken);   // bkm, bkv: its bound actor-blackboard keys (coop_enemy_copy.c bk_keys), bit k of bkm the k-th stated;   // pkn, pk: its animation's latest random pick per slot and node (coop_enemy_copy.c pick_hook);   // brn, brv: the bone its bone modifier's request moves (-1 none) and that bone's model record as its model phase left it, floats 8 to 23 (coop_enemy_pose.c "A bone a request moves");   // bbn, bbv: the blackboard values its kind's applying units read, bit k of bbn the k-th stated (coop_enemy_copy.c "Values its owner's AI sets");   // tex: what a Talus, its arm or a Pebblit was painted with, the ground's texture | (1 + its kind) << 8, 0 not stated (coop_enemy_copy.c "The ground's texture on a Talus"; in a pad word after brn)   // mat: 0x80 | which of its kind's part materials its model shows, bit k the k-th (coop_enemy_copy.c "What an enemy's model shows of its parts"), 0 not stated;   // lkq, lkb, lkn: the rotations its looks left on its skeleton's records lkb, x y z w over 32767 (coop_enemy_pose.c)   // sup_*: the enemy it stands on, that enemy's body k, and its place and turn in that body's frame (coop_enemy_copy.c riders);   // qev: a quadruped's Quadruped event in play (Q+0x68; 0x38 none), 0 not stated (coop_enemy_copy.c gear_of; in a pad byte after pkn, since gpad became ntc)   // gq, rgear, g30, stx: a quadruped's gear (Q+0x20..+0x2c, Q+0x30) and its animation blackboard's RequestGear and StickX, gon 1 when stated (coop_enemy_copy.c gear_of);   // ato, ati: the object mirror's owner and number of what is fused to slot 0's thing (coop_enemy_copy.c "A placed device"), ati 0 none;   // mv: its form and senses, and a Horriblin's way of moving (coop_enemy_copy.c mv_of), 0 none;   // dp: its AI's draws and put-aways, a 16-bit word (dp[0] the low byte): for equipment slot k, bit 2k turned at each draw or put-away of it and bit 2k + 1 set when the last was a draw (PLAN.md step 6.2);   // lift: its Liftable's state, 0x80 | the state (+0x34; 6 thrown), 0 none or not stated (PLAN.md step 6.2);   // look, lk: its model controller's looks (B.33): floats +0x4c +0x54 +0x58 +0x5c, bytes +0x9b +0x9c +0x9e, lk[3] 1 when stated;   // gb: 0x80 stated, bit 0 its attack is a swift one (B.31);   // eq: the name hash of what each equipment slot holds;   // cgrav: its character controller's gravity, as its getter gives it (coop_enemy_copy.c cct_gravity), read when cct has 0x20;   // sidx: its action-sequence scheduler's running record's index in its brain verb's container, -1 none (coop_enemy_copy.c, "The take-over resumes the owner's step")   // ntc: whom its target holder's slot 6 (the one it noticed) names, as tgt (coop_enemy_copy.c noticed_hold)   // bur: 0x80 | its Tgt sensor in the world | its Tg sensor on << 1 | its lock-on valid << 2, 0 not stated (coop_enemy_copy.c "A buried enemy")   // slp: 0x80 | 1 while its actor is asleep (state 6 or 3: a thrown part back in its reserve), 0 not stated (coop_enemy_copy.c part_sleep_follow; in a pad byte after qev)   // ndpad[0], ndpad[1]: 0x80 | its AI's last IsNoHit and perception IsEnable (coop_enemy_copy.c "No-hit and perception"), 0 none   // one stated moment of an enemy
// (hide: the model controller's "not drawn" byte, [comps+0x280]+0x9d; vis: actor+0x444 bit 23)

typedef struct {
    _Atomic uint64_t actor;           // 0 free, 1 cleared
    _Atomic uint32_t gen, frame;      // frame: the frame number of its last calc
    _Atomic uint32_t run_frame;       // the frame a graph runner of it was last entered (let through or turned away): the game thinks it
    uint32_t born_frame;              // the frame its cell was made
    uint8_t eq_seen; uint32_t eq_start_frame;   // (a copy) the equipment slots that held once what its owner's do, a bit each, all while this game runs it; the frame of its last let-go before that (coop_enemy_copy.c, against its owner's)
    uint32_t act_verb[5], act_key[5]; // (run here) per action slot, the verb and the variation and form (a hash) last told to its copies (B.38, PLAN.md step 3)
    uint8_t act_told;                 // (run here) the slots (a bit each) whose last request was told and not yet stopped
    uint8_t act_run;                  // (a copy) it runs its owner's action this frame: the arm replay and the held effects are its nodes' (B.38)
    uint8_t graph_started;            // its interrupt graph had started when it was first switched off; without it nothing is asked of its brain (B.37)
    _Atomic uint8_t warm;             // its interrupt graph has started (or 30 frames passed): only then may the switch turn it off
    _Atomic uint8_t state;            // EM_*
    _Atomic int16_t en;               // its table row, -1 none
    uint8_t kind, hash_read, retry, rt;
    uint64_t hash;                    // its placement hash, or (rt) the key coop_world.c's spawn sync gave an enemy made at run time; 0 neither yet
    uint64_t new_ns;                  // since when it is NEW
    // What pre-calc has done to the actor (its update thread only).
    uint8_t sw_on, sw_saved, body_static, pinned;
    uint32_t sw_qcount; uint16_t sw_bits; int32_t sw_root; int16_t sw_pend;   // what the four writes overwrote
    float pin[7];                     // where a held actor stands
    uint32_t slot_try[EN_SLOT_N];     // the frame a play of a slot's command last did not take (asked again 12 frames on)
    uint32_t node_due[EN_SLOT_N];     // until this frame a slot's clip nodes are put at its clock after a play at a written clock (nodes_follow)
    uint32_t node_d8[EN_SLOT_N];      // (a copy) and from the AS update after this count (G+0xd8) for NODE_UPDATES updates: a play's, or the first after a gap (slots_apply)
    uint8_t node_d8_on;               // bit i: slot i's node_d8 is set
    uint32_t as_d8, as_frame, sa_frame;   // (a copy) G+0xd8 as slots_apply last read it, the frame it last moved, and the frame slots_apply last ran as a copy's; 0 none yet
    uint32_t as_run;                  // (a copy) coop_sess_run_no at as_frame: how many of the gap's frames this game's world ran
    uint8_t node_said;                // node moves of this copy logged (nodes_follow)
    uint8_t clip_far;                 // (a copy) its last calc took the reduced body with no Link near it: clip_drive leaves its clip to this game (slots_apply)
    uint8_t nd_off[EN_SLOT_N], nd_puts[EN_SLOT_N]; uint32_t nd_cmd[EN_SLOT_N];   // (a copy) frames running a slot's nodes stood off their owner's, puts of them in the command nd_cmd (nodes_meet)
    _Atomic uint64_t lift_ask_ns;     // (a copy) when a lifter of this game last asked to lift it: its owner is asked for it (own_pass)
    _Atomic uint64_t blow_ns;         // (a copy) when this game's player's blow on it was last sent whole (coop_enemy_hit.c)
    _Atomic uint32_t blow_serial;     // (a copy) that blow's number, carried on the life it then lost (MHit pad)
    uint32_t rate_cmd[EN_SLOT_N]; float rate_own[EN_SLOT_N];   // the owner's command and rate slots_apply last stated per slot, put back at a take-over (slots_release)
    uint32_t was_cmd[EN_SLOT_N]; float was_clk[EN_SLOT_N];   // (a copy) the owner's command and current clock slots_apply last took per slot: a clock that falls under the same command is a new play of it
    float was_sclk[EN_SLOT_N];   // (a copy) and its owner's stated clock then (show_ndc, before pass 2's run on): the fall test's, coop_enemy_copy.c slots_apply
    // (a copy; coop_enemy_copy.c slots_apply, "An owner's empty slot 0") the owner's stamp of the shown state the slot-0
    // test last took, how many shown states running have stated slot 0 empty, the frame it last ran, the frame a stop
    // last did not take, and the command hash a taken stop stopped (not asked again while it reads so)
    int64_t show_sns, s0_sns;
    uint32_t s0_frame, s0_try, s0_done;
    uint8_t s0_n;
    uint64_t clip_d8, clip_mark;      // its animation player's AS_update count (G+0xd8) at its last calc entry (after our own call), and at the last record line
    uint64_t own_d8, own_g, own_ns; uint8_t own_have;   // (the owner's record line: G+0xd8 at its last line, the animation player it was read from and when, and whether that was read while this game ran it)
    uint8_t clip_have; _Atomic uint32_t clip_ours, clip_red, clip_polls;   // since the last record line: the mod's AS_update calls, calcs that took the reduced body, the mod's arm polls (PLAN.md step 3 part 7)
    _Atomic uint32_t clip_maskc, clip_calls, clip_seen_c; uint32_t clip_our_frame, clip_poll_frame;   // since the last record line: calcs driven through the 0xc4 pause mask (gate C), calc entries, entries that read gate C; the frames of the mod's last AS_update and arm poll (PLAN.md step 6.1)
    uint64_t lift_let;   // the held reference (first 8 bytes of Lifter+0xc8) a copy's lifter was asked to let fall, once each (PLAN.md step 6.1's plateau run)
    uint32_t lift_frame; // the frame it was last asked
    int16_t lift_st;     // the copy's Liftable state (+0x34) last logged, -1 none (PLAN.md step 6.1's plateau run)
    uint8_t lift_end;    // in this thrown state of the copy's (PLAN.md step 6.2): bit 0 its thrown attack was ended, bit 1 it was logged as left; 0 again once it leaves the state
    uint8_t clip_gate_prev, lod_held;   // (lod_held: this game holds the enemy's LOD with LOD_HOLD_N, lod_hold)   // the last calc entry found the reduced body or a held gate C (clip_drive's frame rule)
    uint64_t clip_c_since, clip_c_last;   // when (en_now) gate C began to hold at the calc's entry (0: not holding), and when it was last read holding
    uint64_t was_moved_ns[EN_SLOT_N];   // (a copy) when its owner's stated clock of the slot's command last changed (slots_apply's stood-fall test)
    uint32_t give_frame; uint8_t give_on, give_still;   // (a copy again after this game ran it) the frame of that change, and whether its clip stood then (coop_enemy_copy.c slots_apply, "the first states after a hand-over")
    _Atomic uint64_t own_live_ns;   // (an enemy this game runs) when (en_now) a calc entry last found its clip updated, or not held by its game's own reduced body or gate C (clip_drive; coop_enemy.c an_still)
    _Atomic uint32_t turned, leaks, passed;   // entries the switch turned away; node ticks that got through; entries let through (it thinks)
    _Atomic uint32_t warm_turned;     // runner entries turned away in its warm-up, before its interrupt graph started (coop_enemy_copy.c en_copy_hook)
    uint8_t ev_perf, ev_ease;         // a copy playing its part in this game's story event (1; 2 given up, EV_CAP), and its ease back after it (coop_enemy_copy.c "A copy in a story event")
    uint32_t ev_since;                // the frame it began performing
    _Atomic uint8_t warm_fb;          // 1: its interrupt graph had not started by frame 10 of its warm-up, its runners let through again
    _Atomic uint32_t n_play, n_hard, n_soft, n_off;   // plays asked, clocks written, rates bent, frames not at the pose asked
    // What pre-calc shows (phase 0 writes it under the sequence, pre-calc reads it whole).
    _Atomic uint32_t seq;
    float show_pos[3], show_quat[4];
    float show_vel[3];   // (a copy) its owner's velocity in the state shown, m/s (EnSnap.vel): coop_enemy_fx.c en_speed_give
    uint8_t show_on, show_teleport, new_put;   // new_put: its first pre-calc looked for its owner's place (coop_enemy_copy.c new_copy_place)
    EnSlot show_slot[EN_SLOT_N];
    uint8_t show_ndn; EnNode show_nd[EN_ND_N]; float show_ndc[EN_SLOT_N], show_fd;   // its owner's active clip nodes, each slot's current controller clock as stated with them (before pass 2 moves it on to T), and slot 0's fade at T
    _Atomic uint32_t n_nd_pair, n_nd_in, n_nd_miss; float nd_err_max, w_err_max, fd_err_max;   // since the motion line: nodes paired, paired within half a unit, active nodes with none or another length; the largest node error, controller weight and slot 0 fade difference
    uint8_t show_nslot, show_hold;
    int32_t show_hp; uint32_t show_dstate; uint8_t show_rag, show_hide, show_mem, show_verb, show_tgt;
    uint8_t show_ntc, ntc_done;   // its owner's noticed one (EnState ntc) and the one this copy's slot 6 was last given
    uint32_t eq_att[EN_EQ_N]; uint8_t eq_state[EN_EQ_N], eq_att_tries[EN_EQ_N]; uint32_t eq_state_frame;   // what is fused to each slot's thing at its owner's (name hash), and whether it is drawn (2) or put away (4)
    // a throw of its owner's enemy to make here (B.14): written by the net tick while throw_due is 0, then throw_due set
    // (release); the copy's pre-calc copies them out and clears it (acquire, then release)
    uint8_t throw_slot; _Atomic uint8_t throw_due; uint64_t throw_x3, throw_x4; uint8_t throw_req[0x30];
    uint8_t throw_drop;               // (with throw_due) its owner's enemy let go of the slot, not threw it: the copy drops its own (main+0x1b738e4)
    uint64_t own_drop; uint32_t own_drop_id, own_drop_frame, own_ask_frame;   // (own_drop_id: its actor's id, +0x10, so another actor made at that address is not taken for it)   // (own_ask_frame: the slot check's first ask since that drop)   // what the copy dropped by its owner's word, and when: not deleted as "held otherwise" meanwhile
    _Atomic uint64_t pick_actor; _Atomic uint32_t pick_arg;   // a lying weapon of this game's its owner's enemy picked up: the copy picks it up itself (main+0x1d71dfc)
    _Atomic uint8_t tgt_back;   // the player (1 + net id) its target slot is to name again: a change too soon after the last (B.22)
    _Atomic uint8_t two_choice; uint64_t two_since_ns, two_struck_ns; uint32_t two_try_frame, two_note_frame;
    _Atomic uint64_t two_own_ns; _Atomic uint32_t two_own_aid;   // this game's Link's last blow on it while run here, and its attack id (coop_contact.c, coop_enemy_two_own_blow)   // the player (1 + net id) the owner chose for slot 0, since when, and the frames of the last write of the choice and of the last notice by the other player (coop_enemy_copy.c "One owner, two targets"; cleared at every bind; two_struck_ns the last blow, of either player, it weighed)
    uint8_t show_gb;   // its owner's game-balance bits, as EnState.gb (B.31)
    uint8_t show_mv, mv_done;   // its owner's EnState.mv, and the value last given to this actor (mv_write)
    uint8_t show_hsm, show_hsm_on;   // its owner's head-shot mask (Life+0x114a) and whether it was stated (coop_enemy_hit.c, weak points)
    uint8_t show_slp;                // its owner's EnState.slp (part_sleep_follow)
    uint16_t show_tex, tex_keep, tex_put;   // its owner's EnState.tex; the one kept from its old owner, run here; the one last painted here
    int16_t tex_mat[3], tex_par[3]; uint64_t tex_unit, tex_actor;   // the materials that show it, the parameter's place in each, and the model unit and actor they were looked up for
    uint8_t show_mat, mat_looked;    // its owner's EnState.mat; whether this actor's part materials were looked up (mat_idx)
    int16_t mat_idx[7];              // this actor's model's index of each part material of its kind (-1 none; MAT_N in coop_enemy_copy.c)
    uint64_t mat_unit;               // the model unit they were looked up in
    uint8_t show_bbn; float show_bbv[8][3];   // its owner's EnState.bbn and bbv
    int16_t show_brn; float show_brv[16];       // its owner's EnState.brn and brv
    _Atomic uint64_t unit_ctrl;      // (a copy) the controller of the one AI unit of its kind let run (its NoCalcSkip unit), 0 none
    _Atomic uint32_t unit_runs, unit_ticks;   // its runner's and its nodes' calls let through since the last unit line
    _Atomic uint32_t bm_applied;     // (a copy) the owner's records of its request's bone put since the last unit line (coop_enemy_pose.c bone_req_put)
    uint8_t show_gq[4], show_rgear, show_gon; float show_g30, show_stx;   // its owner's EnState gear (gear_write)
    uint8_t show_qev, qev_asked;   // its owner's Quadruped event, and the last one asked of this copy (gear_write)
    uint32_t qev_frame;            // the frame an event was asked of this copy: its component starts slot 0's command (slots_apply)
    uint8_t as_nplay[4];               // (a copy) the plays slots_apply made on slots 0 to 3 that took, counted (wrapping): coop_enemy_fx.c copy_as_make "A command played again unseen"
    uint8_t as_stale, as_back; uint32_t as_back_at, as_play_at; uint64_t as_play_d8;   // (a copy) slots 0 to 3 slots_apply played (bit k), the frame of the last play and its animation's update count then; as_back and as_back_at are no longer used (an owner's step backs come by ENM_ASBACK: coop_enemy_fx.c copy_as_make)
    uint8_t gear_wrote, gear_wrote_rg; float gear_wrote_stx;   // (a copy) the RequestGear and StickX gear_write last wrote before its calc, for its log
    uint8_t show_bkm; int8_t show_bkv[EN_BK_N];   // its owner's EnState bound keys (bk_write)
    uint8_t show_akm; float show_akv[EN_AK_N];   // its owner's EnState animation floats (ak_write)
    uint8_t ct_path; float ct_e; uint32_t ct_frame;   // (a copy) slot 0's catch-up in its last slots_apply: the path taken (coop_enemy_copy.c CT_*), its error and its frame; the frame record's "ct"
    uint32_t show_cdw;   // its owner's Condition slots' touch bits (cnd_bits; 0 not stated: en_cond_phase)
    int8_t show_kst; uint8_t kst_said, sw_ganon; uint32_t sw_try;   // (a MiasmaSwarm) its owner's kernel state + 1 (0 not stated: swarm_follow), lines said, in its Phantom Ganon body (since state 5, until 6), the frame of the last body or form call
    uint8_t show_swn; uint32_t show_swh[4];   // its owner's EnState sweep-out sets on (en_sweep_guard)
    uint8_t show_pkn; EnPick show_pk[EN_PK_N];   // its owner's EnState picks (pick_hook)
    uint8_t verb_forced;   // a verb was asked with force of this game's copy since it last ran the enemy (the take-over asks its owner's again: brain_hold)
    // A placed device fused to its owner's slot-0 weapon (att_phase0, att_precalc): this game's own actor of it (phase 0
    // finds it), the tries, the frame of the last, and whether the fuse was checked after it (0 not yet)
    _Atomic uint64_t att_dev;
    uint8_t att_tries, att_checked, att_gave_up;
    uint32_t att_frame;
    uint16_t show_dp;   // its owner's draws and put-aways, as EnState.dp: per equipment slot k, bit 2k turned at each one, bit 2k + 1 set for a draw
    uint16_t dp_seen; uint8_t dp_have;   // (a copy) the word last acted on or noted; whether its first shown state was noted
    uint32_t dp_mark;    // (not a copy) the show sequence (seq) when it last was not a copy: a state shown since is a new owner's
    _Atomic uint16_t dp_word;   // (run here) its AI's draws and put-aways, as EnState.dp (a copy's: its replay's, for a later take-over)
    _Atomic uint16_t dp_here;   // every draw and put-away made in this game, whoever made it, in the same bits
    uint8_t show_lift;   // its owner's Liftable state, as EnState.lift, checked where taken (0x80 | 0 to 15), else 0 (PLAN.md step 6.2)
    // (a copy, slots 0 to 3, written under seq with show_slot) the command its shown slot last left, its owner's last
    // stated clock under it and the frame (coop_sess_frame_no) the shown slot left it: coop_enemy_fx.c copy_as_make
    // gives that command's XLink AS record its owner's last frames before it names the next ("A command's last frames")
    // (and that state's controller and play, which the copy's last frame given must share for the move to apply)
    uint32_t show_endcmd[4], show_endfr[4], show_endplay[4]; float show_endc[4]; uint8_t show_endcur[4];
    int8_t show_sidx;                 // its owner's running action-sequence index under its brain verb, as EnState.sidx (-1 none)
    uint8_t ho_arm, ho_on;            // (this game ran it and another game took it) its last own place to be eased from, and the ease under way (coop_enemy_copy.c, "The old owner's ease")
    uint32_t ho_frame; float ho_dp[3], ho_dq[4];   // the ease's first frame, and the offset of its last own place and turn from the stream's first
    uint8_t take_slots;   // (taken over here) its last stated slots (show_slot, show_nslot) are its old owner's, kept for the take-over's start
    // (a copy: its owner's slot-0 carry at T (EnState pfr0, cseq0, pcmd0) and the last slot-0 change count slots_apply
    // took, with the frame it took it and whether it has one: coop_enemy_copy.c "A command of a frame")
    // (show_c0key: its owner and epoch as one number, a change of either starting the count afresh, c0_key the one taken)
    uint32_t show_pcmd0, c0_frame, show_c0key, c0_key; uint16_t show_cseq0, c0_seen; uint8_t show_pfr0, c0_ok;
    uint64_t take_ns;     // (taken over here) when: its first own calc applies take_slots only within TAKE_SLOTS_NS of it
    uint8_t tw_left, tw_first; uint32_t tw_clip; uint64_t tw_t0_ns, tw_frame0;   // (taken over here) the take-over's warp watch on, its first own frame still to come, slot 0's clip hash last frame, when it began and its frame (2 s) (coop_enemy_copy.c "A take-over throws no one")
    uint32_t lp_frame; uint8_t lp_left, tk_probe;   // tk_probe: (test) frames left of the take-over's first-frames log   // (taken over here) the frame its owner's controller gravity and velocity are written again after its first tick, and how many frames more (coop_enemy_copy.c "The take-over resumes the owner's step")
    uint8_t show_cct; float show_cvel[3], show_cgrav[3];   // its owner's character controller: the move state's index (0x80 stated) and velocity, as EnState.cct and cvel (B.38)
    uint8_t show_arm[2];   // its owner's attack layer override and hit-receive-off bit (0x80 stated), as EnState.arm (B.35)
    float show_look[4]; uint8_t show_lk[4];   // its owner's model looks, as EnState.look and lk (B.33)
    uint32_t show_binfo; uint8_t show_blink, show_bhave;   // its owner's battle-info flags and whether it is in the battle manager's list (B.20)
    uint8_t wx_type, show_wx; uint32_t wx_frame;   // the magic weather its graph last asked for (type + 1) and when; what its owner states
    uint32_t out_id;      // the attack id of the copy's blow whose outcome on this game's Link was last told to its owner
    uint8_t grace_verb, grace_tgt; uint32_t grace_frame, hold_frame, brain_log_frame, start_frame;   // a taken-over enemy's brain is held at its owner's verb and target until this frame (B.6)
    // Hits and death (coop_enemy_hit.c).
    _Atomic int32_t hit_dmg;          // life this game's hits took from the copy since phase 0 last looked
    int32_t hit_hp; uint64_t hit_ns;  // the copy's life after this game's last hit, and when
    int32_t hp_written;               // the life pre-calc last gave the copy (0: none yet)
    _Atomic uint8_t eq_drop;          // equipment slots (a bit each) whose held actor the copy must let go: its owner's enemy holds nothing there
    _Atomic uint32_t eq_make[EN_EQ_N];   // per equipment slot, the name hash of what the copy must be given (its owner's enemy holds it, the copy nothing)
    uint32_t eq_made_frame;           // the frame of the copy's last equipment create
    _Atomic uint32_t eq_pick_frame;   // the frame (| 1) its owner's game last said its enemy picked up a weapon (ENM_PICK), 0 none
    uint8_t eq_tries[EN_EQ_N];        // creates made for a slot that stayed empty: after 2 no more (30 shields were made on one copy), until 10 s after the last
    uint32_t eq_try_frame[EN_EQ_N];   // the frame of a slot's last create or attachment drop (eq_tries and eq_att_tries fall back to 0 10 s on)
    uint32_t eq_first_frame[EN_EQ_N]; // the frame of a slot's first create of its run of tries (eq_watch's lines)
    _Atomic uint8_t eq_watch;         // slots (a bit each) whose last create's outcome is still to be logged: filled, or empty a second on
    uint8_t eq_said;                  // slots (a bit each) of eq_watch whose "still empty a second after" line is out (the look then waits for the fill)
    _Atomic uint8_t eq_pend;          // slots (a bit each) whose create this code made and the game has not finished (eq_create_state; driven in the reduced body)
    _Atomic uint32_t eq_drives;       // the equipment user updates this code made for the copy in its reduced body (eq_drive), all told
    uint8_t eq_str[2][0x60];          // the strings of that create (the game may read them after the call)
    _Atomic uint32_t atk_frame, prep_frame, fire_frame;   // (run here) the frame an attack of it was last armed, a shot of its last prepared and last shot (coop_enemy_arm.c, coop_enemy_shot.c; coop_enemy.c "A fight's owner held steady")
    _Atomic uint8_t dying, kill_req, put_away, flinch;   // asked of pre-calc: the copy's death, the owner's death, the actor of a dead placement put away, a flinch
    _Atomic uint8_t rag_end;          // asked of pre-calc: this game's actor became a copy in its own full ragdoll or get-up, which is to be ended (coop_enemy_hit.c)
    _Atomic uint8_t woke;             // (a copy of a holder or reserve child) its owner said it woke for its next use: no death is asked of it until a new DEATH comes (coop_enemy_hit.c en_reserve_woke)
    uint8_t put_done, dc_saved, dc_bits, req_tries;
    _Atomic uint32_t death_word;      // (a copy) its owner's death word from DEATH, checked (0 none): the causes its death is asked with until a stated state has a valid word
    _Atomic uint32_t part_dw_at;      // (a copy of a holder or reserve child) the frame its death from its owner's DEATH began to wait for its shown state; 0 none (coop_enemy_hit.c part_death_held)
    _Atomic uint32_t orphan_frame;    // (owned) taken over in its death, its owner gone: the frame that was, 0 not (coop_enemy_hit.c en_orphan_take)
    _Atomic uint8_t orphan_made;      // (with it) 1: its owner's death had passed its commit, so its drops are made already
    uint8_t orphan_back;              // (its own thread) the drop bits were put back while it lay dying: taken again if it is a copy after all
    _Atomic uint32_t death_sig_frame; // (a copy freed at its owner's DEATH_END) the frame by which a death still waiting at phase 3 is given the signal; 0 none
    uint32_t end_hold;                // (a copy freed at its owner's DEATH_END, its death here under way) the frame until which it stays a copy of no entry, as last shown (coop_enemy_hit.c, "A copy ends as its owner did"); 0 none
    _Atomic uint8_t ai_vis;           // (owner) 0x80 | the last IsVisible its AI asked (OneShotModelSetVisible, coop_enemy_copy.c "The AI's hide"), 0 none
    _Atomic uint8_t ai_vis_app;       // (copy) its owner's request (as ai_vis) last applied to its drawn bit here, 0 none; cleared when its own AI's node runs
    uint8_t ai_bit;                   // (copy) its drawn bit is clear by its AI's hide: cleared here by its owner's request, or by this game's own AI before it was given away
    _Atomic uint8_t ai_nohit, ai_percept;   // (owner) 0x80 | the last IsNoHit / IsEnable its AI's node set (coop_enemy_copy.c "No-hit and perception"), 0 none
    uint8_t show_nohit, show_percept, nohit_app, percept_app;   // (copy) its owner's, from EnState.ndpad[0..1]; and what was last applied here
    uint8_t show_shark, shark_app, seen_sent, seen_or;
    uint64_t shark_actor;   // (copy) the shark shark_app was for: a new one starts with nothing applied
    uint32_t seen_or_frame;   // (owner) a copy's game's "in view" looked up at this frame (en_view_calc), its answer seen_or
    uint32_t slow_frame, slow_since;   // (owner) the asked slow looked up at this frame (en_slow_calc), and since when it holds; (copy) when last asked
    float slow_rate;                   // (owner) the asked rate against real time, 1 none; (copy) the rate last asked (1 none)
    float slow_factor;                 // (owner) the factor its calc's step was last scaled by (en_slow_calc), at frame slow_applied
    uint32_t slow_applied;
    uint8_t slow_role;                 // 1 + (owner) the role the slow fields above were last used in: reset at a change of role
    uint32_t seen_frame;   // (copy) what its game last said of seeing it (ENM_SEEN) and when   // (copy) the Mucktorok's shark state, from EnState.akpad, and what was last applied (coop_enemy_copy.c "The shark's sleep and bind")
    uint8_t show_hitb, hb_looked;     // (copy) its owner's EnState.hitb; which of its hit bodies were looked up (hb_body)
    uint8_t show_gauge, gauge_set, gauge_seed;   // (copy) its owner's battle-info word's bit 0; set here; its bit as this game's own AI left it is to be taken over (coop_enemy_copy.c "A hidden life gauge")
    uint8_t show_bur, bur_set, bur_seed; uint32_t bur_frame; uint64_t bur_unit, bur_actor;   // (copy) its owner's EnState.bur; what bur_write switched off; 1: this game's own AI ran it until now, what it left off is to be put back; its Tgt sensor unit, looked up for bur_actor (the owner looks it up too)
    uint64_t hb_actor, hb_body[3];    // the actor they were looked up for, and its Tgt bodies TgtArm, TgtTail, TgtArmWait (0 none)
    uint32_t hb_frame[3];             // (copy) the frame each was last asked to be added or removed
    uint8_t show_devon, devon_want, devon_tries;   // (copy) its owner's EnState.devon; the state the tries are for, and how many
    uint32_t devon_frame;             // (copy) the frame its device was last switched
    uint8_t body_type0;               // its main body's own motion type + 1 when it was made static (0: not saved), given back when it thinks again
    uint64_t why_actor;               // the actor unclaimed_why last told of (coop_enemy.c: once an actor)
} EnCell;

typedef struct {
    uint8_t used, life, kind, have_decl, offered, offer_all, stale;
    Enid id;
    uint64_t owner; uint32_t epoch;
    char name[48];
    uint64_t sup_actor, sup_ns; Enid sup_id; int8_t sup_k; uint8_t said_ride; uint64_t cp_actor; int8_t cp_k; uint8_t cp_have; float cp_lp[3];   // (cp_lp: the copy's place on its deck as last put, measured against the deck it was drawn on: rider_copy)   // (riders: the owner's support held, coop_enemy_copy.c rider_owner; the copy's line said)
    uint64_t actor; uint32_t gen; int16_t cell;   // this game's actor for it (cell -1: none)
    int32_t hp; float pose[7];        // as last read (owned) or stated
    float hand_at[3], hand_last[3]; uint64_t warp_until_ns, look_ns; uint8_t hand_have;   // (the distance hand-over's place: the last before a warp's hops, coop_enemy.c hand_place)
    uint64_t made_ns, hold_until_ns, notrun_ns, offer_ns, no_offer_until_ns, offer_seen_ns, my_hit_ns, need_ns, state_ns, owner_ns;
    uint64_t offer_to;                // the game an offer is for (0: any that runs it)
    uint64_t remake_ns;               // (made at run time, another game's, no actor here) when this game last asked the spawn sync to make it again
    uint64_t lift_sent_ns;            // (another game's) when this game last asked its owner for it, for a lift here (ENM_LIFT)
    uint64_t hit_by_ns; int hit_by;   // when another game's player last struck this game's enemy, and that player's id
    uint64_t hand_ns[3]; uint8_t hand_w;   // its last three offers to one game, made here or to this game (handover's budget)
    uint64_t tgt_me_ns, mine_hit_ns, near_since_ns, menu_hold_ns, rider_take_ns; int32_t hp_prev; uint32_t steady_epoch; uint64_t steady_owner, st_new_ns, unst_ns;   // (unst_ns: since when a copy's holder child has waited on this entry with its owner's sleep not stated, 0 none: coop_enemy_rt_awake_elsewhere)   // (run here) when it last targeted this game's Link, when this game's player last took its life, since when another Link is nearer by the steady rule's margin, its life last pass (coop_enemy.c "A fight's owner held steady")
    uint16_t sw_seen, sw_dead, sw_told, sw_ack;   // (a Gloom Hands swarm) its hands by holder index: seen alive, dead now, death told, the owner's word of it come (swarm_hands_phase0)
    uint32_t sw_resend;   // (a copy's game) the frame its kind 2 words were last sent
    uint64_t orphan_ns;               // (lying dying here) when its owner was first seen gone
    uint64_t part_ns, part_take_ns;   // (a part of an enemy, coop_enemy.c en_part_of) when its enemy was last looked for, and last claimed for it
    int16_t part_of;                  // that enemy's entry index + 1, 0 none (not a part, or its enemy not here)
    uint8_t part_sure;                // that enemy is 2 m nearer than any other it could be: only then is the part claimed for it
    uint32_t lift_kept_ep;            // (a copy) its epoch + 1 when this game's touch last kept it with its lifting owner (coop_enemy.c own_pass), 0 none
    uint64_t part_back_ns;            // claimed as a part and lost to another game within 2 s: not claimed as a part again until then (coop_enemy.c)
    uint32_t decl_no, changes, hit_serial; int32_t pend_dmg; uint8_t send_burst;
    uint32_t c0_at;   // (run here) the frame its slot-0 command last changed: coop_enemy_copy.c "A command of a frame"
    uint8_t take_wait; int take_from; int32_t take_c0, take_last; uint64_t take_ns;   // (taken over here) 1 waiting for its old owner's life, 2 come; its own at the claim; the old owner's (coop_enemy_hit.c, "A hand-over's life")
    uint32_t death_word;              // (another game's) the death word its owner's DEATH stated, checked; 0 none
    // motion and animation (coop_enemy_copy.c)
    EnState st[EN_SNAP_N]; uint32_t snap_w; uint8_t teleports, tele_seen;
    EnState cur;                      // an owned enemy as last read
    uint64_t read_ns, sent_ns, log_ns;
    // the record
    uint8_t tgt_cur; uint64_t tgt_since_ns;   // which player its target slot names, and since when (B.22: no flicker)
    uint8_t attn[0x40], attn_have;   // the attention sender's client reason bytes, as this enemy's owner has them (B.16)
    uint32_t st_used, st_lost, st_held, eq_off, eq_att_off; float err_sum, err_max; uint32_t err_n;
    uint32_t st_gap_ms, st_pass_ms; int64_t st_last_ns, st_pass_ns;   // since the motion line: the longest gap between two states taken (by their stamps) and between two passes that read this copy's state (PLAN.md step 6.1's tower run)
    uint32_t st_stood;   // since the motion line: frames shown past the newest state with a clip its owner's game held still (PLAN.md step 6.1's plateau run)
    uint32_t st_paced; uint8_t st_pace;   // since the motion line: frames run on past the newest state at a stated pace, and slot 0's last (slots_pace)
    // (run here) each slot's clock steps as its game made them, against its stated rate (slots_pace)
    float pace_got[EN_SLOT_N], pace_want[EN_SLOT_N], pace_clk[EN_SLOT_N]; uint32_t pace_cmd[EN_SLOT_N], pace_frame; uint8_t pace_cur[EN_SLOT_N], pace_n[EN_SLOT_N], pace_said[EN_SLOT_N], trate_said;
} En;

extern PlatMutex en_lock;
extern En en_tab[EN_N];
extern EnCell en_map[EN_MAP_N];
extern _Atomic int en_world_stands;   // this game's enemies do not think though they should: it is in a menu
extern _Atomic int en_active;        // a session with every peer on this sync, and this game not loading

EnCell *en_cell_of(uint64_t actor);                 // any thread; NULL when the actor is not of a listed kind
void en_reserve_prepared(uint64_t child);           // a prepare here woke that Shooter child for its next use (coop_enemy_hit.c)
int en_cell_state(uint64_t actor);                  // EM_* (EM_FREE: not ours)
uint64_t en_now(void);
int en_peer_id(uint64_t inc);
void en_send(int id, int type, const void *d, int len);        // reliable, in order, kept when the transport is full
void en_send_all(int type, const void *d, int len);
int en_out_room_of(int id);                              // the free places in that player's queue, -1 not ready
void en_log_own(const En *e, const char *what, const char *why);

// coop_enemy_copy.c
void en_copy_precalc(Cpu *c, uint64_t actor, EnCell *m);       // on the actor's update thread, before its calc
int en_copy_hook(Cpu *c, uint64_t off);                        // the switch: nonzero, the function is not run
void en_copy_phase0(Cpu *c);                                   // states read and sent, states taken, what copies show
void en_copy_burst(int id);                                    // the command names, to a peer that came
int en_copy_msg(const CoopCtrMsg *m, int from);                // 1: the message was this file's
int en_read_anim(uint64_t actor, char cmd[EN_SLOT_N][40], float clock[EN_SLOT_N]);   // for coop_check.c: reads only
void en_read_equip(uint64_t actor, char held[EN_EQ_N][40], uint8_t eqs[EN_EQ_N], int8_t shown[EN_EQ_N]);

// coop_check.c (the mismatch checker's record, PLAN.md step 1)
void coop_check_tick(Cpu *c, uint64_t me);                     // each tick in a session
void coop_check_nudge(uint64_t actor, uint64_t key, float pos[3]);   // TOTK_COOP_TEST_NUDGE: a copy put where it is not
void coop_check_arm(Cpu *c);                                   // at main+0x1bf20cc, any thread

// coop_mount.c (horses and animals: docs/coop/facts/horses-animals.md)
void coop_mount_scan(void);                                    // under en_lock, at the top of the ownership pass
int coop_mount_keep(const En *e);                              // owned, sat on by this game's actor: not handed over
int coop_mount_ridden(const En *e);                            // another game's, stated ridden: not taken for a pause
int coop_mount_claim(const En *e);                             // another game's, sat on by this game's actor: claimed
void coop_mount_forget(int i, int cell);                       // an entry freed (cell) or changing owner (cell -1)
void coop_mount_phase0(Cpu *c);
void coop_mount_owner(Cpu *c, En *e, int due);                 // an owned entry's MOUNT, with its STATE
void coop_mount_take(En *e, int from);                         // a copy's latest MOUNT
int coop_mount_precalc_ride(Cpu *c, uint64_t actor, EnCell *m);   // 1: it sits on a horse here, its pose is not written
void coop_mount_precalc(Cpu *c, uint64_t actor, EnCell *m);    // the gait values and the tack

// coop_enemy_shot.c
int en_shot_hook(Cpu *c, uint64_t off, EnCell *m);              // a prepare or a shoot of an enemy this game runs: made here and captured
void en_shot_T(int id, int64_t t);                             // the time this game shows a peer at, this frame
void en_shot_phase0(void);
int en_shot_msg(const CoopCtrMsg *m, int from);
void en_shot_precalc(Cpu *c, uint64_t actor, EnCell *m);       // a copy makes the stated calls on its own records

// coop_enemy_hit.c
void en_hit_phase0(void);                                      // hits sent and applied, deaths seen
int en_blow_owed(Enid id, uint64_t actor);                     // a blow sent whole waits here for that enemy, or its life is not yet taken
int en_blow_hold_on(void);                                     // the offers wait for it (TOTK_COOP_EN_TEST_BLOW_WAIT ...,nohold: not)
void en_hit_hand_over(En *e);                                  // this game gave e up: what it owed goes to its new owner
void en_hit_precalc(Cpu *c, uint64_t actor, EnCell *m, int off);   // life, death and the put-away on the actor's thread
void en_hit_leave(uint64_t actor, EnCell *m);                  // a copy thinks again: its death switches as they were
int en_tomb_add(uint64_t hash, uint32_t no, int flag);
uint32_t en_life_no(void);
void en_dead(En *e, const char *why);                          // the owner's: its actor is gone after its death
void en_entry_free(En *e);

// Reads of the game (any thread; 0 or the neutral value when a pointer is missing).
static inline uint64_t en_comps(uint64_t a) { return a ? coop_rd_ptr(a + 0x228) : 0; }
static inline uint64_t en_bsa(uint64_t a) { uint64_t k = en_comps(a); return k ? coop_rd_ptr(k + 0x158) : 0; }
uint64_t en_hash_of(uint64_t actor);
int en_gate_open(uint64_t actor);
int32_t en_hp_of(uint64_t actor);
int en_alive(uint64_t actor, uint32_t gen);
void en_pose_of(uint64_t actor, float pose[7]);
void en_quat_of_rot(const float r[9], float q[4]);
void en_rot_of_quat(const float q[4], float r[9]);

// Message types (60 to 89, through coop_msg.c), the horse and animal sync's (coop_mount.c) among them. Free: 81, 85.
// ENM_LIFT (73): a lifter of the sender's game would lift this game's enemy; it is offered to the sender (own_pass).
#define ENM_LIFT 73
// ENM_BLOW (81): a blow of the sender's player on its copy of this game's enemy, whole (coop_enemy_hit.c, "Blows whole").
#define ENM_BLOW 81
// ENM_AIM (108, routed to the enemy reader by coop_msg.c): a held shot's aim, its owner's to its copies (coop_enemy_shot.c,
// "A held shot's aim"). It was 81 beside ENM_BLOW from 4857778f, and the aim's reader took every blow sent whole and
// dropped it for its length: no blow of a copy's player reached its owner's damage step, so a weak-point hit took its
// life by number with no stun or critical (the tester's King Gleeok, 2026-11-24).
#define ENM_AIM 108
// ENM_SWARM (95, outside the enemy range: 90 to 94 are the element sync's; coop_msg.c routes 95 to the enemy reader): a
// Gloom Hands swarm's hand died (coop_enemy_copy.c "A swarm's hands die in every game").
#define ENM_SWARM 95
enum {
    ENM_STATE = 60, ENM_ARM = 61, ENM_DECL = 62, ENM_PLAY = 63, ENM_SHS = 64, ENM_HIT = 65, ENM_ACT = 66,
    ENM_OUTCOME = 67, ENM_DEATH = 68, ENM_DEATH_END = 69, ENM_MOUNT = 70, ENM_TOMBS = 71, ENM_CLAIM = 72,
    ENM_REST = 74, ENM_OFFER = 75, ENM_GONE = 76, ENM_NEED = 77, ENM_INDEX = 78, ENM_SYNC_END = 79,
    ENM_PROJ = 80, ENM_EQUIP = 82, ENM_MOON = 83, ENM_UNSYNCED = 84, ENM_SWEEP = 85, ENM_POSE = 86, ENM_ATTN = 87, ENM_FX = 88, ENM_PICK = 89,
};
// ENM_KACK (98), latest-only: the pose and state keys a copy holds, to its owner (coop_enemy_pose.c, "Keys the copies hold").
#define ENM_KACK 98
// ENM_SEQS (100), latest-only: the steps of an owner's Element_Sequential nodes, for its copies' (coop_enemy_seq.c).
#define ENM_SEQS 100
// ENM_HOLD (99), latest-only: a Gloom hand's hold, the owner's word and the held player's game's answer (coop_enemy_swarm.c).
#define ENM_HOLD 99
// ENM_SEEN (107), latest-only: a copy's game has its copy inside its camera's view, to its owner (coop_enemy_copy.c "Any
// player's camera").
#define ENM_SEEN 107
// ENM_ACTXL (112), latest-only: the AI's Act slot action of an enemy, from its owner to the copies' games, which give it
// to the copy's XLink users (coop_enemy_fx.c "A copy's Skl and Act slots")
#define ENM_ACTXL 112
// ENM_KOROK (113), reliable: a hidden Korok found in the sender's game, by its placement hash, and where (coop_korok.c);
// this game sets its own of that placement found when its player was there, so its own discovery event gives them the seed.
#define ENM_KOROK 113
// ENM_SAGE (115), latest-only: a player's Sages near its Link, for their copies in the other games (coop_sage.c).
#define ENM_SAGE 115
// ENM_SLOW (116), latest-only: this game's own slow motion on a copy (its rate against real time under 0.9), to the
// enemy's owner, which slows its own enemy to it while asked (coop_enemy_copy.c "A slow asked of the owner")
#define ENM_SLOW 116
// ENM_RECALL (117), latest-only, one per sender (key RECALL_KEY): an enemy's projectile this game's Link rewinds with
// Recall, its record and pose, for every other game to drive its own to (coop_enemy_shot.c "A recalled projectile").
#define ENM_RECALL 117
// ENM_GONELOG (118), reliable: the session's destroyed placed objects and cut trees, to a player in the burst
// (coop_players.c "The session's destroys").
#define ENM_GONELOG 118
// ENM_FLUXSHOT (119), reliable: a Flux Construct's block shot its owner's AI made, the call and its arguments, for its
// copies to make the same call on their own blocks (coop_enemy_shot.c "A Flux Construct's block shots").
#define ENM_FLUXSHOT 119
// ENM_RAGXL (120), reliable: a change of an enemy's XLink RagdollReaction slot (a reaction's start by its name, or its
// end), from its owner to the copies' games, which name their copy's slot so its triggers fire (coop_enemy_fx.c "A
// copy's RagdollReaction slot").
#define ENM_RAGXL 120
// ENM_DYNBODY (121), reliable: the entries an enemy's AI put on its ragdoll component's dynamic-body list (a Construct's
// death pieces: an entity number and a vector), from its owner to the copies' games, which put the same on their copy's
// list before its model phase drains it (coop_enemy_pose.c "A death's pieces made dynamic").
#define ENM_DYNBODY 121
// ENM_ASBACK (122), reliable: an owner's AS[k] XLink record whose frame stepped back under the same name (its users'
// one-shots fire again), for the copies' games to let their copy's own step back on that slot through
// (coop_enemy_fx.c "An owner's AS slot frame stepping back").
#define ENM_ASBACK 122
// ENM_HOLDKID (123), reliable: a child an owner's graph made in its ActorHolder (an item: a camp member's meal meat),
// live or gone, for the copies' games to make or delete their copy's own under that key (coop_enemy_rel.c "A holder
// child its owner's graph makes, carried").
#define ENM_HOLDKID 123
// ENM_XLREQ (124), latest-only, one key per slot: the action an enemy's owner asked of a request slot of its XLink
// component (an AI's setter, main+0x1b95a58), for the copies' games to ask the same of their copy's component
// (coop_enemy_fx.c "A copy's request slots").
#define ENM_XLREQ 124
// ENM_TESTSHOT (125), reliable, test only (TOTK_COOP_TEST_STEP_SHOTS, never sent in play): a behaviour tour's attack
// step started in its owner's game (its number there, that game's player id, the start on the PC clock), for the other
// game to take its pictures of it at the same PC times (coop_enemy_act.c "A tour step's pictures in both games").
#define ENM_TESTSHOT 125
// ENM_MATPH (126), latest-only: an enemy's material animations' ids and frames (the XLink users' Mat slots), from its
// owner to the copies' games, which move their copy's to its phase (coop_enemy_fx.c "A copy's material animations").
#define ENM_MATPH 126
// ENM_ZSTUCK (127, the lead's number), reliable: a Gibdo's stuck item per slot (its name, record, bone, local matrix
// and scale; held, let go of or gone), from its owner to the copies' games, which make, attach, let go of or delete
// their copy's own, and at a take-over move it into the new owner's node (coop_enemy_zstuck.c).
#define ENM_ZSTUCK 127
// ENM_STARFRAG (128, the lead's number), reliable: a landed shooting star or its Star Fragment, where it is and which
// game holds it, to every game and again in the burst (coop_star.c).
#define ENM_STARFRAG 128
#define RECALL_KEY 0x5245434c00000000ull
typedef struct { uint64_t key; Enid id; uint32_t skey; int32_t idx; float pos[3], rot[9]; uint8_t phase, pad[3]; uint32_t seq; } MRecall;   // phase 1 rewinding, 2 flying after, 3 ended
// ENM_AN_LEFT (104), reliable: a horse or an animal its owner's own AI deleted, gone in every game with no death
// (coop_animal.c).
#define ENM_AN_LEFT 104
// ENM_AN_CATCH (114), reliable (105 is left unused: older builds may still give it an old meaning; the lead, 2026-11-25): a bird or fish copy this game's Link caught, to the game that runs it, which ends its own
// as ENM_AN_LEFT does (coop_animal.c "A catch on a copy").
#define ENM_AN_CATCH 114
// Every enemy-reader message number, once. coop_msg.c reader_of routes these to the enemy reader and coop_enemy.c
// enm_numbers_once refuses a number taken twice (a duplicate case is a compile error), both from this one list: a new
// ENM_* is added here and nowhere else. (ENM_KOROK, 113, was added to enm_numbers_once and not to reader_of's own list
// of numbers, so it went to the entity reader and no game heard a find: the lead's review of f019f0d2a.)
#define ENM_ALL(X) \
    X(ENM_STATE) X(ENM_ARM) X(ENM_DECL) X(ENM_PLAY) X(ENM_SHS) X(ENM_HIT) X(ENM_ACT) X(ENM_OUTCOME) X(ENM_DEATH) \
    X(ENM_DEATH_END) X(ENM_MOUNT) X(ENM_TOMBS) X(ENM_CLAIM) X(ENM_LIFT) X(ENM_REST) X(ENM_OFFER) X(ENM_GONE) X(ENM_NEED) \
    X(ENM_INDEX) X(ENM_SYNC_END) X(ENM_PROJ) X(ENM_BLOW) X(ENM_EQUIP) X(ENM_MOON) X(ENM_UNSYNCED) X(ENM_SWEEP) X(ENM_POSE) \
    X(ENM_ATTN) X(ENM_FX) X(ENM_PICK) X(ENM_SWARM) X(ENM_ARMS) X(ENM_ACTL) X(ENM_KACK) X(ENM_HOLD) X(ENM_SEQS) X(ENM_FLOCK) \
    X(ENM_CARRY) X(ENM_MODE) X(ENM_AN_LEFT) X(ENM_HITFX) X(ENM_SEEN) X(ENM_AIM) X(ENM_DRAGON) X(ENM_LINKFX) X(ENM_PHYSFX) \
    X(ENM_ACTXL) X(ENM_KOROK) X(ENM_AN_CATCH) X(ENM_SAGE) X(ENM_SLOW) X(ENM_RECALL) X(ENM_GONELOG) X(ENM_FLUXSHOT) X(ENM_RAGXL) X(ENM_DYNBODY) X(ENM_ASBACK) X(ENM_HOLDKID) X(ENM_XLREQ) \
    X(ENM_TESTSHOT) X(ENM_MATPH) X(ENM_ZSTUCK) X(ENM_STARFRAG)
// ENM_DRAGON (109), latest-only: a sky dragon's rail state and each game's Link's distance to it (coop_dragon.c).
#define ENM_DRAGON 109
// The kinds coop_mount.c gives horses and land animals (coop_mount_kind), above every enemy kind of kind_of
#define KIND_HORSE 200
#define KIND_ANIMAL 201
// Birds and fish: an animal of the sync with no MOUNT, gait or herd of a land animal's
#define KIND_SMALL 202
static inline int en_kind_animal(int k) { return k == KIND_HORSE || k == KIND_ANIMAL || k == KIND_SMALL; }
// ENM_ARMS (96) and ENM_ACTL (97), outside the enemy range as ENM_SWARM is, both latest-only: an owner's node-armed
// attacks with their runs' stamps (coop_enemy_arm.c, "The node arms streamed"), and a repeat of its Main action request
// (coop_enemy_act.c, "Main's repeats streamed").
#define ENM_ARMS 96
#define ENM_ACTL 97
// ENM_MODE (103, outside the enemy range as ENM_SWARM is), reliable: an owner's mode, the actor-blackboard keys its
// brain and its scheduler's conditions decide on (coop_enemy_mode.c, "A take-over carries the owner's mode"), sent when
// they change, every 10 s and before each offer; a take-over writes them into the new owner's actor.
#define ENM_MODE 103
typedef struct { const char *name; int type; } CoopModeKey;   // (coop_mode_keys.c, per install) type 1 a bool, 2 an int
extern const CoopModeKey coop_mode_keys[];
extern const int coop_mode_keys_n;
int en_mode_on(void);
void en_mode_phase0(void);                                         // (the owner) its enemies' modes stated
void en_mode_offer(const En *e);                                   // (the owner) before an offer of e: its mode now
void en_mode_take(const En *e, const void *d, int len);            // ENM_MODE from e's owner
void en_mode_write(uint64_t actor, int ei, const char *why);       // (a take-over) the mode last stated for en_tab[ei]
uint32_t en_bb_hash(const char *name);                             // coop_enemy_copy.c: a blackboard key's hash
int en_bb_idx(uint64_t bb, uint32_t sec, uint32_t hash);           // coop_enemy_copy.c: its index in a section, or -1
uint64_t en_bb_of(uint64_t actor);                                 // coop_enemy_copy.c: the actor's blackboard
// ENM_FLOCK (101), latest-only, outside the enemy range as ENM_ARMS is (95 to 100 are taken): an owner's swarm members
// (coop_enemy_flock.c), every other frame.
#define ENM_FLOCK 101
// ENM_CARRY (102), latest-only, as ENM_FLOCK: the parts an enemy drives, in its frame (coop_enemy_carry.c).
#define ENM_CARRY 102
// ENM_HITFX (106), reliable, routed to the enemy reader: a blow's "Hit" reaction request, for the other game to post
// (coop_enemy_hitfx.c).
#define ENM_HITFX 106
// ENM_LINKFX (110), reliable: an effect or sound made on the sender's Link, by key, or its end (coop_players.c, "A Link's
// effects and sounds, carried to its stand-in"), made on its stand-in here.
#define ENM_LINKFX 110
// ENM_PHYSFX (111), reliable: an effect or sound an owned enemy's physics or contact path made on it, by key, or its
// end (coop_enemy_physfx.c), made on its copy here.
#define ENM_PHYSFX 111
