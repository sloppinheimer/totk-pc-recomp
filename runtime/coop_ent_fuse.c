// Co-op: a Zonai device fused to another player's weapon or shield, here: it is on for the eye and acts on nothing
// (docs/coop/entity-sync.md "A fused device on the stand-in"). fuse_dev_show (coop_players.c) puts its owner's on state
// on the stand-in's own device, for the kinds coop_fuse_dev_shown names; what the device then does is its behaviour
// graphs' nodes, each run by the node tick main+0x1920 (x0 the node: its class is [node], its actor [[[node+8]+8]+0x1f8]).
// While the device is fused to what a stand-in holds (coop_fuse_held_att, coop_players.c):
// - a node of skip_node, which makes, shoots, strikes or pushes something, does not run;
// - every other node of the device runs with its body writes refused (coop_ent_hooks.c, the six setters a device node
//   moves its own body by);
// - the flame's and the frost's node (FirePillarSwitchModule) runs with the emitter's attack sensors off. What that gives off reaches
//   nothing (coop_elem.c: main+0x3628988 is its class), but that the frost's makes ice on water, as its holder's does in its
//   own game: each game makes its own (coop_ent_id.c coop_ent_ice_made). Held back while the object mirror would send a block.
// A class's number here is what the node holds at +0: the name getter is its slot +0x88, the calc +0xd0, a one-shot's +0x110
// (checked on OneShotModelSetVisible, 0x37f7c80, whose number the running game gave: coop_enemy_copy.c).
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "coop_game.h"
#include "coop_net.h"
#include "coop_world_int.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

int coop_fuse_held_att(uint64_t a);   // coop_players.c
uint32_t coop_sess_frame_no(void);                             // coop_sess.c

__thread int coop_fuse_in_node;   // (this thread is inside a node of a held device: coop_ent_hooks.c refuses its body writes)

// The kinds shown on a stand-in. Every way a kind on this list acts on the world is read and held back, or its node does
// not run; what of its look goes with that node is in entity-sync.md's table. A kind that is not here is blocked: it stays off.
// The frost emitter's ice has two askers. One is each piece's own cast (main+0x18f45c8, with the piece's +0x48 bit 1 as the order to
// make ice: main+0x18f47d4), cleared below (emitter_no_ice) while ice is held back (ice_held). The other is the emitter's update in its actor's model phase
// (main+0x245030 -> main+0x1b383b0 -> main+0x1b3b3dc), which makes the same cast for each piece beforehand, with the emitter's
// IsIceMagic (param +0x47) as that order, and leaves the result at the piece's record +0x34 for the piece's own, which casts when
// there is none. So while ice is held back it does not run for a held frost emitter (coop_fuse_emitter_hook): the pieces cast for
// themselves.
int coop_ent_ice_unsent(void);   // coop_ent_id.c
static int ice_held(void) { return !coop_ent_ice_unsent(); }   // (the mirror's scan has not asked what is ice: it would send it, and a stand-in's would be a second block)
static _Atomic int emitter_hook_seen;   // (that hook was called: without its address in coop_hooks.h the frost stays off)
int coop_fuse_emitter_hook(Cpu *c);
static _Atomic int node_seen;   // (a node's tick came here: without that line in coop_enemy_hooks.c nothing is held, so nothing is shown)
int coop_fuse_dev_shown(const char *nm) {
    static const char *const always[] = {"SpObj_FlashLight_A_01", "SpObj_FloatingStone_A_01"};
    static const char *const when_held[] = {
        "SpObj_FlameThrower_A_01", "SpObj_ElectricBoxGenerator", "SpObj_Beamos_A_01", "SpObj_Cannon_A_01",
        "SpObj_WindGenerator_A_01", "SpObj_WaterPump_A_01", "SpObj_Rocket_A_01", "SpObj_SpringPiston_A_01", "SpObj_FastWheel_A_01",
        "SpObj_SwitchWheel_B_01", "SpObj_Chaser_A_01", "SpObj_GolemHead_A_01"};
    for (unsigned i = 0; i < sizeof always / sizeof *always; i++) if (!strcmp(nm, always[i])) return 1;
    for (unsigned i = 0; atomic_load(&node_seen) && i < sizeof when_held / sizeof *when_held; i++) if (!strcmp(nm, when_held[i])) return 1;
    return atomic_load(&node_seen) && atomic_load(&emitter_hook_seen) && !strcmp(nm, "SpObj_SnowMachine_A_01");
}

