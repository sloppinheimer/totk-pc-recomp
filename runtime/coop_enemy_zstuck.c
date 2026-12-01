// Co-op: a Gibdo's stuck weapons, carried from its owner to its copies (ENM_ZSTUCK; research
// enemy/gaps/gibdo-stuck-weapon.md has every read this file rests on).
//
// A Gibdo (Enemy_Zombie_Junior) carries up to three items stuck in its body: arrows (Obj_ArrowNormal_A_01) and, by a
// random bit, one weapon of nine (Weapon_Sword_021 ...). They are made by its utility graph's node
// ExecuteZombieStuckWeapon (class vtable main+0x37ba848): its enter (main+0x249648c) rolls the count and the items
// and makes them by name at the Gibdo (main+0x24968ac, the create main+0x599670 into the create handle node+0x50+8k);
// its update (main+0x24969f0) claims each made item into an owning actor link node+0x68+0x18k (main+0x4f2dd4), attaches
// it once (main+0x2496ea8: a bone name and a random local matrix, a tilt of a few degrees, written into the item's
// component C = [[item+0x228]+0x18], its parent link C+0x70 made a weak link to the Gibdo), and every frame sets
// [[item+0x228]+0x480]+0x20 bit 2 and locks the item's body (main+0x3cd100(body, 1)); it lets an item go when
// something else takes it or on a state of the Gibdo (release: the attach undone, the item left free); its leave
// (main+0x24976b4) deletes every item still linked (main+0x63baa8, reason 0) [read: lifted C and Ghidra].
// A copy runs no node, and a Gibdo that was a copy from its making has no node instance at all (a graph's nodes are
// made the first time each is entered: docs/coop/facts/enemies.md 2.4), so each game rolled its own items, or none
// (build/night-moves/Zombie: B rolled Weapon_Spear_021, A none until its take-over, then Weapon_Sword_021).
//
// So:
// - The owner finds its node at the node's tick (main+0x1920, hooked: coop_enemy_copy.c en_copy_hook) and states each
//   slot once its attach is done (the done byte node+0xb0+k set and its link live): the item's name, the slot's
//   16-byte record (node+0x20+16k: the entry index, the weapon's fields, +0xc the weapon byte), C's bone name and
//   local matrix (C+0x40, +0x50, +0x60) and the item's scale (item+0x2e4); again every 2 s; a slot whose item lives on
//   unlinked is stated released, one whose item is gone, gone.
// - The copy's game gives each stated slot an item: the one its own node links, when this game ran the Gibdo before
//   (an old owner keeps its node and its items: B's Spear stayed through A's take-over, measured), else one this file
//   makes by name at the Gibdo and claims into a link of its own. On that item it makes the attach's writes with the
//   owner's bone, matrix and scale (the attach's steps in order, on two frames as the game's runs: research file,
//   "The attach on the item"), then every frame the update's two writes. Released: the release's writes, the item let
//   go of. Gone: deleted (main+0x63baa8, reason 0, as the leave does).
// - A take-over: at the new owner's first ticks of its node, which its enter has just made and rolled, each item the
//   copy held is moved into the node: the roll's pending create in that slot cancelled (main+0x97df04(H, 1), as the
//   leave does), this file's link let go of (main+0x1aff9c), the item linked by the game's own owning-link call
//   (main+0x61aa24(L, item, 8), as the update's claim does), the stated record written and the done byte set (the
//   attach is not made again: its tilt would be a new random one); the count node+0xb4 becomes the stated count and a
//   roll's slot past it is cancelled. The owner's real items so carry over; nothing is made again.
// Every item is checked by its link's generation (link+0x10 against the reference's +0x48) before any write, and the
// node by its class and its actor before any write to it.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

const char *coop_actor_name(uint64_t a, char *out, size_t n);
void coop_lock_wait(PlatMutex *m);        // coop_spawn.c
void coop_deleted_here(uint64_t a);       // coop_players.c: not told to the others as destroyed
extern __thread uint64_t tl_act_actor;   // coop_enemy_act.c

#define ZS_VT 0x37ba848            // ExecuteZombieStuckWeapon's class (research R19 part9_classes.tsv)
#define ZS_SLOTS 3
// The node's fields [read: lifted f_7002496490, f_70024969f0, f_70024976b8]
#define ZN_REC 0x20                // + 16k: the slot's record (+0 entry index, +4, +8, +0xc the weapon byte)
#define ZN_H 0x50                  // + 8k: the create handle
#define ZN_L 0x68                  // + 0x18k: the item's owning link
#define ZN_DONE 0xb0               // + k: the attach done
#define ZN_N 0xb4                  // the count
#define ZN_TOLD 0xb8               // its "all gone" told (main+0x24975ac): not again
// The game's calls
#define FN_BODY 0x98b050           // (item) its body
#define FN_BODY_OK 0x4e7670        // (body) bit 0
#define FN_PHYS 0xc79f5c           // (item) +0x20 P
#define FN_PHYS_SET 0x2962adc      // (P): main+0x953c68(P, &{P+0xc8, P+0xcc})
#define FN_BODY_LOCK 0x3cd100      // (body, on)
#define FN_BODIES 0xb618f8         // (P, name) a list of the bodies of that name
#define FN_BODY_OFF 0x852ba4       // (entry+8's object, entry)
#define FN_BODY_ON 0xaa5494        // (entry+8's object, entry, 0)
#define FN_FLAGS_1000 0xb2b7ec     // (item) +0x20 bit 0x1000 (the arrows)
#define FN_SCALE 0x2af599c         // (item, const float s[3])
#define FN_HOLD_TEST 0x2af544c     // (item)
#define FN_HOLD_ADD 0x2af53c8      // (item)
#define FN_C_RESET 0x954074        // (C)
#define FN_WEAK_LINK 0x155ec       // (link, actor, 0)
#define FN_LINK_LIVE 0x1b2f20      // (link)
#define FN_LINK_FREE 0x1aff9c      // (link)
#define FN_LINK_OWN 0x61aa24       // (link, actor, flag)
#define FN_MASK 0x4e603c           // (X, bit, index, clear)
#define FN_USE_FLAG 0x954f30       // (X, 0, &name, on, 0)
#define FN_D 0xd0b840              // (item)
#define FN_D_SET 0x43abbc          // (D+0x20, [main+0x396c950], on)
#define FN_CREATE_CANCEL 0x97df04  // (&H, 1)
#define FN_PLACE 0x2af6004         // (item, const float pos[3], 0): the release's placing of the item
#define STR_TGT 0x2bfa526          // "Tgt"
#define STR_USEPICK 0x2cd4f69      // "UsePick"
#define STR_USETAKE 0x2c3d802      // "UseTake"
#define G_D_ARG 0x396c950

enum { ZS_ATT = 1, ZS_REL = 2, ZS_GONE = 3 };
typedef struct { Enid id; uint32_t seq, life; uint8_t slot, st, n, pad; float scale, mat[12]; uint8_t rec[16]; char name[40], bone[48]; float pos[3]; } MZStuck;   // pos: a let-go's item's place; pad 1: a let-go while its Gibdo dies (the update's release by its death)

