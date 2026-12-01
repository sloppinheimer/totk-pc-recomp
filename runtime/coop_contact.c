// A blow's contacts: a stand-in takes no hits, an enemy copy keeps only this game's player's blows; the contact kept for a Zonai device's hit test. Moved out of coop_world.c as
// it was (docs/coop/enemy-sync.md B.28); the packets come in through that file's reader of the HIT channel.
#include <math.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_far.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_notices.h"
#include "coop_world_int.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"


// An actor's reference object (+0x40 the actor), from a pointer in the actor's first 0x1000 bytes: what a hit record
// names its attacker by. 0 none found.
// A body's hits are built in its damage component's hit update, main+0x300a30, from the contacts waiting in the list
// at [dc+0x1910]+0x50 (count +0x18, capacity +8, 0x1c0-byte records from +0x10; main+0x1cd0c80 runs main+0x1cd263c on
// each): the attack's power (+0xa0), its kind (+0x90), the attacker's handles (+0x60, +0x78 with +0x94 bit 0), and
// the receiving body's own state, through main+0x1cd1b1c, which can cancel the hit (damage 0): a raised shield.
// brel: where the contact's body (+0x58) sat from the proxy's main body (enemy_body), plus 1; 0 not near it (a Link's
// is that body +0xb558, guarding or not, both Links, every run: TOTK_COOP_TEST_CONTACTS, 2026-11-06).
static uint64_t contact_list(uint64_t dc) {
    uint64_t o = coop_rd_ptr(dc + 0x1910);
    return o ? coop_rd_ptr(o + 0x50) : 0;
}
// Whose Link an actor is: 1 this game's, 2 a co-op Link (another player's stand-in here), 0 neither.
static int ct_is_link(uint64_t a) {
    if (!a) return 0;
    if (a == coop_world_me) return 1;
    uint64_t co[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS], n = coop_player_actors(co, ids, COOP_MAX_PLAYERS);
    for (int i = 0; i < n; i++) if (co[i] == a) return 2;
    return 0;
}
uint32_t coop_sess_frame_no(void);   // coop_sess.c
// A contact's two links as the game takes them (main+0x1cd263c): the striking object's at +0x60, the attacker's at +0x78
// when +0x94 bit 0 is set; with the bit clear the attacker is the striking object, and +0x78 is what an earlier contact
// left there. A link names its actor only while the reference still has the link's id. (Used for a stand-in's fused
// material; the other tests of this file read [+0x80]+0x40 and [+0x68]+0x40 without either check.)
static uint64_t contact_link(uint64_t l) {
    uint64_t ref = coop_rd_ptr(l + 8);
    uint32_t id = ~0u, rid = 0;
    return ref && coop_rd(l + 0x10, &id, 4) && id != ~0u && coop_rd(ref + 0x48, &rid, 4) && rid == id ? coop_rd_ptr(ref + 0x40) : 0;
}
static uint64_t contact_attacker(uint64_t e, uint64_t w) {
    uint8_t b = 0;
    return coop_rd(e + 0x94, &b, 1) && (b & 1) ? contact_link(e + 0x78) : w;
}

// The record of a blow on this game's Link that an enemy struck, by its own body or by what it holds, once per enemy and
// attack id: the enemy and whether this game runs it; the contact's attacker ([entry+0x80]+0x40) and striking object
// ([entry+0x68]+0x40) with their places, their distances from this Link and the striking object's holder; the enemy's
// ragdoll state ([comps+0x3e8]+0x20); the contact's victim body (+0x58), type, level and the two bytes after
// (+0x90..+0x93), power (+0xa0, an int: main+0x1cd263c multiplies it into the damage), attack id (+0x38) and class
// (+0x0b) (fields: research R14). Step 3's third gate run had a blow on a Link named after a copy that had nothing armed,
// 6.6 m off, while an enemy this game ran stood 2.4 m from the Link with a rising blow armed; the record does not say
// which body struck (research R34 3). 60 lines.
static void enemy_blow_log(uint64_t e) {
    int coop_enemy_role(uint64_t actor), coop_enemy_key(uint64_t actor, uint64_t *a, uint32_t *b);
    uint64_t coop_enemy_holder(uint64_t actor);
    uint64_t r1 = coop_rd_ptr(e + 0x68), r2 = coop_rd_ptr(e + 0x80), by = r2 ? coop_rd_ptr(r2 + 0x40) : 0, w = r1 ? coop_rd_ptr(r1 + 0x40) : 0;
    uint64_t en = by && coop_enemy_role(by) ? by : by ? coop_enemy_holder(by) : 0;
    if (!en && w) en = coop_enemy_role(w) ? w : coop_enemy_holder(w);
    if (!en || !coop_world_me) return;
    uint32_t aid = 0;
    coop_rd(e + 0x38, &aid, 4);
    // (a contact waits in several hit updates: one line per enemy and attack id; one with no id, per enemy and half
    // second; the enemy is in the key, so it does not matter whether attack ids are counted per attacker)
    uint64_t dk = (uint64_t)(aid ? aid : coop_sess_frame_no() / 30 | 0x80000000u) << 32 | (uint32_t)(en >> 4);
    static _Atomic uint64_t seen[16];
    static _Atomic uint32_t seen_w;
    for (int k = 0; k < 16; k++) if (atomic_load_explicit(&seen[k], memory_order_relaxed) == dk) return;
    atomic_store_explicit(&seen[atomic_fetch_add(&seen_w, 1) % 16], dk, memory_order_relaxed);
    uint64_t ka = 0;
    uint32_t kb = 0;
    coop_enemy_key(en, &ka, &kb);
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) >= 60) return;
    uint8_t tl[4] = {0}, cls = 0;
    int32_t power = 0, rs = -1;
    coop_rd(e + 0x90, tl, 4), coop_rd(e + 0xa0, &power, 4), coop_rd(e + 0x0b, &cls, 1);
    uint64_t rag = coop_rd_ptr(coop_rd_ptr(en + 0x228) + 0x3e8);   // (the enemy's components, then its ragdoll)
    if (rag) coop_rd(rag + 0x20, &rs, 4);
    float lp[3] = {0}, bp[3] = {0}, wp[3] = {0};
    coop_rd(coop_world_me + COOP_ACTOR_POS, lp, 12);
    if (by) coop_rd(by + COOP_ACTOR_POS, bp, 12);
    if (w) coop_rd(w + COOP_ACTOR_POS, wp, 12);
    float db = sqrtf((bp[0] - lp[0]) * (bp[0] - lp[0]) + (bp[1] - lp[1]) * (bp[1] - lp[1]) + (bp[2] - lp[2]) * (bp[2] - lp[2]));
    float dw = sqrtf((wp[0] - lp[0]) * (wp[0] - lp[0]) + (wp[1] - lp[1]) * (wp[1] - lp[1]) + (wp[2] - lp[2]) * (wp[2] - lp[2]));
    uint64_t wh = w ? coop_enemy_holder(w) : 0;
    char en_n[48], by_n[48], w_n[48], wh_n[48];
    rt_log("coop: contact: this Link struck by the enemy %s %016llx (%s): attacker %s at %.2f %.2f %.2f, %.1f m from this Link; "
           "striking object %s at %.2f %.2f %.2f, %.1f m, held by %s; the enemy's ragdoll state %d; victim body %llx, type %u level %u, %u %u, power %d, attack id %u, class %u",
           coop_actor_name(en, en_n, sizeof en_n), (unsigned long long)ka, coop_enemy_role(en) == 2 ? "a copy here" : "this game decides for it",
           by ? coop_actor_name(by, by_n, sizeof by_n) : "-", bp[0], bp[1], bp[2], by ? db : -1.f,
           w ? coop_actor_name(w, w_n, sizeof w_n) : "-", wp[0], wp[1], wp[2], w ? dw : -1.f, wh ? coop_actor_name(wh, wh_n, sizeof wh_n) : "nothing",
           (int)rs, (unsigned long long)coop_rd_ptr(e + 0x58), tl[0], tl[1], tl[2], tl[3], (int)power, aid, cls);
}