#define VT_FIRE_PILLAR 0x37bbe80u   // FirePillarSwitchModule (flame and frost), calc main+0x249cf7c
#define VT_FLAME_OBJ 0x3628988u     // what it emits (main+0x1b3c0ec; its device at +0x178)
// Not among them, as they do nothing to the world while the device is fused (attachment state 4), in its holder's game either.
// In any other state (being fused, coming off) they do not run here, as none of the list below does:
// - ExecuteBeamDevice (main+0x2232ae0) makes no call but the Shooter's: the beam is a thing it shot (coop_fuse_held_shot), whose
//   contacts and reactions go nowhere (nor while it is still lit as the device comes off: coop_fuse_shot_going), and its second
//   body, BeamCutting (main+0x1d30ebc, comps+0x358), takes a way off the enemies' map of where to walk;
// - ExecuteChaserControl (homing cart, main+0x225c52c): inert, or on a shield (component +0x428 bit 2) it leaves before its motors;
// - CaterpillarWheelModule (large wheel, main+0x21e589c): its motor is put off, and "AttachmentOn" and "AttachmentOff" are
//   played (main+0x21e6704); its attack sensors' contacts are taken out (coop_contact.c);
// - ExecuteGolemHeadControl and its off node (main+0x2322258, 0x2323650): its inert branch puts the motor off and its eye out.
static const uint32_t state4_node[] = {
    0x374b2c8,   // ExecuteBeamDevice
    0x3753968,   // ExecuteChaserControl
    0x373d318,   // CaterpillarWheelModule
    0x3772140,   // ExecuteGolemHeadControl
    0x37722a8,   // its off node
};
static const uint32_t skip_node[] = {
    0x37dbb80,   // OneShotChemicalSwitchGenerator (shock: electrifies its elements, main+0x1b2fcfc; its sparks: look_tick)
    0x37514a0,   // ExecuteCanonMotionPostCalc (cannon: shoots the ball, recoils)
    0x37c8820,   // _LocalModule_2540465cb619Module (fan: makes the wind, main+0x24e1230, and sends message 0x08e50014)
    0x3754420,   // ExecuteChemicalEmitWaterObj (hydrant)
    0x3754540,   // ExecuteChemicalEmitWaterObjOnWeaponAttachment (hydrant)
    0x37457f8,   // ExecuteActorWaterPompApplyForce (hydrant)
    0x3745360,   // ExecuteActorSpringPistonSpringMotion (spring: the head's launch and its joint)
    0x37a6250,   // ExecuteSensorHitSetupAttack (spring on a shield: attack sensors)
    0x37a6370,   // ExecuteSensorHitSetupAttackInterval (homing cart on a shield: attack sensors)
    0x376cea8,   // ExecuteFloorMagnet (construct head: a joint to the floor)
};

// The devices held now, each noted by its on/off node's calc, which runs every frame (coop_ent_hooks.c ONOFF_CALC). One
// stays held for HOLD_F frames after the stand-in's item was last seen: the item's note is two frames old at most, and a
// frame without it would be a frame of real flame. atk: the attack sensors' bit of its emitter was cleared here.
#define HELD_N 16
#define HOLD_F 20
static struct { _Atomic uint64_t actor; _Atomic uint32_t gen, frame, on; _Atomic int atk; } held[HELD_N];   // on: the frame its on/off node last said on
static _Atomic int held_any;
static _Atomic uint32_t held_last;   // the frame any of them was last seen
static PlatMutex held_lk = PLAT_MUTEX_INIT;
static uint32_t id_of(uint64_t a) {
    uint32_t g = 0;
    return a && coop_rd(a + 0x10, &g, 4) ? g : 0;
}
static int held_slot(uint64_t a) {
    for (int i = 0; i < HELD_N; i++)
        if (atomic_load_explicit(&held[i].actor, memory_order_relaxed) == a) return atomic_load_explicit(&held[i].gen, memory_order_relaxed) == id_of(a) ? i : -1;
    return -1;
}
static uint64_t emitter_of(uint64_t actor);
static int emitter_atk(uint64_t e, int on);
static void held_free(int i) {   // (held_lk held) a row given up: its emitter, if it is there still, has its attack sensors again
    uint64_t a = atomic_load(&held[i].actor);
    if (a && atomic_exchange(&held[i].atk, 0) && id_of(a) && id_of(a) == atomic_load(&held[i].gen)) { uint64_t e = emitter_of(a); if (e) emitter_atk(e, 1); }
    atomic_store(&held[i].actor, 0);
}
static void rec_tick(Cpu *c, uint64_t actor, uint64_t node);
static int held_before(uint64_t a);
static void look_tick(Cpu *c, uint64_t actor, uint64_t node);
void coop_fuse_onoff_seen(Cpu *c, uint64_t node, uint64_t actor) {   // (a device's on/off node's calc, any thread)
    rec_tick(c, actor, node);
    if (!actor || (!coop_fuse_held_att(actor) && !held_before(actor))) return;
    look_tick(c, actor, node);
    uint8_t on = 0;
    if (coop_rd(node + 0x9a, &on, 1) && (on & 1)) { int s = held_slot(actor); if (s >= 0) atomic_store_explicit(&held[s].on, coop_sess_frame_no(), memory_order_relaxed); }
    uint32_t now = coop_sess_frame_no();
    atomic_store_explicit(&held_last, now, memory_order_relaxed);
    int i = held_slot(actor);
    if (i >= 0) { atomic_store_explicit(&held[i].frame, now, memory_order_relaxed); return; }
    plat_mutex_lock(&held_lk);
    for (int k = 0; k < HELD_N && i < 0; k++) if (atomic_load(&held[k].actor) == actor) i = k;   // (another actor's, gone, at this address)
    for (int k = 0; k < HELD_N && i < 0; k++) if (!atomic_load(&held[k].actor)) i = k;
    for (int k = 0; k < HELD_N && i < 0; k++) if (now - atomic_load(&held[k].frame) > 600) i = k;
    if (i >= 0) {
        held_free(i);
        atomic_store(&held[i].gen, id_of(actor)), atomic_store(&held[i].frame, now), atomic_store(&held[i].atk, 0);
        atomic_store(&held[i].actor, actor);
        atomic_store(&held_any, 1);
    }
    plat_mutex_unlock(&held_lk);
    static _Atomic int said;
    if (i < 0 && !atomic_fetch_add(&said, 1)) rt_log("coop: fuse: the table of devices held on stand-ins is full (%d)", HELD_N);
}

