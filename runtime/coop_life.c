// Co-op: actor lifetime hooks for contraption sync v3 (docs/coop/entity-sync.md, sections 4 G4, 7 and 10).
//
// - The delete request main+0x63baa8(actor, reason) and its deferring wrapper main+0x63b6b0, the death request
//   main+0x1953184(actor, kind, 0) and the death component main+0x1b4b738 (the inlined lapse in main+0x2f48a0 calls it
//   directly), BondMaker main+0x1916830 (returns 0 when the bond pool is empty): logged for bondable actors (those
//   with a glue component, [actor+0x228]+0x480) while experiment X15a ran (which paths delete parts on an unload, at what
//   distance, one by one or together, and the pool and group table sizes; its setting is gone).
// - main+0x209b754 (the item add/remove routine the Autobuild confirm charges its Zonaite with): skipped while a
//   copy's confirm runs (coop_life_free_confirm), so a copy costs nothing; the confirm ignores its result.
// - Experiment X6 (its setting is gone): once, a few seconds into the world, whether this save has Autobuild
//   (IsGet.Obj_AutoBuilder through main+0x3d01a0) and the Autobuild ability singleton [main+0x3a62ef0] with its two
//   BuildObjects (+0x51f0 the build, +0x51f8 the menu thumbnail; +0x3c80 1 marks the thumbnail).
//
// The research behind the addresses is outside this repository (docs/coop/entity-sync.md, notation).

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_game.h"
#include "cpu.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

int64_t frame_step_world_us(void);
extern __thread uint64_t tl_act_actor;    // coop_enemy_act.c: the copy whose action request the mod is making
int en_act_refuse(Cpu *c, uint64_t off);   // coop_enemy_act.c: an engine call that action ends in, refused

#define DELETE_REQUEST 0x63baa8
#define DELETE_DEFER 0x63b6b0
#define DEATH_REQUEST 0x1953184
#define DEATH_COMPONENT 0x1b4b738
#define BOND_MAKER 0x1916830
#define ITEM_CHANGE 0x209b754
#define FLAG_GET_BOOL 0x3d01a0         // (member hash) -> bool, in the game-data struct IsGet
#define ISGET_AUTOBUILDER 0x5d930d12u  // IsGet.Obj_AutoBuilder
#define ISGET_ULTRAHAND 0xdc817e80u    // IsGet.Obj_UltraHand
#define AB_SINGLETON 0x3a62ef0         // the Autobuild ability (a game manager made at boot)
#define GROUP_TABLE 0x395f6f8          // [[main+0x395f6f8]]: +0x20 count, +0x28 groups (0xa70 bytes each)
#define BOND_POOL_ROOT 0x3ad27c8       // [[[[root]+0xc8]+0xe0]+0x188]: +0x20 free, +0x38 used

static __thread int free_confirm;   // a copy's confirm runs on this thread (coop_life_free_confirm): an item change
                                   // another thread makes meanwhile (the player picking something up) still counts

void coop_life_free_confirm(int on) { free_confirm = on; }

uint64_t coop_life_ability(void) { return coop_rd_ptr(MOD_MAIN_BASE + AB_SINGLETON); }

// x30 and three frames up the x29 chain, as main+ offsets (0 outside main)
static void lr_chain(Cpu *c, uint64_t out[4]) {
    out[0] = c->x[30];
    uint64_t fp = c->x[29];
    for (int i = 1; i < 4; i++) {
        out[i] = fp ? coop_rd_ptr(fp + 8) : 0;
        fp = fp ? coop_rd_ptr(fp) : 0;
    }
    for (int i = 0; i < 4; i++) out[i] = out[i] >= MOD_MAIN_BASE && out[i] < MOD_MAIN_BASE + 0x10000000 ? out[i] - MOD_MAIN_BASE : 0;
}

// ---- X3 (plan 15.3): what separates bonded parts. While a watch window is open (coop_life_watch_parts, from the copy
// maker: the copy's parts, from its confirm for a few seconds) every call of the edge-removal paths is logged once per
// caller chain (and again at each power of two), with which watched part's actor, body or glue component its first
// three arguments name: ConnectionGraph::removeEdge main+0x2995024 and its detach main+0x2995068, main+0x2999fe8 (the
// edge's own removal), main+0x18ac48 (a flush detaching every edge of a body: request bit 22), main+0x8aaab0 (what
// queues that bit), removeScotch main+0x1c042bc, and the glue-edge break main+0x1cf54d4.
#define X3_N 21
static struct { uint64_t actor[X3_N], body[X3_N], spr[X3_N]; int n; int64_t until; } x3w;
static PlatMutex x3_lock = PLAT_MUTEX_INIT;
static int x3_names(uint64_t v, char *out, size_t sz) {   // which watched thing v is (or points 0x150 into a body of)
    for (int i = 0; v && i < x3w.n; i++) {
        if (v == x3w.actor[i]) return snprintf(out, sz, "(part %d actor)", i);
        if (v == x3w.body[i]) return snprintf(out, sz, "(part %d body)", i);
        if (v == x3w.body[i] + 0x150) return snprintf(out, sz, "(part %d body+0x150)", i);
        if (v == x3w.spr[i]) return snprintf(out, sz, "(part %d glue)", i);
    }
    return 0;
}
static void x3_hook(Cpu *c, uint64_t off) {
    char who[3][32] = {"", "", ""};
    int any = 0;
    plat_mutex_lock(&x3_lock);
    int open = x3w.n && frame_step_world_us() <= x3w.until;
    for (int a = 0; open && a < 3; a++) any |= x3_names(c->x[a], who[a], sizeof who[a]) > 0;
    plat_mutex_unlock(&x3_lock);
    if (!open) return;
    uint64_t lr[4];
    lr_chain(c, lr);
    static struct { uint64_t off, lr0, lr1; uint32_t n; } seen[128];
    static PlatMutex sl = PLAT_MUTEX_INIT;
    plat_mutex_lock(&sl);
    int at = -1;
    for (int i = 0; i < 128 && at < 0; i++) {
        if (seen[i].off == off && seen[i].lr0 == lr[0] && seen[i].lr1 == lr[1]) at = i;
        else if (!seen[i].off) seen[i].off = off, seen[i].lr0 = lr[0], seen[i].lr1 = lr[1], at = i;
    }
    uint32_t n = at >= 0 ? ++seen[at].n : 0;
    plat_mutex_unlock(&sl);
    if (n == 1 || any || (n & (n - 1)) == 0)
        rt_log("coop: x3: %.3f s main+%#llx (call %u from this chain) lr main+%#llx <- %#llx <- %#llx <- %#llx; x0 %llx %s, x1 %llx %s, x2 %llx %s",
               frame_step_world_us() / 1e6, (unsigned long long)off, n, (unsigned long long)lr[0], (unsigned long long)lr[1],
               (unsigned long long)lr[2], (unsigned long long)lr[3], (unsigned long long)c->x[0], who[0], (unsigned long long)c->x[1], who[1],
               (unsigned long long)c->x[2], who[2]);
}

// X3: the bond-strain check main+0x190f034(dt in s0, strand x0, ..., &actor A x4, &actor B x5), run each frame for each
// glued bond in a glue component's +0x170 list. The strand keeps a strain value at +0x1d4: while the distance between
// its two pivots (plus an angle term) exceeds a threshold scaled by the parts' bond strength it rises, at 1 the edge is
// removed (main+0x2999fe8); below it falls 10 a second. +0x1e2 set exempts the strand. Logged, while the watch window is
// open, for strands of watched parts: each strand once, then whenever its strain rises.
static void x3_strain(Cpu *c) {
    uint64_t st = c->x[0], aa = coop_rd_ptr(c->x[4]), ab = coop_rd_ptr(c->x[5]);
    char wa[32] = "", wb[32] = "";
    plat_mutex_lock(&x3_lock);
    int open = x3w.n && frame_step_world_us() <= x3w.until;
    int ours = open && (x3_names(aa, wa, sizeof wa) | x3_names(ab, wb, sizeof wb));
    plat_mutex_unlock(&x3_lock);
    if (!ours) return;
    float s0;
    uint32_t s0b = (uint32_t)c->v[0];
    memcpy(&s0, &s0b, 4);
    float acc = 0, prev_err = 0, min_err = 0;
    uint8_t exempt = 0, flags = 0, e0 = 0;
    coop_rd(st + 0x1d4, &acc, 4), coop_rd(st + 0x1d8, &prev_err, 4), coop_rd(st + 0x1dc, &min_err, 4);
    coop_rd(st + 0x1e2, &exempt, 1), coop_rd(st + 0x28, &flags, 1), coop_rd(st + 0x1e0, &e0, 1);
    static struct { uint64_t st; float acc; } seen[64];
    static PlatMutex sl = PLAT_MUTEX_INIT;
    plat_mutex_lock(&sl);
    int at = -1, say = 0;
    for (int i = 0; i < 64 && at < 0; i++) {
        if (seen[i].st == st) at = i;
        else if (!seen[i].st) seen[i].st = st, seen[i].acc = -1, at = i;
    }
    if (at >= 0 && (seen[at].acc < 0 || acc > seen[at].acc + 0.01f)) say = 1;
    if (at >= 0) seen[at].acc = acc;
    plat_mutex_unlock(&sl);
    if (say) {   // (each actor's main body: its flags at +0x68, as the original's are logged by the mirror)
        uint64_t ba = aa ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(aa + 0x228) + 0x50) + 0x20) + 0x150) : 0;
        uint64_t bb = ab ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(ab + 0x228) + 0x50) + 0x20) + 0x150) : 0;
        uint64_t fa = 0, fb = 0;
        if (ba) coop_rd(ba + 0x68, &fa, 8);
        if (bb) coop_rd(bb + 0x68, &fb, 8);
        rt_log("coop: x3: body flags %#llx and %#llx", (unsigned long long)fa, (unsigned long long)fb);
    }
    if (say)
        rt_log("coop: x3: %.3f s strand %llx between %s and %s: strain %.3f, last error %.3f m (lowest %.3f), +0x28 %#x, +0x1e0 %u, "
               "exempt %u, dt %.4f", frame_step_world_us() / 1e6, (unsigned long long)st, wa[0] ? wa : "another actor", wb[0] ? wb : "another actor",
               acc, prev_err, min_err, flags, e0, exempt, (double)s0);
}

