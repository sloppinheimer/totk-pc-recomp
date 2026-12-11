// Co-op: game structures and calls (coop_game.h). Found and tested with coop_spawn.c; docs/coop/facts/engine.md.

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_game.h"
#include "coop_state.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_ent_id.h"

// Failed reads of a non-null address, counted per calling site (return address in this executable). A failed read is
// unknown, not 0: a caller that takes the zero it gets back as game state decides on nothing (docs/coop/
// entity-sync.md, harness rule H2). coop_rd_fail_report logs the sites every 5 s when any failed.
#define RD_SITES 128
static struct { _Atomic uint64_t site; _Atomic uint32_t n; } rd_fail[RD_SITES];
static _Atomic uint32_t rd_fail_lost;
static void rd_fail_note(uint64_t site) {
    for (unsigned i = 0, h = (unsigned)(site >> 2) % RD_SITES; i < RD_SITES; i++, h = (h + 1) % RD_SITES) {
        uint64_t s = atomic_load(&rd_fail[h].site);
        if (!s && atomic_compare_exchange_strong(&rd_fail[h].site, &s, site)) s = site;
        if (s == site) { atomic_fetch_add(&rd_fail[h].n, 1); return; }
    }
    atomic_fetch_add(&rd_fail_lost, 1);
}
// A read inside the guest's committed heap or a readable module page is copied without a system call (memory.c
// mem_guest_read: checked and copied under the memory lock, so a page that goes away meanwhile is never touched).
// Every other address is read through the OS (plat_mem_read: ReadProcessMemory), which fails instead of faulting. That
// call is a system call: the enemy sync's thousands of reads a frame through it cost the camp 1.5 to 2.5 ms a frame
// (build/perf-camp3 and -camp4 against -camp8 with the sync off; perf-camp9: plat_mem_read under coop_rd the top
// co-op cost, about 1.5 ms of thread time a frame). The reads each path took are counted and logged.
static _Atomic uint64_t rd_n_fast, rd_n_os;
static inline int rd_fast(uint64_t a, void *out, size_t n) {
    if (mem_guest_read(a, out, n)) {
        if (atomic_fetch_add_explicit(&rd_n_fast, 1, memory_order_relaxed) == 1000000)
            rt_log("coop: reads: 1000000 copied directly, %llu through the OS", (unsigned long long)atomic_load(&rd_n_os));
        return 1;
    }
    atomic_fetch_add_explicit(&rd_n_os, 1, memory_order_relaxed);
    return 0;
}
__attribute__((noinline)) int coop_rd(uint64_t a, void *out, size_t n) {
    if (!a) return 0;
    if (rd_fast(a, out, n) || plat_mem_read(a, out, n)) return 1;
    rd_fail_note((uint64_t)(uintptr_t)__builtin_return_address(0));
    return 0;
}
__attribute__((noinline)) uint64_t coop_rd_ptr(uint64_t a) {
    uint64_t p = 0;
    if (!a) return 0;
    if (rd_fast(a, &p, 8) || plat_mem_read(a, &p, 8)) return p;
    rd_fail_note((uint64_t)(uintptr_t)__builtin_return_address(0));
    return 0;
}
void coop_rd_fail_report(void) {
    static uint64_t last_ns;
    static uint32_t said[RD_SITES], said_lost;
    uint64_t now = plat_now_ns();
    if (now - last_ns < 5000000000ull) return;
    last_ns = now;
    uintptr_t base = plat_exe_base();
    for (int i = 0; i < RD_SITES; i++) {
        uint64_t s = atomic_load(&rd_fail[i].site);
        uint32_t n = atomic_load(&rd_fail[i].n);
        if (!s || n == said[i]) continue;
        rt_log("coop: reads: %u failed at exe+%#llx (%u in the last 5 s)", n, (unsigned long long)(s - base), n - said[i]);
        said[i] = n;
    }
    uint32_t lost = atomic_load(&rd_fail_lost);
    if (lost != said_lost) rt_log("coop: reads: %u failed at sites past the table", lost), said_lost = lost;
}

int coop_actor_live(uint64_t a) {
    int32_t st = 0;
    return a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && COOP_STATE_LIVE(st);
}
// The actor a, of that generation (its own id, coop_actor_id), still in the world: not one made since at its address.
// Whether a still carries that generation (its own id, +0x10): it is the actor taken then, not one made since at its
// address. 0 when it does not read.
int coop_actor_gen_is(uint64_t a, uint32_t gen) {
    uint32_t g = 0;
    return coop_rd(a + 0x10, &g, 4) && g == gen;
}
int coop_actor_is(uint64_t a, uint32_t gen) {
    uint32_t g = 0;
    return a > 1 && coop_actor_live(a) && coop_rd(a + 0x10, &g, 4) && g == gen;
}
uint32_t coop_actor_id(uint64_t a) {
    uint32_t g = 0;
    return a && coop_rd(a + 0x10, &g, 4) ? g : 0;
}
const char *coop_actor_name(uint64_t actor, char *buf, size_t n) {
    uint64_t nm = actor ? coop_rd_ptr(actor + COOP_ACTOR_NAME) : 0;
    buf[0] = 0;
    if (nm) coop_rd(nm, buf, n - 1), buf[n - 1] = 0;
    return buf;
}

