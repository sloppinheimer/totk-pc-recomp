// Co-op players: up to COOP_MAX_PLAYERS - 1 other players' Links in this PC's world, each shown by a stand-in, a
// PlayerPuppet actor (docs/coop/facts/player.md). A slot is a remote player over the relay (coop_net.c): its stand-in
// appears when the player's first state arrives and is let go when they leave. It plays its owner's animation and
// pose, is put where its owner is (owner_smoothed) and holds its owner's gear. While its update runs (actor calc,
// wrapped through the entry hook), the controller manager hands out an empty controller as controller 0, so nothing
// in it reads this PC's pad.

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"
#include "coop_sess.h"
#include "coop_chars.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_far.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_notices.h"
#include "host.h"
#include "input.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_check.h"
#include "coop_chest.h"
#include "coop_disguise.h"
#include "coop_dragon.h"
#include "coop_elem.h"
#include "coop_enemy_carry.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_fx.h"
#include "coop_enemy_loot.h"
#include "coop_enemy_rel.h"
#include "coop_enemy_shot.h"
#include "coop_enemy_swarm.h"
#include "coop_enemy_zstuck.h"
#include "coop_ent.h"
#include "coop_ent_bench.h"
#include "coop_ent_fuse.h"
#include "coop_ent_id.h"
#include "coop_ent_log.h"
#include "coop_follow.h"
#include "coop_korok.h"
#include "coop_markers.h"
#include "coop_mount.h"
#include "coop_plates.h"
#include "coop_players.h"
#include "coop_standin_fx.h"
#include "coop_blast.h"
#include "coop_hostworld.h"
#include "coop_relay.h"
#include "coop_sage.h"
#include "coop_spawn.h"
#include "coop_standin_anim.h"
#include "coop_standin_pose.h"
#include "coop_star.h"
#include "coop_story.h"
#include "coop_watch_win.h"
#include "coop_world.h"
#include "coop_players_int.h"


struct Slot {
    int state, source, net_id;
    int leaving;                       // its player left while its Player was being made: deleted once it is there
    _Alignas(16) uint8_t handle[0x40], link[0x40];
    uint64_t actor, ref;
    _Alignas(16) uint8_t ctl[0x400];   // the slot's controller (a copy of controller 0 each frame, then its input)
    uint32_t prev;
    float held[32];
    float want_pos[3], want_rot[9];    // net: the owner's reported transform
    float vel[3];                      // the owner's velocity from the last two reports (puppet mode's prediction)
    uint32_t last_seq;
    uint64_t last_ns;                  // when that report was sent, as plat_now_ns
    struct { uint64_t ns; float pos[3]; } seen[32];   // puppet mode: where the puppet was, for the error log
    struct { uint64_t ns; int64_t w_us; uint64_t f_ns; float pos[3], q[4]; } hist[16];   // puppet mode: the owner's last
                                       // reports (arrival time, the owner's world clock then, -1 none, and its frame stamp,
                                       // NetState.frame_ns, 0 none)
    unsigned nhist;                    // under lock
    float placed_pos[3];               // where the stand-in was last placed (the physics' own move is measured from it)
    int have_placed;
    int64_t woff_us;                   // this game's world clock less the owner's, the least delayed estimate
    int have_woff;
    int64_t woff_b[2], woff_b_at;      // ... the smallest sample of this second and the one before, and this second
    uint64_t f_last_ns;                // the frame stamp of the owner's last report (its velocity's time)
    _Atomic uint64_t f_newest;         // ... the newest taken, for phase 0's clock sample (coop_players_phase0)
    uint64_t f_sampled;                // (phase 0 only) the last one sampled
    _Atomic int64_t t_ns;              // its owner's T of this frame on those stamps (phase 0; 0 none: the world clock)
    unsigned br[4];                    // owner_smoothed's ways, for the jerk line: at T between two reports, past the
                                       // newest, before the oldest, and on the world clock
    float jit_prev[2][3], jit_sum, jit_max;   // puppet mode: frame-to-frame jerk of the placed position (log)
    int jit_n, jit_have;
    int nseen;
    float err_max, err_sum;
    int err_n;
    int have_want;
    char gear_want[COOP_GEAR_SLOTS][32], gear_have[COOP_GEAR_SLOTS][32];   // the owner's gear; what this Link was given
    char character[COOP_CHAR_KEY];     // the owner's character (NetState.character; "" Link) and the stand-in actor
    char standin[48];                  // spawned for it (coop_chars.c: that character's set, else PlayerPuppet)
    int recharacter;                   // its stand-in is being deleted to be made again as another actor
    int ride_owner;                    // the owner's Link rides that player's object ride_id at ride_off
    uint64_t ride_actor;               // ... this game's actor of it (ride_resolve, on the tick; 0 none)
    uint32_t ride_gen;                 // ... and its id (actor +0x10) when found
    int ride_res_owner, ride_res_tick; // ... for which (owner, id) it was found, and when
    uint32_t ride_res_id;
    uint32_t ride_id;
    float ride_off[3];
    char fuse_want[3][COOP_FUSE_NAME], fuse_have[3][COOP_FUSE_NAME];   // weapon, bow, shield: the owner's fused material; as last made here
    _Alignas(16) uint8_t att_str[3][0x60];     // the material names handed to the weapon creates
    int shield_placed;                 // the owner's shield is off its back and out of hand (a shield surf):
    uint64_t shield_actor;             // the proxy's shield while shield_place puts it there (its own update skipped)
    float shield_local[3], shield_rot[9];   // where, in the owner's frame (NetState flags bit 11)
    int dev_on_want;                  // the owner's fused devices that are on: bit 0 the weapon's, bit 1 the shield's
    struct { uint64_t d; uint32_t gen; int want, tries, at; } dev[2];   // (fuse_dev_show: the stand-in's own, the last asked)
    int8_t dye_want[COOP_GEAR_SLOTS], dye_have[COOP_GEAR_SLOTS];   // the armor's dye colour, the same way (-1 none)
    // What the game's create was last given for the stand-in's item (coop_players_gear, read from the call's own
    // arguments): what the audit compares with the owner's, not what this code meant to ask (fuse_have, dye_have)
    char fuse_made[3][COOP_FUSE_NAME];
    int8_t dye_made[COOP_GEAR_SLOTS];
    int out_want, out_have;            // puppet mode: bits 0..2 weapon, bow, shield in the owner's hands; as last made
    int eaten_hide;                    // its owner's Link hidden by its eaten reaction (NetState flags bit 14; standin_eaten_hide)
    int ev_kind;                       // its owner's event: 0 none, 1 a talk, 2 a cutscene (hidden), 3 another (NetState flags bits 17..18; coop_story.c)
    int attack_want;                   // the owner's weapon attack is on (NetState flags bit 13; the stand-in's)
    int layer;                         // its owner's map layer, NetState flags bits 15..16 (coop_player_layer)
    uint16_t map;                      // the map its owner's Link is in (NetState.map, coop_notices.c coop_map_here)
    int away;                          // 1 while that is another map than this game's: not placed, hidden, left out of
                                       // every place rule (players_publish, coop_player_actors): "Another map"
    float phys_pos[3];                 // puppet mode: where its physics step put it (before placement), for snap
    int since_snap;                    // ticks since its body was last teleported
    float body_pos[3], body_rot[9];    // its physics body's position and rotation (mLastTransform)
    int have_body;
    float top_last;                    // its highest body bone last frame (jitter watch)
    int have_phys;
    int live_ticks;                    // ticks since it went LIVE
    _Atomic uint64_t placed_ns;        // when coop_puppet_place last placed it (plat_now_ns; 0 never): place_watch
    int place_held;                    // ... the hold place_watch has said (1 said, 0 none)
    // When its owner was last in a load by its heartbeat (plat_now_ns; 0 never): its gear is made again after one. An
    // old item it held is kept up to a second only in the 10 s after that (old_items_tick); else it goes at once. (Until
    // 2026-11-30 told by its world clock going back, which it never does: frame_rate.c.)
    _Atomic uint64_t owner_reload_ns;
    _Alignas(16) uint8_t gear_str[COOP_GEAR_SLOTS][0x60];   // the names handed to the creates, kept while they run
    int give_tick[3];                  // (a stand-in) live_ticks when its weapon, bow or shield was last given (item_kept)
};
static Slot slots[COOP_MAX_PLAYERS];
int slot_net_id(const Slot *s) { return s->net_id; }
uint64_t slot_actor(const Slot *s) { return s->actor; }
int slot_state(const Slot *s) { return s->state; }
int slot_source(const Slot *s) { return s->source; }
int slot_live_ticks(const Slot *s) { return s->live_ticks; }
Slot *slot_at(int i) { return &slots[i]; }
int slot_index(const Slot *s) { return (int)(s - slots); }
static int ride_owner_now;      // what this Link rides, for the state out (0 none; ride_carry)
static uint32_t ride_id_now;
static float ride_off_now[3];
static PlatMutex lock = PLAT_MUTEX_INIT;   // input fields, read by the calc wrapper on worker threads

// This PC's input as the game read it this poll (ov_input.c npad_states), for the relay.
static uint64_t local_buttons;
uint64_t players_buttons(void) { return local_buttons; }
void coop_local_input(uint64_t buttons, int32_t lx, int32_t ly, int32_t rx, int32_t ry) {
    (void)lx, (void)ly, (void)rx, (void)ry;   // (the sticks were sent and read by nobody: dropped with packet version 32)
    local_buttons = buttons;
}



// What other threads read of the remote players (the overlay's name tags and map markers, the tests' places): a copy
// made under a lock at the end of each tick, instead of the live slots the tick rewrites (PLAN.md step 0: two threads
// read the slots without a lock).
static PlatMutex pub_lock = PLAT_MUTEX_INIT;
static struct { int n, ids[COOP_MAX_PLAYERS]; uint8_t no_tag[COOP_MAX_PLAYERS]; uint64_t actor[COOP_MAX_PLAYERS]; float pos[COOP_MAX_PLAYERS][3], rot[COOP_MAX_PLAYERS][9]; } pub;
// ("Another map") counts: changes of a player between this game's map and another, its reports while in another, and
// the ticks it was left out of the published places (every rule that measures a player's distance reads those)
static _Atomic uint32_t n_warps;   // stand-in reports taken as a warp (shown there at once, not blended to)
static _Atomic uint32_t n_away_changes, n_away_reports, n_away_left_out, n_map_both_unknown;   // (both_unknown: reports of a player in a shrine not known while this game's is not known either, taken as one map)
static void players_publish(void) {
    int n = 0;
    plat_mutex_lock(&pub_lock);
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        if (slots[i].state == LIVE && slots[i].source == SRC_NET && slots[i].have_want && slots[i].away) atomic_fetch_add(&n_away_left_out, 1);
        else if (slots[i].state == LIVE && slots[i].source == SRC_NET && slots[i].have_want) {
            pub.ids[n] = slots[i].net_id, pub.actor[n] = slots[i].actor, pub.no_tag[n] = (uint8_t)coop_follow_hides(slots[i].net_id, slots[i].actor);
            static uint32_t n_no_tag;
            if (pub.no_tag[n] && !(n_no_tag++ % 36000)) rt_log("coop: follow: no name drawn over the hidden stand-in (%u ticks so far)", n_no_tag);
            memcpy(pub.pos[n], slots[i].want_pos, 12), memcpy(pub.rot[n], slots[i].want_rot, 36), n++;
        }
    pub.n = n;
    plat_mutex_unlock(&pub_lock);
}
int coop_name_tags(CoopTag *out, int max, float aspect) {
    uint64_t cam = coop_resident_named("PlayerCamera", NULL);
    float cp[3], r[9];
    if (!cam || !coop_rd(cam + COOP_ACTOR_POS, cp, 12) || !coop_rd(cam + COOP_ACTOR_ROT, r, 36)) return 0;
    const char *fv = cfg_get("TOTK_COOP_TAG_FOV");
    float fovy = (fv && *fv ? (float)atof(fv) : 50.0f) * 3.14159265f / 180.0f, ty = tanf(fovy / 2), tx = ty * aspect;
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][COOP_NAME_SIZE];
    int nn = coop_net_players(ids, names, COOP_MAX_PLAYERS), n = 0;
    int pn = 0, pid[COOP_MAX_PLAYERS];
    uint64_t pa[COOP_MAX_PLAYERS];
    plat_mutex_lock(&pub_lock);   // (the tick's copy: this runs on the overlay thread)
    for (int i = 0; i < pub.n; i++) if (!pub.no_tag[i]) pid[pn] = pub.ids[i], pa[pn++] = pub.actor[i];
    plat_mutex_unlock(&pub_lock);
    for (int i = 0; i < pn && n < max; i++) {
        const char *nm = "";
        uint64_t a = pa[i];
        int id = pid[i];
        if (!a) continue;
        for (int k = 0; k < nn; k++) if (ids[k] == id) nm = names[k];
        float p[3];
        if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) continue;
        p[1] += 2.0f;   // above the head
        float d[3] = {p[0] - cp[0], p[1] - cp[1], p[2] - cp[2]};
        float x = d[0] * r[0] + d[1] * r[3] + d[2] * r[6], y = d[0] * r[1] + d[1] * r[4] + d[2] * r[7];
        float z = -(d[0] * r[2] + d[1] * r[5] + d[2] * r[8]);
        float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (z < 0.3f || dist > 150.0f) continue;
        CoopTag *t = &out[n++];
        t->x = 0.5f + 0.5f * x / (z * tx), t->y = 0.5f - 0.5f * y / (z * ty), t->dist = dist, t->id = id;
        t->world[0] = p[0], t->world[1] = p[1], t->world[2] = p[2];
        snprintf(t->name, sizeof t->name, "%s", nm[0] ? nm : "Player");
    }
    return n;
}

// ---- gear. A Player's EquipmentUser builds each slot through main+0xc4a5f4 (eq, slot), which reads the item from the
// save's inventory and creates it by name: weapons through main+0xaf100c (eq, slot, &name, ... 14 arguments), armor
// through main+0xc48ac0 (eq, slot, &name, dye, 0, 1) and on to main+0xc4961c; &name points at a string whose first
// word is the name (2026-11-04). It keeps what it made in a table at +0x28 (0x18 a row, the row's first word a
// reference whose +0x40 is the item actor), cleared when an item is put away. This PC's Link's table is read every
// frame and sorted by item name (menu equips, unequips and broken weapons all show there); a remote Link's slot is
// made with its owner's item by calling the create itself, as the save may have nothing for that slot.
static const int coop_gear_slot[COOP_GEAR_SLOTS] = {0, 7, 8, 9, 10, 11};   // weapon, bow, shield, head, body, legs
#define GEAR_WEAPON_CREATE 0xaf100c
#define EQ_ATTACKING 0x660       // EquipmentUser byte: 1 while the weapon's attack is on (a swing; TOTK_COOP_TEST_EQDIFF)
static char my_gear[COOP_GEAR_SLOTS][32];
// This PC's armor dye colours, from its own armor creates (main+0xc4961c's 4th argument; the slot build main+0xc4a5f4
// reads it from the save: -1 undyed, else a colour index 0..14).
static int8_t my_dye[COOP_GEAR_SLOTS] = {-1, -1, -1, -1, -1, -1};
// This PC's weapon, bow and shield's fused materials, from its own weapon creates (main+0xaf100c's 7th argument, a
// string object: AsbObj_RockParts_C_S_01 for a rock-fused stick; "" none). The proxy's copy was made with "" and
// showed no material.
// The create alone is not enough: a Fuse makes no weapon again, a weapon picked up from the ground with the hand empty is
// not made either, and a fusion can break. In the play of 2026-11-29 the create's name stayed on the next weapon picked up,
// and the other game drew a rock on it. So fuse_names reads the item's own link each tick.
static char my_fuse[3][COOP_FUSE_NAME];
static _Atomic uint32_t my_fuse_seq[3];   // weapon creates of this Link's, by slot

static void read_my_gear(uint64_t eq) {
    char now[COOP_GEAR_SLOTS][32];
    coop_eq_gear(eq, now);
    for (int k = 0; k < COOP_GEAR_SLOTS; k++)
        if (strcmp(now[k], my_gear[k])) {
            rt_log("coop: my gear slot %d is now %s", coop_gear_slot[k], now[k]);
            memcpy(my_gear[k], now[k], 32);
        }
}

// Makes slot k of a remote Link's EquipmentUser the item name ("" empties a weapon slot), as c4a5f4 would from a save.
// out (weapons): 1 in hand, 0 put away, -1 as this Link has it now.
static void give_gear(Cpu *c, uint64_t eq, int k, const char *name, int dye, int out_want, uint8_t st[0x60], const char *fuse,
                      uint8_t att_st[0x60]) {
    uint64_t slot = (uint64_t)coop_gear_slot[k], np = coop_gear_string(st, name);
    uint64_t saved_x[31], sp0 = c->sp;
    memcpy(saved_x, c->x, sizeof saved_x);
    if (k <= 2) {
        static const uint64_t hand_of[3] = {0, 3, 4};
        int out = out_want >= 0 ? out_want : (coop_gear_in_hand(c, eq, hand_of[k]) > 0);
        uint64_t att = coop_gear_string(att_st, fuse ? fuse : "");
        uint64_t sp = (sp0 - 0x100) & ~0xfull;
        uint64_t stack[6] = {0, 0, 0, (uint64_t)(uint32_t)-1, 0, (uint64_t)(uint32_t)-1};   // arguments 9..14
        memcpy((void *)(uintptr_t)sp, stack, sizeof stack);
        c->sp = sp;
        rt_call(c, MOD_MAIN_BASE + GEAR_WEAPON_CREATE, 8, eq, slot, np, (uint64_t)(out ? 1 : 2), (uint64_t)(uint32_t)-1,
                (uint64_t)(uint32_t)-1, att, (uint64_t)1);
    } else {
        c->sp = (sp0 - 0x100) & ~0xfull;
        rt_call(c, MOD_MAIN_BASE + COOP_EQUIP_CREATE, 6, eq, slot, np, (uint64_t)(uint32_t)dye, (uint64_t)0, (uint64_t)1);
    }
    c->sp = sp0;
    memcpy(c->x, saved_x, sizeof saved_x);
}
static uint64_t unplaced_eq[16];   // EquipmentUsers whose Player was not known when their gear was made
static int8_t unplaced_dye[16][COOP_GEAR_SLOTS];   // their armor creates' dyes, kept until they are matched
static uint8_t unplaced_dye_set[16];               // which of those were seen (bit per gear slot)

static int gear_index(int slot) {
    for (int k = 0; k < COOP_GEAR_SLOTS; k++) if (coop_gear_slot[k] == slot) return k;
    return -1;
}
// The Player that owns an EquipmentUser: this PC's Link or a slot's actor whose field (eq_field) holds it.
static uint64_t gear_owner(uint64_t eq, uint64_t me);
static Slot *slot_of_actor(uint64_t actor);
// This PC's Link's EquipmentUser when the game built its gear before it was known (a save loading): matched now,
// and the dyes its armor creates had become this PC's.
static void match_my_eq(uint64_t me) {
    if (!me) return;
    for (int u = 0; u < 16; u++) {
        if (!unplaced_eq[u] || gear_owner(unplaced_eq[u], me) != me) continue;
        for (int k = 0; k < COOP_GEAR_SLOTS; k++)
            if (unplaced_dye_set[u] >> k & 1) {
                my_dye[k] = unplaced_dye[u][k];
                rt_log("coop: my gear slot %d has dye %d (made before this Link was known)", coop_gear_slot[k], my_dye[k]);
            }
        unplaced_eq[u] = 0, unplaced_dye_set[u] = 0;
        return;
    }
}

static void keep_player_eq(uint64_t me, uint64_t my_eq);
int coop_players_gear(Cpu *c, uint64_t addr) {
    uint64_t eq = c->x[0], me = coop_player_actor();
    if (me) keep_player_eq(me, coop_eq_of_actor(me));   // a new Player's gear is being built: the field may just have moved
    int k = gear_index((int)(uint32_t)c->x[1]);
    if (k < 0) return 0;
    uint64_t owner = me ? gear_owner(eq, me) : 0;
    if (!owner) {   // a Player not claimed yet (a new co-op Link builds its gear first, or this PC's Link while a
                    // save loads): matched after its claim or by match_my_eq; its armor dyes are kept for then
        for (int i = 0; i < 16; i++)
            if (unplaced_eq[i] == eq || !unplaced_eq[i]) {
                if (unplaced_eq[i] != eq) unplaced_dye_set[i] = 0;
                unplaced_eq[i] = eq;
                if (k > 2 && addr == MOD_MAIN_BASE + 0xc4961c)
                    unplaced_dye[i][k] = (int8_t)(int32_t)c->x[3], unplaced_dye_set[i] |= (uint8_t)(1 << k);
                break;
            }
        return 0;
    }
    uint64_t np = coop_rd_ptr(c->x[2]);
    char name[32] = "";
    if (np) coop_rd(np, name, sizeof name - 1);
    if (owner == me) {   // this PC's Link: its gear is read from its table, its armor's dye here
        // A dye read here is newer than one kept for this EquipmentUser while its Player was not known: that one is
        // dropped, so match_my_eq does not put it back. (A save's load builds the armor twice on the same
        // EquipmentUser, first undyed, before the player's field points at it: match_my_eq then wrote that -1 over
        // the dye 10 read here, and the other game drew this Link's armor undyed; the play session of 2026-11-20.)
        if (k > 2 && addr == MOD_MAIN_BASE + 0xc4961c)
            for (int i = 0; i < 16; i++) if (unplaced_eq[i] == eq) unplaced_dye_set[i] &= (uint8_t)~(1 << k);
        if (k > 2 && addr == MOD_MAIN_BASE + 0xc4961c && (int8_t)(int32_t)c->x[3] != my_dye[k]) {
            my_dye[k] = (int8_t)(int32_t)c->x[3];
            rt_log("coop: my gear slot %d (%s) has dye %d", coop_gear_slot[k], name, my_dye[k]);
        }
        if (k <= 2 && addr == MOD_MAIN_BASE + GEAR_WEAPON_CREATE) {   // the fused material
            char att[COOP_FUSE_NAME] = "";
            uint64_t ap = coop_rd_ptr(c->x[6]);
            if (ap) coop_rd(ap, att, sizeof att - 1);
            atomic_fetch_add(&my_fuse_seq[k], 1);
            if (strcmp(att, my_fuse[k])) {
                memcpy(my_fuse[k], att, sizeof my_fuse[k]);
                rt_log("coop: my gear slot %d (%s) is fused with %s", coop_gear_slot[k], name, att[0] ? att : "nothing");
            }
        }
        return 0;
    }
    // A remote Link's own build (its first gear, or the game rebuilding a slot): the owner's item in place of the save's.
    Slot *s = slot_of_actor(owner);
    if (!s || !s->gear_want[k][0]) return 0;
    const char *want = strcmp(s->gear_want[k], COOP_GEAR_NONE) ? s->gear_want[k] : "";
    if (k > 2 && addr == MOD_MAIN_BASE + 0xc4961c && want[0]) c->x[3] = (uint64_t)(uint32_t)(int32_t)s->dye_want[k];   // the owner's dye
    if (k <= 2 && addr == MOD_MAIN_BASE + GEAR_WEAPON_CREATE && want[0]) c->x[6] = coop_gear_string(s->att_str[k], s->fuse_want[k]);   // its material
    if (k > 2 && addr == MOD_MAIN_BASE + 0xc4961c) s->dye_made[k] = (int8_t)(int32_t)c->x[3];   // (as the create gets them)
    if (k <= 2 && addr == MOD_MAIN_BASE + GEAR_WEAPON_CREATE) {
        uint64_t ap = coop_rd_ptr(c->x[6]);
        memset(s->fuse_made[k], 0, sizeof s->fuse_made[k]);
        if (ap) coop_rd(ap, s->fuse_made[k], sizeof s->fuse_made[k] - 1);
    }
    if (!strcmp(want, name) || (!want[0] && k > 2)) return 0;   // armor always has a piece: none is the save's default
    c->x[2] = coop_gear_string(s->gear_str[k], want);
    rt_log("coop: slot %d's Link gets %s in gear slot %d (this save has %s)", (int)(s - slots), want[0] ? want : "nothing",
           coop_gear_slot[k], name[0] ? name : "nothing");
    (void)addr;
    return 0;
}

static uint64_t gear_owner(uint64_t eq, uint64_t me) {
    // (A co-op Link's first: its words held a pointer to this PC's Link too, when owners were found by a word.)
    if (!eq) return 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        if (slots[i].actor && eq == coop_eq_field(slots[i].actor)) return slots[i].actor;
    return me && eq == coop_eq_field(me) ? me : 0;
}

static Slot *slot_of_actor(uint64_t actor) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        if ((slots[i].state == LIVE || slots[i].state == LET_GO) && slots[i].actor == actor) return &slots[i];
    return NULL;
}
// The stand-in table, as the files that act on a stand-in read it (coop_standin_fx.c): slot i's actor while it is
// live (0 otherwise), the slot of a live stand-in of player net_id from the network (-1 none), and the slot holding
// actor (live or being let go; -1 none).
uint64_t coop_players_standin_live(int i) { return i >= 0 && i < COOP_MAX_PLAYERS && slots[i].state == LIVE ? slots[i].actor : 0; }
int coop_players_standin_of(int net_id) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        if (slots[i].state == LIVE && slots[i].source == SRC_NET && slots[i].net_id == net_id && slots[i].actor) return i;
    return -1;
}
int coop_players_standin_index(uint64_t actor) {
    Slot *s = slot_of_actor(actor);
    return s ? (int)(s - slots) : -1;
}
Slot *slot_for(int source, int net_id) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        if (slots[i].state != FREE && slots[i].state != LET_GO && slots[i].source == source && slots[i].net_id == net_id)
            return &slots[i];
    return NULL;
}
static Slot *slot_new(int source, int net_id) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        if (slots[i].state == FREE) {
            Slot *s = &slots[i];
            s->source = source, s->net_id = net_id, s->prev = 0, s->have_want = 0;
            memset(s->vel, 0, sizeof s->vel), s->last_seq = 0, s->last_ns = 0, s->nseen = 0, s->err_n = 0;
            s->nhist = 0, s->jit_n = 0, s->jit_have = 0, s->have_woff = 0, s->woff_b_at = INT64_MIN;   // (no second yet)
            s->f_last_ns = 0, atomic_store(&s->f_newest, 0), s->f_sampled = 0, atomic_store(&s->t_ns, 0), memset(s->br, 0, sizeof s->br);
            memset(s->held, 0, sizeof s->held);
            memset(s->gear_want, 0, sizeof s->gear_want), memset(s->gear_have, 0, sizeof s->gear_have);
            memset(s->fuse_want, 0, sizeof s->fuse_want), memset(s->fuse_have, 0, sizeof s->fuse_have);
            copies_slot_new(s);   // (what the slot's player had said of its objects, and their copies: object code)
            memset(s->dye_want, -1, sizeof s->dye_want), memset(s->dye_have, -1, sizeof s->dye_have);
            memset(s->fuse_made, 0, sizeof s->fuse_made), memset(s->dye_made, -1, sizeof s->dye_made);
            s->out_want = 0, s->out_have = -1, s->have_phys = 0, s->top_last = -1e9f, s->have_body = 0, s->shield_actor = 0, s->shield_placed = 0;
            s->live_ticks = 0, s->placed_ns = 0, s->place_held = 0, memset(s->give_tick, 0, sizeof s->give_tick);
            coop_standin_ew_reset((int)(s - slots));
            coop_standin_wave_reset((int)(s - slots));
            atomic_store(&s->owner_reload_ns, 0);   // (another owner's load is not this one's)
            s->character[0] = 0, s->standin[0] = 0;
            s->leaving = 0, s->ride_owner = 0;   // (left from the slot's last player, code review)
            s->map = 0, s->away = 0, s->ev_kind = 0;
            s->state = WANTED;
            rt_log("coop: player slot %d for %s %d", i, source == SRC_NET ? "remote player" : "local pad", net_id);
            return s;
        }
    return NULL;
}