// X3: messages posted to an actor's queue, main+0x1c0c9b0(the receiver's queue: actor+0x378, x1, &{sender id, message id,
// flag}, &arg). The glue messages 0x20510000..0x2051000f (0x2051000c breaks a glue edge, main+0x1c0bf20 handles them)
// posted to a watched part are logged with the poster's chain: the poster, not the queue's later delivery.
static void x3_message(Cpu *c) {
    uint32_t id = 0;
    if (!coop_rd(c->x[2] + 4, &id, 4) || (id & 0xfffffff0u) != 0x20510000u) return;
    char who[32] = "";
    plat_mutex_lock(&x3_lock);
    int open = x3w.n && frame_step_world_us() <= x3w.until, ours = open && x3_names(c->x[0] - 0x378, who, sizeof who) > 0;
    plat_mutex_unlock(&x3_lock);
    if (!ours) return;
    uint64_t lr[4];
    lr_chain(c, lr);
    int32_t sender = 0;
    coop_rd(c->x[2], &sender, 4);
    rt_log("coop: x3: %.3f s message %#x to %s from actor id %d: lr main+%#llx <- %#llx <- %#llx <- %#llx", frame_step_world_us() / 1e6, id, who,
           sender, (unsigned long long)lr[0], (unsigned long long)lr[1], (unsigned long long)lr[2], (unsigned long long)lr[3]);
}

// G4 (entity-sync.md section 4): a part of a copy this game does not run takes no death from this game's own
// rules: every death request on it (main+0x1953184, and the death component main+0x1b4b738 the inlined lapse calls
// directly) is refused, and so are the deletes the green kill and the lapse fall back to (from main+0x272178,
// main+0x2f9264, main+0x2f7528). The game that runs the contraption decides its parts' deaths (P4 replays them here).
// Each refusal is counted by (kind, caller) and logged the first time and at powers of two.
int coop_contraption_follower(uint64_t a);
static _Atomic uint32_t g4_refused;   // all refusals since the start (coop_life_refused, the clean-run line)
static __thread int death_allowed;   // (coop_ctn.c asks a copy the death its part had where the build runs)
void coop_life_death_allow(int on) { death_allowed = on; }
static int g4_refuse(Cpu *c, const char *what, uint64_t actor, uint64_t arg) {
    if (death_allowed || !coop_contraption_follower(actor)) return 0;
    uint64_t lr[4];
    lr_chain(c, lr);
    static struct { uint64_t lr; uint64_t arg; uint32_t n; } seen[64];
    static PlatMutex sl = PLAT_MUTEX_INIT;
    plat_mutex_lock(&sl);
    uint32_t n = 0;
    for (int i = 0; i < 64; i++) {
        if (seen[i].lr == lr[0] && seen[i].arg == arg) { n = ++seen[i].n; break; }
        if (!seen[i].lr) { seen[i].lr = lr[0], seen[i].arg = arg, n = seen[i].n = 1; break; }
    }
    plat_mutex_unlock(&sl);
    atomic_fetch_add(&g4_refused, 1);
    if (n && (n & (n - 1)) == 0) {
        char nm[48];
        rt_log("coop: g4: %s %llu of a follower part %llx '%s' refused (%u from main+%#llx <- %#llx)", what, (unsigned long long)arg,
               (unsigned long long)actor, coop_actor_name(actor, nm, sizeof nm), n, (unsigned long long)lr[0], (unsigned long long)lr[1]);
    }
    c->x[0] = 0;
    return 1;
}

// Test (TOTK_COOP_TEST_FOELOG=1, research R23): each delete or death request of the enemy TOTK_COOP_TEST_SPAWN made,
// with its reason or kind (x1) and the caller chain: the AI's far delete (main+0x2534d0c in the chain), the lifetime
// function's (main+0x9550f0: returns 0x955a20, 0x955ef0, the deferred runner 0x2fc560, 0x2fd080) or a death first.
static void foe_end_log(Cpu *c, uint64_t off) {
    static int on = -1;
    static _Atomic int said;
    if (on < 0) on = cfg_get("TOTK_COOP_TEST_FOELOG") != NULL;
    uint64_t coop_spawn_test_foe(void);   // coop_spawn.c
    uint64_t foe = on ? coop_spawn_test_foe() : 0;
    if (!foe) return;
    uint64_t a = c->x[0];
    if (off == DEATH_COMPONENT) a = coop_rd_ptr(c->x[0] + 0x18);
    if (a != foe || atomic_fetch_add(&said, 1) >= 40) return;
    uint64_t lr[4];
    lr_chain(c, lr);
    rt_log("coop: test: foe end: %s main+%#llx x1 %llu at %.2f s, from main+%#llx <- %#llx <- %#llx <- %#llx",
           off == DELETE_REQUEST ? "delete" : off == DELETE_DEFER ? "delete (deferred)" : off == DEATH_REQUEST ? "death" : "death (component)",
           (unsigned long long)off, (unsigned long long)c->x[1], frame_step_world_us() / 1e6, (unsigned long long)lr[0], (unsigned long long)lr[1],
           (unsigned long long)lr[2], (unsigned long long)lr[3]);
}

// How this Link's arrow's fused material ends here (a death or a delete, its kind or reason x1, x2, and the caller
// chain): what a copy of it in another game must be given to go off as it did. Farosh's horn has no life, so the copy's
// set-off by life does nothing (coop_players.c arrow_copies). The first 40.
static void fuse_end_log(Cpu *c, uint64_t off) {
    static _Atomic int said;
    int coop_my_arrow_fuse(uint64_t a, char *name, size_t n);   // coop_players.c
    uint64_t a = off == DEATH_COMPONENT ? coop_rd_ptr(c->x[0] + 0x18) : c->x[0];
    char nm[48] = "", now[48] = "";
    int arrow = a > 0x10000 ? coop_my_arrow_fuse(a, nm, sizeof nm) : 0;
    if (!arrow || atomic_fetch_add(&said, 1) >= 40) return;
    uint64_t lr[4];
    lr_chain(c, lr);
    coop_actor_name(a, now, sizeof now);   // (the actor's name now: actor addresses are reused, a horn's by a field)
    rt_log("coop: arrow: the fused material of my arrow %d, %s (%llx, named %s now), ends here: %s main+%#llx x1 %llu x2 %llu at %.2f s, from main+%#llx <- %#llx <- %#llx <- %#llx",
           arrow, nm, (unsigned long long)a, now[0] ? now : "-", off == DELETE_REQUEST ? "delete" : off == DELETE_DEFER ? "delete (deferred)" : off == DEATH_REQUEST ? "death" : "death (component)",
           (unsigned long long)off, (unsigned long long)c->x[1], (unsigned long long)c->x[2], frame_step_world_us() / 1e6, (unsigned long long)lr[0],
           (unsigned long long)lr[1], (unsigned long long)lr[2], (unsigned long long)lr[3]);
}