// The resident actor list: [main+0x3add238] +0x1e8 scene, its component 13 (+0x58 array), +0x20 count, +0x28 entries
// of 0x70 bytes; entry +8 the reference object, whose +0x40 is the actor (runtime/frame_rate.c player_pos).
static uint64_t resident_list(int32_t *count) {
    uint64_t module = coop_rd_ptr(MOD_MAIN_BASE + COOP_SCENE_SLOT), scene = module ? coop_rd_ptr(module + 0x1e8) : 0;
    int32_t n = 0;
    if (!scene || !coop_rd(scene + 0x50, &n, 4) || n < 14 || n > 256) return 0;
    uint64_t comps = coop_rd_ptr(scene + 0x58), resident = comps ? coop_rd_ptr(comps + 13 * 8) : 0;
    if (!resident || !coop_rd(resident + 0x20, count, 4) || *count < 0 || *count > 64) return 0;
    return coop_rd_ptr(resident + 0x28);
}

uint64_t coop_resident_named(const char *want, uint64_t *ref_out) {
    int32_t count = 0;
    uint64_t entries = resident_list(&count);
    for (int i = 0; entries && i < count; i++) {
        uint64_t ref = coop_rd_ptr(entries + (uint64_t)i * 0x70 + 8), actor = ref ? coop_rd_ptr(ref + 0x40) : 0;
        char nm[40];
        if (actor && !strcmp(coop_actor_name(actor, nm, sizeof nm), want)) {
            if (ref_out) *ref_out = ref;
            return actor;
        }
    }
    return 0;
}

int coop_is_resident(uint64_t actor) {
    int32_t count = 0;
    uint64_t entries = resident_list(&count);
    for (int i = 0; entries && i < count; i++) {
        uint64_t ref = coop_rd_ptr(entries + (uint64_t)i * 0x70 + 8);
        if (ref && coop_rd_ptr(ref + 0x40) == actor) return 1;
    }
    return 0;
}

uint64_t coop_player_actor(void) { return coop_resident_named("Player", NULL); }

// A guest call from co-op code, the caller's registers kept: rt_call sets x0..x(n-1) and leaves the answer in x0, and
// restores only x30 and pc, so a hook that called it and then let the original run gave the original its arguments
// overwritten (the lead's review, 2026-11-25: a crash in a branch's placed copies). These save and restore x0..x30 and
// sp around the call; co-op code calls these, or saves the registers itself around rt_call (tests/coop_static_check.py,
// check 4, fails on any other).
uint64_t coop_guest_call7(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6) {
    uint64_t saved_x[31], sp0 = c->sp;
    memcpy(saved_x, c->x, sizeof saved_x);
    c->sp = (sp0 - 0x100) & ~0xfull;
    uint64_t r = rt_call(c, fn, 7, a0, a1, a2, a3, a4, a5, a6);
    c->sp = sp0;
    memcpy(c->x, saved_x, sizeof saved_x);
    return r;
}
uint64_t coop_guest_call5(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4) {
    uint64_t saved_x[31], sp0 = c->sp;
    memcpy(saved_x, c->x, sizeof saved_x);
    c->sp = (sp0 - 0x100) & ~0xfull;
    uint64_t r = rt_call(c, fn, 5, a0, a1, a2, a3, a4);
    c->sp = sp0;
    memcpy(c->x, saved_x, sizeof saved_x);
    return r;
}
uint64_t coop_guest_call6(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    uint64_t saved_x[31], sp0 = c->sp;
    memcpy(saved_x, c->x, sizeof saved_x);
    c->sp = (sp0 - 0x100) & ~0xfull;
    uint64_t r = rt_call(c, fn, 6, a0, a1, a2, a3, a4, a5);
    c->sp = sp0;
    memcpy(c->x, saved_x, sizeof saved_x);
    return r;
}
uint64_t coop_guest_call(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    uint64_t saved_x[31], sp0 = c->sp;
    memcpy(saved_x, c->x, sizeof saved_x);
    c->sp = (sp0 - 0x100) & ~0xfull;
    uint64_t r = rt_call(c, fn, 4, a0, a1, a2, a3);
    c->sp = sp0;
    memcpy(c->x, saved_x, sizeof saved_x);
    return r;
}

