// Co-op: a copy runs the action its owner is in (docs/coop/enemy-sync.md B.38, B.41; research R22). On by default for
// the Bokoblins of act_default with every verb (PLAN.md step 5), off for every other enemy; TOTK_COOP_EN_ACT=0 turns it
// off, TOTK_COOP_EN_ACT=1 on for every enemy (act_mode). Which actions: TOTK_COOP_EN_ACT_VERBS, a list of action verbs
// or `all` (unset: every verb for act_default's names, else 131 JumpAttack and 145 OrderAttack, a Chuchu's attack; 108
// Appear, a Yiga's); for which enemies: TOTK_COOP_EN_ACT_FAMILY, a list of actor name prefixes (unset: act_default's
// names, or every enemy with TOTK_COOP_EN_ACT=1).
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
// play asked by a node of the action is answered "played" without being made (TOTK_COOP_EN_ACT_PLAYS=1 lets them
// through). (3) Time: a request is made when this game shows its owner at the request's time, as a shot is.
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

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

void coop_lock_wait(PlatMutex *m);   // coop_spawn.c

#define FN_ACT 0x50ad74
#define FN_FORM_SET 0x88d524     // (scheduler, &key, force): the form key set, the brain verbs' containers picked again
#define FN_FORM_ATTRS 0xd141fc   // (BSA, &key): that form's action-verb and brain-verb attribute sets
#define FN_FORM_DEFAULT 0x88d794 // (BSA): the default attribute sets
#define FORM_DEFAULT_KEY 0x395db80   // a pointer to the cell that holds `cReservedDefaultFormChangeKey` (OneShotBSAResetForm's argument)
#define ACT_REQ 0x58   // the request without the asking node's pointer
#define VERB_NONE 0x11c
#define VERB_WAIT 40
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
__thread uint32_t tl_act_ticks, tl_act_runs, tl_act_other;   // under one call: node ticks, the slot's graph run, other runner entries turned away
__thread uint64_t tl_act_lr;      // the last of those others: its entry << 32 | where it was called from
__thread uint32_t tl_act_plays;   // plays asked by the action's nodes and not made (counted over the copy's life of the thread)
static __thread uint64_t tl_act_node_vt;   // the class (vtable) of the last node the action ticked (named in a refusal's log)
extern __thread uint32_t tl_act_refused;
static _Atomic int n_told, n_made, n_refused_msg, n_form;