// Being fused to what a stand-in holds, or coming off it: the attachment's state 2, 3 or 5, its item one a stand-in has.
static uint64_t link_actor(uint64_t l);
static int att_state_of(uint64_t a) {
    uint64_t t = a ? coop_rd_ptr(a + 0x228) : 0, k = t ? coop_rd_ptr(t + 0x120) : 0;
    int32_t st = 0;
    return k && coop_rd(k + 0x420, &st, 4) ? st : 0;
}
static int held_before(uint64_t a) {
    int coop_standin_item(uint64_t actor);   // coop_players.c
    int st = att_state_of(a);
    uint64_t w = st == 2 || st == 3 || st == 5 ? link_actor(coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x120) + 0x2f0) : 0;
    return w && coop_standin_item(w);
}

// What shows of a shock emitter, a fan and a hydrant is played by the chemical system: "Chemical_Electricity" on what is electrified
// (main+0x6ebd00, kind 5; the device's own ELink2 and SLink2 users have that key), "Chemical_Wind" by the wind object (class
// main+0x362a1b0, main+0x18fcc20), "Chemical_Water*" by each water object (main+0x18fa450, stepped at main+0x18fb430). The nodes that
// electrify the device and make those objects do not run here, so the effect alone is played here, while the device's on/off node
// says on, and stopped when it is off or held by no stand-in any more (coop_fuse_tick). Nothing is electrified, blown or wetted.
// - shock: by key on the device's users (the calls an enemy copy's held effect is made and stopped with);
// - fan: where 24e0f6c and 18fcc20 have it: from 0.3 m before the device along its front, 5.5 m long, 1.5 m about. Not shortened
//   at what it blows on, as the game's is (main+0x24e1300);
// - hydrant: a drop each 3rd frame from the place and at the velocity its emit node has, falling by 9.8 m/s2, grown by 2/50 of
//   its radius a frame to 2.5 of it (main+0x18fb430), for 60 frames. [guess: the fall and the 60 frames; the game's drop is a body
//   and ends with a splash where it hits: these pass through and end]
static PlatMutex look_lk = PLAT_MUTEX_INIT;
static struct { uint64_t actor; uint32_t gen, frame, asked; int kind; _Alignas(16) uint8_t pair[16]; } look[16];   // kind: 1 shock, 2 fan
static struct { _Alignas(16) uint8_t pair[16]; _Alignas(16) float p[4], v[4]; float r; uint32_t born; int used; } drop[32];
static _Atomic int look_n;   // rows used in both
#define FX_STOP(p) coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, (uint64_t)(uintptr_t)(p), (uint64_t)(uint32_t)-1, 0, 0)
static void pair_empty(uint8_t *p) { memset(p, 0, 16), p[0] = p[8] = p[2] = p[3] = p[10] = p[11] = 0xff; }
static void fan_place(Cpu *c, uint64_t actor, uint8_t *pair) {
    float p[3], r[9];
    _Alignas(16) float m[12], sc[4] = {1.5f, 5.5f, 1.5f, 0};
    if (!coop_rd(actor + COOP_ACTOR_POS, p, 12) || !coop_rd(actor + COOP_ACTOR_ROT, r, 36)) return;
    for (int k = 0; k < 3; k++)   // (the effect's axes: the device's x, its z, its -y)
        m[4 * k] = r[3 * k], m[4 * k + 1] = r[3 * k + 2], m[4 * k + 2] = -r[3 * k + 1], m[4 * k + 3] = p[k] + r[3 * k + 2] * (0.3f + 5.5f * 0.5f);
    coop_guest_call(c, MOD_MAIN_BASE + 0x28e347c, (uint64_t)(uintptr_t)pair, (uint64_t)(uintptr_t)m, (uint64_t)(uintptr_t)sc, 0);
}
static void look_tick(Cpu *c, uint64_t actor, uint64_t node) {
    char nm[48];
    uint8_t on = 0;
    coop_actor_name(actor, nm, sizeof nm);
    int kind = !strcmp(nm, "SpObj_ElectricBoxGenerator") ? 1 : !strcmp(nm, "SpObj_WindGenerator_A_01") ? 2 : 0;
    if (!kind || !coop_rd(node + 0x9a, &on, 1) || !(on & 1) || att_state_of(actor) != 4) return;
    uint32_t now = coop_sess_frame_no();
    int i = -1;
    plat_mutex_lock(&look_lk);
    for (int k = 0; k < 16; k++) if (look[k].actor == actor && look[k].gen == id_of(actor)) i = k;
    for (int k = 0; k < 16 && i < 0; k++) if (!look[k].actor) i = k, look[k].actor = actor, look[k].gen = id_of(actor), look[k].kind = kind, look[k].asked = now - 60, pair_empty(look[k].pair), atomic_fetch_add(&look_n, 1);
    if (i >= 0) {
        look[i].frame = now;
        __uint128_t v[8];   // (the calc's own floats, which a guest call does not keep)
        memcpy(v, c->v, sizeof v);
        uint8_t *p = look[i].pair;
        int plays = (int)(coop_guest_call(c, MOD_MAIN_BASE + 0xb9b684, (uint64_t)(uintptr_t)p, 0, 0, 0) & 1);
        if (!plays && now - look[i].asked >= 60) {
            FX_STOP(p);
            pair_empty(p);
            look[i].asked = now;
            uint64_t t = coop_rd_ptr(actor + 0x228), xl = t ? coop_rd_ptr(t + 0x68) : 0, eu = xl ? coop_rd_ptr(xl + 0x70) : 0, su = xl ? coop_rd_ptr(xl + 0x78) : 0, mgr = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395f110));
            if (kind == 1 && eu) coop_guest_call(c, MOD_MAIN_BASE + 0xa98cf8, eu, MOD_MAIN_BASE + 0x2bf22ce, (uint64_t)(uintptr_t)p, 0);
            if (kind == 1 && su) coop_guest_call(c, MOD_MAIN_BASE + 0xa98d00, su, MOD_MAIN_BASE + 0x2bf22ce, (uint64_t)(uintptr_t)(p + 8), 0);
            if (kind == 2 && mgr) coop_guest_call(c, MOD_MAIN_BASE + 0x6ec950, mgr, MOD_MAIN_BASE + 0x2ceacb1, (uint64_t)(uintptr_t)p, 2);
            static _Atomic uint32_t n;
            uint32_t q = atomic_fetch_add(&n, 1) + 1;
            plays = (int)(coop_guest_call(c, MOD_MAIN_BASE + 0xb9b684, (uint64_t)(uintptr_t)p, 0, 0, 0) & 1);
            if (q <= 20 || !(q & (q - 1))) rt_log("coop: fdev: t %.3f a stand-in's %s: its %s is played here: %s (%u so far)", plat_now_ns() / 1e9, nm, kind == 1 ? "sparks" : "wind", plays ? "it plays" : "it does not", q);
        }
        if (plays && kind == 2) fan_place(c, actor, p);
        memcpy(c->v, v, sizeof v);
    }
    plat_mutex_unlock(&look_lk);
}
// A hydrant's emit node, not run here (its inputs, main+0x2260f94: cells at +0x58 "with effect", +0x68 place, +0x70 velocity, +0x78 the drop's
// radius, +0x80 its kind). Its other emit node, ExecuteChemicalEmitWaterObj, is the one of a hydrant that is not fused.
static void drop_add(Cpu *c, uint64_t node) {
    static const uint32_t key[4] = {0x2c1bd38, 0x2c449ab, 0, 0};   // Chemical_Water_ScraBuild, Chemical_Water_Ibutsu
    uint64_t in[5];
    float p[3], v[3], r = 0;
    uint8_t fx = 0;
    uint32_t kind = 0, now = coop_sess_frame_no();
    for (int k = 0; k < 5; k++) in[k] = coop_rd_ptr(node + (uint64_t[]){0x58, 0x68, 0x70, 0x78, 0x80}[k]) & ~3ull;
    if (!in[0] || !coop_rd(in[0], &fx, 1) || !fx || !coop_rd(in[1], p, 12) || !coop_rd(in[2], v, 12) || !coop_rd(in[3], &r, 4) || !coop_rd(in[4], &kind, 4)) return;
    if (!isfinite(p[0] + p[1] + p[2] + v[0] + v[1] + v[2]) || !(r > 0) || r > 5 || (v[0] * v[0] + v[1] * v[1] + v[2] * v[2] < 0.01f)) return;
    static _Atomic uint64_t last;   // (the node, and the frame of its last drop)
    uint64_t me = (node << 20) | (now & 0xfffff), was = atomic_load(&last);
    if (was >> 20 == me >> 20 && ((now - (uint32_t)was) & 0xfffff) < 3) return;
    atomic_store(&last, me);
    uint64_t mgr = coop_rd_ptr(MOD_MAIN_BASE + 0x3a4e6e0);
    if (!mgr) return;
    plat_mutex_lock(&look_lk);
    int i = 0;
    while (i < 32 && drop[i].used) i++;
    if (i < 32) {
        __uint128_t sv[8];
        memcpy(sv, c->v, sizeof sv);
        pair_empty(drop[i].pair);
        coop_guest_call(c, MOD_MAIN_BASE + 0x6ec950, mgr, MOD_MAIN_BASE + (kind - 1 < 2 ? key[kind - 1] : 0x2c76dc4), (uint64_t)(uintptr_t)drop[i].pair, 2);
        memcpy(c->v, sv, sizeof sv);
        memset(drop[i].p, 0, 16), memset(drop[i].v, 0, 16), memcpy(drop[i].p, p, 12), memcpy(drop[i].v, v, 12);
        drop[i].r = r, drop[i].born = now, drop[i].used = 1, atomic_fetch_add(&look_n, 1);
        static _Atomic uint32_t n;
        uint32_t q = atomic_fetch_add(&n, 1) + 1;
        if (!(q & (q - 1))) rt_log("coop: fdev: t %.3f a stand-in's hydrant: a drop of kind %u, %.2f m, %.1f m/s, at %.1f %.1f %.1f (%u so far)", plat_now_ns() / 1e9, kind, r, sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), p[0], p[1], p[2], q);
    }
    plat_mutex_unlock(&look_lk);
}
void coop_fuse_tick(Cpu *c) {   // (the co-op tick: what was not seen on for 6 frames is stopped, the drops are moved)
    static uint32_t was;
    uint32_t now = coop_sess_frame_no();
    if (!atomic_load(&look_n) || now == was) return;   // (the tick comes twice a frame)
    float dt = now - was < 10 ? (float)(now - was) / 60.0f : 0;
    was = now;
    plat_mutex_lock(&look_lk);
    for (int k = 0; k < 16; k++) {
        if (!look[k].actor || now - look[k].frame <= 6) continue;
        FX_STOP(look[k].pair);
        look[k].actor = 0, atomic_fetch_sub(&look_n, 1);
    }
    for (int k = 0; k < 32; k++) {
        if (!drop[k].used) continue;
        uint32_t age = now - drop[k].born;
        if (age > 60) { FX_STOP(drop[k].pair); drop[k].used = 0, atomic_fetch_sub(&look_n, 1); continue; }
        drop[k].v[1] -= 9.8f * dt;
        for (int j = 0; j < 3; j++) drop[k].p[j] += drop[k].v[j] * dt;
        float s = drop[k].r * (age * 2.0f / 50.0f < 2.5f ? age * 2.0f / 50.0f : 2.5f), l = sqrtf(drop[k].v[0] * drop[k].v[0] + drop[k].v[1] * drop[k].v[1] + drop[k].v[2] * drop[k].v[2]);
        _Alignas(16) float d[4] = {l > 0 ? drop[k].v[0] / l : 0, l > 0 ? drop[k].v[1] / l : 1, l > 0 ? drop[k].v[2] / l : 0, 0};
        __uint128_t v0 = c->v[0], bits = 0;
        memcpy(&bits, &s, 4);
        c->v[0] = bits;
        coop_guest_call(c, MOD_MAIN_BASE + 0x28e36ec, (uint64_t)(uintptr_t)drop[k].pair, (uint64_t)(uintptr_t)d, (uint64_t)(uintptr_t)drop[k].p, 0);
        c->v[0] = v0;
    }
    plat_mutex_unlock(&look_lk);
}

