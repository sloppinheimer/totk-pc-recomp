// Co-op: a take-over carries the owner's mode (PLAN.md "A take-over carries the owner's mode").
//
// A take-over restarts the enemy's AI in its new owner's game from what that game's copy holds, and a copy never runs
// its AI, so what the AI keeps for itself is the copy's own default there. The King Gleeok flew in its owner's game
// and was taken over 50 m up: its brain's wait container picks Drake_Wait_Flying only while the actor-blackboard bool
// IsFlying is true (the condition FlyingUser_IsFlying, the container Drake_Wait [read: the actor pack's data]), the
// copy's was its default, False [inference: not read in a record; the take-over's line below logs it], and the new
// owner's AI took the ground's "Wait" in the air and stayed there (the tester's play, 2026-11-22: "standing on air", in
// both windows). The wall Like Like and the ceiling Horriblin lost their cling the same way, by their character
// controller's state and rotate type (coop_enemy_copy.c cct_place, coop_enemy_act.c cct_write).
//
// So the owner states the keys its brain and its scheduler's conditions read, for every enemy: the table
// tools/coop_mode_keys.py reads from the RomFS at each install (coop_mode_keys.c), the actor's own blackboard deciding
// which of them it has. Each enemy this game runs is read about once a second, round the table; its mode goes to every
// peer (ENM_MODE, reliable) when it changed, every 10 s, and before an offer of it (en_mode_offer), so a game that takes
// it over holds its owner's last mode whether it was offered or its owner left. A take-over writes it into the new
// owner's actor before its AI restarts (en_copy_precalc), the way the game's own setter writes one (a locked key is
// left, its change counter goes up by one), and logs what it changed.
//
// The blackboard ([[[actor+0x228]+0]+0x10]): the bools' section at +0x198, the s32s' at +0xa8; each holds its count
// (+0), values (+8), a hash table {u32 hash, s32 index} at +0x30 of the size at +0x3c, locks (+0x48) and change
// counters (+0x58), a byte per key [read: coop_game.c coop_bb_index and coop_enemy_copy.c bk_cell, from the game's setter].
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "host.h"
#include "coop_ctr.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_mode.h"
#include "coop_game.h"
#include "coop_mode_keys.h"

#define MODE_KEYS 320   // the most keys the table carries (the RomFS of 1.4.3 has 279)
#define MODE_INTS 64    // the most s32 keys one actor states (its blackboard decides; 1.4.3's table has 49 in all)
#define SEC_BOOL 0x198
#define SEC_S32 0xa8
typedef struct {
    Enid id;
    uint32_t epoch, table;   // table: the key table's hash, so a game with another table takes nothing
    uint16_t nkeys;
    uint8_t nints, pad;
    uint8_t have[MODE_KEYS / 8], bools[MODE_KEYS / 8];   // a bit per key in table order: the actor has it; its value (bools)
    int32_t ints[MODE_INTS];                               // the values of the s32 keys it has, in table order
} MMode;
#define MODE_HEAD ((int)offsetof(MMode, ints))

static int en_mode_on(void) {
    return coop_mode_keys_n > 0;
}
static int nkeys(void) { return coop_mode_keys_n < MODE_KEYS ? coop_mode_keys_n : MODE_KEYS; }
static uint32_t key_hash(int i) {
    static _Atomic uint32_t h[MODE_KEYS];
    uint32_t v = atomic_load_explicit(&h[i], memory_order_relaxed);
    if (!v) v = en_bb_hash(coop_mode_keys[i].name), atomic_store_explicit(&h[i], v, memory_order_relaxed);
    return v;
}
static uint32_t table_hash(void) {
    uint32_t x = 2166136261u;
    for (int i = 0; i < nkeys(); i++) {
        for (const char *p = coop_mode_keys[i].name; *p; p++) x = (x ^ (uint8_t)*p) * 16777619u;
        x = (x ^ (uint8_t)coop_mode_keys[i].type) * 16777619u;
    }
    return x | 1;
}
static uint32_t table_id(void) {
    static _Atomic uint32_t t;
    uint32_t v = atomic_load_explicit(&t, memory_order_relaxed);
    if (!v) v = table_hash(), atomic_store_explicit(&t, v, memory_order_relaxed);
    return v;
}
static int bit(const uint8_t *b, int i) { return b[i >> 3] >> (i & 7) & 1; }