int coop_life_hook(Cpu *c, uint64_t addr) {
    uint64_t off = addr - MOD_MAIN_BASE;
    if (off == DELETE_REQUEST || off == DELETE_DEFER || off == DEATH_REQUEST || off == DEATH_COMPONENT) foe_end_log(c, off), fuse_end_log(c, off);
    // (what a stand-in has fused breaks or goes off on its owner's word alone: coop_players.c "What a stand-in's fused
    // material gives off")
    if ((off == DEATH_REQUEST || off == DEATH_COMPONENT) && ((uint32_t)c->x[1] == 1 || (uint32_t)c->x[1] == 8 || (uint32_t)c->x[1] == 16)) {
        int coop_fuse_held_att(uint64_t a);
        uint64_t a = off == DEATH_COMPONENT ? coop_rd_ptr(c->x[0] + 0x18) : c->x[0];
        int coop_enemy_loot_thrown_hold(uint64_t a, uint32_t kind);   // (a thing a copy threw breaks as its owner's does: coop_enemy_loot.c)
        if (a > 0x10000 && c->x[30] != RT_RET_HOST && coop_enemy_loot_thrown_hold(a, (uint32_t)c->x[1])) { c->x[0] = 0; return 1; }
        if (coop_fuse_held_att(a)) {
            static _Atomic uint32_t n;
            uint32_t k = atomic_fetch_add(&n, 1) + 1;
            char nm[48];
            if (k <= 20 || !(k & (k - 1))) rt_log("coop: fuse: a stand-in's fused %s would go off or break here (death kind %u): refused, its owner's word decides (%u so far)", coop_actor_name(a, nm, sizeof nm), (uint32_t)c->x[1], k);
            c->x[0] = 0;
            return 1;
        }
    }
    if (off == DEATH_REQUEST || off == DEATH_COMPONENT) {   // (a made object of this game's killed: its copies set off, coop_players.c)
        void coop_players_death_seen(uint64_t a, uint32_t kind);
        coop_players_death_seen(off == DEATH_COMPONENT ? coop_rd_ptr(c->x[0] + 0x18) : c->x[0], (uint32_t)c->x[1]);
    }
    if (off == DEATH_COMPONENT && (uint32_t)c->x[1] == 7) { void coop_an_caught(uint64_t a); coop_an_caught(coop_rd_ptr(c->x[0] + 0x18)); }   // (cause 7, PickedUp: a bird or fish copy caught here, coop_animal.c ENM_AN_CATCH)
    if (off == DEATH_COMPONENT && ((uint32_t)c->x[1] - 6u) < 3u) { void en_test_death_seen(Cpu *c); en_test_death_seen(c); }   // (test: an eat, pick-up or explode death, the behaviour tour's eat judge, coop_enemy_act.c)
    if (off == DELETE_REQUEST || off == DELETE_DEFER) { void coop_players_tree_delete(uint64_t a, uint32_t reason, uint64_t ret); coop_players_tree_delete(c->x[0], (uint32_t)c->x[1], c->x[30] - MOD_MAIN_BASE); }   // (a tree that was cut, or that died: coop_players.c "A tree's cut")
    if (off == DELETE_REQUEST) { void coop_players_drop_deleted(uint64_t a, uint32_t reason, int ours); coop_players_drop_deleted(c->x[0], (uint32_t)c->x[1], c->x[30] == RT_RET_HOST); }   // (a drop of this game's picked up or broken: coop_players.c)
    if (off == DELETE_REQUEST && c->x[30] - MOD_MAIN_BASE == 0x24f49c0) { void en_creator_deleted(uint64_t a); en_creator_deleted(c->x[0]); }
    if (off == DELETE_REQUEST || off == DELETE_DEFER) { int coop_an_ai_delete(uint64_t a, uint64_t reason, uint64_t ret_off); coop_an_ai_delete(c->x[0], c->x[1], c->x[30] - MOD_MAIN_BASE); }
    if (off == DELETE_REQUEST || off == DELETE_DEFER) { void en_delete_seen(uint64_t a, uint64_t reason, uint64_t ret_off); en_delete_seen(c->x[0], c->x[1], c->x[30] - MOD_MAIN_BASE); }   // (why an enemy this game runs goes: coop_enemy.c "Gone: ended or offered")   // (an animal's own AI delete: coop_animal.c, ENM_AN_LEFT)   // (an enemy's node OneshotActorRequestDeleteCreator: an Evermean's tree, coop_enemy.c "A placed part")
    if (off == DELETE_REQUEST && (uint32_t)c->x[1] == 8) {   // (the owned-horse manager's delete of a horse: coop_animal.c)
        int coop_an_horse_delete(uint64_t a, uint64_t ret_off, uint64_t ret2_off);
        uint64_t lr[4];
        lr_chain(c, lr);
        coop_an_horse_delete(c->x[0], lr[0], lr[1]);
    }   // (an animal's own AI delete: coop_animal.c, ENM_AN_LEFT)   // (an enemy's node OneshotActorRequestDeleteCreator: an Evermean's tree, coop_enemy.c "A placed part")
    // A death asked by a copy's action: refused, answered "started" (coop_enemy_act.c; the copy's own comes from its owner's)
    if ((off == DEATH_REQUEST || off == DEATH_COMPONENT) && tl_act_actor && en_act_refuse(c, off)) return 1;
    {   // A death asked by a copy's story event: refused, its owner's decides (coop_enemy_copy.c "A copy in a story event")
        extern __thread uint64_t tl_ev_actor;
        int en_event_refuse(Cpu *c, uint64_t off);
        if ((off == DEATH_REQUEST || off == DEATH_COMPONENT) && tl_ev_actor && en_event_refuse(c, off)) return 1;
    }
    // The enemy TOTK_COOP_TEST_SPAWN made is kept from its own AI's far delete: on the Great Sky Island platform its
    // brain finds no path home, takes verb 47 (ForceReturnHome) and its node OneShotGenericFarDeleteThisActor (the
    // call at main+0x2534d30) asks a delete with reason 3 about 8 s after it is made (a run, 2026-11-17; research R23).
    // A test enemy only: an enemy of the game's own is left to it. In every game, not only the one that made it: the
    // spawn sync marks it to the others (coop_spawn_sync.c coop_spawn_is_test_foe), and kept in one game only it went
    // in the game that ran it and was taken back by the other (PLAN.md step 1's session run; step 3 part 5).
    if ((off == DELETE_REQUEST || off == DELETE_DEFER) && c->x[1] == 3 && c->x[30] - MOD_MAIN_BASE == 0x2534d34) {
        uint64_t coop_spawn_test_foe(void);   // coop_spawn.c
        int coop_spawn_is_test_foe(uint64_t a);   // coop_spawn_sync.c
        uint64_t foe = coop_spawn_test_foe();
        static _Atomic int said;
        if ((foe && c->x[0] == foe) || coop_spawn_is_test_foe(c->x[0])) {
            if (atomic_fetch_add(&said, 1) < 3) rt_log("coop: test: foe: its AI's far delete refused (a test enemy stays)");
            c->x[0] = 0;
            return 1;
        }
    }
    // A bond made or broken here: the builds recorded at once (coop_ctn.c). Before the x3 branch, which returns for the
    // break addresses (review 1 findings 68 and 79: breaks never reached it).
    if (off == BOND_MAKER || off == 0x1cf54d4 || off == 0x2999fe8 || off == 0x1c042bc || off == 0x2995024) {
        void coop_ctn_structure_event(void);
        coop_ctn_structure_event();
    }
    // A glue this game's player finished: BondMaker called from the glue tick main+0x1d67060 (the call at main+0x1d677a4;
    // the Autobuild's confirm, a part's own update main+0x46fe60 and main+0x1915600 make bonds too, not
    // sent here: their record is coop_ctn_structure_event's, above, at the maker; PLAN.md O32). x1 is the bond's description: +0x10 body A, +0x18 body B. Run, then
    // its edge (x0, 0: none) and the two bodies' relation at that moment (world matrices at body +0x98) go to the core,
    // which sends it to the game that runs the build if one end is a part of a build another game runs (plan 6.7).
    // Research notes sync-v3/run5/attach, section 7.
    {   // a bond the entity sync asks with the direct call: the edge the maker returns is handed to it (coop_ent_rec.c)
        int coop_ent_bond_capture(void);
        void coop_ent_bond_captured(uint64_t edge);
        static __thread int cap_inner;
        if (off == BOND_MAKER && cap_inner) cap_inner = 0;
        else if (off == BOND_MAKER && coop_ent_bond_capture()) {
            cap_inner = 1;
            c->pc = MOD_MAIN_BASE + off;
            rt_dispatch(c);
            coop_ent_bond_captured(c->x[0]);
            return 1;
        }
    }
    if (off == BOND_MAKER && c->x[30] - MOD_MAIN_BASE == 0x1d677a8) {
        static __thread int inner;
        if (inner) { inner = 0; return 0; }
        uint64_t ba = coop_rd_ptr(c->x[1] + 0x10), bb = coop_rd_ptr(c->x[1] + 0x18);
        float wa[12], wb[12];
        int have = ba && bb && coop_rd(ba + 0x98, wa, sizeof wa) && coop_rd(bb + 0x98, wb, sizeof wb);
        inner = 1;
        c->pc = MOD_MAIN_BASE + off;
        rt_dispatch(c);
        void coop_ent_glue_made(uint64_t ba, uint64_t bb, uint64_t edge);   // coop_ent_id.c: posted for a non-zero edge only
        if (have && c->x[0]) coop_ent_glue_made(ba, bb, c->x[0]);
        return 1;
    }
    if (off == 0x2995024 || off == 0x2995068 || off == 0x2999fe8 || off == 0x18ac48 || off == 0x8aaab0 || off == 0x1c042bc ||
        off == 0x1cf54d4) {
        x3_hook(c, off);
        return 0;
    }
    if (off == 0x190f034) {   // the strain check: left to the owner for a copy's bonds (coop_ent_rec.c)
        int coop_ent_hook(Cpu *c, uint64_t addr);
        if (coop_ent_hook(c, addr)) return 1;
        x3_strain(c);
        return 0;
    }
    if (off == 0x1c0c9b0) { x3_message(c); return 0; }
    if (off == ITEM_CHANGE) {
        if (!free_confirm) return 0;
        static int said;
        if (!said++) rt_log("coop: autobuild: a copy's confirm charged nothing (main+%#x skipped)", ITEM_CHANGE);
        c->x[0] = 0;
        return 1;   // (the confirm ignores the result)
    }
    if (off == DEATH_REQUEST && g4_refuse(c, "death", c->x[0], c->x[1])) return 1;
    if (off == DEATH_REQUEST) {   // a death of an entity this game owns: run here, and told to the others when the game accepted it
        void coop_ctn_death_seen(uint64_t actor, uint32_t kind);
        int coop_ctn_runs_part(uint64_t a);
        static __thread int death_inner;
        if (death_inner) death_inner = 0;
        else if (coop_ctn_runs_part(c->x[0])) {
            uint64_t a = c->x[0];
            uint32_t kind = (uint32_t)c->x[1];
            death_inner = 1;
            c->pc = MOD_MAIN_BASE + off;
            rt_dispatch(c);
            if (c->x[0] & 1) coop_ctn_death_seen(a, kind);
            return 1;
        }
    }
    if (off == DEATH_COMPONENT) {
        // x0 is the death component. The game's function takes the actor from component +0x18 (research notes
        // sync-v3/m2/p5/rocket-timebomb, section 3); this read +0x8 before, which that reading does not support.
        uint64_t a = coop_rd_ptr(c->x[0] + 0x18);
        if (!a) a = coop_rd_ptr(c->x[0] + 8);   // (only when +0x18 holds none: finding 54)
        if (g4_refuse(c, "death (component)", a, c->x[1])) return 1;
        void coop_ctn_death_seen(uint64_t actor, uint32_t kind);
        coop_ctn_death_seen(a, (uint32_t)c->x[1]);
    }
    if (off == DELETE_DEFER || off == DELETE_REQUEST) {   // only the fallbacks of the green kill and the lapse
        uint64_t lr = c->x[30] - MOD_MAIN_BASE;
        if ((lr == 0x272178 || lr == 0x2f9264 || lr == 0x2f7528) && g4_refuse(c, "delete", c->x[0], c->x[1])) return 1;
        // an entity's delete request is run inside the entity sync's hook and posted when the game accepted it
        int coop_ent_delete_hook(Cpu *c, uint64_t addr);
        if (off == DELETE_REQUEST && coop_ent_delete_hook(c, addr)) return 1;
    }
    return 0;
}