// Set once a Gibdo is known here: the node tick's class test (coop_enemy_copy.c, every node of every actor) is made only
// then. The node is in Enemy_Zombie_Junior.utility.root only (research R19).
_Atomic int coop_zstuck_any;
static int zs_kind(int16_t ei) {
    if (strncmp(en_tab[ei].name, "Enemy_Zombie_Junior", 19)) return 0;
    if (!atomic_load_explicit(&coop_zstuck_any, memory_order_relaxed)) atomic_store(&coop_zstuck_any, 1);
    return 1;
}
static uint32_t zs_gen(uint64_t a) {   // (an actor's id, actor +0x10, as coop_ent_hooks.c actor_gen reads it)
    uint32_t g = 0;
    return a && coop_rd(a + 0x10, &g, 4) ? g : 0;
}
static int alive_st(uint64_t a) {
    int32_t st = 0;
    return a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6;
}
// (an actor link's actor, live by its generation: +8 the reference R, +0x10 the id, R+0x48 the id while it lives,
// R+0x40 the actor)
static uint64_t zs_link_actor(uint64_t link) {
    uint64_t ref = link ? coop_rd_ptr(link + 8) : 0;
    uint32_t id = ~0u, rid = 0;
    if (!ref || !coop_rd(link + 0x10, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    uint64_t a = coop_rd_ptr(ref + 0x40);
    return alive_st(a) ? a : 0;
}
static int zs_rd_str(uint64_t p, char *out, size_t n) {
    memset(out, 0, n);
    if (!p) return 0;
    if (!coop_rd(p, out, n - 1)) for (size_t i = 0; i + 1 < n; i++) if (!coop_rd(p + i, out + i, 1) || !out[i]) break;
    out[n - 1] = 0;
    return out[0] != 0;
}
static uint64_t g(uint64_t off) { return MOD_MAIN_BASE + off; }

// ---- The node of each Gibdo, as its ticks show it (any role) ----
static struct { _Atomic uint64_t actor, node; } zn[4096];
static uint64_t node_actor(uint64_t node) {
    uint64_t a = node > 0x10000 ? coop_rd_ptr(node + 8) : 0, b = a ? coop_rd_ptr(a + 8) : 0;
    return b ? coop_rd_ptr(b + 0x1f8) : 0;
}
static uint64_t zs_node_of(uint64_t actor, int cell) {   // (checked: its class and its actor)
    uint64_t node = atomic_load(&zn[cell].node);
    if (atomic_load(&zn[cell].actor) != actor || !node || coop_rd_ptr(node) != g(ZS_VT) || node_actor(node) != actor) return 0;
    return node;
}

static PlatMutex zs_lk = PLAT_MUTEX_INIT;
static _Atomic uint32_t n_said, n_rel, n_gone, n_taken, n_made, n_fail, n_att, n_relh, n_del, n_adopt, n_adopt_fail, n_bad;

// ---- The owner: its slots stated ----
static struct { uint64_t actor; Enid id; char name[40]; uint32_t gen, life, dw, end_at; struct { uint8_t st; uint64_t item, ref; uint32_t rid, sent_at, seq; } k[ZS_SLOTS]; } zo[4096];
static uint32_t zo_lives;
// An owner's slots with nothing in them (PLAN.md E44). A Gibdo with nothing stuck in it, or whose items were taken, left
// no word at its copies, so a new owner's node kept the roll its enter makes: items came out of nothing in both games. No
// word is no proof of that (an owner whose enemy is skipped says nothing either), so the owner says it: a gone of one of its
// empty slots, pad ZS_EMPTY | a bit a slot, at each change and every 10 s. Not while it dies, nor before its node has ticked
// ZS_EMPTY_TICKS times, nor of a slot whose create or link still stands. A reader that does not know it has nothing in
// that slot, or an item that is gone.
#define ZS_EMPTY 0x80
#define ZS_EMPTY_TICKS 120
static uint32_t zn_seen[4096];   // (per cell: the node's ticks seen since it was first seen here, under zs_lk)
static struct { uint8_t mask; uint32_t at; uint64_t actor; uint32_t life; } zo_empty[4096];   // (what was said last, under zs_lk)
static int zi_is(int j, Enid id);   // (entry j is held for that Gibdo, under zs_lk)
#define ZI_N 48
static void zs_send(const MZStuck *q, int n) {
    if (!n) return;
    coop_lock_wait(&en_lock);
    for (int i = 0; i < n; i++) en_send_all(ENM_ZSTUCK, &q[i], sizeof q[i]);
    plat_mutex_unlock(&en_lock);
}
// A weapon the owner's Gibdo let go of, noted as a let-go weapon (coop_enemy_loot.c): the object mirror takes it as this
// game's object wherever it lies, past its rule for a Weapon_ within 3 m of an enemy (coop_players.c prop_fn), which kept
// such a drop in this game alone while the dying Gibdo, or another beside it, stood there.
static void zs_note_drop(uint64_t item, const char *by, const float at[3]) {
    int coop_enemy_loot_letgo(uint64_t w, const char *by, const float at[3], int thrown);   // coop_enemy_loot.c
    coop_enemy_loot_letgo(item, by, at, 0);
}
// The owner's pre-calc (coop_enemy_fx.c en_fx_owned): its node's slots read, every 5 running frames.
void en_zstuck_owned(uint64_t actor, EnCell *m) {
    int cell = (int)(m - en_map) & 4095;
    int16_t ei = atomic_load(&m->en);
    if (ei < 0 || ei >= EN_N || !en_tab[ei].used || !zs_kind(ei)) return;
    uint32_t f = coop_sess_run_no();
    // (the Gibdo's death word, D = comps+0x1c8, D+0x20: bit 0 valid, bits 1-3 the phase, bits 4-8 the cause, facts/enemies.md
    // 9.2. The update's release by state is cause 16 LifeDepleted at phase 7, the death's last tick, so while it dies the
    // slots are looked at every frame, not every 5)
    uint32_t dw = 0;
    { uint64_t D = coop_rd_ptr(en_comps(actor) + 0x1c8); if (D) coop_rd(D + 0x20, &dw, 4); }
    // (the release by death is a cause-16 death's: any other death leaves the items to the node's leave, which deletes
    // them; an unlink with the item alive while the Gibdo lives is a drop too (a Link took it). Its release is at phase
    // 7, but this pre-calc may never see 7: in build/zstuck-drop2 the killed Gibdo's last word seen here was phase 4,
    // the next line its end, and its arrow lived on in that game; so an unlink in a cause-16 death at any phase, the
    // item alive, is a let-go, and the end path below judges the rest)
    int dying = (dw & 1) && (dw & 0xe), death16 = dying && ((dw >> 4) & 0x1f) == 16;
    static uint32_t look[4096];
    if (look[cell] && f - look[cell] < 5 && !death16) return;
    look[cell] = f ? f : 1;
    uint64_t node = zs_node_of(actor, cell);
    MZStuck q[ZS_SLOTS + 1];   // (+ 1: the empty slots' word)
    int nq = 0;
    plat_mutex_lock(&zs_lk);
    if (zo[cell].actor != actor || zo[cell].gen != en_tab[ei].gen) memset(&zo[cell], 0, sizeof zo[cell]), zo[cell].actor = actor, zo[cell].gen = en_tab[ei].gen, zo[cell].life = ++zo_lives;
    int32_t n = 0;
    if (node && (!coop_rd(node + ZN_N, &n, 4) || n < 0 || n > ZS_SLOTS)) n = 0;
    zo[cell].id = en_tab[ei].id, memcpy(zo[cell].name, en_tab[ei].name, sizeof zo[cell].name - 1);
    // (each change of the death word while it dies is logged with every slot: linked or not, its item alive or not, and where)
    char dline[400] = "", rname[ZS_SLOTS + 1][40];
    float rpos[ZS_SLOTS + 1][3];
    uint64_t ritem[ZS_SLOTS + 1] = {0};
    memset(rname, 0, sizeof rname), memset(rpos, 0, sizeof rpos);
    static _Atomic int dsaid;
    if (dw != zo[cell].dw && dying && atomic_fetch_add(&dsaid, 1) < 60) {
        int o = snprintf(dline, sizeof dline, "death word %x (phase %u, cause %u), node %s, count %d:", dw, (dw >> 1) & 7, (dw >> 4) & 0x1f, node ? "found" : "not found", n);
        for (int k = 0; k < ZS_SLOTS && o > 0 && o < (int)sizeof dline; k++) {
            uint64_t L = node ? node + ZN_L + 0x18ull * k : 0, li = L ? zs_link_actor(L) : 0, it = zo[cell].k[k].item, ref = zo[cell].k[k].ref;
            uint32_t rid = 0;
            int lives = it && ref && coop_rd(ref + 0x48, &rid, 4) && rid == zo[cell].k[k].rid && coop_rd_ptr(ref + 0x40) == it && alive_st(it);
            float ip[3] = {0};
            if (lives) coop_rd(it + COOP_ACTOR_POS, ip, 12);
            o += snprintf(dline + o, sizeof dline - o, " slot %d %s, its stated item %s", k, li ? "linked" : "not linked", !it ? "none" : lives ? "alive" : "gone");
            if (lives && o < (int)sizeof dline) o += snprintf(dline + o, sizeof dline - o, " at %.2f %.2f %.2f", ip[0], ip[1], ip[2]);
            if (o < (int)sizeof dline) o += snprintf(dline + o, sizeof dline - o, ";");
        }
    }
    zo[cell].dw = dw;
    for (int k = 0; k < ZS_SLOTS; k++) {
        uint8_t done = 0;
        uint64_t L = node ? node + ZN_L + 0x18ull * k : 0, item = k < n && L && coop_rd(node + ZN_DONE + k, &done, 1) && done ? zs_link_actor(L) : 0;
        if (item) {
            uint64_t C = coop_rd_ptr(en_comps(item) + 0x18), bp = C ? coop_rd_ptr(C + 0x88) : 0;
            MZStuck *w = &q[nq];
            memset(w, 0, sizeof *w);
            if (!C || !coop_rd(C + 0x40, w->mat, 48) || !coop_rd(item + 0x2e4, &w->scale, 4) || !coop_rd(node + ZN_REC + 16ull * k, w->rec, 16) || !zs_rd_str(bp, w->bone, sizeof w->bone)) continue;
            coop_actor_name(item, w->name, sizeof w->name);
            int fresh = zo[cell].k[k].st != ZS_ATT || zo[cell].k[k].item != item;
            if (!fresh && f - zo[cell].k[k].sent_at < 120) continue;
            zo[cell].k[k].st = ZS_ATT, zo[cell].k[k].item = item, zo[cell].k[k].ref = coop_rd_ptr(L + 8), zo[cell].k[k].sent_at = f;
            coop_rd(L + 0x10, &zo[cell].k[k].rid, 4);
            w->id = en_tab[ei].id, w->seq = ++zo[cell].k[k].seq, w->life = zo[cell].life, w->slot = (uint8_t)k, w->st = ZS_ATT, w->n = (uint8_t)n;
            nq++;
            if (fresh) atomic_fetch_add(&n_said, 1);
            continue;
        }
        if (zo[cell].k[k].st != ZS_ATT) continue;
        // (no longer linked: let go of while it lives, else gone; its own reference and id, as stated last)
        uint64_t it = zo[cell].k[k].item, ref = zo[cell].k[k].ref;
        uint32_t rid = 0;
        int lives = ref && coop_rd(ref + 0x48, &rid, 4) && rid == zo[cell].k[k].rid && coop_rd_ptr(ref + 0x40) == it && alive_st(it);
        MZStuck *w = &q[nq++];
        memset(w, 0, sizeof *w);
        if (lives && dying && !death16) lives = 0;   // (unlinked in another death: the leave's, gone)
        w->id = en_tab[ei].id, w->seq = ++zo[cell].k[k].seq, w->life = zo[cell].life, w->slot = (uint8_t)k, w->st = lives ? ZS_REL : ZS_GONE, w->n = (uint8_t)n;
        if (lives) coop_actor_name(it, rname[nq - 1], sizeof rname[0]), coop_rd(it + COOP_ACTOR_POS, rpos[nq - 1], 12), memcpy(w->pos, rpos[nq - 1], 12), ritem[nq - 1] = it;   // (its place, sent)
        // (the release by its LifeDepleted death: a drop, pad 1; not one a Link took off it while it died, its parent
        // link C+0x70 a live actor other than the Gibdo: that one is in the Link's hands, pad 0, as for a live Gibdo)
        uint64_t IC = lives ? coop_rd_ptr(en_comps(it) + 0x18) : 0, holder = IC ? zs_link_actor(IC + 0x70) : 0;
        w->pad = (uint8_t)(lives && death16 && (!holder || holder == actor));
        zo[cell].k[k].st = w->st;
        atomic_fetch_add(lives ? &n_rel : &n_gone, 1);
    }
    if (node && !dying && zn_seen[cell] >= ZS_EMPTY_TICKS) {   // ("An owner's slots with nothing in them")
        uint8_t empty = 0;
        int taking = 0;   // (its copy's items not moved into the node yet)
        for (int j = 0; j < ZI_N && !taking; j++) taking = zi_is(j, en_tab[ei].id);
        for (int k = 0; k < ZS_SLOTS; k++)
            if (zo[cell].k[k].st != ZS_ATT && (k >= n || (!coop_rd_ptr(node + ZN_H + 8ull * k) && !zs_link_actor(node + ZN_L + 0x18ull * k)))) empty |= (uint8_t)(1u << k);
        if (zo_empty[cell].actor != actor || zo_empty[cell].life != zo[cell].life) zo_empty[cell].actor = actor, zo_empty[cell].life = zo[cell].life, zo_empty[cell].mask = 0, zo_empty[cell].at = 0;
        if (!taking && empty && (empty != zo_empty[cell].mask || f - zo_empty[cell].at >= 600)) {
            int k = empty & 1 ? 0 : empty & 2 ? 1 : 2;
            MZStuck *w = &q[nq++];
            memset(w, 0, sizeof *w);
            w->id = en_tab[ei].id, w->seq = ++zo[cell].k[k].seq, w->life = zo[cell].life, w->slot = (uint8_t)k, w->st = ZS_GONE, w->n = (uint8_t)n, w->pad = (uint8_t)(ZS_EMPTY | empty);
            zo_empty[cell].at = f;
        }
        if (!taking) zo_empty[cell].mask = empty;
    }
    plat_mutex_unlock(&zs_lk);
    zs_send(q, nq);
    // (only a weapon let go of by its death is noted: one a Link took off a live Gibdo is in that Link's hands)
    for (int i = 0; i < nq; i++) if (ritem[i] && q[i].pad && !strncmp(rname[i], "Weapon_", 7)) zs_note_drop(ritem[i], en_tab[ei].name, rpos[i]);
    if (dline[0]) rt_log("coop: en: zstuck: %s %llx (run here) dying: %s", en_tab[ei].name, (unsigned long long)actor, dline);
    for (int i = 0; i < nq; i++) {
        // (the hold lines and the let-go / gone lines capped apart: the holds used the one cap up before any death,
        // build/zstuck-proof Zombie and Zombie_D)
        static _Atomic int said, said_end, said_none;
        if (q[i].st == ZS_GONE && (q[i].pad & ZS_EMPTY)) {
            if (atomic_fetch_add(&said_none, 1) < 20) rt_log("coop: en: zstuck: %s %llx (run here) has nothing in slots %x (count %u), told to its copies", en_tab[ei].name, (unsigned long long)actor, q[i].pad & 7, q[i].n);
        } else if (q[i].st == ZS_ATT) {
            if (q[i].seq == 1 && atomic_fetch_add(&said, 1) < 40)
                rt_log("coop: en: zstuck: %s %llx (run here) slot %u of %u holds %s, told to its copies (bone %s)", en_tab[ei].name, (unsigned long long)actor, q[i].slot, q[i].n, q[i].name, q[i].bone[0] ? q[i].bone : "-");
        } else if (atomic_fetch_add(&said_end, 1) < 200) {
            if (q[i].st == ZS_REL)
                rt_log("coop: en: zstuck: %s %llx (run here) slot %u of %u let go of its item %s, now at %.2f %.2f %.2f (death word %x)", en_tab[ei].name, (unsigned long long)actor,
                       q[i].slot, q[i].n, rname[i], rpos[i][0], rpos[i][1], rpos[i][2], dw);
            else rt_log("coop: en: zstuck: %s %llx (run here) slot %u of %u: its item gone (death word %x)", en_tab[ei].name, (unsigned long long)actor, q[i].slot, q[i].n, dw);
        }
    }
}

// (test: how many slots this game's own Gibdo in that cell stated held last, coop_enemy_hit.c's test kill; 0 none. Read
// without zs_lk: a test's choice, a stale count costs only the pick, and the kill's caller takes no lock order here)
int en_zstuck_held(int cell, uint64_t actor) {
    if (cell < 0 || cell >= 4096 || !actor || zo[cell].actor != actor) return 0;
    int n = 0;
    for (int k = 0; k < ZS_SLOTS; k++) n += zo[cell].k[k].st == ZS_ATT;
    return n;
}

// ---- The copy's game: the stated slots, and the items it holds for them ----
// An entry is written by the reader (en_zstuck_msg, the net thread) and by the thread that works it (its Gibdo's update
// thread, or the sweep's): every field under zs_lk, the item's handle and link buffers only by the thread that holds
// it busy. A thread takes an entry busy under zs_lk, works on a snapshot, and writes its results back under zs_lk only
// when the reader has not started the entry over meanwhile (wgen); no thread frees or takes an entry another holds.
typedef struct {
    Enid id; uint64_t from, gibdo; uint32_t life, seq, at, tried_at, made_at, wgen;
    uint8_t used, busy, slot, st, n, pass, tries, let_go, claim_fail;   // pass: 0 none, 1 the attach's first run made, 2 attached, 0xff another item: delete and make again
    float scale, mat[12]; uint8_t rec[16]; char name[40], bone[48];
    float pos[3]; uint8_t has_pos, by_death;   // (a let-go's place, its owner's item's; by_death: let go of by its Gibdo's death)
    uint8_t dropped, settled; uint32_t dropped_at;   // (let go of here by its own Gibdo's cause-16 death, zs_death_drop; settled: its owner's word on it since taken)
    uint32_t ggen;   // (its Gibdo's id, actor +0x10, as last worked: another actor made at a freed one's address is not it)
    uint64_t it, it_ref; uint32_t it_rid; int16_t cell; uint8_t it_own;   // (its item as last worked: the actor, its reference and id; held by its Gibdo's node (it_own) or by link below)
    _Alignas(16) uint8_t handle[0x40];
    _Alignas(16) uint8_t link[0x40];
} ZIn;
static ZIn zi[ZI_N];
static int zi_is(int j, Enid id) { return zi[j].used && enid_eq(zi[j].id, id); }
// The empty slots each owner said of its Gibdo, kept for a take-over of it (under zs_lk); the oldest word gives up its place.
#define ZE_N 64
static struct { Enid id; uint32_t at; uint8_t mask, used; } ze[ZE_N];
static int ze_find(Enid id) {
    for (int i = 0; i < ZE_N; i++) if (ze[i].used && enid_eq(ze[i].id, id)) return i;
    return -1;
}
static void ze_word(const MZStuck *q, uint32_t f) {
    int i = ze_find(q->id);
    if (q->st == ZS_ATT) { if (i >= 0) ze[i].mask &= (uint8_t)~(1u << q->slot); return; }   // (held again: another roll of its owner's)
    if (q->st != ZS_GONE || !(q->pad & ZS_EMPTY)) return;
    for (int k = 0; i < 0 && k < ZE_N; k++) if (!ze[k].used) i = k;
    if (i < 0) { i = 0; for (int k = 1; k < ZE_N; k++) if ((int32_t)(ze[k].at - ze[i].at) < 0) i = k; }
    ze[i].used = 1, ze[i].id = q->id, ze[i].at = f, ze[i].mask = q->pad & 7;
}

// The names the roll can make (the 9 weapon name pointers at main+0x37ba7e8, the arrow's at main+0x37ba830: the
// enter's tables [read]): a word naming anything else is refused, and its weapon slot must name the weapon its record's
// index picks (+8, 0..8)
#define ZS_WEAPONS 0x37ba7e8
#define ZS_ARROW 0x37ba830
static int zs_name_ok(const char *nm, const uint8_t rec[16]) {
    char t[48];
    if (!rec[0xc]) return zs_rd_str(coop_rd_ptr(g(ZS_ARROW)), t, sizeof t) && !strcmp(t, nm);
    uint32_t wi = 0;
    memcpy(&wi, rec + 8, 4);
    return rec[0xc] == 1 && wi < 9 && zs_rd_str(coop_rd_ptr(g(ZS_WEAPONS) + 8ull * wi), t, sizeof t) && !strcmp(t, nm);
}
static int zs_floats_ok(const MZStuck *q) {
    if (!isfinite(q->scale) || q->scale < 0.05f || q->scale > 20.f) return 0;
    for (int i = 0; i < 12; i++) if (!isfinite(q->mat[i]) || fabsf(q->mat[i]) > 8.f) return 0;
    uint32_t e = 0;
    memcpy(&e, q->rec, 4);
    return e < 256;
}

int en_zstuck_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_ZSTUCK) return 0;
    const MZStuck *q = (const MZStuck *)m->d;
    {   // (a word refused, its reason logged once each: a wrong guess of this file's, the weapon byte 0 or 1 above all, shows)
        int why = m->len != (int)sizeof *q ? 1 : q->slot >= ZS_SLOTS || q->st < ZS_ATT || q->st > ZS_GONE || q->n > ZS_SLOTS ? 2 : !memchr(q->name, 0, sizeof q->name) || !memchr(q->bone, 0, sizeof q->bone) ? 3
                : q->st != ZS_ATT ? 0 : !q->bone[0] ? 4 : !zs_name_ok(q->name, q->rec) ? 5 : !zs_floats_ok(q) ? 6 : 0;
        if (why) {
            static _Atomic uint32_t said;
            static const char *const whys[] = {"", "its size", "its slot, state or count", "an unended name", "no bone", "a name the roll cannot make for that record", "its matrix, scale or entry index out of range"};
            atomic_fetch_add(&n_bad, 1);
            if (!(atomic_fetch_or(&said, 1u << why) & (1u << why)))
                rt_log("coop: en: zstuck: a word refused for %s (slot %u, state %u, name %.40s, weapon byte %u, weapon index %u, scale %.3f)", whys[why], q->slot, q->st, m->len == (int)sizeof *q ? q->name : "?",
                       m->len == (int)sizeof *q ? q->rec[0xc] : 0, m->len == (int)sizeof *q ? (unsigned)(q->rec[8] | q->rec[9] << 8) : 0, m->len == (int)sizeof *q ? q->scale : 0.f);
            return 1;
        }
    }
    uint64_t me = coop_ctr_me();
    int ok = 0;
    for (int i = 0; i < EN_N && !ok; i++) ok = en_tab[i].used && enid_eq(en_tab[i].id, q->id) && en_tab[i].owner != me && en_tab[i].owner == m->from;
    // (a let-go or a gone is taken for a slot this game holds from that sender also once its Gibdo's entry is freed: the
    // owner's death end can come before it, and the copy's item is let go of by en_zstuck_frame then)
    if (!ok && q->st == ZS_ATT) return 1;
    uint32_t f = coop_sess_run_no();
    plat_mutex_lock(&zs_lk);
    if (ok) ze_word(q, f);
    int at = -1, fr = -1;
    for (int j = 0; j < ZI_N; j++) {
        if (zi[j].used && enid_eq(zi[j].id, q->id) && zi[j].slot == q->slot) { at = j; break; }
        if (!zi[j].used && !zi[j].busy && fr < 0) fr = j;
    }
    if (!ok && (at < 0 || zi[at].from != m->from)) { plat_mutex_unlock(&zs_lk); return 1; }
    if (at >= 0 && zi[at].from == m->from && zi[at].life == q->life && q->seq <= zi[at].seq) { plat_mutex_unlock(&zs_lk); return 1; }   // (older)
    if (at < 0 && (fr < 0 || q->st != ZS_ATT)) { plat_mutex_unlock(&zs_lk); return 1; }   // (no room; or a release or gone of a slot never held here)
    if (at < 0) {
        at = fr;
        ZIn *z = &zi[at];
        memset(z, 0, sizeof *z);
        memset(z->link + 0x10, 0xff, 4);   // (an empty link: id -1)
        z->id = q->id, z->slot = q->slot, z->used = 1;
    }
    ZIn *z = &zi[at];
    if (q->st == ZS_ATT) {
        // (a slot held again after a release or a gone, or by a new owner's record: started over, so it is made and
        // attached anew; another item named: deleted and made again; another tilt or bone: attached again)
        if (z->st != ZS_ATT || z->life != q->life || z->from != m->from) z->pass = 0, z->let_go = 0, z->made_at = 0, z->tries = 0, z->tried_at = 0, z->claim_fail = 0, z->it = 0, z->dropped = z->settled = 0, z->wgen++;
        else if (strcmp(z->name, q->name)) z->pass = 0xff, z->let_go = 0, z->made_at = 0, z->tries = 0, z->it = 0, z->wgen++;
        else if ((memcmp(z->mat, q->mat, 48) || strcmp(z->bone, q->bone)) && z->pass == 2) z->pass = 1, z->wgen++;
    }
    z->from = m->from, z->life = q->life, z->seq = q->seq, z->at = f, z->st = q->st, z->n = q->n;
    if (q->st == ZS_ATT) z->scale = q->scale, memcpy(z->mat, q->mat, 48), memcpy(z->rec, q->rec, 16), memcpy(z->name, q->name, 40), memcpy(z->bone, q->bone, 48), z->has_pos = 0;
    if (q->st == ZS_REL) {
        int pk = 1;
        for (int i = 0; i < 3; i++) pk &= isfinite(q->pos[i]) && fabsf(q->pos[i]) < 100000.f;
        z->has_pos = pk && (q->pos[0] || q->pos[1] || q->pos[2]), z->by_death = q->pad == 1;
        if (z->has_pos) memcpy(z->pos, q->pos, 12);
    }
    plat_mutex_unlock(&zs_lk);
    atomic_fetch_add(&n_taken, 1);
    return 1;
}

