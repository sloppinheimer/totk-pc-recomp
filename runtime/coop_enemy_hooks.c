// Co-op: the enemy sync's entry hooks. coop_hooks.h COOP_HOOKED_EN registers the game functions the enemy sync uses,
// and coop_spawn.c coop_hook sends each call to coop_enemy_hook; the actor's calc (main+0x41bb20) and the action
// request (main+0x50ad74), which other co-op code hooks too, come through coop_enemy_shared first.
#include <stdint.h>

#include "coop_enemy.h"
#include "coop_animal.h"
#include "coop_check.h"
#include "coop_dragon.h"
#include "coop_enemy_act.h"
#include "coop_enemy_act_test.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_view.h"
#include "coop_roll.h"
#include "coop_enemy_hitfx.h"
#include "coop_enemy_hooks.h"
#include "coop_enemy_placed.h"
#include "coop_enemy_pose.h"
#include "coop_enemy_seq.h"
#include "coop_enemy_swarm.h"
#include "coop_ent_fuse.h"
#include "coop_standin_fx.h"
#include "coop_sage.h"
#include "coop_switch.h"


// The actor's calc and the action request. Nonzero: the function is not run.
int coop_enemy_shared(Cpu *c, uint64_t off) {
    if (off == COOP_ACTOR_CALC) {
        coop_enemy_calc(c);
        return 0;
    }
    return en_copy_hook(c, off);
}

