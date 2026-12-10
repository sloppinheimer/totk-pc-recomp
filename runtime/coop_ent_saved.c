// Co-op: the Zonai devices, and what is built of them, that stood in a game's world before it met another player (placed
// while alone, left of an earlier session) are one set for all players. Nothing is deleted.
//
// Each game's world has its own. So one of two games tells its own first, and the other looks at each thing of its own:
// - the same thing (a copy of it stayed here from an earlier session): this game's actor becomes the other's entity's, as the
//   drive's copy of it, with no create and no delete;
// - nothing like it there: it is told as this game's own, and the others make their copy of it;
// - not to be told apart (the other game has one of the same name near, but not at the place): it stays in this game
//   alone, until this Link takes it in hand.
// A build is one thing: all of its members are the same as the members of one island there, or none is.
//
// Who tells first: the game that hosts the session (coop_relay_port(), said in its heartbeat, COOP_CTR_HB_HOST), and with a
// relay of its own (no game hosts) the lower relay id. It decides only which side adopts, so a wrong answer costs a thing
// shown twice, never one lost. A game that loads a save in the session is the one that looks, whoever hosts: the others
// have what it had told before.
//
// What stood there is taken on the co-op tick, once this game runs with another player there (a second past its menus and
// loads), once after each load, and again when one comes after this game was alone (the tick does not run then: what was put out
// meanwhile has no identity): the actors with a SpecialPower receiver that are no placement of the map and no copy made
// here (coop_is_copy, coop_ent.c's own). A device with no identity is in it unless the object mirror sends it, or it is or is
// being fused ([comps+0x120]+0x420 not 0). One made later, declined by the mirror or left by a copy's make, is not in it, and
// one in this Link's hand is looked at when it is let go. Until the look is done, a thing of this game has an entity nothing is told of (ENT_HELD: coop_ent.h).
//
// No save holds one: of the game's save keys (GameDataList, every type) no list has a name or a place of a thing put out (the
// position lists are the Autobuild history, the house's units, photographs, horses, Brightbloom and fixed ones), and SpObj names
// are in a save's history and its pouch's list of parts alone (442 saves, 2026-11-30). So a load leaves none, and an old copy is never in a save. None comes
// later when its place loads either: an actor with no map placement is made again by no code (main+0x5993d0's five callers take
// map placements), so out of its range it is gone for good. A game that was cut off and comes back without a load has the same ids.
// Count line: "coop: ent: saved:".
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_ent.h"
#include "coop_game.h"
#include "coop_net.h"
#include "host.h"
#include "platform/platform.h"
#include "coop_ent_saved.h"
#include "coop_players.h"
#include "coop_relay.h"
#include "coop_world.h"
#include "coop_sess.h"

int coop_is_copy(uint64_t a), coop_obj_made_here(uint64_t actor), coop_actor_placed(uint64_t a), coop_runs_for_ms(void);

#define SAME_M 0.75f      // the same thing: within this, the nearest of its name both ways,
#define SAME_COS 0.866f   // and turned less than 30 degrees
#define NEAR_M 10.0f      // one of its name there within this, and not the same: not to be told apart
#define STOOD_N 512
enum { SV_NONE, SV_TELL, SV_LOOK, SV_DONE };