// Called from the actor calc hook: 1 when it ran a slot's Player itself (with the slot's controller handed out).
static int world_role;   // coop_world_role: 0 alone, 1 host (others follow this game), 2 guest
int coop_world_role(void) { return world_role; }
// The remote players' Links' positions (for the host's sync radius).
// The remote players' Links (actor, and their net id), for the enemy sync.
int coop_player_actors(uint64_t *actors, int *net_ids, int max) {
    int n = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS && n < max; i++)
        if (slots[i].state == LIVE && slots[i].source == SRC_NET && slots[i].actor && !slots[i].away)   // (not one in another map)
            actors[n] = slots[i].actor, net_ids[n] = slots[i].net_id, n++;
    return n;
}
// A remote player's map layer as its own minimap last showed it (NetState flags bits 15..16): 0 not known, 1 the surface,
// 2 the Depths, 3 the sky (coop_markers.c)
int coop_player_layer(int net_id) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        if (slots[i].state == LIVE && slots[i].source == SRC_NET && slots[i].net_id == net_id) return slots[i].layer;
    return 0;
}
int coop_player_positions_ids(float (*out)[3], int *ids, int max) {
    plat_mutex_lock(&pub_lock);
    int n = pub.n < max ? pub.n : max;
    for (int i = 0; i < n; i++) {
        if (ids) ids[i] = pub.ids[i];
        memcpy(out[i], pub.pos[i], 12);
    }
    plat_mutex_unlock(&pub_lock);
    return n;
}
// The remote players' places as their owners last reported them (position and rotation), their ids and actors: where
// the player is, for whatever measures how far another player is. A PlayerPuppet stand-in's actor position (+0x2b4) is
// where it is drawn: coop_puppet_place writes it, with its rotation and its model's matrix, after the stand-in's
// physics copy main+0x257310, every frame that step runs, at its owner's place PUPPET_DELAY_MS back. So it
// stays put while the stand-in's own update does not run (this game in a menu or a load; place_watch says when it is
// held), and it trails its owner by the delay and more: build/gate-pick, 2026-11-21, read it within 1.6 m of the
// reported place in most 10 s windows, up to 7 m behind for half a second in a fight, and 2.8 and 4 km for about a
// second after the survey's own travel put, with no held line then [why it lags after a warp: a guess, not read]. The
// stand-in foe test of 2026-11-07 read it 2 km off; why then is not read.
int coop_player_places(float (*pos)[3], float (*rot)[9], int *ids, uint64_t *actors, int max) {
    plat_mutex_lock(&pub_lock);
    int n = pub.n < max ? pub.n : max;
    for (int i = 0; i < n; i++) memcpy(pos[i], pub.pos[i], 12), memcpy(rot[i], pub.rot[i], 36), ids[i] = pub.ids[i], actors[i] = pub.actor[i];
    plat_mutex_unlock(&pub_lock);
    return n;
}
int coop_player_positions(float (*out)[3], int max) { return coop_player_positions_ids(out, NULL, max); }
static __thread int inside;
// ---- TOTK_COOP_TRACE=diff (a test): which qwords of main's writable data (.data to .bss) a co-op Link's calc changes;
// counted over calcs and reported every 600 calcs, the most often changed first.
#define DIFF_LO 0x357dee8
#define DIFF_HI 0x3adefd0
#define DIFF_N ((DIFF_HI - DIFF_LO) / 8)
static uint64_t *diff_snap;
static uint16_t *diff_count;
static int diff_calcs;
static void diff_before(void) {
    if (!diff_snap) diff_snap = malloc(DIFF_N * 8), diff_count = calloc(DIFF_N, 2);
    if (diff_snap) memcpy(diff_snap, (void *)(uintptr_t)(MOD_MAIN_BASE + DIFF_LO), DIFF_N * 8);
}
static void diff_after(void) {
    if (!diff_snap || !diff_count) return;
    const uint64_t *now = (const uint64_t *)(uintptr_t)(MOD_MAIN_BASE + DIFF_LO);
    for (size_t i = 0; i < DIFF_N; i++)
        if (now[i] != diff_snap[i] && diff_count[i] < 65535) diff_count[i]++;
    if (++diff_calcs < 600) return;
    int shown = 0;
    for (int want = 600; want > 0 && shown < 60; want = want > 60 ? want - 60 : want - 10)
        for (size_t i = 0; i < DIFF_N && shown < 60; i++)
            if (diff_count[i] >= want && diff_count[i] < want + (want > 60 ? 60 : 10)) {
                rt_log("coop: diff main+%#llx changed in %u of 600 calcs, now %llx", (unsigned long long)(DIFF_LO + i * 8),
                       diff_count[i], (unsigned long long)now[i]);
                shown++;
            }
    rt_log("coop: diff: %d qwords shown", shown);
    memset(diff_count, 0, DIFF_N * 2);
    diff_calcs = 0;
}
int coop_in_remote_calc(void) { return inside; }   // this thread runs a co-op Link's calc (coop_spawn.c profiler)
// The actor's other per-frame update phases (coop_spawn.c hooks them): run as inside a co-op Link's calc when x0 is
// one, so what keeps a co-op Link from changing this game (HUD, game data, tips) covers them too. No controller swap:
// the calc alone reads the pad.
static void owner_matrix(Slot *s, float m[12]);
static float body_top_root(uint64_t actor, float *root_y);
static void top_log(const char *who, uint64_t actor);
static uint64_t body_skeleton(uint64_t actor) {
    static const uint32_t path[8] = {0x48, 0x2a8, 0x20, 0x20, 0, 0xf8, 0x58, 0xb0};
    uint64_t sk = actor;
    for (int k = 0; k < 8 && sk; k++) sk = coop_rd_ptr(sk + path[k]);
    // A PlayerPuppet's: [[[actor+0x238]+0x3a8]+0x3b0] (found by a pointer search, 2026-11-08: 127 bones, as a Link's)
    if (!sk && actor) {
        uint64_t a = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(actor + 0x238) + 0x3a8) + 0x3b0);
        uint16_t nb = 0;
        if (a && coop_rd(a + 0x48, &nb, 2) && nb == 127) sk = a;
    }
    return sk;
}
static uint64_t model_of(uint64_t a);
static int ride_place(const Slot *s, float out[3]);   // the owner rides an object: where, here
static void shield_place(Cpu *c, Slot *s);
static void watch_old_item(uint64_t eq, int k, uint64_t old, int remade);
static int item_local(uint64_t link, uint64_t item, float local[3]);
#define COOP_RIDE_DRAGON 0xfc                            // ride_owner of a sky dragon's body (coop_dragon.c; ride_id its dragon and body)
static void keep_player_eq(uint64_t me, uint64_t my_eq);
// the proxy's back each frame (surf.txt, 2026-11-05). shield_place puts it where the owner's is instead.
static int surf_shield(uint64_t actor) {
    for (int i = 0; actor && i < COOP_MAX_PLAYERS; i++) if (slots[i].actor && slots[i].shield_actor == actor) return 1;
    return 0;
}
int coop_players_phase(Cpu *c, uint64_t addr) {
    if (!inside && (copy_place(c, c->x[0], addr, 0) || surf_shield(c->x[0]))) return 1;
    if (inside || !slot_of_actor(c->x[0])) return 0;
    {   // before any co-op Link's update: the save-load rebuild runs in one (keep_player_eq)
        uint64_t me = coop_player_actor();
        if (me) keep_player_eq(me, coop_eq_of_actor(me));
    }
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 4) rt_log("coop: a co-op Link's update phase main+%#llx counts as its calc", (unsigned long long)(addr - MOD_MAIN_BASE));
    uint64_t phase_actor = c->x[0];   // (x0 is the call's result after it)
    inside = 1;
    c->pc = addr;
    rt_dispatch(c);
    inside = 0;
    // A PlayerPuppet stand-in, after its model phase (the push that puts items on their bones): its shield where its
    // owner's is in a shield surf, and the copies that ride on it (a nocked arrow on its bow, its paraglider), as
    // the stand-in's owner shows them.
    Slot *ps = slot_of_actor(phase_actor);
    if (ps && addr == MOD_MAIN_BASE + 0x245030 && ps->state == LIVE && ps->source == SRC_NET) {
        // its owner's final pose, then the push that makes its
        // bones' world matrices from it and puts its items on them
        uint64_t psk = body_skeleton(ps->actor), pmodel = model_of(ps->actor);
        if (psk && pmodel && coop_standin_put_pose(psk, ps->net_id)) coop_guest_call(c, MOD_MAIN_BASE + COOP_MODEL_PUSH, pmodel, 0, 0, 0);
        shield_place(c, ps);
        static int said_sh, said_in;
        if (!said_in++) rt_log("coop: stand-in: slot %d: placed after its model phase (shield placed %d)", (int)(ps - slots), ps->shield_placed);
        if (ps->shield_placed && said_sh++ < 5)
            rt_log("coop: stand-in: slot %d: its shield %llx put where its owner's is (%.2f %.2f %.2f in its frame)", (int)(ps - slots),
                   (unsigned long long)ps->shield_actor, ps->shield_local[0], ps->shield_local[1], ps->shield_local[2]);
        copies_place_on(c, ps);   // (its copies on its Link: object code)
    }
    return 1;
}
// Puppet mode, from the hook on main+0x257310 (x0 the actor): that step copies the physics body's transform into the
// actor's position and rotation (+0x2b4, +0x2c0) and its model's world matrix. For a puppet the body is only near
// its owner (it falls, can't climb), so after it runs the owner's transform goes over all three; the model's dirty
// bit makes main+0x24cc30 push it to the model units later in the same phase. The body itself is still moved by
// snap() every tick. Returns 1 when it ran the step.
#define PUPPET_DELAY_MS 60   // how far behind its owner a stand-in is shown without frame stamps (coop_standin_pose.c: its pose too)
// The highest body bone of an actor's body skeleton, above its root bone (bone 0); -1e9 unknown. The skeleton's
// +0x20 matrices (0x40 a bone, translation in row 3) are world-space but from an origin of the game's own (the
// numbers differ from the actor position by metres, and by different amounts in two games), so only differences
// between bones compare across games. root_y (optional): the root bone's own height in those matrices.
static __thread int top_bone;   // the bone body_top_root found highest
static float body_top_root(uint64_t actor, float *root_y) {
    uint64_t sk = body_skeleton(actor);
    uint16_t nb = 0;
    uint64_t wb = sk ? coop_rd_ptr(sk + 0x20) : 0;
    static __thread float rec[600][16];
    if (!wb || !coop_rd(sk + 0x48, &nb, 2) || nb == 0 || nb > 600 || !coop_rd(wb, rec, (size_t)nb * 64)) return -1e9f;
    float top = -1e9f;
    int tb = 0;
    for (int b = 0; b < nb; b++) if (rec[b][13] > top) top = rec[b][13], tb = b;
    if (root_y) *root_y = rec[0][13];
    top_bone = tb;
    return top - rec[0][13];
}
// TOTK_COOP_TOP_LOG=<s>: for 4 s from then, every frame, this PC's Link's and each puppet's body_top (to tell the
// owner's own movement from jitter: game A's own Link against game B's puppet of it).
// TOTK_COOP_TOP_LOG=<s>[,<length s>] (default 4 s). Also the actor's position (tools/coop/top_compare.py lines the
// owner's log up with the other game's).
static void top_log(const char *who, uint64_t actor) {
    static double at = -2, len = 4;
    if (at == -2) {
        const char *e = cfg_get("TOTK_COOP_TOP_LOG");
        at = e ? atof(e) : -1;
        if (e && strchr(e, ',')) len = atof(strchr(e, ',') + 1);
    }
    double s = frame_step_world_us() / 1e6;
    if (at < 0 || s < at || s > at + len) return;
    float p[3] = {0};
    coop_rd(actor + COOP_ACTOR_POS, p, 12);
    float root_y = 0, top = body_top_root(actor, &root_y);
    rt_log("coop: top %s %.3f %.4f %.4f %.4f %.4f %.4f bone %d", who, s, top, p[0], p[1], p[2], root_y, top_bone);
    static int dumped[2];
    int w = who[0] == 'm';
    if (s > at + 1 && !dumped[w]++) {   // a few of the body skeleton's +0x20 records as they are (layout check)
        uint64_t sk = actor;
        static const uint32_t path[8] = {0x48, 0x2a8, 0x20, 0x20, 0, 0xf8, 0x58, 0xb0};
        for (int k = 0; k < 8 && sk; k++) sk = coop_rd_ptr(sk + path[k]);
        uint64_t wb = sk ? coop_rd_ptr(sk + 0x20) : 0;
        static const int bones[5] = {0, 1, 2, 50, 100};
        for (int i = 0; wb && i < 5; i++) {
            float f[16];
            if (!coop_rd(wb + bones[i] * 64, f, 64)) break;
            rt_log("coop: skel %s bone %d: %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f", who, bones[i],
                   f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11], f[12], f[13], f[14], f[15]);
        }
    }
}
int coop_puppet_place(Cpu *c, uint64_t addr) {
    static int tl = -1;
    if (tl < 0) tl = cfg_get("TOTK_COOP_TOP_LOG") != NULL;
    if (tl && c->x[0] && c->x[0] == coop_player_actor()) top_log("mine", c->x[0]);
    if (c->x[0] && c->x[0] == coop_player_actor()) {
        coop_proxy_pack_mine(c->x[0]);
    }
    Slot *s = slot_of_actor(c->x[0]);
    if (!s || s->state != LIVE || s->source != SRC_NET || !s->have_want) return 0;
    // (held by a Gloom hand here: put where the seat would put it, coop_mount.c coop_mount_bind_matrix, below)
    static __thread int in;
    if (in) return 0;
    uint64_t actor = c->x[0];
    in = 1;
    c->pc = addr;
    rt_dispatch(c);
    in = 0;
    {   // the physics body's own position (main+0x45ce70's [[actor+0x228]+0x50]+0x20 -> +0x150; its mLastTransform at
        // +0x98, 3x4 rows, main+0x25a91c), for snap's distance check
        uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_actor_comps(actor) + 0x50) + 0x20), body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
        float bm[12];
        if (body && coop_rd(body + 0x98, bm, sizeof bm)) {
            s->body_pos[0] = bm[3], s->body_pos[1] = bm[7], s->body_pos[2] = bm[11], s->have_body = 1;
            for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) s->body_rot[r * 3 + k] = bm[r * 4 + k];
        }
    }
    float m[12], pos[3] = {0}, rot[9];
    owner_matrix(s, m);
    if (coop_swarm_holds_standin(s->actor) && coop_mount_bind_matrix(s->actor, m)) {   // (seated on a Gloom hand here: where the game's seat puts a rider)
        static int said_h;
        if (!said_h++) rt_log("coop: stand-in: slot %d is held by a Gloom hand here: put on the hand's seat bone", (int)(s - slots));
    } else if (coop_swarm_holds_standin(s->actor)) {   // (its seat not read this frame: it stays where it is, never at its owner's place 15 to 29 m off; the lead's review)
        float hp[3], hr[9];
        if (!coop_rd(actor + COOP_ACTOR_POS, hp, 12) || !coop_rd(actor + COOP_ACTOR_ROT, hr, 36)) return 1;
        for (int r = 0; r < 3; r++) { for (int k = 0; k < 3; k++) m[r * 4 + k] = hr[r * 3 + k]; m[r * 4 + 3] = hp[r]; }
    } else if (coop_mount_seat(s->net_id, m)) {
        static int said_s;
        if (!said_s++) rt_log("coop: stand-in: slot %d rides its owner's mount here, on its copy's seat bone", (int)(s - slots));
        coop_mount_seat_placed(s->net_id, m, actor);   // (the once-a-second placement line: coop_mount.c)
    } else
    {   // its owner rides an object: on this game's one of it
        coop_mount_seat_placed(s->net_id, NULL, actor);
        float rp[3];
        if (ride_place(s, rp)) {
            m[3] = rp[0], m[7] = rp[1], m[11] = rp[2];
            static int said_r;
            if (!said_r++) rt_log("coop: stand-in: slot %d rides its owner's object here", (int)(s - slots));
        }
    }
    {   // how far the physics step's transform is from the owner's (what placement covers), logged every 60 frames
        float pp[3], pr[9];
        static __thread float dp_max, dr_max;   // (per thread: the puppets are placed on several, code review)
        static __thread int dn;
        if (coop_rd(actor + COOP_ACTOR_POS, pp, 12) && coop_rd(actor + COOP_ACTOR_ROT, pr, 36)) {
            memcpy(s->phys_pos, pp, 12), s->have_phys = 1;
            if (coop_debug()) {
            for (int k = 0; k < 3; k++) { float d = fabsf(pp[k] - m[k * 4 + 3]); if (d > dp_max) dp_max = d; }
            for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) { float d = fabsf(pr[r * 3 + k] - m[r * 4 + k]); if (d > dr_max) dr_max = d; }
            // and how far the physics moved it since it was last placed (its own drag, apart from its owner's motion),
            // vertical and level
            static __thread float pv_sum, ph_sum, pv_max, ph_max;
            static __thread int pn;
            if (s->have_placed) {
                float dv = pp[1] - s->placed_pos[1], dx = pp[0] - s->placed_pos[0], dz = pp[2] - s->placed_pos[2], dh = sqrtf(dx * dx + dz * dz);
                pv_sum += fabsf(dv), ph_sum += dh, pn++;
                if (fabsf(dv) > pv_max) pv_max = fabsf(dv);
                if (dh > ph_max) ph_max = dh;
            }
            if (++dn % 60 == 0) {
                rt_log("coop: puppet: physics vs owner before placement: position %.1f mm, rotation %.4f (max over 60 frames); "
                       "moved by its physics since placed: vertical mean %.1f max %.1f mm, level mean %.1f max %.1f mm",
                       dp_max * 1000, dr_max, pn ? pv_sum / pn * 1000 : 0, pv_max * 1000, pn ? ph_sum / pn * 1000 : 0, ph_max * 1000);
                dp_max = dr_max = 0, pv_sum = ph_sum = pv_max = ph_max = 0, pn = 0;
            }
            }
        }
    }
    for (int r = 0; r < 3; r++) {
        pos[r] = m[r * 4 + 3];
        for (int k = 0; k < 3; k++) rot[r * 3 + k] = m[r * 4 + k];
    }
    memcpy(s->placed_pos, pos, 12), s->have_placed = 1;
    atomic_store_explicit(&s->placed_ns, plat_now_ns(), memory_order_relaxed);
    {
        memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), pos, 12);
        memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_ROT), rot, 36);
    }
    uint64_t model = coop_rd_ptr(coop_rd_ptr(coop_actor_comps(actor) + 0x8) + 0x28);
    if (model) {
        memcpy((void *)(uintptr_t)(model + 0x1f8), m, sizeof m);
        ST8(model + 0x240, LD8(model + 0x240) | 1);
    }
    {   // Jitter watch: the puppet's highest body bone (model space, skeleton +0x20, row 3) frame to frame; a jump
        // over 3 cm is logged with what this frame did (whether its body was teleported since, the pose's age).
        uint64_t sk = coop_debug() ? body_skeleton(actor) : 0;
        uint16_t nb = 0;
        uint64_t wb = sk ? coop_rd_ptr(sk + 0x20) : 0;
        static __thread float rec[127][16];   // (per thread: two puppets' placing overwrote each other's, code review)
        static __thread int jumps, frames;
        if (wb && coop_rd(sk + 0x48, &nb, 2) && nb == 127 && coop_rd(wb, rec, sizeof rec)) {
            float top = -1e9f;
            for (int b = 0; b < 127; b++) if (rec[b][13] > top) top = rec[b][13];
            frames++;
            if (s->top_last > -1e8f && fabsf(top - s->top_last) > 0.03f && ++jumps <= 200)
                rt_log("coop: puppet: slot %d body top moved %+.1f cm in a frame at %.3f s (body teleported %d ticks ago)",
                       (int)(s - slots), (top - s->top_last) * 100, frame_step_world_us() / 1e6, s->since_snap);
            if (frames % 1800 == 0) rt_log("coop: puppet: slot %d: %d body jumps over 3 cm in %d frames", (int)(s - slots), jumps, frames);
            s->top_last = top;
            // Whether the drawn body follows the placement: the root bone's record (its own origin, metres off) less
            // the placed position, frame to frame. Steady: the mesh is where it is placed; changing: it is drawn from
            // somewhere else (its physics), the stutter. Logged every 60 frames: mean and largest change.
            static __thread float off_last[3], ch_sum, ch_max;
            static __thread int off_have, ch_n;
            float off[3] = {rec[0][12] - pos[0], rec[0][13] - pos[1], rec[0][14] - pos[2]};
            if (off_have) {
                float dx = off[0] - off_last[0], dy = off[1] - off_last[1], dz = off[2] - off_last[2], d = sqrtf(dx * dx + dy * dy + dz * dz);
                if (d < 5) { ch_sum += d, ch_n++; if (d > ch_max) ch_max = d; }   // (a teleport of its own origin: not counted)
            }
            memcpy(off_last, off, 12), off_have = 1;
            if (ch_n >= 60) {
                rt_log("coop: puppet: slot %d drawn root against placed: change per frame mean %.1f mm, max %.1f mm", (int)(s - slots),
                       ch_sum / ch_n * 1000, ch_max * 1000);
                ch_sum = ch_max = 0, ch_n = 0;
            }
        }
    }
    // Jerk: how far each frame's placed position is from the straight line through the two frames before it.
    if (coop_debug() && s->jit_have >= 2) {
        float e = 0;
        for (int k = 0; k < 3; k++) { float d = pos[k] - 2 * s->jit_prev[1][k] + s->jit_prev[0][k]; e += d * d; }
        e = sqrtf(e);
        s->jit_sum += e, s->jit_n++;
        if (e > s->jit_max) s->jit_max = e;
        if (s->jit_n >= 60) {
            rt_log("coop: puppet: slot %d jerk per frame: mean %.1f mm, max %.1f mm (delay %d ms; at its owner's T %u between "
                   "two reports, %u past the newest, %u before the oldest; %u on the world clock; %u warps in all) at %.1f s", (int)(s - slots),
                   s->jit_sum / s->jit_n * 1000, s->jit_max * 1000, PUPPET_DELAY_MS, s->br[0], s->br[1], s->br[2], s->br[3],
                   atomic_load(&n_warps), frame_step_world_us() / 1e6);
            s->jit_sum = s->jit_max = 0, s->jit_n = 0, memset(s->br, 0, sizeof s->br);
        }
    }
    memcpy(s->jit_prev[0], s->jit_prev[1], 12), memcpy(s->jit_prev[1], pos, 12);
    if (s->jit_have < 2) s->jit_have++;
    top_log("puppet", actor);
    static int said;
    if (!said++) rt_log("coop: puppet: slot %d is placed at its owner after its physics step", (int)(s - slots));
    return 1;
}
int coop_players_any(void) {   // a co-op Link in the world
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) if (slots[i].actor && (slots[i].state == LIVE || slots[i].state == LET_GO)) return 1;
    return 0;
}
int coop_players_calc(Cpu *c, uint64_t addr) {
    Slot *s;
    if (!inside && (copy_place(c, c->x[0], addr, 1) || surf_shield(c->x[0]))) return 1;
    if (inside || !(s = slot_of_actor(c->x[0]))) return 0;
    {
        uint64_t me = coop_player_actor();
        if (me) keep_player_eq(me, coop_eq_of_actor(me));
    }
    uint64_t mgr = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + COOP_INPUT_MGR_SLOT));
    if (!mgr) return 0;
    // One update with a swapped controller at a time, and not while this PC's Link's runs (coop_spawn.c, calc_wrap).
    coop_ctl_enter();
    uint64_t real = LD64(mgr + 0xa0), own = (uint64_t)(uintptr_t)s->ctl;
    if (!real) { coop_ctl_leave(); return 0; }   // no controller yet (early in a load): copying from it read address 0 (code review, 2026-11-06)
    memcpy(s->ctl, (void *)(uintptr_t)real, sizeof s->ctl);
    // The stand-in gets no input: an empty controller in place of this PC's while its update runs, so nothing in it
    // reads this PC's pad.
    uint64_t buttons = 0;
    float stick[4] = {0, 0, 0, 0};
    coop_fill_controller(own, buttons, stick, &s->prev, s->held);
    ST64(mgr + 0xa0, own);
    static int diff_on = -1;   // TOTK_COOP_TRACE=diff: main's writable data the co-op Link's calc changes
    if (diff_on < 0) { const char *e = cfg_get("TOTK_COOP_TRACE"); diff_on = e && strstr(e, "diff"); }
    if (diff_on) diff_before();
    inside = 1;
    c->pc = addr;
    rt_dispatch(c);
    inside = 0;
    if (diff_on) diff_after();
    ST64(mgr + 0xa0, real);
    coop_ctl_leave();
    return 1;
}

static void spawn_slot(Cpu *c, Slot *s) {
    uint64_t me = coop_player_actor();
    float pos[3], rot[9];
    if (!me || !coop_rd(me + COOP_ACTOR_POS, pos, 12) || !coop_rd(me + COOP_ACTOR_ROT, rot, 36)) return;
    if (s->have_want) memcpy(pos, s->want_pos, 12), memcpy(rot, s->want_rot, 36);
    else pos[0] += 2 * rot[2], pos[2] += 2 * rot[8];   // 2 m in front of this PC's Link
    pos[1] += 0.5f;
    // The owner's character's stand-in (coop_chars.c): its set's PlayerPuppet_<tag>, else the plain PlayerPuppet.
    const char *player = coop_char_actor(s->character);
    snprintf(s->standin, sizeof s->standin, "%s", player);
    s->recharacter = 0;
    // A new stand-in has none of the gear its slot gave the last one (made again after a load or as another character):
    // the gear code below gives it its owner's again.
    memset(s->gear_have, 0, sizeof s->gear_have), memset(s->fuse_have, 0, sizeof s->fuse_have);
    memset(s->dye_have, -1, sizeof s->dye_have);
    if (coop_request_create(c, player, pos, rot, s->handle)) {
        s->state = REQUESTED;
        rt_log("coop: slot %d: %s requested at %.1f %.1f %.1f", (int)(s - slots), player, pos[0], pos[1], pos[2]);
    }
}

