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

#include "cfg.h"
#include "coop_sess.h"
#include "coop_chars.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_far.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_notices.h"
#include "host.h"
#include "input.h"
#include "layout.h"
#include "platform/platform.h"

enum { FREE, WANTED, REQUESTED, LIVE, LET_GO };
enum { SRC_NET = 1 };
typedef struct {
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
    int ride_owner;                    // the owner's Link rides that player's object ride_id at ride_off (proxy_drive)
    uint64_t ride_actor;               // ... this game's actor of it (ride_resolve, on the tick; 0 none)
    uint32_t ride_gen;                 // ... and its id (actor +0x10) when found
    int ride_res_owner, ride_res_tick; // ... for which (owner, id) it was found, and when
    uint32_t ride_res_id;
    uint32_t ride_id;
    float ride_off[3];
    char fuse_want[3][COOP_FUSE_NAME], fuse_have[3][COOP_FUSE_NAME];   // weapon, bow, shield: the owner's fused material; as last made here
    CoopObj objs_want[COOP_OBJS];      // the owner's objects, as its OBJS packets last said (objs_receive)
    int objs_heard[COOP_OBJS];         // when each was last heard of
    int objs_first[COOP_OBJS];         // ... and first (taken_tick)
    uint64_t world;                    // its game's world (OBJS kind 9), 0 not stated yet: "What a leaving player's enemies dropped"
    struct {                           // their copies here (arrow_copies)
        uint32_t id;
        int state;                     // 0 free, 1 wanted, 2 requested, 3 live
        char name[48];
        uint8_t flags;                 // the owner's CoopObj.flags
        uint8_t blowing;               // set off here (its life taken): runs its own update to do so
        uint8_t launched;              // a beam's copy (beam_copy): 0 new, 1 its start known, 2 flying on its own
        float b0[3], bv[3];            // ... its start, and its speed
        float lpos[3], lrot[9];        // with COOP_OBJ_LOCAL: its place in the owner's bow's frame
        float pos[3], rot[9];
        _Alignas(16) uint8_t handle[0x40], link[0x40];
        uint64_t actor, ref;
        int ticks;
        int keep_until;                // (taken_tick) an object handed over to its new owner: kept while its first report comes
        uint8_t adopted;               // a copy enemy's own drop, paired with this object (adopt_for)
        int pick_wait;                 // (taken_tick) an adopted one no longer listed: kept until then for its pick-up here
        uint8_t trail;                 // an arrow's copy (arrow_trail): 0 not flown, 1 its trail made and flying, 2 ended
        int tstill;                    // ... ticks it has not moved
        float tlast[3];                // ... its place the tick before
        uint32_t gen;                  // its actor's own id (act_id) when it became the copy (0 not read: fuse_take_copy)
        char att_name[COOP_FUSE_NAME]; // what its owner's has fused to it, as this one was made ("A fused object lying in the world")
        int32_t life, att_life;        // ... and its owner's lives, 0 not known
        int32_t ex;                    // ... and its weapon's modifier (CoopObj.ex)
        int att_off;                   // (taken_tick) since when its owner's has something else fused to it, 0 not
        uint8_t life_set;              // bit 0: the weapon's put, bit 1: the material's
        uint8_t att;                   // its attachment state as last logged (fuse_take_copy)
        int fuse_until;                // (taken_tick) unlisted while a Fuse of it is under way here: kept until then
        int fuse_ticks;                // ticks its attachment state stood at 2 or 3 while its steps could run (copy_fuse_busy)
    } mir[COOP_OBJS];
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
    // Its owner's Earthwake (NetState.earthwake; ew_standin_tick): the last state heard and how far this game has
    // acted on it (ew_seen 0: nothing heard yet, taken as is and not played), the stand-in it was acted on for, whether
    // this game shot the stand-in's own grave for the owner's charge now under way, that grave, and the handle the
    // shoot call fills
    uint8_t ew_want, ew_have;
    int ew_seen, ew_shot;
    uint64_t ew_actor, ew_grave;
    _Alignas(16) uint8_t ew_handle[0x20];
    // ... its owner's Doton AS command (NetState.earthwake_as) as last heard and as last played on the stand-in, and
    // the XLink action slot it was set in (-1 none; ew_as_tick)
    uint8_t ew_as_want, ew_as_have;
    int ew_fx_slot;
    // ... its owner's PlayerShockWave shots (NetState.wave_*; wave_standin_tick): the count last heard and the count
    // played (wave_seen 0: nothing heard yet, taken as is), the stand-in they were played for, and the latest shot
    uint8_t wave_want, wave_have;
    int wave_seen;
    uint64_t wave_actor;
    uint32_t wave_key, wave_type;
    float wave_pos[3], wave_scale;
    // When its owner was last in a load by its heartbeat (plat_now_ns; 0 never): its gear is made again after one. An
    // old item it held is kept up to a second only in the 10 s after that (old_items_tick); else it goes at once. (Until
    // 2026-11-30 told by its world clock going back, which it never does: frame_rate.c.)
    _Atomic uint64_t owner_reload_ns;
    _Alignas(16) uint8_t gear_str[COOP_GEAR_SLOTS][0x60];   // the names handed to the creates, kept while they run
    int give_tick[3];                  // (a stand-in) live_ticks when its weapon, bow or shield was last given (item_kept)
} Slot;
static Slot slots[COOP_MAX_PLAYERS];
static int ride_owner_now;      // what this Link rides, for the state out (0 none; ride_carry)
static uint32_t ride_id_now;
static float ride_off_now[3];
static PlatMutex lock = PLAT_MUTEX_INIT;   // input fields, read by the calc wrapper on worker threads

// This PC's input as the game read it this poll (ov_input.c npad_states), for the relay.
static uint64_t local_buttons;
void coop_local_input(uint64_t buttons, int32_t lx, int32_t ly, int32_t rx, int32_t ry) {
    (void)lx, (void)ly, (void)rx, (void)ry;   // (the sticks were sent and read by nobody: dropped with packet version 32)
    local_buttons = buttons;
}



// ---- name tags over the other players' Links (drawn by ui/coop_tags.cpp with the overlay).
// The camera: PlayerCamera's position is the eye, its rotation's columns right, up and back (it looks along -Z);
// the vertical field of view is TOTK_COOP_TAG_FOV degrees (50 until it is found in the game).
// x, y: 0..1 of the screen (the overlay's guess, TOTK_COOP_TAG_FOV); world: the anchor (vk_tags.c projects it with the
// frame's own camera); id: the player's net id
typedef struct { float x, y, dist, world[3]; int id; char name[17]; } CoopTag;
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
            int coop_follow_hides(int net_id, uint64_t standin);   // coop_follow.c: the two Links stand as one, the stand-in not drawn: nor is its name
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
    char names[COOP_MAX_PLAYERS][17];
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
const int coop_gear_slot[COOP_GEAR_SLOTS] = {0, 7, 8, 9, 10, 11};   // weapon, bow, shield, head, body, legs
#define GEAR_WEAPON_CREATE 0xaf100c
#define GEAR_ARMOR_CREATE 0xc48ac0
#define GEAR_IN_HAND 0x3e322c    // (eq, 0 weapon / 3 bow / 4 shield): 1 when out; c4a5f4 passes 1 for it, else 2
#define EQ_ATTACKING 0x660       // EquipmentUser byte: 1 while the weapon's attack is on (a swing; TOTK_COOP_TEST_EQDIFF)
#define GEAR_TABLE 0x28
#define GEAR_NONE "-"            // on the wire: the slot is empty ("" is not known yet)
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
static _Atomic uint32_t n_fuse_made_gone, n_fuse_made_att;   // (this game's made objects fused here: gone, kept as the attachment)
// World objects (a copy, this game's made one, a placed one) that are this Link's gear's attachment now: one let go of
// again is sent as this game's made object (fuse_tick).
static struct { uint64_t actor; uint32_t gen; char name[48]; } fused_own[8];   // (gen: its id, act_id)
static int fused_own_n;
static uint32_t act_id(uint64_t a);   // (an actor's own id, below)
static int fused_own_has(uint64_t a, const char *nm) {
    for (int i = 0; i < 8; i++) if (a && fused_own[i].actor == a && fused_own[i].gen == act_id(a) && !strcmp(fused_own[i].name, nm)) return 1;
    return 0;
}

// ---- the host's world. Time of day: the world manager [main+0x3a83968] +0x98 is the time object; +0x28 the second
// of the day now (float, 0..86400), +0x48 the last time asked for. main+0x21cd794 (world manager, s0 = second of the
// day) asks for a new time, as AI node ExecuteWmSetTime does (hour * 3600 + minute * 60); the game applies it later
// (2026-11-04).
#define WM_SLOT 0x3a83968
#define WM_TIME 0x98
#define TIME_NOW 0x28
#define WM_SET_TIME 0x21cd794
#define TIME_FOLLOW_S 60.0f        // game seconds off the host before this game is set to its time (60 a real second)

static float day_seconds(void) {
    uint64_t tm = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + WM_SLOT) + WM_TIME);
    float t = -1;
    return tm && coop_rd(tm + TIME_NOW, &t, 4) && t >= 0 && t <= 86400.0f ? t : -1;
}

// Weather: the world manager wm = [[main+0x395dc20]]. AI query QueryWorldInfoCheckCurrentWeather reads the weather at
// an actor as main+0x1c2fd1c (main+0x4f8d60 (actor)), once main+0x21cd370 (wm) says it is ready (2026-11-04). That
// reading is the type one climate object fades TO, not what is on screen: while a force holds it gives the force back.
// Flowchart node OneShotWmSetWeatherForFlowchart forces a type with main+0x21d0798 (wm, type, flag): it writes the
// request buffer's +0xcd8, and flag bit 0 makes the change instant instead of a fade. OneShotWmResetWeatherForFlowchart
// gives the weather back to the forecast with main+0x21d0814 (wm, flag): +0xcd8 = -1. (main+0x21d0c18, called here as
// the release until 2026-11-18, is OneShotWmSetUsePlayerPosForEvent: it sets the request's bit 25, which the buffer
// flip keeps, and leaves the force on. Research weather/W1 sections 1 and 2.5.)
#define WX_SLOT 0x395dc20
#define WX_READY 0x21cd370
#define WX_CONTEXT 0x4f8d60
#define WX_AT 0x1c2fd1c
#define WX_FORCE 0x21d0798
#define WX_RELEASE 0x21d0814
static int32_t weather_now = -1;   // the weather at this PC's Link, read once a second
static int32_t weather_forced = -1;   // the host's weather this game was told to show (-1: the forecast's own)
static double weather_forced_at = -1;   // the world second weather_forced last changed (a force or a let-go), -1 never
static int weather_unsure = 1;         // weather_now is not to be sent: no read since this Link last jumped (weather_to_send)
static uint64_t weather_read_ns;   // when weather_now was last read (read_weather, from the player state's send while this game has a Link)
// (coop_elem.c: whether this game's storm rolls, for its heartbeat's COOP_CTR_HB_STORM) The weather at this Link, or -1
// while it is not known: from a jump of this Link until a read made after it (weather_unsure, as weather_to_send), and
// once the last read is over 3 s old, as read_weather runs only from the player state's send, every 30 ticks while this
// game has a Link, and keeps its last value through a load or any stretch it does not run (the lead's review of
// dea171818).
int coop_weather_now(void) { return weather_unsure || !weather_read_ns || plat_now_ns() - weather_read_ns > 3000000000ull ? -1 : weather_now; }
// ---- The weather's state (the tester's Talus play, 2026-11-20: the rocks gray in the guest's full rain, brown in the
// host's sun). The host's world was still fading into rain, its forecast climate object [W+0x248] 0>2 at 0.625 with
// no rain falling, while the guest showed full rain: it was forced to the host's type 2 with a fade (flag 0), and its
// time of day set to the host's a moment later ended that fade at once, 0.002 to 1.000 and the rain 0 to 1 between
// two probe lines, as facts/engine.md 11.2 has it [seen: the guest's log]. Sending the type alone, the guest can only
// be forced to the end of a change. So each game reads where its weather stands, the forecast climate object's from
// and to types (+0x2c, +0x30) and the fade (+0x34) [read: weather/W1 section 1; a forecast change fades [W+0x248]
// alone, measured 2026-11-18] and the rainfall (W's virtual +0x1f0, 0x15) [read], sends them, and the guest is pinned
// to the host's: main+0x21d08ac(s0 fade, x0 wm, x1 from, x2 type) writes the request's from (+0xce0), type (+0xcd8)
// and fade (+0xcdc) and its bit 33 [read: its code], and a force with a from and a fade both 0 or more sets the
// climate objects to them straight away (main+0x22f840, weather/W1 section 2.6) [read]. Pinned again each read (a
// second), so a time-of-day set or the game's own fade cannot run the guest ahead. Only the first pin goes through the
// setter: its request bit 33 ("instant") also sets the rainfall at its end at once (main+0x231420, the rain's ramp, takes
// the instant flag from bit 33 at main+0x22f1e8), and pinned each second with it the guest's rain stood at 1.7 and 2.0
// while the host's rose from 0.05 to 0.9 (the lead's fort play, build\overnight\fort-play-1) [read: research
// enemy/moves parts-and-rain.md section 3; seen: both logs]. The pinned branch applies from, type and fade without bit
// 33 (main+0x22f840 to main+0x22e5e0, every update while R+0xcdc and R+0xce0 are 0 or more) [read], so each pin after the
// first writes those three fields of the request the setter would write, R = wm+0x940 + idx * 0xd20 (idx [wm+0x2380],
// buffer 0 when it is 2 or more; the fields are carried across the buffer flip) [read], and the rain ramps at its own
// rate, from fade 0.65 on as the host's. (Written without the manager's lock, wm+0x20, that the setter takes: a torn
// write can give one update an old field with two new ones.) Let go with main+0x21d0954(wm),
// which clears the type, the from and the fade, so no pin is left behind for a later force [read: its code]; that
// release is instant (bit 33). The rainfall is not pinned: the game makes it from the climate objects [guess], and
// the sync audit compares it. And the rainfall is the host's own value, not the guest's derivation of it (cause A of
// PLAN.md "The hand play's shared causes": a copy deciding again what the owner decided): the rain's ramp,
// main+0x231420, rewrites the forecast climate object's +0x2b8 on every update from its own clock, and no setter or
// override of it exists [read: research enemy/moves parts-and-rain.md round 3], so the guest writes the host's +0x2b8
// into its own each tick while pinned; the next update moves it one ramp step at most before the next write. (The
// host's value comes once a second; between, the guest's own ramp steps from it.)
#define WX_PIN 0x21d08ac
#define WX_UNPIN 0x21d0954
// ---- The weather's fields (the coverage builder's Depths runs, 2026-11-22: the host in the Depths showed weather 0, its
// guest beside it was set to 2 and showed 9, CaveRain, with rain 0.09 against the host's 0). What the getter shows is
// one of W's climate objects, by the place's blends (research weather/W1 section 1): [W+0x258], the cave's, when W+0xfc
// is over 0.1; else [W+0x250], the below-height one, when W+0xf8 is over 0.5 (the Depths: 1.000 there in both games);
// else [W+0x240], an area's, when W+0xf4 is over 0.5; else [W+0x248], the forecast's. Each is updated from a cell of
// its own (main+0x229080 passes W+0x1f4 for the forecast's and W+0x208 for the below-height one), so in the Depths the
// host's [W+0x250] stood 0>0 while its forecast object faded 0>2 [read: main+0x229c3c to 0x229dac; seen: both games'
// probe lines]. But the request's force and pin reach all three (main+0x22d964 puts R+0xcd8 over each one's cell
// type), so the guest pinned to the host's forecast state had its own Depths object forced 0>2 too. So each game reads
// all three, and which one its own place shows (wx_k), the host sends them, and the guest is pinned to the host's
// state of the object its own place shows: the Depths' in the Depths, the forecast's on open ground. The cave's is not
// forced (main+0x233954 updates it) and is each game's own. The rainfall written each tick is the forecast's, and only
// while that is the one pinned. (At a blend between two objects, the guest is pinned to the one over the threshold.)
typedef struct { int8_t from, to; float fade; } WxObj;
static WxObj wx_obj[3] = {{-1, -1, -1}, {-1, -1, -1}, {-1, -1, -1}};   // [W+0x240] area, [W+0x248] forecast, [W+0x250] below height
static int wx_k = -1;     // the object this game's place shows: 0 area, 1 forecast, 2 below height (the Depths), 3 cave; -1 not read
static int wx_pin_k = -1; // the host's object this game is pinned to (by its own wx_k when it was pinned)
static float wx_k_at[3];  // where this Link stood when wx_k was read
static int wx_k_have;
static int wx_obj_read(uint64_t o, WxObj *x) {
    int32_t from = -1, to = -1;
    float fade = -1;
    x->from = x->to = -1, x->fade = -1;
    if (!o || !coop_rd(o + 0x2c, &from, 4) || !coop_rd(o + 0x30, &to, 4) || !coop_rd(o + 0x34, &fade, 4)) return 0;
    if (from < -1 || from > 100 || to < -1 || to > 100 || !(fade >= 0 && fade <= 1)) return 0;
    x->from = (int8_t)from, x->to = (int8_t)to, x->fade = fade;
    return 1;
}
static int8_t wx_from = -1, wx_to = -1;
static float wx_fade = -1, wx_rain = -1;
static int wx_have;
static int wx_pinned;   // this game's weather is pinned to the host's state (WX_PIN), not only forced to its type
// ---- The object the pin writes the host's rainfall into (the tester's play, 2026-11-22, build/sessions/20261122-200830:
// the guest, pinned to the host's forecast, ended a load, and the next tick [W+0x248] held 0x1400000000, no object;
// the pin wrote the rain to its +0x2b8 and the game crashed). The write goes only to the forecast climate object the
// last state read found whole: W's own vtable (main+0x3737b08, research weather/W1), the object's types and fade in
// range, its rainfall 0 to 4; and only while [W+0x248] still names it with the same first word. A load or a state read
// that does not find it whole forgets it, so after a load nothing is written until a read of the new world finds it.
#define WX_W_VT 0x3737b08
static uint64_t wx_rain_obj, wx_rain_vt;
// The weather manager's ready test, main+0x21cd370 (WX_READY) read in place: +0x60 bit 6 set and +0x64 bits 2 and 3
// clear [read: its code]. In place so the pin can test it every tick without a guest call.
static int wx_ready_now(uint64_t wx) {
    uint8_t b = 0;
    uint32_t f = 0;
    return wx && coop_rd(wx + 0x60, &b, 1) && (b >> 6 & 1) && coop_rd(wx + 0x64, &f, 4) && !(f & 0xc);
}
static void weather_state_read(Cpu *c, uint64_t wm) {
    uint64_t W = coop_rd_ptr(wm + 0xd0), vt = W ? coop_rd_ptr(W) : 0, o = W ? coop_rd_ptr(W + 0x248) : 0;
    int32_t from = -1, to = -1;
    float fade = -1, rain = -1;
    wx_have = 0, wx_rain_obj = 0;
    {   // (the fields: "The weather's fields" above)
        float bl[3] = {-1, -1, -1};
        wx_obj_read(W ? coop_rd_ptr(W + 0x240) : 0, &wx_obj[0]), wx_obj_read(o, &wx_obj[1]), wx_obj_read(W ? coop_rd_ptr(W + 0x250) : 0, &wx_obj[2]);
        wx_k = W && coop_rd(W + 0xf4, bl, 12) ? bl[2] > 0.1f ? 3 : bl[1] > 0.5f ? 2 : bl[0] > 0.5f ? 0 : 1 : -1;
        uint64_t me = coop_player_actor();
        wx_k_have = me && coop_rd(me + COOP_ACTOR_POS, wx_k_at, 12);
    }
    if (!vt || !o || !coop_rd(o + 0x2c, &from, 4) || !coop_rd(o + 0x30, &to, 4) || !coop_rd(o + 0x34, &fade, 4)) return;
    // (the rainfall itself: the forecast climate object's +0x2b8, which W's virtual +0x1f0 gives for 0x15 when no area
    // or height blend is on, below; not the blended reading, so the guest's own blends of its place still apply)
    (void)c;
    if (!coop_rd(o + 0x2b8, &rain, 4) || !(rain >= 0 && rain <= 4)) rain = -1;
    if (from < -1 || from > 100 || to < -1 || to > 100 || !(fade >= 0 && fade <= 1)) return;
    wx_from = (int8_t)from, wx_to = (int8_t)to, wx_fade = fade, wx_rain = rain, wx_have = 1;
    if (rain >= 0 && vt == MOD_MAIN_BASE + WX_W_VT && (wx_rain_vt = coop_rd_ptr(o))) wx_rain_obj = o;   // (the pin's object: above)
    static int said_vt;
    if (vt != MOD_MAIN_BASE + WX_W_VT && !said_vt++)
        rt_log("coop: weather: W's vtable is main+%#llx, not main+%#x: the host's rainfall is not written here", (unsigned long long)(vt - MOD_MAIN_BASE), WX_W_VT);
}

// (record, TOTK_COOP_DEBUG=1) What the weather is made of here, once a second from the first ready read, so the
// cause of the guest's rain while it read 0 can be told (research weather/W1 section 5, what each value settles is in
// its table). It reads and calls getters only; nothing is written. W = [wm+0xd0], the weather system:
// - getter: what read_weather read, and which of W's virtuals +0x180 / +0x188 gave it: main+0x1c2fd1c calls the
//   virtual +0xc8 of the object at ctx+0x20 and takes +0x188 when its bit 0 is set (+0x188 skips the cave climate);
// - cell: the forecast cell's own type, main+0x21c0710 ([W+0x220], u32 [W+0x1f0]), whatever the force;
// - blend: f32 W+0xf4 (area), W+0xf8 (below a height), W+0xfc (cave), which pick the climate object the getter reads;
// - the climate objects [W+0x240], [W+0x248], [W+0x250], [W+0x258] (the last is the cave's, which the force does not
//   reach): s32 +0x2c from type, +0x30 to type, f32 +0x34 the fade between them, s32 +0x44 what the getter returns;
// - rain: W's virtual +0x1f0 (W, 0x15, 0) and (W, 0x16, 0), f32, the blended rainfall the game's own wetting uses;
// - req: the request buffer R = wm+0x940 + idx * 0xd20, idx = [wm+0x2380] (buffer 0 when idx is 2 or more, as the
//   setters pick it): s32 +0xcd8 the forced type (-1 none), f32 +0xcdc and s32 +0xce0 (a pinned fade and from type
//   when both are 0 or more), the request word at +0 with bits 6 (cave), 25 (use player pos) and 33 (instant);
//   "other req" the same of the other buffer;
// - override: s32 [wm+0x2c10+0x44], a type that skips the force when 0 or more;
// - forced: the type this game was told to show (-1 none), so an unforced 0 can be told from an echoed one.
static void weather_probe(Cpu *c, uint64_t wm, uint64_t ctx, int32_t got) {
    uint64_t W = coop_rd_ptr(wm + 0xd0), vt = W ? coop_rd_ptr(W) : 0;
    if (!vt) return;
    int via = -1;
    uint64_t cfn = ctx ? coop_rd_ptr(coop_rd_ptr(ctx + 0x20) + 0xc8) : 0;
    if (cfn) via = (int)(coop_guest_call(c, cfn, ctx + 0x20, 0, 0, 0) & 1);
    uint32_t cell_idx = 0;
    coop_rd(W + 0x1f0, &cell_idx, 4);
    // The getter's first argument is the table pointer held at W+0x220: each caller of main+0x21c0710 loads
    // [W+0x220] into x0 (main+0x4a5744 among them). It reads [[table + idx*0x178]+0x150] (entry 0 when idx is over
    // 0x33) and that node's +0x8c with no check. This probe first passed W+0x220 itself, and on 2026-11-18 both games
    // died on the load screen reading through it. The same reads are made here first, and the call is skipped
    // (cell -9) unless they succeed (while a save loads the table may not be there yet).
    int32_t cell = -9;
    uint64_t table = coop_rd_ptr(W + 0x220);
    uint64_t entry = table ? coop_rd_ptr(table + (cell_idx > 0x33 ? 0 : cell_idx * 0x178ull)) : 0;
    uint64_t node = entry ? coop_rd_ptr(entry + 0x150) : 0;
    uint8_t flags = 0;
    int ok = node && coop_rd(node + 0x8c, &flags, 1) && coop_rd(node + 0x60, &(uint32_t){0}, 4);
    // (with +0x8c bit 0 clear the getter goes on: p = [node+0x18] when [node+0x10] is set, and when [p+0xc] equals
    // [node+0x20] it calls the virtual at [[[p]]] on [p] and starts again from the node that answers. That first step's
    // reads are made here too; the nodes after it are not)
    if (ok && !(flags & 1) && coop_rd_ptr(node + 0x10)) {
        uint64_t p = coop_rd_ptr(node + 0x18), o = 0;
        uint32_t pc = 0, n20 = 0;
        if (p && (!coop_rd(p + 0xc, &pc, 4) || !coop_rd(node + 0x20, &n20, 4))) ok = 0;
        else if (p && pc == n20 && (o = coop_rd_ptr(p)) && !coop_rd_ptr(coop_rd_ptr(o))) ok = 0;
    }
    if (ok) cell = (int32_t)(uint32_t)coop_guest_call(c, MOD_MAIN_BASE + 0x21c0710, table, cell_idx, 0, 0);
    float blend[3] = {-1, -1, -1};
    coop_rd(W + 0xf4, blend, 12);
    float rain[2] = {-1, -1};
    uint64_t rfn = coop_rd_ptr(vt + 0x1f0);
    if (rfn) {   // (a float result, read from s0; the vector register is put back as coop_mount.c call_fv does)
        __uint128_t v0 = c->v[0];
        for (int k = 0; k < 2; k++) {
            coop_guest_call(c, rfn, W, 0x15 + k, 0, 0);
            uint32_t bits = (uint32_t)c->v[0];
            memcpy(&rain[k], &bits, 4);
        }
        c->v[0] = v0;
    }
    char objs[4][64];
    for (int k = 0; k < 4; k++) {
        uint64_t o = coop_rd_ptr(W + 0x240 + 8ull * k);
        int32_t from = -9, to = -9, out = -9;
        float fade = -1;
        if (o) coop_rd(o + 0x2c, &from, 4), coop_rd(o + 0x30, &to, 4), coop_rd(o + 0x34, &fade, 4), coop_rd(o + 0x44, &out, 4);
        if (o) snprintf(objs[k], sizeof objs[k], "%d>%d %.3f out %d", from, to, fade, out);
        else snprintf(objs[k], sizeof objs[k], "none");
    }
    // (both buffers: the wm update flips them and hands the old one to the weather update, and the flip clears bits 6
    // and 33 in the new one, so where this tick falls in the frame decides which holds them; research weather/W1 2.4)
    uint32_t idx = 0;
    coop_rd(wm + 0x2380, &idx, 4);
    char req[2][96];
    for (int k = 0; k < 2; k++) {
        uint32_t b = k == 0 ? (idx < 2 ? idx : 0) : (idx < 2 ? 1 - idx : 1);
        uint64_t R = wm + 0x940 + b * 0xd20ull, word = 0;
        int32_t r_type = -9, r_from = -9;
        float r_fade = -9;
        coop_rd(R, &word, 8), coop_rd(R + 0xcd8, &r_type, 4), coop_rd(R + 0xcdc, &r_fade, 4), coop_rd(R + 0xce0, &r_from, 4);
        snprintf(req[k], sizeof req[k], "%u type %d fade %.3f from %d word %016llx (b6 %d b25 %d b33 %d)", b, r_type, r_fade,
                 r_from, (unsigned long long)word, (int)(word >> 6 & 1), (int)(word >> 25 & 1), (int)(word >> 33 & 1));
    }
    int32_t over = -9;
    coop_rd(wm + 0x2c10 + 0x44, &over, 4);
    rt_log("coop: weather: probe: getter %d via %s; cell %d; blend %.3f %.3f %.3f; obj240 %s; obj248 %s; obj250 %s; "
           "obj258 %s; rain 0x15 %.4f 0x16 %.4f; req %s; other req %s; override %d; forced %d",
           got, via < 0 ? "?" : via ? "+0x188" : "+0x180", cell, blend[0], blend[1], blend[2], objs[0], objs[1], objs[2],
           objs[3], rain[0], rain[1], req[0], req[1], over, weather_forced);
}

static void read_weather(Cpu *c, uint64_t me) {
    static int t, jumped_at = -1000;
    static float last_p[3];
    static int have_p;
    float p[3];
    ++t;
    if (coop_rd(me + COOP_ACTOR_POS, p, 12)) {   // (a jump of 50 m in a tick: a travel, or a test put and its undo)
        float dx = p[0] - last_p[0], dy = p[1] - last_p[1], dz = p[2] - last_p[2];
        if (have_p && dx * dx + dy * dy + dz * dz > 50.0f * 50.0f) jumped_at = t, weather_unsure = 1;
        memcpy(last_p, p, 12), have_p = 1;
    }
    if (t % 30) return;
    uint64_t wx = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + WX_SLOT));
    if (!wx || !(coop_guest_call(c, MOD_MAIN_BASE + WX_READY, wx, 0, 0, 0) & 1)) { weather_now = -1; return; }
    uint64_t ctx = coop_guest_call(c, MOD_MAIN_BASE + WX_CONTEXT, me, 0, 0, 0);
    int32_t w = ctx ? (int32_t)(uint32_t)coop_guest_call(c, MOD_MAIN_BASE + WX_AT, ctx, 0, 0, 0) : -1;
    if (w != weather_now) rt_log("coop: weather here is now %d", w);
    weather_now = w, weather_read_ns = plat_now_ns();
    weather_state_read(c, wx);   // (the weather's state, above)
    weather_unsure = t - jumped_at <= 30;   // (a read within 30 ticks of a jump may still give the place left: below)
    if (coop_debug()) weather_probe(c, wx, ctx, w);
}

// The weather this game sends: the last read, or -1 (unknown) from a jump of this Link (50 m in a tick) until a read
// made more than 30 ticks after it. A read is made every 30 ticks, and in the third step 4a runs the host sent the far
// place's weather (0) from its own camp both ways:
// - the -Broken run's last read before the travel back was made far away, and was sent from the camp until the next;
// - in the plain run the test put was undone the next frame, and the read 3 ticks later, at the camp, still gave the
//   far place's 0; the read 30 ticks after gave 3.
// The guest was set to 0 and then to the host's 3 again, and showed 0 for 16 s of that fade. A guest given -1 while
// near keeps what it was set to (coop_players_tick, the weather follow).
static int32_t weather_to_send(void) { return weather_unsure ? -1 : weather_now; }

static uint64_t guest_call6f(Cpu *c, uint64_t fn, float f0, float f1, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5);
// The guest pinned to the host's weather state (above), once a second as the host's state comes: 1 pinned.
// Test (TOTK_COOP_TEST_WEATHER=<world s>,<type>): at that world second the host, a game with no host above it, forces
// its own weather to that type with a fade (WX_FORCE, flag 0: the game's own request, as the flowchart node makes it),
// so a scripted run has a weather change for the guest's pin to follow and the sync audit's weather-state to judge.
static void weather_test(Cpu *c, int have_host) {
    static int done;
    static double at = -1;
    static int type = -1;
    if (done) return;
    if (at < 0) {
        const char *v = cfg_get("TOTK_COOP_TEST_WEATHER");
        if (!v || !*v) { done = 1; return; }
        at = atof(v);
        const char *cm = strchr(v, ',');
        type = cm ? atoi(cm + 1) : 2;
    }
    if (have_host || frame_step_world_us() / 1e6 < at) return;
    uint64_t wx = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + WX_SLOT));
    if (!wx || !(coop_guest_call(c, MOD_MAIN_BASE + WX_READY, wx, 0, 0, 0) & 1)) return;
    done = 1;
    coop_guest_call(c, MOD_MAIN_BASE + WX_FORCE, wx, (uint64_t)(uint32_t)type, 0, 0);
    rt_log("coop: test: weather: this game (the host) asks for weather %d with a fade at world %.1f s", type, frame_step_world_us() / 1e6);
}
static int pin_host_weather(Cpu *c, const NetState *h) {
    uint64_t wx = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + WX_SLOT));
    if (!wx || !h->wx_have) return 0;
    // (this game in a load, or its weather manager not ready: the pin is held as it is, with no guest call and no write
    // to the manager or its objects, and the rain's object is forgotten until a state read finds the new one. 1, not 0:
    // 0 would send the tick to follow_host_weather, whose calls act on the same manager)
    if (coop_sess_loading() || !wx_ready_now(wx)) { wx_rain_obj = 0; return 1; }
    {   // (this Link 50 m or more from where its place's field was read: the pin is kept as it is until the next read.
        // It does not cover a test put: in both split runs the guest, put into the Depths, was pinned in the put's own
        // tick, whose place is the old one, and its own game's below-height blend read 0 for two more reads while the
        // Depths loaded; its getter read 9 once, with no rain falling. PLAN.md "The survey's forced moves" 3)
        uint64_t me = coop_player_actor();
        float p[3];
        if (me && coop_rd(me + COOP_ACTOR_POS, p, 12) && (!wx_k_have || (p[0] - wx_k_at[0]) * (p[0] - wx_k_at[0]) + (p[1] - wx_k_at[1]) * (p[1] - wx_k_at[1]) +
                                                          (p[2] - wx_k_at[2]) * (p[2] - wx_k_at[2]) > 50.0f * 50.0f))
            return 1;
    }
    // (the host's state of the climate object this game's own place shows: "The weather's fields" above; the forecast's
    // when this place's is not read or is the cave's, which no force reaches)
    int k = wx_k == 0 || wx_k == 2 ? wx_k : 1;
    int8_t hf = k == 0 ? h->wx_a_from : k == 2 ? h->wx_l_from : h->wx_from, ht = k == 0 ? h->wx_a_to : k == 2 ? h->wx_l_to : h->wx_to;
    float hd = k == 0 ? h->wx_a_fade : k == 2 ? h->wx_l_fade : h->wx_fade;
    if (k != 1 && (ht < 0 || hf < 0 || !(hd >= 0 && hd <= 1))) k = 1, hf = h->wx_from, ht = h->wx_to, hd = h->wx_fade;   // (a host that sent no such field)
    if (ht < 0 || hf < 0 || ht > 100 || hf > 100 || !(hd >= 0 && hd <= 1)) return 0;
    static int8_t f0 = -9, t0 = -9;
    static float d0 = -9;
    static uint64_t last_ms;
    uint64_t now_ms = plat_now_ns() / 1000000;
    if (wx_pinned && k == 1 && h->wx_rain >= 0 && h->wx_rain <= 4) {   // (the host's rainfall, each tick, while its forecast is the one pinned: above)
        uint64_t W = coop_rd_ptr(wx + 0xd0), o = W && coop_rd_ptr(W) == MOD_MAIN_BASE + WX_W_VT ? coop_rd_ptr(W + 0x248) : 0;
        float r = h->wx_rain, now = -1;
        // (only the object the last state read found whole, still named and still the same kind, its rain still read
        // as rain: "The object the pin writes the host's rainfall into" above)
        if (o && o == wx_rain_obj && coop_rd_ptr(o) == wx_rain_vt && coop_rd(o + 0x2b8, &now, 4) && now >= 0 && now <= 4)
            memcpy((void *)(uintptr_t)(o + 0x2b8), &r, 4);
    }
    if (wx_pinned && k == wx_pin_k && hf == f0 && ht == t0 && fabsf(hd - d0) < 0.001f && now_ms - last_ms < 1000) return 1;
    if (!wx_pinned) guest_call6f(c, MOD_MAIN_BASE + WX_PIN, hd, 0, wx, (uint64_t)(uint32_t)(int32_t)hf, (uint64_t)(uint32_t)(int32_t)ht, 0, 0, 0);
    else {   // (the request's pinned fields, without bit 33: above)
        uint32_t idx = 0;
        coop_rd(wx + 0x2380, &idx, 4);
        uint64_t R = wx + 0x940 + (idx < 2 ? idx : 0) * 0xd20ull;
        int32_t from = hf, to = ht;
        float fade = hd;
        memcpy((void *)(uintptr_t)(R + 0xcdc), &fade, 4), memcpy((void *)(uintptr_t)(R + 0xce0), &from, 4), memcpy((void *)(uintptr_t)(R + 0xcd8), &to, 4);
    }
    static int said;
    static const char *const kn[3] = {"an area's", "the forecast's", "the below-height (the Depths')"};
    if (said < 40 && (ht != t0 || hf != f0 || !wx_pinned || k != wx_pin_k || (hd < 1 && fabsf(hd - d0) >= 0.1f)))
        said++, rt_log("coop: weather: pinned to the host's %s: %d>%d at %.3f (its rain %.2f; here %d>%d at %.3f, rain %.2f)", kn[k], hf, ht,
                       hd, h->wx_rain, wx_from, wx_to, wx_fade, wx_rain);
    if (!wx_pinned || weather_forced != ht) weather_forced_at = frame_step_world_us() / 1e6;   // (the sync audit's allowance)
    f0 = hf, t0 = ht, d0 = hd, last_ms = now_ms, wx_pinned = 1, weather_forced = ht, wx_pin_k = k;
    return 1;
}
// Set again every 2 s while the weather here is not the host's: set once, it went back to this game's forecast (it
// read 0, 3, 1, 0 and 2 while the host's stayed 7).
static void follow_host_weather(Cpu *c, int32_t host) {   // host -1: no host (alone, or it left)
    uint64_t wx = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + WX_SLOT));
    static uint64_t last_ms;
    uint64_t now_ms = plat_now_ns() / 1000000;
    if (coop_sess_loading()) return;   // (no calls on the weather manager in a load: pin_host_weather's hold above)
    if (wx && host < 0 && wx_pinned) {   // (a pin is let go of with the from and fade too: none left for a later force)
        rt_log("coop: weather back to this game's forecast (the pin let go of, at once)");
        coop_guest_call(c, MOD_MAIN_BASE + WX_UNPIN, wx, 0, 0, 0);
        wx_pinned = 0, weather_forced = -1, weather_forced_at = frame_step_world_us() / 1e6;
        return;
    }
    if (wx && host >= 0 && wx_pinned) {   // (pinned before, the host's state not sent now: the type alone from here)
        coop_guest_call(c, MOD_MAIN_BASE + WX_UNPIN, wx, 0, 0, 0);
        wx_pinned = 0, weather_forced = -1;
    }
    int again = host >= 0 && host == weather_forced && weather_now >= 0 && weather_now != host && now_ms - last_ms > 2000;
    if (!wx || (host == weather_forced && !again)) return;
    last_ms = now_ms;
    if (host < 0) {
        rt_log("coop: weather back to this game's forecast");
        coop_guest_call(c, MOD_MAIN_BASE + WX_RELEASE, wx, 0, 0, 0);   // (flag 0: back over a fade, as it was forced)
    } else {
        static int said;
        if (said++ < 40) rt_log("coop: weather %d, the host's %d: set to the host's%s", weather_now, host, again ? " (again)" : "");
        // (flag 0, a fade: in the second and third camp plays the forced climate objects faded at the rate of the
        // host's own fade, which began within a second of this force, and nothing pinned them; the instant flag would
        // put full rain here while the host's still came on. weather_probe's lines, research weather/W1 section 6)
        coop_guest_call(c, MOD_MAIN_BASE + WX_FORCE, wx, (uint64_t)(uint32_t)host, 0, 0);
    }
    if (host != weather_forced) weather_forced_at = frame_step_world_us() / 1e6;   // (the sync audit's fade allowance)
    weather_forced = host;
}

static int set_day_seconds(Cpu *c, float t) {
    uint64_t wm = coop_rd_ptr(MOD_MAIN_BASE + WM_SLOT);
    if (!wm) return 0;
    // (fmodf, not subtraction loops: at +Inf or a float of about 2^41 and more, subtracting a day gave the same value
    // back and the loop never ended; the host's time is also checked as it comes in, coop_net.c state_clean)
    if (!isfinite(t)) return 0;
    t = fmodf(t, 86400.0f);
    if (t < 0) t += 86400.0f;
    if (t >= 86400.0f) t = 0;
    __uint128_t v0 = c->v[0];
    uint32_t bits;
    memcpy(&bits, &t, 4);
    c->v[0] = bits;
    coop_guest_call(c, MOD_MAIN_BASE + WM_SET_TIME, wm, 0, 0, 0);
    c->v[0] = v0;
    return 1;
}

// The guest's own clock: how far it was from the host's when the session began, given back when it ends, so the
// guest's world (and save) keeps its own time of day.
static int time_following;
static float own_offset;

static void follow_host_time(Cpu *c, float host) {
    static uint64_t last_ns, mine_at;
    static float last_mine = -1;
    float mine = day_seconds();
    if (mine < 0 || host < 0) return;
    // Not while this game's clock stands (a fast travel's load, a menu): set every second all through a load, the
    // load hung, and the game came back only once it stopped (a play session, 2026-11-06: "this Link is paused"
    // and "set to the host's" every second). The clock has to have moved since the last look, 0.5 s or more ago.
    uint64_t t = plat_now_ns();
    if (t - mine_at < 500000000ull) return;
    int clock_runs = last_mine >= 0 && mine != last_mine;
    last_mine = mine, mine_at = t;
    if (!clock_runs) return;
    // ... nor while the host's stands (its map or a menu open): this game's clock ran a minute ahead each second and
    // was set back, and the sky, light and weather jumped with it, the frame rate dropping at each (a play session,
    // 2026-11-08: the map open in both games, then closed in one). Its time unchanged for 2 s: it stands. (0.9 s was
    // too short: in the Depths at a low frame rate the clock moved in steps about a second apart, the host's clock read
    // as standing most of the time, and this game fell 5 game minutes behind it.)
    static float last_host = -1;
    static uint64_t host_at;
    if (host != last_host) last_host = host, host_at = t;
    if (t - host_at > 2000000000ull) return;
    float d = host - mine;
    if (d > 43200.0f) d -= 86400.0f;
    if (d < -43200.0f) d += 86400.0f;
    if (!time_following) time_following = 1, own_offset = -d;
    uint64_t now = plat_now_ns();
    // (checked once a second: every 5 s, with the host's clock stopped in a menu, this game ran up to 3 game minutes
    // ahead and jumped back; the sync audit, fuse test, 2026-11-06)
    if (fabsf(d) < TIME_FOLLOW_S || now - last_ns < 1000000000ull) return;
    last_ns = now;
    static int said;
    if (said++ < 40) rt_log("coop: time of day %.0f s, the host's %.0f s: set to the host's", mine, host);
    set_day_seconds(c, host);
}

static void own_time_back(Cpu *c) {   // the session ended here: this game's own clock again
    float mine = day_seconds();
    if (!time_following || mine < 0) return;
    time_following = 0;
    rt_log("coop: time of day back to this game's own (%.0f s from the host's)", own_offset);
    if (fabsf(own_offset) >= TIME_FOLLOW_S) set_day_seconds(c, mine + own_offset);
}

// Test (TOTK_COOP_TEST_TIME=<world s>,<day s>): at that world second the host, a game with no host above it, asks for
// that time of day (set_day_seconds, the game's own request), and the guest follows it as it follows any host's clock
// (follow_host_time). The enemy survey's night-only forms (tools/coop/survey_places.ps1, the stal-night case): the camp
// save starts at about 7:03 (its audit's tod 25400 s), when a night-only Stalnox is not made.
static void time_test(Cpu *c, int have_host) {
    static int done;
    static double at = -1;
    static float day = -1;
    if (done) return;
    if (at < 0) {
        const char *v = cfg_get("TOTK_COOP_TEST_TIME");
        const char *cm = v ? strchr(v, ',') : NULL;
        if (!cm) { done = 1; return; }
        at = atof(v), day = (float)atof(cm + 1);
    }
    if (have_host || frame_step_world_us() / 1e6 < at || day_seconds() < 0) return;
    done = 1;
    float was = day_seconds();
    int ok = set_day_seconds(c, day);
    rt_log("coop: test: time: this game (the host) asks for day second %.0f at world %.1f s (it was %.0f): %s", day, frame_step_world_us() / 1e6, was, ok ? "asked" : "no world manager");
}

// Which of the synced slots an item belongs to, from its actor name; -1 for the rest (sheath, quiver, devices).
static int gear_kind(const char *n) {
    size_t len = strlen(n);
    if (!strncmp(n, "Weapon_Sword_", 13) || !strncmp(n, "Weapon_Lsword_", 14) || !strncmp(n, "Weapon_Spear_", 13)) return 0;
    if (!strncmp(n, "Weapon_Bow_", 11)) return 1;
    if (!strncmp(n, "Weapon_Shield_", 14)) return 2;
    if (!strncmp(n, "Armor_", 6) && len > 5) {
        if (!strcmp(n + len - 5, "_Head")) return 3;
        if (!strcmp(n + len - 6, "_Upper")) return 4;
        if (!strcmp(n + len - 6, "_Lower")) return 5;
    }
    return -1;
}

// A Player's EquipmentUser as the game finds it: [[actor+0x228]+0x230], the actor's component table's field (main+0x6c5400
// and main+0xbb0290 pass it to main+0x3e322c, read in Ghidra 2026-11-19; the enemy code reads the same field), or 0.
// It was found before by a word equal to the actor in the first 0x400 bytes of an EquipmentUser whose gear the game made:
// in the second survey's CaveMaster run (game B) the stand-in made again after its Player went away was matched so at its
// claim to memory whose row 3 held a float 1.0 where the reference object is, and main+0x3e322c, asked by give_gear
// whether its bow was in hand, read that as a pointer (FATAL in main+0x3e322c, x19 its row 3 at +0x68) [read: the FATAL's
// registers and memory]. Whether that memory was the new Player's EquipmentUser not built yet or an object at an address
// an old one had held is not known [guess: the latter]; the claim's log line names the field's EquipmentUser to settle it.
static uint64_t eq_field(uint64_t actor) { return actor ? coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x230) : 0; }
// A row reads as main+0x3e322c reads it, without a fault: the actor link at +0x20 + row * 0x18 (row 0 for a row past
// 7), its id (+0x10) -1, or its reference object (+8) readable at +0x40 and +0x48 and, when that id is the object's
// (+0x48), the object's actor (+0x40) 0 or readable at its state (+0x24).
static int eq_row_ok(uint64_t eq, uint64_t row) {
    uint64_t link = eq + 0x20 + 0x18 * (row < 8 ? row : 0), ref = 0, rr[2], a;
    uint32_t id = 0, st = 0;
    if (!eq || !coop_rd(link + 0x10, &id, 4)) return 0;
    if (id == ~0u) return 1;
    if (!coop_rd(link + 8, &ref, 8) || !ref || !coop_rd(ref + 0x40, rr, sizeof rr)) return 0;
    a = rr[0];
    return (uint32_t)rr[1] != id || !a || coop_rd(a + 0x24, &st, 4);
}
// An EquipmentUser reads as one: its rows 0, 3 and 4, which the game itself asks main+0x3e322c of on every Player
// (main+0xbb0290, main+0x6c5400), read as links. One that does not is not handed to the game's calls.
static int eq_rows_ok(uint64_t eq) { return eq_row_ok(eq, 0) && eq_row_ok(eq, 3) && eq_row_ok(eq, 4); }
// main+0x3e322c (eq, row): 1 when the row's item is in hand, 0 when not, -1 when eq does not read as an EquipmentUser
// (logged, the call not made).
static int gear_in_hand(Cpu *c, uint64_t eq, uint64_t row) {
    if (!eq_row_ok(eq, row)) {
        static int said;
        if (said++ < 20) rt_log("coop: gear: %llx does not read as an EquipmentUser (row %llu asked): not asked whether it is in hand", (unsigned long long)eq, (unsigned long long)row);
        return -1;
    }
    return (int)(coop_guest_call(c, MOD_MAIN_BASE + GEAR_IN_HAND, eq, row, 0, 0) & 1);
}

// The actor an EquipmentUser row holds, or 0. Each row is an actor link (+8 its reference object, +0x10 an id), at
// GEAR_TABLE - 8; it holds an actor only by the game's own test of a link (main+0x1b2f20, the draw's test of a slot,
// read in Ghidra 2026-11-19): the id is not -1 and is the reference object's (+0x48), whose actor (+0x40) is not going
// away (state 7 to 11). A row emptied, or left on an actor deleted, keeps its reference object, and a new actor made
// at the freed address reads as its actor: in PLAN step 6's west run (build/step6/west, game B) the stand-in of player
// 1 was left on its deleted Weapon_Sword_168, an enemy copy's new Weapon_Sword_103 was made there 0.3 s later, and this
// code took the copy's sword for the stand-in's, "emptied" the stand-in of it and deleted it as its old item, twice.
static uint64_t gear_row_actor(uint64_t eq, int row) {
    uint64_t link = eq + GEAR_TABLE - 8 + 0x18 * (uint64_t)row, ref = eq ? coop_rd_ptr(link + 8) : 0, a;
    uint32_t id = ~0u, rid = 0;
    int32_t st = -1;
    if (!ref || !coop_rd(link + 0x10, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    a = coop_rd_ptr(ref + 0x40);
    return a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && (st < 7 || st > 11) ? a : 0;
}

// What an EquipmentUser holds now, per synced slot (GEAR_NONE for an empty one).
static void eq_gear(uint64_t eq, char now[COOP_GEAR_SLOTS][32]) {
    for (int k = 0; k < COOP_GEAR_SLOTS; k++) strcpy(now[k], GEAR_NONE);
    for (int row = 0; row < 24; row++) {
        char nm[32];
        coop_actor_name(gear_row_actor(eq, row), nm, sizeof nm);
        int k = nm[0] ? gear_kind(nm) : -1;
        if (k >= 0) memcpy(now[k], nm, 32);
    }
}

static void read_my_gear(uint64_t eq) {
    char now[COOP_GEAR_SLOTS][32];
    eq_gear(eq, now);
    for (int k = 0; k < COOP_GEAR_SLOTS; k++)
        if (strcmp(now[k], my_gear[k])) {
            rt_log("coop: my gear slot %d is now %s", coop_gear_slot[k], now[k]);
            memcpy(my_gear[k], now[k], 32);
        }
}

// The string shape the creates take: +0 pointer to the text, +8 capacity 64, the text kept here.
static uint64_t gear_string(uint8_t st[0x60], const char *text) {
    memset(st, 0, 0x60);
    snprintf((char *)st + 0x10, 0x40, "%s", text);
    uint64_t tp = (uint64_t)(uintptr_t)(st + 0x10);
    int32_t cap = 0x40;
    memcpy(st, &tp, 8), memcpy(st + 8, &cap, 4);
    return (uint64_t)(uintptr_t)st;
}

// Makes slot k of a remote Link's EquipmentUser the item name ("" empties a weapon slot), as c4a5f4 would from a save.
// out (weapons): 1 in hand, 0 put away, -1 as this Link has it now.
static void give_gear(Cpu *c, uint64_t eq, int k, const char *name, int dye, int out_want, uint8_t st[0x60], const char *fuse,
                      uint8_t att_st[0x60]) {
    uint64_t slot = (uint64_t)coop_gear_slot[k], np = gear_string(st, name);
    uint64_t saved_x[31], sp0 = c->sp;
    memcpy(saved_x, c->x, sizeof saved_x);
    if (k <= 2) {
        static const uint64_t hand_of[3] = {0, 3, 4};
        int out = out_want >= 0 ? out_want : (gear_in_hand(c, eq, hand_of[k]) > 0);
        uint64_t att = gear_string(att_st, fuse ? fuse : "");
        uint64_t sp = (sp0 - 0x100) & ~0xfull;
        uint64_t stack[6] = {0, 0, 0, (uint64_t)(uint32_t)-1, 0, (uint64_t)(uint32_t)-1};   // arguments 9..14
        memcpy((void *)(uintptr_t)sp, stack, sizeof stack);
        c->sp = sp;
        rt_call(c, MOD_MAIN_BASE + GEAR_WEAPON_CREATE, 8, eq, slot, np, (uint64_t)(out ? 1 : 2), (uint64_t)(uint32_t)-1,
                (uint64_t)(uint32_t)-1, att, (uint64_t)1);
    } else {
        c->sp = (sp0 - 0x100) & ~0xfull;
        rt_call(c, MOD_MAIN_BASE + GEAR_ARMOR_CREATE, 6, eq, slot, np, (uint64_t)(uint32_t)dye, (uint64_t)0, (uint64_t)1);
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
// An EquipmentUser is this actor's now (a reloaded save makes new ones, and an actor can come back at an old address).
static int eq_points_to(uint64_t eq, uint64_t actor) { return eq && eq == eq_field(actor); }
// The actor's EquipmentUser, 0 when it has none or it does not read as one yet (eq_rows_ok; logged).
static uint64_t eq_of_actor(uint64_t actor) {
    uint64_t eq = eq_field(actor);
    if (!eq || eq_rows_ok(eq)) return eq;
    static int said;
    if (said++ < 20) rt_log("coop: gear: the EquipmentUser %llx of %llx does not read as one (a row's reference object cannot be read): left alone", (unsigned long long)eq, (unsigned long long)actor);
    return 0;
}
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
    if (me) keep_player_eq(me, eq_of_actor(me));   // a new Player's gear is being built: the field may just have moved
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
    const char *want = strcmp(s->gear_want[k], GEAR_NONE) ? s->gear_want[k] : "";
    if (k > 2 && addr == MOD_MAIN_BASE + 0xc4961c && want[0]) c->x[3] = (uint64_t)(uint32_t)(int32_t)s->dye_want[k];   // the owner's dye
    if (k <= 2 && addr == MOD_MAIN_BASE + GEAR_WEAPON_CREATE && want[0]) c->x[6] = gear_string(s->att_str[k], s->fuse_want[k]);   // its material
    if (k > 2 && addr == MOD_MAIN_BASE + 0xc4961c) s->dye_made[k] = (int8_t)(int32_t)c->x[3];   // (as the create gets them)
    if (k <= 2 && addr == MOD_MAIN_BASE + GEAR_WEAPON_CREATE) {
        uint64_t ap = coop_rd_ptr(c->x[6]);
        memset(s->fuse_made[k], 0, sizeof s->fuse_made[k]);
        if (ap) coop_rd(ap, s->fuse_made[k], sizeof s->fuse_made[k] - 1);
    }
    if (!strcmp(want, name) || (!want[0] && k > 2)) return 0;   // armor always has a piece: none is the save's default
    c->x[2] = gear_string(s->gear_str[k], want);
    rt_log("coop: slot %d's Link gets %s in gear slot %d (this save has %s)", (int)(s - slots), want[0] ? want : "nothing",
           coop_gear_slot[k], name[0] ? name : "nothing");
    (void)addr;
    return 0;
}

static uint64_t gear_owner(uint64_t eq, uint64_t me) {
    // (A co-op Link's first: its words held a pointer to this PC's Link too, when owners were found by a word.)
    if (!eq) return 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        if (slots[i].actor && eq == eq_field(slots[i].actor)) return slots[i].actor;
    return me && eq == eq_field(me) ? me : 0;
}

static Slot *slot_of_actor(uint64_t actor) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        if ((slots[i].state == LIVE || slots[i].state == LET_GO) && slots[i].actor == actor) return &slots[i];
    return NULL;
}
static Slot *slot_for(int source, int net_id) {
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
            memset(s->objs_want, 0, sizeof s->objs_want), memset(s->mir, 0, sizeof s->mir);
            memset(s->dye_want, -1, sizeof s->dye_want), memset(s->dye_have, -1, sizeof s->dye_have);
            memset(s->fuse_made, 0, sizeof s->fuse_made), memset(s->dye_made, -1, sizeof s->dye_made);
            s->out_want = 0, s->out_have = -1, s->have_phys = 0, s->top_last = -1e9f, s->have_body = 0, s->shield_actor = 0, s->shield_placed = 0;
            s->live_ticks = 0, s->placed_ns = 0, s->place_held = 0, memset(s->give_tick, 0, sizeof s->give_tick);
            s->ew_seen = 0, s->ew_shot = 0, s->ew_actor = 0, s->ew_grave = 0, memset(s->ew_handle, 0, sizeof s->ew_handle);
            s->ew_as_want = s->ew_as_have = 0, s->ew_fx_slot = -1;
            s->wave_seen = 0, s->wave_actor = 0;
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
// The model push: main+0x24cc30 (model) makes the body bones' world matrices from the pose and the model's world
// matrix (+0x1f8, with its dirty bit) and puts the parts hung on body bones (items) on them.
#define PROXY_MODEL_PUSH 0x24cc30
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
static uint64_t eq_item(uint64_t eq, int kind);
static void watch_old_item(uint64_t eq, int k, uint64_t old, int remade);
static int item_local(uint64_t link, uint64_t item, float local[3]);
static void place_copy(Cpu *c, Slot *s, int k);
static void beam_copy(Cpu *c, Slot *s, int k, float m[12]);
static void set_driven(uint64_t a);
// An actor the entity sync has (coop_ent*.c) is none of this file's objects (coop_ent_is): no copy of this file's is a
// contraption's part.
int coop_ent_is(uint64_t a);                             // coop_ctn.c: an entity's actor
int coop_ent_ride_name(uint64_t actor, uint32_t *id);    // coop_ent.c: an entity as the riders name it
#define COOP_RIDE_ENTITY 0xfd                            // ride_owner of an entity (COOP_RIDE_MOUNT is a horse)
#define COOP_RIDE_DRAGON 0xfc                            // ride_owner of a sky dragon's body (coop_dragon.c; ride_id its dragon and body)
#define COOP_RIDE_LIFT 0xfb                              // ride_owner of a placed lift the game moves (coop_story.c; ride_id its placement hash, folded)
#define COPY_WARMUP 5   // ticks a copy runs its own update after it is made (arrow_copies)
// Where a Link's bow is drawn: its model's world matrix (model +0x1f8, 3x4 rows), which the model push puts on the
// hand bone each frame. A nocked arrow is sent and shown in this frame (COOP_OBJ_LOCAL). 1 when it has a bow.
static int bow_frame(uint64_t link, float rot[9], float pos[3]) {
    uint64_t bow = link ? eq_item(eq_of_actor(link), 1) : 0;
    uint64_t model = bow ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(bow + 0x228) + 0x8) + 0x28) : 0;
    float w[12];
    if (!model || !coop_rd(model + 0x1f8, w, sizeof w)) return 0;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) rot[i * 3 + j] = w[i * 4 + j];
        pos[i] = w[i * 4 + 3];
    }
    return 1;
}
static void keep_player_eq(uint64_t me, uint64_t my_eq);
static int copy_place(Cpu *c, uint64_t actor, uint64_t addr, int calc);
// Picking up another player's item. A frozen copy could not be picked up
// (pickup_b_3rd.txt: three A presses beside a copied apple at rest, nothing). An item's copy (Item_, Weapon_) runs its
// own update instead; when it goes away here (state 7..11, or its actor is something else now: picked up), this game
// tells the owner (an OBJS packet with header word 1: the entries' ids, each with its owner's player id in flags),
// which deletes its own, and does not make the copy again while the owner still reports it (5 s).
static int pickable(const char *nm) { return !strncmp(nm, "Item_", 5) || !strncmp(nm, "Weapon_", 7); }
// What a player puts down out of the pouch and would pick up again [read: the actors with a PouchContentParam]: pickable's, and
// the fruits and seeds named otherwise. None of them goes off by lying there: a bomb flower goes off by a blow or fire, or at
// what it is thrown against, and one that has been is no longer alive.
static int put_item(const char *nm) {
    static const char *const other[] = {"BombFruit", "FireFruit", "IceFruit", "WaterFruit", "ElectricalFruit", "LightFruit", "ConfusionFruit", "SmokeFruit",
                                        "LightBall_Small", "LightBall_Large", "BoarMeat", "FldObj_Pinecone_A_01"};
    for (size_t i = 0; i < sizeof other / sizeof *other; i++) if (!strcmp(nm, other[i])) return 1;
    return pickable(nm);
}
// cap: a hand-over's entry is kept while reported, up to this (0 a pick-up's). first, told: when a pick-up's notice was
// first and last sent; it goes again each second while the owner still lists the object, for 30 s (take_again): the
// OBJS packets are not on the reliable channel, and one lost notice left the item in both games.
static struct { int owner; uint32_t id; int until, cap, first, told; } taken[32];
static int taken_tick;
static int was_taken(int owner, uint32_t id) {
    for (int i = 0; i < 32; i++) if (taken[i].id == id && taken[i].owner == owner && taken[i].until > taken_tick) return 1;
    return 0;
}
static void take_send(int owner, uint32_t id) {
    CoopObj o = {.id = id, .flags = (uint8_t)owner};
    snprintf(o.name, sizeof o.name, "taken");
    uint8_t pk[4 + sizeof o];
    uint16_t h[2] = {1, 1};
    memcpy(pk, h, 4), memcpy(pk + 4, &o, sizeof o);
    coop_net_objs_send(pk, sizeof pk);
}
static void take_note(int owner, uint32_t id) {
    int f = 0;
    for (int i = 0; i < 32; i++) if (taken[i].until < taken[f].until) f = i;
    taken[f].owner = owner, taken[f].id = id, taken[f].until = taken_tick + 300, taken[f].cap = 0;
    taken[f].first = taken[f].told = taken_tick;
    take_send(owner, id);
}
static _Atomic uint32_t n_take_again;
static void take_again(int owner, uint32_t id) {   // (the owner still lists an object whose pick-up it was told)
    for (int t = 0; t < 32; t++) {
        if (taken[t].owner != owner || taken[t].id != id || taken[t].until <= taken_tick || taken[t].cap) continue;
        if (taken_tick - taken[t].first > 1800 || taken_tick - taken[t].told < 60) continue;
        taken[t].told = taken_tick;
        if (taken[t].until < taken_tick + 120) taken[t].until = taken_tick + 120;
        take_send(owner, id);
        uint32_t n = atomic_fetch_add(&n_take_again, 1) + 1;
        if (n <= 20 || n % 100 == 0) rt_log("coop: player %d still lists object %u, taken here: told again (%u so far)", owner, id, n);
    }
}
// ("A dropped weapon, once") An object of the owner's whose copy here a copy enemy picked up, as the owner's enemy did:
// not made again while that copy is still in an enemy's hand here, though its owner lists it. The owner lists its
// weapon in its enemy's hand as well, so in build/survey-droppick4 game A let go of 15 such copies and its next listing
// made each of them again by name (Weapon_Sword_103, 106, 108 and 109 lying beside the copies holding their own). Not
// told to the owner, whose own enemy holds it there too. Once the copy enemy lets go of it again (its owner's next
// drop, which keeps the object's number), the entry ends and the object is wanted again, to be paired with that drop
// (adopt_for).
static _Atomic uint32_t n_pick_wait_hand, n_pick_wait_out, n_pick_wait_link;   // (an adopted drop's wait for its pick-up here: arrow_copies)
#define EHOLD_N 32
static struct { int owner; uint32_t id, gen; uint64_t actor; char name[48]; } ehold[EHOLD_N];
static void ehold_note(int owner, uint32_t id, uint64_t actor, const char *name) {
    int f = -1;
    for (int i = 0; i < EHOLD_N && f < 0; i++) if (ehold[i].actor && ehold[i].owner == owner && ehold[i].id == id) f = i;
    for (int i = 0; i < EHOLD_N && f < 0; i++) if (!ehold[i].actor) f = i;
    if (f < 0) f = (int)(id % EHOLD_N);
    ehold[f].owner = owner, ehold[f].id = id, ehold[f].actor = actor, ehold[f].gen = act_id(actor);
    snprintf(ehold[f].name, sizeof ehold[f].name, "%s", name);
}
static int actor_is(uint64_t a, const char *name);   // (below)
static int ehold_skip(int owner, uint32_t id) {
    uint64_t coop_enemy_hand_holder(uint64_t actor);   // coop_enemy_copy.c (in a hand, not only on a Shooter's list)
    for (int i = 0; i < EHOLD_N; i++) {
        if (!ehold[i].actor || ehold[i].owner != owner || ehold[i].id != id) continue;
        if (actor_is(ehold[i].actor, ehold[i].name) && ehold[i].gen == act_id(ehold[i].actor) && coop_enemy_hand_holder(ehold[i].actor)) return 1;
        ehold[i].actor = 0;
    }
    return 0;
}
static void place_copy(Cpu *c, Slot *s, int k);
int coop_held_here(uint64_t a);   // coop_ctn.c: this game's Link holds a with Ultrahand
int coop_ctn_part(uint64_t a);    // coop_ctn.c: a part of a build known here
// ---- An object handed over by a grab (plan 44.2 item 3). An object belongs to one game, which sends it; the others
// show a copy, put at the owner's place every tick (place_copy), and a move of a copy here was undone and never told
// (plan 43, note 10). So when this game's Link holds the copy of another game's object, this game takes it: the actor
// becomes this game's own made object under a new number of this game's and is sent from then on; its mirror slot is
// freed without deleting it; the object is not made again while its old owner still reports it (the taken list, 10 s);
// and the old owner is told (an OBJS packet with header word 2: the old number, the old owner's id in flags, the new
// number in the first word of pos), which makes its own actor the copy of the new number (obj_handover_apply).
static uint64_t link_lifts(void);   // (below)
static int obj_take_over(Slot *s, int k);   // (below, with the objects this game sends) runs none of its own update: put on its body bone by it, it was back on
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
        if (me) keep_player_eq(me, eq_of_actor(me));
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
        int coop_standin_put_pose(uint64_t skel, int id);   // coop_world.c
        uint64_t psk = body_skeleton(ps->actor), pmodel = model_of(ps->actor);
        if (psk && pmodel && coop_standin_put_pose(psk, ps->net_id)) coop_guest_call(c, MOD_MAIN_BASE + PROXY_MODEL_PUSH, pmodel, 0, 0, 0);
        shield_place(c, ps);
        static int said_sh, said_in;
        if (!said_in++) rt_log("coop: stand-in: slot %d: placed after its model phase (shield placed %d)", (int)(ps - slots), ps->shield_placed);
        if (ps->shield_placed && said_sh++ < 5)
            rt_log("coop: stand-in: slot %d: its shield %llx put where its owner's is (%.2f %.2f %.2f in its frame)", (int)(ps - slots),
                   (unsigned long long)ps->shield_actor, ps->shield_local[0], ps->shield_local[1], ps->shield_local[2]);
        for (int k = 0; k < COOP_OBJS; k++)
            if (ps->mir[k].state == 3 && ps->mir[k].ticks >= COPY_WARMUP && (ps->mir[k].flags & (COOP_OBJ_LOCAL | COOP_OBJ_ONLINK))) {
                static int said_pc;
                if (said_pc++ < 20) rt_log("coop: stand-in: slot %d: copy %s placed on it after its model phase", (int)(ps - slots), ps->mir[k].name);
                place_copy(c, ps, k);
            }
    }
    return 1;
}
// Puppet mode, from the hook on main+0x257310 (x0 the actor): that step copies the physics body's transform into the
// actor's position and rotation (+0x2b4, +0x2c0) and its model's world matrix. For a puppet the body is only near
// its owner (it falls, can't climb), so after it runs the owner's transform goes over all three; the model's dirty
// bit makes main+0x24cc30 push it to the model units later in the same phase. The body itself is still moved by
// snap() every tick. Returns 1 when it ran the step.
static void owner_matrix(Slot *s, float m[12]);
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
        void coop_proxy_pack_mine(uint64_t me);   // coop_world.c: proxy mode sends this Link's final local records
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
        uint64_t ctl = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50) + 0x20), body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
        float bm[12];
        if (body && coop_rd(body + 0x98, bm, sizeof bm)) {
            s->body_pos[0] = bm[3], s->body_pos[1] = bm[7], s->body_pos[2] = bm[11], s->have_body = 1;
            for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) s->body_rot[r * 3 + k] = bm[r * 4 + k];
        }
    }
    float m[12], pos[3] = {0}, rot[9];
    owner_matrix(s, m);
    int coop_mount_seat(int net_id, float out[12]);   // coop_mount.c: on this game's copy of its mount's seat bone, whole
    int coop_mount_bind_matrix(uint64_t rider_actor, float out[12]), coop_swarm_holds_standin(uint64_t actor);
    int coop_mount_held_place_on(void);
    if (coop_swarm_holds_standin(s->actor) && !coop_mount_held_place_on()) { in = 0; return 1; }   // (test: left to the game's seat; the native step has run above, so 1)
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
        { void coop_mount_seat_placed(int net_id, const float put[12], uint64_t standin); coop_mount_seat_placed(s->net_id, m, actor); }   // (the once-a-second placement line: coop_mount.c)
    } else
    {   // its owner rides an object: on this game's one of it
        { void coop_mount_seat_placed(int net_id, const float put[12], uint64_t standin); coop_mount_seat_placed(s->net_id, NULL, actor); }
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
    uint64_t model = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x8) + 0x28);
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
        if (me) keep_player_eq(me, eq_of_actor(me));
    }
    uint64_t mgr = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + COOP_INPUT_MGR_SLOT));
    if (!mgr) return 0;
    // One update with a swapped controller at a time, and not while this PC's Link's runs (coop_spawn.c, calc_wrap).
    void coop_ctl_enter(void), coop_ctl_leave(void);   // coop_spawn.c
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

// The other player's stand-in is TotK Online's kind (read for behaviour only), an actor of its own, PlayerPuppet
// (tools/coop/make_puppet_pack.py: Link's model, animations, equipment user and body, no Player component, so nothing
// of its own moves it or its gear).
// A copy the game would not make (handle status 4: in a play session, four fans of player 1's left 647 m behind
// when this Link fast travelled; their area was no longer loaded here). Each failure is released (coop_handle_release)
// and the copy asked for again only after 2 s, then 4, 8 ... up to 60 s; before, it was asked for every tick (1498
// failed requests in that session, each one's record leaked, until the game could make no actor at all).
#define FAIL_N 64
static struct { int net_id; uint32_t id; int fails; uint64_t retry_ms; } fails_tab[FAIL_N];
static int fail_find(int net_id, uint32_t id, int make) {
    int free = -1;
    uint64_t now = plat_now_ns() / 1000000;
    for (int i = 0; i < FAIL_N; i++) {
        if (fails_tab[i].fails && fails_tab[i].net_id == net_id && fails_tab[i].id == id) return i;
        if (free < 0 && (!fails_tab[i].fails || now > fails_tab[i].retry_ms + 300000)) free = i;   // (old ones reused)
    }
    if (!make || free < 0) return -1;
    fails_tab[free].net_id = net_id, fails_tab[free].id = id, fails_tab[free].fails = 0, fails_tab[free].retry_ms = 0;
    return free;
}
static void copy_failed(const Slot *s, int k) {
    int i = fail_find(s->net_id, s->mir[k].id, 1);
    if (i < 0) return;
    int n = ++fails_tab[i].fails;
    uint64_t wait = n >= 6 ? 60000 : 2000ull << (n - 1);
    fails_tab[i].retry_ms = plat_now_ns() / 1000000 + wait;
    if (n <= 3 || n % 10 == 0)
        rt_log("coop: slot %d: the copy of object %u (%s) could not be made (%d times): asked for again in %llu s", (int)(s - slots),
               s->mir[k].id, s->mir[k].name, n, (unsigned long long)(wait / 1000));
}
static int copy_wait(const Slot *s, int k) {   // 1: a copy that failed is not asked for yet
    int i = fail_find(s->net_id, s->mir[k].id, 0);
    return i >= 0 && plat_now_ns() / 1000000 < fails_tab[i].retry_ms;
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
static void mat_quat(const float *r, float q[4]) {
    float tr = r[0] + r[4] + r[8], s;
    if (tr > 0) s = sqrtf(tr + 1) * 2, q[3] = s / 4, q[0] = (r[7] - r[5]) / s, q[1] = (r[2] - r[6]) / s, q[2] = (r[3] - r[1]) / s;
    else if (r[0] > r[4] && r[0] > r[8]) s = sqrtf(1 + r[0] - r[4] - r[8]) * 2, q[3] = (r[7] - r[5]) / s, q[0] = s / 4, q[1] = (r[1] + r[3]) / s, q[2] = (r[2] + r[6]) / s;
    else if (r[4] > r[8]) s = sqrtf(1 + r[4] - r[0] - r[8]) * 2, q[3] = (r[2] - r[6]) / s, q[0] = (r[1] + r[3]) / s, q[1] = s / 4, q[2] = (r[5] + r[7]) / s;
    else s = sqrtf(1 + r[8] - r[0] - r[4]) * 2, q[3] = (r[3] - r[1]) / s, q[0] = (r[2] + r[6]) / s, q[1] = (r[5] + r[7]) / s, q[2] = s / 4;
    float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int k = 0; k < 4; k++) q[k] = l > 0 ? q[k] / l : k == 3;
}
static void quat_mat(const float q[4], float *r) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    r[0] = 1 - 2 * (y * y + z * z), r[1] = 2 * (x * y - z * w), r[2] = 2 * (x * z + y * w);
    r[3] = 2 * (x * y + z * w), r[4] = 1 - 2 * (x * x + z * z), r[5] = 2 * (y * z - x * w);
    r[6] = 2 * (x * z - y * w), r[7] = 2 * (y * z + x * w), r[8] = 1 - 2 * (x * x + y * y);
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
static void lfx_owner_tick(void);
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
    quat_mat(q, r);
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++) m[i * 4 + k] = r[i * 3 + k];
        m[i * 4 + 3] = pos[i];
    }
    return 1;
}
static void owner_matrix_raw(Slot *s, float m[12]);
// Where the owner's Link is here.
static void owner_matrix(Slot *s, float m[12]) { owner_matrix_raw(s, m); }
static void owner_matrix_raw(Slot *s, float m[12]) {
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
    int coop_mount_seat(int net_id, float out[12]);   // (seated on this game's copy of its mount: the seat bone's, whole)
    int coop_mount_bind_matrix(uint64_t rider_actor, float out[12]), coop_swarm_holds_standin(uint64_t actor);
    if (coop_swarm_holds_standin(s->actor) && coop_mount_bind_matrix(s->actor, m)) return;   // (held by a Gloom hand here)
    if (coop_swarm_holds_standin(s->actor)) {   // (its seat not read this frame: its body keeps its own matrix, the lead's review)
        uint64_t ctn_main_body(uint64_t a), b = ctn_main_body(s->actor);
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
    uint64_t ctn_main_body(uint64_t a);
    int coop_ent_is(uint64_t a);
    uint64_t body = ctn_main_body(s->actor), rb = 0;
    if (!body) return;
    _Alignas(16) float V[4] = {s->vel[0], s->vel[1], s->vel[2], 0};
    float rv[3], was[3] = {0};
    int riding = s->ride_owner && s->ride_owner != COOP_RIDE_MOUNT && s->ride_actor && coop_ent_is(s->ride_actor) && (rb = ctn_main_body(s->ride_actor)) != 0;
    if (riding && coop_rd(rb + 0xf8, rv, sizeof rv)) V[0] = rv[0], V[1] = rv[1], V[2] = rv[2];
    {   // (seated on this game's copy of its mount, coop_mount_seat: placed on the seat bone each frame, no velocity of
        // its own; its owner's spiked to 16 m/s through a Lynel's rodeo and moved it 0.26 m between placements)
        float sm[12];
        int coop_mount_seat(int net_id, float out[12]);
        int coop_mount_bind_matrix(uint64_t rider_actor, float out[12]), coop_swarm_holds_standin(uint64_t actor);
        if (coop_mount_seat(s->net_id, sm) || (coop_swarm_holds_standin(s->actor) && coop_mount_bind_matrix(s->actor, sm))) V[0] = V[1] = V[2] = 0, riding = 2;
    }
    for (int k = 0; k < 3; k++) if (!(V[k] == V[k]) || fabsf(V[k]) > 200) return;   // (a state not yet taken, or nonsense: left as it is)
    coop_rd(body + 0xf8, was, sizeof was);
    coop_guest_call(c, MOD_MAIN_BASE + 0x567750, body, (uint64_t)(uintptr_t)V, 0, 0);   // SetLinearVelocity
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
// A held stand-in whose body is dynamic (coop_enemy_swarm.c coop_swarm_held_dynamic): its body given the velocity that
// brings it to its seat in about a tenth of a second (capped at 30 m/s), not teleported there, so the solver can move
// it as it moves a seated Link's and the hand's bodies are not pushed off by an immovable one (research R74 round 21).
static void held_follow(Cpu *c, Slot *s) {
    uint64_t ctn_main_body(uint64_t a);
    uint64_t body = ctn_main_body(s->actor);
    float m[12], bm[12];
    if (!body || !coop_rd(body + 0x98, bm, sizeof bm)) return;
    body_matrix(s, m);
    _Alignas(16) float V[4] = {(m[3] - bm[3]) * 10.f, (m[7] - bm[7]) * 10.f, (m[11] - bm[11]) * 10.f, 0};
    float sp = sqrtf(V[0] * V[0] + V[1] * V[1] + V[2] * V[2]);
    if (!(sp == sp)) return;
    if (sp > 30.f) for (int k = 0; k < 3; k++) V[k] *= 30.f / sp;
    coop_guest_call(c, MOD_MAIN_BASE + 0x567750, body, (uint64_t)(uintptr_t)V, 0, 0);   // SetLinearVelocity
}
static void snap(Cpu *c, Slot *s) {
    float m[12];
    body_matrix(s, m);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, s->actor, (uint64_t)(uintptr_t)m, 0, 0);
    snap_velocity(c, s);
}

// Autobuild. The game labels each device it makes for an autobuild with the string "ImaginaryAutoBuildedActor" at
// actor +0x18 (where other actors carry their own name) and sets actor +0x668 bit 0x10000000, both when it creates
// it (main+0x6898dc); its code tests the label by name (main+0x9e6af0, main+0x1b37958; the AI query
// QuerySpecialPowerIsImaginaryAutoBuildedActor). The label stays once the build is confirmed: devices made from
// Zonaite keep it, and the game draws them green.
static int is_imaginary(uint64_t a) {
    static const char tag[] = "ImaginaryAutoBuildedActor";
    char buf[sizeof tag];
    uint64_t s = coop_rd_ptr(a + 0x18);
    return s && coop_rd(s, buf, sizeof buf) && !memcmp(buf, tag, sizeof tag);
}
// The preview, before the build is confirmed: the see-through devices; copied, it showed solid in the other game
//. A memory diff over a build found what confirming does
// to every device at once: actor +0x440 gains bit 0x10 and +0x5d0 (a position, NaN until then) is filled in.
static int is_preview(uint64_t a) {
    uint32_t f440 = 0, p = 0;
    if (!is_imaginary(a) || !coop_rd(a + 0x440, &f440, 4) || !coop_rd(a + 0x5d0, &p, 4)) return 0;
    return !(f440 & 0x10) && p == 0x7fc00000;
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
            if (slots[i].actor && (slots[i].state == LIVE || slots[i].state == LET_GO) && eq_points_to(g, slots[i].actor)) who = "a co-op Link's";
        rt_log("coop: the player's EquipmentUser ([[[main+0x39601e8]]+0x480]) is now %llx (%s; this Link's %llx)", (unsigned long long)g, who, (unsigned long long)my_eq);
        last = g;
    }
    // Any EquipmentUser that is not this Link's is put back: in one of two games the field changed before the new
    // co-op Link was claimed, so a check for "a co-op Link's" let it pass and the rebuild ran on it first.
    if (!g || !my_eq || g == my_eq || !eq_points_to(my_eq, me) || eq_points_to(g, me)) return;
    ST64(var, my_eq);
    if (++fixes <= 20) rt_log("coop: the player's EquipmentUser was another Player's (%llx): this Link's put back (%u)", (unsigned long long)g, fixes);
    last = my_eq;
}
// ---- arrows. A bow's arrow is an actor (NormalArrow...): made at the bow when it is drawn
// (1.4 m from Link), held there, and on release it flies (21 m in 0.12 s) and sticks where it hits (an arrow
// log, bow_shoot_3rd.txt). Each game reports the arrows that were first seen within 3 m of its own Link, up to
// COOP_OBJS, with position and rotation, in its state, and a fused arrow's material with them; the other games show a
// copy of each: made with the same name, then after COPY_WARMUP ticks its own update is off and it is put where the
// owner's is every tick (place_copy), so it does not fly, hit or get picked up here. A copy goes when its arrow is no
// longer reported.
// shot: has left the bow; enemy: shot by an enemy this game runs (sent as it flies, in the world)
static uint32_t act_id(uint64_t a);   // (an actor's own id, below)
static struct { uint64_t actor; uint32_t id, gen; int mine, seen, fused_to, shot, gone, enemy; char name[48]; } my_arrows[32];   // (gen: the actor's own id, act_id)
// (coop_enemy_hitfx.c) 1 when that user is one of this Link's own arrows' ([[comps+0x80]+0x20], as a Hit's source names it)
int coop_link_arrow_user(uint64_t user) {
    for (int i = 0; user && i < 32; i++) {
        uint64_t a = my_arrows[i].actor, k = a && my_arrows[i].mine ? coop_rd_ptr(a + 0x228) : 0, u = k ? coop_rd_ptr(k + 0x80) : 0;
        if (u && coop_rd_ptr(u + 0x20) == user) return 1;
    }
    return 0;
}
static struct { uint64_t actor; int seen; } near_actors[64];   // other actors within 3 m of this Link, last tick seen
static uint32_t next_arrow_id = 1;
static int arrow_tick;
// Last tick ZR (npad bit 9) was held here. A bow is drawn with ZR: the first arrow is made on the press, and the next
// one goes on the bow 46 ticks after the release (bow_shoot_3rd.txt, 2026-11-05). An arrow made more than 3 s after
// ZR is not this Link's: each game made two arrows 0.45 m from each Link at load, and one with no other Link in yet
// took them as its own.
static int zr_tick = -1000;
// The fused materials set off here (arrow_copies), for 10 s: owner net id << 32 | number, and until when (ms). (Not
// for good: a game started again numbers its objects from 1 again.)
static struct { uint64_t key, until_ms; } blown[16];
static int blown_n;
static int copies_live[COOP_MAX_PLAYERS];   // per slot, its copies in state 3 (arrow_copies): copy_of runs for every actor
// A copy's actor is still the one made: alive (state 2..6) and of the copy's name. The game can free a copy's actor
// (a paraglider's went away by itself) and give its memory to another; one not checked was still placed, woken and
// deleted (code review, 2026-11-06).
static int deny_name(const char *nm);   // below, with prop_skip
// A chest an enemy dropped (coop_chest.c): sent as its other drops are, made in the other games with its owner's
// instance list once its record is in, and opened once. Map chests stay each player's own (prop_skip's "TBox_").
int coop_chest_name(const char *nm);
void coop_chest_own(uint64_t a, uint32_t id);
int coop_chest_known(int owner, uint32_t id);
int coop_chest_create(Cpu *c, int owner, uint32_t id, const char *name, const float pos[3], const float rot[9], uint8_t *handle);
void coop_chest_copy_made(int owner, uint32_t id, uint64_t a);
void coop_chest_move(int owner, uint32_t id, int to_owner, uint32_t to_id);
void coop_chest_receive(Cpu *c, const CoopObj *o, int from);
void coop_chest_tick(Cpu *c);
static int fix_kind(const char *nm);    // ("Objects fixed to an enemy", below)
// At most 32 copies asked for per player and second: another game could list 256 new objects again and again, and
// each is a create request of this game's actor manager.
static int create_budget(const Slot *s) {
    static uint64_t since[COOP_MAX_PLAYERS];
    static int n[COOP_MAX_PLAYERS];
    int i = (int)(s - slots);
    uint64_t now = plat_now_ns();
    if (now - since[i] > 1000000000ull) since[i] = now, n[i] = 0;
    return n[i]++ < 32;
}
// A world object from the network with a usable place and rotation: finite, within 100 km of the map's middle (a
// local place within 100 m of its frame), a rotation of length near 1 (senders normalise it, mat_quat).
static int obj_sane(const CoopObj *o) {
    float lim = o->flags & (COOP_OBJ_LOCAL | COOP_OBJ_ONLINK) ? 100.0f : 1e5f, l2 = 0;
    for (int i = 0; i < 3; i++) if (!isfinite(o->pos[i]) || fabsf(o->pos[i]) > lim) return 0;
    for (int i = 0; i < 4; i++) { if (!isfinite(o->q[i])) return 0; l2 += o->q[i] * o->q[i]; }
    return l2 > 0.5f && l2 < 1.5f;
}
static int actor_is(uint64_t a, const char *name) {   // alive, and of that name (not another actor in its memory)
    int32_t st = 0;
    char nm[48];
    return a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 && !strcmp(coop_actor_name(a, nm, sizeof nm), name);
}
static uint32_t act_id(uint64_t a);
// (its id too: set with every actor a mirror slot is given; a same-named actor in a gone copy's memory is no copy)
static int copy_alive(const Slot *s, int k) { return actor_is(s->mir[k].actor, s->mir[k].name) && act_id(s->mir[k].actor) == s->mir[k].gen; }
// An actor's own id (+0x10, engine.md 1.1): the game uses a gone actor's memory again, also for one of the same name.
static uint32_t act_id(uint64_t a) { uint32_t g = 0; return a && coop_rd(a + 0x10, &g, 4) ? g : 0; }
// ---- A Fuse, read from its source ("A fused object", below) ----------------------------------------------------------
// The game keeps a Fuse in the source's own attachment component, C = [comps+0x120], which every object that can be
// fused has [read, Ghidra and the code of 1.4.3, 2026-11-29]: C+0x420 is 0 loose, 2 asked for (main+0x1b240fc, from the
// Link's press), 3 being attached (main+0x1b22a7c), 4 attached (main+0x4fd1bc), 6 let go of; C+0x320 is the link of who
// asks or holds it, C+0x2f0 the link of the item it is on. The source itself is the attachment, at the item's place from
// then on; or, when its parameters name a replacement, it is killed in the same update (death kind 7, PickedUp). The
// weapon is not made again, so nothing is seen at the weapon create. C's update runs in the source's own calc
// (main+0x473ac0), so a copy whose calc is skipped (copy_place) stays in state 2.
// An arrow's material is on an arrow, not on gear (the arrow code's): only an item named Weapon_ counts here.
static uint64_t att_link(uint64_t link) {   // (an actor link: its actor while the reference still is that actor's, 0 else)
    uint64_t ref = link ? coop_rd_ptr(link + 8) : 0;
    uint32_t id = ~0u, rid = 0;
    if (!ref || !coop_rd(link + 0x10, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    return coop_rd_ptr(ref + 0x40);
}
static uint64_t att_comp(uint64_t a) { uint64_t cs = a ? coop_rd_ptr(a + 0x228) : 0; return cs ? coop_rd_ptr(cs + 0x120) : 0; }
static int att_state(uint64_t a) {
    uint64_t cmp = att_comp(a);
    int32_t st = 0;
    return cmp && coop_rd(cmp + 0x420, &st, 4) ? st : 0;
}
static int att_on_item(uint64_t a) {   // (what it is on is a weapon, bow or shield)
    uint64_t cmp = att_comp(a), w = cmp ? att_link(cmp + 0x2f0) : 0;
    char nm[48];
    return w && !strncmp(coop_actor_name(w, nm, sizeof nm), "Weapon_", 7);
}
static int fuse_busy(uint64_t a) {   // a is being fused, or is an attachment: nothing of ours moves it
    int st = att_state(a);
    return st == 2 || st == 3 || (st == 4 && att_on_item(a));
}
// A copy is left alone while it is being fused, 5 s at most. The steps of states 2 and 3 settle in a tick (main+0x4756c4:
// refused main+0xb299bc, or asked main+0x1b22a7c, which writes 0 or 3; main+0x4756e4: main+0x4fd1bc, or main+0xb299bc, which
// writes 0, and 6 for a let-go); but they run in the item's own calc alone, and state 3 waits while the weapon's link does
// not resolve (main+0x475c58) [read]. Past the cap it is driven as any copy again, until its state changes.
static int copy_fuse_busy(const Slot *s, int k) {
    return fuse_busy(s->mir[k].actor) && (s->mir[k].fuse_ticks < 300 || att_state(s->mir[k].actor) == 4);
}
static int fused_by_me(uint64_t a) {   // a is on this Link's gear (a replaced source as it dies too)
    int st = att_state(a);
    uint64_t me = st == 4 || st == 5 ? coop_player_actor() : 0;
    return me && att_link(att_comp(a) + 0x320) == me && att_on_item(a);
}
// ---- A fused object lying in the world ---------------------------------------------------------------------------------
// A weapon or shield dropped or thrown with its fusion, this Link's or an enemy's. The owner's listing names what is fused
// to it (CoopObj.att, the item's own link) and gives both lives; the copy is made with the instance parameter
// Equipment_Attachment, as the game's own equipping and an Autobuild make theirs: the item's equipment component makes the
// material and puts it on (main+0xaaa240) [read]. So the copy shows fused, and a pick-up of it is the game's own pick-up
// of a fused weapon. The lives are put into the copies' own life cells, the ones the owner's were read from, and only
// lowered. Deleted, a copy leaves its material behind: orphan_note takes that too, once it is loose.
typedef struct {   // (an instance parameter list, as coop_chest.c's: main+0x1c78060 builds it, main+0x59ec50 reads it)
    uint32_t type, pad0;
    uint64_t name_p;
    int32_t cap;
    char name[0x80];
    uint8_t pad1[0x98 - 0x14 - 0x80];
    uint64_t value;
    uint8_t rest[200 - 0xa0];
} FuseParam;
_Static_assert(sizeof(FuseParam) == 200, "an instance parameter is 200 bytes");
// A weapon's modifier, as a create is given it and its equipment component keeps it: K = [comps+0x208], K+0x4f8 the type
// and K+0x4fc the value, put there by its create step main+0xaaa240 from the instance parameters Equipment_ExEffectType
// and _ExEffectValue (by their murmur3), and read there by the pick-up (main+0x209ce1c) [read]. In a listing: the type in
// the top byte, the value in the rest; 0 none.
static int32_t weapon_ex(uint64_t a) {
    uint64_t k = coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x208);
    int32_t t = 0, v = 0;
    if (!k || !coop_rd(k + 0x4f8, &t, 4) || !coop_rd(k + 0x4fc, &v, 4) || t < 1 || t > 127 || v < 0 || v > 0xffffff) return 0;
    return t << 24 | v;
}
// A weapon of another player's made here: with its fused material, its durability and its modifier, as the pouch makes
// one (main+0x20af624: Life_InitLife; the two above; Life_AddMaxLife when the type is 3 or 4 and the value over 0) [read].
static int weapon_create(Cpu *c, const char *name, const char *att, const float pos[3], const float rot[9], uint8_t *handle, int32_t life, int32_t ex) {
    static _Alignas(16) struct { uint32_t cap, pad0; uint64_t entries; uint32_t count, pad1; FuseParam e[32]; } l;
    static char val[COOP_FUSE_NAME];
    memset(&l, 0, sizeof l);
    for (int i = 0; i < 32; i++) l.e[i].cap = (int32_t)sizeof l.e[i].name, l.e[i].name_p = (uint64_t)(uintptr_t)l.e[i].name;
    snprintf(val, sizeof val, "%s", att);
    l.cap = 32, l.entries = (uint64_t)(uintptr_t)l.e;
    if (att[0]) {
        l.e[0].type = 1, l.e[0].value = (uint64_t)(uintptr_t)val, l.count = 1;
        snprintf(l.e[0].name, sizeof l.e[0].name, "Equipment_Attachment");
    }
    int32_t ty = ex >> 24 & 0x7f, v = ex & 0xffffff;
    const struct { const char *name; int32_t v; int on; } p[4] = {
        {"Life_InitLife", life, life > 0}, {"Equipment_ExEffectType", ty, ty > 0}, {"Equipment_ExEffectValue", v, ty > 0}, {"Life_AddMaxLife", v, (ty == 3 || ty == 4) && v > 0}};
    for (int i = 0; i < 4; i++) {
        if (!p[i].on) continue;
        FuseParam *e = &l.e[l.count++];
        e->type = 2, e->value = (uint32_t)p[i].v;   // (2: an int, its value at +0x98: main+0x186f0e8, main+0xaf2b90)
        snprintf(e->name, sizeof e->name, "%s", p[i].name);
    }
    return coop_request_create_params(c, name, pos, rot, handle, l.count ? (uint64_t)(uintptr_t)&l : 0);
}
static uint64_t gear_attachment(uint64_t w);   // ("A fused object", below)
static void drop_gone_put(uint32_t n);          // ("What a leaving player's enemies dropped", below)
static int gone_delete(Cpu *c, uint64_t a, const char *why);   // ("A thing taken away here on another game's word", below)
#define ORPHAN_N 16
static int left_take(Cpu *c, Slot *s, int k);   // ("What a leaving player's enemies dropped", below)
static int left_hold(const Slot *s, const CoopObj *o);
static int left_unloaded(const Slot *s, uint32_t n);
static int copy_unloaded(uint64_t a, uint32_t gen);   // ("A drop whose owner goes away", below)
static int away_drop(uint32_t id);
static void away_listed(int e, const CoopObj *o);
static int away_list(CoopObj *out, int n, int max);
static float near2_net(const float *q);
static struct { uint64_t actor; uint32_t gen; int until; } orphans[ORPHAN_N];   // materials whose item this code deleted
static void orphan_note(uint64_t a) {
    if (!a) return;
    int f = 0;
    for (int i = 0; i < ORPHAN_N; i++) if (!orphans[i].actor) { f = i; break; } else if (orphans[i].until < orphans[f].until) f = i;
    orphans[f].actor = a, orphans[f].gen = act_id(a), orphans[f].until = taken_tick + 180;
}
static void copy_delete(Cpu *c, Slot *s, int k) {   // a live copy, and what is fused to it
    uint64_t at = strncmp(s->mir[k].name, "Weapon_", 7) ? 0 : gear_attachment(s->mir[k].actor);   // (a copy enemy's own drop has its own)
    gone_delete(c, s->mir[k].actor, "copy");   // (made here: the far unload; an adopted drop can be a placed weapon)
    orphan_note(at);
}
static void copy_lives(Slot *s, int k) {   // (a copy just made: its owner's lives, as soon as they are there to put)
    int coop_life_of(uint64_t a);
    void coop_set_life(uint64_t a, int v);
    if (strncmp(s->mir[k].name, "Weapon_", 7) || s->mir[k].life_set == 3 || s->mir[k].ticks > 300) return;
    if (!s->mir[k].att_name[0]) s->mir[k].life_set |= 2;
    if (!(s->mir[k].life_set & 1)) {
        int have = coop_life_of(s->mir[k].actor);
        if (!s->mir[k].life || have >= 0) s->mir[k].life_set |= 1;
        if (have > 0 && s->mir[k].life > 0 && s->mir[k].life < have) coop_set_life(s->mir[k].actor, s->mir[k].life);
    }
    uint64_t at = gear_attachment(s->mir[k].actor);
    if (at && !(s->mir[k].life_set & 2)) {
        int have = coop_life_of(at);
        s->mir[k].life_set |= 2;
        if (have > 0 && s->mir[k].att_life > 0 && s->mir[k].att_life < have) coop_set_life(at, s->mir[k].att_life);
        char nm[48];
        static int said;
        if (said++ < 40) rt_log("coop: fuse: slot %d: the copy of object %u (%s) has %s fused to it, as its owner's", (int)(s - slots), s->mir[k].id, s->mir[k].name, coop_actor_name(at, nm, sizeof nm));
    }
}
int coop_fuse_mine(uint64_t a) { return fused_by_me(a); }   // (coop_ent_id.c, coop_ent.c: an entity this Link has fused)
static _Atomic uint32_t n_fuse_copy;
static void fused_own_note(uint64_t a, const char *nm);   // ("A fused object", below)
// A copy of another player's object that this Link has fused: its owner is told, as a pick-up, and the actor is no copy
// any more (not placed, not deleted, not sent). Before, place_copy went on putting it, its body and its model at its
// owner's place each tick: the Fuse had gone through, the weapon looked as before and the attachment lay on the ground
// with no prompt (the tester's play of 2026-11-29). Asked first of every copy on each path that places or deletes one.
static int fuse_take_copy(Slot *s, int k) {
    uint64_t a = s->mir[k].actor;
    char nm[48];
    if (s->mir[k].state != 3 || !a || (s->mir[k].gen && act_id(a) != s->mir[k].gen) || strcmp(coop_actor_name(a, nm, sizeof nm), s->mir[k].name)) return 0;
    int st = att_state(a);
    if (st != s->mir[k].att) {
        static int said;
        if (said++ < 60) rt_log("coop: fuse: the copy of player %d's object %u (%s): its attachment state %d -> %d", s->net_id, s->mir[k].id, s->mir[k].name, s->mir[k].att, st);
        s->mir[k].att = (uint8_t)st, s->mir[k].fuse_ticks = 0;
    }
    if (!st || !fused_by_me(a)) return 0;
    take_note(s->net_id, s->mir[k].id);
    fused_own_note(a, s->mir[k].name);
    uint32_t n = atomic_fetch_add(&n_fuse_copy, 1) + 1;
    rt_log("coop: fuse: player %d's object %u (%s) is fused to this Link's gear here: its owner is told, as a pick-up, and it is no copy any more (%u so far)",
           s->net_id, s->mir[k].id, s->mir[k].name, n);
    s->mir[k].state = 0, s->mir[k].actor = 0;
    return 1;
}
// ---- A dropped weapon, once (coop_enemy_copy.c, the end of the file) ------------------------------------------------
// A weapon a copy enemy dropped by its owner's word, kept 10 s for the owner's object of it: the first wanted copy of that
// name within 3 m of it takes it as its copy instead of a make by name. One this game's Link picked up first is told to
// the owner as a pick-up of that object (take_note), so its enemy cannot pick up a second. Not paired in 10 s and in no
// hand: deleted (its owner's game had none to send).
#define ADOPT_N 16
static struct { uint64_t actor; char name[48]; uint32_t tick, gen; } adopt[ADOPT_N];   // tick: the session frame it was dropped
void coop_obj_adoptable(uint64_t a) {
    if (!a) return;
    int f = 0;
    for (int i = 0; i < ADOPT_N; i++) {
        if (adopt[i].actor == a) { f = i; break; }
        if (!adopt[i].actor || adopt[i].tick < adopt[f].tick) f = i;
    }
    adopt[f].actor = a, adopt[f].gen = act_id(a), adopt[f].tick = coop_sess_frame_no(), coop_actor_name(a, adopt[f].name, sizeof adopt[f].name);
}
static uint64_t gear_row_actor(uint64_t eq, int row);
static uint64_t eq_of_actor(uint64_t actor);
static int in_my_gear(uint64_t a) {
    uint64_t me = coop_player_actor(), eq = me ? eq_of_actor(me) : 0;
    for (int row = 0; eq && row < 24; row++) if (gear_row_actor(eq, row) == a) return 1;
    return 0;
}
// 1: the wanted copy k is this game's own dropped one (adopted, or taken by this Link first: told to the owner)
static int adopt_for(Slot *s, int k) {
    void coop_enemy_drop_count(int k);
    for (int i = 0; i < ADOPT_N; i++) {
        uint64_t a = adopt[i].actor;
        float p[3];
        if (!a || strcmp(adopt[i].name, s->mir[k].name)) continue;
        if (!actor_is(a, adopt[i].name) || adopt[i].gen != act_id(a) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) { adopt[i].actor = 0; continue; }
        float dx = p[0] - s->mir[k].pos[0], dy = p[1] - s->mir[k].pos[1], dz = p[2] - s->mir[k].pos[2];
        if (dx * dx + dy * dy + dz * dz > 9.f) continue;
        adopt[i].actor = 0;
        if (in_my_gear(a) || fused_by_me(a)) {
            rt_log("coop: slot %d: object %u (%s) is the copy's own drop this Link picked up (or fused) first: the owner is told, nothing made", (int)(s - slots), s->mir[k].id, s->mir[k].name);
            take_note(s->net_id, s->mir[k].id);
            s->mir[k].state = 0, s->mir[k].actor = 0;
            coop_enemy_drop_count(2);
            return 1;
        }
        s->mir[k].actor = a, s->mir[k].gen = act_id(a), s->mir[k].state = 3, s->mir[k].ticks = 0, s->mir[k].adopted = 1, s->mir[k].pick_wait = 0, s->mir[k].att = 0, s->mir[k].fuse_ticks = 0, s->mir[k].fuse_until = 0;
        rt_log("coop: slot %d: object %u (%s) is the copy's own drop here, %.1f m off: taken as its copy, none made", (int)(s - slots), s->mir[k].id, s->mir[k].name, sqrtf(dx * dx + dy * dy + dz * dz));
        coop_enemy_drop_count(1);
        return 1;
    }
    return 0;
}
void coop_deleted_here(uint64_t a);   // (below)
static void adopt_sweep(Cpu *c) {   // (once a frame) drops never paired, 10 s on and in no hand: deleted
    uint64_t coop_enemy_hand_holder(uint64_t actor);   // coop_enemy_copy.c (in a hand, not only on a Shooter's list)
    void coop_enemy_drop_count(int k);
    static uint32_t last;
    uint32_t fr = coop_sess_frame_no();
    if (fr == last) return;
    last = fr;
    for (int i = 0; i < ADOPT_N; i++) {
        uint64_t a = adopt[i].actor;
        if (!a || fr - adopt[i].tick < 600) continue;
        adopt[i].actor = 0;
        if (!actor_is(a, adopt[i].name) || adopt[i].gen != act_id(a) || coop_enemy_hand_holder(a) || in_my_gear(a) || fuse_busy(a)) continue;
        coop_deleted_here(a);
        gone_delete(c, a, "drop");   // (a weapon off a rack is placed: its owner's game has it elsewhere)
        rt_log("coop: a copy's own dropped %s was never paired with its owner's object in 10 s: deleted", adopt[i].name);
        coop_enemy_drop_count(5);
    }
}
// A player's copies when it goes: those made deleted, and the create requests still on their way released (wiped
// with the table, they kept the actor manager's request records, which run out; code review, 2026-11-17).
static void mir_release_all(Cpu *c, Slot *s) {
    for (int k = 0; k < COOP_OBJS; k++) {
        if (fuse_take_copy(s, k)) continue;   // (this Link's, on its weapon: not deleted with its owner's copies)
        if (left_take(c, s, k)) continue;     // (a drop: it stays)
        if (s->mir[k].state == 3 && copy_alive(s, k)) copy_delete(c, s, k);
        else if (s->mir[k].state == 2) coop_handle_release(c, s->mir[k].handle);
    }
    memset(s->mir, 0, sizeof s->mir), copies_live[s - slots] = 0, s->world = 0;
}
static int copy_of(uint64_t actor, Slot **out_s, int *out_k) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS && actor && copies_live[i]; k++)
            if (slots[i].mir[k].state == 3 && slots[i].mir[k].actor == actor && slots[i].mir[k].gen == act_id(actor)) { *out_s = &slots[i], *out_k = k; return 1; }
    return 0;
}
// (record, TOTK_COOP_DEBUG=1) Why an Item_ or Obj_ actor near a nocked arrow of this Link, seen while ZR is held, was or
// was not taken as that arrow's fused material by arrow_track_fn's near-actor test, which this mirrors read-only (it
// takes nothing). In the first camp play a Farosh horn was never caught as fused and went out as a made object
// instead; which condition failed was not in the log (research players/P2 section 1). One line per actor, 60 in all.
// How near a nocked arrow a new actor must first be seen to be its fused material: an arrow's material sits at its
// AttachTransOffsetArrow from the arrow, at most 1.529 m among the 211 of the camp save's pouch (the dragons' parts,
// Item_Enemy_211 to 214; the next is 1.478 m). At 1.5 m the step 4a run missed a Farosh horn seen 1.53 m off and took the
// revival fairy instead.
#define FUSE_REACH2 (1.75f * 1.75f)
// What a stand-in's weapon, bow or shield has fused to it: by the item's own link, and by the material's. A material
// made with a stand-in's bow is an actor of this game that moves with that bow: with both Links on one spot it was new
// within FUSE_REACH2 of this Link's nocked arrow, and went out as that arrow's second BombFruit (four times in the play of
// 2026-11-30, each just after the owner's bow was told as fused and its stand-in's was made again; none went off).
static int standin_material(uint64_t a) {
    int coop_fuse_standin_dev(uint64_t a);   // ("A Link's fused Zonai device", below)
    if (coop_fuse_standin_dev(a)) return 1;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        uint64_t eq = slots[i].actor ? eq_of_actor(slots[i].actor) : 0;
        if (!eq || !eq_points_to(eq, slots[i].actor)) continue;   // (its own, never this Link's)
        for (int k = 0; k < 3; k++) if (gear_attachment(eq_item(eq, k)) == a) return 1;
    }
    return 0;
}
static void fuse_capture_diag(uint64_t a, const char *nm, const float p[3], float d2) {
    if (!coop_debug() || zr_tick != arrow_tick || (strncmp(nm, "Item_", 5) && strncmp(nm, "Obj_", 4))) return;
    float na2 = 1e18f;   // the nearest nocked arrow of this Link with no material yet
    for (int i = 0; i < 32; i++) {
        float r[3];
        if (my_arrows[i].actor && my_arrows[i].mine && !my_arrows[i].shot && my_arrows[i].fused_to == 0 && coop_rd(my_arrows[i].actor + COOP_ACTOR_POS, r, 12)) {
            float e = (p[0] - r[0]) * (p[0] - r[0]) + (p[1] - r[1]) * (p[1] - r[1]) + (p[2] - r[2]) * (p[2] - r[2]);
            if (e < na2) na2 = e;
        }
    }
    if (na2 > 9) return;   // (no such arrow within 3 m: not a candidate at all)
    int seen_before = 0;
    for (int i = 0; i < 64; i++) seen_before |= near_actors[i].actor == a && arrow_tick - near_actors[i].seen <= 30;
    static const char *const whys[] = {"beyond 3 m of this Link", "not new: already seen within 3 m of this Link",
                                       "more than 90 ticks after ZR", "in the first 30 ticks",
                                       "no nocked arrow without a material within 1.75 m", "of a name no game copies, or a stand-in's fused material", "taken"};
    int wi = d2 >= 9 ? 0 : seen_before ? 1 : arrow_tick - zr_tick > 90 ? 2 : arrow_tick < 30 ? 3 : na2 >= FUSE_REACH2 ? 4 : deny_name(nm) || standin_material(a) ? 5 : 6;
    // (once per actor and reason: an actor first seen beyond 3 m and then within it gives both lines; the low bits of
    // an actor's address are 0, so the reason goes there)
    static uint64_t said_a[32];
    static int said_n;
    uint64_t sk = a | (uint64_t)wi;
    for (int i = 0; i < 32; i++) if (said_a[i] == sk) return;
    if (said_n >= 60) return;
    said_a[said_n++ % 32] = sk;
    const char *why = whys[wi];
    rt_log("coop: arrow: fuse capture: %s (%llx), %.2f m from this Link, %.2f m from the nearest nocked arrow: %s",
           nm, (unsigned long long)a, sqrtf(d2), sqrtf(na2), why);
}
static int shot_effect_name(const char *nm);   // (below, with the shot effects)
static void arrow_track_fn(uint64_t a, void *arg) {
    char nm[48];
    coop_actor_name(a, nm, sizeof nm);
    Slot *cs;
    int ck;
    if (copy_of(a, &cs, &ck)) return;   // not one of the copies made here
    for (int i = 0; i < 32; i++)
        if (my_arrows[i].actor == a) {
            if (my_arrows[i].gen != act_id(a)) { my_arrows[i].actor = 0; continue; }   // (another actor in a gone one's memory)
            my_arrows[i].seen = arrow_tick;
            return;
        }
    float p[3], q[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(*(uint64_t *)arg + COOP_ACTOR_POS, q, 12)) return;
    float d2 = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]), dco = 1e18f;
    if (!strstr(nm, "Arrow")) {
        // A fused arrow's material is an actor of its own: on choosing BombFruit while drawing, a BombFruit was made
        // 1.0 m from the arrow, moved with it, and was gone once the arrow hit (bow_fuse_3rd.txt, 2026-11-05). An
        // actor first seen within FUSE_REACH2 of an arrow of this Link, while ZR is in use, is sent with the arrows. The
        // actors near this Link are kept, so one that was already there (the Link's own gear) is not taken.
        fuse_capture_diag(a, nm, p, d2);
        if (d2 >= 9) return;
        int free = -1;
        for (int i = 0; i < 64; i++) {
            // (a stale entry is not this actor: a new BombFruit got the address of one that had gone 2 s before and
            // was not taken for the next arrow's material, bow_fuse_3rd.txt)
            if (near_actors[i].actor == a && arrow_tick - near_actors[i].seen <= 30) { near_actors[i].seen = arrow_tick; return; }
            if (free < 0 && (!near_actors[i].actor || arrow_tick - near_actors[i].seen > 30)) free = i;
        }
        if (free >= 0) near_actors[free].actor = a, near_actors[free].seen = arrow_tick;
        if (arrow_tick - zr_tick > 90 || arrow_tick < 30 || !strcmp(nm, "Player") || !strncmp(nm, "Armor_", 6) ||
            !strncmp(nm, "Weapon_", 7) || !strncmp(nm, "Accessory_", 10) || !strncmp(nm, "PlayerRaul", 10) ||
            // (a scene's, a character's or an enemy's actor is never a material, as for the shield: the
            // fairy that revives a Link, Dm_Npc_RevivalFairy, was taken for an arrow's in the step 4a run, 2026-11-18)
            !strncmp(nm, "Dm_", 3) || !strncmp(nm, "Npc_", 4) || !strncmp(nm, "Enemy_", 6) ||
            // (nor a fused material's own field or the element system's product (shot_effect_name, below): a Farosh
            // horn's ExpandItemEnemyElectricField and ExpandFruitElectricWaterField, which woke by the next nocked
            // arrow, were taken for its material in the step 4a run, 2026-11-18)
            // (nor a name every receiver refuses (arrow_copies): PlayerCamera, EventCamera and CameraXLinkControl, coming
            // near a Link that had an arrow nocked, were sent as its arrow's materials to the end of the
            // record, 2026-11-30. Not prop_skip: its fused_name is this Link's own bow's material, the very thing looked for,
            // and its prop_skip_fixed has the dragons' back items, which can be on an arrow.)
            shot_effect_name(nm) || deny_name(nm) || standin_material(a)) return;
        int by = 0;
        for (int i = 0; i < 32 && !by; i++) {
            float r[3];
            if (my_arrows[i].actor && my_arrows[i].mine && my_arrows[i].fused_to == 0 && coop_rd(my_arrows[i].actor + COOP_ACTOR_POS, r, 12))
                by = (p[0] - r[0]) * (p[0] - r[0]) + (p[1] - r[1]) * (p[1] - r[1]) + (p[2] - r[2]) * (p[2] - r[2]) < FUSE_REACH2 ? (int)my_arrows[i].id : 0;
        }
        if (!by) return;
        for (int i = 0; i < 32; i++)
            if (!my_arrows[i].actor) {
                my_arrows[i].actor = a, my_arrows[i].gen = act_id(a), my_arrows[i].mine = 1, my_arrows[i].seen = arrow_tick, my_arrows[i].fused_to = by, my_arrows[i].shot = 0, my_arrows[i].gone = 0;
                my_arrows[i].id = next_arrow_id++;
                snprintf(my_arrows[i].name, sizeof my_arrows[i].name, "%s", nm);
                rt_log("coop: my arrow %d is fused with %s (%u, %llx)", by, nm, my_arrows[i].id, (unsigned long long)a);
                return;
            }
        return;
    }
    // Mine only when nearer this Link than any co-op Link: with both standing together, each game took the other
    // proxy's quiver arrows and the other's copies as its own, and the two fed each other (2026-11-05). A co-op Link
    // counts before it is LIVE too.
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        if (slots[i].actor && coop_rd(slots[i].actor + COOP_ACTOR_POS, r, 12)) {
            float e = (p[0] - r[0]) * (p[0] - r[0]) + (p[1] - r[1]) * (p[1] - r[1]) + (p[2] - r[2]) * (p[2] - r[2]);
            if (e < dco) dco = e;
        }
    }
    for (int i = 0; i < 32; i++)
        if (!my_arrows[i].actor) {
            my_arrows[i].actor = a, my_arrows[i].gen = act_id(a), my_arrows[i].mine = arrow_tick - zr_tick <= 90 && d2 < 9 && d2 < dco, my_arrows[i].seen = arrow_tick;
            my_arrows[i].fused_to = 0, my_arrows[i].shot = 0, my_arrows[i].gone = 0, my_arrows[i].enemy = 0;
            // (An enemy's arrow is not this mirror's: the enemy sync makes a copy's shot from its owner's shoot request,
            // coop_enemy_shot.c.)
            my_arrows[i].id = my_arrows[i].mine ? next_arrow_id++ : 0;
            snprintf(my_arrows[i].name, sizeof my_arrows[i].name, "%s", nm);
            if (my_arrows[i].mine) rt_log("coop: my arrow %u is %s (%llx)", my_arrows[i].id, nm, (unsigned long long)a);
            return;
        }
}
static void mat_quat(const float *r, float q[4]);
static void quat_mat(const float q[4], float *r);
static int this_paused;   // (set by the tick; defined below)
static int report_arrows(Cpu *c, uint64_t me, CoopObj *out) {
    void coop_actors_live(void (*fn)(uint64_t actor, void *arg), void *arg);   // coop_world.c
    arrow_tick++;
    if (local_buttons >> 9 & 1) zr_tick = arrow_tick;
    coop_actors_live(arrow_track_fn, &me);
    int n = 0;
    memset(out, 0, sizeof(CoopObj) * COOP_OBJS);
    // Whether the bow is in hand: an arrow near this Link is sent only while it is. After the bow was put away the
    // nocked arrow's copy stayed at the proxy's hand for a while: the arrow is still
    // there in this game for a moment.
    // (only on this Link's own EquipmentUser, and not while the game is paused: during a save load eq_of_actor gave a
    // co-op Link's half-built one and main+0x3e322c on it crashed, load_3rd.txt; unknown counts as in hand)
    uint64_t eq = eq_of_actor(me);
    int bow_out = 1;
    if (eq && !this_paused && eq_points_to(eq, me) && gear_in_hand(c, eq, 3) == 0) bow_out = 0;
    float mp[3] = {0};
    coop_rd(me + COOP_ACTOR_POS, mp, 12);
    for (int i = 0; i < 32; i++) {
        if (!my_arrows[i].actor) continue;
        if (arrow_tick - my_arrows[i].seen > 30) { my_arrows[i].actor = 0; continue; }   // gone (not updated for 1 s)
        if (my_arrows[i].seen != arrow_tick) continue;
        char anm[48];   // another actor in its memory (below)
        if (strcmp(coop_actor_name(my_arrows[i].actor, anm, sizeof anm), my_arrows[i].name)) { my_arrows[i].actor = 0; continue; }
        // Going away (state 7..11: a fused material set off where its arrow hit): not sent, so the other games hear of
        // it at once (it stays in the live list about 0.5 s more, and the copy's blast came 1 s late, an impact
        // log, bow_fuse_3rd.txt). It is kept, no longer this Link's, so it is not taken again as new while it is
        // still listed; once alive again, its memory holds another actor of the same name (the game reuses a
        // BombFruit's for the next one), and the entry is forgotten so that one is taken as new. A name changed (above)
        // is another actor too. Kept as this Link's, a fused BombFruit's number was sent again after its blast, as a
        // new BombFruit 5 m off and then as the PouchPlayer at 0 0 0, and the other game set off a second blast there;
        // kept for good, the entry took every later BombFruit and the next bomb arrows were not sent (a play session,
        // 2026-11-06).
        int32_t ast = 0;
        int alive = coop_rd(my_arrows[i].actor + COOP_ACTOR_STATE, &ast, 4) && ast >= 2 && ast <= 6;
        if (!alive) { my_arrows[i].gone = 1, my_arrows[i].mine = 0; continue; }
        if (my_arrows[i].gone) { my_arrows[i].actor = 0; continue; }
        // (taken before its stand-in's item had its link to it: let go of. near_actors has it, so it is not new again)
        if (my_arrows[i].mine && my_arrows[i].fused_to && standin_material(my_arrows[i].actor)) {
            rt_log("coop: my arrow %d's %s (%u) is what a stand-in's item has fused: not sent any more", my_arrows[i].fused_to, my_arrows[i].name, my_arrows[i].id);
            my_arrows[i].actor = 0;
            continue;
        }
        if (!my_arrows[i].mine || n >= COOP_OBJS) continue;
        CoopObj *o = &out[n];
        float r[9];
        if (!coop_rd(my_arrows[i].actor + COOP_ACTOR_POS, o->pos, 12) || !coop_rd(my_arrows[i].actor + COOP_ACTOR_ROT, r, 36)) continue;
        if (my_arrows[i].enemy) {   // an enemy's: in the world, whatever this Link's bow does
            o->id = my_arrows[i].id;
            coop_actor_name(my_arrows[i].actor, o->name, sizeof o->name);
            mat_quat(r, o->q);
            n++;
            continue;
        }
        // Nocked: within 1.5 m of the bow and never farther since it was made. Once farther it is shot for good: a
        // shot arrow lying near its owner was taken for a nocked one, sent on the bow, and followed the owner about
        // on the other screen.
        float br[9], bp[3];
        int on_bow = bow_frame(me, br, bp) && (o->pos[0] - bp[0]) * (o->pos[0] - bp[0]) + (o->pos[1] - bp[1]) * (o->pos[1] - bp[1]) +
                                                  (o->pos[2] - bp[2]) * (o->pos[2] - bp[2]) < 1.5f * 1.5f;
        if (!on_bow && bow_out) my_arrows[i].shot = 1;   // (made at the ZR press, it can come before the bow is in hand)
        if (my_arrows[i].fused_to)   // a fused material (about 1 m from its arrow) is nocked or shot as its arrow is
            for (int j = 0; j < 32; j++)
                if (my_arrows[j].actor && my_arrows[j].id == (uint32_t)my_arrows[i].fused_to) my_arrows[i].shot = my_arrows[j].shot;
        int nocked = !my_arrows[i].shot;
        if (!bow_out && nocked) continue;   // put away
        o->id = my_arrows[i].id;
        coop_actor_name(my_arrows[i].actor, o->name, sizeof o->name);
        if (my_arrows[i].fused_to) o->flags |= COOP_OBJ_FUSED;   // shown and kept out of reach as its arrow is
        // Within 2.5 m of this Link (nocked): sent in the frame of its bow's model, so the other games put it on the
        // proxy's bow as they show it. Sent as a world place, with this Link's own place in another packet, it shook
        // 0.3 m about the proxy's bow as the owner walked (bow_walk_3rd.txt); in the Link's frame it still trailed the
        // bow a little, which comes with the proxy's pose.
        float lp[3], lr[9], mp[3];
        if (nocked && coop_rd(me + COOP_ACTOR_POS, mp, 12) && bow_frame(me, lr, lp)) {
            float d[3] = {o->pos[0] - lp[0], o->pos[1] - lp[1], o->pos[2] - lp[2]};
            {
                float rl[9];
                for (int j = 0; j < 3; j++) o->pos[j] = lr[0 * 3 + j] * d[0] + lr[1 * 3 + j] * d[1] + lr[2 * 3 + j] * d[2];
                for (int a = 0; a < 3; a++)
                    for (int b = 0; b < 3; b++) rl[a * 3 + b] = lr[0 * 3 + a] * r[0 * 3 + b] + lr[1 * 3 + a] * r[1 * 3 + b] + lr[2 * 3 + a] * r[2 * 3 + b];
                memcpy(r, rl, sizeof rl);
                o->flags |= COOP_OBJ_LOCAL;
            }
        }
        mat_quat(r, o->q);
        n++;
    }
    return n;
}
// The arrow (its number, as "my arrow N is fused with" gives it) that actor a is the fused material of, of this Link's
// arrows; 0 none. coop_life.c logs how such a material ends here (coop_life_hook, the fused material's end).
int coop_my_arrow_fuse(uint64_t a, char *name, size_t n) {
    for (int i = 0; a && i < 32; i++)
        if (my_arrows[i].actor == a && my_arrows[i].gen == act_id(a) && my_arrows[i].mine && my_arrows[i].fused_to) { snprintf(name, n, "%s", my_arrows[i].name); return my_arrows[i].fused_to; }
    return 0;
}
static int key_missing(uint32_t id);
int coop_korok_left(const char *nm, const float p[3], int made), coop_korok_piece(const char *nm, const float p[3]), coop_korok_left_of(uint64_t actor, const char *nm, const float p[3], int made);   // coop_korok.c
// A copy set off where its owner's went off: a fused arrow material where its arrow hit (arrow_copies), a made object
// its owner's game killed (made_died_apply). Its life taken, or the death of kind 16 when it has no life component (a
// Farosh horn: arrow_copies says why), at the place its owner's was last stated; then left to go off (arrow_copies'
// "going off" branch lets it go after 3 s).
static void setoff_put(uint64_t a);   // ("A tree's cut", below)
static void copy_set_off(Cpu *c, Slot *s, int k, const char *what) {
    int coop_life_of(uint64_t a);
    void coop_set_life(uint64_t a, int v);
    s->mir[k].blowing = 1, s->mir[k].ticks = COPY_WARMUP;   // ticks: from now on, how long it has been going off
    blown[blown_n % 16].key = (uint64_t)s->net_id << 32 | s->mir[k].id, blown[blown_n++ % 16].until_ms = plat_now_ns() / 1000000 + 10000;
    // back where it is shown first: its place and body were kept 300 m under it (place_copy), and it goes off there
    uint64_t a = s->mir[k].actor;
    _Alignas(16) float mb[12];
    for (int r = 0; r < 3; r++) {
        for (int j = 0; j < 3; j++) mb[r * 4 + j] = s->mir[k].rot[r * 3 + j];
        mb[r * 4 + 3] = s->mir[k].pos[r];
    }
    memcpy((void *)(uintptr_t)(a + COOP_ACTOR_POS), s->mir[k].pos, 12);
    uint64_t phys = coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0, body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
    if (body) coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, body, (uint64_t)(uintptr_t)mb, 0, 0);
    int life = coop_life_of(s->mir[k].actor);
    setoff_put(a);   // (what its death drops is its owner's to leave: coop_enemy_loot.c "A drop once")
    if (life >= 0) coop_set_life(s->mir[k].actor, 0);
    else coop_guest_call(c, MOD_MAIN_BASE + 0x1953184, s->mir[k].actor, 16, 0, 0);   // (no life: the owner's death, above)
    static int said;
    if (said++ < 40) rt_log("coop: slot %d: %.2f s: %s %s (%u) went off in its owner's game: set off here (life %d%s, at %.2f %.2f %.2f; wall %llu ms)",
                            (int)(s - slots), frame_step_world_us() / 1e6, what, s->mir[k].name, s->mir[k].id, life,
                            life < 0 ? ": no life component, so given the death request, kind 16" : "", s->mir[k].pos[0],
                            s->mir[k].pos[1], s->mir[k].pos[2], (unsigned long long)(plat_now_ns() / 1000000));
}
static void arrow_copies(Cpu *c, Slot *s) {
    adopt_sweep(c);   // ("A dropped weapon, once")
    for (int k = 0; k < COOP_OBJS; k++) {   // copies whose arrow is gone
        if (!s->mir[k].state) continue;
        if (fuse_take_copy(s, k)) continue;   // (fused to this Link's gear: its owner is told, whether it still lists it or not)
        if (s->mir[k].state == 3 && (s->mir[k].att == 2 || s->mir[k].att == 3) && s->mir[k].fuse_ticks < 300) {
            uint32_t mk = 0;   // (not while its steps are stopped, as in a pause: the actor's masks main+0x420dbc passes to them)
            if (coop_rd(s->mir[k].actor + 0x3fc, &mk, 4) && !(mk & 0xc4) && ++s->mir[k].fuse_ticks == 300)
                rt_log("coop: fuse: the copy of player %d's object %u (%s) stands at attachment state %d for 5 s: driven again", s->net_id, s->mir[k].id, s->mir[k].name, s->mir[k].att);
        }
        int still = 0;
        for (int j = 0; j < COOP_OBJS && !still; j++) still = s->objs_want[j].id == s->mir[k].id && !((s->mir[k].id & COOP_OBJ_KEYED) && !key_missing(s->mir[k].id));   // (a keyed one's copy goes as its own one is here)
        if (still) { s->mir[k].pick_wait = 0, s->mir[k].fuse_until = 0; continue; }   // (listed again, as after its owner's next drop: a later wait starts anew)
        if (s->mir[k].state == 3 && copy_alive(s, k)) {   // (a Fuse of it under way: settled in a tick or two, kept 2 s at most)
            int fst = att_state(s->mir[k].actor);
            if ((fst == 2 || fst == 3) && !s->mir[k].fuse_until) s->mir[k].fuse_until = taken_tick + 120;
            if ((fst == 2 || fst == 3) && taken_tick < s->mir[k].fuse_until) continue;
        }
        if (s->mir[k].state == 3 && s->mir[k].keep_until > taken_tick) continue;   // (handed over here: obj_handover_apply)
        // A copy that is a part of a build (coop_ctn.c took it in where it stood) is the build's while it is one: not
        // deleted when its owner stops sending it as a plain object.
        int coop_ctn_part(uint64_t a);
        if (s->mir[k].state == 3 && (coop_ctn_part(s->mir[k].actor) || coop_ent_is(s->mir[k].actor))) continue;
        // A thing that became an entity in its owner's game (it was glued) stops being listed a moment before its
        // statement arrives, and the entity sync then takes this copy over (coop_obj_entity). So a copy of something
        // that can be glued is kept a second after its owner stops listing it. Arrows, beams and fused gear go at once.
        if (s->mir[k].state == 3 && !strstr(s->mir[k].name, "Arrow") && strcmp(s->mir[k].name, "PlayerBeam") &&
            !pickable(s->mir[k].name) && !strstr(s->mir[k].name, "Capsule") &&   // (a thing its owner picked up goes at once: no second pick-up)
            !(s->mir[k].flags & (COOP_OBJ_FUSED | COOP_OBJ_LOCAL | COOP_OBJ_ONLINK))) {
            static struct { int owner; uint32_t id; int since; } hold[512];
            int h = -1, fr = 0;
            for (int q = 0; q < 512; q++) {
                if (hold[q].id == s->mir[k].id && hold[q].owner == s->net_id && taken_tick - hold[q].since < 300) h = q;
                if (hold[q].since < hold[fr].since) fr = q;
            }
            if (h < 0) h = fr, hold[h].owner = s->net_id, hold[h].id = s->mir[k].id, hold[h].since = taken_tick;
            if (taken_tick - hold[h].since < 30) continue;
        }
        // A shot arrow's fused material that goes in its owner's game went off where the arrow hit (a bomb flower's
        // blast; the tester's list: all arrow effects): its copy here is set off the same way, its life taken and its
        // own update let run, instead of being deleted. (A nocked one goes when the bow is put away: deleted.)
        // A material with no life component is set off by the death its owner's game gives it instead: Farosh's horn
        // (Item_Enemy_213) has no life (its pack has no life parameter, a DeathParam of Item_Enemy_ExpandChemical), and
        // taking it set nothing off (the fourth step 4a runs: six copies, "life -1", none went off, no field in A). In the
        // fifth run the owner's game ended each of its horns with the death request main+0x1953184(horn, 16, 0), from
        // main+0x196305c, then the death component's delete 20 ms later (coop_life.c fuse_end_log, every horn the same).
        // So the copy is given that request, kind 16. Only the horn was seen: another lifeless material may die
        // another way, and coop_life.c logs it.
        if (s->mir[k].state == 3 && s->mir[k].actor && (s->mir[k].flags & COOP_OBJ_FUSED) && !(s->mir[k].flags & COOP_OBJ_LOCAL) &&
            !s->mir[k].blowing && copy_alive(s, k)) {
            copy_set_off(c, s, k, "the fused");
            continue;
        }
        // (A beam's copy is deleted when the owner's beam ends. Left to fly on 0.25 s so it could burst where it hits
        // here too, it flew on through the wall: a copy has no hit of its own, a play session, 2026-11-06. The burst
        // where the owner's beam hits is not shown here: what makes it is not found.)
        if (s->mir[k].blowing && s->mir[k].state == 3) {   // going off: left to do it, then let go (3 s)
            int32_t st = 0;
            int alive = coop_rd(s->mir[k].actor + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6;
            if (++s->mir[k].ticks < COPY_WARMUP + 180 && alive) continue;
            static int said_go;
            if (said_go++ < 40)
                rt_log("coop: slot %d: the copy of %s (%u) %s %d ticks after it was set off", (int)(s - slots), s->mir[k].name, s->mir[k].id,
                       alive ? "had not gone off" : "went off", s->mir[k].ticks - COPY_WARMUP);
            if (copy_alive(s, k)) gone_delete(c, s->mir[k].actor, "copy");
            set_driven(s->mir[k].actor);   // (below)
            s->mir[k].state = 0, s->mir[k].actor = 0;
            continue;
        }
        // A copy let go is not taken for this game's own object while it goes away: a fused BombFruit's copy, left
        // after its blast, was sent back as a placed BombFruit this game moved, and the other game showed a copy of it,
        // a bomb that could go off there.
        {   // ("A dropped weapon, once") its owner's enemy picked it up and this game's copy of that enemy holds it now
            uint64_t coop_enemy_hand_holder(uint64_t actor);   // (in a hand, not only on a Shooter's list: coop_enemy_copy.c)
            if (s->mir[k].actor && copy_alive(s, k) && coop_enemy_hand_holder(s->mir[k].actor)) {
                if (s->mir[k].pick_wait) atomic_fetch_add(&n_pick_wait_hand, 1);
                ehold_note(s->net_id, s->mir[k].id, s->mir[k].actor, s->mir[k].name), s->mir[k].state = 0, s->mir[k].actor = 0;
                continue;
            }
            // An adopted drop its owner no longer lists: most likely its owner's enemy picked it up, and this game's copy
            // of that enemy picks up this one when the pick message comes (ENM_PICK, coop_enemy_fx.c pick_own) and shows
            // as holding it at the held set's next rebuild (four times a second). Kept 1.5 s for that, not deleted at
            // once; then deleted as before. (The Shooter's list misread of before, mended in 5c677a972, covered this gap
            // by chance.) Counted: waits ended in a hand here, waits run out.
            if (s->mir[k].adopted && s->mir[k].state == 3 && copy_alive(s, k)) {
                if (!s->mir[k].pick_wait) s->mir[k].pick_wait = taken_tick + 90;
                {   // This Link picked it up meanwhile, while its owner's enemy holds the owner's: two in two hands. The
                    // pick-up itself is not refused (what keeps a lying item from a Link's pick-up is not read); it is
                    // settled as a pick-up by this Link first is (adopt_for): the owner is told, its own goes, and one
                    // weapon remains, this Link's. Counted (the lead's review of 09dd12d5: "refuse" asked, not built).
                    uint64_t me = coop_player_actor(), my_eq = me ? eq_of_actor(me) : 0;
                    int mine = 0;
                    for (int row = 0; my_eq && row < 24 && !mine; row++) mine = gear_row_actor(my_eq, row) == s->mir[k].actor;
                    if (mine) {
                        atomic_fetch_add(&n_pick_wait_link, 1);
                        rt_log("coop: slot %d: the copy of object %u (%s), waiting for its pick-up here, was picked up by this Link: the owner is told (%u so far)",
                               (int)(s - slots), s->mir[k].id, s->mir[k].name, atomic_load(&n_pick_wait_link));
                        take_note(s->net_id, s->mir[k].id);
                        s->mir[k].state = 0, s->mir[k].actor = 0;
                        continue;
                    }
                }
                if (taken_tick < s->mir[k].pick_wait) continue;
                atomic_fetch_add(&n_pick_wait_out, 1);
                static int said_pw;
                if (said_pw++ < 20) rt_log("coop: slot %d: the copy of object %u (%s), a copy's own drop, no longer listed and in no hand here after 1.5 s: deleted (%u waits ended in a hand, %u ran out)",
                                           (int)(s - slots), s->mir[k].id, s->mir[k].name, atomic_load(&n_pick_wait_hand), atomic_load(&n_pick_wait_out));
            }
        }
        if (s->mir[k].actor && copy_alive(s, k))   // (not another actor in its memory)
            copy_delete(c, s, k), set_driven(s->mir[k].actor);
        if (s->mir[k].state == 2) continue;   // its create is still pending: claimed (then deleted) once it is there
        s->mir[k].state = 0, s->mir[k].actor = 0;
    }
    for (int j = 0; j < COOP_OBJS; j++) {   // new arrows, and where each one is now
        const CoopObj *o = &s->objs_want[j];
        if (left_hold(s, o)) continue;
        if (!o->id || (o->flags & COOP_OBJ_ONENEMY) || ((o->id & COOP_OBJ_KEYED) && !key_missing(o->id))) continue;   // keyed: this game's own is moved (fixed to an enemy: fix_receive)
        if (coop_korok_left(o->name, o->pos, !(o->id & COOP_OBJ_KEYED))) continue;   // (a Korok's puzzle this player is not at, or that was solved without them: coop_korok.c)
        if (was_taken(s->net_id, o->id)) {   // picked up here: the owner deletes its own
            // (a hand-over's old number: kept from being made again while its old owner still sends it, up to its cap;
            // 10 s alone was short for an owner in a menu, review 2 finding 14)
            take_again(s->net_id, o->id);
            for (int t = 0; t < 32; t++)
                if (taken[t].owner == s->net_id && taken[t].id == o->id && taken[t].cap > taken_tick && taken[t].until < taken_tick + 90) taken[t].until = taken_tick + 90;
            continue;
        }
        if (ehold_skip(s->net_id, o->id)) {   // in a copy enemy's hand here (ehold)
            static int said_eh;
            if (said_eh++ < 20) rt_log("coop: slot %d: object %u (%s) is still in a copy enemy's hand here: not made", (int)(s - slots), o->id, o->name);
            continue;
        }
        int went = 0;   // set off here already: not made again (one was, and went off a second time, see report_arrows)
        for (int b = 0; b < 16 && !went; b++)
            went = blown[b].key == ((uint64_t)s->net_id << 32 | o->id) && blown[b].until_ms > plat_now_ns() / 1000000;
        if (went) continue;
        // (the sender filters too, but a sender's filter is not a check; a chest only once its owner's chest record,
        // sent for a chest an enemy dropped alone, is in: coop_chest.c)
        if (deny_name(o->name) && !(coop_chest_name(o->name) && coop_chest_known(s->net_id, o->id))) continue;
        int k = 0;
        while (k < COOP_OBJS && !(s->mir[k].state && s->mir[k].id == o->id)) k++;
        if (k == COOP_OBJS && ((o->flags & COOP_OBJ_AWAY) || left_unloaded(s, o->id))) continue;   // (its owner has unloaded it: a copy here is kept, none is made)
        if (k == COOP_OBJS) {
            for (k = 0; k < COOP_OBJS && s->mir[k].state; k++) {}
            if (k == COOP_OBJS) continue;
            s->mir[k].id = o->id, s->mir[k].state = 1, s->mir[k].ticks = 0, s->mir[k].actor = 0, s->mir[k].blowing = 0, s->mir[k].launched = 0, s->mir[k].adopted = 0, s->mir[k].pick_wait = 0, s->mir[k].trail = 0, s->mir[k].tstill = 0, s->mir[k].att_name[0] = 0, s->mir[k].life_set = 0, s->mir[k].gen = 0, s->mir[k].att = 0, s->mir[k].fuse_ticks = 0, s->mir[k].fuse_until = 0;
            memcpy(s->mir[k].name, o->name, sizeof s->mir[k].name), s->mir[k].name[sizeof s->mir[k].name - 1] = 0;
        }
        s->mir[k].flags = o->flags;
        // (what is fused to it; a copy made before its owner's material was on, or after it came off, is made again)
        if (strcmp(s->mir[k].att_name, o->att) && !s->mir[k].adopted) {
            if (!s->mir[k].att_off) s->mir[k].att_off = taken_tick;
            if (s->mir[k].state == 3 && (taken_tick - s->mir[k].att_off > 60 || !s->mir[k].att_name[0]) && copy_alive(s, k) && !fuse_busy(s->mir[k].actor) && !in_my_gear(s->mir[k].actor)) {
                rt_log("coop: fuse: slot %d: object %u (%s) has %s fused to it now (was %s): its copy is made again", (int)(s - slots), o->id, o->name,
                       o->att[0] ? o->att : "nothing", s->mir[k].att_name[0] ? s->mir[k].att_name : "nothing");
                copy_delete(c, s, k), set_driven(s->mir[k].actor);
                s->mir[k].state = 1, s->mir[k].actor = 0, s->mir[k].ticks = 0;
            }
            if (s->mir[k].state == 1) memcpy(s->mir[k].att_name, o->att, sizeof s->mir[k].att_name), s->mir[k].life_set = 0, s->mir[k].att_off = 0;
        } else s->mir[k].att_off = 0;
        s->mir[k].ex = o->ex;
        if (s->mir[k].state == 1) s->mir[k].life = o->life, s->mir[k].att_life = o->att_life;
        if (o->flags & (COOP_OBJ_LOCAL | COOP_OBJ_ONLINK)) {   // in the owner's bow's or Link's frame: put on the proxy (place_copy)
            memcpy(s->mir[k].lpos, o->pos, 12);
            quat_mat(o->q, s->mir[k].lrot);
            float pp[3] = {0}, pr[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            if (s->actor && ((o->flags & COOP_OBJ_ONLINK) || !bow_frame(s->actor, pr, pp)))
                coop_rd(s->actor + COOP_ACTOR_POS, pp, 12), coop_rd(s->actor + COOP_ACTOR_ROT, pr, 36);
            for (int i = 0; i < 3; i++) s->mir[k].pos[i] = pp[i] + pr[i * 3] * o->pos[0] + pr[i * 3 + 1] * o->pos[1] + pr[i * 3 + 2] * o->pos[2];
            memcpy(s->mir[k].rot, pr, 36);
        } else {
            memcpy(s->mir[k].pos, o->pos, 12);
            quat_mat(o->q, s->mir[k].rot);
        }
    }
    for (int k = 0; k < COOP_OBJS; k++) {
        // A copy taken into a build (coop_ctn.c): the build moves it, breaks it and ends it. The mirror neither places
        // nor deletes it, nor takes its going as a pick-up, until it is a plain object again.
        {
            int coop_ctn_part(uint64_t a);
            if (s->mir[k].state == 3 && coop_ctn_part(s->mir[k].actor)) continue;
        }
        // Being fused, or fused to an item (this Link's: fuse_take_copy, above; an enemy's is its enemy's): neither placed,
        // deleted as far, nor handed over. A Fuse cancelled or let go leaves it loose, and it is placed again.
        if (s->mir[k].state == 3 && copy_alive(s, k) && copy_fuse_busy(s, k)) continue;
        // Far from every player (coop_far.c): a live copy is deleted and goes back to wanted; a wanted one is not made
        // until it is nearer (TotK Online's server disposes of an actor 1000 m from every player).
        // (a shooting star's copy is kept to STAR_SEND_M, which is its send reach too (report_props): it flies some 700 m
        // from where it is made and lands about 950 m from its Links, and its copy was deleted at 1001 m on the way,
        // build/star-sync3)
#define STAR_SEND_M 1500.0f
int coop_star_on(void);   // coop_enemy_fx.c: the stars' sync: these reaches only while it is on
        if (s->mir[k].state == 3 && !s->mir[k].blowing && copy_alive(s, k) && coop_far_from_players(s->mir[k].pos) &&
            (strcmp(s->mir[k].name, "FldObj_ShootingStar") || !coop_star_on() || coop_far_nearest(s->mir[k].pos) > STAR_SEND_M)) {
            rt_log("coop: far: slot %d: the copy of %s (%u) is %.0f m from every player: deleted", (int)(s - slots), s->mir[k].name,
                   s->mir[k].id, coop_far_nearest(s->mir[k].pos));
            copy_delete(c, s, k), set_driven(s->mir[k].actor);
            s->mir[k].state = 1, s->mir[k].actor = 0, s->mir[k].ticks = 0;
            continue;
        }
        if (s->mir[k].state == 1 && coop_far_from_players(s->mir[k].pos)) continue;
        if (s->mir[k].state == 1 && ((s->mir[k].flags & COOP_OBJ_AWAY) || copy_wait(s, k))) continue;
        // Test (TOTK_COOP_TEST_NO_COPY=<name>): no copy of another player's object of that name is made here, so its
        // death finds none and the blast is made at its place (destroy_apply's "no copy of it here"): the test of the
        // spawn-at-place blast, as when the copy was out of this game's range.
        if (s->mir[k].state == 1) {
            static int parsed;
            static char nc[48];
            if (!parsed) {
                parsed = 1;
                const char *v = cfg_get("TOTK_COOP_TEST_NO_COPY");
                if (v) snprintf(nc, sizeof nc, "%s", v);
            }
            if (nc[0] && !strcmp(nc, s->mir[k].name)) {
                static int said;
                if (said++ < 5) rt_log("coop: test: no copy: %s (%u) of player %d not made here (TOTK_COOP_TEST_NO_COPY)", s->mir[k].name, s->mir[k].id, s->net_id);
                continue;
            }
        }
        if (s->mir[k].state == 1 && adopt_for(s, k)) continue;   // ("A dropped weapon, once")
        if (s->mir[k].state == 1 && !create_budget(s)) continue;
        if (s->mir[k].state == 1 && (coop_chest_name(s->mir[k].name)
                                         ? coop_chest_create(c, s->net_id, s->mir[k].id, s->mir[k].name, s->mir[k].pos, s->mir[k].rot, s->mir[k].handle)
                                         : !strncmp(s->mir[k].name, "Weapon_", 7) ? weapon_create(c, s->mir[k].name, s->mir[k].att_name, s->mir[k].pos, s->mir[k].rot, s->mir[k].handle, s->mir[k].life, s->mir[k].ex)
                                         : coop_request_create(c, s->mir[k].name, s->mir[k].pos, s->mir[k].rot, s->mir[k].handle)))
            s->mir[k].state = 2;
        else if (s->mir[k].state == 2) {
            int st = coop_handle_status(s->mir[k].handle);
            if (st == 4) {   // released, and asked for again only later: copy_failed
                coop_handle_release(c, s->mir[k].handle);
                copy_failed(s, k);
                s->mir[k].state = 0;
            }
            else if (st == 3) {
                s->mir[k].actor = coop_claim(c, s->mir[k].handle, s->mir[k].link, &s->mir[k].ref);
                s->mir[k].gen = act_id(s->mir[k].actor);
                s->mir[k].state = s->mir[k].actor ? 3 : 0;
                static int said;
                if (s->mir[k].actor && said++ < 20) rt_log("coop: slot %d: a copy of object %u (%s) is here", (int)(s - slots), s->mir[k].id, s->mir[k].name);
                { void coop_census_maker(uint64_t actor, int tag); coop_census_maker(s->mir[k].actor, 1); }   // (the census: the mirror's copy, coop_check.c)
                if (s->mir[k].actor && !strncmp(s->mir[k].name, "Obj_SkyFallenBox", 16)) { void coop_sky_copy_came(void); coop_sky_copy_came(); }   // (coop_enemy_fx.c: the hold's guard)
                if (s->mir[k].actor && !strcmp(s->mir[k].name, "FldObj_ShootingStar")) { void coop_star_copy_came(void); coop_star_copy_came(); }   // (the same, for the stars)
                if (s->mir[k].actor && coop_chest_name(s->mir[k].name)) coop_chest_copy_made(s->net_id, s->mir[k].id, s->mir[k].actor);
            }
        } else if (s->mir[k].state == 3 && ++s->mir[k].ticks >= COPY_WARMUP) {
            // (unloaded by this game, in this Link's travel: neither picked up nor destroyed here. Told as that, its owner's
            // own went, though its world stands; wanted again)
            if (!copy_alive(s, k) && copy_unloaded(s->mir[k].actor, s->mir[k].gen)) {
                static int said_un;
                if (said_un++ < 20) rt_log("coop: away: slot %d: this game unloaded its copy of object %u (%s): its owner's stays", (int)(s - slots), s->mir[k].id, s->mir[k].name);
                s->mir[k].state = 1, s->mir[k].actor = 0, s->mir[k].ticks = 0;
                continue;
            }
            copy_lives(s, k);
            if ((coop_hand_has(s->mir[k].actor, RECALL_SITE_MIRROR) || link_lifts() == s->mir[k].actor) && obj_take_over(s, k)) continue;   // (held, lifted or rewound here: this game's now, plan 44.2 item 3)
            {   // ("A dropped weapon, once") picked up by a copy enemy here as its owner's was: the enemy's now
                uint64_t coop_enemy_hand_holder(uint64_t actor);   // (in a hand, not only on a Shooter's list: coop_enemy_copy.c)
                void coop_enemy_drop_count(int k);
                if (coop_enemy_hand_holder(s->mir[k].actor)) {
                    rt_log("coop: slot %d: the copy of object %u (%s) is in an enemy's hand here: let go of by the mirror", (int)(s - slots), s->mir[k].id, s->mir[k].name);
                    ehold_note(s->net_id, s->mir[k].id, s->mir[k].actor, s->mir[k].name);
                    s->mir[k].state = 0, s->mir[k].actor = 0;
                    coop_enemy_drop_count(4);
                    continue;
                }
            }
            // picked up here? An arrow's copy too: awake, a stuck arrow's copy could be picked up again and again
            //
            if (pickable(s->mir[k].name) || strstr(s->mir[k].name, "Arrow")) {
                int32_t st = 0;
                char nm[48];
                float me_p[3] = {1e9f, 1e9f, 1e9f}, *q = s->mir[k].pos;
                uint64_t me = coop_player_actor();
                if (me) coop_rd(me + COOP_ACTOR_POS, me_p, 12);
                float d2 = (me_p[0] - q[0]) * (me_p[0] - q[0]) + (me_p[1] - q[1]) * (me_p[1] - q[1]) + (me_p[2] - q[2]) * (me_p[2] - q[2]);
                int gone = !coop_rd(s->mir[k].actor + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 ||
                           strcmp(coop_actor_name(s->mir[k].actor, nm, sizeof nm), s->mir[k].name);
                if (gone && d2 > 9) { s->mir[k].state = 0, s->mir[k].actor = 0; continue; }   // gone, not by this Link (3 m)
                // A weapon picked up with the hand empty is not deleted: the copy becomes this Link's own (the tester's
                // session, 2026-11-05: the owner kept its sword and picked it up again). It is this Link's now.
                int held = 0;
                uint64_t my_eq = me ? eq_of_actor(me) : 0;
                for (int row = 0; my_eq && row < 24 && !held; row++) held = gear_row_actor(my_eq, row) == s->mir[k].actor;
                if (held) st = -1;
                if (gone || held) {
                    rt_log("coop: slot %d: the copy of object %u (%s) was picked up here (state %d, -1: now this Link's gear); the owner is told",
                           (int)(s - slots), s->mir[k].id, s->mir[k].name, st);
                    take_note(s->net_id, s->mir[k].id);
                    s->mir[k].state = 0, s->mir[k].actor = 0;
                    continue;
                }
            } else if (!strstr(s->mir[k].name, "Arrow") && !(s->mir[k].flags & COOP_OBJ_ONLINK) && strcmp(s->mir[k].name, "PlayerBeam")) {
                // Destroyed here (a bomb flower's copy shot by this game's Link blew up, a play session,
                // 2026-11-05): the owner's own goes too (the same notice as a pick-up), so it cannot be picked up
                // there again; it went off there only when the copy of this Link's arrow happened to touch it.
                int32_t st = 0;
                char nm[48];
                if (!coop_rd(s->mir[k].actor + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 ||
                    strcmp(coop_actor_name(s->mir[k].actor, nm, sizeof nm), s->mir[k].name)) {
                    // An autobuilt part's copy come apart with nobody here holding it with Ultrahand: an accident of
                    // this game's (the other player's stand-in put inside the contraption broke a plank off, and the
                    // whole contraption went in both games: autobuild_stick_3rd.txt pair test); made again, not passed
                    // on. Taken apart by this game's Link (Ultrahand holding in the last 2 s), the owner's comes apart too.
                    extern _Atomic int64_t coop_ultrahand_hold_us;   // coop_spawn.c beam_hook
                    if ((s->mir[k].flags & COOP_OBJ_AUTOBUILT) && frame_step_world_us() - atomic_load(&coop_ultrahand_hold_us) > 2000000) {
                        rt_log("coop: slot %d: the copy of autobuilt %u (%s) came apart here (state %d) with no Ultrahand on it here; made again",
                               (int)(s - slots), s->mir[k].id, s->mir[k].name, st);
                        s->mir[k].state = 1, s->mir[k].actor = 0, s->mir[k].ticks = 0;
                        continue;
                    }
                    rt_log("coop: slot %d: the copy of object %u (%s) went away here (state %d); the owner is told",
                           (int)(s - slots), s->mir[k].id, s->mir[k].name, st);
                    take_note(s->net_id, s->mir[k].id);
                    s->mir[k].state = 0, s->mir[k].actor = 0;
                    continue;
                }
            }
            place_copy(c, s, k);
        }
    }
    int live = 0;
    for (int k = 0; k < COOP_OBJS; k++) live += s->mir[k].state == 3;
    copies_live[s - slots] = live;
}
// A copy after its warmup runs no calc and no update phase (the hooks' part; returns 1 when actor is such a copy).
static int copy_place(Cpu *c, uint64_t actor, uint64_t addr, int calc) {
    Slot *s;
    int k;
    (void)c, (void)addr, (void)calc;
    // A Zonai device's copy runs its own update, so a hit here (the proxy's sword) turns it on, with its effects;
    // so does an item's, so this game's Link can pick it up (pickable). Both are still put at the owner's place every
    // tick (place_copy).
    // An arrow's copy is frozen too, after it is woken (place_copy): running its update, a nocked arrow's copy at the
    // other player's bow could be picked up again and again, and a fused arrow's kept falling asleep and did not
    // show.
    // (a paraglider's copy from its first tick: it went away by itself about 0.5 s after it was made, glide.txt)
    return copy_of(actor, &s, &k) && (s->mir[k].ticks >= COPY_WARMUP || (s->mir[k].flags & COOP_OBJ_ONLINK)) &&
           strncmp(s->mir[k].name, "SpObj_", 6) && !pickable(s->mir[k].name) && !s->mir[k].blowing && strcmp(s->mir[k].name, "PlayerBeam") &&
           strcmp(s->mir[k].name, "LightningStrike") &&   // (a strike's copy plays out by itself)
           !copy_fuse_busy(s, k);   // (the Fuse's own steps are its attachment component's, in its calc)
}
// A beam's copy. Made at scale 1, it showed much larger: the owner's beam is at 0.3 (actor +0x2e4..+0x2ec, set by the
// swing that makes it; a memory dump of both). Driven from the reports, its speed went
// 0, 50 and 100 m/s from tick to tick (the reports come unevenly), where the owner's beam goes a steady 50 m/s
// (+0x320 and +0x338, a beam log), and it spun much faster than the owner's. So it is put at its first
// place until it has moved 0.4 m, then given that way at 50 m/s and left to fly; put back on the reported place only
// when it is more than 3 m off.
static void beam_copy(Cpu *c, Slot *s, int k, float m[12]) {
    uint64_t actor = s->mir[k].actor;
    float sc[3] = {0.3f, 0.3f, 0.3f};
    memcpy((void *)(uintptr_t)(actor + 0x2e4), sc, sizeof sc);
    uint64_t phys = coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
    uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
    const float *q = s->mir[k].pos;
    _Alignas(16) float v[4] = {0, 0, 0, 0}, w[4] = {0, 0, 0, 0};
    if (s->mir[k].launched == 0) memcpy(s->mir[k].b0, q, 12), s->mir[k].launched = 1;
    if (s->mir[k].launched == 1) {
        float d[3] = {q[0] - s->mir[k].b0[0], q[1] - s->mir[k].b0[1], q[2] - s->mir[k].b0[2]};
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, actor, (uint64_t)(uintptr_t)m, 0, 0);
        if (l > 0.4f) {
            for (int i = 0; i < 3; i++) s->mir[k].bv[i] = d[i] / l * 50.0f;
            s->mir[k].launched = 2;
        }
    }
    if (s->mir[k].launched == 2) {
        memcpy(v, s->mir[k].bv, 12);
        memcpy((void *)(uintptr_t)(actor + 0x320), v, 12), memcpy((void *)(uintptr_t)(actor + 0x338), v, 12);
        float p[3] = {0};
        coop_rd(actor + COOP_ACTOR_POS, p, 12);
        float e2 = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]);
        if (!s->mir[k].blowing && e2 > 9) coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, actor, (uint64_t)(uintptr_t)m, 0, 0);
    }
    if (body) {
        coop_guest_call(c, MOD_MAIN_BASE + 0x567750, body, (uint64_t)(uintptr_t)v, 0, 0);   // SetLinearVelocity
        coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)w, 0, 0);   // SetAngularVelocity
    }
}
// ---- The other players' arrow trails (facts/player.md, "Arrows": Trail; the lead's item, 2026-11-25) ----
// A shot arrow makes its trail once, as its flight starts: the flight object at [[arrow+0x228]+0x3d8]+0x340 (vtable
// main+0x3693970), whose start main+0x1d24498 emits "ArrowTail" (or "LongThrow_ArrowTail" and "LongThrow_SonicWave")
// on the arrow's XLink user through main+0x4f4e40 and keeps the handles at +0x1b0 and +0x1c0, +0x1ed set once made
// [read]. An arrow's copy is placed, never shot, so it made none. And its actor is kept 300 m under the place it is
// drawn at (place_copy, so it cannot be picked up), so an effect made on it would be made there, where nothing shows it
// [guess: the two flag words in which net-builder found such an emit's pool entry different from a shot arrow's,
// +0x8 0x2 against 0x402 and +0x34 0x3 against 0xf, are taken here for its being out of view; not read]. So while its
// owner's arrow flies (it moves over ARROW_FLY_M a tick, and is neither nocked, nor fused, nor on the Link), the copy's
// actor is left at its place, where a flying arrow is not picked up, and the game's own flight start is run once on
// the copy's flight object; once it has stood ARROW_STILL ticks (stuck), the trail is stopped by its handles
// (main+0x6e34e8, which checks each half first) and the copy goes under again. Counted.
// Its physics body is not moved with it: place_copy still sets the body 300 m under it every tick (SetTransform on the
// body, the arrow branch), so nothing in this game is touched, pushed or set off by the copy in flight; its calc is
// frozen, so its flight update casts no hits either [read: place_copy]. Only the actor's place is its own then: a
// pick-up goes by it, so for the moment it flies a Link standing in its path could be offered it (a nocked or stuck
// one, which is how a copy was taken before, stays under).
#define ARROW_FLY_M 0.3f
#define ARROW_STILL 6
static _Atomic uint32_t n_trail_made, n_trail_noobj, n_trail_ended;
void arrow_trail(Cpu *c, Slot *s, int k) {
    uint64_t actor = s->mir[k].actor;
    if (!actor || !strstr(s->mir[k].name, "Arrow") || (s->mir[k].flags & (COOP_OBJ_LOCAL | COOP_OBJ_FUSED | COOP_OBJ_ONLINK)) || s->mir[k].blowing) {
        memcpy(s->mir[k].tlast, s->mir[k].pos, 12);
        return;
    }
    float d[3] = {s->mir[k].pos[0] - s->mir[k].tlast[0], s->mir[k].pos[1] - s->mir[k].tlast[1], s->mir[k].pos[2] - s->mir[k].tlast[2]};
    int moved = d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > ARROW_FLY_M * ARROW_FLY_M;
    memcpy(s->mir[k].tlast, s->mir[k].pos, 12);
    s->mir[k].tstill = moved ? 0 : s->mir[k].tstill + 1;
    uint64_t comp = coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x3d8), fo = comp ? comp + 0x340 : 0;
    if (fo && coop_rd_ptr(fo) != MOD_MAIN_BASE + 0x3693970) fo = 0;
    if (s->mir[k].trail == 0 && moved && s->mir[k].ticks > 1) {   // (its flight's start: at its place, the game's own start run on it)
        s->mir[k].trail = 1;
        if (!fo) { atomic_fetch_add(&n_trail_noobj, 1); return; }
        memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), s->mir[k].pos, 12);
        coop_guest_call(c, MOD_MAIN_BASE + 0x1d24498, fo, 0, 0, 0);
        uint32_t n = atomic_fetch_add(&n_trail_made, 1);
        if (n < 10 || (n & 255) == 0)
            rt_log("coop: arrow trail: the copy of player %d's %s %u: its flight's start run here, its trail made (%u made, %u with no flight object, %u ended)",
                   s->net_id, s->mir[k].name, s->mir[k].id, n + 1, atomic_load(&n_trail_noobj), atomic_load(&n_trail_ended));
    } else if (s->mir[k].trail == 1 && s->mir[k].tstill >= ARROW_STILL) {   // (stuck: its trail stopped)
        s->mir[k].trail = 2;
        if (fo) {
            static _Alignas(16) uint8_t pair[16];
            for (int q = 0; q < 2; q++) {
                memcpy(pair, (void *)(uintptr_t)(fo + 0x1b0 + 0x10 * q), 16);
                coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, (uint64_t)(uintptr_t)pair, (uint64_t)(uint32_t)-1, 0, 0);
            }
        }
        atomic_fetch_add(&n_trail_ended, 1);
    }
}
// Each tick, a copy is put where its arrow is: actor position and rotation, model matrix and the push to the model
// units, as the proxy. Done from the tick, not in one of its own updates: the game stopped calling a frozen arrow's
// calc after two frames (a fused BombFruit's went on), so in a hook only the BombFruit moved (TOTK_COOP_TEST_COPYLOG,
// 2026-11-05).
static void place_copy(Cpu *c, Slot *s, int k) {
    uint64_t actor = s->mir[k].actor;
    if (!copy_alive(s, k)) {   // gone, or its memory is another actor's now: forgotten, nothing done to it
        s->mir[k].state = 0, s->mir[k].actor = 0;
        return;
    }
    if (copy_fuse_busy(s, k)) return;   // (the game's own Fuse places it: also for the stand-in's phase, coop_players_phase)
    // An arrow's copy asks to sleep in its first tick (reason 0, through main+0x55251c: a write watch)
    // and sleeps from the third (actor state 6, its model's +0x244 6), where this game's own arrows stay awake (4); a
    // sleeping arrow is not drawn. It is woken as the actor state machine
    // (main+0x54cb00) wakes one: +0x28's reason bits at 0x10, then bit 19 set and the actor queued for the machine
    // (main+0x2ae413c). Frozen after its warmup (copy_place), it does not ask again.
    // (the paraglider's, the beam's, and a fused material's set off: asleep, it did not go off until this Link's camera
    // turned to it, about half the blasts did not show, and one came late enough to hurt this Link, a play session,
    // 2026-11-06)
    if (strstr(s->mir[k].name, "Arrow") || (s->mir[k].flags & COOP_OBJ_ONLINK) || !strcmp(s->mir[k].name, "PlayerBeam") || s->mir[k].blowing) {
        int32_t st = 0;
        if (coop_rd(actor + COOP_ACTOR_STATE, &st, 4) && st == 6) {
            uint32_t w = LD32(actor + 0x28);
            ST32(actor + 0x28, (w & ~0x7ffu & ~0x80000u) | 0x10u);
            coop_guest_call(c, MOD_MAIN_BASE + 0x2ae413c, actor, 19, 0, 0);
            static int said;
            if (said++ < 6) rt_log("coop: the copy of arrow %u was asleep: woken", s->mir[k].id);
        }
    }
    float m[12];
    for (int r = 0; r < 3; r++) {
        for (int j = 0; j < 3; j++) m[r * 4 + j] = s->mir[k].rot[r * 3 + j];
        m[r * 4 + 3] = s->mir[k].pos[r];
    }
    if (!strcmp(s->mir[k].name, "PlayerBeam")) { beam_copy(c, s, k, m); return; }
    // An arrow the owner sends in its bow's frame (COOP_OBJ_LOCAL: nocked): put on the proxy's bow as it is drawn here
    // (also from proxy_drive, right after the push that puts the bow on the hand). Put at the reported world place,
    // it lagged behind the proxy's bow as the owner moved.
    float pp[3], pr[9];
    if (((s->mir[k].flags & COOP_OBJ_LOCAL) && s->actor && bow_frame(s->actor, pr, pp)) ||
        ((s->mir[k].flags & COOP_OBJ_ONLINK) && s->actor && coop_rd(s->actor + COOP_ACTOR_POS, pp, 12) && coop_rd(s->actor + COOP_ACTOR_ROT, pr, 36))) {
        const float *l = s->mir[k].lpos, *lr = s->mir[k].lrot;
        for (int i = 0; i < 3; i++) {   // on the proxy: P R_local, P t_local
            for (int j = 0; j < 3; j++) m[i * 4 + j] = pr[i * 3 + 0] * lr[0 * 3 + j] + pr[i * 3 + 1] * lr[1 * 3 + j] + pr[i * 3 + 2] * lr[2 * 3 + j];
            m[i * 4 + 3] = pp[i] + pr[i * 3 + 0] * l[0] + pr[i * 3 + 1] * l[1] + pr[i * 3 + 2] * l[2];
            s->mir[k].pos[i] = m[i * 4 + 3];
        }
    }
    memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), s->mir[k].pos, 12);
    memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_ROT), s->mir[k].rot, 36);
    // An arrow's copy at the other player's bow could still be taken (it stayed there; a sparkling spot with an
    // invisible arrow was left where it was taken, and gave an arrow again each time the owner shot; the tester's
    // session, 2026-11-05). The pick-up goes by the actor's place: that is kept 300 m under it, as its body; it is
    // drawn from its model matrix, below.
    // (A material fused to an arrow too: it could be taken off the arrow the same way, a play session.)
    // (the paraglider too: held over the proxy, it is not ridden or taken)
    int arrowish = (strstr(s->mir[k].name, "Arrow") || (s->mir[k].flags & (COOP_OBJ_FUSED | COOP_OBJ_ONLINK))) &&
                   !s->mir[k].blowing;   // not one going off
    void arrow_trail(Cpu *c, Slot *s, int k);
    arrow_trail(c, s, k);   // (its trail: made at its flight's start, and its place its own while it flies)
    if (arrowish && s->mir[k].trail != 1) {
        float low[3] = {s->mir[k].pos[0], s->mir[k].pos[1] - 300.0f, s->mir[k].pos[2]};
        memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), low, 12);
    }
    uint64_t model = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x8) + 0x28);
    static int copylog = -1, n;   // TOTK_COOP_TEST_COPYLOG=1: where each copy is put, every 30th time (test)
    if (copylog < 0) copylog = cfg_get("TOTK_COOP_TEST_COPYLOG") != NULL;
    if (copylog && n++ % 8 == 0) {
        float mt[12] = {0};
        if (model) coop_rd(model + 0x1f8, mt, sizeof mt);
        float pp[3] = {0}, bp[3] = {0}, br[9];
        if (s->actor) coop_rd(s->actor + COOP_ACTOR_POS, pp, 12);
        if (s->actor && bow_frame(s->actor, br, bp)) memcpy(pp, bp, 12);   // from its bow when it has one
        float dm = sqrtf((m[3] - pp[0]) * (m[3] - pp[0]) + (m[7] - pp[1]) * (m[7] - pp[1]) + (m[11] - pp[2]) * (m[11] - pp[2]));
        int32_t cst = 0;
        coop_rd(actor + COOP_ACTOR_STATE, &cst, 4);
        rt_log("coop: test: copy %.2f s %u %s at %.2f %.2f %.2f, model %llx at %.2f %.2f %.2f; put %.2f m from the proxy's bow; state %d", frame_step_world_us() / 1e6,
               s->mir[k].id, s->mir[k].name, s->mir[k].pos[0], s->mir[k].pos[1], s->mir[k].pos[2], (unsigned long long)model, mt[3], mt[7], mt[11], dm, cst);
    }
    if (model) {
        memcpy((void *)(uintptr_t)(model + 0x1f8), m, sizeof m);
        ST8(model + 0x240, LD8(model + 0x240) | 1);
        coop_guest_call(c, MOD_MAIN_BASE + PROXY_MODEL_PUSH, model, 0, 0, 0);
    }
    // Its physics body too, so a Link can stand on it (ride_carry). Moved by speed,
    // not teleported: the body is given the speed that takes it from the last place sent to this one in the time
    // between (SetLinearVelocity main+0x567750, SetAngularVelocity main+0x25a1f0, both (body, float v[3]); found by
    // their "next_linear_velocity" / "next_angular_velocity" checks), so it is a moving floor to a Link standing on
    // it; teleported (COOP_FORCE_MATRIX) once a second, and when it is more than 1 m off, so it does not drift. The
    // body: [[[actor+0x228] +0x50] +0x20] +0x150 (as COOP_FORCE_MATRIX finds it). A moving body can push Links;
    if (arrowish) {
        // An arrow's copy could be taken once where it was first made, and left a "Take" prompt on the floor there
        //: its model is moved, but its body stayed. The body is kept 300 m under it,
        // out of any Link's reach, set on the body itself (main+0x25a450 (body, m), which the physics takes; the
        // actor's own ForceSetMatrix is applied in its update, which a frozen copy does not run); the frozen copy
        // does not take its place from the body.
        _Alignas(16) float mb[12];
        memcpy(mb, m, sizeof mb);
        mb[7] -= 300.0f;
        uint64_t phys = coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
        uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
        if (body) coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, body, (uint64_t)(uintptr_t)mb, 0, 0);
        static int said;
        float bt[12] = {0};
        if (body) coop_rd(body + 0x98, bt, sizeof bt);   // its last transform (3x4 rows)
        if (said++ % 200 == 0 && said < 1000)
            rt_log("coop: arrow copy %u: its body %llx is kept 300 m under it (body at y %.2f, the copy at %.2f)", s->mir[k].id,
                   (unsigned long long)body, bt[7], m[7]);
        return;
    }
    if (pickable(s->mir[k].name)) {   // an item runs its own physics: its body is put with it each tick, not driven
        coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, actor, (uint64_t)(uintptr_t)m, 0, 0);
        // ForceSetMatrix takes in the actor's own update, which an item at rest no longer runs (it sleeps): a dropped
        // monster part's copy stayed 1.75 m off for minutes, a spear's 6.6 m (the sync audit, a play session,
        // 2026-11-06). More than 0.3 m off, its body and place are set at once, as an arrow copy's are.
        float ap[3];
        if (coop_rd(actor + COOP_ACTOR_POS, ap, 12) &&
            (ap[0] - m[3]) * (ap[0] - m[3]) + (ap[1] - m[7]) * (ap[1] - m[7]) + (ap[2] - m[11]) * (ap[2] - m[11]) > 0.09f) {
            _Alignas(16) float mb[12];
            memcpy(mb, m, sizeof mb);
            uint64_t ph = coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50), ct = ph ? coop_rd_ptr(ph + 0x20) : 0, bd = ct ? coop_rd_ptr(ct + 0x150) : 0;
            if (bd) coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, bd, (uint64_t)(uintptr_t)mb, 0, 0);
            memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), s->mir[k].pos, 12);
        }
        // ... and stopped there: with its speed kept, a rolling apple's copy rolled on 1.5 m past where the owner's
        // came to rest (the sync audit, pickup test, 2026-11-06)
        uint64_t phys = coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
        uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
        if (body) {
            _Alignas(16) float z[4] = {0, 0, 0, 0};
            coop_guest_call(c, MOD_MAIN_BASE + 0x567750, body, (uint64_t)(uintptr_t)z, 0, 0);   // SetLinearVelocity
            coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)z, 0, 0);   // SetAngularVelocity
        }
        return;
    }
    if (!strstr(s->mir[k].name, "Arrow")) {
        static struct { float pos[3], rot[9]; int64_t us, teleported; } last[COOP_MAX_PLAYERS][COOP_OBJS];
        typeof(&last[0][0]) l = &last[s - slots][k];
        int64_t now = frame_step_world_us();
        uint64_t phys = coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
        uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
        float dt = l->us ? (float)(now - l->us) / 1e6f : 0;
        float dx = s->mir[k].pos[0] - l->pos[0], dy = s->mir[k].pos[1] - l->pos[1], dz = s->mir[k].pos[2] - l->pos[2];
        if (!l->us || !body || dt <= 0 || dt > 0.5f || dx * dx + dy * dy + dz * dz > 1 || now - l->teleported > 1000000) {
            coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, actor, (uint64_t)(uintptr_t)m, 0, 0);
            l->teleported = now;
        }
        static int said;
        if (said < 4) said++, rt_log("coop: ride: copy %u (%s) body %llx", s->mir[k].id, s->mir[k].name, (unsigned long long)body);
        if (body && dt > 0 && dt <= 0.5f) {
            _Alignas(16) float v[4] = {dx / dt, dy / dt, dz / dt, 0};
            // angular: the turn R_now * R_last^T as an axis times its angle, over dt
            const float *a = s->mir[k].rot, *b = l->rot;
            float d[9];
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++) d[i * 3 + j] = a[i * 3 + 0] * b[j * 3 + 0] + a[i * 3 + 1] * b[j * 3 + 1] + a[i * 3 + 2] * b[j * 3 + 2];
            float ca = (d[0] + d[4] + d[8] - 1) * 0.5f;
            ca = ca > 1 ? 1 : ca < -1 ? -1 : ca;
            float ang = acosf(ca), sa = sinf(ang);
            _Alignas(16) float w[4] = {0, 0, 0, 0};
            if (ang > 1e-4f && sa > 1e-4f) {
                float f = ang / (2 * sa * dt);
                w[0] = (d[7] - d[5]) * f, w[1] = (d[2] - d[6]) * f, w[2] = (d[3] - d[1]) * f;
            }
            coop_guest_call(c, MOD_MAIN_BASE + 0x567750, body, (uint64_t)(uintptr_t)v, 0, 0);
            coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)w, 0, 0);
        }
        memcpy(l->pos, s->mir[k].pos, 12), memcpy(l->rot, s->mir[k].rot, 36), l->us = now;
    }
}
// ---- world objects (the tester's list: dropped items, Ultrahand, autobuild, Zonai devices; 2026-11-05). Two kinds:
// - Made by this Link: an actor first seen within 6 m of it, nearer it than any co-op Link (a dropped weapon is the
//   equipped one's own actor, first seen at the equip, so it counts once it is no longer in this Link's gear). Sent
//   while within 20 m of a Link (this one or a co-op one), by number, and shown in the other games as a frozen copy, as an arrow. A save load or a
//   streamed-in area makes many at once: more than 20 new near this Link in one tick are taken as the world's.
// - One every game has (a placed rock or plank): known everywhere by its key (name and where it was first seen, as
//   the enemies'). Once it moves in this game within 20 m of this Link while no co-op player's report moves it, it
//   is sent with its key while within 20 m, at rest too (a game without it shows a copy, which went away 1 s after
//   the object came to rest when only moves were sent); the other games force theirs to that place
//   (COOP_FORCE_MATRIX), and do not send it themselves while they do. Taken by the nearer Link only, a rock lifted
//   by A with B's Link nearer was sent by neither (B's was at rest). Two games sending one: the lower player id's
//   report wins.
// Not checked in a game yet: which actors Ultrahand, autobuild and the Zonai devices move or make; the tester tests it.
#define PROPS_N 256
// loot: made for a noted drop or a weapon an enemy of this game's let go of (coop_enemy_loot.c), sent while within
// LOOT_SEND_M of a Link, not 20 m: a drop exists in both games wherever it lies within the enemy sync's reach (PLAN.md
// "Drops in both games wherever they lie": an archer's bow let go 35 m from both Links was never sent, net-builder's
// build\net-stop). said_why: the reason it was not sent, said once.
#define LOOT_SEND_M 100.0f
// A sky drop's block (coop_enemy_fx.c "The sky drops"), and a shooting star ("The shooting stars"): made about 150 m from its Link and 600 m up, and seen falling from far, so sent within
// SKY_SEND_M (3D) of a Link from its make on, not from when it is 100 m off: made then, it would appear in the other game in
// mid-fall near the ground.
#define SKY_SEND_M 800.0f   // (STAR_SEND_M, a shooting star's alone, is defined above, at the far rule)
static struct { uint64_t actor; uint32_t key, id, gen; int seen, moved, born, made, touched, far, adopted, clash, clash_last, near_me, said, loot, drop, said_why, fuse_wait; float last[3]; char name[48]; } props[PROPS_N];   // (gen: its actor's id, act_id; far: touched, and no Link is near it now)
static int prop_is(int e, uint64_t a) { return a && props[e].actor == a && props[e].gen == act_id(a); }   // (that very actor, not another in its memory)
static int prop_alive(int e) { return actor_is(props[e].actor, props[e].name) && props[e].gen == act_id(props[e].actor); }
// (drop: loot that is no auto placement's: what stays when its owner's player leaves, COOP_OBJ_DROP)
// (fuse_wait: since when a new object of a name that is fused to a Link's gear waits to be called made here, 0 not: a new
// attachment is on its item within a second, and is then nobody's loose object; report_props)
static struct { uint64_t actor; uint32_t gen; int until; } driven[64];   // actors this game forces to another's report
static int prop_tick;             // (the co-op tick's own count: two a frame)
static int made_quiet_until;      // (report_props: until when a new object here is the world's)
static uint64_t main_body(uint64_t a);
static int props_stays_moved(uint64_t a, const char *nm);   // ("Two games and one placed thing")
static int cut_piece_made(uint64_t a);   // ("A tree's cut", below)
static int blast_theirs(uint64_t a, const char *nm, const float p[3]);   // ("A blast made here", below)
// Keys another game moves that this game has no actor of (not loaded here, or keyed otherwise: its key is its name and the
// place this game first saw it at; the look for it goes over every actor, at rest too, since 2026-11-05). Those are shown as a
// copy instead, until its own one is here (props_receive).
static uint32_t missing_key[64];
static int missing_n;
static int key_missing(uint32_t id) {
    for (int i = 0; i < missing_n; i++) if (missing_key[i] == (id & ~COOP_OBJ_KEYED)) return 1;
    return 0;
}
static int is_driven(uint64_t a) {
    for (int i = 0; i < 64; i++) if (a && driven[i].actor == a && driven[i].until >= prop_tick && driven[i].gen == act_id(a)) return 1;
    return 0;
}
static void set_driven(uint64_t a) {
    int free = 0;
    for (int i = 0; i < 64; i++) {
        if (driven[i].actor == a) { driven[i].gen = act_id(a), driven[i].until = prop_tick + 60; return; }
        if (driven[i].until < driven[free].until) free = i;
    }
    driven[free].actor = a, driven[free].gen = act_id(a), driven[free].until = prop_tick + 60;
}
// Not world objects: Links and what they wear and carry, people, animals, enemies (synced on their own), arrows.
// (The Link's own attack effects, PlayerBeam, the Master Sword's beam, and PlayerAttackGrave, the Earthwake
// Technique's shockwave, are left out with the "Player" names: sent as copies they played out wrong, the beam spun in
// place and the shockwave's glow stayed in the air. The proxy makes its own: its
// attack thaw lasts while its owner holds the button, and its life follows its owner's, see "proxy attacks".)
// The beam, though, is sent: the proxy made none (it seems to go by this game's own hearts). It has no model: what
// shows is its effect, on its body. Frozen and kept 300 m under as an arrow's copy is, the effect stayed spinning
// where it was made (a beam log: the copy was put where the owner's beam is, 30 m/s along). So its copy
// runs its own update and its body is driven at the owner's beam's speed (as a ridden copy's is).
static int is_beam(const char *nm) { return !strcmp(nm, "PlayerBeam"); }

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
// The same families, for report_props: a made entry of one of them ends as soon as its actor leaves the scan or is not
// awake (state 4), as a beam's does (is_beam). They are pooled and sleep (state 6) when done instead of going away, and
// report_props kept sending a made entry while its actor was in state 2..6: the dome above was sent 63 s after it
// ended. deny_pre keeps them from being taken at all; this ends one taken by any other way.
// Test (TOTK_COOP_TEST_DOME_SENT=1, in every game): ElectricWaterBall, the shock dome, is sent and copied as it was
// before PLAN step 4a item 3: not denied by name, and kept sent while its actor is in state 2..6. Only the dome; the
// other names were never seen copied. For the audit's run with item 3 broken (tools/coop/step4a_run.ps1 -Broken),
// whose "long-lived-effect" must then report the dome. It is also taken as made within 20 m of its Link, not 6 (prop_fn),
// so the run's arrows can strike far enough off not to shock their own Link.
static int dome_sent_test(void) {
    static int on = -1;
    if (on < 0) { const char *v = cfg_get("TOTK_COOP_TEST_DOME_SENT"); on = v && *v == '1'; }
    return on;
}
static int shot_effect_name(const char *nm) {
    return !strcmp(nm, "ElectricWaterBall") || !strncmp(nm, "Expand", 6) || !strcmp(nm, "IceWall_Piece") || !strcmp(nm, "SmokeBomb_Smoke");
}
static int is_shot_effect(const char *nm) {
    return shot_effect_name(nm) && !(dome_sent_test() && !strcmp(nm, "ElectricWaterBall"));
}

static int deny_prefix(const char *nm) {   // (the prefixes alone: what a fused material is checked against)
    if (is_beam(nm)) return 0;   // (PlayerBeam: a Master Sword's beam, sent on purpose though it starts with "Player")
    if (dome_sent_test() && !strcmp(nm, "ElectricWaterBall")) return 0;   // (dome_sent_test, above)
    for (size_t i = 0; i < sizeof deny_pre / sizeof *deny_pre; i++) if (!strncmp(nm, deny_pre[i], strlen(deny_pre[i]))) return 1;
    return 0;
}
static int deny_name(const char *nm) {
    if (is_beam(nm)) return 0;
    if (deny_prefix(nm)) return 1;
    // Helpers that go with this Link and are not things in the world: EventCamera and CameraXLinkControl were sent
    // as moved objects (pair test, 2026-11-05).
    // (Not for Zonai devices: SpObj_ControlStick, the steering stick, has "Control" in it and was never sent.)
    static const char *const in[] = {"Camera", "Event", "Control", "Manager", "Sensor", "Area", "System"};
    for (size_t i = 0; i < sizeof in / sizeof *in && strncmp(nm, "SpObj_", 6); i++) if (strstr(nm, in[i])) return 1;
    return 0;
}
// Names never copied from another game, whatever it sends: the prefixes and words of prop_skip that are about the
// kind of thing, not about this Link's own gear. The receiver applies it too (arrow_copies, props_receive,
// destroy_apply): a sender's filter is not a check, and a copy of one of these crashed or hung a game before.
static int prop_skip_fixed(const char *nm) {
    if (is_beam(nm)) return 0;
    // A horse's parts: its mane (every Horse_ actor is a Horse_Link_Mane*), saddle and reins. Each game's horse has
    // its own; sent as moved objects, a horse's mane hung in the air beside the other Link (suite case mount,
    // 2026-11-07).
    if (!strncmp(nm, "Horse_", 6) || !strncmp(nm, "GameRomHorseSaddle_", 19) || !strncmp(nm, "GameRomHorseReins_", 18)) return 1;
    { int coop_mount_kind(const char *nm); if (coop_mount_kind(nm)) return 1; }   // a horse the enemy sync takes (coop_mount.c)
    // (Parasail, the Link's paraglider, was left out here: a copy of it seemed to take the other game down with the
    // Ultrahand crash, which was the beam's race (beam_hook). It is sent in its Link's frame: COOP_OBJ_ONLINK.)
    // Sage_: the sages' companion spirits, and Weapon_Bow_128, Tulin's bow, which follow the Link: sent as moved
    // objects, their copies came and went over and over and the bow showed on the other Link (glide.txt on the Rito
    // save).

    // (UltraHand_Connection_Effect2: left out again, above)
    // (LightningStrike, a thunderstorm's strike, was left out here for a while; it is sent again, the one that hits
    // this Link, so the others see it struck: The tester's list, 2026-11-06. Its copy runs its own update, copy_place.)   // chests: each player's own
    if (deny_name(nm)) return 1;
    if (strstr(nm, "Arrow")) return 1;
    { int coop_dragon_bind_name(const char *nm); if (coop_dragon_bind_name(nm)) return 1; }   // a sky dragon's back items: each game its own twelve, synced by coop_dragon.c
    // An object fixed to an enemy (a fort Talus's board, "Objects fixed to an enemy" below) goes by its enemy, in its
    // frame, never as a world object: kept here as the safety net, so no game ever sends it by key or makes a copy of
    // it by name (a key is the name and the place this game first saw it run, and differs where the Taluses moved apart).
    if (fix_kind(nm) >= 0) return 1;
    if (!strncmp(nm, "Weapon_", 7)) {
        // a weapon's sheath, whatever its name (Weapon_Lsheath_103, Weapon_SpearSheath_109: only "Weapon_Sheath" was
        // left out, and the others went to the other game as dropped objects over and over; a play session)
        if (strstr(nm, "sheath") || strstr(nm, "Sheath")) return 1;
    }
    return 0;
}
// A name of gear this Link wears or a co-op Link is given: left out by name, as a new one shows before it is in its slot.
static int gear_name(const char *nm) {
    if (strncmp(nm, "Weapon_", 7)) return 0;
    for (int k = 0; k < 3; k++) if (!strcmp(nm, my_gear[k])) return 1;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < 3; k++) if (slots[i].actor && !strcmp(nm, slots[i].gear_want[k])) return 1;
    return 0;
}
// A name that is the material fused to a weapon, bow or shield of this Link or a co-op Link: an actor of its own, stuck
// to the weapon. Sent as an object, the other game showed a loose copy of it on the proxy's weapon, over the fused one
// the proxy's weapon has (a play session, 2026-11-06: "the real item is appended onto them"). What is sent goes by the
// actor itself (fuse_busy, in prop_fn and report_props): by name, every other object of that name was kept in this game
// alone, and a copy of one already sent went away in the other game, as soon as either Link had that material fused.
// Whole, the rule stays for the watches that only tell what went (prop_skip).
static int fused_name(const char *nm) {
    if (nm[0]) {
        for (int k = 0; k < 3; k++) if (my_fuse[k][0] && !strcmp(nm, my_fuse[k])) return 1;
        int old_fuse_name(const char *nm);   // the material of a co-op Link's old item, still watched (below)
        if (old_fuse_name(nm)) return 1;
        for (int i = 0; i < COOP_MAX_PLAYERS; i++)
            for (int k = 0; k < 3; k++)
                if (slots[i].actor && ((slots[i].fuse_have[k][0] && !strcmp(nm, slots[i].fuse_have[k])) ||
                                       (slots[i].fuse_want[k][0] && !strcmp(nm, slots[i].fuse_want[k]))))
                    return 1;
    }
    return 0;
}
static int prop_skip_base(const char *nm) { return prop_skip_fixed(nm) || gear_name(nm); }
static int prop_skip(const char *nm) { return prop_skip_base(nm) || fused_name(nm); }
// A weapon of such a name that is no gear for sure, by the actor itself: a second one, lying in the world. By the name alone
// a Bokoblin's dropped sword was never sent while a Link held one of its kind, and one lying there already went away in
// the other game as soon as either Link drew its like. Not in this Link's gear, no stand-in's item; `loot`: a drop this
// game noted, or a placed thing.
int coop_standin_item(uint64_t actor);   // (below)
static int old_item(uint64_t a);
static int gear_loose(uint64_t a, const char *nm) {
    return gear_name(nm) && !prop_skip_fixed(nm) && !in_my_gear(a) && !coop_standin_item(a) && !old_item(a);
}
// A weapon of that name a player drops from the pouch while they hold its like: a new actor, as the one for a hand is, which is
// in its slot a moment later. So one first seen new, still in nobody's gear LOOSE_TICKS on, is new here as any other thing is (1).
#define LOOSE_TICKS 45
static int gear_loose_long(uint64_t a, const char *nm, int first) {
    int coop_actor_placed(uint64_t a);   // coop_world.c
    static struct { uint64_t a; uint32_t id; int tick; } t[32];
    static int tn;
    int f = -1;
    if (!gear_name(nm)) return 0;
    uint32_t id = act_id(a);
    for (int i = 0; i < 32 && f < 0; i++) if (t[i].a == a && t[i].id == id) f = i;
    if (f < 0) {
        if (first && !coop_actor_placed(a)) f = tn++ % 32, t[f].a = a, t[f].id = id, t[f].tick = prop_tick;
        return 0;
    }
    if (!gear_loose(a, nm)) { t[f].a = 0; return 0; }   // (in a hand: never again)
    if (prop_tick - t[f].tick < LOOSE_TICKS) return 0;
    t[f].a = 0;
    return prop_tick - t[f].tick < LOOSE_TICKS + 120;
}

// (what is sent: the fused ones go by their state, not by name)
static int prop_skip_send(const char *nm) { return prop_skip_base(nm); }
// A copy being made (requested, not claimed yet) near p: its actor shows up before copy_of knows it.
static int copy_pending_near(const float *p) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS; k++) {
            const float *q = slots[i].mir[k].pos;
            if ((slots[i].mir[k].state == 1 || slots[i].mir[k].state == 2) &&
                (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]) < 1)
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
#define OLD_ITEM_ID 0x380   // an actor's own id (coop_glue.c ACTOR_ID): one made at a freed one's address has another
static char old_item_fuse[COOP_FUSE_NAME];   // the next old item's fused material: the gear code sets it before regive_gear
// The next old item goes at once, not after its second in hand: its owner's slot went to none outside a save load (the
// lead's decision, PLAN step 6.1 item 6: in the west run a stand-in held its owner's broken sword about 1.5 s, which
// the sync audit's link-gear reported). The gear code sets it before regive_gear; watch_old_item takes it.
static int old_item_now;
// set off here for another game's notice, or deleted here by this code: not told as destroyed. (Atomic: the enemy
// sync's copies note their gear deletes from the actors' own threads, coop_enemy_copy.c.)
static struct { _Atomic uint64_t a; _Atomic uint32_t no; } dkilled[64];   // (the actor and its id, +0x10: another one in its memory is none of them)
static _Atomic unsigned dkilled_n;
static void dkilled_put(uint64_t a) {
    if (!a) return;
    unsigned k = atomic_fetch_add(&dkilled_n, 1) % 64;
    atomic_store(&dkilled[k].a, 0);
    atomic_store(&dkilled[k].no, act_id(a)), atomic_store_explicit(&dkilled[k].a, a, memory_order_release);
}
static int dtick;
// An actor this code deletes (a copy, a part made from another player's record, an enemy copy's gear): never told as
// destroyed, so the other game does not destroy its own original by that key (coop_autobuild.c; Phase 1 pair test,
// 2026-11-09). In the first camp play a Bokoblin copy's sword and shield, deleted here when its owner's enemy let go
// of them, were told as destroyed, and the owner's game took the life of its own dropped loot (PLAN.md step 4a).
static int dkilled_has(uint64_t a) {
    uint32_t no = a ? act_id(a) : 0;
    for (int i = 0; no && i < 64; i++)
        if (atomic_load_explicit(&dkilled[i].a, memory_order_acquire) == a && atomic_load_explicit(&dkilled[i].no, memory_order_relaxed) == no) return 1;
    return 0;
}
void coop_deleted_here(uint64_t a) { if (!dkilled_has(a)) dkilled_put(a); }   // (asked again for one that declines: one entry of the 64)
int old_fuse_name(const char *nm) {   // (a loose one is not sent: old_items_tick deletes it)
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
            old_items[i].until = prop_tick + 900, old_items[i].remade = remade;
            if (old_item_now && old_items[i].since > prop_tick - 60) old_items[i].since = prop_tick - 60;
            old_item_now = 0;
            return;
        }
        if (old_items[i].actor == old) old_items[i].actor = 0;   // (another item at that address: the entry is stale)
        if (f < 0 && (!old_items[i].actor || old_items[i].until < prop_tick)) f = i;   // a free entry first (review)
    }
    if (f < 0)
        for (int i = f = 0; i < OLD_N; i++) if (old_items[i].until < old_items[f].until) f = i;
    old_items[f].actor = old, old_items[f].eq = eq, old_items[f].k = k, old_items[f].until = prop_tick + 900;
    old_items[f].since = old_item_now ? prop_tick - 60 : prop_tick;   // (60 ticks: old_items_tick's keep in hand)
    old_item_now = 0;
    old_items[f].remade = remade;
    coop_actor_name(old, old_items[f].name, sizeof old_items[f].name);
    old_items[f].id = 0;
    coop_rd(old + OLD_ITEM_ID, &old_items[f].id, 4);
    memcpy(old_items[f].fuse, old_item_fuse, sizeof old_items[f].fuse);   // the material fused to it (set by the caller)
    old_item_fuse[0] = 0;
}
// An old item deleted, and the material fused to it: an actor of its own stuck to the item, which a delete of the item
// alone left lying in the world, where it could be picked up in that game only (a Silver Moblin Horn off a stand-in's
// stick when its owner went unarmed). Its fused part is the actor of that material's name
// within 1 m of the item.
typedef struct { float at[3]; const char *name; uint64_t found[4]; int n; float r2; uint64_t item; } FuseFind;   // item: the old item
static void fuse_find_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    (void)key;
    FuseFind *f = arg;
    float q[3];
    if (f->n >= 4 || strcmp(nm, f->name) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) return;
    // (never one fused to another item, nor an object of the world that only has the name and lies there: this game's
    // made one, another player's copy, a placed one. By name and 1 m alone, a Link's own fused material and a stone
    // lying by were deleted with the stand-in's old item)
    Slot *cs;
    int ck, coop_obj_made_here(uint64_t actor), coop_actor_placed(uint64_t a);   // (below; coop_world.c)
    uint64_t on = att_state(a) == 4 ? att_link(att_comp(a) + 0x2f0) : 0;
    if ((on && on != f->item) || fused_own_has(a, nm) || copy_of(a, &cs, &ck) || coop_obj_made_here(a) || (!on && coop_actor_placed(a))) return;
    float dx = q[0] - f->at[0], dy = q[1] - f->at[1], dz = q[2] - f->at[2];
    if (dx * dx + dy * dy + dz * dz < (f->r2 > 0 ? f->r2 : 1.0f)) f->found[f->n++] = a;
}
// Whether an actor sits on (within 0.6 m of) an item a co-op Link or this Link holds now: the fused part of a weapon in
// use, not a loose one.
static int fuse_on_held(uint64_t a) {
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
        uint64_t eq = eq_of_actor(holders[h]);
        for (int k = 0; eq && k < 3; k++) {
            uint64_t it = eq_item(eq, k);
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
        void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg);   // coop_world.c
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
uint64_t coop_link_held(uint64_t actor, int k) { return actor && k >= 0 && k < 3 ? eq_item(eq_field(actor), k) : 0; }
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
    uint64_t old = k <= 2 ? eq_item(eq, k) : 0;
    give_gear(c, eq, k, name, dye, out_want, st, fuse, att_st);
    // (the create's new item takes the slot later: the old one is watched until it is out of the gear, and kept while
    // it is held; an emptied slot's is let go of after 2 s even if still held, as before)
    if (old) watch_old_item(eq, k, old, name[0] != 0);
    old_item_fuse[0] = 0, old_item_now = 0;   // (none taken: not left for another item)
}
// An item of a co-op Link taken out or put away the game's way (TotK Online's, read for behaviour only): its
// EquipmentUser's setEquipmentInHand (eq, row) and removeEquipmentInHand (eq, row, 0), rows 0 weapon, 3 bow, 4 shield
// (1.4.3 main+0x4f5700 and main+0x4f5194: tools/coop/xver_match.py from 1.2.1 0x68370c and 0x65aaf8; both work on
// the in-hand bytes at eq+0x4620). Off unless TOTK_COOP_GEAR_INHAND=1: on our co-op Link, a Player whose own update
// runs in bursts (a swing), the sword then sat on its back in 3 of 5 frames of a swing test against 1 of 5 made again
// (2026-11-07); TotK Online's stand-in has no AI and replays its owner's animation clips, which this needs as well.
#define GEAR_SET_IN_HAND 0x4f5700
#define GEAR_REMOVE_IN_HAND 0x4f5194
static void gear_hand(Cpu *c, uint64_t eq, int k, int in) {
    static const uint64_t row[3] = {0, 3, 4};
    if (in) coop_guest_call(c, MOD_MAIN_BASE + GEAR_SET_IN_HAND, eq, row[k], 0, 0);
    if (!in) coop_guest_call(c, MOD_MAIN_BASE + GEAR_REMOVE_IN_HAND, eq, row[k], 0, 0);
}
static int old_item(uint64_t a) {
    uint32_t oid = 0;
    for (int i = 0; i < OLD_N; i++)
        if (a && old_items[i].actor == a && old_items[i].until >= prop_tick && coop_rd(a + OLD_ITEM_ID, &oid, 4) && oid == old_items[i].id) return 1;
    return 0;
}
static void old_items_tick(Cpu *c) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) if (slots[i].source == SRC_NET && slots[i].state != FREE) owner_load_watch(&slots[i]);
    for (int i = 0; i < OLD_N; i++) {
        if (!old_items[i].actor) continue;
        // Its fused material come loose while it is watched (emptying a slot knocked a stand-in's horn off its spear,
        // and the horn lay there and was sent as a world object: A play session, 2026-11-08): deleted, within 1.5 m
        // of the item, unless it is on an item a co-op Link holds now. Checked every 10 ticks.
        if (old_items[i].fuse[0] && prop_tick % 10 == 0) {
            FuseFind ff = {.name = old_items[i].fuse, .item = old_items[i].actor};
            if (coop_rd(old_items[i].actor + COOP_ACTOR_POS, ff.at, 12)) {
                void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg);   // coop_world.c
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
        if (old_items[i].until < prop_tick) {   // watched 30 s: deleted unless still held (sent as a world object else)
            if (eq_item(old_items[i].eq, old_items[i].k) != old_items[i].actor) {
                rt_log("coop: proxy: its old %s, unheld 30 s on, is deleted", old_items[i].name);
                delete_old_item(c, i);
            }
            old_items[i].actor = 0;
            continue;
        }
        // Still the proxy's: making its gear again with no item does not take it (load_3rd.txt: four tries, the
        // shield stayed in hand). After a second (60 ticks) it is deleted all the same, as a broken weapon is, and the
        // gear lets go; at once when its owner's slot went to none outside a save load (old_item_now, since set back).
        uint64_t cur = eq_item(old_items[i].eq, old_items[i].k);
        int held = cur == old_items[i].actor;
        if (held && (old_items[i].remade || prop_tick - old_items[i].since < 60)) continue;
        // One made again: deleted only once another item holds its slot. Out of the gear alone, it was deleted while
        // the slot was between items, and the co-op Link drew an empty hand.
        if (old_items[i].remade && !cur) continue;
        char nm[48];
        rt_log("coop: proxy: its old %s, %s, is deleted", coop_actor_name(old_items[i].actor, nm, sizeof nm), held ? "still in its gear" : "out of its gear");
        delete_old_item(c, i);
        old_items[i].actor = 0;
    }
}
typedef struct { float me[3]; int cand[32], n_cand, n_first_near; uint8_t cand_loot[32]; } PropScan;   // cand_loot: a noted drop (coop_enemy_loot.c), made past the new-objects gate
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
#define AFX_N 24
static struct { double t; int owner; char name[40]; float p[3]; } afx[AFX_N];   // owner 0: this Link's
static int afx_n, afx_lost;
static struct { uint64_t actor; int awake_tick; float p[3]; } afx_seen[32];   // (p: where it was at the scan before)
static int is_attack_fx(const char *nm) {
    size_t n = strlen(nm);
    return !strcmp(nm, "PlayerBeam") || !strcmp(nm, "PlayerAttackGrave") || !strcmp(nm, "PlayerShockWave") ||
           !strncmp(nm, "PurificationWave", 16) || (!strncmp(nm, "Expand", 6) && n > 13 && !strcmp(nm + n - 13, "Field_Player"));
}
int coop_players_standin_shot(uint64_t a);   // ("The Earthwake" and "The shockwave", below)
uint64_t coop_players_ew_channel(void);
static uint64_t grave_of(uint64_t actor);
static uint64_t wave_of(uint64_t actor);
static void attack_fx_scan(uint64_t a, const char *nm, const float me_p[3]) {
    if (!audit_rec || !is_attack_fx(nm)) return;
    int32_t st = 0;
    float p[3];
    if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    int e = -1, free = -1;
    for (int i = 0; i < 32 && e < 0; i++) {
        if (afx_seen[i].actor == a) e = i;
        else if (free < 0 && (!afx_seen[i].actor || prop_tick - afx_seen[i].awake_tick > 60)) free = i;
    }
    if (st != 4) {   // (asleep, going away, or not ready: the next waking is a new one)
        if (e >= 0) afx_seen[e].actor = 0;
        return;
    }
    // (not seen awake in the scan before; or awake and 2 m or more from where it was: shot again from its pool while still
    // awake. A stand-in's wave pool held one actor, and the owner's third wave, 0.6 s after its second, reused it awake:
    // the stand-in shot it, and this scan noted nothing, coverage's build/survey-flock2)
    int woke = e < 0 || afx_seen[e].awake_tick < prop_tick - 1;
    if (!woke && e >= 0) {
        float dx = p[0] - afx_seen[e].p[0], dy = p[1] - afx_seen[e].p[1], dz = p[2] - afx_seen[e].p[2];
        woke = dx * dx + dy * dy + dz * dz >= 4.0f;
    }
    if (e < 0) e = free;
    if (e >= 0) afx_seen[e].actor = a, afx_seen[e].awake_tick = prop_tick, memcpy(afx_seen[e].p, p, 12);
    if (!woke) return;
    float d2 = (p[0] - me_p[0]) * (p[0] - me_p[0]) + (p[1] - me_p[1]) * (p[1] - me_p[1]) + (p[2] - me_p[2]) * (p[2] - me_p[2]);
    float dco = 1e18f;
    int near_owner[COOP_MAX_PLAYERS], nn = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        Slot *s = &slots[i];
        if (s->source != SRC_NET || !s->actor || !coop_rd(s->actor + COOP_ACTOR_POS, r, 12)) continue;
        float q2 = (p[0] - r[0]) * (p[0] - r[0]) + (p[1] - r[1]) * (p[1] - r[1]) + (p[2] - r[2]) * (p[2] - r[2]);
        if (q2 < dco) dco = q2;
        if (q2 < 36) near_owner[nn++] = s->net_id;
    }
    Slot *cs;
    int ck;
    // (a copy made here is another game's effect, and a grave shot here for a stand-in its owner's: never this Link's.
    // A note is this Link's or about the stand-ins near it, not both: in the second camp play both players cast at
    // once, each game noted its own grave about the other's stand-in too, and the audit matched each owner's grave
    // with the other game's own)
    // A PlayerAttackGrave or PlayerShockWave is told by its pool: this Link's own (grave_of, wave_of), or a stand-in's;
    // the Links may stand a metre apart, too near for distance to tell (the strike puts of the eleventh survey stood
    // both beside one enemy). Other names, and a grave while the Earthwake code is off, by distance.
    int copy = copy_of(a, &cs, &ck), own;
    uint64_t me_ch = coop_players_ew_channel(), me_w = wave_of(coop_player_actor());
    int wave = !strcmp(nm, "PlayerShockWave");
    if (!strcmp(nm, "PlayerAttackGrave") && me_ch) own = a == grave_of(me_ch - 0x378);
    else if (wave && me_w && (a == me_w || coop_players_standin_shot(a))) own = a == me_w;
    else {   // (a wave of neither pool is told by distance, and said: were this Link's own woken from another pool entry,
        // the pool test alone would note it about the stand-in, and the audit would find nothing missing)
        own = !copy && !coop_players_standin_shot(a) && d2 < 36 && d2 <= dco;
        static int said_w;
        if (wave && me_w && said_w++ < 10)
            rt_log("coop: wave: a PlayerShockWave %llx woke that is neither this Link's pool's (%llx) nor a stand-in's: told by distance, %s",
                   (unsigned long long)a, (unsigned long long)me_w, own ? "this Link's" : "about a stand-in");
    }
    double t = plat_now_ns() / 1e9;
    for (int k = -1; k < nn; k++) {
        int owner = k < 0 ? 0 : near_owner[k];
        if (k < 0 ? !own : own) continue;
        if (afx_n >= AFX_N) { afx_lost++; continue; }
        afx[afx_n].t = t, afx[afx_n].owner = owner, memcpy(afx[afx_n].p, p, 12);
        snprintf(afx[afx_n].name, sizeof afx[afx_n].name, "%s", nm);
        afx_n++;
    }
}
// This game's own shot effect (shot_effect_name: a fused material's field, the shock dome) waking, said once per waking,
// 40 lines: the one sign of them in a log, since none is sent (deny_pre) and so none is in the audit. A scripted run
// that fires an electric arrow in the rain tells by it that a dome was made (tools/coop/step4a_run.ps1), and by its
// distance whether it was sent (a made object is first seen within 6 m of its Link, the test dome 20 m: prop_fn).
// An entry is kept while its actor is awake (state 4) and seen by the scan, as attack_fx_scan keeps its own.
static void shot_effect_note(uint64_t a, const char *nm, const float me_p[3]) {
    static struct { uint64_t a; int awake_tick; } seen[32];
    static int said;
    int32_t st = 0;
    float p[3];
    Slot *cs;
    int ck;
    if (!shot_effect_name(nm) || copy_of(a, &cs, &ck) || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    int k = -1, free = -1;
    for (int i = 0; i < 32 && k < 0; i++)
        if (seen[i].a == a) k = i;
        else if (free < 0 && (!seen[i].a || prop_tick - seen[i].awake_tick > 60)) free = i;
    if (st != 4) {   // (asleep, going away, or not ready: its next waking is a new one)
        if (k >= 0) seen[k].a = 0;
        return;
    }
    int woke = k < 0 || seen[k].awake_tick < prop_tick - 1;   // (not seen awake in the scan before)
    if (k < 0 && (k = free) < 0) return;
    seen[k].a = a, seen[k].awake_tick = prop_tick;
    if (!woke || said++ >= 40) return;
    float d = sqrtf((p[0] - me_p[0]) * (p[0] - me_p[0]) + (p[1] - me_p[1]) * (p[1] - me_p[1]) + (p[2] - me_p[2]) * (p[2] - me_p[2]));
    rt_log("coop: effect: this game's %s %llx woke %.1f m from this Link: %s", nm, (unsigned long long)a, d,
           is_shot_effect(nm) ? "not sent (each game makes its own or none)"
           : d < 20 ? "sent as a made object (TOTK_COOP_TEST_DOME_SENT)" : "not sent: over 20 m from this Link (TOTK_COOP_TEST_DOME_SENT)");
}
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
static uint64_t link_lifts(void) {   // what this Link's hands lift or hold, 0 none
    uint64_t me = coop_player_actor(), comps = me ? coop_rd_ptr(me + 0x228) : 0, lifter = comps ? coop_rd_ptr(comps + 0x308) : 0;
    int32_t ph = 0, serial = -1, have = 0;
    if (!lifter || !coop_rd(lifter + 0x98, &ph, 4) || ph < 2 || ph > 3) return 0;
    uint64_t ref = coop_rd_ptr(lifter + 0xd8);
    if (!ref || !coop_rd(lifter + 0xe0, &serial, 4) || serial == -1 || !coop_rd(ref + 0x48, &have, 4) || have != serial) return 0;
    return coop_rd_ptr(ref + 0x40);
}
static int link_lift_holds(uint64_t a) {
    uint64_t box = link_lifts();
    int32_t n = 0;
    if (!a || !box) return 0;
    if (box == a) return 1;   // (a barrel or a rock: lifted itself, in no box)
    uint64_t bc = box ? coop_rd_ptr(box + 0x228) : 0, dac = bc ? coop_rd_ptr(bc + 0x200) : 0;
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
int coop_link_lift_holds(uint64_t a) { return link_lift_holds(a); }
// A sand seal's sled this Link sits on: taken as this Link's made object, as a held thing is. The sled is its seal's holder's
// child, made by a node of the seal's utility graph (ExecuteSunazarashiGenerateSled), which no copy of the seal runs, or by
// the quest's event (JobSunazarashi), and one made in an event is left to its game: the other game had the seal alone, the
// rider in the air behind it [read: the packs and the flows]. Its copy is frozen and put at its place, as any object's.
static int link_rides(uint64_t a, const char *nm) {
    uint64_t coop_mount_link_on(void);   // coop_mount.c
    return a && !strcmp(nm, "Obj_Sunazarashi_Sled") && coop_mount_link_on() == a;
}
static int tree_whole(const char *nm);   // ("A tree's cut", below)
static int tree_aligned(const char *nm) { size_t n = strlen(nm); return !strncmp(nm, "Obj_Tree", 8) && n > 14 && !strcmp(nm + n - 14, "_Trunk_Aligned"); }
static int tree_stump(const char *nm) { size_t n = strlen(nm); return !strncmp(nm, "Obj_Tree", 8) && n > 6 && !strcmp(nm + n - 6, "_Stump"); }
static void prop_fn(uint64_t a, const char *nm, uint32_t key, int first, void *arg) {
    PropScan *ps = arg;
    attack_fx_scan(a, nm, ps->me);
    shot_effect_note(a, nm, ps->me);
    Slot *cs;
    int ck;
    int coop_contraption_made(uint64_t a);   // coop_autobuild.c: a part of another player's contraption made here
    void coop_enemy_loot_refused(uint64_t a, const char *nm, const char *why);   // coop_enemy_loot.c: a noted drop's reason, for its record
    {
        int coop_enemy_loot_noted(uint64_t a, const char *nm);   // coop_enemy_loot.c
        int coop_elem_shown_strike(uint64_t actor);              // coop_elem.c: another game's lightning strike, shown here
        int coop_enemy_loot_ours(uint64_t a, const char *nm);    // coop_enemy_loot.c
        int coop_ent_ice_made(uint64_t a, const char *nm);       // coop_ent_id.c: a block the ice manager made
        int late = gear_loose_long(a, nm, first);
        if (late) first = 1;
        const char *why = prop_skip_send(nm) && !late && !(coop_chest_name(nm) && coop_enemy_loot_noted(a, nm)) && !(coop_enemy_loot_ours(a, nm) && gear_loose(a, nm)) ? "its name is never sent (prop_skip)" : copy_of(a, &cs, &ck) ? "a copy of another game's object" : is_driven(a) ? "held at another game's report"
                          : coop_ent_ice_made(a, nm) ? "ice on water: each game makes its own"
                          // (any strike's blast, this game's own too: the element sync makes every strike in each game,
                          // so a mirrored one is a second blast at the same place. In build/storm-sync1 game A's second
                          // strike's blast, made beside a Bokoblin, was sent as "I made LightningStrike" and game B had
                          // its shown blast and the mirror's copy: three makes for two strikes)
                          : !strncmp(nm, "LightningStrike", 15) ? (coop_elem_shown_strike(a) ? "another game's lightning strike, shown here by the element sync" : "a lightning strike's blast, made in each game by the element sync")
                          : is_preview(a) ? "a preview" : old_item(a) ? "an old item" : coop_contraption_made(a) ? "a part of another player's contraption"
                          : coop_ent_is(a) ? "the device sync's" : blast_theirs(a, nm, NULL) ? "made here to go off for another game's" : cut_piece_made(a) ? "a piece of another game's tree cut, made here" : NULL;
        if (why) { coop_enemy_loot_refused(a, nm, why); return; }
    }
    for (int i = 0; i < 32; i++) if (my_arrows[i].actor == a && my_arrows[i].gen == act_id(a)) return;   // an arrow's fused material
    int32_t ast = 0;   // one going away (state 7..11) is not sent (a bomb after its blast, see arrow_copies)
    if (coop_rd(a + COOP_ACTOR_STATE, &ast, 4) && ast > 6 && !is_beam(nm)) { coop_enemy_loot_refused(a, nm, "going away"); return; }
    float p[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    // What a dying enemy of this game's dropped, and a weapon one let go of: this game's made object wherever it is
    // (coop_enemy_loot.c; the rules below kept every such weapon, and loot far from this Link, in this game alone).
    { int coop_enemy_loot_thrown(uint64_t a); if (coop_enemy_loot_thrown(a)) return; }   // (what a copy threw here: this game's own, gone when it rests)
    for (int i = 0; i < ADOPT_N; i++) if (adopt[i].actor == a && adopt[i].gen == act_id(a)) return;   // (what a copy dropped here by its owner's word: the copy of its owner's object to be, never this game's own: "A dropped weapon, once")
    int coop_enemy_loot_take(uint64_t a, const char *nm, int first);
    int loot = coop_enemy_loot_take(a, nm, first);
    int coop_enemy_within(const float p[3], float m);   // coop_world.c
    if (!loot && !strncmp(nm, "Weapon_", 7) && coop_enemy_within(p, 3.0f)) return;   // an enemy's (in its hand, or just let go of)
    { int coop_enemy_holds(uint64_t actor); if (!loot && coop_enemy_holds(a)) return; }   // coop_enemy_copy.c: held by an enemy, or fused to what one holds
    { int coop_enemy_young_near(const float p[3], float m); if (!loot && coop_enemy_young_near(p, 6.0f)) return; }   // (or about to be: beside an enemy just made)
    float d2 = (p[0] - ps->me[0]) * (p[0] - ps->me[0]) + (p[1] - ps->me[1]) * (p[1] - ps->me[1]) + (p[2] - ps->me[2]) * (p[2] - ps->me[2]);
    float dco = 1e18f;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        if (slots[i].actor && coop_rd(slots[i].actor + COOP_ACTOR_POS, r, 12)) {
            float e = (p[0] - r[0]) * (p[0] - r[0]) + (p[1] - r[1]) * (p[1] - r[1]) + (p[2] - r[2]) * (p[2] - r[2]);
            if (e < dco) dco = e;
        }
    }
    if (!loot && d2 > 400 && dco > 400) return;   // within 20 m of a Link, this one or a co-op one
    if (fuse_busy(a)) return;   // (fused to an item, or being fused: "A fused object")
    // The beam (is_beam): a pooled actor, reused, so not new to the key scan: taken as made by this Link whenever it is
    // awake (state 4) within 6 m and nearer it, with a new number each time it wakes, and forgotten when it sleeps.
    if (is_beam(nm)) {
        int32_t est = 0;
        coop_rd(a + COOP_ACTOR_STATE, &est, 4);
        int ie = -1;
        for (int i = 0; i < PROPS_N && ie < 0; i++) if (props[i].actor == a) ie = i;
        if (est != 4) {
            if (ie >= 0) props[ie].actor = 0;
            return;
        }

        if (ie < 0) {
            // within 6 m: this Link's. (Not "nearer it than a co-op Link" as other made objects: P1 standing in front of
            // P2 took P2's beams, which spawn 2.4 m ahead, for nobody's; a proxy makes no beam here, so any is ours.)
            if (d2 > 36) return;
            for (int i = 0; i < PROPS_N && ie < 0; i++) if (!props[i].actor) ie = i;
            if (ie < 0) return;
            memset(&props[ie], 0, sizeof props[ie]);
            props[ie].actor = a, props[ie].gen = act_id(a), props[ie].key = key, props[ie].made = 1, props[ie].born = prop_tick, props[ie].id = next_arrow_id++;
            snprintf(props[ie].name, sizeof props[ie].name, "%s", nm);
        }
        props[ie].seen = prop_tick, props[ie].near_me = 1;
        memcpy(props[ie].last, p, 12);
        return;
    }
    int e = -1, free = -1;
    for (int i = 0; i < PROPS_N && e < 0; i++) {
        // (an entry of another name or id at this address is another actor in a gone one's memory: the entry is let go,
        // so the new one is not sent under the old one's number; code review, 2026-11-06, and a placed crate in an old
        // crate's memory, the handed-over list of 2026-11-29)
        if (props[i].actor == a && (strcmp(props[i].name, nm) || props[i].gen != act_id(a))) props[i].actor = 0;
        if (props[i].actor == a) e = i;
        else if (free < 0 && (!props[i].actor || (prop_tick - props[i].seen > 30 && !props[i].made && !props[i].touched))) free = i;
    }
    if (e < 0) {
        // (full: one a Link moved that no Link is near is let go of, the longest unseen)
        if (free < 0)
            for (int i = 0; i < PROPS_N; i++)
                if (props[i].touched && props[i].far && !props[i].made && prop_tick - props[i].seen > 30 && (free < 0 || props[i].seen < props[free].seen)) free = i;
        if (free < 0) {
            static int said_full;
            if (!strncmp(nm, "SpObj_", 6) && said_full++ < 10) rt_log("coop: new %s here: the object table is full, not taken", nm);
            if (loot) coop_enemy_loot_refused(a, nm, "the object table was full");   // (a noted drop stays taken: asked again next time)
            return;
        }
        e = free;
        memset(&props[e], 0, sizeof props[e]);
        props[e].actor = a, props[e].gen = act_id(a), props[e].key = key, props[e].moved = -1000, memcpy(props[e].last, p, 12);
        snprintf(props[e].name, sizeof props[e].name, "%s", nm);
        if (loot && ps->n_cand < 32) ps->cand_loot[ps->n_cand] = 1, ps->cand[ps->n_cand++] = e;
        // (the broken run's dome, dome_sent_test, within 20 m: its arrow shot a few metres off shocked its own Link, which
        // a fairy then revived, in the second step 4a run)
        else if (first && (d2 < 36 || (d2 < 400 && dome_sent_test() && !strcmp(nm, "ElectricWaterBall")))) {
            ps->n_first_near++;
            // Nearer this Link than any stand-in: two Links on one spot each claimed nothing before that rule. A Zonai
            // device with no map placement that is no copy here can only have been made by this game (a capsule, the
            // pouch): it is this game's wherever the stand-in stands (plan 44.3, note 19: P2's stand-in stood by
            // three fans P1 made, and the third was nobody's and never sent).
            int coop_actor_placed(uint64_t a);   // coop_world.c
            int mine = d2 < dco + 1 || (!strncmp(nm, "SpObj_", 6) && !coop_actor_placed(a));
            // (a tree is the map's and every game has it, and it runs only once it is touched, so it is first seen then.
            // Taken as made, the other game showed a second one on its own: "I made Obj_TreeBroadleaf_A_L", on that
            // tree's map placement to 0.4 mm, the tester's Hinox play, 2026-11-29. A stump is told with its tree's cut)
            // (nor is the trunk a giant pulled up, _Trunk_Aligned: made for its hand a moment before it is in it, so it was
            // taken as made within 6 m of this Link and shown beside the one the copy was given, "I made
            // Obj_TreeConiferous_A_01_Trunk_Aligned (number 3)", the tester's play of 2026-11-30. It is noted when let go)
            if (tree_whole(nm) || tree_stump(nm) || tree_aligned(nm)) mine = 0;
            // A thing made while this game plays an event (a quest's cart, a cutscene's prop) is its story's, made by the
            // game near this Link, not by this Link: left to this game unless a player holds it, when it becomes this
            // Link's made object as any held thing does (below). Before, one made within 6 m was taken as this Link's and
            // made in the other game, whose story never made it (docs/coop/story-moments.md "What a quest makes").
            // Counted.
            {
                int coop_story_event_playing(void);   // coop_story.c
                static _Atomic uint32_t n_story_obj;
                if (mine && coop_story_event_playing() && !coop_hand_has(a, RECALL_SITE_KEYED) && !link_lift_holds(a) && !link_rides(a, nm)) {
                    uint32_t k = atomic_fetch_add(&n_story_obj, 1);
                    if (k < 40 || !((k + 1) % 100)) rt_log("coop: %s made %.1f m from this Link while this game plays an event: its story's, left to this game until a player holds it (%u so far)", nm, sqrtf(d2), k + 1);
                    mine = 0;
                }
            }
            if (mine && !copy_pending_near(p) && ps->n_cand < 32) ps->cand[ps->n_cand++] = e;
        }
        if (!strncmp(nm, "SpObj_", 6)) {   // (why a new Zonai device here is or is not a candidate: plan 47.3, note 22)
            int coop_actor_placed(uint64_t a);
            static int said;
            if (said++ < 40)
                rt_log("coop: new %s here: first %d, %.1f m from this Link, %.1f m from a stand-in, placed %d, a copy pending near %d, candidates %d",
                       nm, first, sqrtf(d2), dco < 1e17f ? sqrtf(dco) : -1.0f, coop_actor_placed(a), copy_pending_near(p), ps->n_cand);
        }
    } else {
        // (a noted drop seen before it was taken, or taken and not made yet: a candidate again)
        if (loot && !props[e].made && ps->n_cand < 32) ps->cand_loot[ps->n_cand] = 1, ps->cand[ps->n_cand++] = e;
        float dx = p[0] - props[e].last[0], dy = p[1] - props[e].last[1], dz = p[2] - props[e].last[2];
        if (dx * dx + dy * dy + dz * dz > 1e-4f) {
            props[e].moved = prop_tick, memcpy(props[e].last, p, 12);
            // Moved in this game: by this game's player only with a cause (plan 44.2 item 2; any move over 1 cm was
            // taken as this player's, and a spring the other player's stand-in stood on went to the wrong game: plan
            // 43, note 16). A placed object (a map placement, the same key in every game) is this player's when this
            // Link holds it, or when no co-op player's stand-in is within 3 m of it (a stand-in moves it in its own
            // game, which sends it). An object made at run time has a key of this game's alone: held here, it is taken
            // as this game's made object (sent by number), never sent by key.
            int coop_actor_placed(uint64_t a);   // coop_world.c
            int held = coop_hand_has(a, RECALL_SITE_KEYED) || link_lift_holds(a) || link_rides(a, nm);   // (Ultrahand's grab or Recall's rewind, or this Link's own hands: link_lift_holds)
            if (coop_actor_placed(a)) {
                // (nor one that settles as an area comes in about this Link, 600 ticks after a load or a travel, unless this Link is
                // at it: a thing made anew from the map went back there in the game that still had it where it was left)
                if (held || (dco > 9 && (d2 < 9 || prop_tick >= made_quiet_until))) props[e].touched = 1;
                if (held || d2 < 9) props[e].adopted = 0;   // (this Link's doing: this game's own word from here)
            } else if (held && !props[e].made && !coop_ctn_part(a))
                props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick - 10;
        }
    }
    // Nearer this Link, or as near within 1 m: two Links on one spot each claimed nothing (props test, 2026-11-05).
    props[e].seen = prop_tick, props[e].near_me = d2 < dco + 1;
}
static float near2_any(const float *q, const float *me_p) {   // squared distance to the nearest Link, this one or co-op
    float best = (q[0] - me_p[0]) * (q[0] - me_p[0]) + (q[1] - me_p[1]) * (q[1] - me_p[1]) + (q[2] - me_p[2]) * (q[2] - me_p[2]);
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        if (slots[i].actor && coop_rd(slots[i].actor + COOP_ACTOR_POS, r, 12)) {
            float e = (q[0] - r[0]) * (q[0] - r[0]) + (q[1] - r[1]) * (q[1] - r[1]) + (q[2] - r[2]) * (q[2] - r[2]);
            if (e < best) best = e;
        }
    }
    return best;
}
// ---- Objects fixed to an enemy. A fort Talus's two wooden boards (Obj_ShieldFenceWood_A_M_04): each placement's Phive
// ConstraintLink fixes it (Type Fixed, not breakable) to its Golem_Fort_A placement (Refer), and the Talus links to
// both (RespawnFlagSyncLink). These 12 placements are the map's only constraint links to an enemy (the Banc files of
// 1.4.3's MainField), and the only placements of the name. So each game's Talus carries its own boards: right in the
// copy's game only while the copy's body is where its owner's is. Sent as plain moved objects they were held to the
// sending game's place against the other's Talus (the enemy survey's Golem_Fort run, 2026-11-19: 1.46 m off while both
// Taluses got up), and a keyed send cannot name a board alike in both games (its key is where each game first saw it
// run). So the game that runs the Talus states each board's pose in the Talus's frame (its place and rotation, the
// actor's), named by the Talus's identity (coop_enemy_key) and the board's side (the lower or higher x in that frame);
// the game with the copy holds its own board there, in its copy's frame (set_driven, force_to). Which body of the Talus
// the constraint binds, so whether holding a board fights it, is not read [open]; the hold uses force_to's speed, as
// for a placed object another player moves.
static const struct { const char *obj, *enemy; } fix_kinds[] = {{"Obj_ShieldFenceWood_A_M_04", "Enemy_Golem_Fort"}};
#define FIX_N 8
static struct { uint64_t enemy; uint32_t fold; uint64_t board[2]; int nb, kind, scan_tick, said_send, said_hold, sent_deck; uint64_t said_s[2]; } fixes[FIX_N];
static struct { uint64_t board, body; uint32_t id; int from, last, kf; char name[48]; } fix_held[FIX_N * 2];   // (for the audit's "held"; kf: its body made keyframed while held, its type before + 1)
static void force_to(Cpu *c, uint64_t a, const float pos[3], const float q[4]);   // (below, with the placed objects)
static int fix_kind(const char *nm) {
    for (size_t i = 0; i < sizeof fix_kinds / sizeof *fix_kinds; i++) if (!strcmp(nm, fix_kinds[i].obj)) return (int)i;
    return -1;
}
static void local_of(uint64_t frame, uint64_t a, float lp[3], float lr[9]) {   // a's pose in frame's (R^T (p - P), R^T S)
    float p[3], r[9], q[3], s9[9];
    memset(lp, 0, 12), memset(lr, 0, 36);
    if (!coop_rd(frame + COOP_ACTOR_POS, p, 12) || !coop_rd(frame + COOP_ACTOR_ROT, r, 36) || !coop_rd(a + COOP_ACTOR_POS, q, 12) ||
        !coop_rd(a + COOP_ACTOR_ROT, s9, 36)) return;
    float d[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]};
    for (int j = 0; j < 3; j++) lp[j] = r[0 * 3 + j] * d[0] + r[1 * 3 + j] * d[1] + r[2 * 3 + j] * d[2];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) lr[i * 3 + j] = r[0 * 3 + i] * s9[0 * 3 + j] + r[1 * 3 + i] * s9[1 * 3 + j] + r[2 * 3 + i] * s9[2 * 3 + j];
}
// The frame a board is fixed in: its Talus's RigidBody_Fort, a kinematic body that follows the Talus's Fort bone and to
// which the board's constraint fixes it (research enemy/gaps/R48-rider-support-body.md 0.2: the Talus's actor frame, used
// first, moved 1.1 to 4.9 m against the deck in one turn), as the enemy sync finds it (coop_enemy_copy.c
// coop_enemy_deck_frame: the last of the Talus's bodies, RigidBody_Fort); the actor's frame when none is found.
// (on since its fifth repro at the fort Talus passed, 2026-11-20: boards within 0.03 to 0.04 m at the median, no two
// seconds running over 0.15 m; the first sent them in the actor's frame and picked two limb bodies.
// on in both games)
static int deck_of(uint64_t talus, uint64_t board, float P[3], float R[9]) {
    int coop_enemy_deck_frame(uint64_t talus, const float near[3], float p[3], float r[9]);   // coop_enemy_copy.c
    float q[3];
    if (coop_rd(board + COOP_ACTOR_POS, q, 12) && coop_enemy_deck_frame(talus, q, P, R)) return 1;
    return coop_rd(talus + COOP_ACTOR_POS, P, 12) && coop_rd(talus + COOP_ACTOR_ROT, R, 36) ? 0 : -1;
}
static void local_in(const float P[3], const float R[9], uint64_t a, float lp[3], float lr[9]) {   // a's pose in (P, R)
    float q[3], s9[9];
    memset(lp, 0, 12), memset(lr, 0, 36);
    if (!coop_rd(a + COOP_ACTOR_POS, q, 12) || !coop_rd(a + COOP_ACTOR_ROT, s9, 36)) return;
    float d[3] = {q[0] - P[0], q[1] - P[1], q[2] - P[2]};
    for (int j = 0; j < 3; j++) lp[j] = R[0 * 3 + j] * d[0] + R[1 * 3 + j] * d[1] + R[2 * 3 + j] * d[2];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) lr[i * 3 + j] = R[0 * 3 + i] * s9[0 * 3 + j] + R[1 * 3 + i] * s9[1 * 3 + j] + R[2 * 3 + i] * s9[2 * 3 + j];
}
typedef struct { const char *name; float at[3]; uint64_t found[4]; int n; } FixFind;
static void fix_find_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    (void)key;
    FixFind *ff = arg;
    float q[3];
    if (ff->n >= 4 || strcmp(nm, ff->name) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) return;
    float d2 = (q[0] - ff->at[0]) * (q[0] - ff->at[0]) + (q[1] - ff->at[1]) * (q[1] - ff->at[1]) + (q[2] - ff->at[2]) * (q[2] - ff->at[2]);
    if (d2 < 15.f * 15.f) ff->found[ff->n++] = a;   // (9 m above, 6 m beside it on the map)
}
static int fix_board_ok(uint64_t a, const char *nm) {
    int32_t st = 0;
    char n2[48];
    return a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 && !strcmp(coop_actor_name(a, n2, sizeof n2), nm);
}
// Each tick: the enemies of each kind this game has, and their boards (looked for among every actor, at rest too,
// every 2 s until two are found).
static void fix_tick(void) {
    int coop_enemy_list_named(const char *prefix, uint64_t *out, int max);   // coop_enemy_copy.c
    int coop_enemy_key(uint64_t actor, uint64_t *a, uint32_t *b);             // coop_enemy.c
    for (int f = 0; f < FIX_N; f++) {   // (gone, or another actor in its memory: let go)
        char nm[48];
        int32_t st = 0;
        if (fixes[f].enemy && (!coop_rd(fixes[f].enemy + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 ||
                               strncmp(coop_actor_name(fixes[f].enemy, nm, sizeof nm), fix_kinds[fixes[f].kind].enemy, strlen(fix_kinds[fixes[f].kind].enemy))))
            memset(&fixes[f], 0, sizeof fixes[f]);
        for (int k = 0; k < fixes[f].nb; k++)
            if (!fix_board_ok(fixes[f].board[k], fix_kinds[fixes[f].kind].obj)) fixes[f].nb = 0, fixes[f].scan_tick = 0;
    }
    for (size_t kd = 0; kd < sizeof fix_kinds / sizeof *fix_kinds; kd++) {
        uint64_t en[FIX_N];
        int n = coop_enemy_list_named(fix_kinds[kd].enemy, en, FIX_N);
        for (int i = 0; i < n; i++) {
            int f = -1, free = -1;
            for (int k = 0; k < FIX_N && f < 0; k++) {
                if (fixes[k].enemy == en[i]) f = k;
                else if (free < 0 && !fixes[k].enemy) free = k;
            }
            if (f < 0 && (f = free) < 0) continue;
            if (!fixes[f].enemy) memset(&fixes[f], 0, sizeof fixes[f]), fixes[f].enemy = en[i], fixes[f].kind = (int)kd;
            uint64_t ha = 0;
            uint32_t hb = 0;
            fixes[f].fold = coop_enemy_key(en[i], &ha, &hb) ? (uint32_t)(ha ^ ha >> 32) & 0x3fffffffu : 0;
            if (fixes[f].nb >= 2 || (fixes[f].scan_tick && prop_tick - fixes[f].scan_tick < 120)) continue;
            fixes[f].scan_tick = prop_tick | 1;
            FixFind ff = {fix_kinds[kd].obj, {0, 0, 0}, {0}, 0};
            if (!coop_rd(en[i] + COOP_ACTOR_POS, ff.at, 12)) continue;
            void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg);   // coop_world.c
            coop_actors_all(fix_find_fn, &ff);
            if (ff.n > 2) ff.n = 2;   // (two on each fort Talus on the map)
            float x[2] = {0, 0}, lr[9], lp[3];
            // (side 0: the lower z in the enemy's frame; by x, as first written, the two differ by 7 cm and could be sorted
            // the other way round in the other game: research R48 0.7)
            for (int k = 0; k < ff.n; k++) local_of(en[i], ff.found[k], lp, lr), x[k] = lp[2];
            int swap = ff.n == 2 && x[1] < x[0];
            for (int k = 0; k < ff.n; k++) fixes[f].board[k] = ff.found[swap ? 1 - k : k];
            fixes[f].nb = ff.n;
            static int said;
            if (said++ < 12) rt_log("coop: fixed: %s %llx (identity %08x): %d of its %s found here (z %.2f and %.2f in its frame)", fix_kinds[kd].enemy,
                                    (unsigned long long)en[i], fixes[f].fold, ff.n, fix_kinds[kd].obj, swap ? x[1] : x[0], swap ? x[0] : x[1]);
        }
    }
}
// The game that runs the enemy: its boards, each in the enemy's frame, while within 20 m of a Link.
static int fix_report(const float me_p[3], CoopObj *out, int max) {
    int coop_enemy_role(uint64_t actor);   // coop_enemy.c: 1 run here
    int n = 0;
    for (int f = 0; f < FIX_N && n < max; f++) {
        if (!fixes[f].enemy || !fixes[f].fold || coop_enemy_role(fixes[f].enemy) != 1) continue;
        for (int k = 0; k < fixes[f].nb && n < max; k++) {
            float q[3], lp[3], lr[9];
            if (!coop_rd(fixes[f].board[k] + COOP_ACTOR_POS, q, 12) || near2_any(q, me_p) > 400) continue;
            float P[3], R[9];
            int deck = deck_of(fixes[f].enemy, fixes[f].board[k], P, R);
            if (deck < 0) continue;
            local_in(P, R, fixes[f].board[k], lp, lr);
            CoopObj *o = &out[n++];
            memset(o, 0, sizeof *o);
            o->id = COOP_OBJ_KEYED | fixes[f].fold << 1 | (uint32_t)k;
            snprintf(o->name, sizeof o->name, "%s", fix_kinds[fixes[f].kind].obj);
            o->flags = COOP_OBJ_ONENEMY | (deck == 1 ? COOP_OBJ_ONDECK : 0);
            memcpy(o->pos, lp, 12);
            mat_quat(lr, o->q);
            if (fixes[f].said_send < 8 && (fixes[f].said_send == 0 || (fixes[f].sent_deck != (deck == 1) && k == 0)))   // (the first, and each change of frame)
                fixes[f].said_send++, fixes[f].sent_deck = deck == 1, rt_log("coop: fixed: %s %08x side %d sent in its %s's %s frame (%.2f %.2f %.2f): this game runs the enemy", o->name, fixes[f].fold, k,
                       fix_kinds[fixes[f].kind].enemy, deck == 1 ? "deck body's" : "actor's", lp[0], lp[1], lp[2]);
        }
    }
    return n;
}
// The game with the copy: its own board held where the owner's is in the copy's frame.
// A board held on a copy's deck moves as its owner's does only if nothing else moves it: its placement's Fixed
// constraint binds it to the deck (research R48 0.1), and force_to drives a dynamic body by velocity toward the place,
// so the constraint and the hold met between the board's own rest and the owner's place [seen: in the fort Talus repro
// of 2026-11-20, game B's board sat 0.18 to 0.20 m off its owner's place on the deck for many seconds under a hold
// that asks 1 m/s for that gap; and at each change of owner, the new owner's board stood up to 0.4 m off its earlier
// place on the deck for a second or two while the copy's stayed at its own]. So while a board is held, its body is
// made keyframed, as a copy's main body is made static (main+0xae4300, the game's own motion-type call), which a
// constraint does not move and which follows the hold's velocities exactly; its own type comes back once it is not
// held (the enemy this game's again, or no longer stated).
// Any type but keyframed is made keyframed, a static body too, and a hold that finds its body not keyframed makes it so
// again whatever this game did before: in the survey gate's fort Talus record (batch 3, main d4018200) each game that
// became a copy again after a change of owner held its boards off its owner's place by 1.2 m (A, 17 s) and 0.7 to 3.6
// m (B, 5 and 7 s), with no "held keyframed" line, where its first copy spells had made them keyframed and held them
// within centimetres: the hold drove a body whose Fixed constraint pulled it back [seen: the records; read: this file,
// where only a dynamic body was made keyframed and only once per hold entry, and the release cleared the entry silently
// when the body was no longer keyframed]. The body's type is in the once-a-second board line.
static void fix_held_release(Cpu *c) {
    int coop_enemy_body_type(uint64_t body);   // coop_enemy_copy.c
    for (int k = 0; k < FIX_N * 2; k++) {
        if (!fix_held[k].kf || prop_tick - fix_held[k].last <= 2) continue;
        char nm[48];
        int ok = fix_board_ok(fix_held[k].board, fix_held[k].name), ty = ok ? coop_enemy_body_type(fix_held[k].body) : -1;
        static int said;
        if (ok && ty == 1) {
            coop_guest_call(c, MOD_MAIN_BASE + 0xae4300, fix_held[k].body, (uint64_t)(fix_held[k].kf - 1), 0, 0);
            if (said++ < 24) rt_log("coop: fixed: %s %llx not held: its body's type %d again", coop_actor_name(fix_held[k].board, nm, sizeof nm), (unsigned long long)fix_held[k].board, fix_held[k].kf - 1);
        } else if (said++ < 24)   // (its type changed by something else meanwhile, or the board gone: left as it is)
            rt_log("coop: fixed: %s %llx not held: its body's type was %d already (%s), left", ok ? coop_actor_name(fix_held[k].board, nm, sizeof nm) : "a board", (unsigned long long)fix_held[k].board, ty,
                   ok ? "not keyframed" : "no longer a board here");
        fix_held[k].kf = 0;
    }
}
static void fix_receive(Cpu *c) {
    fix_held_release(c);
    int coop_enemy_role(uint64_t actor);
    static int said_none;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        if (slots[i].state != LIVE || slots[i].source != SRC_NET) continue;
        for (int j = 0; j < COOP_OBJS; j++) {
            const CoopObj *o = &slots[i].objs_want[j];
            if (!(o->flags & COOP_OBJ_ONENEMY) || !(o->id & COOP_OBJ_KEYED)) continue;
            uint32_t fold = o->id >> 1 & 0x3fffffffu;
            int side = (int)(o->id & 1), f = -1;
            for (int k = 0; k < FIX_N && f < 0; k++) if (fixes[k].enemy && fixes[k].fold == fold && !strcmp(fix_kinds[fixes[k].kind].obj, o->name)) f = k;
            if (f < 0 || side >= fixes[f].nb || coop_enemy_role(fixes[f].enemy) != 2) {
                if (said_none++ < 20)
                    rt_log("coop: fixed: player %d's %s %08x side %d not held here: %s", slots[i].net_id, o->name, fold, side,
                           f < 0 ? "no enemy of that identity here" : side >= fixes[f].nb ? "its board not found here" : "the enemy is not a copy here");
                continue;
            }
            float p[3], r[9], lr[9], w[9], at[3], pn[3], rn[9];
            uint64_t b = fixes[f].board[side];
            int deck = deck_of(fixes[f].enemy, b, p, r);   // (the frame it was stated in: the copy's own deck body, or the actor's)
            memcpy(pn, p, 12), memcpy(rn, r, 36);
            if (deck == 1) {   // (held to the deck as drawn this frame; measured against it as drawn last frame: coop_enemy_copy.c deck_now)
                int coop_enemy_deck_frame_now(uint64_t talus, float pe[3], float re[9], float pn[3], float rn[9]);
                if (!coop_enemy_deck_frame_now(fixes[f].enemy, p, r, pn, rn)) memcpy(p, pn, 12), memcpy(r, rn, 36);
            }
            if (deck < 0 || (deck == 1) != !!(o->flags & COOP_OBJ_ONDECK)) {   // (another frame than the one stated: not held, rather than held wrong)
                static int said_frame;
                if (deck >= 0 && said_frame++ < 20) rt_log("coop: fixed: player %d's %s %08x side %d not held here: stated in its %s frame, which this game %s", slots[i].net_id, o->name, fold, side,
                                                          o->flags & COOP_OBJ_ONDECK ? "deck body's" : "actor's", o->flags & COOP_OBJ_ONDECK ? "does not find" : "would not use");
                continue;
            }
            quat_mat(o->q, lr);
            for (int a = 0; a < 3; a++) {
                at[a] = p[a] + r[a * 3 + 0] * o->pos[0] + r[a * 3 + 1] * o->pos[1] + r[a * 3 + 2] * o->pos[2];
                for (int k = 0; k < 3; k++) w[a * 3 + k] = r[a * 3 + 0] * lr[0 * 3 + k] + r[a * 3 + 1] * lr[1 * 3 + k] + r[a * 3 + 2] * lr[2 * 3 + k];
            }
            float wq[4];
            mat_quat(w, wq);
            {   // (once a second, a board held in its deck body's frame: where it is in that frame before this frame's hold,
                // against where its owner's stands there; check.py boards_judged)
                uint64_t sec = plat_now_ns() / 1000000000ull;
                if (deck == 1 && fixes[f].said_s[side] != sec) {
                    int coop_enemy_body_type(uint64_t body);
                    float cp[3], cr[9];
                    fixes[f].said_s[side] = sec;
                    local_in(pn, rn, b, cp, cr);
                    uint64_t ph0 = coop_rd_ptr(coop_rd_ptr(b + 0x228) + 0x50), ct0 = ph0 ? coop_rd_ptr(ph0 + 0x20) : 0, bd0 = ct0 ? coop_rd_ptr(ct0 + 0x150) : 0;
                    int hk = -1;
                    for (int k = 0; k < FIX_N * 2 && hk < 0; k++) if (fix_held[k].board == b) hk = k;
                    rt_log("coop: fixed: board: %08x side %d (copy) at %.3f %.3f %.3f in its deck frame, its owner's %.3f %.3f %.3f; its body's type %d, %s", fold, side, cp[0], cp[1], cp[2], o->pos[0], o->pos[1], o->pos[2],
                           coop_enemy_body_type(bd0), hk >= 0 && fix_held[hk].kf ? "made keyframed here" : "not made keyframed here");
                }
            }
            set_driven(b);
            force_to(c, b, at, wq);
            int h = -1, free = 0;
            for (int k = 0; k < FIX_N * 2 && h < 0; k++) {
                if (fix_held[k].board == b) h = k;
                else if (fix_held[k].last < fix_held[free].last) free = k;
            }
            if (h < 0) h = free;
            if (fix_held[h].board != b) fix_held[h].kf = 0;
            fix_held[h].board = b, fix_held[h].id = o->id, fix_held[h].from = slots[i].net_id, fix_held[h].last = prop_tick;
            if (deck == 1) {   // (keyframed while held: above; again whenever its body is found not keyframed)
                int coop_enemy_body_type(uint64_t body);
                uint64_t ph = coop_rd_ptr(coop_rd_ptr(b + 0x228) + 0x50), ct = ph ? coop_rd_ptr(ph + 0x20) : 0, bd = ct ? coop_rd_ptr(ct + 0x150) : 0;
                int ty = coop_enemy_body_type(bd);
                if (ty == 0 || ty == 2) {
                    coop_guest_call(c, MOD_MAIN_BASE + 0xae4300, bd, 1, 0, 0);
                    if (!fix_held[h].kf || fix_held[h].body != bd) fix_held[h].kf = ty + 1;   // (its own type, put back once it is not held: the first one found)
                    fix_held[h].body = bd;
                    static int said;
                    if (said++ < 24) rt_log("coop: fixed: %s %08x side %d held keyframed (its body's type was %d)", o->name, fold, side, ty);
                }
            }
            snprintf(fix_held[h].name, sizeof fix_held[h].name, "%s", o->name);
            if (!fixes[f].said_hold++)
                rt_log("coop: fixed: player %d's %s %08x side %d held here in its copy %llx's frame, at %.2f %.2f %.2f", slots[i].net_id, o->name, fold, side,
                       (unsigned long long)fixes[f].enemy, at[0], at[1], at[2]);
        }
    }
}
// (audit) the world place of a board this game sends, by its id (0: none)
static uint64_t fix_board_of(uint32_t id) {
    uint32_t fold = id >> 1 & 0x3fffffffu;
    for (int f = 0; f < FIX_N; f++)
        if (fixes[f].enemy && fixes[f].fold == fold && (int)(id & 1) < fixes[f].nb) return fixes[f].board[id & 1];
    return 0;
}
// A name the object mirror sends as a made object (not prop_skip): coop_enemy_fx.c's one roll holds and notes only these.
int coop_players_obj_sent_name(const char *nm) { return nm && nm[0] && !prop_skip_send(nm); }
static void prop_bound_fn(uint64_t a, void *arg) {   // (an item this game's auto placement made, at rest: coop_enemy_loot_bound)
    char nm[48];
    float p[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    coop_actor_name(a, nm, sizeof nm);
    uint32_t coop_world_actor_key(uint64_t a, const char *name, const float home[3]);   // coop_world.c
    prop_fn(a, nm, coop_world_actor_key(a, nm, p), 1, arg);
}
static void fuse_own(int e);   // ("A fused object", below)
static int report_props(uint64_t me, CoopObj *out, int max) {
    void coop_actors_keyed(void (*fn)(uint64_t, const char *, uint32_t, int, void *), void *arg);   // coop_world.c
    prop_tick++;
    static PropScan ps;
    memset(&ps, 0, sizeof ps);
    if (!coop_rd(me + COOP_ACTOR_POS, ps.me, 12)) return 0;
    coop_actors_keyed(prop_fn, &ps);
    { void coop_enemy_loot_bound(void (*fn)(uint64_t, void *), void *arg); coop_enemy_loot_bound(prop_bound_fn, &ps); }   // (coop_enemy_loot.c: the auto placement's items, at rest too)
    fix_tick();   // (the objects fixed to an enemy, above)
    const float *me_p = ps.me;
    // More at once: a load or a streamed-in area, the world's own. A glider made 6+ at once (its parts): 20. And none
    // for 10 s after this Link moved more than 30 m in a tick or became another actor (a warp or a load: the area
    // comes in over several seconds, a few at a time).
    static uint64_t last_me;
    static float last_p[3];
    float jump = (ps.me[0] - last_p[0]) * (ps.me[0] - last_p[0]) + (ps.me[1] - last_p[1]) * (ps.me[1] - last_p[1]) +
                 (ps.me[2] - last_p[2]) * (ps.me[2] - last_p[2]);
    if (me != last_me || jump > 30 * 30) made_quiet_until = prop_tick + 600;
    last_me = me, memcpy(last_p, ps.me, 12);
    if (ps.n_cand && !(ps.n_first_near <= 20 && frame_step_world_us() > 20000000 && prop_tick >= made_quiet_until)) {
        static int said;   // (which test kept new objects from being this game's: note 19)
        if (said++ < 20) rt_log("coop: %d new objects near this Link (the first a %s) not taken as made here: %d new at once (20 at most), world time %.1f s (20 s at least), %s",
                                ps.n_cand, props[ps.cand[0]].name, ps.n_first_near, frame_step_world_us() / 1e6, prop_tick < made_quiet_until ? "within 10 s of a warp or load" : "no warp");
    }
    // (the paraglider whenever it is a candidate: its actor is new the first time it is opened and is kept and used
    // again; opened within the first 20 s after a load it was not taken, was never new again, and the other game
    // showed a stand-in gliding with nothing over it for the rest of the session, a play session, 2026-11-14)
    int take_all = ps.n_first_near <= 20 && frame_step_world_us() > 20000000 && prop_tick >= made_quiet_until;
    for (int i = 0; i < ps.n_cand; i++) {
        int e = ps.cand[i];
        // (a noted drop as well, a load or a warp or not: it is known to be this game's, coop_enemy_loot.c)
        int coop_enemy_loot_made(uint64_t a, uint32_t id);   // coop_enemy_loot.c
        if (props[e].made) {   // (made already, as this Link's: a drop all the same, its record told)
            if (ps.cand_loot[i] && !props[e].loot) {
                props[e].loot = 1, props[e].drop = coop_enemy_loot_made(props[e].actor, props[e].id);
                if (coop_chest_name(props[e].name)) coop_chest_own(props[e].actor, props[e].id);
            }
            continue;
        }
        // (a noted drop is loose for sure. Called made at once, an attachment stayed made while it was fused, and when a
        // stand-in's item was taken off, the horn knocked off it was sent as this game's, as on 2026-11-08)
        if (take_all && !ps.cand_loot[i] && fused_name(props[e].name)) { props[e].fuse_wait = prop_tick; continue; }
        if (take_all || ps.cand_loot[i] || !strncmp(props[e].name, "Parasail", 8)) props[e].made = 1, props[e].born = prop_tick, props[e].id = next_arrow_id++;
        if (ps.cand_loot[i] && props[e].made) {
            props[e].loot = 1, props[e].drop = coop_enemy_loot_made(props[e].actor, props[e].id);
            if (coop_chest_name(props[e].name)) coop_chest_own(props[e].actor, props[e].id);
        }
    }
    int n = 0;
    for (int e = 0; e < PROPS_N && n < max; e++) {
        if (!props[e].actor) continue;
        if (props[e].fuse_wait) {
            if (!prop_alive(e) || att_state(props[e].actor)) props[e].fuse_wait = 0;   // (an attachment, or gone)
            else if (prop_tick - props[e].fuse_wait >= 60) props[e].fuse_wait = 0, props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick - 10;
        }
        if ((props[e].made || props[e].touched) && fused_by_me(props[e].actor) && prop_alive(e)) {
            fuse_own(e);
            continue;
        }
        if ((props[e].made || props[e].touched) && props[e].seen != prop_tick) {
            // At rest it runs no calc and leaves the live list; it is still there until the game takes it away
            // (state 7..11) or the memory holds another actor. Sent while within 20 m of a Link (this one or a co-op
            // one: a glider flown 20 m from its maker with the other Link on it went away under that Link, ride
            // test at 5 m/s); one this Link moved is forgotten beyond that, or once another player moves it.
            int32_t st = 0;
            char nm[48];
            float q[3];
            if (is_beam(props[e].name) || is_shot_effect(props[e].name)) {   // a beam out of the live list has ended (asleep or going away)
                props[e].actor = 0;
                continue;
            }
            if (!coop_rd(props[e].actor + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || props[e].gen != act_id(props[e].actor) ||
                strcmp(coop_actor_name(props[e].actor, nm, sizeof nm), props[e].name)) { props[e].actor = 0; continue; }
            if (!props[e].made && is_driven(props[e].actor)) { props[e].touched = 0; continue; }
            // (and a Star Fragment, Item_Ore_J, a star's drop where it lands, often hundreds of metres off: sent from there too)
            // (the star's and the fragment's only while the stars' sync is on: off, a fragment is a drop as any, 100 m)
            int coop_star_on(void);   // coop_enemy_fx.c
            int starish = coop_star_on() && (!strcmp(props[e].name, "FldObj_ShootingStar") || !strcmp(props[e].name, "Item_Ore_J"));
            float reach = !props[e].loot ? 20.0f : starish && props[e].name[0] == 'F' ? STAR_SEND_M
                          : starish || !strncmp(props[e].name, "Obj_SkyFallenBox", 16) ? SKY_SEND_M : LOOT_SEND_M;
            int far = !coop_rd(props[e].actor + COOP_ACTOR_POS, q, 12) || fminf(near2_any(q, me_p), near2_net(q)) > reach * reach;
            // (one this Link moved is told of again when a Link comes near it, while this game has it: forgotten as the Links
            // walked off, it stood at its old place for the player who came to it next. "Two games and one placed thing")
            if (far && !props[e].made && !props_stays_moved(props[e].actor, props[e].name)) props[e].touched = 0;
            props[e].far = far;
            if (far && props[e].loot && !(props[e].said_why & 1)) {
                props[e].said_why |= 1;
                rt_log("coop: drop %s (number %08x) at rest over %.0f m from every Link: not sent while it is", props[e].name, props[e].id, reach);
            }
            if (far) continue;
        } else if (props[e].seen != prop_tick) continue;
        Slot *cs;
        int ck;
        uint32_t id = 0;
        // (prop_skip for a moved one too: a world wheel fused to a shield, sent as moved before it was known fused,
        // went on being sent, and the other game dragged its own full-size wheel along with the proxy; the tester's
        // session, 2026-11-06)
        int coop_enemy_holds(uint64_t actor);   // (what an enemy has fused is its enemy's while it is: below)
        if (fuse_busy(props[e].actor) && !coop_enemy_holds(props[e].actor)) {   // (fused, and not to this Link's gear: a stand-in's, no loose object of this game's any more)
            if (att_state(props[e].actor) == 4) props[e].actor = 0;
            continue;
        }
        if (!props[e].made && prop_skip_send(props[e].name)) { props[e].touched = 0; continue; }
        if (props[e].made && is_shot_effect(props[e].name)) {   // (one asleep or going away has ended: is_shot_effect)
            int32_t est = 0;
            if (!coop_rd(props[e].actor + COOP_ACTOR_STATE, &est, 4) || est != 4) { props[e].actor = 0; continue; }
        }
        if (props[e].made) {
            if ((prop_tick - props[e].born < 10 && !is_beam(props[e].name)) ||
                (prop_skip_send(props[e].name) && !(props[e].loot && coop_chest_name(props[e].name)) && !gear_loose(props[e].actor, props[e].name))) continue;   // a copy made here is known by now; gear worn again (the beam at once: it is short)
            if (copy_of(props[e].actor, &cs, &ck)) { props[e].made = 0; continue; }
            if (props[e].drop && in_my_gear(props[e].actor)) drop_gone_put(props[e].id);   // (picked up into a hand: no delete says so)
            id = props[e].id;
        } else if (props[e].touched)
            id = COOP_OBJ_KEYED | (props[e].key & ~COOP_OBJ_KEYED);
        if (!id) continue;
        {   // A part of a build, or a device followed here, is the contraption core's: sent as the build (plan 44.2 item 1;
            // sent as an object too, the other game moved its part to this game's place while running the build, and the
            // two games chased each other's places: plan 43, note 15). Sent again once it is a plain object.
            int coop_ctn_part(uint64_t a), coop_ctn_follows(uint64_t a);
            if (coop_ctn_part(props[e].actor) || coop_ctn_follows(props[e].actor)) {
                if (!props[e].made) props[e].touched = 0;
                continue;
            }
        }
        {   // What an enemy holds, or what is fused to that, is its enemy's (coop_enemy_copy.c): not sent while it is, even
            // when it was sent before it was taken into the hand or fused (a new enemy's gem is made a moment before).
            // A drop (loot) is held only when it is in one of the enemy's slots or fused to what is in one
            // (coop_enemy_in_hand). The held set also lists the projectiles an enemy's Shooter keeps ready, which no
            // drop is; one listed only so is sent all the same, and says so once. (In build/drops-far2 and drops-far3
            // a boss's dropped horn was taken as in the hand, by this test too, of the one archer that had fused an
            // ElectricalFruit to its arrow and never picked the horn up, and the other game never showed it [guess: a
            // link left to the fruit, whose memory the horn took]; open, PLAN.md "Drops in both games wherever they lie")
            int coop_enemy_holds(uint64_t actor);
            uint64_t coop_enemy_holder(uint64_t actor);
            int coop_enemy_in_hand(uint64_t actor, uint64_t enemy);   // coop_enemy_copy.c
            uint64_t lh = props[e].loot && coop_enemy_holds(props[e].actor) ? coop_enemy_holder(props[e].actor) : 0;
            int loot_shot = lh && !coop_enemy_in_hand(props[e].actor, lh);
            if (loot_shot && !(props[e].said_why & 4)) {
                char hn[48] = "?";
                coop_actor_name(lh, hn, sizeof hn);
                props[e].said_why |= 4;
                rt_log("coop: drop %s (number %08x) is listed by the enemy %s %llx in no slot (among its Shooter's ready projectiles): sent as a drop all the same",
                       props[e].name, props[e].id, hn, (unsigned long long)lh);
            }
            if (!loot_shot && coop_enemy_holds(props[e].actor)) {
                if (!props[e].made) props[e].touched = 0;
                if (props[e].loot && !(props[e].said_why & 2)) {   // (a drop made here and in an enemy's hand again: by whom)
                    uint64_t h = coop_enemy_holder(props[e].actor);
                    char hn[48] = "?";
                    if (h) coop_actor_name(h, hn, sizeof hn);
                    props[e].said_why |= 2;
                    rt_log("coop: drop %s (number %08x) is held by the enemy %s %llx: not sent while it is", props[e].name, props[e].id, hn, (unsigned long long)h);
                    void coop_enemy_loot_held(uint64_t a, uint32_t id, const char *nm, const char *holder);   // coop_enemy_loot.c
                    coop_enemy_loot_held(props[e].actor, props[e].id, props[e].name, hn);
                }
                continue;
            }
        }
        CoopObj *o = &out[n];
        float r[9];
        if (!coop_rd(props[e].actor + COOP_ACTOR_POS, o->pos, 12) || !coop_rd(props[e].actor + COOP_ACTOR_ROT, r, 36)) continue;
        // A part made by an Autobuild is not sent as a plain object while the contraption core is on: in a build it
        // is the core's, and loose it is dying (the game kills a part broken off an Autobuilt build). Sent, the other
        // game made a copy of the dying part and made it again each time it went: a live fan flying off (plan 37,
        // note 13).
        {
            if (is_imaginary(props[e].actor)) continue;
            // (nor a device's own beam: every game's copy of the device fires its own, and the copy of the owner's
            // beam, made and destroyed beside it, is a candidate for the emitters that stayed dark, plan 37 note 14)
            if (!strcmp(props[e].name, "BeamosBeam")) continue;
        }
        o->id = id;
        coop_actor_name(props[e].actor, o->name, sizeof o->name);
        o->ex = 0, o->att[0] = 0, o->life = o->att_life = 0;
        if (!strncmp(o->name, "Weapon_", 7)) {   // (its durability and its modifier: a pick-up of the copy is of the same weapon)
            int coop_life_of(uint64_t a);
            int lw = coop_life_of(props[e].actor);
            o->life = lw > 0 ? lw : 0, o->ex = weapon_ex(props[e].actor);
        }
        if (!strncmp(o->name, "Weapon_", 7)) {   // ("A fused object lying in the world")
            int coop_life_of(uint64_t a);
            uint64_t at = gear_attachment(props[e].actor);
            if (at && coop_actor_name(at, o->att, sizeof o->att)[0]) {
                int lw = coop_life_of(props[e].actor), la = coop_life_of(at);
                o->life = lw > 0 ? lw : 0, o->att_life = la > 0 ? la : 0;
            } else o->att[0] = 0;
        }
        o->flags = is_imaginary(props[e].actor) ? COOP_OBJ_AUTOBUILT : 0;   // (its copy taken apart by accident is made again: arrow_copies)
        if (props[e].made && props[e].drop) o->flags |= COOP_OBJ_DROP;
        else if (props[e].made && !props[e].loot && put_item(o->name) && !(o->flags & COOP_OBJ_AUTOBUILT) && !strstr(o->name, "Arrow")) o->flags |= COOP_OBJ_STAYS;
        // The paraglider: sent in its Link's frame, so the other games hold it over the proxy as they show it (sent as
        // a world place it would trail the proxy, as a nocked arrow did).
        float lp[3], lr[9];
        if (!strncmp(o->name, "Parasail", 8)) {   // sent only while open: closed, it sleeps (state 6) far off (glide.txt)
            int32_t gst = 0;
            if (!coop_rd(props[e].actor + COOP_ACTOR_STATE, &gst, 4) || gst != 4) continue;
        }
        if (!strncmp(o->name, "Parasail", 8) && coop_rd(me + COOP_ACTOR_POS, lp, 12) && coop_rd(me + COOP_ACTOR_ROT, lr, 36)) {
            float d[3] = {o->pos[0] - lp[0], o->pos[1] - lp[1], o->pos[2] - lp[2]}, rl[9];
            for (int j = 0; j < 3; j++) o->pos[j] = lr[0 * 3 + j] * d[0] + lr[1 * 3 + j] * d[1] + lr[2 * 3 + j] * d[2];
            for (int a = 0; a < 3; a++)
                for (int b = 0; b < 3; b++) rl[a * 3 + b] = lr[0 * 3 + a] * r[0 * 3 + b] + lr[1 * 3 + a] * r[1 * 3 + b] + lr[2 * 3 + a] * r[2 * 3 + b];
            memcpy(r, rl, sizeof rl);
            o->flags |= COOP_OBJ_ONLINK;
        }
        mat_quat(r, o->q);
        static int said;
        if (!props[e].said && said < 60) {
            props[e].said = 1, said++;
            rt_log("coop: %s %s (%s %08x)", props[e].made ? "I made" : "I move", o->name, props[e].made ? "number" : "key",
                   props[e].made ? props[e].id : props[e].key);
        }
        if (o->flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS)) away_listed(e, o);
        n++;
    }
    n = away_list(out, n, max);   // ("A drop whose owner goes away")
    n += fix_report(me_p, out + n, max - n);   // (the objects fixed to an enemy this game runs, in its frame)
    return n;
}
// The objects every game has that co-op players move: this game's own goes where theirs is.
typedef struct { uint32_t key[COOP_MAX_PLAYERS * COOP_OBJS]; uint64_t actor[COOP_MAX_PLAYERS * COOP_OBJS]; const char *name[COOP_MAX_PLAYERS * COOP_OBJS]; int n; } KeyFind;
// (the key and the name: by key alone, another actor with that key was taken, then refused for its name every scan,
// and forced to the place meanwhile; code review, 2026-11-06)
int coop_is_copy(uint64_t a);   // (below)
static void keyfind_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    KeyFind *kf = arg;
    for (int i = 0; i < kf->n; i++)
        if (kf->key[i] == (key & ~COOP_OBJ_KEYED) && !kf->actor[i] && (!kf->name[i] || !strcmp(kf->name[i], nm)) && !coop_is_copy(a)) kf->actor[i] = a;   // 31 bits sent (a copy made where the thing first stood has its key: taken for it, it was deleted and made again in turn)
}
// Keys found here, kept while their actor still has that name: the scan of every actor runs only for new keys, and
// an object once moved here is no longer where its key says.
static struct { uint32_t key, gen; uint64_t actor; char name[48]; float pos[3], q[4], rep[3]; int last, from, rep_from, changed, rest; } key_found[128];   // (rep..changed: key_reported)
static int key_is(int k, uint64_t a) { return a && key_found[k].actor == a && key_found[k].gen == act_id(a); }
static uint64_t key_cached(uint32_t key, const char *name) {
    for (int i = 0; i < 128; i++)
        if (key_found[i].actor && key_found[i].key == key) {
            char nm[48];
            int32_t st = 0;
            if (coop_rd(key_found[i].actor + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 && key_is(i, key_found[i].actor) &&
                !strcmp(coop_actor_name(key_found[i].actor, nm, sizeof nm), key_found[i].name) && !strcmp(nm, name))
                return key_found[i].actor;
            key_found[i].actor = 0;
        }
    return 0;
}
// The rotation that takes rb to ra (ra * rb^T) as axis * angle, in w; 0 for none.
static void rot_delta(const float *ra, const float *rb, float w[3]) {
    float d[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) d[i * 3 + j] = ra[i * 3 + 0] * rb[j * 3 + 0] + ra[i * 3 + 1] * rb[j * 3 + 1] + ra[i * 3 + 2] * rb[j * 3 + 2];
    float ca = (d[0] + d[4] + d[8] - 1) * 0.5f;
    ca = ca > 1 ? 1 : ca < -1 ? -1 : ca;
    float ang = acosf(ca), sa = sinf(ang);
    w[0] = w[1] = w[2] = 0;
    if (ang > 1e-4f && sa > 1e-4f) {
        float f = ang / (2 * sa);
        w[0] = (d[7] - d[5]) * f, w[1] = (d[2] - d[6]) * f, w[2] = (d[3] - d[1]) * f;
    }
}
// A placed object another player moves goes where they have it: by speed, so what stands on it is carried smoothly
// (teleported every tick, a Link standing on it jiggled heavily, the tester's autobuild test, 2026-11-05): the speed
// from the last place sent to this one, plus a fifth of a second's worth of the gap to where it is; teleported
// (COOP_FORCE_MATRIX) when it is more than 0.5 m off or has no physics body.
static void force_to(Cpu *c, uint64_t a, const float pos[3], const float q[4]) {
    static struct { uint64_t actor; float pos[3], rot[9]; int64_t us; } last[128];
    float p[3], ar[9], r[9];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, ar, 36)) return;
    if (fuse_busy(a)) return;   // (fused to an item here, or being fused: this game's own placed one, while another player moved it)
    // far from every player (coop_far.c): not moved, the game's own (a placed object is never deleted for it)
    if (coop_far_from_players(p)) {
        static int said;
        if (said++ < 20) rt_log("coop: far: a placed object (%llx) is %.0f m from every player: not moved", (unsigned long long)a, coop_far_nearest(p));
        return;
    }
    quat_mat(q, r);
    int k = 0, free = -1;
    int64_t now = frame_step_world_us();
    // (an entry not used for 1 s is free again: kept for good, after 128 objects new ones took each other's places
    // and were teleported each time instead of moved by speed; code review, 2026-11-06)
    for (; k < 128 && last[k].actor != a; k++) if (free < 0 && (!last[k].actor || now - last[k].us > 1000000)) free = k;
    if (k == 128) k = free >= 0 ? free : (int)((a >> 4) & 127), last[k].actor = a, last[k].us = 0;
    if (last[k].us == now) return;   // the tick runs twice at one world time: once a frame
    float dt = last[k].us ? (float)(now - last[k].us) / 1e6f : 0;
    float dx = p[0] - pos[0], dy = p[1] - pos[1], dz = p[2] - pos[2];
    uint64_t phys = coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
    uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
    if (!body || dx * dx + dy * dy + dz * dz > 0.25f || dt <= 0 || dt > 0.5f) {
        if (dx * dx + dy * dy + dz * dz >= 4e-4f || !body) {
            _Alignas(16) float m[12];
            for (int row = 0; row < 3; row++) {
                for (int j = 0; j < 3; j++) m[row * 4 + j] = r[row * 3 + j];
                m[row * 4 + 3] = pos[row];
            }
            coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, a, (uint64_t)(uintptr_t)m, 0, 0);
            // (an object at rest runs no update, where ForceSetMatrix takes: its body and place set at once too; a
            // rock part held at another's report stayed 12 m off, the sync audit, 2026-11-06)
            if (body && dx * dx + dy * dy + dz * dz > 0.09f) {
                coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, body, (uint64_t)(uintptr_t)m, 0, 0);
                memcpy((void *)(uintptr_t)(a + COOP_ACTOR_POS), pos, 12);
            }
        }
    } else {
        float wf[3], wc[3];
        rot_delta(r, last[k].rot, wf), rot_delta(r, ar, wc);
        _Alignas(16) float v[4] = {(pos[0] - last[k].pos[0]) / dt - dx * 5, (pos[1] - last[k].pos[1]) / dt - dy * 5,
                                   (pos[2] - last[k].pos[2]) / dt - dz * 5, 0};
        _Alignas(16) float w[4] = {wf[0] / dt + wc[0] * 5, wf[1] / dt + wc[1] * 5, wf[2] / dt + wc[2] * 5, 0};
        coop_guest_call(c, MOD_MAIN_BASE + 0x567750, body, (uint64_t)(uintptr_t)v, 0, 0);   // SetLinearVelocity
        coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)w, 0, 0);   // SetAngularVelocity
    }
    memcpy(last[k].pos, pos, 12), memcpy(last[k].rot, r, 36), last[k].us = now;
}
static void props_hold(Cpu *c);
static int key_yields(uint64_t a, int theirs, int from);
static int part_or_followed(uint64_t a) {
    int coop_ctn_part(uint64_t a), coop_ctn_follows(uint64_t a);
    return coop_ent_is(a) || coop_ctn_part(a) || coop_ctn_follows(a);
}
static int my_report(uint64_t a) {   // this game sends a as moved
    for (int e = 0; e < PROPS_N; e++) if (prop_is(e, a)) return props[e].touched && !props[e].made;
    return 0;
}
// ---- destroyed placed objects. A bomb arrow broke a wall in one game and not in the other (a play session,
// 2026-11-05): a placed object going away was not synced. Every 10 ticks this game notes the placed objects (by key)
// within 20 m of its Link; one that goes away (state 7..11, same name) is told to the other games (an OBJS packet with
// header word 3: each entry's id is COOP_OBJ_KEYED | key, with its name), which set theirs off the same way: its life
// taken when it has one (it breaks with its own effect), else deleted. More than 4 going in one scan is an area
// going away (a fast travel, a save load): not told. Objects this game set off for another's notice are not told
// back. Links, people, animals, enemies, arrows, chests and the like are left out (prop_skip), and copies.
static struct { uint64_t actor; uint32_t key, gen; char name[48]; int seen; uint64_t wa; uint8_t worn, wrt, ws, stand; float pos[3]; } dwatch[512];   // (stand: a tree that is cut to a stump, "A tree's cut")
// What an enemy wears (coop_enemy_copy.c coop_enemy_worn_list, "What an enemy wears, gone by a blow"): noted at each scan
// with its enemy's identity and slot, by which its going is told (header word 5) instead of by this game's world key.
// The counts are logged with each one told or taken.
static struct { uint64_t obj, ha; uint8_t rt, slot; } worn_now[256];
static int worn_now_n;
static uint32_t worn_sent, worn_matched, worn_unmatched, worn_left, worn_with_enemy, worn_unlinked;   // (left: out of its slot alive; with_enemy: gone with its enemy)
static void worn_note(int i, uint64_t a) {
    dwatch[i].worn = 0;
    for (int k = 0; k < worn_now_n; k++)
        if (worn_now[k].obj == a) { dwatch[i].worn = 1, dwatch[i].wa = worn_now[k].ha, dwatch[i].wrt = worn_now[k].rt, dwatch[i].ws = worn_now[k].slot; return; }
}

#define TARGET_WATCH_M 120.0f
static _Atomic uint32_t n_target_told, n_target_near, n_target_keydead;   // (Korok balloons and targets told as broken: destroy_watch; set off here
                                                       // by the nearest of the name, its key not found here: destroy_receive)
// A Korok balloon or target on a pinwheel or a rail moves, and one made at run time is known by its name and the place each game
// first saw it (coop_world.c actor_key; a placed one by its placement), so the two games' keys differ for it. A told break whose
// key is not here sets off the nearest live one of that name within TARGET_NEAR_M of the told place instead, one not
// already set off: a pinwheel's balloons are told apart by place, not by which one, so each told break takes one here and
// the Korok's count of them holds.
#define TARGET_NEAR_M 8.0f
typedef struct { const char *name; float p[3], best; uint64_t actor; } TargetNear;
// ---- A tree's cut (the lead, 2026-11-25: "a tree one player cuts should fall or show as a stump in both games") ---------
// A standing tree's Lumbered component (tree_lumber) makes its stump and its trunk itself, asleep, at its place: when a
// giant asks it to get ready to be pulled up, or when a blow has hurt it [read: main+0x1baf714, asked by its update
// main+0xe2b5ac in its state 1]. In its state 2 it waits until both are there and wakes them (main+0x1baf93c), in its
// state 3 it lets the tree's death go on, and that death ends in the delete request main+0x63baa8 with reason 0, the
// component in its state 8 [read; facts/engine.md 4.5 and 5]. A low tree (type 3) has no pieces and dies. Until 2026-11-29 the game where a tree went looked for the pieces at its place a second after it had
// seen it going, and left out those that stood there before as an older cut's. The pieces are always there before, so
// none was ever found: a Hinox's tree, its stump made 4.7 s before, went out as a plain destroy with no pieces
// (the tester's Hinox play), and the other game took its life, which leaves a tree standing.
// Now the delete request itself is where it is read (coop_players_tree_delete, by coop_life.c): the component is whole
// then, its state says whether this is a cut or an area going away (1: not cut), its links say which actors its pieces
// are, and its pull request whether the trunk is an enemy's (the message 0x63830000: the enemy then has the trunk made
// into what it holds, which the equipment sync carries). The tick tells the tree at once (OBJS kind 3, COOP_OBJ_CUT) with
// its stump after it (COOP_OBJ_CUTPIECE), from anywhere loaded here. The trunk that falls is taken as this game's made
// object (coop_enemy_loot_letgo): one trunk, shown in the other games as any made thing, so what is cut from it is left
// once. A low tree is told as a plain destroy. The other game finds its tree by its key, or else the live one of its
// name nearest the place within 2 m, deletes it and makes the stump there by name; a tree this game cut already makes
// nothing. The stumps made so are kept out of the object mirror (prop_fn). A tree that goes without having been cut is
// not told. Counted: cuts told, applied, made pieces, not found, not cut.
// ---- A tree felled anywhere (the lead, 2026-11-25) ----
// dwatch notes placed objects within 20 m of this Link, so a tree felled farther away was never told: a thunderstorm
// strike in one game felled a tree 38 m from the Links (move-tour-findings.md b7). The delete request is seen wherever
// the tree is loaded. Each other game takes it live when its sender's Link is within 40 m (destroy_apply), otherwise
// from the gone log when the tree stands within GLOG_REACH_M of its Link (glog_tick). A whole tree beyond 20 m is still
// noted in twatch: more than 4 of them going in one scan is an area going away, for the struck objects below.
// twatch is keyed by actor in an open-addressed table (linear probing, a power of two in size, at most half full): a
// dense forest lists hundreds of far trees each scan, and a linear search took up to a million compares every 10 ticks
// on the game thread (the lead's review). A removed entry is a tombstone (TW_DEAD) until the table is rebuilt (more
// than a quarter tombstones). An entry is live when its actor is above TW_DEAD.
static struct { uint32_t key; int at; } dsent[32];   // (destroy_watch: told already; an actor going away was seen twice, or in both watches)
static int dsent_n;
#define TWATCH_N 2048
#define TWATCH_LIVE 1024
#define TW_DEAD 1ull
static struct { uint64_t actor, struck_ns; uint32_t key, gen; char name[48]; int seen; } twatch[TWATCH_N];   // (struck_ns: when this game's enemy last struck it, 0 a far tree)
static int tw_live, tw_dead;
static _Atomic uint32_t n_tw_noted, n_tw_full, n_tw_streamed, n_tw_rehash;
static uint32_t tw_home(uint64_t a) { return (uint32_t)(((a >> 4) * 0x9E3779B97F4A7C15ull) >> 53) & (TWATCH_N - 1); }   // (11 bits)
static void tw_clear(void) { memset(twatch, 0, sizeof twatch), tw_live = 0, tw_dead = 0; }
static void tw_del(int i) {
    if (twatch[i].actor <= TW_DEAD) return;
    twatch[i].actor = TW_DEAD, tw_live--, tw_dead++;
}
static void tw_put(uint64_t a, uint32_t gen, uint32_t key, const char *nm, int seen, uint64_t struck_ns) {   // (a new one: the caller knows it is absent and there is room)
    uint32_t i = tw_home(a);
    while (twatch[i].actor > TW_DEAD) i = (i + 1) & (TWATCH_N - 1);
    if (twatch[i].actor == TW_DEAD) tw_dead--;
    twatch[i].actor = a, twatch[i].gen = gen, twatch[i].key = key, twatch[i].seen = seen, twatch[i].struck_ns = struck_ns;
    snprintf(twatch[i].name, sizeof twatch[i].name, "%s", nm);
    tw_live++;
}
static void tw_rehash(void) {
    static struct { uint64_t actor, struck_ns; uint32_t key, gen; char name[48]; int seen; } old[TWATCH_N];
    memcpy(old, twatch, sizeof old);
    tw_clear();
    for (int i = 0; i < TWATCH_N; i++) if (old[i].actor > TW_DEAD) tw_put(old[i].actor, old[i].gen, old[i].key, old[i].name, old[i].seen, old[i].struck_ns);
    atomic_fetch_add(&n_tw_rehash, 1);
}
// struck_ns: 0 for a far tree (noted by its distance), else when this game's enemy struck a placed breakable
static void twatch_note(uint64_t a, const char *nm, uint32_t key, int now, uint64_t struck_ns) {
    if (a <= TW_DEAD) return;
    uint32_t i = tw_home(a);
    for (int n = 0; n < TWATCH_N && twatch[i].actor; n++, i = (i + 1) & (TWATCH_N - 1))   // (to the first empty slot: past tombstones)
        if (twatch[i].actor == a) {
            if (twatch[i].gen != act_id(a)) twatch[i].gen = act_id(a), twatch[i].key = key & ~COOP_OBJ_KEYED, twatch[i].struck_ns = 0, snprintf(twatch[i].name, sizeof twatch[i].name, "%s", nm);   // (another in its memory)
            twatch[i].seen = now; if (struck_ns) twatch[i].struck_ns = struck_ns; return;
        }
    if (tw_live >= TWATCH_LIVE) { atomic_fetch_add(&n_tw_full, 1); return; }
    if (tw_dead > TWATCH_N / 4) tw_rehash();
    tw_put(a, act_id(a), key & ~COOP_OBJ_KEYED, nm, now, struck_ns);
    atomic_fetch_add(&n_tw_noted, 1);
}
// ---- A placed object this game's enemy breaks (the lead, 2026-11-25) ----
// Since an enemy's copy no longer breaks placed objects in its own game (coop_contact.c contacts_filter, "A copy's
// blow"), the game whose enemy breaks one tells it from anywhere it is loaded, by the trees' rule: contacts_filter
// (the hit update's thread) hands each placed actor that the enemy sync does not know, struck by an enemy this game
// decides for or by what one holds, to this ring. The tick notes it in twatch with the blow's time. Its going (state
// 7..11) within 10 s of the blow is a break by that blow and is told as a destroy (OBJS kind 3; the gone log takes
// it). An area going away (more than 4 far ones going in one scan) tells none. A break within 20 m of this Link is
// dwatch's, as before, and the told-already list keeps it to one notice. Counted.
// The ring keeps the blow's time, taken where the blow is seen: the ring is drained only at destroy_watch's scan
// (every 10th tick), and an object a blow breaks at once is going (state 7..11) by then. It is told at the drain when
// its blow is fresh, as the lead's review of 36dad3037 asked (the drain took only standing ones, and such a break was
// never told). The breakables (coop_obj_breakable) are what the copy's blow is refused on (coop_contact.c), and what
// this path tells: nothing else's break is refused in a copy's game, so nothing else needs telling.
#define TW_STRUCK_N 32
static PlatMutex tw_struck_lk = PLAT_MUTEX_INIT;
static struct { uint64_t a, ns; } tw_struck_in[TW_STRUCK_N];
static int tw_struck_n;
static _Atomic uint32_t n_tw_struck, n_tw_struck_lost, n_tw_struck_told, n_tw_struck_late, n_tw_struck_at_once;
void coop_players_struck_by_mine(uint64_t a) {   // (any thread: the hit update's)
    uint64_t now = plat_now_ns();
    plat_mutex_lock(&tw_struck_lk);
    int dup = -1;
    for (int i = 0; i < tw_struck_n && dup < 0; i++) if (tw_struck_in[i].a == a) dup = i;
    if (dup >= 0) tw_struck_in[dup].ns = now;
    else if (tw_struck_n < TW_STRUCK_N) tw_struck_in[tw_struck_n].a = a, tw_struck_in[tw_struck_n++].ns = now;
    else atomic_fetch_add(&n_tw_struck_lost, 1);
    plat_mutex_unlock(&tw_struck_lk);
}
// A placed object that breaks under a blow and that destroy_watch tells: a tree, a crate (Kibako*), a barrel (any name
// with Barrel: Barrel, BarrelBomb*, DgnObj_*Barrel*), an ore deposit (Obj_Mineral*), a breakable boulder
// (Obj_RockBroken*). The families were read from the RomFS's actor packs; none falls under deny_name, deny_prefix or
// prop_skip's fixed names, so each passes destroy_apply and glog_name_ok on arrival. Not a switch, crystal, door, Korok
// target or NPC: a copy's blow on those is kept, as before (the lead's review of d655a261d).
static int tree_whole(const char *nm);   // (below, "A tree's cut")
int coop_obj_breakable(const char *nm) {
    return nm && (tree_whole(nm) || !strncmp(nm, "Kibako", 6) || strstr(nm, "Barrel") || !strncmp(nm, "Obj_Mineral", 11) || !strncmp(nm, "Obj_RockBroken", 14));
}
// (one struck object's break, told: into gone, with dsent and its count; o filled by the caller)
static void struck_told(const CoopObj *o, const float *p) {
    dsent[dsent_n % 32].key = o->id & ~COOP_OBJ_KEYED, dsent[dsent_n % 32].at = dtick, dsent_n++;
    uint32_t n = atomic_fetch_add(&n_tw_struck_told, 1) + 1;
    if (n <= 40 || n % 50 == 0)
        rt_log("coop: %s (key %08x) broken by this game's enemy, %.0f m from this Link: the others are told (%u told, %u of them gone at the drain, %u gone over 10 s after the blow, %u struck, %u lost: the ring full)",
               o->name, o->id & ~COOP_OBJ_KEYED, sqrtf((o->pos[0] - p[0]) * (o->pos[0] - p[0]) + (o->pos[1] - p[1]) * (o->pos[1] - p[1]) + (o->pos[2] - p[2]) * (o->pos[2] - p[2])),
               n, atomic_load(&n_tw_struck_at_once), atomic_load(&n_tw_struck_late), atomic_load(&n_tw_struck), atomic_load(&n_tw_struck_lost));
}
// (trees deleted here by a cut notice: their pieces are made, each name once, near the tree's place; valid 0 an empty
// entry, so no key matches one before any cut)
static struct { uint32_t key; int tick; uint8_t valid, made; char name[48]; float pos[3]; } cut_ok[16];
static int cut_ok_at;   // (the next slot: one ring for destroy_apply's cuts and the gone log's, glog_tick)
static struct { uint64_t a; uint32_t no; } cut_made[32];  // (the pieces made here, each its actor and id: not this game's made objects)
static _Atomic uint32_t n_cut_told, n_cut_pieces_told, n_cut_trunks, n_cut_not, n_cut_lost, n_cut_applied, n_cut_near, n_cut_missing, n_cut_pieces_made, n_cut_pieces_failed;
static int tree_whole(const char *nm) { return !strncmp(nm, "Obj_Tree", 8) && !strstr(nm, "_Stump") && !strstr(nm, "_Trunk"); }
static int cut_piece_made(uint64_t a) { for (int i = 0; i < 32; i++) if (a && cut_made[i].a == a && cut_made[i].no == act_id(a)) return 1; return 0; }
static void m33_to_q(const float m[9], float q[4]) {   // (rows: m[0..2] the first; read back by q_to_m33, the same layout)
    float t = m[0] + m[4] + m[8];
    if (t > 0) { float s = sqrtf(t + 1.0f) * 2; q[3] = 0.25f * s, q[0] = (m[7] - m[5]) / s, q[1] = (m[2] - m[6]) / s, q[2] = (m[3] - m[1]) / s; }
    else if (m[0] > m[4] && m[0] > m[8]) { float s = sqrtf(1.0f + m[0] - m[4] - m[8]) * 2; q[3] = (m[7] - m[5]) / s, q[0] = 0.25f * s, q[1] = (m[1] + m[3]) / s, q[2] = (m[2] + m[6]) / s; }
    else if (m[4] > m[8]) { float s = sqrtf(1.0f + m[4] - m[0] - m[8]) * 2; q[3] = (m[2] - m[6]) / s, q[0] = (m[1] + m[3]) / s, q[1] = 0.25f * s, q[2] = (m[5] + m[7]) / s; }
    else { float s = sqrtf(1.0f + m[8] - m[0] - m[4]) * 2; q[3] = (m[3] - m[1]) / s, q[0] = (m[2] + m[6]) / s, q[1] = (m[5] + m[7]) / s, q[2] = 0.25f * s; }
}
static void q_to_m33(const float q[4], float m[9]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = 1 - 2 * (y * y + z * z), m[1] = 2 * (x * y - z * w), m[2] = 2 * (x * z + y * w);
    m[3] = 2 * (x * y + z * w), m[4] = 1 - 2 * (x * x + z * z), m[5] = 2 * (y * z - x * w);
    m[6] = 2 * (x * z - y * w), m[7] = 2 * (y * z + x * w), m[8] = 1 - 2 * (x * x + y * y);
}
// An actor's Lumbered component: the entry of its component table with that class's vtable, 0 none; the entry's place is
// the same for every actor, so it is looked for once.
#define LUMBER_VT (MOD_MAIN_BASE + 0x3676238)
static uint64_t tree_lumber(uint64_t a) {
    static _Atomic int at = -1;
    uint64_t t[0x520 / 8], k = coop_rd_ptr(a + 0x228);
    int i = atomic_load_explicit(&at, memory_order_relaxed);
    if (!k) return 0;
    if (i >= 0) {
        uint64_t l = coop_rd_ptr(k + (uint64_t)i * 8);
        return l && coop_rd_ptr(l) == LUMBER_VT ? l : 0;
    }
    if (!coop_rd(k, t, sizeof t)) return 0;
    for (i = 0; i < 0x520 / 8; i++)
        if (t[i] > 0x10000 && !(t[i] & 7) && coop_rd_ptr(t[i]) == LUMBER_VT) { atomic_store(&at, i); return t[i]; }
    return 0;
}
// Its type (its parameter's LumberedType: 0 a standing tree, 1 a trunk, 2 a stump, 3 a low tree), -1 not read. A
// parameter that does not state it has its parent's (main+0x1ab18dc walks up the same way).
static int tree_type(uint64_t lumber) {
    uint64_t p = coop_rd_ptr(coop_rd_ptr(lumber + 0x50) + 0x150);
    for (int i = 0; p && i < 8; i++) {
        uint8_t own = 0;
        int32_t ty = 0;
        uint32_t no = 0, want = 0;
        if (!coop_rd(p + 0x9a, &own, 1) || !coop_rd(p + 0x90, &ty, 4) || !coop_rd(p + 0x20, &want, 4)) return -1;
        uint64_t up = (own & 1) || !coop_rd_ptr(p + 0x10) ? 0 : coop_rd_ptr(p + 0x18);
        uint64_t par = up && coop_rd(up + 0xc, &no, 4) && no == want ? coop_rd_ptr(up) : 0;
        if (!par) return ty >= 0 && ty <= 4 ? ty : -1;
        p = par;
    }
    return -1;
}
static uint32_t act_no(uint64_t a) { uint32_t g = 0; return a && coop_rd(a + 0x10, &g, 4) ? g : 0; }
static int tree_stands(uint64_t a) {   // a tree that is cut to a stump: standing, with pieces of its own
    uint64_t l = tree_lumber(a);
    uint32_t n = 0;
    return l && tree_type(l) == 0 && coop_rd(l + 0x20, &n, 4) && n > 0;
}
// What went here by another game's word (a placed thing, a made object's copy), its actor and id: the other game's drop
// is the one that stays (coop_enemy_loot.c), and a low tree that dies of it is not told back.
static struct { _Atomic uint64_t a; _Atomic uint32_t no; int from; uint64_t tag; } setoff[64];
static _Atomic unsigned setoff_n;
static int so_from;         // (game thread) the player whose word is being applied, 0 not known
static uint64_t so_tag;     // ... and what it names, the same in every game that applies it
static void setoff_put(uint64_t a) {
    unsigned k = atomic_fetch_add(&setoff_n, 1) % 64;
    atomic_store(&setoff[k].a, 0);
    setoff[k].from = so_from, setoff[k].tag = so_tag;
    atomic_store(&setoff[k].no, act_no(a)), atomic_store_explicit(&setoff[k].a, a, memory_order_release);
}
int coop_players_set_off_here(uint64_t a) {   // (any thread)
    uint32_t no = act_no(a);
    for (int i = 0; no && i < 64; i++)
        if (atomic_load_explicit(&setoff[i].a, memory_order_acquire) == a && atomic_load_explicit(&setoff[i].no, memory_order_relaxed) == no) return 1;
    return 0;
}
// (coop_enemy_loot.c) on whose word it was set off, and its name in every game it was (0 neither known).
int coop_players_set_off_by(uint64_t a, uint64_t *tag) {
    uint32_t no = act_no(a);
    *tag = 0;
    for (int i = 0; no && i < 64; i++)
        if (atomic_load_explicit(&setoff[i].a, memory_order_acquire) == a && atomic_load_explicit(&setoff[i].no, memory_order_relaxed) == no) { *tag = setoff[i].tag; return setoff[i].from; }
    return 0;
}
// ---- A thing taken away here on another game's word --------------------------------------------------------------------
// The map's record of a placed thing (P = [actor+0x370]) decides whether the map makes it again [read: facts/engine.md
// 4.6]: the streamer (main+0x5945f0, main+0x5f0cf0, main+0x2b04654) makes none whose P+0x98 has a bit of 0xa48681, and
// bits 0, 7 and 9 are among them. A delete with reason 0, the game's own destroy, sets 7 and 9; reason 3, the far unload,
// clears 9 and sets neither, so the map made the thing again at once (the tester's Hinox trees, 2026-11-30: the owner's
// record 1008b2d1 with no actor, the other game's 5008b050 with a new tree on its stump). So a placed thing another game
// destroyed, cut, fused or took goes with reason 0.
// - Three paths look past 7 and 9 (main+0x2b046f0, main+0x2b04838, and the list in main+0x65b710); the first two stop at
//   bit 0, the dead mark main+0x195321c puts there as a thing dies whose death's row says so (IsSetRespawnFlagToFalse of its
//   class's DeathReasonProcedures: true for what is picked up, broken, burned or blown up by the common table, false for
//   the AlwaysRespawn and RespawnDungeonObject ones) [read: ResidentCommon, main+0x1b4f390]. The third clears bit 0 itself.
//   So what goes here is given bit 0 by its own class's row for the same end (picked up, or its life taken; flag 0: no save
//   written), and a whole tree always, whose owner's has it.
// - An area made again (a travel, a save load) reads its records anew. A thing with a saved flag stays gone: nearly every
//   weapon and item (coop_gamedata.c shares the flag, unless its reset type is 0x50, each player's own). One without
//   stands again, in single play too: 31096 of the map's 31314 trees, both Hinox trees among them [read: GameDataList].
// - A thing made at run time has no record: reason 3, as before. Reason 0 takes its fused material, what it holds and its
//   linked children with it, the last by a death that drops (main+0xd183c0, main+0x1b6d8fc, main+0x1b1f650) [read];
//   the callers do that themselves where they want it. A placed thing the entity sync runs goes as the others (until
//   2026-11-30 with 3: the map made it again, and where this game ran it the unload offered it on); where this game runs it,
//   its going is told by the entity sync as the destroy it is (coop_ent_id.c EV_DELETE).
// - The tree hook (coop_players_tree_delete) tells a reason-0 delete of a cut tree to the others: set_off is put first, so
//   this one is never told again. A thing's drops come from its death, or from a node of its AI, never from its delete [read; the
//   drop main+0x1c78060's callers, up: main+0x1b4cad0, 1b4cfac, 1b50c0c and five nodes: callers.py].
#define PLACE_DEAD 0x195321c   // placementSetDead(actor, write the save)
// What became of it: its record is looked at each tick for five seconds. A "pg" row in check.jsonl as it is asked, one a
// second later and one at five seconds ("gone", "stands", "again": another actor on the record, "unloaded": the record is
// another's now), for this game's own destroys too, so once_check.py sees the thing go in each game, or not. With `ask`,
// one that still stands is asked again each second, five times: a lane of its lock can refuse the request (engine.md 4.1).
#define GONEW_N 64
static struct { uint64_t a, place, hash; uint32_t no; int tick, said, tries; uint8_t used, ask; char name[48], why[16]; float pos[3]; } gonew[GONEW_N];
static int gonew_at;
static _Atomic uint32_t n_gone_asked, n_gone_ok, n_gone_again, n_gone_stands, n_gone_unloaded;
static int gone_state(int i, uint32_t *rec, uint64_t *occ) {   // 0 gone, 1 stands, 2 another on its record, 3 the record is another's
    uint64_t h = 0, o = 0;
    int32_t st = 0;
    *rec = 0, *occ = 0;
    int here = act_no(gonew[i].a) == gonew[i].no && coop_rd(gonew[i].a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6;
    if (!gonew[i].place || !coop_rd(gonew[i].place + 0x88, &h, 8) || h != gonew[i].hash || !coop_rd(gonew[i].place + 0x98, rec, 4)) return here ? 1 : 3;
    coop_rd(gonew[i].place + 0x20, &o, 8), *occ = o &= ~3ull;   // (the actor on the record, its two low bits flags)
    if (here) return 1;
    return o > 0x10000 && !(o == gonew[i].a && act_no(o) == gonew[i].no) && coop_rd(o + COOP_ACTOR_STATE, &st, 4) && st < 7 ? 2 : 0;
}
static void gone_row(int i, const char *state, int answer, uint32_t rec, uint64_t occ) {
    void coop_census_placed(const char *name, uint64_t hash, const float p[3], const char *why, const char *state, int answer, uint32_t rec, uint64_t occ, float after);   // coop_check.c
    coop_census_placed(gonew[i].name, gonew[i].hash, gonew[i].pos, gonew[i].why, state, answer, rec, occ, (float)(prop_tick - gonew[i].tick) / 60.0f);
}
static void gone_watch(uint64_t a, uint32_t no, uint64_t place, uint64_t hash, const char *name, const float pos[3], const char *why, int ask) {
    if (!hash) return;
    int i = -1;
    for (int k = 0; k < GONEW_N && i < 0; k++) if (gonew[k].used && gonew[k].hash == hash && gonew[k].no == no) i = k;
    if (i < 0) for (int k = 0; k < GONEW_N && i < 0; k++) if (!gonew[k].used) i = k;
    if (i < 0) i = gonew_at++ % GONEW_N;
    memset(&gonew[i], 0, sizeof gonew[i]);
    gonew[i].a = a, gonew[i].no = no, gonew[i].place = place, gonew[i].hash = hash, gonew[i].tick = prop_tick, gonew[i].ask = (uint8_t)ask, gonew[i].used = 1;
    snprintf(gonew[i].name, sizeof gonew[i].name, "%s", name), snprintf(gonew[i].why, sizeof gonew[i].why, "%s", why), memcpy(gonew[i].pos, pos, 12);
    uint32_t rec;
    uint64_t occ;
    gone_state(i, &rec, &occ);
    gone_row(i, "asked", -1, rec, occ);
}
// A delete with reason 0 asks each child's own death, kind 16, where it has one (component +0x118, main+0x1b1f650: the count at
// +0x30, the links at [+0x38], 0x28 each), and a death that is a kill marks its placement dead and, where that has a saved
// flag, writes this player's save (main+0x1b4f390). Not on another game's word: its death controller's bit 1 (+0x2c, main+0x1b4f348:
// the kill is recorded already) is set first. The actor itself dies no death here, so nothing of its own is recorded.
// The bit is the child's for that delete alone: one refused takes it back at once, and a child that lives two seconds after one
// that was taken (the other code paths let it go: it outlives what it hung on) gets it back, its own later death recorded.
#define GONE_KIDS 64
static struct { uint64_t ch, dc; uint32_t no; int tick; } gone_kid[GONE_KIDS];   // (tick -1: its delete's answer is not known)
static int gone_kid_at;
static void gone_kid_back(int i) {
    uint64_t ch = gone_kid[i].ch;
    int32_t st = 0;
    uint16_t w = 0;
    if (act_no(ch) == gone_kid[i].no && coop_rd(ch + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 && coop_rd_ptr(coop_rd_ptr(ch + 0x228) + 0x1c8) == gone_kid[i].dc &&
        coop_rd(gone_kid[i].dc + 0x2c, &w, 2) && (w & 2)) {
        static int said;
        if (said++ < 20) rt_log("coop: gone: a child %llx lives on (its delete %s): its kill is recorded again", (unsigned long long)ch, gone_kid[i].tick < 0 ? "was refused" : "was taken 2 s ago");
        w &= (uint16_t)~2u, mem_guest_write(gone_kid[i].dc + 0x2c, &w, 2);
    }
    gone_kid[i].ch = 0;
}
static void gone_kids_answer(int took, int now) {
    for (int i = 0; i < GONE_KIDS; i++) {
        if (!gone_kid[i].ch || gone_kid[i].tick >= 0) continue;
        if (took) gone_kid[i].tick = now;
        else gone_kid_back(i);
    }
}
static void gone_kids_tick(int now) { for (int i = 0; i < GONE_KIDS; i++) if (gone_kid[i].ch && gone_kid[i].tick >= 0 && now - gone_kid[i].tick >= 120) gone_kid_back(i); }
static void gone_children(uint64_t a, const char *nm) {
    uint64_t comp = coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x118), list = comp ? coop_rd_ptr(comp + 0x38) : 0;
    int32_t n = 0;
    if (!list || !coop_rd(comp + 0x30, &n, 4)) return;
    for (int i = 0; i < n && i < 64; i++) {
        uint64_t hold = coop_rd_ptr(list + 0x28ull * (uint64_t)i + 8), ch = hold ? coop_rd_ptr(hold + 0x40) : 0;
        uint32_t id = 0, hid = 1, pf = 0;
        uint16_t w = 0;
        if (!ch || !coop_rd(list + 0x28ull * (uint64_t)i + 0x10, &id, 4) || !coop_rd(hold + 0x48, &hid, 4) || id != hid) continue;
        uint64_t dc = coop_rd_ptr(coop_rd_ptr(ch + 0x228) + 0x1c8), rec = coop_rd_ptr(ch + 0x370);
        if (!dc || !coop_rd(dc + 0x2c, &w, 2)) continue;
        if (!(w & 2)) {
            int k = gone_kid_at++ % GONE_KIDS;
            if (gone_kid[k].ch) gone_kid_back(k);
            gone_kid[k].ch = ch, gone_kid[k].dc = dc, gone_kid[k].no = act_no(ch), gone_kid[k].tick = -1;
            w |= 2, mem_guest_write(dc + 0x2c, &w, 2);
        }
        if (rec) coop_rd(rec + 0x14, &pf, 4);
        static int said;
        char cn[48];
        if (said++ < 20) rt_log("coop: gone: %s's child %s goes with it, its kill not recorded%s", nm, coop_actor_name(ch, cn, sizeof cn), pf & 0x28 ? " (its placement has a saved flag)" : "");
    }
}
// 1: the game marks a's placement dead at that end (a kind of facts/engine.md 5): the row of its class's table, as RequestDeath
// main+0x1b4b738 takes it (the table [[D+0x78]+0x150], D = [comps+0x1c8]; the row's name the kind's, the column "Data"), and the
// row's IsSetRespawnFlagToFalse (main+0x1b260e0 finds the byte through its parents).
#define ROW_OF 0x1b4d1a0
#define ROW_DEAD 0x1b260e0
#define KIND_NAMES 0x366f8b0
#define COLUMN_DATA 0x2bfaf12
static int gone_marks_dead(Cpu *c, uint64_t a, int kind) {
    uint64_t D = coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x1c8), h = D ? coop_rd_ptr(D + 0x78) : 0, tab = h ? coop_rd_ptr(h + 0x150) : 0;
    uint64_t row_name = coop_rd_ptr(MOD_MAIN_BASE + KIND_NAMES + 8ull * (uint64_t)kind), col = MOD_MAIN_BASE + COLUMN_DATA;
    uint8_t b = 0;
    if (!tab || !row_name) return 0;
    uint64_t row = coop_guest_call(c, MOD_MAIN_BASE + ROW_OF, tab, (uint64_t)(uintptr_t)&row_name, (uint64_t)(uintptr_t)&col, 0);
    uint64_t p = row > 0x10000 ? coop_guest_call(c, MOD_MAIN_BASE + ROW_DEAD, row, 0, 0, 0) : 0;
    return p > 0x10000 && coop_rd(p, &b, 1) && b;
}
static int gone_request(Cpu *c, uint64_t a, const char *nm, const char *why) {
    setoff_put(a);
    gone_children(a, nm);
    int took = !strcmp(why, "taken") || !strncmp(why, "fused", 5) || !strcmp(why, "drop") || !strcmp(why, "copy");
    int dead = tree_whole(nm) || !strncmp(why, "fused", 5) || gone_marks_dead(c, a, took ? 7 : 16);   // (what is fused, the attachment marks itself, whatever its class: main+0x473ac0)
    if (dead) coop_guest_call(c, MOD_MAIN_BASE + PLACE_DEAD, a, 0, 0, 0);
    static int said_dead;
    if (said_dead++ < 40) rt_log("coop: gone: %s (%s): its placement %s", nm, why, dead ? "marked dead, as its own death marks it" : "not marked dead: its death does not either");
    int r = (int)(coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, 0, 0, 0) & 1);
    gone_kids_answer(r, prop_tick);
    return r;
}
// (game thread) a goes here; `why` names it in the record. The request's answer (0: refused, or going already).
static int gone_delete(Cpu *c, uint64_t a, const char *why) {
    char nm[48];
    float p[3] = {0};
    uint64_t coop_actor_place_hash(uint64_t a), h = a ? coop_actor_place_hash(a) : 0;   // coop_world.c
    if (!h) return a ? (int)(coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0) & 1) : 0;
    coop_actor_name(a, nm, sizeof nm), coop_rd(a + COOP_ACTOR_POS, p, 12);
    dkilled_put(a);
    atomic_fetch_add(&n_gone_asked, 1);
    gone_watch(a, act_no(a), coop_rd_ptr(a + 0x370), h, nm, p, why, 1);
    return gone_request(c, a, nm, why);
}
int coop_players_gone_delete(Cpu *c, uint64_t a, const char *why) { return gone_delete(c, a, why); }   // (coop_enemy_carry.c)
static void trunk_tick(Cpu *c);   // ("Two players cutting one tree", below)
static void gone_tick(Cpu *c) {   // (once a tick, game thread)
    static const char *const what[4] = {"gone", "stands", "again", "unloaded"};
    gone_kids_tick(prop_tick);
    trunk_tick(c);
    for (int i = 0; i < GONEW_N; i++) {
        if (!gonew[i].used) continue;
        int dt = prop_tick - gonew[i].tick;
        if (dt < 1) continue;
        uint32_t rec;
        uint64_t occ;
        int s = gone_state(i, &rec, &occ), due = dt >= (gonew[i].said ? 300 : 60);
        if (s == 1 && gonew[i].ask && gonew[i].tries < 5) {   // (asked again each second, its verdict put off)
            if (dt >= 60 * (gonew[i].tries + 1)) {
                int r = gone_request(c, gonew[i].a, gonew[i].name, gonew[i].why);
                gonew[i].tries++, dkilled_put(gonew[i].a);
                gone_row(i, "asked again", r, rec, occ);
                rt_log("coop: gone: %s (%s) still stands %.1f s after its delete was asked: asked again (answer %d, record %08x)", gonew[i].name, gonew[i].why, dt / 60.0f, r, rec);
            }
            continue;
        }
        if (s < 2 && !due) continue;
        gone_row(i, what[s], -1, rec, occ);
        static int said;
        if (said++ < 400)
            rt_log("coop: gone: %s at %.1f %.1f %.1f (%s): %s %.1f s on (record %08x, on it %llx)", gonew[i].name, gonew[i].pos[0], gonew[i].pos[1], gonew[i].pos[2], gonew[i].why,
                   s == 0 ? "gone" : s == 1 ? "STILL STANDS" : s == 2 ? "MADE AGAIN by the map" : "its area unloaded", dt / 60.0f, rec, (unsigned long long)occ);
        if (s) atomic_fetch_add(s == 1 ? &n_gone_stands : s == 2 ? &n_gone_again : &n_gone_unloaded, 1);
        else if (!gonew[i].said) atomic_fetch_add(&n_gone_ok, 1);
        if (s >= 2 || dt >= 300) gonew[i].used = 0;
        gonew[i].said = 1;
    }
    static uint32_t said_n;
    uint32_t n = atomic_load(&n_gone_again) + atomic_load(&n_gone_stands);
    if (n != said_n) {
        said_n = n;
        rt_log("coop: gone: %u placed things asked away here; of these and this game's own %u gone a second on, %u made again, %u left standing, %u unloaded", atomic_load(&n_gone_asked),
               atomic_load(&n_gone_ok), atomic_load(&n_gone_again), atomic_load(&n_gone_stands), atomic_load(&n_gone_unloaded));
    }
}
// The trees cut here since the last tick (coop_players_tree_delete, on the tree's own thread; told by tree_tell).
#define FELLED_N 32
typedef struct { uint64_t a, stump, trunk, place, hash; uint32_t key, no, stump_no, trunk_no; uint8_t low, pulled, uncut; char name[48]; float pos[3], q[4]; } Felled;
static Felled felled[FELLED_N];
static int felled_n;
static PlatMutex felled_lk = PLAT_MUTEX_INIT;
// An actor's delete is asked (main+0x63baa8's entry, before it runs; any thread): a tree that was cut is kept for the
// tick. Only reason 0, a destroy; the others are an area going away (facts/engine.md 4.2).
// A tree that dies without having been cut (fire, a strike of lightning, a blast: its component in state 1 or 2, or it
// has no pieces) is kept too, as one without pieces: this delete is a death's when it returns to one of the death's own
// calls (main+0x1b4b8f4, 0x1b4be78, 0x1b4bf24, 0x1b4c17c, 0x1b4c2fc) or the death component says it is dying, with a kind
// (D = [comps+0x1c8], the word at +0x20, read as main+0xd183c0 reads it) [read; no record has one]. Any other delete of
// an uncut tree is not told: an Evermean's of its tree (main+0x24f49c0) is coop_enemy.c's.
static int tree_dies(uint64_t a, uint64_t ret) {
    uint64_t d = coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x1c8);
    uint32_t w = 0;
    return ret == 0x1b4b8f4 || ret == 0x1b4be78 || ret == 0x1b4bf24 || ret == 0x1b4c17c || ret == 0x1b4c2fc ||
           (d && coop_rd(d + 0x20, &w, 4) && (w & 0xc000) != 0x4000 && (w & 0xe) && (w & 1) && (w >> 4 & 0x1f) < 0x15);
}
void coop_players_tree_delete(uint64_t a, uint32_t reason, uint64_t ret) {
    char nm[48], pn[48];
    uint32_t coop_actor_world_key(uint64_t a);   // coop_world.c (the key coop_actors_all gives)
    int32_t st = 0, ls = 0;
    uint32_t n = 0, pm = 0, key;
    uint8_t pf = 0;
    float p[3], m[9];
    if (reason || a < 0x10000 || !tree_whole(coop_actor_name(a, nm, sizeof nm))) return;
    if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) return;   // (going already: the request does nothing)
    uint64_t l = tree_lumber(a), list;
    int ty = l ? tree_type(l) : -1, uncut;
    if (ty != 0 && ty != 3) return;
    if (coop_players_set_off_here(a)) return;   // (this code's own delete on another game's word: never told again)
    if (!coop_rd(l + 0x44, &ls, 4) || !coop_rd(l + 0x20, &n, 4)) return;
    uncut = (!ty && !n) || ls < (ty ? 2 : 3);   // (1: never cut; 2: its pieces not woken; one with none is never cut)
    if (uncut && !tree_dies(a, ret)) { atomic_fetch_add(&n_cut_not, 1); return; }
    if (!(key = coop_actor_world_key(a)) || !coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, m, 36)) return;
    coop_rd(l + 0x19dc, &pf, 1), coop_rd(l + 0x19e0, &pm, 4);
    list = coop_rd_ptr(l + 0x28);
    Felled f;
    memset(&f, 0, sizeof f);
    uint64_t coop_actor_place_hash(uint64_t a);   // coop_world.c
    f.no = act_no(a), f.place = coop_rd_ptr(a + 0x370), f.hash = coop_actor_place_hash(a);
    f.a = a, f.key = key & ~COOP_OBJ_KEYED, f.low = ty == 3 || uncut, f.uncut = (uint8_t)uncut, f.pulled = !uncut && pf && pm == 0x63830000u;
    memcpy(f.name, nm, sizeof nm), memcpy(f.pos, p, 12), m33_to_q(m, f.q);
    size_t tl = strlen(nm);
    for (uint32_t i = 0; list && i < n && i < 4; i++) {   // (each 0x28: the name, the create's handle, its actor's link)
        uint64_t ref = coop_rd_ptr(list + i * 0x28 + 0x18), x = ref ? coop_rd_ptr(ref + 0x40) : 0;
        uint32_t lid = 0, rid = 0;
        if (!x || !coop_rd(list + i * 0x28 + 0x20, &lid, 4) || !coop_rd(ref + 0x48, &rid, 4) || lid != rid) continue;
        coop_actor_name(x, pn, sizeof pn);
        if (strncmp(pn, nm, tl)) continue;
        if (!strcmp(pn + tl, "_Stump")) f.stump = x, f.stump_no = act_no(x);
        else if (!strcmp(pn + tl, "_Trunk")) f.trunk = x, f.trunk_no = act_no(x);
    }
    plat_mutex_lock(&felled_lk);
    int dup = 0;
    for (int i = 0; i < felled_n; i++) dup |= felled[i].a == a;
    if (dup) ;
    else if (felled_n >= FELLED_N) atomic_fetch_add(&n_cut_lost, 1);
    else felled[felled_n++] = f;
    plat_mutex_unlock(&felled_lk);
}
#define CUTMK_N 6
static struct { _Alignas(16) uint8_t handle[0x40], link[0x40]; int state, frames; char name[48]; } cutmk[CUTMK_N];
static void cut_make(Cpu *c, const CoopObj *o) {
    int k = -1;
    for (int i = 0; i < CUTMK_N && k < 0; i++) if (!cutmk[i].state) k = i;
    float m[9];
    q_to_m33(o->q, m);
    if (k < 0 || !isfinite(o->pos[0]) || !isfinite(o->pos[1]) || !isfinite(o->pos[2])) { atomic_fetch_add(&n_cut_pieces_failed, 1); return; }
    memset(&cutmk[k], 0, sizeof cutmk[k]);
    if (!coop_request_create(c, o->name, o->pos, m, cutmk[k].handle)) { atomic_fetch_add(&n_cut_pieces_failed, 1); return; }
    cutmk[k].state = 1;
    snprintf(cutmk[k].name, sizeof cutmk[k].name, "%s", o->name);
}
static void cut_tick(Cpu *c) {   // (the pieces' creates: claimed when made, released when not made in 3 s)
    for (int k = 0; k < CUTMK_N; k++) {
        if (cutmk[k].state != 1) continue;
        int st = coop_handle_status(cutmk[k].handle);
        if (st == 3) {
            uint64_t ref = 0, a = coop_claim(c, cutmk[k].handle, cutmk[k].link, &ref);
            static int at;
            if (a) cut_made[at % 32].no = act_no(a), cut_made[at++ % 32].a = a, atomic_fetch_add(&n_cut_pieces_made, 1);
            else atomic_fetch_add(&n_cut_pieces_failed, 1), coop_handle_release(c, cutmk[k].handle);
            cutmk[k].state = 0;
        } else if (++cutmk[k].frames > 180) {
            coop_handle_release(c, cutmk[k].handle), cutmk[k].state = 0, atomic_fetch_add(&n_cut_pieces_failed, 1);
        }
    }
    static uint32_t said_at;
    uint32_t told = atomic_load(&n_cut_told), app = atomic_load(&n_cut_applied);
    if ((told || app) && told + app != said_at) {
        said_at = told + app;
        rt_log("coop: tree cut: %u cuts told (%u pieces), %u applied here (%u found by place, not key), %u not found; %u pieces made here, %u not made",
               told, atomic_load(&n_cut_pieces_told), app, atomic_load(&n_cut_near), atomic_load(&n_cut_missing), atomic_load(&n_cut_pieces_made), atomic_load(&n_cut_pieces_failed));
        rt_log("coop: tree cut: %u trunks taken as this game's made objects, %u trees' deletes asked uncut, %u cuts past the list",
               atomic_load(&n_cut_trunks), atomic_load(&n_cut_not), atomic_load(&n_cut_lost));
    }
}
static int dkilled_has(uint64_t a);
static void target_near_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    TargetNear *t = arg;
    float q[3];
    (void)key;
    if (strcmp(nm, t->name) || !coop_rd(a + COOP_ACTOR_POS, q, 12) || dkilled_has(a)) return;
    int coop_life_of(uint64_t a);
    if (coop_life_of(a) <= 0) return;
    float d2 = (q[0] - t->p[0]) * (q[0] - t->p[0]) + (q[1] - t->p[1]) * (q[1] - t->p[1]) + (q[2] - t->p[2]) * (q[2] - t->p[2]);
    if (d2 < t->best) t->best = d2, t->actor = a;
}
static void dwatch_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    const float *me = arg;
    float p[3];
    Slot *cs;
    int ck;
    int coop_contraption_made(uint64_t a);   // (a part made here from another player's record is theirs, not this game's)
    int coop_enemy_arrow_fruit(uint64_t a);   // (an enemy's arrow fruit is its enemy's in each game: coop_enemy_shot.c)
    int coop_actor_placed(uint64_t a);   // coop_world.c (a placed weapon of the name of one in a Link's hand is watched as any other is: gear_loose)
    if (coop_ent_is(a) || (prop_skip(nm) && !(gear_name(nm) && coop_actor_placed(a) && gear_loose(a, nm))) || is_beam(nm) || !strncmp(nm, "Parasail", 8) || copy_of(a, &cs, &ck) || coop_is_resident(a) || old_item(a) ||
        coop_contraption_made(a) || is_preview(a) || coop_enemy_arrow_fruit(a) || cut_piece_made(a) || fuse_busy(a) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    float d2 = (p[0] - me[0]) * (p[0] - me[0]) + (p[1] - me[1]) * (p[1] - me[1]) + (p[2] - me[2]) * (p[2] - me[2]);
    // (a Korok's balloon or target, FldObj_KorokTarget_A_01: a placed actor of its own, with a life and a death, mostly
    // shot from farther than 20 m: noted within TARGET_WATCH_M, so its break is told; docs/coop/puzzles-and-shrines.md
    // "E")
    if (d2 > 400 && tree_whole(nm)) { twatch_note(a, nm, key, dtick, 0); return; }   // ("A tree felled anywhere")
    if (d2 > 400 && !(!strncmp(nm, "FldObj_KorokTarget", 18) && d2 <= TARGET_WATCH_M * TARGET_WATCH_M)) return;
    for (int i = 0; i < 32; i++) if (my_arrows[i].actor == a && my_arrows[i].gen == act_id(a)) return;
    int free = -1;
    for (int i = 0; i < 512; i++) {
        if (dwatch[i].actor == a && dwatch[i].gen != act_id(a)) dwatch[i].actor = 0, free = i;   // (another in its memory: noted anew)
        if (dwatch[i].actor == a) { dwatch[i].seen = dtick, memcpy(dwatch[i].pos, p, 12); worn_note(i, a); return; }
        if (free < 0 && !dwatch[i].actor) free = i;
    }
    if (free < 0) return;
    dwatch[free].actor = a, dwatch[free].gen = act_id(a), dwatch[free].key = key & ~COOP_OBJ_KEYED, dwatch[free].seen = dtick, memcpy(dwatch[free].pos, p, 12);
    snprintf(dwatch[free].name, sizeof dwatch[free].name, "%s", nm);
    dwatch[free].stand = tree_whole(nm) && tree_stands(a);
    worn_note(free, a);
}
// A made object of this game's (a thing this Link held and let go: a thrown BombFruit, a bomb flower, a Chuchu jelly)
// that the game killed, by a death request or its death component (coop_life.c): it went off or broke, as a pick-up,
// which deletes it, never does. Every other game holds a copy of it (arrow_copies), which was let go when this game no
// longer listed it, so no blast happened there and an enemy another game runs took none of it (the lead, 2026-11-23:
// "make every blast go off in every game"). Told at once as a destroy notice by its number (no COOP_OBJ_KEYED), which
// sets the copy off there (made_died_apply). Not a fused arrow material: its copy goes off by arrow_copies already.
static PlatMutex mdied_lk = PLAT_MUTEX_INIT;
static CoopObj mdied[COOP_OBJS_PER_PACKET];
static int mdied_n;
static void fuse_off_seen(uint64_t a, uint32_t kind);   // ("A fused material going off", below)
// A placed source this Link's Fuse killed for its replacement (death kind 7, right as its links are set, so fused_by_me is
// true at the hook): destroy_watch sees it only at its scan each 10 ticks, if it is still there then, and the weapon's own
// link gives the replacement. Freed between two scans, nobody was told and the other game kept its bomb flower. Noted at
// the death itself; fuse_tick tells it, once (gaps-fuse's reading, 2026-11-30: main+0x1953184 from main+0x475ccc). Under mdied_lk.
static struct { uint64_t actor; uint32_t gen, key; char name[48]; } fdied[8];
static int fdied_n;
static void fuse_source_died(uint64_t a) {
    static struct { uint64_t actor; uint32_t gen; } seen[16];   // (the request's hook and the component's both come)
    static int seen_n;
    int coop_actor_placed(uint64_t a), coop_obj_made_here(uint64_t actor);
    uint32_t coop_actor_world_key(uint64_t a);   // coop_world.c
    if (!fused_by_me(a) || coop_obj_made_here(a) || !coop_actor_placed(a)) return;
    char nm[48];
    uint32_t key = coop_actor_world_key(a), gen = act_id(a);
    if (!key || !coop_actor_name(a, nm, sizeof nm)[0]) return;
    plat_mutex_lock(&mdied_lk);
    int dup = 0;
    for (int i = 0; i < 16; i++) dup |= seen[i].actor == a && seen[i].gen == gen;
    if (!dup && fdied_n < 8) {
        seen[seen_n % 16].actor = a, seen[seen_n++ % 16].gen = gen;
        fdied[fdied_n].actor = a, fdied[fdied_n].gen = gen, fdied[fdied_n].key = key;
        snprintf(fdied[fdied_n++].name, sizeof fdied[0].name, "%s", nm);
    }
    plat_mutex_unlock(&mdied_lk);
}
void coop_players_death_seen(uint64_t a, uint32_t kind) {   // (any thread: a death request's or a death component's hook)
    { void coop_star_death(uint64_t a, uint32_t kind); coop_star_death(a, kind); }   // coop_star.c
    if (!a) return;
    if (kind == 1 || kind == 8 || kind == 16) fuse_off_seen(a, kind);
    if (kind == 7) fuse_source_died(a);
    for (int e = 0; e < PROPS_N; e++) {
        if (props[e].actor != a || !props[e].made || !props[e].id || props[e].gen != act_id(a)) continue;
        if (fused_by_me(a)) {   // (this Link's Fuse ends it, its replacement is what is fused: a destroy notice would set the copies off)
            uint32_t n = atomic_fetch_add(&n_fuse_made_gone, 1) + 1;
            rt_log("coop: fuse: my made %s (number %u) fused here went away: no longer listed, so every other game's copy goes (%u so far; %u kept as the attachment)",
                   props[e].name, props[e].id, n, atomic_load(&n_fuse_made_att));
            return;
        }
        CoopObj o;
        memset(&o, 0, sizeof o);
        o.id = props[e].id;
        snprintf(o.name, sizeof o.name, "%s", props[e].name);
        if (!coop_rd(a + COOP_ACTOR_POS, o.pos, 12)) memcpy(o.pos, props[e].last, 12);
        static uint32_t told[32];   // (told already: a death request and its death component both come, the first
        static int told_n;          // test sent number 1 four times, and the other game made three more BombFruit)
        plat_mutex_lock(&mdied_lk);
        int dup = 0;
        for (int i = 0; i < 32; i++) dup |= told[i] == o.id;
        if (!dup && mdied_n < COOP_OBJS_PER_PACKET) mdied[mdied_n++] = o, told[told_n++ % 32] = o.id;
        plat_mutex_unlock(&mdied_lk);
        return;
    }
}
// ---- The session's destroys (late join and rejoin; the lead, 2026-11-25) ---------------------------------------------
// A placed object destroyed or a tree cut is told once (OBJS kind 3), and taken only by a game that has it loaded with
// its destroyer's Link within 40 m (destroy_apply). A player who joins late or comes back, or a game that had not loaded
// it then, kept it whole for good. So each game keeps a log of the session's destroys, its own and the others' (the
// key, name and place; a cut tree's pieces with their place and turn), up to GLOG_N (the oldest dropped, counted):
//   - stamped with the enemy sync's life number (a Blood Moon steps it and brings the world's objects back): an entry
//     of an older life is dropped;
//   - sent whole to a player in the enemy sync's burst (coop_enemy.c burst: a join, a return, a load), ENM_GONELOG;
//   - an entry not done here (heard of, or told while not loaded here) is applied when the object stands here: its
//     key and name, a standing actor (state 2 to 6) within GLOG_NEAR_M of the logged place, and none of the guards of
//     destroy_apply (a resident, a held or fused thing, what an enemy holds): its life taken or it is deleted, as a live
//     destroy is, so the game keeps it gone as it keeps its own; a tree is deleted and its logged pieces made;
//     what another player fused (COOP_OBJ_FUSED) is deleted, and never set off;
//   - the last event of one thing is the one kept (glog_add_locked);
//   - an entry done here whose object stands here again (by key, name and place, alive, GLOG_BACK_NS after) came back
//     by the game's own rule and is dropped, so no later joiner is told it.
// What another game sends is checked here (README rule 7): its sender, its life number, the counts within the bytes,
// each place and turn finite, a name of the object mirror's kinds (not deny_name, not prop_skip), a cut naming a whole
// tree and its pieces that tree's _Stump or _Trunk within 4 m, a fuse never with a cut and only of what a Fuse can take
// (glog_fused_ok). Counted on a line every 30 s.
// The accepted risk: a heard entry is applied to an object within GLOG_REACH_M of this Link on its sender's word alone,
// where a live destroy needs the sender's Link within 40 m of the object (destroy_apply, near_sender): a late joiner's
// game cannot check where another Link was when it broke a thing. What bounds it: only a name a live destroy could
// have sent (glog_name_ok: what dwatch_fn notes, no Npc, Enemy_, Animal_ or other kind deny_name or prop_skip
// refuses, no beam, no paraglider), never an actor the entity sync runs (coop_ent_is: a thing with a life of its own;
// a breakable's life is the destroy's own), and at most GLOG_PER_SENDER new entries from one sender in a life, counted.
#define GLOG_N 512
#define GLOG_PER_SENDER 600
#define GLOG_NEAR_M 2.0f
#define GLOG_REACH_M 150.0f
#define GLOG_BACK_NS 30000000000ull
#define GLOG_MSG_N 8   // (one message: COOP_CTR_PAYLOAD)
_Static_assert(8 + GLOG_MSG_N * sizeof(CoopObj) <= COOP_CTR_PAYLOAD, "a gone log message fits one reliable message");
typedef struct { CoopObj o, pc[2]; uint8_t used, npc, here, back; uint32_t life, seq; uint64_t done_ns; } GLog;   // back: done here, and stands again by the game's own rule: not sent, not done, and no catch-up's word is taken on it
static GLog glog[GLOG_N];
static PlatMutex glog_lk = PLAT_MUTEX_INIT;
static uint32_t glog_seq;
static _Atomic uint32_t n_gl_own, n_gl_took, n_gl_pending, n_gl_heard, n_gl_applied, n_gl_cut_applied, n_gl_back, n_gl_old, n_gl_moon,
    n_gl_refused, n_gl_guard, n_gl_sent, n_gl_msgs_sent, n_gl_inbox_full, n_gl_capped, n_gl_dropped, n_gl_msgs_dropped, n_gl_ent;
static uint32_t glog_from_n[COOP_MAX_PLAYERS + 1], glog_from_life;   // (under glog_lk: new entries each sender added in this life)
static int obj_finite(const CoopObj *o) {
    for (int k = 0; k < 3; k++) if (!isfinite(o->pos[k])) return 0;
    for (int k = 0; k < 4; k++) if (!isfinite(o->q[k])) return 0;
    return 1;
}
// (an entry: the object, done here or not; pieces of a cut tree added by glog_piece. Under glog_lk, on the co-op tick:
// only a name of the object mirror's kinds, a finite place, and a cut naming a whole tree)
static int deny_name(const char *nm);
static int prop_skip(const char *nm);
static int tree_whole(const char *nm);
static int glog_piece_ok(const CoopObj *t, const CoopObj *p);
static int is_beam(const char *nm);
// (a name a live destroy could have sent: dwatch_fn notes no prop_skip or deny_name kind, no beam, no paraglider;
// a cut names a whole tree)
static int glog_name_ok(const CoopObj *o) {
    // (what was fused: never with a cut, nor a tree. Its name is a gear's or a fused material's from that moment on, so
    // these two rules of prop_skip are left out for it, and nothing else. A peer's word picks this, so what the mark then
    // takes is held to the thing itself, glog_fused_ok)
    if (o->flags & COOP_OBJ_FUSED && (o->flags & COOP_OBJ_CUT || tree_whole(o->name))) return 0;
    return o->name[0] && !deny_name(o->name) && !(o->flags & COOP_OBJ_FUSED ? prop_skip_fixed(o->name) : prop_skip(o->name)) && !is_beam(o->name) && strncmp(o->name, "Parasail", 8) &&
           (!(o->flags & COOP_OBJ_CUT) || tree_whole(o->name));
}
// Whether the thing a is one a Fuse can take: it has the attachment component (facts/player.md 9), and one of a name that
// only the mark lets through (gear_name, fused_name) is the map's, so no Link's, stand-in's or enemy's thing goes by it.
static int glog_fused_ok(uint64_t a, const char *nm) {
    int coop_actor_placed(uint64_t a);   // coop_world.c
    return att_comp(a) && (!prop_skip(nm) || coop_actor_placed(a));
}
// from: 0 for this game's own (a destroy here, or a notice taken), else the catch-up's sender, held to GLOG_PER_SENDER
// new entries in a life. live: told now, not heard in a catch-up, which says no more than what is known already. What
// happened to one thing last is what stays: an entry not done here takes the newer event (a fuse, a cut, a destroy), and
// one done here over GLOG_BACK_NS ago, whose thing had come back, is a new one. Within that time it is the same going,
// told by both games, and stays as it is.
static void glog_add_locked(const CoopObj *o, int here, int from, int live) {
    if (!(o->id & COOP_OBJ_KEYED) || !o->name[0] || !strncmp(o->name, "FldObj_KorokTarget", 18)) return;   // (a Korok target's key moves with it)
    if (!obj_finite(o) || !glog_name_ok(o)) { atomic_fetch_add(&n_gl_refused, 1); return; }
    if (coop_korok_piece(o->name, o->pos)) return;   // (a Korok's puzzle: what broke of it comes back by the game's own rule: coop_korok.c)
    uint32_t life = en_life_no();
    if (glog_from_life != life) glog_from_life = life, memset(glog_from_n, 0, sizeof glog_from_n);
    GLog *g = NULL, *old = NULL;
    for (int i = 0; i < GLOG_N; i++) {
        if (glog[i].used && glog[i].o.id == o->id && !strcmp(glog[i].o.name, o->name)) { g = &glog[i]; break; }
        if (!glog[i].used) { if (!old || old->used) old = &glog[i]; }
        else if (!old || (old->used && glog[i].seq < old->seq)) old = &glog[i];
    }
    if (g && g->life == life && g->back && !live) return;   // (another game's log has it as gone yet: it came back here since, and is not felled again)
    int fresh = !g || g->life != life || g->back;   // (one heard again in a new life is a new entry: the world came back between)
    if (fresh && from >= 1 && from <= COOP_MAX_PLAYERS && glog_from_n[from] >= GLOG_PER_SENDER) { atomic_fetch_add(&n_gl_capped, 1); return; }
    if (fresh && from >= 1 && from <= COOP_MAX_PLAYERS) glog_from_n[from]++;
    if (!g) {
        if (old->used) atomic_fetch_add(&n_gl_old, 1);
        g = old;
    }
    // (COOP_OBJ_FUSED: fused away, not destroyed. Where it stands it is deleted, never set off, so a barrel does not go off
    // and a crate leaves nothing)
    uint8_t fl = (uint8_t)(o->flags & (COOP_OBJ_CUT | COOP_OBJ_FUSED));
    if (!fresh && live && (g->here ? plat_now_ns() - g->done_ns > GLOG_BACK_NS : g->o.flags != fl)) fresh = 1;
    if (fresh) {
        memset(g, 0, sizeof *g);
        g->used = 1, g->o = *o, g->o.flags = fl, g->o.life = 0;   // (how it was cut is the live notice's alone)
    }
    g->life = life, g->seq = ++glog_seq;
    if (here && !g->here) g->here = 1, g->done_ns = plat_now_ns();
}
static void glog_add_as(const CoopObj *o, int here, int from, int live) {
    plat_mutex_lock(&glog_lk);
    glog_add_locked(o, here, from, live);
    plat_mutex_unlock(&glog_lk);
}
static void glog_add(const CoopObj *o, int here, int from) { glog_add_as(o, here, from, 1); }
static void glog_piece(const CoopObj *pc) {   // (a cut tree's piece, to its tree's entry: once each name)
    plat_mutex_lock(&glog_lk);
    for (int i = 0; i < GLOG_N; i++) {
        GLog *g = &glog[i];
        if (!g->used || g->o.id != pc->id || !(g->o.flags & COOP_OBJ_CUT) || g->npc >= 2) continue;
        if (g->npc == 1 && !strcmp(g->pc[0].name, pc->name)) break;
        if (!glog_piece_ok(&g->o, pc)) { atomic_fetch_add(&n_gl_refused, 1); break; }   // (its tree's _Stump or _Trunk, within 4 m)
        g->pc[g->npc] = *pc, g->pc[g->npc].flags = COOP_OBJ_CUTPIECE, g->npc++;
        break;
    }
    plat_mutex_unlock(&glog_lk);
}
// (a piece checked against its tree: that tree's _Stump or _Trunk, within 4 m of it)
static int tree_whole(const char *nm);
static int glog_piece_ok(const CoopObj *t, const CoopObj *p) {
    size_t tl = strlen(t->name);
    float d2 = 0;
    for (int k = 0; k < 3; k++) d2 += (p->pos[k] - t->pos[k]) * (p->pos[k] - t->pos[k]);
    return obj_finite(p) && !strncmp(p->name, t->name, tl) && (!strcmp(p->name + tl, "_Stump") || !strcmp(p->name + tl, "_Trunk")) && d2 <= 16.0f;
}
// The burst's part (coop_enemy.c burst, phase 0): every entry of this life, GLOG_MSG_N records to a message, a cut tree
// with its pieces in one message after it. Message: u32 life number, u8 sender's number, u8 records, u16 0; records.
// A message the queue has no room for is dropped whole and counted (en_send drops past OUT_N): a tree and its pieces go
// in one message, so no piece goes without its tree.
void coop_gone_burst(int id) {
    static uint8_t buf[8 + GLOG_MSG_N * sizeof(CoopObj)];
    static GLog snap[GLOG_N];
    int ns = 0;
    uint32_t life = en_life_no();
    plat_mutex_lock(&glog_lk);
    for (int i = 0; i < GLOG_N; i++) if (glog[i].used && glog[i].life == life && !glog[i].back) snap[ns++] = glog[i];
    plat_mutex_unlock(&glog_lk);
    int n = 0, ne = 0, msgs = 0, sent = 0, dropped = 0, mdropped = 0;   // (ne: the entries, trees and other objects, in the message)
    for (int i = 0; i <= ns; i++) {
        int need = i < ns ? 1 + (snap[i].o.flags & COOP_OBJ_CUT ? snap[i].npc : 0) : 0;
        if (n && (i == ns || n + need > GLOG_MSG_N)) {
            uint8_t hd[8] = {0};
            memcpy(hd, &life, 4), hd[4] = (uint8_t)coop_net_id(), hd[5] = (uint8_t)n;
            memcpy(buf, hd, 8);
            if (en_out_room_of(id) < 1) dropped += ne, mdropped++;
            else en_send(id, ENM_GONELOG, buf, 8 + n * (int)sizeof(CoopObj)), sent += ne, msgs++;
            n = 0, ne = 0;
        }
        if (i == ns) break;
        memcpy(buf + 8 + n * sizeof(CoopObj), &snap[i].o, sizeof(CoopObj)), n++, ne++;
        for (int k = 0; k < need - 1; k++) memcpy(buf + 8 + n * sizeof(CoopObj), &snap[i].pc[k], sizeof(CoopObj)), n++;
    }
    atomic_fetch_add(&n_gl_sent, (uint32_t)sent), atomic_fetch_add(&n_gl_msgs_sent, (uint32_t)msgs);
    atomic_fetch_add(&n_gl_dropped, (uint32_t)dropped), atomic_fetch_add(&n_gl_msgs_dropped, (uint32_t)mdropped);
    if (ns) rt_log("coop: gone log: %d destroys of this life sent to player %d (%d messages), %d dropped (%d messages: its queue full)", sent, id, msgs, dropped, mdropped);
}
// Heard (en_fx_msg, the net thread): the sender, the life number and the size checked here; each record in the inbox,
// checked against the names on the tick (glog_tick).
#define GLOG_IN_N 1024
static struct { CoopObj o; uint8_t from; } glog_in[GLOG_IN_N];
static int glog_in_n;
int coop_gone_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_GONELOG) return 0;
    uint32_t life;
    if (m->len < 8 || m->from_id < 1 || m->from_id > COOP_MAX_PLAYERS || m->from_id == coop_net_id()) { atomic_fetch_add(&n_gl_refused, 1); return 1; }
    memcpy(&life, m->d, 4);
    int n = m->d[5];
    if (m->d[4] != m->from_id || n < 1 || n > GLOG_MSG_N || m->len != 8 + n * (int)sizeof(CoopObj)) { atomic_fetch_add(&n_gl_refused, 1); return 1; }
    if (life != en_life_no()) { atomic_fetch_add(&n_gl_moon, (uint32_t)n); return 1; }   // (another life's: the world is back there or here)
    plat_mutex_lock(&glog_lk);
    for (int i = 0; i < n; i++) {
        if (glog_in_n >= GLOG_IN_N) { atomic_fetch_add(&n_gl_inbox_full, (uint32_t)(n - i)); break; }
        memcpy(&glog_in[glog_in_n].o, m->d + 8 + i * sizeof(CoopObj), sizeof(CoopObj));
        glog_in[glog_in_n].o.name[sizeof glog_in[0].o.name - 1] = 0, glog_in[glog_in_n++].from = (uint8_t)m->from_id;
    }
    plat_mutex_unlock(&glog_lk);
    return 1;
}
int coop_obj_name_sent(const char *nm) { return !prop_skip(nm); }   // a made object of this name is sent to the others (coop_enemy_loot.c "A drop once")
static struct { uint64_t a; uint32_t no; int tick; } lowfell[16];   // (trees whose life another game's word took: lowfell_tick)
static unsigned lowfell_n;
static int placed_guard(uint64_t a);                       // (below, destroy_apply's guards)
static void placed_set_off(Cpu *c, uint64_t a);
static void cut_make(Cpu *c, const CoopObj *o);
static int deny_name(const char *nm);
static int prop_skip(const char *nm);
static void glog_tick(Cpu *c, uint64_t me) {   // (the co-op tick)
    static int tick;
    static uint64_t said_ns;
    {   // the inbox: each record checked by name, then logged as not done here
        static struct { CoopObj o; uint8_t from; } in[GLOG_IN_N];
        int nin;
        plat_mutex_lock(&glog_lk);
        nin = glog_in_n, memcpy(in, glog_in, (size_t)nin * sizeof in[0]), glog_in_n = 0;
        plat_mutex_unlock(&glog_lk);
        for (int i = 0; i < nin; i++) {
            CoopObj *o = &in[i].o;
            if (o->flags & COOP_OBJ_CUTPIECE) {   // (a piece: right after its tree in the same message)
                if (i > 0 && (in[i - 1].o.flags & COOP_OBJ_CUT) && in[i - 1].o.id == o->id && in[i - 1].from == in[i].from && glog_piece_ok(&in[i - 1].o, o)) glog_piece(o);   // (to its tree's entry: none when the tree was refused or capped)
                else if (i > 1 && (in[i - 2].o.flags & COOP_OBJ_CUT) && in[i - 2].o.id == o->id && in[i - 2].from == in[i].from && glog_piece_ok(&in[i - 2].o, o)) glog_piece(o);
                else atomic_fetch_add(&n_gl_refused, 1);
                continue;
            }
            if (!(o->id & COOP_OBJ_KEYED) || !obj_finite(o) || !glog_name_ok(o) || (o->flags & ~(COOP_OBJ_CUT | COOP_OBJ_FUSED))) { atomic_fetch_add(&n_gl_refused, 1); continue; }
            atomic_fetch_add(&n_gl_heard, 1);
            glog_add_as(o, 0, in[i].from, 0);
        }
    }
    if (++tick % 30) return;
    float mp[3];
    if (!me || !coop_rd(me + COOP_ACTOR_POS, mp, 12)) return;
    // the entries within reach of this Link: not done here (to apply), or done here a while ago (come back?)
    // (the ones not done here first, then the done-here ones past GLOG_BACK_NS in what room is left; each pass starts
    // where the last scan's stopped, so neither kind starves the other or itself: the reviewer of a97b75f7a)
    static GLog near[64];
    static int near_i[64];
    static int start[2];
    int nn = 0;
    uint32_t life = en_life_no(), pend = 0;
    uint64_t now = plat_now_ns();
    plat_mutex_lock(&glog_lk);
    for (int i = 0; i < GLOG_N; i++) {
        GLog *g = &glog[i];
        if (!g->used) continue;
        if (g->life < life) { g->used = 0; atomic_fetch_add(&n_gl_moon, 1); continue; }   // (a Blood Moon since: the world is back)
        pend += g->life == life && !g->here && !g->back;
    }
    for (int pass = 0; pass < 2; pass++) {
        int last = -1;
        for (int j = 0; j < GLOG_N && nn < 64; j++) {
            int i = (start[pass] + j) % GLOG_N;
            GLog *g = &glog[i];
            if (!g->used || g->life != life || g->back || g->here != pass || (pass && now - g->done_ns < GLOG_BACK_NS)) continue;
            float d2 = 0;
            for (int k = 0; k < 3; k++) d2 += (g->o.pos[k] - mp[k]) * (g->o.pos[k] - mp[k]);
            if (d2 > GLOG_REACH_M * GLOG_REACH_M) continue;
            near[nn] = *g, near_i[nn++] = i, last = i;
        }
        start[pass] = nn >= 64 && last >= 0 ? (last + 1) % GLOG_N : 0;
    }
    plat_mutex_unlock(&glog_lk);
    atomic_store(&n_gl_pending, pend);
    if (nn) {
        static KeyFind kf;
        memset(&kf, 0, sizeof kf);
        for (int i = 0; i < nn; i++) kf.key[i] = near[i].o.id & ~COOP_OBJ_KEYED, kf.name[i] = near[i].o.name;
        kf.n = nn;
        void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg);   // coop_world.c
        coop_actors_all(keyfind_fn, &kf);
        for (int i = 0; i < nn; i++) {
            uint64_t a = kf.actor[i];
            int32_t st = 0;
            float p[3];
            if (!a || dkilled_has(a) || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(a + COOP_ACTOR_POS, p, 12)) continue;
            float d2 = 0;
            for (int k = 0; k < 3; k++) d2 += (p[k] - near[i].o.pos[k]) * (p[k] - near[i].o.pos[k]);
            // (a placed one is that very thing by its key, wherever each game has it: one that was moved and then destroyed stands at
            // its old place here. And its key moved with it before 2026-12-01)
            int coop_actor_placed(uint64_t a);   // coop_world.c
            if (d2 > GLOG_NEAR_M * GLOG_NEAR_M && !coop_actor_placed(a)) continue;
            GLog *g = &near[i];
            int drop = 0, done = 0;
            if (g->here) {   // (done here, and standing again: back by the game's own rule)
                int coop_life_of(uint64_t a);
                if (coop_life_of(a) != 0) drop = 2, atomic_fetch_add(&n_gl_back, 1);
            } else if (coop_ent_is(a)) {   // (an actor the entity sync runs: a thing with a life of its own, never a live destroy's)
                drop = 1, atomic_fetch_add(&n_gl_ent, 1);
            } else if (placed_guard(a) || coop_korok_piece(g->o.name, g->o.pos)) {
                drop = 1, atomic_fetch_add(&n_gl_guard, 1);
            } else if (g->o.flags & COOP_OBJ_FUSED) {   // (deleted or left, whatever else it says: never set off, never cut)
                if (!glog_fused_ok(a, g->o.name) || fuse_busy(a) || in_my_gear(a)) drop = 1, atomic_fetch_add(&n_gl_guard, 1);
                else {
                    gone_delete(c, a, "fused, log");
                    dkilled_put(a);
                    done = 1, atomic_fetch_add(&n_gl_applied, 1);
                    rt_log("coop: gone log: %s (key %08x) fused in another game earlier: taken away here", g->o.name, g->o.id & ~COOP_OBJ_KEYED);
                }
            } else if (g->o.flags & COOP_OBJ_CUT) {
                gone_delete(c, a, "cut, log");
                {   // (recorded as destroy_apply's cut is, so a live notice's pieces of this cut are taken, and none made twice)
                    int ci = cut_ok_at++ % 16;
                    size_t tl = strlen(g->o.name);
                    cut_ok[ci].key = g->o.id & ~COOP_OBJ_KEYED, cut_ok[ci].tick = prop_tick, cut_ok[ci].valid = 1, cut_ok[ci].made = 0;
                    snprintf(cut_ok[ci].name, sizeof cut_ok[ci].name, "%s", g->o.name), memcpy(cut_ok[ci].pos, p, 12);
                    for (int k = 0; k < g->npc; k++) cut_ok[ci].made |= (uint8_t)(!strcmp(g->pc[k].name + tl, "_Stump") ? 1 : !strcmp(g->pc[k].name + tl, "_Trunk") ? 2 : 0);
                }
                for (int k = 0; k < g->npc; k++) cut_make(c, &g->pc[k]);
                done = 1, atomic_fetch_add(&n_gl_cut_applied, 1);
                rt_log("coop: gone log: %s (key %08x) cut in another game earlier: cut here, %d pieces made", g->o.name, g->o.id & ~COOP_OBJ_KEYED, g->npc);
            } else {
                placed_set_off(c, a);
                done = 1, atomic_fetch_add(&n_gl_applied, 1);
                rt_log("coop: gone log: %s (key %08x) destroyed in another game earlier: set off here", g->o.name, g->o.id & ~COOP_OBJ_KEYED);
            }
            plat_mutex_lock(&glog_lk);
            GLog *t = &glog[near_i[i]];
            if (t->used && t->o.id == g->o.id && !strcmp(t->o.name, g->o.name) && t->life == g->life && t->o.flags == g->o.flags) {
                if (drop == 2) t->back = 1;
                else if (drop) t->used = 0;
                else if (done) t->here = 1, t->done_ns = now;
            }
            plat_mutex_unlock(&glog_lk);
        }
    }
    if (now - said_ns > 30000000000ull && (n_gl_own || n_gl_heard || n_gl_took)) {
        said_ns = now;
        rt_log("coop: gone log: %u destroyed here, %u taken from a notice, %u heard in catch-ups (%u refused, %u of another life, %u past the inbox); %u applied, %u trees cut, %u not done here yet; %u back (dropped), %u guarded (dropped), %u entities (dropped), %u past a sender's cap, %u oldest dropped (log full); %u sent in %u messages, %u not sent (%u messages: a queue full)",
               atomic_load(&n_gl_own), atomic_load(&n_gl_took), atomic_load(&n_gl_heard), atomic_load(&n_gl_refused), atomic_load(&n_gl_moon), atomic_load(&n_gl_inbox_full),
               atomic_load(&n_gl_applied), atomic_load(&n_gl_cut_applied), atomic_load(&n_gl_pending), atomic_load(&n_gl_back), atomic_load(&n_gl_guard), atomic_load(&n_gl_ent),
               atomic_load(&n_gl_capped), atomic_load(&n_gl_old), atomic_load(&n_gl_sent), atomic_load(&n_gl_msgs_sent), atomic_load(&n_gl_dropped), atomic_load(&n_gl_msgs_dropped));
    }
}
static void destroy_watch(uint64_t me);
int coop_obj_made_here(uint64_t actor);   // (below)
static void fuse_tell(int i);             // ("A fused object", below)
// destroy_watch's time on the game thread (the lead's review of the far trees: a play shows the cost), once a minute:
// its scans (every 10th tick does the work), their time in all and the longest, and the far trees watched.
static void destroy_watch_timed(uint64_t me) {
    static uint64_t since, total, worst;
    static uint32_t calls;
    uint64_t t0 = plat_now_ns();
    destroy_watch(me);
    uint64_t d = plat_now_ns() - t0;
    total += d, calls++;
    if (d > worst) worst = d;
    if (!since) since = t0;
    if (t0 - since >= 60000000000ull) {
        rt_log("coop: destroy watch: %u calls in the last minute (one a tick, its scan every 10th), %.2f ms in all, %.3f ms the longest; far trees watched %d (%u not noted: full, %u table rebuilds)",
               calls, total / 1e6, worst / 1e6, tw_live, atomic_load(&n_tw_full), atomic_load(&n_tw_rehash));
        since = t0, total = 0, worst = 0, calls = 0;
    }
}
// Two players cutting one tree in the same moment: each game cut its own before the other's word came, each has a stump,
// and each took its trunk as its made object. The lower player number's trunk stays: the other game, told of a cut of a
// tree it cut itself within 5 s, deletes its own trunk, unless somebody holds it by then or another player has taken it over, and
// no other game lists it. A tree an enemy pulled up (the notice's life 1, nothing else reads it: tree_tell, net version 58) has its
// trunk in that enemy's hand, which nobody can give up: whatever the numbers, the trunk cut here goes. Either word can come first: a
// cut told before this game has told its own (the same tick's) is kept for the 5 s as well.
static struct { uint64_t a; uint32_t key, no; int tick; } my_trunks[16];
static int my_trunks_n;
static struct { uint32_t key; int tick, from, pulled; } cut_in[16];   // (cuts told of trees that do not stand here)
static int cut_in_n;
static void trunk_note(uint32_t key, int from, int pulled) { int k = cut_in_n++ % 16; cut_in[k].key = key, cut_in[k].tick = prop_tick, cut_in[k].from = from, cut_in[k].pulled = pulled; }
static void trunk_tick(Cpu *c) {   // (once a tick)
    uint64_t coop_enemy_hand_holder(uint64_t actor);   // coop_enemy_copy.c
    int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);
    for (int n = 0; n < 16; n++) {
        if (!cut_in[n].key || prop_tick - cut_in[n].tick > 300 || !(cut_in[n].pulled || cut_in[n].from < coop_net_id())) continue;
        for (int i = 0; i < 16; i++) {
            int32_t st = 0;
            int own = 0;
            uint32_t id = 0;
            uint64_t a = my_trunks[i].a;
            if (!a || my_trunks[i].key != cut_in[n].key || prop_tick - my_trunks[i].tick > 300) continue;
            my_trunks[i].a = 0;
            if (act_no(a) != my_trunks[i].no || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) continue;   // (gone, or cut on into its wood)
            int held = coop_held_here(a) || fuse_busy(a) || in_my_gear(a) || coop_enemy_hand_holder(a) != 0 || (coop_obj_ident(a, &own, &id) && own != coop_net_id());
            rt_log("coop: tree cut: player %d's game has the same tree (key %08x) %s in the same moment: this game's trunk %s", cut_in[n].from, cut_in[n].key,
                   cut_in[n].pulled ? "pulled up by an enemy" : "cut", held ? "stays, it is held" : "goes, theirs is the one");
            if (!held) coop_deleted_here(a), gone_delete(c, a, "trunk");
        }
    }
}
// ("A tree's cut") The trees cut here since the last tick: told at once, each with its stump, whatever the scan's own
// beat or quiet (a cut is no area going away); its trunk, unless an enemy pulled it up, is this game's made object.
static void tree_tell(uint64_t me) {
    static Felled f[FELLED_N];
    int n;
    plat_mutex_lock(&felled_lk);
    n = felled_n, memcpy(f, felled, sizeof f), felled_n = 0;
    plat_mutex_unlock(&felled_lk);
    float mp[3];
    if (!n || !coop_rd(me + COOP_ACTOR_POS, mp, 12)) return;
    for (int k = 0; k < n; k++) {
        Slot *cs;
        int ck, dup = 0, near = -1;
        float d = sqrtf((f[k].pos[0] - mp[0]) * (f[k].pos[0] - mp[0]) + (f[k].pos[1] - mp[1]) * (f[k].pos[1] - mp[1]) + (f[k].pos[2] - mp[2]) * (f[k].pos[2] - mp[2]));
        for (int i = 0; i < 512 && near < 0; i++) if (dwatch[i].actor == f[k].a) near = i;
        if (near >= 0) f[k].key = dwatch[near].key, dwatch[near].actor = 0;   // (the key it was noted by; told here, not by the watch)
        for (int i = 0; i < 32; i++) dup |= dsent[i].key == f[k].key && dtick - dsent[i].at < 120;
        if (dup || copy_of(f[k].a, &cs, &ck) || coop_ent_is(f[k].a)) continue;
        dsent[dsent_n % 32].key = f[k].key, dsent[dsent_n % 32].at = dtick, dsent_n++;
        CoopObj o[2];
        int no = 1, trunk = 0;
        int32_t st = 0;
        memset(o, 0, sizeof o);
        o[0].id = COOP_OBJ_KEYED | f[k].key, o[0].flags = f[k].low ? 0 : COOP_OBJ_CUT, o[0].life = !f[k].low && f[k].pulled;
        snprintf(o[0].name, sizeof o[0].name, "%s", f[k].name), memcpy(o[0].pos, f[k].pos, 12);
        if (!f[k].low && f[k].stump && act_no(f[k].stump) == f[k].stump_no && coop_rd(f[k].stump + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6) {
            float m[9];   // (its own place, else its tree's)
            o[1].id = o[0].id, o[1].flags = COOP_OBJ_CUTPIECE;
            coop_actor_name(f[k].stump, o[1].name, sizeof o[1].name);
            if (!coop_rd(f[k].stump + COOP_ACTOR_POS, o[1].pos, 12)) memcpy(o[1].pos, f[k].pos, 12);
            if (coop_rd(f[k].stump + COOP_ACTOR_ROT, m, 36)) m33_to_q(m, o[1].q);
            else memcpy(o[1].q, f[k].q, 16);
            no = 2;
        }
        if (!f[k].pulled && f[k].trunk && act_no(f[k].trunk) == f[k].trunk_no && coop_rd(f[k].trunk + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6) {
            int coop_enemy_loot_letgo(uint64_t w, const char *by, const float at[3], int thrown);   // coop_enemy_loot.c
            trunk = coop_enemy_loot_letgo(f[k].trunk, f[k].name, f[k].pos, 0) != 0;
            if (trunk) my_trunks[my_trunks_n % 16].a = f[k].trunk, my_trunks[my_trunks_n % 16].no = f[k].trunk_no, my_trunks[my_trunks_n % 16].key = f[k].key, my_trunks[my_trunks_n++ % 16].tick = prop_tick;
        }
        uint8_t pk[4 + sizeof o];
        uint16_t h[2] = {(uint16_t)no, 3};
        memcpy(pk, h, 4), memcpy(pk + 4, o, no * sizeof o[0]);
        coop_net_objs_send(pk, 4 + no * (int)sizeof o[0]);
        glog_add(&o[0], 1, 0), atomic_fetch_add(&n_gl_own, 1);   // ("The session's destroys": as done here, with its stump)
        if (no == 2) glog_piece(&o[1]);
        atomic_fetch_add(&n_cut_told, 1), atomic_fetch_add(&n_cut_pieces_told, (uint32_t)(no - 1)), atomic_fetch_add(&n_cut_trunks, (uint32_t)trunk);
        gone_watch(f[k].a, f[k].no, f[k].place, f[k].hash, f[k].name, f[k].pos, "cut here", 0);
        static int said;
        if (said++ < 200)
            rt_log("coop: tree cut: %s (key %08x) was %s here, %.0f m from this Link: the others are told, %s its stump; its trunk: %s", f[k].name, f[k].key,
                   f[k].uncut ? "destroyed uncut" : f[k].low ? "felled (a low tree)" : f[k].pulled ? "pulled up by an enemy" : "cut", d, no == 2 ? "with" : "without",
                   f[k].low ? "it has none" : f[k].pulled ? "in the enemy's hand" : trunk ? "this game's made object" : "none found, or noted already");
    }
}
// A crate, barrel, ore deposit or boulder whose death makes its drops here (coop_enemy_loot.c, main+0x1c78060): a break for
// sure, however far off and however many at once, which the watch cannot know (it tells none when more than four go in one
// scan, and none past 20 m but what this game's enemies struck). So it is told: both games' drops of one that went in both are
// then settled (coop_enemy_loot_yield), and it goes in the other game too.
#define BROKE_N 64
typedef struct { CoopObj o; uint64_t a, place, hash; uint32_t no; } Broke;
static Broke broke_in[BROKE_N];
static int broke_n;
static PlatMutex broke_lk = PLAT_MUTEX_INIT;
static _Atomic uint32_t n_broke, n_broke_lost;
void coop_players_broke(uint64_t a) {   // (any thread: the drop's)
    uint32_t coop_actor_world_key(uint64_t a);         // coop_world.c
    uint64_t coop_actor_place_hash(uint64_t a);        // coop_world.c
    Broke b;
    memset(&b, 0, sizeof b);
    uint32_t key;
    char nm[48];
    if (a < 0x10000 || !coop_obj_breakable(coop_actor_name(a, nm, sizeof nm)) || tree_whole(nm) || !(b.hash = coop_actor_place_hash(a)) || !(key = coop_actor_world_key(a)) ||
        coop_ent_is(a) || dkilled_has(a) || !coop_rd(a + COOP_ACTOR_POS, b.o.pos, 12) || !isfinite(b.o.pos[0])) return;
    b.o.id = COOP_OBJ_KEYED | (key & ~COOP_OBJ_KEYED), b.a = a, b.no = act_no(a), b.place = coop_rd_ptr(a + 0x370);
    snprintf(b.o.name, sizeof b.o.name, "%s", nm);
    plat_mutex_lock(&broke_lk);
    if (broke_n < BROKE_N) broke_in[broke_n++] = b;
    else atomic_fetch_add(&n_broke_lost, 1);
    plat_mutex_unlock(&broke_lk);
}
static void broke_tell(void) {   // (each tick, game thread)
    static Broke b[BROKE_N];
    plat_mutex_lock(&broke_lk);
    int n = broke_n;
    memcpy(b, broke_in, sizeof b[0] * (size_t)n), broke_n = 0;
    plat_mutex_unlock(&broke_lk);
    for (int i = 0; i < n;) {
        uint8_t pk[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
        uint16_t h[2] = {0, 3};
        for (; i < n && h[0] < COOP_OBJS_PER_PACKET; i++) {
            Slot *cs;
            int ck, dup = 0;
            uint32_t key = b[i].o.id & ~COOP_OBJ_KEYED;
            for (int k = 0; k < 32; k++) dup |= dsent[k].key == key && dsent[k].at && dtick - dsent[k].at < 120;
            if (dup || copy_of(b[i].a, &cs, &ck)) continue;
            dsent[dsent_n % 32].key = key, dsent[dsent_n % 32].at = dtick ? dtick : 1, dsent_n++;
            memcpy(pk + 4 + h[0]++ * sizeof(CoopObj), &b[i].o, sizeof(CoopObj));
            glog_add(&b[i].o, 1, 0), atomic_fetch_add(&n_gl_own, 1);
            gone_watch(b[i].a, b[i].no, b[i].place, b[i].hash, b[i].o.name, b[i].o.pos, "broke here", 0);
            uint32_t k = atomic_fetch_add(&n_broke, 1) + 1;
            if (k <= 40 || k % 50 == 0) rt_log("coop: %s (key %08x) broke here with its drops: the others are told (%u so far, %u lost)", b[i].o.name, key, k, atomic_load(&n_broke_lost));
        }
        memcpy(pk, h, 4);
        if (h[0]) coop_net_objs_send(pk, 4 + h[0] * (int)sizeof(CoopObj));
    }
}
static void destroy_watch(uint64_t me) {
    tree_tell(me);
    broke_tell();
    {   // (the made objects killed since the last tick: told at once, whatever the scan's own beat or quiet)
        CoopObj gone[COOP_OBJS_PER_PACKET];
        plat_mutex_lock(&mdied_lk);
        int ng = mdied_n;
        memcpy(gone, mdied, sizeof gone), mdied_n = 0;
        plat_mutex_unlock(&mdied_lk);
        if (ng) {
            uint8_t pk[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
            uint16_t h[2] = {(uint16_t)ng, 3};
            memcpy(pk, h, 4), memcpy(pk + 4, gone, ng * sizeof(CoopObj));
            coop_net_objs_send(pk, 4 + ng * (int)sizeof(CoopObj));
            for (int i = 0; i < ng; i++) rt_log("coop: my made %s (number %u) went off or broke here; the others are told", gone[i].name, gone[i].id);
        }
    }
    if (++dtick % 10) return;
    float p[3];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12)) return;
    // A save load or a warp unloads the area over several scans: when this Link's actor changes or it moves more than
    // 30 m between scans, what is noted is forgotten and nothing is told for 3 s.
    static uint64_t last_me;
    static float last_p[3];
    static int quiet_until;
    float jump = (p[0] - last_p[0]) * (p[0] - last_p[0]) + (p[1] - last_p[1]) * (p[1] - last_p[1]) + (p[2] - last_p[2]) * (p[2] - last_p[2]);
    if (me != last_me || jump > 30 * 30) {
        memset(dwatch, 0, sizeof dwatch), tw_clear();
        quiet_until = dtick + 180;
    }
    last_me = me, memcpy(last_p, p, 12);
    void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg);   // coop_world.c
    CoopObj gone[COOP_OBJS_PER_PACKET], gone_w[COOP_OBJS_PER_PACKET];
    struct { uint64_t a, place, hash; uint32_t no; } gw[COOP_OBJS_PER_PACKET] = {{0}};   // (of gone[]: watched once it is told, not when an area goes)
    int ng = 0, nw = 0, going = 0;
    for (int i = 0; i < 512; i++) {   // the ones noted before: still there?
        if (!dwatch[i].actor) continue;
        int32_t st = 0;
        char nm[48];
        int read = coop_rd(dwatch[i].actor + COOP_ACTOR_STATE, &st, 4);
        int same = read && dwatch[i].gen == act_id(dwatch[i].actor) && !strcmp(coop_actor_name(dwatch[i].actor, nm, sizeof nm), dwatch[i].name);
        if (same && st >= 2 && st <= 6) continue;
        if (same && st >= 7 && st <= 11) {
            going++;
            int ours = 0;
            if (!dwatch[i].worn && !coop_obj_made_here(dwatch[i].actor) && fused_by_me(dwatch[i].actor)) fuse_tell(i);   // (this Link's Fuse ends it: told as fused, not as destroyed)
            ours |= dkilled_has(dwatch[i].actor);
            for (int k = 0; k < 32; k++) ours |= dsent[k].key == dwatch[i].key && dtick - dsent[k].at < 120;
            if (!ours) dsent[dsent_n % 32].key = dwatch[i].key, dsent[dsent_n % 32].at = dtick, dsent_n++;
            int coop_enemy_worn_went(uint64_t ha, int rt, int slot, uint64_t obj);   // coop_enemy_copy.c
            int went = dwatch[i].worn ? coop_enemy_worn_went(dwatch[i].wa, dwatch[i].wrt, dwatch[i].ws, dwatch[i].actor) : -1;
            if (!ours && went == 0) ours = 1, worn_with_enemy++;   // (with its enemy's death or removal: not a worn object's destroy, nor a placed one's)
            // (told only when its enemy is alive and that slot still links it as it goes (went 1) [the lead's review of
            // 42a81b2f]. Out of its slot first (went 2: a drop, or the game unlinking it before its state reached 7, which
            // the read did not settle: the slot is an actor link set by main+0x1b0614, resolved by main+0x1afbe4 to none
            // from state 7) it is told as a loose object, as before, and counted, so a play log shows how many those were)
            if (!ours && went == 2) {
                worn_unlinked++;
                static int said;
                if (said++ < 40) rt_log("coop: worn: %s went out of slot %u of enemy %016llx (its link cleared first): told as a loose object (worn objects gone unlinked: %u)", dwatch[i].name, dwatch[i].ws, (unsigned long long)dwatch[i].wa, worn_unlinked);
                dwatch[i].worn = 0;
            }
            if (!ours && dwatch[i].worn && nw < COOP_OBJS_PER_PACKET) {   // (worn: by its enemy and slot; id 1 + slot, 0x100 made at
                CoopObj *o = &gone_w[nw++];                                // run time, the enemy's identity in q's first 8 bytes)
                memset(o, 0, sizeof *o);
                o->id = 1u + dwatch[i].ws | (dwatch[i].wrt ? 0x100u : 0);
                memcpy(o->q, &dwatch[i].wa, 8);
                snprintf(o->name, sizeof o->name, "%s", dwatch[i].name);
                coop_rd(dwatch[i].actor + COOP_ACTOR_POS, o->pos, 12);
            } else if (!ours && dwatch[i].stand) {   // ("A tree's cut": its delete request told a cut one; this one went uncut)
                static int said_uncut;
                if (said_uncut++ < 20) rt_log("coop: tree cut: %s (key %08x) went here without having been cut: not told", dwatch[i].name, dwatch[i].key);
            } else if (!ours && !dwatch[i].worn && ng < COOP_OBJS_PER_PACKET) {
                CoopObj *o = &gone[ng++];
                memset(o, 0, sizeof *o);
                o->id = COOP_OBJ_KEYED | dwatch[i].key;
                snprintf(o->name, sizeof o->name, "%s", dwatch[i].name);
                coop_rd(dwatch[i].actor + COOP_ACTOR_POS, o->pos, 12);
                uint64_t coop_actor_place_hash(uint64_t a), ph = coop_actor_place_hash(dwatch[i].actor);   // coop_world.c
                gw[ng - 1].a = dwatch[i].actor, gw[ng - 1].no = act_no(dwatch[i].actor), gw[ng - 1].place = coop_rd_ptr(dwatch[i].actor + 0x370), gw[ng - 1].hash = ph;
                if (!strncmp(dwatch[i].name, "FldObj_KorokTarget", 18)) {
                    uint32_t n = ++n_target_told;
                    if (n <= 20 || n % 50 == 0) rt_log("coop: korok target: %s key %08x broke here: told (Korok targets told: %u)", dwatch[i].name, dwatch[i].key, n);
                }
            }
        }
        dwatch[i].actor = 0;
    }
    {   // ("A placed object this game's enemy breaks", "A tree felled anywhere")
        // the ring: a standing one into twatch with its blow's time; one going already (state 7..11) with a blow under
        // 10 s old is a break by it, told below with the far ones
        uint64_t now_ns = plat_now_ns();
        struct { uint64_t a, ns; } sa[TW_STRUCK_N];
        int nsa;
        plat_mutex_lock(&tw_struck_lk);
        nsa = tw_struck_n, memcpy(sa, tw_struck_in, sizeof sa), tw_struck_n = 0;
        plat_mutex_unlock(&tw_struck_lk);
        uint32_t coop_actor_world_key(uint64_t a);   // coop_world.c (the key coop_actors_all gives)
        CoopObj dg[TW_STRUCK_N];
        int ndg = 0;
        for (int i = 0; i < nsa; i++) {
            char nm[48];
            Slot *cs;
            int ck;
            int32_t st = 0;
            uint32_t key;
            uint64_t x = sa[i].a;
            if (!coop_rd(x + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 11 || !coop_actor_name(x, nm, sizeof nm)[0] || !coop_obj_breakable(nm) || tree_whole(nm) ||
                coop_ent_is(x) || prop_skip(nm) || deny_name(nm) || copy_of(x, &cs, &ck) || coop_is_resident(x) || dkilled_has(x) || !(key = coop_actor_world_key(x)))
                continue;
            atomic_fetch_add(&n_tw_struck, 1);
            if (st <= 6) { twatch_note(x, nm, key, dtick, sa[i].ns); continue; }
            if (now_ns - sa[i].ns > 10000000000ull) { atomic_fetch_add(&n_tw_struck_late, 1); continue; }
            int ours = 0;
            for (int k = 0; k < 32; k++) ours |= dsent[k].key == (key & ~COOP_OBJ_KEYED) && dtick - dsent[k].at < 120;
            if (ours) continue;
            CoopObj *o = &dg[ndg++];
            memset(o, 0, sizeof *o);
            o->id = COOP_OBJ_KEYED | (key & ~COOP_OBJ_KEYED);
            snprintf(o->name, sizeof o->name, "%s", nm);
            coop_rd(x + COOP_ACTOR_POS, o->pos, 12);
            for (int j = 0; j < 512; j++) if (dwatch[j].actor == x) dwatch[j].actor = 0;   // (told here: not again by dwatch)
        }
        int fi[TWATCH_N > 64 ? 64 : TWATCH_N], nf = 0, nfgo = 0;
        for (int i = 0; i < TWATCH_N; i++) {
            if (twatch[i].actor <= TW_DEAD) continue;
            int32_t st = 0;
            char nm[48];
            int same = coop_rd(twatch[i].actor + COOP_ACTOR_STATE, &st, 4) && twatch[i].gen == act_id(twatch[i].actor) && !strcmp(coop_actor_name(twatch[i].actor, nm, sizeof nm), twatch[i].name);
            if (same && st >= 2 && st <= 6) continue;
            if (same && st >= 7 && st <= 11) {
                nfgo++;
                int ours = 0;
                ours |= dkilled_has(twatch[i].actor);
                for (int k = 0; k < 32; k++) ours |= dsent[k].key == twatch[i].key && dtick - dsent[k].at < 120;
                if (!ours && nf < 64) { fi[nf++] = i; continue; }   // (cleared below)
            }
            tw_del(i);
        }
        // An area going away: more than 4 far ones going in one scan, the struck ones going at the drain among them, or
        // dwatch's own signs (more than 4 near ones going, or the quiet after a warp or a load). None is told then.
        int far_quiet = nfgo + ndg > 4 || going > 4 || dtick < quiet_until;
        if (far_quiet) atomic_fetch_add(&n_tw_streamed, (uint32_t)(nf + ndg));
        for (int j = 0; j < ndg && !far_quiet; j++) {
            if (ng >= COOP_OBJS_PER_PACKET) break;
            gone[ng++] = dg[j];
            atomic_fetch_add(&n_tw_struck_at_once, 1);
            struck_told(&dg[j], p);
        }
        for (int j = 0; j < nf; j++) {
            int i = fi[j];
            if (twatch[i].struck_ns) {   // (a placed breakable this game's enemy struck: a break when it goes within 10 s of the blow)
                if (far_quiet) { tw_del(i); continue; }
                if (now_ns - twatch[i].struck_ns > 10000000000ull) { atomic_fetch_add(&n_tw_struck_late, 1); tw_del(i); continue; }
                if (ng < COOP_OBJS_PER_PACKET) {
                    CoopObj *o = &gone[ng++];
                    memset(o, 0, sizeof *o);
                    o->id = COOP_OBJ_KEYED | twatch[i].key;
                    snprintf(o->name, sizeof o->name, "%s", twatch[i].name);
                    coop_rd(twatch[i].actor + COOP_ACTOR_POS, o->pos, 12);
                    struck_told(o, p);
                }
                tw_del(i);
                continue;
            }
            tw_del(i);
        }
    }
    {
        int coop_enemy_worn_list(uint64_t *obj, uint64_t *ha, uint8_t *rt, uint8_t *slot, int max);   // coop_enemy_copy.c
        static uint64_t o[256], ha[256];
        static uint8_t rt[256], sl[256];
        static uint64_t prev[256], prev_ha[256];
        static uint8_t prev_sl[256];
        static int prev_n;
        worn_now_n = coop_enemy_worn_list(o, ha, rt, sl, 256);
        for (int k = 0; k < prev_n; k++) {   // (worn at the last scan, in no slot now and still there: dropped, disarmed or picked up)
            int still = 0;
            for (int j = 0; j < worn_now_n && !still; j++) still = o[j] == prev[k];
            int32_t st = 0;
            char pn[48];
            if (still || !coop_rd(prev[k] + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) continue;
            worn_left++;
            static int said;
            if (said++ < 40)
                rt_log("coop: worn: %s left slot %u of enemy %016llx alive (a drop, a disarm or a pick-up): not told as gone (worn objects left alive: %u; gone with their enemy: %u)",
                       coop_actor_name(prev[k], pn, sizeof pn), prev_sl[k], (unsigned long long)prev_ha[k], worn_left, worn_with_enemy);
        }
        prev_n = worn_now_n;
        memcpy(prev, o, sizeof(uint64_t) * (size_t)worn_now_n), memcpy(prev_ha, ha, sizeof(uint64_t) * (size_t)worn_now_n), memcpy(prev_sl, sl, (size_t)worn_now_n);
        for (int k = 0; k < worn_now_n; k++) worn_now[k].obj = o[k], worn_now[k].ha = ha[k], worn_now[k].rt = rt[k], worn_now[k].slot = sl[k];
    }
    { void coop_actors_recent(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg); coop_actors_recent(dwatch_fn, p); }   // (the shared look: coop_world.c)
    for (int i = 0; i < 512; i++) if (dwatch[i].actor && dtick - dwatch[i].seen > 60) dwatch[i].actor = 0;   // out of reach
    {
        uint64_t now_ns = plat_now_ns();
        for (int i = 0; i < TWATCH_N; i++)   // (a tree unloaded, or within 20 m now: dwatch's; a struck one 10 s after its last blow)
            if (twatch[i].actor > TW_DEAD && (twatch[i].struck_ns ? now_ns - twatch[i].struck_ns > 10000000000ull : dtick - twatch[i].seen > 60)) tw_del(i);
    }
    if (going > 4 || dtick < quiet_until) { int coop_enemy_wp_gone(CoopObj *out, int max); CoopObj drop[COOP_OBJS_PER_PACKET]; while (coop_enemy_wp_gone(drop, COOP_OBJS_PER_PACKET)) {} return; }   // (an area going away: its weak points sent nothing)
    {   // (an enemy's weak point broken here: coop_enemy_rel.c "A weak point's break, carried", kind 6)
        int coop_enemy_wp_gone(CoopObj *out, int max);
        CoopObj wg[COOP_OBJS_PER_PACKET];
        int nwg = coop_enemy_wp_gone(wg, COOP_OBJS_PER_PACKET);
        if (nwg) {
            uint8_t pk6[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
            uint16_t h[2] = {(uint16_t)nwg, 6};
            memcpy(pk6, h, 4), memcpy(pk6 + 4, wg, nwg * sizeof(CoopObj));
            coop_net_objs_send(pk6, 4 + nwg * (int)sizeof(CoopObj));
        }
    }
    if ((!ng && !nw) || going > 4 || dtick < quiet_until) return;   // more at once: an area going away, not a blast
    uint8_t pk[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
    if (ng) {
        uint16_t h[2] = {(uint16_t)ng, 3};
        memcpy(pk, h, 4), memcpy(pk + 4, gone, ng * sizeof(CoopObj));
        coop_net_objs_send(pk, 4 + ng * (int)sizeof(CoopObj));
        for (int i = 0; i < ng; i++) {   // ("The session's destroys": logged as done here, a cut with its pieces)
            if (gone[i].flags & COOP_OBJ_CUTPIECE) glog_piece(&gone[i]);
            else glog_add(&gone[i], 1, 0), atomic_fetch_add(&n_gl_own, 1);
            if (gw[i].hash) gone_watch(gw[i].a, gw[i].no, gw[i].place, gw[i].hash, gone[i].name, gone[i].pos, "gone here", 0);
        }
        for (int i = 0; i < ng; i++) rt_log("coop: %s (key %08x) was destroyed here; the others are told", gone[i].name, gone[i].id & ~COOP_OBJ_KEYED);
    }
    if (nw) {
        uint16_t h[2] = {(uint16_t)nw, 5};   // (kind 5: 4 is coop_chest.c KIND_CHEST, both new on 2026-11-23)
        memcpy(pk, h, 4), memcpy(pk + 4, gone_w, nw * sizeof(CoopObj));
        coop_net_objs_send(pk, 4 + nw * (int)sizeof(CoopObj));
        for (int i = 0; i < nw; i++) {
            uint64_t ha;
            memcpy(&ha, gone_w[i].q, 8);
            worn_sent++;
            rt_log("coop: worn: %s in slot %u of enemy %016llx%s went here in its slot, its enemy alive; the others are told by its enemy and slot (worn destroys: %u sent, %u matched here, %u not matched; left alive %u, gone with their enemy %u, gone unlinked %u)",
                   gone_w[i].name, (gone_w[i].id & 0xff) - 1, (unsigned long long)ha, gone_w[i].id & 0x100 ? " (made at run time)" : "",
                   worn_sent, worn_matched, worn_unmatched, worn_left, worn_with_enemy, worn_unlinked);
        }
    }
}
// Another game's notice of what an enemy wore, gone there: what this game's enemy of that identity holds in that slot
// goes too, as the placed objects' notice sets one off (its life taken when it has one, else deleted). A copy's own
// break reaches its owner so, and the owner's (that one or its own) reaches the copy: neither is held back.
static int near_sender(int from, const float p[3], float m);   // (below)
static void worn_apply(Cpu *c, const CoopObj *o, int from) {
    static uint64_t since[COOP_MAX_PLAYERS + 1];
    static int n[COOP_MAX_PLAYERS + 1];
    uint64_t now = plat_now_ns();
    if (from < 1 || from > COOP_MAX_PLAYERS || deny_name(o->name)) return;
    if (now - since[from] > 1000000000ull) since[from] = now, n[from] = 0;
    if (n[from]++ >= 30) return;
    uint64_t ha, enemy;
    memcpy(&ha, o->q, 8);
    int slot = (int)(o->id & 0xff) - 1, rt = (o->id & 0x100) != 0, here = 0;
    uint64_t coop_enemy_worn_held(uint64_t ha, int rt, int slot, uint64_t *enemy, int *runs_here);   // coop_enemy_copy.c
    uint64_t a = coop_enemy_worn_held(ha, rt, slot, &enemy, &here);
    char nm[48] = "";
    float ap[3] = {0};
    if (!a || strcmp(coop_actor_name(a, nm, sizeof nm), o->name) || !coop_rd(a + COOP_ACTOR_POS, ap, 12) || !near_sender(from, ap, 40.0f)) {
        worn_unmatched++;
        rt_log("coop: worn: player %d's %s in slot %d of enemy %016llx went: not matched here (%s; worn destroys: %u sent, %u matched here, %u not matched)", from, o->name, slot,
               (unsigned long long)ha, !enemy ? "no such enemy here" : !a ? "its slot holds nothing" : nm[0] && strcmp(nm, o->name) ? "its slot holds another" : "too far from that player",
               worn_sent, worn_matched, worn_unmatched);
        return;
    }
    int coop_life_of(uint64_t a);
    void coop_set_life(uint64_t a, int v);
    int life = coop_life_of(a);
    if (life > 0) coop_set_life(a, 0);
    else gone_delete(c, a, "worn");
    dkilled_put(a);   // (not told back)
    worn_matched++;
    rt_log("coop: worn: player %d's %s in slot %d of enemy %016llx went: this game's goes too (%s; this game %s the enemy; worn destroys: %u sent, %u matched here, %u not matched)", from,
           o->name, slot, (unsigned long long)ha, life > 0 ? "life taken" : "deleted", here ? "runs" : "shows a copy of", worn_sent, worn_matched, worn_unmatched);
}
// Another game's notice: its placed objects destroyed there go here too.
// Within m metres of the stand-in of player `from` (LIVE here), as a place another game reports about its own Link's
// surroundings must be: its notices about this game's placed objects were taken anywhere (code review, 2026-11-17).
int coop_players_near_sender(int from, const float p[3], float m);   // (below: for coop_enemy_rel.c's weak-point breaks)
void coop_recall_follow(Cpu *c);   // coop_enemy_shot.c "A recalled projectile"
static int near_sender(int from, const float p[3], float m) {
    NetState st;   // (the place it last reported, not its stand-in's: that lags behind a warp, or is being made again)
    uint64_t age;
    if (!coop_net_remote(from, &st, &age)) return 0;
    const float *sp = st.pos;
    float d2 = 0;
    for (int k = 0; k < 3; k++) d2 += (p[k] - sp[k]) * (p[k] - sp[k]);
    return d2 <= m * m;
}
int coop_players_near_sender(int from, const float p[3], float m) { return near_sender(from, p, m); }
// (coop_enemy_shot.c "A recalled projectile": another game's recalled projectile, followed here) a's pose driven to a
// place and rotation (rows) as a placed object another player moves is: marked driven, and force_to
void coop_players_follow_release(Cpu *c, uint64_t a) {   // (its driven mark cleared and its body's velocity zeroed)
    for (int i = 0; i < 64; i++) if (driven[i].actor == a) driven[i].until = prop_tick - 1, driven[i].actor = 0;
    uint64_t phys = coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0, body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
    if (!body) return;
    _Alignas(16) float z[4] = {0, 0, 0, 0};
    coop_guest_call(c, MOD_MAIN_BASE + 0x567750, body, (uint64_t)(uintptr_t)z, 0, 0);   // SetLinearVelocity
    coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)z, 0, 0);   // SetAngularVelocity
}
void coop_players_follow_pose(Cpu *c, uint64_t a, const float pos[3], const float rot[9]) {
    float q[4];
    mat_quat(rot, q);
    set_driven(a);
    force_to(c, a, pos, q);
}
// ---- A blast made here (the lead, 2026-11-23: every blast in every game) -------------------------------------------------
// An explosive made by name at a place, claimed, and set off after a delay as a copy is (copy_set_off: its life taken,
// or the death of kind 16): for a made object another game killed of which this game holds no copy (made_died_apply's
// "no copy of it here"), and for the test TOTK_COOP_TEST_BOMB. The detonate call main+0x1b34b0c(chemical component,
// flag, element index, place) sets off an actor's own explosive elements only [read], so a blast with no actor is
// made with its actor. With `made`, the actor is also taken as this Link's made object (as obj_take_over takes one),
// so the other games make their copy of it and its death is told to them (coop_players_death_seen): the test of the
// whole path. One at a time per slot; a request not claimed in 3 s is released.
#define BMK_N 4
static struct { _Alignas(16) uint8_t handle[0x40], link[0x40]; int state, frames, delay, made; uint64_t actor; uint32_t gen; char name[48]; float pos[3]; } bmk[BMK_N];
// Whether a blast's source actor goes off here on another game's word, so that game decides what the blast breaks
// (coop_contact.c blasts_filter, the lead, 2026-11-25). That covers four cases:
//   - a copy of another player's object, or a placed one held at another game's report (coop_players_others_object);
//   - one set off here by another game's destroy notice (dkilled: placed_set_off, copy_set_off's deletes);
//   - one made here to go off for another game's (bmk with made 0);
//   - an enemy copy's mirrored shot (coop_enemy_shot.c).
// This game's own blasts (its made objects, the placed explosives its own world set off) are not among them.
int coop_players_blast_others(uint64_t src) {   // (the hit update's thread: reads only)
    int coop_enemy_shot_mirror(uint64_t proj), coop_players_others_object(uint64_t a);   // (coop_enemy_shot.c; below)
    if (!src) return 0;
    if (coop_players_others_object(src) || dkilled_has(src) || coop_enemy_shot_mirror(src)) return 1;
    for (int k = 0; k < BMK_N; k++) if (bmk[k].actor == src && !bmk[k].made) return 1;
    return 0;
}
// One made here to go off for another game's is none of this Link's: taken as made within 6 m of it, its death was told, and the
// other game would set off another. By the actor, or, not claimed yet, by its name within 1 m of where it was asked.
static int blast_theirs(uint64_t a, const char *nm, const float p[3]) {
    float q[3];
    if (!p) { if (!coop_rd(a + COOP_ACTOR_POS, q, 12)) return 0; p = q; }
    for (int k = 0; k < BMK_N; k++) {
        if (bmk[k].made || !bmk[k].name[0]) continue;
        if (bmk[k].actor == a && bmk[k].gen == act_id(a)) return 1;   // (the actor itself: a later one at its address is this Link's own)
        float x = p[0] - bmk[k].pos[0], y = p[1] - bmk[k].pos[1], z = p[2] - bmk[k].pos[2];
        if (bmk[k].state == 1 && !strcmp(bmk[k].name, nm) && x * x + y * y + z * z < 1) return 1;
    }
    return 0;
}
static int blast_make(Cpu *c, const char *name, const float pos[3], int made, int delay) {
    int k = -1;
    for (int i = 0; i < BMK_N && k < 0; i++) if (!bmk[i].state) k = i;
    if (k < 0) return 0;
    static const float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    memset(&bmk[k], 0, sizeof bmk[k]);
    if (!coop_request_create(c, name, pos, rot, bmk[k].handle)) return 0;
    bmk[k].state = 1, bmk[k].made = made, bmk[k].delay = delay;
    snprintf(bmk[k].name, sizeof bmk[k].name, "%s", name), memcpy(bmk[k].pos, pos, 12);
    return 1;
}
static void blast_tick(Cpu *c) {
    int coop_life_of(uint64_t a);
    void coop_set_life(uint64_t a, int v);
    for (int k = 0; k < BMK_N; k++) {
        if (!bmk[k].state) continue;
        bmk[k].frames++;
        if (bmk[k].state == 1) {
            int st = coop_handle_status(bmk[k].handle);
            if (st == 3) {
                uint64_t ref = 0;
                bmk[k].actor = coop_claim(c, bmk[k].handle, bmk[k].link, &ref);
                if (!bmk[k].actor) {   // (claimed nothing: the request released, as every handle not claimed is, coop_game.h)
                    rt_log("coop: blast: %s at %.1f %.1f %.1f: its claim gave no actor; released", bmk[k].name, bmk[k].pos[0], bmk[k].pos[1], bmk[k].pos[2]);
                    coop_handle_release(c, bmk[k].handle), bmk[k].state = 0;
                    continue;
                }
                bmk[k].state = 2, bmk[k].frames = 0, bmk[k].gen = act_id(bmk[k].actor);
                // (a Zonai device: an entity of the device sync, as one this player put out from a capsule; the sync
                // makes its copies and sends its death, coop_ctn.c deaths_put. A create of this code's own gets no
                // identity otherwise: coop_ent_id.c coop_ent_create_hook, "ours")
                if (!strncmp(bmk[k].name, "SpObj_", 6)) { void coop_ent_test_mint(uint64_t actor); coop_ent_test_mint(bmk[k].actor); }
                if (bmk[k].made) {   // (this Link's made object, as obj_take_over makes one)
                    int e = -1;
                    for (int i = 0; i < PROPS_N && e < 0; i++) if (!props[i].actor) e = i;
                    if (e >= 0) {
                        memset(&props[e], 0, sizeof props[e]);
                        props[e].actor = bmk[k].actor, props[e].gen = act_id(bmk[k].actor), props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick - 10, props[e].seen = prop_tick;
                        props[e].near_me = 1, props[e].moved = prop_tick;
                        snprintf(props[e].name, sizeof props[e].name, "%s", bmk[k].name), memcpy(props[e].last, bmk[k].pos, 12);
                    }
                }
                rt_log("coop: blast: %s made at %.1f %.1f %.1f%s; set off in %d frames", bmk[k].name, bmk[k].pos[0], bmk[k].pos[1], bmk[k].pos[2],
                       bmk[k].made ? " as this Link's made object" : "", bmk[k].delay);
            } else if (st == 4 || bmk[k].frames > 180) {
                rt_log("coop: blast: %s at %.1f %.1f %.1f not made (request status %d after %d frames)", bmk[k].name, bmk[k].pos[0], bmk[k].pos[1], bmk[k].pos[2], st, bmk[k].frames);
                coop_handle_release(c, bmk[k].handle), bmk[k].state = 0;
            }
            continue;
        }
        if (bmk[k].frames < bmk[k].delay) continue;
        int32_t ast = 0;
        if (!coop_rd(bmk[k].actor + COOP_ACTOR_STATE, &ast, 4)) ast = 99;   // (unreadable: gone, never asked to delete)
        int live = ast >= 2 && ast <= 6;
        if (!live && ast < 7 && bmk[k].frames < bmk[k].delay + 180) continue;   // (not in the world yet: waited for)
        if (!live) {   // (still not live 3 s after its time, and not going away by itself: deleted, never left unexploded)
            if (ast < 7) coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, bmk[k].actor, COOP_DELETE_REASON, 0, 0);   // (made at run time: no placement to keep gone)
            rt_log("coop: blast: %s not live %d frames after its time (state %d): %s", bmk[k].name, bmk[k].frames - bmk[k].delay, ast, ast < 7 ? "deleted" : "gone by itself");
            bmk[k].state = 0;
            continue;
        }
        {
            int life = coop_life_of(bmk[k].actor);
            // (a Zonai device goes off by the death of kind 8, exploded, the one its fuse asks and the device sync
            // sends to its copies: research notes sync-v3/m2/p5/rocket-timebomb)
            if (!strncmp(bmk[k].name, "SpObj_", 6)) life = -8, coop_guest_call(c, MOD_MAIN_BASE + 0x1953184, bmk[k].actor, 8, 0, 0);
            else if (!strcmp(bmk[k].name, "Obj_CannonBall_A_01")) {   // ("A cannon's ball", below)
                static const float none[3] = {NAN, NAN, NAN};
                uint64_t t = coop_rd_ptr(bmk[k].actor + 0x228), ch = t ? coop_rd_ptr(t + 0x180) : 0;
                if (ch) coop_guest_call(c, MOD_MAIN_BASE + 0x1b34b0c, ch, 2, 0xffffffffull, (uint64_t)(uintptr_t)none);
            } else if (life >= 0) coop_set_life(bmk[k].actor, 0);
            else coop_guest_call(c, MOD_MAIN_BASE + 0x1953184, bmk[k].actor, 16, 0, 0);
            rt_log("coop: blast: %s set off (life %d)", bmk[k].name, life);
        }
        bmk[k].state = 0;
    }
}
// Test (TOTK_COOP_TEST_BOMB=<at s>,<name>[,<prefix>[,<part>[,own]]]; with <part>, 0.8 m above the nearest actor of that name within
// 8 m of the enemy (a Talus's ore, Enemy_Golem_WeakPoint), set off 0.2 s later; with own, an enemy this game runs): from that world second, <name> (BombFruit) is made 1.5 m above
// the nearest enemy whose name begins with the prefix (Enemy_ without it) that this game holds a copy of, another game
// running it (within 25 m; asked again each tick for 60 s till one is), taken as this Link's made object, and set off 1.5 s later: the other games make its copy, its death is told
// to them, and their copy goes off where this one did (made_died_apply). Once.
static struct { const char *name; float p[3], at[3], best; } bomb_part;
static void bomb_part_fn(uint64_t a, void *arg) {
    (void)arg;
    char nm[48];
    float q[3];
    if (strcmp(coop_actor_name(a, nm, sizeof nm), bomb_part.name) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) return;
    float x = q[0] - bomb_part.p[0], y = q[1] - bomb_part.p[1], z = q[2] - bomb_part.p[2], d = x * x + y * y + z * z;
    if (d < bomb_part.best) bomb_part.best = d, memcpy(bomb_part.at, q, 12);
}
static void bomb_test(Cpu *c) {
    static int parsed, done, own;
    static double at_s = -1;
    static char name[48], pfx[128], part[48], whose[8];
    if (!parsed) {
        parsed = 1;
        const char *v = cfg_get("TOTK_COOP_TEST_BOMB");
        if (v && sscanf(v, "%lf,%47[^,],%127[^,],%47[^,],%7s", &at_s, name, pfx, part, whose) < 2) at_s = -1;
        own = !strcmp(whose, "own");
    }
    if (done || at_s < 0 || frame_step_world_us() / 1e6 < at_s) return;
    done = 1;
    uint64_t me = coop_player_actor();
    float mp[3], ep[3];
    int coop_enemy_list_named(const char *prefix, uint64_t *out, int max), coop_enemy_is_copy(uint64_t actor);
    uint64_t list[64];
    int n = me && coop_rd(me + COOP_ACTOR_POS, mp, 12) ? coop_enemy_list_named(pfx[0] ? pfx : "Enemy_", list, 64) : 0;
    float best = 25.0f * 25.0f;
    int found = 0;
    for (int i = 0; i < n; i++) {   // (the nearest copy: an enemy another game runs)
        float q[3];
        if ((coop_enemy_is_copy(list[i]) != 0) == own || !coop_rd(list[i] + COOP_ACTOR_POS, q, 12)) continue;
        float d = (q[0] - mp[0]) * (q[0] - mp[0]) + (q[2] - mp[2]) * (q[2] - mp[2]);
        if (d < best) best = d, memcpy(ep, q, 12), found = 1;
    }
    if (!found) {   // (asked again each tick for 60 s: the other game may not have taken one over yet)
        static int said;
        if (frame_step_world_us() / 1e6 < at_s + 60) done = 0;
        if (!done ? !said++ : 1) rt_log("coop: test: bomb: no copy of an enemy within 25 m of this Link: none made%s", done ? " (given up after 60 s)" : " yet");
        return;
    }
    int delay = 90;
    if (part[0]) {
        bomb_part.name = part, bomb_part.best = 64.0f, memcpy(bomb_part.p, ep, 12);
        coop_actors_live(bomb_part_fn, NULL);
        if (bomb_part.best >= 64.0f) { rt_log("coop: test: bomb: no %s within 8 m of it: none made", part); return; }
        memcpy(ep, bomb_part.at, 12), ep[1] += 0.8f, delay = 12;
    } else ep[1] += 1.5f;
    rt_log("coop: test: bomb: %s asked %s the nearest enemy%s, at %.2f %.2f %.2f, t %.2f", name, part[0] ? "0.8 m above the part of" : "1.5 m above", own ? " run here" : "", ep[0], ep[1], ep[2], plat_now_ns() / 1e9);
    // (a Zonai device, SpObj_: left to the device sync, coop_ctn.c, which sends it and its death; the rest as this
    // Link's made object)
    blast_make(c, name, ep, strncmp(name, "SpObj_", 6) != 0, delay);
}
// Test (TOTK_COOP_TEST_HOLD=<at s>,<pouch name>): at that world second, the material of that name (BombFruit, the Bomb
// Flower) is held from the pouch as the inventory's "Hold" holds it, so an input script can throw it with R: the real
// throw of the blasts' pass (the lead, 2026-11-23). The inventory's Hold (main+0x1fe843c) finds each chosen
// material's index in category 5, the materials, by name (main+0x20abdb8: pouch, &index, &name pointer, 5) and adds
// it to the held list with main+0x20b0040 (pouch, 5, index, 1), which fills the resident CarryBox
// (main+0x20b01b4) [read]; the pouch is [[main+0x39601e8]]. The box filled, the Player does not lift it by itself
// (build/throw-test2: "taken", and no hold): the Player node whose enter is main+0x23ddb24 does, through
// main+0x23ddbb0: when main+0x459460() says the CarryBox holds something, the lift at once main+0x1ba75d0(lifter,
// main+0x4cf044() the CarryBox's resident record, [main+0x395db70], 0) [read]. So once the box says so (its materials
// made, within 3 s) this test asks the same lift, as that node would. Once.
static _Atomic int hold_wait;   // Player calcs left to lift the filled box in (hold_test sets it)
// The resident CarryBox's state (+0x24: 4 awake, 6 or 3 asleep) and its sleep reasons (+0x28 bits 0..10, 0 none).
// The Hold's own fill wakes it: main+0x1b60ec4 ends with main+0x1b5c7c0, which for a box asleep (6 or 3) and not
// flagged at +0x5ac bit 0 clears its sleep reason 3 (main+0x1b5c89c -> main+0x2ba758 -> main+0x9d5414, which wakes the
// actor through its vtable +0xf8 once no reason is left) [read]. The state is logged at the hold and at the lift.
static void carrybox_state(Cpu *c, int32_t *st, uint32_t *why) {
    uint64_t rec = coop_guest_call(c, MOD_MAIN_BASE + 0x4cf044, 0, 0, 0, 0), ref = rec ? coop_rd_ptr(rec + 8) : 0, box = ref ? coop_rd_ptr(ref + 0x40) : 0;
    *st = -1, *why = 0;
    if (box) coop_rd(box + COOP_ACTOR_STATE, st, 4), coop_rd(box + 0x28, why, 4);
    *why &= 0x7ff;
}
// The lift step of TOTK_COOP_TEST_HOLD, at the entry of this Link's own calc (coop_spawn.c coop_hook, ACTOR_CALC): the
// thread and phase where the Player's node main+0x23ddbb0 asks it. main+0x459460 says 0 off the thread at
// [main+0x3add238]+0x428 while that object's +0x468 bit 5 is set [read], and asked from the input poll (coop_tick) it
// said 0 on all 90 frames of build/throw-test3: the poll runs while the actors' calc does, on another thread
// [inference]. Asked here as the game asks it.
void coop_players_hold_calc(Cpu *c, uint64_t actor) {
    if (atomic_load_explicit(&hold_wait, memory_order_relaxed) <= 0 || actor != coop_player_actor()) return;
    int wait = atomic_fetch_sub(&hold_wait, 1) - 1;
    {   // (the box filled: lifted as the Player's node lifts it, once it holds something)
        if (!(coop_guest_call(c, MOD_MAIN_BASE + 0x459460, 0, 0, 0, 0) & 1)) {
            if (!wait) {   // (what the box is: its resident record's actor, its state, its container's counts)
                uint64_t rec = coop_guest_call(c, MOD_MAIN_BASE + 0x4cf044, 0, 0, 0, 0), ref = rec ? coop_rd_ptr(rec + 8) : 0;
                uint64_t box = ref ? coop_rd_ptr(ref + 0x40) : 0, bc = box ? coop_rd_ptr(box + 0x228) : 0, dac = bc ? coop_rd_ptr(bc + 0x200) : 0;
                int32_t bst = -1, slotted = -1, n = -1, rs = -1, hs = -1;
                uint8_t fl = 0;
                if (rec) coop_rd(rec + 0x10, &rs, 4);
                if (ref) coop_rd(ref + 0x48, &hs, 4);
                if (box) coop_rd(box + COOP_ACTOR_STATE, &bst, 4);
                if (dac) coop_rd(dac + 0x28, &slotted, 4), coop_rd(dac + 0x40, &n, 4), coop_rd(dac + 0xc5c, &fl, 1);
                rt_log("coop: test: hold: the CarryBox held nothing in 90 of this Link's calcs: not lifted (record %llx serial %d/%d, box %llx state %d, container %llx: %d slotted of %d, flags %02x)",
                       (unsigned long long)rec, rs, hs, (unsigned long long)box, bst, (unsigned long long)dac, slotted, n, fl);
            }
            return;
        }
        atomic_store(&hold_wait, 0);
        uint64_t me = coop_player_actor(), comps = me ? coop_rd_ptr(me + 0x228) : 0, lifter = comps ? coop_rd_ptr(comps + 0x308) : 0;
        uint64_t rec = coop_guest_call(c, MOD_MAIN_BASE + 0x4cf044, 0, 0, 0, 0);
        uint64_t ok = lifter && rec ? coop_guest_call(c, MOD_MAIN_BASE + 0x1ba75d0, lifter, rec, coop_rd_ptr(MOD_MAIN_BASE + 0x395db70), 0) & 1 : 0;
        int32_t bst;
        uint32_t why;
        carrybox_state(c, &bst, &why);
        rt_log("coop: test: hold: the CarryBox holds it (state %d, sleep reasons %03x) after %d calcs: lifted at once %s (lifter %llx, from this Link's calc)",
               bst, why, 90 - wait, ok ? "asked" : "refused", (unsigned long long)lifter);
    }
}
static void hold_test(Cpu *c) {
    static int parsed, done;
    static double at_s = -1;
    static char name[48];
    static uint64_t name_ptr;
    static int32_t idx;
    if (!parsed) {
        parsed = 1;
        const char *v = cfg_get("TOTK_COOP_TEST_HOLD");
        if (v && sscanf(v, "%lf,%47s", &at_s, name) < 2) at_s = -1;
    }
    if (done || at_s < 0 || frame_step_world_us() / 1e6 < at_s) return;
    done = 1;
    uint64_t pouch = coop_rd_ptr(MOD_MAIN_BASE + 0x39601e8);
    pouch = pouch ? coop_rd_ptr(pouch) : 0;
    if (!pouch) { rt_log("coop: test: hold: no pouch object"); return; }
    name_ptr = (uint64_t)(uintptr_t)name, idx = -1;
    uint64_t found = coop_guest_call(c, MOD_MAIN_BASE + 0x20abdb8, pouch, (uint64_t)(uintptr_t)&idx, (uint64_t)(uintptr_t)&name_ptr, 5) & 1;
    if (!found) { rt_log("coop: test: hold: %s is not in the pouch's materials", name); return; }
    uint64_t held = coop_guest_call(c, MOD_MAIN_BASE + 0x20b0040, pouch, 5, (uint32_t)idx, 1) & 1;
    rt_log("coop: test: hold: %s (material %d) held from the pouch: %s", name, idx, held ? "taken" : "refused (the held list full, or the box not filled)");
    int32_t bst;
    uint32_t why;
    carrybox_state(c, &bst, &why);
    // (what decided the fill: main+0x20b0040 fills the resident CarryBox only when not ([G+0x658] bit 24 and
    // [G+0x6e4] == 6), G = [main+0x3a82e70], the UI's object by its other readers; and it always fills the actor linked
    // at [[pouch+0x1ab8]+0x30] (main+0x20c2c70) [read]. throw-test6: the CarryBox got no entry)
    uint64_t g = coop_rd_ptr(MOD_MAIN_BASE + 0x3a82e70), other = coop_rd_ptr(pouch + 0x1ab8);
    uint64_t g658 = 0;
    int32_t g6e4 = -1;
    if (g) coop_rd(g + 0x658, &g658, 8), coop_rd(g + 0x6e4, &g6e4, 4);
    uint64_t oref = other ? coop_rd_ptr(other + 0x30 + 8) : 0, oact = oref ? coop_rd_ptr(oref + 0x40) : 0;
    char onm[48] = "";
    if (oact) coop_actor_name(oact, onm, sizeof onm);
    rt_log("coop: test: hold: the CarryBox after the fill: state %d, sleep reasons %03x; the UI's +0x658 bit 24 %d, +0x6e4 %d (the fill skipped when both); the other holder %s %llx",
           bst, why, (int)(g658 >> 24 & 1), g6e4, onm[0] ? onm : "(none)", (unsigned long long)oact);
    if (held) atomic_store(&hold_wait, 90);
}
// ---- A fused object (the lead, 2026-11-25; its trigger and its proof of 2026-11-29) ------------------------------------
// A player's Fuse takes a world object onto its weapon or shield. The source is read itself (fuse_busy, fused_by_me,
// "A Fuse, read from its source" above): until 2026-11-29 this waited for the weapon create to name a material, which a
// Fuse never does (the create with a material is the equipping of an item fused before: the "fuse" of
// build/sessions/20261120-192157 was one, its record has the menu open), so no Fuse was ever told. By what the source is:
// - a copy of another player's object: its owner is told, as a pick-up (fuse_take_copy, on the copies' own paths);
// - this game's own made object (a props entry by number): told by its listing. Every other game deletes the copy of a made
//   object its owner no longer lists (arrow_copies), where a destroy notice by number would set the copy off (a bomb
//   flower's blast). Kept as the attachment: let go of by report_props (fuse_own). Killed for its replacement: its death is
//   not told (coop_players_death_seen);
// - a placed or keyed object: told to every game (OBJS kind 7, fuse_tell), and each deletes its own of that key, or of that
//   name within 2 m of the place, from within 40 m of the sender (rule 7), so it vanishes rather than breaks. Told three
//   times over 1.5 s (the packets are not on the reliable channel; the receiver takes it once), and put in the session's
//   gone log for a game that joins later or had not loaded it. Found by the attachment link of this Link's weapon and
//   shield, or, killed for its replacement, at its death (fuse_source_died) or as destroy_watch sees it go;
// - an entity (a Zonai device, a part of a build): coop_ent_id.c.
// Each kind 7 sender gets at most 30 a second here, as destroy_apply's notices (a Fuse sends three; a flood would cost two
// actor scans each). An attachment let go of again (its item gone, the material left lying) is this game's made object
// from then on, so it is not in one game only. A fused arrow's material is the arrow code's. Counted.
static _Atomic uint32_t n_fuse_seen, n_fuse_keyed, n_fuse_applied, n_fuse_far, n_fuse_missing, n_fuse_capped;
static void fuse_near_fn(uint64_t x, const char *n2, uint32_t key, void *arg) {
    struct { const char *name; float p[3], best; uint64_t actor; } *t = arg;
    float q[3];
    int32_t st = 0;
    (void)key;
    if (strcmp(n2, t->name) || !coop_rd(x + COOP_ACTOR_POS, q, 12) || !coop_rd(x + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || dkilled_has(x) || fuse_busy(x)) return;
    float d2 = (q[0] - t->p[0]) * (q[0] - t->p[0]) + (q[1] - t->p[1]) * (q[1] - t->p[1]) + (q[2] - t->p[2]) * (q[2] - t->p[2]);
    if (d2 < t->best) t->best = d2, t->actor = x;
}
// The actor fused to a gear item, 0 none: the item's own link to it (written by the item's update a frame or two after
// the Fuse, main+0x456674).
static uint64_t gear_attachment(uint64_t w) {
    uint64_t wc = w ? coop_rd_ptr(coop_rd_ptr(w + 0x228) + 0x208) : 0, a = wc ? att_link(wc + 0xb0) : 0;
    int32_t st = 0;
    return a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 ? a : 0;
}
#define FUSE_REP 8
static struct { CoopObj o; int at, left; } fuse_rep[FUSE_REP];   // kind 7 notices still to be repeated
static int fuse_rep_n;
static void fuse_send(const CoopObj *o) {
    uint8_t pk[4 + sizeof *o];
    uint16_t h[2] = {1, 7};
    memcpy(pk, h, 4), memcpy(pk + 4, o, sizeof *o);
    coop_net_objs_send(pk, sizeof pk);
}
static void fuse_tell_keyed(uint32_t key, const char *name, const float pos[3], uint64_t a) {
    CoopObj o;
    memset(&o, 0, sizeof o);
    o.id = COOP_OBJ_KEYED | (key & ~COOP_OBJ_KEYED);
    snprintf(o.name, sizeof o.name, "%s", name);
    memcpy(o.pos, pos, 12);
    fuse_send(&o);
    fuse_rep[fuse_rep_n % FUSE_REP].o = o, fuse_rep[fuse_rep_n % FUSE_REP].at = prop_tick, fuse_rep[fuse_rep_n++ % FUSE_REP].left = 2;
    o.flags = COOP_OBJ_FUSED;   // (in the log: the notice, sent above, is a fuse by its kind)
    glog_add(&o, 1, 0);
    dkilled_put(a);   // (its going here is the fuse's, not a destroy to tell)
    uint32_t n = atomic_fetch_add(&n_fuse_keyed, 1) + 1;
    rt_log("coop: fuse: %s (key %08x) fused here: every game is told to take its own away (%u so far)", o.name, o.id & ~COOP_OBJ_KEYED, n);
}
static void fused_own_note(uint64_t a, const char *nm);
static void fuse_tell(int i) {   // a placed or keyed object noted near this Link (dwatch): its place is where it was last seen loose
    if (fused_own_has(dwatch[i].actor, dwatch[i].name)) return;
    fused_own_note(dwatch[i].actor, dwatch[i].name);
    fuse_tell_keyed(dwatch[i].key, dwatch[i].name, dwatch[i].pos, dwatch[i].actor);
}
static void fused_own_note(uint64_t a, const char *nm) {
    if (fused_own_has(a, nm)) return;
    fused_own[fused_own_n % 8].actor = a, fused_own[fused_own_n % 8].gen = act_id(a);
    snprintf(fused_own[fused_own_n % 8].name, sizeof fused_own[0].name, "%s", nm);
    fused_own_n++;
}
static void fuse_own(int e) {   // an object this game sends, kept as the attachment of this Link's gear
    int had = fused_own_has(props[e].actor, props[e].name);
    fused_own_note(props[e].actor, props[e].name);
    if (props[e].made) {
        uint32_t n = atomic_fetch_add(&n_fuse_made_att, 1) + 1;
        rt_log("coop: fuse: my made %s (number %u) fused here is kept as the attachment: no longer listed, so every other game's copy goes (%u so far; %u went away)",
               props[e].name, props[e].id, n, atomic_load(&n_fuse_made_gone));
    } else if (!had)   // (a placed one this Link moved, sent by key)
        fuse_tell_keyed(props[e].key, props[e].name, props[e].last, props[e].actor);
    for (int i = 0; i < 512; i++) if (dwatch[i].actor == props[e].actor) dwatch[i].actor = 0;
    props[e].actor = 0, props[e].touched = 0;
}
// This Link's fused materials, from each item's own link to its attachment (gear_attachment). A name the link gives is
// taken at once. With none, the name a create gave stands for a second (its attachment is still being made); another
// item in the slot that no create made, or a fusion broken or taken off, is none.
static uint64_t my_shield_fused;   // the actor fused to this Link's shield, 0 none
static void fuse_names(uint64_t eq) {
    static uint64_t was[3];
    static uint32_t was_gen[3], was_seq[3];
    static int since[3];       // (when its attachment was last seen, or its item came or was asked for)
    static int made_at[3];     // (when a create was last seen)
    for (int k = 0; k < 3; k++) {
        uint64_t w = eq_item(eq, k), a = gear_attachment(w);
        char nm[48];
        int gone = 0;
        if (k == 2) my_shield_fused = a;
        uint32_t seq = atomic_load(&my_fuse_seq[k]);
        if (seq != was_seq[k]) was_seq[k] = seq, made_at[k] = since[k] = prop_tick;
        if (!w) continue;
        if (w != was[k] || act_id(w) != was_gen[k]) {
            gone = !made_at[k] || prop_tick - made_at[k] > 120;   // (picked up: no create named its material, the name is the item's before it)
            was[k] = w, was_gen[k] = act_id(w), since[k] = prop_tick;
        }
        if (a && coop_actor_name(a, nm, sizeof nm)[0]) {
            since[k] = prop_tick;
            if (strncmp(nm, my_fuse[k], sizeof my_fuse[k] - 1)) {
                snprintf(my_fuse[k], sizeof my_fuse[k], "%.*s", (int)sizeof my_fuse[k] - 1, nm);
                rt_log("coop: my gear slot %d (%s) has %s fused to it", coop_gear_slot[k], my_gear[k], nm);
            }
        } else if (my_fuse[k][0] && (gone || prop_tick - since[k] > 60)) {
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
int coop_ctn_dev_on(uint64_t a);   // coop_ctn.c
void coop_ctn_dev_switch_from(Cpu *c, uint64_t holder, uint64_t d, int on, char *why, size_t n);
int coop_fuse_standin_dev(uint64_t a) {   // (any thread) fused to what a stand-in holds
    if (!a || att_state(a) != 4) return 0;
    uint64_t w = att_link(att_comp(a) + 0x2f0);
    return w && coop_standin_item(w);
}
static struct { _Atomic uint64_t actor; _Atomic uint32_t gen; } fuse_set_off[8];   // set off here on their owner's word (fuse_off_apply)
static int fuse_set_off_n;
static int fuse_is_set_off(uint64_t a) {
    for (int i = 0; i < 8; i++) if (atomic_load(&fuse_set_off[i].actor) == a && atomic_load(&fuse_set_off[i].gen) == act_id(a)) return 1;
    return 0;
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
int coop_fuse_held_att(uint64_t a) { return coop_fuse_shown_att(a); }   // (any thread)
int coop_fuse_held_shot(uint64_t a) {   // (any thread) a shot of it, by the projectile's link to its shooter (as coop_ctn_emitter_of_followed)
    for (int hop = 0; a && hop < 2; hop++) {
        uint64_t t = coop_rd_ptr(a + 0x228), sb = t ? coop_rd_ptr(t + 0x440) : 0;
        a = sb ? att_link(sb + 0x70) : 0;
        if (a && coop_fuse_shown_att(a)) return 1;
    }
    return 0;
}
static uint32_t fuse_dev_flags(uint64_t my_eq) {
    uint32_t f = 0;
    for (int k = 0; my_eq && k < 2; k++) {
        uint64_t a = gear_attachment(eq_item(my_eq, k * 2));
        char nm[48];
        if (a && !strncmp(coop_actor_name(a, nm, sizeof nm), "SpObj_", 6) && coop_ctn_dev_on(a)) f |= 1u << (20 + k);
    }
    return f;
}
static void fuse_dev_show(Cpu *c, Slot *s, uint64_t eq) {
    for (int k = 0; k < 2; k++) {
        uint64_t d = gear_attachment(eq_item(eq, k * 2));
        char nm[48], why[200] = "";
        int want = s->dev_on_want >> k & 1;
        int show = 0;
        if (d) {
            coop_actor_name(d, nm, sizeof nm);
            int coop_fuse_dev_shown(const char *nm);   // coop_ent_fuse.c: the kinds whose every way of acting here is held back
            show = coop_fuse_dev_shown(nm);
        }
        if (!show) { s->dev[k].d = 0; continue; }
        if (s->dev[k].d != d || s->dev[k].gen != act_id(d) || s->dev[k].want != want)
            s->dev[k].d = d, s->dev[k].gen = act_id(d), s->dev[k].want = want, s->dev[k].tries = 0, s->dev[k].at = prop_tick - 15;
        if (coop_ctn_dev_on(d) == want || s->dev[k].tries >= 6 || prop_tick - s->dev[k].at < 15) continue;
        s->dev[k].tries++, s->dev[k].at = prop_tick;
        coop_ctn_dev_switch_from(c, s->actor, d, want, why, sizeof why);
        static int said;
        if (said++ < 40) rt_log("coop: fuse: slot %d: its %s's fused %s asked %s, as its owner's (try %d; %s)", (int)(s - slots), k ? "shield" : "weapon", nm, want ? "on" : "off", s->dev[k].tries, why);
    }
}
static void fuse_off_tick(void);   // ("A fused material going off", below)
// What fuse_source_died noted: told by the key and place the watch saw it loose with, else by its key alone (as fuse_tick's).
// The actor may be freed already, another's memory: so by the id noted, never by what is there now.
static void fuse_died_tick(void) {
    typeof(fdied[0]) d[8];
    plat_mutex_lock(&mdied_lk);
    int n = fdied_n;
    memcpy(d, fdied, sizeof d), fdied_n = 0;
    plat_mutex_unlock(&mdied_lk);
    for (int i = 0; i < n; i++) {
        float p[3] = {0};
        coop_rd(coop_player_actor() + COOP_ACTOR_POS, p, 12), p[1] -= 1000.0f;   // (a place nothing lies near)
        int told = 0, live = act_id(d[i].actor) == d[i].gen;
        for (int k = 0; k < 8; k++) told |= fused_own[k].actor == d[i].actor && fused_own[k].gen == d[i].gen && !strcmp(fused_own[k].name, d[i].name);
        if (told) continue;   // (destroy_watch's fuse_tell had it)
        for (int k = 0; k < 512; k++)
            if (dwatch[k].actor == d[i].actor && dwatch[k].gen == d[i].gen && !dwatch[k].worn && !strcmp(dwatch[k].name, d[i].name)) {
                memcpy(p, dwatch[k].pos, 12), d[i].key = dwatch[k].key, dwatch[k].actor = 0;
                break;
            }
        fused_own[fused_own_n % 8].actor = d[i].actor, fused_own[fused_own_n % 8].gen = d[i].gen;
        snprintf(fused_own[fused_own_n++ % 8].name, sizeof fused_own[0].name, "%s", d[i].name);
        fuse_tell_keyed(d[i].key, d[i].name, p, live ? d[i].actor : 0);
    }
}
static void fuse_tick(Cpu *c) {
    static uint64_t last[2];
    static uint32_t last_gen[2];
    fuse_died_tick();
    uint64_t me = coop_player_actor(), eq = me ? eq_of_actor(me) : 0;
    if (eq && eq_points_to(eq, me)) fuse_names(eq);
    fuse_off_tick();
    for (int k = 0; k < 2; k++) {   // (the weapon's and the shield's)
        uint64_t a = gear_attachment(eq_item(eq, k * 2));
        char nm[48];
        if (a == last[k] && act_id(a) == last_gen[k]) continue;
        last[k] = a, last_gen[k] = act_id(a);
        if (!a || !coop_actor_name(a, nm, sizeof nm)[0]) continue;
        int told = fused_own_has(a, nm);
        for (int i = 0; i < 512 && !told; i++) {   // (a placed or keyed object noted near this Link before it was fused)
            if (dwatch[i].actor != a || dwatch[i].gen != act_id(a) || dwatch[i].worn || strcmp(dwatch[i].name, nm) || coop_obj_made_here(a)) continue;
            fuse_tell(i);
            dwatch[i].actor = 0;
            told = 1;
        }
        // (a placed one the watch never notes, as one named like an item a Link holds: by its key alone. Its place is not
        // known any more, so the place sent is one nothing lies near, and no other of its name is taken for it)
        int coop_actor_placed(uint64_t a);
        uint32_t coop_actor_world_key(uint64_t a);   // coop_world.c
        uint32_t key = !told && coop_actor_placed(a) && !coop_obj_made_here(a) ? coop_actor_world_key(a) : 0;
        float p[3];
        if (key && coop_rd(a + COOP_ACTOR_POS, p, 12)) p[1] -= 1000.0f, fused_own_note(a, nm), fuse_tell_keyed(key, nm, p, a);
    }
    for (int i = 0; i < ORPHAN_N; i++) {   // ("A fused object lying in the world": taken once its item is gone)
        uint64_t a = orphans[i].actor;
        int32_t st = 0;
        if (!a) continue;
        if (act_id(a) != orphans[i].gen || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) { orphans[i].actor = 0; continue; }
        if (taken_tick >= orphans[i].until) {
            char nm[48];
            static int said;
            if (said++ < 20) rt_log("coop: fuse: %s, whose item was deleted here, is still there after 3 s (its state %d): left", coop_actor_name(a, nm, sizeof nm), att_state(a));
            orphans[i].actor = 0;
            continue;
        }
        if (taken_tick % 10 || (att_state(a) == 4 && att_on_item(a))) continue;
        coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0);   // (a fused material, made at run time with its item)
        coop_deleted_here(a);
    }
    for (int i = 0; i < FUSE_REP; i++)
        if (fuse_rep[i].left && prop_tick - fuse_rep[i].at >= 45) fuse_rep[i].at = prop_tick, fuse_rep[i].left--, fuse_send(&fuse_rep[i].o);
    for (int i = 0; i < 8; i++) {   // (one let go of again: loose here, in no other game)
        uint64_t a = fused_own[i].actor;
        if (!a) continue;
        if (!actor_is(a, fused_own[i].name) || act_id(a) != fused_own[i].gen) { fused_own[i].actor = 0; continue; }
        if (att_state(a) || in_my_gear(a)) continue;
        fused_own[i].actor = 0;
        int e = -1;
        for (int j = 0; j < PROPS_N; j++) if (props[j].actor == a) props[j].actor = 0;
        for (int j = 0; j < PROPS_N && e < 0; j++) if (!props[j].actor) e = j;
        if (e < 0) continue;
        memset(&props[e], 0, sizeof props[e]);
        props[e].actor = a, props[e].gen = act_id(a), props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick, props[e].seen = prop_tick;
        props[e].near_me = 1, props[e].moved = prop_tick;
        snprintf(props[e].name, sizeof props[e].name, "%s", fused_own[i].name);
        coop_rd(a + COOP_ACTOR_POS, props[e].last, 12);
        rt_log("coop: fuse: %s came off this Link's gear and lies loose: sent as this game's (number %u)", props[e].name, props[e].id);
    }
}
// ---- A fused material going off ----------------------------------------------------------------------------------------
// What is fused to a Link's weapon or shield and goes off or breaks on it (a bomb flower at a blow, a time bomb, a barrel, a
// jelly): its game asks its death with kind 16 (its life, main+0x480fe8 and main+0x1b7150c), 8 (a Zonai device exploding) or
// 1 [read]; taken off or put away it is 12, replaced by a Fuse it is 7. Told as it dies (OBJS kind 8: its name and place,
// a number of its own, twice in case one is lost), and each other game sets off what its stand-in of that Link has fused, as
// a copy of a made object is set off (copy_set_off; the lead, 2026-11-23: every blast in every game). What is struck then
// is what any such blast strikes: an enemy loses life to it in the game that runs it alone, a placed breakable is the
// fusing game's (coop_contact.c blasts_filter: coop_players_blast_others, by dkilled). None on the stand-in (its item being
// made again): an explosive is made at the place and set off, as for a made object with no copy here.
static PlatMutex fuse_off_lk = PLAT_MUTEX_INIT;
static struct { uint64_t actor; uint32_t gen, id; uint64_t ns; CoopObj o; int left, at; } fuse_off[8];
static int fuse_off_n;
#define CANNON_BALL "Obj_CannonBall_A_01"
// A cannon's ball goes the same way: a ball shot by a cannon fused to this Link's gear, or by one of a build this game runs, is in
// this game alone (the stand-in's cannon does not shoot, a followed one gives none), and its blast comes to nothing on an enemy's
// copy (coop_contact.c): so where it went off one is made in each other game and set off, by the call the ball itself makes when
// it is shot into a wall (main+0x2207440: main+0x1b34b0c(its chemical component, 2, -1, no place)). One told as a made object
// already goes by its own death.
static int own_ball(uint64_t a) {
    int coop_ctn_runs_part(uint64_t a);
    char nm[48];
    if (strcmp(coop_actor_name(a, nm, sizeof nm), CANNON_BALL)) return 0;
    uint64_t t = coop_rd_ptr(a + 0x228), sb = t ? coop_rd_ptr(t + 0x440) : 0, d = sb ? att_link(sb + 0x70) : 0;
    if (!d || (!fused_by_me(d) && !coop_ctn_runs_part(d))) return 0;
    for (int e = 0; e < PROPS_N; e++) if (props[e].actor == a && props[e].made && props[e].gen == act_id(a)) return 0;
    return 1;
}
static void fuse_off_seen(uint64_t a, uint32_t kind) {   // (any thread)
    if (!fused_by_me(a) && !(kind == 8 && own_ball(a))) return;
    uint32_t g = act_id(a);
    uint64_t now = plat_now_ns();
    plat_mutex_lock(&fuse_off_lk);
    int dup = 0;   // (a death request and its death component both come)
    for (int i = 0; i < 8; i++) dup |= fuse_off[i].actor == a && fuse_off[i].gen == g && now - fuse_off[i].ns < 5000000000ull;
    if (!dup) {
        int i = fuse_off_n++ % 8;
        memset(&fuse_off[i], 0, sizeof fuse_off[i]);
        fuse_off[i].actor = a, fuse_off[i].gen = g, fuse_off[i].ns = now, fuse_off[i].left = 2;
        coop_actor_name(a, fuse_off[i].o.name, sizeof fuse_off[i].o.name);
        fuse_off[i].o.flags = (uint8_t)kind;
        if (!coop_rd(a + COOP_ACTOR_POS, fuse_off[i].o.pos, 12)) fuse_off[i].left = 0;
    }
    plat_mutex_unlock(&fuse_off_lk);
}
static void fuse_off_tick(void) {   // (the players tick: told)
    for (int i = 0; i < 8; i++) {
        CoopObj o;
        int send = 0;
        plat_mutex_lock(&fuse_off_lk);
        if (fuse_off[i].left && prop_tick - fuse_off[i].at >= 6) {
            if (!fuse_off[i].o.id) fuse_off[i].o.id = next_arrow_id++, send = 2;
            fuse_off[i].left--, fuse_off[i].at = prop_tick, o = fuse_off[i].o, send |= 1;
        }
        plat_mutex_unlock(&fuse_off_lk);
        if (!send) continue;
        uint8_t pk[4 + sizeof o];
        uint16_t h[2] = {1, 8};
        memcpy(pk, h, 4), memcpy(pk + 4, &o, sizeof o);
        coop_net_objs_send(pk, sizeof pk);
        if (send & 2) rt_log("coop: fuse: %s fused to this Link's gear went off or broke (death kind %u): the others are told", o.name, o.flags);
    }
}
static int blast_make(Cpu *c, const char *name, const float pos[3], int made, int delay);
static void fuse_off_apply(Cpu *c, const CoopObj *o, int from) {   // (OBJS kind 8)
    static uint64_t since[COOP_MAX_PLAYERS + 1];
    static int n[COOP_MAX_PLAYERS + 1];
    uint64_t now = plat_now_ns(), key = (uint64_t)(uint32_t)from << 32 | o->id;
    if (from < 1 || from > COOP_MAX_PLAYERS || !o->name[0] || deny_prefix(o->name)) return;
    if (!isfinite(o->pos[0]) || !isfinite(o->pos[1]) || !isfinite(o->pos[2])) return;
    int ball = !strcmp(o->name, CANNON_BALL);   // (it flies far: 80 m/s)
    if (!near_sender(from, o->pos, ball ? 150.0f : 40.0f)) return;
    for (int i = 0; i < 16; i++) if (blown[i].key == key && now / 1000000 < blown[i].until_ms) return;   // (told twice: taken once)
    if (now - since[from] > 1000000000ull) since[from] = now, n[from] = 0;
    if (n[from]++ >= 30) return;
    blown[blown_n % 16].key = key, blown[blown_n++ % 16].until_ms = now / 1000000 + 10000;
    Slot *s = slot_for(SRC_NET, from);
    uint64_t eq = s && s->state == LIVE && s->actor ? eq_of_actor(s->actor) : 0, d = 0;
    char nm[48];
    for (int k = 0; eq && k < 3 && !d; k += 2) {
        uint64_t a = gear_attachment(eq_item(eq, k));
        if (a && !strcmp(coop_actor_name(a, nm, sizeof nm), o->name)) d = a;
    }
    int coop_life_of(uint64_t a);
    void coop_set_life(uint64_t a, int v);
    if (d) {
        int life = coop_life_of(d);
        atomic_store(&fuse_set_off[fuse_set_off_n % 8].gen, act_id(d)), atomic_store(&fuse_set_off[fuse_set_off_n++ % 8].actor, d);
        dkilled_put(d);   // (not told back, and its blast is the other game's)
        if (!strncmp(o->name, "SpObj_", 6)) coop_guest_call(c, MOD_MAIN_BASE + 0x1953184, d, 8, 0, 0);
        else if (life >= 0) coop_set_life(d, 0);
        else coop_guest_call(c, MOD_MAIN_BASE + 0x1953184, d, 16, 0, 0);
    } else if (ball || strstr(o->name, "Bomb")) {
        uint64_t me = coop_player_actor();
        float mp[3];
        if (me && coop_rd(me + COOP_ACTOR_POS, mp, 12) && (mp[0] - o->pos[0]) * (mp[0] - o->pos[0]) + (mp[1] - o->pos[1]) * (mp[1] - o->pos[1]) + (mp[2] - o->pos[2]) * (mp[2] - o->pos[2]) < 150.0f * 150.0f && blast_make(c, o->name, o->pos, 0, 0) && ball)
            rt_log("coop: fuse: the made %s (%u) went off in its owner's game: set off here (one is made, at %.2f %.2f %.2f; wall %lld ms)", o->name, o->id, o->pos[0], o->pos[1], o->pos[2], (long long)(now / 1000000));
    }
    static int said;
    if (said++ < 40) rt_log("coop: fuse: player %d's fused %s went off (death kind %u): %s", from, o->name, o->flags,
                            d ? "its stand-in's set off here" : ball || strstr(o->name, "Bomb") ? "none on its stand-in, one made here to go off" : "none on its stand-in here");
}
static void fuse_apply(Cpu *c, const CoopObj *o, int from) {   // (OBJS kind 7: another player fused a placed or keyed object)
    atomic_fetch_add(&n_fuse_seen, 1);
    {   // at most 30 a second from each player, its own budget beside destroy_apply's (a flood of these starves no destroy)
        static uint64_t since[COOP_MAX_PLAYERS + 1];
        static int n[COOP_MAX_PLAYERS + 1];
        uint64_t now = plat_now_ns();
        if (from < 1 || from > COOP_MAX_PLAYERS) return;
        if (now - since[from] > 1000000000ull) since[from] = now, n[from] = 0;
        if (n[from]++ >= 30) {
            uint32_t c2 = atomic_fetch_add(&n_fuse_capped, 1) + 1;
            if (c2 <= 20 || c2 % 1000 == 0) rt_log("coop: fuse: player %d sent over 30 fused-object notices in a second: the rest dropped (%u so far)", from, c2);
            return;
        }
    }
    static struct { uint32_t id; int from, at; } took[32];   // (taken already: the sender tells it three times)
    static int took_n;
    for (int i = 0; i < 32; i++) if (took[i].id == o->id && took[i].from == from && took[i].at && taken_tick - took[i].at < 300) return;
    if (!(o->id & COOP_OBJ_KEYED) || deny_name(o->name) || !isfinite(o->pos[0]) || !isfinite(o->pos[1]) || !isfinite(o->pos[2])) return;
    if (coop_korok_left(o->name, o->pos, 0)) return;   // (a Korok's puzzle this player is not at, or that was solved without them: coop_korok.c)
    KeyFind kf = {0};
    kf.key[0] = o->id & ~COOP_OBJ_KEYED, kf.name[0] = o->name, kf.n = 1;
    void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg);   // coop_world.c
    coop_actors_all(keyfind_fn, &kf);
    uint64_t a = kf.actor[0];
    char nm[48];
    float ap[3];
    if (a && (strcmp(coop_actor_name(a, nm, sizeof nm), o->name) || !coop_rd(a + COOP_ACTOR_POS, ap, 12))) a = 0;
    if (!a) {   // (the nearest live one of the name within 2 m of the place: TargetNear wants a life, so a plain scan)
        typedef struct { const char *name; float p[3], best; uint64_t actor; } Near;
        Near nr = {.name = o->name, .p = {o->pos[0], o->pos[1], o->pos[2]}, .best = 4.0f};
        coop_actors_all(fuse_near_fn, &nr);
        a = nr.actor;
        if (a) coop_rd(a + COOP_ACTOR_POS, ap, 12);
    }
    // (never one this Link or a stand-in holds or has fused. It was refused within 0.6 m of any item in a Link's hand, by
    // place alone: a stone beside this Link's sword stayed, and was in both games)
    int coop_standin_item(uint64_t actor), coop_actor_placed(uint64_t a);   // (above; coop_world.c)
    CoopObj lg = *o;   // ("The session's destroys": kept where it is not taken now, and taken when it stands near this Link)
    lg.flags = COOP_OBJ_FUSED;
    int log = !a && obj_finite(o);   // (not one a Link or a stand-in holds or has fused: both fused it, both keep one)
    if (!a || coop_is_resident(a) || fuse_busy(a) || in_my_gear(a) || coop_standin_item(a) || !att_comp(a)) {   // (no attachment component: nothing a Fuse takes)
        uint32_t n = atomic_fetch_add(&n_fuse_missing, 1) + 1;
        if (n <= 20) rt_log("coop: fuse: player %d fused %s (key %08x): none of it here (%u so far)", from, o->name, o->id & ~COOP_OBJ_KEYED, n);
        if (log) glog_add(&lg, 0, from), atomic_fetch_add(&n_gl_took, 1);
        return;
    }
    // (the place this game has it at, or, for a placed one found by its key, the place its fuser told: it can have been
    // moved here, and near_sender measures the fuser's own Link against it)
    if (!near_sender(from, ap, 40.0f) && !(a == kf.actor[0] && coop_actor_placed(a) && near_sender(from, o->pos, 40.0f))) {
        uint32_t n = atomic_fetch_add(&n_fuse_far, 1) + 1;
        if (n <= 20) rt_log("coop: fuse: player %d fused %s (key %08x): its Link is over 40 m from this game's: refused (%u so far)", from, o->name, o->id & ~COOP_OBJ_KEYED, n);
        if (obj_finite(o)) glog_add(&lg, 0, from), atomic_fetch_add(&n_gl_took, 1);
        return;
    }
    gone_delete(c, a, "fused");
    dkilled_put(a);
    if (obj_finite(o)) glog_add(&lg, 1, 0), atomic_fetch_add(&n_gl_took, 1);
    took[took_n % 32].id = o->id, took[took_n % 32].from = from, took[took_n++ % 32].at = taken_tick ? taken_tick : 1;
    uint32_t n = atomic_fetch_add(&n_fuse_applied, 1) + 1;
    rt_log("coop: fuse: player %d fused %s (key %08x): this game's taken away (%u so far; %u refused far, %u not here)", from, o->name, o->id & ~COOP_OBJ_KEYED, n,
           atomic_load(&n_fuse_far), atomic_load(&n_fuse_missing));
}
// Whether the thing of that key went here by this game's own doing in the last 5 s: told already (dsent), or noted near
// this Link and not standing any more, and not set off on another game's word.
static int own_gone(uint32_t key) {
    for (int i = 0; i < 32; i++) if (dsent[i].key == key && dsent[i].at && dtick - dsent[i].at < 300) return 1;
    for (int i = 0; i < 512; i++) {
        int32_t st = 0;
        if (!dwatch[i].actor || dwatch[i].key != key || dkilled_has(dwatch[i].actor)) continue;
        if (dwatch[i].gen != act_id(dwatch[i].actor) || !coop_rd(dwatch[i].actor + COOP_ACTOR_STATE, &st, 4) || st > 6) return 1;
    }
    return 0;
}
static void destroy_apply(Cpu *c, const CoopObj *o, int from) {
    {   // at most 30 a second from each player (its sender sends at most 4 a scan, a scan every 10 ticks), the made
        // objects' notices among them (the lead's review: a repeated notice made bombs over and over)
        static uint64_t since[COOP_MAX_PLAYERS + 1];
        static int n[COOP_MAX_PLAYERS + 1];
        uint64_t now = plat_now_ns();
        if (from < 1 || from > COOP_MAX_PLAYERS || deny_name(o->name) || o->flags & COOP_OBJ_FUSED) return;   // (no destroy is a fuse: kind 7's)
        if (now - since[from] > 1000000000ull) since[from] = now, n[from] = 0;
        if (!(o->flags & COOP_OBJ_CUTPIECE) && n[from]++ >= 30) return;   // (a tree and its pieces count as one: the pieces are bound to its cut below)
    }
    if (!(o->id & COOP_OBJ_KEYED)) {   // (another player's made object killed there: its copy here set off, coop_players_death_seen)
        uint64_t bkey = (uint64_t)(uint32_t)from << 32 | o->id, now_ms = plat_now_ns() / 1000000;
        if (!isfinite(o->pos[0]) || !isfinite(o->pos[1]) || !isfinite(o->pos[2])) return;   // (a place that is no number: nothing)
        for (int i = 0; i < 16; i++) if (blown[i].key == bkey && now_ms < blown[i].until_ms) return;   // (set off already)
        for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
            Slot *s = &slots[i];
            if (s->state != LIVE || s->net_id != from) continue;
            for (int k = 0; k < COOP_OBJS; k++) {
                if (s->mir[k].id != o->id || !s->mir[k].actor) continue;
                if (s->mir[k].blowing || !copy_alive(s, k)) return;
                memcpy(s->mir[k].pos, o->pos, 12);
                copy_set_off(c, s, k, "the made");
                return;
            }
        }
        // (no copy of it here: made here at its place and set off at once, when this Link is within 150 m of it; farther,
        // this game has not loaded what it would strike)
        uint64_t me = coop_player_actor();
        float mp[3];
        int near = me && coop_rd(me + COOP_ACTOR_POS, mp, 12) &&
                   (mp[0] - o->pos[0]) * (mp[0] - o->pos[0]) + (mp[1] - o->pos[1]) * (mp[1] - o->pos[1]) + (mp[2] - o->pos[2]) * (mp[2] - o->pos[2]) < 150.0f * 150.0f;
        // (only an explosive: a shield or a board that broke there is not made here to break again; in the first test run
        // a broken Weapon_Shield_035 of the other game's was made here twice)
        int bomb = strstr(o->name, "Bomb") != NULL;
        // (recorded before the blast is asked: one notice of a number makes one blast here, whatever its request does)
        if (near && bomb) blown[blown_n % 16].key = bkey, blown[blown_n++ % 16].until_ms = now_ms + 10000;
        int made = near && bomb && blast_make(c, o->name, o->pos, 0, 0);
        int coop_enemy_loot_thrown_word(Cpu *c, const char *name, const float at[3]);   // (the thing a copy threw here is that one)
        if (!bomb && near && coop_enemy_loot_thrown_word(c, o->name, o->pos)) return;
        static int said_nc;
        if (said_nc++ < 40) rt_log("coop: player %d's made %s (number %u) went off or broke there: no copy of it here, %s (at %.1f %.1f %.1f)", from, o->name, o->id,
                                   made ? "one made here to go off" : !bomb ? "no explosive: nothing made" : near ? "none could be asked" : "farther than 150 m: nothing made", o->pos[0], o->pos[1], o->pos[2]);
        return;
    }
    if (o->flags & COOP_OBJ_CUTPIECE) glog_piece(o);   // ("The session's destroys": to its tree's entry; checked below for the making only)
    if (o->flags & COOP_OBJ_CUTPIECE) {   // ("A tree's cut": a piece, made here when its tree was deleted here by the notice)
        // (only that cut tree's _Stump or _Trunk, within 4 m of its place, each once per cut: a repeated packet makes
        // nothing twice, and no other name or place is made on a peer's word)
        for (int i = 0; i < 16; i++) {
            if (!cut_ok[i].valid || cut_ok[i].key != (o->id & ~COOP_OBJ_KEYED) || prop_tick - cut_ok[i].tick >= 120) continue;
            size_t tl = strlen(cut_ok[i].name);
            int bit = strncmp(o->name, cut_ok[i].name, tl) ? 0 : !strcmp(o->name + tl, "_Stump") ? 1 : !strcmp(o->name + tl, "_Trunk") ? 2 : 0;
            float d2 = (o->pos[0] - cut_ok[i].pos[0]) * (o->pos[0] - cut_ok[i].pos[0]) + (o->pos[1] - cut_ok[i].pos[1]) * (o->pos[1] - cut_ok[i].pos[1]) +
                       (o->pos[2] - cut_ok[i].pos[2]) * (o->pos[2] - cut_ok[i].pos[2]);
            if (!bit || (cut_ok[i].made & bit) || !(d2 <= 16.0f)) { atomic_fetch_add(&n_cut_pieces_failed, 1); return; }
            cut_ok[i].made |= (uint8_t)bit;
            cut_make(c, o);
            return;
        }
        return;
    }
    if (obj_finite(o) && coop_korok_left(o->name, o->pos, 0)) {   // (a Korok's puzzle this player is not at, or that was solved without them: coop_korok.c)
        static int said_kl;
        if (said_kl++ < 40) rt_log("coop: player %d destroyed %s (key %08x): a Korok's, this player not there: left", from, o->name, o->id & ~COOP_OBJ_KEYED);
        return;
    }
    KeyFind kf = {0};
    kf.key[0] = o->id & ~COOP_OBJ_KEYED, kf.name[0] = o->name, kf.n = 1;
    void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg);   // coop_world.c
    coop_actors_all(keyfind_fn, &kf);
    uint64_t a = kf.actor[0];
    if (o->flags & COOP_OBJ_CUT) {   // ("A tree's cut": its tree here by its key, or the live one of its name within 2 m)
        if (!tree_whole(o->name)) { atomic_fetch_add(&n_cut_missing, 1); return; }   // (a cut names a whole tree, nothing else)
        if (!a && isfinite(o->pos[0]) && isfinite(o->pos[1]) && isfinite(o->pos[2])) {
            TargetNear tn = {.name = o->name, .p = {o->pos[0], o->pos[1], o->pos[2]}, .best = 4.0f};
            coop_actors_all(target_near_fn, &tn);
            if ((a = tn.actor)) atomic_fetch_add(&n_cut_near, 1);
        }
        char tn2[48];
        int32_t tst = 0;
        float tp[3];
        if (!a || strcmp(coop_actor_name(a, tn2, sizeof tn2), o->name) || !coop_rd(a + COOP_ACTOR_STATE, &tst, 4) || tst < 2 || tst > 6 ||
            !coop_rd(a + COOP_ACTOR_POS, tp, 12) || !near_sender(from, tp, 40.0f)) {   // (as any placed object's destroy: its sender's Link within 40 m)
            atomic_fetch_add(&n_cut_missing, 1);
            trunk_note(o->id & ~COOP_OBJ_KEYED, from, o->life == 1);
            rt_log("coop: tree cut: player %d cut %s (key %08x): none standing here by its key or within 2 m, or its sender's Link over 40 m from it (cut here already, or not loaded): nothing made", from, o->name, o->id & ~COOP_OBJ_KEYED);
            if (obj_finite(o)) glog_add(o, 0, from), atomic_fetch_add(&n_gl_took, 1);   // ("The session's destroys": cut when it stands here)
            return;
        }
        gone_delete(c, a, "cut");
        int ci = cut_ok_at++ % 16;
        cut_ok[ci].key = o->id & ~COOP_OBJ_KEYED, cut_ok[ci].tick = prop_tick, cut_ok[ci].valid = 1, cut_ok[ci].made = 0;
        snprintf(cut_ok[ci].name, sizeof cut_ok[ci].name, "%s", o->name), memcpy(cut_ok[ci].pos, tp, 12);
        atomic_fetch_add(&n_cut_applied, 1);
        rt_log("coop: tree cut: player %d cut %s (key %08x): this game's deleted, its pieces made here", from, o->name, o->id & ~COOP_OBJ_KEYED);
        glog_add(o, 1, 0), atomic_fetch_add(&n_gl_took, 1);
        return;
    }
    char nm[48];
    int ktarget = !strncmp(o->name, "FldObj_KorokTarget", 18);   // (a Korok balloon or target: "E")
    // (one found by its key but already set off here, by an earlier break's nearest pick, or with no life left: the
    // nearest live one instead, so the second break does not ask a dead one's delete and leave its own alive; the
    // lead's review of e51a4e3df)
    if (a && ktarget) {
        int coop_life_of(uint64_t a);
        if (dkilled_has(a) || coop_life_of(a) <= 0) {
            uint32_t n = ++n_target_keydead;
            rt_log("coop: korok target: player %d's %s (key %08x) found here by its key already set off: the nearest live one sought (%u so far)",
                   from, o->name, o->id & ~COOP_OBJ_KEYED, n);
            a = 0;
        }
    }
    if (!a && ktarget && isfinite(o->pos[0]) && isfinite(o->pos[1]) && isfinite(o->pos[2])) {
        TargetNear tn = {.name = o->name, .p = {o->pos[0], o->pos[1], o->pos[2]}, .best = TARGET_NEAR_M * TARGET_NEAR_M};
        coop_actors_all(target_near_fn, &tn);
        if ((a = tn.actor)) {
            uint32_t n = ++n_target_near;
            rt_log("coop: korok target: player %d's %s (key %08x) not here by its key: the nearest of the name, %.1f m off, taken (%u so far)",
                   from, o->name, o->id & ~COOP_OBJ_KEYED, sqrtf(tn.best), n);
        }
    }
    // (never a Link's gear or a stand-in's, nor one of a name their gear has: a fused stick deleted in the other game
    // was told as destroyed, and the stand-in's held stick of that name broke here. Nor what
    // an enemy here holds or drives: in the tester's play of 2026-11-22 game 1's destroy of a Yiga vehicle's wing took
    // the life of game 2's wing glued in its own vehicle, "player 1 destroyed SpObj_LiftGeneratorWing_A_01 (key
    // 70d26726): set off here too"; its enemy's owner states what is left of it, coop_enemy_carry.c)
    float ap[3] = {0};
    // (one an enemy run here holds is applied after all: the player there broke the copy's part, and this game's gone
    // list then tells every other game: coop_enemy_carry.c "A part destroyed")
    int named = a && !strcmp(coop_actor_name(a, nm, sizeof nm), o->name);
    if (named && placed_guard(a)) {
        rt_log("coop: player %d destroyed %s (key %08x): one not to destroy here", from, o->name, o->id & ~COOP_OBJ_KEYED);
        return;
    }
    if (!named || !coop_rd(a + COOP_ACTOR_POS, ap, 12) || !near_sender(from, ap, ktarget ? TARGET_WATCH_M + 10.0f : 40.0f)) {   // (a Korok target is told from up to TARGET_WATCH_M)
        int coop_enemy_loot_thrown_word(Cpu *c, const char *name, const float at[3]);   // (what an enemy's copy threw here: its owner's broke)
        if (!named && obj_finite(o) && near_sender(from, o->pos, 100.0f) && coop_enemy_loot_thrown_word(c, o->name, o->pos)) return;
        rt_log("coop: player %d destroyed %s (key %08x): not here (or its sender's Link far from it)", from, o->name, o->id & ~COOP_OBJ_KEYED);
        { void coop_enemy_loot_yield(const char *by, const float at[3], int from); if (obj_finite(o) && from < coop_net_id() && own_gone(o->id & ~COOP_OBJ_KEYED)) coop_enemy_loot_yield(o->name, o->pos, from); }   // (broken here too, in the same moment: theirs is the drop that stays)
        if (!ktarget && obj_finite(o)) glog_add(o, 0, from), atomic_fetch_add(&n_gl_took, 1);   // ("The session's destroys": set off when it stands here; held to its sender's cap, its Link unchecked)
        return;
    }
    int coop_life_of(uint64_t a);
    int life = coop_life_of(a);
    placed_set_off(c, a);
    if (!ktarget) glog_add(o, 1, 0), atomic_fetch_add(&n_gl_took, 1);
    rt_log("coop: player %d destroyed %s (key %08x): set off here too (%s)", from, o->name, o->id & ~COOP_OBJ_KEYED, life > 0 ? "life taken" : "deleted");
}
// (destroy_apply's guards: never a Link's gear or a stand-in's, nor one of a name their gear has, nor, with
// what an enemy here holds or drives and does not run here; see destroy_apply)
static int placed_guard(uint64_t a) {
    char nm[48];
    int coop_enemy_arrow_fruit(uint64_t a), coop_enemy_holds(uint64_t actor), coop_carry_held_run_here(uint64_t a);
    coop_actor_name(a, nm, sizeof nm);
    int coop_actor_placed(uint64_t a);   // coop_world.c
    // (by name and nearness, fuse_on_held; a placed one, which no gear is, by itself)
    int held = coop_actor_placed(a) ? in_my_gear(a) || coop_standin_item(a) || fuse_busy(a) : fuse_on_held(a);
    return coop_is_resident(a) || !strncmp(nm, "Parasail", 8) || held || coop_enemy_arrow_fruit(a) ||
           (coop_enemy_holds(a) && !coop_carry_held_run_here(a));
}
static void placed_set_off(Cpu *c, uint64_t a) {   // (its life taken when it has one, so it breaks with its own effect; else deleted)
    int coop_life_of(uint64_t a);
    void coop_set_life(uint64_t a, int v);
    char nm[48];
    int tree = tree_whole(coop_actor_name(a, nm, sizeof nm)), stand = tree && tree_stands(a);
    uint64_t coop_enemy_hand_holder(uint64_t actor), hh = coop_enemy_hand_holder(a);   // coop_enemy_copy.c
    int coop_enemy_role(uint64_t actor);                                                // coop_enemy.c
    if (!hh || coop_enemy_role(hh) != 1) setoff_put(a);   // (its drop is the other game's: "A drop once"; not for what an enemy run here holds, whose copy's drop is not made)
    if (coop_life_of(a) > 0 && !stand) {   // (its own death then marks its record, as in the game it was destroyed in)
        uint64_t coop_actor_place_hash(uint64_t a), ph = coop_actor_place_hash(a);   // coop_world.c
        float gp[3] = {0};
        if (ph && coop_rd(a + COOP_ACTOR_POS, gp, 12)) gone_watch(a, act_no(a), coop_rd_ptr(a + 0x370), ph, nm, gp, "set off", 0);
        coop_set_life(a, 0);
        if (tree) lowfell[lowfell_n % 16].a = a, lowfell[lowfell_n % 16].no = act_no(a), lowfell[lowfell_n++ % 16].tick = prop_tick;
    } else gone_delete(c, a, "destroyed");
    dkilled_put(a);
}
// A tree whose life was taken by another game's word and which still stands a second later is deleted: the life alone has
// left one standing (build/moves-b12-Giant_Bone_Night; the tester's Hinox play). Why its component does not act on it
// is not read.
static void lowfell_tick(Cpu *c) {
    for (int i = 0; i < 16; i++) {
        int32_t st = 0;
        if (!lowfell[i].a || prop_tick - lowfell[i].tick < 60) continue;
        uint64_t a = lowfell[i].a;
        lowfell[i].a = 0;
        if (act_no(a) != lowfell[i].no || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) continue;
        static uint32_t n;
        char nm[48];
        if (n++ < 20) rt_log("coop: tree cut: %s still stands a second after its life was taken by another game's word: deleted (%u so far)", coop_actor_name(a, nm, sizeof nm), n);
        gone_delete(c, a, "left standing");
    }
}
// ---- Two games and one placed thing (a barrel, a crate, a boulder: every game has its own, its key alike). ----------------
// The game whose Link moved it states it (props[].touched) while it has it loaded and any Link is within 20 m, at rest too.
//   - Stated by two, the one in which it moves now has it: a thing one player moved and left could not be lifted or pushed by
//     the other, held at the first one's place each frame by the lower number's word. Both: the lower number at once. Neither:
//     the lower number after a second, so that a game which only kept it for its mover (below) has given it back by then.
//   - Lifted by this Link, it is put nowhere by another's word.
//   - At rest in its mover's game for 300 ticks (two and a half seconds) and here where it is there, this Link within 3 m of it and no other: it is
//     not held, so this Link can push it, and then this game states it.
//   - Its mover's game has no word of it any more and its Link is not near it, or is not heard (unloaded, loading, gone): the
//     game that still has it states it from then on, where it stands. The mover's own is made anew from the map [inferred:
//     main+0x5993d0's callers all take the placement] and is put where it was left as its Link comes back. One game at a time
//     takes it so (the lower number first, the next half a second on). For ADOPT_GIVE ticks after that its mover's word, however
//     the numbers are, is followed at once, unless this game's Link is at it: a stall of the link, or of its mover's game, is
//     over, the mover may have put it elsewhere meanwhile, and the place kept here must not win.
//   - Only a loose body (dynamic): a door or a lift one game's mechanism moved is not handed on.
#define KEY_S 120             // a second of ticks
#define ADOPT_AT 150          // ticks with no word of it
#define ADOPT_NEXT 60
#define ADOPT_GIVE (10 * KEY_S)
static int props_stays_moved(uint64_t a, const char *nm) {
    int coop_enemy_body_type(uint64_t body);
    return coop_enemy_body_type(main_body(a)) == 2 && !put_item(nm) && !tree_whole(nm);
}
static void undrive(uint64_t a) {
    for (int i = 0; i < 64; i++) if (driven[i].actor == a) driven[i].until = prop_tick - 1;
}
// Whether the place player `from` states of this thing changed in the last second.
static int key_reported(int k, int from, const float pos[3]) {
    float d2 = 0;
    for (int j = 0; j < 3; j++) d2 += (pos[j] - key_found[k].rep[j]) * (pos[j] - key_found[k].rep[j]);
    if (key_found[k].rep_from != from) key_found[k].rep_from = from, key_found[k].changed = prop_tick - 60, memcpy(key_found[k].rep, pos, 12);
    else if (d2 > 4e-4f) key_found[k].changed = prop_tick, memcpy(key_found[k].rep, pos, 12);
    return prop_tick - key_found[k].changed < 60;
}
// This game states it too: whether it follows player `from`'s word of it now (then it is this game's no more).
static int key_yields(uint64_t a, int theirs, int from) {
    for (int e = 0; e < PROPS_N; e++) {
        if (!prop_is(e, a)) continue;
        int mine = prop_tick - props[e].moved < 60;
        if (props[e].adopted && prop_tick - props[e].adopted < ADOPT_GIVE) {   // (kept for its mover, who states it again)
            props[e].touched = props[e].adopted = 0;
            continue;
        }
        if (mine != theirs ? mine : coop_net_id() < from) { props[e].clash = 0; return 0; }
        if (!mine && !theirs) {
            if (!props[e].clash || prop_tick - props[e].clash_last > KEY_S / 2) props[e].clash = prop_tick ? prop_tick : 1;
            props[e].clash_last = prop_tick;
            if (prop_tick - props[e].clash < KEY_S) return 0;
        }
        props[e].touched = props[e].adopted = props[e].clash = 0;
    }
    return 1;
}
static int key_rests(int k, uint64_t a, const float pos[3]) {
    float p[3], me[3], d2 = 0, m2 = 0;
    uint64_t l = coop_player_actor();
    if (prop_tick - key_found[k].changed < 300 || !l || !coop_rd(l + COOP_ACTOR_POS, me, 12) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return 0;
    for (int j = 0; j < 3; j++) d2 += (p[j] - pos[j]) * (p[j] - pos[j]), m2 += (p[j] - me[j]) * (p[j] - me[j]);
    return d2 < 0.09f && m2 < 9 && near2_net(p) > 9 && props_stays_moved(a, key_found[k].name);
}
static void key_adopt(int k) {
    uint64_t a = key_found[k].actor, age = 0;
    NetState st;
    int coop_actor_placed(uint64_t a), coop_enemy_holds(uint64_t actor);
    int heard = coop_net_remote(key_found[k].from, &st, &age) && age < 1000000000ull;
    float p[3];
    key_found[k].last = 0;
    if (!props_stays_moved(a, key_found[k].name) || !coop_actor_placed(a) || coop_enemy_holds(a) || fuse_busy(a) || !coop_rd(a + COOP_ACTOR_POS, p, 12) ||
        (heard && near_sender(key_found[k].from, p, 20.0f)) || prop_skip_send(key_found[k].name)) return;
    int e = -1;
    for (int i = 0; i < PROPS_N; i++) {
        if (prop_is(i, a)) { e = i; break; }
        if (e < 0 && (!props[i].actor || (prop_tick - props[i].seen > 30 && !props[i].made && !props[i].touched))) e = i;
    }
    if (e < 0 || (prop_is(e, a) && (props[e].made || props[e].touched))) return;
    memset(&props[e], 0, sizeof props[e]);
    props[e].actor = a, props[e].gen = act_id(a), props[e].key = key_found[k].key, props[e].seen = prop_tick - 1, props[e].moved = -1000, props[e].touched = 1, props[e].said = 1;
    props[e].adopted = prop_tick ? prop_tick : 1;
    memcpy(props[e].last, p, 12), snprintf(props[e].name, sizeof props[e].name, "%s", key_found[k].name);
    undrive(a);
    static uint32_t n;
    if (n++ < 40) rt_log("coop: %s (key %08x), which player %d moved, stands here at %.1f %.1f %.1f and no more in its game (%s): told from here now (%u so far)", key_found[k].name, key_found[k].key,
                         key_found[k].from, p[0], p[1], p[2], heard ? "its Link is elsewhere" : "not heard", n);
}
static void props_receive(Cpu *c) {
    static KeyFind kf;
    kf.n = 0;
    const CoopObj *want[COOP_MAX_PLAYERS * COOP_OBJS];
    static int want_from[COOP_MAX_PLAYERS * COOP_OBJS];
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        if (slots[i].state != LIVE || slots[i].source != SRC_NET) continue;
        for (int j = 0; j < COOP_OBJS; j++)
            if ((slots[i].objs_want[j].id & COOP_OBJ_KEYED) && !(slots[i].objs_want[j].flags & COOP_OBJ_ONENEMY)) {   // (fixed to an enemy: fix_receive)
                want[kf.n] = &slots[i].objs_want[j], want_from[kf.n] = slots[i].net_id;
                kf.key[kf.n] = slots[i].objs_want[j].id & ~COOP_OBJ_KEYED, kf.actor[kf.n] = 0, kf.name[kf.n] = slots[i].objs_want[j].name, kf.n++;
            }
    }
    fix_receive(c);   // (the objects fixed to an enemy another game runs)
    // (props_hold runs after this tick's reports, at the end: run first, it put each reported object at the place of
    // the report before, and the new report was then dropped as the same world time; code review, 2026-11-06)
    if (!kf.n) { props_hold(c); return; }
    int need = 0;
    for (int i = 0; i < kf.n; i++) need |= !(kf.actor[i] = key_cached(kf.key[i], want[i]->name));
    static int last_scan = -1000;
    if (need && prop_tick - last_scan >= 15) {   // every actor, at rest too: at most twice a second
        void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg);   // coop_world.c
        last_scan = prop_tick;
        { void coop_actors_recent(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg); coop_actors_recent(keyfind_fn, &kf); }   // (the shared look: coop_world.c)
        for (int i = 0; i < kf.n; i++)
            if (kf.actor[i] && !key_cached(kf.key[i], want[i]->name)) {
                static int slot;
                key_found[slot].key = kf.key[i], key_found[slot].actor = kf.actor[i], key_found[slot].gen = act_id(kf.actor[i]), key_found[slot].last = key_found[slot].rest = key_found[slot].rep_from = 0;
                coop_actor_name(kf.actor[i], key_found[slot].name, sizeof key_found[slot].name);
                slot = (slot + 1) % 128;
            }
    }
    for (int i = 0; i < kf.n; i++) {
        uint64_t a = kf.actor[i];
        static uint32_t said[64];
        static int n_said;
        int known = 0;
        for (int k = 0; k < n_said; k++) known |= said[k] == kf.key[i];
        if (!known && n_said < 64 && (a || last_scan == prop_tick)) {
            said[n_said++] = kf.key[i];
            rt_log("coop: a co-op player moves %s (key %08x)%s", want[i]->name, kf.key[i], a ? "" : ", not updated here: a copy");
        }
        if (!a) {
            if (last_scan == prop_tick && !key_missing(kf.key[i])) {   // a scan of every actor found none
                static int missing_next;   // (a ring: once full, each new key took slot 0, code review 2026-11-06)
                if (missing_n < 64) missing_key[missing_n++] = kf.key[i];
                else missing_key[missing_next++ % 64] = kf.key[i];
            }
            continue;
        }
        {   // only what that player's game may move: a kind it sends (prop_skip), here and going to within 100 m of its Link
            float ap[3];   // (not so: not moved here, so its copy, if one is shown, stays)
            if (deny_name(want[i]->name) || !coop_rd(a + COOP_ACTOR_POS, ap, 12) || !near_sender(want_from[i], ap, 100.0f) ||
                !near_sender(want_from[i], want[i]->pos, 100.0f)) continue;
        }
        // (its own one is here: no longer missing, so the copy made while it was not loaded goes. Kept missing for good, a
        // placed thing that loaded here after another player had moved it stood beside its copy, both at that player's place)
        for (int k = 0; k < missing_n; k++)
            if (missing_key[k] == kf.key[i]) {
                missing_key[k] = missing_key[--missing_n];
                static uint32_t n_back;
                if (n_back++ < 20) rt_log("coop: %s (key %08x) is here now: no longer shown as a copy (%u such)", want[i]->name, kf.key[i], n_back);
                break;
            }
        if (part_or_followed(a)) continue;   // (a build's part, or a followed device: the core's, plan 44.2 item 1)
        if (coop_korok_left_of(a, want[i]->name, want[i]->pos, 0)) continue;   // (a Korok's puzzle this player is not at, or that was solved without them: coop_korok.c)
        { int coop_enemy_holds(uint64_t actor); if (coop_enemy_holds(a)) continue; }   // (an enemy's: its enemy's owner places it, coop_enemy_carry.c)
        int k = 0;
        while (k < 128 && !key_is(k, a)) k++;
        if (k == 128) continue;   // (found and pushed out of the table again in this pass: the next has it)
        int theirs = key_reported(k, want_from[i], want[i]->pos), mine = my_report(a);
        if (link_lifts() == a) { undrive(a); continue; }   // (in this Link's hands: prop_fn sends it, and the game that had moved it yields)
        if (mine && !key_yields(a, theirs, want_from[i])) continue;   // this game sends it too, and wins
        // the last place sent, for after the reports stop
        memcpy(key_found[k].pos, want[i]->pos, 12), memcpy(key_found[k].q, want[i]->q, 16), key_found[k].last = prop_tick, key_found[k].from = want_from[i];
        if (key_rests(k, a, want[i]->pos)) { key_found[k].rest = prop_tick, undrive(a); continue; }
        set_driven(a);
        force_to(c, a, want[i]->pos, want[i]->q);
    }
    props_hold(c);
}
// The owner sends a moved object until 1 s after it stops; its copy here, moved by this game's physics in between,
// rolled on for 2 m after; held 2 s, it still slid 1 m down the slope after that (props test, 2026-11-05). For 5 s
// after the last report it is held at the last place sent.
static void props_hold(Cpu *c) {
    for (int k = 0; k < 128; k++) {
        int age = prop_tick - key_found[k].last;
        int turn = ADOPT_AT + ADOPT_NEXT * coop_net_id();   // (when this game may take it: the lower number first)
        if (!key_found[k].actor || !key_found[k].last || age < 1 || age > turn + 10) continue;
        if (!key_cached(key_found[k].key, key_found[k].name) || part_or_followed(key_found[k].actor)) continue;
        if (my_report(key_found[k].actor)) { key_found[k].last = 0; continue; }   // (this game's word of it now)
        if (age > turn) { key_adopt(k); continue; }
        if (age > ADOPT_AT) continue;
        if (link_lifts() == key_found[k].actor || key_found[k].rest == key_found[k].last) { undrive(key_found[k].actor); continue; }
        // (nor one this Link holds or rewinds: held at the other game's last place for 5 s, a grab or a Recall of it in
        // that time was pulled back every tick)
        if (coop_hand_has(key_found[k].actor, RECALL_SITE_HOLD)) continue;
        { int coop_enemy_holds(uint64_t actor); if (coop_enemy_holds(key_found[k].actor)) continue; }
        set_driven(key_found[k].actor);
        force_to(c, key_found[k].actor, key_found[k].pos, key_found[k].q);
    }
}
static int obj_take_over(Slot *s, int k) {
    uint64_t a = s->mir[k].actor;
    const char *nm = s->mir[k].name;
    // (not an arrow, a beam, a fused material, the paraglider or one going off: those follow their owner's Link)
    if (!copy_alive(s, k) || s->mir[k].blowing || (s->mir[k].flags & (COOP_OBJ_LOCAL | COOP_OBJ_ONLINK | COOP_OBJ_FUSED)) ||
        strstr(nm, "Arrow") || is_beam(nm) || !strncmp(nm, "Parasail", 8) || !strcmp(nm, "PlayerBeam"))
        return 0;
    // (nor a part of a build: the build's own TAKE and GRANT decide who runs it; taken as an object, the part left its
    // build in one game and was sent by a number no game made, review 2 finding 13)
    int coop_ctn_part(uint64_t a);
    if (coop_ctn_part(a)) return 0;
    int e = -1;
    for (int i = 0; i < PROPS_N && e < 0; i++) if (props[i].actor == a) props[i].actor = 0;
    for (int i = 0; i < PROPS_N && e < 0; i++) if (!props[i].actor) e = i;
    if (e < 0) return 0;
    memset(&props[e], 0, sizeof props[e]);
    props[e].actor = a, props[e].gen = act_id(a), props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick - 10, props[e].seen = prop_tick;
    props[e].near_me = 1, props[e].moved = prop_tick;
    snprintf(props[e].name, sizeof props[e].name, "%s", nm);
    coop_rd(a + COOP_ACTOR_POS, props[e].last, 12);
    int f = 0;   // (the old number not made again while its old owner still sends it)
    for (int i = 0; i < 32; i++) if (taken[i].until < taken[f].until) f = i;
    taken[f].owner = s->net_id, taken[f].id = s->mir[k].id, taken[f].until = taken_tick + 300, taken[f].cap = taken_tick + 1800, taken[f].first = taken[f].told = taken_tick;
    CoopObj o = {.id = s->mir[k].id, .flags = (uint8_t)s->net_id};
    snprintf(o.name, sizeof o.name, "handed over");
    memcpy(&o.pos[0], &props[e].id, 4);
    uint8_t pk[4 + sizeof o];
    uint16_t h[2] = {1, 2};
    memcpy(pk, h, 4), memcpy(pk + 4, &o, sizeof o);
    coop_net_objs_send(pk, sizeof pk);
    { void coop_star_taken_over(uint64_t a); coop_star_taken_over(a); }   // coop_star.c
    rt_log("coop: slot %d: the copy of %s (%08x) is held here: this game's now (number %u), its owner is told", (int)(s - slots), nm, s->mir[k].id, props[e].id);
    s->mir[k].state = 0, s->mir[k].actor = 0;
    return 1;
}
// The old owner's side: its object (by its number, or by key for a placed one it moved) is the new owner's now. Its
// actor stays where it is and becomes the copy of the new number, in a mirror slot taken with it.
static void obj_handover_apply(const CoopObj *o, int from) {
    uint32_t nid = 0;
    memcpy(&nid, &o->pos[0], 4);
    Slot *ns = slot_for(SRC_NET, from);
    if (o->flags != coop_net_id() || !nid || !ns) return;
    if (away_drop(o->id)) rt_log("coop: away: player %d took my object %u, which this game had unloaded: theirs now", from, o->id);
    for (int i = 0; i < PROPS_N; i++) {
        if (!props[i].actor || !prop_alive(i) ||
            !((props[i].made && props[i].id == o->id) ||
              (!props[i].made && (o->id & COOP_OBJ_KEYED) && (COOP_OBJ_KEYED | (props[i].key & ~COOP_OBJ_KEYED)) == o->id)))
            continue;
        int k = 0;
        while (k < COOP_OBJS && ns->mir[k].state) k++;
        if (k == COOP_OBJS) {
            rt_log("coop: player %d took my %s (%08x): no free copy slot for it here, left as mine", from, props[i].name, o->id);
            return;
        }
        uint64_t a = props[i].actor;
        memset(&ns->mir[k], 0, sizeof ns->mir[k]);
        ns->mir[k].id = nid, ns->mir[k].state = 3, ns->mir[k].actor = a, ns->mir[k].gen = act_id(a), ns->mir[k].ticks = COPY_WARMUP;
        ns->mir[k].keep_until = taken_tick + 60;
        snprintf(ns->mir[k].name, sizeof ns->mir[k].name, "%s", props[i].name);
        coop_rd(a + COOP_ACTOR_POS, ns->mir[k].pos, 12), coop_rd(a + COOP_ACTOR_ROT, ns->mir[k].rot, 36);
        copies_live[ns - slots]++;
        props[i].actor = 0;
        rt_log("coop: player %d took my %s (%08x) with Ultrahand: it is theirs now (their number %u), mine follows it", from, ns->mir[k].name, o->id, nid);
        return;
    }
}
// Test (TOTK_COOP_TEST_PICKUP=1, or =sword for a Weapon_Sword_001, both games on the 100% save; pickup_b_3rd.txt in game B): at 21 s both Links are
// put on the flat ground the fan test uses, 1.2 m apart and facing each other (player 1 at z 1510.2 facing +z, the
// other at z 1511.4 facing -z); at 22 s player 1 makes an apple (Item_Fruit_A) between them, 0.5 m from the other;
// from 22 s to 40 s every 15 ticks both games log each Item_ actor within 3 m: the original, its copy, and whether
// the copy is still there after B tries to pick it up.
static void pickup_test(Cpu *c, uint64_t me) {
    static int on = -1, made;
    static _Alignas(16) uint8_t handle[0x40], link[0x40];
    if (on < 0) on = cfg_get("TOTK_COOP_TEST_PICKUP") != NULL;
    if (!on) return;
    double now = frame_step_world_us() / 1e6;
    float p[3], r[9];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(me + COOP_ACTOR_ROT, r, 36)) return;
    static int put;
    if (!put && now > 21) {
        float m1[12] = {1, 0, 0, 31.5f, 0, 1, 0, 1514.8f, 0, 0, 1, 1510.2f}, m2[12] = {-1, 0, 0, 31.5f, 0, 1, 0, 1514.8f, 0, 0, -1, 1511.4f};
        coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)(coop_net_id() == 1 ? m1 : m2), 0, 0);
        put = 1;
    }
    if (coop_net_id() == 1 && !made && now > 22) {
        float at[3] = {31.5f, 1515.0f, 1510.9f}, rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        const char *what = !strcmp(cfg_get("TOTK_COOP_TEST_PICKUP"), "sword") ? "Weapon_Sword_001" : "Item_Fruit_A";
        made = coop_request_create(c, what, at, rot, handle) ? 1 : 0;
        rt_log("coop: test: pickup: %s asked for at %.2f %.2f %.2f (%d)", what, at[0], at[1], at[2], made);
    }
    if (made == 1 && coop_handle_status(handle) == 3) {
        uint64_t ref, a = coop_claim(c, handle, link, &ref);
        made = 2;
        rt_log("coop: test: pickup: apple is here (%llx)", (unsigned long long)a);
    }
    static int near_put;   // the other game: at 28.5 s (the apple rolls 9 m down to rest) its Link 0.5 m from the copy, facing it
    if (coop_net_id() != 1 && !near_put && now > 28.5)
        for (int k = 0; k < COOP_OBJS && !near_put; k++)
            if (slots[0].mir[k].state == 3 && pickable(slots[0].mir[k].name)) {
                float q[3];
                if (!coop_rd(slots[0].mir[k].actor + COOP_ACTOR_POS, q, 12)) continue;
                float m[12] = {0, 0, 1, q[0] - 0.5f, 0, 1, 0, q[1] + 0.1f, -1, 0, 0, q[2]};   // facing +x
                coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)m, 0, 0);
                near_put = 1;
                rt_log("coop: test: pickup: this Link put by the copy at %.2f %.2f %.2f", q[0], q[1], q[2]);
            }
    static int t;
    if (now < 22 || now > 40 || ++t % 15) return;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS; k++)
            if (slots[i].mir[k].state && pickable(slots[i].mir[k].name)) {
                char nm[48] = "";
                float q[3] = {0};
                uint64_t a = slots[i].mir[k].actor;
                if (a) coop_actor_name(a, nm, sizeof nm), coop_rd(a + COOP_ACTOR_POS, q, 12);
                rt_log("coop: test: pickup %.2f s: copy %u state %d actor %llx (%s) at %.2f %.2f %.2f", now, slots[i].mir[k].id,
                       slots[i].mir[k].state, (unsigned long long)a, nm, q[0], q[1], q[2]);
            }
    for (int e = 0; e < PROPS_N; e++)
        if (props[e].actor && props[e].made && pickable(props[e].name)) {
            char nm[48] = "";
            float q[3] = {0};
            coop_actor_name(props[e].actor, nm, sizeof nm), coop_rd(props[e].actor + COOP_ACTOR_POS, q, 12);
            rt_log("coop: test: pickup %.2f s: mine %u actor %llx (%s) at %.2f %.2f %.2f, seen %d ticks ago", now, props[e].id,
                   (unsigned long long)props[e].actor, nm, q[0], q[1], q[2], prop_tick - props[e].seen);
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
// re-notes "The hit's mark on the device": +0x1a4 state, +0x1c8 the attacker's id, +0x1d0 flags, +0x1d8 type, +0x1dc
// power, +0x1fc the hit place) for this Link and each co-op Link, logged when +0x1a4 turns nonzero, with the life: what
// an enemy's hit leaves on a frozen proxy (its update, which takes the record, does not run) against this Link's.
int coop_life_of(uint64_t a);   // coop_world.c
static void link_hit_test(uint64_t me) {
    static int on = -1;
    if (on < 0) on = cfg_get("TOTK_COOP_TEST_LINKHIT") != NULL;
    if (!on) return;
    static uint32_t last[COOP_MAX_PLAYERS + 1];
    static int said;
    for (int i = 0; i <= COOP_MAX_PLAYERS && said < 60; i++) {
        uint64_t a = i == COOP_MAX_PLAYERS ? me : slots[i].actor;
        if (!a || (i < COOP_MAX_PLAYERS && slots[i].state != LIVE)) continue;
        uint64_t dc = coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x2f8);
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
// ---- world objects on the network (OBJS packets, coop_net.c). In the 30-a-second state, 24 objects were already
// 1.8 KB a packet; now an object is sent when it moved (1 cm) or turned, again once a second while it rests, and
// once with an empty name when it is gone; up to 100 entries a tick, COOP_OBJS_PER_PACKET to a packet. A receiver
// forgets an object not heard of for 2.5 s (a lost "gone").
#define OBJS_REFRESH 30
#define OBJS_PER_TICK 100
static struct { uint32_t id; float pos[3], q[4]; int tick, here; uint8_t flags; char att[COOP_FUSE_NAME]; } objs_sent[COOP_OBJS];
static int objs_sent_n, objs_tick;
static void objs_send(const CoopObj *cur, int n) {
    static uint8_t pk[COOP_OBJS_PACKET_MAX];
    int in_pk = 0, budget = OBJS_PER_TICK;
    objs_tick++;
#define OBJS_PUT(o) do { memcpy(pk + 4 + in_pk * sizeof(CoopObj), (o), sizeof(CoopObj)); \
        if (++in_pk == COOP_OBJS_PER_PACKET) { uint16_t h[2] = {(uint16_t)in_pk, 0}; memcpy(pk, h, 4); \
            coop_net_objs_send(pk, 4 + in_pk * (int)sizeof(CoopObj)); in_pk = 0; } budget--; } while (0)
    for (int j = 0; j < objs_sent_n; j++) objs_sent[j].here = 0;
    // Marked here first, all of them: marked only by the loop that stops at the budget, the ones after it went for
    // gone, unsaid, and were sent as new the next tick (code review, 2026-11-06).
    for (int i = 0; i < n; i++)
        for (int j = 0; j < objs_sent_n; j++)
            if (objs_sent[j].id == cur[i].id) { objs_sent[j].here = 1; break; }
    for (int pass = 0; pass < 2; pass++)   // what changed first, then the once-a-second refreshes
        for (int i = 0; i < n && budget > 0; i++) {
            const CoopObj *o = &cur[i];
            int j = 0;
            while (j < objs_sent_n && objs_sent[j].id != o->id) j++;
            if (j < objs_sent_n) objs_sent[j].here = 1;
            int changed = j == objs_sent_n;
            if (!changed) {
                float dx = o->pos[0] - objs_sent[j].pos[0], dy = o->pos[1] - objs_sent[j].pos[1], dz = o->pos[2] - objs_sent[j].pos[2];
                float dq = fabsf(o->q[0] - objs_sent[j].q[0]) + fabsf(o->q[1] - objs_sent[j].q[1]) + fabsf(o->q[2] - objs_sent[j].q[2]) +
                           fabsf(o->q[3] - objs_sent[j].q[3]);
                changed = dx * dx + dy * dy + dz * dz > 1e-4f || dq > 2e-3f || strcmp(objs_sent[j].att, o->att) || objs_sent[j].flags != o->flags;
            }
            int due = !changed && objs_tick - objs_sent[j].tick >= OBJS_REFRESH;
            if (pass == 0 ? !changed : !due) continue;
            if (j == objs_sent_n) {
                if (objs_sent_n == COOP_OBJS) continue;
                objs_sent_n++, objs_sent[j].here = 1;
            }
            objs_sent[j].id = o->id, objs_sent[j].tick = objs_tick, objs_sent[j].flags = o->flags;
            memcpy(objs_sent[j].pos, o->pos, 12), memcpy(objs_sent[j].q, o->q, 16), memcpy(objs_sent[j].att, o->att, sizeof objs_sent[j].att);
            OBJS_PUT(o);
        }
    for (int j = 0; j < objs_sent_n;) {   // gone: said once, then forgotten
        if (objs_sent[j].here) { j++; continue; }
        if (budget <= 0) { j++; continue; }   // said when there is room (forgotten unsaid, its copy stayed)
        CoopObj gone = {.id = objs_sent[j].id};
        OBJS_PUT(&gone);
        objs_sent[j] = objs_sent[--objs_sent_n];
    }
    if (in_pk) {
        uint16_t h[2] = {(uint16_t)in_pk, 0};
        memcpy(pk, h, 4);
        coop_net_objs_send(pk, 4 + in_pk * (int)sizeof(CoopObj));
    }
#undef OBJS_PUT
}
// ---- What a leaving player's enemies dropped (the tester, 2026-11-30: "They stay") --------------------------------------
// A drop is its owner's game's made object, shown elsewhere as copies, and every copy went with its owner. Now a drop
// (COOP_OBJ_DROP in its listing: what an enemy, a broken thing or a dragon left, coop_enemy_loot.c) stays with the players
// who go on:
// - The leave. A clean leave (LEAVE), a crash or a lost link (6 s without a state) and this game's own end of session all
//   come to mir_release_all. A silent owner's drops are kept listed until then (objs_receive: unheard for 1.25 s they went
//   before the leave was known). One game takes each over: of the players still here the one with the lowest number; the
//   others keep their copy as it is until that game's claim comes, or take it themselves 2 s on. The copy itself, where it
//   stands, becomes the taker's made object (its number, listing and pick-up are as any made object's), and another's copy
//   becomes the copy of that, so nothing is made anew. A drop this game had not made its copy of yet is made by the taker.
// - What it is: a copy is made with its weapon's durability, its modifier and its fused material (weapon_create), a chest
//   with its drop table and drop actor (coop_chest.c), each item is one actor. A drop of a copy enemy's own hand that was
//   paired with its owner's (adopted) has another modifier than the owner's: it is made anew when they differ.
// - Coming back. Each game states its world, a random number drawn once a process (a player's number and its incarnation
//   change with every join), and names a drop by its owner's world and number. A player who was only cut off lists its own
//   still lying: the taker's becomes a copy of that again, in place. One this game's player picked up meanwhile: the owner
//   is told, as of any pick-up (take_note), and its own goes. One the owner picked up or broke meanwhile: it says so
//   (drop_gone), and the taker's goes. Both picked it up: each keeps its own, which nothing can undo. A process begun anew
//   has another world: nothing of the old one lies in it.
// - Two takers (each saw the other's leave as well, or neither the lowest): the claims meet, the lower number's stays.
// - Not these: what the leaving player threw, dropped or held, its arrows, bombs and devices (made, not drops), its
//   stand-in's gear (no objects), what its auto placement made (this game's own makes those now), what an enemy holds (the
//   enemy sync's). They go as before.
// - A travel or an unload is no leave: "A drop whose owner goes away", below.
// What travels: OBJS kind 9, entries of a CoopObj (flags: what it says; pos[0]: the number; q: the world; id: the
// sender's number). Checked: a world is its sender's word about itself alone and no other player here may have it, a
// claim on a player's drop counts only while that player is not heard, one pick-up's word only of the sender's own.
#define KIND_LEFT 9
enum { LEFT_HELLO = 1, LEFT_CLAIM, LEFT_GONE, LEFT_AWAY };   // (LEFT_AWAY: "A drop whose owner goes away")
enum { L_FREE, L_MINE, L_DONE, L_OTHER, L_WAIT, L_MAKE };   // taken over here; picked up or broken here since; another's; the claim waited for; being made
#define LEFT_N 128
static struct {
    uint64_t w, by_w, actor;           // its owner's world; who has it now (L_OTHER); its actor here
    uint32_t n, by_n, my_n, gen;       // its owner's number; the number it has there; this game's
    int st, owner, at, tries;          // owner: its owner's player number then; at: left_now of its state
    int unl;                           // taken over from an owner that unloaded it: its number never comes back, whatever late packet lists it
    int say, thrown;                   // say: its claim said until then, its owner here or not; thrown: no drop, what its owner's player put there
    char name[48], att[COOP_FUSE_NAME];
    float pos[3], rot[9];
    int32_t life, att_life, ex;
} left_[LEFT_N];
static int left_now, left_say;   // ticks; until when the claims are said again
static _Atomic uint32_t n_left_took, n_left_made, n_left_back, n_left_yield, n_left_lost;
static uint64_t left_world(void) {
    static uint64_t w;
    while (!w) {
        w = plat_unix_time_ns() ^ ((uint64_t)plat_process_id() << 40) ^ plat_now_ns() * 0x9e3779b97f4a7c15ull;
        w = (w ^ (w >> 30)) * 0xbf58476d1ce4e5b9ull, w = (w ^ (w >> 27)) * 0x94d049bb133111ebull, w ^= w >> 31;
    }
    return w;
}
static int left_find(uint64_t w, uint32_t n) { for (int i = 0; i < LEFT_N; i++) if (left_[i].st && w && left_[i].w == w && left_[i].n == n) return i; return -1; }
static int left_new(uint64_t w, uint32_t n) {
    int f = -1;
    for (int i = 0; i < LEFT_N && f < 0; i++) if (!left_[i].st) f = i;
    for (int i = 0; i < LEFT_N && f < 0; i++) if (left_[i].st == L_OTHER) f = i;
    for (int i = 0; i < LEFT_N && f < 0; i++) if (left_[i].st == L_DONE) f = i;
    if (f < 0) return -1;
    memset(&left_[f], 0, sizeof left_[f]);
    left_[f].w = w, left_[f].n = n, left_[f].at = left_now;
    return f;
}
static int left_unloaded(const Slot *s, uint32_t n) { int i = left_find(s->world, n); return i >= 0 && left_[i].unl; }
static Slot *left_slot(uint64_t w) {   // the player here whose world that is
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) if (w && slots[i].world == w && slots[i].source == SRC_NET && slots[i].state != FREE && slots[i].state != LET_GO) return &slots[i];
    return NULL;
}
static int left_first(void) {   // the lowest player number here (this game's own when it is in no session)
    int me = coop_net_on() ? coop_net_id() : 0;
    for (int id = 1; me && id < me; id++) {
        NetState st;
        uint64_t age = 0;
        if (coop_net_remote(id, &st, &age) && age < 2000000000ull) return id;
    }
    return me;
}
static int left_alive(int i) {
    int32_t st = 0;
    return left_[i].actor && act_id(left_[i].actor) == left_[i].gen && coop_rd(left_[i].actor + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6;
}
// This game's own drops that were picked up or broken here, by their numbers (coop_life.c's delete hook, any thread; a
// weapon taken into this Link's gear is no delete). Said to a player who comes, which may have taken one over.
#define DROP_GONE_N 128
static uint32_t drop_gone[DROP_GONE_N];
static unsigned drop_gone_n;
static PlatMutex drop_gone_lk = PLAT_MUTEX_INIT;
static int drop_gone_has(uint32_t n) {
    int had = 0;
    plat_mutex_lock(&drop_gone_lk);
    for (int i = 0; i < DROP_GONE_N && !had; i++) had = n && drop_gone[i] == n;
    plat_mutex_unlock(&drop_gone_lk);
    return had;
}
static void drop_gone_put(uint32_t n) {
    if (!n || drop_gone_has(n)) return;
    plat_mutex_lock(&drop_gone_lk);
    drop_gone[drop_gone_n++ % DROP_GONE_N] = n;
    plat_mutex_unlock(&drop_gone_lk);
}
static void unload_seen(uint64_t a, uint32_t reason, int ours);   // ("A drop whose owner goes away", below)
void coop_players_drop_deleted(uint64_t a, uint32_t reason, int ours) {   // (a delete request's entry: reason 0 is a pick-up's or a break's, 3 to 6 an unload's; ours: this code's call, which passes 3 as well)
    if (a) unload_seen(a, reason, ours);
    { void coop_star_deleted(uint64_t a, uint32_t reason, int ours); coop_star_deleted(a, reason, ours); }   // coop_star.c
    if (reason || !a) return;
    for (int e = 0; e < PROPS_N; e++) if (props[e].actor == a && props[e].made && props[e].drop && props[e].gen == act_id(a)) drop_gone_put(props[e].id);
}
// Whether another game's drop of this number is not to be made here now: its world not stated yet (5 s at most).
static int left_hold(const Slot *s, const CoopObj *o) { return (o->flags & COOP_OBJ_DROP) && !s->world && s->live_ticks < 300; }
static void left_fill(int i, const char *name, const char *att, const float pos[3], const float rot[9], int32_t life, int32_t att_life, int32_t ex) {
    snprintf(left_[i].name, sizeof left_[i].name, "%s", name), snprintf(left_[i].att, sizeof left_[i].att, "%s", att);
    memcpy(left_[i].pos, pos, 12), memcpy(left_[i].rot, rot, 36);
    left_[i].life = life, left_[i].att_life = att_life, left_[i].ex = ex;
}
// Its actor here, from now on this game's made object and a drop of this game's. 0: no room in the table.
static int left_mine(int i) {
    uint64_t a = left_[i].actor;
    int e = -1;
    for (int j = 0; j < PROPS_N; j++) if (props[j].actor == a) props[j].actor = 0;
    for (int j = 0; j < PROPS_N && e < 0; j++) if (!props[j].actor) e = j;
    if (e < 0) return 0;
    memset(&props[e], 0, sizeof props[e]);
    props[e].actor = a, props[e].gen = act_id(a), props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick - 10, props[e].seen = prop_tick;
    props[e].near_me = 1, props[e].moved = prop_tick, props[e].loot = props[e].drop = !left_[i].thrown;
    snprintf(props[e].name, sizeof props[e].name, "%s", left_[i].name);
    if (!coop_rd(a + COOP_ACTOR_POS, props[e].last, 12)) memcpy(props[e].last, left_[i].pos, 12);
    for (int k = 0; k < 64; k++) if (driven[k].actor == a) driven[k].actor = 0;
    void coop_enemy_loot_adopt(uint64_t a);   // coop_enemy_loot.c
    coop_enemy_loot_adopt(a);
    left_[i].my_n = props[e].id, left_[i].st = L_MINE, left_[i].at = left_now;
    if (coop_chest_name(left_[i].name)) coop_chest_move(left_[i].owner, left_[i].n, coop_net_id(), props[e].id);
    // (a drop the leaving game had itself taken over from a third: that one's name for it is ours to know as well)
    for (int j = 0; j < LEFT_N; j++)
        if (j != i && left_[j].st == L_OTHER && left_[j].by_w == left_[i].w && left_[j].by_n == left_[i].n)
            left_[j].st = L_MINE, left_[j].actor = a, left_[j].gen = left_[i].gen, left_[j].my_n = props[e].id, left_[j].at = left_now;
    uint32_t n = atomic_fetch_add(&n_left_took, 1) + 1;
    if (n <= 100) rt_log("coop: left: player %d's %s (number %u) stays: this game's now (number %u; %u so far)", left_[i].owner, left_[i].name, left_[i].n, props[e].id, n);
    left_say = left_now + 600;
    return 1;
}
// An actor here is, from now on, the copy of a player's object n (as a hand-over's: obj_handover_apply).
static int left_copy_of(Slot *ns, uint32_t n, uint64_t a, const char *name) {
    int k = 0;
    while (k < COOP_OBJS && ns->mir[k].state) k++;
    if (k == COOP_OBJS) return 0;
    for (int j = 0; j < PROPS_N; j++) if (props[j].actor == a) props[j].actor = 0;
    memset(&ns->mir[k], 0, sizeof ns->mir[k]);
    ns->mir[k].id = n, ns->mir[k].state = 3, ns->mir[k].actor = a, ns->mir[k].gen = act_id(a), ns->mir[k].ticks = COPY_WARMUP, ns->mir[k].flags = COOP_OBJ_DROP;
    ns->mir[k].keep_until = taken_tick + 180;
    snprintf(ns->mir[k].name, sizeof ns->mir[k].name, "%s", name);
    coop_rd(a + COOP_ACTOR_POS, ns->mir[k].pos, 12), coop_rd(a + COOP_ACTOR_ROT, ns->mir[k].rot, 36);
    uint64_t at = strncmp(name, "Weapon_", 7) ? 0 : gear_attachment(a);
    if (at) coop_actor_name(at, ns->mir[k].att_name, sizeof ns->mir[k].att_name);
    ns->mir[k].life_set = 3;
    copies_live[ns - slots]++;
    return 1;
}
static int left_in_use(uint64_t a) {   // in a hand here: this Link's gear, its Ultrahand, fused to its gear, an enemy's
    uint64_t coop_enemy_hand_holder(uint64_t actor);   // coop_enemy_copy.c
    return in_my_gear(a) || coop_held_here(a) || fuse_busy(a) || link_lift_holds(a) || coop_enemy_hand_holder(a) != 0;
}
static void left_forget(uint64_t a) { for (int j = 0; j < LEFT_N; j++) if (a && left_[j].actor == a) left_[j].st = L_FREE, left_[j].actor = 0; }
// (mir_release_all: player s goes) its copy k here, or the one wanted. 1: kept or taken over, nothing of it to delete.
static int left_take(Cpu *c, Slot *s, int k) {
    if (!(s->mir[k].flags & COOP_OBJ_DROP) || s->mir[k].blowing || !s->mir[k].state) return 0;
    if (!strcmp(s->mir[k].name, "FldObj_ShootingStar")) return 0;   // (a star run again from where it lies would fly off: coop_star.c keeps what it leaves)
    int i = left_find(s->world, s->mir[k].id), alive = s->mir[k].state == 3 && copy_alive(s, k);
    if (i >= 0 && left_[i].st != L_FREE) return 0;   // (another game's already, or done with)
    if (s->mir[k].state == 3 && !alive) return 0;
    if (alive && (left_in_use(s->mir[k].actor) || copy_fuse_busy(s, k))) return 0;
    if ((i = left_new(s->world, s->mir[k].id)) < 0) {
        atomic_fetch_add(&n_left_lost, 1);
        rt_log("coop: left: player %d's %s (number %u) goes: the table of taken-over drops is full", s->net_id, s->mir[k].name, s->mir[k].id);
        return 0;
    }
    left_fill(i, s->mir[k].name, s->mir[k].att_name, s->mir[k].pos, s->mir[k].rot, s->mir[k].life, s->mir[k].att_life, s->mir[k].ex);
    left_[i].owner = s->net_id;
    if (s->mir[k].state == 2) coop_handle_release(c, s->mir[k].handle);
    if (alive) {
        left_[i].actor = s->mir[k].actor, left_[i].gen = act_id(s->mir[k].actor);
        if (s->mir[k].adopted && weapon_ex(left_[i].actor) != left_[i].ex) copy_delete(c, s, k), left_[i].actor = 0;   // (its own enemy's weapon, of another modifier: made anew as its owner's was)
    }
    s->mir[k].state = 0, s->mir[k].actor = 0;
    int first = left_first();
    if (first && first != coop_net_id()) left_[i].st = L_WAIT;
    else if (!left_[i].actor) left_[i].st = L_MAKE;
    else if (!left_mine(i)) left_[i].st = L_WAIT;   // (no room: tried again)
    if (left_[i].actor && left_[i].st == L_WAIT) set_driven(left_[i].actor);
    return 1;
}
// (coop_enemy_loot.c) A drop this game refused to make, since another's was to be sent, and that game left before it sent
// it: made here, by the lowest player number here, the others waiting for its claim. w, n: its name in every game that
// refused it (0: only this game's).
void coop_left_make(const char *name, const float pos[3], uint64_t w, uint32_t n, int owner) {
    static const float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (left_find(w, n) >= 0) return;
    int i = left_new(w, n), first = left_first();
    if (i < 0 || (!w && first && first != coop_net_id())) { if (i >= 0) left_[i].st = L_FREE; return; }
    left_fill(i, name, "", pos, rot, 0, 0, 0);
    left_[i].owner = owner, left_[i].st = first && first != coop_net_id() ? L_WAIT : L_MAKE;
}
int coop_left_first(void) { return left_first(); }
// How many drops of that name player `from` (0: anyone) lists within m of p, first listed within the last `ticks`
// (coop_enemy_loot.c: whether a refused one came).
int coop_left_listed(int from, const char *name, const float p[3], float m, int ticks) {
    int n = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = &slots[i];
        for (int j = 0; s->source == SRC_NET && s->state != FREE && (!from || s->net_id == from) && j < COOP_OBJS; j++) {
            const CoopObj *o = &s->objs_want[j];
            if (!o->id || !(o->flags & COOP_OBJ_DROP) || strcmp(o->name, name) || taken_tick - s->objs_first[j] > ticks) continue;
            float d2 = 0;
            for (int k = 0; k < 3; k++) d2 += (o->pos[k] - p[k]) * (o->pos[k] - p[k]);
            n += d2 <= m * m;
        }
    }
    return n;
}
#define LEFT_MK 8
static struct { _Alignas(16) uint8_t handle[0x40], link[0x40]; int i, frames; } left_mk[LEFT_MK];   // (i: the entry + 1)
static void left_make_tick(Cpu *c) {
    for (int k = 0; k < LEFT_MK; k++) {
        if (!left_mk[k].i) {
            int i = -1;
            for (int j = 0; j < LEFT_N && i < 0; j++) {
                int busy = left_[j].st != L_MAKE || left_[j].at > left_now;
                for (int q = 0; q < LEFT_MK; q++) busy |= left_mk[q].i == j + 1;
                if (!busy) i = j;
            }
            if (i < 0) continue;
            memset(&left_mk[k], 0, sizeof left_mk[k]);
            int ok = coop_chest_name(left_[i].name) ? coop_chest_create(c, left_[i].owner, left_[i].n, left_[i].name, left_[i].pos, left_[i].rot, left_mk[k].handle)
                     : !strncmp(left_[i].name, "Weapon_", 7) ? weapon_create(c, left_[i].name, left_[i].att, left_[i].pos, left_[i].rot, left_mk[k].handle, left_[i].life, left_[i].ex)
                                                             : coop_request_create(c, left_[i].name, left_[i].pos, left_[i].rot, left_mk[k].handle);
            if (ok) left_mk[k].i = i + 1;
            else if (++left_[i].tries < 20) left_[i].at = left_now + 60;   // (its pack not loaded, or a load: asked again each second)
            else {
                atomic_fetch_add(&n_left_lost, 1);
                rt_log("coop: left: %s of player %d (number %u) could not be made here", left_[i].name, left_[i].owner, left_[i].n);
                left_[i].st = L_FREE;
            }
            continue;
        }
        int i = left_mk[k].i - 1, st = coop_handle_status(left_mk[k].handle);
        if (st == 3) {
            uint64_t ref = 0, a = coop_claim(c, left_mk[k].handle, left_mk[k].link, &ref);
            left_mk[k].i = 0;
            if (left_[i].st != L_MAKE) { if (a) coop_deleted_here(a), gone_delete(c, a, "left"); continue; }   // (its owner came back, or another's claim came, meanwhile)
            if (!a) { left_[i].at = left_now + 60; continue; }
            left_[i].actor = a, left_[i].gen = act_id(a);
            if (coop_chest_name(left_[i].name)) coop_chest_copy_made(left_[i].owner, left_[i].n, a);
            atomic_fetch_add(&n_left_made, 1);
            if (!left_mine(i)) left_[i].st = L_WAIT, set_driven(a);
        } else if (st == 4 || ++left_mk[k].frames > 600) {
            coop_handle_release(c, left_mk[k].handle), left_mk[k].i = 0;
            if (left_[i].st == L_MAKE) left_[i].at = left_now + 60, left_[i].tries++;
        }
    }
}
// Its owner lists it again: this game's becomes its copy, where it stands. In a hand here it is this game's: told so.
static void left_back(Slot *s, int i) {
    uint64_t a = left_[i].actor;
    int mine = left_[i].st == L_MINE, live = left_alive(i);
    uint32_t my_n = left_[i].my_n, n = left_[i].n;
    char nm[48];
    memcpy(nm, left_[i].name, sizeof nm);
    if (live && left_in_use(a)) {
        take_note(s->net_id, n);
        left_[i].st = L_DONE, left_[i].at = left_now;
        rt_log("coop: left: player %d lists its %s (number %u) again, and it is in a hand here: told so", s->net_id, nm, n);
        return;
    }
    if (live && left_copy_of(s, n, a, nm) && coop_chest_name(nm)) coop_chest_move(mine ? coop_net_id() : left_[i].owner, mine ? my_n : n, s->net_id, n);
    if (a) left_forget(a);
    left_[i].st = L_FREE, left_[i].actor = 0;
    atomic_fetch_add(&n_left_back, 1);
    rt_log("coop: left: player %d lists its %s (number %u) again: %s", s->net_id, nm, n, live ? "this game's is its copy again" : "none of it here yet");
}
// Player p's claim: it has w's drop n, as its own number m.
static void left_claimed(Cpu *c, Slot *p, uint64_t w, uint32_t n, uint32_t m) {
    Slot *os = left_slot(w);
    NetState st;
    uint64_t age = 0;
    int away = left_find(w, n) >= 0 && left_[left_find(w, n)].unl;   // (unloaded by its owner, which names who has it: "A drop whose owner goes away")
    for (int j = 0; os && j < COOP_OBJS; j++) away |= os->objs_want[j].id == n && (os->objs_want[j].flags & COOP_OBJ_AWAY);
    if (os && !away && coop_net_remote(os->net_id, &st, &age) && age < 1000000000ull) return;   // (its owner is here: its own word counts)
    int i = left_find(w, n), me = coop_net_id();
    if (os) {   // (its leave not seen here yet)
        for (int j = 0; j < COOP_OBJS; j++) if (os->objs_want[j].id == n && (os->objs_want[j].flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS))) os->objs_want[j].id = 0;
        for (int k = 0; k < COOP_OBJS; k++) {
            if (os->mir[k].state != 3 || os->mir[k].id != n || !(os->mir[k].flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS)) || !copy_alive(os, k)) continue;
            uint64_t a = os->mir[k].actor;
            char nm[48];
            memcpy(nm, os->mir[k].name, sizeof nm);
            os->mir[k].state = 0, os->mir[k].actor = 0;
            if (left_copy_of(p, m, a, nm) && coop_chest_name(nm)) coop_chest_move(os->net_id, n, p->net_id, m);
        }
    }
    if (i < 0 && (i = left_new(w, n)) < 0) return;
    if (left_[i].st == L_MINE && p->net_id > me) { left_say = left_now + 600, left_[i].say = left_now + 300; return; }   // (theirs goes, on this game's claim)
    if (left_[i].st == L_DONE) take_note(p->net_id, m);   // (picked up here: theirs goes)
    else if ((left_[i].st == L_MINE || left_[i].st == L_WAIT) && left_alive(i)) {
        uint64_t a = left_[i].actor;
        int mine = left_[i].st == L_MINE, use = left_in_use(a);
        if (use) take_note(p->net_id, m);
        else if (left_copy_of(p, m, a, left_[i].name)) { if (coop_chest_name(left_[i].name)) coop_chest_move(mine ? me : left_[i].owner, mine ? left_[i].my_n : n, p->net_id, m); }
        else coop_deleted_here(a), gone_delete(c, a, "left");
        if (mine) atomic_fetch_add(&n_left_yield, 1);
        rt_log("coop: left: player %d has %s (its owner's number %u) as its own number %u: %s", p->net_id, left_[i].name, n, m, use ? "in a hand here, told so" : "this game's is its copy");
        for (int j = 0; j < LEFT_N; j++) if (j != i && left_[j].st == L_MINE && left_[j].actor == a) left_[j].st = L_OTHER, left_[j].by_w = p->world, left_[j].by_n = m, left_[j].actor = 0;
    }
    left_[i].st = L_OTHER, left_[i].by_w = p->world, left_[i].by_n = m, left_[i].actor = 0, left_[i].at = left_now;
    if (away) left_[i].unl = 1;
}
// Player p picked up or broke its own drop n, which this game may have taken over meanwhile.
static void left_gone(Cpu *c, Slot *p, uint32_t n) {
    int i = left_find(p->world, n);
    if (i < 0 || (left_[i].st != L_MINE && left_[i].st != L_WAIT && left_[i].st != L_MAKE)) return;
    uint64_t a = left_[i].actor;
    int live = left_[i].st != L_MAKE && left_alive(i), use = live && left_in_use(a);
    rt_log("coop: left: player %d picked up or broke its %s (number %u) while it was away: %s", p->net_id, left_[i].name, n, use ? "in a hand here too, both have one" : "this game's goes");
    if (live && !use) {
        uint64_t at = strncmp(left_[i].name, "Weapon_", 7) ? 0 : gear_attachment(a);
        for (int j = 0; j < PROPS_N; j++) if (props[j].actor == a) props[j].actor = 0;
        coop_deleted_here(a), gone_delete(c, a, "left"), orphan_note(at), set_driven(a);
    }
    if (a) left_forget(a);
    left_[i].st = L_FREE, left_[i].actor = 0;
}
static void away_claimed(int from, uint32_t n, uint32_t m);   // ("A drop whose owner goes away", below)
static void away_take(Cpu *c, Slot *s, uint32_t n);
static void left_msg(Cpu *c, const CoopObj *o, int from) {   // (OBJS kind 9)
    static uint64_t since[COOP_MAX_PLAYERS + 1];
    static int cnt[COOP_MAX_PLAYERS + 1];
    uint64_t now = plat_now_ns(), w;
    uint32_t n;
    if (from < 1 || from > COOP_MAX_PLAYERS) return;
    if (now - since[from] > 1000000000ull) since[from] = now, cnt[from] = 0;
    if (cnt[from]++ >= 4 * (LEFT_N + DROP_GONE_N)) return;
    memcpy(&n, &o->pos[0], 4), memcpy(&w, &o->q[0], 8);
    if (o->flags == LEFT_CLAIM && w == left_world()) { if (o->id) away_claimed(from, n, o->id); return; }   // (of this game's own, unloaded here)
    Slot *s = slot_for(SRC_NET, from);
    if (!s || !w || !o->id) return;
    if (o->flags == LEFT_HELLO) {
        Slot *os = left_slot(w);
        // (a player states one world for as long as they are here: a process has one. Another one is taken only when it names no
        // player who is gone, whose kept drops its LEFT_GONE could end. One who leaves and comes back as a gone player cannot
        // be told from that player: every game has heard every world)
        int other = s->world && s->world != w, gone = 0;
        for (int i = 0; other && i < LEFT_N && !gone; i++) gone = left_[i].st && left_[i].w == w;
        if (gone) {
            static uint32_t n_ref;
            if (n_ref++ < 20) rt_log("coop: left: player %d, whose world is known, states a gone player's: not taken (%u so far)", from, n_ref);
            return;
        }
        if (w != left_world() && (!os || os == s)) s->world = w;
        return;
    }
    if (!s->world) return;
    if (o->flags == LEFT_CLAIM && w != left_world() && w != s->world) left_claimed(c, s, w, n, o->id);
    else if (o->flags == LEFT_GONE && w == s->world) left_gone(c, s, n);
    else if (o->flags == LEFT_AWAY && w == s->world && n == (uint32_t)coop_net_id()) away_take(c, s, o->id);
}
static void left_send(int what, uint32_t id, uint32_t n, uint64_t w) {   // (id 0: what is waiting goes)
    static uint8_t pk[COOP_OBJS_PACKET_MAX];
    static int in_pk;
    if (id) {
        CoopObj o;
        memset(&o, 0, sizeof o);
        o.id = id, o.flags = (uint8_t)what;
        snprintf(o.name, sizeof o.name, "left");
        memcpy(&o.pos[0], &n, 4), memcpy(&o.q[0], &w, 8);
        memcpy(pk + 4 + in_pk++ * sizeof o, &o, sizeof o);
    }
    if (in_pk && (!id || in_pk == COOP_OBJS_PER_PACKET)) {
        uint16_t h[2] = {(uint16_t)in_pk, KIND_LEFT};
        memcpy(pk, h, 4);
        coop_net_objs_send(pk, 4 + in_pk * (int)sizeof(CoopObj));
        in_pk = 0;
    }
}
// ---- A drop whose owner goes away (the tester, 2026-11-30: "It stays") ---------------------------------------------------
// A drop, or an item or weapon its owner's player put there, unloaded by its owner's game alone (that Link travelled, walked
// out of its range, went into a shrine, the Depths or the sky, or loaded a save) stays for a player beside it, by W7's
// take-over:
// - Told by the delete's reason [read: main+0x63baa8, which the plain, the deferred (its reason kept at +0x444) and
//   the teardown's deletes all call; facts/engine.md 4.2]: 3, 5 far, 4 a load's teardown, 6 a map unit. 0, 8, 9 are its destroy or pick-up,
//   1, 2 a create's; 7 and 10 are not read and count as none. This code deletes run-time actors with 3 as well: its calls
//   return to RT_RET_HOST and are not counted. A request can be refused and is asked again each frame: what is noted
//   counts only once its actor is seen gone, and only if it was listed within the last 10 ticks, loose then, with the
//   place, weapon and material listed (at_list). A placed actor is not handed over: its own game makes it again.
// - While no one has it the owner goes on listing it as it was (COOP_OBJ_AWAY), so every copy is kept and none is made, at
//   most 10 s, and asks one player by name (LEFT_AWAY), 1.5 s each in turn: those in the map it lay in and within AWAY_M
//   of it, the nearest first. With none, its listing ends after 2 s and the copies go, as before.
// - Asked, a player's game takes its copy over when it stands alive and in no hand there, its Link is within AWAY_M and
//   in no load. It never makes one: what no player has loaded goes. The claim ends the owner's listing; every other copy
//   becomes the copy of the taker's, and the owner's game makes its copy when the taker lists it.
// - From then on it is the taker's made object: the single game's own lapse and range rules are its actor's, in the
//   taker's game, and it can be handed on in turn. A game that unloaded it itself takes it back only within 30 m.
// - In follow mode the two Links travel together, the follower some seconds later (7 s in play-20261129-hinox): a player
//   whose game follows this one's, or whom this game follows, is never asked, nor takes (away_with; not with F9 on).
// - A copy this game unloaded (its own Link's travel) is wanted again, with no word of a pick-up or a destroy to its owner.
// - Not these: what is no item and no weapon and was no drop (a felled thing a player moved, a Zonai device, an autobuilt
//   part): driven by what holds or built them. A carried box is the map's, so every game has its own, where it was left. Arrows, whose number is the arrow code's. What the auto placement made: each game makes its own.
#define AWAY_M 100.0f     // (as far as a drop at rest is sent, LOOT_SEND_M)
#define AWAY_N 256        // (an area's objects all at once, with the tick stopped in the load)
#define AWAY_TICKS 600
#define AWAY_ASK 90
static struct { CoopObj o; uint16_t map; uint32_t gen; int tick; } at_list[PROPS_N];   // (an entry's last listing)
static struct { CoopObj o; uint64_t actor; uint32_t gen; uint16_t map; int st, tick, said; } away[AWAY_N];   // st: 1 asked to unload, 2 unloaded and listed on
static struct { uint64_t actor; uint32_t gen; } unloaded_[256];                          // (copies of others' this game unloaded)
static unsigned unloaded_n, away_lost;
static struct { char name[48]; float pos[3]; int tick; } away_was[32];                   // (what this game unloaded, lately)
static unsigned away_was_n;
static PlatMutex away_lk = PLAT_MUTEX_INIT;
static void away_listed(int e, const CoopObj *o) {
    uint16_t coop_map_here(void);   // coop_notices.c
    int coop_actor_placed(uint64_t a);
    plat_mutex_lock(&away_lk);
    at_list[e].o = *o, at_list[e].map = coop_map_here(), at_list[e].gen = props[e].gen;
    at_list[e].tick = coop_actor_placed(props[e].actor) ? 0 : prop_tick;
    plat_mutex_unlock(&away_lk);
}
static void unload_seen(uint64_t a, uint32_t reason, int ours) {   // (the delete request's hook, any thread)
    int32_t st = 0;
    uint32_t w28 = 0, id = act_id(a);
    if (!id || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || (st >= 7 && st <= 11) || (coop_rd(a + 0x28, &w28, 4) && (w28 >> 17 & 1))) return;   // (going already: the request is refused)
    int un = reason >= 3 && reason <= 6 && !ours;
    plat_mutex_lock(&away_lk);
    for (int i = 0; i < AWAY_N; i++) if (away[i].st == 1 && away[i].actor == a && away[i].gen == id) { away[i].tick = prop_tick; if (!un) away[i].st = 0; goto out; }
    for (int i = 0; i < 256; i++) if (unloaded_[i].actor == a && unloaded_[i].gen == id) { if (!un) unloaded_[i].actor = 0; goto out; }
    if (!un) goto out;
    for (int e = 0; e < PROPS_N; e++) {
        if (props[e].actor != a || props[e].gen != id || !props[e].made) continue;
        if (at_list[e].gen != id || at_list[e].o.id != props[e].id || !at_list[e].tick || prop_tick - at_list[e].tick > 10) goto out;
        int f = 0;
        while (f < AWAY_N && away[f].st) f++;
        if (f == AWAY_N) { away_lost++; goto out; }
        memset(&away[f], 0, sizeof away[f]);
        away[f].o = at_list[e].o, away[f].map = at_list[e].map, away[f].actor = a, away[f].gen = id, away[f].st = 1, away[f].tick = prop_tick;
        goto out;
    }
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; copies_live[i] && k < COOP_OBJS; k++)
            if (slots[i].mir[k].state == 3 && slots[i].mir[k].actor == a && slots[i].mir[k].gen == id) { unloaded_[unloaded_n].actor = a, unloaded_[unloaded_n].gen = id, unloaded_n = (unloaded_n + 1) % 256; goto out; }
    for (int i = 0; i < LEFT_N; i++)
        if (left_[i].st == L_WAIT && left_[i].actor == a && left_[i].gen == id) { unloaded_[unloaded_n].actor = a, unloaded_[unloaded_n].gen = id, unloaded_n = (unloaded_n + 1) % 256; goto out; }
out:
    plat_mutex_unlock(&away_lk);
}
static int copy_unloaded(uint64_t a, uint32_t gen) {
    int had = 0;
    plat_mutex_lock(&away_lk);
    for (int i = 0; i < 256 && !had; i++) had = a && unloaded_[i].actor == a && unloaded_[i].gen == gen;
    plat_mutex_unlock(&away_lk);
    return had;
}
int coop_away_has(uint32_t id) {
    int had = 0;
    plat_mutex_lock(&away_lk);
    for (int i = 0; i < AWAY_N && !had; i++) had = away[i].st && away[i].o.id == id;
    plat_mutex_unlock(&away_lk);
    return had;
}
static int away_drop(uint32_t id) {   // (another player has picked it up or lifted it: no more of it here) 1: it was one
    int had = 0;
    plat_mutex_lock(&away_lk);
    for (int i = 0; i < AWAY_N; i++) if (away[i].st == 2 && away[i].o.id == id) away[i].st = 0, had = 1;
    plat_mutex_unlock(&away_lk);
    return had;
}
static void away_claimed(int from, uint32_t n, uint32_t m) {   // player from has this game's unloaded object n as its m
    if (from < 1 || from > COOP_MAX_PLAYERS || !away_drop(n)) return;
    Slot *p = slot_for(SRC_NET, from);
    coop_chest_move(coop_net_id(), n, from, m);
    rt_log("coop: away: player %d has my object %u, which this game unloaded, as its own number %u (a slot for it: %d)", from, n, m, p != NULL);
}
// The squared distance to the nearest other player by its own state: in a travel the stand-ins go with the area, and a drop
// beside the one who stays was taken for far from every Link and no longer listed.
static float near2_net(const float *q) {
    static NetState st;
    static float at[COOP_MAX_PLAYERS + 1][3];   // (the players' places, read once a tick)
    static int n, tick = -1;
    float best = 1e18f;
    uint16_t coop_map_here(void), here = coop_map_here();
    if (tick != prop_tick) {
        tick = prop_tick, n = 0;
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
            uint64_t age = 0;
            if (id != coop_net_id() && coop_net_remote(id, &st, &age) && age <= 6000000000ull && st.map == here) memcpy(at[n++], st.pos, 12);
        }
    }
    for (int i = 0; i < n; i++) {
        float d = (q[0] - at[i][0]) * (q[0] - at[i][0]) + (q[1] - at[i][1]) * (q[1] - at[i][1]) + (q[2] - at[i][2]) * (q[2] - at[i][2]);
        if (d < best) best = d;
    }
    return best;
}
// Follow mode (coop_follow.c): whether this game's Link keeps with the leader's, whatever holds it up for the moment (a menu,
// the leader's load, a mount). Not while the pad moves only the game in focus (F9): the player then moves one on purpose.
static int away_follows(void) {
    int input_pad_focus_only(void);   // input.c
    const char *v = cfg_get("TOTK_COOP_FOLLOW"), *me = cfg_get("TOTK_COOP_NAME");
    return v && *v && !(me && !strncmp(me, v, 16)) && !input_pad_focus_only();
}
static int away_with(int id) {   // that player's Link and this game's travel together: it follows this one's game, or this follows it
    static NetState st;
    uint64_t age = 0;
    if (coop_net_remote(id, &st, &age) && (st.flags >> 25 & 1)) return 1;
    if (!away_follows()) return 0;
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][17];
    const char *v = cfg_get("TOTK_COOP_FOLLOW");
    int n = coop_net_players(ids, names, COOP_MAX_PLAYERS);
    for (int i = 0; v && i < n; i++) if (ids[i] == id && !strncmp(names[i], v, 16)) return 1;
    return 0;
}
// The player asked for away[i] now: the k-th nearest of those who may have it. 0 none. *sure: every player's state is fresh.
static int away_who(int i, int k, int *sure) {
    static NetState st;
    float d[COOP_MAX_PLAYERS + 1];
    int n = 0;
    *sure = 1;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        uint64_t age = 0;
        const float *q = away[i].o.pos;
        d[id] = -1;
        if (id == coop_net_id() || !coop_net_remote(id, &st, &age)) continue;
        if (age > 1000000000ull) *sure = 0;
        if (age > 3000000000ull || st.map != away[i].map || away_with(id)) continue;
        float e = (q[0] - st.pos[0]) * (q[0] - st.pos[0]) + (q[1] - st.pos[1]) * (q[1] - st.pos[1]) + (q[2] - st.pos[2]) * (q[2] - st.pos[2]);
        if (e <= AWAY_M * AWAY_M) d[id] = e, n++;
    }
    for (int left = n ? k % n : -1; left >= 0; left--) {
        int b = 0;
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) if (d[id] >= 0 && (!b || d[id] < d[b])) b = id;
        if (!left) return b;
        d[b] = -1;
    }
    return 0;
}
static void left_send(int what, uint32_t id, uint32_t n, uint64_t w);
// (report_props, on the game thread) What was asked to unload and is gone is listed on, and one player asked to have it.
static int away_list(CoopObj *out, int n, int max) {
    int asked = 0;
    static unsigned lost_said;
    plat_mutex_lock(&away_lk);
    for (int i = 0; i < AWAY_N; i++) {
        if (away[i].st == 1) {
            uint64_t a = away[i].actor;
            int32_t st = 0;
            int there = act_id(a) == away[i].gen && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6;
            if (there && (prop_tick - away[i].tick > 60 || in_my_gear(a))) away[i].st = 0;   // (no longer asked, or taken into a hand)
            if (there) continue;
            if (drop_gone_has(away[i].o.id)) { away[i].st = 0; continue; }   // (picked up or broken: said so already)
            for (int e = 0; e < PROPS_N; e++) if (props[e].made && props[e].id == away[i].o.id) props[e].actor = 0;
            away[i].st = 2, away[i].tick = prop_tick, away[i].said = 0, away[i].o.flags |= COOP_OBJ_AWAY;
            unsigned w = away_was_n++ % 32;
            snprintf(away_was[w].name, sizeof away_was[w].name, "%s", away[i].o.name), memcpy(away_was[w].pos, away[i].o.pos, 12), away_was[w].tick = prop_tick;
        }
        if (away[i].st != 2) continue;
        int t = prop_tick - away[i].tick, sure = 0, who = away_who(i, t / AWAY_ASK, &sure);
        if (t > AWAY_TICKS || (!who && sure && t > 120)) {
            rt_log("coop: away: my %s (number %u), unloaded here, goes: %s", away[i].o.name, away[i].o.id, who ? "no player took it in 10 s" : "no player is beside it");
            away[i].st = 0;
            continue;
        }
        if (n < max) out[n++] = away[i].o;
        if (!who || t % 30 > 1) continue;   // (two ticks running: the packets are not on the reliable channel)
        if (!away[i].said) rt_log("coop: away: this game unloaded my %s (number %u); player %d is beside it and is asked to have it", away[i].o.name, away[i].o.id, who);
        away[i].said = 1;
        left_send(LEFT_AWAY, away[i].o.id, (uint32_t)who, left_world()), asked = 1;
    }
    unsigned lost = away_lost;
    plat_mutex_unlock(&away_lk);
    if (asked) left_send(0, 0, 0, 0);
    if (lost != lost_said) lost_said = lost, rt_log("coop: away: %u objects unloaded here past the table's room: they go", lost);
    return n;
}
// Player s's game unloaded its object n and names this one to have it.
static void away_take(Cpu *c, Slot *s, uint32_t n) {
    int i = left_find(s->world, n), k = 0;
    if (i >= 0 && left_[i].st == L_MINE) {   // (asked again: the claim was lost)
        left_[i].say = left_now + 300;
        left_send(LEFT_CLAIM, left_[i].my_n, n, s->world), left_send(0, 0, 0, 0);
        return;
    }
    if (i >= 0 && left_[i].st == L_DONE) { take_note(s->net_id, n); return; }   // (had here since, and picked up)
    if (i >= 0 || away_with(s->net_id) || coop_sess_loading() || was_taken(s->net_id, n)) return;
    while (k < COOP_OBJS && !(s->mir[k].state == 3 && s->mir[k].id == n)) k++;
    if (k == COOP_OBJS || !(s->mir[k].flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS)) || s->mir[k].blowing || !copy_alive(s, k)) return;
    uint64_t a = s->mir[k].actor, me = coop_player_actor();
    const char *nm = s->mir[k].name;
    float p[3], q[3], d2 = 0;
    if (left_in_use(a) || copy_fuse_busy(s, k) || !me || !coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) return;
    // (by this game's own rule, not the sender's mark: what may be another game's to run)
    int thrown = !(s->mir[k].flags & COOP_OBJ_DROP);
    if (strstr(nm, "Arrow") || is_beam(nm) || is_shot_effect(nm) || !strncmp(nm, "Parasail", 8) || !strncmp(nm, "SpObj_", 6) || !strcmp(nm, "FldObj_ShootingStar") || (thrown && !put_item(nm))) return;
    for (int j = 0; j < 3; j++) d2 += (p[j] - q[j]) * (p[j] - q[j]);
    if (d2 > AWAY_M * AWAY_M * 1.44f) return;
    for (int w = 0; w < 32; w++) {   // (this game unloaded it itself a moment ago: only if its Link is near it again)
        float e = 0;
        for (int j = 0; j < 3; j++) e += (away_was[w].pos[j] - q[j]) * (away_was[w].pos[j] - q[j]);
        if (away_was[w].name[0] && prop_tick - away_was[w].tick < 3600 && e < 9 && d2 > 900 && !strcmp(away_was[w].name, nm)) return;
    }
    if (s->mir[k].adopted && weapon_ex(a) != s->mir[k].ex) return;   // (a copy enemy's own weapon, of another modifier than its owner's)
    if ((i = left_new(s->world, n)) < 0) return;
    left_fill(i, nm, s->mir[k].att_name, q, s->mir[k].rot, s->mir[k].life, s->mir[k].att_life, s->mir[k].ex);
    left_[i].owner = s->net_id, left_[i].thrown = thrown, left_[i].unl = 1, left_[i].actor = a, left_[i].gen = act_id(a);
    if (!left_mine(i)) { left_[i].st = L_FREE, left_[i].actor = 0; return; }   // (no room: asked again)
    s->mir[k].state = 0, s->mir[k].actor = 0;
    for (int j = 0; j < COOP_OBJS; j++) if (s->objs_want[j].id == n) s->objs_want[j].id = 0;
    left_[i].say = left_now + 300;
    left_send(LEFT_CLAIM, left_[i].my_n, n, s->world), left_send(0, 0, 0, 0);
    rt_log("coop: away: player %d's game unloaded its %s (number %u): it stays, this game's now (number %u)", s->net_id, left_[i].name, n, left_[i].my_n);
}
static void left_tick(Cpu *c) {   // (once a tick, before the copies are placed; in a session or not)
    static uint32_t was;
    uint32_t here = 0;
    int on = coop_net_on() && coop_net_id();
    left_now++;
    for (int id = 1; on && id <= COOP_MAX_PLAYERS; id++) {
        NetState st;
        uint64_t age = 0;
        if (coop_net_remote(id, &st, &age)) here |= 1u << id;
    }
    if (here & ~was) left_say = left_now + 600;   // (somebody came: the claims and the pick-ups are said for 10 s)
    was = here;
    for (int i = 0; i < LEFT_N; i++) {
        if (!left_[i].st) continue;
        Slot *os = left_slot(left_[i].w);
        int lists = 0;
        for (int j = 0; os && os->state == LIVE && !left_[i].unl && j < COOP_OBJS && !lists; j++) lists = os->objs_want[j].id == left_[i].n && (os->objs_want[j].flags & COOP_OBJ_DROP) && !(os->objs_want[j].flags & COOP_OBJ_AWAY);   // (one unloaded there does not come back)
        if (left_[i].st == L_MINE && !left_alive(i)) left_[i].st = drop_gone_has(left_[i].my_n) ? L_DONE : L_FREE;   // (picked up or broken here, or unloaded with its place)
        if (left_[i].st == L_MINE && in_my_gear(left_[i].actor)) left_[i].st = L_DONE, drop_gone_put(left_[i].my_n);
        if (left_[i].st == L_WAIT && left_[i].actor && !left_alive(i)) left_[i].st = copy_unloaded(left_[i].actor, left_[i].gen) ? L_FREE : L_DONE;
        if (lists && left_[i].st == L_DONE) take_note(os->net_id, left_[i].n), left_[i].st = L_FREE;   // (told again while its owner lists it: take_again)
        else if (lists && left_[i].st == L_OTHER) left_[i].st = L_FREE;
        else if (lists && left_[i].st) left_back(os, i);
        if (left_[i].st != L_WAIT) continue;
        if (left_[i].actor) set_driven(left_[i].actor);   // (nobody's object while its claim is waited for)
        if (left_now - left_[i].at < 120) continue;
        int first = left_first();
        if (first && first != coop_net_id() && left_now - left_[i].at < 240) continue;
        if (!left_[i].actor) left_[i].st = L_MAKE, left_[i].at = left_now;
        else left_mine(i);
    }
    left_make_tick(c);
    if (!on || !here || left_now % 60) return;
    left_send(LEFT_HELLO, 1, 0, left_world());
    for (int i = 0; i < LEFT_N; i++) if (left_[i].st == L_MINE && left_[i].my_n && left_now < left_[i].say) left_send(LEFT_CLAIM, left_[i].my_n, left_[i].n, left_[i].w);
    if (left_now < left_say) {
        for (int i = 0; i < LEFT_N; i++)
            if ((left_[i].st == L_MINE || left_[i].st == L_DONE) && left_[i].w && left_[i].my_n && !left_slot(left_[i].w)) left_send(LEFT_CLAIM, left_[i].my_n, left_[i].n, left_[i].w);
        uint32_t g[DROP_GONE_N];
        plat_mutex_lock(&drop_gone_lk);
        memcpy(g, drop_gone, sizeof g);
        plat_mutex_unlock(&drop_gone_lk);
        for (int i = 0; i < DROP_GONE_N; i++) if (g[i]) left_send(LEFT_GONE, g[i], g[i], left_world());
    }
    left_send(0, 0, 0, 0);
}
static void objs_receive(Cpu *c) {
    static int rtick;
    taken_tick++;
    static uint8_t pk[COOP_OBJS_PACKET_MAX];
    int from = 0, n;
    rtick++;
    while ((n = coop_net_objs_take(pk, sizeof pk, &from)) != 0) {
        if (n < 4) continue;
        uint16_t h[2];
        memcpy(h, pk, 4);
        if (h[0] > COOP_OBJS_PER_PACKET || 4 + h[0] * (int)sizeof(CoopObj) > n) continue;
        if (h[1] == KIND_LEFT) {   // ("What a leaving player's enemies dropped")
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                left_msg(c, &o, from);
            }
            continue;
        }
        if (h[1] == 4) {   // a chest an enemy dropped: its owner's record, or a claim that another player opened it (coop_chest.c)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                coop_chest_receive(c, &o, from);
            }
            continue;
        }
        if (h[1] == 7) {   // a placed or keyed object another player fused ("A fused object")
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                o.name[sizeof o.name - 1] = 0;
                fuse_apply(c, &o, from);
            }
            continue;
        }
        if (h[1] == 8) {   // what another player's Link had fused went off on it ("A fused material going off")
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                o.name[sizeof o.name - 1] = 0;
                fuse_off_apply(c, &o, from);
            }
            continue;
        }
        if (h[1] == 6) {   // an enemy's weak point broken in another player's game (coop_enemy_rel.c coop_enemy_wp_apply)
            void coop_enemy_wp_apply(const CoopObj *o, int from);
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                o.name[sizeof o.name - 1] = 0;
                coop_enemy_wp_apply(&o, from);
            }
            continue;
        }
        if (h[1] == 5) {   // what an enemy wore, gone in another player's game (destroy_watch, worn_apply)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                o.name[sizeof o.name - 1] = 0;
                worn_apply(c, &o, from);
            }
            continue;
        }
        if (h[1] == 3) {   // another player's placed objects destroyed there (destroy_watch)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                o.name[sizeof o.name - 1] = 0;
                so_from = from, so_tag = (uint64_t)o.id << 8 ^ (o.id & COOP_OBJ_KEYED ? 0 : (uint64_t)from);
                destroy_apply(c, &o, from);
                so_from = 0, so_tag = 0;
            }
            continue;
        }
        if (h[1] == 2) {   // another player took objects of this game's with Ultrahand (obj_take_over)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                obj_handover_apply(&o, from);
            }
            continue;
        }
        if (h[1] == 1) {   // another player picked up objects: this game's own ones are deleted (take_note)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                if (o.flags != coop_net_id()) continue;
                if (away_drop(o.id)) rt_log("coop: away: player %d picked up my object %u, which this game had unloaded", from, o.id);
                for (int i = 0; i < 32; i++)   // an arrow of this Link's (picked up where it stuck)
                    if (my_arrows[i].actor && my_arrows[i].mine && my_arrows[i].id == o.id && my_arrows[i].gen == act_id(my_arrows[i].actor) && actor_is(my_arrows[i].actor, my_arrows[i].name)) {
                        rt_log("coop: player %d picked up my arrow (number %u); mine is deleted", from, o.id);
                        coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, my_arrows[i].actor, COOP_DELETE_REASON, 0, 0);   // (a shot arrow: made at run time)
                        my_arrows[i].actor = 0;
                    }
                for (int i = 0; i < PROPS_N; i++)   // one it made (by number) or a placed one it moved (by key)
                    // (never a resident actor or the paraglider, which both Links here use: deleting the paraglider for
                    // a copy of it that went away by itself in the other game took this game down, glide.txt)
                    // (and only while it is still that object: an entry can outlive its actor, code review 2026-11-06)
                    if (props[i].actor && !coop_is_resident(props[i].actor) && strncmp(props[i].name, "Parasail", 8) &&
                        prop_alive(i) &&
                        ((props[i].made && props[i].id == o.id) ||
                                           (!props[i].made && (o.id & COOP_OBJ_KEYED) && (COOP_OBJ_KEYED | (props[i].key & ~COOP_OBJ_KEYED)) == o.id))) {
                        // Both Links took it at once (this one picked it up or fused it before the notice came): what
                        // this Link holds is never deleted out of its hand or off its weapon. Both keep one; counted.
                        // (Settling it needs the fuser to wait for the owner's word: entity-sync.md "A fused world object".)
                        if (in_my_gear(props[i].actor) || fused_by_me(props[i].actor)) {
                            static _Atomic uint32_t n_both;
                            uint32_t nb = atomic_fetch_add(&n_both, 1) + 1;
                            if (nb <= 40) rt_log("coop: player %d took my %s (%08x) as this Link did: mine is kept, so both have one (%u so far)", from, props[i].name, o.id, nb);
                            if (props[i].made && props[i].drop) drop_gone_put(props[i].id);
                            continue;
                        }
                        rt_log("coop: player %d picked up or destroyed my %s (%08x); mine is deleted", from, props[i].name, o.id);
                        uint64_t at = strncmp(props[i].name, "Weapon_", 7) ? 0 : gear_attachment(props[i].actor);   // (what is fused to it goes with it)
                        if (props[i].made && props[i].drop) drop_gone_put(props[i].id);   // (a player it was taken over from is told so when they come back)
                        gone_delete(c, props[i].actor, "taken");
                        orphan_note(at);
                        set_driven(props[i].actor);   // not taken for a new object of this game's while it goes away
                        props[i].actor = 0;
                    }
            }
            continue;
        }
        if (h[1]) {   // (a kind this build does not know: no listing)
            static uint32_t n_kind;
            if (n_kind++ < 10) rt_log("coop: objects of kind %u from player %d: not known here, not taken (%u so far)", h[1], from, n_kind);
            continue;
        }
        Slot *s = slot_for(SRC_NET, from);
        if (!s) continue;
        for (int e = 0; e < h[0]; e++) {
            CoopObj o;
            memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
            if (!o.id) continue;
            o.name[sizeof o.name - 1] = 0;
            // (the material: a name that may be made, on a weapon only; the lives a number of a sane size)
            o.att[sizeof o.att - 1] = 0;
            if (strncmp(o.name, "Weapon_", 7) || deny_prefix(o.att)) o.att[0] = 0;
            if (o.life < 0 || o.life > 10000000) o.life = 0;
            if (strncmp(o.name, "Weapon_", 7) || o.ex < 0) o.ex = 0;
            if (o.att_life < 0 || o.att_life > 10000000) o.att_life = 0;
            if (o.name[0] && !obj_sane(&o)) continue;   // (a place or rotation that is not a number, or far off the map)
            int j = 0, free = -1;
            for (; j < COOP_OBJS && s->objs_want[j].id != o.id; j++)
                if (free < 0 && !s->objs_want[j].id) free = j;
            if (!o.name[0]) {   // gone
                if (j < COOP_OBJS) s->objs_want[j].id = 0;
                continue;
            }
            if (j == COOP_OBJS) j = free;
            if (j < 0) continue;
            if (s->objs_want[j].id != o.id) s->objs_first[j] = taken_tick;
            s->objs_want[j] = o, s->objs_heard[j] = rtick;
        }
    }
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int j = 0; j < COOP_OBJS; j++)
            if (slots[i].objs_want[j].id && rtick - slots[i].objs_heard[j] > 75) {
                // (a drop of a player not heard just now is kept listed until it is heard again or has left: unheard for 1.25 s,
                // it went long before a lost link or a crash is known, 6 s. One whose "gone" alone was lost goes, its player heard)
                NetState st;
                uint64_t age = 0;
                int quiet = (slots[i].objs_want[j].flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS)) && slots[i].source == SRC_NET && (!coop_net_remote(slots[i].net_id, &st, &age) || age > 500000000ull);
                if (quiet) slots[i].objs_heard[j] = rtick;
                else slots[i].objs_want[j].id = 0;
            }
}
// ---- riding another player's object (play test: ride a flying Zonai contraption together, 2026-11-05). This Link
// rides an object a co-op player sends (a copy, or this game's own one moved to their report) when it stands on it:
// within 1.6 m of it across and 0-1.6 m above its origin. While it rides, each tick the object's move since the last
// tick (its turn about its origin and its shift) is put on this Link too (COOP_FORCE_MATRIX), so it goes along as on
// a moving floor and still walks on it. Where the game keeps what Link stands on was not found: no word in the
// Link's first 0x4000 bytes or one level down held the glider it stood on (a test that searched them).
// What it took (a ride test: A moves a glider along x and 0.3 m/s up for 10 s, B's Link is
// put on its copy): the copy moved by speed, not teleported, holds the Link up (teleported, it sank through); this
// runs once a frame (the tick ran twice at one world time, and the second undid the first: the Link fell behind at
// half the glider's speed); objects are sent within 20 m of any Link (a glider flown 20 m from its maker went away
// under its rider). At 5 m/s B rode the 50 m, 0.1-0.2 m from where it stood, and came down with the glider after.
// Seen in the other games the rider is put on their one of the object (ride_place).
// An entity of the entity sync is ridden by other rules than a loose copy (a play session, 2026-11-14, a car with one
// player at its stick and one on its deck):
// - A part of a build reaches 3.5 m across and 2.5 m up from its origin (reach, top): a Link on a long deck is further
//   than 1.6 m from every part's origin, rode nothing by that rule and sent no ride, and the driver's game placed its
//   stand-in from its state 60 ms old while the car was at its present (it trailed and shook).
// - It is never carried by ride_carry (native): a copy of an entity is moved by velocities, and its body carries the
//   Link by the game's own physics (the passenger above kept its place on the deck within 3 cm for 18 s at 5.9 m/s
//   while it rode nothing here). ride_carry's forced place is for copies that are put in place.
// - A part whose body collides with nothing is not ridden (ctn_part_solid): a battery that runs out leaves its build
//   and lies loose for about a second before it goes; the Link beside it rode it for that second by the 1.6 m rule,
//   and ride_carry put the battery's tumble on the Link (in one session it sank through the deck in that second).
typedef struct { uint64_t actor; float pos[3], rot[9]; int owner; uint32_t id; int native; float reach, top; } RideObj;   // native: its body carries the Link by itself
static int ride_objects(RideObj *out, int max, const float near[3]) {
    int n = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS && n < max && copies_live[i]; k++)
            // not ridden: arrows, and items (an item's copy runs its own physics and is put back at its owner's
            // place; a Link carried by it went through the floor)
            if (slots[i].mir[k].state == 3 && slots[i].mir[k].ticks >= COPY_WARMUP && !strstr(slots[i].mir[k].name, "Arrow") &&
                !pickable(slots[i].mir[k].name) && !(slots[i].mir[k].flags & COOP_OBJ_ONLINK) && strcmp(slots[i].mir[k].name, "PlayerBeam")) {
                int coop_ctn_part(uint64_t a);
                if (coop_ctn_part(slots[i].mir[k].actor)) continue;   // (a build's part: below, at its place now)
                out[n].actor = slots[i].mir[k].actor, out[n].owner = slots[i].net_id, out[n].id = slots[i].mir[k].id, out[n].native = 0;
                out[n].reach = 1.6f, out[n].top = 1.6f;
                memcpy(out[n].pos, slots[i].mir[k].pos, 12), memcpy(out[n].rot, slots[i].mir[k].rot, 36);
                n++;
            }
    // The parts of builds, whichever game runs them, at their place in this game now, named as the other games know
    // them (coop_obj_ident). Only loose copies were listed: a Link on a build sent no ride, and the other games placed
    // its stand-in from its state 60 ms behind while the build was at its runner's present, so it trailed the build
    // (plan 37 note 6c, 43 note 18; research notes sync-v3/p6/riderlag).
    {
        int coop_ctn_parts_all(uint64_t *out, int max);
        int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);
        static uint64_t parts[512];
        int np = coop_ctn_parts_all(parts, 512);
        // (only parts near this Link, 4 m across: 64 entries filled from the registry's order crowded out the one it
        // stood on, and the keyed objects after them; and only live ones: the list is rebuilt at actor phase 0, review 2
        // findings 6 and 7)
        int coop_ctn_runs_part(uint64_t a);
        for (int j = 0; j < np && n < max; j++) {
            int owner = 0;
            uint32_t id = 0;
            int32_t st = 0;
            if (!coop_rd(parts[j] + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(parts[j] + COOP_ACTOR_POS, out[n].pos, 12)) continue;
            float dx = out[n].pos[0] - near[0], dz = out[n].pos[2] - near[2];
            if (dx * dx + dz * dz > 16.0f || !coop_rd(parts[j] + COOP_ACTOR_ROT, out[n].rot, 36) || !coop_obj_ident(parts[j], &owner, &id) || !id) continue;
            // (an entity carries the Link by its own physics, owned here or a copy: listed so the ride is sent, never
            // moved by ride_carry, which moved the Link a second time each tick, finding 5)
            int ctn_part_solid(uint64_t a), coop_ctn_part(uint64_t a);
            if (!ctn_part_solid(parts[j])) continue;
            int built = coop_ctn_part(parts[j]);
            out[n].actor = parts[j], out[n].owner = owner, out[n].id = id, out[n].native = 1;
            out[n].reach = built ? 3.5f : 1.6f, out[n].top = built ? 2.5f : 1.6f;
            n++;
        }
    }
    {   // placed lifts the game moves (coop_story.c, "Lifts"): their own bodies carry the Link
        int coop_lifts_near(const float p[3], uint64_t *out, int max);
        uint32_t coop_lift_id(uint64_t a);
        float coop_lift_reach(void), coop_lift_top(void);
        uint64_t lifts[8];
        int nl = coop_lifts_near(near, lifts, 8);
        for (int j = 0; j < nl && n < max; j++) {
            uint32_t id = coop_lift_id(lifts[j]);
            if (!id || !coop_rd(lifts[j] + COOP_ACTOR_POS, out[n].pos, 12) || !coop_rd(lifts[j] + COOP_ACTOR_ROT, out[n].rot, 36)) continue;
            out[n].actor = lifts[j], out[n].owner = COOP_RIDE_LIFT, out[n].id = id, out[n].native = 1;
            out[n].reach = coop_lift_reach(), out[n].top = coop_lift_top();
            n++;
        }
    }
    for (int k = 0; k < 128 && n < max; k++)
        if (key_is(k, key_found[k].actor) && key_found[k].last && prop_tick - key_found[k].last < 150 && !pickable(key_found[k].name)) {
            out[n].actor = key_found[k].actor, out[n].owner = key_found[k].from, out[n].id = COOP_OBJ_KEYED | key_found[k].key, out[n].native = 0;
            out[n].reach = 1.6f, out[n].top = 1.6f;
            memcpy(out[n].pos, key_found[k].pos, 12), quat_mat(key_found[k].q, out[n].rot);
            n++;
        }
    return n;
}
// Where a slot's owner stands, here, when it rides an object: this game's own one (an object this game sends: made
// here, or a placed one it moves) or its copy of a third player's, its place now, and the owner's offset in its
// frame. Seen from the owner of a glider moved 1 m/s, the rider was 0.1 m behind where it stood in its own game
// (the state's delay); faster, more (ride test, 2026-11-05).
static float ride_frame_s = 1 / 60.0f;   // the last frame's length on the world clock (ride_carry, once a frame)
// (the stand-in's body has the ridden entity's velocity too, snap_velocity)
static int ride_place(const Slot *s, float out[3]) {
    { int coop_mount_place(int net_id, float out[3]); if (coop_mount_place(s->net_id, out)) return 1; }   // on this game's copy of a horse (coop_mount.c)
    if (s->ride_owner == COOP_RIDE_DRAGON) {   // on a body of this game's sky dragon (coop_dragon.c)
        int coop_dragon_body_pose(uint32_t id, float p[3], float r[9]);
        float bp[3], br[9];
        if (!coop_dragon_body_pose(s->ride_id, bp, br)) return 0;
        for (int i = 0; i < 3; i++) out[i] = bp[i] + br[i * 3 + 0] * s->ride_off[0] + br[i * 3 + 1] * s->ride_off[1] + br[i * 3 + 2] * s->ride_off[2];
        return 1;
    }
    uint64_t a = s->ride_actor;
    float p[3], r[9];
    if (!s->ride_owner || s->ride_owner == COOP_RIDE_MOUNT || !s->ride_id || !a) return 0;
    int32_t st = 0;
    uint32_t g = 0;
    if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(a + 0x10, &g, 4) || g != s->ride_gen ||
        !coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, r, 36)) return 0;   // (the same actor still: finding 8)
    for (int i = 0; i < 3; i++) out[i] = p[i] + r[i * 3 + 0] * s->ride_off[0] + r[i * 3 + 1] * s->ride_off[1] + r[i * 3 + 2] * s->ride_off[2];
    if (s->ride_owner == COOP_RIDE_LIFT) {   // (this game's lift where it is at the owner's place; else its owner's world place: coop_story.c)
        int coop_lift_ride_ok(int slot, uint32_t id, const float on_lift[3], const float owner_at[3]);
        return coop_lift_ride_ok((int)(s - slots), s->ride_id, out, s->want_pos);
    }
    // An entity's place read here is the last physics step's: the stand-in is placed before this frame's step moves
    // the part, and showed one frame of the part's travel behind it. On a platform lifted by rockets (a play session,
    // 2026-11-14) the rider's own game had its Link 0.52 m above the stone's origin at every speed; the other game
    // had the stand-in at 0.47 m at 4 m/s, 0.32 at 12, 0.15 at 24: a sixtieth of a second of the speed, to the knees
    // in the stone. So the part's velocity (its main body's, +0xf8) for one frame is added.
    {
        int coop_ent_is(uint64_t a);
        uint64_t ctn_main_body(uint64_t a);
        float v[3];
        uint64_t body = coop_ent_is(a) ? ctn_main_body(a) : 0;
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
    int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = &slots[i];
        if (s->state != LIVE || s->source != SRC_NET || !s->ride_owner || s->ride_owner == COOP_RIDE_MOUNT || s->ride_owner == COOP_RIDE_DRAGON || !s->ride_id) {
            s->ride_actor = 0;   // (a dragon's body is found by ride_place itself: coop_dragon.c)
            continue;
        }
        // (kept for a second, a miss too, unless the actor found is gone or another at its address: findings 8 and 10)
        if (s->ride_res_owner == s->ride_owner && s->ride_res_id == s->ride_id && prop_tick - s->ride_res_tick < 30) {
            int32_t st = 0;
            uint32_t g = 0;
            if (!s->ride_actor || (coop_rd(s->ride_actor + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 && coop_rd(s->ride_actor + 0x10, &g, 4) && g == s->ride_gen)) continue;
        }
        uint64_t a = 0;
        if (s->ride_owner == COOP_RIDE_LIFT) { uint64_t coop_lift_find(uint32_t id, const float near[3]); a = coop_lift_find(s->ride_id, s->want_pos); }   // (this game's lift: coop_story.c)
        if (s->ride_owner == coop_net_id())
            for (int e = 0; e < PROPS_N && !a; e++)
                if (props[e].actor && prop_is(e, props[e].actor) && ((props[e].made && props[e].id == s->ride_id) ||
                                       (!props[e].made && props[e].touched && (COOP_OBJ_KEYED | (props[e].key & ~COOP_OBJ_KEYED)) == s->ride_id)))
                    a = props[e].actor;
        if (!a) {
            int coop_ctn_parts_all(uint64_t *out, int max);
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
            for (int k = 0; o && k < COOP_OBJS && !a; k++) if (o->mir[k].state == 3 && o->mir[k].id == s->ride_id && copy_alive(o, k)) a = o->mir[k].actor;
        }
        if (a != s->ride_actor) {
            static int said;
            char nm[48];
            if (said++ < 20) rt_log("coop: stand-in: slot %d rides %s here (owner %d, %08x)", i, a ? coop_actor_name(a, nm, sizeof nm) : "nothing found", s->ride_owner, s->ride_id);
        }
        s->ride_gen = 0;
        if (a) coop_rd(a + 0x10, &s->ride_gen, 4);
        s->ride_actor = a, s->ride_res_owner = s->ride_owner, s->ride_res_id = s->ride_id, s->ride_res_tick = prop_tick;
    }
}
// ---- an object's number across the games, for the glue sync (coop_glue.c). An object this game sends (made here, or
// a placed one it moves): this player and its number (made) or COOP_OBJ_KEYED | its key. A copy of another player's:
// that player and the number it sends. A placed one another player moves: that player and its key. Any other actor
// with a name: COOP_OBJ_KEYED | its key (coop_world.c coop_actor_world_key: by its placement, the same in every game, wherever it
// is; one made at run time by where it is), owner this player. 0 for none.
// Run on the co-op tick only (the tables are the tick's).
// For coop_bonds.c (on the co-op tick): the objects this game sends (made here, or placed ones it moves) whose actor is
// still that object; whether an actor is a copy of another player's object; and a copy made again (deleted here and
// wanted anew, as a copy far from every player is), which parts it from what this game bonded it to.
int coop_own_sent_objects(uint64_t *out, int max) {
    int n = 0;
    for (int e = 0; e < PROPS_N && n < max; e++)
        if (props[e].actor && (props[e].made || props[e].touched) && prop_alive(e)) out[n++] = props[e].actor;
    return n;
}
int coop_is_copy(uint64_t a) {
    Slot *cs;
    int ck;
    int coop_contraption_made(uint64_t a);   // coop_autobuild.c: a part made from another player's record is a copy too
    return copy_of(a, &cs, &ck) || coop_contraption_made(a);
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
    uint64_t on = att_state(actor) == 4 ? att_link(att_comp(actor) + 0x2f0) : 0;   // (fused to this: as it)
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = &slots[i];
        if (s->state != LIVE || s->source != SRC_NET || !s->actor) continue;
        if (s->actor == actor) return s->net_id;
        uint64_t eq = coop_rd_ptr(coop_rd_ptr(s->actor + 0x228) + 0x230);
        for (int row = 0; eq && row < 24; row++) {
            uint64_t g = gear_row_actor(eq, row);
            if (g == actor || (on && g == on)) return s->net_id;
        }
    }
    return 0;
}
// (coop_star.c) this game's made object of that name, 0 none; another game's, its copy here within m of p, past its warm-up.
uint64_t coop_made_named(const char *nm) {
    for (int e = 0; e < PROPS_N; e++) if (props[e].made && props[e].actor && !strcmp(props[e].name, nm) && prop_alive(e)) return props[e].actor;
    return 0;
}
uint64_t coop_mirror_named(const char *nm, const float p[3], float m) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS && copies_live[i]; k++) {
            const float *q = slots[i].mir[k].pos;
            if (slots[i].mir[k].state == 3 && slots[i].mir[k].ticks >= COPY_WARMUP && !strcmp(slots[i].mir[k].name, nm) && copy_alive(&slots[i], k) &&
                (q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]) + (q[2] - p[2]) * (q[2] - p[2]) <= m * m) return slots[i].mir[k].actor;
        }
    return 0;
}
int coop_drop_taken(uint32_t n) { return drop_gone_has(n); }
uint64_t coop_left_world(void) { return left_world(); }
int coop_obj_ident(uint64_t a, int *owner, uint32_t *id) {
    if (!a) return 0;
    if (coop_ent_ride_name(a, id)) { *owner = COOP_RIDE_ENTITY; return 1; }   // (an entity: named by its Eid in every game)
    for (int e = 0; e < PROPS_N; e++)
        if (prop_is(e, a) && (props[e].made || props[e].touched)) {
            *owner = coop_net_id();
            *id = props[e].made ? props[e].id : COOP_OBJ_KEYED | (props[e].key & ~COOP_OBJ_KEYED);
            return 1;
        }
    Slot *cs;
    int ck;
    if (copy_of(a, &cs, &ck)) { *owner = cs->net_id, *id = cs->mir[ck].id; return 1; }
    for (int k = 0; k < 128; k++)
        if (key_is(k, a) && key_found[k].last) { *owner = key_found[k].from, *id = COOP_OBJ_KEYED | key_found[k].key; return 1; }
    uint32_t coop_actor_world_key(uint64_t a);   // coop_world.c
    uint32_t key = coop_actor_world_key(a);
    if (!key) return 0;
    *owner = coop_net_id(), *id = COOP_OBJ_KEYED | (key & ~COOP_OBJ_KEYED);
    return 1;
}
// The actor here that coop_obj_ident's (owner, id) names in its owner's game, with that name; 0 if none (yet). A key
// not found among the objects known here scans every actor (coop_actors_all) at most once a second.
uint64_t coop_obj_find(int owner, uint32_t id, const char *name) {
    if (!id) return 0;
    if (!(id & COOP_OBJ_KEYED) && owner == coop_net_id()) {
        for (int e = 0; e < PROPS_N; e++)
            if (props[e].actor && props[e].made && props[e].id == id && prop_alive(e) && !strcmp(props[e].name, name)) return props[e].actor;
        return 0;
    }
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {   // a copy here of that player's object (a keyed one too, where this game lacks it)
        if (slots[i].state == FREE || slots[i].source != SRC_NET) continue;
        if (!(id & COOP_OBJ_KEYED) && slots[i].net_id != owner) continue;
        for (int k = 0; k < COOP_OBJS; k++)
            if (slots[i].mir[k].state == 3 && slots[i].mir[k].id == id && copy_alive(&slots[i], k)) return slots[i].mir[k].actor;
    }
    if (!(id & COOP_OBJ_KEYED)) return 0;
    uint32_t key = id & ~COOP_OBJ_KEYED;
    for (int e = 0; e < PROPS_N; e++)
        if (props[e].actor && (props[e].key & ~COOP_OBJ_KEYED) == key && prop_alive(e) && !strcmp(props[e].name, name)) return props[e].actor;
    uint64_t a = key_cached(key, name);
    if (a) return a;
    static int64_t last_scan = -1000000000;
    int64_t now = frame_step_world_us();
    if (now - last_scan < 1000000) return 0;
    last_scan = now;
    static KeyFind kf;
    kf.n = 1, kf.key[0] = key, kf.actor[0] = 0, kf.name[0] = name;
    void coop_actors_all(void (*fn)(uint64_t, const char *, uint32_t, void *), void *arg);   // coop_world.c
    coop_actors_all(keyfind_fn, &kf);
    return kf.actor[0];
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
    static int said;
    RideObj objs[64];
    float p[3], r[9];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(me + COOP_ACTOR_ROT, r, 36)) return;
    {   // On a sky dragon's body: stated in that body's frame; its own body carries this Link (coop_dragon.c)
        int coop_dragon_ride_here(uint32_t *id, float p[3], float r[9]);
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
            uint64_t en_support_any(void);   // coop_enemy_copy.c: read at phase 0
            void coop_lift_contact(int on_it);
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
    const char *coop_ent_label(uint64_t actor, char *buf, int n);   // coop_ent_log.c
    char lab[96];
    if (now_us - said_us > 1000000) {
        if (said_skipped) rt_log("coop: ride: %d more changes in that second", said_skipped);
        said_us = now_us, said_n = said_skipped = 0;
    }
    (void)said;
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
// An EquipmentUser's item of a synced slot kind (0 weapon, 1 bow, 2 shield): its actor, or 0.
static uint64_t eq_item(uint64_t eq, int kind) {
    for (int row = 0; eq && row < 24; row++) {
        uint64_t a = gear_row_actor(eq, row);
        char nm[32];
        if (a && gear_kind(coop_actor_name(a, nm, sizeof nm)) == kind) return a;
    }
    return 0;
}
// An actor's gear of a synced slot kind (0 weapon, 1 bow, 2 shield), or 0 (coop_enemy_hitfx.c: a blow's source).
uint64_t coop_link_gear(uint64_t actor, int kind) { return actor ? eq_item(eq_of_actor(actor), kind) : 0; }
// The reference object of an actor's EquipmentUser row (0 the weapon), or 0 (coop_world.c: a stand-in's sword's
// handle in a contact it sends on).
// A row that holds no actor by the game's test of a link (gear_row_actor) gives 0, as eq_item does: a row left on a
// deleted actor would name another actor made at its address (coop_life.c's veto would keep that one off a contraption).
uint64_t coop_eq_row_ref(uint64_t actor, int row) {
    uint64_t eq = coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x230);
    return eq && row >= 0 && row < 24 && gear_row_actor(eq, row) ? coop_rd_ptr(eq + GEAR_TABLE + 0x18 * (uint64_t)row) : 0;
}
// The weapon an actor's EquipmentUser holds, or 0: an item of the weapon kind (eq_item) in an alive actor state (2 to
// 6; whether a stand-in's held weapon runs its own calc, which coop_world_live_now goes by, is not known). Row 0's actor alone is not enough: once the slot was emptied it still pointed at the actor it had held, and
// in the second camp play (2026-11-18) the checker's record placed a bare-handed stand-in's "weapon" 137 to 175 m
// away for two minutes (coop_check.c, the "sl" entries).
uint64_t coop_eq_weapon(uint64_t actor) {
    uint64_t w = eq_item(coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x230), 0);
    int32_t st = -1;
    return w && coop_rd(w + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 ? w : 0;
}
// The reference object of the first EquipmentUser row holding a bow (gear_kind 1), or 0: a stand-in's bow, the
// weapon of an arrow hit its owner's game sends on (coop_world.c, ce_take).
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
    uint64_t sh = eq_item(eq, 2);
    float l[3], r[9], sr[9], m[9];
    if (!sh || (st->flags >> 10 & 1) || !item_local(me, sh, l) || l[1] > 0.5f) return;
    if (!coop_rd(me + COOP_ACTOR_ROT, r, 36) || !coop_rd(sh + COOP_ACTOR_ROT, sr, 36)) return;
    for (int i = 0; i < 3; i++)   // the shield's rotation in the Link's frame: R^T S
        for (int j = 0; j < 3; j++) m[i * 3 + j] = r[0 * 3 + i] * sr[0 * 3 + j] + r[1 * 3 + i] * sr[1 * 3 + j] + r[2 * 3 + i] * sr[2 * 3 + j];
    st->flags |= 1u << 11;
    static int said_ss;
    if (said_ss++ < 3) rt_log("coop: this Link's shield is out of hand under it (%.2f %.2f %.2f in its frame): sent as placed", l[0], l[1], l[2]);
    memcpy(st->shield_pos, l, 12);
    mat_quat(m, st->shield_q);
}
static void shield_place(Cpu *c, Slot *s) {
    s->shield_actor = 0;
    if (!s->shield_placed || !s->actor) return;
    uint64_t sh = eq_item(eq_of_actor(s->actor), 2);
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
    uint64_t model = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(sh + 0x228) + 0x8) + 0x28);
    if (model) {
        memcpy((void *)(uintptr_t)(model + 0x1f8), m, sizeof m);
        ST8(model + 0x240, LD8(model + 0x240) | 1);
        coop_guest_call(c, MOD_MAIN_BASE + PROXY_MODEL_PUSH, model, 0, 0, 0);
    }
    // its physics body too: it wrote the actor's place back to where the body was (surf.txt, 2026-11-05)
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, sh, (uint64_t)(uintptr_t)m, 0, 0);
}

static uint64_t model_of(uint64_t a) { return a ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x8) + 0x28) : 0; }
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
    uint64_t tbl = coop_rd_ptr(actor + 0x228), c0 = tbl ? coop_rd_ptr(tbl) : 0, bb = c0 ? coop_rd_ptr(c0 + 0x10) : 0;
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
static uint64_t fan_comp(uint64_t a, int k) { uint64_t t = coop_rd_ptr(a + 0x228); return t ? coop_rd_ptr(t + 8 * (uint64_t)k) : 0; }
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
            uint64_t d0 = coop_rd_ptr(coop_rd_ptr(fan + 0x228) + 0x2f8);
            uint32_t flag = 0;
            if (!have_rec && d0 && coop_rd(d0 + 0x1a4, &flag, 4) && flag && have_prev) {
                coop_rd(d0 + 0x1a0, rec, sizeof rec), have_rec = 1;
                int n = 0;
                for (int i = 0; i < 0x160 / 4; i++) n += chg[i] = memcmp(rec + 4 * i, prev + 4 * i, 4) != 0;
                rt_log("coop: test: fanset: hit record kept at %.3f s, %d words changed", now, n);
            } else if (!have_rec && d0 && coop_rd(d0 + 0x1a0, prev, sizeof prev)) have_prev = 1;
            uint64_t d2 = fan2 ? coop_rd_ptr(coop_rd_ptr(fan2 + 0x228) + 0x2f8) : 0;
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
        uint64_t dc = coop_rd_ptr(coop_rd_ptr(fan + 0x228) + 0x2f8);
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
            uint64_t phys = coop_rd_ptr(coop_rd_ptr(arrow + 0x228) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
            uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
            _Alignas(16) float v[4] = {0, 0, -30, 0};
            if (body) coop_guest_call(c, MOD_MAIN_BASE + 0x567750, body, (uint64_t)(uintptr_t)v, 0, 0);
            float q[3] = {0};
            coop_rd(arrow + COOP_ACTOR_POS, q, 12);
            rt_log("coop: test: fanset: arrow body %llx at %.2f %.2f %.2f", (unsigned long long)body, q[0], q[1], q[2]);
        }
        return;
    }
    if (which == 4) {   // 4: which code writes [comp107]+0x398 (the word the game puts back): a write watch for 1 s at 30 s
        int coop_watch_arm(uint64_t addr, uint64_t len);   // coop_watch_win.c
        void coop_watch_disarm(void);
        extern int coop_watch_writes;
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
    if (!f->got && att_state(a) == 4 && att_link(att_comp(a) + 0x2f0) == f->item) f->got = a;
}
static void proxy_fuse_scale(Slot *s, const float sc[3]) {
    static uint64_t found[COOP_MAX_PLAYERS], found_on[COOP_MAX_PLAYERS];
    static char found_name[COOP_MAX_PLAYERS][48];
    static int t[COOP_MAX_PLAYERS], said;
    int i = (int)(s - slots);
    if (found_on[i] != s->actor) found[i] = 0, found_on[i] = s->actor;
    if (found[i] && !actor_is(found[i], found_name[i])) found[i] = 0;
    uint64_t eq = s->actor ? eq_of_actor(s->actor) : 0;
    if (!eq || !eq_points_to(eq, s->actor)) return;
    uint64_t shield = eq_item(eq, 2);
    if (!shield) return;
    if (!found[i] || ++t[i] % 10 == 0) {
        OnItem ss = {.item = shield};
        void coop_actors_live(void (*fn)(uint64_t actor, void *arg), void *arg);   // coop_world.c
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
static void audit_vec(FILE *f, const char *key, const float *p) { fprintf(f, ",\"%s\":[%.3f,%.3f,%.3f]", key, p[0], p[1], p[2]); }
static void audit_str(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) if (*s != '"' && *s != '\\' && (unsigned char)*s >= 32) fputc(*s, f);
    fputc('"', f);
}
static void audit_gear(FILE *f, const char *key, const char *g, int w, int n) {   // (n names of w letters each)
    fprintf(f, ",\"%s\":[", key);
    for (int k = 0; k < n; k++) fputs(k ? "," : "", f), audit_str(f, g + k * w);
    fputc(']', f);
}
static uint64_t made_actor(uint32_t id) {   // the actor of an object this game sends, by its number or key
    for (int i = 0; i < 32; i++) if (my_arrows[i].actor && my_arrows[i].mine && my_arrows[i].id == id) return my_arrows[i].actor;
    for (int e = 0; e < PROPS_N; e++) {
        if (!props[e].actor || !prop_is(e, props[e].actor)) continue;
        if (props[e].made && props[e].id == id) return props[e].actor;
        if (!props[e].made && (id & COOP_OBJ_KEYED) && (COOP_OBJ_KEYED | (props[e].key & ~COOP_OBJ_KEYED)) == id) return props[e].actor;
    }
    return 0;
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
    int coop_ent_log_take_mark(void);   // coop_ent_log.c: the tester's mark was pressed: a line at once, beside the second's
    if (!on || (sec == last_s && !coop_ent_log_take_mark())) return;
    last_s = sec;
    if (!f && !(f = fopen("logs/audit.jsonl", "w"))) { on = 0, audit_rec = 0; return; }
    int coop_life_of(uint64_t a), coop_life_max_of(uint64_t a);
    float p[3] = {0};
    coop_rd(me + COOP_ACTOR_POS, p, 12);
    fprintf(f, "{\"t\":%.3f,\"id\":%d,\"world\":%.2f,\"tod\":%.1f,\"weather\":%d", now / 1e9, coop_net_id(), frame_step_world_us() / 1e6,
            day_seconds(), weather_now);
    fprintf(f, ",\"loading\":%d,\"paused\":%d", coop_sess_loading() != 0, coop_sess_paused() != 0);   // (the checks of left, away, star and sage leave such lines out)
    // (what this game was told to show and since when: the audit judges a guest's weather only once a force has had
    // its fade, tools/coop/sync_audit.py)
    fprintf(f, ",\"wx_forced\":%d,\"wx_forced_at\":%.2f", weather_forced, weather_forced_at);
    // (the weather's state here, as sent: the forecast climate object's from, to and fade, and the rainfall; whether this
    // game is pinned to the host's: tools/coop/sync_audit.py "weather-state")
    if (wx_have) fprintf(f, ",\"wx\":[%d,%d,%.3f,%.3f],\"wx_pinned\":%d", wx_from, wx_to, wx_fade, wx_rain, wx_pinned);
    // (the fields: the area's and the below-height climate objects, which one this place shows, and which of the host's
    // this game is pinned to; "The weather's fields")
    if (wx_have) fprintf(f, ",\"wxa\":[%d,%d,%.3f],\"wxl\":[%d,%d,%.3f],\"wxk\":%d,\"wx_pin_k\":%d", wx_obj[0].from, wx_obj[0].to, wx_obj[0].fade,
                         wx_obj[2].from, wx_obj[2].to, wx_obj[2].fade, wx_k, wx_pinned ? wx_pin_k : -1);
    fprintf(f, ",\"me\":{\"life\":%d,\"max\":%d,\"hands\":%u,\"eaten\":%u", coop_life_of(me), coop_life_max_of(me), (st->flags >> 8) & 7, (st->flags >> 14) & 1);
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
        uint64_t eq = eq_of_actor(s->actor);
        unsigned hands = 0;
        if (eq && eq_points_to(eq, s->actor) && !this_paused) {
            eq_gear(eq, g);
            static const uint64_t hand_of[3] = {0, 3, 4};
            for (int k = 0; k < 3; k++) if (gear_in_hand(c, eq, hand_of[k]) > 0) hands |= 1u << k;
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
            uint64_t model = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x8) + 0x28);
            float mt[12];
            if (model && coop_rd(model + 0x1f8, mt, sizeof mt)) q[0] = mt[3], q[1] = mt[7], q[2] = mt[11];
        }
        fprintf(f, "%s{\"id\":%u,\"name\":", i ? "," : "", sent[i].id);
        audit_str(f, sent[i].name);
        // (its own actor here: its state (+0x24; 4 awake, 6 asleep) and whether it ran its calc in the last second;
        // -1 both when this game's actor of it is not known. A copy elsewhere outliving this actor is a "ghost" to the
        // audit: the shock dome of the first camp play was sent 63 s after it ended, research players/P2 section 4)
        int32_t ast = -1;
        if (a && !coop_rd(a + COOP_ACTOR_STATE, &ast, 4)) ast = -1;
        int coop_world_live_now(uint64_t a);   // coop_world.c
        fprintf(f, ",\"flags\":%u,\"st\":%d,\"live\":%d", sent[i].flags, (int)ast, a ? coop_world_live_now(a) : -1);
        if (sent[i].life || sent[i].ex) fprintf(f, ",\"life\":%d,\"ex\":%d", sent[i].life, sent[i].ex);
        if (sent[i].att[0]) fputs(",\"att\":", f), audit_str(f, sent[i].att);
        audit_vec(f, "p", q);
        fputc('}', f);
    }
    // this Link's attack effects since the last line, and those shown about each stand-in (attack_fx_scan)
    fputs("],\"fx\":[", f);
    first = 1;
    for (int i = 0; i < afx_n; i++) {
        if (afx[i].owner) continue;
        fprintf(f, "%s{\"t\":%.3f,\"name\":", first ? "" : ",", afx[i].t);
        first = 0;
        audit_str(f, afx[i].name);
        audit_vec(f, "p", afx[i].p);
        fputc('}', f);
    }
    fputs("],\"fx_near\":[", f);
    first = 1;
    for (int i = 0; i < afx_n; i++) {
        if (!afx[i].owner) continue;
        fprintf(f, "%s{\"t\":%.3f,\"owner\":%d,\"name\":", first ? "" : ",", afx[i].t, afx[i].owner);
        first = 0;
        audit_str(f, afx[i].name);
        audit_vec(f, "p", afx[i].p);
        fputc('}', f);
    }
    fprintf(f, "],\"fx_lost\":%d", afx_lost);
    afx_n = 0;
    { void coop_enemy_loot_audit(FILE *f); coop_enemy_loot_audit(f); }   // the noted drops since the last line (coop_enemy_loot.c)
    // the copies shown here of the others' objects (where they are shown) and the placed objects held here at
    // another game's report
    fputs(",\"copies\":[", f);   // (the sent list was closed before the attack effects)
    first = 1;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS; k++) {
            Slot *s = &slots[i];
            if (s->mir[k].state != 3 || !s->mir[k].actor) continue;
            float q[3];
            memcpy(q, s->mir[k].pos, 12);   // where it is put (an arrow's actor is kept 300 m under)
            int arrowish = strstr(s->mir[k].name, "Arrow") || (s->mir[k].flags & (COOP_OBJ_FUSED | COOP_OBJ_ONLINK));
            if (!arrowish || s->mir[k].blowing) coop_rd(s->mir[k].actor + COOP_ACTOR_POS, q, 12);
            fprintf(f, "%s{\"owner\":%d,\"id\":%u,\"name\":", first ? "" : ",", s->net_id, s->mir[k].id);
            first = 0;
            audit_str(f, s->mir[k].name);
            fprintf(f, ",\"alive\":%d,\"blowing\":%d", copy_alive(s, k), s->mir[k].blowing);
            audit_vec(f, "p", q);
            fputc('}', f);
        }
    fputs("]", f);
    { void coop_sage_audit(FILE *f, Cpu *c); coop_sage_audit(f, c); }   // coop_sage.c
    { void coop_korok_audit(FILE *f); coop_korok_audit(f); }   // coop_korok.c
    fputs(",\"held\":[", f);
    first = 1;
    for (int k = 0; k < 128; k++) {
        if (!key_is(k, key_found[k].actor) || !key_found[k].last || prop_tick - key_found[k].last > 60) continue;
        float q[3];
        if (!coop_rd(key_found[k].actor + COOP_ACTOR_POS, q, 12)) continue;
        fprintf(f, "%s{\"owner\":%d,\"id\":%u,\"name\":", first ? "" : ",", key_found[k].from, COOP_OBJ_KEYED | key_found[k].key);
        first = 0;
        audit_str(f, key_found[k].name);
        audit_vec(f, "p", q);
        fputc('}', f);
    }
    for (int k = 0; k < FIX_N * 2; k++) {   // (and the boards held here in an enemy copy's frame: fix_receive)
        float q[3];
        if (!fix_held[k].board || prop_tick - fix_held[k].last > 60 || !coop_rd(fix_held[k].board + COOP_ACTOR_POS, q, 12)) continue;
        fprintf(f, "%s{\"owner\":%d,\"id\":%u,\"name\":", first ? "" : ",", fix_held[k].from, fix_held[k].id);
        first = 0;
        audit_str(f, fix_held[k].name);
        audit_vec(f, "p", q);
        fputc('}', f);
    }
    fputs("]", f);   // (enemies: the mismatch checker's own record, coop_check.c)
    void coop_ent_audit(FILE *f);   // coop_ent_bench.c: the entities and the devices that are none
    coop_ent_audit(f);
    void coop_net_rate_audit(FILE *f);   // coop_net.c: bytes and datagrams sent and received since the line before, by kind
    coop_net_rate_audit(f);
    fputs("}\n", f);
    fflush(f);
}
// (record, TOTK_COOP_DEBUG=1) Probe A for the Earthwake on the stand-in (research players/P1 section 5.4; PLAN.md step
// 4a item 4, fix B: the stand-in shoots its own PlayerAttackGrave). Once per slot, 300 ticks after it went LIVE: the
// stand-in's components that shooting reads, beside this game's Link's. comps = [actor+0x228]: +0x448 the Shooter,
// +0x128 the slot the shot's target is read from (main+0x1b26edc does not check it for null), +0x230 the
// EquipmentUser (+0x4614 the charge ratio the grave reads), +0x440 Shootable (0 expected on both). In the Shooter, the
// rows of 0x38 bytes at [+0x20], count +0x2c: the PlayerAttackGrave row has +0x00 0xd111dbe1 (the name's murmur3),
// +0x08 its MaxActors (1 expected). Then once, the live PlayerAttackGrave actors: 1 + the number of stand-ins if each
// Shooter pools its own. Read-only.
static uint32_t grave_row(uint64_t shooter, int *row, uint64_t *w28) {
    uint64_t tab = shooter ? coop_rd_ptr(shooter + 0x20) : 0;
    int32_t n = 0;
    *row = -1, *w28 = 0;
    if (!tab || !coop_rd(shooter + 0x2c, &n, 4) || n <= 0 || n > 32) return 0;
    for (int i = 0; i < n; i++) {
        uint32_t key = 0, max = 0;
        if (!coop_rd(tab + (uint64_t)i * 0x38, &key, 4) || key != 0xd111dbe1u) continue;
        coop_rd(tab + (uint64_t)i * 0x38 + 0x08, &max, 4), coop_rd(tab + (uint64_t)i * 0x38 + 0x28, w28, 8);
        *row = i;
        return max;
    }
    return 0;
}
static void grave_count_fn(uint64_t a, void *arg) {
    char nm[48], *line = arg;
    if (strcmp(coop_actor_name(a, nm, sizeof nm), "PlayerAttackGrave")) return;
    int32_t st = -1;
    uint32_t id = 0;
    coop_rd(a + COOP_ACTOR_STATE, &st, 4), coop_rd(a + 0x380, &id, 4);
    size_t l = strlen(line);
    if (l + 48 < 512) snprintf(line + l, 512 - l, " [%llx state %d id %u]", (unsigned long long)a, (int)st, id);
}
static void probe_standin_shooter(int slot, uint64_t standin, uint64_t me) {
    uint64_t ck[2] = {coop_rd_ptr(standin + 0x228), coop_rd_ptr(me + 0x228)}, sh[2], s128[2], eq[2], shoot[2] = {0, 0};
    uint32_t r4614[2] = {0, 0}, max = 0;
    int row = -1;
    uint64_t w28 = 0;
    for (int k = 0; k < 2; k++) {
        sh[k] = ck[k] ? coop_rd_ptr(ck[k] + 0x448) : 0, s128[k] = ck[k] ? coop_rd_ptr(ck[k] + 0x128) : 0;
        eq[k] = ck[k] ? coop_rd_ptr(ck[k] + 0x230) : 0;
        if (eq[k]) coop_rd(eq[k] + 0x4614, &r4614[k], 4);
    }
    shoot[0] = ck[0] ? coop_rd_ptr(ck[0] + 0x440) : 0;
    max = grave_row(sh[0], &row, &w28);
    rt_log("coop: probe: slot %d stand-in comps %llx: shooter %llx (grave row %d, max %u, +0x28 %llx), +0x128 %llx, equipment %llx "
           "(+0x4614 %u), shootable %llx; this Link: shooter %llx, +0x128 %llx, equipment %llx (+0x4614 %u)",
           slot, (unsigned long long)ck[0], (unsigned long long)sh[0], row, max, (unsigned long long)w28, (unsigned long long)s128[0],
           (unsigned long long)eq[0], r4614[0], (unsigned long long)shoot[0], (unsigned long long)sh[1], (unsigned long long)s128[1],
           (unsigned long long)eq[1], r4614[1]);
    static int counted;
    if (counted++) return;
    void coop_actors_live(void (*fn)(uint64_t actor, void *arg), void *arg);   // coop_world.c
    char line[512] = "";
    coop_actors_live(grave_count_fn, line);
    int n = 0;
    for (const char *q = line; (q = strchr(q, '[')); q++) n++;
    rt_log("coop: probe: live PlayerAttackGrave actors: %d:%s", n, line);
}
// ---- The Earthwake Technique on a stand-in (PLAN.md step 4a item 4, fix B; research players/P1 sections 4 and 5;
// docs/coop/facts/player.md section 8). The Earthwake's shockwave is the Link's pooled PlayerAttackGrave: the Player's
// AI node ExecutePlayerSpecialAttack shoots it when the charge starts (main+0x1d06720), queues 0x7691000b ("shoot
// spike", the burst) to it when the charge ends and 0x7691000c when the node leaves (after every burst, about 0.5 s
// later, and alone on a cancel; Probe C, the second camp play, 2026-11-18). The grave bursts only on 0x7691000b, and a
// stand-in runs no AI, so nothing in the other game ever made one burst.
// The owner sends three counters (NetState.earthwake): its grave woke (read each tick), and the two messages its node
// sent to it (seen in the message queue hook, coop_life.c coop_life_v3, through coop_players_grave_msg), with the
// charge ratio the grave reads at the burst. The other game plays them on the stand-in in that order: it shoots the
// stand-in's own grave through the same call (the PlayerPuppet keeps the Player's ShooterParam: Probe A found its
// grave row, max 1), copies the ratio to the stand-in's EquipmentUser +0x4614 and queues the same two messages on the
// stand-in's channel. The grave's hits on synced enemies are dropped as a stand-in's are (coop_contact.c, by the grave
// itself as well as by its shooter): its owner's game counts its own grave's.
// The PlayerAttackGrave of an actor's Shooter, or 0. Its grave row (grave_row) holds the pool entries at [row+0x10],
// 0xf8 bytes each (main+0x1bfd18c), MaxActors 1, so entry 0; each entry's actor link at +0x20 (what main+0x1d06720
// copies into its handle): +0x28 the holder, +0x30 the id; the actor is [holder+0x40] while [holder+0x48] is that id
// (main+0x1b2f20). Read from the code only: the pool's layout has not been seen in a run (the log below says).
static uint64_t grave_of(uint64_t actor) {
    uint64_t comps = actor ? coop_rd_ptr(actor + 0x228) : 0, sh = comps ? coop_rd_ptr(comps + 0x448) : 0, w28 = 0;
    int row = -1;
    if (!sh || !grave_row(sh, &row, &w28) || row < 0) return 0;
    uint64_t tab = coop_rd_ptr(sh + 0x20), ent = tab ? coop_rd_ptr(tab + (uint64_t)row * 0x38 + 0x10) : 0;
    uint64_t holder = ent ? coop_rd_ptr(ent + 0x28) : 0;
    uint32_t id = 0xffffffffu, hid = 0;
    if (!holder || !coop_rd(ent + 0x30, &id, 4) || id == 0xffffffffu || !coop_rd(holder + 0x48, &hid, 4) || hid != id) return 0;
    return coop_rd_ptr(holder + 0x40);
}
// The owner's side. ew_charge_n counts its grave waking (state 4) on the tick; the message counts are kept by the hook,
// which may run on another thread. ew_channel is this Link's message channel (+0x378), set each tick, so the hook
// compares one word and looks nothing up.
static _Atomic uint64_t ew_channel;
static _Atomic uint8_t ew_burst_n, ew_end_n, ew_ratio;
static uint8_t ew_charge_n;
void coop_players_grave_msg(uint64_t channel, uint32_t id) {   // coop_life.c: a message queued on channel
    uint64_t me_ch = atomic_load(&ew_channel);
    if (!me_ch || channel != me_ch || (id != 0x7691000bu && id != 0x7691000cu)) return;
    if (id == 0x7691000cu) { atomic_fetch_add(&ew_end_n, 1); return; }
    // (the EquipmentUser at [comps+0x230], read without eq_of_actor, which writes its cache: this may be another thread)
    uint64_t me = me_ch - 0x378, eq = coop_rd_ptr(coop_rd_ptr(me + 0x228) + 0x230);
    uint32_t r = 0;
    if (eq) coop_rd(eq + 0x4614, &r, 4);
    atomic_store(&ew_ratio, (uint8_t)(r > 3 ? 3 : r));
    atomic_fetch_add(&ew_burst_n, 1);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: earthwake: this Link's burst (its charge ratio %u%s)", r, r > 3 ? ", sent as 3" : "");
}
uint64_t coop_players_ew_channel(void) { return atomic_load(&ew_channel); }
static uint8_t ew_owner_tick(uint64_t me) {
    static int was_awake, was_st = -2;
    atomic_store(&ew_channel, me + 0x378);
    uint64_t g = grave_of(me);
    int32_t st = -1;
    if (g) coop_rd(g + COOP_ACTOR_STATE, &st, 4);
    int awake = g && st == 4;
    if (awake && !was_awake) {
        ew_charge_n++;
        static int said;
        uint32_t id = 0;
        coop_rd(g + 0x380, &id, 4);
        // (the state before says whether the pool's grave was there asleep first: -1 it was not found then)
        if (said++ < 20) rt_log("coop: earthwake: this Link's grave %llx (id %u) woke from state %d: a charge", (unsigned long long)g, id, was_st);
    }
    was_awake = awake, was_st = st;
    return (uint8_t)((ew_charge_n & 3) | (atomic_load(&ew_burst_n) & 3) << 2 | (atomic_load(&ew_end_n) & 3) << 4 | (atomic_load(&ew_ratio) & 3) << 6);
}
// The receiving side. Whether an actor is a live stand-in's PlayerAttackGrave or PlayerShockWave (the ones ew_shoot and
// wave_shoot shoot for its owner): the contact filter and the audit tell it from this Link's own by it.
int coop_players_standin_shot(uint64_t a) {
    if (!a) return 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)   // (of a live stand-in's own pool: read each time, as a gone one's address may be reused)
        if (slots[i].state == LIVE && slots[i].actor && (grave_of(slots[i].actor) == a || wave_of(slots[i].actor) == a)) return 1;
    return 0;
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
// main+0x1d06720 reads the shot's target from the component at [comps+0x128] through main+0x1b26edc, which does not
// check it for null; the PlayerPuppet has none there (Probe A: 0, this Link's is set). For the call that slot points at
// this zeroed block: main+0x1b26edc reads its +0xe8 (0: no target) and returns 0, and main+0x1d06720 takes its own other
// branch, the shot 1 m ahead of the actor (main+0x1bf8f74). Put back to 0 right after the call.
static _Alignas(16) uint8_t ew_no_target[0x100];
static void ew_send(Cpu *c, int i, Slot *s, uint32_t id) {
    uint64_t g = grave_of(s->actor);
    uint32_t key = 0;
    static int said;
    if (!g || !coop_rd(g + 0x380, &key, 4)) {
        if (said++ < 20) rt_log("coop: earthwake: slot %d: no grave to send %#x to", i, id);
        return;
    }
    // (the header as the node's own: word 0 the receiver's id, the message id, no payload. The node's payload, a
    // 0x58-byte body main+0x1959574 makes, is not read by the grave's listeners, which compare the id alone)
    static _Alignas(16) uint8_t msg[16];
    memset(msg, 0, sizeof msg), memcpy(msg, &key, 4), memcpy(msg + 4, &id, 4);
    coop_guest_call(c, MOD_MAIN_BASE + 0x2b76c34, s->actor + 0x378, (uint64_t)(uintptr_t)msg, 0, 0);
    int32_t st = -1;
    coop_rd(g + COOP_ACTOR_STATE, &st, 4);
    if (said++ < 20) rt_log("coop: earthwake: slot %d: %s sent to its grave %llx (id %u, state %d)", i, id == 0x7691000bu ? "the burst" : "the end",
                            (unsigned long long)g, key, (int)st);
}
static void ew_shoot(Cpu *c, int i, Slot *s) {
    uint64_t comps = coop_rd_ptr(s->actor + 0x228), sh = comps ? coop_rd_ptr(comps + 0x448) : 0, w28 = 0;
    int row = -1;
    static int said;
    s->ew_shot = 0;
    if (!sh || !grave_row(sh, &row, &w28) || row < 0) {   // (another character's stand-in may have no Shooter or no grave row)
        if (said++ < 20) rt_log("coop: earthwake: slot %d: its stand-in has no Shooter with a grave row: not shot", i);
        return;
    }
    uint8_t *h = s->ew_handle;
    if (LD64((uintptr_t)h) == 0) {   // (the handle main+0x1d06720 fills, made as that function makes its own: empty, id -1)
        memset(h, 0, sizeof s->ew_handle);
        ST64((uintptr_t)h, MOD_MAIN_BASE + 0x361dbf8), ST32((uintptr_t)h + 0x10, 0xffffffffu), h[0x14] = 1;
    }
    uint64_t att = coop_rd_ptr(comps + 0x128);
    if (!att) ST64(comps + 0x128, (uint64_t)(uintptr_t)ew_no_target);
    int ok = (int)(coop_guest_call(c, MOD_MAIN_BASE + 0x1d06720, s->actor, (uint64_t)(uintptr_t)h, 0, 0) & 1);
    if (!att) ST64(comps + 0x128, 0);
    uint64_t g = grave_of(s->actor);
    int32_t st = -1;
    uint32_t id = 0;
    if (g) coop_rd(g + COOP_ACTOR_STATE, &st, 4), coop_rd(g + 0x380, &id, 4);
    // (a shot the call refused is not played on: its burst and end would go to the grave asleep in the pool)
    s->ew_grave = g, s->ew_shot = ok;
    if (said++ < 20)
        rt_log("coop: earthwake: slot %d: its stand-in's grave shot (answered %d%s): %llx state %d id %u; handle id %d", i, ok,
               att ? ", its own target slot" : "", (unsigned long long)g, (int)st, id, (int)LD32((uintptr_t)h + 0x10));
}
// The Earthwake's look on the Link: the glow and the field the caster's game shows while it charges. They are not the
// grave's (its burst plays its own XLink key 'Grave' on itself, which the stand-in's grave does) nor another actor's (no
// PlayerShockWave or Expand field woke in the third camp play, only the graves). ELink and SLink have entries named as
// the Player's AS commands DotonCharge and DotonHoming, none DotonSpike (ELink2/elink2.Product.140.belnk,
// SLink2/slink2.Product.140.bslnk), and the node ExecutePlayerSpecialAttack only tests the AS command (main+0x1bccd80
// and main+0x1cfcc50 with "DotonCharge", "DotonSpike"), playing nothing itself.
// They are XLink actions, not keys: an emit by key (main+0xa98cf8, as coop_enemy_fx.c plays a copy's held key) found
// neither in the step 4a run, both handles left empty. The Player's AS starts them through the component at
// [comps+0x298], the AS's XLink bridge: its update (main+0x253cb0, also run by the node
// OneShotXLinkRequestChangeAction, main+0x25aae54) walks the AS's running commands G = [[[comps+0x40]+0x18]+0x18]
// (count [G+0x18], entries [G+0x20] of 0x48 bytes, the name at [entry]+0x10). For the n-th it takes XLink action slot
// n + (s8)[bridge+0x2a]; when that slot's command name changed it calls main+0x2546ac(user + 0xb0, name, frame, slot)
// on the effect user [[bridge+0x80]+0x70] when [bridge+0x34] has the slot's bit, and on the sound user +0x78 when
// [bridge+0x38] has it. main+0x2546ac picks the user instance's slot and calls main+0x288df0, which finds the action of
// that name in the slot, ends the slot's current one and starts the new one's triggers. A name the slot has no action
// for, "" among them, ends the current one [read 2026-11-18].
// A stand-in runs no AS (it plays its owner's clips into its animation graph, coop_standin_anim.c), so its users never
// get these actions. So the owner sends its Doton AS command, and the other game makes the same call on the stand-in's
// users: the action of that name while the owner's Link is in DotonCharge or DotonHoming, "" when it leaves them. The
// slot and masks are read from the stand-in's own bridge when it has one (its +0x70 the stand-in), else from this
// game's Link's: the PlayerPuppet is made from the Player's pack (tools/coop/make_puppet_pack.py), its XLink user the
// Player's [guess: that the two users' action slots agree; the log line gives the bridge and the slot]. The command is
// the first running one: the owner's [comps+0x3a8]+0xb68, the entry the node tests, read 0 at every Earthwake of the
// step 4a run while the name went DotonCharge, DotonHoming, DotonSpike and none, so it is the entry's place in that
// list, not the command's number.
// The command: the Player component [comps+0x3a8] (main+0x0bd3698, what the node reads) holds the running entry at
// +0xb68; its name is [[G+0x20] + entry * 0x48]+0x10, under the count [G+0x18] (main+0x1bccd80).
static int ew_as_code(uint64_t me) {
    if (!me) return 0;
    uint64_t comps = coop_rd_ptr(me + 0x228), pc = comps ? coop_rd_ptr(comps + 0x3a8) : 0;
    if (!pc || coop_rd_ptr(pc + 0x18) != me) return 0;   // (the component names its actor at +0x18)
    int32_t idx = -1, n = 0;
    uint64_t g = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(comps + 0x40) + 0x18) + 0x18);
    if (!g || !coop_rd(pc + 0xb68, &idx, 4) || !coop_rd(g + 0x18, &n, 4) || idx < 0 || idx >= n || n > 100000) return 0;
    uint64_t e = coop_rd_ptr(coop_rd_ptr(g + 0x20) + (uint64_t)idx * 0x48), np = e ? coop_rd_ptr(e + 0x10) : 0;
    char nm[16] = "";
    if (!np || !coop_rd(np, nm, 15)) return 0;
    nm[15] = 0;
    int code = !strcmp(nm, "DotonCharge") ? 1 : !strcmp(nm, "DotonHoming") ? 2 : !strcmp(nm, "DotonSpike") ? 3 : 0;
    static int was, said;
    if (code != was && said++ < 40)
        rt_log("coop: earthwake: this Link's AS command is %s (running entry %d of %d)", code ? nm : "not a Doton one", (int)idx, (int)n);
    was = code;
    return code;
}
// The AS's XLink bridge (above) of an actor, 0 when it has none naming it at +0x70.
static uint64_t ew_bridge(uint64_t actor) {
    uint64_t b = actor ? coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x298) : 0;
    return b && coop_rd_ptr(b + 0x70) == actor ? b : 0;
}
static void ew_as_tick(Cpu *c, int i, Slot *s) {
    static const char *const action_of[4] = {"", "DotonCharge", "DotonHoming", ""};
    static _Alignas(16) char name[16];
    static int said;
    if (s->ew_as_want == s->ew_as_have) return;
    s->ew_as_have = s->ew_as_want;
    const char *a = action_of[s->ew_as_want & 3];
    if (!*a && s->ew_fx_slot < 0) return;   // (nothing played: nothing to end)
    uint64_t own = ew_bridge(s->actor), b = own ? own : ew_bridge(coop_player_actor());
    uint64_t xl = coop_rd_ptr(coop_rd_ptr(s->actor + 0x228) + 0x68);
    if (own && coop_rd_ptr(own + 0x80)) xl = coop_rd_ptr(own + 0x80);   // (the bridge's own users when it has some)
    uint64_t eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    int8_t base = 0;
    uint32_t em = 0, sm = 0;
    if (!b || !coop_rd(b + 0x2a, &base, 1) || !coop_rd(b + 0x34, &em, 4) || !coop_rd(b + 0x38, &sm, 4)) {
        if (said++ < 40) rt_log("coop: earthwake: slot %d: no AS XLink bridge on the stand-in or this Link: '%s' not set", i, *a ? a : "(end)");
        return;
    }
    int slot = s->ew_fx_slot >= 0 ? s->ew_fx_slot : base;   // (the first running command's slot, above; an end in the slot set)
    snprintf(name, sizeof name, "%s", a);
    int on_e = eu && slot >= 0 && slot < 32 && (em >> slot & 1), on_s = su && slot >= 0 && slot < 32 && (sm >> slot & 1);
    if (on_e) coop_guest_call(c, MOD_MAIN_BASE + 0x2546ac, eu + 0xb0, (uint64_t)(uintptr_t)name, 0, (uint64_t)(uint32_t)slot);
    if (on_s) coop_guest_call(c, MOD_MAIN_BASE + 0x2546ac, su + 0xb0, (uint64_t)(uintptr_t)name, 0, (uint64_t)(uint32_t)slot);
    s->ew_fx_slot = *a ? slot : -1;
    if (said++ < 40)
        rt_log("coop: earthwake: slot %d: XLink action '%s' set on its stand-in in action slot %d (bridge %llx, the stand-in's "
               "own %d; effect user %llx %s, sound user %llx %s)", i, *a ? a : "(none: ended)", slot, (unsigned long long)b,
               own != 0, (unsigned long long)eu, on_e ? "set" : "not in the slot's mask", (unsigned long long)su,
               on_s ? "set" : "not in the slot's mask");
}
// ---- A Link's effects and sounds, carried to its stand-in ---------------------------------------------------------------
// A stand-in makes almost none of what its Link's game makes on its Link: footsteps, wet and grass trails (the foot
// component, main+0x3291a0, which reads the AS's running clips, and a stand-in's AS runs none: it plays its owner's
// clips into its model by index), voice lines (main+0x4f4ed8), equipment noise (main+0x334358), and the rest (the players'
// census, build/players-as1: player 1's stand-in paired 5 of its Link's 187, player 2's 11 of 117). So every effect and
// sound made on this game's Link, at the one place an XLink event is set up (main+0x340b94, x0 the user, x1 the call
// table entry whose first word is the key), is carried by key to the other games, and there made on the stand-in's
// user of the same kind; one that is still alive a frame later (a held one: its handle, {pool u8, index s16 at +2,
// generation s32 at +4}, names a live event: the pool's base [main+0x395f388][pool] plus stride [main+0x395f390][pool]
// times the index, whose +0x20 is the generation, as main+0x7c44f8 checks it) is ended there when it ends here. One
// source per effect: the stand-in's own emits are refused, so what the stand-in made itself (FallFlap, WindDirect) is not made twice. A refused emit returns as
// the emit's own guard does (main+0x340bc8: before any store, x0 the user, the caller's handle left as it set it, its
// invalid form) [read]. Not carried: where the effect is placed after its emit (a footprint's contact point): it is made
// at the stand-in's user's own place.
// No end is dropped: ends go in a queue of their own, sent before the makes; a held one made here whose end could not be
// tracked, or one kept for longer than LFX_HELD_MAX_NS, is stopped here; a held one evicted from the table is stopped
// first. Every drop is counted in the log lines. The stop (main+0x6e34e8, a pair: the effect's handle at +0, the
// sound's at +8) checks each half's index for -1 and its generation first (main+0x6e367c) [read], so a blank or old
// handle is passed over.
extern PlatMutex en_lock;              // coop_enemy.c
void coop_lock_wait(PlatMutex *m);     // coop_spawn.c
#ifndef ENM_LINKFX
#define ENM_LINKFX 110                 // (coop_enemy.h)
#endif
typedef struct { uint32_t ev; uint8_t kind, mode, pad[2]; char key[48]; } MLinkFx;   // kind 1 effect, 2 sound; mode 1 made, 2 ended
#define LFX_OUT 1024
#define LFX_END 512
#define LFX_LIVE 256
#define LFX_IN 2048
#define LFX_HELD 256
#define LFX_HELD_MAX_NS 30000000000ull   // (a held one heard no end for this long is stopped here)
static PlatMutex lfx_lk;
static MLinkFx lfx_out[LFX_OUT], lfx_end[LFX_END];
static int lfx_out_n, lfx_end_n;
static struct { uint32_t ev; uint8_t kind, used; uint8_t h[8]; char key[48]; } lfx_live[LFX_LIVE];   // this Link's held ones
static struct { int from; MLinkFx m; } lfx_in[LFX_IN];
static _Atomic uint32_t lfx_in_w, lfx_in_r, lfx_ev;
static _Atomic uint32_t n_lfx_sent, n_lfx_made, n_lfx_ended, n_lfx_refused, n_lfx_local;
static _Atomic uint32_t n_lfx_drop_out, n_lfx_drop_end, n_lfx_untracked, n_lfx_drop_in, n_lfx_evicted, n_lfx_aged;
static __thread int lfx_inside;
// The user pointers the hook compares, read once a frame at phase 0 (lfx_owner_tick): this Link's, then each LIVE
// stand-in's, by slot. The hook reads none.
static _Atomic uint64_t lfx_me_eu, lfx_me_su, lfx_si_eu[COOP_MAX_PLAYERS], lfx_si_su[COOP_MAX_PLAYERS];
static int lfx_alive(const uint8_t h[8]) {
    int8_t pool = (int8_t)h[0];
    int16_t ix;
    int32_t gen;
    memcpy(&ix, h + 2, 2), memcpy(&gen, h + 4, 4);
    if (ix < 0 || pool < 0 || pool > 15) return 0;
    uint64_t bases = coop_rd_ptr(MOD_MAIN_BASE + 0x395f388), strides = coop_rd_ptr(MOD_MAIN_BASE + 0x395f390);
    uint64_t b = bases ? coop_rd_ptr(bases + 8ull * (uint64_t)pool) : 0, st = strides ? coop_rd_ptr(strides + 8ull * (uint64_t)pool) : 0;
    int32_t g = 0;
    return b && st && coop_rd(b + st * (uint64_t)ix + 0x20, &g, 4) && g == gen;
}
static int users_of(uint64_t actor, uint64_t *eu, uint64_t *su) {
    uint64_t xl = actor ? coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x68) : 0;
    *eu = xl ? coop_rd_ptr(xl + 0x70) : 0, *su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    return xl != 0;
}
static void lfx_put(MLinkFx *q, int *n, int cap, _Atomic uint32_t *drops, uint32_t ev, uint8_t kind, uint8_t mode, const char *key) {   // (under lfx_lk)
    if (*n >= cap) { atomic_fetch_add_explicit(drops, 1, memory_order_relaxed); return; }
    MLinkFx *m = &q[(*n)++];
    memset(m, 0, sizeof *m);
    m->ev = ev, m->kind = kind, m->mode = mode;
    snprintf(m->key, sizeof m->key, "%s", key);
}
// From coop_spawn.c at main+0x340b94's entry. 1: handled here (the emit made, or refused); 0: run on.
int coop_linkfx_emit(Cpu *c) {
    if (lfx_inside) return 0;
    uint64_t u = c->x[0];
    if (u < 0x10000) return 0;
    int kind = u == atomic_load_explicit(&lfx_me_eu, memory_order_relaxed) ? 1 : u == atomic_load_explicit(&lfx_me_su, memory_order_relaxed) ? 2 : 0, standin = -1;
    for (int i = 0; i < COOP_MAX_PLAYERS && !kind && standin < 0; i++)
        if (u == atomic_load_explicit(&lfx_si_eu[i], memory_order_relaxed) || u == atomic_load_explicit(&lfx_si_su[i], memory_order_relaxed)) standin = i;
    if (!kind && standin < 0) return 0;   // (neither this Link's nor a stand-in's: nothing read)
    char key[48] = "";
    uint64_t entry = c->x[1] > 0x10000 ? coop_rd_ptr(c->x[1]) : 0, kp = entry > 0x10000 ? coop_rd_ptr(entry) : 0;
    if (kp > 0x10000) coop_rd(kp, key, sizeof key - 1);
    key[sizeof key - 1] = 0;
    for (char *q = key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    if (kind && key[0]) {   // (this game's Link: made, then told)
        uint64_t hp = c->x[2];
        lfx_inside = 1, c->pc = MOD_MAIN_BASE + 0x340b94;
        rt_dispatch(c);
        lfx_inside = 0;
        uint8_t h[8] = {0};
        uint32_t ev = atomic_fetch_add_explicit(&lfx_ev, 1, memory_order_relaxed) + 1;
        int live = hp > 0x10000 && coop_rd(hp, h, 8) && lfx_alive(h);
        plat_mutex_lock(&lfx_lk);
        lfx_put(lfx_out, &lfx_out_n, LFX_OUT, &n_lfx_drop_out, ev, (uint8_t)kind, 1, key);
        if (live) {   // (a live event: kept, to tell its end; none free: told as untracked, the stand-in's game stops it by age)
            int j = 0;
            while (j < LFX_LIVE && lfx_live[j].used) j++;
            if (j < LFX_LIVE) lfx_live[j].used = 1, lfx_live[j].ev = ev, lfx_live[j].kind = (uint8_t)kind, memcpy(lfx_live[j].h, h, 8), snprintf(lfx_live[j].key, sizeof lfx_live[j].key, "%s", key);
            else atomic_fetch_add_explicit(&n_lfx_untracked, 1, memory_order_relaxed);
        }
        plat_mutex_unlock(&lfx_lk);
        return 1;
    }
    if (standin < 0) return 0;
    // (a stand-in's own: refused, its owner's carried instead)
    uint32_t k = atomic_fetch_add_explicit(&n_lfx_refused, 1, memory_order_relaxed);
    if (k < 10 || (k & 4095) == 0) rt_log("coop: standin: fx: slot %d: its stand-in's own '%s' not made: its owner's are carried (%u refused so far)", standin, key, k + 1);
    return 1;
}
// Phase 0 of this game: the user pointers the hook compares; this Link's held events that ended, told before anything
// else; and what was queued, sent.
static void lfx_owner_tick(void) {
    uint64_t eu = 0, su = 0, me = coop_player_actor();
    if (me) users_of(me, &eu, &su);
    atomic_store(&lfx_me_eu, eu), atomic_store(&lfx_me_su, su);
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        uint64_t a = slots[i].state == LIVE ? slots[i].actor : 0;
        eu = su = 0;
        if (a) users_of(a, &eu, &su);
        atomic_store(&lfx_si_eu[i], eu), atomic_store(&lfx_si_su[i], su);
    }
    static MLinkFx out[LFX_END + LFX_OUT];
    plat_mutex_lock(&lfx_lk);
    for (int j = 0; j < LFX_LIVE; j++) if (lfx_live[j].used && !lfx_alive(lfx_live[j].h)) {
        if (lfx_end_n >= LFX_END) { atomic_fetch_add_explicit(&n_lfx_drop_end, 1, memory_order_relaxed); continue; }   // (kept, told when there is room)
        lfx_live[j].used = 0;
        lfx_put(lfx_end, &lfx_end_n, LFX_END, &n_lfx_drop_end, lfx_live[j].ev, lfx_live[j].kind, 2, lfx_live[j].key);
    }
    int n = 0;
    memcpy(out, lfx_end, sizeof *out * (size_t)lfx_end_n), n = lfx_end_n, lfx_end_n = 0;   // (the ends first)
    memcpy(out + n, lfx_out, sizeof *out * (size_t)lfx_out_n), n += lfx_out_n, lfx_out_n = 0;
    plat_mutex_unlock(&lfx_lk);
    if (!n) return;
    void en_send_all(int type, const void *d, int len);   // coop_enemy.c
    coop_lock_wait(&en_lock);
    for (int k = 0; k < n; k++) en_send_all(ENM_LINKFX, &out[k], sizeof out[k]);
    plat_mutex_unlock(&en_lock);
    uint32_t s = atomic_fetch_add_explicit(&n_lfx_sent, (uint32_t)n, memory_order_relaxed);
    if (s < 5 || (s & ~0x3ffu) != ((s + (uint32_t)n) & ~0x3ffu))
        rt_log("coop: standin: fx: this Link's effects and sounds told to the other games: %u so far (dropped: %u makes, %u ends held back, %u held ones untracked)",
               s + (uint32_t)n, atomic_load(&n_lfx_drop_out), atomic_load(&n_lfx_drop_end), atomic_load(&n_lfx_untracked));
}
// From coop_enemy_fx.c en_fx_msg: one heard, kept for the stand-in's tick. 1: it was one.
int coop_linkfx_msg(int from, int type, const void *d, int len) {
    if (type != ENM_LINKFX) return 0;
    const MLinkFx *m = d;
    if (len != (int)sizeof *m || !memchr(m->key, 0, sizeof m->key) || (m->kind != 1 && m->kind != 2) || (m->mode != 1 && m->mode != 2)) return 1;
    uint32_t w = atomic_load(&lfx_in_w);
    if (w - atomic_load(&lfx_in_r) >= LFX_IN) { atomic_fetch_add_explicit(&n_lfx_drop_in, 1, memory_order_relaxed); return 1; }
    lfx_in[w % LFX_IN].from = from, lfx_in[w % LFX_IN].m = *m;
    atomic_store(&lfx_in_w, w + 1);
    return 1;
}
// Once a tick (the players' tick): what was heard, made or ended on the stand-in of the player that told it.
static struct { int from; uint32_t ev; uint64_t actor, ns; _Alignas(16) uint8_t h[16]; } lfx_held[LFX_HELD];
static void lfx_stop(Cpu *c, int j) {
    if (lfx_held[j].actor) coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, (uint64_t)(uintptr_t)lfx_held[j].h, (uint64_t)(uint32_t)-1, 0, 0);
    lfx_held[j].ev = 0, lfx_held[j].actor = 0;
}
static void lfx_standin_tick(Cpu *c) {
    static __thread _Alignas(16) char key[48];
    static int next;
    uint64_t now = plat_now_ns();
    static uint64_t aged_at;
    if (now - aged_at > 1000000000ull) {   // (once a second: a held one heard no end for LFX_HELD_MAX_NS, or of a stand-in gone)
        aged_at = now;
        for (int j = 0; j < LFX_HELD; j++) if (lfx_held[j].actor && (now - lfx_held[j].ns > LFX_HELD_MAX_NS || !slot_of_actor(lfx_held[j].actor))) {
            if (slot_of_actor(lfx_held[j].actor)) lfx_stop(c, j); else lfx_held[j].ev = 0, lfx_held[j].actor = 0;   // (gone: its events went with it)
            atomic_fetch_add_explicit(&n_lfx_aged, 1, memory_order_relaxed);
        }
    }
    while (atomic_load(&lfx_in_r) != atomic_load(&lfx_in_w)) {
        uint32_t r = atomic_load(&lfx_in_r);
        int from = lfx_in[r % LFX_IN].from;
        MLinkFx m = lfx_in[r % LFX_IN].m;
        atomic_store(&lfx_in_r, r + 1);
        Slot *s = NULL;
        for (int i = 0; i < COOP_MAX_PLAYERS && !s; i++) if (slots[i].state == LIVE && slots[i].source == SRC_NET && slots[i].net_id == from && slots[i].actor) s = &slots[i];
        if (!s) continue;
        uint64_t eu, su;
        if (!users_of(s->actor, &eu, &su)) continue;
        uint64_t u = m.kind == 1 ? eu : su;
        if (m.mode == 2) {
            for (int j = 0; j < LFX_HELD; j++) if (lfx_held[j].from == from && lfx_held[j].ev == m.ev && lfx_held[j].actor == s->actor) {
                lfx_stop(c, j);
                atomic_fetch_add_explicit(&n_lfx_ended, 1, memory_order_relaxed);
                break;
            }
            continue;
        }
        if (!u) continue;
        int j = next;
        next = (next + 1) % LFX_HELD;
        if (lfx_held[j].actor) lfx_stop(c, j), atomic_fetch_add_explicit(&n_lfx_evicted, 1, memory_order_relaxed);   // (stopped before its place is reused)
        memset(lfx_held[j].h, 0, sizeof lfx_held[j].h);
        lfx_held[j].h[0] = lfx_held[j].h[8] = 0xff, lfx_held[j].h[2] = lfx_held[j].h[3] = lfx_held[j].h[10] = lfx_held[j].h[11] = 0xff;   // (both halves blank, index -1)
        lfx_held[j].from = from, lfx_held[j].ev = m.ev, lfx_held[j].actor = s->actor, lfx_held[j].ns = now;
        snprintf(key, sizeof key, "%s", m.key);
        lfx_inside = 1;   // (the effect's handle at +0 of the pair, the sound's at +8, as the stop reads them)
        coop_guest_call(c, MOD_MAIN_BASE + (m.kind == 1 ? 0xa98cf8 : 0xa98d00), u, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)(lfx_held[j].h + (m.kind == 1 ? 0 : 8)), 0);
        lfx_inside = 0;
        uint32_t k = atomic_fetch_add_explicit(&n_lfx_made, 1, memory_order_relaxed);
        if (k < 10 || (k & 4095) == 0)
            rt_log("coop: standin: fx: player %d's '%s' (%s) made on its stand-in (%u made, %u ended, %u of its own refused, %u kept local; dropped heard %u, held ones stopped to make room %u, stopped by age or gone %u)",
                   from, key, m.kind == 1 ? "effect" : "sound", k + 1, atomic_load(&n_lfx_ended), atomic_load(&n_lfx_refused), atomic_load(&n_lfx_local),
                   atomic_load(&n_lfx_drop_in), atomic_load(&n_lfx_evicted), atomic_load(&n_lfx_aged));
    }
}
// Once per tick for a LIVE stand-in: at most one of its owner's events, in the order the owner's game had them. While
// a charge shot here is under way its burst and end come first; otherwise a new charge does. Events with no charge
// shot here (the stand-in made after the charge began, or no grave) are caught up and not played.
static void ew_standin_tick(Cpu *c, int i, Slot *s) {
    if (!s->ew_seen || !s->actor) return;
    if (s->ew_actor != s->actor) {   // (a new stand-in: its owner's past events are not played, and the handle, which named
        // the old one's grave through its holder, is made empty again, so main+0x1b2f20 never reads a freed holder)
        s->ew_actor = s->actor, s->ew_shot = 0, s->ew_grave = 0, s->ew_have = s->ew_want;
        memset(s->ew_handle, 0, sizeof s->ew_handle);
        s->ew_fx_slot = -1, s->ew_as_have = 0;   // (the old stand-in's effects went with it)
    }
    ew_as_tick(c, i, s);
    uint8_t w = s->ew_want, h = s->ew_have;
    int charge = (w ^ h) & 3, burst = (w ^ h) & 0xc, end = (w ^ h) & 0x30;
    if (s->ew_shot && burst) {
        s->ew_have = (uint8_t)((h & ~0xc) | (w & 0xc));
        uint64_t eq = coop_rd_ptr(coop_rd_ptr(s->actor + 0x228) + 0x230);   // (the EquipmentUser the grave's ratio query reads)
        if (eq) ST32(eq + 0x4614, (uint32_t)(w >> 6 & 3));   // (the grave reads its parent's)
        ew_send(c, i, s, 0x7691000bu);
    } else if (s->ew_shot && end) {
        s->ew_have = (uint8_t)((h & ~0x30) | (w & 0x30));
        ew_send(c, i, s, 0x7691000cu);
        s->ew_shot = 0;
    } else if (charge) {
        // (a burst or end that came with it belongs to an older charge not played here: caught up, not played on this one)
        s->ew_have = (uint8_t)((h & ~0x3f) | (w & 0x3f));
        ew_shoot(c, i, s);
    } else if (burst || end) {
        s->ew_have = (uint8_t)((h & ~0x3c) | (w & 0x3c));
    }
}
// ---- The shockwave (PlayerShockWave) on a stand-in. The eleventh survey's audit found a Link's PlayerShockWave about
// its stand-in in the other game in none of 11 families ("attack-effect-missing"): the Player's own Shooter makes it,
// and a stand-in runs no AS or AI to make one. The Player's EquipmentUser shoots it: the AS node
// ExecuteEquipmentUserWeaponHitGroundShockwave (main+0x22d6f34, in the vtable beside its name getter, through
// main+0x22d707c, when the weapon strikes the ground) and main+0x23edb64 call main+0x1b7a384(s0 scale, s1 damage rate, x0 EquipmentUser, x1 position, w2
// attack type, x3 equipment slot, w4 Shooter row key, x5 flag), which stores the key at eq+0x3ef4 and calls
// main+0x1b798f0 (that one is also called by main+0x1b790e0); main+0x1b798f0 builds the shot request and hands it to
// the Shooter, main+0x1bfbaa4(shooter, request), from main+0x1b7a244 [read 2026-11-20]. The request: +0x1924 the
// attack type, +0x1928 the row key, +0x193c the scale (with the weapon's part added when x5 bit 0 is set), +0x1964 the
// position. The waves read in the survey's records came as a Link landed after a strike put lifted it 0.3 m mid-swing
// (Lynel B, Moriblin_Bone B, Treant A: "stops falling", then "striking object PlayerShockWave") [likely: an airborne
// attack's landing; the owner logs the AS command running at each shot, wave_owner_tick].
// The owner: the hook of main+0x1bfbaa4 (coop_enemy_hooks.c, before the enemy sync's gate, maybe on another thread)
// notes a request on this Link's Shooter whose key is the row of this Link's own PlayerShockWave (found by its pool
// actor's name), and NetState.wave_* carries the latest with a count. The other game makes the same call on the
// stand-in's EquipmentUser (the PlayerPuppet keeps the Player's EquipmentUserParam and ShooterParam, as the grave
// showed), with the owner's final scale and x5 0, slot 0. Of what main+0x1b798f0 reads with no check: the weapon's
// [comps+0x508] (+0x7e4, +0x499, +0x50c), [eq+0x1620] (+0x2d5), and the stand-in's [comps+0xa8], through which
// main+0x1b3b19c finds its AttackParam (the game's default one when the table lacks it; what that default call
// returns is not read) for main+0x1b802d0; main+0xc3c758's [comps+0x428] is checked by its caller. So the call is made
// only with those three set, and with the stand-in's Shooter, its wave row and a weapon in slot 0 [read; not yet run]. The call also sets bits 0x400 (and
// at times 0x100) of the stand-in's attack slot +0xf0, and, when its weapon's attack object holds a target (+0x50c),
// passes that target to main+0x1978e10 [open: what those do on a stand-in is not read]. Its hits on enemies are taken out
// (coop_contact.c, coop_players_standin_shot): the owner's game counts its own wave's.
// The pool actor of a Shooter's row (entry 0, MaxActors 1 for the Player's PlayerShockWave as for its grave; the
// layout grave_of reads), and the row of a key, -1 none.
static uint64_t row_actor(uint64_t sh, int row) {
    uint64_t tab = sh ? coop_rd_ptr(sh + 0x20) : 0, ent = tab ? coop_rd_ptr(tab + (uint64_t)row * 0x38 + 0x10) : 0;
    uint64_t holder = ent ? coop_rd_ptr(ent + 0x28) : 0;
    uint32_t id = 0xffffffffu, hid = 0;
    if (!holder || !coop_rd(ent + 0x30, &id, 4) || id == 0xffffffffu || !coop_rd(holder + 0x48, &hid, 4) || hid != id) return 0;
    return coop_rd_ptr(holder + 0x40);
}
static int row_index(uint64_t sh, uint32_t key) {
    uint64_t tab = sh ? coop_rd_ptr(sh + 0x20) : 0;
    int32_t n = 0;
    if (!tab || !key || !coop_rd(sh + 0x2c, &n, 4) || n <= 0 || n > 32) return -1;
    for (int i = 0; i < n; i++) {
        uint32_t k = 0;
        if (coop_rd(tab + (uint64_t)i * 0x38, &k, 4) && k == key) return i;
    }
    return -1;
}
// This Link's Shooter and its PlayerShockWave row key (set on the tick; read by the hook, which may run elsewhere),
// and the latest shot the hook noted: written field by field, then the count (the tick reads the count first).
static _Atomic uint64_t wave_shooter;
static _Atomic uint32_t wave_key_me, wave_n_me, wave_type_me, wave_bits_me[4];
static uint64_t wave_of(uint64_t actor) {
    uint32_t key = atomic_load(&wave_key_me);
    uint64_t sh = actor ? coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x448) : 0;
    int row = key ? row_index(sh, key) : -1;
    return row < 0 ? 0 : row_actor(sh, row);
}
void coop_players_shot_seen(Cpu *c) {
    uint64_t sh = atomic_load(&wave_shooter), q = c->x[1];
    if (!sh || c->x[0] != sh || q < 0x10000) return;
    uint32_t key = 0, type = 0, want = atomic_load(&wave_key_me);
    float pos[3], scale = 0;
    if (!coop_rd(q + 0x1928, &key, 4)) return;
    static _Atomic int said_any;   // (the first shots of this Link's Shooter, any row: which keys and callers come here)
    if (atomic_fetch_add(&said_any, 1) < 12)
        rt_log("coop: wave: this Link's Shooter is asked to shoot row key %08x from main+%#llx%s", key, (unsigned long long)(c->x[30] - MOD_MAIN_BASE),
               key == want ? " (its PlayerShockWave)" : "");
    if (!want || key != want || !coop_rd(q + 0x1924, &type, 4) || !coop_rd(q + 0x193c, &scale, 4) || !coop_rd(q + 0x1964, pos, 12)) return;
    uint32_t b[4];
    memcpy(b, pos, 12), memcpy(&b[3], &scale, 4);
    for (int k = 0; k < 4; k++) atomic_store(&wave_bits_me[k], b[k]);
    atomic_store(&wave_type_me, type);
    uint32_t n = atomic_fetch_add(&wave_n_me, 1) + 1;
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 20)
        rt_log("coop: wave: this Link's PlayerShockWave %u at %.2f %.2f %.2f, scale %.2f, attack type %u, from main+%#llx", n, pos[0], pos[1], pos[2], scale, type,
               (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
}
// The name of the Player's running AS command (ew_as_code's read, any name): what this Link did when it shot.
static int as_command_name(uint64_t me, char *out, int n) {
    uint64_t comps = me ? coop_rd_ptr(me + 0x228) : 0, pc = comps ? coop_rd_ptr(comps + 0x3a8) : 0;
    int32_t idx = -1, cnt = 0;
    uint64_t g = comps ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(comps + 0x40) + 0x18) + 0x18) : 0;
    out[0] = 0;
    if (!pc || coop_rd_ptr(pc + 0x18) != me || !g || !coop_rd(pc + 0xb68, &idx, 4) || !coop_rd(g + 0x18, &cnt, 4) || idx < 0 || idx >= cnt || cnt > 100000) return 0;
    uint64_t e = coop_rd_ptr(coop_rd_ptr(g + 0x20) + (uint64_t)idx * 0x48), np = e ? coop_rd_ptr(e + 0x10) : 0;
    if (!np || !(coop_rd(np, out, (size_t)n - 1) || coop_rd(np, out, 15))) return 0;
    out[n - 1] = 0;
    return 1;
}
static void wave_owner_tick(uint64_t me, NetState *st) {
    uint64_t sh = me ? coop_rd_ptr(coop_rd_ptr(me + 0x228) + 0x448) : 0;
    static uint64_t sh_was;
    if (sh != sh_was) {   // (a new Shooter, or none: its PlayerShockWave row found again by the pool actor's name)
        uint32_t key = 0;
        uint64_t tab = sh ? coop_rd_ptr(sh + 0x20) : 0;
        int32_t n = 0;
        if (tab && coop_rd(sh + 0x2c, &n, 4) && n > 0 && n <= 32)
            for (int i = 0; i < n && !key; i++) {
                uint64_t a = row_actor(sh, i);
                char nm[48];
                if (a && !strcmp(coop_actor_name(a, nm, sizeof nm), "PlayerShockWave")) coop_rd(tab + (uint64_t)i * 0x38, &key, 4);
            }
        if (!sh || key) {   // (none found while its pool is not made yet: asked again next tick, the count still sent)
            sh_was = sh;
            atomic_store(&wave_key_me, key), atomic_store(&wave_shooter, sh);
            static int said;
            if (sh && said++ < 10) rt_log("coop: wave: this Link's Shooter %llx: its PlayerShockWave row key %08x", (unsigned long long)sh, key);
        }
    }
    uint32_t n = atomic_load(&wave_n_me), b[4];
    static uint32_t n_was;
    if (n != n_was) {   // (what made it: the AS command running on the tick after the shot)
        char cmd[48];
        static int said;
        if (said++ < 20) rt_log("coop: wave: this Link's PlayerShockWave %u came with its AS command '%s'", n, as_command_name(me, cmd, sizeof cmd) ? cmd : "?");
        n_was = n;
    }
    for (int k = 0; k < 4; k++) b[k] = atomic_load(&wave_bits_me[k]);
    uint32_t type = atomic_load(&wave_type_me);
    st->wave_n = (uint8_t)n, st->wave_type = (uint8_t)(type > 255 ? 255 : type), st->wave_key = atomic_load(&wave_key_me);
    memcpy(st->wave_pos, b, 12), memcpy(&st->wave_scale, &b[3], 4);
}
// The call with six arguments and s0, s1 (coop_guest_call passes four, and no floats).
static uint64_t guest_call6f(Cpu *c, uint64_t fn, float f0, float f1, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    uint64_t saved_x[31], sp0 = c->sp;
    __uint128_t v0 = c->v[0], v1 = c->v[1];
    uint32_t b0, b1;
    memcpy(&b0, &f0, 4), memcpy(&b1, &f1, 4);
    memcpy(saved_x, c->x, sizeof saved_x);
    c->v[0] = b0, c->v[1] = b1;
    c->sp = (sp0 - 0x100) & ~0xfull;
    uint64_t r = rt_call(c, fn, 6, a0, a1, a2, a3, a4, a5);
    c->sp = sp0;
    memcpy(c->x, saved_x, sizeof saved_x);
    c->v[0] = v0, c->v[1] = v1;
    return r;
}
static void wave_shoot(Cpu *c, int i, Slot *s) {
    static int said, probed[COOP_MAX_PLAYERS];
    uint64_t comps = coop_rd_ptr(s->actor + 0x228), sh = comps ? coop_rd_ptr(comps + 0x448) : 0, eq = comps ? coop_rd_ptr(comps + 0x230) : 0;
    int row = row_index(sh, s->wave_key);
    uint64_t pool = row >= 0 ? row_actor(sh, row) : 0, weapon = eq ? gear_row_actor(eq, 0) : 0;
    uint64_t watk = weapon ? coop_rd_ptr(coop_rd_ptr(weapon + 0x228) + 0x508) : 0, e1620 = eq ? coop_rd_ptr(eq + 0x1620) : 0;
    uint64_t gpt = comps ? coop_rd_ptr(comps + 0xa8) : 0;
    if (!probed[i]++)   // (once per slot: what the call reads)
        rt_log("coop: wave: slot %d: its stand-in's Shooter %llx, row %d of key %08x (pool actor %llx), EquipmentUser %llx (+0x18 %s, "
               "+0x1620 %llx), weapon in slot 0 %llx (its +0x508 %llx), parameter table %llx", i, (unsigned long long)sh, row, s->wave_key, (unsigned long long)pool,
               (unsigned long long)eq, eq && coop_rd_ptr(eq + 0x18) == s->actor ? "the stand-in" : "not the stand-in", (unsigned long long)e1620,
               (unsigned long long)weapon, (unsigned long long)watk, (unsigned long long)gpt);
    if (row < 0 || !pool || !eq || coop_rd_ptr(eq + 0x18) != s->actor || !weapon || !watk || !e1620 || !gpt) {
        if (said++ < 20) rt_log("coop: wave: slot %d: its owner's PlayerShockWave not shown: %s", i,
                                row < 0 || !pool ? "no PlayerShockWave row on the stand-in's Shooter" : !weapon ? "no weapon in the stand-in's slot 0"
                                : "the stand-in's EquipmentUser or weapon lacks what the shot reads");
        return;
    }
    static _Alignas(16) float at[4];
    memcpy(at, s->wave_pos, 12), at[3] = 0;
    uint64_t r = guest_call6f(c, MOD_MAIN_BASE + 0x1b7a384, s->wave_scale, 1.0f, eq, (uint64_t)(uintptr_t)at, s->wave_type, 0, s->wave_key, 0);
    if (said++ < 20) rt_log("coop: wave: slot %d: its owner's PlayerShockWave shot from its stand-in at %.2f %.2f %.2f, scale %.2f (answered %llu)", i,
                            at[0], at[1], at[2], s->wave_scale, (unsigned long long)(r & 1));
}
static void wave_standin_tick(Cpu *c, int i, Slot *s) {
    if (!s->wave_seen || !s->actor) return;
    if (s->wave_actor != s->actor) { s->wave_actor = s->actor, s->wave_have = s->wave_want; return; }   // (a new stand-in: past shots not played)
    if (s->wave_have == s->wave_want) return;
    s->wave_have = s->wave_want;   // (two shots between two states: the latest one shown, once)
    wave_shoot(c, i, s);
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
    uint64_t comps = s->actor ? coop_rd_ptr(s->actor + 0x228) : 0, gmc = comps ? coop_rd_ptr(comps + 0x280) : 0;
    uint8_t b = 0;
    if (!gmc || !coop_rd(gmc + 0x9b, &b, 1)) return;
    // (and while its owner is in another map: "Another map"; or in a cutscene: coop_story.c)
    int coop_follow_hides(int net_id, uint64_t standin);   // (follow mode: the two Links stand as one, coop_follow.c)
    uint8_t nb = s->eaten_hide || s->away || s->ev_kind == 2 || coop_follow_hides(s->net_id, s->actor) ? (uint8_t)(b | 4) : (uint8_t)(b & ~4);
    if (nb == b) return;
    memcpy((void *)(uintptr_t)(gmc + 0x9b), &nb, 1);
    if ((b == 0) != (nb == 0)) __atomic_fetch_or((uint32_t *)(uintptr_t)(gmc + 0xac), 1u, __ATOMIC_SEQ_CST);
    static int said;
    if (said++ < 20) rt_log("coop: stand-in: slot %d: %s", i, s->away ? "hidden: its owner is in another map" : s->ev_kind == 2 ? "hidden: its owner is in a cutscene" : s->eaten_hide ? "hidden, as its owner's Link while eaten" : "shown again");
}
static void place_watch(int i, Slot *s) {
    int coop_runs_for_ms(void);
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
    { void coop_enemy_loot_thrown_tick(Cpu *c); coop_enemy_loot_thrown_tick(c); }   // (what a copy threw and whose break is held: coop_enemy_loot.c)
    { void coop_plates_tick(Cpu *c); coop_plates_tick(c); }       // (whether a stand-in presses a floor plate here: coop_plates.c)
    { void coop_disguise_tick(Cpu *c); coop_disguise_tick(c); }   // (a disguised Yiga revealed in another game: coop_disguise.c)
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
        wave_owner_tick(me, &st);   // (its PlayerShockWave shots, "The shockwave" below)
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
        for (int k = 0; k < 3; k++) snprintf(st.fuse[k], sizeof st.fuse[k], "%s", strcmp(my_gear[k], GEAR_NONE) ? my_fuse[k] : "");
        // The scale of what is fused to the shield, for the proxy's: the proxy's shield made with a Zonai device as its
        // material showed the device at its full size, far larger than on the owner's shield (a play session,
        // 2026-11-06). The owner's is made smaller by the fuse as it runs (the material's DrawnScale / SheathedScale
        // params; a scaling step, AI query QueryAttachmentIsScaling), which a frozen proxy does not run; its scale is
        // the owner's here (proxy_fuse_scale).
        if (my_shield_fused && st.fuse[2][0]) coop_rd(my_shield_fused + 0x2e4, st.shield_fuse_scale, 12);
        match_my_eq(me);
        uint64_t my_eq = eq_of_actor(me);   // weapon, bow, shield in hand (only on its own EquipmentUser: see report_arrows)
        if (my_eq && !eq_points_to(my_eq, me)) my_eq = 0;
        static const uint64_t hand_of[3] = {0, 3, 4};
        for (int k = 0; my_eq && k < 3; k++)
            if (gear_in_hand(c, my_eq, hand_of[k]) > 0) st.flags |= 1u << (8 + k);
        shield_send(me, my_eq, &st);
        // The EquipmentUser's lightning wait: bit 16 of its flags at +0x4600 (the wait time at +0x3f14). Its setters in
        // 1.4.3 are the AI node OneShotEquipmentUserSetLightningWait (main+0x2529c3c; no AI graph of the game uses it),
        // the Sage's thunder field node (main+0x2438e60) and the EquipmentUser's request 0x75e90009 (main+0xe26964,
        // sent only from that node's code, main+0x2439a34); an arrow shot meanwhile carries lightning
        // (ShootableArrow_IsLightningWait, main+0x1d1fb70). A thunderstorm's static warning on metal gear is not this
        // bit but the gear's own chemistry (docs/coop/facts/elements.md, section 6). Sent as NetState flags bit 12.
        if (my_eq && eq_points_to(my_eq, me) && (LD64(my_eq + 0x4600) >> 16 & 1)) st.flags |= 1u << 12;
        // The weapon's attack is on (EquipmentUser +0x660, 1 for about 0.1 s in each swing in 1.4.3 as in 1.2.1:
        // TOTK_COOP_TEST_EQDIFF, 2026-11-07): flags bit 13. TotK Online writes it onto its stand-in every frame (read
        // for behaviour only), so the stand-in's swing hits there.
        if (my_eq && LD8(my_eq + EQ_ATTACKING)) st.flags |= 1u << 13;
        st.flags |= fuse_dev_flags(my_eq);   // (bits 20, 21: "A Link's fused Zonai device, on or off")
        // This Link's model hidden by its eaten reaction (a Like Like's swallow): the node ExecutePlayerReactionEaten's
        // enter (main+0x23fdd58) hides the Link's model with main+0xbb0dd0(GMC, 0, 2), bit 2 of the model controller's
        // hidden byte GMC+0x9b (GMC = [comps+0x280], main+0x1b9ce0), for its eaten types 0 and 1 [read]. The other games
        // drew its stand-in where its actor was, at the mouth, outside their copy (the tester's Like Like play,
        // 2026-11-22). Sent as flags bit 14 and set on the stand-in the same way (standin_eaten_hide).
        {
            uint64_t comps = coop_rd_ptr(me + 0x228), gmc = comps ? coop_rd_ptr(comps + 0x280) : 0;
            uint8_t hb = 0;
            if (gmc && coop_rd(gmc + 0x9b, &hb, 1) && (hb & 4)) st.flags |= 1u << 14;
        }
        { int coop_markers_my_layer(void); st.flags |= (uint32_t)(coop_markers_my_layer() & 3) << 15; }   // (its map layer: coop_markers.c)
        { uint16_t coop_map_here(void); st.map = coop_map_here(); }   // (the map its place is in: coop_notices.c)
        audit_tick(c, me, cur, n_objs, &st);
        void coop_check_tick(Cpu *c, uint64_t me);   // coop_check.c: the mismatch checker's record
        coop_check_tick(c, me);
        if (coop_debug()) {   // (record) this Link's life when it changes, with each proxy's and whether it runs its own update then (P1's
            // hearts went up and down while P2 swung)
            int coop_life_of(uint64_t a);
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
        if (fh) st.flags = (st.flags & ~0x700u) | (uint32_t)(atoi(fh) & 7) << 8;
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
        read_weather(c, me);
        st.weather = weather_to_send();
        st.wx_have = (uint8_t)(wx_have && !weather_unsure), st.wx_from = wx_from, st.wx_to = wx_to, st.wx_fade = wx_fade, st.wx_rain = wx_rain;
        st.wx_a_from = wx_obj[0].from, st.wx_a_to = wx_obj[0].to, st.wx_a_fade = wx_obj[0].fade;   // (the fields: "The weather's fields")
        st.wx_l_from = wx_obj[2].from, st.wx_l_to = wx_obj[2].to, st.wx_l_fade = wx_obj[2].fade;
        st.ride_owner = (uint8_t)ride_owner_now, st.ride_id = ride_id_now, memcpy(st.ride_off, ride_off_now, 12);
        const char *fw = cfg_get("TOTK_COOP_FAKEWEATHER");   // test: report this weather type instead
        if (fw && *fw) st.weather = atoi(fw);
        void coop_anim_pack(uint64_t me, CoopAnim *out);   // coop_world.c: the stand-in's animation
        coop_anim_pack(me, st.anim);
        void coop_anim_masks_pack(uint64_t me, const CoopAnim *anim, CoopMask *out);   // coop_world.c
        coop_anim_masks_pack(me, st.anim, st.mask);
        { int coop_story_owner(const CoopAnim *anim); st.flags |= (uint32_t)(coop_story_owner(st.anim) & 3) << 17; }   // (its event's kind: coop_story.c)
        void coop_blur_pack(Cpu *c, uint64_t me, NetState *st);   // coop_world.c: the sword trail
        coop_blur_pack(c, me, &st);
        { void coop_cam_pack(Cpu *c, NetState *st); coop_cam_pack(c, &st); }   // (this game's camera, for an enemy run elsewhere that fights this Link: coop_enemy_copy.c)
        { void coop_follow_pack(uint64_t me, NetState *st); coop_follow_pack(me, &st); }   // (follow mode: this Link's hit reaction and this camera's mode, coop_follow.c)
        if (away_follows()) st.flags |= 1u << 25;   // (follow mode: "A drop whose owner goes away")
        coop_net_publish(&st);
        { void coop_follow_tick(Cpu *c, uint64_t me, const NetState *st); coop_follow_tick(c, me, &st); }   // (one pad, two games: the other game keeps with the leader, coop_follow.c)
        props_receive(c), ride_resolve(), ride_carry(c, me), destroy_watch_timed(me), old_items_tick(c), blast_tick(c), cut_tick(c), lowfell_tick(c), gone_tick(c), glog_tick(c, me), coop_recall_follow(c), fuse_tick(c), bomb_test(c), hold_test(c);   // placed objects co-op players move; riding them; destroyed
        { void coop_enemy_carry_tick(Cpu *c); coop_enemy_carry_tick(c); }   // (what a copy of an enemy drives, where its owner's is: coop_enemy_carry.c)
        { void en_zstuck_frame(Cpu *c); en_zstuck_frame(c); }   // (a Gibdo's stuck items let go of at its death, in both games: coop_enemy_zstuck.c)
        { void coop_sage_tick(Cpu *c, uint64_t me); coop_sage_tick(c, me); }   // (this player's Sages stated; the other players' shown as copies: coop_sage.c)
        pickup_test(c, me), chest_test(c, me), link_hit_test(me);
    }
    zonai_test(c, me);
    fanset_test(c, me);
    uint64_t my_eq = eq_of_actor(me);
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
        if (id < host_id && age < 2000000000ull) {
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
        if (s->state == LIVE && s->actor && age < 2000000000ull && coop_rd(s->actor + COOP_ACTOR_STATE, &ast, 4) &&
            ast >= 2 && ast <= 6 && actor_is(s->actor, s->standin[0] ? s->standin : "PlayerPuppet")) {   // (the name too: another actor at a freed one's address)
            void coop_anim_apply(Cpu *c, uint64_t standin, const CoopAnim *in, int64_t age_ns);   // coop_world.c
            static uint64_t y_was[COOP_MAX_PLAYERS];   // its owner's attack button down: logged (the suite's tour case)
            uint64_t y_now = st.buttons >> 3 & 1;
            if (y_now && !y_was[s - slots]) {
                static int said_y;
                if (said_y++ < 20) rt_log("coop: stand-in: slot %d swings (its owner's attack button)", (int)(s - slots));
            }
            y_was[s - slots] = y_now;
            void coop_anim_masks_apply(uint64_t standin, const CoopMask *in);   // coop_world.c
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
            void coop_blur_apply(uint64_t standin, const NetState *st, uint64_t age_ns);   // coop_world.c: the sword trail
            coop_blur_apply(s->actor, &st, age);
        }
        {   // ("Another map") its owner's map against this game's: in another, its place is in another frame and means
            // nothing here, so the stand-in keeps where it last stood in this map (at a shrine's entrance, the
            // elevator's), hidden, and no rule counts it (players_publish)
            uint16_t coop_map_here(void);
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
        s->shield_placed = (st.flags >> 11) & 1;
        s->ew_want = st.earthwake;   // (its Earthwake, played in ew_standin_tick; the first state heard is taken as is)
        if (!s->ew_seen) s->ew_have = s->ew_want, s->ew_seen = 1;
        s->ew_as_want = st.earthwake_as <= 3 ? st.earthwake_as : 0;
        if (st.wave_n != s->wave_want || !s->wave_seen) {   // (its shockwave, played in wave_standin_tick; the first count heard taken as is)
            s->wave_want = st.wave_n, s->wave_key = st.wave_key, s->wave_type = st.wave_type, s->wave_scale = st.wave_scale;
            memcpy(s->wave_pos, st.wave_pos, sizeof s->wave_pos);
            if (!s->wave_seen) s->wave_have = s->wave_want, s->wave_seen = 1;
        }
        {   // its owner's lightning wait (flags bit 12, the Sage's thunder field's: see the sender) on the stand-in's
            // EquipmentUser, as the AI node OneShotEquipmentUserSetLightningWait sets it (bit 16 of +0x4600, the wait
            // time +0x3f14 to 0); cleared when its owner's is
            int want_l = (st.flags >> 12) & 1;
            uint64_t peq = s->actor && s->state == LIVE ? eq_of_actor(s->actor) : 0;
            if (peq && eq_points_to(peq, s->actor)) {
                int has_l = (int)(LD64(peq + 0x4600) >> 16 & 1);
                if (want_l != has_l) {
                    if (want_l) __atomic_fetch_or((uint64_t *)(uintptr_t)(peq + 0x4600), 1ull << 16, __ATOMIC_SEQ_CST), ST32(peq + 0x3f14, 0);
                    else __atomic_fetch_and((uint64_t *)(uintptr_t)(peq + 0x4600), ~(1ull << 16), __ATOMIC_SEQ_CST);
                    static int said_l;
                    if (said_l++ < 20) rt_log("coop: stand-in: slot %d: lightning %s its owner", (int)(s - slots), want_l ? "about to strike" : "no longer after");
                }
            }
        }
        if (s->shield_placed) memcpy(s->shield_local, st.shield_pos, 12), quat_mat(st.shield_q, s->shield_rot);
        for (int k = 0; k < COOP_GEAR_SLOTS; k++) {
            memcpy(s->gear_want[k], st.gear[k], 32);
            s->gear_want[k][31] = 0;
            // (only an item of that slot's kind: the weapon create was asked for any name another game put there)
            if (s->gear_want[k][0] && strcmp(s->gear_want[k], "-") && gear_kind(s->gear_want[k]) != k) strcpy(s->gear_want[k], "-");
            s->dye_want[k] = st.dye[k];
            // Armor on another character's stand-in: this game has its armor fitted to its own Link's character only,
            // so that stand-in wears its own character's bare pieces (coop_chars.c; docs/coop/character-mods.md).
            const char *bare = k > 2 && s->gear_want[k][0] ? coop_char_bare(s->character, k - 3) : NULL;
            if (bare) snprintf(s->gear_want[k], sizeof s->gear_want[k], "%s", bare), s->dye_want[k] = -1;
            if (k < 3) memcpy(s->fuse_want[k], st.fuse[k], COOP_FUSE_NAME), s->fuse_want[k][COOP_FUSE_NAME - 1] = 0;
            if (k < 3 && deny_prefix(s->fuse_want[k])) s->fuse_want[k][0] = 0;
            if (k < 3) s->out_want = (s->out_want & ~(1 << k)) | (int)((st.flags >> (8 + k)) & 1) << k;
            if (k == 0) s->attack_want = (int)(st.flags >> 13 & 1);
            if (k == 0) s->eaten_hide = (int)(st.flags >> 14 & 1);
            if (k == 0) s->dev_on_want = (int)(st.flags >> 20 & 3);
            if (k == 0) s->layer = (int)(st.flags >> 15 & 3);
            if (k == 0) {   // (its owner's event's kind: hidden through a cutscene, story-moments.md)
                void coop_story_hidden(int slot, int was, int now);
                int ev = (int)(st.flags >> 17 & 3);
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
    if (host_time >= 0) follow_host_time(c, host_time);
    else if (!have_host) own_time_back(c);
    weather_test(c, have_host);   // (test: the host's weather changed at a set second)
    time_test(c, have_host);   // (test: the host's time of day set at a set second)
    if (have_host && host_weather >= 0 && !pin_host_weather(c, &host_st)) follow_host_weather(c, host_weather);
    // (let go when the host left, is far, or this game is the host; not for a moment the host's weather is unknown,
    // its load or a menu: let go then, this game went back to its forecast and changed again a few seconds later,
    // the sync audit, 2026-11-06)
    else if (weather_forced >= 0 && (!have_host || host_far)) follow_host_weather(c, -1);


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
            rt_log("coop: slot %d: Player %llx in the world (its EquipmentUser %llx)", i, (unsigned long long)s->actor, (unsigned long long)eq_field(s->actor));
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
                void coop_census_maker(uint64_t actor, int tag);
                uint64_t geq = eq_of_actor(s->actor);
                for (int row = 0; geq && row < 24; row++) {
                    uint64_t ga = gear_row_actor(geq, row);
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
            uint64_t eq = s->state == LIVE && s->source == SRC_NET ? eq_of_actor(s->actor) : 0;
            char held[COOP_GEAR_SLOTS][32];
            if (eq) eq_gear(eq, held);
            for (int k = 0; eq && k < COOP_GEAR_SLOTS; k++)
                if (s->gear_want[k][0] && (strcmp(s->gear_want[k], s->gear_have[k]) || (k > 2 && s->dye_want[k] != s->dye_have[k]) ||
                                           (k <= 2 && strcmp(s->fuse_want[k], s->fuse_have[k])))) {
                    int redye = (k > 2 && s->dye_want[k] != s->dye_have[k]) || (k <= 2 && strcmp(s->fuse_want[k], s->fuse_have[k]));
                    memcpy(s->gear_have[k], s->gear_want[k], 32), s->dye_have[k] = s->dye_want[k];
                    if (k <= 2) memcpy(old_item_fuse, s->fuse_have[k], sizeof old_item_fuse), memcpy(s->fuse_have[k], s->fuse_want[k], sizeof s->fuse_have[k]);
                    int none = !strcmp(s->gear_want[k], GEAR_NONE);
                    // (nothing to change, unless what the slot holds is an old item being let go of: in the fifth step 4a
                    // run B's sword went to none and back within a tick or so, the emptied slot still held the old sword
                    // when the owner's came back, so nothing was given, and once the old one was deleted the stand-in
                    // held nothing for the rest of the run: the audit's link-gear, 93 times)
                    int stale = k <= 2 && old_item(eq_item(eq, k));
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
                    uint64_t it = eq_item(eq, k);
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
                uint64_t body = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(s->actor + 0x228) + 0x50) + 0x20) + 0x150);
                int coop_swarm_held_dynamic(uint64_t actor);   // (held by a Gloom hand, its body dynamic: coop_enemy_swarm.c)
                if (body) coop_guest_call(c, MOD_MAIN_BASE + 0xae4300, body, (uint64_t)(coop_swarm_held_dynamic(s->actor) ? 2 : 0), 0, 0);
                if (s->live_ticks == 300 && coop_debug()) probe_standin_shooter(i, s->actor, me);   // (Probe A, above)
                lfx_standin_tick(c);   // its owner's Link's effects and sounds, carried ("A Link's effects and sounds")
                ew_standin_tick(c, i, s);   // its owner's Earthwake ("The Earthwake" above)
                wave_standin_tick(c, i, s);   // its owner's shockwave ("The shockwave" above)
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
                    uint64_t has = eq_item(eq, k);
                    if (has && !strcmp(s->gear_want[k], GEAR_NONE)) {
                        char hn[48];
                        rt_log("coop: stand-in: slot %d: gear slot %d holds %s, its owner none: emptied", i, coop_gear_slot[k], coop_actor_name(has, hn, sizeof hn));
                        old_item_now = !owner_reloaded(s);
                        regive_gear(c, eq, k, "", -1, 0, s->gear_str[k], NULL, s->att_str[k]);
                        continue;
                    }
                    if (!s->gear_want[k][0] || !strcmp(s->gear_want[k], GEAR_NONE)) continue;
                    // An item its owner holds that its slot here has lost (it broke or went in this game alone): made
                    // again, 2 s after the last give at the earliest, so a create still under way is not doubled. The
                    // gear follow above gives an item only when its owner's gear changes, so in the eleventh survey's
                    // Bokoblin run B's stand-in of player 1 held no shield from 68.5 s to the end while player 1 fought
                    // with it, and B asked to take the missing shield out every 6 ticks [read: both audits and B's log].
                    int coop_elem_held_burnt(uint64_t standin, int k);   // coop_elem.c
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
                    int want = s->out_want >> k & 1, now = gear_in_hand(c, eq, row[k]);
                    if (now < 0) break;
                    if (want == now) continue;
                    gear_hand(c, eq, k, want);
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
                for (int k = 0; k < 3; k++) now |= (gear_in_hand(c, eq, hand_of[k]) > 0) << k;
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
                int coop_swarm_holds_standin(uint64_t actor);   // (held by a Gloom hand here: the seat places it, coop_enemy_swarm.c)
                int coop_mount_held_place_on(void);
                int coop_swarm_held_dynamic(uint64_t actor);
                if (coop_swarm_holds_standin(s->actor) && !coop_mount_held_place_on()) s->since_snap++;   // (test: left to the game's seat)
                else if (coop_swarm_held_dynamic(s->actor)) held_follow(c, s), s->since_snap++;   // (dynamic: moved to its seat by its velocity)
                else if (coop_swarm_holds_standin(s->actor)) snap(c, s), s->since_snap = 0;   // (on the hand's seat every tick: body_matrix)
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

// ---- The entity sync (coop_ent*.c) and this file's tables: called on the co-op tick --------------------------------------------
// An actor that is an entity now leaves this file: every row for it is freed, with no notice to the other games and
// no delete. A copy's (owner, number) is noted as taken, so the copy is not made again while its owner still lists it.
void coop_obj_entity(uint64_t actor) {
    Slot *cs;
    int ck;
    if (!actor) return;
    for (int e = 0; e < PROPS_N; e++) if (props[e].actor == actor) memset(&props[e], 0, sizeof props[e]);
    if (copy_of(actor, &cs, &ck)) {
        int f = 0;
        for (int i = 0; i < 32; i++) if (taken[i].until < taken[f].until) f = i;
        taken[f].owner = cs->net_id, taken[f].id = cs->mir[ck].id, taken[f].until = taken_tick + 300, taken[f].cap = taken_tick + 1800;
        cs->mir[ck].state = 0, cs->mir[ck].actor = 0;
    }
    for (int k = 0; k < 128; k++) if (key_found[k].actor == actor) key_found[k].actor = 0, key_found[k].last = 0;
    for (int i = 0; i < 512; i++) if (dwatch[i].actor == actor) dwatch[i].actor = 0;
}
// A device another creator than a capsule or an Autobuild made here: this file's own test of "made by this game" (the
// row it keeps for an object it took as made here).
int coop_obj_made_here(uint64_t actor) {
    for (int e = 0; actor && e < PROPS_N; e++) if (prop_is(e, actor) && props[e].made) return 1;
    return 0;
}

// A part an enemy drives, where its enemy's owner states it (coop_enemy_carry.c): held at that place as a reported
// object is, and not taken for one this game moved.
void coop_props_carry_put(Cpu *c, uint64_t a, const float pos[3], const float rot[9]) {
    float q[4];
    mat_quat(rot, q);
    set_driven(a);
    force_to(c, a, pos, q);
}
// The build a copy of an enemy drives (coop_enemy_carry.c), moved as the research says a remote contraption is: its
// root by speed, the rigid glue carrying the rest (research zonai/physics/README.md, "What to drive in the co-op sync"),
// and the whole build put at its owner's places at once when it is too far off for speed to close.
void coop_props_carry_hold(uint64_t a) { set_driven(a); }   // (held at another game's word: not moved here)
static uint64_t main_body(uint64_t a) {
    uint64_t phys = coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
    return ctl ? coop_rd_ptr(ctl + 0x150) : 0;
}
int coop_props_carry_speed(Cpu *c, uint64_t a, const float v[3], const float w[3]) {   // 0: it has no body
    uint64_t body = main_body(a);
    if (!body) return 0;
    _Alignas(16) float lv[4] = {v[0], v[1], v[2], 0}, av[4] = {w[0], w[1], w[2], 0};
    set_driven(a);
    coop_guest_call(c, MOD_MAIN_BASE + 0x567750, body, (uint64_t)(uintptr_t)lv, 0, 0);   // SetLinearVelocity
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
    uint64_t body = main_body(a);
    if (body) coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, body, (uint64_t)(uintptr_t)m, 0, 0);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, a, (uint64_t)(uintptr_t)m, 1, 0);
    memcpy((void *)(uintptr_t)(a + COOP_ACTOR_POS), pos, 12), memcpy((void *)(uintptr_t)(a + COOP_ACTOR_ROT), rot, 36);
    return body;
}