// The layer's mode: 0 off (TOTK_COOP_EN_ACT=0); 1 the default, on for the enemies of act_default only; 2 on for every
// enemy (TOTK_COOP_EN_ACT=1, as the step 2 to 4 runs had it). TOTK_COOP_EN_ACT_FAMILY, when set, names the enemies in
// modes 1 and 2 alike. Every game of a session must have the same: the owner decides what is told, and the copy's game
// decides by its own setting which of the mod's replays it leaves to the action.
static int act_mode(void) {
    static int mode = -1;
    if (mode < 0) {   // ("off", "false" and "no" are off too, as a player may write them in totk.ini)
        const char *e = cfg_get("TOTK_COOP_EN_ACT");
        mode = !e || !*e ? 1 : *e == '0' || !strcasecmp(e, "off") || !strcasecmp(e, "false") || !strcasecmp(e, "no") ? 0 : *e == '1' ? 2 : 1;
    }
    return mode;
}
int en_act_on(void) { return act_mode() != 0; }
static int family_listed(const char *name);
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
// Whether the owner tells verb v of an enemy of this name. TOTK_COOP_EN_ACT_VERBS, a list or `all`, holds for every
// enemy; unset, an enemy of act_default is told every verb and any other 131 JumpAttack, 145 OrderAttack and 108 Appear
// (the step 2 default), so TOTK_COOP_EN_ACT=1 alone never tells a Bokoblin less than the default does.
static int verb_listed(uint32_t v, const char *name) {
    static uint32_t list[64];
    static int n = -1, all, set;
    if (n < 0) {
        const char *e = cfg_get("TOTK_COOP_EN_ACT_VERBS");
        int k = 0;
        set = e && *e;
        all = set && !strcmp(e, "all");
        for (const char *p = set ? e : "131,145,108"; !all && p && *p && k < 64; p = strchr(p, ','), p = p ? p + 1 : NULL) list[k++] = (uint32_t)strtoul(p, NULL, 0);
        n = k;
    }
    if (all || (!set && act_default(name))) return v < VERB_NONE;
    for (int i = 0; i < n; i++) if (list[i] == v) return 1;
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
// Whether an enemy of this actor name is one whose copies run its action: TOTK_COOP_EN_ACT_FAMILY's name prefixes when
// set; else every enemy in mode 2 and act_default's in mode 1. A name it lets in that is not one of act_default's
// keeps every replay of the mod's (en_act_replaces): that is how PLAN.md step 6 runs a family's actions before its
// replays come out (tools/coop/step6_run.ps1).
static int family_n = -1;   // the number of TOTK_COOP_EN_ACT_FAMILY's prefixes (0 unset), once read
static int family_listed(const char *name) {
    static char buf[256];
    static const char *pre[16];
    int n = family_n;
    if (n < 0) {
        const char *e = cfg_get("TOTK_COOP_EN_ACT_FAMILY");
        int k = 0;
        if (e && *e) {
            strncpy(buf, e, sizeof buf - 1);
            for (char *q = buf; q && *q && k < 16;) { pre[k++] = q; q = strchr(q, ','); if (q) *q++ = 0; }
        }
        family_n = n = k;
    }
    if (!n) return act_mode() == 2 || act_default(name);
    for (int i = 0; i < n; i++) if (!strncmp(name, pre[i], strlen(pre[i]))) return 1;
    return 0;
}
// Whether a replay of the mod's is left out for this copy because its copies run their owner's actions (PLAN.md step
// 5): the layer on, the copy's name one of act_default's and one this game's layer runs (family_listed), and the
// replay's letter not in TOTK_COOP_EN_KEEP, which puts a replay back for a test. The letters: `a` the node-armed attack
// queue (B.35a, coop_enemy_arm.c en_arm_precalc), `f` the effects started by key and the held effects (B.17a, B.23a,
// coop_enemy_fx.c en_fx_precalc), `s` a slot's visible byte (B.34) and `d` the draw and put-away (B.11), both in
// coop_enemy_copy.c en_copy_precalc. Only for
// act_default's names: an enemy let in by TOTK_COOP_EN_ACT_FAMILY or TOTK_COOP_EN_ACT=1 keeps its replays, which carry
// what its graphs do and its actions may not (step 6). Why each is left out, from research R19's node table (F01 and
// F10 rows, shared modules included): `a` and `f`, those graphs have no node such a replay carries (no arm node, no
// emit by key, no held emit); `s`, they have no EquipmentUserRequestSetVisible node, and what else writes the byte,
// the draw and the put-away, which the draw replay makes since the seventh survey and the copy's own Drawn and Sheathed
// actions made before (their OneShotEquipmentUserRequestChangeState,
// facts/enemies.md 10.1); `d`, that node made the draw and put-away call itself on the copy. Since the seventh survey
// `d` is read only under TOTK_COOP_EN_TEST_SKIP=w: the node's draws and put-aways on a copy are refused (en_act_refuse)
// and the replay makes them, as the node missed them (coop_enemy_copy.c en_copy_precalc says why). The replay's caller
// logs each one it drops, so a run shows whether the gate changed anything.
// Whether the layer runs this copy's owner's actions (on, and its name one this game's layer runs). Under
// TOTK_COOP_EN_TEST_SKIP=w its own Drawn and Sheathed actions then draw and put away, and the draw replay is not made.
int en_act_runs(uint64_t actor) {
    if (!en_act_on()) return 0;
    char nm[48];
    coop_actor_name(actor, nm, sizeof nm);
    return family_listed(nm);
}
int en_act_replaces(uint64_t actor, char what) {
    static const char *keep;
    static int read;
    if (!read) keep = cfg_get("TOTK_COOP_EN_KEEP"), read = 1;
    if (!en_act_on() || (keep && strchr(keep, what))) return 0;
    char nm[48];
    coop_actor_name(actor, nm, sizeof nm);
    return act_default(nm) && family_listed(nm);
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
// Whether a play asked by a node of a copy's action is made (default: no, the copy's slots are its owner's).
int en_act_plays(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_ACT_PLAYS"); on = e && *e == '1'; }
    return on;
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
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return (h ^ 0xff) * 16777619u;   // (an end mark: "ab" + "" is not "a" + "b")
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

// ---- Main's repeats streamed (TOTK_COOP_EN_ACT_STREAM, on by default) ----------------------------------------------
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
uint64_t en_state_key(Enid id);   // coop_enemy_copy.c: the latest-only key of an enemy's messages
static int act_stream_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_ACT_STREAM"); on = !(e && *e == '0'); }
    return on;
}
int en_act_msg(const CoopCtrMsg *m);
static _Atomic uint32_t n_stale_enter, n_stale_other;   // (told requests let go of as older than one put in: en_act_msg)
// The copy's game at phase 0, under en_lock (coop_enemy_copy.c pass 2): its owner's newest repeat on Main, if not put.
void en_act_stream_copy(int cell, Enid id, uint64_t owner_inc, int owner_peer) {
    static int64_t put_ns[4096];
    static CoopCtrMsg m;   // (phase 0 only)
    MActL l;
    uint64_t age = 0;
    if (cell < 0 || cell >= 4096 || !en_act_on()) return;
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
int en_act_tick_seen(uint64_t node);
void en_act_owner(Cpu *c) {
    if (!en_act_on()) return;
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
    int listed = family_listed(coop_actor_name(actor, an, sizeof an)) && verb_listed(v, an) && !(slot && !v);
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
        uint32_t h = fnv_txt(2166136261u, an) | 1, z = 0;
        for (int i = 0; i < 64; i++) {
            uint32_t k = atomic_load(&named[i]);
            if (k == h) break;
            if (!k && atomic_compare_exchange_strong(&named[i], &z, h)) {
                // (which setting let it in, and whether the copies' game leaves the replays of step 5 to the actions
                // or keeps them: tools/coop/step6_run.ps1 reads both)
                rt_log("coop: en: act: the first action of a %s is told to its copies (the layer %s; %s)", an,
                       family_n > 0 ? "on for TOTK_COOP_EN_ACT_FAMILY's names" : act_mode() == 2 ? "on with TOTK_COOP_EN_ACT=1" : "on by default",
                       act_default(an) ? "the replays step 5 took out stay out" : "its replays kept");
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
    { void en_foreign_scan(const char *what, const uint8_t *p, int n, int skip); en_foreign_scan("an action request", a.req, ACT_REQ, 0x38); }   // coop_enemy_shot.c
    memset(a.req + 0x38, 0, 8);
    a.mode = (uint8_t)(c->x[2] & 1), a.stop = !listed, a.slot = (uint8_t)slot, a.intr = (uint8_t)(listed && intr), a.ns = (int64_t)coop_sess_frame_ns();
    memcpy(a.form, form, sizeof a.form);
    if (listed && req[0x40] == 1) {
        uint64_t vp;
        memcpy(&vp, req + 0x38, 8);
        read_text(vp, a.var, sizeof a.var);
    }
    a.req[0x40] = a.var[0] ? 1 : 0;   // (the valid byte as the copy uses it: a variation sent or none)
    uint32_t key = fnv_txt(fnv_txt(2166136261u, a.var), a.form);
    int changed = listed && (!told || v != m->act_verb[slot] || key != m->act_key[slot]);
    if (changed) a.mode = 1;
    coop_lock_wait(&en_lock);
    int16_t ei = atomic_load(&m->en);
    if (ei >= 0 && en_tab[ei].used) {
        a.id = en_tab[ei].id;
        if (act_stream_on() && slot == 0 && told && !changed && !a.stop && !a.mode) {   // (a repeat: latest-only, "Main's repeats streamed")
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
                int cell = (int)(m - en_map);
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
                }
            }
        } else
            en_send_all(ENM_ACT, &a, sizeof a);
        if (changed || a.stop) {
            uint64_t sl = coop_rd_ptr(bsa + 0x1f0 + 8ull * slot), ct = sl ? coop_rd_ptr(sl + 0x70) : 0, ipo = ct ? coop_rd_ptr(ct + 0x20) : 0, ino = ipo ? coop_rd_ptr(ipo) : 0;
            int32_t rt = -1;
            uint32_t f7c = 0, qn = 0;
            if (ct) coop_rd(ct + 0x19c, &rt, 4), coop_rd(sl + 0x7c, &f7c, 4);
            if (ino) coop_rd(ino + 0x90, &qn, 4);
            int coop_enemy_log_all(uint64_t key);   // coop_enemy.c (TOTK_COOP_EN_LOG_KEY: every line of one enemy)
            if (coop_enemy_log_all(en_tab[ei].id.a) || atomic_fetch_add(&n_told, 1) < 80) rt_log("coop: en: act: %s %016llx (run here) %s slot %u%s verb %u%s%s%s%s, mode %u: told to its copies (its slot before the call: root %d, +0x7c %x, queue %u; asked from main+%#llx)", en_tab[ei].name, (unsigned long long)en_tab[ei].id.a, a.stop ? "leaves the action of" : "asks", slot, a.intr ? " (an interrupt, told as a forced request)" : "", v, a.var[0] ? " variation " : "", a.var, a.form[0] ? " form " : "", a.form, a.mode, rt, f7c, qn, (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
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
        atomic_fetch_add(&n_refused_msg, 1);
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
    uint64_t ph = coop_rd_ptr(en_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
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
static void put32(uint64_t a, uint32_t v) { memcpy((void *)(uintptr_t)a, &v, 4); }
static uint64_t cct_rot_block(uint64_t actor) {
    uint64_t ph = coop_rd_ptr(en_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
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
    put32(sm + 0x54, own);
    if (leave) {
        uint64_t x[31], sp = c->sp, pc = c->pc;
        memcpy(x, c->x, sizeof x);
        coop_guest_call(c, leave, old, 0, 0, 0);
        memcpy(c->x, x, sizeof x), c->sp = sp, c->pc = pc;
        uint8_t z8 = 0;
        put32(old + 0xc, 0);
        memcpy((void *)(uintptr_t)(old + 0x10), &z8, 1);
    }
    put32(sm + 0x50, want);
}
// The copy's controller given its owner's move state and velocity, before its action is asked for.
static void cct_write(Cpu *c, uint64_t actor, EnCell *m);
// (the same at a take-over, before the new owner's first step: coop_enemy_copy.c, "The take-over resumes the owner's step")
// (an owner's on the ground with a static body, 0x90 of EnState.cct: in the air here, so that it lands by itself:
// coop_enemy_copy.c, "A static body at a take-over")
void en_act_cct_put(Cpu *c, uint64_t actor, EnCell *m) {
    cct_write(c, actor, m);
    if ((m->show_cct & 0x93) != 0x90) return;
    uint64_t ph = coop_rd_ptr(en_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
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
    int coop_enemy_body_type(uint64_t body);   // coop_enemy_copy.c
    uint64_t ph = coop_rd_ptr(en_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
    uint64_t k = cct ? coop_rd_ptr(cct + 8) : 0, sm = k ? coop_rd_ptr(k + 0x40) : 0, d = k ? coop_rd_ptr(k + 0x20) : 0, body = cc ? coop_rd_ptr(cc + 0x150) : 0;
    if (!sm || !d || !body || !coop_rd(sm + 0x50, &out[0], 4) || !coop_rd(d + 0x20, &out[1], 4)) return 0;
    out[2] = (uint32_t)coop_enemy_body_type(body);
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
    uint64_t ph = coop_rd_ptr(en_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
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
        if (r) put32(r + 0x34, t);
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
// velocity being the action's. TOTK_COOP_EN_TEST_SKIP=F: not written.
static _Atomic int n_cct_phases, n_phase_any;   // (copies' writes asked, at the calc or the job phase; and the job phase's hook entries, any actor: the foot line gives both)
int en_act_cct_phases(void) { return atomic_load_explicit(&n_cct_phases, memory_order_relaxed); }
int en_act_cct_phase_any(void) { return atomic_load_explicit(&n_phase_any, memory_order_relaxed); }
void en_act_cct_phase_seen(void) { atomic_fetch_add_explicit(&n_phase_any, 1, memory_order_relaxed); }
void en_act_cct_phase(uint64_t actor) {
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return;
    atomic_fetch_add_explicit(&n_cct_phases, 1, memory_order_relaxed);
    if (!(m->show_cct & 0x80) || en_test_skip('F')) return;
    uint64_t ph = coop_rd_ptr(en_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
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
// TOTK_COOP_EN_TEST_SKIP=F: neither (with the move state).
static struct { uint64_t actor; uint32_t gen; uint8_t want, land; float pos[3]; uint64_t ns; } jp[4096];
static _Atomic uint32_t n_land, n_vel;
void en_act_job_phase(uint64_t actor) {
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY || en_test_skip('F')) return;
    int cell = (int)(m - en_map) & 4095;
    uint32_t agen = atomic_load_explicit(&m->gen, memory_order_relaxed);   // (by generation too: an actor made at a freed one's address takes its cell)
    if (jp[cell].actor != actor || jp[cell].gen != agen) memset(&jp[cell], 0, sizeof jp[cell]), jp[cell].actor = actor, jp[cell].gen = agen, jp[cell].want = 0xff;
    uint64_t ph = coop_rd_ptr(en_comps(actor) + 0x50), cc = ph ? coop_rd_ptr(ph + 0x20) : 0, cct = cc ? coop_rd_ptr(cc + 0x10) : 0;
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
    // (the copy's key, for TOTK_COOP_EN_LOG_KEY: that one enemy's lines are not capped, coop_enemy.c coop_enemy_log_all)
    int coop_enemy_key(uint64_t actor, uint64_t *a, uint32_t *b), coop_enemy_log_all(uint64_t key);
    uint64_t ka = 0;
    uint32_t kb = 0;
    int all = coop_enemy_key(actor, &ka, &kb) && coop_enemy_log_all(ka);
    if (mode || stop || !actq[k].said || (uint32_t)ret) {
        if (all || atomic_fetch_add(&n_made, 1) < 120) rt_log("coop: en: act: the copy %llx's slot %u is asked for %s verb %u, mode %u: the call answered %u, the slot's root %d -> %d; slot +0x7c %x -> %x, +0x78 %u -> %u, queue %u -> %u; under the call: the slot's graph run %u times, %u node ticks, %u other entries turned away (last main+%#llx from main+%#llx), %u engine calls refused", (unsigned long long)actor, s, stop ? (s ? "None, leaving" : "Wait, leaving") : "its owner's", v, (unsigned)mode, (unsigned)ret, root0, root1, s7c0, s7c1, s780, s781, q0, q1, tl_act_runs, tl_act_ticks, tl_act_other, (unsigned long long)(tl_act_lr >> 32), (unsigned long long)(tl_act_lr & 0xffffffffu), tl_act_refused);
        actq[k].said = 1;
    }
    actq[k].sum_runs += tl_act_runs, actq[k].sum_ticks += tl_act_ticks, actq[k].sum_calls++;
    if (frame - actq[k].sum_frame >= 60) {
        static _Atomic int said;
        if (all || atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: act: the copy %llx's slot %u in verb %u: %u calls, its graph run %u times, %u node ticks in the last second", (unsigned long long)actor, s, actq[k].verb, actq[k].sum_calls, actq[k].sum_runs, actq[k].sum_ticks);
        actq[k].sum_runs = actq[k].sum_ticks = actq[k].sum_calls = 0, actq[k].sum_frame = frame;
    }
    return ret;
}

// The copy's pre-calc: its owner's requests asked of its own slots. 1 while the copy's Main slot runs an action (the
// caller then leaves the arm replay and the held effects to the action's own nodes).
int en_act_precalc(Cpu *c, uint64_t actor, EnCell *m) {
    if (!en_act_on()) return 0;
    int cell = (int)(m - en_map) + 1, ks[ACT_SLOTS], any = 0;
    for (int s = 0; s < ACT_SLOTS; s++) ks[s] = -1;
    for (int i = 0; i < ACTQ; i++)
        if (atomic_load_explicit(&actq[i].cell, memory_order_relaxed) == cell && actq[i].slot < ACT_SLOTS && ks[actq[i].slot] < 0) ks[actq[i].slot] = i, any = 1;
    if (!any) return 0;
    uint64_t bsa = en_bsa(actor);
    uint32_t frame = coop_sess_frame_no();
    int fk = -1;   // the queue whose last taken request carries the newest form
    {   // What was told and is due: this game shows the owner at the request's time (or it waited a second).
        int64_t en_shot_T_of(int id);   // coop_enemy_shot.c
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
        uint64_t ac = coop_rd_ptr(en_comps(actor) + 0x428);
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

// ---- TOTK_COOP_TEST_VERB=<from s>,<to s>,<period ms>,<hold ms>,<prefix>,<verb>[,<slot>] (a test, the enemy survey's
// forced moves, tools/coop/survey.ps1 -Cases). From world second <from> to <to>, every <period>, each enemy this
// game runs whose name begins with <prefix> and stands within 40 m of this game's Link is asked for action verb <verb>
// (a number, 0x.. or decimal; build/re/enemy/verbs/action_verbs_ids.tsv: RushAttack 0x85, Eat 0x27, JumpToCeiling 0x10)
// on slot <slot> (0 Main, the default) with the game's own call, main+0x50ad74(BSA, request, mode), from its pre-calc,
// as the action layer asks a copy for its owner's requests (en_act_precalc): the first call of each period with mode 1
// and the force bit (flags bit 8), then each frame for <hold> ms with mode 0, so the scheduler's own request does not
// take the slot back at once [guess: that ours, made in the pre-calc, comes before the scheduler's of the frame]. The
// request is the game's own fill's shape (stop_req: the vectors NaN, +0x24 2 for Main and 4 for the others, +0x28 None,
// +0x34 0x12), with the verb at +0x4c: no aim is given, so the action takes the target its brain has. None of the
// existing settings chooses what an enemy does; this one does, for the survey's cases that a plain fight leaves to the
// scheduler (a Lynel's charge, a Like Like's swallow, a Horriblin's jump to the ceiling). Only the enemy's own game
// asks it (a copy's requests are its owner's). Logged: each first call, its answer and the slot's root before and after.
// The ask is no request of its own: the game's own request on that slot is rewritten to the verb (en_test_verb_req, at
// the entry of main+0x50ad74). A request of ours made at the calc's entry never stood: the calc's pre-part clears the
// slot's "asked this frame" bit after it (main+0x41c090..0x41c134), and the scheduler's request of that frame replaced
// it; the call answers only 0, 2 and 3, never 1 [read: research enemy/gaps R67 1; seen: the survey gate's talus-throw
// and molduga-bomb, where each answer 0 was followed by the enemy's own punches and turns]. The calc entry only marks
// the period (en_test_verb).
// With ",both" after the slot, every rewrite in the hold sets the forced verb at +0x28 as well as +0x4c, and flag bit 8:
// a Lynel's HornAttack branch asks verb 185 each frame and the effective-verb rule reads +0x28 first (facts/enemies.md
// 3.3), so a rewrite of +0x4c alone, once, was replaced the next frame and the forced RushAttack played HornAttack
// [read: research enemy/moves Lynel.md, "Correction, 2026-11-21"; seen: build/survey-force3 lynel-charge].
static struct { _Atomic uint64_t actor; int64_t next_us, hold_us; _Atomic int first; int step; int rise; int64_t rise_us; } tv[16];
// (rise: a hidden enemy asked to come out first, the lead's choice of 2026-11-26 for the Octorok tour. At a move-tour
// step's first request, when the enemy's own request is Hide (105) and the step's verb is not Appear, Appear (108) is asked
// with the force in its place (rise 1); once the slot has held Appear with its action started and then let it go, or held
// it 1.5 s, the next request asks the step's verb with the force (rise 2) and the hold runs 2 s from there. A player sees
// an Octorok rise, then attack: build/night-moves/Octarock, where 194 and 148 forced on a hiding Octorok held with no clip.
// The step's window opens at the step's verb's hold ("started late"), never at the Appear, so Appear's clips are not counted
// as the step's)
#define VERB_HIDE 105u
#define VERB_APPEAR 108u
static _Atomic uint32_t tv_verb, tv_slot, tv_both;
// TOTK_COOP_TEST_MOVES=<from s>,<period ms>,<hold ms>,<prefix>,<id>[@<slot>][|<id>[@<slot>]...] (the move tour, PLAN.md
// "The move tour"; the list from tools/coop_move_list.py, tools/coop/survey.ps1 -Moves): TOTK_COOP_TEST_VERB's ask, with
// its verb and slot stepped through the list, one each period from <from>, once round, each held at +0x28 and +0x4c
// (",both"). This Link's life is kept at its value at the first ask (TOTK_COOP_TEST_KEEP_LIFE=0 leaves it), so an attack
// does not end the tour. Each step's verb is logged when its first rewrite takes, and the count of the steps that took.
#define MOVES_N 96
// An entry: an action verb on a slot, or (mv_seq) an action sequence: record mv_slot of brain verb mv_verb's scheduler
// container, which has mv_count records in the data (tools/coop_move_list.py "s<verb>:<index>:<count>").
static uint32_t mv_verb[MOVES_N], mv_slot[MOVES_N], mv_count[MOVES_N];
static uint8_t mv_seq[MOVES_N];
static int mv_n;
static char mv_prefix[64];   // (the tour's prefix, for moves_target_alive)
static _Atomic int mv_step = -1, mv_took, mv_started;
static _Atomic uint32_t tv_kept, tv_reasked;   // (a hold's later requests: the verb kept without the force; asked again, the verb dropped)
static int moves_parse(double *from_s, double *period_ms, double *hold_ms, char *prefix) {
    const char *v = cfg_get("TOTK_COOP_TEST_MOVES");
    char list[1024] = "";
    if (!v || sscanf(v, "%lf,%lf,%lf,%63[^,],%1023s", from_s, period_ms, hold_ms, prefix, list) != 5 || *period_ms < 500) {
        if (v) rt_log("coop: test: moves: TOTK_COOP_TEST_MOVES=%s is not <from>,<period ms>,<hold ms>,<prefix>,<id>[@<slot>]|...: off", v);
        return 0;
    }
    for (char *t = strtok(list, "|"); t && mv_n < MOVES_N; t = strtok(NULL, "|")) {
        if (t[0] == 's') {   // (an action sequence: s<brain verb>:<index>:<count>)
            unsigned v = 0, ix = 0, cn = 0;
            if (sscanf(t + 1, "%u:%u:%u", &v, &ix, &cn) == 3 && v < 0x3a && ix < cn) mv_seq[mv_n] = 1, mv_verb[mv_n] = v, mv_slot[mv_n] = ix, mv_count[mv_n] = cn, mv_n++;
            continue;
        }
        char *at = strchr(t, '@');
        mv_verb[mv_n] = (uint32_t)strtoul(t, NULL, 0), mv_slot[mv_n] = at ? (uint32_t)strtoul(at + 1, NULL, 0) : 0, mv_seq[mv_n] = 0;
        if (mv_slot[mv_n] <= 4 && mv_verb[mv_n] && mv_verb[mv_n] < 0x11c) mv_n++;
    }
    snprintf(mv_prefix, sizeof mv_prefix, "%s", prefix);
    rt_log("coop: test: moves: %d moves from %.1f s, one every %.0f ms held %.0f ms, %s* this game runs within 40 m of its Link", mv_n, *from_s, *period_ms, *hold_ms, prefix);
    return mv_n > 0;
}
// The step of the tour at world time now (-1 before it, mv_n after it): its verb and slot become the ask's.
static _Atomic int64_t mv_step_us = -1;    // when the step began (world us)
static _Atomic int mv_seq_asked, mv_seq_open;   // the enemies a sequence step was asked of, and those not yet ended
#define SEQ_CAP_US 30000000                  // a sequence step's longest (an air battle's rise, flight and rain)
static void moves_seq_disarm(void);   // (a step's arm of the scheduler's pick, let go at the next step)
// A step's outcome in this game, from the enemies of the tour this game runs (reset as each step begins). A step is
// performed when the move played, not when it was accepted: a verb held on its slot with its action started (+0x4c,
// +0x7c bit 0) for PERF_US of world time on end, or a sequence whose graph ran (main+0x1a2f168 status 0) that long or
// said success. A slot that held the verb for 2 frames was counted "started" before, and the tester saw no attack in
// those runs (the re-tour of 2026-11-25). A move that ends by itself sooner counts as not performed: no bit of the
// slot's is known to tell its own end from a preemption (facts/enemies.md 3.3 reads +0x7c bits 0 to 2 only).
// A verb step is held past its period until it is performed, its ask made again each 3 s, up to VERB_CAP_US; a game
// that runs no enemy of the tour (a copy's game) steps on its period, since the step does nothing there.
#define PERF_US 500000
#define VERB_CAP_US 10000000
#define BOTH_WAIT_US 15000000   // (both games' steps waiting this long, neither running the enemy: the step ends)
static _Atomic int st_ran, st_took, st_perf, st_quick, st_seq_asked, st_seq_status = -1;
static _Atomic int64_t st_held_us;   // (a verb step: the longest the verb was held; a sequence: the longest it ran)
static _Atomic int st_wait;   // (the step: its enemy was in a reaction when it was to be asked; 2 while it is now)
static _Atomic int st_wait_life, st_wait_rag, st_wait_b;   // (what it was, for the step's line)
static _Atomic int st_cut_b = -1, st_cut_life, st_cut_rag;   // (a sequence that ended before it was performed: what then)
static _Atomic uint64_t st_cut_rec;
static _Atomic int st_reask;
static _Atomic int st_nostart_n = -1, st_nostart_have;   // (a sequence whose container here is not the list's: its count and this enemy's)
// (a sequence left running for another record: how long it ran, by which record and index, and the tour's arm then)
static _Atomic int st_pre, st_pre_ix;
static _Atomic uint64_t st_pre_rec;
static _Atomic int64_t st_pre_ran_us;
static _Atomic uint32_t st_pre_until, st_pre_fr;   // (a sequence cut by a reaction, to be asked once more: its step held for it)
static void moves_step_said(int k, int64_t age) {   // (the step's outcome line, which survey.ps1 reads from both games)
    char what[48];
    if (mv_seq[k]) snprintf(what, sizeof what, "seq %u of brain verb %u", mv_slot[k], mv_verb[k]);
    else snprintf(what, sizeof what, "verb %u on slot %u", mv_verb[k], mv_slot[k]);
    double held = atomic_load(&st_held_us) / 1e6;
    const char *o;
    char why[200] = "";
    if (!atomic_load(&st_ran)) o = "not run here";
    else if (atomic_load(&st_perf) && mv_seq[k] && atomic_load(&st_pre))   // (ran its 0.5 s, then the AI or a lapsed arm took another record)
        o = "performed", snprintf(why, sizeof why, ", then preempted (ran %.2f s, then preempted by record %llx (seq %d); the arm until frame %u, frame %u then)", atomic_load(&st_pre_ran_us) / 1e6,
                                  (unsigned long long)atomic_load(&st_pre_rec), atomic_load(&st_pre_ix), atomic_load(&st_pre_until), atomic_load(&st_pre_fr));
    else if (atomic_load(&st_perf)) o = "performed", snprintf(why, sizeof why, " (%s %.2f s)", mv_seq[k] ? "ran" : "held", held);
    else if (mv_seq[k] && atomic_load(&st_pre) && atomic_load(&st_quick)) o = "preempted at once", snprintf(why, sizeof why, " (ran %.2f s, then preempted by record %llx (seq %d); the arm until frame %u, frame %u then)", atomic_load(&st_pre_ran_us) / 1e6,
                                                         (unsigned long long)atomic_load(&st_pre_rec), atomic_load(&st_pre_ix), atomic_load(&st_pre_until), atomic_load(&st_pre_fr));
    else if (mv_seq[k] && atomic_load(&st_quick)) o = "ended at once", snprintf(why, sizeof why, " (ran %.2f s, its graph's status last %d; then BSA+0x26a8 %d, sched+0xb80 %llx, life %d, ragdoll state %d)", held, atomic_load(&st_seq_status),
                                                         atomic_load(&st_cut_b), (unsigned long long)atomic_load(&st_cut_rec), atomic_load(&st_cut_life), atomic_load(&st_cut_rag));
    else if (mv_seq[k] && !atomic_load(&st_seq_asked) && atomic_load(&st_nostart_n) >= 0)   // (another form's container: a mount's, a seat's)
        o = "not startable", snprintf(why, sizeof why, " (the list's container has %d records, this enemy's brain verb %u %d: another form's, as HorseRide or RideSeat)",
                                      atomic_load(&st_nostart_n), mv_verb[k], atomic_load(&st_nostart_have));
    else if (mv_seq[k] ? atomic_load(&st_seq_asked) : atomic_load(&st_took))
        o = "asked, not performed", snprintf(why, sizeof why, atomic_load(&st_quick) ? " (cancelled at once, held %.2f s at most)" : " (never started, held %.2f s)", held);
    else if (atomic_load(&st_wait))   // (its enemy in a reaction all the while it was to be asked: R74)
        o = "not asked: in a reaction", snprintf(why, sizeof why, " (%.1f s; life %d, ragdoll state %d, BSA+0x26a8 %d)", age / 1e6, atomic_load(&st_wait_life), atomic_load(&st_wait_rag), atomic_load(&st_wait_b));
    else o = "not asked", snprintf(why, sizeof why, mv_seq[k] ? " (in %.1f s)" : " (no request of its own on the slot in %.1f s)", age / 1e6);
    rt_log("coop: test: moves: step %d of %d (%s) ends: %s%s", k + 1, mv_n, what, o, why);
}
// The tour's enemy gone: no live entry of the sync's (run here or a copy) whose name begins with the tour's prefix
// within 120 m of a Link, as the steps ask. The tester watched a spawn tour step on for minutes, forcing moves on an
// enemy that had died at step 24 of 37 (the re-tour of 2026-11-25). A place tour then ends, saying at which step; a
// spawn tour (TOTK_COOP_TEST_MOVES_WAIT=<s>, both games) holds its next step that long, while the game that made the
// enemy (TOTK_COOP_TEST_SPAWN, coop_spawn.c coop_test_spawn_again) makes a fresh one, and goes on from that step; with
// none by then it ends, a FAIL of the tour.
static int moves_target_alive(void) {
    uint64_t me = coop_player_actor();
    float lp[3];
    if (!me || !coop_rd(me + COOP_ACTOR_POS, lp, 12)) return 1;   // (no Link to measure from: not judged gone)
    size_t n = strlen(mv_prefix);
    // (alive while within 120 m across of any Link, this one or another player's, and not 120 m or more below it: the
    // enemy near the other Link is the tour's as much, and the game that does not run it now may run it next. An older
    // rule measured from this game's Link alone, 40 m: in moves-r6 Bokoblin_D game B's Link stood farther off, B's tour
    // ended at step 6 as a FAIL, and when B took the enemy over at step 11 nothing asked it any more; and the Hinox walked
    // past 40 m of both Links and B's tour said it died at step 20 of 25 while B ran it on at its full 600 life, the run
    // void under 80 %. The keep range is 160 m, so a live one is never 120 m across from every Link)
    int coop_player_places(float (*pos)[3], float (*rot)[9], int *ids, uint64_t *actors, int max);   // coop_players.c
    float ps[COOP_MAX_PLAYERS + 1][3], rs[COOP_MAX_PLAYERS][9];
    int ids[COOP_MAX_PLAYERS];
    uint64_t acts[COOP_MAX_PLAYERS];
    int np = coop_player_places(ps, rs, ids, acts, COOP_MAX_PLAYERS);
    if (np < 0) np = 0;
    memcpy(ps[np], lp, sizeof lp), np++;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->life != EN_LIVE || strncmp(e->name, mv_prefix, n)) continue;
        // (across, and above at any height: a flier over its Links is no farther from them for flying up. night-moves/
        // Drake_Mix: its third air battle took the King Gleeok 114 m up, 132 m from both Links at its full 12000 life,
        // and the tour said it died at step 19 of 23. Not 120 m or more below: an enemy that fell through a floor or into
        // a chasm, as night-moves/Horablin_D's Horriblins from their ceiling, is gone, though its entry may still read
        // live at its last place: an actor whose delete comes beyond GONE_NEAR_M of the Link is offered, not ended,
        // coop_enemy.c's "gone here" rule, and a fresh one is made only when this says none is left, the lead's review)
        for (int j = 0; j < np; j++) {
            float dx = e->pose[0] - ps[j][0], dz = e->pose[2] - ps[j][2];
            if (dx * dx + dz * dz <= 120.f * 120.f && e->pose[1] - ps[j][1] > -120.f) return 1;
        }
    }
    return 0;
}
static _Atomic int mv_early;   // (the tour ended early: its kill not made, coop_moves_done)
static void moves_share_put(int k, int waits);
static int moves_end(int k, const char *why) {   // (the tour ended early, at step k: the steps from k on untested)
    if (atomic_exchange(&mv_step, mv_n) == mv_n) return mv_n;
    atomic_store(&mv_early, 1);
    moves_share_put(-1, 0);   // (the other game's waiting step waits no longer)
    atomic_store(&tv_verb, 0u), moves_seq_disarm();
    rt_log("coop: test: moves: %s at step %d of %d: steps %d to %d untested", why, k + 1, mv_n, k + 1, mv_n);
    rt_log("coop: test: moves: the tour is done: %d of %d steps rewrote a request; %d answers \"started\" in all (ended early)", atomic_load(&mv_took), mv_n, atomic_load(&mv_started));
    return mv_n;
}
// The two games' tours share their steps (TOTK_COOP_TEST_MOVES_SHARE=<file>, survey.ps1 -Moves: both games on one PC
// write to one file). A step this game does not run its enemy in waits instead of ending at its period: in
// build/moves-live2 game B ran the Bokoblin Middle as a copy from its step 1, its steps ended one by one, its tour was
// done before game A handed it the Middle at A's step 30, and steps 31 to 37 ran in neither game. The waiting game goes
// on when it takes the enemy, from the other game's step when that is further on (the steps between were the other's),
// and ends when the other game's tour is done. Hand-overs stay as they are: they are part of what a tour shows.
// Each game adds "<player> <step>" as a step begins and "<player> done" when its tour ends; the other's last line counts.
static char mv_share[400];
static int mv_share_on = -1;
static _Atomic int mv_paused;   // (1 while this game's step waits for its enemy)
static int moves_share(void) {
    if (mv_share_on < 0) {
        const char *v = cfg_get("TOTK_COOP_TEST_MOVES_SHARE");
        mv_share_on = v && *v ? 1 : 0;
        if (mv_share_on) snprintf(mv_share, sizeof mv_share, "%s", v);
    }
    return mv_share_on;
}
// (k < 0: this game's tour is done. kind 0: step k begins, 1: it waits, 2: it was performed here, so a game taking the
// enemy over goes on after it: in build/moves-pause1 game B performed step 15, A took the Bokoblin Middle and ran 15 again)
static void moves_share_put(int k, int kind) {
    if (!moves_share()) return;
    FILE *f = fopen(mv_share, "a");
    if (!f) return;
    if (k < 0) fprintf(f, "%llu done\n", (unsigned long long)coop_ctr_me());
    else fprintf(f, "%llu %s%d\n", (unsigned long long)coop_ctr_me(), kind == 1 ? "w" : kind == 2 ? "p" : "", k);
    fclose(f);
}
// (the other game's last line: its step, or -1 with none; *done 1 when its tour is done, *waits 1 when its step waits,
// *perf the last step it performed (-1 none). Read line by line, a line torn by the two games' writes skipped)
static int moves_share_other(int *done, int *waits, int *perf) {
    *done = 0, *waits = 0, *perf = -1;
    FILE *f = moves_share() ? fopen(mv_share, "r") : NULL;
    if (!f) return -1;
    unsigned long long me = (unsigned long long)coop_ctr_me(), id;
    char ln[64], w[16];
    int step = -1;
    while (fgets(ln, sizeof ln, f)) {
        if (sscanf(ln, "%llu %15s", &id, w) != 2 || id == me) continue;
        if (!strcmp(w, "done")) *done = 1;
        else if (w[0] == 'w' && w[1] >= '0' && w[1] <= '9') step = atoi(w + 1), *done = 0, *waits = 1;
        else if (w[0] == 'p' && w[1] >= '0' && w[1] <= '9') *perf = atoi(w + 1);
        else if (w[0] >= '0' && w[0] <= '9') step = atoi(w), *done = 0, *waits = 0;
    }
    fclose(f);
    return step;
}
static void moves_begin(int k, int64_t now) {   // (step k begins in this game: its outcome's counters reset, its ask set)
    atomic_store(&mv_step, k);
    atomic_store(&mv_step_us, now), atomic_store(&mv_seq_asked, 0), atomic_store(&mv_seq_open, 0);
    atomic_store(&st_ran, 0), atomic_store(&st_took, 0), atomic_store(&st_perf, 0), atomic_store(&st_quick, 0);
    atomic_store(&st_seq_asked, 0), atomic_store(&st_seq_status, -1), atomic_store(&st_held_us, 0);
    atomic_store(&st_wait, 0), atomic_store(&st_reask, 0), atomic_store(&st_cut_b, -1), atomic_store(&st_cut_rec, 0), atomic_store(&st_pre, 0);
    atomic_store(&st_nostart_n, -1);
    moves_seq_disarm();
    if (mv_seq[k]) atomic_store(&tv_verb, 0u);   // (a sequence: no request is rewritten in its step)
    else atomic_store(&tv_verb, mv_verb[k]), atomic_store(&tv_slot, mv_slot[k]), atomic_store(&tv_both, 1);
    if (mv_seq[k]) rt_log("coop: test: moves: step %d of %d: action sequence %u of %u in brain verb %u's container", k + 1, mv_n, mv_slot[k], mv_count[k], mv_verb[k]);
    else rt_log("coop: test: moves: step %d of %d: verb %u (%#x) on slot %u", k + 1, mv_n, mv_verb[k], mv_verb[k], mv_slot[k]);
    moves_share_put(k, 0);
}
static void moves_done_other(int k) {   // (the other game's tour done, this game's ends with it: its steps from k on not run here)
    atomic_store(&mv_paused, 0);
    if (atomic_exchange(&mv_step, mv_n) == mv_n) return;
    rt_log("coop: test: moves: the other game's tour is done and this game runs no %s*: steps %d to %d not run here", mv_prefix, k + 1, mv_n);
    rt_log("coop: test: moves: the tour is done: %d of %d steps rewrote a request; %d answers \"started\" in all (an enemy and a step each); in the holds, requests kept at the verb without the force %u, asked again with it (the verb dropped) %u", atomic_load(&mv_took), mv_n, atomic_load(&mv_started), atomic_load(&tv_kept), atomic_load(&tv_reasked));
    atomic_store(&tv_verb, 0u), moves_seq_disarm();
    moves_share_put(-1, 0);
}
// (this game's first run of the tour's enemy while its step waited: the step begins now, or the other game's step
// does when the other game is further on; from en_test_verb, before the step's ask. The other's tour done by then, this
// one ends with it, as a waiting step's would)
static void moves_resume(int64_t now, int k) {
    int od = 0, ow = 0, op = -1, oj = moves_share_other(&od, &ow, &op);
    if (od) { moves_done_other(k); return; }
    int j = oj > k && oj < mv_n ? oj : k;
    if (op == j) j++;   // (the other game performed that step: the next)
    if (j >= mv_n) {   // (it performed the last: this game's tour is done too)
        if (atomic_exchange(&mv_step, mv_n) != mv_n) {
            rt_log("coop: test: moves: this game runs the toured %s* again at step %d of %d: the other game performed the steps to the last", mv_prefix, k + 1, mv_n);
            rt_log("coop: test: moves: the tour is done: %d of %d steps rewrote a request; %d answers \"started\" in all (an enemy and a step each); in the holds, requests kept at the verb without the force %u, asked again with it (the verb dropped) %u", atomic_load(&mv_took), mv_n, atomic_load(&mv_started), atomic_load(&tv_kept), atomic_load(&tv_reasked));
            atomic_store(&tv_verb, 0u), moves_seq_disarm();
            moves_share_put(-1, 0);
        }
        return;
    }
    if (j != k) rt_log("coop: test: moves: this game runs the toured %s* again at step %d of %d: it goes on at the other game's step %d (steps %d to %d were the other game's)", mv_prefix, k + 1, mv_n, j + 1, k + 1, j);
    else rt_log("coop: test: moves: this game runs the toured %s* again at step %d of %d: the step begins now", mv_prefix, k + 1, mv_n);
    moves_begin(j, now);
}
static int moves_step(int64_t now, double from_s, double period_ms) {
    if (now < (int64_t)(from_s * 1e6)) return -1;
    int k = atomic_load(&mv_step);
    if (k >= mv_n) return mv_n;   // (ended, early or not)
    int64_t t0 = atomic_load(&mv_step_us);
    if (k < 0) k = 0, t0 = now - (int64_t)(period_ms * 1e3) * 0;   // (the first step: begun now)
    else if (k < mv_n) {
        int64_t age = now - t0;
        static _Atomic int perf_said = -1;   // (step k performed here: said once in the shared step file)
        if (atomic_load(&st_perf) && atomic_exchange(&perf_said, k) != k) moves_share_put(k, 2);
        int done = mv_seq[k] ? (age >= SEQ_CAP_US || (age >= 2000000 && atomic_load(&mv_seq_asked) > 0 && atomic_load(&mv_seq_open) <= 0 && !atomic_load(&st_reask))
                                || (age >= 5000000 && atomic_load(&mv_seq_asked) == 0 && atomic_load(&st_wait) != 2))
                             : age >= VERB_CAP_US || (age >= (int64_t)(period_ms * 1e3) && (atomic_load(&st_perf) || !atomic_load(&st_ran)));
        // (a step this game ran no enemy of the tour in waits while the other game's tour goes on, the shared step file
        // read once a second; the other's tour done, this one ends at once. A step whose enemy is gone from both games
        // goes on, so a step's change below sees it gone and waits for a fresh one or ends the tour, as before)
        // (Both games waiting, neither running the enemy (a hand-over's gap, or one neither game loads near its Link):
        // after BOTH_WAIT_US of that the step ends as before, so the tour is bounded. A calc that read the step's start
        // before another thread began a new one leaves it: the step's start is read again before it waits)
        if (done && !atomic_load(&st_ran) && moves_share() && atomic_load(&mv_step) == k && atomic_load(&mv_step_us) == t0) {
            static _Atomic int64_t poll_us, both_us;
            static _Atomic int other_k = -1, other_done, other_waits;
            if (now - atomic_load(&poll_us) >= 1000000) {
                int od = 0, ow = 0, op = -1, oj = moves_share_other(&od, &ow, &op);
                atomic_store(&other_k, oj), atomic_store(&other_done, od), atomic_store(&other_waits, ow), atomic_store(&poll_us, now);
                if (!ow || !atomic_load(&mv_paused)) atomic_store(&both_us, 0);
                else if (!atomic_load(&both_us)) atomic_store(&both_us, now);
            }
            if (atomic_load(&other_done)) { moves_done_other(k); return mv_n; }
            int64_t b0 = atomic_load(&both_us);
            if (moves_target_alive() && !(b0 && now - b0 >= BOTH_WAIT_US)) {
                if (!atomic_exchange(&mv_paused, 1)) {
                    rt_log("coop: test: moves: step %d of %d waits: this game runs no %s* (the other game's tour at step %d); it goes on when this game takes it", k + 1, mv_n, mv_prefix, atomic_load(&other_k) + 1);
                    moves_share_put(k, 1);
                }
                atomic_store(&tv_verb, 0u);
                return k;
            }
            if (b0 && atomic_load(&mv_paused))
                rt_log("coop: test: moves: step %d of %d: both games waited %d s, neither running a %s*: the step ends", k + 1, mv_n, (int)(BOTH_WAIT_US / 1000000), mv_prefix);
            atomic_store(&mv_paused, 0), atomic_store(&both_us, 0);
        }
        // (said once: a step held at its end while its enemy is gone below comes here again each frame. The 30 s line
        // was outside this and said each frame of that wait: 6043 times in build/moves-r6b Golem_Fort_D's B, its next
        // step waiting 20 s for an enemy the other game's -Kill had taken)
        if (done && atomic_load(&mv_step) == k) {
            static _Atomic int said_k = -1;
            if (atomic_exchange(&said_k, k) != k) {
                if (mv_seq[k] && age >= SEQ_CAP_US) rt_log("coop: test: moves: step %d: the sequence still ran after %d s: the next step", k + 1, SEQ_CAP_US / 1000000);
                moves_step_said(k, age);
            }
        }
        if (done) k++;
    }
    if (k >= mv_n) {
        int was = atomic_exchange(&mv_step, mv_n);
        if (was != mv_n && was >= 0) {
            rt_log("coop: test: moves: the tour is done: %d of %d steps rewrote a request; %d answers \"started\" in all (an enemy and a step each); in the holds, requests kept at the verb without the force %u, asked again with it (the verb dropped) %u", atomic_load(&mv_took), mv_n, atomic_load(&mv_started), atomic_load(&tv_kept), atomic_load(&tv_reasked));
            moves_share_put(-1, 0);
        }
        return mv_n;
    }
    if (k != atomic_load(&mv_step)) {   // (a step about to begin: its enemy must be there)
        static _Atomic int64_t gone_us;   // (calcs on several threads: the first to see it gone asks the fresh one)
        static int wait_s = -1;
        if (wait_s < 0) { const char *w = cfg_get("TOTK_COOP_TEST_MOVES_WAIT"); wait_s = w ? atoi(w) : 0; }
        if (!moves_target_alive()) {
            int cur = atomic_load(&mv_step);
            // (the first step waits 20 s in any tour for its enemy to be loaded and near, and asks no fresh one: none
            // there yet is not one dead. The review of 6327d40eb: a place tour ended at step 1 as "died" otherwise)
            int first = cur < 0, wait = first ? 20 : wait_s;
            if (!wait) return moves_end(k, "the toured enemy died");
            int64_t g0 = 0;
            if (atomic_compare_exchange_strong(&gone_us, &g0, now)) {
                atomic_store(&tv_verb, 0u), moves_seq_disarm();   // (nothing forced while it waits)
                rt_log("coop: test: moves: no living %s* within 120 m across (and not 120 m below) of a Link before step %d of %d: the step waits up to %d s for %s", mv_prefix, k + 1, mv_n, wait, first ? "it" : "a fresh one");
                if (!first && cfg_get("TOTK_COOP_TEST_SPAWN")) { void coop_test_spawn_again(void); coop_test_spawn_again(); }
            } else if (g0 && now - g0 > (int64_t)wait * 1000000) {
                atomic_store(&gone_us, 0);
                return moves_end(k, first ? "FAIL of the tour: no enemy of the tour near at its start" : "FAIL of the tour: no living enemy to ask");
            }
            return cur;   // (held at the step before)
        }
        int64_t g1 = atomic_exchange(&gone_us, 0);
        if (g1) rt_log("coop: test: moves: a living %s* again after %.1f s: the tour goes on at step %d", mv_prefix, (now - g1) / 1e6, k + 1);
    }
    if (atomic_exchange(&mv_step, k) != k) moves_begin(k, now);
    return k;
}
// Whether this game's move tour has stepped past its last step (TOTK_COOP_EN_TEST_KILL=tour+<s>, coop_enemy_hit.c).
// Not after a tour that ended early: in moves-r6 Bokoblin_D game B's tour ended at step 6, and B killed the enemy the
// moment it took it over at step 11, in the middle of A's tour.
int coop_moves_done(void) { return mv_n > 0 && atomic_load(&mv_step) >= mv_n && !atomic_load(&mv_early); }
// An action sequence asked as the scheduler starts one, its pick's conditions left out [read: main+0x46edd4, 0x46f770,
// 0x4e10dc]. The scheduler at BSA+0x1a88 keeps per brain verb v a container ([sched+0x58+v*0x30+0x20]: +0x10 the count,
// +0x18 the records, 0x120 bytes each). Its picker main+0x46f770 tests the records' conditions from a start index and
// returns the first that passes; main+0x4e10dc(sched, record) starts it (sched+0xb80 the running one, entered through
// its vtable +0x20), and it runs until its graph says success or failure (main+0x1a2f168). It ends early if the brain's
// verb is no longer the record's (byte +0x11a), so the brain is asked the container's verb first (main+0xad9844, force):
// its scheduler's pick at that verb's enter is answered with our record (moves_seq_pick, at the picker's entry). With
// the brain already in that verb, the running record is left as main+0x46edd4 leaves one (its vtable +0x30, sched+0xb80
// cleared, +0xc26 0, +0xb88 the one left) and ours started with main+0x4e10dc. From the enemy's own calc (en_test_verb).
#define FN_SEQ_START 0x4e10dc
#define FN_BRAIN_VERB_ASK 0xad9844
static struct { _Atomic uint64_t sched; uint64_t rec; uint32_t until; } seq_arm;
// A sequence record's graph status, read without running anything. The game's getter main+0x1a2f168 is not a plain
// read: it passes [[[rec+0x18]+0x20]] (the graph node g) to main+0x39ec, which calls each child's evaluate (vtable
// +0x78) and stores the result in the child's +0x18 bits 30-31. Calling it from a test hook ran the graph a second
// time per frame, and on an ended record with a freed graph it read address 0 and stopped game B
// (build/beh-b1-one-hand-chase). This reads the results the game's own evaluation left and folds them as
// main+0x39ec does: g+0x90 the child count, g+0x98 entries of 16 bytes (+0 the child, +8 its state). State 0 is
// skipped, 1 or 2 counts as running; any other state takes the child's stored result: 0 done, 1 running, 3 ends the
// fold with 3, else failed. Any running gives 1; else none done gives 2 when one failed, else 0. The getter keeps
// 1 to 3 and says 0 for the rest. Every read goes through coop_rd, so a stale chain gives -1, never a fault.
static int seq_status_read(uint64_t rec) {
    uint64_t g18 = rec ? coop_rd_ptr(rec + 0x18) : 0, g20 = g18 ? coop_rd_ptr(g18 + 0x20) : 0, g = g20 ? coop_rd_ptr(g20) : 0;
    uint32_t n = 0;
    uint64_t arr = g ? coop_rd_ptr(g + 0x98) : 0;
    if (!g || !coop_rd(g + 0x90, &n, 4) || (n && !arr) || n > 256) return -1;
    int run = 0, done = 0, fail = 0, r = -1;
    for (uint32_t i = 0; i < n; i++) {
        int32_t st = 0;
        uint32_t bits = 0;
        if (!coop_rd(arr + (uint64_t)i * 16 + 8, &st, 4)) return -1;
        if (st == 0) continue;
        if (st == 1 || st == 2) { run++; continue; }
        uint64_t ch = coop_rd_ptr(arr + (uint64_t)i * 16);
        if (!ch || !coop_rd(ch + 0x18, &bits, 4)) return -1;
        int v = (int)(bits >> 30);
        if (v == 0) done++;
        else if (v == 1) run++;
        else if (v == 3) { r = 3; break; }
        else fail++;
    }
    if (r < 0) r = run > 0 ? 1 : done < 1 ? (fail > 0 ? 2 : 0) : 0;
    return (r >= 1 && r <= 3) ? r : 0;
}
static uint64_t seq_record(uint64_t sched, uint32_t v, uint32_t ix, uint32_t *count) {
    uint64_t cont = coop_rd_ptr(sched + 0x58 + (uint64_t)v * 0x30 + 0x20), arr = cont ? coop_rd_ptr(cont + 0x18) : 0;
    uint32_t n = 0;
    if (!cont || !coop_rd(cont + 0x10, &n, 4)) n = 0;
    *count = n;
    return arr && ix < n ? arr + (uint64_t)ix * 0x120 : 0;
}
// (the picker's entry, main+0x46f770: x0 the scheduler) an armed scheduler's pick returns the tour's record, untested,
// for as long as the step holds it armed: a container that picks again each tick (its byte +0x28 bit 0, main+0x46edd4)
// started its own first passing record over ours the next frame (build/moves-gleeok2: each air battle "started at
// once", then FirstAirBattle ran), and a pick that returns the running record leaves it running.
int moves_seq_pick(Cpu *c) {
    uint64_t sched = atomic_load_explicit(&seq_arm.sched, memory_order_relaxed);
    if (!sched || c->x[0] != sched) return 0;
    if (coop_sess_frame_no() > seq_arm.until) { atomic_store(&seq_arm.sched, 0); return 0; }
    c->x[0] = seq_arm.rec;
    static _Atomic uint64_t said_rec;
    if (atomic_exchange(&said_rec, seq_arm.rec) != seq_arm.rec)
        rt_log("coop: test: moves: the scheduler's pick answered with the tour's record %llx", (unsigned long long)seq_arm.rec);
    return 1;
}
static void moves_seq_disarm(void) { atomic_store(&seq_arm.sched, 0); }
static void moves_seq_ask(Cpu *c, uint64_t actor, int k) {
    uint64_t bsa = en_bsa(actor), sched = bsa ? bsa + 0x1a88 : 0;
    uint32_t n = 0, bv = 0;
    uint64_t rec = sched ? seq_record(sched, mv_verb[k], mv_slot[k], &n) : 0;
    char nm[48];
    coop_actor_name(actor, nm, sizeof nm);
    if (!rec || n != mv_count[k]) {   // (the container is not the data's: not asked)
        rt_log("coop: test: moves: %s %llx: brain verb %u's container has %u records, the data %u: sequence %u not asked", nm, (unsigned long long)actor, mv_verb[k], n, mv_count[k], mv_slot[k]);
        atomic_store(&st_nostart_n, (int)mv_count[k]), atomic_store(&st_nostart_have, (int)n);
        return;
    }
    coop_rd(bsa + 0x58, &bv, 4);
    // (the picks answered with ours for the step: at most the sequence step's cap, cleared when it ends)
    seq_arm.rec = rec, seq_arm.until = coop_sess_frame_no() + 30 * 31;
    atomic_store(&seq_arm.sched, sched);
    if (bv != mv_verb[k]) {   // (the brain asked the container's verb, its scheduler's pick answered with ours)
        coop_guest_call(c, MOD_MAIN_BASE + FN_BRAIN_VERB_ASK, bsa, mv_verb[k], 1, 0);
    } else {   // (the brain already in it: the running record left, ours started, as main+0x46edd4 does)
        uint64_t cur = coop_rd_ptr(sched + 0xb80);
        if (cur) {
            uint64_t vt = coop_rd_ptr(cur), leave = vt ? coop_rd_ptr(vt + 0x30) : 0;
            if (leave) coop_guest_call(c, leave, cur, coop_rd_ptr(sched + 0xb70), 0, 0);
            *(volatile uint64_t *)(uintptr_t)(sched + 0xb80) = 0, *(volatile uint8_t *)(uintptr_t)(sched + 0xc26) = 0;
            *(volatile uint64_t *)(uintptr_t)(sched + 0xb88) = cur;
        }
        coop_guest_call(c, MOD_MAIN_BASE + FN_SEQ_START, sched, rec, 0, 0);
    }
    rt_log("coop: test: moves: %s %llx: action sequence %u of brain verb %u asked (%s; record %llx)", nm, (unsigned long long)actor, mv_slot[k], mv_verb[k],
           bv != mv_verb[k] ? "its brain asked that verb, the pick answered" : "started at once", (unsigned long long)rec);
}
// The step's answer, the frame after it is asked: a verb's slot holding the asked verb with its action started (slot
// +0x4c, the "action started" bit 0 of +0x7c), or the scheduler running the asked record (sched+0xb80). Counted.

static int moves_answer(uint64_t actor, int k) {
    uint64_t bsa = en_bsa(actor);
    int ok = 0;
    char nm[48];
    if (!bsa) return 0;
    if (mv_seq[k]) {
        uint32_t n = 0;
        uint64_t rec = seq_record(bsa + 0x1a88, mv_verb[k], mv_slot[k], &n), cur = coop_rd_ptr(bsa + 0x1a88 + 0xb80);
        ok = rec && cur == rec;
        rt_log("coop: test: moves: %s %llx: step %d %s (running record %llx)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, k + 1, ok ? "started" : "not started", (unsigned long long)cur);
    } else {
        uint64_t sl = coop_rd_ptr(bsa + 0x1f0 + 8ull * mv_slot[k]);
        uint32_t v = 0, f = 0;
        ok = sl && coop_rd(sl + 0x4c, &v, 4) && coop_rd(sl + 0x7c, &f, 4) && v == mv_verb[k] && (f & 1);
        rt_log("coop: test: moves: %s %llx: step %d %s (slot %u holds verb %u, flags %x)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, k + 1, ok ? "started" : "not started", mv_slot[k], v, f);
    }
    if (ok) atomic_fetch_add(&mv_started, 1);
    return ok;
}
// This Link's life kept at its value at the tour's first step (the life component's own setter, coop_world.c).
static void moves_keep_life(void) {
    static int on = -1, keep = -1;
    static int64_t last_us;
    if (on < 0) { const char *v = cfg_get("TOTK_COOP_TEST_KEEP_LIFE"); on = !(v && *v == '0'); }
    int64_t now = frame_step_world_us();
    if (!on || now - last_us < 250000) return;
    last_us = now;
    int coop_life_of(uint64_t a);
    void coop_set_life(uint64_t a, int v);
    uint64_t me = coop_player_actor();
    int hp = me ? coop_life_of(me) : -1;
    if (hp < 0) return;
    if (keep < 0) keep = hp, rt_log("coop: test: moves: this Link's life kept at %d through the tour", hp);
    if (hp < keep && hp > 0) coop_set_life(me, keep);
}
// Whether the toured enemy can take a step now, with what it is (research enemy R74): life above 0, its ragdoll at
// state 0, and the scheduler's status byte BSA+0x26a8 (sched+0xc20) 0. A damage reaction is an interrupt on slot 0 that
// nulls the running record and sets that byte to 1; main+0x44ff30 skips the sequence tick while it is 1 or 2, so a
// sequence asked then is gone two frames later, and the Construct's and Talus's "ended at once" steps were all asked in
// SmallDamage or Die. Returns 1 when it can; fills the life, ragdoll state and byte read.
static int moves_free(uint64_t actor, int *life, int *rag, uint32_t *st) {
    int coop_life_of(uint64_t a);   // coop_world.c: -1 when it has no life component
    uint64_t bsa = en_bsa(actor), rg = coop_rd_ptr(en_comps(actor) + 0x3e8);
    int32_t rs = 0;
    uint8_t b = 0;
    if (rg) coop_rd(rg + 0x20, &rs, 4);
    if (bsa) coop_rd(bsa + 0x26a8, &b, 1);
    *life = coop_life_of(actor), *rag = rs, *st = b;
    return *life != 0 && rs == 0 && b == 0;
}
// (the step's enemy in a reaction: the ask held, said once a step; 1 when held)
static int moves_held(uint64_t actor, int k) {
    int life, rag;
    uint32_t b;
    if (moves_free(actor, &life, &rag, &b)) { if (atomic_load(&st_wait) == 2) atomic_store(&st_wait, 1); return 0; }
    static _Atomic int said = -1;
    atomic_store(&st_wait, 2), atomic_store(&st_wait_life, life), atomic_store(&st_wait_rag, rag), atomic_store(&st_wait_b, (int)b);
    if (atomic_exchange(&said, k) != k) {
        char nm[48];
        rt_log("coop: test: moves: %s %llx: step %d not asked yet: in a reaction (life %d, ragdoll state %d, BSA+0x26a8 %u): it waits, up to its cap", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, k + 1, life, rag, b);
    }
    return 1;
}
void en_test_verb(Cpu *c, uint64_t actor, EnCell *m) {
    static _Atomic int parsed;   // (0 not yet, 1 parsing, 2 on, 3 off: the calcs run on several threads)
    static double from_s, to_s, period_ms, hold_ms;
    static char prefix[64];
    static uint32_t verb, slot;
    static int moves_on;
    int ps = atomic_load(&parsed);
    if (ps == 3) return;
    if (ps != 2) {
        int want = 0;
        if (!atomic_compare_exchange_strong(&parsed, &want, 1)) return;   // (another thread parses it)
        if (cfg_get("TOTK_COOP_TEST_MOVES")) {   // (the move tour: the ask below, stepped through its list)
            if (!moves_parse(&from_s, &period_ms, &hold_ms, prefix)) { atomic_store(&parsed, 3); return; }
            to_s = 1e9, moves_on = 1;   // (the tour ends by its steps: a sequence step lasts till it ends, 30 s at most)
            atomic_store(&parsed, 2);
            return;
        }
        const char *v = cfg_get("TOTK_COOP_TEST_VERB");
        char vb[24] = "", px[64] = "", md[8] = "";
        int n = v ? sscanf(v, "%lf,%lf,%lf,%lf,%63[^,],%23[^,],%u,%7s", &from_s, &to_s, &period_ms, &hold_ms, px, vb, &slot, md) : 0;
        if (n < 6) slot = 0;
        if (!v || n < 6 || period_ms < 100 || !px[0]) {
            if (v) rt_log("coop: test: verb: TOTK_COOP_TEST_VERB=%s is not <from>,<to>,<period ms>,<hold ms>,<prefix>,<verb>[,<slot>[,both]]: off", v);
            atomic_store(&parsed, 3);
            return;
        }
        verb = (uint32_t)strtoul(vb, NULL, 0), slot = slot > 4 ? 0 : slot;
        atomic_store(&tv_verb, verb), atomic_store(&tv_slot, slot), atomic_store(&tv_both, (uint32_t)(n >= 8 && !strcmp(md, "both")));
        memcpy(prefix, px, sizeof prefix);
        rt_log("coop: test: verb: from %.1f s to %.1f s, every %.0f ms for %.0f ms, %s* this game runs within 40 m of its Link: verb %u (%#x) on slot %u%s",
               from_s, to_s, period_ms, hold_ms, prefix, verb, verb, slot, atomic_load(&tv_both) ? ", held at +0x28 and +0x4c with flag bit 8 on every request in the hold" : "");
        atomic_store(&parsed, 2);
    }
    int64_t now = frame_step_world_us();
    if (moves_on) {   // (the tour's step, and this Link kept alive, whichever enemy's calc comes first)
        int k = moves_step(now, from_s, period_ms);
        if (k >= 0) moves_keep_life();
        if (k < 0 || k >= mv_n) return;
        int st0 = atomic_load_explicit(&m->state, memory_order_relaxed);
        char nm0[48];
        if (st0 == EM_COPY || st0 == EM_NEW || st0 == EM_FREE || strncmp(coop_actor_name(actor, nm0, sizeof nm0), prefix, strlen(prefix))) return;
        // (per enemy: the step it was last asked and answered at, in a small table by actor)
        // (and for the step's outcome: when the verb was first seen held, or the sequence running, in this hold of it;
        // the step it was performed at; the times it was cancelled, said a few times each step)
        static struct { _Atomic uint64_t actor; int asked, answered, started, ended, perf, cuts, cut_k; uint32_t at; uint64_t rec; int status; int64_t on_us; } ma[16];
        int e = -1;
        for (int i = 0; i < 16 && e < 0; i++) if (atomic_load(&ma[i].actor) == actor) e = i;
        for (int i = 0; i < 16 && e < 0; i++) { uint64_t z = 0; if (atomic_compare_exchange_strong(&ma[i].actor, &z, actor)) e = i, ma[i].asked = ma[i].answered = ma[i].started = ma[i].perf = ma[i].cut_k = -1; }
        if (e >= 0) {
            uint32_t fr = coop_sess_frame_no();
            // (this game runs the tour's enemy while its step waited for it: the step begins now, nothing asked this frame)
            if (atomic_load(&mv_paused) && atomic_exchange(&mv_paused, 0)) { moves_resume(now, k); return; }
            atomic_store(&st_ran, 1);
            if (ma[e].asked == k && ma[e].answered != k && fr >= ma[e].at + 2) ma[e].answered = k, ma[e].started = moves_answer(actor, k) ? k : -1;
            if (!mv_seq[k] && ma[e].asked == k && ma[e].perf != k) {   // (a verb: held with its action started, how long)
                uint64_t bs = en_bsa(actor), sl = bs ? coop_rd_ptr(bs + 0x1f0 + 8ull * mv_slot[k]) : 0;
                uint32_t v = 0, f = 0, s78 = 0;
                int held = sl && coop_rd(sl + 0x4c, &v, 4) && coop_rd(sl + 0x7c, &f, 4) && v == mv_verb[k] && (f & 1);
                char nm2[48];
                if (held) {
                    // (a verb held after its answer said "not started": the step starts now. A fresh enemy's slot still held
                    // verb 0 the frame after the ask and took the verb at its next own request, and with no "started" line
                    // check.py tour_steps opened no window, so the step went unjudged though it played clips: build/night-moves
                    // Octarock_D steps 3 and 5, each on an Octorok made again a moment before)
                    if (!ma[e].on_us && ma[e].started != k) {
                        ma[e].started = k, atomic_fetch_add(&mv_started, 1);
                        rt_log("coop: test: moves: %s %llx: step %d started late, at its own next request (slot %u holds verb %u, flags %x)", coop_actor_name(actor, nm2, sizeof nm2), (unsigned long long)actor, k + 1, mv_slot[k], v, f);
                    }
                    if (!ma[e].on_us) ma[e].on_us = now;
                    int64_t d = now - ma[e].on_us;
                    if (d > atomic_load(&st_held_us)) atomic_store(&st_held_us, d);
                    if (d >= PERF_US) {
                        ma[e].perf = k, atomic_store(&st_perf, 1);
                        rt_log("coop: test: moves: %s %llx: step %d performed: verb %u held on slot %u with its action started for %.1f s", coop_actor_name(actor, nm2, sizeof nm2), (unsigned long long)actor, k + 1, mv_verb[k], mv_slot[k], PERF_US / 1e6);
                    }
                } else if (ma[e].on_us) {   // (the verb left the slot before it was performed: cancelled)
                    atomic_store(&st_quick, 1);
                    if (sl) coop_rd(sl + 0x78, &s78, 4);
                    if (ma[e].cuts++ < 4)
                        rt_log("coop: test: moves: %s %llx: step %d: verb %u left slot %u after %.2f s (the slot now verb %u, flags %x, status %x)", coop_actor_name(actor, nm2, sizeof nm2), (unsigned long long)actor, k + 1, mv_verb[k], mv_slot[k], (now - ma[e].on_us) / 1e6, v, f, s78);
                    ma[e].on_us = 0;
                }
            }
            if (mv_seq[k] && ma[e].asked != k && moves_held(actor, k)) {
                // (in a reaction: asked once it is over; R74)
            } else if (mv_seq[k] && ma[e].asked != k) {
                uint32_t n = 0;
                uint64_t bsa0 = en_bsa(actor);
                ma[e].asked = k, ma[e].at = fr, ma[e].ended = -1, ma[e].status = -1, ma[e].on_us = 0, atomic_store(&st_reask, 0);
                ma[e].rec = bsa0 ? seq_record(bsa0 + 0x1a88, mv_verb[k], mv_slot[k], &n) : 0;
                if (ma[e].rec && n == mv_count[k]) atomic_fetch_add(&mv_seq_asked, 1), atomic_fetch_add(&mv_seq_open, 1), atomic_store(&st_seq_asked, 1);
                else ma[e].ended = k;   // (not asked: nothing to wait for)
                moves_seq_ask(c, actor, k);
            } else if (mv_seq[k] && ma[e].asked == k && ma[e].ended != k && fr >= ma[e].at + 2) {   // (followed to its end)
                uint64_t bsa1 = en_bsa(actor), cur = bsa1 ? coop_rd_ptr(bsa1 + 0x1a88 + 0xb80) : 0;
                char nm1[48];
                if (cur == ma[e].rec) {   // (running: its graph's status, main+0x1a2f168: 2 success, 3 failure, else running)
                    // (0 and 1 both while it runs: Moriblin r4 seq 3, 5 and 18 stayed the running record about 20 s at status 1
                    // and were counted "ran 0.00 s, ended at once"; the reader's read of that log, 2026-11-25)
                    ma[e].status = seq_status_read(ma[e].rec);   // (-1 when unreadable: neither 2 nor 3, so running)
                    atomic_store(&st_seq_status, ma[e].status);
                    if (ma[e].status != 2 && ma[e].status != 3) {   // (ran how long; performed once it has run PERF_US, or said success)
                        if (!ma[e].on_us) ma[e].on_us = now;
                        if (now - ma[e].on_us > atomic_load(&st_held_us)) atomic_store(&st_held_us, now - ma[e].on_us);
                    }
                    if ((ma[e].status != 2 && ma[e].status != 3 && now - ma[e].on_us >= PERF_US) || ma[e].status == 2) atomic_store(&st_perf, 1);
                }
                int life = 0, rag = 0;
                uint32_t b = 0;
                int ended = cur != ma[e].rec || ma[e].status == 2 || ma[e].status == 3;
                int freed = ended ? moves_free(actor, &life, &rag, &b) : 1, recut = 0;
                char rx[112] = "";   // (on each end before it was performed: R74's one line)
                if (ended && !atomic_load(&st_perf))
                    snprintf(rx, sizeof rx, "; then BSA+0x26a8 %u, sched+0xb80 %llx, life %d, ragdoll state %d", b, (unsigned long long)cur, life, rag);
                if (ended && !atomic_load(&st_perf)) {   // (ended before it was performed: what the enemy was in then, R74's open point)
                    atomic_store(&st_cut_b, (int)b), atomic_store(&st_cut_life, life), atomic_store(&st_cut_rag, rag), atomic_store(&st_cut_rec, cur);
                    if (!freed && ma[e].cut_k != k) {   // (a reaction cut it: asked once more, once the reaction is over)
                        coop_actor_name(actor, nm1, sizeof nm1);
                        rt_log("coop: test: moves: %s %llx: seq %u of brain verb %u cut by a reaction (BSA+0x26a8 %u, sched+0xb80 %llx, life %d, ragdoll state %d): asked once more after it",
                               nm1, (unsigned long long)actor, mv_slot[k], mv_verb[k], b, (unsigned long long)cur, life, rag);
                        moves_seq_disarm();
                        atomic_fetch_sub(&mv_seq_open, 1);
                        ma[e].cut_k = k, ma[e].asked = -1, atomic_store(&st_reask, 1);   // (the branch above asks it again, held while the reaction lasts)
                        recut = 1;
                    }
                    if (!recut) atomic_store(&st_quick, 1);
                }
                if (recut) {
                } else if (cur == ma[e].rec && (ma[e].status == 2 || ma[e].status == 3)) {   // (its graph done: the step's arm let go)
                    ma[e].ended = k, atomic_fetch_sub(&mv_seq_open, 1), moves_seq_disarm();
                    coop_actor_name(actor, nm1, sizeof nm1);
                    rt_log("coop: test: moves: %s %llx: seq %u of brain verb %u ended: %s%s", nm1, (unsigned long long)actor, mv_slot[k], mv_verb[k], ma[e].status == 2 ? "success" : "failure", rx);
                } else if (cur != ma[e].rec) {
                    moves_seq_disarm();
                    ma[e].ended = k, atomic_fetch_sub(&mv_seq_open, 1);
                    coop_actor_name(actor, nm1, sizeof nm1);
                    if (ma[e].status == 2) rt_log("coop: test: moves: %s %llx: seq %u of brain verb %u ended: success%s", nm1, (unsigned long long)actor, mv_slot[k], mv_verb[k], rx);
                    else if (ma[e].status == 3) rt_log("coop: test: moves: %s %llx: seq %u of brain verb %u ended: failure%s", nm1, (unsigned long long)actor, mv_slot[k], mv_verb[k], rx);
                    else if (cur) {   // (another record running: which, how long ours ran, and whether the tour's arm had lapsed)
                        uint32_t n2 = 0;
                        uint64_t r0 = seq_record(bsa1 + 0x1a88, mv_verb[k], 0, &n2);
                        int ix = r0 && cur >= r0 && cur < r0 + (uint64_t)n2 * 0x120 && !((cur - r0) % 0x120) ? (int)((cur - r0) / 0x120) : -1;
                        int64_t ran = ma[e].on_us ? now - ma[e].on_us : 0;
                        uint32_t until = seq_arm.until;
                        atomic_store(&st_pre_rec, cur), atomic_store(&st_pre_ix, ix), atomic_store(&st_pre_ran_us, ran);
                        atomic_store(&st_pre_until, until), atomic_store(&st_pre_fr, fr), atomic_store(&st_pre, 1);
                        rt_log("coop: test: moves: %s %llx: seq %u of brain verb %u ended: ran %.2f s, then preempted by record %llx (seq %d of that verb's container, -1 another's; the arm until frame %u, frame %u, sched+0xb80 %llx; its status last %d%s)",
                               nm1, (unsigned long long)actor, mv_slot[k], mv_verb[k], ran / 1e6, (unsigned long long)cur, ix, until, fr, (unsigned long long)cur, ma[e].status, rx);
                    }
                    else rt_log("coop: test: moves: %s %llx: seq %u of brain verb %u ended: left with no record after it (its status last %d%s)", nm1, (unsigned long long)actor, mv_slot[k], mv_verb[k], ma[e].status, rx);
                }
            }
            if (!mv_seq[k] && ma[e].asked != k) ma[e].asked = k, ma[e].at = fr + 6, ma[e].on_us = 0, ma[e].cuts = 0;   // (a verb: read once its rewrite has had frames to take)
        }
        if (mv_seq[k]) return;   // (a sequence: no rewrite below)
    }
    int st = atomic_load_explicit(&m->state, memory_order_relaxed);
    if (st == EM_COPY || st == EM_NEW || st == EM_FREE) return;   // (only an enemy this game runs)
    if (now < (int64_t)(from_s * 1e6) || now > (int64_t)(to_s * 1e6)) return;
    char nm[48];
    if (strncmp(coop_actor_name(actor, nm, sizeof nm), prefix, strlen(prefix))) return;
    uint64_t me = coop_player_actor();
    float p[3], q[3];
    if (!me || !coop_rd(actor + COOP_ACTOR_POS, p, 12) || !coop_rd(me + COOP_ACTOR_POS, q, 12)) return;
    float d2 = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]);
    if (d2 > 40.f * 40.f) return;
    int k = -1, free = -1;
    for (int i = 0; i < 16 && k < 0; i++) {
        uint64_t a = atomic_load(&tv[i].actor);
        if (a == actor) k = i;
        else if (free < 0 && !a) free = i;
    }
    if (k < 0) {
        uint64_t zero = 0;
        if (free < 0 || !atomic_compare_exchange_strong(&tv[free].actor, &zero, actor)) return;
        k = free, tv[k].next_us = now, tv[k].hold_us = 0, tv[k].step = -2, tv[k].rise = 0, tv[k].rise_us = 0;
    }
    // (the tour: once at each step it begins, its steps not all one period, and again each 3 s while the step's verb is
    // not yet performed, so a step held past its period asks again rather than waiting on the enemy's own choice)
    int first = moves_on ? tv[k].step != atomic_load(&mv_step) || (!atomic_load(&st_perf) && now > tv[k].hold_us + 1000000)
                         : now >= tv[k].next_us;
    if (!first && now > tv[k].hold_us) return;
    if (first && moves_on && moves_held(actor, atomic_load(&mv_step))) return;   // (in a reaction: asked once it is over, R74)
    uint64_t bsa = en_bsa(actor), sl = bsa ? coop_rd_ptr(bsa + 0x1f0 + 8ull * (moves_on ? atomic_load(&tv_slot) : slot)) : 0, ctrl = sl ? coop_rd_ptr(sl + 0x70) : 0;
    uint64_t ip = ctrl ? coop_rd_ptr(ctrl + 0x20) : 0;
    if (!ip || !coop_rd_ptr(ip) || !atomic_load_explicit(&m->warm, memory_order_relaxed)) return;   // (as en_act_precalc: a slot ready to take it)
    (void)c, (void)ctrl;
    if (first) {
        if (moves_on) tv[k].step = atomic_load(&mv_step);
        else while (tv[k].next_us <= now) tv[k].next_us += (int64_t)(period_ms * 1e3);
        tv[k].hold_us = now + (int64_t)(hold_ms * 1e3);
        tv[k].rise = 0, tv[k].rise_us = 0;
        atomic_store(&tv[k].first, 1);   // (the next request of the game's own on that slot is rewritten with the force)
    }
}
// (the entry of main+0x50ad74, an enemy this game runs: coop_enemy_copy.c en_copy_hook) the game's own request on the
// test's slot, within a period's hold, rewritten to the test's verb; the copies are told it as any request
void en_test_verb_req(Cpu *c) {
    uint64_t actor = coop_rd_ptr(c->x[0] + 0x18), req = c->x[1];
    int k = -1;
    for (int i = 0; i < 16 && k < 0; i++) if (atomic_load_explicit(&tv[i].actor, memory_order_relaxed) == actor) k = i;
    if (k < 0 || !actor || !req) return;
    int64_t now = frame_step_world_us();
    int first = atomic_load(&tv[k].first);
    if (!first && now > tv[k].hold_us && tv[k].rise != 1) return;
    uint32_t s = ~0u, v0 = 0;
    uint16_t fl = 0;
    uint32_t tvv = atomic_load(&tv_verb), tvs = atomic_load(&tv_slot), tvb = atomic_load(&tv_both);   // (the tour steps them)
    if (!coop_rd(req + 0x48, &s, 4) || s != tvs || !coop_rd(req + 0x50, &fl, 2) || (fl & 1) || !coop_rd(req + 0x4c, &v0, 4)) return;   // (another slot, or an interrupt: the game's damage reactions pass)
    char rnm[48];
    int reforce = 0;   // (Appear asked again while not yet taken: with the force, as a first ask)
    if (first && mv_n > 0 && v0 == VERB_HIDE && tvv != VERB_APPEAR) {   // (hiding: Appear first, see tv above)
        tv[k].rise = 1, tv[k].rise_us = 0, tvv = VERB_APPEAR;
        rt_log("coop: test: moves: %s %llx: hiding (its own request Hide) at step %d: Appear (108) asked first, the step's verb %u after it rises",
               coop_actor_name(actor, rnm, sizeof rnm), (unsigned long long)actor, atomic_load(&mv_step) + 1, atomic_load(&tv_verb));
    } else if (tv[k].rise == 1) {   // (rising: Appear kept until the slot has held it and let it go, or held it 1.5 s)
        uint64_t bsa = en_bsa(actor), sl = bsa ? coop_rd_ptr(bsa + 0x1f0 + 8ull * tvs) : 0;
        uint32_t hv = 0, hf = 0;
        int holds = sl && coop_rd(sl + 0x4c, &hv, 4) && coop_rd(sl + 0x7c, &hf, 4) && hv == VERB_APPEAR && (hf & 1);
        if (holds && !tv[k].rise_us) tv[k].rise_us = now;
        if (!tv[k].rise_us && now > tv[k].hold_us + 2000000) {   // (never rose: left to the step's own end, as before)
            tv[k].rise = 0;
            return;
        }
        if (!tv[k].rise_us || (holds && now - tv[k].rise_us < 1500000)) {
            if (holds) return;   // (Appear running: the game's request passes, unforced, as a hold's later requests do)
            tvv = VERB_APPEAR, reforce = 1;   // (not yet taken: asked again)
        } else {
            tv[k].rise = 2, first = 1, tv[k].hold_us = now + 2000000;   // (risen: the step's verb now, with the force, held 2 s)
            rt_log("coop: test: moves: %s %llx: risen (Appear held %.2f s%s): the step's verb %u asked",
                   coop_actor_name(actor, rnm, sizeof rnm), (unsigned long long)actor, (now - tv[k].rise_us) / 1e6, holds ? ", still held" : ", then let go", tvv);
        }
    }
    static __thread _Alignas(16) uint8_t rq[0x60];
    memcpy(rq, (const void *)(uintptr_t)req, 0x60);
    uint32_t none = tvb ? tvv : VERB_NONE;
    memcpy(rq + 0x4c, &tvv, 4), memcpy(rq + 0x28, &none, 4);
    uint32_t px = 0;
    memcpy(&px, rq, 4);
    if ((px & 0x7f800000u) == 0x7f800000u) {   // (no aim given: this game's Link's place, as a target's, e.g. the Talus's RangedAttack AttackPos)
        uint64_t me = coop_player_actor();
        float lp[3];
        if (me && coop_rd(me + COOP_ACTOR_POS, lp, 12)) memcpy(rq, lp, 12);
    }
    // (a hold's later requests are asked with the force only when the slot no longer runs the verb with its action
    // started (+0x4c, +0x7c bit 0, as moves_answer reads it): the force on every request re-entered the action each
    // frame, and its enter's own effects with it: the Yiga rider put its bow away and drew it 240 times in its 2 s hold
    // in survey-builder's build/moves-b13-Assassin_Rider, which the census then read as the enemy's. Without the force
    // the request still names the verb, so the game's own choice does not take the slot. TOTK_COOP_TEST_MOVES_REFORCE=1:
    // the force on every request of the hold, as before.)
    int force = first || reforce;
    if (!first && !reforce && tvb) {
        static int every = -1;
        if (every < 0) { const char *e = cfg_get("TOTK_COOP_TEST_MOVES_REFORCE"); every = e && *e == '1'; }
        uint64_t bsa = en_bsa(actor), sl = bsa ? coop_rd_ptr(bsa + 0x1f0 + 8ull * tvs) : 0;
        uint32_t hv = 0, hf = 0;
        int holds = sl && coop_rd(sl + 0x4c, &hv, 4) && coop_rd(sl + 0x7c, &hf, 4) && hv == tvv && (hf & 1);
        force = every || !holds;
        atomic_fetch_add(holds ? &tv_kept : &tv_reasked, 1);
    }
    if (force) fl |= 0x100, memcpy(rq + 0x50, &fl, 2);
    if (first) {
        c->x[2] |= 1;
        atomic_store(&tv[k].first, 0);
        static _Atomic int counted_step = -1;
        int step = atomic_load(&mv_step);
        if (step >= 0 && step < mv_n) atomic_store(&st_took, 1);
        if (step >= 0 && step < mv_n && atomic_exchange(&counted_step, step) != step) atomic_fetch_add(&mv_took, 1);
    }
    c->x[1] = (uint64_t)(uintptr_t)rq;
    static _Atomic int said;
    char nm[48];
    if (first && atomic_fetch_add(&said, 1) < 300)
        rt_log("coop: test: verb: %s %llx (run here): its own request on slot %u (verb %u) rewritten to verb %u (%#x) at %.1f s, with the force",
               coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, tvs, v0, tvv, tvv, now / 1e6);
}

// A cell's queues let go of (cell + 1): its copy thinks again, or the cell starts for another actor (coop_enemy.c
// map_touch), whose calc must not get the old actor's held requests.
void en_act_forget(int cell) {
    for (int i = 0; i < ACTQ; i++) if (atomic_load_explicit(&actq[i].cell, memory_order_relaxed) == cell) atomic_store(&actq[i].cell, 0);
}

// A copy that thinks again (taken over, or its own): its queues are let go of, and each of its slots 1 to 4 that holds
// a started request other than None is asked None, as the game's own fill does. Its utility, starting from its
// default case, would never run the leave that asks it (R29 4.3: a Sub left in Ride keeps the lower body split). In
// the game that now runs it each such None is told to the copies elsewhere too, as that slot's stop (en_act_owner
// tells a None on slots 1 to 4 only after a told request, so the slot is marked told first), since their queues still
// hold the old owner's request. The other told marks are cleared, so the next request of each slot is told as an
// enter. From en_copy_precalc, on the actor's thread.
void en_act_leave(Cpu *c, uint64_t actor, EnCell *m) {
    if (!en_act_on()) return;
    int cell = (int)(m - en_map) + 1;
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
// TOTK_COOP_EN_ACT_ALLOW=<category>[,...] lets categories run (a trial); TOTK_COOP_EN_ACT_DENY=<vtable offset>[,...]
// adds classes (category 11).
static const struct { uint32_t vt; uint8_t cat; } deny_tab[] = {
#include "coop_enemy_act_deny.inc"
};
static int deny_cat(uint64_t vt) {
    static uint64_t extra[32];
    static int n = -1;
    static uint32_t allow;
    if (n < 0) {
        const char *e = cfg_get("TOTK_COOP_EN_ACT_DENY"), *al = cfg_get("TOTK_COOP_EN_ACT_ALLOW");
        int k = 0;
        for (const char *q = e; q && *q && k < 32; q = strchr(q, ','), q = q ? q + 1 : NULL) {
            uint64_t v = strtoull(q, NULL, 0);
            if (v) extra[k++] = MOD_MAIN_BASE + v;
        }
        for (const char *q = al; q && *q; q = strchr(q, ','), q = q ? q + 1 : NULL) { unsigned long v = strtoul(q, NULL, 0); if (v < 32) allow |= 1u << v; }
        n = k;
    }
    for (int i = 0; i < n; i++) if (extra[i] == vt) return 11;
    if (vt < MOD_MAIN_BASE) return 0;
    uint64_t off = vt - MOD_MAIN_BASE;
    int lo = 0, hi = (int)(sizeof deny_tab / sizeof deny_tab[0]) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (deny_tab[mid].vt == off) return allow >> deny_tab[mid].cat & 1 ? 0 : deny_tab[mid].cat;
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
__thread uint32_t tl_act_refused;   // engine calls refused under one action call (the per-call log line)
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
    case 0x1953184: return "the death request (by actor)";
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
        // TOTK_COOP_EN_TEST_SKIP=w lets it run, as before.
        if ((uint32_t)c->x[2] != 0) {
            if (c->x[30] - MOD_MAIN_BASE != 0x25260ac || en_test_skip('w')) return 0;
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
        if (off == 0x1953184 && c->x[0] > 0x10000) snprintf(dn, sizeof dn, "%s", c->x[0] == me ? "itself" : coop_actor_name(c->x[0], an, sizeof an));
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
    case 0x1953184: case 0x1b4b738: c->x[0] = 1; break;   // "started": the copy's death comes from its owner's
    case 0x1b55bb4: case 0x2ab6dcc: c->x[0] = 0; break;
    default: break;   // void: the drop and throw records, the remove, mode 0, the drop now, placementSetDead, the noises
    }
    return 1;
}

// ---- Test: the Molduga's eat node, named (TOTK_COOP_EN_TEST_EAT=1; the survey's molduga-bomb) ------------------------
// ExecuteSandwormEatAtHitItem's update main+0x243e81c (x0 the node) walks the hit list of the Molduga's own attack sensor
// (the set at node+0x2c) and, for each touched actor that resolves and is free, calls the accept test main+0x243eb0c
// (x0 the node, x1 the touched body's actor link); an accepted one ORs bit 0 into the flag byte node+0x30, then 2 and 4
// by its two state tests, and 8 when it carries the tag at node+0x20 or node+0x28 (it becomes the held TimerBomb)
// [read: Ghidra FUN_710243e81c; research enemy/moves Molduga.md "The eat"]. BombNotEat ten times with time bombs and with
// cannonballs beside both Links (build/survey-force2, -force4, 2026-11-21) does not say which step refused: this names
// it. Logged: each candidate's accept answer (the first 40), and once in 5 s the updates run, the flag bits seen ORed,
// the candidates and those accepted. No candidate at all: the mouth's sensor touched nothing that resolved.
static int test_eat_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_EN_TEST_EAT"); on = e && *e == '1'; }
    return on;
}
static _Atomic uint32_t eat_upd, eat_cand, eat_acc, eat_bits, eat_frame;   // (eat_frame: the last frame the eat node ran)
static __thread int eat_deep;
// (the test spawns' places, coop_spawn.c spawn: a NoGravity cannonball stays where it is made)
float coop_test_spawn_pt[8][3];
_Atomic int coop_test_spawn_n;
// (coop_spawn.c, TOTK_COOP_TEST_SPAWN_AT=enemy,<prefix>,<d>[,<command>]) a place d m ahead of the front of the nearest
// enemy of that name that this game runs, within 60 m of this Link, along its facing, at its front bone's height plus
// 0.4 m; with a command, only while that enemy's slot-0 command holds it (the Molduga's rush: Tackle). 0: none now.
// The molduga-bomb special: its mouth's EatCheck sphere is 6 m, 2 m forward of its head, and balls beside the Link
// never came within its reach (build/survey-force7, 2026-11-21; research enemy/moves Molduga.md "The eat").
int coop_enemy_front_point(uint64_t a, float out[3]);   // coop_enemy_pose.c
// (coop_spawn.c, TOTK_COOP_TEST_SPAWN_AT=enemyat,<prefix>,<side>[,<command>]) three places fixed at the first moment the
// enemy is ready, as coop_enemy_spawn_ahead's: at its actor's own x and z and its y + 0.4, and <side> m to each side
// along its own x axis; then handed out one by one. The Molduga's eat seen in the runs is its jump's, which reads no
// target: its head rises through the actor's place, and a NoGravity ball there is inside the EatCheck sphere's reach
// for its first 22 updates [read: research enemy/moves Molduga.md, the fourth reading]; a ball at its front bone hung
// 8 m under the sand (build/survey-force11). peek: whether a place is ready, none handed out.
static void ahead_why(const char *why);
int coop_enemy_spawn_at(const char *prefix, float side, const char *cmd, int peek, float at[3]) {
    static float pts[3][3];
    static int have, handed;
    if (!have) {
        uint64_t me = coop_ctr_me(), lk = coop_player_actor(), best = 0;
        float lp[3], bd = 60.f * 60.f;
        if (!lk || !coop_rd(lk + COOP_ACTOR_POS, lp, 12)) return 0;
        for (int i = 0; i < EN_N; i++) {
            En *e = &en_tab[i];
            char nm[48];
            float p[3];
            if (!e->used || e->owner != me || e->life != EN_LIVE || !e->actor || strncmp(coop_actor_name(e->actor, nm, sizeof nm), prefix, strlen(prefix))) continue;
            if (!coop_rd(e->actor + COOP_ACTOR_POS, p, 12)) continue;
            float d2 = (p[0] - lp[0]) * (p[0] - lp[0]) + (p[2] - lp[2]) * (p[2] - lp[2]);
            if (d2 < bd) bd = d2, best = e->actor;
        }
        if (!best) { ahead_why("no enemy of that name run here within 60 m of this Link"); return 0; }
        if (cmd && !strcmp(cmd, "eatnode")) {
            uint32_t ef = atomic_load(&eat_frame);
            if (!ef || coop_sess_frame_no() - ef > 5) { ahead_why(ef ? "its eat node not run in the last 5 frames" : "its eat node never run yet"); return 0; }
        }
        float p[3], r[9];
        if (!coop_rd(best + COOP_ACTOR_POS, p, 12) || !coop_rd(best + COOP_ACTOR_ROT, r, 36)) return 0;
        for (int k = 0; k < 3; k++) {
            float sg = k == 0 ? 0.f : k == 1 ? 1.f : -1.f;
            pts[k][0] = p[0] + sg * side * r[0], pts[k][1] = p[1] + 0.4f, pts[k][2] = p[2] + sg * side * r[6];
        }
        have = 1;
        rt_log("coop: test: spawn at: three places fixed at %.1f %.1f %.1f and %.1f m to each side, at %.1f s", pts[0][0], pts[0][1], pts[0][2], side, frame_step_world_us() / 1e6);
    }
    if (handed >= 3) return 0;
    if (!peek) memcpy(at, pts[handed++], 12);
    return 1;
}
static void ahead_why(const char *why) {   // (once in 3 s: why no place yet)
    static _Atomic int64_t said_us;
    int64_t now = frame_step_world_us(), was = atomic_load(&said_us);
    if (now - was > 3000000 && atomic_compare_exchange_strong(&said_us, &was, now)) rt_log("coop: test: spawn ahead: not yet: %s", why);
}
int coop_enemy_spawn_ahead(const char *prefix, float d, const char *cmd, float at[3]) {
    uint64_t me = coop_ctr_me(), lk = coop_player_actor();
    float lp[3];
    if (!lk || !coop_rd(lk + COOP_ACTOR_POS, lp, 12)) { ahead_why("no Link"); return 0; }
    uint64_t best = 0;
    float bd = 60.f * 60.f;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        char nm[48];
        float p[3];
        if (!e->used || e->owner != me || e->life != EN_LIVE || !e->actor || strncmp(coop_actor_name(e->actor, nm, sizeof nm), prefix, strlen(prefix))) continue;
        if (!coop_rd(e->actor + COOP_ACTOR_POS, p, 12)) continue;
        float d2 = (p[0] - lp[0]) * (p[0] - lp[0]) + (p[2] - lp[2]) * (p[2] - lp[2]);
        if (d2 < bd) bd = d2, best = e->actor;
    }
    if (!best) { ahead_why("no enemy of that name run here within 60 m of this Link"); return 0; }
    if (cmd && !strcmp(cmd, "eatnode")) {   // (the moment its eat node runs, the only frames its mouth can eat: TOTK_COOP_EN_TEST_EAT)
        uint32_t ef = atomic_load(&eat_frame);
        if (!ef || coop_sess_frame_no() - ef > 5) { ahead_why(ef ? "its eat node not run in the last 5 frames" : "its eat node never run yet"); return 0; }
    } else if (cmd && *cmd) {
        char cmds[EN_SLOT_N][40];
        float clk[EN_SLOT_N];
        if (!en_read_anim(best, cmds, clk) || !strstr(cmds[0], cmd)) return 0;
    }
    float r[9], fp[3];
    if (!coop_rd(best + COOP_ACTOR_ROT, r, 36) || !coop_enemy_front_point(best, fp)) return 0;
    at[0] = fp[0] + d * r[2], at[1] = fp[1] + 0.4f, at[2] = fp[2] + d * r[8];
    return 1;
}
int coop_enemy_nearest_bone(uint64_t a, const float p[3], float *dist, float b0w[3]);   // coop_enemy_pose.c
int coop_enemy_bone_frame(uint64_t a, int bone, float pos[3], float xaxis[3]);   // coop_enemy_pose.c
// (the EatCheck sphere: 6 m about a centre 2 m along the Head bone's own x axis, the Head being bone 7 of the Molduga's
// skeleton; a ball of 0.375 m is a contact within 6.375 m of the centre [read: research enemy/moves Molduga.md, the
// third reading]; bone 11, which came 4.7 m from a ball, is Chin_4)
#define EAT_HEAD_BONE 7
// (each update, before it runs: the EatCheck entry the node reads and how near the Molduga's bones come to each test
// spawn) node+0x2c is the index of "EatCheck" in the Molduga's physics list, -1 not found, and then the update does
// nothing; the list is main+0xc3c734 of main+0x6bc918 of the node, entries at +0x80 (count +0x78), the entry's contact
// collection at [entry]+8, its mode at +0x98 and its ends at +8 and +0xc [read: Ghidra FUN_710243e81c; which end is the
// count in each mode is a guess]. The sensor is a 6 m sphere 2 m forward of the Head bone, so a ball is a contact only
// within 8.375 m of that bone [read: Molduga.md]; the runtime has no bone names, so the nearest of all bones is given.
static void eat_probe(Cpu *c, uint64_t node) {
    static _Atomic int said;
    int32_t idx = -2;
    coop_rd(node + 0x2c, &idx, 4);
    uint64_t act = coop_guest_call(c, MOD_MAIN_BASE + 0x6bc918, node, 0, 0, 0);
    uint64_t L = act ? coop_guest_call(c, MOD_MAIN_BASE + 0xc3c734, act, 0, 0, 0) : 0;
    int32_t ln = 0, mode = -1, e8 = -1, ec = -1;
    uint64_t S = 0;
    if (L && coop_rd(L + 0x78, &ln, 4) && idx >= 0 && idx < ln) {
        uint64_t ent = coop_rd_ptr(coop_rd_ptr(L + 0x80) + (uint64_t)idx * 8);
        S = ent ? coop_rd_ptr(ent + 8) : 0;
        if (S) coop_rd(S + 0x98, &mode, 4), coop_rd(S + 8, &e8, 4), coop_rd(S + 0xc, &ec, 4);
    }
    char nm[48] = "?";
    if (act > 0x10000) coop_actor_name(act, nm, sizeof nm);
    float ap[3] = {0}, b0[3] = {0};
    if (act > 0x10000) coop_rd(act + COOP_ACTOR_POS, ap, 12);
    char balls[200] = "";
    int nb = atomic_load(&coop_test_spawn_n), bl = 0;
    for (int i = 0; i < nb && i < 8; i++) {
        float d = -1;
        int b = act > 0x10000 ? coop_enemy_nearest_bone(act, coop_test_spawn_pt[i], &d, b0) : -1;
        bl += snprintf(balls + bl, sizeof balls - (size_t)bl, "%s ball %d at %.1f %.1f %.1f: bone %d %.1f m", i ? ";" : "", i + 1,
                       coop_test_spawn_pt[i][0], coop_test_spawn_pt[i][1], coop_test_spawn_pt[i][2], b, d);
        if (bl >= (int)sizeof balls) break;
    }
    int has = (mode == 2 ? ec : e8) > 0;
    uint8_t s9c = 0;
    if (S) coop_rd(S + 0x9c, &s9c, 1);
    float hp[3] = {0, 0, 0}, hx[3] = {0, 0, 0}, cen[3] = {0, 0, 0};
    char cd[160] = "";
    if (act > 0x10000 && coop_enemy_bone_frame(act, EAT_HEAD_BONE, hp, hx)) {
        float l = sqrtf(hx[0] * hx[0] + hx[1] * hx[1] + hx[2] * hx[2]);
        for (int k = 0; k < 3; k++) cen[k] = hp[k] + (l > 1e-6f ? 2.0f * hx[k] / l : 0);
        int cl = 0;
        for (int i = 0; i < nb && i < 8 && cl < (int)sizeof cd - 32; i++) {
            float dx = coop_test_spawn_pt[i][0] - cen[0], dy = coop_test_spawn_pt[i][1] - cen[1], dz = coop_test_spawn_pt[i][2] - cen[2];
            cl += snprintf(cd + cl, sizeof cd - (size_t)cl, " ball %d %.1f m", i + 1, sqrtf(dx * dx + dy * dy + dz * dz));
        }
    }
    if (has || atomic_fetch_add(&said, 1) < 240)
        rt_log("coop: test: eat: update: EatCheck index %d (of %d), entry mode %d ends %d %d, +0x9c %u; %s at %.1f %.1f %.1f, bone 0 at %.1f %.1f %.1f; Head (bone %d) at %.1f %.1f %.1f, x axis %.2f %.2f %.2f, the sphere's centre %.1f %.1f %.1f, from it:%s;%s",
               idx, ln, mode, e8, ec, s9c, nm, ap[0], ap[1], ap[2], b0[0], b0[1], b0[2], EAT_HEAD_BONE, hp[0], hp[1], hp[2], hx[0], hx[1], hx[2], cen[0], cen[1], cen[2],
               cd[0] ? cd : " no ball", nb ? balls : " no test spawn yet");
}
int en_test_eat_hook(Cpu *c, uint64_t off) {
    if (eat_deep || !test_eat_on()) return 0;
    uint64_t node = c->x[0], link = c->x[1], addr = MOD_MAIN_BASE + off;
    if (off == 0x243e81c) eat_probe(c, node), atomic_store(&eat_frame, coop_sess_frame_no());
    eat_deep = 1, c->pc = addr;
    rt_dispatch(c);
    eat_deep = 0;
    if (off == 0x243eb0c) {
        uint32_t ok = (uint32_t)c->x[0] & 1;
        atomic_fetch_add(&eat_cand, 1);
        if (ok) atomic_fetch_add(&eat_acc, 1);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 40) {
            char nm[48] = "?";
            uint64_t a = link ? coop_rd_ptr(link) : 0;
            if (a > 0x10000) coop_actor_name(a, nm, sizeof nm);
            rt_log("coop: test: eat: node %llx: a touched actor (link %llx, its first word %llx: %s) %s by the accept test",
                   (unsigned long long)node, (unsigned long long)link, (unsigned long long)a, nm, ok ? "accepted" : "refused");
        }
        return 1;
    }
    uint8_t fl = 0;
    coop_rd(node + 0x30, &fl, 1);
    atomic_fetch_or(&eat_bits, fl);
    uint32_t n = atomic_fetch_add(&eat_upd, 1) + 1;
    static _Atomic int64_t said_us;
    int64_t now = frame_step_world_us(), was = atomic_load(&said_us);
    if (now - was > 5000000 && atomic_compare_exchange_strong(&said_us, &was, now))
        rt_log("coop: test: eat: %u updates of the eat node, flag bits seen %#x, %u touched actors tested, %u accepted (since the start)",
               n, atomic_load(&eat_bits), atomic_load(&eat_cand), atomic_load(&eat_acc));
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
// [guess: not run yet]. TOTK_COOP_EN_AMBUSH_OWN=0 turns it off.
#define APPEAR_CALC 0x25f0c1c
static int ambush_own_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = cfg_get("TOTK_COOP_EN_AMBUSH_OWN"); v = !(e && *e == '0'); }
    return v;
}
int en_appear_hook(Cpu *c) {
    if (!ambush_own_on()) return 0;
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
    uint64_t coop_player_actor(void);   // coop_game.c
    int coop_players_all(uint64_t *out, int max);   // coop_players.c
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

// ---- The behaviour tour (survey.ps1 -Behaviours, the lead's plan of 2026-11-25) --------------------------------------
// Test (TOTK_COOP_TEST_BEHAVE=<prefixes>, '|'-separated, both games): nothing is asked of the enemy; its own brain and
// picker run, and each enemy whose name begins with one of the prefixes is watched each calc and its changes logged,
// stamped with the PC clock (en_now, the clock of the "en: pos" lines) so the two games' lines line up:
// - the enemy this game runs: the sequence its scheduler runs (sched+0xb80, its index in its brain verb's container,
//   as seq_record reads it), how long it ran and what took over; slot 0's verb with its action started (+0x4c, +0x7c
//   bit 0) and how long it held; its brain verb (BSA+0x58); a reaction (BSA+0x26a8, R74);
// - every one, run here or a copy: slot 0's AS command (the animation player's first slot) and its equipment by slot.
// A record that ran and an AS command that played are each also said as a move tour's step ("test: moves: step N of
// 0: ...", "<name> <actor>: step N started", "... ends: performed"), the lines check.py's step judge reads, so each is
// judged on its copy as a tour's step is.
// TOTK_COOP_TEST_BEHAVE_EQUIP=<kind>:<actor>[,...] (',' or ';': the scripts split settings on ';', so they send ',';
// a second item after a ';' never reached the game): the first enemy of the first prefix this game runs is given each, once,
// 3 s after it is first watched, by the equipment create main+0xaf100c called as the copy's equip replay calls it
// (coop_enemy_copy.c; kind 0 weapon, 7 bow, 8 shield): a test-made enemy gets no equipment (research G8 3.1; 13 of
// 15 spawn tours held nothing).
static _Atomic int beh_step;   // (the windows said as steps, numbered across both kinds)
// (when the toured enemy's running own-pick record began, PC clock ns, 0 none: the behaviour tour's puts hold their
// reach while one begun after the put runs, coop_notices.c strike_test)
static _Atomic uint64_t beh_rec_ns;
uint64_t coop_beh_record_since(void) { return atomic_load(&beh_rec_ns); }
// The nearest Link's distance across and height over the actor, h, as ", the nearest Link <d> m across, h <h> m" (empty
// when nothing is read): said at each own pick and each slot-0 verb start, so the matrix gives the height each move
// fired at. The Lizalfos' and Horriblin's picks have height windows, research enemy R76 point 1.
static void beh_height(uint64_t actor, char *out, size_t n) {
    int coop_player_places(float (*pos)[3], float (*rot)[9], int *ids, uint64_t *actors, int max);   // coop_players.c
    float ps[COOP_MAX_PLAYERS + 1][3], rs[COOP_MAX_PLAYERS][9], ep[3];
    int ids[COOP_MAX_PLAYERS];
    uint64_t acts[COOP_MAX_PLAYERS], me = coop_player_actor();
    out[0] = 0;
    int np = coop_player_places(ps, rs, ids, acts, COOP_MAX_PLAYERS);
    if (np < 0) np = 0;
    if (me && coop_rd(me + COOP_ACTOR_POS, ps[np], 12)) np++;
    if (!coop_rd(actor + COOP_ACTOR_POS, ep, 12)) return;
    float bd = 1e9f, bh = 0;
    for (int j = 0; j < np; j++) {
        float dd = hypotf(ps[j][0] - ep[0], ps[j][2] - ep[2]);
        if (dd < bd) bd = dd, bh = ps[j][1] - ep[1];
    }
    if (bd < 1e8f) snprintf(out, n, ", the nearest Link %.1f m across, h %+.1f m", bd, bh);
}
// ---- A tour step's pictures in both games (the lead, 2026-11-26: the tester's order that the tests be legitimate) ----
// The survey's pictures were taken on fixed world-time schedules in each game, so they framed different moments and never
// one attack from both games (survey's beh-moblin-one-hand: A's at 106 s the Moblin by A's Link, B's at 100 s by B's).
// So each behaviour-tour step that starts an attack in the game that runs the enemy (slot 0's AS command named ...Attack...,
// or its attack armed in a step not yet pictured: coop_enemy_cnd_armed) takes two pictures in BOTH games, at the attack's
// start + 0.3 s and + 0.8 s on the PC clock (en_now, one clock for both games on one PC): its owner's game here, the other
// game at the same PC times from ENM_TESTSHOT. Each is the next picture presented (boot.c rt_mark_shot, 960x540), saved in
// TOTK_SHOTS_DIR as step<NNN>-by<owner's player id>-in<this game's player id>-<03|08>.png and logged ("coop: test: shot:
// ..."), which check.py's step line names. So the camera frames the enemy, each game's Link holds ZL (lock-on, which turns
// the camera to the nearest enemy: the toured one, or its copy) from the attack's start (the other game: from the message)
// to + 1.0 s, through the input's own path (input.c, ORed in as the scripted input is); the scripted input cannot, as the
// attack's time is not known when the script is written. Whether the lock took is not read (the player's target is not
// known in memory: facts/engine.md 12.3): the picture's reticle says. TOTK_COOP_TEST_STEP_SHOTS=<steps>, in both games,
// with the behaviour tour on: at most that many attack steps pictured by each game as owner (0 or unset: none, nothing
// sent).
#define PIC_N 16
int coop_net_id(void);   // coop_net.h
static struct { _Atomic int st; uint64_t due_ns; int step, by, plus; } pic[PIC_N];   // (st 0 free, 1 filled, 2 being taken)
static _Atomic uint64_t zl_from_ns, zl_to_ns;
static _Atomic int pic_steps;
static int pics_max(void) {
    static int v = -1;
    if (v < 0) {
        const char *s = cfg_get("TOTK_COOP_TEST_STEP_SHOTS"), *b = cfg_get("TOTK_COOP_TEST_BEHAVE");
        v = s && b && b[0] ? atoi(s) : 0;
        if (v < 0) v = 0;
    }
    return v;
}
int coop_test_zl(void) {   // (input.c, the input's own thread)
    if (!pics_max()) return 0;
    uint64_t now = en_now(), a = atomic_load_explicit(&zl_from_ns, memory_order_relaxed), b = atomic_load_explicit(&zl_to_ns, memory_order_relaxed);
    return a && now >= a && now < b;
}
typedef struct { uint64_t id; int32_t step, by; uint64_t t0_ns; } MTestShot;
static void pics_add(int step, int by, uint64_t t0, uint64_t zl_from) {
    for (int plus = 3; plus <= 8; plus += 5) {
        int k = 0;
        for (; k < PIC_N; k++) {
            int z = 0;
            if (atomic_compare_exchange_strong(&pic[k].st, &z, 1)) break;
        }
        if (k == PIC_N) { rt_log("coop: test: shot: step %d of player %d: no free picture slot for +0.%d s", step, by, plus); continue; }
        pic[k].due_ns = t0 + (uint64_t)plus * 100000000ull, pic[k].step = step, pic[k].by = by, pic[k].plus = plus;
        atomic_store(&pic[k].st, 3);   // (ready: 3)
    }
    uint64_t to = t0 + 1000000000ull;
    atomic_store(&zl_to_ns, to), atomic_store(&zl_from_ns, zl_from);   // (a later step's window replaces an earlier one; both start at or before now)
}
static void pics_start(int step, uint64_t id, uint64_t t0, const char *nm, const char *why) {
    int mx = pics_max();
    if (!mx || step <= 0) return;
    if (atomic_fetch_add(&pic_steps, 1) >= mx) return;
    int me = coop_net_id();
    pics_add(step, me, t0, t0);
    MTestShot q = {id, step, me, t0};
    en_send_all(ENM_TESTSHOT, &q, sizeof q);
    rt_log("coop: test: shot: step %d of player %d (%s %016llx, %s) at t %.3f: pictures at +0.3 and +0.8 s in both games, ZL held to +1.0 s", step, me, nm, (unsigned long long)id, why, t0 / 1e9);
}
// (a step's start from the other game is taken only within 1 s before now to 5 s after: one older or later, a stale
// message or a wrong clock, would hold this game's ZL long past the step)
int en_testshot_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_TESTSHOT) return 0;
    if (m->len != (int)sizeof(MTestShot) || !pics_max()) return 1;
    MTestShot q;
    memcpy(&q, m->d, sizeof q);
    uint64_t now = en_now();
    if (q.t0_ns + 1000000000ull < now || q.t0_ns > now + 5000000000ull) {
        rt_log("coop: test: shot: step %d of player %d (enemy %016llx) at t %.3f, told here at %.3f: dropped, its start not within 1 s before to 5 s after now", q.step, q.by, (unsigned long long)q.id, q.t0_ns / 1e9, now / 1e9);
        return 1;
    }
    pics_add(q.step, q.by, q.t0_ns, now);
    rt_log("coop: test: shot: step %d of player %d (enemy %016llx) at t %.3f, told here at %.3f: pictures at +0.3 and +0.8 s, ZL held to +1.0 s", q.step, q.by, (unsigned long long)q.id, q.t0_ns / 1e9, now / 1e9);
    return 1;
}
// (each watched enemy's calc, any thread: each picture is taken once, by whichever thread claims it. So a picture in the
// game that was told of the step waits for a calc of a watched enemy there, a copy's too, which comes each frame while
// one is near; with none, it is taken late, and its line says how late)
static void pics_poll(void) {
    if (!pics_max()) return;
    uint64_t now = en_now();
    for (int k = 0; k < PIC_N; k++) {
        int r = 3;
        if (atomic_load_explicit(&pic[k].st, memory_order_acquire) != 3 || now < pic[k].due_ns) continue;
        if (!atomic_compare_exchange_strong(&pic[k].st, &r, 2)) continue;
        int rt_mark_shot(const char *path);   // boot.c
        const char *dir = cfg_get("TOTK_SHOTS_DIR");
        char path[512];
        snprintf(path, sizeof path, "%s/step%03d-by%d-in%d-%02d.png", dir && dir[0] ? dir : ".", pic[k].step, pic[k].by, coop_net_id(), pic[k].plus);
        if (!rt_mark_shot(path)) {   // (another picture still waits for its frame: this one is kept and asked again next calc)
            atomic_store(&pic[k].st, 3);
            break;
        }
        rt_log("coop: test: shot: step %d of player %d, +0.%d s: %s, asked %.0f ms after its time, ZL %s", pic[k].step, pic[k].by, pic[k].plus, path, (now - pic[k].due_ns) / 1e6, coop_test_zl() ? "held" : "not held");
        atomic_store(&pic[k].st, 0);
        break;   // (one a pass: rt_mark_shot keeps one at a time)
    }
}

static void beh_window(const char *name, uint64_t actor, const char *what, int *n_out) {
    int n = atomic_fetch_add(&beh_step, 1) + 1;
    *n_out = n;
    rt_log("coop: test: moves: step %d of open: %s", n, what);   // ("of open": the behaviour tour has no fixed list, its windows are what the enemy did)
    rt_log("coop: test: moves: %s %llx: step %d started", name, (unsigned long long)actor, n);
}
static void beh_window_end(int n, const char *what, double ran_s, double min_s) {
    if (n > 0) rt_log("coop: test: moves: step %d of open (%s) ends: %s (ran %.2f s)", n, what, ran_s >= min_s ? "performed" : "ended at once", ran_s);
}
// (a window still open when this game stops running the enemy: ended at that change of owner. A window is opened and
// ended only while this game runs the enemy, so one open at a hand-over stayed open until this game ran it again and
// its AS or record next changed: survey's beh-e1c-shield-only B step 16, opened at 105180.2, B's copy from 105181.6,
// ended at 105220 with "ran 1.49 s", the time since the copy's last clip change, and check.py's step judge took B's
// keys as the copy for 38 s as its owner's)
static void beh_window_cut(int n, const char *what, double ran_s, double min_s) {
    if (n > 0) rt_log("coop: test: moves: step %d of open (%s) ends: %s, cut at a change of owner (ran %.2f s)", n, what, ran_s >= min_s ? "performed" : "ended at once", ran_s);
}
// (name may be "<actor>+<attachment>": the attachment is the create's attachName, its 7th argument (research enemy G8
// 3.2), the fused thing a placement names by EquipmentUser_Attachment_Weapon or _Shield, e.g. a Soldier Construct's
// Weapon_Shield_107+SpObj_FlameThrower_A_01; without one it is "", as before)
static uint64_t beh_eq_create(Cpu *c, uint64_t actor, int kind, const char *name) {
    static _Alignas(16) uint8_t st[2][0x60];
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
    if (!eu) return 0;
    const char *plus = strchr(name, '+');
    int nl = plus ? (int)(plus - name) : (int)strlen(name);
    for (int j = 0; j < 2; j++) {
        memset(st[j], 0, 0x60);
        if (j) snprintf((char *)st[j] + 0x10, 0x40, "%s", plus ? plus + 1 : "");
        else snprintf((char *)st[j] + 0x10, 0x40, "%.*s", nl, name);
        uint64_t tp = (uint64_t)(uintptr_t)(st[j] + 0x10);
        int32_t cap = 0x40;
        memcpy(st[j], &tp, 8), memcpy(st[j] + 8, &cap, 4);
    }
    // (the caller's registers kept around the call: this runs at the entry of the enemy's calc, main+0x41bb20, whose
    // x0 is the actor. Without it the create's answer, 1, was left in x0, and the calc read [1 + 0x5b4] and crashed,
    // build/beh-p1-spear game A; tests/coop_static_check.py check 4 names it)
    uint64_t saved_x[31], sp0 = c->sp, sp = (sp0 - 0x100) & ~0xfull;
    memcpy(saved_x, c->x, sizeof saved_x);
    uint64_t stack[6] = {0, 0, 0, (uint64_t)(uint32_t)-1, 0, (uint64_t)(uint32_t)-1};   // arguments 9 to 14
    memcpy((void *)(uintptr_t)sp, stack, sizeof stack);
    c->sp = sp;
    uint64_t r = rt_call(c, MOD_MAIN_BASE + 0xaf100c, 8, eu, (uint64_t)kind, (uint64_t)(uintptr_t)st[0], (uint64_t)1, (uint64_t)(uint32_t)-1,
                         (uint64_t)(uint32_t)-1, (uint64_t)(uintptr_t)st[1], (uint64_t)1);
    c->sp = sp0;
    memcpy(c->x, saved_x, sizeof saved_x);
    return r;
}
// The eat judge's watch (research enemy R75 point 2): a death request of cause 6 (Eaten) comes from one site only,
// main+0x222fea8, a node's end on the food; 7 is PickedUp, 8 Exploded. coop_life.c coop_life_hook sends each such request
// of the death component main+0x1b4b738 (x0 the component, the actor at +0x18, w1 the cause) here; with the behaviour
// tour on, each is logged in the game it is asked in, with its caller, so the matrix reads "ate it" on the owner and
// whether the food went the same way on the copy.
void en_test_death_seen(Cpu *c) {
    static int on = -1;
    static _Atomic int said;
    if (on < 0) { const char *v = cfg_get("TOTK_COOP_TEST_BEHAVE"); on = v && v[0]; }
    if (!on || atomic_fetch_add(&said, 1) >= 200) return;
    uint64_t a = coop_rd_ptr(c->x[0] + 0x18);
    char nm[48] = "";
    if (a) coop_actor_name(a, nm, sizeof nm);
    uint32_t cause = (uint32_t)c->x[1], a3f0 = 0;
    if (a) coop_rd(a + 0x3f0, &a3f0, 4);
    rt_log("coop: test: beh: t %.3f death request cause %u (%s) on %s %llx (+0x3f0 %x), from main+%llx", en_now() / 1e9, cause, cause == 6 ? "Eaten" : cause == 7 ? "PickedUp" : "Exploded",
           nm[0] ? nm : "?", (unsigned long long)a, a3f0, (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
}
int coop_test_name_match(const char *nm, const char *pat, size_t n);   // coop_enemy_copy.c
void en_test_behave(Cpu *c, uint64_t actor, EnCell *m) {
    static int on = -1;
    static char pfx[256], eqs[256];
    if (on < 0) {
        const char *v = cfg_get("TOTK_COOP_TEST_BEHAVE"), *q = cfg_get("TOTK_COOP_TEST_BEHAVE_EQUIP");
        snprintf(pfx, sizeof pfx, "%s", v ? v : ""), snprintf(eqs, sizeof eqs, "%s", q ? q : "");
        on = pfx[0] != 0;
        if (on) rt_log("coop: test: beh: watching %s (nothing asked of them)%s%s", pfx, eqs[0] ? "; the first run here given " : "", eqs);
    }
    if (!on || !actor) return;
    pics_poll();   // ("A tour step's pictures in both games")
    char nm[48];
    coop_actor_name(actor, nm, sizeof nm);
    int hit = 0;
    for (const char *p = pfx; *p && !hit; ) {
        const char *e = strchr(p, '|');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        hit = coop_test_name_match(nm, p, l);   // (a prefix, or an exact name ending in '$': coop_enemy_copy.c)
        p = e ? e + 1 : p + l;
    }
    if (!hit) return;
    int st = atomic_load_explicit(&m->state, memory_order_relaxed);
    if (st == EM_NEW || st == EM_FREE) return;
    int own = st != EM_COPY;
    static struct {
        _Atomic uint64_t actor; uint64_t id, rec, first_ns, rec_ns, as_ns, vb_ns, vb1_ns, own_ns; int ix, bv, verb, verb1, rx, rec_n, as_n, vb_n, given, lift, layer;
        char as[40], eq[EN_EQ_N][40], att[EN_EQ_N][40];   // (att: each slot's item's fused attachment, by name)
        int8_t eqv[EN_EQ_N];   // (each equipment row: -1 unread, else bit 0 valid, bit 1 in hand)
        int tt[3]; uint32_t tid[3], tpid[3];   // (target table slots 2, 3, 11: type byte, actor id, perception id)
        uint64_t cand;   // (the candidate list's last said signature)
        uint64_t held_a, fly_a, fly_ns, fly_said_ns;   // (the Lifter's held actor; after its release, the actor followed for 1 s)
        uint32_t armd; int pic_step;   // (its armed bits last read; the AS step pictured last: "A tour step's pictures")
    } w[32];
    int k = -1;
    for (int i = 0; i < 32 && k < 0; i++) if (atomic_load(&w[i].actor) == actor) k = i;
    for (int i = 0; i < 32 && k < 0; i++) {
        uint64_t z = 0;
        if (atomic_compare_exchange_strong(&w[i].actor, &z, actor)) {
            k = i, w[i].rec = 0, w[i].ix = w[i].bv = w[i].verb = w[i].verb1 = w[i].rx = w[i].lift = w[i].layer = -1, w[i].rec_n = w[i].as_n = w[i].vb_n = 0, w[i].given = 0;
            w[i].as[0] = 0, w[i].first_ns = en_now(), w[i].id = 0, w[i].own_ns = 0, w[i].armd = 0, w[i].pic_step = 0;
            for (int s = 0; s < EN_EQ_N; s++) w[i].eq[s][0] = w[i].att[s][0] = 0, w[i].eqv[s] = -1;
            for (int s = 0; s < 3; s++) w[i].tt[s] = -1, w[i].tid[s] = w[i].tpid[s] = 0;
            w[i].cand = ~0ull;
            w[i].held_a = w[i].fly_a = w[i].fly_ns = w[i].fly_said_ns = 0;
            for (int j = 0; j < EN_N; j++) if (en_tab[j].used && en_tab[j].actor == actor) w[i].id = en_tab[j].id.a;
            uint32_t a3f0 = 0;
            coop_rd(actor + 0x3f0, &a3f0, 4);   // (the id a Lifter keeps of what it threw, L+0x1c8: research enemy R75)
            rt_log("coop: test: beh: %s %llx id %016llx (%s) watched; +0x3f0 %x", nm, (unsigned long long)actor, (unsigned long long)w[i].id, own ? "run here" : "a copy", a3f0);
        }
    }
    if (k < 0) return;
    uint64_t now = en_now();
    double t = now / 1e9;
    const char *who = own ? "run here" : "a copy";
    if (!own && (w[k].as_n || w[k].rec_n)) {   // (this game's windows of it end at the change of owner: beh_window_cut)
        char wh[64];
        snprintf(wh, sizeof wh, "AS %s", w[k].as);
        beh_window_cut(w[k].as_n, wh, w[k].as_ns ? (now - w[k].as_ns) / 1e9 : 0, 0.2), w[k].as_n = 0;
        snprintf(wh, sizeof wh, "own pick seq %d of brain verb %d", w[k].ix, w[k].bv);
        beh_window_cut(w[k].rec_n, wh, w[k].rec_ns ? (now - w[k].rec_ns) / 1e9 : 0, 0.5), w[k].rec_n = 0;
    }
    {   // (its sync id, read again each frame: a placed enemy is watched before the sync gives it its id, and the id said
        // at "watched" stayed 0 while the camp's enemies were synced and handed over, beh-e1b-one-hand, 2026-11-25)
        uint64_t id = 0;
        for (int j = 0; j < EN_N && !id; j++) if (en_tab[j].used && en_tab[j].actor == actor) id = en_tab[j].id.a;
        if (id && id != w[k].id) {
            rt_log("coop: test: beh: t %.3f %s %llx (%s): sync id %016llx -> %016llx", t, nm, (unsigned long long)actor, who, (unsigned long long)w[k].id, (unsigned long long)id);
            w[k].id = id;
        }
    }
    {   // (slot 0's AS command, in both games)
        char cmd[40] = "";
        uint64_t g = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x40) + 0x18) + 0x18);
        uint64_t s0 = g ? coop_rd_ptr(coop_rd_ptr(g + 0x20)) : 0, p = s0 ? coop_rd_ptr(s0 + 0x10) : 0;
        if (p && coop_rd(p, cmd, sizeof cmd - 1)) { cmd[sizeof cmd - 1] = 0; for (char *q = cmd; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; } }
        else cmd[0] = 0;
        if (strcmp(cmd, w[k].as)) {
            double ran = w[k].as_ns ? (now - w[k].as_ns) / 1e9 : 0;
            rt_log("coop: test: beh: t %.3f %s %llx (%s): AS %s (after %s, %.2f s)", t, nm, (unsigned long long)actor, who, cmd[0] ? cmd : "-", w[k].as[0] ? w[k].as : "-", ran);
            if (own) {
                char wh[64];
                snprintf(wh, sizeof wh, "AS %s", w[k].as);
                beh_window_end(w[k].as_n, wh, ran, 0.2), w[k].as_n = 0;
                snprintf(wh, sizeof wh, "AS %s", cmd);
                if (cmd[0]) beh_window(nm, actor, wh, &w[k].as_n);
                if (cmd[0] && strstr(cmd, "Attack")) pics_start(w[k].as_n, w[k].id, now, nm, wh), w[k].pic_step = w[k].as_n;   // ("A tour step's pictures")
            }
            snprintf(w[k].as, sizeof w[k].as, "%s", cmd), w[k].as_ns = now;
        }
    }
    if (pics_max()) {   // (an attack armed in an AS step not yet pictured: "A tour step's pictures")
        uint32_t coop_enemy_cnd_armed(uint64_t actor);   // coop_enemy_copy.c
        uint32_t a = coop_enemy_cnd_armed(actor);
        if (own && a && !w[k].armd && w[k].as_n > 0 && w[k].pic_step != w[k].as_n) {
            char wh[64];
            snprintf(wh, sizeof wh, "AS %s, armed", w[k].as);
            pics_start(w[k].as_n, w[k].id, now, nm, wh), w[k].pic_step = w[k].as_n;
        }
        w[k].armd = a;
    }
    {   // (its equipment, by slot, in both games)
        char held[EN_EQ_N][40];
        uint8_t es[EN_EQ_N];
        int8_t shown[EN_EQ_N];
        memset(held, 0, sizeof held);
        en_read_equip(actor, held, es, shown);
        {   // (each row valid as the game reads it, research enemy R75 points 4: EQ = [comps+0x230], row k = EQ+0x20+k*0x18,
            // +8 the reference cell, +0x10 the id (written last, -1 empty); valid when the id is not -1, the cell's +0x48 is
            // that id and its actor +0x40 is not in state 7..11; "in hand" is bit 1 of the byte EQ+0x4620+k, set by the draw
            // and cleared by the put-away after the row is filled: a weapon held in its row may not be drawn)
            uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
            for (int s = 0; eu && s < EN_EQ_N; s++) {
                uint64_t row = eu + 0x20 + (uint64_t)s * 0x18, cell = coop_rd_ptr(row + 8), ea = 0;
                int32_t id = -1, cid = 0, est = 0;
                uint8_t hb2 = 0;
                coop_rd(row + 0x10, &id, 4), coop_rd(eu + 0x4620 + s, &hb2, 1);
                int ok = id != -1 && cell && coop_rd(cell + 0x48, &cid, 4) && cid == id && (ea = coop_rd_ptr(cell + 0x40)) && coop_rd(ea + 0x24, &est, 4) && !(est >= 7 && est <= 11);
                int v = (ok ? 1 : 0) | ((hb2 >> 1 & 1) << 1);
                if (v != w[k].eqv[s]) {
                    if (w[k].eqv[s] >= 0 || v) rt_log("coop: test: beh: t %.3f %s %llx (%s): equipment row %d: %s, %s (id %x)", t, nm, (unsigned long long)actor, who, s, ok ? "valid" : "empty or not valid",
                                                       v & 2 ? "in hand" : "not in hand", (unsigned)id);
                    w[k].eqv[s] = (int8_t)v;
                }
                // (the item's fused attachment, a Construct's Zonai device: the item's component +0x208, its attachment
                // link at +0xb8, the actor at that cell's +0x40, as coop_enemy_copy.c reads it for the equipment sync; said
                // in both games, so a setup's "<holder>+<device>" is seen fused on the owner's and on the copy's)
                char an[40] = "";
                uint64_t wc = ok ? coop_rd_ptr(en_comps(ea) + 0x208) : 0, aref = wc ? coop_rd_ptr(wc + 0xb8) : 0, att = aref ? coop_rd_ptr(aref + 0x40) : 0;
                if (att) coop_actor_name(att, an, sizeof an);
                if (strcmp(an, w[k].att[s])) {
                    char hn[40] = "";
                    if (ok) coop_actor_name(ea, hn, sizeof hn);
                    rt_log("coop: test: beh: t %.3f %s %llx (%s): equipment row %d's attachment %s -> %s (on %s)", t, nm, (unsigned long long)actor, who, s, w[k].att[s][0] ? w[k].att[s] : "-", an[0] ? an : "-", hn[0] ? hn : "-");
                    snprintf(w[k].att[s], sizeof w[k].att[s], "%s", an);
                }
            }
        }
        for (int s = 0; s < EN_EQ_N; s++)
            if (strcmp(held[s], w[k].eq[s])) {
                rt_log("coop: test: beh: t %.3f %s %llx (%s): equipment slot %d %s -> %s", t, nm, (unsigned long long)actor, who, s, w[k].eq[s][0] ? w[k].eq[s] : "-", held[s][0] ? held[s] : "-");
                snprintf(w[k].eq[s], sizeof w[k].eq[s], "%s", held[s]);
            }
    }
    {   // (its rigid body's layer, both games: a thrown actor's "Thrown" state sets it to 0x10, research enemy R75 [a
        // candidate, unproven for a Lifter's throw]; rb = [P+0x60], P = [[[actor+0x228]+0x50]+0x20] + 0x150, layer rb+0x8c)
        uint64_t q = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50) + 0x20), rb = q ? coop_rd_ptr(q + 0x150 + 0x60) : 0;
        uint32_t ly = 0;
        if (rb && coop_rd(rb + 0x8c, &ly, 4) && (int)ly != w[k].layer) {
            if (w[k].layer >= 0) rt_log("coop: test: beh: t %.3f %s %llx (%s): rigid body layer %x -> %x%s", t, nm, (unsigned long long)actor, who, w[k].layer, ly, ly == 0x10 ? " (thrown)" : "");
            w[k].layer = (int)ly;
        }
    }
    {   // (what its Lifter holds, both games, and after the release that actor's place and rigid body layer every 0.1 s
        // for 1 s: a throw that does not fly on the copy is what a player sees, and the release's own word, L+0x174, read
        // 0 at every release of beh-b1-unarmed+barrel. The held actor is the Lifter's link as coop_enemy_carry.c
        // lifted_by reads it: L+0xd8 the holder, L+0xe0 the id it was made with, valid while the holder's +0x48 is that
        // id; the actor the holder's +0x40, its +0x3f0 the bound id L+0xc8)
        uint64_t L = coop_rd_ptr(en_comps(actor) + 0x308), ha = 0;
        int32_t ph = 0, lid = -1, hid = 0, aid = 0, aown = 0, st = 0;
        if (L && coop_rd(L + 0x98, &ph, 4) && (ph & 0xff) == 3) {
            uint64_t h = coop_rd_ptr(L + 0xd8);
            if (h && coop_rd(L + 0xe0, &lid, 4) && lid != -1 && coop_rd(h + 0x48, &hid, 4) && hid == lid) {
                uint64_t a = coop_rd_ptr(h + 0x40);
                if (a && a != actor && coop_rd(a + 0x24, &st, 4) && (uint32_t)(st - 7) >= 5 && coop_rd(L + 0xc8, &aid, 4) && coop_rd(a + 0x3f0, &aown, 4) && aown == aid) ha = a;
            }
        }
        int holding = L && (ph & 0xff) == 3;
        if (ha) w[k].held_a = ha;
        else if (w[k].held_a && !holding) {   // (let go: the Lifter left state 3. A frame whose link test failed while it
                                              // still holds is not a release, and the held actor is kept)
            w[k].fly_a = w[k].held_a, w[k].fly_ns = now, w[k].fly_said_ns = 0, w[k].held_a = 0;
        }
        if (w[k].fly_a && now - w[k].fly_ns <= 1000000000ull && now - w[k].fly_said_ns >= 100000000ull) {
            uint64_t fa = w[k].fly_a;
            float fp[3];
            int32_t fst = 0;
            uint64_t q = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(fa + 0x228) + 0x50) + 0x20), rb = q ? coop_rd_ptr(q + 0x150 + 0x60) : 0;
            uint32_t ly = 0;
            if (coop_rd(fa + 0x24, &fst, 4) && (uint32_t)(fst - 7) >= 5 && coop_rd(fa + COOP_ACTOR_POS, fp, 12)) {
                if (rb) coop_rd(rb + 0x8c, &ly, 4);
                char fn[48];
                rt_log("coop: test: beh: t %.3f %s %llx (%s): thrown actor %s %llx %.2f s after the release: at %.2f %.2f %.2f, rigid body layer %x%s", t, nm, (unsigned long long)actor, who,
                       coop_actor_name(fa, fn, sizeof fn), (unsigned long long)fa, (now - w[k].fly_ns) / 1e9, fp[0], fp[1], fp[2], ly, ly == 0x10 ? " (thrown)" : "");
            } else w[k].fly_a = 0;   // (gone: not followed)
            w[k].fly_said_ns = now;
        }
        if (w[k].fly_a && now - w[k].fly_ns > 1000000000ull) w[k].fly_a = 0;
    }
    if (!own) { w[k].own_ns = 0; return; }
    if (!w[k].own_ns) w[k].own_ns = now;   // (run here since: a take-over restarts its brain and scheduler)
    uint64_t bsa = en_bsa(actor);
    if (!bsa) return;
    {   // (the equipment asked for the first enemy run here, once, 3 s on)
        static _Atomic int given;
        int z = 0;
        const char *bar = strchr(pfx, '|');   // (the first prefix's enemy: its partners are watched, not equipped)
        size_t l0 = bar ? (size_t)(bar - pfx) : strlen(pfx);
        // (only an enemy this game has run 3 s on end, within 30 s of its first sight, its weapon slot still empty: the
        // first proof's create came the frame game A took the Moriblin back from B, and A crashed in main+0x41bb20 on it
        // that frame, build/beh-p1-spear. Either game may give it, the one that runs it then; the slot's fill comes over
        // to the other by the equipment sync)
        if (eqs[0] && !w[k].given && coop_test_name_match(nm, pfx, l0) && now - w[k].own_ns > 3000000000ull && now - w[k].first_ns < 30000000000ull && !w[k].eq[0][0] && !w[k].eq[3][0] && !w[k].eq[4][0] &&
            atomic_compare_exchange_strong(&given, &z, 1)) {
            w[k].given = 1;
            char lst[256];
            snprintf(lst, sizeof lst, "%s", eqs);
            for (char *it = strtok(lst, ";,"); it; it = strtok(NULL, ";,")) {
                int kind = atoi(it);
                const char *an = strchr(it, ':');
                if (!an) continue;
                uint64_t r = beh_eq_create(c, actor, kind, an + 1);
                rt_log("coop: test: beh: t %.3f %s %llx: given %s by the equipment create, kind %d (it answered %llx)", t, nm, (unsigned long long)actor, an + 1, kind, (unsigned long long)r);
            }
        }
    }
    uint32_t bv = 0;
    coop_rd(bsa + 0x58, &bv, 4);
    if ((int)bv != w[k].bv) {
        rt_log("coop: test: beh: t %.3f %s %llx: brain verb %d -> %u", t, nm, (unsigned long long)actor, w[k].bv, bv);
        w[k].bv = (int)bv;
    }
    uint8_t rx = 0;
    coop_rd(bsa + 0x26a8, &rx, 1);
    if ((int)rx != w[k].rx) {
        rt_log("coop: test: beh: t %.3f %s %llx: reaction byte BSA+0x26a8 %d -> %u", t, nm, (unsigned long long)actor, w[k].rx, rx);
        w[k].rx = (int)rx;
    }
    uint64_t sched = bsa + 0x1a88, cur = coop_rd_ptr(sched + 0xb80);
    if (cur != w[k].rec) {
        int ix = -1;
        uint32_t n = 0;
        uint64_t r0 = seq_record(sched, bv, 0, &n);
        if (r0 && cur >= r0 && cur < r0 + (uint64_t)n * 0x120 && !((cur - r0) % 0x120)) ix = (int)((cur - r0) / 0x120);
        double ran = w[k].rec_ns ? (now - w[k].rec_ns) / 1e9 : 0;
        char wh[64];
        snprintf(wh, sizeof wh, "own pick seq %d of brain verb %d", w[k].ix, w[k].bv);
        if (w[k].rec) {
            int sts = seq_status_read(w[k].rec);   // (read only; -1 when the ended record's graph is gone)
            rt_log("coop: test: beh: t %.3f %s %llx: own pick seq %d of brain verb %d ended after %.2f s (its graph's status %d), then %s seq %d", t, nm, (unsigned long long)actor, w[k].ix, w[k].bv, ran, sts,
                   cur ? "record" : "no record", ix);
            beh_window_end(w[k].rec_n, wh, ran, 0.5), w[k].rec_n = 0;
        }
        if (cur) {
            char hs[64];
            beh_height(actor, hs, sizeof hs);
            rt_log("coop: test: beh: t %.3f %s %llx: own pick seq %d of brain verb %u (record %llx)%s", t, nm, (unsigned long long)actor, ix, bv, (unsigned long long)cur, hs);
            snprintf(wh, sizeof wh, "own pick seq %d of brain verb %u", ix, bv);
            beh_window(nm, actor, wh, &w[k].rec_n);
        }
        w[k].rec = cur, w[k].ix = ix, w[k].rec_ns = now;
        {   // (the first prefix's enemy: the one the puts are made by)
            const char *bar = strchr(pfx, '|');
            if (coop_test_name_match(nm, pfx, bar ? (size_t)(bar - pfx) : strlen(pfx))) atomic_store(&beh_rec_ns, cur ? now : 0);
        }
    }
    {   // (its Lifter, research enemy R75 [read in Ghidra]: L = [comps+0x308]; L+0x98 its state, 0 idle, 1 reach, 2 lifting,
        // 3 held; L+0xc8 the bound actor's handle, -1 none; at a release L+0x174 says how, 1 drop, 2 throw, 3
        // ThrowObjectByKey, 4 fall, and L+0x168..0x170 the velocity given. A lift is judged by state 3, a throw by 2 or 3)
        uint64_t L = coop_rd_ptr(en_comps(actor) + 0x308);
        int32_t ls = -1, how = 0;
        uint32_t hb = 0;
        float vel[3] = {0};
        if (L && coop_rd(L + 0x98, &ls, 4)) {
            ls &= 0xff;
            if (ls != w[k].lift) {
                uint32_t tid = 0;
                coop_rd(L + 0xc8, &hb, 4), coop_rd(L + 0x174, &how, 4), coop_rd(L + 0x168, vel, 12), coop_rd(L + 0x1c8, &tid, 4);
                rt_log("coop: test: beh: t %.3f %s %llx: lifter state %d -> %d (bound handle %x; +0x174 %d, +0x1c8 %x: the thrown actor's +0x3f0 after a throw)%s", t, nm, (unsigned long long)actor, w[k].lift, ls, hb, how, tid,
                       ls == 3 ? "; it holds an actor" : "");
                if (w[k].lift == 3 && ls != 3)
                    rt_log("coop: test: beh: t %.3f %s %llx: lifter released: how %d (%s), velocity %.2f %.2f %.2f", t, nm, (unsigned long long)actor, how,
                           how == 1 ? "drop" : how == 2 ? "throw" : how == 3 ? "ThrowObjectByKey" : how == 4 ? "fall" : "?", vel[0], vel[1], vel[2]);
                w[k].lift = ls;
            }
        }
    }
    {   // (its target table's slots 2 Sub, 3 Throw, 11 Chemical, research enemy R75 points 3 and 5 and the reader's layout
        // [accessor 0x1c1e94c]: T = [[actor+0x228]+0x4b0], slot k at T+0x28+k*0xe8; +0xe2 the type byte, 0 empty, 1 a
        // position, 2 an actor; +0x8c the actor id, +0x84 the target's perception id. Each search module fills its slot only
        // while it is not 2. Logged at the first read and on each change, so the matrix tells "target never chosen" from
        // "chosen, the behaviour never ran")
        static const int ts[3] = {2, 3, 11};
        static const char *const tn[3] = {"Sub", "Throw", "Chemical"};
        uint64_t T = coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x4b0);
        for (int s = 0; T && s < 3; s++) {
            uint64_t el = T + 0x28 + (uint64_t)ts[s] * 0xe8;
            uint8_t ty = 0;
            uint32_t aid = 0, pid = 0;
            if (!coop_rd(el + 0xe2, &ty, 1)) continue;
            if (ty) coop_rd(el + 0x8c, &aid, 4), coop_rd(el + 0x84, &pid, 4);
            if ((int)ty != w[k].tt[s] || aid != w[k].tid[s] || pid != w[k].tpid[s]) {
                rt_log("coop: test: beh: t %.3f %s %llx: target slot %d (%s) type %d -> %d%s (actor id %x, perception id %x)", t, nm, (unsigned long long)actor, ts[s], tn[s], w[k].tt[s], ty,
                       ty == 2 ? ": an actor taken" : ty == 1 ? ": a position" : ": empty", aid, pid);
                w[k].tt[s] = ty, w[k].tid[s] = aid, w[k].tpid[s] = pid;
            }
        }
    }
    {   // (the Sub search's candidate list, research enemy R75 point 5 [the rescan 0x21fec8c read in Ghidra]: C =
        // [[actor+0x228]+0x330] - 8 (accessor 0x1952a9c), count C+0x28, an array of record pointers at C+0x30; a record's
        // +0 is its id and its flag byte +0x24 bit 2 makes it a candidate (meaning unread). The rescan runs only while
        // equipment rows 0 and 3 hold nothing (0x21b150 on EQ). Said when the count or the flagged ids change, at most 8)
        uint64_t lp = coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x330), C = lp ? lp - 8 : 0, arr = 0;
        int32_t cn = 0;
        if (C && coop_rd(C + 0x28, &cn, 4) && cn >= 0 && cn < 256 && (arr = coop_rd_ptr(C + 0x30))) {
            uint32_t ids[8];
            uint8_t fl[8];
            int n8 = cn < 8 ? cn : 8;
            uint64_t sig = (uint64_t)cn * 0x9e3779b97f4a7c15ull;
            for (int j = 0; j < n8; j++) {
                uint64_t rec = coop_rd_ptr(arr + (uint64_t)j * 8);
                ids[j] = 0, fl[j] = 0;
                if (rec) coop_rd(rec, &ids[j], 4), coop_rd(rec + 0x24, &fl[j], 1);
                sig = (sig ^ ((uint64_t)ids[j] << 8 | (fl[j] & 4))) * 0x100000001b3ull;
            }
            if (sig != w[k].cand) {
                char ls[200];
                int o = 0;
                ls[0] = 0;
                for (int j = 0; j < n8 && o < (int)sizeof ls - 24; j++) o += snprintf(ls + o, sizeof ls - o, " %x%s", ids[j], fl[j] & 4 ? "(candidate)" : "");
                rt_log("coop: test: beh: t %.3f %s %llx: Sub candidate list: %d entries:%s", t, nm, (unsigned long long)actor, cn, o ? ls : " -");
                w[k].cand = sig;
            }
        }
    }
    // (slot 0's verb while its action is started: which move of the picked container plays, and how long; and slot 1's,
    // the sub-action slot a Lynel's bow plays on (Lynel.sub.action.root: BasicAttack 129, RangedAttack 138,
    // RangedLargeAttack 139, DrawnBow 205 in its move list), which no row could see, build/beh-lynel-one-hand2)
    for (int s = 0; s < 2; s++) {
        int *cur = s ? &w[k].verb1 : &w[k].verb;
        uint64_t *since = s ? &w[k].vb1_ns : &w[k].vb_ns;
        uint64_t sl = coop_rd_ptr(bsa + 0x1f0 + 8ull * (uint64_t)s);
        uint32_t v = 0, f = 0;
        int vb = sl && coop_rd(sl + 0x4c, &v, 4) && coop_rd(sl + 0x7c, &f, 4) && (f & 1) ? (int)v : -1;
        if (vb != *cur) {
            if (*cur >= 0)
                rt_log("coop: test: beh: t %.3f %s %llx: slot %d verb %d ran %.2f s", t, nm, (unsigned long long)actor, s, *cur, (now - *since) / 1e9);
            if (vb >= 0) {
                char hs[64];
                beh_height(actor, hs, sizeof hs);
                rt_log("coop: test: beh: t %.3f %s %llx: slot %d verb %d started%s", t, nm, (unsigned long long)actor, s, vb, hs);
            }
            *cur = vb, *since = now;
        }
    }
}