// The owner's transform as a ForceSetMatrix argument: rows of rotation | position. In puppet mode the position is
// where the owner will be when the move lands: their last report moved on by its age and one tick (the move is
// applied in the puppet's next update) at their velocity, at most 0.25 s ahead.
// Rotation matrix (rows, as actor +0x2c0 holds it) to a unit quaternion x y z w, and back.
void mat_quat(const float *r, float q[4]) {   // (normalised)
    coop_quat_of_rot(r, q);
    float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int k = 0; k < 4; k++) q[k] = l > 0 ? q[k] / l : k == 3;
}
// Puppet mode, smoothing (PUPPET_DELAY_MS): the puppet is
// shown where its owner was that long ago, interpolated between the two reports around that moment (position
// linearly, rotation by normalised quaternion blend). Past the newest report it carries on at the owner's velocity
// for at most 0.1 s. Reports arrive about 60 times a second (coop_net.c) and frames do not line up with them, so taking the latest
// one each frame moves the puppet in uneven steps (the jitter).
// ---- The stand-ins' clock (the tester's play, 2026-11-22: "watching the other player gliding, there's some stutter /
// rubber banding"). A report's place was read in the input poll and stamped with the world clock there
// (frame_step_world_us). That clock is stepped where the game presents (frame_rate.c frame_step_present, from
// nvnQueuePresentTexture), and the poll reads it at no fixed moment of that; the poll also runs twice in some frames
// (coop_standin_anim.c says so of the clip rates). Reports then carried a stamp a frame off the frame their place was
// read in, and the stand-in, shown on those stamps, went short then long frames by a whole frame's travel: while its
// owner glided (about 12 m/s) its placed position strayed 38 to 114 mm a frame from a straight line, 240 to 410 mm at
// most, against 10 to 60 mm running, where the largest of a second was again and again one frame's travel, 120.4 mm
// (research players/glide-stutter-2026-11-22). The enemy sync met the same race with its frame stamp (coop_sess.c,
// "This game") and shows its copies at each owner's T (S 6.4). The stand-ins now do the same: this Link's place and
// rotation are read at phase 0 with that frame's stamp and sent with it (NetState.frame_ns), and the stand-in is shown
// at its owner's T on those stamps, its owner's velocity taken from them; T's delay is then the clock's (50 to 150 ms,
// coop_sess.c clock_step), not PUPPET_DELAY_MS. The world clock stays for a report without a stamp.
static PlatMutex me_lk = PLAT_MUTEX_INIT;
static struct { uint64_t actor, ns, pc_ns; float pos[3], rot[9]; } me_at;   // under me_lk: this Link as the last phase 0 read it, and when (the PC's counter)
static _Atomic uint32_t phase0_tid, poll_tid, present_tid;   // (the cause's check: the threads, logged once)
void coop_present_seen(void) { atomic_store_explicit(&present_tid, plat_thread_id(), memory_order_relaxed); }   // (frame_rate.c, each present)
// At phase 0 (coop_spawn.c, GameDataMgr::calc, after the enemy sync's pass): this Link's place, and each stand-in's T.
void coop_players_phase0(void) {
    atomic_store(&phase0_tid, plat_thread_id());
    lfx_owner_tick();   // (this Link's effects and sounds told, and its held ones' ends)
    uint64_t me = coop_player_actor(), ns = coop_sess_frame_ns();
    float p[3], r[9];
    if (me && coop_rd(me + COOP_ACTOR_POS, p, 12) && coop_rd(me + COOP_ACTOR_ROT, r, 36)) {
        plat_mutex_lock(&me_lk);
        me_at.actor = me, me_at.ns = ns, me_at.pc_ns = plat_now_ns(), memcpy(me_at.pos, p, 12), memcpy(me_at.rot, r, 36);
        plat_mutex_unlock(&me_lk);
    }
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = &slots[i];
        if (s->state == FREE || s->source != SRC_NET) { atomic_store(&s->t_ns, 0); continue; }
        uint64_t f = atomic_load(&s->f_newest);
        if (f && f != s->f_sampled) coop_sess_clock_sample(s->net_id, (int64_t)f), s->f_sampled = f;
        int64_t T = 0;   // (once a frame per peer: the enemy sync's pass may have stepped it already, coop_sess_clock)
        atomic_store(&s->t_ns, coop_sess_clock(s->net_id, 16666667ull, &T, NULL, NULL) && T > 0 ? T : 0);
    }
}
// For coop_sage.c: whether a player's stand-in is not shown here (its owner in another map or in a cutscene), and its
// owner's time T of this frame on the reports' frame stamps (0: none yet), at which its Sage copies are shown too.
int coop_player_unshown(int net_id) {
    Slot *s = slot_for(SRC_NET, net_id);
    return !s || s->state != LIVE || s->away || s->ev_kind == 2;
}
int64_t coop_player_t_ns(int net_id) {
    Slot *s = slot_for(SRC_NET, net_id);
    return s ? atomic_load(&s->t_ns) : 0;
}
static int owner_smoothed(Slot *s, float m[12]) {
    float pos[3], q[4];
    int ok = 0;
    plat_mutex_lock(&lock);
    unsigned n = s->nhist < 16 ? s->nhist : 16;
    // At its owner's T on the reports' frame stamps, when every kept report has one ("The stand-ins' clock").
    int64_t T = atomic_load(&s->t_ns);
    int use_f = T > 0 && n;
    for (unsigned i = 0; use_f && i < n; i++) use_f = s->hist[(s->nhist - 1 - i) % 16].f_ns != 0;
    // On the owner's world clock when every kept report has it: this game's frames step its world clock evenly, so
    // the stand-in moves with the frame as everything else here does; by arrival time an uneven frame moved it by
    // that frame's own length, a jolt (game 1's stand-in: 20 to 90 mm off a straight line each frame, the tester's
    // session, 2026-11-07).
    int64_t lw = frame_step_world_us();
    int use_w = s->have_woff && lw >= 0 && n;
    for (unsigned i = 0; use_w && i < n; i++) use_w = s->hist[(s->nhist - 1 - i) % 16].w_us >= 0;
    #define HT(x) (use_f ? (int64_t)s->hist[x].f_ns : use_w ? s->hist[x].w_us * 1000 : (int64_t)s->hist[x].ns)
    int64_t t = use_f ? T : use_w ? (lw - s->woff_us) * 1000 - (int64_t)PUPPET_DELAY_MS * 1000000
                      : (int64_t)(plat_now_ns() - (uint64_t)PUPPET_DELAY_MS * 1000000ull);
    if (n && !use_f) s->br[3]++;
    if (n) {
        unsigned newest = (s->nhist - 1) % 16;
        if (t >= HT(newest)) {   // past the newest: carry on at its velocity, briefly
            double a = (double)(t - HT(newest)) / 1e9;
            if (a > 0.1) a = 0.1;
            for (int k = 0; k < 3; k++) pos[k] = s->hist[newest].pos[k] + s->vel[k] * (float)a;
            memcpy(q, s->hist[newest].q, sizeof q);
            ok = 1;
            if (use_f) s->br[1]++;
        } else {
            for (unsigned i = 1; i < n && !ok; i++) {   // newest pair first
                unsigned b = (s->nhist - i) % 16, a = (s->nhist - i - 1) % 16;
                if (HT(a) > t) continue;
                float f = HT(b) > HT(a) ? (float)((double)(t - HT(a)) / (double)(HT(b) - HT(a))) : 1;
                const float *qa = s->hist[a].q, *qb = s->hist[b].q;
                float dot = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3], sg = dot < 0 ? -1.0f : 1.0f, l = 0;
                for (int k = 0; k < 3; k++) pos[k] = s->hist[a].pos[k] + (s->hist[b].pos[k] - s->hist[a].pos[k]) * f;
                for (int k = 0; k < 4; k++) q[k] = qa[k] * (1 - f) + qb[k] * sg * f, l += q[k] * q[k];
                l = sqrtf(l);
                for (int k = 0; k < 4; k++) q[k] = l > 0 ? q[k] / l : k == 3;
                ok = 1;
                if (use_f) s->br[0]++;
            }
            if (!ok) {   // older than everything kept: the oldest
                unsigned o = (s->nhist - n) % 16;
                memcpy(pos, s->hist[o].pos, 12), memcpy(q, s->hist[o].q, 16);
                ok = 1;
                if (use_f) s->br[2]++;
            }
        }
    }
    #undef HT
    plat_mutex_unlock(&lock);
    if (!ok) return 0;
    float r[9];
    coop_rot_of_quat(q, r);
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++) m[i * 4 + k] = r[i * 3 + k];
        m[i * 4 + 3] = pos[i];
    }
    return 1;
}
// Where the owner's Link is here.
static void owner_matrix(Slot *s, float m[12]) {
    if (owner_smoothed(s, m)) return;
    float ahead = 0;
    if (s->last_ns) {
        double a = (double)(plat_now_ns() - s->last_ns) / 1e9 + 1.0 / 30;
        ahead = a > 0.25 ? 0.25f : (float)a;
    }
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) m[r * 4 + k] = s->want_rot[r * 3 + k];
        m[r * 4 + 3] = s->want_pos[r] + s->vel[r] * ahead;
    }
}
// Where a stand-in's body goes: its owner's place, or, while its owner rides an object, its place on this game's one
// of it (ride_place), as the placement after its step has it. The body went to the owner's place alone: that is the
// owner's state of 60 ms ago, and on a platform climbing at 22 m/s it lay 1.3 to 1.8 m under the place the stand-in
// was put at each frame ("physics vs owner before placement: position 1808 mm", a play session, 2026-11-14). The mesh
// is drawn from that body in part, and the stand-in showed sunk to its head in the platform it was placed on.
static int ride_place(const Slot *s, float out[3]);
static void body_matrix(Slot *s, float m[12]) {
    float rp[3];
    owner_matrix(s, m);
    if (coop_swarm_holds_standin(s->actor) && coop_mount_bind_matrix(s->actor, m)) return;   // (held by a Gloom hand here)
    if (coop_swarm_holds_standin(s->actor)) {   // (its seat not read this frame: its body keeps its own matrix, the lead's review)
        uint64_t coop_main_body(uint64_t a), b = coop_main_body(s->actor);
        float bm[12];
        if (b && coop_rd(b + 0x98, bm, sizeof bm)) { memcpy(m, bm, sizeof bm); return; }
    }
    if (coop_mount_seat(s->net_id, m)) return;
    if (ride_place(s, rp)) m[3] = rp[0], m[7] = rp[1], m[11] = rp[2];
}
// The velocity a stand-in's body is given when it is put in place: its owner's, or the ridden entity's while its owner
// rides one. Put in place every tick, the body still made its own way through the physics step before the placement
// after it: while its owner glided it moved 0.14 to 0.31 m down a frame on average and up to 1.0 m (18 m/s: a fall,
// where its owner sinks at a glider's pace), and 0.06 to 0.17 m level ("moved by its physics since placed", a play
// session, 2026-11-14); the mesh is drawn from the body in part, and the glide looked choppy. What velocity the body
// had before is logged with what it is given, the largest difference of each second. That a body with this velocity
// makes its owner's way through the step is the expectation, not yet seen.
static void snap_velocity(Cpu *c, Slot *s) {
    uint64_t body = coop_main_body(s->actor), rb = 0;
    if (!body) return;
    _Alignas(16) float V[4] = {s->vel[0], s->vel[1], s->vel[2], 0};
    float rv[3], was[3] = {0};
    int riding = s->ride_owner && s->ride_owner != COOP_RIDE_MOUNT && s->ride_actor && coop_ent_is(s->ride_actor) && (rb = coop_main_body(s->ride_actor)) != 0;
    if (riding && coop_rd(rb + 0xf8, rv, sizeof rv)) V[0] = rv[0], V[1] = rv[1], V[2] = rv[2];
    {   // (seated on this game's copy of its mount, coop_mount_seat: placed on the seat bone each frame, no velocity of
        // its own; its owner's spiked to 16 m/s through a Lynel's rodeo and moved it 0.26 m between placements)
        float sm[12];
        if (coop_mount_seat(s->net_id, sm) || (coop_swarm_holds_standin(s->actor) && coop_mount_bind_matrix(s->actor, sm))) V[0] = V[1] = V[2] = 0, riding = 2;
    }
    for (int k = 0; k < 3; k++) if (!(V[k] == V[k]) || fabsf(V[k]) > 200) return;   // (a state not yet taken, or nonsense: left as it is)
    coop_rd(body + 0xf8, was, sizeof was);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)V, 0, 0);   // SetLinearVelocity
    static float worst, w_was[3], w_set[3];
    static int64_t said_us;
    float d = sqrtf((was[0] - V[0]) * (was[0] - V[0]) + (was[1] - V[1]) * (was[1] - V[1]) + (was[2] - V[2]) * (was[2] - V[2]));
    if (d > worst) worst = d, memcpy(w_was, was, sizeof was), w_set[0] = V[0], w_set[1] = V[1], w_set[2] = V[2];
    int64_t now = frame_step_world_us();
    if (now - said_us > 1000000) {
        if (worst > 1.0f && coop_debug())   // (a periodic measurement: TOTK_COOP_DEBUG=1, docs/coop/README.md rule 6)
            rt_log("coop: puppet: slot %d body velocity before it is set: %.1f %.1f %.1f, set to %.1f %.1f %.1f (%s; the largest difference of the last second)",
                   (int)(s - slots), w_was[0], w_was[1], w_was[2], w_set[0], w_set[1], w_set[2], riding == 2 ? "none: on its mount's seat bone" : riding ? "the ridden entity's" : "its owner's");
        said_us = now, worst = 0;
    }
}
// A held stand-in (coop_enemy_swarm.c coop_swarm_holds_standin), whose body is dynamic: its body given the velocity that
// brings it to its seat in about a tenth of a second (capped at 30 m/s), not teleported there, so the solver can move
// it as it moves a seated Link's and the hand's bodies are not pushed off by an immovable one (research R74 round 21).
static void held_follow(Cpu *c, Slot *s) {
    uint64_t body = coop_main_body(s->actor);
    float m[12], bm[12];
    if (!body || !coop_rd(body + 0x98, bm, sizeof bm)) return;
    body_matrix(s, m);
    _Alignas(16) float V[4] = {(m[3] - bm[3]) * 10.f, (m[7] - bm[7]) * 10.f, (m[11] - bm[11]) * 10.f, 0};
    float sp = sqrtf(V[0] * V[0] + V[1] * V[1] + V[2] * V[2]);
    if (!(sp == sp)) return;
    if (sp > 30.f) for (int k = 0; k < 3; k++) V[k] *= 30.f / sp;
    coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)V, 0, 0);   // SetLinearVelocity
}
void snap(Cpu *c, Slot *s) {
    float m[12];
    body_matrix(s, m);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, s->actor, (uint64_t)(uintptr_t)m, 0, 0);
    snap_velocity(c, s);
}
// The player's EquipmentUser as the game knows it: [[[main+0x39601e8]] +0x480]. After a save loads, main+0xd97d70
// rebuilds the gear of that one from the save (main+0xd97dac: c4a5f4 for slots 0, 8, 7, 9, 10, 11; called from
// main+0x1fe4ed4 in a Player's update). A co-op Link made
// later takes the global over, so the load's rebuild went to the co-op Link and this Link kept the first save's armor
// (load_3rd.txt: the 999 / 1043 / 1043 creates landed on the co-op Link's EquipmentUser, frame chain through
// main+0xd97d90; alone they land on this Link's, 2026-11-05). So whenever the global holds a co-op Link's
// EquipmentUser it is given this Link's back: every tick, and right before each co-op Link's calc and update phase
// (from the tick alone it came too late in one of two games: the rebuild had run on the new co-op Link already).
#define PLAYER_EQ_GLOBAL 0x39601e8
static void keep_player_eq(uint64_t me, uint64_t my_eq) {
    uint64_t obj = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + PLAYER_EQ_GLOBAL)), var = obj ? obj + 0x480 : 0, g = var ? coop_rd_ptr(var) : 0;
    static uint64_t last = 1;
    static unsigned fixes;
    if (g != last) {
        const char *who = !g ? "none" : g == my_eq ? "this Link's" : "another";
        for (int i = 0; i < COOP_MAX_PLAYERS; i++)
            if (slots[i].actor && (slots[i].state == LIVE || slots[i].state == LET_GO) && coop_eq_points_to(g, slots[i].actor)) who = "a co-op Link's";
        rt_log("coop: the player's EquipmentUser ([[[main+0x39601e8]]+0x480]) is now %llx (%s; this Link's %llx)", (unsigned long long)g, who, (unsigned long long)my_eq);
        last = g;
    }
    // Any EquipmentUser that is not this Link's is put back: in one of two games the field changed before the new
    // co-op Link was claimed, so a check for "a co-op Link's" let it pass and the rebuild ran on it first.
    if (!g || !my_eq || g == my_eq || !coop_eq_points_to(my_eq, me) || coop_eq_points_to(g, me)) return;
    ST64(var, my_eq);
    if (++fixes <= 20) rt_log("coop: the player's EquipmentUser was another Player's (%llx): this Link's put back (%u)", (unsigned long long)g, fixes);
    last = my_eq;
}
int actor_is(uint64_t a, const char *name) {   // alive, and of that name (not another actor in its memory)
    char nm[48];
    return a && coop_actor_live(a) && !strcmp(coop_actor_name(a, nm, sizeof nm), name);
}
// ---- A Fuse, read from its source ("A fused object", below) ----------------------------------------------------------
// The game keeps a Fuse in the source's own attachment component, C = [comps+0x120], which every object that can be
// fused has [read, Ghidra and the code of 1.4.3, 2026-11-29]: C+0x420 is 0 loose, 2 asked for (main+0x1b240fc, from the
// Link's press), 3 being attached (main+0x1b22a7c), 4 attached (main+0x4fd1bc), 6 let go of; C+0x320 is the link of who
// asks or holds it, C+0x2f0 the link of the item it is on. The source itself is the attachment, at the item's place from
// then on; or, when its parameters name a replacement, it is killed in the same update (death kind 7, PickedUp). The
// weapon is not made again, so nothing is seen at the weapon create. C's update runs in the source's own calc
// (main+0x473ac0), so a copy whose calc is skipped (copy_place) stays in state 2.
// An arrow's material is on an arrow, not on gear (the arrow code's): only an item named Weapon_ counts here.
uint64_t att_comp(uint64_t a) { uint64_t cs = coop_actor_comps(a); return cs ? coop_rd_ptr(cs + 0x120) : 0; }
int att_state(uint64_t a) {
    uint64_t cmp = att_comp(a);
    int32_t st = 0;
    return cmp && coop_rd(cmp + 0x420, &st, 4) ? st : 0;
}
int att_on_item(uint64_t a) {   // (what it is on is a weapon, bow or shield)
    uint64_t cmp = att_comp(a), w = cmp ? coop_link_actor(cmp + 0x2f0) : 0;
    char nm[48];
    return w && !strncmp(coop_actor_name(w, nm, sizeof nm), "Weapon_", 7);
}
int coop_fuse_mine(uint64_t a) {   // a is on this Link's gear (a replaced source as it dies too)
    int st = att_state(a);
    uint64_t me = st == 4 || st == 5 ? coop_player_actor() : 0;
    return me && coop_link_actor(att_comp(a) + 0x320) == me && att_on_item(a);
}
_Static_assert(sizeof(FuseParam) == 200, "an instance parameter is 200 bytes");
static int this_paused;   // (set by the tick; defined below)
int players_paused(void) { return this_paused; }
// Not world objects: Links and what they wear and carry, people, animals, enemies (synced on their own), arrows.
// (The Link's own attack effects, PlayerBeam, the Master Sword's beam, and PlayerAttackGrave, the Earthwake
// Technique's shockwave, are left out with the "Player" names: sent as copies they played out wrong, the beam spun in
// place and the shockwave's glow stayed in the air. The proxy makes its own: its
// attack thaw lasts while its owner holds the button, and its life follows its owner's, see "proxy attacks".)
// The beam, though, is sent: the proxy made none (it seems to go by this game's own hearts). It has no model: what
// shows is its effect, on its body. Frozen and kept 300 m under as an arrow's copy is, the effect stayed spinning
// where it was made (a beam log: the copy was put where the owner's beam is, 30 m/s along). So its copy
// runs its own update and its body is driven at the owner's beam's speed (as a ridden copy's is).
int is_beam(const char *nm) { return !strcmp(nm, "PlayerBeam"); }

// What no copy is made of (prop_skip, deny_name).
static const char *const deny_pre[] = {"Player", "Armor_", "Accessory_", "PlayerRaul", "Npc", "Animal_", "Enemy_",
                            "Weapon_Sheath", "Weapon_Quiver", "TBox_", "Sage_", "Weapon_Bow_128",
                            // the Link's own helpers (its edges): a save load took the WakeBoardRope for a destroyed
                            // object, and the other game deleted its own (load_3rd.txt)
                            "WakeBoardRope", "Obj_OneTouch_Connection", "Dm_Npc_RevivalFairy", "CarryBox", "ThrowBox",
                            // what a warp brings in about the Link where it lands: the shrine entrance and its warp
                            // point, a cannon terminal and door; taken as made, each game had copies of the other's,
                            // and a warp to a place with a copied warp point hung about a minute (a play session,
                            // 2026-11-06)
                            "DgnObj_ZonauShrineEntrance", "DgnObj_WarpPoint", "ZonauShrine_EntranceGate", "FldObj_Cannon",
                            // the Gloom Hands (MiasmaSwarm and its MiasmaTentacle hands): made in one game when its
                            // Link came near, then sent as moved objects; the other game's copy of a MiasmaTentacle
                            // crashed it at once (access violation in main+0x4f2894)
                            "Miasma",
                            // the pooled helper actor the game gives each combined contraption (an autobuild's):
                            // the idle ones wait at the origin, so the other game took one of its own idle ones for
                            // it by key and moved it to the owner's build (autobuild_3rd.txt pair test, 2026-11-08)
                            "CombinedActorIntegrator",
                            // the map's merged-mesh groups (MergedActorD100): a game moves them as world objects;
                            // the other, which had not got them (after a fast travel), asked for copies by name, the
                            // game cannot make one (handle status 4), and the requests asked for again every tick
                            // took the actor manager down: no actor could be made there
                            "MergedActor",
                            // the Link's Ultrahand glue-effect actor (one per Link, made by its effect manager,
                            // main+0x994048, which it draws every glue joint from): a copy made by name has no
                            // manager and drew a large green slab between glued parts and a glow in a loose fan in
                            // the other game
                            "UltraHand_Connection_Effect",
                            // effects another game makes or decides: the fields a fused elemental material shoots
                            // where it lands (Expand*: ExpandFruitFireField, ExpandItemEnemyElectricField, ...; pooled
                            // Shootable actors) and the element system's products (ElectricWaterBall, the shock dome of
                            // electricity on a wet thing; IceWall_Piece; SmokeBomb_Smoke). In the first camp play a dome
                            // that appeared within 6 m of its Link went out as a made object; its frozen copy in the
                            // other game never ended, and its attack sensor stayed live: it struck that game's copy of
                            // an enemy 18 s after the owner's dome was gone (research players/P2 sections 1 and 2). The
                            // owner's game decides what they do; the other game's copy of the material makes its own
                            // field when it is set off (arrow_copies).
                            "ElectricWaterBall", "Expand", "IceWall_Piece", "SmokeBomb_Smoke"};