// (the owner) the actor's mode now; 0 when it has no blackboard
static int mode_read(uint64_t actor, const En *e, MMode *m) {
    memset(m, 0, sizeof *m);
    uint64_t bb = en_bb_of(actor);
    if (!bb) return 0;
    m->id = e->id, m->epoch = e->epoch, m->table = table_id(), m->nkeys = (uint16_t)nkeys();
    uint64_t vals[2] = {coop_rd_ptr(bb + SEC_BOOL + 8), coop_rd_ptr(bb + SEC_S32 + 8)};
    for (int i = 0; i < m->nkeys; i++) {
        int s32 = coop_mode_keys[i].type == 2;
        if (!vals[s32] || (s32 && m->nints >= MODE_INTS)) continue;
        int ix = coop_bb_index(bb, s32 ? SEC_S32 : SEC_BOOL, key_hash(i));
        if (ix < 0) continue;
        if (s32) {
            int32_t v = 0;
            if (!coop_rd(vals[1] + 4ull * (uint64_t)ix, &v, 4)) continue;
            m->ints[m->nints++] = v;
        } else {
            uint8_t b = 0;
            if (!coop_rd(vals[0] + (uint64_t)ix, &b, 1)) continue;
            if (b) m->bools[i >> 3] |= (uint8_t)(1u << (i & 7));
        }
        m->have[i >> 3] |= (uint8_t)(1u << (i & 7));
    }
    return 1;
}
static uint32_t mode_hash(const MMode *m) {
    uint32_t x = 2166136261u;
    const uint8_t *p = (const uint8_t *)m;
    for (int i = 0; i < MODE_HEAD + 4 * m->nints; i++) x = (x ^ p[i]) * 16777619u;
    return x;
}
static int have_n(const MMode *m) {
    int n = 0;
    for (int i = 0; i < m->nkeys; i++) n += bit(m->have, i);
    return n;
}

// ---- The owner -------------------------------------------------------------------------------------------------------
static struct { uint64_t id_a; uint32_t id_b, epoch, hash; uint64_t sent_ns; } sent[EN_N];   // per en_tab entry: the mode last sent
static void mode_send(const En *e, int now_anyway, const char *why) {
    MMode m;
    if (!e->actor || !mode_read(e->actor, e, &m)) return;
    int ei = (int)(e - en_tab);
    uint32_t h = mode_hash(&m);
    uint64_t now = plat_now_ns();
    int same = sent[ei].id_a == e->id.a && sent[ei].id_b == e->id.b && sent[ei].epoch == e->epoch && sent[ei].hash == h;
    if (same && !now_anyway && now - sent[ei].sent_ns < 10000000000ull) return;   // (unchanged: again every 10 s)
    int changed = !same && sent[ei].id_a == e->id.a && sent[ei].id_b == e->id.b && sent[ei].epoch == e->epoch;
    sent[ei].id_a = e->id.a, sent[ei].id_b = e->id.b, sent[ei].epoch = e->epoch, sent[ei].hash = h, sent[ei].sent_ns = now;
    en_send_all(ENM_MODE, &m, MODE_HEAD + 4 * m.nints);
    static _Atomic int said;
    if ((why || changed) && atomic_fetch_add(&said, 1) < 60)
        rt_log("coop: en: mode: %s %016llx epoch %u stated (%s): %d of the table's %d keys found, %d of them s32", e->name, (unsigned long long)e->id.a, e->epoch,
               why ? why : "changed", have_n(&m), m.nkeys, m.nints);
}
void en_mode_phase0(void) {
    if (!en_mode_on()) return;
    static int at;
    for (int k = 0; k < 4; k++, at = (at + 1) % EN_N) {   // (four entries a frame: the table once in about a second)
        const En *e = &en_tab[at];
        if (e->used && e->owner == coop_ctr_me() && e->life == EN_LIVE && e->actor) mode_send(e, 0, NULL);
    }
}
void en_mode_offer(const En *e) {
    if (en_mode_on() && e->life == EN_LIVE) mode_send(e, 1, NULL);
}