// The frame the AI node "ExecuteGenericRequestCreateActor" builds (main+0x231fa58): stack arguments at sp, the name
// pointer at sp+0x20, the create argument at sp+0x28 (+0 position, +0xc rotation, +0x30 scale, +0x40 a string the
// manager reads without a null check, +0x90 flags: bit 0 position, bit 1 rotation given).
static int request_create(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle, uint64_t tag, uint64_t params, uint64_t parent);
int coop_request_create(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle) {
    return request_create(c, name, pos, rot, handle, 0, 0, 0);
}
// An autobuild's devices: requestCreateActor (main+0x599670) copies its create argument's +0x80 into the create
// information's +0x78, and the device class's constructor (main+0x6898dc) labels an actor made with the autobuild's
// type object there (main+0x3a4e008, the object whose vtable main+0x361d910 answers its own type check) as an
// autobuild device. Logged on the devices of a scripted autobuild (coop_autobuild.c coop_ab_log_on).
#define AUTOBUILD_TYPE 0x3a4e008
int coop_request_create_autobuilt(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle) {
    return request_create(c, name, pos, rot, handle, MOD_MAIN_BASE + AUTOBUILD_TYPE, 0, 0);
}
// With an instance-parameter list, as an enemy's drop makes its drops (main+0x1c78060): the list's address goes in the
// create argument's +0x58, and requestCreateActor copies it before it returns (main+0x59a9f0 into main+0x59ec50), so it
// may live on the caller's side only for the call. The list's layout: coop_chest.c, Params and param_add. Passed with the call, as
// the parent below is.
// With a parent actor in the create argument's first parent place (+0x68, engine.md "Create argument"), as an AI node's
// create of an item made at its actor passes it (a Gibdo's stuck weapons, main+0x24968ac). Passed with the call, so a
// create on another thread meanwhile never takes it.
int coop_request_create_parent(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle, uint64_t parent) {
    return request_create(c, name, pos, rot, handle, 0, 0, parent);
}
int coop_request_create_params(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle, uint64_t list) {
    return request_create(c, name, pos, rot, handle, 0, list, 0);
}
// Every create this code asks runs with coop_ent_creating set, so the entity sync's create hook knows the request is
// ours and mints no identity for the actor (coop_ent_id.c).
static int request_create_do(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle, uint64_t tag, uint64_t params, uint64_t parent);
static int request_create(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle, uint64_t tag, uint64_t params, uint64_t parent) {
    coop_ent_creating(1);
    int r = request_create_do(c, name, pos, rot, handle, tag, params, parent);
    coop_ent_creating(0);
    return r;
}
static int request_create_do(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle, uint64_t tag, uint64_t params, uint64_t parent) {
    uint64_t mgr = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + COOP_ACTOR_MGR_SLOT));
    if (!mgr) return 0;
    // (a request still held there, failed or pending, would be lost: released first, before the frame below is written,
    // which the release's own stack frames would overwrite)
    coop_handle_release(c, handle);
    uint64_t saved_x[31], sp0 = c->sp, sp = (sp0 - 0x200) & ~0xfull;
    memcpy(saved_x, c->x, sizeof saved_x);
    memset((void *)(uintptr_t)sp, 0, 0x100);
    ST64(sp + 0x20, (uint64_t)(uintptr_t)name);
    uint8_t *arg = (uint8_t *)(uintptr_t)(sp + 0x28);
    static const float one[3] = {1, 1, 1};
    static const char empty[1] = "";
    memcpy(arg + 0x00, pos, 12);
    memcpy(arg + 0x0c, rot, 36);
    memcpy(arg + 0x30, one, 12);
    ST64(sp + 0x28 + 0x40, (uint64_t)(uintptr_t)empty);
    if (tag) ST64(sp + 0x28 + 0x80, tag);
    if (params) ST64(sp + 0x28 + 0x58, params);
    if (parent) ST64(sp + 0x28 + 0x68, parent);
    arg[0x90] = 3;
    memset(handle, 0, 0x40);
    c->sp = sp;
    // With the autobuild's tag, its creation callback too (x7; the autobuild, main+0x1d3b470, passes one): an object of
    // vtable main+0x3694e18 holding a pointer to a byte, whose call (main+0x1d43dc8) writes that byte to the new actor's
    // init values 0x11 and 0x13 (main+0x63336c); the byte is 1.
    static _Alignas(16) uint64_t cb[2];
    static uint8_t cb_flag;
    uint64_t x7 = 0;
    if (tag) {
        cb_flag = 1;
        cb[0] = MOD_MAIN_BASE + 0x3694e18, cb[1] = (uint64_t)(uintptr_t)&cb_flag, x7 = (uint64_t)(uintptr_t)cb;
    }
    uint64_t ok = rt_call(c, MOD_MAIN_BASE + COOP_REQUEST_CREATE, 8, mgr, sp + 0x20, sp + 0x28, (uint64_t)(uintptr_t)handle,
                          (uint64_t)(tag ? 0 : 1), (uint64_t)0, (uint64_t)0, x7);
    c->sp = sp0;
    memcpy(c->x, saved_x, sizeof saved_x);
    return (int)(ok & 1);
}

// The game's own create node (main+0x231fba0) on a failed request: main+0x2ae4d2c(handle), which, for status 4, calls
// main+0x5557e0(record, 0) (status 4 or 9: main+0x5559a0 frees the record; 2, 3, 5..7: cancelled, then freed) and
// clears the handle. A claimed handle is cleared by the claim itself (main+0x89fe48).
#define REQUEST_RELEASE 0x5557e0
void coop_handle_release(Cpu *c, uint8_t *handle) {
    uint64_t w = coop_rd_ptr((uint64_t)(uintptr_t)handle);
    if (!w) return;
    coop_guest_call(c, MOD_MAIN_BASE + REQUEST_RELEASE, w, 0, 0, 0);
    memset(handle, 0, 8);
}

int coop_handle_status(const uint8_t *handle) {
    uint64_t w = coop_rd_ptr((uint64_t)(uintptr_t)handle);
    uint32_t st = 0;
    return w && coop_rd(w, &st, 4) ? (int)(st & 0xffff) : 0;
}

uint64_t coop_claim(Cpu *c, uint8_t *handle, uint8_t *link, uint64_t *ref) {
    memset(link, 0, 0x40);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_CLAIM_ACTOR, (uint64_t)(uintptr_t)handle, (uint64_t)(uintptr_t)link, 1, 0);
    uint64_t r = 0;
    memcpy(&r, link + 8, 8);
    if (ref) *ref = r;
    return r ? coop_rd_ptr(r + 0x40) : 0;
}

