// Co-op test: what draws the green glow on an object held with Ultrahand (TOTK_COOP_TEST_GLOW, tools/coop/glow_test.ps1).
// Off unless the setting is given. docs/coop/facts/player.md 8, "The held object's green glow".
//
// The setting is a comma-separated list:
//   dump               every entity's flag words, logged on each change (checked every co-op tick): SPR
//                      (comps+0x480) +0x20 and +0x150, comps+0xb0 +0x90 (the request word) and component 80
//                      (comps+0x280) +0xa0; and its component 80 block (0x120 bytes), whole when first seen, then
//                      the words that changed, four times a second while any Link holds an entity
//   end@<from>-<to>    in the game whose Link holds: the Ultrahand part's effect 8 UltraHand_Grab (handle pair at part
//                      +0xcf50, made at the grab by main+0x915dfc) ended every frame between those world seconds, as
//                      the part's reset main+0xb9b3a4 ends it (main+0x6e34e8, handle pair, -1)
//   <bits>@<from>-<to> in the game whose Link does not hold: on every entity another player's Link holds (its owner's
//                      class is CLS_HOLD), set again every tick between those seconds counted from when this game
//                      first saw it held (the two games' world clocks differ by seconds):
//                      a  SPR +0x20 |= 0x30000 (bit 16, which the accept main+0x1c0b83c sets, and bit 17)
//                      b  SPR +0x150 |= 0x6
//                      r  comps+0xb0 +0x90: request 3 (bit 6, main+0x4e6a4c) and the state the 0x20510021 handler
//                         writes (main+0x2b8464: (x & ~6) | 4)
//                      c  component 80 +0xa0 |= 0x20, d  |= 0x10 (the holder's game had 0x10059, then 0x10069,
//                         where the copy had 0x10049)
//                      (letters combine: "ab@3-6")
// What a held fan showed in the 2026-12-11 glue suite (build/suite/glue-*.audit.jsonl, once a second): in the holder's
// game SPR +0x20 0x30002 and +0x150 0x86 while held, 0xc002 while aimed at; the other game's copy 0x2 and 0x80 all along.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_ctr.h"
#include "coop_ent.h"
#include "coop_game.h"
#include "host.h"
#include "layout.h"
#include "coop_ctn.h"
#include "platform/platform.h"
#include "coop_glow_test.h"

#define GRAB_FX 0xcf50        // the part's handle pair of effect 8, UltraHand_Grab
#define FX_STOP 0x6e34e8      // (handle pair, -1): an effect ended
#define BLK 0x120             // the bytes of component 80 logged
#define MAXW 8

typedef struct { char what[8]; double from, to; } Win;
static Win win[MAXW];
static int nwin, dump_on;
static void glow_parse(void);
static _Atomic int read_done;
static PlatMutex read_lk = PLAT_MUTEX_INIT;

// The setting, read once (the beam's worker thread and the co-op tick both ask; the first parses, the other waits).
static void glow_read(void) {
    if (atomic_load(&read_done)) return;
    plat_mutex_lock(&read_lk);
    if (!atomic_load(&read_done)) glow_parse();
    atomic_store(&read_done, 1);
    plat_mutex_unlock(&read_lk);
}
static void glow_parse(void) {
    const char *e = cfg_get("TOTK_COOP_TEST_GLOW");
    if (!e || !*e) return;
    char buf[256];
    snprintf(buf, sizeof buf, "%s", e);
    for (char *t = strtok(buf, ","); t; t = strtok(NULL, ",")) {
        if (!strcmp(t, "dump")) { dump_on = 1; continue; }
        char *at = strchr(t, '@');
        if (!at || nwin >= MAXW) { rt_log("coop: glow test: '%s' not understood", t); continue; }
        *at = 0;
        Win w = {{0}, atof(at + 1), 1e9};
        char *dash = strchr(at + 1, '-');
        if (dash) w.to = atof(dash + 1);
        snprintf(w.what, sizeof w.what, "%s", t);
        win[nwin++] = w;
    }
    rt_log("coop: glow test: dump %d, %d windows (%s)", dump_on, nwin, e);
}
// The world second now, -1 before the world.
static double now_s(void) { int64_t us = frame_step_world_us(); return us < 0 ? -1 : us / 1e6; }
static const char *active(const char *kind, double now) {   // the letters of the windows open now ("end" or bits)
    static __thread char out[16];
    out[0] = 0;
    for (int i = 0; i < nwin; i++) {
        int is_end = !strcmp(win[i].what, "end");
        if (is_end != !strcmp(kind, "end") || now < win[i].from || now >= win[i].to) continue;
        if (is_end) return "end";
        strncat(out, win[i].what, sizeof out - strlen(out) - 1);
    }
    return out[0] ? out : NULL;
}