// Every other hook of COOP_HOOKED_EN. Nonzero: the function is not run.
int coop_enemy_hook(Cpu *c, uint64_t off) {
    // (a shrine's hit switch: its root blackboard noted from its nodes' ticks, its own write of "Active" sent: coop_switch.c)
    if (off == 0x1920) { coop_switch_node(c->x[0]); }
    if (off == 0x1920) { if (coop_fuse_node_hook(c)) return 1; }   // (a node of a device fused to what a stand-in holds, run so that it acts on nothing here: coop_ent_fuse.c)
    if (off == 0x625fc8) { return coop_switch_set_hook(c); }
    // (the model's push: a streamed copy's pose goes into its records before its model phase's own push; hot, it lets the
    // function run. coop_enemy_pose.c en_pose_push, R69)
    if (off == 0x24cc30) { return en_pose_push(c); }
    if (off == 0x2661614) { return en_two_ppos_hook(c); }
    if (off == 0x2603630) { return en_two_campos_hook(c); }   // (QueryCameraGetGameCameraWorldPosition: an enemy fighting the other player gets that player's camera, coop_enemy_copy.c)
    if (off == 0x260327c) { return en_two_camdir_hook(c); }   // (QueryCameraGetCameraWorldDirectionVector: the same)
    if (off == 0x1866bf4) { return en_two_adopt_hook(c); }   // (the battle switch's adopter: a player not the owner's choice refused, coop_enemy_copy.c "One owner, two targets")
    if (off == 0xd3438c) { return coop_sage_follow_hook(c); }   // (OneShotAddFollowPlayer's calc: a Sage copy not registered, coop_sage.c)
    if (off == 0x62a574) { return coop_star_roll_hook(c); }   // (the world star object's roll: the test hook's star only, coop_roll.c "The shooting stars")
    if (off == 0x21c29c8) { return coop_star_choose_hook(c); }   // (the star's place chooser: held while a lower-id game drops stars for both)
    if (off == 0xd58560) { return coop_sky_mgr_hook(c); }   // (JunkBoxMgr's update: its sky drop held while a lower-id game drops for both, coop_roll.c "The sky drops")
    if (off == 0x2a1ba4) { return en_horse_model_hook(c); }   // (a horse copy's slope fit in its model phase, run with its slot-0 stop refused: coop_enemy_copy.c)
    if (off == 0xb008e8) { return en_horse_stop_hook(c); }   // (a slot's clip ended: refused only for that stop inside a horse copy's fit, coop_enemy_copy.c; every other call runs)
    if (off == 0x4be790) { return coop_an_driver_hook(c); }   // (the Quadruped component's own command driver, not run on a quadruped's copy where its name is not its owner's command: coop_animal.c)
    if (off == 0x4ed370) { coop_dragon_precalc(c); return 0; }   // (a sky dragon's component update: its owner's shots first, coop_dragon.c)
    if (off == 0x29ac838 || off == 0x29ad5a4) { return en_track_hook(c, off); }   // (a shown copy's bodies tracked whether touched or not, coop_enemy_pose.c)
    if (off == 0x46f770) { return en_take_resume_hook(c); }   // (the action-sequence picker: a take-over resumes its owner's step, coop_enemy_copy.c)
    if (off == 0x2afa920) { return en_pose_phys_hook(c); }   // (test: the physics-to-actor method's pose rebuild on a streamed copy, coop_enemy_pose.c)
    if (off == 0x24fee0) { return en_pose_target(c); }   // (a sensor aimed at its bone in the model phase: measured on a streamed copy, R70)
    if (off == 0x66aa70) { return en_placed_ask_hook(c); }   // (the map-unit service's "make this placement?": coop_enemy_placed.c)
    if (off == 0x639f90) { return en_placed_rejudge_hook(c); }   // (an actor's placement's Presence judged again by its delete check: coop_enemy_placed.c)
    if (off == 0xa82ffc) { return en_seq_hook(c); }   // (an Element_Sequential's update: its step stated by its owner, resumed at a take-over, coop_enemy_seq.c; hot)
    if (off == 0xc448c8 || off == 0xc44508 || off == 0xe2f758) { en_swarm_getoff_seen(c, off); }   // (test: what takes a held stand-in off its hand, coop_enemy_swarm.c; the call runs)
    if (off == 0x2b6bb6c) { return en_swarm_rumble_hook(c); }   // (a stand-in's hold's GrabEnd rumble, not played in the hand's owner's game: coop_enemy_swarm.c)
    if (off == 0x237326c) { return en_swarm_hold_hook(c, off); }   // (a Gloom hand's hold: its stand-in seated and typed, coop_enemy_swarm.c)
    if (off == 0x883c3c) { if (en_swarm_react_hook(c)) return 1; }   // (the Player's reaction selector: this Link put in its eaten reaction by a hand's owner's word, gate D, coop_enemy_swarm.c)
    if (off == 0x2785b7c) { if (en_swarm_eaten_hook(c)) return 1; }   // (its Eaten decision: a copy hand's own catch refused, gate D)
    if (off == 0xd3c800) { en_swarm_pick_seen(c); }   // (test: its picks while this Link is held, gate D's log; the pick runs)
    if (off == 0xabf024) { if (en_view_calc(c)) return 1; }   // (QueryUserPerceptionIsInsideSphere's calc: any player's camera, coop_enemy_view.c)
    if (off == 0xf58014 || off == 0xf6f240) { en_nohit_calc(c->x[0], off == 0xf6f240); }   // (ForceNoHit's and perception's node calcs: stated to copies, coop_enemy_copy.c; the calc runs)
    if (off == 0x1920) { en_pa_tick(c->x[0]); }   // (a prepare-appearance node ticked: noted for its enemy, coop_enemy_copy.c "A vanish left entered"; the tick runs)
    if (off == 0x2545e18) { en_ai_hide_calc(c->x[0]); }   // (OneShotModelSetVisible's calc: an ActionSeq's too, coop_enemy_copy.c "The AI's hide"; the calc runs)
    if (off == 0x2b4f008) { return en_hitfx_hook(c); }   // (a reaction request: a blow's spark and sound, coop_enemy_hitfx.c)
    if (off == 0x25f0c1c) { return en_appear_hook(c); }   // (an ambush's appear place: never on another player's stand-in, coop_enemy_act.c)
    if (off == 0x243e81c || off == 0x243eb0c) { return en_test_eat_hook(c, off); }   // (test: the Molduga's eat node, coop_enemy_act_test.c)
    // (a Shooter's shoot request: this Link's PlayerShockWave is noted for its stand-in elsewhere, whether or not the
    // enemy sync is on; coop_standin_fx.c, "The shockwave")
    if (off == 0x1bfbaa4) { coop_players_shot_seen(c); }
    if (off == 0x1bf20cc) { if (coop_fuse_arm_hook(c)) return 1; }   // (what a device fused to a stand-in's item shot is not armed here: coop_ent_fuse.c)
    int r = en_copy_hook(c, off) != 0;
    if (off == 0x1bf20cc && !r) coop_check_arm(c);   // an attack armed, and the arm call runs: the mismatch checker's record (coop_check.c)
    if (off == 0x4f59ec && !r) { coop_check_equip(c); }   // a draw or put-away that runs (coop_check.c)
    if (off == 0x4f59ec && !r) { en_dp_owner(c); }   // the AI's own of an enemy run here, stated to its copies (coop_enemy_copy.c)
    return r;
}