// The actor that shot x, by the handle at +0x70 of its Shootable component ([x +0x228] +0x440; as coop_ctn.c
// coop_ctn_emitter_of_followed), 0 none.
static uint64_t shooter_of(uint64_t x) {
    uint64_t t = x ? coop_rd_ptr(x + 0x228) : 0, sb = t ? coop_rd_ptr(t + 0x440) : 0;
    return sb ? contact_link(sb + 0x70) : 0;
}
// x, or the thing it was shot by, is another player's object here: a thrown material's field is no object of its own, its
// shooter is.
static int others_thing(uint64_t x) {
    int coop_players_others_object(uint64_t a);   // coop_players.c
    for (int hop = 0; x && hop < 3; hop++, x = shooter_of(x)) if (coop_players_others_object(x)) return 1;
    return 0;
}
// The enemy of the enemy sync that shot x, 0 none.
static uint64_t shooting_enemy(uint64_t x) {
    int coop_enemy_role(uint64_t actor);
    for (int hop = 0; x && hop < 3; hop++) if ((x = shooter_of(x)) && coop_enemy_role(x)) return x;
    return 0;
}
// x is an enemy another than a that the games have alike. (Not a itself: its own shot sent back at it is whoever sent it back's.)
static int synced_other(uint64_t x, uint64_t a) {
    int st = x && x != a ? en_cell_state(x) : EM_FREE;
    return st == EM_OWNED || st == EM_COPY;
}
// Another player's Link within 60 m of a: that player's game has a loaded, and so its copy of the enemy a. (My margin: the
// shortest range an enemy or animal was read to be kept in is a fox's 90 m, enemy-sync.md "keep range"; a Bokoblin's is 160 m.)
static int other_link_near(uint64_t a) {
    uint64_t coop_player_standin(int net_id);   // coop_players.c
    float p[3], q[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) return 0;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        uint64_t s = coop_player_standin(id);
        if (!s || !coop_rd(s + COOP_ACTOR_POS, q, 12)) continue;
        float x = p[0] - q[0], y = p[1] - q[1], z = p[2] - q[2];
        if (x * x + y * y + z * z < 60.f * 60.f) return 1;
    }
    return 0;
}