// ---- What stood there (the co-op tick) ----------------------------------------------------------------------------------
typedef struct { uint64_t actor; uint32_t gen; uint8_t loose; } Stood;
static Stood stood[STOOD_N];
static int stood_n;
static PlatMutex stood_lock = PLAT_MUTEX_INIT;
static _Atomic int stood_have;      // 1: taken, not read by phase 0 yet
static _Atomic int stood_again;     // phase 0: a load is over, or another player is here again: take it again
static int stood_lost, stood_dev;
static void stood_fn(uint64_t a, void *arg) {
    (void)arg;
    char nm[48];
    if (!coop_actor_live(a) || !ctn_spr(a) || coop_is_copy(a) || coop_actor_placed(a)) return;
    coop_actor_name(a, nm, sizeof nm);
    if (!strncmp(nm, "Player", 6) || !strncmp(nm, "Enemy_", 6) || !strncmp(nm, "Npc_", 4) || !strncmp(nm, "Weapon_", 7)) return;
    uint64_t t = coop_rd_ptr(a + 0x228), k = t ? coop_rd_ptr(t + 0x120) : 0;
    int32_t fs = 0;
    if (k && coop_rd(k + 0x420, &fs, 4) && fs) return;   // (fused, or being fused)
    if (stood_n >= STOOD_N) { stood_lost++; return; }
    int dev = !strncmp(nm, "SpObj_", 6) && !strstr(nm, "Capsule") && !coop_ent_is(a) && !coop_obj_made_here(a);
    stood[stood_n++] = (Stood){a, coop_actor_id(a), (uint8_t)dev}, stood_dev += dev;
}
// Test (TOTK_COOP_TEST_SAVED=[@<s>:]<name>,<x>,<y>,<z>[/<name>,...]; tools/coop/saved_test.ps1): at 14 s of this save's world the
// things are made there with no identity and told to nobody, and only at 20 s is it looked what stood here: the players meet then.
// (Before 20 s of world time, and within 10 s of a warp, the object mirror takes no new thing for one made in play.) With @<s> they
// are made then, and no look waits for it: while this game is alone between two meetings. 1: the look may go on.
static _Atomic int test_go;
static void test_made(Cpu *c) {   // (phase 0)
    static struct { char name[48]; float p[3]; int st; uint64_t actor; _Alignas(16) uint8_t handle[0x40], link[0x40]; } th[8];
    static int n = -1, said, at = 14, late;
    if (n < 0) {
        const char *e = cfg_get("TOTK_COOP_TEST_SAVED");
        n = 0;
        if (e && sscanf(e, "@%d:", &at) == 1) late = 1, e = strchr(e, ':') + 1;
        while (e && *e && n < 8 && sscanf(e, "%47[^,],%f,%f,%f", th[n].name, &th[n].p[0], &th[n].p[1], &th[n].p[2]) == 4) {
            n++;
            e = strchr(e, '/');
            if (e) e++;
        }
    }
    if (!n || late) atomic_store(&test_go, 1);
    if (!n) return;
    int64_t us = frame_step_world_us();
    int made = 0;
    if (us < at * 1000000ll) return;
    for (int i = 0; i < n; i++) {
        static const float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        uint64_t ref;
        if (th[i].st == 0) th[i].st = coop_request_create(c, th[i].name, th[i].p, rot, th[i].handle) ? 1 : 9;
        if (th[i].st == 1 && coop_handle_status(th[i].handle) == 3) th[i].actor = coop_claim(c, th[i].handle, th[i].link, &ref), th[i].st = th[i].actor ? 2 : 9;
        made += th[i].st == 2;
    }
    if (us < (at + 6) * 1000000ll) return;
    atomic_store(&test_go, 1);
    if (!said) said = 1, rt_log("coop: ent: saved: test: %d of %d things made here; looked at what stood from t %.2f", made, n, plat_now_ns() / 1e9);
}
void coop_ent_saved_tick(Cpu *c) {   // (runs only with another player there)
    static int took;
    (void)c;
    if (coop_sess_loading() || coop_runs_for_ms() < 1000 || !atomic_load(&test_go)) return;
    if (took && !atomic_exchange(&stood_again, 0)) return;
    took = 1;
    plat_mutex_lock(&stood_lock);
    stood_n = stood_lost = stood_dev = 0;
    coop_actors_live(stood_fn, NULL);
    plat_mutex_unlock(&stood_lock);
    atomic_store(&stood_have, 1);
}