int deny_prefix(const char *nm) {   // (the prefixes alone: what a fused material is checked against)
    if (is_beam(nm)) return 0;   // (PlayerBeam: a Master Sword's beam, sent on purpose though it starts with "Player")
    for (size_t i = 0; i < sizeof deny_pre / sizeof *deny_pre; i++) if (!strncmp(nm, deny_pre[i], strlen(deny_pre[i]))) return 1;
    return 0;
}
// A name of gear this Link wears or a co-op Link is given: left out by name, as a new one shows before it is in its slot.
int gear_name(const char *nm) {
    if (strncmp(nm, "Weapon_", 7)) return 0;
    for (int k = 0; k < 3; k++) if (!strcmp(nm, my_gear[k])) return 1;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < 3; k++) if (slots[i].actor && !strcmp(nm, slots[i].gear_want[k])) return 1;
    return 0;
}
static int old_fuse_name(const char *nm);
// A name that is the material fused to a weapon, bow or shield of this Link or a co-op Link: an actor of its own, stuck
// to the weapon. Sent as an object, the other game showed a loose copy of it on the proxy's weapon, over the fused one
// the proxy's weapon has (a play session, 2026-11-06: "the real item is appended onto them"). What is sent goes by the
// actor itself (fuse_busy, in prop_fn and report_props): by name, every other object of that name was kept in this game
// alone, and a copy of one already sent went away in the other game, as soon as either Link had that material fused.
// Whole, the rule stays for the watches that only tell what went (prop_skip).
int fused_name(const char *nm) {
    if (nm[0]) {
        for (int k = 0; k < 3; k++) if (my_fuse[k][0] && !strcmp(nm, my_fuse[k])) return 1;
        if (old_fuse_name(nm)) return 1;
        for (int i = 0; i < COOP_MAX_PLAYERS; i++)
            for (int k = 0; k < 3; k++)
                if (slots[i].actor && ((slots[i].fuse_have[k][0] && !strcmp(nm, slots[i].fuse_have[k])) ||
                                       (slots[i].fuse_want[k][0] && !strcmp(nm, slots[i].fuse_want[k]))))
                    return 1;
    }
    return 0;
}
// A proxy's weapon, bow or shield taken away because its owner has none now (after loading another save): the
// proxy let go of it later, it lay on the ground, was sent as a world object and could be picked up in the owner's
// game (a play session, 2026-11-05: "holds Weapon_Shield_030, owner -" four times, then "I move Weapon_Shield_030").
// It is watched for 30 s; once it is out of the proxy's gear it is deleted, and it is never sent meanwhile.
// remade: one only watched after its item was made again (deleted once out of the gear, kept while held).
#define OLD_N 64   // (16 filled with fast gear changes, and an entry taken over left its item in the world)
static struct { uint64_t actor, eq; int k, until, since, remade; uint32_t id; char name[48], fuse[COOP_FUSE_NAME]; } old_items[OLD_N];
#define OLD_ITEM_ID 0x380   // an actor's own id (+0x380): one made at a freed one's address has another
static char old_item_fuse[COOP_FUSE_NAME];   // the next old item's fused material: the gear code sets it before regive_gear
// The next old item goes at once, not after its second in hand: its owner's slot went to none outside a save load (the
// lead's decision, PLAN step 6.1 item 6: in the west run a stand-in held its owner's broken sword about 1.5 s, which
// the sync audit's link-gear reported). The gear code sets it before regive_gear; watch_old_item takes it.
static int old_item_now;
static int old_fuse_name(const char *nm) {   // (a loose one is not sent: old_items_tick deletes it)
    for (int i = 0; i < OLD_N; i++) if (old_items[i].actor && old_items[i].fuse[0] && !strcmp(nm, old_items[i].fuse)) return 1;
    return 0;
}
// Whether this stand-in's owner was in a load in the last 10 s (Slot.owner_reload_ns): an old item is then kept up to a second in
// hand, as the 2026-11-05 fix had it for a save load. Any load: a travel's and a map change's too, the heartbeat does not say which.
static void owner_load_watch(Slot *s) { if (s->net_id && coop_sess_peer(s->net_id) == COOP_SESS_LOADING) atomic_store(&s->owner_reload_ns, plat_now_ns()); }   // (each tick, players_tick's, and here)
static int owner_reloaded(Slot *s) {
    owner_load_watch(s);
    uint64_t at = atomic_load(&s->owner_reload_ns);
    return at && plat_now_ns() - at < 10000000000ull;
}
static void watch_old_item(uint64_t eq, int k, uint64_t old, int remade) {
    int f = -1;
    uint32_t oid = 0;
    coop_rd(old + OLD_ITEM_ID, &oid, 4);
    for (int i = 0; i < OLD_N; i++) {
        if (old_items[i].actor == old && old_items[i].id == oid) {   // (since stays: the first time)
            // (the latest asking says what it is: an item made again after its slot went to none (the owner's sword
            // back within a tick or two) is deleted only once another item holds the slot, else the emptied one's
            // at-once delete, old_item_now, would leave the hand empty until the new item fills it; the commit review of
            // 62e11206. Before, the second in hand hid that gap)
            old_items[i].until = obj_tick() + 900, old_items[i].remade = remade;
            if (old_item_now && old_items[i].since > obj_tick() - 60) old_items[i].since = obj_tick() - 60;
            old_item_now = 0;
            return;
        }
        if (old_items[i].actor == old) old_items[i].actor = 0;   // (another item at that address: the entry is stale)
        if (f < 0 && (!old_items[i].actor || old_items[i].until < obj_tick())) f = i;   // a free entry first (review)
    }
    if (f < 0)
        for (int i = f = 0; i < OLD_N; i++) if (old_items[i].until < old_items[f].until) f = i;
    old_items[f].actor = old, old_items[f].eq = eq, old_items[f].k = k, old_items[f].until = obj_tick() + 900;
    old_items[f].since = old_item_now ? obj_tick() - 60 : obj_tick();   // (60 ticks: old_items_tick's keep in hand)
    old_item_now = 0;
    old_items[f].remade = remade;
    coop_actor_name(old, old_items[f].name, sizeof old_items[f].name);
    old_items[f].id = 0;
    coop_rd(old + OLD_ITEM_ID, &old_items[f].id, 4);
    memcpy(old_items[f].fuse, old_item_fuse, sizeof old_items[f].fuse);   // the material fused to it (set by the caller)
    old_item_fuse[0] = 0;
}
// Whether an actor sits on (within 0.6 m of) an item a co-op Link or this Link holds now: the fused part of a weapon in
// use, not a loose one.
int fuse_on_held(uint64_t a) {
    float q[3];
    if (!coop_rd(a + COOP_ACTOR_POS, q, 12)) return 1;
    // An item that is gear now, or being made as gear: a fused material can be a weapon (a stick fused to a sword), and
    // the stand-in's new Weapon_Spear_109 was taken for its old sword's fused Weapon_Spear_109 and deleted, so the
    // stand-in held nothing. Never deleted: one in an EquipmentUser, or of a name a
    // co-op Link's or this Link's gear has.
    char nm[48];
    coop_actor_name(a, nm, sizeof nm);
    for (int k = 0; k < 3; k++) if (nm[0] && !strcmp(nm, my_gear[k])) return 1;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < 3; k++)
            if (slots[i].actor && nm[0] && (!strcmp(nm, slots[i].gear_want[k]) || !strcmp(nm, slots[i].gear_have[k]))) return 1;
    uint64_t holders[1 + COOP_MAX_PLAYERS];
    int nh = 0;
    holders[nh++] = coop_player_actor();
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) if (slots[i].actor && slots[i].state == LIVE) holders[nh++] = slots[i].actor;
    for (int h = 0; h < nh; h++) {
        uint64_t eq = coop_eq_of_actor(holders[h]);
        for (int k = 0; eq && k < 3; k++) {
            uint64_t it = coop_eq_item(eq, k);
            float p[3];
            if (!it || !coop_rd(it + COOP_ACTOR_POS, p, 12)) continue;
            float dx = p[0] - q[0], dy = p[1] - q[1], dz = p[2] - q[2];
            if (dx * dx + dy * dy + dz * dz < 0.6f * 0.6f) return 1;
        }
    }
    return 0;
}
// (a stand-in's old gear and its material are made at run time: reason 3)
static void delete_old_item(Cpu *c, int i) {
    FuseFind ff = {.name = old_items[i].fuse, .item = old_items[i].actor};
    int have = old_items[i].fuse[0] && coop_rd(old_items[i].actor + COOP_ACTOR_POS, ff.at, 12);
    if (have) {
        coop_actors_all(fuse_find_fn, &ff);
    }
    coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, old_items[i].actor, COOP_DELETE_REASON, 0, 0);
    dkilled_put(old_items[i].actor);   // (this code's own delete: no destroy notice for it)
    for (int k = 0; k < ff.n; k++) {
        if (fuse_on_held(ff.found[k])) continue;   // (gear of a Link, or of a name a Link's gear has)
        coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, ff.found[k], COOP_DELETE_REASON, 0, 0);
        dkilled_put(ff.found[k]);
        rt_log("coop: proxy: its old %s's fused %s is deleted with it", old_items[i].name, old_items[i].fuse);
    }
}
// A stand-in's weapon, bow or shield lost in this game while its owner holds its own. Paired on the audits' wall time,
// the eleventh survey's two Bokoblin runs lost four stand-in items as their owners' own broke (the owner's break, in
// the same second, as the gear follow should), and two with the owner's still whole: in Bokoblin B's stand-in of player
// 1 lost its shield at t 5338 and player 1 kept its own to the end; in Bokoblin_Bone A's stand-in of player 2 lost its
// shield 2 s before player 2's broke. Both were the wooden Weapon_Shield_004 burned up in this game: B's grass fire
// under the stand-in, and the owner's flame the element sync puts on its stand-in [read: both games' logs and audits;
// coop_elem.c comp_hook says more]. No reaction reaches a stand-in's held item now (coop_standin_item). The gear follow
// gives an item only when its owner's gear changes, so one lost anyway stays lost: it is made again, logged, as a
// safety net (the six-tick loop).
// The weapon, bow and shield each stand-in held at its last tick, for the element sync (coop_elem.c comp_hook: no
// reaction into them, so a stand-in's wooden shield does not burn up in this game). An entry more than 2 frames old
// counts for nothing: a stand-in gone, or its item, leaves its address to whatever is made there next.
static struct { _Atomic uint64_t actor; _Atomic uint32_t frame; } standin_items[COOP_MAX_PLAYERS][3];
// The weapon (k 0), bow (1) or shield (2) a Player's EquipmentUser holds, 0 none (eq_item: by the game's own test of a
// row): for the element sync, which states this game's Link's and shows each stand-in's (coop_elem.c links_phase0).
uint64_t coop_link_held(uint64_t actor, int k) { return actor && k >= 0 && k < 3 ? coop_eq_item(coop_eq_field(actor), k) : 0; }
int coop_standin_item(uint64_t actor) {
    if (!actor) return 0;
    uint32_t now = coop_sess_frame_no();
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < 3; k++)
            if (atomic_load_explicit(&standin_items[i][k].actor, memory_order_relaxed) == actor &&
                now - atomic_load_explicit(&standin_items[i][k].frame, memory_order_relaxed) <= 2)
                return 1;
    return 0;
}
// give_gear on a co-op Link, and its weapon, bow or shield as it was before watched as an old item (deleted once out
// of its gear, never sent meanwhile). Each item made again (taken out, put away, its gear fixed) is a new actor; the
// one before stayed in the world, the prop sync sent it, and the other player had swords, shields and fused parts
// lying about them.
static void regive_gear(Cpu *c, uint64_t eq, int k, const char *name, int dye, int out_want, uint8_t st[0x60], const char *fuse,
                        uint8_t att_st[0x60]) {
    uint64_t old = k <= 2 ? coop_eq_item(eq, k) : 0;
    give_gear(c, eq, k, name, dye, out_want, st, fuse, att_st);
    // (the create's new item takes the slot later: the old one is watched until it is out of the gear, and kept while
    // it is held; an emptied slot's is let go of after 2 s even if still held, as before)
    if (old) watch_old_item(eq, k, old, name[0] != 0);
    old_item_fuse[0] = 0, old_item_now = 0;   // (none taken: not left for another item)
}
// An item of a co-op Link taken out or put away the game's way (TotK Online's, read for behaviour only): its
// EquipmentUser's setEquipmentInHand (eq, row) and removeEquipmentInHand (eq, row, 0), rows 0 weapon, 3 bow, 4 shield
// (1.4.3 main+0x4f5700 and main+0x4f5194: tools/coop/xver_match.py from 1.2.1 0x68370c and 0x65aaf8; both work on
// the in-hand bytes at eq+0x4620). On our co-op Link, a Player whose own update
// runs in bursts (a swing), the sword then sat on its back in 3 of 5 frames of a swing test against 1 of 5 made again
// (2026-11-07); TotK Online's stand-in has no AI and replays its owner's animation clips, which this needs as well.
int old_item(uint64_t a) {
    uint32_t oid = 0;
    for (int i = 0; i < OLD_N; i++)
        if (a && old_items[i].actor == a && old_items[i].until >= obj_tick() && coop_rd(a + OLD_ITEM_ID, &oid, 4) && oid == old_items[i].id) return 1;
    return 0;
}
static void old_items_tick(Cpu *c) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) if (slots[i].source == SRC_NET && slots[i].state != FREE) owner_load_watch(&slots[i]);
    for (int i = 0; i < OLD_N; i++) {
        if (!old_items[i].actor) continue;
        // Its fused material come loose while it is watched (emptying a slot knocked a stand-in's horn off its spear,
        // and the horn lay there and was sent as a world object: A play session, 2026-11-08): deleted, within 1.5 m
        // of the item, unless it is on an item a co-op Link holds now. Checked every 10 ticks.
        if (old_items[i].fuse[0] && obj_tick() % 10 == 0) {
            FuseFind ff = {.name = old_items[i].fuse, .item = old_items[i].actor};
            if (coop_rd(old_items[i].actor + COOP_ACTOR_POS, ff.at, 12)) {
                ff.r2 = 1.5f * 1.5f;
                coop_actors_all(fuse_find_fn, &ff);
                for (int k = 0; k < ff.n; k++) {
                    if (fuse_on_held(ff.found[k])) continue;
                    coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, ff.found[k], COOP_DELETE_REASON, 0, 0);
                    dkilled_put(ff.found[k]);
                    rt_log("coop: proxy: the %s come off its old %s is deleted", old_items[i].fuse, old_items[i].name);
                }
            }
        }
        // (gone, or another actor in its memory: forgotten, not deleted; code review, 2026-11-06)
        // ... or a new item of the same name made at its freed address (switching weapons fast: the stand-in's new
        // stick was taken for the old one and deleted in its hand, with the breaking effect; a play session,
        // 2026-11-08): its own id differs
        uint32_t oid = 0;
        if (!actor_is(old_items[i].actor, old_items[i].name) || !coop_rd(old_items[i].actor + OLD_ITEM_ID, &oid, 4) || oid != old_items[i].id) {
            old_items[i].actor = 0;
            continue;
        }
        if (old_items[i].until < obj_tick()) {   // watched 30 s: deleted unless still held (sent as a world object else)
            if (coop_eq_item(old_items[i].eq, old_items[i].k) != old_items[i].actor) {
                rt_log("coop: proxy: its old %s, unheld 30 s on, is deleted", old_items[i].name);
                delete_old_item(c, i);
            }
            old_items[i].actor = 0;
            continue;
        }
        // Still the proxy's: making its gear again with no item does not take it (load_3rd.txt: four tries, the
        // shield stayed in hand). After a second (60 ticks) it is deleted all the same, as a broken weapon is, and the
        // gear lets go; at once when its owner's slot went to none outside a save load (old_item_now, since set back).
        uint64_t cur = coop_eq_item(old_items[i].eq, old_items[i].k);
        int held = cur == old_items[i].actor;
        if (held && (old_items[i].remade || obj_tick() - old_items[i].since < 60)) continue;
        // One made again: deleted only once another item holds its slot. Out of the gear alone, it was deleted while
        // the slot was between items, and the co-op Link drew an empty hand.
        if (old_items[i].remade && !cur) continue;
        char nm[48];
        rt_log("coop: proxy: its old %s, %s, is deleted", coop_actor_name(old_items[i].actor, nm, sizeof nm), held ? "still in its gear" : "out of its gear");
        delete_old_item(c, i);
        old_items[i].actor = 0;
    }
}
// ---- (record, the sync audit: audit_tick) A Link's attack effects as each game shows them. The actors the Player's
// own Shooter makes for its attacks and special moves (research players/P1 section 1): PlayerBeam (the Master Sword's
// beam), PlayerAttackGrave (the Earthwake Technique's shockwave), PlayerShockWave, PurificationWave*, and the
// Expand*Field_Player fields. Pooled: awake (state 4) while they act, asleep (6) after. Each time one wakes (awake
// now, not awake in the scan before) it is noted once: as this Link's when it is within 6 m of this Link and no nearer
// a stand-in (and neither a copy nor a grave shot here for a stand-in), else as shown about each stand-in within 6 m
// of it (a copy made here of another game's, or one the stand-in made). The audit compares the two games' notes: an owner's attack effect with nothing
// of that name about its stand-in in the other game within 1 s is a difference the tester sees (PLAN.md step 4a item
// 5; the Earthwake shockwave stopped showing on the stand-in and neither report said so).
static int audit_rec;   // audit_tick is writing (TOTK_COOP_AUDIT, or TOTK_COOP_DEBUG=1)
int players_audit_on(void) { return audit_rec; }
// Whether this Link's own hands hold actor a: a material held from the inventory ("Hold") or let go from it. The hands
// never hold the material: the lift at once (main+0x1ba75d0) is given the resident CarryBox (or ThrowBox), so this
// Link's Lifter ([[Link+0x228]+0x308]) in phase 2 (lifting) or 3 (holding) names the box at its ActorRef +0xc8 (ref
// +8: [ref+0x40] the actor, [ref+0x48] the serial at +0x10). The materials are ordinary actors that the box's
// DynamicActorContainer ([[box+0x228]+0x200]) makes when they are chosen and keeps in its entry list (+0x40 count,
// +0x48 the array; an entry: +0x34 state, 0 free [read], 2 made [guess: so not tested beyond 0]; +8 an ActorLink, [+0x10] its reference object with [+0x40] the
// actor and [+0x48] the id, +0x18 the id, byte +0x1c 0 and byte +0x1d set), and release when thrown or dropped
// (main+0x1b599ac) (research notes hold-throw-path.md, 2026-11-23 [read]). A material in the list of the box this
// Link's hands hold is this Link's: taken as its made object while held, it stays one when thrown or dropped. Before
// this, only an Ultrahand grab (coop_held_here) made an object this Link's: a BombFruit held and thrown by hand was
// never sent, and no other game had a copy of it to set off (the lead, 2026-11-23). Materials put away again are
// deleted (reason 0, no death), so their copies are only let go.
// Where its held actor's reference is: the reference object at lifter +0xd8, its id at +0xe0, as main+0x43da30 reads them
// from lifter +0xc8 and coop_enemy_carry.c lifted_by does. (Both were read 8 lower until 2026-12-01, so this never found
// anything: no kept record has the line below.)
uint64_t link_lifts(void) {   // what this Link's hands lift or hold, 0 none
    uint64_t me = coop_player_actor(), comps = coop_actor_comps(me), lifter = comps ? coop_rd_ptr(comps + 0x308) : 0;
    int32_t ph = 0, serial = -1, have = 0;
    if (!lifter || !coop_rd(lifter + 0x98, &ph, 4) || ph < 2 || ph > 3) return 0;
    uint64_t ref = coop_rd_ptr(lifter + 0xd8);
    if (!ref || !coop_rd(lifter + 0xe0, &serial, 4) || serial == -1 || !coop_rd(ref + 0x48, &have, 4) || have != serial) return 0;
    return coop_rd_ptr(ref + 0x40);
}
int coop_link_lift_holds(uint64_t a) {
    uint64_t box = link_lifts();
    int32_t n = 0;
    if (!a || !box) return 0;
    if (box == a) return 1;   // (a barrel or a rock: lifted itself, in no box)
    uint64_t bc = coop_actor_comps(box), dac = bc ? coop_rd_ptr(bc + 0x200) : 0;
    uint64_t arr = dac ? coop_rd_ptr(dac + 0x48) : 0;
    if (!arr || coop_rd_ptr(dac + 0x18) != box || !coop_rd(dac + 0x40, &n, 4) || n <= 0 || n > 64) return 0;
    for (int i = 0; i < n; i++) {
        uint64_t e = coop_rd_ptr(arr + 8 * (uint64_t)i), r = e ? coop_rd_ptr(e + 0x10) : 0;
        int32_t st = 0, id = -1, rid = 0;
        uint8_t f[2] = {1, 0};
        if (!r || !coop_rd(e + 0x34, &st, 4) || !st || !coop_rd(e + 0x18, &id, 4) || id == -1 || !coop_rd(e + 0x1c, f, 2) || f[0] || !f[1] ||
            !coop_rd(r + 0x48, &rid, 4) || rid != id || coop_rd_ptr(r + 0x40) != a) continue;
        static int said;
        char nm[48], bn[48];
        if (said++ < 10) rt_log("coop: this Link's hands hold %s %llx (in %s's list): taken as this Link's made object",
                                coop_actor_name(a, nm, sizeof nm), (unsigned long long)a, coop_actor_name(box, bn, sizeof bn));
        return 1;
    }
    return 0;
}
// A sand seal's sled this Link sits on: taken as this Link's made object, as a held thing is. The sled is its seal's holder's
// child, made by a node of the seal's utility graph (ExecuteSunazarashiGenerateSled), which no copy of the seal runs, or by
// the quest's event (JobSunazarashi), and one made in an event is left to its game: the other game had the seal alone, the
// rider in the air behind it [read: the packs and the flows]. Its copy is frozen and put at its place, as any object's.
int link_rides(uint64_t a, const char *nm) {
    return a && !strcmp(nm, "Obj_Sunazarashi_Sled") && coop_mount_link_on() == a;
}
// A name the object mirror sends as a made object (not prop_skip): coop_enemy_fx.c's one roll holds and notes only these.
int coop_players_obj_sent_name(const char *nm) { return nm && nm[0] && !prop_skip_base(nm); }
_Static_assert(8 + GLOG_MSG_N * sizeof(CoopObj) <= COOP_CTR_PAYLOAD, "a gone log message fits one reliable message");
// Another game's notice: its placed objects destroyed there go here too.
// Within m metres of the stand-in of player `from` (LIVE here), as a place another game reports about its own Link's
// surroundings must be: its notices about this game's placed objects were taken anywhere (code review, 2026-11-17).
int coop_players_near_sender(int from, const float p[3], float m) {
    NetState st;   // (the place it last reported, not its stand-in's: that lags behind a warp, or is being made again)
    uint64_t age;
    if (!coop_net_remote(from, &st, &age)) return 0;
    const float *sp = st.pos;
    float d2 = 0;
    for (int k = 0; k < 3; k++) d2 += (p[k] - sp[k]) * (p[k] - sp[k]);
    return d2 <= m * m;
}
void coop_players_follow_pose(Cpu *c, uint64_t a, const float pos[3], const float rot[9]) {
    float q[4];
    mat_quat(rot, q);
    set_driven(a);
    force_to(c, a, pos, q);
}
// This Link's fused materials, from each item's own link to its attachment (gear_attachment). A name the link gives is
// taken at once. With none, the name a create gave stands for a second (its attachment is still being made); another
// item in the slot that no create made, or a fusion broken or taken off, is none.
static uint64_t my_shield_fused;   // the actor fused to this Link's shield, 0 none
void fuse_names(uint64_t eq) {
    static uint64_t was[3];
    static uint32_t was_gen[3], was_seq[3];
    static int since[3];       // (when its attachment was last seen, or its item came or was asked for)
    static int made_at[3];     // (when a create was last seen)
    for (int k = 0; k < 3; k++) {
        uint64_t w = coop_eq_item(eq, k), a = coop_gear_attachment(w);
        char nm[48];
        int gone = 0;
        if (k == 2) my_shield_fused = a;
        uint32_t seq = atomic_load(&my_fuse_seq[k]);
        if (seq != was_seq[k]) was_seq[k] = seq, made_at[k] = since[k] = obj_tick();
        if (!w) continue;
        if (w != was[k] || coop_actor_id(w) != was_gen[k]) {
            gone = !made_at[k] || obj_tick() - made_at[k] > 120;   // (picked up: no create named its material, the name is the item's before it)
            was[k] = w, was_gen[k] = coop_actor_id(w), since[k] = obj_tick();
        }
        if (a && coop_actor_name(a, nm, sizeof nm)[0]) {
            since[k] = obj_tick();
            if (strncmp(nm, my_fuse[k], sizeof my_fuse[k] - 1)) {
                snprintf(my_fuse[k], sizeof my_fuse[k], "%.*s", (int)sizeof my_fuse[k] - 1, nm);
                rt_log("coop: my gear slot %d (%s) has %s fused to it", coop_gear_slot[k], my_gear[k], nm);
            }
        } else if (my_fuse[k][0] && (gone || obj_tick() - since[k] > 60)) {
            rt_log("coop: my gear slot %d (%s) has nothing fused to it any more (was %s)", coop_gear_slot[k], my_gear[k], my_fuse[k]);
            my_fuse[k][0] = 0;
        }
    }
}
// ---- A Link's fused Zonai device, on or off ----------------------------------------------------------------------------
// A Zonai device fused to a Link's weapon or shield is switched by that Link's game (a swing, a raised shield). Its on state
// goes with the states (NetState.flags bits 20, 21), read as a build's is (coop_ctn.c part_on). On the stand-in's own device
// it is put by the message a holder's node switches its fused device with (coop_ctn_dev_switch_from, as a captain
// construct's copy: coop_enemy_copy.c "A captain's device"), for the kinds whose work while fused is read to act on nothing:
// - the light: its node ExecuteFlashLightAI (main+0x23096e8) takes IsWorking and a distance its own ray read, and writes
//   two values of its own actor's blackboard and a flag of its own; it has no inert test, so it works while fused;
// - the hover stone: ExecuteFloatingStoneMotion (main+0x230a3fc) sets no velocity while its attachment state is 4
//   (main+0x230a498), and the servos, its own (main+0x230a53c) and ExecuteFloatingStoneControl's (main+0x2309b88), only
//   write a pose of the node's once their inert test says yes (main+0x230aa84, main+0x230a054).
// Read are these nodes; what the one that holds a fused device makes of it being on is not.
// That either shows on a stand-in is a guess (the same device, in the same state, shows on this Link). Which kinds are
// shown is coop_ent_fuse.c coop_fuse_dev_shown (entity-sync.md "A fused device on the stand-in").
// Whatever is on charges nobody here (coop_ent_hooks.c, coop_fuse_standin_dev).
int coop_fuse_standin_dev(uint64_t a) {   // (any thread) fused to what a stand-in holds
    if (!a || att_state(a) != 4) return 0;
    uint64_t w = coop_link_actor(att_comp(a) + 0x2f0);
    return w && coop_standin_item(w);
}
int coop_fuse_shown_att(uint64_t a) { return coop_fuse_standin_dev(a) && !fuse_is_set_off(a); }
// ---- What a stand-in's fused material gives off -----------------------------------------------------------------------
// A ruby's heat, a frost gem's cold, a device's flame: the owner's acts in its owner's game, which states what it did to a
// shared thing. The stand-in's is for the eye. While coop_fuse_shown_att says so (fused to what a stand-in holds, and not
// set off here on its owner's word, whose blast is every game's):
// - no reaction of this world's reaches it, and none of its own reaches anything, this Link too (coop_elem.c FN_REACT,
//   held); it heats, wets or blows on no ground (FN_CONTACT); lightning aimed at it is its player's (strike_theirs);
// - it does not break or go off by this world: a death request of kind 1, 8 or 16 is refused (coop_life.c);
// - its Shooter has nothing to shoot (coop_life.c, main+0x1bf8df4, which the beam's and the cannon's shots go through);
// - a contact it made itself, or a shot of its own did, is taken out of whatever it struck (coop_contact.c). A blow whose
//   attacker is the stand-in is left to the rules of the stand-in's blows.
int coop_fuse_held_shot(uint64_t a) {   // (any thread) a shot of it, by the projectile's link to its shooter (as coop_ctn_emitter_of_followed)
    for (int hop = 0; a && hop < 2; hop++) {
        uint64_t t = coop_actor_comps(a), sb = t ? coop_rd_ptr(t + 0x440) : 0;
        a = sb ? coop_link_actor(sb + 0x70) : 0;
        if (a && coop_fuse_shown_att(a)) return 1;
    }
    return 0;
}
static void fuse_dev_show(Cpu *c, Slot *s, uint64_t eq) {
    for (int k = 0; k < 2; k++) {
        uint64_t d = coop_gear_attachment(coop_eq_item(eq, k * 2));
        char nm[48], why[200] = "";
        int want = s->dev_on_want >> k & 1;
        int show = 0;
        if (d) {
            coop_actor_name(d, nm, sizeof nm);
            show = coop_fuse_dev_shown(nm);
        }
        if (!show) { s->dev[k].d = 0; continue; }
        if (s->dev[k].d != d || s->dev[k].gen != coop_actor_id(d) || s->dev[k].want != want)
            s->dev[k].d = d, s->dev[k].gen = coop_actor_id(d), s->dev[k].want = want, s->dev[k].tries = 0, s->dev[k].at = obj_tick() - 15;
        if (coop_ctn_dev_on(d) == want || s->dev[k].tries >= 6 || obj_tick() - s->dev[k].at < 15) continue;
        s->dev[k].tries++, s->dev[k].at = obj_tick();
        coop_ctn_dev_switch_from(c, s->actor, d, want, why, sizeof why);
        static int said;
        if (said++ < 40) rt_log("coop: fuse: slot %d: its %s's fused %s asked %s, as its owner's (try %d; %s)", slot_index(s), k ? "shield" : "weapon", nm, want ? "on" : "off", s->dev[k].tries, why);
    }
}
// Test (TOTK_COOP_TEST_CHEST=1, both games on the 100% save; chest_a_3rd.txt / chest_b_3rd.txt): at 21 s this Link
// is put on the flat ground the fan test uses (player 1 at x 31.5, the other 3 m along x), facing +z; at 22 s a chest
// (TBox_Field_Iron) of this game's own is made 1.2 m in front of it. The scripts open it (player 1 at 25 s, player 2
// at 30 s) and walk at 36 s; every 30 ticks from 24 s to 42 s this Link's place is logged. For the input freeze when
// player 2 opened a chest.
static void chest_test(Cpu *c, uint64_t me) {
    static int on = -1, stage;
    static _Alignas(16) uint8_t handle[0x40], link[0x40];
    if (on < 0) on = cfg_get("TOTK_COOP_TEST_CHEST") != NULL;
    if (!on) return;
    double now = frame_step_world_us() / 1e6;
    float x = coop_net_id() == 1 ? 31.5f : 34.5f;
    if (stage == 0 && now > 21) {
        float m[12] = {1, 0, 0, x, 0, 1, 0, 1514.8f, 0, 0, 1, 1510.2f};
        coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)m, 0, 0);
        stage = 1;
    }
    if (stage == 1 && now > 22) {
        float at[3] = {x, 1514.9f, 1511.4f}, rot[9] = {-1, 0, 0, 0, 1, 0, 0, 0, -1};   // its front to the Link
        stage = coop_request_create(c, "TBox_Field_Iron", at, rot, handle) ? 2 : 9;
        rt_log("coop: test: chest: asked for at %.2f %.2f %.2f (%d)", at[0], at[1], at[2], stage);
    }
    if (stage == 2 && coop_handle_status(handle) == 3) {
        uint64_t ref, a = coop_claim(c, handle, link, &ref);
        stage = 3;
        rt_log("coop: test: chest: here (%llx)", (unsigned long long)a);
    }
    static int t;
    float p[3];
    if (now < 24 || now > 42 || ++t % 30 || !coop_rd(me + COOP_ACTOR_POS, p, 12)) return;
    rt_log("coop: test: chest %.2f s: this Link at %.2f %.2f %.2f", now, p[0], p[1], p[2]);
}
// Test (TOTK_COOP_TEST_LINKHIT=1): the hit record in each Link's damage component ([actor+0x228]+0x2f8, +0x1a0..;
static void link_hit_test(uint64_t me) {
    static int on = -1;
    if (on < 0) on = cfg_get("TOTK_COOP_TEST_LINKHIT") != NULL;
    if (!on) return;
    static uint32_t last[COOP_MAX_PLAYERS + 1];
    static int said;
    for (int i = 0; i <= COOP_MAX_PLAYERS && said < 60; i++) {
        uint64_t a = i == COOP_MAX_PLAYERS ? me : slots[i].actor;
        if (!a || (i < COOP_MAX_PLAYERS && slots[i].state != LIVE)) continue;
        uint64_t dc = coop_rd_ptr(coop_actor_comps(a) + 0x2f8);
        uint32_t w[0x60 / 4];
        if (!dc || !coop_rd(dc + 0x1a0, w, sizeof w)) continue;
        uint32_t stt = w[1];
        if (i == COOP_MAX_PLAYERS) {   // this Link: its whole damage component frame to frame, what a real hit changes
            static uint32_t prev[0x2000 / 4], cur[0x2000 / 4];
            static int have, shown;
            if (coop_rd(dc, cur, sizeof cur)) {
                if (have && stt && stt != last[i] && shown++ < 4) {
                    char line[1600];
                    int m = 0;
                    for (int k = 0; k < 0x2000 / 4 && m < 1500; k++)
                        if (cur[k] != prev[k] && (k * 4 < 0x1a0 || k * 4 >= 0x300))
                            m += snprintf(line + m, sizeof line - m, " +%#x:%x>%x", k * 4, prev[k], cur[k]);
                    line[m] = 0;
                    rt_log("coop: test: linkhit this Link's damage component outside the record:%s", m ? line : " nothing");
                }
                memcpy(prev, cur, sizeof cur), have = 1;
            }
        }
        if (stt && stt != last[i]) {
            float pw, hp[3];
            memcpy(&pw, &w[0x3c / 4], 4), memcpy(hp, &w[0x5c / 4], 12);
            rt_log("coop: test: linkhit %s at %.3f s: state %u, attacker id %u, flags %#x, type %u, power %u (%.2f), place %.2f %.2f %.2f; life %d",
                   i == COOP_MAX_PLAYERS ? "this Link" : "a co-op Link", frame_step_world_us() / 1e6, stt, w[0x28 / 4], w[0x30 / 4], w[0x38 / 4],
                   w[0x3c / 4], pw, hp[0], hp[1], hp[2], coop_life_of(a));
            {   // what hit: the damage component's second reference (+0xb8), the weapon or the projectile
                uint64_t r2 = coop_rd_ptr(dc + 0xb8), a2 = r2 ? coop_rd_ptr(r2 + 0x40) : 0;
                char n2[48] = "";
                rt_log("coop: test: linkhit by %s", a2 ? coop_actor_name(a2, n2, sizeof n2) : "nothing named");
            }
            said++;
            if (said <= 6) {   // the whole record, and where the attacker's id and reference are on the attacker
                uint32_t r[0x160 / 4];
                if (coop_rd(dc + 0x1a0, r, sizeof r)) {
                    char line[1400];
                    int m = 0;
                    for (int k = 0; k < 0x160 / 4; k++) m += snprintf(line + m, sizeof line - m, "%s%x", k % 8 ? " " : " |", r[k]);
                    rt_log("coop: test: linkhit record:%s", line);
                    uint64_t ref;
                    memcpy(&ref, &r[0x20 / 4], 8);
                    uint64_t ra = coop_rd_ptr(ref + 0x40);   // a reference object's actor (+0x40) and id (+0x48), as Player#2's
                    uint32_t rid = 0;
                    coop_rd(ref + 0x48, &rid, 4);
                    char an[48] = "";
                    if (ra) coop_actor_name(ra, an, sizeof an);
                    rt_log("coop: test: linkhit attacker reference %llx: actor %llx '%s', id %u", (unsigned long long)ref, (unsigned long long)ra, an, rid);
                }
            }
        }
        last[i] = stt;
    }
}
// Where a slot's owner stands, here, when it rides an object: this game's own one (an object this game sends: made
// here, or a placed one it moves) or its copy of a third player's, its place now, and the owner's offset in its
// frame. Seen from the owner of a glider moved 1 m/s, the rider was 0.1 m behind where it stood in its own game
// (the state's delay); faster, more (ride test, 2026-11-05).
static float ride_frame_s = 1 / 60.0f;   // the last frame's length on the world clock (ride_carry, once a frame)
// (the stand-in's body has the ridden entity's velocity too, snap_velocity)
static int ride_place(const Slot *s, float out[3]) {
    if (coop_mount_place(s->net_id, out)) return 1;   // on this game's copy of a horse (coop_mount.c)
    if (s->ride_owner == COOP_RIDE_DRAGON) {   // on a body of this game's sky dragon (coop_dragon.c)
        float bp[3], br[9];
        if (!coop_dragon_body_pose(s->ride_id, bp, br)) return 0;
        for (int i = 0; i < 3; i++) out[i] = bp[i] + br[i * 3 + 0] * s->ride_off[0] + br[i * 3 + 1] * s->ride_off[1] + br[i * 3 + 2] * s->ride_off[2];
        return 1;
    }
    uint64_t a = s->ride_actor;
    float p[3], r[9];
    if (!s->ride_owner || s->ride_owner == COOP_RIDE_MOUNT || !s->ride_id || !a) return 0;
    int32_t st = 0;
    if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_actor_gen_is(a, s->ride_gen) ||
        !coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, r, 36)) return 0;   // (the same actor still: finding 8)
    for (int i = 0; i < 3; i++) out[i] = p[i] + r[i * 3 + 0] * s->ride_off[0] + r[i * 3 + 1] * s->ride_off[1] + r[i * 3 + 2] * s->ride_off[2];
    if (s->ride_owner == COOP_RIDE_LIFT) {   // (this game's lift where it is at the owner's place; else its owner's world place: coop_story.c)
        return coop_lift_ride_ok((int)(s - slots), s->ride_id, out, s->want_pos);
    }
    // An entity's place read here is the last physics step's: the stand-in is placed before this frame's step moves
    // the part, and showed one frame of the part's travel behind it. On a platform lifted by rockets (a play session,
    // 2026-11-14) the rider's own game had its Link 0.52 m above the stone's origin at every speed; the other game
    // had the stand-in at 0.47 m at 4 m/s, 0.32 at 12, 0.15 at 24: a sixtieth of a second of the speed, to the knees
    // in the stone. So the part's velocity (its main body's, +0xf8) for one frame is added.
    {
        float v[3];
        uint64_t body = coop_ent_is(a) ? coop_main_body(a) : 0;
        if (body && coop_rd(body + 0xf8, v, sizeof v) && v[0] == v[0] && v[1] == v[1] && v[2] == v[2] && fabsf(v[0]) < 200 && fabsf(v[1]) < 200 && fabsf(v[2]) < 200)
            for (int i = 0; i < 3; i++) out[i] += v[i] * ride_frame_s;
    }
    return 1;
}
// For coop_ctn.c's rider weight: each co-op player's Link that rides something here, the actor it rides and where its
// stand-in stands (read from actor phase 0: the fields are single words, written by the tick)
int coop_riders(uint64_t *ridden, float (*at)[3], int max) {
    int n = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS && n < max; i++) {
        uint64_t a = slots[i].ride_actor, sa = slots[i].actor;
        int32_t st = 0;   // (the stand-in alive too: one deleted for a new character gave a point read from freed memory, finding 11)
        if (slots[i].state != LIVE || !a || !sa || !coop_rd(sa + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(sa + COOP_ACTOR_POS, at[n], 12)) continue;
        ridden[n++] = a;
    }
    return n;
}
// This game's actor of what each co-op player's Link rides (its owner's number for it, as ride_objects names it): an
// object this game sends, a part of a build (whichever game runs it), a copy of a third player's object, or a part made
// here from a record. Found on the tick (the tables are the tick's), again when the ride changes and once a second;
// ride_place reads its place where the stand-in is placed. (The build parts were found only when the rider rode a third
// player's object, which two players never do: plan 43, note 18.)
static void ride_resolve(void) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = &slots[i];
        if (s->state != LIVE || s->source != SRC_NET || !s->ride_owner || s->ride_owner == COOP_RIDE_MOUNT || s->ride_owner == COOP_RIDE_DRAGON || !s->ride_id) {
            s->ride_actor = 0;   // (a dragon's body is found by ride_place itself: coop_dragon.c)
            continue;
        }
        // (kept for a second, a miss too, unless the actor found is gone or another at its address: findings 8 and 10)
        if (s->ride_res_owner == s->ride_owner && s->ride_res_id == s->ride_id && obj_tick() - s->ride_res_tick < 30) {
            if (!s->ride_actor || (coop_actor_live(s->ride_actor) && coop_actor_gen_is(s->ride_actor, s->ride_gen))) continue;
        }
        uint64_t a = 0;
        if (s->ride_owner == COOP_RIDE_LIFT) { a = coop_lift_find(s->ride_id, s->want_pos); }   // (this game's lift: coop_story.c)
        if (s->ride_owner == coop_net_id())
            a = prop_ridden(s->ride_id);
        if (!a) {
            static uint64_t parts[512];
            int np = coop_ctn_parts_all(parts, 512);
            for (int j = 0; j < np && !a; j++) {
                int owner = 0;
                uint32_t id = 0;
                if (coop_obj_ident(parts[j], &owner, &id) && owner == s->ride_owner && id == s->ride_id) a = parts[j];
            }
        }
        if (!a && s->ride_owner != coop_net_id()) {
            Slot *o = slot_for(SRC_NET, s->ride_owner);
            if (o) a = copy_actor_of(o, s->ride_id);
        }
        if (a != s->ride_actor) {
            static int said;
            char nm[48];
            if (said++ < 20) rt_log("coop: stand-in: slot %d rides %s here (owner %d, %08x)", i, a ? coop_actor_name(a, nm, sizeof nm) : "nothing found", s->ride_owner, s->ride_id);
        }
        s->ride_gen = 0;
        if (a) coop_rd(a + 0x10, &s->ride_gen, 4);
        s->ride_actor = a, s->ride_res_owner = s->ride_owner, s->ride_res_id = s->ride_id, s->ride_res_tick = obj_tick();
    }
}
uint64_t coop_player_standin(int net_id) {   // another player's stand-in actor here, 0 none (the element sync shows that Link's fire on it)
    Slot *s = slot_for(SRC_NET, net_id);
    return s && s->state == LIVE ? s->actor : 0;
}
// The velocity another player's Link has by its states (what snap_velocity gives its stand-in's body), 0: none
int coop_player_standin_vel(int net_id, float out[3]) {
    Slot *s = slot_for(SRC_NET, net_id);
    if (!s || s->state != LIVE) return 0;
    for (int k = 0; k < 3; k++) { if (!(s->vel[k] == s->vel[k]) || fabsf(s->vel[k]) > 200) return 0; out[k] = s->vel[k]; }
    return 1;
}
// The player whose stand-in here is this actor or holds it in one of its EquipmentUser's rows (its weapon, bow, shield
// and the rest), 0 none. The element sync asks it of the actor a lightning strike is aimed at (coop_elem.c, the
// lightning section): another player's Link and what it holds are struck only in that player's own game.
int coop_standin_holds(uint64_t actor) {
    if (!actor) return 0;
    uint64_t on = att_state(actor) == 4 ? coop_link_actor(att_comp(actor) + 0x2f0) : 0;   // (fused to this: as it)
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = &slots[i];
        if (s->state != LIVE || s->source != SRC_NET || !s->actor) continue;
        if (s->actor == actor) return s->net_id;
        uint64_t eq = coop_rd_ptr(coop_actor_comps(s->actor) + 0x230);
        for (int row = 0; eq && row < 24; row++) {
            uint64_t g = coop_gear_row_actor(eq, row);
            if (g == actor || (on && g == on)) return s->net_id;
        }
    }
    return 0;
}
static void ride_carry(Cpu *c, uint64_t me) {
    // Once a frame: the tick ran twice at one world time, and the second, reading the Link where it was (a forced place
    // shows only after the game's step) and the object unmoved, put it back; it fell behind by half the object's
    // speed (per-tick ride log, 2026-11-05).
    static int64_t last_us = -1;
    int64_t now_us = frame_step_world_us();
    if (now_us == last_us) return;
    if (last_us > 0 && now_us > last_us && now_us - last_us < 100000) ride_frame_s = (now_us - last_us) / 1e6f;
    last_us = now_us;
    static uint64_t riding;
    static float last_pos[3], last_rot[9];
    RideObj objs[64];
    float p[3], r[9];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(me + COOP_ACTOR_ROT, r, 36)) return;
    {   // On a sky dragon's body: stated in that body's frame; its own body carries this Link (coop_dragon.c)
        uint32_t did = 0;
        float bp[3], br[9];
        if (coop_dragon_ride_here(&did, bp, br)) {
            float o[3] = {p[0] - bp[0], p[1] - bp[1], p[2] - bp[2]};
            for (int j = 0; j < 3; j++) ride_off_now[j] = br[0 * 3 + j] * o[0] + br[1 * 3 + j] * o[1] + br[2 * 3 + j] * o[2];
            ride_owner_now = COOP_RIDE_DRAGON, ride_id_now = did, riding = 0;
            return;
        }
    }
    {   // On a sand seal's sled this game sends (link_rides): stated in its frame, so the stand-in sits on its copy, whatever
        // the two lag (the sled's place and the Link's come in different packets); the seat itself carries this Link
        uint64_t coop_mount_link_on(void), sled = coop_mount_link_on();   // coop_mount.c
        char sn[48];
        float bp[3], br[9];
        int owner = 0;
        uint32_t id = 0;
        if (sled && link_rides(sled, coop_actor_name(sled, sn, sizeof sn)) && coop_obj_ident(sled, &owner, &id) && owner == coop_net_id() &&
            !(id & COOP_OBJ_KEYED) && coop_rd(sled + COOP_ACTOR_POS, bp, 12) && coop_rd(sled + COOP_ACTOR_ROT, br, 36)) {
            float o[3] = {p[0] - bp[0], p[1] - bp[1], p[2] - bp[2]};
            for (int j = 0; j < 3; j++) ride_off_now[j] = br[0 * 3 + j] * o[0] + br[1 * 3 + j] * o[1] + br[2 * 3 + j] * o[2];
            static int said_sled;
            if (ride_id_now != id && said_sled++ < 10) rt_log("coop: ride: this Link sits on %s %llx (number %08x): its stand-in is put on its copy", sn, (unsigned long long)sled, id);
            ride_owner_now = owner, ride_id_now = id, riding = 0;
            return;
        }
    }
    int n = ride_objects(objs, 64, p);
    static float stand_y;   // this Link's height above the object's origin, in its frame, when it stepped on
    const RideObj *on = NULL;
    float best = 1e9f;
    uint64_t sup = 0;   // (what this Link stands on, read once when a lift is near: coop_story.c "Lifts")
    int sup_read = 0;
    // What it rides stays while it is still on it; else the nearest it is on (the first in the list was taken: with
    // a build's reach several parts answer, and the list's order is the registry's).
    for (int i = 0; i < n; i++) {
        float dx = p[0] - objs[i].pos[0], dy = p[1] - objs[i].pos[1], dz = p[2] - objs[i].pos[2];
        // on it: above its origin; once riding, down to 0.5 m below the boarding height too (it sinks in)
        float lo = objs[i].actor == riding ? stand_y - 0.5f : 0;
        if (dx * dx + dz * dz >= objs[i].reach * objs[i].reach || dy <= lo || dy >= objs[i].top) continue;
        if (objs[i].actor == riding) { on = &objs[i]; break; }
        if (objs[i].owner == COOP_RIDE_LIFT) {   // (a lift only when it is what this Link stands on, by its floor contact)
            if (!sup_read) sup = en_support_any(), sup_read = 1;
            coop_lift_contact(sup == objs[i].actor);
            if (sup != objs[i].actor) continue;
        }
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < best) best = d2, on = &objs[i];
    }
    // (the lines: every change, six a second at most, the rest counted: a cap of 40 for the session was used up
    // minutes before the moment that was looked for)
    static int64_t said_us;
    static int said_n, said_skipped;
    char lab[96];
    if (now_us - said_us > 1000000) {
        if (said_skipped) rt_log("coop: ride: %d more changes in that second", said_skipped);
        said_us = now_us, said_n = said_skipped = 0;
    }
    if (!on) {
        if (riding) { if (said_n < 6) said_n++, rt_log("coop: ride: off %llx", (unsigned long long)riding); else said_skipped++; }
        riding = 0, ride_owner_now = 0, ride_id_now = 0;
        return;
    }
    if (on->actor != riding) {   // stepped on: carried from the next tick
        float off[3] = {p[0] - on->pos[0], p[1] - on->pos[1], p[2] - on->pos[2]};
        stand_y = on->rot[1] * off[0] + on->rot[4] * off[1] + on->rot[7] * off[2];   // local y (rows rotate local to world)
        if (said_n < 6)
            said_n++, rt_log("coop: ride: on %llx %s, %.2f m above it, %.2f m across (reach %.1f m%s)", (unsigned long long)on->actor,
                             coop_ent_label(on->actor, lab, sizeof lab), stand_y, sqrtf(off[0] * off[0] + off[2] * off[2]), on->reach,
                             on->native ? "; its body carries this Link" : "; carried by placing");
        else said_skipped++;
        riding = on->actor;
    } else {
        // delta = R_now * R_last^T: the offset from the object's origin turns with it, the Link's facing too
        float d[9], off[3] = {p[0] - last_pos[0], p[1] - last_pos[1], p[2] - last_pos[2]}, np[3], nr[9];
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
                d[i * 3 + j] = on->rot[i * 3 + 0] * last_rot[j * 3 + 0] + on->rot[i * 3 + 1] * last_rot[j * 3 + 1] + on->rot[i * 3 + 2] * last_rot[j * 3 + 2];
        for (int i = 0; i < 3; i++) np[i] = on->pos[i] + d[i * 3 + 0] * off[0] + d[i * 3 + 1] * off[1] + d[i * 3 + 2] * off[2];
        // No height of its own: the forced place's height is not taken (the Link's own physics keeps its up and
        // down; it went on falling while the forced height stayed), and holding it at its boarding height only
        // jolted it now and then (it bobbed 0.25 m twice a second, the tester: "jiggles heavily"). The copy's body, moved
        // by speed, holds it up.
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) nr[i * 3 + j] = d[i * 3 + 0] * r[0 * 3 + j] + d[i * 3 + 1] * r[1 * 3 + j] + d[i * 3 + 2] * r[2 * 3 + j];
        float mv = (np[0] - p[0]) * (np[0] - p[0]) + (np[1] - p[1]) * (np[1] - p[1]) + (np[2] - p[2]) * (np[2] - p[2]);
        if (mv > 1e-6f && !on->native) {
            float m[12];
            for (int i = 0; i < 3; i++) {
                for (int j = 0; j < 3; j++) m[i * 4 + j] = nr[i * 3 + j];
                m[i * 4 + 3] = np[i];
            }
            coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)m, 0, 0);
        }
    }
    memcpy(last_pos, on->pos, 12), memcpy(last_rot, on->rot, 36);
    {   // for the state out: the Link in the object's frame (from this tick's place, as the owner sent the object)
        float q[3], o[3];
        if (coop_rd(me + COOP_ACTOR_POS, q, 12)) {
            for (int i = 0; i < 3; i++) o[i] = q[i] - on->pos[i];
            for (int j = 0; j < 3; j++) ride_off_now[j] = on->rot[0 * 3 + j] * o[0] + on->rot[1 * 3 + j] * o[1] + on->rot[2 * 3 + j] * o[2];
            ride_owner_now = on->owner, ride_id_now = on->id;
        }
    }
}
// Test (TOTK_COOP_TEST_ZONAI=<actor name>, one game, tools/coop/zonai_hit_3rd.txt): what turns a Zonai device on.
// At 21 s this Link is turned to face +x, at 22 s the device is made 1.1 m in front of it; its first 0x3000 bytes are kept at 24 s (before the hits
// at 25 s), at 28 s (on) and at 45 s (off again, if it stopped); each word that is one thing before, another while
// on and the first again after (or that only changed on) is logged, with the device's place every 30 ticks.
static void zonai_test(Cpu *c, uint64_t me) {
    static const char *name;
    static int stage;
    static _Alignas(16) uint8_t handle[0x40], link[0x40];
    static uint64_t dev;
    static uint32_t snap[3][0x3000 / 4];
    if (!name) name = cfg_get("TOTK_COOP_TEST_ZONAI") ? cfg_get("TOTK_COOP_TEST_ZONAI") : "";
    if (!*name) return;
    double now = frame_step_world_us() / 1e6;
    float p[3], r[9];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(me + COOP_ACTOR_ROT, r, 36)) return;
    static int turned;
    if (!turned && now > 21) {   // face +x (its forward is the rotation's third column), where the stairs go on level
        float m[12] = {0, 0, 1, p[0], 0, 1, 0, p[1], -1, 0, 0, p[2]};
        coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)m, 0, 0);
        turned = 1;
        return;
    }
    if (stage == 0 && now > 22) {
        float at[3] = {p[0] + 1.1f, p[1] + 0.3f, p[2]}, rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        rt_log("coop: test: zonai: this Link faces %.2f %.2f %.2f", r[2], r[5], r[8]);
        stage = coop_request_create(c, name, at, rot, handle) ? 1 : 9;
        rt_log("coop: test: zonai: %s asked for at %.2f %.2f %.2f", name, at[0], at[1], at[2]);
    }
    if (stage == 1 && coop_handle_status(handle) == 3) {
        uint64_t ref;
        dev = coop_claim(c, handle, link, &ref);
        stage = dev ? 2 : 9;
        rt_log("coop: test: zonai: %s is %llx", name, (unsigned long long)dev);
    }
    if (!dev) return;
    static int t;
    float q[3];
    uint32_t w[8] = {0};
    if (++t % 15 == 0 && now < 50 && coop_rd(dev + COOP_ACTOR_POS, q, 12) && coop_rd(dev + 0x400, w, 32))
        rt_log("coop: test: zonai: %.2f s at %.2f %.2f %.2f, +0x400.. %x %x %x %x %x %x %x %x", now, q[0], q[1], q[2],
               w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
    int k = stage == 2 && now > 24 ? 0 : stage == 3 && now > 28 ? 1 : stage == 4 && now > 45 ? 2 : -1;
    if (k < 0) return;
    coop_rd(dev, snap[k], sizeof snap[k]);
    stage++;
    if (k == 0) return;
    int n = 0;
    for (int i = 0; i < 0x3000 / 4 && n < 120; i++) {
        uint32_t a = snap[0][i], b = snap[1][i], cc = snap[2][i];
        if (k == 1 && a != b && a < 0x10000 && b < 0x10000)
            rt_log("coop: test: zonai: on: +%#x %#x -> %#x", i * 4, a, b), n++;
        if (k == 2 && a != b && cc == a && a < 0x10000 && b < 0x10000)
            rt_log("coop: test: zonai: on and back: +%#x %#x -> %#x -> %#x", i * 4, a, b, cc), n++;
    }
    rt_log("coop: test: zonai: snapshot %d, %d words logged", k, n);
}
// An actor's gear of a synced slot kind (0 weapon, 1 bow, 2 shield), or 0 (coop_enemy_hitfx.c: a blow's source).
uint64_t coop_link_gear(uint64_t actor, int kind) { return actor ? coop_eq_item(coop_eq_of_actor(actor), kind) : 0; }
// The reference object of an actor's EquipmentUser row (0 the weapon), or 0 (coop_world.c: a stand-in's sword's
// handle in a contact it sends on).
// A row that holds no actor by the game's test of a link (gear_row_actor) gives 0, as eq_item does: a row left on a
// deleted actor would name another actor made at its address (coop_life.c's veto would keep that one off a contraption).
uint64_t coop_eq_row_ref(uint64_t actor, int row) {
    uint64_t eq = coop_rd_ptr(coop_actor_comps(actor) + 0x230);
    return eq && row >= 0 && row < 24 && coop_gear_row_actor(eq, row) ? coop_rd_ptr(eq + COOP_GEAR_TABLE + 0x18 * (uint64_t)row) : 0;
}
// The weapon an actor's EquipmentUser holds, or 0: an item of the weapon kind (eq_item) in an alive actor state (2 to
// 6; whether a stand-in's held weapon runs its own calc, which coop_world_live_now goes by, is not known). Row 0's actor alone is not enough: once the slot was emptied it still pointed at the actor it had held, and
// in the second camp play (2026-11-18) the checker's record placed a bare-handed stand-in's "weapon" 137 to 175 m
// away for two minutes (coop_check.c, the "sl" entries).
uint64_t coop_eq_weapon(uint64_t actor) {
    uint64_t w = coop_eq_item(coop_rd_ptr(coop_actor_comps(actor) + 0x230), 0);
    return w && coop_actor_live(w) ? w : 0;
}
// The reference object of the first EquipmentUser row holding a bow (gear_kind 1), or 0: a stand-in's bow, the
// weapon of an arrow hit its owner's game sends on.
// Where an item is relative to a Link, in the Link's own frame (x right, y up, z forward, as its rotation rows give
// them): world = rot * local.
static int item_local(uint64_t link, uint64_t item, float local[3]) {
    float lp[3], r[9], ip[3];
    if (!coop_rd(link + COOP_ACTOR_POS, lp, 12) || !coop_rd(link + COOP_ACTOR_ROT, r, 36) || !coop_rd(item + COOP_ACTOR_POS, ip, 12)) return 0;
    float d[3] = {ip[0] - lp[0], ip[1] - lp[1], ip[2] - lp[2]};
    for (int j = 0; j < 3; j++) local[j] = r[j] * d[0] + r[3 + j] * d[1] + r[6 + j] * d[2];
    return 1;
}
// Shield surf. The surfing Link's shield is under its feet, out of hand (surf.txt: 0.14 m up in the Link's frame,
// against 1.2 m on its back; main+0x3e322c says not in hand), and the frozen proxy kept it on its back (the tester's
// session, 2026-11-05). The owner sends where its shield is whenever it is out of hand and lower than 0.5 m in its
// frame (NetState flags bit 11); the other games put the proxy's shield there each frame, after the proxy's model
// push, with the shield's own update off (shield_place, surf_shield).
static void shield_send(uint64_t me, uint64_t eq, NetState *st) {
    uint64_t sh = coop_eq_item(eq, 2);
    float l[3], r[9], sr[9], m[9];
    if (!sh || (st->flags >> (COOP_ST_HAND_SHIFT + 2) & 1) || !item_local(me, sh, l) || l[1] > 0.5f) return;
    if (!coop_rd(me + COOP_ACTOR_ROT, r, 36) || !coop_rd(sh + COOP_ACTOR_ROT, sr, 36)) return;
    for (int i = 0; i < 3; i++)   // the shield's rotation in the Link's frame: R^T S
        for (int j = 0; j < 3; j++) m[i * 3 + j] = r[0 * 3 + i] * sr[0 * 3 + j] + r[1 * 3 + i] * sr[1 * 3 + j] + r[2 * 3 + i] * sr[2 * 3 + j];
    st->flags |= COOP_ST_SHIELD_PLACED;
    static int said_ss;
    if (said_ss++ < 3) rt_log("coop: this Link's shield is out of hand under it (%.2f %.2f %.2f in its frame): sent as placed", l[0], l[1], l[2]);
    memcpy(st->shield_pos, l, 12);
    mat_quat(m, st->shield_q);
}
static void shield_place(Cpu *c, Slot *s) {
    s->shield_actor = 0;
    if (!s->shield_placed || !s->actor) return;
    uint64_t sh = coop_eq_item(coop_eq_of_actor(s->actor), 2);
    float p[3], r[9], w[9], m[12];
    if (!sh || !coop_rd(s->actor + COOP_ACTOR_POS, p, 12) || !coop_rd(s->actor + COOP_ACTOR_ROT, r, 36)) return;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) w[i * 3 + j] = r[i * 3 + 0] * s->shield_rot[0 * 3 + j] + r[i * 3 + 1] * s->shield_rot[1 * 3 + j] + r[i * 3 + 2] * s->shield_rot[2 * 3 + j];
        float t = p[i] + r[i * 3 + 0] * s->shield_local[0] + r[i * 3 + 1] * s->shield_local[1] + r[i * 3 + 2] * s->shield_local[2];
        for (int j = 0; j < 3; j++) m[i * 4 + j] = w[i * 3 + j];
        m[i * 4 + 3] = t;
    }
    float t3[3] = {m[3], m[7], m[11]};
    s->shield_actor = sh;
    memcpy((void *)(uintptr_t)(sh + COOP_ACTOR_POS), t3, 12);
    memcpy((void *)(uintptr_t)(sh + COOP_ACTOR_ROT), w, 36);
    uint64_t model = coop_rd_ptr(coop_rd_ptr(coop_actor_comps(sh) + 0x8) + 0x28);
    if (model) {
        memcpy((void *)(uintptr_t)(model + 0x1f8), m, sizeof m);
        ST8(model + 0x240, LD8(model + 0x240) | 1);
        coop_guest_call(c, MOD_MAIN_BASE + COOP_MODEL_PUSH, model, 0, 0, 0);
    }
    // its physics body too: it wrote the actor's place back to where the body was (surf.txt, 2026-11-05)
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, sh, (uint64_t)(uintptr_t)m, 0, 0);
}