// An actor's update links: +0x1c0 u16 ring of indices into [[main+0x395da68]] +0x2f8 (16-byte {parent, child}),
// +0x1c8 capacity, +0x1cc start, +0x1d0 count. Only links to resident actors are copied:
// a new Player makes and links its own gear; the resident helpers are one per game, and without the link to
// ThrowBox its first frame crashes (main+0x4b46a4).
void coop_copy_dependencies(Cpu *c, uint64_t model, uint64_t copy, int verbose) {
    uint64_t sys = coop_rd_ptr(MOD_MAIN_BASE + COOP_ACTOR_SYSTEM_SLOT), tbl = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + COOP_EDGE_TABLE_SLOT));
    uint64_t ring = coop_rd_ptr(model + 0x1c0), edges = tbl ? coop_rd_ptr(tbl + 0x2f8) : 0;
    int32_t cap = 0, start = 0, count = 0;
    uint32_t n_edges = 0;
    coop_rd(model + 0x1c8, &cap, 4), coop_rd(model + 0x1cc, &start, 4), coop_rd(model + 0x1d0, &count, 4);
    if (tbl) coop_rd(tbl + 0x2f0, &n_edges, 4);
    if (!sys || !ring || !edges || cap <= 0 || count < 0 || count > cap) return;
    int copied = 0;
    for (int i = 0; i < count; i++) {
        int slot = start + i >= cap ? start + i - cap : start + i;
        uint16_t idx = 0;
        coop_rd(ring + (uint64_t)slot * 2, &idx, 2);
        uint64_t e[2] = {0, 0};
        coop_rd(edges + (uint64_t)(idx < n_edges ? idx : 0) * 16, e, 16);
        if (e[0] != model && e[1] != model) continue;
        uint64_t other = e[0] == model ? e[1] : e[0];
        if (!coop_is_resident(other)) continue;
        uint64_t parent = e[0] == model ? copy : e[0], child = e[1] == model ? copy : e[1];
        uint64_t ok = coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_DEPENDENCY, sys, parent, child, 0);
        char b[40];
        if (verbose) rt_log("coop: update link to %s copied: %s", coop_actor_name(other, b, sizeof b), ok & 1 ? "queued" : "refused");
        copied++;
    }
    if (!verbose) rt_log("coop: %d update links copied to the new Player", copied);
}

// Controller layout (button-map and diff tests, 2026-11-03): +0x114 and +0x13c held mask, +0x8 pressed and +0xc
// released this frame (sead order, a guess), +0x30 + 4 * bit frames held (float), +0x120 left stick x / y, +0x128
// right stick (guess). Bits: A 0, B 1, ZL 2, X 3, Y 4, ZR 5, right stick click 6, left stick click 7, L 13, R 14,
// d-pad up 16, down 17, left 18, right 19, left stick up / down / left / right 20-23, right stick 24-27. Plus and
// Minus are not mapped (they would open the menus of this PC's player).
void coop_fill_controller(uint64_t ctl, uint64_t buttons, const float stick[4], uint32_t *prev, float held[32]) {
    static const int8_t to_ctl[16] = {0, 1, 3, 4, 7, 6, 13, 14, 2, 5, -1, -1, 18, 16, 19, 17};
    memcpy((void *)(uintptr_t)(ctl + 0x120), stick, 16);
    uint32_t hold = 0;
    for (int b = 0; b < 16; b++)
        if (buttons >> b & 1 && to_ctl[b] >= 0) hold |= 1u << to_ctl[b];
    // No L for a co-op Link: its abilities (Ultrahand, Fuse, Ascend, Recall, Autobuild) would run in this game on this
    // game's objects, which are not shared, and tint this game's view (Ultrahand's highlight, tools/coop/tour2.txt);
    // its own game runs them (2026-11-04).
    hold &= ~(1u << 13);
    // No A for a co-op Link unless ZL is held: A talks, picks up, opens and checks, on this game's NPCs, items, chests
    // and doors (its talk to Purah started the talk in this game too, tools/coop/tour3.txt); its own game does those.
    // With ZL (shield) A starts a shield surf, kept (2026-11-04).
    if (!(hold & 1u << 2)) hold &= ~1u;
    if (stick[1] > 0.5f) hold |= 1u << 20;
    if (stick[1] < -0.5f) hold |= 1u << 21;
    if (stick[0] < -0.5f) hold |= 1u << 22;
    if (stick[0] > 0.5f) hold |= 1u << 23;
    if (stick[3] > 0.5f) hold |= 1u << 24;
    if (stick[3] < -0.5f) hold |= 1u << 25;
    if (stick[2] < -0.5f) hold |= 1u << 26;
    if (stick[2] > 0.5f) hold |= 1u << 27;
    for (int b = 0; b < 32; b++) held[b] = hold >> b & 1 ? held[b] + 1 : 0;
    ST32(ctl + 0x114, hold), ST32(ctl + 0x13c, hold);
    ST32(ctl + 0x8, hold & ~*prev), ST32(ctl + 0xc, *prev & ~hold);
    memcpy((void *)(uintptr_t)(ctl + 0x30), held, 32 * sizeof(float));
    *prev = hold;
}