// What a held device's Shooter may shoot here (coop_life.c, main+0x1bf8df4, which asks this and refuses the rest): the beam alone, whose
// node is run. What it shoots strikes nothing here: it is not armed (coop_fuse_arm_hook), a contact of it would be taken out besides
// (coop_contact.c fused_out), and it has no chemical element
// (its ChemicalParam, NoChemicalShootable, is empty).
int coop_fuse_may_shoot(uint64_t actor) {
    char nm[48];
    return actor && !strcmp(coop_actor_name(actor, nm, sizeof nm), "SpObj_Beamos_A_01");
}

// w was shot by a device that is coming off a stand-in's item, or was on one in the last 2 s. The beam is ended by its node alone
// (main+0x2232ae0: main+0x1bfa698 once it is off), which does not run in a state other than 4 nor for HOLD_F frames after, so the beam
// stays lit then, with its shooter no held one any more (coop_fuse_held_shot asks for state 4). The table keeps a row 10 s.
int coop_fuse_shot_going(uint64_t w) {   // (any thread)
    if (!atomic_load_explicit(&held_any, memory_order_relaxed)) return 0;
    for (int hop = 0; w && hop < 2; hop++) {
        uint64_t t = coop_rd_ptr(w + 0x228), sb = t ? coop_rd_ptr(t + 0x440) : 0;
        w = sb ? link_actor(sb + 0x70) : 0;
        int i = w ? held_slot(w) : -1;
        if (w && (held_before(w) || (i >= 0 && coop_sess_frame_no() - atomic_load_explicit(&held[i].frame, memory_order_relaxed) <= 120))) return 1;
    }
    return 0;
}