// (taken busy for this thread: the entry's snapshot in *w; 0 when it is not this enemy's, free or another thread's)
static int zs_take(int j, Enid id, int any, ZIn *w) {
    plat_mutex_lock(&zs_lk);
    ZIn *z = &zi[j];
    int ok = z->used && !z->busy && (any || enid_eq(z->id, id));
    if (ok) z->busy = 1, *w = *z;
    plat_mutex_unlock(&zs_lk);
    return ok;
}
// (its results written back unless the reader started it over meanwhile; freed when asked; let go of either way)
static void zs_put(int j, const ZIn *w, int free_it) {
    plat_mutex_lock(&zs_lk);
    ZIn *z = &zi[j];
    int same = z->wgen == w->wgen;   // (else the reader started it over meanwhile: its fresh word is kept, never freed)
    if (same) z->pass = w->pass, z->tries = w->tries, z->tried_at = w->tried_at, z->made_at = w->made_at, z->let_go = w->let_go, z->claim_fail = w->claim_fail, z->gibdo = w->gibdo, z->it = w->it, z->it_ref = w->it_ref, z->it_rid = w->it_rid, z->it_own = w->it_own, z->cell = w->cell, z->dropped = w->dropped, z->settled = w->settled, z->dropped_at = w->dropped_at, z->ggen = w->ggen;
    if (free_it && same) z->used = 0;
    z->busy = 0;
    plat_mutex_unlock(&zs_lk);
}
static int zs_still(uint64_t link, uint64_t item) { return link && item && zs_link_actor(link) == item; }   // (its generation, again before a raw write)