static uint64_t model_of(uint64_t a) { return a ? coop_rd_ptr(coop_rd_ptr(coop_actor_comps(a) + 0x8) + 0x28) : 0; }
// Test (TOTK_COOP_TEST_FANSET=<1..9>, one game; 9: no writes, this Link faces the fan for the script's hits): which of a fan's three on/off words (found by the played dump
// test, 2026-11-05) turns it on. At 21 s this Link is put at 31.5 1514.6 1510.2 (the flat ground where the tester's fans
// stood still), at 22 s a fan (SpObj_WindGenerator_A_01) is made beside it; at 30 s the chosen word is written to
// its "on" value (1: [comp11]+0x348 |= 0x2000; 2: [comp28]+0x398 and +0x39c = 10; 3: [comp107]+0x398 = 0x40), at
// 40 s back to "off"; every 15 ticks from 24 s to 50 s all three are logged, to see whether the others follow.
// A device's on flag, as main+0x2f8b70 reads it: the actor's component 0, its +0x10 (a table of named bools): a hash
// table at +0x1c8 of {u32 name hash, u32 index}, +0x1d4 entries, probed from hash % entries; the entry 0xbcd1015f
// gives the index into the bools at +0x1a0 (+0x198 of them). Its address, or 0.
static uint64_t dev_on_flag_at(uint64_t actor, uint64_t *bb_out, uint32_t *index_out);
static uint64_t dev_on_flag(uint64_t actor) { return dev_on_flag_at(actor, NULL, NULL); }
static uint64_t dev_on_flag_at(uint64_t actor, uint64_t *bb_out, uint32_t *index_out) {
    uint64_t tbl = coop_actor_comps(actor), c0 = tbl ? coop_rd_ptr(tbl) : 0, bb = c0 ? coop_rd_ptr(c0 + 0x10) : 0;
    uint32_t n = 0, nb = 0;
    if (!bb || !coop_rd(bb + 0x1d4, &n, 4) || !n || n > 65536 || !coop_rd(bb + 0x198, &nb, 4)) return 0;
    uint64_t ht = coop_rd_ptr(bb + 0x1c8), bools = coop_rd_ptr(bb + 0x1a0);
    if (!ht || !bools) return 0;
    uint32_t start = 0xbcd1015fu % n, i = start;
    for (;;) {
        uint32_t e[2] = {0, 0};
        if (!coop_rd(ht + 8 * (uint64_t)i, e, 8) || !e[0]) return 0;
        if (e[0] == 0xbcd1015fu) {
            if (bb_out) *bb_out = bb;
            if (index_out) *index_out = e[1];
            return (int32_t)e[1] >= 0 && e[1] < nb ? bools + e[1] : 0;
        }
        i = i + 1 < n ? i + 1 : 0;
        if (i == start) return 0;
    }
}
static uint64_t fan_comp(uint64_t a, int k) { uint64_t t = coop_actor_comps(a); return t ? coop_rd_ptr(t + 8 * (uint64_t)k) : 0; }
static void fanset_test(Cpu *c, uint64_t me) {
    static int which = -1, stage;
    static _Alignas(16) uint8_t handle[0x40], link[0x40];
    static uint64_t fan;
    if (which < 0) which = cfg_get("TOTK_COOP_TEST_FANSET") ? atoi(cfg_get("TOTK_COOP_TEST_FANSET")) : 0;
    if (!which || (coop_net_on() && coop_net_id() != 1)) return;   // on a relay, only in the game that joined first
    double now = frame_step_world_us() / 1e6;
    if (stage == 0 && now > 21) {   // 9: facing -x, 1 m from where the fan will be (scripted sword hits reach it)
        float m9[12] = {0, 0, -1, 31.3f, 0, 1, 0, 1514.8f, 1, 0, 0, 1510.7f};
        float m[12] = {1, 0, 0, 31.5f, 0, 1, 0, 1514.8f, 0, 0, 1, 1510.2f};
        coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)(which == 9 ? m9 : m), 0, 0);
        stage = 1;
    }
    if (stage == 1 && now > 22) {
        float at[3] = {30.3f, 1515.0f, 1510.7f}, rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        stage = coop_request_create(c, "SpObj_WindGenerator_A_01", at, rot, handle) ? 2 : 9;
    }
    if (stage == 2 && coop_handle_status(handle) == 3) {
        uint64_t ref;
        fan = coop_claim(c, handle, link, &ref);
        stage = fan ? 3 : 9;
        rt_log("coop: test: fanset: fan %llx", (unsigned long long)fan);
    }
    // Wind probes: four BombFruits 1.5 m from the fan on each side, made at 25 s; their places are logged with the
    // rest, so the side the fan blows to shows as one that moves once it is on.
    static _Alignas(16) uint8_t ph[4][0x40], pl[4][0x40];
    static uint64_t probe[4];
    static int probe_stage;
    static const float off[4][2] = {{1.5f, 0}, {-1.5f, 0}, {0, 1.5f}, {0, -1.5f}};
    if (fan && probe_stage == 0 && now > 25 && (which == 6 || which == 7)) {
        for (int i = 0; i < 4; i++) {
            float at[3] = {30.3f + off[i][0], 1514.9f, 1510.7f + off[i][1]}, rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            coop_request_create(c, "BombFruit", at, rot, ph[i]);
        }
        probe_stage = 1;
    }
    if (probe_stage == 1) {
        int all = 1;
        for (int i = 0; i < 4; i++)
            if (!probe[i]) {
                if (coop_handle_status(ph[i]) == 3) { uint64_t ref; probe[i] = coop_claim(c, ph[i], pl[i], &ref); }
                else all = 0;
            }
        if (all) probe_stage = 2;
    }
    {
        static int tp;
        float q[4][3] = {{0}};
        if (probe_stage == 2 && ++tp % 30 == 0 && now < 50) {
            for (int i = 0; i < 4; i++) if (probe[i]) coop_rd(probe[i] + COOP_ACTOR_POS, q[i], 12);
            rt_log("coop: test: fanset: %.2f s probes +x %.2f %.2f %.2f, -x %.2f %.2f %.2f, +z %.2f %.2f %.2f, -z %.2f %.2f %.2f", now,
                   q[0][0], q[0][1], q[0][2], q[1][0], q[1][1], q[1][2], q[2][0], q[2][1], q[2][2], q[3][0], q[3][1], q[3][2]);
        }
    }
    if (!fan) return;
    uint64_t c11 = fan_comp(fan, 11), c28 = fan_comp(fan, 28), c107 = fan_comp(fan, 107);
    if (!c11 || !c28 || !c107) return;
    if (which == 9) {   // 9: no writes; the script's sword hits (fan_hits_3rd.txt, 34 s) turn it on. From 33.5 s to 35 s,
        // every frame, the words of its damage component ([actor+0x228]+0x2f8, 0x2000 bytes) that changed are logged
        // Replay: the frame the hit record appears (+0x1a4 nonzero), dc+0x1a0..+0x300 is kept; at 38 s it is written
        // into a second fan made at 22 s 1.8 m to +z (its hit position moved with it), to see whether that turns it on.
        static uint8_t rec[0x160], prev[0x160], chg[0x160 / 4];
        static int have_rec, replayed, have_prev;
        static _Alignas(16) uint8_t h2[0x40], l2[0x40];
        static uint64_t fan2;
        static int f2;
        if (f2 == 0 && !coop_net_on()) {   // alone only (the replay test)
            float at[3] = {30.3f, 1515.0f, 1512.5f}, rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            f2 = coop_request_create(c, "SpObj_WindGenerator_A_01", at, rot, h2) ? 1 : 9;
        }
        if (f2 == 1 && coop_handle_status(h2) == 3) { uint64_t ref; fan2 = coop_claim(c, h2, l2, &ref); f2 = fan2 ? 2 : 9; }
        {
            uint64_t d0 = coop_rd_ptr(coop_actor_comps(fan) + 0x2f8);
            uint32_t flag = 0;
            if (!have_rec && d0 && coop_rd(d0 + 0x1a4, &flag, 4) && flag && have_prev) {
                coop_rd(d0 + 0x1a0, rec, sizeof rec), have_rec = 1;
                int n = 0;
                for (int i = 0; i < 0x160 / 4; i++) n += chg[i] = memcmp(rec + 4 * i, prev + 4 * i, 4) != 0;
                rt_log("coop: test: fanset: hit record kept at %.3f s, %d words changed", now, n);
            } else if (!have_rec && d0 && coop_rd(d0 + 0x1a0, prev, sizeof prev)) have_prev = 1;
            uint64_t d2 = fan2 ? coop_rd_ptr(coop_actor_comps(fan2) + 0x2f8) : 0;
            if (have_rec && !replayed && now > 38 && d2) {
                float p1[3], p2[3], hp[3];
                coop_rd(fan + COOP_ACTOR_POS, p1, 12), coop_rd(fan2 + COOP_ACTOR_POS, p2, 12);
                memcpy(hp, rec + 0x5c, 12);   // dc+0x1fc: where it was hit
                for (int k = 0; k < 3; k++) hp[k] += p2[k] - p1[k];
                memcpy(rec + 0x5c, hp, 12);
                // only the words the hit changed; an address inside fan 1's damage component or actor is moved to fan 2's
                for (int i = 0; i < 0x160 / 4; i++) {
                    if (!chg[i]) continue;
                    if (i % 2 == 0 && i + 1 < 0x160 / 4 && chg[i + 1]) {   // a 64-bit word that may be such an address
                        uint64_t v;
                        memcpy(&v, rec + 4 * i, 8);
                        if (v >= d0 && v < d0 + 0x2000) v = v - d0 + d2;
                        else if (v >= fan && v < fan + 0x3000) v = v - fan + fan2;
                        memcpy(rec + 4 * i, &v, 8);
                    }
                    memcpy((void *)(uintptr_t)(d2 + 0x1a0 + 4 * i), rec + 4 * i, 4);
                }
                replayed = 1;
                rt_log("coop: test: fanset: hit record written into fan 2 at %.3f s", now);
            }
            {   // fan 2's dc words that change in the 0.5 s after the write: is the record read (cleared) at all?
                static uint32_t l2w[0x400 / 4];
                static int h2w;
                static int64_t lu;
                int64_t us2 = frame_step_world_us();
                if (d2 && now > 37.9 && now < 38.6 && us2 != lu) {
                    static uint32_t cw[0x400 / 4];
                    lu = us2;
                    if (coop_rd(d2 + 0x100, cw, sizeof cw)) {
                        int n = 0;
                        for (int i = 0; i < 0x400 / 4 && h2w && n < 40; i++)
                            if (cw[i] != l2w[i]) rt_log("coop: test: fan2dc: %.3f s dc+%#x %#x -> %#x", now, 0x100 + i * 4, l2w[i], cw[i]), n++;
                        memcpy(l2w, cw, sizeof cw), h2w = 1;
                    }
                }
            }
            static int t2;
            if (fan2 && ++t2 % 30 == 0 && now > 36 && now < 46) {
                uint64_t f = dev_on_flag(fan2), c28 = fan_comp(fan2, 28), c11 = fan_comp(fan2, 11);
                rt_log("coop: test: fanset: %.2f s fan 2 on bool %d, comp11+0x348 %#x, comp28+0x398 %u", now, f ? LD8(f) : -1,
                       c11 ? LD32(c11 + 0x348) : 0, c28 ? LD32(c28 + 0x398) : 0);
            }
        }
        static uint32_t last[0x2000 / 4];
        static int have;
        static int64_t last_us;
        int64_t us = frame_step_world_us();
        uint64_t dc = coop_rd_ptr(coop_actor_comps(fan) + 0x2f8);
        if (now > 33.5 && now < 35 && dc && us != last_us) {
            static uint32_t cur[0x2000 / 4];
            last_us = us;
            if (coop_rd(dc, cur, sizeof cur)) {
                int n = 0;
                for (int i = 0; i < 0x2000 / 4 && have && n < 80; i++)
                    if (cur[i] != last[i]) rt_log("coop: test: fanhitdc: %.3f s dc+%#x %#x -> %#x", now, i * 4, last[i], cur[i]), n++;
                memcpy(last, cur, sizeof cur), have = 1;
            }
        }
        return;
    }
    if (which == 10) {   // 10: at 30 s an arrow made 2 m from the fan (+z) and sent at it at 30 m/s: does a hit by a
        static _Alignas(16) uint8_t ah[0x40], al[0x40];   // thrown arrow turn it on? (fanstate logs it)
        static uint64_t arrow;
        static int ast, av;
        float fp[3];
        if (ast == 0 && now > 30 && coop_rd(fan + COOP_ACTOR_POS, fp, 12)) {
            float at[3] = {fp[0], fp[1] + 0.3f, fp[2] + 2.0f}, rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            ast = coop_request_create(c, "NormalArrow", at, rot, ah) ? 1 : 9;
        }
        if (ast == 1 && coop_handle_status(ah) == 3) {
            uint64_t ref;
            arrow = coop_claim(c, ah, al, &ref);
            ast = arrow ? 2 : 9;
            rt_log("coop: test: fanset: arrow %llx", (unsigned long long)arrow);
        }
        if (ast == 2 && av++ < 6) {
            uint64_t phys = coop_rd_ptr(coop_actor_comps(arrow) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
            uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
            _Alignas(16) float v[4] = {0, 0, -30, 0};
            if (body) coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)v, 0, 0);
            float q[3] = {0};
            coop_rd(arrow + COOP_ACTOR_POS, q, 12);
            rt_log("coop: test: fanset: arrow body %llx at %.2f %.2f %.2f", (unsigned long long)body, q[0], q[1], q[2]);
        }
        return;
    }
    if (which == 4) {   // 4: which code writes [comp107]+0x398 (the word the game puts back): a write watch for 1 s at 30 s
        if (stage == 3 && now > 30) coop_watch_writes = 1, coop_watch_arm(c107 + 0x398, 4), stage = 4, rt_log("coop: test: fanset: watching writes");
        else if (stage == 4 && now > 31) coop_watch_disarm(), stage = 5;
        return;
    }
    if ((stage == 3 && now > 30) || (stage == 4 && now > 40)) {
        int set_on = stage == 3;
        if (which == 1) ST32(c11 + 0x348, set_on ? LD32(c11 + 0x348) | 0x2000 : LD32(c11 + 0x348) & ~0x2000u);
        if (which == 2) ST32(c28 + 0x398, set_on ? 10 : 0), ST32(c28 + 0x39c, set_on ? 10 : 0);
        if (which == 3) ST32(c107 + 0x398, set_on ? 0x40 : 0x80);
        if (which == 7) {   // the bool as the game's setter main+0x9fb82c writes it: the value, then the change count
            uint64_t bb = 0;   // for that index (bb+0x1f0, bb+0x1e8 of them) goes up by one
            uint32_t idx = 0, nch = 0;
            uint64_t f = dev_on_flag_at(fan, &bb, &idx);
            if (f) {
                ST8(f, set_on ? 1 : 0);
                uint64_t chg = coop_rd_ptr(bb + 0x1f0);
                if (chg && coop_rd(bb + 0x1e8, &nch, 4) && idx < nch) ST8(chg + idx, (uint8_t)(LD8(chg + idx) + 1));
            }
        }
        if (which == 6) {   // the named bool main+0x2f8b70 reads (dev_on_flag)
            uint64_t f = dev_on_flag(fan);
            if (f) ST8(f, set_on ? 1 : 0);
        }
        if (which == 5) {   // [[comp107]+0x270] +0x878: main+0x2f8b70 sets the on bits from its bit 11 (on) and 21 (off)
            uint64_t o = coop_rd_ptr(c107 + 0x270);
            if (o) ST32(o + 0x878, set_on ? (LD32(o + 0x878) | 0x800) & ~0x200000u : (LD32(o + 0x878) & ~0x800u) | 0x200000);
        }
        rt_log("coop: test: fanset: %.2f s word %d set %s", now, which, set_on ? "on" : "off");
        stage++;
    }
    static int t;
    float p[3];
    if (++t % 15 == 0 && now > 24 && now < 50 && coop_rd(fan + COOP_ACTOR_POS, p, 12))
        rt_log("coop: test: fanset: %.2f s at %.2f %.2f %.2f: comp11+0x348 %#x, comp28+0x398 %u, comp107+0x398 %#x, on bool %#x", now, p[0], p[1], p[2],
               LD32(c11 + 0x348), LD32(c28 + 0x398), LD32(c107 + 0x398), dev_on_flag(fan) ? LD8(dev_on_flag(fan)) : 0xff);
}
static int this_paused;   // this game sits in a menu (the clock and this Link both still; set by the tick)
static uint64_t runs_since_ns;   // when this game last came out of a pause (0 while paused)
// How long this game has run since its last pause (a menu, a load), in ms; -1 while paused (coop_world.c: enemies are
// not frozen as copies then).
int coop_runs_for_ms(void) { return runs_since_ns ? (int)((plat_now_ns() - runs_since_ns) / 1000000ull) : -1; }
// How long this game's world has stood (the menu test below: the clock and this Link both still), in ms from the
// moment the later of the two last moved; -1 while it runs, or when the tick has not judged it for half a second
// (coop_enemy.c own_pass: a game whose world stands offers its enemies).
static _Atomic uint64_t stood_since_ns, stood_judged_ns;
int coop_stood_for_ms(void) {
    uint64_t s = atomic_load(&stood_since_ns), now = plat_now_ns();
    return s && now - atomic_load(&stood_judged_ns) < 500000000ull ? (int)((now - s) / 1000000ull) : -1;
}
// ---- the sync audit (tools/coop/sync_audit.py). Once a second, at the turn of a second of plat_now_ns (the
// performance counter, one clock for every game on this PC), each game writes what it shows to logs/audit.jsonl, one
// JSON line: this Link (place, life, gear, dyes, fused materials, hands), each co-op Link as shown here, the objects
// it sends (at their real place) and the copies it shows of others', the placed objects it holds at another game's
// report, the enemies near any Link, the time of day and weather. The script pairs the two games' lines by time and
// lists what does not match. TOTK_COOP_AUDIT=0: none.
// The actor fused to a proxy's shield (looked for every 10 reports: the one attached to it, by the attachment's own link
// to its item) given its owner's scale each report. Until 2026-11-29 it was found by place, as this Link's own was: the
// nearest actor within 1.5 m of the shield, which took a helper, a wolf, a stone for it and wrote its size.
// The actor found is kept with its name and the stand-in it was found on, and is written only while it is still alive
// under that name on that stand-in: the address alone was written after the actor was gone (a slot reused, the
// stand-in made again, the shield changed), into whatever the game had put there (code review, 2026-11-17).
typedef struct { uint64_t item, got; } OnItem;
static void on_item_fn(uint64_t a, void *arg) {
    OnItem *f = arg;
    if (!f->got && att_state(a) == 4 && coop_link_actor(att_comp(a) + 0x2f0) == f->item) f->got = a;
}
static void proxy_fuse_scale(Slot *s, const float sc[3]) {
    static uint64_t found[COOP_MAX_PLAYERS], found_on[COOP_MAX_PLAYERS];
    static char found_name[COOP_MAX_PLAYERS][48];
    static int t[COOP_MAX_PLAYERS], said;
    int i = (int)(s - slots);
    if (found_on[i] != s->actor) found[i] = 0, found_on[i] = s->actor;
    if (found[i] && !actor_is(found[i], found_name[i])) found[i] = 0;
    uint64_t eq = s->actor ? coop_eq_of_actor(s->actor) : 0;
    if (!eq || !coop_eq_points_to(eq, s->actor)) return;
    uint64_t shield = coop_eq_item(eq, 2);
    if (!shield) return;
    if (!found[i] || ++t[i] % 10 == 0) {
        OnItem ss = {.item = shield};
        coop_actors_live(on_item_fn, &ss);
        if (ss.got != found[i] && said++ < 20) {
            char nm[48] = "";
            coop_actor_name(ss.got, nm, sizeof nm);
            rt_log("coop: proxy: slot %d: its shield's fused %s (%llx) at its owner's scale %.3f", i, nm[0] ? nm : "none",
                   (unsigned long long)ss.got, sc[0]);
        }
        found[i] = ss.got;
        found_name[i][0] = 0;
        if (found[i] && !coop_actor_name(found[i], found_name[i], sizeof found_name[i])[0]) found[i] = 0;
    }
    if (found[i]) memcpy((void *)(uintptr_t)(found[i] + 0x2e4), sc, 12);   // (sc: finite, 0.01 to 10, coop_net.c state_clean)
}
void audit_vec(FILE *f, const char *key, const float *p) { fprintf(f, ",\"%s\":[%.3f,%.3f,%.3f]", key, p[0], p[1], p[2]); }
void coop_audit_str(FILE *f, const char *s) {   // a name in the audit line, as a JSON string (quotes, backslashes and controls dropped)
    fputc('"', f);
    for (; *s; s++) if (*s != '"' && *s != '\\' && (unsigned char)*s >= 32) fputc(*s, f);
    fputc('"', f);
}
static void audit_gear(FILE *f, const char *key, const char *g, int w, int n) {   // (n names of w letters each)
    fprintf(f, ",\"%s\":[", key);
    for (int k = 0; k < n; k++) fputs(k ? "," : "", f), coop_audit_str(f, g + k * w);
    fputc(']', f);
}
static void audit_tick(Cpu *c, uint64_t me, const CoopObj *sent, int n_sent, const NetState *st) {
    static int on = -1;
    static FILE *f;
    static uint64_t last_s;
    if (on < 0) {
        const char *e = cfg_get("TOTK_COOP_AUDIT");   // (set, it decides; unset, TOTK_COOP_DEBUG does)
        on = e ? strcmp(e, "0") != 0 : coop_debug();
        audit_rec = on;   // (attack_fx_scan notes only while this writes)
    }
    uint64_t now = plat_now_ns(), sec = now / 1000000000ull;
    if (!on || (sec == last_s && !coop_ent_log_take_mark())) return;
    last_s = sec;
    if (!f && !(f = fopen("logs/audit.jsonl", "w"))) { on = 0, audit_rec = 0; return; }
    float p[3] = {0};
    coop_rd(me + COOP_ACTOR_POS, p, 12);
    fprintf(f, "{\"t\":%.3f,\"id\":%d,\"world\":%.2f,\"tod\":%.1f,\"weather\":%d", now / 1e9, coop_net_id(), frame_step_world_us() / 1e6,
            day_seconds(), coop_weather_raw());
    fprintf(f, ",\"loading\":%d,\"paused\":%d", coop_sess_loading() != 0, coop_sess_paused() != 0);   // (the checks of left, away, star and sage leave such lines out)
    coop_hostworld_audit(f);   // (its weather's state: coop_hostworld.c)
    fprintf(f, ",\"me\":{\"life\":%d,\"max\":%d,\"hands\":%u,\"eaten\":%u", coop_life_of(me), coop_life_max_of(me), (st->flags >> COOP_ST_HAND_SHIFT) & 7, (st->flags & COOP_ST_EATEN) != 0);
    audit_vec(f, "p", p);
    audit_gear(f, "gear", my_gear[0], sizeof my_gear[0], COOP_GEAR_SLOTS);
    audit_gear(f, "fuse", st->fuse[0], sizeof st->fuse[0], 3);
    fprintf(f, ",\"dye\":[%d,%d,%d,%d,%d,%d]", my_dye[0], my_dye[1], my_dye[2], my_dye[3], my_dye[4], my_dye[5]);
    // what this Link rides as it is sent (owner, id; 0 0 none) and the animations it sends (index:weight of each slot
    // with a weight): what a stand-in shows of it in the other game can be held against these
    fprintf(f, ",\"ride\":[%d,%u],\"anim\":[", ride_owner_now, ride_id_now);
    for (int k = 0, m = 0; k < COOP_ANIM_SLOTS; k++)
        if (st->anim[k].weight) fprintf(f, "%s[%u,%u]", m++ ? "," : "", st->anim[k].idx, st->anim[k].weight);
    fputs("]}", f);
    // the co-op Links as shown here
    fputs(",\"links\":[", f);
    int first = 1;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = &slots[i];
        if (s->source != SRC_NET || (s->state != LIVE && s->state != LET_GO) || !s->actor) continue;
        float q[3] = {0};
        coop_rd(s->actor + COOP_ACTOR_POS, q, 12);
        char g[COOP_GEAR_SLOTS][32];
        for (int k = 0; k < COOP_GEAR_SLOTS; k++) strcpy(g[k], "");
        uint64_t eq = coop_eq_of_actor(s->actor);
        unsigned hands = 0;
        if (eq && coop_eq_points_to(eq, s->actor) && !this_paused) {
            coop_eq_gear(eq, g);
            static const uint64_t hand_of[3] = {0, 3, 4};
            for (int k = 0; k < 3; k++) if (coop_gear_in_hand(c, eq, hand_of[k]) > 0) hands |= 1u << k;
        }
        // (what its owner says it rides, and whether this game found its own actor of that: 0 = placed by its state alone)
        fprintf(f, "%s{\"owner\":%d,\"life\":%d,\"max\":%d,\"hands\":%u,\"ride\":[%d,%u,%d]", first ? "" : ",", s->net_id, coop_life_of(s->actor),
                coop_life_max_of(s->actor), hands, s->ride_owner, s->ride_id, s->ride_actor != 0);
        first = 0;
        audit_vec(f, "p", q);
        audit_gear(f, "gear", g[0], sizeof g[0], COOP_GEAR_SLOTS);
        audit_gear(f, "fuse", s->fuse_made[0], sizeof s->fuse_made[0], 3);   // (what the create was given, coop_players_gear: not what was meant)
        fprintf(f, ",\"dye\":[%d,%d,%d,%d,%d,%d]}", s->dye_made[0], s->dye_made[1], s->dye_made[2], s->dye_made[3], s->dye_made[4], s->dye_made[5]);
    }
    // the objects this game sends, at their real place
    fputs("],\"sent\":[", f);
    for (int i = 0; i < n_sent; i++) {
        uint64_t a = (sent[i].flags & COOP_OBJ_ONENEMY) ? fix_board_of(sent[i].id) : made_actor(sent[i].id);   // (a board: its world place)
        float q[3];
        memcpy(q, sent[i].pos, 12);
        if (a) coop_rd(a + COOP_ACTOR_POS, q, 12);
        if (a && (sent[i].flags & COOP_OBJ_LOCAL)) {   // nocked: kept where its model is
            uint64_t model = coop_rd_ptr(coop_rd_ptr(coop_actor_comps(a) + 0x8) + 0x28);
            float mt[12];
            if (model && coop_rd(model + 0x1f8, mt, sizeof mt)) q[0] = mt[3], q[1] = mt[7], q[2] = mt[11];
        }
        fprintf(f, "%s{\"id\":%u,\"name\":", i ? "," : "", sent[i].id);
        coop_audit_str(f, sent[i].name);
        // (its own actor here: its state (+0x24; 4 awake, 6 asleep) and whether it ran its calc in the last second;
        // -1 both when this game's actor of it is not known. A copy elsewhere outliving this actor is a "ghost" to the
        // audit: the shock dome of the first camp play was sent 63 s after it ended, research players/P2 section 4)
        int32_t ast = -1;
        if (a && !coop_rd(a + COOP_ACTOR_STATE, &ast, 4)) ast = -1;
        fprintf(f, ",\"flags\":%u,\"st\":%d,\"live\":%d", sent[i].flags, (int)ast, a ? coop_world_live_now(a) : -1);
        if (sent[i].life || sent[i].ex) fprintf(f, ",\"life\":%d,\"ex\":%d", sent[i].life, sent[i].ex);
        if (sent[i].att[0]) fputs(",\"att\":", f), coop_audit_str(f, sent[i].att);
        audit_vec(f, "p", q);
        fputc('}', f);
    }
    obj_audit_fx(f);
    coop_enemy_loot_audit(f);   // the noted drops since the last line (coop_enemy_loot.c)
    obj_audit_copies(f);
    coop_sage_audit(f, c);   // coop_sage.c
    coop_korok_audit(f);   // coop_korok.c
    obj_audit_held(f);
    coop_ent_audit(f);
    coop_net_rate_audit(f);
    fputs("}\n", f);
    fflush(f);
}
// Whether an actor is another player's object here: a placed object this game forces to another game's report
// (props_receive, is_driven), or the copy of an object another player made (a mirror slot, copy_of). The contact
// filter takes such an object's blows on an enemy copy out (coop_contact.c contacts_filter): the game that moves it has
// the same blow from its own object on its own actor of the enemy, and counts it there.
int coop_players_others_object(uint64_t a) {
    Slot *cs;
    int ck;
    return a && (is_driven(a) || copy_of(a, &cs, &ck));
}
// A stand-in whose body is held: its placement (coop_puppet_place, in its own update) has not run for a second while
// it is live and its owner's state comes. Said once per hold, with why: this game sits in a menu or a load
// (coop_runs_for_ms -1: the game pauses its world, nothing follows its owner, and that is how it should be), or its
// own update did not run with this game running. In the third camp play game A's stand-in stood 33 s, the last of
// the record, with A in its pouch (the audit's "menu"); the audit took it for a stand-in left behind. 40 lines.
// Its owner's Link hidden by its eaten reaction (NetState flags bit 14, the sender's comment): the stand-in's model is
// hidden and shown again by the same bit and the same steps as main+0xbb0dd0(GMC, hide ? 0 : 1, 2) takes: bit 2 of
// GMC+0x9b, and the model's update flag GMC+0xac bit 0 when the byte goes from none to some or back [read]. Only that
// bit: the stand-in's other hidden reasons stay its own game's.
static void standin_eaten_hide(int i, Slot *s) {
    uint64_t comps = coop_actor_comps(s->actor), gmc = comps ? coop_rd_ptr(comps + 0x280) : 0;
    uint8_t b = 0;
    if (!gmc || !coop_rd(gmc + 0x9b, &b, 1)) return;
    // (and while its owner is in another map: "Another map"; or in a cutscene: coop_story.c)
    uint8_t nb = s->eaten_hide || s->away || s->ev_kind == 2 || coop_follow_hides(s->net_id, s->actor) ? (uint8_t)(b | 4) : (uint8_t)(b & ~4);
    if (nb == b) return;
    memcpy((void *)(uintptr_t)(gmc + 0x9b), &nb, 1);
    if ((b == 0) != (nb == 0)) __atomic_fetch_or((uint32_t *)(uintptr_t)(gmc + 0xac), 1u, __ATOMIC_SEQ_CST);
    static int said;
    if (said++ < 20) rt_log("coop: stand-in: slot %d: %s", i, s->away ? "hidden: its owner is in another map" : s->ev_kind == 2 ? "hidden: its owner is in a cutscene" : s->eaten_hide ? "hidden, as its owner's Link while eaten" : "shown again");
}
static void place_watch(int i, Slot *s) {
    uint64_t at = atomic_load_explicit(&s->placed_ns, memory_order_relaxed), now = plat_now_ns();
    int held = at && now - at > 1000000000ull;
    static int said;
    if (held == s->place_held) return;
    s->place_held = held;
    float d = 0;
    for (int k = 0; k < 3; k++) d += (s->want_pos[k] - s->placed_pos[k]) * (s->want_pos[k] - s->placed_pos[k]);
    if (said++ >= 40) return;
    if (held)
        rt_log("coop: stand-in: slot %d: its body is held (not placed for %.1f s; its owner %.1f m from where it stands): %s", i,
               (now - at) / 1e9, sqrtf(d), coop_runs_for_ms() < 0 ? "this game sits in a menu or a load, its world paused"
                                                                   : "its own update did not run, this game running");
        else rt_log("coop: stand-in: slot %d: its body is placed again", i);
}
void coop_players_tick(Cpu *c) {
    coop_rd_fail_report();
    {   // ("Another map") its counts, every 10 s while any player has been in another map
        static uint64_t said_ns;
        uint64_t now = plat_now_ns();
        if (now - said_ns > 10000000000ull && (atomic_load(&n_away_changes) || atomic_load(&n_map_both_unknown))) {
            said_ns = now;
            rt_log("coop: map: %u changes of a player between this game's map and another; %u of their reports from another map not placed; "
                   "%u ticks a player was left out of the places every rule reads; %u reports from a shrine not known taken as this game's, also not known",
                   atomic_load(&n_away_changes), atomic_load(&n_away_reports), atomic_load(&n_away_left_out), atomic_load(&n_map_both_unknown));
        }
    }
    // (out of the world, or no Link (a load): this game does not run, so coop_runs_for_ms says -1 until the pause test
    // below sees its clock or its Link move again, as the test would not run here to say so; else the last tick before
    // a load left it running through the load, and coop_sess_run_no counted on; the lead's review, 2026-11-25)
    if (frame_step_world_us() <= 0) { runs_since_ns = 0; players_publish(); return; }   // not in the world yet
    coop_session_tests(frame_step_world_us());
    uint64_t me = coop_player_actor();
    if (!me) { runs_since_ns = 0; players_publish(); return; }
    {   // which Player actor this PC's Link is: a load that makes it again shows here (docs/coop/character-mods.md)
        static uint64_t me_was;
        if (me != me_was) rt_log("coop: this PC's Link is the Player at %llx%s", (unsigned long long)me, me_was ? " (a new one)" : "");
        me_was = me;
    }
    coop_enemy_loot_thrown_tick(c);   // (what a copy threw and whose break is held: coop_enemy_loot.c)
    coop_plates_tick(c);       // (whether a stand-in presses a floor plate here: coop_plates.c)
    coop_disguise_tick(c);   // (a disguised Yiga revealed in another game: coop_disguise.c)
    {   // TOTK_COOP_TEST_MODELTRACE=<t0>,<on>,<off>,<end> (a test): at t0 world seconds the Player actor and the heap
        // objects up to three pointers from it are listed; every tick until end each is read and compared; at end the
        // bytes that changed exactly twice, the first time within a second after on and the second within a second
        // after off, are logged with their path (what the game sets while it hides the model and clears after)
        enum { TN = 8192, TS = 0x200 };
        static uint64_t tp[TN];
        static uint16_t va[TN], vb[TN], vc[TN];
        static uint8_t *cur, *base, *mid, *nchg;
        static uint16_t *at1, *at2;
        static int nt, ph;
        static unsigned tick;
        const char *e = cfg_get("TOTK_COOP_TEST_MODELTRACE");
        double t[4] = {0, 0, 0, 0}, now = frame_step_world_us() / 1e6;
        if (e) sscanf(e, "%lf,%lf,%lf,%lf", &t[0], &t[1], &t[2], &t[3]);
        const RtGuestLayout *L = mem_layout();
        #define HEAPQ(q) ((((q) >= L->heap.base && (q) < L->heap.base + L->heap.size) || ((q) >= L->alias.base && (q) < L->alias.base + L->alias.size)) && !((q) & 7))
        if (e && ph == 0 && now >= t[0]) {
            ph = 1;
            cur = malloc((size_t)TN * TS), base = malloc((size_t)TN * TS), mid = calloc((size_t)TN, TS), nchg = calloc((size_t)TN, TS);
            at1 = calloc((size_t)TN * TS, 2), at2 = calloc((size_t)TN * TS, 2);
            if (!cur || !base || !mid || !nchg || !at1 || !at2) { ph = 3; }
            for (int k = 0; k < 4 && ph == 1; k++) tp[nt] = me + 0x200 * k, va[nt] = 0xfff0 + k, vb[nt] = vc[nt] = 0xffff, plat_mem_read(tp[nt], cur + (size_t)nt * TS, TS), nt++;
            for (int lvl = 1; lvl <= 3 && ph == 1; lvl++) {
                int n0 = nt;
                for (int src = 0; src < n0 && nt < TN; src++) {
                    int depth = va[src] >= 0xfff0 ? 0 : vb[src] == 0xffff ? 1 : vc[src] == 0xffff ? 2 : 3;
                    if (depth != lvl - 1) continue;
                    int lim = depth == 0 ? TS : depth == 1 ? 0x200 : 0x100;
                    for (int o = 0; o < lim && nt < TN; o += 8) {
                        uint64_t q;
                        memcpy(&q, cur + (size_t)src * TS + o, 8);
                        if (!HEAPQ(q) || (q >= me && q < me + 0x800)) continue;
                        int dup = 0;
                        for (int k = 0; k < nt && !dup; k++) dup = tp[k] == q;
                        if (dup || !plat_mem_read(q, cur + (size_t)nt * TS, TS)) continue;
                        tp[nt] = q;
                        unsigned so = depth == 0 ? (unsigned)(va[src] - 0xfff0) * 0x200 + (unsigned)o : (unsigned)o;
                        va[nt] = depth == 0 ? (uint16_t)so : va[src];
                        vb[nt] = depth == 1 ? (uint16_t)o : depth >= 2 ? vb[src] : 0xffff;
                        vc[nt] = depth == 2 ? (uint16_t)o : 0xffff;
                        nt++;
                    }
                }
            }
            if (ph == 1) memcpy(base, cur, (size_t)nt * TS);
            rt_log("coop: test: modeltrace: %d objects from the Player at %.1f s", nt, now);
        } else if (e && ph == 1 && now < t[3]) {
            tick++;
            uint8_t b[TS];
            for (int k = 0; k < nt; k++) {
                if (!plat_mem_read(tp[k], b, TS)) continue;
                uint8_t *c0 = cur + (size_t)k * TS;
                if (!memcmp(b, c0, TS)) continue;
                for (int o = 0; o < TS; o++)
                    if (b[o] != c0[o]) {
                        size_t x = (size_t)k * TS + o;
                        if (nchg[x] < 255) nchg[x]++;
                        uint16_t ts = (uint16_t)(now * 10);   // tenths of a second
                        if (nchg[x] == 1) at1[x] = ts, mid[x] = b[o];
                        else if (nchg[x] == 2) at2[x] = ts;
                        c0[o] = b[o];
                    }
            }
        } else if (e && ph == 1 && now >= t[3]) {
            ph = 2;
            int lines = 0;
            for (int k = 0; k < nt; k++)
                for (int o = 0; o < TS; o++) {
                    size_t x = (size_t)k * TS + o;
                    double a = at1[x] / 10.0, z = at2[x] / 10.0;
                    if (nchg[x] == 2 && a >= t[1] - 0.1 && a <= t[1] + 1.0 && z >= t[2] - 0.1 && z <= t[2] + 1.0 && lines++ < 300) {
                        char path[48];
                        if (vb[k] == 0xffff && va[k] >= 0xfff0) snprintf(path, sizeof path, "actor+%#x", (va[k] - 0xfff0) * 0x200);
                        else if (vb[k] == 0xffff) snprintf(path, sizeof path, "%x", va[k]);
                        else if (vc[k] == 0xffff) snprintf(path, sizeof path, "%x/%x", va[k], vb[k]);
                        else snprintf(path, sizeof path, "%x/%x/%x", va[k], vb[k], vc[k]);
                        rt_log("coop: test: modeltrace: %s +%#x %02x -> %02x at %.1f s, back at %.1f s", path, o, base[x], mid[x], a, z);
                    }
                }
            rt_log("coop: test: modeltrace: %d bytes changed with the model only, %u ticks read", lines, tick);
        }
        #undef HEAPQ
    }
    coop_world_tick(c, me);

    coop_chars_tick();   // the character fetch's job and prompt (coop_chars.c), in a session or not
    // This player's state out, when on a relay.
    if (coop_net_on()) {
        coop_notices_tick(c, me);   // a fast travel of this Link, told to the others (coop_notices.c)
        coop_far_test(c, me);       // TOTK_COOP_TEST_FAR (coop_far.c)
        NetState st = {0};
        st.world_us = frame_step_world_us();
        coop_rd(me + COOP_ACTOR_POS, st.pos, 12), coop_rd(me + COOP_ACTOR_ROT, st.rot, 36);
        {   // this Link as phase 0 read it, with that frame's stamp ("The stand-ins' clock")
            plat_mutex_lock(&me_lk);
            if (me_at.actor == me && me_at.ns && plat_now_ns() - me_at.pc_ns < 250000000ull)   // (phase 0 stopped, a menu or a load: the poll's own read, unstamped; the review)
                memcpy(st.pos, me_at.pos, 12), memcpy(st.rot, me_at.rot, 36), st.frame_ns = me_at.ns;
            plat_mutex_unlock(&me_lk);
        }
        {   // The cause's check (research players/glide-stutter-2026-11-22): the threads of the poll, phase 0 and the
            // presents, once; with TOTK_COOP_DEBUG=1, every 600 polls, how far the world clock moved between two polls
            // (0, 1, or 2 or more of the game's steps) and how far apart the frame stamps sent were.
            static int64_t w_prev = -1;
            static uint64_t f_prev;
            static unsigned wn[3], fn[4], polls;
            static int said_tid;
            int64_t w = frame_step_world_us();
            int64_t stp = frame_step_now_us();
            atomic_store(&poll_tid, plat_thread_id());
            if (w_prev >= 0 && stp > 0) { int64_t d = w - w_prev; wn[d * 2 < stp ? 0 : d * 2 < 3 * stp ? 1 : 2]++; }
            w_prev = w;
            if (st.frame_ns && f_prev && stp > 0) {
                int64_t d = (int64_t)(st.frame_ns - f_prev) / 1000;
                fn[d == 0 ? 0 : d * 2 < stp ? 1 : d * 2 < 3 * stp ? 2 : 3]++;
            }
            if (st.frame_ns) f_prev = st.frame_ns;
            if (!said_tid && atomic_load(&phase0_tid) && atomic_load(&present_tid)) {
                said_tid = 1;
                rt_log("coop: clock: the input poll runs on thread %u, phase 0 on %u, the presents on %u", (unsigned)atomic_load(&poll_tid),
                       (unsigned)atomic_load(&phase0_tid), (unsigned)atomic_load(&present_tid));
            }
            if (++polls >= 600) {
                if (coop_debug())
                    rt_log("coop: clock: between two input polls the world clock moved 0 steps %u, 1 step %u, 2 or more %u times; "
                           "this Link's frame stamps sent: the same as the poll before %u, apart by under half a step %u, one step %u, "
                           "more %u (of %u polls)", wn[0], wn[1], wn[2], fn[0], fn[1], fn[2], fn[3], polls);
                memset(wn, 0, sizeof wn), memset(fn, 0, sizeof fn), polls = 0;
            }
        }
        st.buttons = local_buttons;
        st.earthwake = ew_owner_tick(me);   // (its Earthwake: the counters the stand-in plays, "The Earthwake" above)
        st.earthwake_as = (uint8_t)ew_as_code(me);   // (and its Doton AS command, whose effects the stand-in plays)
        wave_owner_tick(me, &st);   // (its PlayerShockWave shots, coop_standin_fx.c, "The shockwave")
        memcpy(st.gear, my_gear, sizeof st.gear);
        memcpy(st.dye, my_dye, sizeof st.dye);
        const CoopChar *me_char = coop_char_local();
        snprintf(st.character, sizeof st.character, "%s", me_char->key);
        st.char_mod = me_char->mod_id;
        static CoopObj cur[COOP_OBJS];
        int n_objs = report_arrows(c, me, cur);
        n_objs += report_props(me, cur + n_objs, COOP_OBJS - n_objs);
        objs_send(cur, n_objs);
        objs_receive(c);
        coop_chest_tick(c);
        // (none when unequipped; copied as a string: 32 bytes copied from "" sent what followed it as the name, code
        // review, 2026-11-06)
        for (int k = 0; k < 3; k++) snprintf(st.fuse[k], sizeof st.fuse[k], "%s", strcmp(my_gear[k], COOP_GEAR_NONE) ? my_fuse[k] : "");
        // The scale of what is fused to the shield, for the proxy's: the proxy's shield made with a Zonai device as its
        // material showed the device at its full size, far larger than on the owner's shield (a play session,
        // 2026-11-06). The owner's is made smaller by the fuse as it runs (the material's DrawnScale / SheathedScale
        // params; a scaling step, AI query QueryAttachmentIsScaling), which a frozen proxy does not run; its scale is
        // the owner's here (proxy_fuse_scale).
        if (my_shield_fused && st.fuse[2][0]) coop_rd(my_shield_fused + 0x2e4, st.shield_fuse_scale, 12);
        match_my_eq(me);
        uint64_t my_eq = coop_eq_of_actor(me);   // weapon, bow, shield in hand (only on its own EquipmentUser: see report_arrows)
        if (my_eq && !coop_eq_points_to(my_eq, me)) my_eq = 0;
        static const uint64_t hand_of[3] = {0, 3, 4};
        for (int k = 0; my_eq && k < 3; k++)
            if (coop_gear_in_hand(c, my_eq, hand_of[k]) > 0) st.flags |= 1u << (COOP_ST_HAND_SHIFT + k);
        shield_send(me, my_eq, &st);
        // The EquipmentUser's lightning wait: bit 16 of its flags at +0x4600 (the wait time at +0x3f14). Its setters in
        // 1.4.3 are the AI node OneShotEquipmentUserSetLightningWait (main+0x2529c3c; no AI graph of the game uses it),
        // the Sage's thunder field node (main+0x2438e60) and the EquipmentUser's request 0x75e90009 (main+0xe26964,
        // sent only from that node's code, main+0x2439a34); an arrow shot meanwhile carries lightning
        // (ShootableArrow_IsLightningWait, main+0x1d1fb70). A thunderstorm's static warning on metal gear is not this
        // bit but the gear's own chemistry (docs/coop/facts/elements.md, section 6). Sent as NetState flags bit 12.
        if (my_eq && coop_eq_points_to(my_eq, me) && (LD64(my_eq + 0x4600) >> 16 & 1)) st.flags |= COOP_ST_LIGHTNING;
        // The weapon's attack is on (EquipmentUser +0x660, 1 for about 0.1 s in each swing in 1.4.3 as in 1.2.1:
        // TOTK_COOP_TEST_EQDIFF, 2026-11-07): flags bit 13. TotK Online writes it onto its stand-in every frame (read
        // for behaviour only), so the stand-in's swing hits there.
        if (my_eq && LD8(my_eq + EQ_ATTACKING)) st.flags |= COOP_ST_ATTACK;
        st.flags |= fuse_dev_flags(my_eq);   // (bits 20, 21: "A Link's fused Zonai device, on or off")
        // This Link's model hidden by its eaten reaction (a Like Like's swallow): the node ExecutePlayerReactionEaten's
        // enter (main+0x23fdd58) hides the Link's model with main+0xbb0dd0(GMC, 0, 2), bit 2 of the model controller's
        // hidden byte GMC+0x9b (GMC = [comps+0x280], main+0x1b9ce0), for its eaten types 0 and 1 [read]. The other games
        // drew its stand-in where its actor was, at the mouth, outside their copy (the tester's Like Like play,
        // 2026-11-22). Sent as flags bit 14 and set on the stand-in the same way (standin_eaten_hide).
        {
            uint64_t comps = coop_actor_comps(me), gmc = comps ? coop_rd_ptr(comps + 0x280) : 0;
            uint8_t hb = 0;
            if (gmc && coop_rd(gmc + 0x9b, &hb, 1) && (hb & 4)) st.flags |= COOP_ST_EATEN;
        }
        st.flags |= (uint32_t)(coop_markers_my_layer() & 3) << COOP_ST_LAYER_SHIFT;   // (its map layer: coop_markers.c)
        st.map = coop_map_here();   // (the map its place is in: coop_notices.c)
        audit_tick(c, me, cur, n_objs, &st);
        coop_check_tick(c, me);
        if (coop_debug()) {   // (record) this Link's life when it changes, with each proxy's and whether it runs its own update then (P1's
            // hearts went up and down while P2 swung)
            static int was = -1, said;
            int l = coop_life_of(me);
            if (l != was && said < 300) {
                said++;
                char buf[160];
                int o = snprintf(buf, sizeof buf, "coop: %.2f s: my life %d -> %d", frame_step_world_us() / 1e6, was, l);
                for (int i = 0; i < COOP_MAX_PLAYERS && o < (int)sizeof buf; i++)
                    if (slots[i].actor)
                        o += snprintf(buf + o, sizeof buf - o, "; slot %d's stand-in %d", i, coop_life_of(slots[i].actor));
                rt_log("%s", buf);
            }
            was = l;
        }
        // TOTK_COOP_FAKE_AT=<s>: the fakes below apply only from that world time (a change during the session)
        const char *fat = cfg_get("TOTK_COOP_FAKE_AT");
        int fakes = !fat || frame_step_world_us() / 1e6 >= atof(fat);
        const char *fh = fakes ? cfg_get("TOTK_COOP_FAKEHAND") : NULL;   // test: these in hand instead (bits 0..2 weapon, bow, shield)
        if (fh) st.flags = (st.flags & ~(7u << COOP_ST_HAND_SHIFT)) | (uint32_t)(atoi(fh) & 7) << COOP_ST_HAND_SHIFT;
        const char *fdye = fakes ? cfg_get("TOTK_COOP_FAKEDYE") : NULL;   // test: report these dyes instead (slot order, comma-separated)
        for (int k = 0; fdye && *fdye && k < COOP_GEAR_SLOTS; k++) {
            if (*fdye != ',') st.dye[k] = (int8_t)atoi(fdye);
            fdye += strcspn(fdye, ","), fdye += *fdye == ',';
        }
        // Test: report these items instead, comma-separated in slot order (weapon, bow, shield, head, body, legs);
        // an empty field keeps the real one.
        const char *fake = fakes ? cfg_get("TOTK_COOP_FAKEGEAR") : NULL;
        for (int k = 0; fake && *fake && k < COOP_GEAR_SLOTS; k++) {
            size_t n = strcspn(fake, ",");
            if (n && n < 32) memcpy(st.gear[k], fake, n), st.gear[k][n] = 0;
            fake += n + (fake[n] == ',');
        }
        // A menu is open here when the clock has stopped (the game stops time in its menus) and Link has not moved
        // for 150 ms: the game keeps updating Link in the inventory, so that is no sign (pair test 2026-11-04);
        // where time stands still in play (if anywhere), Link moving with the input keeps it flowing.
        static float last_t = -2, last_p[3];
        static uint64_t t_moved, p_moved;
        uint64_t now_ns = plat_now_ns();
        float tnow = day_seconds();
        if (tnow != last_t) last_t = tnow, t_moved = now_ns;
        float dpx = st.pos[0] - last_p[0], dpy = st.pos[1] - last_p[1], dpz = st.pos[2] - last_p[2];
        if (dpx * dpx + dpy * dpy + dpz * dpz > 0.0004f) memcpy(last_p, st.pos, 12), p_moved = now_ns;
        int paused = now_ns - t_moved > 150000000ull && now_ns - p_moved > 150000000ull;
        this_paused = paused;
        if (paused) runs_since_ns = 0;
        else if (!runs_since_ns) runs_since_ns = now_ns;
        atomic_store(&stood_since_ns, paused ? (t_moved > p_moved ? t_moved : p_moved) : 0), atomic_store(&stood_judged_ns, now_ns);
        static int was_paused = -1;
        if (paused != was_paused)
            rt_log("coop: this Link %s (input sent %s; clock still %.2f s, Link still %.2f s, time %.2f, at %.3f %.3f %.3f)",
                   paused ? "is paused" : "runs", paused ? "neutral" : "as is", (now_ns - t_moved) / 1e9,
                   (now_ns - p_moved) / 1e9, tnow, st.pos[0], st.pos[1], st.pos[2]);
        was_paused = paused;
        if (paused) {   // a menu is open here: the sticks and buttons move through it, not Link
            st.buttons = 0;
        }
        st.day_seconds = day_seconds();
        coop_hostworld_put(c, me, &st);   // (its weather: coop_hostworld.c)
        st.ride_owner = (uint8_t)ride_owner_now, st.ride_id = ride_id_now, memcpy(st.ride_off, ride_off_now, 12);
        coop_anim_pack(me, st.anim);
        coop_anim_masks_pack(me, st.anim, st.mask);
        st.flags |= (uint32_t)(coop_story_owner(st.anim) & 3) << COOP_ST_EVENT_SHIFT;   // (its event's kind: coop_story.c)
        coop_blur_pack(c, me, &st);
        coop_cam_pack(c, &st);   // (this game's camera, for an enemy run elsewhere that fights this Link: coop_enemy_copy.c)
        coop_follow_pack(me, &st);   // (follow mode: this Link's hit reaction and this camera's mode, coop_follow.c)
        if (away_follows()) st.flags |= COOP_ST_FOLLOWS_AWAY;   // (follow mode: "A drop whose owner goes away")
        coop_net_publish(&st);
        coop_follow_tick(c, me, &st);   // (one pad, two games: the other game keeps with the leader, coop_follow.c)
        props_receive(c), ride_resolve(), ride_carry(c, me), destroy_watch_timed(me), old_items_tick(c), blast_tick(c), cut_tick(c), lowfell_tick(c), gone_tick(c), glog_tick(c, me), coop_recall_follow(c), fuse_tick(c), bomb_test(c), hold_test(c);   // placed objects co-op players move; riding them; destroyed
        coop_enemy_carry_tick(c);   // (what a copy of an enemy drives, where its owner's is: coop_enemy_carry.c)
        en_zstuck_frame(c);   // (a Gibdo's stuck items let go of at its death, in both games: coop_enemy_zstuck.c)
        coop_sage_tick(c, me);   // (this player's Sages stated; the other players' shown as copies: coop_sage.c)
        pickup_test(c, me), chest_test(c, me), link_hit_test(me);
    }
    zonai_test(c, me);
    fanset_test(c, me);
    uint64_t my_eq = coop_eq_of_actor(me);
    keep_player_eq(me, my_eq);
    if (my_eq) read_my_gear(my_eq);

    // The host's world (for now the player with the lowest id): its time of day, seen below.
    int host_id = coop_net_on() && coop_net_id() ? coop_net_id() : 0;
    float host_time = -1;
    int32_t host_weather = -1;
    int have_host = 0, host_far = 0;
    NetState host_st;   // (the host's latest state: its weather's from, to, fade and rain)
    memset(&host_st, 0, sizeof host_st);

    left_tick(c);   // ("What a leaving player's enemies dropped")
    // Remote players in, slots for new ones, let go of the ones that left.
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        NetState st;
        uint64_t age = 0;
        Slot *s = slot_for(SRC_NET, id);
        if (!coop_net_on() || !coop_net_remote(id, &st, &age)) {
            if (s && s->state == LIVE) {
                // Their Link goes: the game's own delete request (as AI node OneShotGenericDeleteThisActor makes it).
                // The slot stays LET_GO, driven with no input, until the actor reads as going away.
                s->state = LET_GO;
                if (s->actor) coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, s->actor, COOP_DELETE_REASON, 0, 0);
                mir_release_all(c, s);
                rt_log("coop: remote player %d left; their Link is deleted", id);
            } else if (s && s->state == REQUESTED) s->leaving = 1;   // (a create on its way: deleted when it comes)
            else if (s && s->state != LET_GO) mir_release_all(c, s), s->state = FREE;
            continue;
        }
        if (s) s->leaving = 0;   // back before its Player came
        if (id < host_id && age < COOP_STATE_FRESH_NS) {
            host_id = id, host_time = st.day_seconds, host_weather = st.weather, have_host = 1, host_st = st;
            // The weather is the place's: the host's only within 300 m of the host's Link. Followed from afar, a
            // Link warped away kept the cold of where the host stood and lost life to it. Measured level, in x and z:
            // a Link in the Depths straight below the host is 400 to 900 m from it in y, and the guest is then pinned
            // to the host's state of its own field ("The weather's fields"). [read for the area blend's grid, by x and
            // z (research weather/W1 section 1); guess: that the forecast's and the below-height cells are by x and z
            // too.] Not run: a Link in the sky above the host, and an area's object (wx_k 0).
            float mp[3];
            if (coop_rd(me + COOP_ACTOR_POS, mp, 12) &&
                (mp[0] - st.pos[0]) * (mp[0] - st.pos[0]) + (mp[2] - st.pos[2]) * (mp[2] - st.pos[2]) > 300.0f * 300.0f)
                host_weather = -1, host_far = 1;
        }
        if (!s && !(s = slot_new(SRC_NET, id))) continue;
        {   // its character: a change (its player switched mods and came back, a test) remakes the stand-in below
            char key[COOP_CHAR_KEY];
            memcpy(key, st.character, sizeof key);
            key[sizeof key - 1] = 0;
            if (strcmp(key, s->character)) {
                if (s->character[0]) rt_log("coop: slot %d: its owner's character is now %s (was %s)", (int)(s - slots), key[0] ? key : "Link", s->character);
                memcpy(s->character, key, sizeof key);
            }
        }
        coop_chars_seen(id, st.character[sizeof st.character - 1] ? "" : st.character, st.char_mod);
        int32_t ast = 0;   // (a live actor: one going away, or another at its address, gets no call; code review)
        if (s->state == LIVE && s->actor && age < COOP_STATE_FRESH_NS && coop_rd(s->actor + COOP_ACTOR_STATE, &ast, 4) &&
            ast >= 2 && ast <= 6 && actor_is(s->actor, s->standin[0] ? s->standin : "PlayerPuppet")) {   // (the name too: another actor at a freed one's address)
            static uint64_t y_was[COOP_MAX_PLAYERS];   // its owner's attack button down: logged (the suite's tour case)
            uint64_t y_now = st.buttons >> 3 & 1;
            if (y_now && !y_was[s - slots]) {
                static int said_y;
                if (said_y++ < 20) rt_log("coop: stand-in: slot %d swings (its owner's attack button)", (int)(s - slots));
            }
            y_was[s - slots] = y_now;
            coop_anim_masks_apply(s->actor, st.mask);
            // The state's age on the owner's clock, as the stand-in is placed, less the placing's delay: the clips play
            // at the same moment of the owner's as the body is shown (PUPPET_DELAY_MS back). Played at the
            // newest state they ran 60 ms ahead of the body, a jump's take-off before it left the ground and each step
            // of a slow walk out of time with its motion (a play session, "choppy on jumps and slow walks", 2026-11-08).
            // Negative: the newest state's frame taken back by its rate (a clip just begun waits at its start).
            // On its owner's T when the body is shown on it ("The stand-ins' clock"): T less the state's frame stamp.
            int64_t aage = (int64_t)age;
            int64_t lw2 = frame_step_world_us(), Ta = atomic_load(&s->t_ns);
            if (Ta > 0 && st.frame_ns) aage = Ta - (int64_t)st.frame_ns;
            else {
                if (s->have_woff && st.world_us >= 0 && lw2 >= 0) aage = (lw2 - s->woff_us - st.world_us) * 1000;
                aage -= (int64_t)PUPPET_DELAY_MS * 1000000;
            }
            coop_anim_apply(c, s->actor, st.anim, aage);
            coop_blur_apply(s->actor, &st, age);
        }
        {   // ("Another map") its owner's map against this game's: in another, its place is in another frame and means
            // nothing here, so the stand-in keeps where it last stood in this map (at a shrine's entrance, the
            // elevator's), hidden, and no rule counts it (players_publish)
            uint16_t here = coop_map_here();
            // (a shrine whose number is not known on both sides, 0xffff, is taken as one: two players who loaded saves inside
            // one shrine hid each other for the whole stay, as each map is set again only when a shrine is entered or left
            // (the lead's review of 4314878ce). Two inside different shrines, both not known, are then compared in two
            // frames: counted, as rare. One known and one not are counted apart)
            int away = st.map != here;
            if (st.map == 0xffff && here == 0xffff) atomic_fetch_add(&n_map_both_unknown, 1);
            s->map = st.map;
            if (away != s->away) {
                atomic_fetch_add(&n_away_changes, 1);
                rt_log("coop: map: slot %d's player is now in map %u, this game in %u: %s (%u changes)", (int)(s - slots), (unsigned)st.map, (unsigned)here,
                       away ? "another map: its stand-in hidden where it stood, counted by no rule" : "this map: placed and counted again", atomic_load(&n_away_changes));
                if (!away) s->nhist = 0;   // (no blending from where it last stood here to where it comes back)
            }
            s->away = away;
        }
        if (s->away) atomic_fetch_add(&n_away_reports, 1);
        else if (st.seq != s->last_seq) {   // a new report: the owner's velocity since the previous one
            uint64_t at = plat_now_ns() - age;
            // Over the time between the two reports' frame stamps when both have one ("The stand-ins' clock"): by their
            // arrival, two reports taken in one poll came 0 s apart and the velocity read 0, in about every other
            // second's sample while the owner glided, and once 13 m/s up while it sank at 3 (the tester's play,
            // 2026-11-22). A report of the same frame as the one before (the owner's poll ran twice in it) has the same
            // place: it takes the newest's place in the history, and the velocity stays.
            int same_frame = st.frame_ns && st.frame_ns == s->f_last_ns;
            double dt = s->have_want && s->last_ns ? (double)(at - s->last_ns) / 1e9 : 0;
            if (st.frame_ns && s->f_last_ns && st.frame_ns > s->f_last_ns) dt = (double)(st.frame_ns - s->f_last_ns) / 1e9;
            float d[3] = {st.pos[0] - s->want_pos[0], st.pos[1] - s->want_pos[1], st.pos[2] - s->want_pos[2]};
            float d2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            // A warp, shown there at once with no blending: 10 m, or a step 2 m off its prediction (below). The move tour's strike puts (coop_notices.c,
            // every 4 s before TOTK_COOP_TEST_STRIKE_FAR) moved a Link 2.5 to 40 m in one frame (144 m/s and more), and
            // with only the 10 m mark (before 100 m/s, then this) its stand-in eased across those under 10 m in two or three frames, 1.2 m and more a frame:
            // the stand-in stutter of build/beh-live-bow (2.23x and 1.72x; 1.06x and 0.87x with the 0.35 s round each
            // such step left out) and of the 1.06 to 3.44x spread of the earlier survey runs. An owner's own motion
            // stayed at or under 60 m/s a frame in the four beh-live records.
            // Taken by where the report stands against where the last one's velocity carried it, 2 m or more off: by speed
            // between reports a put missed whenever two reports were two frames apart (the net thread sends each 16 ms,
            // the frames are 16.7) or one frame read its Link twice either side of the put, and the stand-in eased
            // across it (build/beh-night-moriblin-one-hand-chase: a 2.5 m put at 143981.0 crossed in two frames, stutter
            // 4.43x, 0.96x with each put's frames left out). On the owners' own frames read 1 and 2 frames apart in five
            // records this took 391 of the 394 puts and 2 other steps; the speed rule 370 and none.
            float pdt = dt > 0 && dt < 0.5 && !same_frame ? (float)dt : 0, dev2 = 0;
            for (int k = 0; k < 3; k++) { float e = d[k] - s->vel[k] * pdt; dev2 += e * e; }
            int warp = d2 >= 100 || (s->have_want && dev2 >= 4.0f);
            if (warp) atomic_fetch_add(&n_warps, 1);
            if (!same_frame) for (int k = 0; k < 3; k++) s->vel[k] = dt > 0.005 && dt < 0.5 && !warp ? (float)(d[k] / dt) : 0;
            s->last_seq = st.seq, s->last_ns = at;
            if (st.frame_ns) s->f_last_ns = st.frame_ns, atomic_store(&s->f_newest, st.frame_ns);
            plat_mutex_lock(&lock);
            unsigned w = s->nhist % 16;
            if (same_frame && s->nhist) w = (s->nhist - 1) % 16, s->nhist--;   // (in the newest's place)
            if (warp) s->nhist = 0, w = 0;   // a warp: no blending across it
            s->hist[w].ns = at, s->hist[w].f_ns = st.frame_ns;
            int64_t lw = frame_step_world_us();
            s->hist[w].w_us = st.world_us >= 0 && lw >= 0 ? st.world_us : -1;
            if (s->hist[w].w_us >= 0) {
                // The offset: toward the smallest sample of this second and the one before, by at most 0.5 ms a report;
                // set at once at first and when 2 s off. It went down at once to any less delayed sample and up by a
                // 64th of each, so one early stamp pulled the stand-in a frame ahead at once ("The stand-ins' clock").
                int64_t sample = lw - st.world_us, sec = lw / 1000000;
                if (s->woff_b_at != sec) s->woff_b[1] = s->woff_b_at == sec - 1 ? s->woff_b[0] : INT64_MAX, s->woff_b[0] = INT64_MAX, s->woff_b_at = sec;
                if (sample < s->woff_b[0]) s->woff_b[0] = sample;
                int64_t target = s->woff_b[0] < s->woff_b[1] ? s->woff_b[0] : s->woff_b[1], dw = target - s->woff_us;
                if (!s->have_woff || dw > 2000000 || dw < -2000000) s->woff_us = target, s->have_woff = 1;
                else s->woff_us += dw > 500 ? 500 : dw < -500 ? -500 : dw;
            }
            memcpy(s->hist[w].pos, st.pos, 12);
            mat_quat(st.rot, s->hist[w].q);
            s->nhist++;
            plat_mutex_unlock(&lock);
            // Puppet mode: how far the puppet was from where its owner was at the same moment (the report's send time).
            int best = -1;
            for (int k = 0; k < 32 && k < s->nseen; k++) {
                int64_t dd = (int64_t)(s->seen[k].ns - at);
                if (dd < 0) dd = -dd;
                if (dd < 40000000 && (best < 0 || dd < llabs((int64_t)(s->seen[best].ns - at)))) best = k;
            }
            if (best >= 0) {
                float ex = s->seen[best].pos[0] - st.pos[0], ey = s->seen[best].pos[1] - st.pos[1], ez = s->seen[best].pos[2] - st.pos[2];
                float e = sqrtf(ex * ex + ey * ey + ez * ez);
                if (e > s->err_max) s->err_max = e;
                s->err_sum += e, s->err_n++;
            }
            if (coop_debug() && s->err_n >= 30) {
                rt_log("coop: puppet: slot %d error vs its owner at the same moment: mean %.2f m, max %.2f m (owner y %.1f) at %.1f s",
                       (int)(s - slots), s->err_sum / s->err_n, s->err_max, st.pos[1], frame_step_world_us() / 1e6);
                s->err_max = s->err_sum = 0, s->err_n = 0;
            }
        }
        if (!s->away) memcpy(s->want_pos, st.pos, 12), memcpy(s->want_rot, st.rot, 36), s->have_want = 1;
        s->ride_owner = st.ride_owner, s->ride_id = st.ride_id, memcpy(s->ride_off, st.ride_off, 12);
        if (s->ride_owner) {   // a ride offset that is not a number, or a horse rider over 4 m from the horse's origin
            // (a saddle sits about 1 m from it), rides nothing: it would go into the stand-in's matrix as is
            float mx = 0;
            int ok = 1;
            for (int j = 0; j < 3; j++) ok &= isfinite(s->ride_off[j]), mx = fmaxf(mx, fabsf(s->ride_off[j]));
            if (!ok || (s->ride_owner == COOP_RIDE_MOUNT && mx > 4.0f) || (s->ride_owner == COOP_RIDE_LIFT && mx > 8.0f)) {
                static int said;
                if (!said++) rt_log("coop: slot %d: ride (owner %d, id %08x) with offset %g %g %g ignored", (int)(s - slots),
                                    s->ride_owner, s->ride_id, s->ride_off[0], s->ride_off[1], s->ride_off[2]);
                s->ride_owner = 0;
            }
        }
        s->shield_placed = (st.flags & COOP_ST_SHIELD_PLACED) != 0;
        coop_standin_ew_heard((int)(s - slots), st.earthwake, st.earthwake_as);   // (its Earthwake, played in ew_standin_tick)
        coop_standin_wave_heard((int)(s - slots), &st);   // (its shockwave, played in wave_standin_tick)
        {   // its owner's lightning wait (flags bit 12, the Sage's thunder field's: see the sender) on the stand-in's
            // EquipmentUser, as the AI node OneShotEquipmentUserSetLightningWait sets it (bit 16 of +0x4600, the wait
            // time +0x3f14 to 0); cleared when its owner's is
            int want_l = (st.flags & COOP_ST_LIGHTNING) != 0;
            uint64_t peq = s->actor && s->state == LIVE ? coop_eq_of_actor(s->actor) : 0;
            if (peq && coop_eq_points_to(peq, s->actor)) {
                int has_l = (int)(LD64(peq + 0x4600) >> 16 & 1);
                if (want_l != has_l) {
                    if (want_l) __atomic_fetch_or((uint64_t *)(uintptr_t)(peq + 0x4600), 1ull << 16, __ATOMIC_SEQ_CST), ST32(peq + 0x3f14, 0);
                    else __atomic_fetch_and((uint64_t *)(uintptr_t)(peq + 0x4600), ~(1ull << 16), __ATOMIC_SEQ_CST);
                    static int said_l;
                    if (said_l++ < 20) rt_log("coop: stand-in: slot %d: lightning %s its owner", (int)(s - slots), want_l ? "about to strike" : "no longer after");
                }
            }
        }
        if (s->shield_placed) memcpy(s->shield_local, st.shield_pos, 12), coop_rot_of_quat(st.shield_q, s->shield_rot);
        for (int k = 0; k < COOP_GEAR_SLOTS; k++) {
            memcpy(s->gear_want[k], st.gear[k], 32);
            s->gear_want[k][31] = 0;
            // (only an item of that slot's kind: the weapon create was asked for any name another game put there)
            if (s->gear_want[k][0] && strcmp(s->gear_want[k], "-") && coop_gear_kind(s->gear_want[k]) != k) strcpy(s->gear_want[k], "-");
            s->dye_want[k] = st.dye[k];
            // Armor on another character's stand-in: this game has its armor fitted to its own Link's character only,
            // so that stand-in wears its own character's bare pieces (coop_chars.c; docs/coop/character-mods.md).
            const char *bare = k > 2 && s->gear_want[k][0] ? coop_char_bare(s->character, k - 3) : NULL;
            if (bare) snprintf(s->gear_want[k], sizeof s->gear_want[k], "%s", bare), s->dye_want[k] = -1;
            if (k < 3) memcpy(s->fuse_want[k], st.fuse[k], COOP_FUSE_NAME), s->fuse_want[k][COOP_FUSE_NAME - 1] = 0;
            if (k < 3 && deny_prefix(s->fuse_want[k])) s->fuse_want[k][0] = 0;
            if (k < 3) s->out_want = (s->out_want & ~(1 << k)) | (int)((st.flags >> (COOP_ST_HAND_SHIFT + k)) & 1) << k;
            if (k == 0) s->attack_want = (st.flags & COOP_ST_ATTACK) != 0;
            if (k == 0) s->eaten_hide = (st.flags & COOP_ST_EATEN) != 0;
            if (k == 0) s->dev_on_want = (int)(st.flags >> COOP_ST_FUSEDEV_SHIFT & 3);
            if (k == 0) s->layer = (int)(st.flags >> COOP_ST_LAYER_SHIFT & 3);
            if (k == 0) {   // (its owner's event's kind: hidden through a cutscene, story-moments.md)
                int ev = (int)(st.flags >> COOP_ST_EVENT_SHIFT & 3);
                coop_story_hidden((int)(s - slots), s->ev_kind == 2, ev == 2);
                s->ev_kind = ev;
            }
        }
        // The actor fused to its shield at its owner's size: a fused material is drawn at full size otherwise.
        if (s->state == LIVE && st.fuse[2][0] && st.shield_fuse_scale[0] > 0) proxy_fuse_scale(s, st.shield_fuse_scale);
    }
    int others = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) others += slots[i].state != FREE && slots[i].source == SRC_NET;
    world_role = !coop_net_on() || !coop_net_id() ? 0 : have_host ? 2 : others ? 1 : 0;
    coop_hostworld_follow(c, have_host, host_far, host_time, host_weather, &host_st);   // (its time and weather: coop_hostworld.c)


    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = &slots[i];
        if (s->state == WANTED) spawn_slot(c, s);
        else if (s->state == REQUESTED) {
            int st = coop_handle_status(s->handle);
            if (st == 4) { rt_log("coop: slot %d: the game could not make the Player", i); coop_handle_release(c, s->handle); s->state = s->leaving ? FREE : WANTED; }
            if (st != 3) continue;
            s->actor = coop_claim(c, s->handle, s->link, &s->ref);
            // Its player left while it was being made: set FREE then, the create was left unclaimed and an extra
            // Player stayed in the world (code review, 2026-11-06). Claimed and deleted now.
            if (s->leaving && s->actor && s->actor != me) {
                coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, s->actor, COOP_DELETE_REASON, 0, 0);
                rt_log("coop: slot %d: its player left while its Player was made; deleted", i);
                s->actor = 0, s->state = FREE, s->leaving = 0;
                continue;
            }
            if (!s->actor || s->actor == me) { rt_log("coop: slot %d: claim gave no new Player", i); s->state = WANTED; continue; }
            coop_copy_dependencies(c, me, s->actor, 0);
            s->state = LIVE;
            for (int u = 0; u < 16; u++)
                if (unplaced_eq[u] && gear_owner(unplaced_eq[u], me)) unplaced_eq[u] = 0;
            rt_log("coop: slot %d: Player %llx in the world (its EquipmentUser %llx)", i, (unsigned long long)s->actor, (unsigned long long)coop_eq_field(s->actor));
        } else if (s->state == LIVE || s->state == LET_GO) {
            int32_t st = -1;
            if (!s->actor || (coop_rd(s->actor + COOP_ACTOR_STATE, &st, 4) && (st < 2 || st > 6))) {
                rt_log("coop: slot %d: its Player went away (state %d)", i, st);
                s->actor = 0, s->state = s->state == LIVE ? WANTED : FREE;
                continue;
            }
            // (the census: what a stand-in's EquipmentUser rows hold is the players' sync's make, each new actor named once,
            // coop_check.c coop_census_maker; dry-stands6's A dressed a stand-in in the sky, 11 rows the 3 m rule missed)
            if (s->state == LIVE && s->source == SRC_NET && !(s->live_ticks & 7)) {
                static uint64_t cen_gear[COOP_MAX_PLAYERS][24];
                uint64_t geq = coop_eq_of_actor(s->actor);
                for (int row = 0; geq && row < 24; row++) {
                    uint64_t ga = coop_gear_row_actor(geq, row);
                    if (ga && ga != cen_gear[i][row]) coop_census_maker(ga, 3);
                    cen_gear[i][row] = ga;
                }
            }
            // Its owner's character got a set of its own while the game runs (coop_chars.c, a fetched character in a
            // stand-in slot): the stand-in is deleted, and made again as the new actor when it is gone (WANTED below).
            if (s->state == LIVE && s->source == SRC_NET && s->standin[0] && !s->recharacter &&
                strcmp(coop_char_actor(s->character), s->standin)) {
                rt_log("coop: slot %d: its owner's character is now %s; the stand-in %s is made again", i,
                       coop_char_actor(s->character), s->standin);
                coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, s->actor, COOP_DELETE_REASON, 0, 0);
                s->recharacter = 1;
            }
            // The owner changed an item: make that slot the owner's item.
            uint64_t eq = s->state == LIVE && s->source == SRC_NET ? coop_eq_of_actor(s->actor) : 0;
            char held[COOP_GEAR_SLOTS][32];
            if (eq) coop_eq_gear(eq, held);
            for (int k = 0; eq && k < COOP_GEAR_SLOTS; k++)
                if (s->gear_want[k][0] && (strcmp(s->gear_want[k], s->gear_have[k]) || (k > 2 && s->dye_want[k] != s->dye_have[k]) ||
                                           (k <= 2 && strcmp(s->fuse_want[k], s->fuse_have[k])))) {
                    int redye = (k > 2 && s->dye_want[k] != s->dye_have[k]) || (k <= 2 && strcmp(s->fuse_want[k], s->fuse_have[k]));
                    memcpy(s->gear_have[k], s->gear_want[k], 32), s->dye_have[k] = s->dye_want[k];
                    if (k <= 2) memcpy(old_item_fuse, s->fuse_have[k], sizeof old_item_fuse), memcpy(s->fuse_have[k], s->fuse_want[k], sizeof s->fuse_have[k]);
                    int none = !strcmp(s->gear_want[k], COOP_GEAR_NONE);
                    // (nothing to change, unless what the slot holds is an old item being let go of: in the fifth step 4a
                    // run B's sword went to none and back within a tick or so, the emptied slot still held the old sword
                    // when the owner's came back, so nothing was given, and once the old one was deleted the stand-in
                    // held nothing for the rest of the run: the audit's link-gear, 93 times)
                    int stale = k <= 2 && old_item(coop_eq_item(eq, k));
                    if ((none && k > 2) || (!strcmp(held[k], s->gear_want[k]) && !redye && !stale)) continue;
                    rt_log("coop: slot %d: owner's gear slot %d is %s (dye %d%s%s)", i, coop_gear_slot[k], s->gear_want[k], s->dye_want[k],
                           k <= 2 && s->fuse_want[k][0] ? ", fused with " : "", k <= 2 ? s->fuse_want[k] : "");
                    if (none && k <= 2) old_item_now = !owner_reloaded(s);
                    regive_gear(c, eq, k, none ? "" : s->gear_want[k], s->dye_want[k], -1, s->gear_str[k], k <= 2 ? s->fuse_want[k] : NULL,
                                s->att_str[k < 3 ? k : 0]);
                    if (k <= 2) s->give_tick[k] = s->live_ticks;
                }
            if (eq) fuse_dev_show(c, s, eq);
            if (s->state == LIVE) s->live_ticks++;
            if (eq)
                for (int k = 0; k < 3; k++) {
                    uint64_t it = coop_eq_item(eq, k);
                    atomic_store_explicit(&standin_items[i][k].frame, coop_sess_frame_no(), memory_order_relaxed);
                    atomic_store_explicit(&standin_items[i][k].actor, it, memory_order_relaxed);
                }
            // The PlayerPuppet stand-in: its items, made once, are taken out and put away
            // with the game's in-hand calls as its owner holds them (TotK Online's way, read for behaviour only):
            // nothing of the stand-in's own puts them back. Checked every 6 ticks.
            // Its main body asked for motion type 0 every tick (phive RigidBodyBase::requestChangeMotionType, 1.4.3
            // main+0xae4300 from 1.2.1's 0xe8be30, the same code; TotK Online does it, read for behaviour only), so
            // the physics does not push it about.
            if (s->state == LIVE && s->actor) {
                uint64_t body = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_actor_comps(s->actor) + 0x50) + 0x20) + 0x150);
                if (body) coop_guest_call(c, MOD_MAIN_BASE + 0xae4300, body, (uint64_t)(coop_swarm_holds_standin(s->actor) ? 2 : 0), 0, 0);
                if (s->live_ticks == 300 && coop_debug()) probe_standin_shooter(i, s->actor, me);   // (Probe A, above)
                lfx_standin_tick(c);   // its owner's Link's effects and sounds, carried ("A Link's effects and sounds")
                ew_standin_tick(c, i);   // its owner's Earthwake (coop_standin_fx.c, "The Earthwake")
                wave_standin_tick(c, i);   // its owner's shockwave (coop_standin_fx.c, "The shockwave")
                place_watch(i, s);          // its body held, and why
            }
            if (s->state == LIVE && s->source == SRC_NET) standin_eaten_hide(i, s);   // its owner's Link hidden while eaten (flags bit 14), or in another map
            // ... and its weapon's attack on while its owner's is (flags bit 13), every tick
            if (eq) {
                uint8_t att = (uint8_t)s->attack_want;
                if (LD8(eq + EQ_ATTACKING) != att) {
                    ST8(eq + EQ_ATTACKING, att);
                    static int said_a;
                    if (att && said_a++ < 10) rt_log("coop: stand-in: slot %d: its weapon's attack on, as its owner's", i);
                }
            }
            if (eq && s->live_ticks % 6 == 0) {
                static const uint64_t row[3] = {0, 3, 4};
                for (int k = 0; k < 3; k++) {
                    // An item its owner does not have: a new PlayerPuppet's EquipmentUser starts with this game's
                    // Link's weapon, bow or shield (the tour suite case: its owner had no shield, it had this game's
                    // Weapon_Shield_030). Made empty, as an emptied slot is (regive_gear, then let go of).
                    uint64_t has = coop_eq_item(eq, k);
                    if (has && !strcmp(s->gear_want[k], COOP_GEAR_NONE)) {
                        char hn[48];
                        rt_log("coop: stand-in: slot %d: gear slot %d holds %s, its owner none: emptied", i, coop_gear_slot[k], coop_actor_name(has, hn, sizeof hn));
                        old_item_now = !owner_reloaded(s);
                        regive_gear(c, eq, k, "", -1, 0, s->gear_str[k], NULL, s->att_str[k]);
                        continue;
                    }
                    if (!s->gear_want[k][0] || !strcmp(s->gear_want[k], COOP_GEAR_NONE)) continue;
                    // An item its owner holds that its slot here has lost (it broke or went in this game alone): made
                    // again, 2 s after the last give at the earliest, so a create still under way is not doubled. The
                    // gear follow above gives an item only when its owner's gear changes, so in the eleventh survey's
                    // Bokoblin run B's stand-in of player 1 held no shield from 68.5 s to the end while player 1 fought
                    // with it, and B asked to take the missing shield out every 6 ticks [read: both audits and B's log].
                    if (!has && coop_elem_held_burnt(s->actor, k)) {   // (it burned: its owner's gear says when its own goes)
                        static int said_b;
                        if (said_b++ < 20) rt_log("coop: stand-in: slot %d: gear slot %d holds nothing, its owner %s: not made again, it burned (its owner's gear says when its own goes)", i, coop_gear_slot[k], s->gear_want[k]);
                        s->give_tick[k] = s->live_ticks;   // (and 2 s more before the re-make below looks again)
                        continue;
                    }
                    if (!has && s->live_ticks - s->give_tick[k] >= 120) {
                        rt_log("coop: stand-in: slot %d: gear slot %d holds nothing, its owner %s: made again", i, coop_gear_slot[k], s->gear_want[k]);
                        regive_gear(c, eq, k, s->gear_want[k], -1, -1, s->gear_str[k], s->fuse_want[k], s->att_str[k]);
                        s->give_tick[k] = s->live_ticks;
                        continue;
                    }
                    int want = s->out_want >> k & 1, now = coop_gear_in_hand(c, eq, row[k]);
                    if (now < 0) break;
                    if (want == now) continue;
                    coop_gear_hand(c, eq, k, want);
                    static int said;
                    if (said++ < 40) rt_log("coop: stand-in: slot %d: %s %s", i, s->gear_want[k], want ? "taken out" : "put away");
                }
            }
            // Per slot: shared, the count went up once per slot each tick, so with two co-op Links only one ever came to
            // a multiple of 30, and one slot's tries used up or reset another's (code review, 2026-11-06).
            static int hand_ticks[COOP_MAX_PLAYERS], hand_said[COOP_MAX_PLAYERS] = {[0 ... COOP_MAX_PLAYERS - 1] = -1};
            if (coop_debug() && eq && ++hand_ticks[i] % 30 == 0) {
                static const uint64_t hand_of[3] = {0, 3, 4};
                int now = 0;
                for (int k = 0; k < 3; k++) now |= (coop_gear_in_hand(c, eq, hand_of[k]) > 0) << k;
                if ((now | s->out_want << 4) != hand_said[i])
                    rt_log("coop: puppet: slot %d holds %#x, owner %#x", i, now, s->out_want), hand_said[i] = now | s->out_want << 4;
            }
            if (s->state == LIVE && s->source == SRC_NET) arrow_copies(c, s);
            if (s->state == LIVE && s->source == SRC_NET && s->have_want) {
                // Its body is moved to its owner (to its place on what its owner rides: body_matrix): every tick
                // (below), or once it is that far off.
                float om[12];
                body_matrix(s, om);
                const float *bp = s->have_body ? s->body_pos : s->phys_pos;
                float dx = bp[0] - om[3], dy = bp[1] - om[7], dz = bp[2] - om[11];

                // Its body every tick: its own
                // root motion moved it 15-67 mm a frame, its mesh was drawn from that body, and snapped back at 10 cm
                // it went in a sawtooth, the drawn root's offset from its placing changing
                // by 20 mm a frame and up to 148 (play test: choppy on slow walks and jumps); every tick 8 mm, worst 17
                // (the suite's tour walk, stairs included, 2026-11-08).
                // ... or once it faces another way: the step writes the body's rotation before placement goes over
                // it, and a body left turned 12 degrees away flickered between the two.
                float rd = 0;
                for (int r = 0; s->have_body && r < 3; r++)
                    for (int k = 0; k < 3; k++) { float d = fabsf(s->body_rot[r * 3 + k] - om[r * 4 + k]); if (d > rd) rd = d; }
                static int said_body;
                if (coop_debug() && s->have_body && said_body++ % 300 == 0)
                    rt_log("coop: puppet: slot %d body %.2f %.2f %.2f, owner %.2f %.2f %.2f, rotation off %.3f", i, bp[0], bp[1], bp[2],
                           om[3], om[7], om[11], rd);
                if (coop_swarm_holds_standin(s->actor)) held_follow(c, s), s->since_snap++;   // (held: moved to its seat by its velocity)
                else if ((!s->have_phys && !s->have_body) || dx * dx + dy * dy + dz * dz > 0 || rd > 0.02f) snap(c, s), s->since_snap = 0;
                else s->since_snap++;
                static int said_snap;
                if (!said_snap++) rt_log("coop: puppet: slot %d follows its owner every tick", i);
                int k = s->nseen++ % 32;
                if (coop_rd(s->actor + COOP_ACTOR_POS, s->seen[k].pos, 12)) s->seen[k].ns = plat_now_ns();
                else s->seen[k].ns = 0;
            }
        }
    }
    players_publish();   // (the copy the overlay thread and the tests read: coop_name_tags, coop_player_places)
}

