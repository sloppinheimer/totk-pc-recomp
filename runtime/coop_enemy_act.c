// Co-op: a copy runs the action its owner is in (docs/coop/enemy-sync.md B.38, B.41; research R22). On by default for
// the Bokoblins of act_default with every verb (PLAN.md step 5), off for every other enemy.
//
// Why. A copy has no AI, and most of what a player sees an enemy do is done by nodes of its AI graphs, not by its
// animation: effects, attacks armed by a node, lifting, commands on what it holds (research R19 counted about 9,700
// such node instances a copy does not do). Making each again by hand does not end.
//
// How the game is layered (R22). An enemy's deciding units (brain, utility, the scheduler with its ActionSeq) choose
// an action and ask for it with one call, main+0x50ad74(BSA, request, mode). The request (0x60 bytes: three vectors,
// a forced verb +0x28 or the action verb +0x4c, a variation string +0x38 with its valid byte +0x40, the slot +0x48,
// flags +0x50, the asking node +0x58) names a root of the slot's action graph by form key, verb and variation; the
// call stores it in the slot and ticks the slot's graph (its tail's call of main+0x50b404), which enters the root on
// a change and runs its nodes. That tail is the only place a slot's graph is ticked from.
//
// So the game that runs an enemy tells the requests of its action slots (PLAN.md step 3; research R29), and the copy's
// game makes the same calls on the copy before its calc, with a flag up that lets this one call tree through the copy
// switch: main+0x50ad74 itself, main+0x50b404 only from that tail, and every node tick under it (a tick let through
// by halves is the shape of the crash of B.37). Everything that decides stays turned away. The copy's place, clock and
// target are its owner's as before.
//
// The five slots (Main, Sub, SP, SP2, SP3) are each their own: the call takes the slot from the request (+0x48; an
// index of 5 or more lands on Main), and each slot has its own object, controller, stored request and "took a request
// this frame" bit. Only Main runs the move-control adjustment and the interrupt teardown. So each slot is told and
// kept apart, per copy: a queue per (copy, slot), called Main first, then the others, as the owner's update runs its
// scheduler (Main) before its utility (Sub). A Bokoblin uses Main for every action and Sub for the lower body while it
// rides (Ride at a state's enter, None at its leave). When the owner's request is no longer a listed one, the copy's
// Main is asked for Wait once, so the root it was in is left and what it held (a Yiga's `Sign`) is stopped by the
// node's own leave; a slot 1 to 4 is asked for None, as the game's own fill asks it. For slots 1 to 4 None is a real
// request (the leave of a riding state): it is told as that slot's stop, once after a told request, since the
// scheduler's fill asks None of every empty slot 1 to 4 again and again and the copy's stop is that same request.
//
// Interrupt requests (flags bit 0) tear down the Main action sequence and set the status byte BSA+0x26a8 to 1, which
// a copy might never clear. So a copy runs an interrupt as a forced plain request of the same verb (bit 0 cleared, the
// force bit 8 kept): it enters the same root without the teardown. Only the light reactions are told this way; the
// heavy ones (Die, Struggle, Thrown, HugeHit, CriticalHit, WeakPointHit, Smash, Frozen, BrokenArmor) switch the body
// to rigid-body mode and push it, the launch of research R28, and stay a stop.
//
// The form key (BSA+0x2628, a pointer to text: `Sleep`, `HorseRide`, `RideSeat` for a Bokoblin; the default builds no
// prefix) decides which root a verb finds (`Sleep_InterruptSmallHit`). The owner's text travels with each request
// and is set on the copy before the requests of that frame, with the game's own setter.
//
// What a copy's action does not do itself (B.41). (1) The acts the sync already carries from the owner, or that
// belong to one game only: a shot, a drop, a death, a made or deleted actor, a lift or a ride, game data, a message
// to another actor, a chemical switch, an attack turn asked of the game balance. The node classes that end in those
// are known from the audit of the AI graphs (coop_enemy_act_deny.inc); the tick of such a node is turned away and
// the node left as one that succeeded. Whatever node makes it, a call into the engine functions those acts end in is
// refused too (en_act_refuse, at the end of this file). (2) Its animation: the copy's slots play what its owner states (S 7.3), and a
// play asked by a node of the action is answered "played" without being made. (3) Time: a request is made when this game shows its owner at the request's time, as a shot is.
// What its nodes do do: effects, an attack armed by a node, the model's looks, physics on its own body. While a copy
// runs an action the node-armed attack queue of B.35 is left out for it (the held attack layer and hit-receive bit are
// still written: they come from its brain, which a copy never runs), and an effect its own node started is not
// started again by the replay of B.17 (coop_enemy_fx.c). For act_default's names the node-armed queue is left out
// whatever the copy runs (en_act_replaces; PLAN.md step 5): their graphs have no node that arms an attack; so are the
// stated emits by key, one-shot and held, of B.17 and B.23 (no such node either).
//
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "coop_enemy_act.h"
#include "coop_enemy_act_test.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_pose.h"
#include "coop_enemy_shot.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_players.h"
#include "coop_spawn.h"
#include "coop_world.h"
#define VERB_WAIT 40


#define FN_ACT 0x50ad74
#define FN_FORM_SET 0x88d524     // (scheduler, &key, force): the form key set, the brain verbs' containers picked again
#define FN_FORM_ATTRS 0xd141fc   // (BSA, &key): that form's action-verb and brain-verb attribute sets
#define FN_FORM_DEFAULT 0x88d794 // (BSA): the default attribute sets
#define FORM_DEFAULT_KEY 0x395db80   // a pointer to the cell that holds `cReservedDefaultFormChangeKey` (OneShotBSAResetForm's argument)
#define ACT_REQ 0x58   // the request without the asking node's pointer
#define ACT_SLOTS 5
#define ACTQ 64

#define ACT_IN 16
typedef struct { Enid id; int64_t ns; uint8_t mode, stop, slot, intr, pad[4]; uint8_t req[ACT_REQ]; char var[32]; char form[32]; } MAct;
typedef struct { int64_t ns; uint64_t taken; uint8_t mode, stop; uint8_t req[ACT_REQ]; char var[32]; char form[32]; } ActIn;
static struct {
    _Atomic int cell;   // cell + 1; 0 free, -1 being filled
    uint8_t slot;       // the action slot this queue is for (0 Main ... 4 SP3)
    ActIn in[ACT_IN];   // told, not yet due (written by the receiving thread at in_w, taken by the copy's at in_r)
    _Atomic uint32_t in_w, in_r;
    uint8_t req[ACT_REQ];
    char var[32];
    char form[32]; int64_t form_ns;   // the owner's form key text with the last request taken, and that request's time
    uint32_t verb, frame;
    int64_t in_ns;      // the newest told request's time put in (an older one that comes after it is let go of)
    uint64_t in_from;   // the incarnation whose clock in_ns is on (a request from another sender starts it again)
    uint8_t enter, force, stop, said, have, form_have;
    uint32_t sum_runs, sum_ticks, sum_calls, sum_frame;   // (the prototype's log: a second's worth)
} actq[ACTQ];
__thread uint64_t tl_act_actor;   // the copy whose action request this file is making (read by en_copy_hook)
static __thread uint32_t tl_act_ticks, tl_act_runs, tl_act_other;   // under one call: node ticks, the slot's graph run, other runner entries turned away
static __thread uint64_t tl_act_lr;      // the last of those others: its entry << 32 | where it was called from
static __thread uint32_t tl_act_refused;   // engine calls refused under one action call (the per-call log line)
static __thread uint64_t tl_act_node_vt;   // the class (vtable) of the last node the action ticked (named in a refusal's log)
static _Atomic int n_told, n_made, n_form;
static _Atomic uint32_t n_slot_told[2][5], n_slot_made[5];   // (by slot: the changes told, plain and interrupts; the calls made on copies. PLAN.md D36: no kept record has a slot over 0, its lines being the first 80)