// Names this game never makes on another game's word (a contraption statement, its recipe): players, characters,
// enemies, animals, horses, chests, dungeon objects, the Gloom's hands, armor, the sages, the map's merged meshes, the
// game's own helpers. A statement could name any actor, and a copy of some of these crashed or hung a game before
// (coop_players.c deny_pre has the history).
int coop_create_refused(const char *name) {
    static const char *const pre[] = {"Player", "Npc", "Enemy_", "Animal_", "Horse_", "TBox_", "DgnObj_ZonauShrineEntrance",
                                      "DgnObj_WarpPoint", "ZonauShrine_EntranceGate", "Miasma", "Armor_",
                                      "Sage_", "MergedActor", "CombinedActorIntegrator", "UltraHand_Connection_Effect"};
    if (!name || !name[0]) return 1;
    for (size_t i = 0; i < sizeof pre / sizeof *pre; i++) if (!strncmp(name, pre[i], strlen(pre[i]))) return 1;
    return 0;
}

int coop_fx_alive(const uint8_t h[8]) {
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

int coop_actor_delete_range(uint64_t a, float *range) {
    uint64_t P = a ? coop_rd_ptr(a + 0x370) : 0, info = P ? coop_rd_ptr(P + 0x18) : 0, R = info ? coop_rd_ptr(info + 0xc8) : 0;
    float disp = -1, off = -1;
    if (!R || !coop_rd(R + 0xac, &disp, 4) || !coop_rd(R + 0xa8, &off, 4) || !(disp >= 0) || !(off >= 0)) return 0;
    *range = disp + off;
    return 1;
}

uint64_t coop_attention_comp(uint64_t a) {
    uint64_t t = coop_actor_comps(a);
    return t ? coop_rd_ptr(t + 0x130) : 0;
}
uint64_t coop_attention_sender(uint64_t a) {
    uint64_t s = coop_attention_comp(a);
    return s && coop_rd_ptr(s + 0x18) == a ? s : 0;
}
uint64_t coop_main_body(uint64_t a) {
    uint64_t k = coop_actor_comps(a), phys = k ? coop_rd_ptr(k + 0x50) : 0, ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
    return ctl ? coop_rd_ptr(ctl + 0x150) : 0;
}
int coop_body_pose(uint64_t body, float p[3], float r[9]) {
    float m[12];
    if (!body || !coop_rd(body + 0x98, m, sizeof m)) return 0;
    for (int i = 0; i < 12; i++) if (!isfinite(m[i])) return 0;
    for (int i = 0; i < 3; i++) { p[i] = m[i * 4 + 3]; for (int j = 0; j < 3; j++) r[i * 3 + j] = m[i * 4 + j]; }
    return 1;
}

uint64_t coop_actor_hash(uint64_t a) {
    uint64_t p = coop_rd_ptr(a + 0x370), h = 0;
    if (!p || !coop_rd(p + 0x88, &h, 8) || h == ~0ull) return 0;
    return h;
}

uint32_t coop_murmur3(const char *s) {
    const uint8_t *p = (const uint8_t *)s;
    size_t len = strlen(s), n = len / 4;
    uint32_t h = 0, k;
    for (size_t i = 0; i < n; i++) {
        memcpy(&k, p + 4 * i, 4);
        k *= 0xcc9e2d51u, k = k << 15 | k >> 17, k *= 0x1b873593u;
        h ^= k, h = h << 13 | h >> 19, h = h * 5 + 0xe6546b64u;
    }
    k = 0;
    switch (len & 3) {
    case 3: k ^= (uint32_t)p[4 * n + 2] << 16; // fall through
    case 2: k ^= (uint32_t)p[4 * n + 1] << 8;  // fall through
    case 1: k ^= p[4 * n], k *= 0xcc9e2d51u, k = k << 15 | k >> 17, k *= 0x1b873593u, h ^= k;
    }
    h ^= (uint32_t)len;
    h ^= h >> 16, h *= 0x85ebca6bu, h ^= h >> 13, h *= 0xc2b2ae35u, h ^= h >> 16;
    return h;
}

// An Autobuild preview's actor ("ImaginaryAutoBuildedActor" as its name record): shown, never a real object.
int coop_actor_imaginary(uint64_t a) {
    static const char tag[] = "ImaginaryAutoBuildedActor";
    char buf[sizeof tag];
    uint64_t s = coop_rd_ptr(a + 0x18);
    return s && coop_rd(s, buf, sizeof buf) && !memcmp(buf, tag, sizeof tag);
}

// The actor manager's teardown flag (its byte +0xe1, bit 1): set when the game's delete-all-actors step starts, before
// the first delete, and cleared after the last (research notes sync-v4/load-teardown).
// An AI node's actor: [[node +8] +8] +0x1f8, what the game's own main+0x6bc918 (COOP_NODE_ACTOR) reads.
uint64_t coop_node_actor(uint64_t node) {
    uint64_t ctrl = node > 0x10000 ? coop_rd_ptr(coop_rd_ptr(node + 8) + 8) : 0;
    return ctrl ? coop_rd_ptr(ctrl + 0x1f8) : 0;
}
// A model marked (its +0x240 bit 0) has its records made into final matrices by its next push (main+0x24cc30,
// COOP_MODEL_PUSH, which builds none for a model not marked); coop_model_push marks it and pushes now.
void coop_model_mark(uint64_t model) { ST8(model + 0x240, LD8(model + 0x240) | 1); }
void coop_model_push(Cpu *c, uint64_t model) {
    coop_model_mark(model);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_MODEL_PUSH, model, 0, 0, 0);
}
int coop_actors_teardown(void) {
    uint64_t mgr = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + COOP_ACTOR_MGR_SLOT));
    uint8_t b = 0;
    return mgr && coop_rd(mgr + 0xe1, &b, 1) && (b & 2);
}
// An ActorLink's actor (the game's handle to an actor: +8 its reference, +0x10 the id it was made for; the reference
// holds the actor at +0x40 and its current id at +0x48): the actor while the ids agree, else 0 (it went, or the slot
// holds another since). coop_link_actor_live also asks that it be in the world (coop_actor_live).
uint64_t coop_link_actor(uint64_t link) {
    uint64_t ref = link ? coop_rd_ptr(link + 8) : 0;
    uint32_t id = ~0u, rid = 0;
    if (!ref || !coop_rd(link + 0x10, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    return coop_rd_ptr(ref + 0x40);
}
uint64_t coop_link_actor_live(uint64_t link) {
    uint64_t a = coop_link_actor(link);
    return coop_actor_live(a) ? a : 0;
}
// An actor's Rider component (comps+0x410), and what a Rider sits on: its riding word +0x38 is 1 and its mount link
// (+0x20) names an actor (research R20); seat (+0x3c) and type (+0x44) read when asked. 0 nothing.
uint64_t coop_rider_of(uint64_t actor) { uint64_t k = coop_actor_comps(actor); return k ? coop_rd_ptr(k + 0x410) : 0; }
uint64_t coop_rider_mount(uint64_t rider, uint32_t *seat, uint32_t *type) {
    int32_t on = 0;
    if (!rider || !coop_rd(rider + 0x38, &on, 4) || on != 1) return 0;
    uint64_t a = coop_link_actor(rider + 0x20);
    if (!a) return 0;
    if (seat) coop_rd(rider + 0x3c, seat, 4);
    if (type) coop_rd(rider + 0x44, type, 4);
    return a;
}

// An actor's link reference: the object the game's ActorLinks point at ([ref+0x40] the actor, [ref+0x48] its id, which
// is the u32 at actor+0x10). The actor keeps a pointer to it among its first 0x1000 bytes; found by its content.
uint64_t coop_actor_ref(uint64_t a) {
    uint32_t id = 0, rid = 0;
    if (!a || !coop_rd(a + 0x10, &id, 4)) return 0;
    for (int o = 0; o < 0x1000; o += 8) {
        uint64_t q = coop_rd_ptr(a + (uint64_t)o);
        if (q > 0x10000 && q != a && coop_rd_ptr(q + 0x40) == a && coop_rd(q + 0x48, &rid, 4) && rid == id) return q;
    }
    return 0;
}

// A received-hit list entry's attacker (an entry of [dc+0x1910]+0x50, 0x1c0 bytes).
// The attacker as the game takes it (main+0x1cd263c) [read]: the link at +0x78 only while the byte +0x94 has bit 0; with
// the bit clear, the link at +0x60, the striking object itself. A link is its reference at +8 and the id at +0x10, the
// reference's actor (+0x40) being the one meant only while the reference's id (+0x48) is that id. Read without the bit and
// the id, a contact that names no attacker named whoever had a left-over reference's memory ("attacker
// TwnObj_HyruleCastleMerge_A_01_Far", 4777 m off, the tester's plays of 2026-11-29 and 30).
uint64_t coop_contact_attacker(uint64_t entry) {
    uint8_t b = 0;
    return coop_link_actor(coop_rd(entry + 0x94, &b, 1) && (b & 1) ? entry + 0x78 : entry + 0x60);
}

// ---- Equipment rows, Shooter rows, the AS command, a guest call with float arguments (from coop_players.c) ----------
// The actor an EquipmentUser row holds, or 0. Each row is an actor link (+8 its reference object, +0x10 an id), at
// COOP_GEAR_TABLE - 8; it holds an actor only by the game's own test of a link (main+0x1b2f20, the draw's test of a slot,
// read in Ghidra 2026-11-19): the id is not -1 and is the reference object's (+0x48), whose actor (+0x40) is not going
// away (state 7 to 11). A row emptied, or left on an actor deleted, keeps its reference object, and a new actor made
// at the freed address reads as its actor: in PLAN step 6's west run (build/step6/west, game B) the stand-in of player
// 1 was left on its deleted Weapon_Sword_168, an enemy copy's new Weapon_Sword_103 was made there 0.3 s later, and this
// code took the copy's sword for the stand-in's, "emptied" the stand-in of it and deleted it as its old item, twice.
uint64_t coop_gear_row_actor(uint64_t eq, int row) {
    uint64_t a = eq ? coop_link_actor(eq + COOP_GEAR_TABLE - 8 + 0x18 * (uint64_t)row) : 0;
    int32_t st = -1;
    return a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && (st < 7 || st > 11) ? a : 0;
}
// The pool actor of a Shooter's row (entry 0, MaxActors 1 for the Player's PlayerShockWave as for its grave; the
// layout grave_of reads), and the row of a key, -1 none.
uint64_t coop_shooter_row_actor(uint64_t sh, int row) {
    uint64_t tab = sh ? coop_rd_ptr(sh + 0x20) : 0, ent = tab ? coop_rd_ptr(tab + (uint64_t)row * 0x38 + 0x10) : 0;
    return ent ? coop_link_actor(ent + 0x20) : 0;
}
int coop_shooter_row_index(uint64_t sh, uint32_t key) {
    uint64_t tab = sh ? coop_rd_ptr(sh + 0x20) : 0;
    int32_t n = 0;
    if (!tab || !key || !coop_rd(sh + 0x2c, &n, 4) || n <= 0 || n > 32) return -1;
    for (int i = 0; i < n; i++) {
        uint32_t k = 0;
        if (coop_rd(tab + (uint64_t)i * 0x38, &k, 4) && k == key) return i;
    }
    return -1;
}
// The name of the Player's running AS command (ew_as_code's read, any name): what this Link did when it shot.
int coop_as_command_name(uint64_t me, char *out, int n) {
    uint64_t comps = coop_actor_comps(me), pc = comps ? coop_rd_ptr(comps + 0x3a8) : 0;
    int32_t idx = -1, cnt = 0;
    uint64_t g = coop_anim_player(me);
    out[0] = 0;
    if (!pc || coop_rd_ptr(pc + 0x18) != me || !g || !coop_rd(pc + 0xb68, &idx, 4) || !coop_rd(g + 0x18, &cnt, 4) || idx < 0 || idx >= cnt || cnt > 100000) return 0;
    uint64_t e = coop_rd_ptr(coop_rd_ptr(g + 0x20) + (uint64_t)idx * 0x48), np = e ? coop_rd_ptr(e + 0x10) : 0;
    if (!np || !(coop_rd(np, out, (size_t)n - 1) || coop_rd(np, out, 15))) return 0;
    out[n - 1] = 0;
    return 1;
}
// The call with six arguments and s0, s1 (coop_guest_call passes four, and no floats).
uint64_t coop_guest_call6f(Cpu *c, uint64_t fn, float f0, float f1, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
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

// An actor's XLink users (its component +0x68): the effect user (+0x70) and the sound user (+0x78); 0 when it has none.
int coop_xlink_users(uint64_t actor, uint64_t *eu, uint64_t *su) {
    uint64_t xl = actor ? coop_rd_ptr(coop_actor_comps(actor) + 0x68) : 0;
    *eu = xl ? coop_rd_ptr(xl + 0x70) : 0, *su = xl ? coop_rd_ptr(xl + 0x78) : 0;
    return xl != 0;
}
// A held effect and sound stopped by the game's own stop (main+0x6e34e8): pair points at the two handles (the effect's
// at +0, the sound's at +8), each checked by index and generation before it is stopped; -1: the resource's own fade.
void coop_fx_stop(Cpu *c, uint64_t pair) {
    coop_guest_call(c, MOD_MAIN_BASE + 0x6e34e8, pair, (uint64_t)(uint32_t)-1, 0, 0);
}

// ---- An EquipmentUser's rows and what they hold (from coop_players.c) ------------------------------------------------
// Which of the synced slots an item belongs to, from its actor name; -1 for the rest (sheath, quiver, devices).
int coop_gear_kind(const char *n) {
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
uint64_t coop_eq_field(uint64_t actor) { return actor ? coop_rd_ptr(coop_actor_comps(actor) + 0x230) : 0; }
// A row reads as main+0x3e322c reads it, without a fault: the actor link at +0x20 + row * 0x18 (row 0 for a row past
// 7), its id (+0x10) -1, or its reference object (+8) readable at +0x40 and +0x48 and, when that id is the object's
// (+0x48), the object's actor (+0x40) 0 or readable at its state (+0x24).
static int coop_eq_row_ok(uint64_t eq, uint64_t row) {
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
static int coop_eq_rows_ok(uint64_t eq) { return coop_eq_row_ok(eq, 0) && coop_eq_row_ok(eq, 3) && coop_eq_row_ok(eq, 4); }
// main+0x3e322c (eq, row): 1 when the row's item is in hand, 0 when not, -1 when eq does not read as an EquipmentUser
// (logged, the call not made).
int coop_gear_in_hand(Cpu *c, uint64_t eq, uint64_t row) {
    if (!coop_eq_row_ok(eq, row)) {
        static int said;
        if (said++ < 20) rt_log("coop: gear: %llx does not read as an EquipmentUser (row %llu asked): not asked whether it is in hand", (unsigned long long)eq, (unsigned long long)row);
        return -1;
    }
    return (int)(coop_guest_call(c, MOD_MAIN_BASE + COOP_GEAR_IN_HAND, eq, row, 0, 0) & 1);
}

// What an EquipmentUser holds now, per synced slot (COOP_GEAR_NONE for an empty one).
void coop_eq_gear(uint64_t eq, char now[][32]) {
    for (int k = 0; k < COOP_GEAR_SLOTS; k++) strcpy(now[k], COOP_GEAR_NONE);
    for (int row = 0; row < 24; row++) {
        char nm[32];
        coop_actor_name(coop_gear_row_actor(eq, row), nm, sizeof nm);
        int k = nm[0] ? coop_gear_kind(nm) : -1;
        if (k >= 0) memcpy(now[k], nm, 32);
    }
}

// The string shape the creates take: +0 pointer to the text, +8 capacity 64, the text kept here.
uint64_t coop_gear_string(uint8_t st[0x60], const char *text) {
    memset(st, 0, 0x60);
    snprintf((char *)st + 0x10, 0x40, "%s", text);
    uint64_t tp = (uint64_t)(uintptr_t)(st + 0x10);
    int32_t cap = 0x40;
    memcpy(st, &tp, 8), memcpy(st + 8, &cap, 4);
    return (uint64_t)(uintptr_t)st;
}
// An EquipmentUser is this actor's now (a reloaded save makes new ones, and an actor can come back at an old address).
int coop_eq_points_to(uint64_t eq, uint64_t actor) { return eq && eq == coop_eq_field(actor); }
// The actor's EquipmentUser, 0 when it has none or it does not read as one yet (coop_eq_rows_ok; logged).
uint64_t coop_eq_of_actor(uint64_t actor) {
    uint64_t eq = coop_eq_field(actor);
    if (!eq || coop_eq_rows_ok(eq)) return eq;
    static int said;
    if (said++ < 20) rt_log("coop: gear: the EquipmentUser %llx of %llx does not read as one (a row's reference object cannot be read): left alone", (unsigned long long)eq, (unsigned long long)actor);
    return 0;
}
void coop_gear_hand(Cpu *c, uint64_t eq, int k, int in) {
    static const uint64_t row[3] = {0, 3, 4};
    if (in) coop_guest_call(c, MOD_MAIN_BASE + COOP_GEAR_SET_IN_HAND, eq, row[k], 0, 0);
    if (!in) coop_guest_call(c, MOD_MAIN_BASE + COOP_GEAR_REMOVE_IN_HAND, eq, row[k], 0, 0);
}
// The actor fused to a gear item, 0 none: the item's own link to it (written by the item's update a frame or two after
// the Fuse, main+0x456674).
uint64_t coop_gear_attachment(uint64_t w) {
    uint64_t wc = w ? coop_rd_ptr(coop_actor_comps(w) + 0x208) : 0, a = wc ? coop_link_actor(wc + 0xb0) : 0;
    return a && coop_actor_live(a) ? a : 0;
}
// An EquipmentUser's item of a synced slot kind (0 weapon, 1 bow, 2 shield): its actor, or 0.
uint64_t coop_eq_item(uint64_t eq, int kind) {
    for (int row = 0; eq && row < 24; row++) {
        uint64_t a = coop_gear_row_actor(eq, row);
        char nm[32];
        if (a && coop_gear_kind(coop_actor_name(a, nm, sizeof nm)) == kind) return a;
    }
    return 0;
}

// ---- An actor's attachments, and what this Link lifts or rides (from coop_players.c) -------------------------------
int coop_actor_named(uint64_t a, const char *name) {   // alive, and of that name (not another actor in its memory)
    char nm[48];
    return a && coop_actor_live(a) && !strcmp(coop_actor_name(a, nm, sizeof nm), name);
}
// ---- A Fuse, read from its source ("A fused object", below) ----------------------------------------------------------
// The game keeps a Fuse in the source's own attachment component, C = [comps+0x120], which every object that can be
// fused has [read, Ghidra and the code of 1.4.3, 2026-11-29]: C+0x420 is 0 loose, 2 asked for (main+0x1b240fc, from the
// Link's press), 3 being attached (main+0x1b22a7c), 4 attached (main+0x4fd1bc), 6 let go of; C+0x320 is the link of who
// asks or holds it, C+0x2f0 the link of the item it is on. The source itself is the attachment, at the item's place from
// then on; or, when its parameters name a replacement, it is killed in the same update (death kind 7, PickedUp). The
// weapon is not made again, so nothing is seen at the weapon create. C's update runs in the source's own calc
// (main+0x473ac0), so a copy whose calc is skipped (copy_place) stays in state 2.
// An arrow's material is on an arrow, not on gear (the arrow code's): only an item named Weapon_ counts here.
uint64_t coop_att_comp(uint64_t a) { uint64_t cs = coop_actor_comps(a); return cs ? coop_rd_ptr(cs + 0x120) : 0; }
int coop_att_on_item(uint64_t a) {   // (what it is on is a weapon, bow or shield)
    uint64_t cmp = coop_att_comp(a), w = cmp ? coop_link_actor(cmp + 0x2f0) : 0;
    char nm[48];
    return w && !strncmp(coop_actor_name(w, nm, sizeof nm), "Weapon_", 7);
}
int coop_att_state(uint64_t a) {
    uint64_t cmp = coop_att_comp(a);
    int32_t st = 0;
    return cmp && coop_rd(cmp + 0x420, &st, 4) ? st : 0;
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
uint64_t coop_link_lifts(void) {   // what this Link's hands lift or hold, 0 none
    uint64_t me = coop_player_actor(), comps = coop_actor_comps(me), lifter = comps ? coop_rd_ptr(comps + 0x308) : 0;
    int32_t ph = 0;
    if (!lifter || !coop_rd(lifter + 0x98, &ph, 4) || ph < 2 || ph > 3) return 0;
    return coop_link_actor(lifter + 0xd0);
}

// A physics body's motion type: 0 static, 1 keyframed, 2 dynamic, as main+0xae4300 reads it (a type change asked and
// not yet run counts); -1: no body.
int coop_body_type(uint64_t body) {
    if (!body) return -1;
    uint64_t flags = coop_rd_ptr(body + 0x68), req = coop_rd_ptr(body + 0x60);
    uint32_t rq = 0, rt = 0;
    if (req && coop_rd(req + 0xd4, &rq, 4) && (rq & 4) && coop_rd(req + 0x80, &rt, 4)) return rt > 2 ? 2 : (int)rt;
    return flags & 0x40 ? 0 : flags & 0x80 ? 1 : 2;
}