// The contraption sync v3 hooks (cpu.h COOP_HOOKED_V3): the gates G1 to G8, the touch hooks of section 5 and the
// stand-in hooks of section 9. Each phase gives its own their behaviour; until then they let the game run as is.
int coop_ctn_sender_entry(uint64_t group);
int coop_ctn_driven(uint64_t a);
int coop_phase0_hook(Cpu *c, uint64_t addr);
int coop_ab_force_inert(void);
static __thread int v3_inner, in_follow_sender, in_follow_cannon;
static _Atomic uint32_t sender_dropped, shots_kept;
static uint64_t v3_node_actor(uint64_t node) {   // an AI node's actor ([[node +8] +8] +0x1f8)
    return node ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(node + 8) + 8) + 0x1f8) : 0;
}
// The hit filter of the device toggle (main+0x1d38a00, x0 = the device, result in w0): it walks the device's contact
// records (list [[[device +0x228] +0x428] +0x50]: base +0x10, count min(+8, +0x18), 0x1c0 bytes each) and answers 1 when
// one is a weapon, shield or arrow contact of a Player. The attacker of a record is the actor of its handle at +0x60
// (who owns the other body: the weapon), or, when byte +0x94 bit 0 is set, of the handle at +0x78 (the weapon's
// topmost owner: who wields it). A handle is {+8 reference, +0x10 serial}; the reference's +0x48 is the serial while it
// is good and its +0x40 the actor. Research notes sync-v3/m2/p6/hit-attacker.
// Another player's stand-in swings in this game too, and its weapon reaches the real devices here; the same swing in
// its own game is sent as the state wanted. So a hit whose every contact is a stand-in's is no hit here: counted once,
// where the player is. (A frame in which a stand-in's and this Link's contacts are both on one device is taken as this
// Link's; the three receiver-side toggle copies read no actor and are not covered.)
int coop_players_all(uint64_t *out, int max);
static uint64_t hnd_actor(uint64_t h) {
    int32_t serial = -1, have = 0, st = 0;
    uint64_t ref = coop_rd_ptr(h + 8);
    if (!ref || !coop_rd(h + 0x10, &serial, 4) || serial == -1 || !coop_rd(ref + 0x48, &have, 4) || have != serial) return 0;
    uint64_t a = coop_rd_ptr(ref + 0x40);
    return a && coop_rd(a + 0x24, &st, 4) && (st < 7 || st > 11) ? a : 0;
}
// Who holds or shot a: the first four owner links of main+0x1d19380, in its order (research notes sync-v3/m2/p6/
// hit-attacker, README section on owner_root: weapon +0x208/+0x20, shooter link +0x508/+0x530, linked holder
// +0x440/+0x70, comp #36 +0x120/+0x2f0; the third and fourth were swapped here, review 1 finding 50). Not reproduced:
// the game takes the third only when [a +0x3e8] answers a type test (its virtual call not read), and its fifth source.
static uint64_t owner_step(uint64_t a) {
    static const uint32_t link[4][2] = {{0x208, 0x20}, {0x508, 0x530}, {0x440, 0x70}, {0x120, 0x2f0}};
    uint64_t t = a ? coop_rd_ptr(a + 0x228) : 0;
    for (int k = 0; t && k < 4; k++) {
        uint64_t comp = coop_rd_ptr(t + link[k][0]), o = comp ? hnd_actor(comp + link[k][1]) : 0;
        if (o) return o;
    }
    return 0;
}
static int contact_of_standin(uint64_t rec, const uint64_t *st, int n) {
    uint8_t f94 = 0;
    uint64_t a = hnd_actor(rec + 0x60), b = coop_rd(rec + 0x94, &f94, 1) && (f94 & 1) ? hnd_actor(rec + 0x78) : 0;
    for (int i = 0; i < n; i++) if (st[i] == a || st[i] == b) return 1;
    for (int step = 0; a && step < 4; step++) {
        a = owner_step(a);
        for (int i = 0; a && i < n; i++) if (st[i] == a) return 1;
    }
    return 0;
}
static _Atomic uint32_t standin_hits;
static int only_standin_contacts(uint64_t victim) {
    uint64_t st[8];
    int n = coop_players_all(st, 8);
    uint64_t t = victim ? coop_rd_ptr(victim + 0x228) : 0, atk = t ? coop_rd_ptr(t + 0x428) : 0, l = atk ? coop_rd_ptr(atk + 0x50) : 0;
    uint32_t cap = 0, cnt = 0;
    uint64_t base = l ? coop_rd_ptr(l + 0x10) : 0;
    if (n <= 0 || !base || !coop_rd(l + 8, &cap, 4) || !coop_rd(l + 0x18, &cnt, 4)) return 0;
    if (cnt > cap) cnt = cap;
    if (!cnt || cnt > 64) return 0;
    for (uint32_t k = 0; k < cnt; k++) if (!contact_of_standin(base + (uint64_t)k * 0x1c0, st, n)) return 0;
    return 1;
}
int coop_ctn_part(uint64_t a), coop_ctn_follows(uint64_t a), coop_is_copy(uint64_t a);
int coop_own_sent_objects(uint64_t *out, int max);
static int synced_device(uint64_t a) {
    int coop_ent_is(uint64_t a);   // (an entity, owned here or not: loose devices are entities, in no mirror table)
    if (coop_ent_is(a) || coop_ctn_part(a) || coop_ctn_follows(a) || coop_is_copy(a)) return 1;
    uint64_t own[256];
    int n = coop_own_sent_objects(own, 256);
    for (int i = 0; i < n; i++) if (own[i] == a) return 1;
    return 0;
}
void coop_ctn_note_fuse(uint64_t node, uint64_t actor);
// (Probe C, below) the first live PlayerAttackGrave: with no stand-in in a one-game run, this game's Link's own
static void grave_find_fn(uint64_t a, void *arg) {
    char nm[48];
    if (!*(uint64_t *)arg && !strcmp(coop_actor_name(a, nm, sizeof nm), "PlayerAttackGrave")) *(uint64_t *)arg = a;
}
int coop_life_v3(Cpu *c, uint64_t off) {
    if (off == 0x1d38a00) {
        static __thread int inner;
        if (inner) { inner = 0; return 0; }
        uint64_t victim = c->x[0];
        inner = 1;
        c->pc = MOD_MAIN_BASE + off;
        rt_dispatch(c);
        // (only on a device the core syncs: a part of a build, a lone device followed here, or an object the object
        // mirror sends or copies. A device the map placed in each game is its own in each, and a stand-in's hit there
        // is the hit its player made in that game too: review 1 finding 85)
        if ((c->x[0] & 1) && synced_device(victim) && only_standin_contacts(victim)) {
            if (atomic_fetch_add(&standin_hits, 1) < 8) rt_log("coop: contraption: a stand-in's hit on a device here is not taken as a hit (its own game sends it)");
            c->x[0] = 0;
        }
        return 1;
    }
    if (off == 0x2474478) { coop_ctn_note_fuse(c->x[0], v3_node_actor(c->x[0])); return 0; }
    // The glue tick main+0x1d67060 (x0 the glue's state, entry +0x558; x2, x3 the two bodies). A body whose +0x68 has bit
    // 24 set gets no graph node from main+0xa2d39c, so a bond on it joins no group (research notes sync-v3/run5/attach,
    // section 2); a copy's body has it (coop_bonds.c, cause not found), and the game's glue never clears it, so a glue
    // with a copy or a part made here from a record made no build (plan 44.3, note 20). Cleared here, as coop_bonds.c and
    // bond_queue do, only on the body of a live actor (a body torn down keeps it and has no graph id). Then the tick runs,
    // and the glue's end is logged: made, or aborted with its time and progress (state +0x34 done, +0x28, +0x2c).
    // The glue entry's upkeep main+0x1d62f44 (x0 the entry), every frame from the SPR update: it releases the glue
    // unless both bodies have +0x68 bit 10 set and bit 26 clear. Bit 26 is a one-step "teleported" latch (bit 25, set by
    // an applied transform request, copied by the body's post-step update), and the object mirror teleports its copies,
    // so a glue onto a copy of another player's object was cancelled at once (plan 47.4, note 26; research notes
    // sync-v3/run7/bit26, option B). On a copy's body bit 26 is cleared here, in the upkeep itself, so the order of the
    // physics step and this update in a frame does not matter; a glue between two of the game's own bodies keeps the
    // game's rule. The bits of a copy's body are logged for the first glues (why it stays set is not read: probe).
    if (off == 0x1d62f44) {
        uint64_t bodies[2] = {coop_guest_call(c, MOD_MAIN_BASE + 0x1d61b08, c->x[0], 0, 0, 0), coop_guest_call(c, MOD_MAIN_BASE + 0x1d61b5c, c->x[0], 0, 0, 0)};
        for (int k = 0; k < 2; k++) {
            uint64_t f68 = 0, a = bodies[k] ? hnd_actor(coop_rd_ptr(bodies[k] + 0x110) + 0x18) : 0;
            int coop_is_copy(uint64_t a);
            if (!a || !coop_is_copy(a) || !coop_rd(bodies[k] + 0x68, &f68, 8) || !(f68 >> 26 & 1)) continue;
            uint64_t req = coop_rd_ptr(bodies[k] + 0x60);
            uint32_t rq = 0;
            if (req) coop_rd(req + 0xd4, &rq, 4);
            static _Atomic int said;
            char nm[48];
            if (atomic_fetch_add(&said, 1) < 30)
                rt_log("coop: glue: a copy's body (%s) is marked teleported (+0x68 bits 10/15/25/26/41 %u%u%u%u%u, request +0xd4 %#x): bit 26 cleared for the glue",
                       coop_actor_name(a, nm, sizeof nm), (unsigned)(f68 >> 10 & 1), (unsigned)(f68 >> 15 & 1), (unsigned)(f68 >> 25 & 1),
                       (unsigned)(f68 >> 26 & 1), (unsigned)(f68 >> 41 & 1), rq);
            __atomic_fetch_and((uint64_t *)(uintptr_t)(bodies[k] + 0x68), ~(1ull << 26), __ATOMIC_SEQ_CST);
        }
        return 0;
    }
    if (off == 0x1d67060) {
        static __thread int inner;
        if (inner) { inner = 0; return 0; }
        uint64_t gs = c->x[0], bodies[2] = {c->x[2], c->x[3]};
        uint8_t was = 1;
        coop_rd(gs + 0x34, &was, 1);
        for (int k = 0; k < 2; k++) {
            uint64_t f68 = 0, a = bodies[k] ? hnd_actor(coop_rd_ptr(bodies[k] + 0x110) + 0x18) : 0;
            if (a && coop_rd(bodies[k] + 0x68, &f68, 8) && (f68 >> 24 & 1)) {
                __atomic_fetch_and((uint64_t *)(uintptr_t)(bodies[k] + 0x68), ~(1ull << 24), __ATOMIC_SEQ_CST);
                static _Atomic int said;
                char nm[48];
                if (atomic_fetch_add(&said, 1) < 12) rt_log("coop: glue: body %d of a glue (%s) had +0x68 bit 24: cleared, so the bond joins the graph", k, coop_actor_name(a, nm, sizeof nm));
            }
        }
        inner = 1;
        c->pc = MOD_MAIN_BASE + off;
        rt_dispatch(c);
        uint8_t done = 0;
        float el = 0, pr = 0;
        coop_rd(gs + 0x34, &done, 1), coop_rd(gs + 0x28, &el, 4), coop_rd(gs + 0x2c, &pr, 4);
        if (!was && done) {
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: glue: a glue ended after %.2f s, progress %.2f (%s)", el, pr, pr > 0.5f ? "past the pull: made, or the bond maker refused" : el > 1.5f ? "timed out" : "aborted by a test");
            // The tick's tests, read as it read them (research notes sync-v3/run5/attach, section 1): the joint (state +8),
            // both bodies, actor A's and B's links (entry = state - 0x558, +0x420 and +0x488), the two groups' member counts
            // (SPR +0x28 -> +0x58, 1 with none; 22 together refuse), SPR A +0x24 & 0x2380, SPR B +0x150 bit 4, and both
            // bodies' +0x68 bits 10, 24, 26 (the entry is released unless bit 10 is set and 26 clear). Plan 47.3, note 23.
            if (pr <= 0.5f && el <= 1.5f) {
                uint64_t entry = gs - 0x558, aa = hnd_actor(entry + 0x420), ab = hnd_actor(entry + 0x488);
                uint64_t sa = aa ? coop_rd_ptr(coop_rd_ptr(aa + 0x228) + 0x480) : 0, sb = ab ? coop_rd_ptr(coop_rd_ptr(ab + 0x228) + 0x480) : 0;
                uint64_t ga = sa ? coop_rd_ptr(sa + 0x28) : 0, gb = sb ? coop_rd_ptr(sb + 0x28) : 0, f68a = 0, f68b = 0;
                int32_t na = 1, nb = 1;
                uint32_t a24 = 0, b150 = 0;
                if (ga) coop_rd(ga + 0x58, &na, 4);
                if (gb) coop_rd(gb + 0x58, &nb, 4);
                if (sa) coop_rd(sa + 0x24, &a24, 4);
                if (sb) coop_rd(sb + 0x150, &b150, 4);
                if (bodies[0]) coop_rd(bodies[0] + 0x68, &f68a, 8);
                if (bodies[1]) coop_rd(bodies[1] + 0x68, &f68b, 8);
                char na_s[48] = "", nb_s[48] = "";
                rt_log("coop: glue: its tests: joint %d, bodies %d %d, actors %s / %s, SPR %d %d, counts %d + %d, A +0x24 & 0x2380 = %#x, B +0x150 bit 4 = %u, "
                       "body A +0x68 bits 10/24/26 %u%u%u, body B %u%u%u",
                       coop_rd_ptr(gs + 8) != 0, bodies[0] != 0, bodies[1] != 0, aa ? coop_actor_name(aa, na_s, sizeof na_s) : "none",
                       ab ? coop_actor_name(ab, nb_s, sizeof nb_s) : "none", sa != 0, sb != 0, na, nb, a24 & 0x2380, b150 >> 4 & 1,
                       (unsigned)(f68a >> 10 & 1), (unsigned)(f68a >> 24 & 1), (unsigned)(f68a >> 26 & 1), (unsigned)(f68b >> 10 & 1),
                       (unsigned)(f68b >> 24 & 1), (unsigned)(f68b >> 26 & 1));
            }
        }
        return 1;
    }   // (a time bomb's fuse node: coop_ctn.c)
    // The group's on/off sender (x0 = group). On a build another game runs it sends nothing here: its rules (some
    // devices on and some off: ON to all; a hit while one is off: ON to all; the gauge cannot pay: OFF) would switch
    // a copy against the game that runs it, whose state comes by STATE. The sender still runs, so the group flags it
    // consumes are consumed; each message it queues (main+0x2b76c34) is dropped. Research notes
    // sync-v3/m2/p5/setoff-not-taking, section 3.
    if (off == 0x32eb90) {
        if (v3_inner) { v3_inner = 0; return 0; }
        if (!coop_ctn_sender_entry(c->x[0])) return 0;
        v3_inner = 1, in_follow_sender = 1;
        c->pc = MOD_MAIN_BASE + off;
        rt_dispatch(c);
        in_follow_sender = 0;
        return 1;
    }
    if (off == 0x2b76c34) {
        {   // The Earthwake on a stand-in (coop_players.c, "The Earthwake"): the burst and end messages this Link's node
            // queues to its grave, on this Link's channel, are counted for the other games. One compare first: this
            // function queues every actor message.
            uint64_t coop_players_ew_channel(void);
            void coop_players_grave_msg(uint64_t channel, uint32_t id);
            uint64_t ch = coop_players_ew_channel();
            uint32_t h2[2] = {0, 0};
            if (ch && c->x[0] == ch && c->x[1] && coop_rd(c->x[1], h2, 8)) coop_players_grave_msg(c->x[0], h2[1]);
        }
        {   // (record, TOTK_COOP_DEBUG=1) Probe C for the Earthwake on the stand-in (research players/P1 section 5.4):
            // the burst message 0x7691000b ("shoot spike") and 0x7691000c ("cancel spike") as the caster's own game
            // sends them to its PlayerAttackGrave: the channel (x0) beside this Link's +0x378, header word 0 beside the
            // live grave's id (+0x380), the payload (x2) and the caller. Fix B sends the same to the stand-in's grave.
            // First 10, read-only; the header is read with coop_rd, so a null x1 is no fault.
            int coop_debug(void);   // coop_sess.c
            uint32_t hdr[2] = {0, 0};
            static _Atomic int said_g;
            if (coop_debug() && c->x[1] && coop_rd(c->x[1], hdr, 8) && (hdr[1] == 0x7691000bu || hdr[1] == 0x7691000cu) &&
                atomic_fetch_add(&said_g, 1) < 10) {
                void coop_actors_live(void (*fn)(uint64_t actor, void *arg), void *arg);   // coop_world.c
                uint64_t grave = 0;
                coop_actors_live(grave_find_fn, &grave);
                uint32_t gid = 0;
                if (grave) coop_rd(grave + 0x380, &gid, 4);
                uint64_t me = coop_player_actor();
                rt_log("coop: probe: grave message %#x: channel %llx (this Link +0x378 = %llx), word 0 %u (the grave's +0x380 = %u), "
                       "payload %llx, caller %llx",
                       hdr[1], (unsigned long long)c->x[0], (unsigned long long)(me ? me + 0x378 : 0), hdr[0], gid,
                       (unsigned long long)c->x[2], (unsigned long long)(c->x[30] - MOD_MAIN_BASE));
            }
        }
        if (!in_follow_sender) return 0;
        atomic_fetch_add(&sender_dropped, 1);
        c->x[0] = 0;
        return 1;
    }
    // The wheel's inert test (the call that returns to main+0x22fa5e8): true for the one run that puts a followed
    // wheel's motors off (coop_autobuild.c, the wheel node)
    if (off == 0x1c02914) {
        if (!coop_ab_force_inert() || c->x[30] - MOD_MAIN_BASE != 0x22fa5e8) return 0;
        c->x[0] = 1;
        return 1;
    }
    if (off == 0x22fa1b0) return coop_phase0_hook(c, MOD_MAIN_BASE + off);
    // A followed stake does not pin itself to this game's ground (main+0x2215364, x0 = its node, points its
    // "ToGround" constraint at the body it hit): where it runs it is pinned, and its pose comes from there.
    if (off == 0x2215364) return coop_ctn_driven(v3_node_actor(c->x[0]));
    // A followed cannon shoots no ball here: its fire function (main+0x224e690, x0 = its node) runs, and the one call
    // that launches a ball, Shooter::shoot main+0x1bf8df4, answers "none to take" (-1) inside it. The ball is the
    // object of the game that runs the cannon. Research notes sync-v3/m2/p5/spawns.
    if (off == 0x224e690) {
        if (v3_inner) { v3_inner = 0; return 0; }
        if (!coop_ctn_driven(v3_node_actor(c->x[0]))) return 0;
        v3_inner = 1, in_follow_cannon = 1;
        c->pc = MOD_MAIN_BASE + off;
        rt_dispatch(c);
        in_follow_cannon = 0;
        return 1;
    }
    if (off == 0x1bf8df4) {
        // (the Shooter's prepare asked by a copy's action: refused with -1, coop_enemy_act.c; the owner's comes by the shot replay)
        { void en_eu_force(Cpu *c); en_eu_force(c); }   // (the copy's replay of an EU arrow prepare: its owner's index, coop_enemy_shot.c)
        if (tl_act_actor && en_act_refuse(c, off)) return 1;
        if (!in_follow_cannon) {   // (the Shooter of what a stand-in has fused: coop_players.c, as the deaths above)
            int coop_fuse_held_att(uint64_t a);
            uint64_t a = coop_rd_ptr(c->x[0] + 0x18);
            int coop_fuse_may_shoot(uint64_t a);   // coop_ent_fuse.c: the beam, held otherwise
            if (!a || !coop_fuse_held_att(a) || coop_fuse_may_shoot(a)) return 0;
            static _Atomic int said;
            char nm[48];
            if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: fuse: a stand-in's fused %s would shoot here: nothing to shoot", coop_actor_name(a, nm, sizeof nm));
            c->x[0] = 0xffffffffull;
            return 1;
        }
        atomic_fetch_add(&shots_kept, 1);
        c->x[0] = 0xffffffffull;   // (the 32-bit -1 the function answers, zero-extended: finding 88)
        return 1;
    }
    return 0;
}