// The list l of contacts waiting on a (an enemy's part when of is not 0: the enemy's name): what a stand-in has fused, or a shot of
// it, striking by itself is taken out (the rule: contacts_filter). How many are left.
static int fused_out(uint64_t l, uint64_t a, uint64_t of) {
    int coop_fuse_held_att(uint64_t a), coop_fuse_held_shot(uint64_t a), coop_fuse_shot_going(uint64_t w);
    uint64_t base;
    int32_t cnt = 0, cap = 0;
    if (!l || !coop_rd(l + 0x18, &cnt, 4) || cnt <= 0 || !coop_rd(l + 8, &cap, 4) || cap <= 0) return 0;
    if (cnt > cap) cnt = cap;
    if (cnt > 64 || !(base = coop_rd_ptr(l + 0x10))) return 0;
    int keep = 0;
    for (int k = 0; k < cnt; k++) {
        uint64_t e = base + (uint64_t)k * CONTACT_SZ, w = contact_link(e + 0x60), by = contact_attacker(e, w);
        int lk = by ? ct_is_link(by) : 0;
        int drop = lk != 1 && ((w && (coop_fuse_held_shot(w) || coop_fuse_shot_going(w) || coop_fuse_held_att(w))) || (by && lk != 2 && (coop_fuse_held_att(by) || coop_fuse_held_shot(by))));
        if (drop) {
            static _Atomic uint32_t n[2];
            uint32_t q = atomic_fetch_add(&n[!!of], 1) + 1;
            char an[48], bn[48], wn[48], on[48];
            if (q <= 20 || !(q & (q - 1)))
                rt_log("coop: contact on %s%s%s by what a stand-in has fused (%s with %s): taken out (%u so far)", coop_actor_name(a, an, sizeof an), of ? ", a part of " : "", of ? coop_actor_name(of, on, sizeof on) : "",
                       by ? coop_actor_name(by, bn, sizeof bn) : "-", w ? coop_actor_name(w, wn, sizeof wn) : "-", q);
            continue;
        }
        if (keep != k) memmove((void *)(uintptr_t)(base + (uint64_t)keep * CONTACT_SZ), (const void *)(uintptr_t)e, CONTACT_SZ);
        keep++;
    }
    if (keep != cnt) { int32_t nc = keep; memcpy((void *)(uintptr_t)(l + 0x18), &nc, 4); }
    return keep;
}
// The parts of a whose contacts a's own damage step takes besides its own (main+0x300a30 -> main+0x1cd0bd8, its one caller in the lifted
// code): each part's list is [[part comps+0x428]+0x50] (main+0x1cd497c, main+0x1cd0c80 and main+0x1cd1000), not the one at
// [dc+0x1910]+0x50 contacts_filter looks at for a. (A part's own hit update comes to contacts_filter too, as what a part is, no enemy of
// the sync. A part's list is built before a's step, in a's own update: main+0x1c2a5d0, then main+0x300a30.) They are the rows of [comps+0x500] (a Talus's ore; main+0x1cd4884) and the "CoreBlock" list
// of the component [comps+0x528] (by its name a Flux Construct's blocks [guess]; main+0x1b11da8: a tree by name, then count +0x28 and pointers at +0x30,
// each asked by its calls +0x30 whether it counts and +0x98 for its actor, as main+0x1cd4db8 asks).
#define PARTS_MAX 96
static int parts_of(Cpu *c, uint64_t a, uint64_t *out) {
    uint64_t t = a ? coop_rd_ptr(a + 0x228) : 0, l = t ? coop_rd_ptr(t + 0x500) : 0, tree = t ? coop_rd_ptr(t + 0x528) : 0, arr;
    int32_t n = 0;
    int got = 0;
    if (l && coop_rd(l + 0x20, &n, 4) && n > 0 && n <= 64 && (arr = coop_rd_ptr(l + 0x28)))
        for (int i = 0; i < n; i++) if ((out[got] = contact_link(arr + (uint64_t)i * 0x20))) got++;
    uint64_t nd = tree && en_cell_state(a) ? coop_rd_ptr(tree + 0x28) : 0;
    for (int hop = 0; nd && hop < 24; hop++) {
        char key[16] = "";
        uint64_t s = coop_rd_ptr(nd + 0x18);
        for (int i = 0; s && i < 15 && coop_rd(s + (uint64_t)i, &key[i], 1) && key[i]; i++) key[i + 1] = 0;
        int o = strcmp("CoreBlock", key);
        if (o) { nd = coop_rd_ptr(nd + (o < 0 ? 0 : 8)); continue; }
        if (!coop_rd(nd + 0x28, &n, 4) || n <= 0 || n > 64 || !(arr = coop_rd_ptr(nd + 0x30))) break;
        typeof(c->v) sv;
        memcpy(&sv, &c->v, sizeof sv);
        for (int i = 0; i < n && got < PARTS_MAX; i++) {
            uint64_t p = coop_rd_ptr(arr + (uint64_t)i * 8), vt = p ? coop_rd_ptr(p) : 0, f = vt ? coop_rd_ptr(vt + 0x30) : 0, g = vt ? coop_rd_ptr(vt + 0x98) : 0;
            if (f && g && (coop_guest_call(c, f, p, 0, 0, 0) & 1) && (out[got] = coop_guest_call(c, g, p, a, 0, 0))) got++;
        }
        memcpy(&c->v, &sv, sizeof sv);
        break;
    }
    return got;
}
static uint64_t part_list(uint64_t part) {
    uint64_t t = part ? coop_rd_ptr(part + 0x228) : 0, o = t ? coop_rd_ptr(t + 0x428) : 0;
    return o ? coop_rd_ptr(o + 0x50) : 0;
}
// A contact (attacker by, striking object w) on a part of the enemy a, which a's own step takes: the reason it is another game's to
// count, 0 it is this game's. The rules contacts_filter has for a contact on a itself, in its order; each is explained there. Until
// 2026-12-01 a part had none of them (PLAN F16): a stand-in's blow on a Talus's ore was kept here, and its player's game, which has the same
// blow from its own Link on its own actor of the Talus, counted it too and, if that is a copy, told what it lost.
static const char *part_others(uint64_t a, uint64_t by, uint64_t w) {
    int coop_enemy_role(uint64_t actor), coop_enemy_shot_mirror(uint64_t proj), coop_players_standin_shot(uint64_t a), coop_enemy_recalled_here(uint64_t a), coop_enemy_recall_followed(uint64_t a);
    int coop_ctn_emitter_of_followed(uint64_t a), coop_hand_has(uint64_t a, int site);
    uint64_t coop_enemy_holder(uint64_t actor);
    int st = en_cell_state(a), lk = by ? ct_is_link(by) : 0;
    if (st != EM_OWNED && st != EM_COPY) return NULL;
    if (lk == 2 || coop_players_standin_shot(by) || coop_players_standin_shot(w)) return "a stand-in's blow, its player's game counts it";
    int recalled = coop_enemy_recalled_here(w) || coop_enemy_recalled_here(by), mine = lk == 1 || recalled;
    if (!recalled && ((w && coop_enemy_recall_followed(w)) || (by && coop_enemy_recall_followed(by)))) return "a projectile another game's Link recalls";
    int part = (w && coop_ctn_emitter_of_followed(w)) || (by && coop_ctn_emitter_of_followed(by));
    if (st == EM_COPY) {
        if ((by && by != a && !mine && (coop_enemy_role(by) || (coop_enemy_holder(by) && coop_enemy_holder(by) != a))) ||
            (w && !recalled && ((!mine && ((coop_enemy_holder(w) && coop_enemy_holder(w) != a) || synced_other(w, a) || synced_other(shooting_enemy(w), a))) || coop_enemy_shot_mirror(w))))
            return "another enemy's, the game that runs the struck one counts it";
        if (!mine && part) return "another player's part, its game counts it";
        if (!mine && (others_thing(by) || others_thing(w))) return "another player's object, its game counts it";
        return NULL;
    }
    if (!mine && !coop_enemy_role(by) && !coop_enemy_holder(by) && !coop_enemy_holder(w) && !coop_enemy_shot_mirror(w) && !shooting_enemy(w) && !coop_hand_has(w, -1) && !coop_hand_has(by, -1) &&
        (part || others_thing(by) || others_thing(w)) && other_link_near(a))
        return part ? "another player's part, its game counts it on its copy" : "another player's object, its game counts it on its copy";
    return NULL;
}
// The parts of an enemy: what a stand-in has fused, and what is another game's to count, taken out of each part's list before the enemy's
// step takes it. What is left on one that is not this Link's is logged.
static void parts_contacts(Cpu *c, uint64_t dc) {
    void coop_fuse_struck_rec(uint64_t victim, uint64_t by, uint64_t w);
    int coop_ctn_emitter_of_followed(uint64_t a);
    uint64_t a = coop_net_on() ? coop_rd_ptr(dc + 0x198) : 0, part[PARTS_MAX];
    uint16_t fl = 0;   // (bit 5: main+0x300a30 asks it before its call of main+0x1cd0bd8; without it the step takes none of its parts'
                       // contacts. Set once, as the component is made: main+0xe411b8, PLAN F16)
    int n = a && ct_is_link(a) != 2 && coop_rd(dc + 0x1148, &fl, 2) && (fl >> 5 & 1) ? parts_of(c, a, part) : 0;
    for (int i = 0; i < n; i++) {
        uint64_t l = part_list(part[i]), base;
        int left = fused_out(l, part[i], a), keep = 0;
        if (!left || !(base = coop_rd_ptr(l + 0x10))) continue;
        for (int k = 0; k < left; k++) {
            uint64_t e = base + (uint64_t)k * CONTACT_SZ, w = contact_link(e + 0x60), by = contact_attacker(e, w);
            const char *why = part_others(a, by, w);
            int st = en_cell_state(a), lk = by ? ct_is_link(by) : 0;
            char an[48], pn[48], bn[48], wn[48];
            if (why) {
                static _Atomic uint32_t nt;
                uint32_t q = atomic_fetch_add(&nt, 1) + 1;
                if (q <= 40 || !(q & (q - 1)))
                    rt_log("coop: contact: part: on %s, a part of %s %s, by %s with %s: taken out, %s (%u so far)", coop_actor_name(part[i], pn, sizeof pn), st == EM_COPY ? "the copy" : "this game's",
                           coop_actor_name(a, an, sizeof an), by ? coop_actor_name(by, bn, sizeof bn) : "-", w ? coop_actor_name(w, wn, sizeof wn) : "-", why, q);
                continue;
            }
            coop_fuse_struck_rec(part[i], by, w);
            if (lk != 1 && (st == EM_OWNED || st == EM_COPY)) {
                static _Atomic uint32_t said;
                if (atomic_fetch_add(&said, 1) < 40)
                    rt_log("coop: contact: part: on %s, a part of %s %s, by %s%s with %s: left", coop_actor_name(part[i], pn, sizeof pn), st == EM_COPY ? "the copy" : "this game's", coop_actor_name(a, an, sizeof an),
                           by ? coop_actor_name(by, bn, sizeof bn) : "-", (w && coop_ctn_emitter_of_followed(w)) || (by && coop_ctn_emitter_of_followed(by)) ? " (another player's part)" : others_thing(by) || others_thing(w) ? " (another player's object)" : "",
                           w ? coop_actor_name(w, wn, sizeof wn) : "-");
            }
            if (keep != k) memmove((void *)(uintptr_t)(base + (uint64_t)keep * CONTACT_SZ), (const void *)(uintptr_t)e, CONTACT_SZ);
            keep++;
        }
        if (keep != left) { int32_t nc = keep; memcpy((void *)(uintptr_t)(l + 0x18), &nc, 4); }
    }
}