// main+0x1bf20cc (x0 = the attacker's SensorHit component, its actor at +0x18; coop_enemy_hooks.c). 1: not run. An attack is armed anew
// every frame, the beam's by its shot's state (main+0x1d2e0e8, by main+0x1d1e498). Refused for what a held device
// shot, or one coming off, so that nothing is struck by it here, a thing with no damage component too, whose contacts no filter of ours
// is asked of. The sensors are put off by the game's own call (main+0xa12840, as an actor's reset has it): they can be on from before the
// device was held, and the next arming that runs puts them on again (main+0x1bf3224). Nothing of the beam's look is asked of either: it is
// begun by its state's enter (main+0x1d30e78) and placed by the state's own ray (main+0x1d30ebc), which read of this component the list
// of what it struck alone, for the time between two blows.
int coop_fuse_arm_hook(Cpu *c) {
    if (!atomic_load_explicit(&held_any, memory_order_relaxed)) return 0;
    uint64_t ac = c->x[0], a = ac > 0x10000 ? coop_rd_ptr(ac + 0x18) : 0, t = a > 0x10000 ? coop_rd_ptr(a + 0x228) : 0;
    int coop_fuse_held_shot(uint64_t a);   // coop_players.c
    if (!t || !coop_rd_ptr(t + 0x440) || !(coop_fuse_held_shot(a) || coop_fuse_shot_going(a))) return 0;
    coop_guest_call(c, MOD_MAIN_BASE + 0xa12840, ac, 0, 0, 0);
    static _Atomic uint32_t n;
    uint32_t q = atomic_fetch_add(&n, 1) + 1;
    char nm[48];
    if (q <= 5 || !(q & (q - 1))) rt_log("coop: fdev: t %.3f a stand-in's device's shot %s is not armed here (%u so far)", plat_now_ns() / 1e9, coop_actor_name(a, nm, sizeof nm), q);
    return 1;
}