// ---- The other games -------------------------------------------------------------------------------------------------
// The mode last stated for each en_tab entry (by its id: an entry used again for another enemy holds none). Taken on
// the message thread, written into the actor at its take-over on its calc thread.
static PlatMutex got_lk = PLAT_MUTEX_INIT;
static MMode got[EN_N];
static uint8_t got_have[EN_N];
void en_mode_take(const En *e, const void *d, int len) {
    const MMode *m = d;
    if (len < MODE_HEAD || len > (int)sizeof *m || len != MODE_HEAD + 4 * m->nints || m->nints > MODE_INTS) return;
    if (m->table != table_id() || m->nkeys != nkeys()) {
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 4) rt_log("coop: en: mode: %s's mode comes with another key table (%08x, %u keys; here %08x, %d keys): not taken", e->name, m->table, m->nkeys, table_id(), nkeys());
        return;
    }
    int ei = (int)(e - en_tab);
    plat_mutex_lock(&got_lk);
    memcpy(&got[ei], m, (size_t)len), got_have[ei] = 1;
    plat_mutex_unlock(&got_lk);
}
void en_mode_write(uint64_t actor, int ei, const char *why) {
    if (!en_mode_on() || ei < 0 || ei >= EN_N) return;
    MMode m;
    plat_mutex_lock(&got_lk);
    int have = got_have[ei] && !memcmp(&got[ei].id, &en_tab[ei].id, sizeof m.id);
    if (have) m = got[ei];
    plat_mutex_unlock(&got_lk);
    static _Atomic int said;
    char nm[48];
    if (!have) {
        if (atomic_fetch_add(&said, 1) < 60) rt_log("coop: en: mode: %llx (%s) %s: no mode stated by its owner", (unsigned long long)actor, coop_actor_name(actor, nm, sizeof nm), why);
        return;
    }
    uint64_t bb = en_bb_of(actor);
    if (!bb) return;
    char line[600];
    int n = 0, wrote = 0, locked_n = 0, missing = 0, ii = 0;
    for (int i = 0; i < m.nkeys; i++) {
        int s32 = coop_mode_keys[i].type == 2;
        if (!bit(m.have, i)) continue;
        int32_t want = s32 ? (ii < m.nints ? m.ints[ii] : 0) : bit(m.bools, i);
        if (s32) ii++;
        uint32_t sec = s32 ? SEC_S32 : SEC_BOOL;
        int ix = coop_bb_index(bb, sec, key_hash(i));
        uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + sec + 8) : 0, locks = vals ? coop_rd_ptr(bb + sec + 0x48) : 0, counts = vals ? coop_rd_ptr(bb + sec + 0x58) : 0;
        if (!vals) { missing++; continue; }
        int32_t is = 0;
        uint8_t ib = 0, lock = 0, cn = 0;
        if (s32 ? !coop_rd(vals + 4ull * (uint64_t)ix, &is, 4) : !coop_rd(vals + (uint64_t)ix, &ib, 1)) continue;
        if (!s32) is = ib ? 1 : 0;
        if (is == want) continue;
        if (locks && coop_rd(locks + (uint64_t)ix, &lock, 1) && (lock & 1)) { locked_n++; continue; }
        if (s32) memcpy((void *)(uintptr_t)(vals + 4ull * (uint64_t)ix), &want, 4);
        else { uint8_t wb = (uint8_t)want; memcpy((void *)(uintptr_t)(vals + (uint64_t)ix), &wb, 1); }
        if (counts && coop_rd(counts + (uint64_t)ix, &cn, 1)) cn++, memcpy((void *)(uintptr_t)(counts + (uint64_t)ix), &cn, 1);
        wrote++;
        if (n < (int)sizeof line - 64) n += snprintf(line + n, sizeof line - (size_t)n, " %s %d -> %d;", coop_mode_keys[i].name, (int)is, (int)want);
    }
    line[n] = 0;
    if (atomic_fetch_add(&said, 1) < 60)
        rt_log("coop: en: mode: %llx (%s) %s: its owner's mode of epoch %u written, %d keys changed%s%s (%d locked, %d not in this actor)", (unsigned long long)actor,
               coop_actor_name(actor, nm, sizeof nm), why, m.epoch, wrote, wrote ? ":" : "", line, locked_n, missing);
}