// The enemies whose copies run their owner's actions by default, with every verb (PLAN.md step 5): those of the two
// graph families the camp fights of step 4 had (F01, Enemy/Bokoblin.action.root; F10, Enemy/BokoblinSenior.action.root;
// research R3's q1_families.tsv), and of those only the names that were a copy the mismatch checker judged in the camp
// plays (build/play1 to play6 and the step 4a runs: role "c" in check.jsonl). Exact names, not prefixes: the prefix
// Enemy_Bokoblin_Guard_Junior also takes its Ambush, Cliff, Golem_Fort and TreeHouseTop forms.
// PLAN.md step 6.1 added the line's names its four places judged as copies, both ways, with the replays kept and the
// checker passing on every judged copy (2026-11-19: west, cliff, plateau, tower): Enemy_Bokoblin_Middle (F05, its
// root node for node F01's), Enemy_Bokoblin_Guard_Middle (F05), Enemy_Bokoblin_Guard_Junior_Cliff (F01's graph set),
// Enemy_Bokoblin_Senior and Enemy_Bokoblin_Armor_Senior (the Dark's graph set). Step 5's readings of the left-out
// replays hold for them for that reason: the same graph files, by content (PLAN.md step 6.1 item 1).
// Left off, though in F01, F05 or F10: Enemy_Bokoblin_Guard_Middle_Cliff (told its actions at the plateau, never in
// either game's records, so never a judged copy), Enemy_Bokoblin_Guard_Junior_Ambush, _Golem_Fort, _TreeHouseTop,
// Enemy_Bokoblin_Guard_Middle_Ambush, _TreeHouseTop, Enemy_Bokoblin_Armor_Middle, Enemy_Bokoblin_NoSleep_Junior,
// Enemy_Bokoblin_Sniper_Junior, Enemy_Bokoblin_Armor_Junior and Enemy_Bokoblin_Armor_Dark (no placement a run reached).
// Same graphs as the names below, so likely the same, but not seen.
static int act_default(const char *name) {
    static const char *const names[] = {
        "Enemy_Bokoblin_Junior", "Enemy_Bokoblin_Guard_Junior", "Enemy_Bokoblin_Dark",                     // step 5
        "Enemy_Bokoblin_Middle", "Enemy_Bokoblin_Guard_Middle", "Enemy_Bokoblin_Guard_Junior_Cliff",      // step 6.1
        "Enemy_Bokoblin_Senior", "Enemy_Bokoblin_Armor_Senior",
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) if (!strcmp(name, names[i])) return 1;
    return 0;
}
// The interrupt reactions a copy may run (research R29 2.3 and 2.5): their roots act on nothing step 2 leaves open
// (their knock-back and drops are denied, their plays answered "played"). 151 SmallHit, 152 MediumHit, 155 StealthHit,
// 160 Guard, 162 GuardBreak, 164 GuardJustRepelled, 166 Repelled, 167 Combust, 169 Paralyze, 173 Fall, 237 SightDown
// (the numbers of build/re/enemy/verbs/action_verbs_ids.tsv). Every other interrupt stays a stop.
static int light_interrupt(uint32_t v) {
    static const uint16_t light[] = {151, 152, 155, 160, 162, 164, 166, 167, 169, 173, 237};
    for (size_t i = 0; i < sizeof light / sizeof light[0]; i++) if (light[i] == v) return 1;
    return 0;
}
// Whether a replay of the mod's is left out for this copy because its copies run their owner's actions (PLAN.md step
// 5): the copy's name is one of act_default's. The replays that ask: the node-armed attack queue (B.35a, coop_enemy_arm.c
// en_arm_precalc), the effects started by key and the held effects (B.17a, B.23a, coop_enemy_fx.c en_fx_precalc),
// a slot's visible byte (B.34, coop_enemy_copy.c en_copy_precalc). Why each is left out, from research R19's node
// table (F01 and F10 rows, shared modules included): the attack queue and the effects, those graphs have no node such a replay carries (no arm
// node, no emit by key, no held emit); the visible byte, they have no EquipmentUserRequestSetVisible node, and what else writes the
// byte, the draw and the put-away, the draw replay makes since the seventh survey (the copy's own node's draws and
// put-aways are refused, en_act_refuse, as the node missed them). The replay's caller logs each one it drops.
int en_act_replaces(uint64_t actor) {
    char nm[48];
    coop_actor_name(actor, nm, sizeof nm);
    return act_default(nm);
}
// The form keys a request may carry (research R29 3.2: every key OneShotBSAChangeForm sets by an immediate text, over
// the enemies' graphs; `Search` from the component mode change main+0x1c36fe8). Keys that come through a graph's link
// were not read and are not here [guess: the Bokoblin's HorseRide and RideSeat may be among those, and are listed].
// Empty: the default form.
static const char *const form_names[] = {
    "Sleep", "HorseRide", "RideSeat", "Down", "Battle", "Lynel_Battle", "HorseRideTarget", "specialAttackLife",
    "Mimic", "WallMimic", "ConfuseUnderWater", "Hide", "SightDown", "BasicAttack", "WeakPointHit", "WeakPointWithTar",
    "Chemical", "ChemicalSuperArmor", "SuperArmor", "SmallDamage", "Smash", "EscapeToCave", "IsFalling", "Eat",
    "Ride", "SecondHalf", "Search",
    "SleepMode", "SearchMode",   // (a Captain Construct's, OneShotZonauGolemChangeForm: stated and given at a take-over, carried by no request)
};
#define FORM_REQ_N 27   // the ones a request may carry
_Static_assert(sizeof form_names / sizeof form_names[0] == FORM_REQ_N + 2, "form_names: FORM_REQ_N counts those a request may carry");
static int form_known(const char *f) {
    if (!*f) return 1;
    for (size_t i = 0; i < FORM_REQ_N; i++) if (!strcmp(f, form_names[i])) return 1;
    return 0;
}
// A form as the state carries it (EnState mv; coop_enemy_copy.c, "The form and the senses at a take-over"): 0 the
// default, 1 + its place in the list above, 31 one that is not in it; and back (NULL: none).
int en_form_index(const char *f) {
    if (!*f) return 0;
    for (size_t i = 0; i < sizeof form_names / sizeof form_names[0]; i++) if (!strcmp(f, form_names[i])) return (int)i + 1;
    return 31;
}
const char *en_form_name(int i) {
    return !i ? "" : i > 0 && i <= (int)(sizeof form_names / sizeof form_names[0]) ? form_names[i - 1] : NULL;
}
// Whether this copy (cell + 1) has an action told for it, on any slot (coop_enemy_fx.c: an effect may then be its own
// node's).
int en_act_has(int cell) {
    for (int i = 0; i < ACTQ; i++) if (atomic_load_explicit(&actq[i].cell, memory_order_relaxed) == cell) return 1;
    return 0;
}
static uint32_t verb_of(const uint8_t *req) {
    uint32_t f, v;
    memcpy(&f, req + 0x28, 4), memcpy(&v, req + 0x4c, 4);
    return f != VERB_NONE ? f : v;
}
static uint32_t fnv_txt(uint32_t h, const char *s) {
    h = coop_fnv1a_str(h, s);
    return (h ^ 0xff) * COOP_FNV_PRIME;   // (an end mark: "ab" + "" is not "a" + "b")
}
// Text read from the game (at most n - 1 bytes) cut at its end or at the first byte that is not printable.
static void read_text(uint64_t p, char *out, size_t n) {
    out[0] = 0;
    if (!p || !coop_rd(p, out, n - 1)) { out[0] = 0; return; }
    out[n - 1] = 0;
    for (char *q = out; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
}
// An actor's form key as text, the default one as "".
static void form_of(uint64_t bsa, char out[32]);
int en_form_text(uint64_t actor, char out[32]) {   // (for coop_enemy_copy.c mv_of: an enemy's form key's text, '' default)
    uint64_t bsa = en_bsa(actor);
    out[0] = 0;
    if (!bsa) return 0;
    form_of(bsa, out);
    return 1;
}
static void form_of(uint64_t bsa, char out[32]) {
    read_text(coop_rd_ptr(bsa + 0x2628), out, 32);
    if (!strcmp(out, "cReservedDefaultFormChangeKey")) out[0] = 0;
}

// ---- Main's repeats streamed ----------------------------------------------
// Main is told every frame its action sequence runs, and every one went as a reliable message on the enemies' one
// reliable stream to each player. Over a simulated 100 ms link each way (PLAN.md, "The pose stream over an internet
// link"; build/net-arms) the Bokoblin_Boss camp's owner told about 290 a second, and the stream, 64 messages in flight
// a round trip, carried only about 300: its queue reached 2,048 and dropped 332 and 1,054 messages, a claim behind it
// came seconds late, and two games ran one enemy. A repeat (the same verb, variation and form as the last told on Main,
// mode 0) only refreshes the running root and keeps the copy's Main alive, so it now goes latest-only, one per enemy,
// and the copy's game puts the newest it has not put through the same checks into the same queue at its phase 0
// (en_act_stream_copy). Enters, stops and the other slots' requests stay reliable. A repeat can now come before an
// enter told earlier, which comes late if its packet was lost: a told request older than the newest put in is let go
// of (en_act_msg), and the copy enters on a change of verb, variation or form whatever the mode (en_act_precalc), so
// the repeats that follow a lost enter still enter the new root.
#define ACTL_KEY 0x6163746c00000000ull
typedef struct { uint64_t key; MAct a; } MActL;
_Static_assert(sizeof(MActL) <= COOP_CTR_PAYLOAD, "an action repeat fits one payload");
static _Atomic uint32_t n_stale_enter, n_stale_other;   // (told requests let go of as older than one put in: en_act_msg)
// The copy's game at phase 0, under en_lock (coop_enemy_copy.c pass 2): its owner's newest repeat on Main, if not put.
void en_act_stream_copy(int cell, Enid id, uint64_t owner_inc, int owner_peer) {
    static int64_t put_ns[EN_MAP_N];
    static CoopCtrMsg m;   // (phase 0 only)
    MActL l;
    uint64_t age = 0;
    if (cell < 0 || cell >= EN_MAP_N) return;
    int len = coop_ctr_latest(owner_peer, ENM_ACTL, en_state_key(id) ^ ACTL_KEY, &l, sizeof l, &age);
    if (len != (int)sizeof l || age > 1000000000ull || !enid_eq(l.a.id, id) || l.a.ns == put_ns[cell]) return;
    put_ns[cell] = l.a.ns;
    m.from = owner_inc, m.from_id = owner_peer, m.type = ENM_ACT, m.flags = 0, m.len = (int)sizeof l.a;
    memcpy(m.d, &l.a, sizeof l.a);
    en_act_msg(&m);   // (its checks, the owner's word only, into the queue)
}

// The request's entry in the game that runs the enemy (x0 the BSA, x1 the request, w2 the mode), from en_copy_hook.
// Told on every slot: whenever the request is a listed one, and once more when it stops being one (a stop). Mode 1
// (enter) whenever the verb, the variation or the form changed since the last told on that slot: with mode 0 the
// game refreshes the running root, which would keep a copy in the old one (R29 1.1 step 5). Told at the call's entry,
// so what is told is the asked request, before slot 0's move-control adjustment, and a second request of the frame on
// one slot (which the owner's slot refuses with 3) is told as well (R29 4.1: not measured whether that happens).
static __thread uint32_t tl_act_verb;
void en_act_owner(Cpu *c) {
    uint64_t bsa = c->x[0], actor = coop_rd_ptr(bsa + 0x18);
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return;
    MAct a;
    uint8_t req[0x60];
    uint32_t slot = 0;
    uint64_t flags = 0;
    memset(&a, 0, sizeof a);
    if (!coop_rd(c->x[1], req, sizeof req)) return;
    memcpy(&slot, req + 0x48, 4), memcpy(&flags, req + 0x50, 8);
    if (slot >= ACT_SLOTS) slot = 0;   // (the game runs an index of 5 or more on Main)
    uint32_t v = verb_of(req);
    int intr = (int)(flags & 1);
    char an[48];
    // (None on slots 1 to 4 is never "listed": after a told request it goes as the slot's stop, the game's own None)
    int listed = act_default(coop_actor_name(actor, an, sizeof an)) && v < VERB_NONE && !(slot && !v);   // (an enemy whose copies run its actions: every verb)
    if (intr && !light_interrupt(v)) listed = 0;   // (a heavy interrupt: a stop, as before step 3)
    char form[32];
    form_of(bsa, form);
    if (listed && !form_known(form)) {   // (a form the copy's game would refuse: the copy could not enter the owner's root)
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 10) rt_log("coop: en: act: %s (run here) is in form '%s', which is not carried: its slot %u is told a stop", an, form, slot);
        listed = 0;
    }
    int told = m->act_told >> slot & 1;
    if (!listed && !told) return;
    if (listed) {   // (once per actor name, past the told line's cap: which enemies this game's layer tells, PLAN.md step 5)
        static _Atomic uint32_t named[64];
        uint32_t h = fnv_txt(COOP_FNV_SEED, an) | 1, z = 0;
        for (int i = 0; i < 64; i++) {
            uint32_t k = atomic_load(&named[i]);
            if (k == h) break;
            if (!k && atomic_compare_exchange_strong(&named[i], &z, h)) {
                rt_log("coop: en: act: the first action of a %s is told to its copies (the layer on by default; the replays step 5 took out stay out)", an);
                break;
            }
            z = 0;
        }
    }
    memcpy(a.req, req, ACT_REQ);
    memcpy(a.req + 0x48, &slot, 4);
    // What the request does not use holds leftovers of the asking game's stack, pieces of its addresses among them
    // (the net of B.40 named them in the first run): the rest of a vector whose first number says "none" (NaN), the
    // bytes after the valid byte, the bytes after the 16 flag bits (stored with a half-word store, main+0x2bbb0).
    for (int k = 0; k < 0x24; k += 0xc) { uint32_t x; memcpy(&x, a.req + k, 4); if ((x & 0x7fffffffu) > 0x7f800000u) memset(a.req + k + 4, 0, 8); }
    memset(a.req + 0x41, 0, 7), memset(a.req + 0x52, 0, 6);
    en_foreign_scan("an action request", a.req, ACT_REQ, 0x38);   // coop_enemy_shot.c
    memset(a.req + 0x38, 0, 8);
    a.mode = (uint8_t)(c->x[2] & 1), a.stop = !listed, a.slot = (uint8_t)slot, a.intr = (uint8_t)(listed && intr), a.ns = (int64_t)coop_sess_frame_ns();
    memcpy(a.form, form, sizeof a.form);
    if (listed && req[0x40] == 1) {
        uint64_t vp;
        memcpy(&vp, req + 0x38, 8);
        read_text(vp, a.var, sizeof a.var);
    }
    a.req[0x40] = a.var[0] ? 1 : 0;   // (the valid byte as the copy uses it: a variation sent or none)
    uint32_t key = fnv_txt(fnv_txt(COOP_FNV_SEED, a.var), a.form);
    int changed = listed && (!told || v != m->act_verb[slot] || key != m->act_key[slot]);
    if (changed) a.mode = 1;
    coop_lock_wait(&en_lock);
    int16_t ei = atomic_load(&m->en);
    if (ei >= 0 && en_tab[ei].used) {
        a.id = en_tab[ei].id;
        if (slot == 0 && told && !changed && !a.stop && !a.mode) {   // (a repeat: latest-only, "Main's repeats streamed")
            MActL l;
            l.key = en_state_key(a.id) ^ ACTL_KEY, l.a = a;
            coop_ctr_send(0, ENM_ACTL, 0, &l, sizeof l);
            {   // A measurement, no change: of the repeats streamed, those whose request, variation and form equal the
                // last streamed for this enemy (the frame stamp left out), every 10 s (cut 4 of docs/coop/internet-play.md,
                // "The send rate": how much a change test with a keep-alive would save)
                static uint64_t last_h[EN_MAP_N];
                static _Atomic uint32_t n_rep, n_same;
                static _Atomic uint64_t said_ns;
                uint64_t h = 1469598103934665603ull ^ key;
                for (int b = 0; b < ACT_REQ; b++) h = (h ^ a.req[b]) * 1099511628211ull;
                int cell = en_cell(m);
                if (cell >= 0 && cell < EN_MAP_N) {
                    if (last_h[cell] == h) atomic_fetch_add_explicit(&n_same, 1, memory_order_relaxed);
                    last_h[cell] = h;
                }
                atomic_fetch_add_explicit(&n_rep, 1, memory_order_relaxed);
                uint64_t now = plat_now_ns(), was = atomic_load_explicit(&said_ns, memory_order_relaxed);
                if (!was) atomic_compare_exchange_strong(&said_ns, &was, now);
                else if (now - was >= 10000000000ull && atomic_compare_exchange_strong(&said_ns, &was, now)) {
                    uint32_t r = atomic_exchange(&n_rep, 0), s = atomic_exchange(&n_same, 0);
                    rt_log("coop: en: act: Main's repeats streamed: %u in %.1f s, %u of them the same request, variation and form as the enemy's one before", r, (now - was) / 1e9, s);
                    rt_log("coop: en: act: since the start, by slot 0 to 4: told %u %u %u %u %u, of them interrupts %u %u %u %u %u; made on copies %u %u %u %u %u; forms given %u",
                           atomic_load(&n_slot_told[0][0]) + atomic_load(&n_slot_told[1][0]), atomic_load(&n_slot_told[0][1]) + atomic_load(&n_slot_told[1][1]), atomic_load(&n_slot_told[0][2]) + atomic_load(&n_slot_told[1][2]),
                           atomic_load(&n_slot_told[0][3]) + atomic_load(&n_slot_told[1][3]), atomic_load(&n_slot_told[0][4]) + atomic_load(&n_slot_told[1][4]), atomic_load(&n_slot_told[1][0]), atomic_load(&n_slot_told[1][1]),
                           atomic_load(&n_slot_told[1][2]), atomic_load(&n_slot_told[1][3]), atomic_load(&n_slot_told[1][4]), atomic_load(&n_slot_made[0]), atomic_load(&n_slot_made[1]), atomic_load(&n_slot_made[2]),
                           atomic_load(&n_slot_made[3]), atomic_load(&n_slot_made[4]), atomic_load(&n_form));
                }
            }
        } else
            en_send_all(ENM_ACT, &a, sizeof a);
        if ((changed || a.stop) && slot < 5) atomic_fetch_add_explicit(&n_slot_told[a.intr ? 1 : 0][slot], 1, memory_order_relaxed);
        if (changed || a.stop) {
            uint64_t sl = coop_rd_ptr(bsa + 0x1f0 + 8ull * slot), ct = sl ? coop_rd_ptr(sl + 0x70) : 0, ipo = ct ? coop_rd_ptr(ct + 0x20) : 0, ino = ipo ? coop_rd_ptr(ipo) : 0;
            int32_t rt = -1;
            uint32_t f7c = 0, qn = 0;
            if (ct) coop_rd(ct + 0x19c, &rt, 4), coop_rd(sl + 0x7c, &f7c, 4);
            if (ino) coop_rd(ino + 0x90, &qn, 4);
            if (atomic_fetch_add(&n_told, 1) < 80) rt_log("coop: en: act: %s %016llx (run here) %s slot %u%s verb %u%s%s%s%s, mode %u: told to its copies (its slot before the call: root %d, +0x7c %x, queue %u; asked from main+%#llx)", en_tab[ei].name, (unsigned long long)en_tab[ei].id.a, a.stop ? "leaves the action of" : "asks", slot, a.intr ? " (an interrupt, told as a forced request)" : "", v, a.var[0] ? " variation " : "", a.var, a.form[0] ? " form " : "", a.form, a.mode, rt, f7c, qn, (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
        }
    }
    plat_mutex_unlock(&en_lock);
    if (listed) m->act_told |= (uint8_t)(1u << slot), m->act_verb[slot] = v, m->act_key[slot] = key;
    else m->act_told &= (uint8_t)~(1u << slot);
}

// Text in a message: ended within its field and printable.
static int text_ok(const char *s, size_t n) {
    const char *z = memchr(s, 0, n);
    if (!z) return 0;
    for (; s < z; s++) if (*s < 0x20 || *s >= 0x7f) return 0;
    return 1;
}
// What another game tells is checked here, where it is received (docs/coop/README.md rule 7): the slot below 5 (5 and
// over would run on Main) and the request's own slot the same; the verb in range; flag bit 0 (interrupt) matching the
// mark; the variation's valid byte 0 or 1; texts ended and printable, the form one of the
// known keys or empty. 0: passed; else the number of the check that refused it (en_act_msg logs it).
static int act_msg_ok(const MAct *a) {
    if (a->slot >= ACT_SLOTS || a->mode > 1 || a->stop > 1 || a->intr > 1) return 1;
    if (!text_ok(a->var, sizeof a->var) || !text_ok(a->form, sizeof a->form)) return 2;
    if (!form_known(a->form)) return 3;
    if (a->stop) return 0;   // (a stop's request is not used: the copy asks Wait or None of its own)
    uint32_t f28, v4c, slot;
    uint16_t fl;
    memcpy(&f28, a->req + 0x28, 4), memcpy(&v4c, a->req + 0x4c, 4), memcpy(&slot, a->req + 0x48, 4), memcpy(&fl, a->req + 0x50, 2);
    if (slot != a->slot || f28 > VERB_NONE || (f28 == VERB_NONE && v4c >= VERB_NONE)) return 4;
    // (Bits 1 and 2 come with real requests: Run (verb 4) with 0x2 and 0x6, verb 1 with 0x6, in step 3's second gate
    // run, where a check of "bits 0 and 8 only" refused them all. Their meaning is not read; step 2 passed every bit as
    // the owner asked it, and so does this. Bit 0 must match the interrupt mark.)
    if ((fl & 1) != a->intr) return 5;
    if (a->req[0x40] > 1 || (a->var[0] && a->req[0x40] != 1)) return 6;
    // (The numbers are not limited in size: a request may hold "no limit" values, and every Run request of step 3's
    // first gate run was refused while a size limit stood here (research R33). A number is a number to the game; only
    // the two addresses, +0x38 and +0x58, are replaced on the copy's side.)
    return 0;
}

// A message of this file's (from en_copy_msg). 1: it was one.
int en_act_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_ACT) return 0;
    const MAct *a = (const MAct *)m->d;
    uint64_t me = coop_ctr_me();
    int why = m->len != (int)sizeof *a ? 9 : act_msg_ok(a);
    if (why) {
        // (said once for each check and verb, up to 64 such pairs: which check, and the request's verb and flags)
        static _Atomic uint32_t said[64];
        uint32_t v = 0, v4c = 0;
        uint16_t fl = 0;
        if (why != 9) memcpy(&v, a->req + 0x28, 4), memcpy(&v4c, a->req + 0x4c, 4), memcpy(&fl, a->req + 0x50, 2);
        if (v == VERB_NONE) v = v4c;
        uint32_t key = (uint32_t)why << 16 | (v & 0xffff), z = 0;
        for (int i = 0; i < 64; i++) {
            uint32_t k = atomic_load(&said[i]);
            if (k == key + 1) break;
            if (!k && atomic_compare_exchange_strong(&said[i], &z, key + 1)) {
                rt_log("coop: en: act: a request from %016llx refused by check %d (1 slot or mode, 2 a text, 3 an unknown form '%.31s', 4 the slot or verb, 5 the flags, 6 the variation byte, 9 the length %d): verb %u, flags %04x, slot %u",
                       (unsigned long long)m->from, why, why >= 3 && why != 9 ? a->form : "", m->len, v, fl, why != 9 ? a->slot : 0);
                break;
            }
            z = 0;
        }
        return 1;
    }
    for (int i = 0; i < EN_N; i++) {
        // (the owner's word only: the game that runs the enemy)
        if (!en_tab[i].used || !enid_eq(en_tab[i].id, a->id) || en_tab[i].owner == me || en_tab[i].owner != m->from || en_tab[i].cell < 0) continue;
        int cell = en_tab[i].cell + 1, f = -1, fz = 0, have = -1;
        uint32_t fr = coop_sess_frame_no();
        for (int k = 0; k < ACTQ; k++) {
            int cc = atomic_load(&actq[k].cell);
            if (cc == cell && actq[k].slot == a->slot) have = k;
            // (free, or a queue whose copy has had no calc for 5 s: deleted or unloaded without a stop, as a Sub held in
            // Ride whose copy went is)
            else if (f < 0 && (!cc || (cc > 0 && cc <= EN_MAP_N && (int32_t)(fr - atomic_load(&en_map[cc - 1].frame)) > 300))) f = k, fz = cc;   // (signed: a calc thread may stamp a frame newer than fr)
        }
        if (have < 0 && (a->stop || f < 0)) return 1;
        int k = have >= 0 ? have : f, z = fz;
        if (have < 0 && !atomic_compare_exchange_strong(&actq[k].cell, &z, -1)) return 1;
        if (have < 0) {
            actq[k].slot = a->slot, actq[k].verb = 0, actq[k].enter = 0, actq[k].force = 0, actq[k].stop = 0, actq[k].said = 0, actq[k].have = 0, actq[k].form_have = 0;
            actq[k].sum_runs = actq[k].sum_ticks = actq[k].sum_calls = 0, actq[k].sum_frame = coop_sess_frame_no();
            atomic_store(&actq[k].in_w, 0), atomic_store(&actq[k].in_r, 0);
        }
        // (older than one put in already: "Main's repeats streamed". The times are the sender's own session clock
        // (coop_sess.c coop_sess_frame_ns), which another game's does not continue, two PCs' counters being apart, and
        // which steps back when 100 ms off its counter: in_ns starts again for another sender, and a request over 2 s
        // older is taken as a step of that clock, not as a late one; a late reliable one comes at most about 1 s after
        // its repeats, its resend's wait)
        if (have >= 0 && (actq[k].in_from != m->from || actq[k].in_ns - a->ns > 2000000000ll)) actq[k].in_ns = a->ns;
        if (have >= 0 && !a->stop && a->ns < actq[k].in_ns) {
            atomic_fetch_add(a->mode ? &n_stale_enter : &n_stale_other, 1);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 20) {
                uint32_t v = verb_of(a->req);
                rt_log("coop: en: act: a told %s of %016llx's slot %u (verb %u) let go of: %.1f ms older than one put in (so far %u enters and %u repeats let go of)",
                       a->mode ? "enter" : "repeat", (unsigned long long)a->id.a, a->slot, v, (double)(actq[k].in_ns - a->ns) / 1e6, atomic_load(&n_stale_enter), atomic_load(&n_stale_other));
            }
            return 1;
        }
        if (have < 0 || a->ns > actq[k].in_ns) actq[k].in_ns = a->ns;
        actq[k].in_from = m->from;
        uint32_t w = atomic_load(&actq[k].in_w);
        if (w - atomic_load(&actq[k].in_r) >= ACT_IN) w--;   // (full: the newest told takes the last place)
        ActIn *in = &actq[k].in[w % ACT_IN];
        in->ns = a->ns, in->taken = en_now(), in->mode = a->mode, in->stop = a->stop;
        memcpy(in->req, a->req, ACT_REQ), memcpy(in->var, a->var, sizeof a->var), memcpy(in->form, a->form, sizeof a->form);
        atomic_store(&actq[k].in_w, w + 1);
        actq[k].frame = coop_sess_frame_no();
        if (have < 0) atomic_store(&actq[k].cell, cell);
    }
    return 1;
}