// The emitter (component [comps+0x190]) of a flame or frost device.
static uint64_t emitter_of(uint64_t actor) {
    uint64_t t = coop_rd_ptr(actor + 0x228), e = t ? coop_rd_ptr(t + 0x190) : 0;
    return e && coop_rd_ptr(e + 0x18) == actor ? e : 0;
}
static int emitter_atk(uint64_t e, int on) {   // its bit "attack sensors are given out" (+0x20 bit 0); was it set
    uint32_t v = 0;
    if (!coop_rd(e + 0x20, &v, 4)) return 0;
    uint32_t w = on ? v | 1u : v & ~1u;
    if (w != v) memcpy((void *)(uintptr_t)(e + 0x20), &w, 4);
    return (int)(v & 1u);
}
// What the emitter has in the air asks for no ice: each object's +0x48 bit 1, read by main+0x18f45c8 where it hands it to
// main+0x18f47fc, the one caller of the ice's queue main+0x1fb1e30 (its other caller, main+0x1b3b3dc, does not run: coop_fuse_emitter_hook). The object was made inside the node's run just ended,
// and is stepped only once the chemical system has taken it from its ring (main+0x1902568 sets its +8 bit 1;
// main+0x18f3cd8 returns without it). Its look was chosen when it was made (main+0x18f34fc).
static void emitter_no_ice(uint64_t e) {
    int32_t off = 0;
    if (!coop_rd(e + 0x84, &off, 4) || off < 0 || off > 0x400) return;
    uint64_t head = e + 0x70, l = coop_rd_ptr(e + 0x78);
    for (int k = 0; k < 128 && l && l != head; k++) {
        uint64_t o = l - (uint64_t)off;
        uint32_t f = 0;
        if (coop_rd_ptr(o) == MOD_MAIN_BASE + VT_FLAME_OBJ && coop_rd(o + 0x48, &f, 4) && (f & 2u)) __atomic_fetch_and((uint32_t *)(uintptr_t)(o + 0x48), ~2u, __ATOMIC_RELAXED);
        l = coop_rd_ptr(l + 8);
    }
}

// main+0x1b383b0 (an emitter's look ahead, x0 = the component; coop_elem.c coop_elem_hook). 1: not run. For a frost emitter that is on a
// stand-in's item, or was in the last 2 s: a piece made while it was held can still be in the air. The pieces that make ice of their
// own by then cast for themselves, so nothing is lost by it.
int coop_fuse_emitter_hook(Cpu *c) {
    if (!atomic_load_explicit(&emitter_hook_seen, memory_order_relaxed)) atomic_store(&emitter_hook_seen, 1);
    if (!atomic_load_explicit(&held_any, memory_order_relaxed) || !ice_held()) return 0;
    uint64_t e = c->x[0], actor = e > 0x10000 ? coop_rd_ptr(e + 0x18) : 0;
    char nm[48];
    if (!actor || emitter_of(actor) != e || strcmp(coop_actor_name(actor, nm, sizeof nm), "SpObj_SnowMachine_A_01")) return 0;
    int i = held_slot(actor);
    if (!coop_fuse_held_att(actor) && !held_before(actor) && (i < 0 || coop_sess_frame_no() - atomic_load_explicit(&held[i].frame, memory_order_relaxed) > 120)) return 0;
    static _Atomic uint32_t n;
    uint32_t q = atomic_fetch_add(&n, 1) + 1;
    if (q <= 5 || !(q & (q - 1))) rt_log("coop: fdev: t %.3f a stand-in's frost emitter's look ahead is not run (%u so far)", plat_now_ns() / 1e9, q);
    return 1;
}