// From coop_spawn.c beam_hook, after this Link's part was drawn, under the beam's lock (part: the draw's x0).
void coop_glow_part(Cpu *c, uint64_t part) {
    glow_read();
    if (!nwin) return;
    double now = now_s();
    if (now < 0 || !active("end", now)) return;
    uint8_t *h = (uint8_t *)(uintptr_t)(part + GRAB_FX);
    static uint32_t n_end, n_dead;
    if (coop_fx_alive(h) || coop_fx_alive(h + 8)) {
        coop_fx_stop(c, part + GRAB_FX);
        uint32_t k = ++n_end;
        if (k <= 5 || (k & 255) == 0) rt_log("coop: glow test: %.2f s: the part's UltraHand_Grab (part +0xcf50) ended (%u times so far)", now, k);
    } else if (++n_dead == 1) rt_log("coop: glow test: %.2f s: the part's UltraHand_Grab is not alive", now);
}

// ---- The dump and the bits, each co-op tick --------------------------------------------------------------------------
typedef struct { uint64_t actor, f20; uint32_t f150, r90, a0; int cls, held, other; double blk_at, hold_at; uint32_t blk[BLK / 4]; int have_blk; } Seen;
static Seen seen[ENT_N];

// Component 80's block, logged whole the first time and then as the words that changed since the last line.
static void log_blk(double now, const char *id, Seen *s, uint64_t comp) {
    uint32_t w[BLK / 4];
    char out[BLK / 4 * 24];
    size_t k = 0;
    out[0] = 0;
    if (!comp || !coop_rd(comp, w, sizeof w)) return;
    for (int i = 0; i < BLK / 4 && k + 24 < sizeof out; i++) {
        if (s->have_blk && w[i] == s->blk[i]) continue;
        k += (size_t)snprintf(out + k, sizeof out - k, s->have_blk ? " %x:%08x->%08x" : " %x:%08x", i * 4, s->have_blk ? s->blk[i] : w[i], w[i]);
    }
    if (!s->have_blk || k) rt_log("coop: glow test: %.3f s: entity %s comps+0x280 block%s:%s", now, id, s->have_blk ? " changed" : "", out);
    memcpy(s->blk, w, sizeof w), s->have_blk = 1;
}
void coop_glow_tick(Cpu *c) {
    (void)c;
    glow_read();
    if (!dump_on && !nwin) return;
    double now = now_s();
    if (now < 0) return;
    uint64_t me = coop_ctr_me(), held = ent_held_actor();
    int any_hold = held != 0;
    for (int i = 0; i < ENT_N && !any_hold; i++) {
        Ent e = ents[i];
        any_hold = e.used && e.actor && e.owner != me && ent_class(&e) == CLS_HOLD;
    }
    static uint32_t n_poke;
    for (int i = 0; i < ENT_N; i++) {
        Ent e = ents[i];   // (a copy: phase 0 owns the table)
        Seen *s = &seen[i];
        if (!e.used || !e.actor || !ctn_alive_as(e.actor, e.gen)) { s->actor = 0; continue; }
        uint64_t k = coop_actor_comps(e.actor), spr = k ? coop_rd_ptr(k + 0x480) : 0, rq = k ? coop_rd_ptr(k + 0xb0) : 0;
        uint64_t c80 = k ? coop_rd_ptr(k + 0x280) : 0;
        int cls = e.owner == me ? (e.isl >= 0 && e.isl < ISL_N ? isls[e.isl].cls : 0) : ent_class(&e);
        int here = held && e.actor == held, other = e.owner != me && cls == CLS_HOLD && !held;
        if (s->actor != e.actor) s->blk_at = 0, s->have_blk = 0, s->other = 0;
        if (other && !s->other) s->hold_at = now;   // (the bits' windows count from here)
        const char *bits = other ? active("bits", now - s->hold_at) : NULL;
        if (bits && spr) {   // the bits of a held object, on the copy another player's Link holds
            if (strchr(bits, 'a')) __atomic_fetch_or((uint64_t *)(uintptr_t)(spr + 0x20), 0x30000ull, __ATOMIC_SEQ_CST);
            if (strchr(bits, 'b')) __atomic_fetch_or((uint32_t *)(uintptr_t)(spr + 0x150), 0x6u, __ATOMIC_SEQ_CST);
            if (strchr(bits, 'r') && rq) {
                uint32_t *p = (uint32_t *)(uintptr_t)(rq + 0x90), o = __atomic_load_n(p, __ATOMIC_SEQ_CST);
                while (!__atomic_compare_exchange_n(p, &o, (o & ~6u) | 4u | 0x40u, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
            }
            if (strchr(bits, 'c') && c80) __atomic_fetch_or((uint32_t *)(uintptr_t)(c80 + 0xa0), 0x20u, __ATOMIC_SEQ_CST);
            if (strchr(bits, 'd') && c80) __atomic_fetch_or((uint32_t *)(uintptr_t)(c80 + 0xa0), 0x10u, __ATOMIC_SEQ_CST);
            uint32_t q = ++n_poke;
            if (q <= 3 || (q & 255) == 0) rt_log("coop: glow test: %.2f s (%.2f s into the hold): bits '%s' set on the copy held by another Link (%u ticks so far)", now, now - s->hold_at, bits, q);
        }
        s->other = other;
        if (!dump_on) continue;
        uint64_t f20 = 0;
        uint32_t f150 = 0, r90 = 0, a0 = 0;
        if (spr) coop_rd(spr + 0x20, &f20, 8), coop_rd(spr + 0x150, &f150, 4);
        if (rq) coop_rd(rq + 0x90, &r90, 4);
        if (c80) coop_rd(c80 + 0xa0, &a0, 4);
        char b[24];
        ent_eid_str(e.id, b);
        if (s->actor != e.actor || s->f20 != f20 || s->f150 != f150 || s->r90 != r90 || s->a0 != a0 || s->cls != cls || s->held != here) {
            rt_log("coop: glow test: %.3f s: entity %s %s (owner %04x%s, class %d%s%s): SPR +0x20 %llx, +0x150 %x, comps+0xb0 +0x90 %x, comps+0x280 +0xa0 %x",
                   now, b, e.name, (unsigned)(e.owner & 0xffff), e.owner == me ? ", this game's" : "", cls,
                   here ? ", this Link holds it" : "", other ? ", another Link holds it" : "", (unsigned long long)f20, f150, r90, a0);
            s->actor = e.actor, s->f20 = f20, s->f150 = f150, s->r90 = r90, s->a0 = a0, s->cls = cls, s->held = here;
        }
        // (every fan's block, so the ones lit orange are seen too: once when first seen, then four times a second
        // while any Link holds one)
        if (c80 && (s->blk_at == 0 || (any_hold && now - s->blk_at >= 0.25))) log_blk(now, b, s, c80), s->blk_at = now;
    }
}