// ---- The look (phase 0, the entity table's lock held) -------------------------------------------------------------------
static int mode, was_loading, first_done;
static int64_t t0;
static uint32_t n_told, n_same, n_shared, n_left, n_hand;
static int stood_has(uint64_t a, uint32_t gen) {
    int has = 0;
    plat_mutex_lock(&stood_lock);
    for (int i = 0; i < stood_n && !has; i++) has = stood[i].actor == a && stood[i].gen == gen;
    plat_mutex_unlock(&stood_lock);
    return has;
}
// An end of a glue of this game that is known to no one (coop_ent_id.c entered): nothing is told of it yet when it stood
// there before this game met another player, or before the load it is looked at for.
int ent_saved_hold(uint64_t actor, uint32_t gen) {
    if (!first_done || atomic_load(&stood_again) || atomic_load(&stood_have)) return 1;
    return mode == SV_LOOK && ent_ms() - t0 < 10000 && stood_has(actor, gen);
}
static int host_of(int id) {
    CoopCtrHb hb;
    uint64_t age = 0;
    return coop_ctr_hb(id, &hb, &age) && (hb.flags & COOP_CTR_HB_HOST);
}
static int before_me(int id) {   // that player's game tells first
    int hosts = coop_relay_port() != 0, his = host_of(id);
    return hosts != his ? his : id < coop_net_id();
}
// The players whose things this game's are looked at against: those that tell first, and after a load every one.
static int against(int p, int load) {
    uint64_t inc = p + 1 != coop_net_id() ? coop_ctr_incarnation(p + 1) : 0;
    return inc && inc != coop_ctr_me() && ent_peer_here(inc) && (load || before_me(p + 1));
}
static int looking_load;
// Nothing of another game's is made here while the look has not been: the copy would stand in the place of the thing.
int ent_saved_waits(void) { return !first_done || mode == SV_LOOK || atomic_load(&stood_again) || atomic_load(&stood_have); }
// This game's things are told (the heartbeat's TOLD): a game that looks waits for it, however long the other sits in a menu.
// One that never says so (an older build) is taken as having told after 20 s in which it ran.
static _Atomic int told_flag;
int ent_saved_told(void) { return atomic_load(&told_flag); }
static int64_t ran_ms[ENT_PEERS], told_ms[ENT_PEERS];
static void peers_run(int64_t now, int64_t dt) {
    for (int p = 0; p < ENT_PEERS; p++) {
        CoopCtrHb hb;
        uint64_t age = 0;
        if (p + 1 == coop_net_id() || !coop_ctr_hb(p + 1, &hb, &age)) { ran_ms[p] = told_ms[p] = 0; continue; }
        if (!(hb.flags & (COOP_CTR_HB_PAUSED | COOP_CTR_HB_LOADING))) ran_ms[p] += dt;
        if (!told_ms[p] && ((hb.flags & COOP_CTR_HB_TOLD) || ran_ms[p] >= 20000)) told_ms[p] = now;
    }
}