// A node's tick (coop_enemy_hooks.c, main+0x1920; hot). 1: run here, or not to run.
// A material that is no device has no on/off node, so none of it is in the table: the nodes of its graph that make a
// chemical object with no actor in it, or with one, are told by their class alone. Of the makers of every such class
// (main+0x18d53c8's callers), read against the graphs of all 990 actors that can be fused, two are on one of them: the
// flint's spark (Item_Ore_I) and the capsule of wind of DgnObj_PropellerAndWind.
static const uint32_t skip_material[] = {
    0x37ec478,   // OneShotFlintSpark (its spark has no actor in it: main+0x25302b4, main+0x18f5f28)
    0x3753de8,   // ExecuteChemicalActivateWindCapsule
};
int coop_fuse_node_hook(Cpu *c) {
    if (!atomic_load_explicit(&node_seen, memory_order_relaxed)) atomic_store(&node_seen, 1);
    if (c->x[0] > 0x10000 && coop_net_on()) {
        uint32_t v = (uint32_t)(coop_rd_ptr(c->x[0]) - MOD_MAIN_BASE);
        for (unsigned k = 0; k < sizeof skip_material / sizeof *skip_material; k++) {
            if (v != skip_material[k]) continue;
            uint64_t ct = coop_rd_ptr(coop_rd_ptr(c->x[0] + 8) + 8), a = ct ? coop_rd_ptr(ct + 0x1f8) : 0;
            if (a && coop_fuse_held_att(a)) return 1;
        }
    }
    if (!atomic_load_explicit(&held_any, memory_order_relaxed)) return 0;
    if (coop_sess_frame_no() - atomic_load_explicit(&held_last, memory_order_relaxed) > 600 && plat_mutex_trylock(&held_lk)) {   // (none for 10 s: the table is given up, and this test ends here again)
        if (coop_sess_frame_no() - atomic_load(&held_last) > 600) {
            for (int k = 0; k < HELD_N; k++) held_free(k);
            atomic_store(&held_any, 0);
        }
        plat_mutex_unlock(&held_lk);
        return 0;
    }
    static __thread int inner;
    if (inner) { inner = 0; return 0; }
    uint64_t node = c->x[0];
    if (node <= 0x10000) return 0;
    uint64_t ctrl = coop_rd_ptr(coop_rd_ptr(node + 8) + 8), actor = ctrl ? coop_rd_ptr(ctrl + 0x1f8) : 0;
    int i = actor ? held_slot(actor) : -1;
    if (i < 0) return 0;
    uint32_t vt = (uint32_t)(coop_rd_ptr(node) - MOD_MAIN_BASE);
    int on = coop_fuse_held_att(actor) || coop_sess_frame_no() - atomic_load_explicit(&held[i].frame, memory_order_relaxed) <= HOLD_F;
    if (!on) {   // (set off here on its owner's word, or on no stand-in's item any more: it is the game's again)
        if (vt == VT_FIRE_PILLAR && atomic_exchange(&held[i].atk, 0)) {
            uint64_t e = emitter_of(actor);
            if (e) emitter_atk(e, 1);
        }
        return 0;
    }
    int skip = 0;
    for (unsigned k = 0; k < sizeof skip_node / sizeof *skip_node; k++) skip |= vt == skip_node[k];
    for (unsigned k = 0; k < sizeof state4_node / sizeof *state4_node; k++) skip |= vt == state4_node[k] && (att_state_of(actor) != 4);
    if (skip) {
            static _Atomic uint32_t n;
            uint32_t q = atomic_fetch_add(&n, 1) + 1;
            char nm[48];
            if (vt == 0x3754540 && att_state_of(actor) == 4 && coop_sess_frame_no() - atomic_load_explicit(&held[i].on, memory_order_relaxed) < 3) drop_add(c, node);
            if (q <= 10 || !(q & (q - 1))) rt_log("coop: fuse: a stand-in's fused %s: its node of class main+%x not run here (%u so far)", coop_actor_name(actor, nm, sizeof nm), vt, q);
            return 1;
        }
    uint64_t e = vt == VT_FIRE_PILLAR ? emitter_of(actor) : 0;
    if (e && emitter_atk(e, 0)) atomic_store(&held[i].atk, 1);
    int was = coop_fuse_in_node;
    coop_fuse_in_node = 1, inner = 1;
    c->pc = MOD_MAIN_BASE + 0x1920;
    rt_dispatch(c);
    inner = 0;   // (its own entry took it, but when the last held device went in between)
    coop_fuse_in_node = was;
    if (e && ice_held()) emitter_no_ice(e);
    return 1;
}