static void zs_delete(Cpu *c, uint64_t item) {
    if (!alive_st(item)) return;
    uint64_t ta = tl_act_actor;
    tl_act_actor = 0;
    coop_deleted_here(item);
    coop_guest_call(c, g(COOP_REQUEST_DELETE), item, 0, 0, 0);
    tl_act_actor = ta;
    atomic_fetch_add(&n_del, 1);
}
// The update's writes on a linked item, every frame (research file, "The set-up calls"), while it is still the Gibdo's:
// its parent link C+0x70 the Gibdo's. 0: not the Gibdo's any more (taken, or put elsewhere), nothing written
static int zs_hold(Cpu *c, uint64_t item, uint64_t link, uint64_t gibdo) {
    uint64_t C = coop_rd_ptr(en_comps(item) + 0x18);
    if (!C || zs_link_actor(C + 0x70) != gibdo) return 0;
    uint64_t e = coop_rd_ptr(en_comps(item) + 0x480), fl = 0;
    if (e && coop_rd(e + 0x20, &fl, 8) && !(fl & 4) && zs_still(link, item)) *(volatile uint64_t *)(uintptr_t)(e + 0x20) = fl | 4;
    uint64_t body = coop_guest_call(c, g(FN_BODY), item, 0, 0, 0);
    if (body && zs_still(link, item)) coop_guest_call(c, g(FN_BODY_LOCK), body, 1, 0, 0);
    return 1;
}
static void zs_bodies(Cpu *c, uint64_t P, int on) {   // (the item's "Tgt" bodies off at the attach, on at the release)
    uint64_t list = coop_guest_call(c, g(FN_BODIES), P, g(STR_TGT), 0, 0), arr = list ? coop_rd_ptr(list + 0x18) : 0;
    uint32_t n = 0;
    if (!list || !coop_rd(list + 0x10, &n, 4) || !arr || n > 64) return;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t e = arr + 0x18ull * i, o = coop_rd_ptr(e + 8);
        if (o) coop_guest_call(c, g(on ? FN_BODY_ON : FN_BODY_OFF), o, e, 0, 0);
    }
}
// (a name for main+0x954f30: a pointer to a slot holding the string's address, thread-local)
static uint64_t zs_str(int k, uint64_t off) {
    static __thread _Alignas(16) uint64_t s[2][2];
    s[k][0] = g(off), s[k][1] = 0;
    return (uint64_t)(uintptr_t)s[k];
}
// One run of the attach (main+0x2496ea8) on the item with its owner's bone, matrix and scale. 1: the game's answer,
// the parent link was already live (the second run), 0: run again next frame, -1: the item is not ready or not linked
static int zs_attach(Cpu *c, uint64_t item, uint64_t link, uint64_t gibdo, const ZIn *z) {
    uint64_t body = coop_guest_call(c, g(FN_BODY), item, 0, 0, 0);
    if (!body || !(coop_guest_call(c, g(FN_BODY_OK), body, 0, 0, 0) & 1)) return -1;
    uint64_t pc = coop_guest_call(c, g(FN_PHYS), item, 0, 0, 0), P = pc ? coop_rd_ptr(pc + 0x20) : 0;
    uint64_t C = coop_rd_ptr(en_comps(item) + 0x18);
    if (!P || !C || !zs_still(link, item)) return -1;
    coop_guest_call(c, g(FN_PHYS_SET), P, 0, 0, 0);
    coop_guest_call(c, g(FN_BODY_LOCK), body, 1, 0, 0);
    zs_bodies(c, P, 0);
    int weapon = z->rec[0xc] != 0;
    if (!weapon) {
        uint64_t x = coop_guest_call(c, g(FN_FLAGS_1000), item, 0, 0, 0);
        if (x && zs_still(link, item)) __atomic_fetch_or((uint64_t *)(uintptr_t)(x + 0x20), 0x1000ull, __ATOMIC_SEQ_CST);
    }
    int live = (int)(coop_guest_call(c, g(FN_LINK_LIVE), C + 0x70, 0, 0, 0) & 1);
    static __thread _Alignas(16) float s3[4];
    if (live) {
        s3[0] = s3[1] = s3[2] = z->scale, s3[3] = 0;
        coop_guest_call(c, g(FN_SCALE), item, (uint64_t)(uintptr_t)s3, 0, 0);
        coop_guest_call(c, g(FN_HOLD_TEST), item, 0, 0, 0);
    } else coop_guest_call(c, g(FN_HOLD_ADD), item, 0, 0, 0);
    coop_guest_call(c, g(FN_C_RESET), C, 0, 0, 0);
    coop_guest_call(c, g(FN_WEAK_LINK), C + 0x70, gibdo, 0, 0);
    if (!zs_still(link, item)) return -1;
    *(volatile uint32_t *)(uintptr_t)(C + 0x38) = 0xffffffffu;
    uint64_t dst = coop_rd_ptr(C + 0x88);
    int32_t cap = 0;
    if (dst && coop_rd(C + 0x90, &cap, 4) && cap > 0 && zs_still(link, item)) {
        size_t l = strnlen(z->bone, sizeof z->bone - 1);
        if (l > (size_t)cap - 1) l = (size_t)cap - 1;
        memcpy((void *)(uintptr_t)dst, z->bone, l), ((char *)(uintptr_t)dst)[l] = 0;
    }
    if (!zs_still(link, item)) return -1;
    memcpy((void *)(uintptr_t)(C + 0x40), z->mat, 48);
    uint64_t X = coop_rd_ptr(en_comps(item) + 0x130);
    if (X && zs_still(link, item)) {
        *(volatile uint8_t *)(uintptr_t)(X + 0x81) = 1;
        coop_guest_call(c, g(FN_MASK), X, 0, 0x34, 0);
        if (weapon) coop_guest_call6(c, g(FN_USE_FLAG), X, 0, zs_str(0, STR_USEPICK), 0, 0, 0), coop_guest_call6(c, g(FN_USE_FLAG), X, 0, zs_str(1, STR_USETAKE), 1, 0, 0);
    }
    uint64_t D = coop_guest_call(c, g(FN_D), item, 0, 0, 0);
    if (D) coop_guest_call(c, g(FN_D_SET), D + 0x20, coop_rd_ptr(g(G_D_ARG)), 0, 0);
    return live;
}
// The release's writes (the update's release by the Gibdo's state, L_7002496bec on: research file, "Release B"), then
// the link let go of: for a weapon its UsePick and UseTake back, and the item placed at pos (its owner's item's place;
// the update places it from its own place through main+0x1c7abf0 and main+0x2af6004). 1: let go of
static int zs_item_live(uint64_t item, uint64_t ref, uint32_t rid) {   // (by its reference's id, not by any link)
    uint32_t v = ~0u;
    return item && ref && coop_rd(ref + 0x48, &v, 4) && v == rid && coop_rd_ptr(ref + 0x40) == item && alive_st(item);
}
// (link: the link that holds it, freed at the end only while it still holds it; 0: none to free)
static int zs_release(Cpu *c, uint64_t item, uint64_t ref, uint32_t rid, uint64_t link, int weapon, const float *pos) {
#define ZS_LIVE() zs_item_live(item, ref, rid)
    if (!ZS_LIVE()) return 0;
    uint64_t body = coop_guest_call(c, g(FN_BODY), item, 0, 0, 0), pc = ZS_LIVE() ? coop_guest_call(c, g(FN_PHYS), item, 0, 0, 0) : 0, P = pc ? coop_rd_ptr(pc + 0x20) : 0;
    if (P && ZS_LIVE()) coop_guest_call(c, g(FN_PHYS_SET), P, 0, 0, 0);
    if (body && ZS_LIVE()) coop_guest_call(c, g(FN_BODY_LOCK), body, 0, 0, 0);
    if (P && ZS_LIVE()) zs_bodies(c, P, 1);
    uint64_t C = coop_rd_ptr(en_comps(item) + 0x18), X = coop_rd_ptr(en_comps(item) + 0x130);
    if (C && ZS_LIVE()) coop_guest_call(c, g(FN_C_RESET), C, 0, 0, 0);
    if (X && ZS_LIVE()) {
        *(volatile uint8_t *)(uintptr_t)(X + 0x81) = 0, coop_guest_call(c, g(FN_MASK), X, 0, 0x34, 1);
        if (weapon) coop_guest_call6(c, g(FN_USE_FLAG), X, 0, zs_str(0, STR_USEPICK), 1, 0, 0), coop_guest_call6(c, g(FN_USE_FLAG), X, 0, zs_str(1, STR_USETAKE), 0, 0, 0);
    }
    uint64_t D = ZS_LIVE() ? coop_guest_call(c, g(FN_D), item, 0, 0, 0) : 0;
    if (D && ZS_LIVE()) coop_guest_call(c, g(FN_D_SET), D + 0x20, coop_rd_ptr(g(G_D_ARG)), 1, 0);
    uint64_t x = ZS_LIVE() ? coop_guest_call(c, g(FN_FLAGS_1000), item, 0, 0, 0) : 0;
    if (x && ZS_LIVE()) __atomic_fetch_and((uint64_t *)(uintptr_t)(x + 0x20), ~0x1000ull, __ATOMIC_SEQ_CST);
    if (pos && ZS_LIVE()) {
        static __thread _Alignas(16) float at[4];
        at[0] = pos[0], at[1] = pos[1], at[2] = pos[2], at[3] = 0;
        coop_guest_call(c, g(FN_PLACE), item, (uint64_t)(uintptr_t)at, 0, 0);
    }
    static __thread _Alignas(16) float one[4];
    one[0] = one[1] = one[2] = 1, one[3] = 0;
    if (ZS_LIVE()) coop_guest_call(c, g(FN_SCALE), item, (uint64_t)(uintptr_t)one, 0, 0);
    if (link && zs_still(link, item)) coop_guest_call(c, g(FN_LINK_FREE), link, 0, 0, 0);
    atomic_fetch_add(&n_relh, 1);
    return 1;
#undef ZS_LIVE
}
// A let-go on the copy: its own item let go of as its owner's was, where its owner's lies. An arrow then lies in each
// game (arrows are never sent by the object mirror: prop_skip); a weapon is offered to the mirror as the copy of its
// owner's dropped object of that name ("A dropped weapon, once", coop_players.c coop_obj_adoptable), so the one the
// mirror sends for it is this item, not a second made by name.
static void zs_let_go(Cpu *c, uint64_t gibdo, ZIn *w, uint64_t item, uint64_t ref, uint32_t rid, uint64_t ilink, const char *how) {
    void coop_obj_adoptable(uint64_t a);   // coop_players.c
    int weapon = w->rec[0xc] != 0;
    if (weapon && !w->by_death) {   // (let go of while its Gibdo lives: a Link took it there; deleted here, as before)
        zs_delete(c, item);
        return;
    }
    if (!zs_release(c, item, ref, rid, ilink, weapon, w->has_pos ? w->pos : NULL)) return;
    if (weapon) coop_obj_adoptable(item);
    static _Atomic int said;
    float at[3] = {0};   // (where it is now: its owner's item's place when given, else its own, where it lies)
    if (w->has_pos) memcpy(at, w->pos, 12);
    else coop_rd(item + COOP_ACTOR_POS, at, 12);
    if (atomic_fetch_add(&said, 1) < 40)
        rt_log("coop: en: zstuck: the copy Gibdo %llx's %s in slot %u let go of as its owner's (%s)%s, at %.2f %.2f %.2f (%s)", (unsigned long long)gibdo, w->name, w->slot, how,
               weapon ? ", offered to the object mirror as the copy of its owner's" : "", at[0], at[1], at[2], w->has_pos ? "its owner's place" : "where it lies");
}
static void zs_drop_bufs(Cpu *c, ZIn *z) {   // (busy: the entry's handle released and its link let go of)
    coop_handle_release(c, z->handle);
    if (z->link[0x15] || zs_link_actor((uint64_t)(uintptr_t)z->link)) coop_guest_call(c, g(FN_LINK_FREE), (uint64_t)(uintptr_t)z->link, 0, 0, 0);
}
// One entry of the copy, busy here (w its snapshot, results written into it). 1: free it
static int zs_work(Cpu *c, uint64_t actor, ZIn *z, ZIn *w, uint64_t node, int16_t ei, uint32_t f, int owner_stands) {
    if (w->dropped) return 0;   // (let go of by its Gibdo's death here: its owner's word settles it, en_zstuck_frame; never made again)
    if (w->st == ZS_ATT && owner_stands) {
        plat_mutex_lock(&zs_lk);
        z->at = f;
        plat_mutex_unlock(&zs_lk);
    } else if (w->st == ZS_ATT && f - w->at > 300) {   // (not said again in 5 s, twice its repeat: gone)
        plat_mutex_lock(&zs_lk);
        if (z->wgen == w->wgen && z->st == ZS_ATT) z->st = ZS_GONE, z->at = f;
        w->st = z->st, w->at = z->at;
        plat_mutex_unlock(&zs_lk);
    }
    w->gibdo = actor, w->ggen = zs_gen(actor);
    uint64_t L = node ? node + ZN_L + 0x18ull * w->slot : 0, own = L ? zs_link_actor(L) : 0, mine = zs_link_actor((uint64_t)(uintptr_t)z->link);
    uint64_t item = own ? own : mine, ilink = own ? L : (uint64_t)(uintptr_t)z->link;
    if (item) {
        w->it = item, w->it_ref = coop_rd_ptr(ilink + 8), w->it_own = own != 0;
        coop_rd(ilink + 0x10, &w->it_rid, 4);
    }
    if (w->st == ZS_GONE) {
        if (item) zs_delete(c, item);
        if (f - w->at > 120) { zs_drop_bufs(c, z); return 1; }
        return 0;
    }
    if (w->st == ZS_REL) {   // (let go of by its owner: zs_let_go)
        if (item && !w->let_go) zs_let_go(c, actor, w, item, w->it_ref, w->it_rid, ilink, "its Gibdo's update");
        w->let_go = 1;
        if (f - w->at > 120) { zs_drop_bufs(c, z); return 1; }
        return 0;
    }
    char inm[48] = "";
    if (item && strcmp(coop_actor_name(item, inm, sizeof inm), w->name)) w->pass = 0xff;   // (another item than its owner's)
    if (item && w->pass == 0xff) {
        zs_delete(c, item), coop_guest_call(c, g(FN_LINK_FREE), ilink, 0, 0, 0), w->pass = 0, w->tries = 0, w->made_at = 0, w->let_go = 0;
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: zstuck: the copy %s %llx's slot %u held %s, its owner's %s: deleted, made again", en_tab[ei].name, (unsigned long long)actor, w->slot, inm, w->name);
        return 0;
    }
    if (w->pass == 0xff) w->pass = 0;
    if (!item && w->made_at) {   // (made and attached here once, gone while its owner's holds it: taken by this game's
                                 // Link, or let go of by this game's own physics; not made again: not covered, logged once)
        if (!w->let_go) {
            w->let_go = 1;
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: zstuck: the copy %s %llx's %s in slot %u is gone here while its owner's holds it (taken here?): not made again", en_tab[ei].name, (unsigned long long)actor, w->name, w->slot);
        }
        return 0;
    }
    if (!item) {
        int st = coop_handle_status(z->handle);
        if (st == 3) {
            uint64_t ref = 0, a = coop_claim(c, z->handle, z->link, &ref);
            if (a) w->pass = 0, w->made_at = f, w->claim_fail = 0, atomic_fetch_add(&n_made, 1);
            else if (++w->claim_fail >= 3) coop_handle_release(c, z->handle), w->claim_fail = 0, w->tries++, atomic_fetch_add(&n_fail, 1);   // (made but not claimable: given up, made again at most 3 times)
            return 0;
        }
        if (st && f - w->tried_at < 300) return 0;   // (under way)
        if (st) coop_handle_release(c, z->handle), atomic_fetch_add(&n_fail, 1);
        if (w->tries >= 3 || (w->tried_at && f - w->tried_at < 30)) return 0;
        float pos[3], rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        if (!coop_rd(actor + COOP_ACTOR_POS, pos, 12)) return 0;
        uint64_t ta = tl_act_actor;
        tl_act_actor = 0;   // (not under a copy's action: the create request refuses those)
        int ok = coop_request_create_parent(c, w->name, pos, rot, z->handle, actor);   // (the Gibdo its parent, as make passes it)
        tl_act_actor = ta;
        w->tries++, w->tried_at = f;
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: zstuck: the copy %s %llx makes %s for its owner's slot %u (%s)", en_tab[ei].name, (unsigned long long)actor, w->name, w->slot, ok ? "asked" : "refused");
        return 0;
    }
    // (an item of the stated name, its own node's or made here: given its owner's bone and tilt, the stated word wins)
    if (own && !w->made_at) w->made_at = f;
    if (w->pass < 2) {
        int r = zs_attach(c, item, ilink, actor, w);
        if (r > 0) {
            w->pass = 2, atomic_fetch_add(&n_att, 1);
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: zstuck: the copy %s %llx's %s (%s) attached at %s as its owner's slot %u (%u frames after it was made)", en_tab[ei].name, (unsigned long long)actor, w->name, own ? "its own node's" : "made here", w->bone, w->slot, f - w->made_at);
        } else if (r == 0) w->pass = 1;
        if (r < 0) return 0;
    }
    if (!zs_hold(c, item, ilink, actor) && w->pass == 2 && !w->let_go) {   // (no longer the Gibdo's here: left alone)
        w->let_go = 1;
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 30) rt_log("coop: en: zstuck: the copy %s %llx's %s in slot %u is no longer held by it here (its parent link): not held", en_tab[ei].name, (unsigned long long)actor, w->name, w->slot);
    }
    return 0;
}
// A copy Gibdo's own cause-16 death past its signal (phase 4 on, the tick that ends in its delete): each item it holds
// let go of where it lies, as the owner's update lets go of its own at that death. Its leave deletes what is still
// linked then, and the owner's let-go came too late for it: build/zstuck-drop2, B's copy freed at its owner's end at
// phase 3, given the signal (coop_enemy_hit.c death_signal_due), its arrow removed 0.2 s on, A's lying there to the
// record's end. Kept as dropped: the owner's word since settles it (en_zstuck_frame): a let-go places it at its owner's
// item's place, a gone deletes it. From the copy's pre-calc, with its entry or ended as its owner did.
static void zs_death_drop(Cpu *c, uint64_t actor, EnCell *m) {
    uint64_t D = coop_rd_ptr(en_comps(actor) + 0x1c8);
    uint32_t dw = 0, f = coop_sess_run_no();
    if (!D || !coop_rd(D + 0x20, &dw, 4) || !(dw & 1) || ((dw >> 4) & 0x1f) != 16 || ((dw >> 1) & 7) < 4) return;
    int cell = (int)(m - en_map) & 4095;
    uint64_t node = zs_node_of(actor, cell);
    uint32_t gen = zs_gen(actor);
    int n_for = 0, n_att = 0, n_item = 0, n_link = 0, n_drop = 0, n_done = 0;   // (what it found, said once per dying copy below)
    for (int j = 0; j < ZI_N; j++) {
        if (zi[j].used && zi[j].gibdo == actor && zi[j].ggen == gen) { n_for++; if (zi[j].dropped || zi[j].let_go) n_done++; }
        if (!zi[j].used || zi[j].gibdo != actor || zi[j].ggen != gen || zi[j].dropped || zi[j].st != ZS_ATT || zi[j].busy) continue;   // (a racy first look: taken under the lock below)
        ZIn w;
        if (!zs_take(j, (Enid){0}, 1, &w)) continue;
        if (w.gibdo == actor && w.ggen == gen && w.st == ZS_ATT && !w.dropped && !w.let_go) {
            n_att++;
            uint64_t L = node ? node + ZN_L + 0x18ull * w.slot : 0, own = L ? zs_link_actor(L) : 0, mine = zs_link_actor((uint64_t)(uintptr_t)zi[j].link);
            uint64_t item = own ? own : mine, ilink = own ? L : (uint64_t)(uintptr_t)zi[j].link;
            // (still its Gibdo's, its parent link C+0x70 the Gibdo's as zs_hold reads it: one this game's Link took is
            // its Link's, left alone; zs_work, which sees that, does not run on this path)
            uint64_t C = item ? coop_rd_ptr(en_comps(item) + 0x18) : 0;
            n_item += item != 0;
            if (item && (!C || zs_link_actor(C + 0x70) != actor)) item = 0, w.let_go = 1, n_link++;
            if (item) {
                n_drop++;
                w.it = item, w.it_ref = coop_rd_ptr(ilink + 8), w.it_own = own != 0;
                coop_rd(ilink + 0x10, &w.it_rid, 4);
                w.by_death = 1, w.has_pos = 0;   // (where it lies: the place its owner's word may give comes after)
                zs_let_go(c, actor, &w, item, w.it_ref, w.it_rid, ilink, "its own cause-16 death here");
                w.let_go = 1, w.dropped = 1, w.dropped_at = f ? f : 1;
            }
        }
        zs_put(j, &w, 0);
    }
    {   // (once per dying copy: the entries held for it, those still held, their items found, left as a Link's, dropped)
        static uint64_t said_for[16];
        static int said_at, said_n;
        int seen = 0;
        plat_mutex_lock(&zs_lk);
        for (int i = 0; i < 16 && !seen; i++) seen = said_for[i] == actor;
        if (!seen) said_for[said_at] = actor, said_at = (said_at + 1) & 15;
        int say = !seen && said_n++ < 40;
        plat_mutex_unlock(&zs_lk);
        if (say)
            rt_log("coop: en: zstuck: the copy Gibdo %llx at its own cause-16 death (death word %x, phase %u): %d entries for it (%d let go of already), %d held: %d items found, %d its Link's (left), %d dropped where they lie",
                   (unsigned long long)actor, dw, (dw >> 1) & 7, n_for, n_done, n_att, n_item, n_link, n_drop);
    }
}
void en_zstuck_end_hold(Cpu *c, uint64_t actor, EnCell *m) {   // (coop_enemy_hit.c en_hit_end_hold: a copy ended as its owner did)
    if (!atomic_load_explicit(&coop_zstuck_any, memory_order_relaxed)) return;
    char nm[24];
    if (strncmp(coop_actor_name(actor, nm, sizeof nm), "Enemy_Zombie_Junior", 19)) return;
    // (the calc's v0 and v1 put back: the guest calls keep only x0-x30 and sp, and this path, from en_copy_precalc, has
    // no save around it as en_fx_precalc has around en_zstuck_copy; the lead's review of 95bf5c5a0)
    __uint128_t v[2];
    memcpy(v, c->v, sizeof v);
    zs_death_drop(c, actor, m);
    memcpy(c->v, v, sizeof v);
}
// The copy's pre-calc (coop_enemy_fx.c en_fx_precalc, its v registers kept there), every frame: the update's writes
// are every frame's
void en_zstuck_copy(Cpu *c, uint64_t actor, EnCell *m) {
    if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY) return;
    int cell = (int)(m - en_map) & 4095;
    int16_t ei = atomic_load(&m->en);
    if (ei < 0 || ei >= EN_N || !en_tab[ei].used || !zs_kind(ei)) return;
    uint32_t f = coop_sess_run_no();
    Enid id = en_tab[ei].id;
    int ops = coop_sess_peer(en_peer_id(en_tab[ei].owner)), owner_stands = ops == COOP_SESS_PAUSED || ops == COOP_SESS_LOADING;
    plat_mutex_lock(&zs_lk);
    if (zo[cell].actor == actor) memset(&zo[cell], 0, sizeof zo[cell]);   // (a copy now: what it stated as owner is let go of)
    plat_mutex_unlock(&zs_lk);
    uint64_t node = zs_node_of(actor, cell);   // (its own node: this game ran it before)
    for (int j = 0; j < ZI_N; j++) {
        ZIn w;
        if (!zs_take(j, id, 0, &w)) continue;
        w.cell = (int16_t)cell;
        int fr = zs_work(c, actor, &zi[j], &w, node, ei, f, owner_stands);
        zs_put(j, &w, fr);
    }
    zs_death_drop(c, actor, m);
}
// Every frame (coop_players.c, the player's tick): (1) a let-go on the copy not made yet by its Gibdo's pre-calc, which
// stops once the Gibdo's entry is freed at its owner's death end, made here through the link the item was last worked
// through; (2) an owner's Gibdo that died and is gone before its last let-go was looked at (the release is the death's
// last tick): each slot it stated held is stated now, let go of when its item lives on (with its place), else gone. Its
// owner's death end may already be out; the copies take a let-go also then (en_zstuck_msg).
void en_zstuck_frame(Cpu *c) {
    if (!atomic_load_explicit(&coop_zstuck_any, memory_order_relaxed)) return;
    uint32_t fn = coop_sess_run_no();
    for (int j = 0; j < ZI_N; j++) {   // (an item let go of by its Gibdo's death here, zs_death_drop: settled by its owner's word)
        if (!zi[j].used || !zi[j].dropped || zi[j].settled || zi[j].st == ZS_ATT || zi[j].busy) continue;   // (a racy first look)
        ZIn w;
        if (!zs_take(j, (Enid){0}, 1, &w)) continue;
        if (w.dropped && !w.settled && w.st != ZS_ATT) {
            uint64_t item = zs_item_live(w.it, w.it_ref, w.it_rid) ? w.it : 0;
            float was[3] = {0};
            if (item) coop_rd(item + COOP_ACTOR_POS, was, 12);
            // (a let-go by its death, pad 1: placed where its owner's lies; a let-go with pad 0, its owner's Link took it
            // there, or a gone, its owner's deleted by its Gibdo's leave: deleted, as zs_let_go deletes a weapon let go
            // of by a live Gibdo; the object mirror shows the taken one. The lead's review of 95bf5c5a0)
            if (item && w.st == ZS_REL && w.by_death && w.has_pos) {
                static __thread _Alignas(16) float at[4];
                at[0] = w.pos[0], at[1] = w.pos[1], at[2] = w.pos[2], at[3] = 0;
                if (zs_item_live(item, w.it_ref, w.it_rid)) coop_guest_call(c, g(FN_PLACE), item, (uint64_t)(uintptr_t)at, 0, 0);
            } else if (item && (w.st == ZS_GONE || !w.by_death)) zs_delete(c, item);
            w.settled = 1;
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 40)
                rt_log("coop: en: zstuck: the copy Gibdo %llx's %s in slot %u, let go of by its death here at %.2f %.2f %.2f: its owner's word %s%s, %u frames on", (unsigned long long)w.gibdo, w.name, w.slot, was[0], was[1], was[2],
                       w.st == ZS_REL ? "let go of" : "gone", !item ? " (the item already gone here)" : w.st == ZS_REL && w.by_death ? (w.has_pos ? ": placed where its owner's lies" : ": no place given, left") : w.st == ZS_REL ? " by its Link: deleted" : ": deleted", fn - w.dropped_at);
            zs_drop_bufs(c, &zi[j]);
        }
        zs_put(j, &w, w.settled);
    }
    for (int j = 0; j < ZI_N; j++) {
        if (!zi[j].used || zi[j].st != ZS_REL || zi[j].let_go || zi[j].busy) continue;   // (a racy first look: taken under the lock below)
        ZIn w;
        if (!zs_take(j, (Enid){0}, 1, &w)) continue;
        if (w.st == ZS_REL && !w.let_go) {
            uint64_t item = zs_item_live(w.it, w.it_ref, w.it_rid) ? w.it : 0, lk = 0;
            if (item && w.it_own) {   // (its node's link: only through the node found again for a live Gibdo, never a freed one)
                uint64_t nd = w.gibdo && alive_st(w.gibdo) && w.cell >= 0 ? zs_node_of(w.gibdo, w.cell) : 0, L = nd ? nd + ZN_L + 0x18ull * w.slot : 0;
                if (L && zs_still(L, item)) lk = L;
            } else if (item && zs_still((uint64_t)(uintptr_t)zi[j].link, item)) lk = (uint64_t)(uintptr_t)zi[j].link;
            if (item) zs_let_go(c, w.gibdo, &w, item, w.it_ref, w.it_rid, lk, "its Gibdo's entry gone here");
            else if (w.it) {   // (its item already gone here, by the copy's own death: nothing to let go of, nothing made)
                static _Atomic int said;
                if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: en: zstuck: the copy Gibdo %llx's %s in slot %u: its owner's let-go came after the item was gone here", (unsigned long long)w.gibdo, w.name, w.slot);
            }
            w.let_go = 1;
        }
        zs_put(j, &w, 0);
    }
    MZStuck q[8];
    char nm[8][40], gname[8][40];
    float at[8][3];
    uint64_t its[8];
    uint32_t edw[8];
    int nq = 0;
    plat_mutex_lock(&zs_lk);
    for (int cell = 0; cell < 4096 && nq + ZS_SLOTS <= 8; cell++) {
        uint32_t dw = zo[cell].dw;
        if (!zo[cell].actor || !((dw & 1) && (dw & 0xe)) || alive_st(zo[cell].actor)) continue;
        // (a cause-16 death, at whatever phase it was last seen: its release may come in a tick the pre-calc never saw,
        // build/zstuck-drop2's phase 4 then the end, its arrow alive; else the leave's: gone. Judged ZS_END_WAIT frames
        // after the end was first seen, by each item's own reference: one the leave asked to delete can still read alive
        // in the frame it was asked)
        int death16 = ((dw >> 4) & 0x1f) == 16;
        enum { ZS_END_WAIT = 3 };
        if (death16) {
            if (!zo[cell].end_at) { zo[cell].end_at = fn ? fn : 1; continue; }
            if (fn - zo[cell].end_at < ZS_END_WAIT) continue;
        }
        for (int k = 0; k < ZS_SLOTS; k++) {
            if (zo[cell].k[k].st != ZS_ATT) continue;
            uint64_t it = zo[cell].k[k].item, ref = zo[cell].k[k].ref;
            uint32_t rid = 0;
            int lives = death16 && ref && coop_rd(ref + 0x48, &rid, 4) && rid == zo[cell].k[k].rid && coop_rd_ptr(ref + 0x40) == it && alive_st(it);
            MZStuck *w = &q[nq];
            memset(w, 0, sizeof *w), memset(nm[nq], 0, sizeof nm[0]), memset(at[nq], 0, sizeof at[0]), its[nq] = 0, edw[nq] = dw;
            w->id = zo[cell].id, w->seq = ++zo[cell].k[k].seq, w->life = zo[cell].life, w->slot = (uint8_t)k, w->st = lives ? ZS_REL : ZS_GONE;
            {   // (a drop, pad 1, unless a live actor other than its gone Gibdo holds it: a Link took it, pad 0)
                uint64_t IC = lives ? coop_rd_ptr(en_comps(it) + 0x18) : 0, holder = IC ? zs_link_actor(IC + 0x70) : 0;
                w->pad = (uint8_t)(lives && (!holder || holder == zo[cell].actor));
            }
            memcpy(gname[nq], zo[cell].name, sizeof gname[0]);
            if (lives) coop_actor_name(it, nm[nq], sizeof nm[0]), coop_rd(it + COOP_ACTOR_POS, at[nq], 12), memcpy(w->pos, at[nq], 12), its[nq] = it;
            zo[cell].k[k].st = w->st;
            atomic_fetch_add(lives ? &n_rel : &n_gone, 1);
            nq++;
        }
        memset(&zo[cell], 0, sizeof zo[cell]);
    }
    plat_mutex_unlock(&zs_lk);
    zs_send(q, nq);
    for (int i = 0; i < nq; i++) {
        if (its[i] && q[i].pad && !strncmp(nm[i], "Weapon_", 7)) zs_note_drop(its[i], gname[i], at[i]);   // (a drop only: one a Link holds is its Link's)
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 40)
        {
            if (q[i].st == ZS_REL) rt_log("coop: en: zstuck: %s (run here, now gone) slot %u: its item lives on, let go of: %s at %.2f %.2f %.2f, stated at its end", gname[i], q[i].slot, nm[i], at[i][0], at[i][1], at[i][2]);
            else rt_log("coop: en: zstuck: %s (run here, now gone) slot %u: its item gone (death word %x, phase %u, cause %u), stated at its end", gname[i], q[i].slot, edw[i], (edw[i] >> 1) & 7, (edw[i] >> 4) & 0x1f);
        }
    }
}
// Held items whose Gibdo no longer lives here, or whose Gibdo this game now runs and has not taken them into its node
// in 10 s (its node never ticked): deleted. From any copy's pre-calc and the node's tick, once a second
void en_zstuck_sweep(Cpu *c) {
    static _Atomic uint32_t last;
    uint32_t f = coop_sess_run_no(), l = atomic_load(&last);
    if (f - l < 60 || !atomic_compare_exchange_strong(&last, &l, f)) return;
    uint64_t me = coop_ctr_me();
    for (int j = 0; j < ZI_N; j++) {
        ZIn w;
        if (!zs_take(j, (Enid){0}, 1, &w)) continue;
        int known = 0, mine_now = 0;
        for (int i = 0; i < EN_N && !known; i++) if (en_tab[i].used && enid_eq(en_tab[i].id, w.id)) known = 1, mine_now = en_tab[i].owner == me;
        int stale = !known || (w.gibdo && !alive_st(w.gibdo)) || (mine_now && f - w.at > 600);
        if (stale && w.st == ZS_REL && !w.let_go && f - w.at < 300) stale = 0;   // (its let-go to be made: en_zstuck_frame)
        // (held for a copy Gibdo still alive in a cause-16 death, its entry freed at its owner's end: kept for its drop,
        // zs_death_drop, and its owner's word, which the reader takes only for an entry it still has. Freed here at once,
        // neither came: build/zstuck-drop3, B's three items deleted by the leave 0.23 s after the copy's end, nothing let go)
        // (2 s after its owner's last word at most: a death that never reaches its delete keeps nothing for long)
        if (stale && w.st == ZS_ATT && !w.dropped && w.gibdo && alive_st(w.gibdo) && zs_gen(w.gibdo) == w.ggen && f - w.at < 120) {
            uint64_t GD = coop_rd_ptr(en_comps(w.gibdo) + 0x1c8);
            uint32_t gw = 0;
            if (GD && coop_rd(GD + 0x20, &gw, 4) && (gw & 1) && (gw & 0xe) && ((gw >> 4) & 0x1f) == 16) stale = 0;
        }
        // (let go of by its Gibdo's death here: kept for its owner's word 5 s, en_zstuck_frame; with none it lies as dropped,
        // what the owner's game does at that death, and the entry alone is freed)
        if (stale && w.dropped && !w.settled && f - w.dropped_at < 300) stale = 0;
        if (stale && w.dropped) { zs_drop_bufs(c, &zi[j]), zs_put(j, &w, 1); continue; }
        if (stale) {
            uint64_t it = zs_link_actor((uint64_t)(uintptr_t)zi[j].link);
            if (it) zs_delete(c, it);
            zs_drop_bufs(c, &zi[j]);
        }
        zs_put(j, &w, stale);
    }
    static _Atomic uint32_t sum_last, said_f;
    uint32_t v[12] = {atomic_load(&n_said), atomic_load(&n_rel), atomic_load(&n_gone), atomic_load(&n_taken), atomic_load(&n_made), atomic_load(&n_fail), atomic_load(&n_att),
                      atomic_load(&n_relh), atomic_load(&n_del), atomic_load(&n_adopt), atomic_load(&n_adopt_fail), atomic_load(&n_bad)};
    uint32_t sum = 0, sf = atomic_load(&said_f);
    for (int i = 0; i < 12; i++) sum += v[i];
    if (sum && sum != atomic_load(&sum_last) && f - sf >= 1800 && atomic_compare_exchange_strong(&said_f, &sf, f)) {
        atomic_store(&sum_last, sum);
        rt_log("coop: en: zstuck: run here %u slots told held, %u let go, %u gone; on copies %u words taken, %u items made, %u makes failed, %u attached, %u let go, %u deleted; at take-overs %u adopted, %u not; %u words refused, in all",
               v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11]);
    }
}