// A charge of this player's own Yunobo on a copy of Marbled Gohma, with the bit its MetaAI looks for (coop_enemy_copy.c
// "Marbled Gohma's legs")
static int yunobo_charge(uint64_t victim, uint64_t by, uint64_t e) {
    int coop_sage_is_copy(uint64_t actor);   // coop_sage.c
    char nm[48], vn[48];
    uint8_t f = 0;
    return by && !strncmp(coop_actor_name(victim, vn, sizeof vn), "Enemy_DungeonBoss_Goron", 23) && (!strncmp(coop_actor_name(by, nm, sizeof nm), "Npc_Goron_Yunbo", 15) || !strcmp(nm, "Sage_Soul_Goron")) &&
           coop_rd(e + 0x1b2, &f, 1) && (f & 4) && !coop_sage_is_copy(by);
}
static void contacts_filter(uint64_t dc) {
    if (!coop_net_on()) return;
    uint64_t a = coop_rd_ptr(dc + 0x198), l, base;
    int32_t cnt = 0, cap = 0;
    // (the list first: it is empty in most hit updates, and the copy check reads more; the count clamped to the
    // capacity as contact_send does; code review, 2026-11-07)
    if (!(l = contact_list(dc)) || !coop_rd(l + 0x18, &cnt, 4) || cnt <= 0 || !coop_rd(l + 8, &cap, 4) || cap <= 0) return;
    if (cnt > cap) cnt = cap;
    if (cnt > 64 || !(base = coop_rd_ptr(l + 0x10))) return;
    {   // (when this game's Link last struck anything: an enemy's part, such as a weak point, is an actor of its own that
        // the enemy sync does not list, so a blow on it is kept under no copy; the hit sync asks either, coop_link_blow_ns)
        void coop_contact_link_blow(void);
        for (int k = 0; k < cnt; k++) {
            uint64_t r2 = coop_rd_ptr(base + (uint64_t)k * CONTACT_SZ + 0x80), by = r2 ? coop_rd_ptr(r2 + 0x40) : 0;
            if (by && ct_is_link(by) == 1) { coop_contact_link_blow(); break; }
        }
    }
    {   // What a stand-in has fused, or a shot of it, striking anything here by itself: taken out (coop_players.c "What a
        // stand-in's fused material gives off"). Never a blow of this Link's. The game names as a contact's attacker the
        // striking thing's topmost owner, and its walk (main+0x1d19380) goes from an attachment to its item (attachment
        // component +0x2f0) and on to the item's holder: a sensor of the material names the stand-in. So the striking object
        // decides, whoever the attacker is; a blow of the stand-in's own weapon keeps the rules of its blows.
        // A part of an enemy is struck in a list of its own: parts_contacts.
        cnt = fused_out(l, a, 0);
        if (!cnt) return;
    }
    // A PlayerPuppet stand-in takes no hit here at all (TotK Online deletes every contact with an actor another game
    // owns): its owner's game has the attack on the real Link from its copy of the enemy. Hit here, it played its own
    // reaction, ended in a T pose and put its sword on its back (pair test, attack_enemy_3rd.txt, 2026-11-07).

    int coop_follow_shields(void);   // coop_follow.c: one gamepad, two games: the follower's Link takes no hit (no outcome told)
    if (ct_is_link(a) == 1 && coop_follow_shields()) {
        int32_t zero = 0;
        memcpy((void *)(uintptr_t)(l + 0x18), &zero, 4);
        static _Atomic uint32_t n_f;
        uint32_t k = atomic_fetch_add(&n_f, 1);
        if (k < 20 || k % 200 == 0) rt_log("coop: follow: %d contacts on this Link taken out (%u times so far): the leader's Link is the one hit", cnt, k + 1);
        return;
    }
    if (ct_is_link(a) == 1) {
        // This game's Link is the one struck: how each blow of an enemy's copy ended is told to the copy's owner (the
        // entry's class byte +0x0b, set by the game when it builds the entry: 0 a hit, 1 guarded, 3 guarded at the
        // right moment, 4 avoided; research R11). The owner's game has only a stand-in of this player and learns
        // nothing of it by itself.
        void coop_enemy_outcome(uint64_t attacker, int cls, uint32_t attack_id);   // coop_enemy_hit.c
        for (int k = 0; k < cnt; k++) {
            uint64_t e = base + (uint64_t)k * CONTACT_SZ, r2 = coop_rd_ptr(e + 0x80), by = r2 ? coop_rd_ptr(r2 + 0x40) : 0;
            uint8_t cls = 0;
            uint32_t aid = 0;
            enemy_blow_log(e);
            if (by && coop_rd(e + 0x0b, &cls, 1) && coop_rd(e + 0x38, &aid, 4)) coop_enemy_outcome(by, cls, aid);
        }
        // (a Gloom hand's copy: its Eat, whose catch is its owner's word, and every contact of it while this Link sits
        // on it, taken out, the rest moved down: coop_enemy_swarm.c coop_swarm_contact_drop, gate D)
        int coop_swarm_contact_drop(uint64_t attacker, uint8_t f1b2);
        int kept = 0;
        for (int k = 0; k < cnt; k++) {
            uint64_t e = base + (uint64_t)k * CONTACT_SZ, r2 = coop_rd_ptr(e + 0x80), by = r2 ? coop_rd_ptr(r2 + 0x40) : 0;
            uint8_t f1b2 = 0;
            coop_rd(e + 0x1b2, &f1b2, 1);
            int coop_enemy_loot_thrown_spent(uint64_t a);   // (what an enemy's copy threw and has struck something: coop_enemy_loot.c "A thrown thing breaks once")
            if (coop_swarm_contact_drop(by, f1b2) || coop_enemy_loot_thrown_spent(contact_link(e + 0x60))) continue;
            if (kept != k) memmove((void *)(uintptr_t)(base + (uint64_t)kept * CONTACT_SZ), (const void *)(uintptr_t)e, CONTACT_SZ);
            kept++;
        }
        if (kept != cnt) { int32_t nc = kept; memcpy((void *)(uintptr_t)(l + 0x18), &nc, 4); cnt = kept; }
        if (!cnt) return;
    }
    if (ct_is_link(a) == 2) {
        int32_t zero = 0;
        memcpy((void *)(uintptr_t)(l + 0x18), &zero, 4);
        static _Atomic int said_s;
        if (atomic_fetch_add(&said_s, 1) < 10) rt_log("coop: contact on a stand-in: %d taken out (its owner's game counts them)", cnt);
        return;
    }
    {   // A copy's blow on a placed world object: taken out, counted (the lead, 2026-11-25). The owner's game swings its
        // own actor of the enemy at its own actor of the object, breaks it there, and tells the break (coop_players.c
        // destroy_watch, a tree from anywhere loaded: "A tree felled anywhere"). Left in, each game broke trees by its
        // own swing. In the move tour's b12 (Giant_Bone_Night) A ran the Stalnox's copy, and the copy's held trunk felled
        // A's own trees 0.4 s after its TreeAttack event: A's loot lines and "Obj_TreeBroadleafLow_A_01 (key 3597cf28)
        // was destroyed here", and the same second A's Link was struck with that trunk as the striking object. B, the
        // owner, broke other trees, and each game answered the other's notice "not here". A copy's blow here is: its
        // attacker is a copy ([entry+0x80]+0x40, coop_enemy_role 2), or its striking object ([entry+0x68]+0x40) is held
        // by a copy or is a copy's shot mirrored here. Never one whose attacker is this game's Link. The victim is a
        // placed actor (the map's, the same in every game) that the enemy sync does not know. A made one and an enemy
        // keep their own rules.
        int en_cell_state(uint64_t actor), coop_actor_placed(uint64_t a), coop_enemy_role(uint64_t actor), coop_enemy_shot_mirror(uint64_t proj);
        uint64_t coop_enemy_holder(uint64_t actor);
        int coop_obj_breakable(const char *nm);   // coop_players.c: a tree, crate, barrel, ore deposit or breakable boulder
        char vn[48];
        if (!ct_is_link(a) && coop_actor_placed(a) && !en_cell_state(a) && coop_obj_breakable(coop_actor_name(a, vn, sizeof vn))) {
            static _Atomic uint32_t n_out, n_kept_link;
            int keep = 0;
            for (int k = 0; k < cnt; k++) {
                uint64_t e = base + (uint64_t)k * CONTACT_SZ, r1 = coop_rd_ptr(e + 0x68), r2 = coop_rd_ptr(e + 0x80), by = r2 ? coop_rd_ptr(r2 + 0x40) : 0, w = r1 ? coop_rd_ptr(r1 + 0x40) : 0;
                uint64_t h = w ? coop_enemy_holder(w) : 0;
                // (an attacker that is a Flux Construct's block, not an enemy, goes by its construct: coop_enemy_copy.c
                // coop_enemy_block_holder; whether the game names the launched block as attacker or as striking object is
                // not read, so either. Only a block: an enemy's slot can keep naming a weapon this Link has taken up, and
                // by its holder this Link's own blow on a crate would be taken for the copy's)
                if (!h && by && !coop_enemy_role(by)) { uint64_t coop_enemy_block_holder(uint64_t actor); h = coop_enemy_block_holder(by); }
                // (and a shot whose contact names no enemy: the one that shot it, by the shot's own link)
                if (!h && w && !(by && coop_enemy_role(by))) h = shooting_enemy(w);
                int copys = (by && coop_enemy_role(by) == 2) || (h && coop_enemy_role(h) == 2) || (w && coop_enemy_shot_mirror(w));
                if (copys && ct_is_link(by) == 1) { atomic_fetch_add(&n_kept_link, 1); copys = 0; }   // (this Link swinging a copy's dropped weapon: its own blow)
                // (a blow of an enemy this game decides for, or of what one holds: its break is told from anywhere
                // loaded, coop_players.c "A placed object this game's enemy breaks")
                if (!copys && ((by && coop_enemy_role(by) == 1) || (h && coop_enemy_role(h) == 1))) { void coop_players_struck_by_mine(uint64_t a); coop_players_struck_by_mine(a); }
                if (copys) {
                    uint32_t n = atomic_fetch_add(&n_out, 1) + 1;
                    char an[48], bn[48], wn[48];
                    if (n <= 20 || n % 100 == 0)
                        rt_log("coop: contact on %s by an enemy's copy (%s with %s): taken out, its owner's game breaks its own and tells it (%u so far; %u kept as this Link's)",
                               coop_actor_name(a, an, sizeof an), by ? coop_actor_name(by, bn, sizeof bn) : "-", w ? coop_actor_name(w, wn, sizeof wn) : "-", n, atomic_load(&n_kept_link));
                    continue;
                }
                if (keep != k) memmove((void *)(uintptr_t)(base + (uint64_t)keep * CONTACT_SZ), (const void *)(uintptr_t)e, CONTACT_SZ);
                keep++;
            }
            if (keep != cnt) { memcpy((void *)(uintptr_t)(l + 0x18), &keep, 4); cnt = keep; }
            if (!cnt) return;
        }
    }
    {   // An enemy the enemy sync of coop_enemy.c knows (its own, a copy, or unsynced): a stand-in's hits on it are taken
        // out. The game of that stand-in's player has the same hit on its own actor of the enemy and states it; left
        // in, a watching game took the life from its copy too and sent it to the owner as its own player's hit, and
        // every blow counted twice (two-game run, 2026-11-15).
        int en_cell_state(uint64_t actor);   // coop_enemy.c
        if (en_cell_state(a)) {
            // On a COPY, the hits of other enemies are taken out too (an enemy's own blow or what it holds, and a
            // projectile it shot, in this game a copy's or this game's own): the game that runs the struck enemy has
            // the same blow on its own actor from its own actor of the attacker, and that one counts. Left in, the
            // life this copy lost was sent to its owner as this game's player's hit, and the blow counted twice.
            int coop_enemy_role(uint64_t actor), coop_enemy_shot_mirror(uint64_t proj);
            uint64_t coop_enemy_holder(uint64_t actor);
            int keep = 0, victim_copy = coop_enemy_role(a) == 2;
            for (int k = 0; k < cnt; k++) {
                uint64_t e = base + (uint64_t)k * CONTACT_SZ, r1 = coop_rd_ptr(e + 0x68), r2 = coop_rd_ptr(e + 0x80), by = r2 ? coop_rd_ptr(r2 + 0x40) : 0, w = r1 ? coop_rd_ptr(r1 + 0x40) : 0;
                // (and a stand-in's Earthwake grave or shockwave, shot here for its owner's (coop_players.c, "The
                // Earthwake", "The shockwave"), named as attacker or as striking object: its owner's game counts its own)
                int coop_players_standin_shot(uint64_t a);
                if (ct_is_link(by) == 2 || coop_players_standin_shot(by) || coop_players_standin_shot(w)) continue;
                // (not a blow whose attacker is this game's Link, whoever the holder table names for what it struck
                // with: in the tester's play of 2026-11-22 (build/sessions/20261122-174921) player 1 took up a
                // Weapon_Sword_070 an enemy's slot still named, and every sword blow of its on a copy from then on was
                // taken out here as that enemy's, 12 on two copies; the Armor_Dark Bokoblin it fought stood at 494 life
                // for it while the other player's blows landed)
                // (a projectile this game's Link recalls, rewound now or flying back within 3 s, is its blow, its own enemy's
                // rock or not: coop_enemy_shot.c "A recalled projectile". Before, taken out as that enemy's own shot here,
                // while the owner's game, whose rock was never recalled, had no such hit: the move did nothing)
                int coop_enemy_recalled_here(uint64_t a);   // coop_enemy_shot.c
                int recalled = coop_enemy_recalled_here(w) || coop_enemy_recalled_here(by);
                int mine = ct_is_link(by) == 1 || recalled;
                // (a projectile this game only follows on another game's recall: that game counts its hit; coop_players.c)
                int coop_enemy_recall_followed(uint64_t a);   // coop_enemy_shot.c
                if (!recalled && ((w && coop_enemy_recall_followed(w)) || (by && coop_enemy_recall_followed(by)))) {
                    static _Atomic uint32_t n_rf;
                    char an[48];
                    if (atomic_fetch_add(&n_rf, 1) < 20) rt_log("coop: contact on %s by a projectile another game's Link recalls: taken out (that game counts it)", coop_actor_name(a, an, sizeof an));
                    continue;
                }
                if (victim_copy && ((by && by != a && !mine && (coop_enemy_role(by) || coop_enemy_holder(by))) || (w && !recalled && ((!mine && (coop_enemy_holder(w) || synced_other(w, a) || synced_other(shooting_enemy(w), a))) || coop_enemy_shot_mirror(w))))) {
                    static _Atomic int said_e;
                    char an[48], bn[48], wn[48];
                    if (atomic_fetch_add(&said_e, 1) < 20) rt_log("coop: contact on the copy of %s by another enemy (%s with %s): taken out (the game that runs the struck one counts it)", coop_actor_name(a, an, sizeof an), by ? coop_actor_name(by, bn, sizeof bn) : "-", w ? coop_actor_name(w, wn, sizeof wn) : "-");
                    continue;
                }
                // A device another game runs (followed here), or its shot, striking a copy: the game that runs the
                // device sees the same blow and counts it; kept here too, the copy's lost life went to the owner a
                // second time. (Not a blow that names this game's Link, which holds or shot the thing, or a rock it recalls:
                // in the game that runs the device that blow names this Link's stand-in, by the same walk to a thing's owner
                // (main+0x1d19380) [not seen], and is taken out there above; taken out here too nobody counted it)
                int coop_ctn_emitter_of_followed(uint64_t a), coop_hand_has(uint64_t a, int site);   // coop_ctn.c
                if (victim_copy && !mine && ((w && coop_ctn_emitter_of_followed(w)) || (by && coop_ctn_emitter_of_followed(by)))) {
                    static _Atomic int said_d;
                    char an[48], bn[48], wn[48];
                    if (atomic_fetch_add(&said_d, 1) < 10) rt_log("coop: contact on the copy of %s by a followed device (%s with %s): taken out (the game that runs the device counts it)", coop_actor_name(a, an, sizeof an),
                                                                  by ? coop_actor_name(by, bn, sizeof bn) : "-", w ? coop_actor_name(w, wn, sizeof wn) : "-");
                    continue;
                }
                // Another player's object here (a placed one this game forces to that player's report, or the copy of
                // one that player made) striking a copy: that player's game has the same blow from its own object on
                // its own actor of the enemy, and counts it there. Kept here, the copy's lost life went to the owner as
                // this game's player's hit: the sixth survey's Toby run, where B's Aerocuda carried a barrel in
                // Catch_Rock, B sent the barrel as moved ("a co-op player moves Barrel" in A's log), and A's copy lost
                // its 2 life with no blow of A's Link, the Aerocuda dying at A's 45 s before either pause [guess: that
                // contact; no record named it, and the kept-contact line below now does]. The third run's Aerocuda
                // died the same way by a barrel.
                // (not a blow whose attacker is this game's Link: a thing it threw or swung that was another player's
                // a moment before is still its blow)
                if (victim_copy && !mine && (others_thing(by) || others_thing(w))) {
                    static _Atomic int said_o;
                    char an[48], bn[48], wn[48];
                    if (atomic_fetch_add(&said_o, 1) < 20) rt_log("coop: contact on the copy of %s by another player's object (%s with %s): taken out (that player's game counts it)", coop_actor_name(a, an, sizeof an), by ? coop_actor_name(by, bn, sizeof bn) : "-", w ? coop_actor_name(w, wn, sizeof wn) : "-");
                    continue;
                }
                // The same two on an enemy this game runs, one rule: the game that runs the thing has the blow on its copy of
                // the enemy, keeps it (below) and sends what it lost, so kept here too it counted twice [read]. Taken out
                // while a Link of another game is near enough to have that copy; else this blow is the only one and stays. Not
                // what an enemy holds or shot, and not what this Link holds or rewinds.
                if (en_cell_state(a) == EM_OWNED && !mine && !coop_enemy_role(by) && !coop_enemy_holder(by) && !coop_enemy_holder(w) && !coop_enemy_shot_mirror(w) && !shooting_enemy(w) &&
                    !coop_hand_has(w, -1) && !coop_hand_has(by, -1)) {
                    int part = (w && coop_ctn_emitter_of_followed(w)) || (by && coop_ctn_emitter_of_followed(by));
                    if (part || others_thing(by) || others_thing(w)) {
                        static _Atomic uint32_t n_oo[2];
                        char an[48], bn[48], wn[48];
                        int near = other_link_near(a);
                        uint32_t q = atomic_fetch_add(&n_oo[near], 1) + 1;
                        if (q <= 20 || !(q & (q - 1))) rt_log("coop: contact on %s, run here, by another player's %s (%s with %s): %s (%u so far)", coop_actor_name(a, an, sizeof an), part ? "part" : "object",
                                                              by ? coop_actor_name(by, bn, sizeof bn) : "-", w ? coop_actor_name(w, wn, sizeof wn) : "-",
                                                              near ? "taken out, that player's game counts it on its copy" : "kept, no other Link within 60 m", q);
                        if (near) continue;
                    }
                }
                if (victim_copy) {   // (what a copy keeps: this game's Link's blows and its world's own things; 40 lines)
                    void coop_contact_kept_note(uint64_t copy), coop_blow_out(uint64_t copy, uint64_t entry);
                    coop_contact_kept_note(a);
                    int sage = yunobo_charge(a, by, e);   // (this player's Yunobo on Marbled Gohma: which leg breaks is the owner's MetaAI's to say)
                    if (ct_is_link(by) == 1 || recalled || sage) coop_blow_out(a, e);   // (this Link's blow, or a rock it recalled: to its owner whole, coop_enemy_hit.c)
                    if (recalled) {
                        static _Atomic uint32_t n_rh;
                        char an[48];
                        uint32_t nr = atomic_fetch_add(&n_rh, 1) + 1;
                        if (nr <= 20 || !(nr % 50)) rt_log("coop: contact on the copy of %s by a projectile this Link recalled: this Link's blow, sent whole (%u so far)", coop_actor_name(a, an, sizeof an), nr);
                    }
                    static _Atomic int said_k;
                    char an[48], bn[48], wn[48];
                    if (atomic_fetch_add(&said_k, 1) < 40) rt_log("coop: contact on the copy of %s kept: attacker %s (%s), striking object %s", coop_actor_name(a, an, sizeof an), by ? coop_actor_name(by, bn, sizeof bn) : "-",
                                                                  ct_is_link(by) == 1 ? "this Link" : by ? "not this Link" : "none", w ? coop_actor_name(w, wn, sizeof wn) : "-");
                }
                // (this game's Link's blow on an enemy run here: noted for the two-player fight's struck turn,
                // coop_enemy_copy.c two_choose, so the freshest blow of either player wins its choice)
                if (!victim_copy && ct_is_link(by) == 1) {
                    void coop_enemy_two_own_blow(uint64_t actor, uint32_t aid);
                    uint32_t aid = 0;
                    coop_rd(e + 0x38, &aid, 4);
                    coop_enemy_two_own_blow(a, aid);
                }
                if (keep != k) memmove((void *)(uintptr_t)(base + (uint64_t)keep * CONTACT_SZ), (void *)(uintptr_t)e, CONTACT_SZ);
                keep++;
            }
            if (keep != cnt) memcpy((void *)(uintptr_t)(l + 0x18), &keep, 4);
            return;
        }
    }
}
// When a contact was last kept on a copy (contacts_filter), for the hit sync's line on the life a copy lost: whether
// that life went through a kept blow or through some other way of this game's world (a ring of 16; any thread).
static _Atomic uint64_t kept_actor[16], kept_ns[16];
static _Atomic uint32_t kept_w;
void coop_contact_kept_note(uint64_t copy) {
    for (int i = 0; i < 16; i++)
        if (atomic_load_explicit(&kept_actor[i], memory_order_relaxed) == copy) { atomic_store_explicit(&kept_ns[i], plat_now_ns(), memory_order_relaxed); return; }
    uint32_t i = atomic_fetch_add(&kept_w, 1) % 16;
    atomic_store_explicit(&kept_actor[i], copy, memory_order_relaxed), atomic_store_explicit(&kept_ns[i], plat_now_ns(), memory_order_relaxed);
}
static _Atomic uint64_t link_blow_ns;
void coop_contact_link_blow(void) { atomic_store_explicit(&link_blow_ns, plat_now_ns(), memory_order_relaxed); }
uint64_t coop_contact_link_blow_ns(void) { return atomic_load_explicit(&link_blow_ns, memory_order_relaxed); }   // 0 never
uint64_t coop_contact_kept_ns(uint64_t copy) {   // 0 when none was kept lately
    for (int i = 0; i < 16; i++)
        if (atomic_load_explicit(&kept_actor[i], memory_order_relaxed) == copy) return atomic_load_explicit(&kept_ns[i], memory_order_relaxed);
    return 0;
}
// A blast's damage on a copy is its owner's game's. A blast (a chemistry Blast reaction) does not come through the
// contact list above: FN_REACT's Blast case (main+0x18d2cfc, main+0x18dc31c's material 14, main+0x18dac84) adds an
// entry per source actor to a second list, O = [dc+0x1900], kept by main+0x1b35b70; the hit update (main+0x300a30)
// applies it when [dc+0x1148] bit 3 is set and [O+0x120] is not 0, through main+0x1cd16c4, main+0x1cd4e64 and
// main+0x31dbc0 as hit kind 3 [read: research note blast-damage-path.md, and main+0x300a30 at +0xc4c to +0xc98, which
// passes [dc+0x1900] to main+0x1cd16c4]. That function walks the list (first [O+0x118], head O+0x110, link offset
// [O+0x124]: node = link - offset, next [node + offset + 8]) and skips a node whose first byte has bit 2 set (its test
// main+0x190415c) [read]. Every explosive goes off in every game, the copy of another player's set off where its
// owner's went off (coop_players.c arrow_copies, destroy_apply), and strikes an owner's enemy and a copy alike: in the
// tester's King Gleeok fight (2026-11-22, B's lines 277160 on) B's copy of player 1's BombFruit arrow took 40 life from
// B's copy of the Gleeok, which B sent as its own player's, and A, the owner, took it on top of its own bomb's. The
// owner's game has the same blast, so on a copy each node is marked skipped here, before the game applies it, the way
// the game marks one: the copy loses no life to a blast, and nothing of a blast is ever sent. The first ones are logged
// with their source (blast_source).
// Which of the two ways a blast's loss goes counts: the owner's own blast, for an enemy that is one actor. On its copy a
// blast comes to nothing before this list where its elements are in coop_elem.c's eset (FN_REACT drops the reaction); in
// the kept records this filter took out the blasts on a Molduga's copy (2026-11-30, eight) and one on an insect. An enemy
// made of parts is not so (PLAN E18): its parts' lists are read by the enemy's own step and no test here knows a part, so
// a blast on a copy's part is taken out too (parts_blasts_skip). An enemy of one
// actor is hurt by its owner's copy of the bomb, once: 25 to 0 at 0.8 m, 720 to 692 at 3.3 m, 25 to 22 at 4.6 m, each with
// its line of blast_nodes_log, and no loss sent by the other game (2026-11-30, build/bomb1130); 720 to 672, 25 to 0 twice
// (2026-11-23). Not explained: of six cases of no loss (2026-11-29) four were buried, and two Bokoblins rode a Talus's fort
// 3.0 and 3.9 m from the bomb, within the reach of 4.6 m; no line was written then.
// A blast on a placed breakable (the lead, 2026-11-25: one game decides what its blast breaks). Every explosive goes
// off in every game, so each game's blast broke that game's crates, barrels and trees, and the two worlds parted where
// the blasts did not land alike (a blast made here for a far one, or a copy a little off its owner's place). The list
// node's source is read by blast_source; the actor must have a name, or the node is left alone (counted), and that
// blast acts in both games as before. A blast whose source goes off here on another game's word
// (coop_players_blast_others) is marked skipped on a placed breakable (coop_obj_breakable, not an enemy the sync knows).
// That game breaks its own and tells it. This game's own blast on one is noted for the struck path
// (coop_players_struck_by_mine), so its break is told from anywhere loaded.
// A blast node's source actor. main+0x18ddbc4 stores the source object at node+0x48; the game (main+0x1cd16c4,
// main+0x1b35b70) casts it through its vtable entry 0 with the type tag of main+0x18d0a2c and, when that gives
// non-null, takes the actor at +0x270 [read]. The only function answering that tag is main+0x18d50f4 (reached by the
// thunk main+0x18d4bb4, entry 0 of the vtable at main+0x3626048, offset-to-top 0): it returns the object itself, no
// pointer adjustment, when the tag is one of its three, and 0 otherwise [read]. So the cast is the same as the check
// that entry 0 is that thunk, and the source is [object+0x270]. Any other object gives 0 (not read).
static uint64_t blast_end(uint64_t node, int at) {   // the actor at +0x48 (its source) or at +0x50 (what it struck), cast the same way
    uint64_t h = coop_rd_ptr(node + (uint64_t)at), vt = h ? coop_rd_ptr(h) : 0;
    if (!vt || coop_rd_ptr(vt) != MOD_MAIN_BASE + 0x18d4bb4) return 0;
    return coop_rd_ptr(h + 0x270);
}
static uint64_t blast_source(uint64_t node) { return blast_end(node, 0x48); }
static void blast_breakables(uint64_t dc, uint64_t o, uint64_t first, int32_t off) {
    int en_cell_state(uint64_t actor), coop_actor_placed(uint64_t a), coop_obj_breakable(const char *nm), coop_players_blast_others(uint64_t src);
    void coop_players_struck_by_mine(uint64_t a);
    uint64_t a = coop_rd_ptr(dc + 0x198);
    char vn[48], sn[48];
    if (!a || ct_is_link(a) || !coop_actor_placed(a) || en_cell_state(a) || !coop_obj_breakable(coop_actor_name(a, vn, sizeof vn))) return;
    static _Atomic uint32_t n_skip, n_mine, n_unread;
    uint64_t head = o + 0x110, node = first - (uint64_t)off;
    for (int k = 0; k < 32 && first && first != head; k++) {
        uint8_t b = 0;
        if (!coop_rd(node, &b, 1)) break;
        uint64_t src = blast_source(node);
        if (!(b & 4)) {
            if (!src || !coop_actor_name(src, sn, sizeof sn)[0]) atomic_fetch_add(&n_unread, 1);
            else if (coop_players_blast_others(src)) {
                b |= 4;
                memcpy((void *)(uintptr_t)node, &b, 1);
                uint32_t n = atomic_fetch_add(&n_skip, 1) + 1;
                if (n <= 20 || n % 100 == 0)
                    rt_log("coop: contact: a blast of %s on %s: taken out, the game whose blast it is breaks its own and tells it (%u so far; %u this game's own noted, %u sources not read)",
                           sn, vn, n, atomic_load(&n_mine), atomic_load(&n_unread));
            } else {
                atomic_fetch_add(&n_mine, 1);
                coop_players_struck_by_mine(a);
            }
        }
        first = coop_rd_ptr(node + (uint64_t)off + 8);
        node = first - (uint64_t)off;
    }
}
// The record for row E18 (TOTK_COOP_DEBUG=1): the blasts on an enemy, its own list and its parts'. The damage step of an enemy
// made of parts (a Talus and its ore) takes each part's own list, [part comps+0x180] (main+0x1cd4884 over [comps+0x500],
// main+0x1cd497c), so nothing of it is in the list blasts_filter looks at (parts_blasts_skip does). With a line for an owner's enemy and no loss, the loss is refused after the list; with none
// though the blast was near (copy_set_off's line has its place), the reaction never came. Each node: its source, where that
// is, whether it goes off on another game's word, its first byte (bit 2: skipped) and whether it has the struck element
// (+0x50). A line per struck actor and source a second.
static void blast_nodes_log(uint64_t a, uint64_t part, uint64_t o, int role) {
    int coop_players_blast_others(uint64_t src);
    int32_t cnt = 0, off = 0;
    if (!o || !coop_rd(o + 0x120, &cnt, 4) || cnt <= 0 || !coop_rd(o + 0x124, &off, 4) || off < 0 || off > 0x400) return;
    uint64_t first = coop_rd_ptr(o + 0x118), head = o + 0x110;
    for (int k = 0; k < 8 && first && first != head; k++, first = coop_rd_ptr(first + 8)) {
        static struct { _Atomic uint64_t key; _Atomic uint64_t ns; } said[16];
        uint64_t node = first - (uint64_t)off, src = blast_source(node), key = (part ? part : a) * 31 ^ src, now = plat_now_ns();
        int s = (int)((key * 0x9e3779b97f4a7c15ull) >> 60);
        if (atomic_load(&said[s].key) == key && now - atomic_load(&said[s].ns) < 1000000000ull) continue;
        atomic_store(&said[s].key, key), atomic_store(&said[s].ns, now);
        uint8_t b = 0;
        float at[3] = {0, 0, 0};
        char an[48], pn[48], sn[48];
        coop_rd(node, &b, 1);
        if (src) coop_rd(src + COOP_ACTOR_POS, at, 12);
        // (what was struck: the actor the struck element leads to, its place, and its main body's, [[[comps+0x50]+0x20]+0x150]+0x98)
        uint64_t st = blast_end(node, 0x50), ph = st ? coop_rd_ptr(st + 0x228) : 0, body;
        float sp[3] = {0, 0, 0}, bm[12] = {0};
        char tn[48];
        if (st) coop_rd(st + COOP_ACTOR_POS, sp, 12);
        ph = ph ? coop_rd_ptr(ph + 0x50) : 0, ph = ph ? coop_rd_ptr(ph + 0x20) : 0, body = ph ? coop_rd_ptr(ph + 0x150) : 0;
        if (body) coop_rd(body + 0x98, bm, 48);
        rt_log("coop: contact: e17: %s %s, %s: a blast of %s at %.2f %.2f %.2f (%s), first byte %02x, struck element %s: of %s at %.2f %.2f %.2f, its body at %.2f %.2f %.2f", role == 2 ? "the copy" : "this game's", coop_actor_name(a, an, sizeof an),
               part ? coop_actor_name(part, pn, sizeof pn) : "itself", src ? coop_actor_name(src, sn, sizeof sn) : "no source read", at[0], at[1], at[2],
               src && coop_players_blast_others(src) ? "on another game's word" : "this game's own", b, coop_rd_ptr(node + 0x50) ? "given" : "none",
               st ? coop_actor_name(st, tn, sizeof tn) : "-", sp[0], sp[1], sp[2], bm[3], bm[7], bm[11]);
    }
}
static void parts_blast_log(uint64_t dc) {
    static int on = -1;
    if (on < 0) { const char *v = cfg_get("TOTK_COOP_DEBUG"); on = v && *v == '1'; }
    int coop_enemy_role(uint64_t actor);
    uint64_t a = on ? coop_rd_ptr(dc + 0x198) : 0, t = a ? coop_rd_ptr(a + 0x228) : 0, l = t ? coop_rd_ptr(t + 0x500) : 0, arr;
    int role = t ? coop_enemy_role(a) : 0;
    int32_t n = 0;
    if (!role) return;
    blast_nodes_log(a, 0, coop_rd_ptr(dc + 0x1900), role);
    if (!l || !coop_rd(l + 0x20, &n, 4) || n <= 0 || n > 64 || !(arr = coop_rd_ptr(l + 0x28))) return;
    for (int i = 0; i < n; i++) {
        uint64_t part = contact_link(arr + (uint64_t)i * 0x20), pt = part ? coop_rd_ptr(part + 0x228) : 0;
        blast_nodes_log(a, part, pt ? coop_rd_ptr(pt + 0x180) : 0, role);
    }
}
// A blast on a part (a Talus's ore) of a copy: marked skipped, as one on the copy itself is. The part's list is pulled by the enemy's
// own damage step, so the copy lost the life and sent it, and the owner's bomb took its own from the owner's ore besides. The owner's is
// the one that is right, as for an enemy of one actor. What the copy lost was not what the game would take (the ore's place in both
// games from check.jsonl, the life from "en: pos", 2026-11-26 to 30):
// - the bomb 6.2 to 8.1 m from the ore, at the body (which no bomb hurts): the copy lost 40 in six of six (two of them one shot of a
//   duplex bow, 0.14 s apart), the owner's enemy nothing from its own blast in all of them (at 8.6 m, build/talus-bomb, neither lost any);
// - 1.3 m from the ore (build/ore-bomb): the owner's took 40, and the 40 sent came besides: 380 to 300;
// - 2.0 and 2.4 m, the Talus in its LargeDamage of a hit just before: the owner's took nothing, the copy lost 40 all the same: it is
//   in no damaged state of its own.
// Not read: why a copy's ore takes a blast 7 m off (blast_nodes_log says what was struck, and where, for the next record).
static void parts_blasts_skip(uint64_t dc) {
    uint64_t a = coop_rd_ptr(dc + 0x198), t, l, arr;
    int32_t n = 0;
    if (!a || en_cell_state(a) != EM_COPY || !(t = coop_rd_ptr(a + 0x228)) || !(l = coop_rd_ptr(t + 0x500))) return;
    if (!coop_rd(l + 0x20, &n, 4) || n <= 0 || n > 64 || !(arr = coop_rd_ptr(l + 0x28))) return;
    for (int i = 0; i < n; i++) {
        uint64_t part = contact_link(arr + (uint64_t)i * 0x20), pt = part ? coop_rd_ptr(part + 0x228) : 0, o = pt ? coop_rd_ptr(pt + 0x180) : 0;
        int32_t cnt = 0, off = 0;
        if (!o || !coop_rd(o + 0x120, &cnt, 4) || cnt <= 0 || !coop_rd(o + 0x124, &off, 4) || off < 0 || off > 0x400) continue;
        uint64_t first = coop_rd_ptr(o + 0x118), head = o + 0x110;
        for (int k = 0; k < 32 && first && first != head; k++, first = coop_rd_ptr(first + 8)) {
            uint64_t node = first - (uint64_t)off, src;
            uint8_t b = 0;
            if (!coop_rd(node, &b, 1)) break;
            if (b & 4) continue;
            b |= 4;
            memcpy((void *)(uintptr_t)node, &b, 1);
            static _Atomic uint32_t n_p;
            char an[48], pn[48], sn[48];
            uint32_t q = atomic_fetch_add(&n_p, 1) + 1;
            if (q <= 20 || !(q & (q - 1)))
                src = blast_source(node), rt_log("coop: contact: a blast of %s on the copy %s's %s: taken out, the game that runs it has the same blast (%u so far)", src ? coop_actor_name(src, sn, sizeof sn) : "no source read",
                                                 coop_actor_name(a, an, sizeof an), coop_actor_name(part, pn, sizeof pn), q);
        }
    }
}
static void blasts_filter(uint64_t dc) {
    if (!coop_net_on()) return;
    parts_blast_log(dc);
    parts_blasts_skip(dc);
    uint64_t o = coop_rd_ptr(dc + 0x1900), first, a;
    int32_t n = 0, off = 0;
    if (!o || !coop_rd(o + 0x120, &n, 4) || n <= 0 || !coop_rd(o + 0x124, &off, 4) || off < 0 || off > 0x400 || !(first = coop_rd_ptr(o + 0x118))) return;
    blast_breakables(dc, o, first, off);   // (a placed breakable: whose blast it is)
    int coop_enemy_role(uint64_t actor);
    uint64_t coop_enemy_holder(uint64_t actor);
    a = coop_rd_ptr(dc + 0x198);
    uint64_t holder = a ? coop_enemy_holder(a) : 0;
    int copy = a && (coop_enemy_role(a) == 2 || (holder && coop_enemy_role(holder) == 2));   // (a copy, or a part a copy holds)
    int coop_follow_shields(void);   // coop_follow.c: the follower's Link, as in contacts_filter
    int mine = a && ct_is_link(a) == 1 && coop_follow_shields();
    if (!copy && !mine) return;
    uint64_t head = o + 0x110, node = first - (uint64_t)off;
    int dropped = 0;
    for (int k = 0; k < 32 && first && first != head; k++) {
        uint8_t b = 0;
        if (!coop_rd(node, &b, 1)) break;
        if (!(b & 4)) {
            b |= 4;
            memcpy((void *)(uintptr_t)node, &b, 1);
            dropped++;
            static _Atomic int said;
            if (atomic_fetch_add(&said, 1) < 40) {
                uint64_t src = blast_source(node);
                char an[48], sn[48], hn[48];
                rt_log("coop: contact: a blast on %s %s%s%s: taken out (the other game has the same blast); its source %s", mine ? "the follower's Link" : "the copy",
                       coop_actor_name(a, an, sizeof an), holder ? ", a part of " : "", holder ? coop_actor_name(holder, hn, sizeof hn) : "",
                       src ? coop_actor_name(src, sn, sizeof sn) : "not read");
            }
        }
        first = coop_rd_ptr(node + (uint64_t)off + 8);
        node = first - (uint64_t)off;
    }
    (void)dropped;
}
// What the filter left, for the record of a stand-in's fused material striking something (coop_ent_fuse.c; a fused device's
// line of the log, tools/coop/fuse_dev_check.py). Nothing on a stand-in: its contacts are all taken out.
static void contacts_rec(uint64_t dc) {
    void coop_fuse_struck_rec(uint64_t victim, uint64_t by, uint64_t w);
    uint64_t a = coop_rd_ptr(dc + 0x198), l = contact_list(dc), base;
    int32_t cnt = 0, cap = 0;
    if (!coop_net_on() || !l || !coop_rd(l + 0x18, &cnt, 4) || cnt <= 0 || !coop_rd(l + 8, &cap, 4) || cap <= 0 || !(base = coop_rd_ptr(l + 0x10)) || ct_is_link(a) == 2) return;
    for (int k = 0; k < cnt && k < cap && k < 64; k++) {
        uint64_t e = base + (uint64_t)k * CONTACT_SZ, w = contact_link(e + 0x60);
        coop_fuse_struck_rec(a, contact_attacker(e, w), w);
    }
}
void coop_hit_update(Cpu *c) {
    void coop_check_hits(uint64_t dc);   // coop_check.c: the mismatch checker's record, before any is taken out
    void coop_blow_add(Cpu *c, uint64_t dc);   // coop_enemy_hit.c: another player's blows on this game's enemy, whole
    coop_check_hits(c->x[0]);
    blasts_filter(c->x[0]);   // (before the contact filter, which returns at once when its own list is empty)
    { void en_hitfx_strikers(uint64_t dc); en_hitfx_strikers(c->x[0]); }   // (what this Link struck with: coop_enemy_hitfx.c)
    contacts_filter(c->x[0]);
    contacts_rec(c->x[0]);
    parts_contacts(c, c->x[0]);   // (an enemy's parts: their contacts are taken by its own step, after this)
    { void en_blow_verdict(Cpu *c, uint64_t dc); en_blow_verdict(c, c->x[0]); }   // (the weak point of this Link's blows kept on a copy: coop_enemy_hit.c)
    coop_blow_add(c, c->x[0]);   // (after the filter, which takes a stand-in's contacts out)
}