// The character controller's move state and velocity. An action's own waits read them (QueryPhysicsCctIsPreLand: true
// when the move state is the ground's, type 0; in the air only when falling with ground close below; IsOnGround,
// IsFalling and the rest of that family likewise), and a copy's controller never changes them by itself, its body
// being static and its place written. The controller is [[comps+0x50]+0x20]+0x10; K = [controller+8]; the state
// machine [K+0x40] keeps three state objects from +0x38 (each its type at +8) and the current one's index at +0x50;
// the velocity is three floats at [K+0x18]+0xf8 (the getter main+0x298ce1c). 1: read (the index with 0x80).
int en_act_cct_read(uint64_t actor, uint8_t *idx, float vel[3]) {
    uint64_t ph = coop_rd_ptr(coop_actor_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
    uint64_t k = cct ? coop_rd_ptr(cct + 8) : 0, sm = k ? coop_rd_ptr(k + 0x40) : 0, vb = k ? coop_rd_ptr(k + 0x18) : 0;
    uint32_t i = 0;
    if (!sm || !vb || !coop_rd(sm + 0x50, &i, 4) || i > 2 || !coop_rd(vb + 0xf8, vel, 12)) return 0;
    *idx = (uint8_t)(0x80 | i);
    return 1;
}
// The controller's rotate type: how its step turns the body. The block R = [[cct+0xe0] + 0x18 if [cct+0xd8] >= 4,
// else + 0], the type at R+0x34, as the node OneShotPhysicsSetCharacterControllerUpdateRotateType writes it
// (main+0x255d54c; cct = [[[comps+0x50]+0x20]+0x10], main+0xc3c734) [read]. Its values are the names after
// "AlignForwarDirUnitY" in the data (main+0x3927538): 0 AlignForwarDirUnitY (the body kept upright), 1
// AlignForwarDirGivenY, 2 None, 3 Zero [read]. -1: not read.
static uint64_t cct_rot_block(uint64_t actor) {
    uint64_t ph = coop_rd_ptr(coop_actor_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
    uint32_t n = 0;
    uint64_t arr = cct && coop_rd(cct + 0xd8, &n, 4) ? coop_rd_ptr(cct + 0xe0) : 0;
    return arr ? coop_rd_ptr(arr + (n >= 4 ? 0x18 : 0)) : 0;
}
// (the log's: the rotate block's floats +0x30 to +0x5c, where the given up of AlignForwarDirGivenY is looked for)
int en_act_cct_rot_dump(uint64_t actor, char *out, int n) {
    uint64_t r = cct_rot_block(actor);
    float f[12];
    if (!r || !coop_rd(r + 0x30, f, sizeof f)) return snprintf(out, (size_t)n, "-");
    int o = 0;
    for (int i = 0; i < 12 && o < n - 16; i++) o += snprintf(out + o, (size_t)(n - o), "%s%.2f", i ? " " : "", f[i]);
    return o;
}
int en_act_cct_rot(uint64_t actor) {
    uint64_t r = cct_rot_block(actor);
    uint32_t t = 0;
    return r && coop_rd(r + 0x34, &t, 4) && t <= 3 ? (int)t : -1;
}
// A move state changed as the game changes it: the node OneShotPhysicsCctChangeMoveState (main+0x2553ef0) and the
// controller's own step (main+0x240440) both keep the state left at +0x54, call the left state object's leave (its
// vtable +0x30), clear its +0xc and its byte +0x10, and only then set the index at +0x50 [read]. A bare write of the
// index skipped all of it. (The step also marks a landing or a take-off at +0x58 and +0x59; the node does not, nor
// does this.)
static void cct_state_set(Cpu *c, uint64_t sm, uint32_t want) {
    uint32_t own = 0;
    if (!sm || want > 2 || !coop_rd(sm + 0x50, &own, 4) || own == want || own > 2) return;
    uint64_t old = coop_rd_ptr(sm + 0x38 + 8ull * own), leave = old ? coop_rd_ptr(coop_rd_ptr(old) + 0x30) : 0;
    coop_wr32(sm + 0x54, own);
    if (leave) {
        uint64_t x[31], sp = c->sp, pc = c->pc;
        memcpy(x, c->x, sizeof x);
        coop_guest_call(c, leave, old, 0, 0, 0);
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        uint8_t z8 = 0;
        coop_wr32(old + 0xc, 0);
        memcpy((void *)(uintptr_t)(old + 0x10), &z8, 1);
    }
    coop_wr32(sm + 0x50, want);
}
// The copy's controller given its owner's move state and velocity, before its action is asked for.
static void cct_write(Cpu *c, uint64_t actor, EnCell *m);
// (the same at a take-over, before the new owner's first step: coop_enemy_copy.c, "The take-over resumes the owner's step")
// (an owner's on the ground with a static body, 0x90 of EnState.cct: in the air here, so that it lands by itself:
// coop_enemy_copy.c, "A static body at a take-over")
void en_act_cct_put(Cpu *c, uint64_t actor, EnCell *m) {
    cct_write(c, actor, m);
    if ((m->show_cct & 0x93) != 0x90) return;
    uint64_t ph = coop_rd_ptr(coop_actor_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
    uint64_t k = cct ? coop_rd_ptr(cct + 8) : 0, sm = k ? coop_rd_ptr(k + 0x40) : 0;
    if (!sm) return;
    cct_state_set(c, sm, 1);
    static _Atomic int said;
    char nm[48];
    if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: act: %s %llx taken over on the ground with its owner's body static: in the air's state here until it lands by itself", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor);
}
// What a controller's ground is made of, for the record (coop_check.c): the move state, the contact D+0x20 and the main
// body's type (0 static). 0: no character controller read.
int en_act_ground_read(uint64_t actor, uint32_t out[3]) {
    uint64_t ph = coop_rd_ptr(coop_actor_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
    uint64_t k = cct ? coop_rd_ptr(cct + 8) : 0, sm = k ? coop_rd_ptr(k + 0x40) : 0, d = k ? coop_rd_ptr(k + 0x20) : 0, body = cc ? coop_rd_ptr(cc + 0x150) : 0;
    if (!sm || !d || !body || !coop_rd(sm + 0x50, &out[0], 4) || !coop_rd(d + 0x20, &out[1], 4)) return 0;
    out[2] = (uint32_t)coop_body_type(body);
    return 1;
}
// The owner's state is EnState.cct: bits 0 and 1 the move state, 0x80 stated, and its rotate type in bits 2 and 3 with
// 0x40 stated, 0x20 when its gravity (EnState.cgrav) was read and 0x10 when its main body is static (coop_enemy_copy.c,
// where the owner fills its state).
// A controller in Free (state 2: no gravity, the flyers' and the clingers' state) held to a wall or a ceiling with a
// rotate type other than the upright one is its enemy's cling (the tester's Like Like play, 2026-11-22: a wall Like Like
// hangs tilted in Free). Given Free alone, as a bare index, the take-over's first step turned the Like Like upright
// and pushed it out of the wall at vy 59.94, and it floated there in Free (session 20261122-202207, A's lines 5026 to
// 5045); a Horriblin taken over on its ceiling came off it the same way. So the owner's rotate type goes with the
// state, before it; an owner's Free without a stated rotate type (an older build) is not given at all, the cling or
// nothing. Whether the controller's move up direction (K vtable +0x50, set by +0x58) must go too is not known: it is
// logged at a take-over into Free (coop_enemy_copy.c cct_place).
static void cct_write(Cpu *c, uint64_t actor, EnCell *m) {
    if (!(m->show_cct & 0x80)) return;
    uint64_t ph = coop_rd_ptr(coop_actor_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
    uint64_t k = cct ? coop_rd_ptr(cct + 8) : 0, sm = k ? coop_rd_ptr(k + 0x40) : 0, vb = k ? coop_rd_ptr(k + 0x18) : 0;
    uint32_t own = 0, want = m->show_cct & 3;
    float ov[3] = {0};
    if (!sm || !vb || !coop_rd(sm + 0x50, &own, 4) || !coop_rd(vb + 0xf8, ov, 12) || want > 2) return;
    int rt_said = (m->show_cct & 0x40) != 0, rt_want = (m->show_cct >> 2) & 3, rt_own = en_act_cct_rot(actor);
    if (want == 2 && own != 2 && !rt_said) {   // (Free without its rotate type: nothing)
        static _Atomic int said_nr;
        if (atomic_fetch_add(&said_nr, 1) < 20) rt_log("coop: en: act: %llx's owner's controller is in Free with no rotate type stated: its move state (%u here) left as it is", (unsigned long long)actor, own);
        return;
    }
    if (rt_said && rt_own >= 0 && rt_own != rt_want) {
        uint64_t r = cct_rot_block(actor);
        uint32_t t = (uint32_t)rt_want;
        if (r) coop_wr32(r + 0x34, t);
    }
    // AlignForwarDirGivenY (1) keeps the body's up along the block's given up, three floats at R+0x50: in a hanging
    // Horriblin run here it is its body's up axis (0.19 -0.98 0.04 against its up axis 0.19 -0.98 0.04), and a game
    // that never ran it holds the default 0 1 0, so its first own step turned it upright off its ceiling (the cling
    // pass, build/survey-cling and -cling2, 2026-11-22). The copy is drawn with its owner's turn, so its own up axis
    // (the rotation's second column) is given; nothing more is stated.
    if (rt_said && rt_want == 1) {
        uint64_t r = cct_rot_block(actor);
        float rm[9];
        if (r && coop_rd(actor + COOP_ACTOR_ROT, rm, 36)) {
            float up[3] = {rm[1], rm[4], rm[7]}, n = sqrtf(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
            if (n > 0.5f && n < 1.5f) up[0] /= n, up[1] /= n, up[2] /= n, memcpy((void *)(uintptr_t)(r + 0x50), up, 12);
        }
    }
    if (own != want) {
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: act: %llx's controller is in move state %u (velocity %.2f %.2f %.2f, rotate type %d), its owner's in %u (%.2f %.2f %.2f, rotate type %d): given its owner's",
                                                    (unsigned long long)actor, own, ov[0], ov[1], ov[2], rt_own, want, m->show_cvel[0], m->show_cvel[1], m->show_cvel[2], rt_said ? rt_want : -1);
        cct_state_set(c, sm, want);
    }
    memcpy((void *)(uintptr_t)(vb + 0xf8), m->show_cvel, 12);
}
// A copy's components see its owner's move state (coop_spawn.c, at the entry of the actor job phase main+0x2f9910 that
// runs its components, and coop_enemy_copy.c at its calc's entry: the calc's write alone was undone before that phase, the
// copies' foot clock frozen in build/survey-foot5). The foot component [comps+0x468] (main+0x3291a0, called from that phase) makes FootStep and Footprint
// only while the controller's current state is not the air's (type 1): in the air it counts its time in the air (+0x9c)
// and returns before any step [read in Ghidra: the state [[K+0x40]+0x38 + 8 * index]+8 == 1, then a parameter's +0xc1].
// A copy's controller, its body static and its place written, stays in the air state between action asks, so the
// copies made none of either in the recorder's runs while their owners made 517 and 321 (PLAN.md, the Ice Lizalfos's
// ice trail; the foot line read +0x9c growing and +0xa8, the component's clock past that return, at 0 on every copy).
// The owner states its index every state (EnState.cct); the index alone is written, as cct_write writes it, the
// velocity being the action's.
static _Atomic int n_cct_phases, n_phase_any;   // (copies' writes asked, at the calc or the job phase; and the job phase's hook entries, any actor: the foot line gives both)
int en_act_cct_phases(void) { return atomic_load_explicit(&n_cct_phases, memory_order_relaxed); }
int en_act_cct_phase_any(void) { return atomic_load_explicit(&n_phase_any, memory_order_relaxed); }
void en_act_cct_phase_seen(void) { atomic_fetch_add_explicit(&n_phase_any, 1, memory_order_relaxed); }
void en_act_cct_phase(uint64_t actor) {
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return;
    atomic_fetch_add_explicit(&n_cct_phases, 1, memory_order_relaxed);
    if (!(m->show_cct & 0x80)) return;
    uint64_t ph = coop_rd_ptr(coop_actor_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
    uint64_t k = cct ? coop_rd_ptr(cct + 8) : 0, sm = k ? coop_rd_ptr(k + 0x40) : 0;
    uint32_t own = 0, want = m->show_cct & 3;
    if (!sm || want > 2 || !coop_rd(sm + 0x50, &own, 4) || own == want) return;
    memcpy((void *)(uintptr_t)(sm + 0x50), &want, 4);
    static _Atomic uint32_t n;
    uint32_t i = atomic_fetch_add(&n, 1);
    if (i < 20 || (i & 4095) == 0) rt_log("coop: en: act: the copy %llx's controller in move state %u at its job phase or calc, its owner's %u: given its owner's (%u so far)", (unsigned long long)actor, own, want, i + 1);
}
// More of what a copy's foot component reads, at the entry of its job phase main+0x2f9910 (coop_spawn.c), as its
// owner's game has it [read: main+0x3291a0]:
// - the landing: FootStep_Land plays when the machine's byte +0x58 is set (the query QueryPhysicsCctIsTriggerOnGround
//   reads the same byte, main+0x298f76c) after more than 4.5 of its air time (+0x9c). A copy's controller never sets it,
//   its move state being written. So it is set for the one job phase in which the owner's stated state goes from the
//   air's (1) to the ground's (0), and cleared at the next [inferred: a one-frame landing flag, from its two readers;
//   its writer was not found]. In the Bokoblin move tour (build/moves-bokoblin1) owners made 13 FootStep_Land, their
//   copies none.
// - its speed: GrassTrackLoop starts while the actor's level speed (actor +0x320 and +0x328) is over a threshold and
//   stops under it. A copy is placed, its body static, so the place's own change per second is written there, as the
//   stand-ins' and arrow copies' velocity is (coop_enemy_hit.c, coop_players.c). The tour's owners made GrassTrackLoop
//   from that call 10 times, their copies none.
static struct { uint64_t actor; uint32_t gen; uint8_t want, land; float pos[3]; uint64_t ns; } jp[EN_MAP_N];
static _Atomic uint32_t n_land, n_vel;
void en_act_job_phase(uint64_t actor) {
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return;
    int cell = en_cell(m);
    uint32_t agen = atomic_load_explicit(&m->gen, memory_order_relaxed);   // (by generation too: an actor made at a freed one's address takes its cell)
    if (jp[cell].actor != actor || jp[cell].gen != agen) memset(&jp[cell], 0, sizeof jp[cell]), jp[cell].actor = actor, jp[cell].gen = agen, jp[cell].want = 0xff;
    uint64_t ph = coop_rd_ptr(coop_actor_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
    uint64_t k = cct ? coop_rd_ptr(cct + 8) : 0, sm = k ? coop_rd_ptr(k + 0x40) : 0;
    uint32_t six = 0;   // (the copy's own live machine: its index read and in range before its +0x58 is written)
    if (sm && (m->show_cct & 0x80) && coop_rd(sm + 0x50, &six, 4) && six <= 2) {
        uint8_t want = m->show_cct & 3, on = jp[cell].want == 1 && want == 0;
        if (on || jp[cell].land) {
            memcpy((void *)(uintptr_t)(sm + 0x58), &on, 1);
            jp[cell].land = on;
            if (on) {
                uint32_t i = atomic_fetch_add_explicit(&n_land, 1, memory_order_relaxed);
                if (i < 10 || (i & 1023) == 0) rt_log("coop: en: act: the copy %llx landed with its owner: its controller's ground trigger set for a frame (%u so far)", (unsigned long long)actor, i + 1);
            }
        }
        jp[cell].want = want;
    }
    float p[3];
    uint64_t now = en_now();
    if (!coop_rd(actor + COOP_ACTOR_POS, p, 12)) return;
    if (jp[cell].ns && now > jp[cell].ns && now - jp[cell].ns < 200000000ull) {
        float dt = (float)(now - jp[cell].ns) / 1e9f, v[3];
        for (int j = 0; j < 3; j++) v[j] = (p[j] - jp[cell].pos[j]) / dt;
        if (isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]) && v[0] * v[0] + v[1] * v[1] + v[2] * v[2] < 900.f) {
            memcpy((void *)(uintptr_t)(actor + 0x320), v, 12);
            uint32_t i = atomic_fetch_add_explicit(&n_vel, 1, memory_order_relaxed);
            if (i < 3 || (i & 0xffff) == 0) rt_log("coop: en: act: a copy's actor velocity written from its place (%u so far)", i + 1);
        }
    }
    memcpy(jp[cell].pos, p, 12), jp[cell].ns = now;
}

// ---- The form key on a copy ------------------------------------------------------------------------------------------
// The setter keeps the pointer it is given the address of, for as long as the form is set (main+0x88d524 stores
// *key at scheduler +0xba0). So each text is kept here once, in a table the mod never frees, with a cell holding its
// pointer; the setter is given that cell's address. The texts are the known keys (form_known), so the table never fills.
#define FORM_N 64
static char form_txt[FORM_N][32];
static uint64_t form_cell[FORM_N];
static _Atomic int form_n;
static atomic_flag form_lock = ATOMIC_FLAG_INIT;
static uint64_t form_keep(const char *t) {
    int n = atomic_load_explicit(&form_n, memory_order_acquire);
    for (int i = 0; i < n; i++) if (!strcmp(form_txt[i], t)) return (uint64_t)(uintptr_t)&form_cell[i];
    uint64_t r = 0;
    while (atomic_flag_test_and_set_explicit(&form_lock, memory_order_acquire)) {}
    n = atomic_load(&form_n);
    for (int i = 0; i < n && !r; i++) if (!strcmp(form_txt[i], t)) r = (uint64_t)(uintptr_t)&form_cell[i];
    if (!r && n < FORM_N) {
        strncpy(form_txt[n], t, sizeof form_txt[n] - 1);
        form_cell[n] = (uint64_t)(uintptr_t)form_txt[n];
        r = (uint64_t)(uintptr_t)&form_cell[n];
        atomic_store_explicit(&form_n, n + 1, memory_order_release);
    }
    atomic_flag_clear_explicit(&form_lock, memory_order_release);
    return r;
}
// The copy given its owner's form, as the game's own nodes give one (research R29 3.1; the calls read in Ghidra):
// OneShotBSAChangeForm sets the key (main+0x88d524 with force 0), then that form's attribute sets (main+0xd141fc),
// then clears BSA+0x24 bit 0x4000; OneShotBSAResetForm (main+0x2502b40), only while that bit is clear, sets the default
// key (force 1), the default attribute sets (main+0x88d794) and sets the bit. Called outside the action mark, before
// the copy's requests of the frame, so a root with the form's prefix is found. ChangeForm's own body (main+0xd1417c,
// no function in Ghidra) is taken from R29's reading.
static void form_set(Cpu *c, uint64_t actor, uint64_t bsa, const char *want) {
    char was[32];
    form_of(bsa, was);
    if (!strcmp(was, want)) return;
    uint32_t f24 = 0;
    coop_rd(bsa + 0x24, &f24, 4);
    if (!*want) {
        uint64_t def = coop_rd_ptr(MOD_MAIN_BASE + FORM_DEFAULT_KEY);
        char dt[32];
        read_text(def ? coop_rd_ptr(def) : 0, dt, sizeof dt);
        if (strcmp(dt, "cReservedDefaultFormChangeKey")) {
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 3) rt_log("coop: en: act: the default form key is not where it was read (main+%#x gives '%s'): the copy's form is left", FORM_DEFAULT_KEY, dt);
            return;
        }
        if (f24 & 0x4000) return;   // (the game's reset does nothing then either)
        coop_guest_call(c, MOD_MAIN_BASE + FN_FORM_SET, bsa + 0x1a88, def, 1, 0);
        coop_guest_call(c, MOD_MAIN_BASE + FN_FORM_DEFAULT, bsa, 0, 0, 0);
        __atomic_fetch_or((uint32_t *)(uintptr_t)(bsa + 0x24), 0x4000u, __ATOMIC_SEQ_CST);
    } else {
        uint64_t key = form_keep(want);
        if (!key) return;
        coop_guest_call(c, MOD_MAIN_BASE + FN_FORM_SET, bsa + 0x1a88, key, 0, 0);
        coop_guest_call(c, MOD_MAIN_BASE + FN_FORM_ATTRS, bsa, key, 0, 0);
        __atomic_fetch_and((uint32_t *)(uintptr_t)(bsa + 0x24), ~0x4000u, __ATOMIC_SEQ_CST);
    }
    char now_[32];
    form_of(bsa, now_);
    if (atomic_fetch_add(&n_form, 1) < 40) rt_log("coop: en: act: the copy %llx is given its owner's form '%s' (it was '%s'; now '%s')", (unsigned long long)actor, want, was, now_);
}
// The same for an enemy taken over (coop_enemy_copy.c, "The form and the senses at a take-over").
void en_form_give(Cpu *c, uint64_t actor, const char *want) {
    uint64_t bsa = en_bsa(actor);
    if (bsa) form_set(c, actor, bsa, want);
}

// A request of the game's own empty fill of slots 1 to 4 (the scheduler's fallback, main+0x46f020..0x46f0b0): verb 0
// None, +0x24 4, +0x28 0x11c, no vectors (NaN), +0x34 0x12, no variation, flags 0; or Main's leave: Wait (40) with
// +0x24 2.
static void stop_req(uint8_t *req, uint32_t slot) {
    uint32_t nan = 0x7fc00000u, kind = slot ? 4 : 2, none = VERB_NONE, d = 0x12, w = slot ? 0 : VERB_WAIT;
    memset(req, 0, 0x60);
    memcpy(req, &nan, 4), memcpy(req + 0xc, &nan, 4), memcpy(req + 0x18, &nan, 4), memcpy(req + 0x24, &kind, 4), memcpy(req + 0x28, &none, 4);
    memcpy(req + 0x2c, &nan, 4), memcpy(req + 0x30, &nan, 4), memcpy(req + 0x34, &d, 4), memcpy(req + 0x48, &slot, 4), memcpy(req + 0x4c, &w, 4);
}

// One slot's call on the copy. Returns the call's answer.
static uint64_t act_call(Cpu *c, uint64_t actor, uint64_t bsa, int k, int stop, uint32_t frame) {
    static __thread _Alignas(16) uint8_t req[0x60];
    static __thread _Alignas(16) char var[ACT_SLOTS][32];
    uint32_t s = actq[k].slot;
    uint64_t sl = coop_rd_ptr(bsa + 0x1f0 + 8ull * s), ctrl = sl ? coop_rd_ptr(sl + 0x70) : 0, ip = ctrl ? coop_rd_ptr(ctrl + 0x20) : 0;
    uint64_t mode;
    if (stop) {   // Main: Wait, once, with the force (the root the copy was in is left); slots 1 to 4: None, as the game's fill
        stop_req(req, s);
        mode = s ? 0 : 1;
    } else {
        memset(req, 0, sizeof req);
        memcpy(req, actq[k].req, ACT_REQ);
        if (actq[k].var[0]) {
            uint64_t vp = (uint64_t)(uintptr_t)var[s];
            memcpy(var[s], actq[k].var, sizeof var[s]), memcpy(req + 0x38, &vp, 8), req[0x40] = 1;
        } else memset(req + 0x38, 0, 8), req[0x40] = 0;
        // (an interrupt runs as a plain request of its verb: no teardown, no status 1; the force restart only on the call
        // of a request just taken, as the owner's node asks it once at its enter and refreshes without it)
        uint16_t fl;
        memcpy(&fl, req + 0x50, 2);
        fl = (uint16_t)((fl & ~0x101u) | (actq[k].force ? (fl & 0x100u) : 0u));   // (no interrupt bit; force on the first call only; the rest as asked)
        memcpy(req + 0x50, &fl, 2);
        mode = actq[k].enter;
        actq[k].enter = 0, actq[k].force = 0;
    }
    int32_t root0 = -1, root1 = -1;
    uint32_t s7c0 = 0, s7c1 = 0, s780 = 0, s781 = 0, q0 = 0, q1 = 0;
    uint64_t inst = ip ? coop_rd_ptr(ip) : 0;
    if (ctrl) coop_rd(ctrl + 0x19c, &root0, 4);
    if (sl) coop_rd(sl + 0x7c, &s7c0, 4), coop_rd(sl + 0x78, &s780, 4);
    if (inst) coop_rd(inst + 0x90, &q0, 4);
    tl_act_ticks = tl_act_runs = tl_act_other = tl_act_refused = 0, tl_act_lr = 0, tl_act_node_vt = 0;
    uint32_t v = stop ? (s ? 0 : VERB_WAIT) : actq[k].verb;
    tl_act_verb = v;
    tl_act_actor = actor;
    uint64_t ret = coop_guest_call(c, MOD_MAIN_BASE + FN_ACT, bsa, (uint64_t)(uintptr_t)req, mode, 0);
    tl_act_actor = 0;
    if (ctrl) coop_rd(ctrl + 0x19c, &root1, 4);
    if (sl) coop_rd(sl + 0x7c, &s7c1, 4), coop_rd(sl + 0x78, &s781, 4);
    if (inst) coop_rd(inst + 0x90, &q1, 4);
    if (s < 5 && (mode || stop || !actq[k].said)) atomic_fetch_add_explicit(&n_slot_made[s], 1, memory_order_relaxed);
    if (mode || stop || !actq[k].said || (uint32_t)ret) {
        if (atomic_fetch_add(&n_made, 1) < 120) rt_log("coop: en: act: the copy %llx's slot %u is asked for %s verb %u, mode %u: the call answered %u, the slot's root %d -> %d; slot +0x7c %x -> %x, +0x78 %u -> %u, queue %u -> %u; under the call: the slot's graph run %u times, %u node ticks, %u other entries turned away (last main+%#llx from main+%#llx), %u engine calls refused", (unsigned long long)actor, s, stop ? (s ? "None, leaving" : "Wait, leaving") : "its owner's", v, (unsigned)mode, (unsigned)ret, root0, root1, s7c0, s7c1, s780, s781, q0, q1, tl_act_runs, tl_act_ticks, tl_act_other, (unsigned long long)(tl_act_lr >> 32), (unsigned long long)(tl_act_lr & 0xffffffffu), tl_act_refused);
        actq[k].said = 1;
    }
    actq[k].sum_runs += tl_act_runs, actq[k].sum_ticks += tl_act_ticks, actq[k].sum_calls++;
    if (frame - actq[k].sum_frame >= 60) {
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: act: the copy %llx's slot %u in verb %u: %u calls, its graph run %u times, %u node ticks in the last second", (unsigned long long)actor, s, actq[k].verb, actq[k].sum_calls, actq[k].sum_runs, actq[k].sum_ticks);
        actq[k].sum_runs = actq[k].sum_ticks = actq[k].sum_calls = 0, actq[k].sum_frame = frame;
    }
    return ret;
}

// The copy's pre-calc: its owner's requests asked of its own slots. 1 while the copy's Main slot runs an action (the
// caller then leaves the arm replay and the held effects to the action's own nodes).
int en_act_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    int cell = en_cell(m) + 1, ks[ACT_SLOTS], any = 0;
    for (int s = 0; s < ACT_SLOTS; s++) ks[s] = -1;
    for (int i = 0; i < ACTQ; i++)
        if (atomic_load_explicit(&actq[i].cell, memory_order_relaxed) == cell && actq[i].slot < ACT_SLOTS && ks[actq[i].slot] < 0) ks[actq[i].slot] = i, any = 1;
    if (!any) return 0;
    uint64_t bsa = en_bsa(actor);
    uint32_t frame = coop_sess_frame_no();
    int fk = -1;   // the queue whose last taken request carries the newest form
    {   // What was told and is due: this game shows the owner at the request's time (or it waited a second).
        int16_t ei = atomic_load(&m->en);
        int id = ei >= 0 && en_tab[ei].used ? en_peer_id(en_tab[ei].owner) : 0;
        int64_t T = en_shot_T_of(id);
        uint64_t now = en_now();
        for (int s = 0; s < ACT_SLOTS; s++) {
            int k = ks[s];
            if (k < 0) continue;
            for (uint32_t r = atomic_load(&actq[k].in_r); r != atomic_load(&actq[k].in_w); atomic_store(&actq[k].in_r, ++r)) {
                const ActIn *in = &actq[k].in[r % ACT_IN];
                if (T && T < in->ns && now - in->taken < 1000000000ull) break;
                int reform = actq[k].have && strncmp(actq[k].form, in->form, sizeof in->form);   // (a change of form: an enter, whatever the mode)
                memcpy(actq[k].form, in->form, sizeof in->form), actq[k].form_ns = in->ns, actq[k].form_have = 1;
                if (in->stop) { actq[k].stop = 1; continue; }
                uint32_t v = verb_of(in->req);
                uint16_t fl;
                memcpy(&fl, in->req + 0x50, 2);
                // (a request after a stop enters too: the owner's enter after its stop goes reliable while its repeats go
                // latest-only, so a late enter can be let go of as older than a repeat put in before it, and a repeat of
                // the same verb, variation and form would then only clear the stop and leave the copy in the old root)
                if (in->mode || actq[k].stop || v != actq[k].verb || reform || (actq[k].have && strncmp(actq[k].var, in->var, sizeof in->var))) actq[k].enter = 1;
                if (fl & 0x100) actq[k].force = 1;
                memcpy(actq[k].req, in->req, ACT_REQ), memcpy(actq[k].var, in->var, sizeof in->var);
                actq[k].verb = v, actq[k].stop = 0, actq[k].have = 1;
            }
            if (actq[k].form_have && (fk < 0 || actq[k].form_ns > actq[fk].form_ns)) fk = k;
        }
    }
    // Only once the copy has left its warm-up and its Main slot has its controller and its instance (R22 Q6).
    uint64_t slot0 = bsa ? coop_rd_ptr(bsa + 0x1f0) : 0, ctrl0 = slot0 ? coop_rd_ptr(slot0 + 0x70) : 0, ip0 = ctrl0 ? coop_rd_ptr(ctrl0 + 0x20) : 0;
    int ready = atomic_load_explicit(&m->warm, memory_order_relaxed) && ip0 && coop_rd_ptr(ip0);
    if (ready && fk >= 0) form_set(c, actor, bsa, actq[fk].form);   // (the form first: it names the root the requests find)
    int run = 0, wrote = 0;
    for (int s = 0; s < ACT_SLOTS; s++) {   // Main first, then the others, as the owner's update asks them
        int k = ks[s];
        if (k < 0) continue;
        // Main is told every frame its action sequence runs, so half a second without a word means its owner's calls
        // stopped. Slots 1 to 4 are told once at a state's enter and leave: the copy keeps their request until told
        // otherwise, and asks it again each frame with mode 0, since a slot's graph ticks only under its own request
        // call (research R29 1.5).
        int stop = actq[k].stop || (!s && frame - actq[k].frame > 30);
        if (!actq[k].have && !stop) continue;   // (told, none due yet)
        if (!ready || !coop_rd_ptr(bsa + 0x1f0 + 8ull * (uint64_t)s)) {   // (not yet, or the copy has no such slot)
            if (stop || (s && ready)) atomic_store(&actq[k].cell, 0);
            continue;
        }
        if (!wrote) cct_write(c, actor, m), wrote = 1;
        act_call(c, actor, bsa, k, stop, frame);
        if (stop) atomic_store(&actq[k].cell, 0);
        else if (!s) run = 1;
    }
    if (run && coop_debug()) {   // (record: the SensorHit component's armed bits right after the action ran, when any is set)
        uint64_t ac = coop_rd_ptr(coop_actor_comps(actor) + 0x428);
        uint8_t b[8] = {0};
        static _Atomic int said;
        if (ac && coop_rd(ac + 0x20, b, 8) && (b[0] || b[1]) && atomic_fetch_add(&said, 1) % 30 == 0) {
            float p[3] = {0}, lp[3] = {0};
            uint64_t link = coop_player_actor();
            coop_rd(actor + COOP_ACTOR_POS, p, 12);
            if (link) coop_rd(link + COOP_ACTOR_POS, lp, 12);
            rt_log("coop: en: act: the copy %llx after its action: armed now %02x, last frame %02x, flags %02x, layer %02x, +0x24 %02x %02x, tg-off %02x%02x; it is at %.2f %.2f %.2f, this Link at %.2f %.2f %.2f", (unsigned long long)actor, b[0], b[1], b[2], b[3], b[4], b[5], b[7], b[6], p[0], p[1], p[2], lp[0], lp[1], lp[2]);
        }
    }
    return run;
}

// A cell's queues let go of (cell + 1): its copy thinks again, or the cell starts for another actor (coop_enemy.c
// map_touch), whose calc must not get the old actor's held requests.
void en_act_forget(int cell) {
    for (int i = 0; i < ACTQ; i++) if (atomic_load_explicit(&actq[i].cell, memory_order_relaxed) == cell) atomic_store(&actq[i].cell, 0);
}

// A cell taken for a new actor (coop_enemy.c en_cell_fresh), before its state is stored: this file's per-actor state starts again.
void en_act_cell_fresh(EnCell *m) {
    en_act_forget(en_cell(m) + 1);   // (none of an earlier actor's requests)
    m->act_told = 0;
}

// A copy that thinks again (taken over, or its own): its queues are let go of, and each of its slots 1 to 4 that holds
// a started request other than None is asked None, as the game's own fill does. Its utility, starting from its
// default case, would never run the leave that asks it (R29 4.3: a Sub left in Ride keeps the lower body split). In
// the game that now runs it each such None is told to the copies elsewhere too, as that slot's stop (en_act_owner
// tells a None on slots 1 to 4 only after a told request, so the slot is marked told first), since their queues still
// hold the old owner's request. The other told marks are cleared, so the next request of each slot is told as an
// enter. From en_copy_precalc, on the actor's thread.
void en_act_leave(Cpu *c, uint64_t actor, EnCell *m) {
    int cell = en_cell(m) + 1;
    en_act_forget(cell);
    m->act_told = 0;
    uint64_t bsa = en_bsa(actor);
    static __thread _Alignas(16) uint8_t req[0x60];
    for (uint32_t s = 1; bsa && s < ACT_SLOTS; s++) {
        uint64_t sl = coop_rd_ptr(bsa + 0x1f0 + 8ull * s);
        uint8_t held[0x50];
        uint32_t f7c = 0;
        if (!sl || !coop_rd(sl, held, sizeof held) || !coop_rd(sl + 0x7c, &f7c, 4) || !(f7c & 1)) continue;
        uint32_t v = verb_of(held);
        if (!v) continue;
        stop_req(req, s);
        m->act_told |= (uint8_t)(1u << s), m->act_verb[s] = ~0u;   // (so the owner's entry tells this None as the slot's stop)
        uint64_t r = coop_guest_call(c, MOD_MAIN_BASE + FN_ACT, bsa, (uint64_t)(uintptr_t)req, 0, 0);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: act: %llx thinks again: its slot %u, in verb %u, is asked None (the call answered %u)", (unsigned long long)actor, s, v, (unsigned)r);
    }
}

// A node of a copy's action that the copy does not run itself (the category, 0: it runs). The table is the audit's
// (research R19): every node class of the enemies' graphs that acts outward, read to where it ends, and listed here
// when that is an act the sync carries from the owner or one that belongs to one game only. The categories: 1 a shot
// or a Shooter's state, 2 a drop, a throw, a pick-up, 3 death and life, 4 an actor made, deleted or put to sleep, 5 a
// grab, a lift, a ride, a sweep-out, a knock-back, 6 game data and events, 7 a message or a noise for other actors,
// 8 a chemical switch, 9 the game balance's attack turns, 10 what the sync holds another way (weather, form,
// territory, a teleport, a jump of its own). The node's tick main+0x1920 takes the node and returns nothing; a leaf
// turned away with its result set to success leaves its parent a finished child, which is not the half-run tick of
// B.37 (a parent ticked with a child never made). All of these classes are leaves (Execute and OneShot nodes).
static const struct { uint32_t vt; uint8_t cat; } deny_tab[] = {
#include "coop_enemy_act_deny.inc"
};
static int deny_cat(uint64_t vt) {
    if (vt < MOD_MAIN_BASE) return 0;
    uint64_t off = vt - MOD_MAIN_BASE;
    int lo = 0, hi = (int)(sizeof deny_tab / sizeof deny_tab[0]) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (deny_tab[mid].vt == off) return deny_tab[mid].cat;
        if (deny_tab[mid].vt < off) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

// The prototype's log: each node class a copy's action ticks, once, by its vtable (the node table of the research
// names it), with the verb the copy was in. Returns whether the node's tick is turned away.
static _Atomic uint64_t seen_vt[512];
int en_act_tick_seen(uint64_t node) {
    uint64_t vt = node > 0x10000 ? coop_rd_ptr(node) : 0;
    if (!vt) return 0;
    int deny = deny_cat(vt), isnew = 0;
    tl_act_node_vt = vt;
    if (deny) {
        uint32_t fl = 0;
        if (coop_rd(node + 0x18, &fl, 4)) { fl = (fl & 0x3fffffffu) | 0x80000000u; memcpy((void *)(uintptr_t)(node + 0x18), &fl, 4); }
    }
    for (int i = 0; i < 512; i++) {
        uint64_t have = atomic_load_explicit(&seen_vt[i], memory_order_relaxed);
        if (have == vt) break;
        if (!have) {
            if (!atomic_compare_exchange_strong(&seen_vt[i], &have, vt)) { if (have == vt) break; continue; }
            isnew = 1;
            break;
        }
    }
    if (isnew) {
        uint16_t idx = 0;
        coop_rd(node + 0x1c, &idx, 2);
        rt_log("coop: en: act: a copy in verb %u ticks a node of class vtable main+%#llx (node index %u)%s", tl_act_verb, (unsigned long long)(vt - MOD_MAIN_BASE), idx, deny ? ": turned away, left as succeeded" : "");
        if (deny) rt_log("coop: en: act: (denied category %d)", deny);
    }
    return deny != 0;
}

// ---- Refusals at the engine functions an action ends in (PLAN.md step 2; docs/coop/facts/enemies.md 4.1) -------------
// What a copy's action would do to the shared world passes through a few engine functions: a create, an equipment
// create, a drop, a throw, a remove, a pick-up, a lifter's throw, a Shooter's prepare, shoot and sleep, a death
// request, a drop made without a death, a kill flag, a noise. The owner's game does each of these and the sync carries
// its result (a noise is carried by nothing: it is heard where it is made). So while the mod's call of a copy's action
// runs (tl_act_actor set), each is skipped, whichever node made the call, with the answer the game itself gives when
// it does nothing, chosen so that every caller an action reaches carries on (facts 4.1 says why for each). The deny
// list above is a second net: a refusal here logs the function, where it was called from and the last node class the
// action ticked, so a class missing from the list is found.
//
// Where the function names the actor it is about, the refusal is for the marked copy only (SYNC-006: were another
// actor's calc ever run inside the copy's action, its calls are its own): the equipment user's entries ([x0+0x18],
// the holder) and the pick-up (x1, the picker). The others are refused under the mark alone. A death request is among
// them on purpose: an action's own requests are about other actors too (the held weapon, a lifted actor, bullets),
// and each is an act of the owner's game.
//
// The mod's own replays on a copy (equipment create, draw and put away, the throw, the shots and sleeps) run in
// en_copy_precalc before the action is asked for, outside the mark, and are never refused here.
//
// A refusal sets the answer in x0 and the hook returns 1, which makes the entry return at once with the guest seeing
// x0 as the function's return; a void function's x0 is left as it is.
static _Atomic uint64_t refuse_seen[512];   // (function << 32 | where it was called from), each logged once

static const char *refuse_name(uint64_t off) {
    switch (off) {
    case 0x599670: return "the actor create";
    case 0xaf100c: return "the equipment create";
    case 0xc4961c: return "the static equipment create";
    case 0x4f59ec: return "the equipment mode 0 (drop where it is)";
    case 0x1b738e4: return "the drop record";
    case 0x1b73be4: return "the throw record";
    case 0x1b70a04: return "the remove of a held thing";
    case 0x1d71dfc: return "the pick-up";
    case 0x1ba796c: return "the lifter's throw";
    case 0x1bf8df4: return "the Shooter's prepare";
    case 0x1bfbaa4: case 0x1bf8f74: case 0x1bfbb28: return "a Shooter's shoot";
    case 0x1bfa698: case 0x1bfa4e0: case 0x1bfa87c: return "a Shooter's sleep";
    case COOP_REQUEST_DEATH: return "the death request (by actor)";
    case 0x1b4b738: return "the death request";
    case 0x1b55b48: return "the drop now";
    case 0x1b55bb4: return "the drop reserve";
    case 0x195321c: return "placementSetDead";
    case 0x2ab6dcc: return "the game data Bool64 setter";
    case 0x1f40d34: return "a noise producer";
    case 0x4cac5c: return "the noise and terror producer";
    default: return NULL;
    }
}

// A call of one of those functions (off, main-relative), at its entry. 1: refused, the answer set; 0: it runs.
int en_act_refuse(Cpu *c, uint64_t off) {
    uint64_t me = tl_act_actor;
    if (!me) return 0;
    const char *what = refuse_name(off);
    if (!what) return 0;
    uint64_t about = 0;   // the actor the call names, where it names one
    switch (off) {
    case 0x4f59ec:   // (component, slot, mode): 0 is a drop; modes 1 and 2 draw and put away, the copy's own body
        // A draw or put-away of OneShotEquipmentUserRequestChangeState (its call returns to main+0x25260ac) is refused
        // too: the copy makes its owner's by the stated word (coop_enemy_copy.c en_copy_precalc, B.11), which its own
        // Drawn and Sheathed actions, making theirs only on a graph tick that sees the clip's one-frame trigger, missed
        // or made up to a second late (the seventh survey's Guard_Middle). The node uses nothing the call answers (after
        // it, only a put-away of slot 3 goes on to more of its own). Other callers' draws, part of something else, run.
        if ((uint32_t)c->x[2] != 0) {
            if (c->x[30] - MOD_MAIN_BASE != 0x25260ac) return 0;
            what = "OneShotEquipmentUserRequestChangeState's draw or put-away";
        }
        /* fall through */
    case 0xaf100c: case 0x1b738e4: case 0x1b73be4: case 0x1b70a04: about = coop_rd_ptr(c->x[0] + 0x18); break;   // the equipment user's holder
    case 0x1d71dfc: about = c->x[1]; break;   // the picker
    default: break;
    }
    int refuse = !about || about == me;
    uint64_t lr = c->x[30] - MOD_MAIN_BASE, key = off << 32 | (lr & 0xffffffffu), have;
    int isnew = 0;
    for (int i = 0; i < 512; i++) {
        have = atomic_load_explicit(&refuse_seen[i], memory_order_relaxed);
        if (have == key) break;
        if (!have) {
            if (!atomic_compare_exchange_strong(&refuse_seen[i], &have, key)) { if (have == key) break; continue; }
            isnew = 1;
            break;
        }
    }
    if (isnew) {
        char an[48] = "";
        // (a death request by actor names its actor in x0: said, as the census reads a refused one that nothing carries,
        // and a copy's request is often about another actor (build/moves-sp2, a Guard Bokoblin copy's in verb 114 from
        // main+0x196305c, its actor not known))
        char dn[48] = "";
        if (off == COOP_REQUEST_DEATH && c->x[0] > 0x10000) snprintf(dn, sizeof dn, "%s", c->x[0] == me ? "itself" : coop_actor_name(c->x[0], an, sizeof an));
        if (refuse) rt_log("coop: en: act: the copy %llx in verb %u: %s main+%#llx refused, from main+%#llx (last node ticked: class vtable main+%#llx)%s%s%s", (unsigned long long)me, tl_act_verb, what, (unsigned long long)off, (unsigned long long)lr, (unsigned long long)(tl_act_node_vt ? tl_act_node_vt - MOD_MAIN_BASE : 0),
                           dn[0] ? "; it names " : "", dn, dn[0] && c->x[0] != me ? " (another actor)" : "");
        else rt_log("coop: en: act: the copy %llx in verb %u: %s main+%#llx from main+%#llx is about another actor, %llx %s: let through", (unsigned long long)me, tl_act_verb, what, (unsigned long long)off, (unsigned long long)lr, (unsigned long long)about, about > 0x10000 ? coop_actor_name(about, an, sizeof an) : "-");
    }
    if (!refuse) return 0;
    tl_act_refused++;
    switch (off) {
    case 0x599670: {   // the game's "manager closed" answer: 0, error code 1 to the caller's out pointer ([sp+8] at the entry), the handle cell untouched
        uint64_t ep = coop_rd_ptr(c->sp + 8);
        uint32_t was;
        if (ep > 0x10000 && coop_rd(ep, &was, 4)) { uint32_t one = 1; memcpy((void *)(uintptr_t)ep, &one, 4); }
        c->x[0] = 0;
        break;
    }
    case 0xaf100c: case 0xc4961c: c->x[0] = 0; break;     // no equipment made: every node caller ignores it
    case 0x1d71dfc: case 0x1ba796c: c->x[0] = 1; break;   // picked, thrown: the node succeeds, as on the owner
    case 0x1bf8df4: c->x[0] = 0xffffffffull; break;       // no record (the 32-bit -1, zero-extended)
    case 0x1bfbaa4: case 0x1bf8f74: case 0x1bfbb28: c->x[0] = 0; break;   // no prepared record shot
    case 0x1bfa698: case 0x1bfa4e0: case 0x1bfa87c: c->x[0] = 0; break;   // nothing put to sleep
    case COOP_REQUEST_DEATH: case 0x1b4b738: c->x[0] = 1; break;   // "started": the copy's death comes from its owner's
    case 0x1b55bb4: case 0x2ab6dcc: c->x[0] = 0; break;
    default: break;   // void: the drop and throw records, the remove, mode 0, the drop now, placementSetDead, the noises
    }
    return 1;
}

// ---- An ambush appears beside this game's own Link only (the tester's play of 2026-11-22, 18:09) ---------------------
// The enemies a game's auto placement makes near its player (the NearEnemy sequences: a desert Lizalfos, a Yiga, a
// Chuchu, an Octorok; research enemy/gaps G6 2.1, 2.2) pick their target in their own AI: NearCreatableEnemy.nearcreate
// takes the first perceived actor of player affinity 6 into target slot 0 (QueryPerceptionMakePerceiveDataList,
// QueryPerceptionFilterAffinity, OneShotTargetSetInfoFromPerceiveData), and NearCreatableEnemy_SpringOutPrepare asks
// QueryCalcAppearPos (calc main+0x25f0c1c) for a place around that target's last place (its BasePos, node+0x68) before
// it warps there [read: the graphs, the calc's decompile]. In the play, game A's ambush Lizalfos took B's stand-in for
// its target: A made it 1.6 m from the stand-in and 8 m from A's own Link, and it stayed buried under the stand-in for
// 166 s while B's copy of it stood in B's own Link (research notes, coverage\play-1809-ambush-read.md). Single-player
// has one ambush per player; here each game's spawner made its own as well. So an appear place whose base stands on
// another player's stand-in (within 2 m, and 4 m or more from this game's own Link) is refused, for an enemy made at run
// time only (the director's ambush; a placed hidden enemy springs at either player as before): the calc's outputs are
// set as its own "no place" path sets them (the base and rotation outputs to their defaults, the found flag 0, the
// index -1) and the calc is not run. Only this node: the enemies' targeting otherwise is left as it is. What the
// ambusher does with no place is its own graph's (it waits and asks again; ExecuteSpringOutEnemyDelete may delete it)
// [guess: not run yet].
int en_appear_hook(Cpu *c) {
    uint64_t node = c->x[0], bp = coop_rd_ptr(node + 0x68) & ~3ull;
    {   // (an ambush made at run time only, the director's: a placed hidden enemy, an Octorok, a buried Chuchu or Stal,
        // a sand Lizalfos of the map, still springs out at either player, as only the game that runs it decides. The
        // node's actor is [[[node+8]+8]+0x1f8], the calc's own getter main+0xb58158 [read]; a run-time enemy is one
        // with no placement hash and a world spawn key, EnCell.rt, coop_enemy.c)
        uint64_t n8 = coop_rd_ptr(node + 8), n88 = n8 ? coop_rd_ptr(n8 + 8) : 0, actor = n88 ? coop_rd_ptr(n88 + 0x1f8) : 0;
        EnCell *m = actor ? en_cell_of(actor) : NULL;
        if (!m || !m->rt) return 0;
    }
    float base[3], me_p[3], sp[3];
    uint64_t me = coop_player_actor(), st[8];
    if (!bp || !coop_rd(bp, base, 12) || !me || !coop_rd(me + COOP_ACTOR_POS, me_p, 12)) return 0;
    float dme = hypotf(base[0] - me_p[0], base[2] - me_p[2]);
    if (dme < 4.0f) return 0;
    int n = coop_players_all(st, 8), hit = -1;
    for (int i = 0; i < n && hit < 0; i++)
        if (coop_rd(st[i] + COOP_ACTOR_POS, sp, 12) && hypotf(base[0] - sp[0], base[2] - sp[2]) < 2.0f && fabsf(base[1] - sp[1]) < 3.0f) hit = i;
    if (hit < 0) return 0;
    // (the calc's "no place" outputs, as its own early return writes them [read: main+0x25f0c1c])
    uint64_t def = coop_rd_ptr(MOD_MAIN_BASE + 0x395dab0);   // (the default vector the calc gives its place output)
    coop_guest_call(c, MOD_MAIN_BASE + 0xaece30, node + 0x90, def, 0, 0);
    const uint32_t one = 0x3f800000u, zero = 0;
    uint32_t *w = (uint32_t *)(uintptr_t)(node + 0x20);   // (its rotation output: identity, as the early return writes it)
    w[0] = one, w[1] = zero, w[2] = zero, w[3] = zero, w[4] = one, w[5] = zero, w[6] = zero, w[7] = zero, w[8] = one;
    coop_guest_call(c, MOD_MAIN_BASE + 0xaecd98, node + 0xa0, 0, 0, 0);
    coop_guest_call(c, MOD_MAIN_BASE + 0xb5239c, node + 0xa8, (uint64_t)(int64_t)-1, 0, 0);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 20)
        rt_log("coop: en: ambush: an appear place on another player's stand-in (base %.1f %.1f %.1f, %.1f m from this Link) refused: an ambush appears beside its own game's Link only (node %llx)",
               base[0], base[1], base[2], dme, (unsigned long long)node);
    return 1;
}

// The action hook of en_copy_hook: while a copy runs its owner's action (tl_act_actor), its calls are counted and
// judged here; an enemy this game runs has its test's request rewrite told. -1: not answered here, the copy hook goes on.
int en_act_hook(Cpu *c, uint64_t off) {
    if (tl_act_actor) {   // a copy runs its owner's action (B.38): this one call tree goes through the switch, whole
        if (en_act_refuse(c, off)) return 1;
        if (off == 0x1920) {   // a node of the copy's action (its actor, [[[node+8]+8]+0x1f8], the marked one): counted, denied by class
            uint64_t ctrl = coop_rd_ptr(coop_rd_ptr(c->x[0] + 8) + 8);
            if (ctrl && coop_rd_ptr(ctrl + 0x1f8) == tl_act_actor) { tl_act_ticks++; return en_act_tick_seen(c->x[0]); }
            // (another actor's node under the mark, were one calc ever run inside another's: not the copy's, judged below)
        }
        if (off == 0x50ad74 && coop_rd_ptr(c->x[0] + 0x18) == tl_act_actor) return 0;
        if (off == 0x50b404 && c->x[30] - MOD_MAIN_BASE == 0x50afe4 && coop_rd_ptr(c->x[0] + 0x1f8) == tl_act_actor) { tl_act_runs++; return 0; }
        if (off == 0x50b404 || off == 0x50ad74 || off == 0x2beb80 || off == 0x44ff30 || off == 0x42e0c8) tl_act_other++, tl_act_lr = (c->x[30] - MOD_MAIN_BASE) | off << 32;
        if (off == FN_PLAY && coop_rd_ptr(c->x[0]) == tl_act_actor) {
            // A play asked by a node of the copy's action (the request's actor at +0): the copy's slots play what its
            // owner states (slots_apply), so this one is answered "played" and not made (B.41).
            c->x[0] = 1;
            return 1;
        }
    } else if (off == 0x50ad74) {   // (of an enemy this game runs: the test's rewrite of its own request, then told)
        en_test_verb_req(c), en_act_owner(c);
    }
    return -1;
}