// ---- The record (tools/coop/fuse_dev_check.py) -------------------------------------------------------------------------
// Two facts of the game, as it has them, in the log: a fused device's on state as its on/off node holds it (node +0x9a
// bit 0), with whose gear it is on; and a contact left on something here that what a stand-in has fused struck, found by
// the game's own walk to a thing's owner (main+0x1d19380: a weapon's holder, a shot's shooter, an attachment's item), not
// by the tests that hold it back.
static uint64_t link_actor(uint64_t l) {
    uint64_t ref = coop_rd_ptr(l + 8);
    uint32_t id = ~0u, rid = 0;
    return ref && coop_rd(l + 0x10, &id, 4) && id != ~0u && coop_rd(ref + 0x48, &rid, 4) && rid == id ? coop_rd_ptr(ref + 0x40) : 0;
}
static uint64_t owner_of(uint64_t a, uint64_t *att) {   // the topmost owner of a; att: the attachment on the way, 0 none
    for (int hop = 0; a && hop < 5; hop++) {
        uint64_t t = coop_rd_ptr(a + 0x228), k = t ? coop_rd_ptr(t + 0x508) : 0, up = k ? link_actor(k + 0x530) : 0;
        if (!up && t && (k = coop_rd_ptr(t + 0x440))) up = link_actor(k + 0x70);
        if (!up && t && (k = coop_rd_ptr(t + 0x120))) {
            int32_t st = 0;
            up = link_actor(k + 0x2f0);
            if (up && att && coop_rd(k + 0x420, &st, 4) && st == 4) *att = a;
        }
        if (!up) break;
        a = up;
    }
    return a;
}
static int whose(uint64_t link) {   // a Link's number in the session (this game's too), 0 no Link
    if (link && link == coop_world_me) return coop_net_id();
    uint64_t co[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS], n = coop_player_actors(co, ids, COOP_MAX_PLAYERS);
    for (int i = 0; i < n; i++) if (co[i] == link) return ids[i];
    return 0;
}
// A fused spring's head: how far its body is from its base's, as it changes. Whether the game moves it at all while the spring is
// fused is what this is for (a stand-in's is not moved: skip_node).
static void rec_spring(Cpu *c, uint64_t actor, int id, int own) {
    static struct { _Atomic uint64_t actor, ns; _Atomic int cm; } said[8];
    char nm[48];
    if (strcmp(coop_actor_name(actor, nm, sizeof nm), "SpObj_SpringPiston_A_01")) return;
    uint64_t ctn_body_by_key(Cpu * c, uint64_t actor, uint8_t key);
    uint64_t b = ctn_body_by_key(c, actor, 0), h = ctn_body_by_key(c, actor, 1), now = plat_now_ns();
    float p[12], q[12];
    if (!b || !h || b == h || !coop_rd(b + 0x98, p, 48) || !coop_rd(h + 0x98, q, 48)) return;
    float x = p[3] - q[3], y = p[7] - q[7], z = p[11] - q[11];
    int cm = (int)(sqrtf(x * x + y * y + z * z) * 100), k = (int)((uint32_t)(actor >> 5) * 0x9e3779b1u >> 29);
    for (int j = 0; j < 8 && atomic_load(&said[k].actor) && atomic_load(&said[k].actor) != actor; j++) k = (k + 1) & 7;
    int was = atomic_load(&said[k].cm);
    if (atomic_load(&said[k].actor) == actor && ((cm - was < 10 && was - cm < 10) || now - atomic_load(&said[k].ns) < 100000000ull)) return;
    atomic_store(&said[k].actor, actor), atomic_store(&said[k].cm, cm), atomic_store(&said[k].ns, now);
    rt_log("coop: fdev: t %.3f player %d %s a spring's head %d cm from its base", now / 1e9, id, own ? "own" : "standin", cm);
}
static void rec_tick(Cpu *c, uint64_t actor, uint64_t node) {
    static struct { _Atomic uint64_t actor; _Atomic uint32_t gen, frame; _Atomic int said; } rec[32];
    uint64_t t = actor ? coop_rd_ptr(actor + 0x228) : 0, cmp = t ? coop_rd_ptr(t + 0x120) : 0;
    int32_t st = 0;
    uint8_t on = 0;
    if (!cmp || !coop_rd(cmp + 0x420, &st, 4) || st != 4 || !coop_rd(node + 0x9a, &on, 1)) return;
    // (its row: from its own place on, the one that is its, else the first free, else the one unseen longest; two devices
    // that fall on one place each have a row, so neither is told at each tick of the other)
    uint32_t h = ((uint32_t)(actor >> 5) * 0x9e3779b1u) >> 27, k = 32, worst = h, age = 0, frame = coop_sess_frame_no();
    for (uint32_t j = 0; j < 32 && k == 32; j++) {
        uint32_t s = (h + j) & 31;
        uint64_t a = atomic_load(&rec[s].actor);
        if (a == actor) k = s;
        else if (!a) { worst = s; break; }
        else if (frame - atomic_load(&rec[s].frame) > age) worst = s, age = frame - atomic_load(&rec[s].frame);
    }
    if (k == 32) k = worst;
    int now = (on & 1) + 1, same = atomic_load(&rec[k].actor) == actor && atomic_load(&rec[k].gen) == id_of(actor);
    if (same) atomic_store(&rec[k].frame, frame);
    char sn[48];
    int spring = !strcmp(coop_actor_name(actor, sn, sizeof sn), "SpObj_SpringPiston_A_01");
    if (same && atomic_load(&rec[k].said) == now && !spring) return;
    uint64_t item = link_actor(cmp + 0x2f0), link = item ? owner_of(item, NULL) : 0;
    int id = link && link != item ? whose(link) : 0;
    if (!id) return;
    if (spring) rec_spring(c, actor, id, link == coop_world_me);
    if (same && atomic_load(&rec[k].said) == now) return;
    atomic_store(&rec[k].actor, actor), atomic_store(&rec[k].gen, id_of(actor)), atomic_store(&rec[k].frame, frame), atomic_store(&rec[k].said, now);
    char dn[48], in[48];
    rt_log("coop: fdev: t %.3f player %d %s %s on %s: %s", plat_now_ns() / 1e9, id, link == coop_world_me ? "own" : "standin", coop_actor_name(actor, dn, sizeof dn),
           coop_actor_name(item, in, sizeof in), on & 1 ? "on" : "off");
}
void coop_fuse_struck_rec(uint64_t victim, uint64_t by, uint64_t w) {   // (a contact the filters left: coop_contact.c)
    uint64_t att = 0, top = w ? owner_of(w, &att) : 0;
    if (!att && by) top = owner_of(by, &att);
    if (!att || !top || top == coop_world_me) return;
    int id = whose(top);
    static _Atomic uint64_t last;
    uint64_t ns = plat_now_ns(), was = atomic_load(&last);
    if (!id || ns - was < 200000000ull || !atomic_compare_exchange_strong(&last, &was, ns)) return;
    char vn[48], an[48], wn[48];
    float p[3] = {0};
    coop_rd(victim + COOP_ACTOR_POS, p, 12);
    rt_log("coop: fdev: t %.3f struck %s at %.2f %.2f %.2f by player %d's fused %s (%s)", ns / 1e9, coop_actor_name(victim, vn, sizeof vn), p[0], p[1], p[2], id,
           coop_actor_name(att, an, sizeof an), w ? coop_actor_name(w, wn, sizeof wn) : "-");
}