// (a slot's own create handle of the roll given up: a create already done (status 3) is claimed and its item deleted,
// else it is cancelled as the leave does, the handle cleared after either way, as the leave clears it)
static void zs_unmake(Cpu *c, uint64_t H) {
    if (!coop_rd_ptr(H)) return;
    if (coop_handle_status((const uint8_t *)(uintptr_t)H) == 3) {
        static __thread _Alignas(16) uint8_t tl[0x40];
        uint64_t ref = 0, a = coop_claim(c, (uint8_t *)(uintptr_t)H, tl, &ref);
        if (a) zs_delete(c, a);
        if (tl[0x15] || zs_link_actor((uint64_t)(uintptr_t)tl)) coop_guest_call(c, g(FN_LINK_FREE), (uint64_t)(uintptr_t)tl, 0, 0, 0);
    } else coop_guest_call(c, g(FN_CREATE_CANCEL), H, 1, 0, 0);
    *(volatile uint64_t *)(uintptr_t)H = 0;
}

// ---- The node's tick (coop_enemy_copy.c en_copy_hook, main+0x1920, x0 the node): its node noted, and at a take-over
// the items this game held as a copy moved into it before its update runs, once its enter has rolled ----
void en_zstuck_tick(Cpu *c, uint64_t node) {
    uint64_t actor = node_actor(node);
    EnCell *m = actor > 0x10000 ? en_cell_of(actor) : NULL;
    if (!m) return;
    int cell = (int)(m - en_map) & 4095;
    plat_mutex_lock(&zs_lk);
    if (atomic_load(&zn[cell].node) != node || atomic_load(&zn[cell].actor) != actor) atomic_store(&zn[cell].actor, actor), atomic_store(&zn[cell].node, node), zn_seen[cell] = 0;
    uint32_t seen = ++zn_seen[cell];
    plat_mutex_unlock(&zs_lk);
    en_zstuck_sweep(c);
    if (atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return;
    int16_t ei = atomic_load(&m->en);
    if (ei < 0 || ei >= EN_N || !en_tab[ei].used) return;
    Enid id = en_tab[ei].id;
    int any = 0, held = 0;
    uint8_t none = 0;   // (the slots its owner before said are empty: "An owner's slots with nothing in them")
    plat_mutex_lock(&zs_lk);
    for (int j = 0; j < ZI_N; j++) if (zi[j].used && enid_eq(zi[j].id, id)) any = 1, held |= zi[j].busy;
    int ze_at = ze_find(id);
    if (ze_at >= 0) none = ze[ze_at].mask;
    plat_mutex_unlock(&zs_lk);
    if ((!any && !none) || held) return;   // (one held by another thread (the sweep): the adoption waits for the next tick, so no slot is skipped)
    int32_t n0 = 0;
    coop_rd(node + ZN_N, &n0, 4);
    uint64_t h[ZS_SLOTS];
    uint8_t dn[ZS_SLOTS] = {0};
    int lv[ZS_SLOTS], rolled = 0;
    for (int k = 0; k < ZS_SLOTS; k++) {
        h[k] = coop_rd_ptr(node + ZN_H + 8ull * k), lv[k] = zs_link_actor(node + ZN_L + 0x18ull * k) != 0, coop_rd(node + ZN_DONE + k, &dn[k], 1);
        if (k < n0 && (h[k] || lv[k])) rolled = 1;
    }
    // (adopted only once the enter has rolled: a count with a create or a link under it; a roll of nothing is waited for
    // 30 ticks, after which no enter can come any more)
    if (n0 < 0 || n0 > ZS_SLOTS || (!rolled && seen < 30)) return;
    char gnm[48];
    coop_actor_name(actor, gnm, sizeof gnm);
    rt_log("coop: en: zstuck: %s %llx taken over: its node %llx at tick %u: count %d; handles %llx %llx %llx; links live %d %d %d; done %u %u %u", gnm, (unsigned long long)actor,
           (unsigned long long)node, seen, n0, (unsigned long long)h[0], (unsigned long long)h[1], (unsigned long long)h[2], lv[0], lv[1], lv[2], dn[0], dn[1], dn[2]);
    int top = 0, nst = -1;   // (top: one past the highest slot adopted)
    plat_mutex_lock(&zs_lk);
    ze_at = ze_find(id);
    if (ze_at >= 0) ze[ze_at].used = 0;   // (used once: from here this game says its own)
    plat_mutex_unlock(&zs_lk);
    for (int j = 0; j < ZI_N; j++) {
        ZIn w;
        if (!zs_take(j, id, 0, &w)) continue;
        ZIn *z = &zi[j];
        if (w.st == ZS_ATT && (int)w.n > nst) nst = w.n;
        uint64_t mine = zs_link_actor((uint64_t)(uintptr_t)z->link), L = node + ZN_L + 0x18ull * w.slot, H = node + ZN_H + 8ull * w.slot;
        int ok = 0;
        if (w.st == ZS_ATT && mine && w.pass == 2 && !zs_link_actor(L) && coop_rd_ptr(node) == g(ZS_VT) && node_actor(node) == actor) {
            zs_unmake(c, H);   // (the roll's own create in that slot)
            coop_guest_call(c, g(FN_LINK_FREE), (uint64_t)(uintptr_t)z->link, 0, 0, 0);
            ok = (int)(coop_guest_call(c, g(FN_LINK_OWN), L, mine, 8, 0) & 1) && zs_link_actor(L) == mine;
            if (ok && coop_rd_ptr(node) == g(ZS_VT)) {
                memcpy((void *)(uintptr_t)(node + ZN_REC + 16ull * w.slot), w.rec, 16);
                *(volatile uint8_t *)(uintptr_t)(node + ZN_DONE + w.slot) = 1;
                if (w.slot + 1 > top) top = w.slot + 1;
            }
        }
        if (w.st == ZS_ATT && mine) {
            atomic_fetch_add(ok ? &n_adopt : &n_adopt_fail, 1);
            if (!ok) zs_delete(c, mine);   // (not linked by the node: not left loose)
            rt_log("coop: en: zstuck: %s %llx taken over: its copy's %s in slot %u %s", gnm, (unsigned long long)actor, w.name, w.slot,
                   ok ? "moved into its node, kept attached" : "not moved (not attached yet, or the node's slot already holds one): deleted");
        }
        coop_handle_release(c, z->handle);
        if (!ok && z->link[0x15]) coop_guest_call(c, g(FN_LINK_FREE), (uint64_t)(uintptr_t)z->link, 0, 0, 0);
        zs_put(j, &w, 1);
    }
    // The count: every adopted slot under it, and the stated count where the roll's was larger (its extra slots given
    // up). A slot under the count with neither a handle nor a link is taken by the update as "all gone"
    // (main+0x24975ac and node+0xb8, per slot: L_7002496ac4), so one left so is logged.
    if ((top || nst >= 0) && coop_rd_ptr(node) == g(ZS_VT) && node_actor(node) == actor) {
        int32_t n = n0, want = n;
        if (nst >= 0 && nst < want) want = nst;
        if (top > want) want = top;
        for (int k = want; k < n; k++) {
            uint64_t L = node + ZN_L + 0x18ull * k, it = zs_link_actor(L);
            zs_unmake(c, node + ZN_H + 8ull * k);
            if (it) zs_delete(c, it), coop_guest_call(c, g(FN_LINK_FREE), L, 0, 0, 0);
        }
        int gap = 0;
        for (int k = 0; k < want; k++) gap += !coop_rd_ptr(node + ZN_H + 8ull * k) && !zs_link_actor(node + ZN_L + 0x18ull * k);
        if (want != n0) *(volatile int32_t *)(uintptr_t)(node + ZN_N) = want;
        rt_log("coop: en: zstuck: %llx taken over: its node's count %d (its roll's %d, its owner's %d)%s", (unsigned long long)actor, want, n0, nst, gap ? "; a slot under it holds nothing (the update will take it as all gone)" : "");
    }
    // The slots its owner said are empty: the roll's create or item there given up. With no slot of the roll left the
    // count is 0, as a roll of nothing has it; else the emptied slot under it would have the update tell its "all gone" to
    // the Gibdo (main+0x24975ac, an event, once by node+0xb8), which its owner told when it lost it: node+0xb8 is set here.
    if (none && coop_rd_ptr(node) == g(ZS_VT) && node_actor(node) == actor) {
        int32_t n = 0;
        int cut = 0, left = 0;
        coop_rd(node + ZN_N, &n, 4);
        for (int k = 0; k < ZS_SLOTS; k++) {
            uint64_t L = node + ZN_L + 0x18ull * k, H = node + ZN_H + 8ull * k, it = zs_link_actor(L);
            if (!(none >> k & 1)) { if (k < n && (it || coop_rd_ptr(H))) left = k + 1; continue; }
            if (!it && !coop_rd_ptr(H)) continue;
            zs_unmake(c, H);
            if (it) zs_delete(c, it), coop_guest_call(c, g(FN_LINK_FREE), L, 0, 0, 0);
            cut++;
        }
        if (cut && n >= 0 && n <= ZS_SLOTS && coop_rd_ptr(node) == g(ZS_VT)) {
            if (left < n) *(volatile int32_t *)(uintptr_t)(node + ZN_N) = left;
            if (left) *(volatile uint8_t *)(uintptr_t)(node + ZN_TOLD) = 1;
        }
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: zstuck: %llx taken over: its owner had nothing in slots %x: %d of the roll's given up, its count %d -> %d", (unsigned long long)actor, none, cut, n, cut ? left : n);
    }
}