// I16 (entity-sync.md section 9): a stand-in never collides with a contraption part, in any game. The game
// decides every body pair through one predicate, main+0x40a240(filter, record A, record B, flags) -> 1 collide / 0 not.
// Its two callers pass each body's collision filter record: main+0x6ab7d8 [body+0x140] + 8 (the first physics world),
// main+0x75fc94 [body+0x148] + 8 (the second, for a body with flag bit 5 at +0x68). The hook answers 0 for a pair of
// one stand-in body and one part body and leaves every other pair to the game: the stand-in still stands on the ground
// and the parts still meet everything else.
//
// "A stand-in body" is every rigid body of the stand-in's Player actor and of the gear actors it holds (sword, shield
// and bow are actors of their own, each with a solid body warped to the hand every frame). A Player's bodies are not
// one pointer: its physics object Ctl = [[[actor+0x228]+0x50]+0x20] holds a main body, a character controller's body,
// a named body list, entity sets, sensor sets, a provider of more sets and an extra holder with two lists, and the
// game's own "every body of this actor" walk main+0x3cc9b4 (with main+0x2962c58) visits them all. all_bodies below is
// that walk, read instruction by instruction (research notes player-physics/all_bodies.c, where each line carries the
// address it was read at). The first version of this veto listed [Ctl+0x150] alone; a second body of the stand-in's
// then arrived inside a build's steering stick, pushed it out of its place and held it there until the stick's bond
// strained through and the game removed it (plan section 28; research notes physics/README.md section 8).
// The same walk lists the parts' bodies.
//
// The two sets of record holders are rebuilt four times a second from the co-op tick (coop_life_veto_rebuild) and read
// here, on physics job threads, without a lock: two buffers and an index, each with a small bit filter in front so
// that the predicate, which runs for every pair the engine considers, costs two bit tests when neither body is a
// stand-in's. A remote player's weight on a build is not given by its stand-in's body (plan 9: an explicit force, P6).
#define VETO_S 384
#define VETO_P 2560
// d: the record holders of the copies this game drives (followers not asked for). Two of them never collide here:
// where each is, is its owner's world's result, contacts included; a contact between two copies here only pushes
// one off its owner's pose (a copy carried past a resting one knocked it 61 degrees over in the other game alone).
// m: those of d that the drive is moving now (not at rest). A pair of two copies is refused only when one of them is
// in m: two resting copies meet as their owners' objects do (a fan that rolled against its neighbour rests on it; with
// every pair refused its copy had nothing to lean on and could not stay where its owner's lay, in every bench run).
// so, po, dn: the actor each record of s, p and d is of (a gear actor's records name the stand-in that holds it), for
// the log of which pairs were refused (veto_note).
static struct {
    uint64_t s[VETO_S], p[VETO_P], d[VETO_P], m[VETO_P], sbits[4], pbits[16], dbits[16], so[VETO_S], po[VETO_P], dn[VETO_P];
    uint64_t g[VETO_S], gbits[4], go[VETO_S];   // (g: the records of the actors kept out of reach, every pair of theirs refused: coop_disguise.c; go: the actor of each)
    uint64_t l[VETO_S], lbits[4];   // (l: follow mode, this game's own Link's records: none of its pairs with a stand-in's record, s, collides)
    int ns, np, nd, nm, ng, nl, nsl;
} veto_buf[2];
static _Atomic uint32_t veto_ghost;   // (pairs refused for a record of g)
static _Atomic uint32_t veto_follow;  // (pairs of this Link and a stand-in refused, follow mode)
uint32_t coop_life_veto_follow_count(void) { return atomic_load(&veto_follow); }
static _Atomic int veto_cur = -1;
static _Atomic uint32_t veto_count, veto_seen;   // pairs refused; pairs with a stand-in body at all
static _Atomic uint32_t veto_copies;             // pairs of two driven copies refused
static unsigned veto_hash(uint64_t h) { return (unsigned)((h >> 4) ^ (h >> 13)); }
static int veto_has(const uint64_t *l, int n, uint64_t v) {
    for (int i = 0; i < n; i++) if (l[i] == v) return 1;
    return 0;
}
static int veto_at(const uint64_t *l, int n, uint64_t v) {
    for (int i = 0; i < n; i++) if (l[i] == v) return i;
    return -1;
}
// Which pairs of actors the veto keeps apart, for the log: a pair refused is noted here (on the physics job threads:
// a flag taken without waiting; a note that cannot have it is counted and dropped), and the rebuild on the game thread
// says when a pair is first refused and when it has not been asked for 2 s, with how often it was refused.
// kind 0: a stand-in and a part; 1: two copies this game drives.
#define VP_N 48
static struct { uint64_t a, b; uint32_t n; int64_t first_us, last_us; uint8_t kind, said; } vpair[VP_N];
static atomic_flag vp_busy = ATOMIC_FLAG_INIT;
static _Atomic uint32_t vp_dropped;
static void veto_note(int kind, uint64_t a, uint64_t b) {
    if (!a || !b) return;
    if (kind && a > b) { uint64_t t = a; a = b, b = t; }
    if (atomic_flag_test_and_set_explicit(&vp_busy, memory_order_acquire)) { atomic_fetch_add_explicit(&vp_dropped, 1, memory_order_relaxed); return; }
    int64_t now = frame_step_world_us();
    int at = -1, fr = -1;
    for (int i = 0; i < VP_N && at < 0; i++) {
        if (vpair[i].a == a && vpair[i].b == b && vpair[i].kind == kind) at = i;
        else if (!vpair[i].a && fr < 0) fr = i;
    }
    if (at >= 0) vpair[at].n++, vpair[at].last_us = now;
    else if (fr >= 0) vpair[fr].a = a, vpair[fr].b = b, vpair[fr].kind = (uint8_t)kind, vpair[fr].n = 1, vpair[fr].first_us = vpair[fr].last_us = now, vpair[fr].said = 0;
    else atomic_fetch_add_explicit(&vp_dropped, 1, memory_order_relaxed);
    atomic_flag_clear_explicit(&vp_busy, memory_order_release);
}
static void veto_pairs_say(int64_t now) {
    const char *coop_ent_label(uint64_t actor, char *buf, int n);   // coop_ent_log.c
    struct { uint64_t a, b; uint32_t n; int64_t first_us, last_us; uint8_t kind, begin; } say[VP_N];
    int ns = 0;
    while (atomic_flag_test_and_set_explicit(&vp_busy, memory_order_acquire)) plat_yield();
    for (int i = 0; i < VP_N; i++) {
        if (!vpair[i].a) continue;
        // (2 s: the game asks for a pair that stays close in bursts under a second apart; at 0.5 s a stand-in beside
        // three fans made six lines a second, a bench run)
        int end = now - vpair[i].last_us > 2000000 || now < vpair[i].last_us;
        if (vpair[i].said && !end) continue;
        say[ns].a = vpair[i].a, say[ns].b = vpair[i].b, say[ns].n = vpair[i].n, say[ns].first_us = vpair[i].first_us, say[ns].last_us = vpair[i].last_us;
        say[ns].kind = vpair[i].kind, say[ns].begin = !vpair[i].said, ns++;
        if (end) vpair[i].a = 0;
        else vpair[i].said = 1;
    }
    atomic_flag_clear_explicit(&vp_busy, memory_order_release);
    for (int i = 0; i < ns; i++) {
        char la[96], lb[96];
        const char *why = say[i].kind ? "two copies, one of them moved by the drive" : "a stand-in and an entity";
        coop_ent_label(say[i].a, la, sizeof la), coop_ent_label(say[i].b, lb, sizeof lb);
        // (the game asks the predicate when it considers a pair; how often it asks again for a pair that stays close is
        // not read, so the second line says only that it has not asked for 2 s)
        if (say[i].begin) rt_log("coop: veto: %.2f s: the collision of %s with %s is refused here (%s)", say[i].first_us / 1e6, la, lb, why);
        else rt_log("coop: veto: %.2f s: %s with %s: not asked again for 2 s; refused %u times over %.1f s (%s)", now / 1e6, la, lb, say[i].n,
                    (say[i].last_us - say[i].first_us) / 1e6, why);
    }
    static int64_t dropped_said;
    uint32_t dr = atomic_load(&vp_dropped);
    if (dr && now - dropped_said > 10000000) dropped_said = now, rt_log("coop: veto: %u refusals so far were not noted by pair (the table was busy or full)", dr);
}
// ---- every rigid body of an actor (main+0x3cc9b4 and main+0x2962c58) ----
#define AB_CAP 256   // (ours: the game checks no count)
static __thread int ab_slots;   // (coop_life_entity_bodies: every entry kept at its place, a null one too, none merged)
static void ab_add(uint64_t *out, int *n, int max, uint64_t body) {
    if (ab_slots) { if (*n < max) out[(*n)++] = body; return; }
    if (!body) return;
    for (int i = 0; i < *n; i++) if (out[i] == body) return;
    if (*n < max) out[(*n)++] = body;
}
static void ab_set(uint64_t set, uint64_t *out, int *n, int max) {   // a body set: count +0x10, slots +0x18 of 0x18 bytes, body at slot +8
    int32_t cnt = 0;
    if (!set || !coop_rd(set + 0x10, &cnt, 4) || cnt <= 0) return;
    if (cnt > AB_CAP) cnt = AB_CAP;
    uint64_t slots = coop_rd_ptr(set + 0x18);
    for (int k = 0; slots && k < cnt; k++) ab_add(out, n, max, coop_rd_ptr(slots + (uint64_t)k * 0x18 + 8));
}
// entity sets (count Ctl+0x18, records Ctl+0x20) or sensor sets (Ctl+0x38, Ctl+0x40): the local ones, set = [record+8],
// then those of the provider [Ctl+0x128], asked as the game asks: count = vtable+0x80 / +0xa0 (provider), set =
// vtable+0xd0 / +0xe0 (provider, index past the local ones)
static void ab_sets(Cpu *c, uint64_t ctl, int sensor, uint64_t *out, int *n, int max) {
    uint64_t cnt_off = sensor ? 0x38 : 0x18, arr_off = sensor ? 0x40 : 0x20, v_count = sensor ? 0xa0 : 0x80, v_get = sensor ? 0xe0 : 0xd0;
    int32_t local = 0;
    if (!coop_rd(ctl + cnt_off, &local, 4) || local < 0) local = 0;
    int32_t total = local;
    uint64_t prov = coop_rd_ptr(ctl + 0x128), vt = prov ? coop_rd_ptr(prov) : 0;
    uint64_t f_count = vt ? coop_rd_ptr(vt + v_count) : 0, f_get = vt ? coop_rd_ptr(vt + v_get) : 0;
    if (f_count && f_get) total += (int32_t)coop_guest_call(c, f_count, prov, 0, 0, 0);
    if (total > AB_CAP) total = AB_CAP;
    uint64_t arr = coop_rd_ptr(ctl + arr_off);
    for (int32_t i = 0; i < total; i++) {
        uint64_t set;
        if (i < local) {
            uint64_t rec = arr ? coop_rd_ptr(arr + 8 * (uint64_t)i) : 0;
            set = rec ? coop_rd_ptr(rec + 8) : 0;
        } else
            set = coop_guest_call(c, f_get, prov, (uint32_t)(i - local), 0, 0);
        ab_set(set, out, n, max);
    }
}
// one of the extra holder's two lists: head link L+8, first link [L+0x10], link offset the int at L+0x1c, node = link -
// offset, body [node+8], next link [link+8]; the second list takes a node only when the u32 at its +0 is 2 or more
static void ab_list(uint64_t L, int need2, uint64_t *out, int *n, int max) {
    int32_t off = 0;
    if (!L) return;
    uint64_t head = L + 8, first = coop_rd_ptr(L + 0x10);
    if (!first || first == head || !coop_rd(L + 0x1c, &off, 4)) return;
    uint64_t node = first - (uint64_t)(int64_t)off, end = head - (uint64_t)(int64_t)off;
    for (int guard = 0; node != end && guard < AB_CAP; guard++) {
        uint64_t body = coop_rd_ptr(node + 8);
        uint32_t w = 0;
        if (body && (!need2 || (coop_rd(node, &w, 4) && w >= 2))) ab_add(out, n, max, body);
        uint64_t next = coop_rd_ptr(node + (uint64_t)(int64_t)off + 8);
        if (!next) return;
        node = next - (uint64_t)(int64_t)off;
    }
}
static int all_bodies(Cpu *c, uint64_t actor, uint64_t *out, int max) {
    int n = 0;
    uint64_t ctl = actor ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50) + 0x20) : 0;
    if (!ctl) return 0;
    ab_add(out, &n, max, coop_rd_ptr(ctl + 0x150));                       // the main body
    uint64_t H = coop_rd_ptr(ctl + 0x10), P = H ? coop_rd_ptr(H + 8) : 0;
    if (P) ab_add(out, &n, max, coop_rd_ptr(P + 0x18));                   // the character controller's
    int32_t hn = 0;
    if (H && coop_rd(H + 0x10, &hn, 4) && hn >= 1) {                      // the named list: count H+0x10, array H+0x18
        uint64_t arr = coop_rd_ptr(H + 0x18);
        for (int i = 0; arr && i < hn && i < AB_CAP; i++) ab_add(out, &n, max, coop_rd_ptr(arr + 8 * (uint64_t)i));
    }
    ab_sets(c, ctl, 0, out, &n, max);
    ab_sets(c, ctl, 1, out, &n, max);
    uint64_t X = coop_rd_ptr(ctl + 0x160);                                // the extra holder
    if (X) ab_list(coop_rd_ptr(X + 8), 0, out, &n, max), ab_list(coop_rd_ptr(X + 0x10), 1, out, &n, max);
    return n;
}
int coop_life_bodies(Cpu *c, uint64_t actor, uint64_t *out, int max) { return all_bodies(c, actor, out, max); }   // (the enemy sync's riders, coop_enemy_copy.c)
// An actor's bodies by slot, in an order every game has the same: the main body, the controller's, the named array and
// the entity sets, each an array walked by its index, the sets those of the pack's ControllerSetParam in its order
// (local ones, then the provider's by the game's own index) [read: all_bodies' sources; inferred: each array is filled
// in the pack's order, as the files are]. Every entry keeps its slot: a null one is a 0 there and a body in two slots is
// in both, so one game's missing body moves no other body's slot (the lead's review: a de-duplicated list shifted every
// later index). Left out: the sensor sets and the extra holder's two linked lists, whose order is the order their nodes
// were added in, which this does not show to be the same in every game. A sky dragon's 31 bodies (its
// RigidBodyControllerEntityParam Enemy_Dragon_Body) are an entity set. For the dragons' riders (coop_dragon.c), which
// log the list in each game to check the order.
int coop_life_entity_bodies(Cpu *c, uint64_t actor, uint64_t *out, int max) {
    int n = 0;
    uint64_t ctl = actor ? coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(actor + 0x228) + 0x50) + 0x20) : 0;
    if (!ctl) return 0;
    ab_slots = 1;
    ab_add(out, &n, max, coop_rd_ptr(ctl + 0x150));
    uint64_t H = coop_rd_ptr(ctl + 0x10), P = H ? coop_rd_ptr(H + 8) : 0;
    if (P) ab_add(out, &n, max, coop_rd_ptr(P + 0x18));
    int32_t hn = 0;
    if (H && coop_rd(H + 0x10, &hn, 4) && hn >= 1) {
        uint64_t arr = coop_rd_ptr(H + 0x18);
        for (int i = 0; arr && i < hn && i < AB_CAP; i++) ab_add(out, &n, max, coop_rd_ptr(arr + 8 * (uint64_t)i));
    }
    ab_sets(c, ctl, 0, out, &n, max);
    ab_slots = 0;
    return n;
}
// the record holders of every body of an actor, of both physics worlds
// (of: when given, of[i] is set to `who` for each record added: the actor the log names for it)
static int actor_holders(Cpu *c, uint64_t a, uint64_t *out, int n, int max, uint64_t *of, uint64_t who) {
    uint64_t b[96];
    int nb = all_bodies(c, a, b, 96);
    for (int i = 0; i < nb; i++)
        for (int w = 0; w < 2; w++) {
            uint64_t h = coop_rd_ptr(b[i] + (w ? 0x148 : 0x140));
            if (h && n < max && !veto_has(out, n, h)) { if (of) of[n] = who; out[n++] = h; }
        }
    return n;
}
void coop_life_veto_rebuild(Cpu *c, const uint64_t *parts, int nparts, const uint64_t *driven, int ndriven, const uint64_t *moving, int nmoving) {
    static int64_t last;
    int64_t now = frame_step_world_us();
    // (the caller's 0.1 s is the period; this one, on the world clock, only keeps a paused game from rebuilding. Two
    // gates of 0.25 s each on two clocks made the lists up to 0.5 s old, longer than the hold after a placement.)
    if (now - last < 50000 && now >= last) return;
    last = now;
    int coop_players_all(uint64_t *out, int max);
    uint64_t coop_eq_row_ref(uint64_t actor, int row);
    uint64_t sa[8];
    int nsa = coop_players_all(sa, 8), w = atomic_load(&veto_cur) == 0 ? 1 : 0, gear = 0;
    int ns = 0, np = 0, nd = 0;
    veto_pairs_say(now);
    for (int i = 0; i < ndriven; i++) nd = actor_holders(c, driven[i], veto_buf[w].d, nd, VETO_P, veto_buf[w].dn, driven[i]);
    memset(veto_buf[w].dbits, 0, sizeof veto_buf[w].dbits);
    for (int i = 0; i < nd; i++) { unsigned h = veto_hash(veto_buf[w].d[i]) & 1023; veto_buf[w].dbits[h >> 6] |= 1ull << (h & 63); }
    int nm = 0;
    for (int i = 0; i < nmoving; i++) nm = actor_holders(c, moving[i], veto_buf[w].m, nm, VETO_P, NULL, 0);
    veto_buf[w].nm = nm;
    veto_buf[w].nd = ndriven >= 2 && nm ? nd : 0;
    for (int i = 0; i < nsa; i++) {
        ns = actor_holders(c, sa[i], veto_buf[w].s, ns, VETO_S, veto_buf[w].so, sa[i]);
        for (int row = 0; row < 24; row++) {   // the gear actors it holds (EquipmentUser rows, as coop_players.c reads them)
            uint64_t ref = coop_eq_row_ref(sa[i], row), item = ref ? coop_rd_ptr(ref + 0x40) : 0;
            if (item && item != sa[i]) ns = actor_holders(c, item, veto_buf[w].s, ns, VETO_S, veto_buf[w].so, sa[i]), gear++;
        }
    }
    for (int i = 0; i < nparts; i++) np = actor_holders(c, parts[i], veto_buf[w].p, np, VETO_P, veto_buf[w].po, parts[i]);
    memset(veto_buf[w].sbits, 0, sizeof veto_buf[w].sbits), memset(veto_buf[w].pbits, 0, sizeof veto_buf[w].pbits);
    for (int i = 0; i < ns; i++) { unsigned h = veto_hash(veto_buf[w].s[i]) & 255; veto_buf[w].sbits[h >> 6] |= 1ull << (h & 63); }
    for (int i = 0; i < np; i++) { unsigned h = veto_hash(veto_buf[w].p[i]) & 1023; veto_buf[w].pbits[h >> 6] |= 1ull << (h & 63); }
    veto_buf[w].ns = ns && np ? ns : 0, veto_buf[w].np = np;
    {   // Follow mode (coop_follow.c): the two Links are one place, and each game's stand-in of the other is held still
        // (motion type 0) at the other's Link. Its body and this Link's then pushed each other apart: both games' Links
        // were shoved 0.3 m off every put and stood 0.68 m apart, two capsules' width (build/follow-ready1: game A's
        // Link, standing with no input, moved 0.3 m at each of B's puts onto it). So in follow mode no body of this
        // Link or of the gear it holds (its EquipmentUser rows, as the stand-ins' are read above) collides with any
        // of a stand-in's or its gear's.
        uint64_t coop_follow_link(void), me = coop_follow_link();
        int nl = me && ns ? actor_holders(c, me, veto_buf[w].l, 0, VETO_S, NULL, 0) : 0;
        for (int row = 0; nl && row < 24; row++) {
            uint64_t ref = coop_eq_row_ref(me, row), item = ref ? coop_rd_ptr(ref + 0x40) : 0;
            if (item && item != me) nl = actor_holders(c, item, veto_buf[w].l, nl, VETO_S, NULL, 0);
        }
        memset(veto_buf[w].lbits, 0, sizeof veto_buf[w].lbits);
        for (int i = 0; i < nl; i++) { unsigned h = veto_hash(veto_buf[w].l[i]) & 255; veto_buf[w].lbits[h >> 6] |= 1ull << (h & 63); }
        veto_buf[w].nl = nl, veto_buf[w].nsl = nl ? ns : 0;
    }
    {   // (the actors kept out of reach: a disguised Yiga hidden here, coop_disguise.c; every contact pair of theirs refused)
        int coop_disguise_ghosts(uint64_t *out, int max);
        uint64_t ga[16];
        int nga = coop_disguise_ghosts(ga, 16), ng = 0;
        for (int i = 0; i < nga; i++) ng = actor_holders(c, ga[i], veto_buf[w].g, ng, VETO_S, veto_buf[w].go, ga[i]);
        memset(veto_buf[w].gbits, 0, sizeof veto_buf[w].gbits);
        for (int i = 0; i < ng; i++) { unsigned h = veto_hash(veto_buf[w].g[i]) & 255; veto_buf[w].gbits[h >> 6] |= 1ull << (h & 63); }
        veto_buf[w].ng = ng;
    }
    atomic_store(&veto_cur, (ns && np) || veto_buf[w].nd || veto_buf[w].ng || veto_buf[w].nl ? w : -1);
    static int64_t said;
    if (now - said > 10000000 && ns && np) {
        said = now;
        rt_log("coop: i16: %d bodies' records of %d stand-ins and %d gear actors kept off %d records of %d contraption parts; %u pairs refused so far, "
               "%u stand-in pairs looked at; %d records of %d driven copies kept off each other, %u pairs refused", ns, nsa, gear, np, nparts,
               atomic_load(&veto_count), atomic_load(&veto_seen), nd, ndriven, atomic_load(&veto_copies));
    }
}
// (coop_disguise.c) an actor kept out of reach is gone or no longer hidden: its records leave the lists now, not at the
// next rebuild, so a record the game frees and gives to another actor meanwhile refuses none of that actor's pairs. A
// record is only compared, never read through; a zeroed one matches no pair (a pair's record is never 0).
void coop_life_veto_ghost_drop(uint64_t actor) {
    for (int w = 0; w < 2; w++)
        for (int i = 0; i < veto_buf[w].ng && i < VETO_S; i++)
            if (veto_buf[w].go[i] == actor) __atomic_store_n(&veto_buf[w].g[i], 0, __ATOMIC_RELEASE);
}
uint32_t coop_life_veto_ghost_count(void) { return atomic_load(&veto_ghost); }
int coop_life_veto(Cpu *c) {   // main+0x40a240's entry: 1 when the pair is refused (x0 = 0, the caller reads no collision)
    int cur = atomic_load_explicit(&veto_cur, memory_order_acquire);
    if (cur < 0) return 0;
    const uint64_t ha = c->x[1] - 8, hb = c->x[2] - 8;
    if (veto_buf[cur].ng) {   // a record of an actor kept out of reach: every pair of it refused (coop_disguise.c)
        const uint64_t *gb = veto_buf[cur].gbits;
        unsigned ga = veto_hash(ha) & 255, gq = veto_hash(hb) & 255;
        if ((((gb[ga >> 6] >> (ga & 63)) & 1) && veto_at(veto_buf[cur].g, veto_buf[cur].ng, ha) >= 0) ||
            (((gb[gq >> 6] >> (gq & 63)) & 1) && veto_at(veto_buf[cur].g, veto_buf[cur].ng, hb) >= 0)) {
            atomic_fetch_add_explicit(&veto_ghost, 1, memory_order_relaxed);
            c->x[0] = 0;
            return 1;
        }
    }
    if (veto_buf[cur].nd) {   // two copies this game drives
        const uint64_t *db = veto_buf[cur].dbits;
        unsigned da = veto_hash(ha) & 1023, dq = veto_hash(hb) & 1023;
        int ia, ib;
        if (((db[da >> 6] >> (da & 63)) & 1) && ((db[dq >> 6] >> (dq & 63)) & 1) && (ia = veto_at(veto_buf[cur].d, veto_buf[cur].nd, ha)) >= 0 &&
            (ib = veto_at(veto_buf[cur].d, veto_buf[cur].nd, hb)) >= 0 &&
            (veto_has(veto_buf[cur].m, veto_buf[cur].nm, ha) || veto_has(veto_buf[cur].m, veto_buf[cur].nm, hb))) {
            atomic_fetch_add_explicit(&veto_copies, 1, memory_order_relaxed);
            // (two bodies of one actor are no pair to name)
            if (veto_buf[cur].dn[ia] != veto_buf[cur].dn[ib]) veto_note(1, veto_buf[cur].dn[ia], veto_buf[cur].dn[ib]);
            c->x[0] = 0;
            return 1;
        }
    }
    if (veto_buf[cur].nl) {   // follow mode: this Link with a stand-in (above, in coop_life_veto_rebuild)
        const uint64_t *lb = veto_buf[cur].lbits, *sb = veto_buf[cur].sbits;
        unsigned la = veto_hash(ha) & 255, lq = veto_hash(hb) & 255;
        int a_l = (lb[la >> 6] >> (la & 63)) & 1, b_l = (lb[lq >> 6] >> (lq & 63)) & 1;
        if ((a_l && ((sb[lq >> 6] >> (lq & 63)) & 1) && veto_at(veto_buf[cur].l, veto_buf[cur].nl, ha) >= 0 && veto_at(veto_buf[cur].s, veto_buf[cur].nsl, hb) >= 0) ||
            (b_l && ((sb[la >> 6] >> (la & 63)) & 1) && veto_at(veto_buf[cur].l, veto_buf[cur].nl, hb) >= 0 && veto_at(veto_buf[cur].s, veto_buf[cur].nsl, ha) >= 0)) {
            atomic_fetch_add_explicit(&veto_follow, 1, memory_order_relaxed);
            c->x[0] = 0;
            return 1;
        }
    }
    if (!veto_buf[cur].ns) return 0;
    const uint64_t *sb = veto_buf[cur].sbits;
    unsigned qa = veto_hash(ha) & 255, qb = veto_hash(hb) & 255;
    int ma = (sb[qa >> 6] >> (qa & 63)) & 1, mb = (sb[qb >> 6] >> (qb & 63)) & 1;
    if (!ma && !mb) return 0;   // (neither can be a stand-in's)
    const uint64_t *s = veto_buf[cur].s, *p = veto_buf[cur].p;
    int ns = veto_buf[cur].ns, np = veto_buf[cur].np;
    int si = ma ? veto_at(s, ns, ha) : -1, as = si >= 0, bs = 0;
    if (!as && mb) si = veto_at(s, ns, hb), bs = si >= 0;
    if (!as && !bs) return 0;
    atomic_fetch_add_explicit(&veto_seen, 1, memory_order_relaxed);
    uint64_t other = as ? hb : ha;
    unsigned qo = veto_hash(other) & 1023;
    int pi;
    if (!((veto_buf[cur].pbits[qo >> 6] >> (qo & 63)) & 1) || (pi = veto_at(p, np, other)) < 0) return 0;
    atomic_fetch_add_explicit(&veto_count, 1, memory_order_relaxed);
    veto_note(0, veto_buf[cur].so[si], veto_buf[cur].po[pi]);
    c->x[0] = 0;
    return 1;
}