static int held_live(const Ent *e) { return e->used && (e->flags & ENT_HELD) && e->owner == coop_ctr_me() && e->life == LIFE_LIVE; }
static void let_go(Ent *e) { e->flags &= (uint8_t)~ENT_HELD, e->saved_left = 0, ent_mark_due(e); }
static int pose_there(const Ent *f, float w[12]) {   // where its owner has it
    if (f->st >= 0 && f->st < STATED_N && stated[f->st].used) {
        const Stated *st = &stated[f->st];
        for (int k = 0; k < st->n; k++) if (eid_eq(st->m[k].id, f->id)) { ctn_m34_mul(w, st->root_m, st->m[k].rel_root); return 1; }
        return 0;
    }
    if (!f->pose_ms && !f->st_digest) return 0;
    memcpy(w, f->root_m, 48);
    return 1;
}
typedef struct { Ent *e; float w[12]; int mate; } Side;
static Side mine[ENT_N], his[ENT_N];
static int mine_n, his_n;
static float apart(const float *a, const float *b) {
    float x = a[3] - b[3], y = a[7] - b[7], z = a[11] - b[11];
    return sqrtf(x * x + y * y + z * z);
}
static int turned_alike(const float *a, const float *b) {   // the cosine of the turn between them
    float tr = 0;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) tr += a[i * 4 + j] * b[i * 4 + j];
    return (tr - 1) * 0.5f >= SAME_COS;
}
static int nearest(const Side *s, const Side *to, int n, float *d) {
    int at = -1;
    *d = 1e9f;
    for (int i = 0; i < n; i++) {
        float x;
        if (strcmp(s->e->name, to[i].e->name) || (x = apart(s->w, to[i].w)) >= *d) continue;
        at = i, *d = x;
    }
    return at;
}
static int foreign(const Ent *f, int load) {   // an entity another game told, with nothing of it here
    if (!f->used || !f->owner || f->owner == coop_ctr_me() || f->life != LIFE_LIVE || f->actor || f->making || (f->flags & ENT_MAP) || f->mir_id) return 0;
    for (int p = 0; p < ENT_PEERS; p++) if (against(p, load) && coop_ctr_incarnation(p + 1) == f->owner) return 1;
    return 0;
}
static int island_there(const Ent *f) {   // the members of its island, the map's own apart
    if (f->st < 0 || f->st >= STATED_N || !stated[f->st].used) return 1;
    int n = 0;
    for (int k = 0; k < stated[f->st].n; k++) {
        Ent *e = ent_by_id(stated[f->st].m[k].id);
        n += e && e->life == LIFE_LIVE && !(e->flags & ENT_MAP);
    }
    return n;
}
// One group of this game's held entities (joined by glue). 0: one of them is in a hand, asked again.
static int settle(Ent **g, int n) {
    Side *s[64];
    int same = 0, near = 0, st = -2, k;
    for (k = 0; k < n; k++) {
        if (coop_hand_has(g[k]->actor, -1)) return 0;
        s[k] = NULL;
        for (int i = 0; i < mine_n; i++) if (mine[i].e == g[k]) s[k] = &mine[i];
        if (!s[k]) return 0;   // (its body is not read yet)
    }
    for (k = 0; k < n; k++) {
        float d;
        int at = nearest(s[k], his, his_n, &d);
        near += at >= 0 && d <= NEAR_M;
        s[k]->mate = -1;
        if (at < 0 || d > SAME_M || !turned_alike(s[k]->w, his[at].w)) continue;
        float back;
        int b = nearest(&his[at], mine, mine_n, &back);
        if (b < 0 || mine[b].e != g[k]) continue;
        if (st == -2) st = his[at].e->st;
        if (his[at].e->st != st || (st < 0 && n > 1)) continue;   // (of another island there)
        s[k]->mate = at, same++;
    }
    char b[24], b2[24];
    if (same == n && island_there(his[s[0]->mate].e) == n) {
        for (k = 0; k < n; k++) {
            Ent *f = his[s[k]->mate].e;
            uint64_t a = g[k]->actor;
            rt_log("coop: ent: saved: %s here is %s of %04x (%.2f m from where its owner has it): one thing", ent_eid_str(g[k]->id, b), ent_eid_str(f->id, b2), (unsigned)(f->owner & 0xffff),
                   apart(s[k]->w, his[s[k]->mate].w));
            ent_drop(g[k]);
            ent_bind(f, a);   // (not ENT_COPY: this game's own actor. It stays when its owner goes, and is this game's then)
            ent_mark_due(f);
            f->pass_ms = 0, n_same++;
        }
        return 1;
    }
    for (k = 0; k < n; k++) {
        if (near) { g[k]->saved_left = 1, n_left++; }
        else let_go(g[k]), n_shared++;
    }
    rt_log("coop: ent: saved: %s (%s)%s here %s", ent_eid_str(g[0]->id, b), g[0]->name, n > 1 ? " and what is glued to it" : "",
           near ? "is like one another player has near, and not at its place: it stays in this game alone until it is taken in hand" : "is told to the others");
    return 1;
}
static void sides(int load) {
    mine_n = his_n = 0;
    for (int i = 0; i < ENT_N; i++) {
        Ent *e = &ents[i];
        if (held_live(e) && e->actor && e->main_body && !e->saved_left && !(e->flags & ENT_MAP) && coop_rd(e->main_body + 0x98, mine[mine_n].w, 48)) mine[mine_n].mate = -1, mine[mine_n++].e = e;
        else if (foreign(e, load) && pose_there(e, his[his_n].w)) his[his_n].mate = -1, his[his_n++].e = e;
    }
}
static int look(void) {   // 1: nothing of this game's is left to look at
    sides(looking_load);
    int left = 0;
    static uint8_t seen[ENT_N];
    memset(seen, 0, sizeof seen);
    for (int i = 0; i < ENT_N; i++) {
        Ent *e = &ents[i];
        if (!held_live(e) || e->saved_left || seen[i]) continue;
        Ent *set[64], *g[64];
        int n = ent_island_members(e, set, 64), k, m = 0;
        for (k = 0; k < n; k++) {
            seen[set[k] - ents] = 1;
            if (held_live(set[k]) && !(set[k]->flags & ENT_MAP)) g[m++] = set[k];
        }
        if (!m) { let_go(e); continue; }   // (map parts alone: their key is the same in every game)
        if (!settle(g, m)) left++;
        else sides(looking_load);          // (what was adopted or told is on neither side any more)
    }
    return !left;
}
static void tell_all(void) {   // the game that tells first
    for (int i = 0; i < ENT_N; i++) if (held_live(&ents[i])) let_go(&ents[i]), n_told++;
}
static void loose_enter(int held) {
    static Stood s[STOOD_N];
    plat_mutex_lock(&stood_lock);
    int n = stood_n;
    memcpy(s, stood, (size_t)n * sizeof s[0]);
    plat_mutex_unlock(&stood_lock);
    for (int i = 0; i < n; i++) {
        char nm[48], b[24];
        float p[3];
        if (!s[i].loose || !ctn_alive_as(s[i].actor, s[i].gen) || ent_by_actor(s[i].actor) || !ent_is_loose(s[i].actor, nm, p)) continue;
        Ent *e = ent_new((Eid){coop_ctr_me(), ent_mint_serial()});
        if (!e) return;
        ent_bind(e, s[i].actor);
        e->owner = coop_ctr_me(), e->epoch = 1, e->mir_known = 1;
        if (ctn_part_green(s[i].actor)) e->flags |= ENT_GREEN;
        if (held) e->flags |= ENT_HELD;
        else n_told++;
        ent_mark_due(e);
        rt_log("coop: ent: saved: a %s stood here at %.1f %.1f %.1f: %s%s", nm, p[0], p[1], p[2], ent_eid_str(e->id, b), held ? ", looked at before it is told" : ", told");
    }
}
static void say(const char *what) {
    rt_log("coop: ent: saved: %s: %d things stood here, %d of them devices of this game (the others, a part a glue may name, are told by nothing here) (%d not taken, the list is full); %u told first, %u one with another player's, %u told after the look, %u left in this game, %u of those taken in hand and told",
           what, stood_n, stood_dev, stood_lost, n_told, n_same, n_shared, n_left, n_hand);
}
void ent_saved_pass(Cpu *c) {   // (phase 0, before anything is told)
    int64_t now = ent_ms();
    if (!coop_sess_loading()) test_made(c);
    static int was_alone;
    int others = 0;
    for (int p = 0; p < ENT_PEERS; p++) {
        uint64_t inc = coop_ctr_incarnation(p + 1);
        others |= inc && inc != coop_ctr_me();
    }
    if (!others) was_alone = first_done, atomic_store(&told_flag, 0);
    else if (was_alone) {   // (a load while alone left nothing of before it: the two meet as at the first time)
        was_alone = 0, mode = SV_NONE, looking_load = 0;
        atomic_store(&stood_have, 0), atomic_store(&stood_again, 1);
        rt_log("coop: ent: saved: another player is here again: what stands here is looked at");
    }
    if (!coop_ctr_me()) return;
    for (int i = 0; i < ENT_N; i++) {   // (held, and gone from this world: nothing was told of it, so nothing is)
        Ent *e = &ents[i];
        if (e->used && (e->flags & ENT_HELD) && !e->making && (!e->actor || !ctn_alive_as(e->actor, e->gen))) ent_drop(e);
    }
    if (coop_sess_loading()) { was_loading = 1; return; }
    if (was_loading) {
        was_loading = 0;
        if (first_done) atomic_store(&stood_have, 0), atomic_store(&stood_again, 1), looking_load = 1, mode = SV_NONE;
    }
    if (atomic_exchange(&stood_have, 0)) {
        int any = 0;
        for (int p = 0; p < ENT_PEERS; p++) any |= against(p, looking_load);
        t0 = now, mode = any ? SV_LOOK : SV_TELL;
        if (mode == SV_LOOK) loose_enter(1);
        rt_log("coop: ent: saved: %d things with a receiver stood here: %s", stood_n, any ? looking_load ? "a save was loaded: looked at against the others' before any is told"
               : "another game tells first: looked at before any is told" : "this game tells first");
        first_done = 1;
    }
    static int64_t last;
    if (now - last < 500) return;
    peers_run(now, now - last < 2000 ? now - last : 500);
    last = now;
    atomic_store(&told_flag, mode == SV_DONE || (first_done && mode == SV_NONE && looking_load));   // (a load's look is of what it had told before)
    if (mode == SV_TELL && now - t0 >= 3000) {
        loose_enter(0), tell_all(), mode = SV_DONE;
        say("told");
    } else if (mode == SV_LOOK && now - t0 >= 5000) {
        // (what the others own is all here: each has told, and its index agreed since)
        int have = 1;
        for (int p = 0; p < ENT_PEERS; p++)
            if (against(p, looking_load))   // (30 s after it told without an index that agrees: with what is here)
                have &= told_ms[p] && ((ent_peers[p].ok_ms >= told_ms[p] + 2000 && ent_peers[p].ok_ms >= t0) || now - told_ms[p] > 30000) && !ent_peer_loading(coop_ctr_incarnation(p + 1));
        if (have) {
            int done = look();   // (one in a hand is asked again, to 18 s: then it is told, as it is being used)
            if (done || now - t0 >= 18000) { mode = SV_DONE, looking_load = 0; say("looked at"); }
        }
    }
    // a thing left in this game, or not looked at for a hand that has it: told when this Link has taken it
    for (int i = 0; i < ENT_N; i++) {
        Ent *e = &ents[i];
        if (mode != SV_DONE || !held_live(e) || !e->actor || !coop_hand_has(e->actor, -1)) continue;
        Ent *set[64];
        int n = ent_island_members(e, set, 64);
        for (int k = 0; k < n; k++) if (held_live(set[k])) let_go(set[k]), n_hand++;
        say("taken in hand");
    }
}