int coop_players_all(uint64_t *out, int max) {   // every live stand-in actor (contraption sync I16)
    int n = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS && n < max; i++)
        if (slots[i].state == LIVE && slots[i].actor) out[n++] = slots[i].actor;
    return n;
}

// A part an enemy drives, where its enemy's owner states it (coop_enemy_carry.c): held at that place as a reported
// object is, and not taken for one this game moved.
// The build a copy of an enemy drives (coop_enemy_carry.c), moved as the research says a remote contraption is: its
// root by speed, the rigid glue carrying the rest (research zonai/physics/README.md, "What to drive in the co-op sync"),
// and the whole build put at its owner's places at once when it is too far off for speed to close.
void coop_props_carry_hold(uint64_t a) { set_driven(a); }   // (held at another game's word: not moved here)
int coop_props_carry_speed(Cpu *c, uint64_t a, const float v[3], const float w[3]) {   // 0: it has no body
    uint64_t body = coop_main_body(a);
    if (!body) return 0;
    _Alignas(16) float lv[4] = {v[0], v[1], v[2], 0}, av[4] = {w[0], w[1], w[2], 0};
    set_driven(a);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)lv, 0, 0);   // SetLinearVelocity
    coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)av, 0, 0);   // SetAngularVelocity
    return 1;
}
// The whole build is put in one physics flush (research enemy/gaps/R79 8): each part's one body set at once with
// SetTransform (main+0x25a450, a request pushed on a lock-free ring the next flush applies, whatever the part's own
// calc does), and the actor's own put with flags 1 (main+0x45ce70 with flags 0 also arms a warp at the part's slot-50
// update, which may move it again a step later). The caller puts every part back to back, so no bond sees a step with
// its ends apart. The far test is the caller's, for the build as a whole (a part left out stays behind its glue).
// Returns the body put, 0 none.
uint64_t coop_props_carry_place(Cpu *c, uint64_t a, const float pos[3], const float rot[9]) {
    _Alignas(16) static float m[12];
    for (int row = 0; row < 3; row++) {
        for (int j = 0; j < 3; j++) m[row * 4 + j] = rot[row * 3 + j];
        m[row * 4 + 3] = pos[row];
    }
    set_driven(a);
    uint64_t body = coop_main_body(a);
    if (body) coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, body, (uint64_t)(uintptr_t)m, 0, 0);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, a, (uint64_t)(uintptr_t)m, 1, 0);
    memcpy((void *)(uintptr_t)(a + COOP_ACTOR_POS), pos, 12), memcpy((void *)(uintptr_t)(a + COOP_ACTOR_ROT), rot, 36);
    return body;
}
int coop_players_dkilled_has(uint64_t actor) { return dkilled_has(actor); }
