// Co-op: what enemies hold, as a set the object mirror asks: an actor an enemy holds, or fused to what it holds, belongs to that enemy and is no loose object.

#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "coop_math.h"
#include "cfg.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "coop_animal.h"
#include "coop_check.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_dragon.h"
#include "coop_enemy_act.h"
#include "coop_enemy_act_test.h"
#include "coop_enemy_arm.h"
#include "coop_enemy_carry.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_view.h"
#include "coop_enemy_flock.h"
#include "coop_enemy_fx.h"
#include "coop_roll.h"
#include "coop_enemy_hit.h"
#include "coop_enemy_hitfx.h"
#include "coop_enemy_loot.h"
#include "coop_enemy_mode.h"
#include "coop_enemy_physfx.h"
#include "coop_enemy_pose.h"
#include "coop_enemy_rel.h"
#include "coop_enemy_seq.h"
#include "coop_enemy_shot.h"
#include "coop_enemy_swarm.h"
#include "coop_enemy_zstuck.h"
#include "coop_ent.h"
#include "coop_game.h"
#include "coop_korok.h"
#include "coop_life.h"
#include "coop_mount.h"
#include "coop_notices.h"
#include "coop_players.h"
#include "coop_sage.h"
#include "coop_switch.h"
#include "coop_world.h"
#include "coop_enemy_held.h"

// ---- What enemies hold ---------------------------------------------------------------------------------------------------
// Every actor an enemy of a listed kind holds here, and what is fused to it (a held weapon's attachment: the link at
// +0xb0 of the weapon's component [[w+0x228]+0x208]), as a set the object mirror asks (coop_objects.c prop_fn): such an
// actor belongs to its enemy and is no loose object. A Fire Wizzrobe's rod carries a ruby (Item_Ore_B) fused to it; the
// mirror sent the ruby as an object of its own, and the other game showed a second gem floating beside the copy's rod
// that did not vanish when the Wizzrobe did (a play session, 2026-11-16). Rebuilt by phase 0 four times a second.
#define HELD_N 1024
static _Atomic uint64_t held_set[2][HELD_N], held_by[2][HELD_N];   // the held actor, and the enemy that holds it
static _Atomic int held_cur;
// Writers come from the co-op tick (en_held_rebuild) and from AI threads (en_held_add for a shot or a construct's blocks,
// held_keep_one): two putting into one free slot at once could pair one's actor with the other's holder. So every put,
// the table's clearing and the block keep below are taken under held_mx; readers take none (a put stores its holder
// before its actor).
static PlatMutex held_mx = PLAT_MUTEX_INIT;
static void held_put_nl(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t a, uint64_t holder) {
    for (uint32_t h = (uint32_t)((a >> 4) * 2654435761u) % HELD_N, k = 0; k < 32; k++, h = (h + 1) % HELD_N) {
        uint64_t v = atomic_load_explicit(&t[h], memory_order_relaxed);
        if (v == a) return;
        if (!v) { atomic_store_explicit(&by[h], holder, memory_order_relaxed); atomic_store_explicit(&t[h], a, memory_order_release); return; }
    }
}
static void held_put(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t a, uint64_t holder) {
    plat_mutex_lock(&held_mx);
    held_put_nl(t, by, a, holder);
    plat_mutex_unlock(&held_mx);
}
// An actor known this moment to be an enemy's (a projectile a copy is about to shoot): into the set now, not at the
// next rebuild a quarter of a second on. (Both tables: a rebuild in between keeps it.)
void en_held_add(uint64_t actor, uint64_t holder) {
    if (actor < 0x10000) return;
    plat_mutex_lock(&held_mx);
    held_put_nl(held_set[0], held_by[0], actor, holder), held_put_nl(held_set[1], held_by[1], actor, holder);
    plat_mutex_unlock(&held_mx);
}
// A Flux Construct's blocks are its own: its holder slots CoreBlock and Block (main+0x1c34fc4 asks the block-master
// component [comps+0x528] (main+0x1952f98) for them by main+0x4fc4d8, a tree from component+0x28 laid out as an
// ActorHolder's: node +0 and +8 its sides, +0x18 its key, +0x28 the count, +0x30 the entries) [read]. An entry of the
// holder entry class (vtable main+0x366bb40) names its actor by the link at entry+0x28, which its own test (vtable
// +0x30, main+0x1967668 -> main+0x1b2f20) reads as an actor link [read]; an entry of another class is left out. In the
// held set the contact rules take a block for its construct's: a copy's block on this game's Link is the copy's blow
// (its outcome told to its owner, coop_enemy_hit.c coop_enemy_outcome), and on a placed breakable it is taken out
// (coop_contact.c, "A copy's blow on a placed world object"), as a copy's shot is. Whether a launched block stays in its
// slot until it goes is not read, so each block a shot is about to launch is also kept 3 s (en_held_keep_blocks), by
// its address and its id (actor+0x10, as coop_enemy_in_hand reads it): an address freed and reused for another actor
// within the 3 s is not taken for the construct's.
static void held_blocks(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t a, void (*each)(uint64_t block, uint64_t holder)) {
    uint64_t bm = coop_rd_ptr(coop_actor_comps(a) + 0x528), root = bm ? coop_rd_ptr(bm + 0x28) : 0, stack[32];
    int sp = 0, visited = 0;
    if (root) stack[sp++] = root;
    while (sp && visited++ < 32) {
        uint64_t n = stack[--sp], l = coop_rd_ptr(n), r = coop_rd_ptr(n + 8), kp = coop_rd_ptr(n + 0x18), arr = coop_rd_ptr(n + 0x30);
        if (l && sp < 32) stack[sp++] = l;
        if (r && sp < 32) stack[sp++] = r;
        char kn[12] = "";
        uint32_t cnt = 0;
        if (!kp || !coop_rd(kp, kn, sizeof kn - 1) || (strcmp(kn, "Block") && strcmp(kn, "CoreBlock")) || !arr || !coop_rd(n + 0x28, &cnt, 4) || cnt > 64) continue;
        for (uint32_t i = 0; i < cnt; i++) {
            uint64_t e = coop_rd_ptr(arr + 8ull * i), ref = e ? coop_rd_ptr(e + 0x30) : 0, blk = 0;
            uint32_t id = ~0u, rid = 0;
            if (!e || coop_rd_ptr(e) != MOD_MAIN_BASE + 0x366bb40 || !ref || !coop_rd(e + 0x38, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) continue;
            if (!(blk = coop_rd_ptr(ref + 0x40)) || blk == a || !coop_actor_live(blk)) continue;
            if (t) held_put(t, by, blk, a);
            if (each) each(blk, a);
        }
    }
}
#define HKEEP_N 64
static struct { uint64_t actor, holder; uint32_t gen, frame; } hkeep[HKEEP_N];   // (under held_mx)
static uint32_t hkeep_w;
static void held_keep_one(uint64_t blk, uint64_t holder) {
    uint32_t gen = 0;
    if (!coop_rd(blk + 0x10, &gen, 4)) return;
    plat_mutex_lock(&held_mx);
    int i = 0;
    while (i < HKEEP_N && !(hkeep[i].actor == blk && hkeep[i].gen == gen)) i++;
    if (i == HKEEP_N) i = (int)(hkeep_w++ % HKEEP_N);
    hkeep[i].actor = blk, hkeep[i].gen = gen, hkeep[i].holder = holder, hkeep[i].frame = coop_sess_frame_no();
    held_put_nl(held_set[0], held_by[0], blk, holder), held_put_nl(held_set[1], held_by[1], blk, holder);
    plat_mutex_unlock(&held_mx);
}
// (coop_enemy_shot.c "A Flux Construct's block shots": before a shot runs, on the owner and on the copy) every block of
// the construct is held now and kept 3 s, flying or not
void en_held_keep_blocks(uint64_t construct) { held_blocks(NULL, NULL, construct, held_keep_one); }
// The construct whose block an actor is (0: none): a block kept since a shot (the same address and id) or one in a slot
// of the construct the held set names for it. Only a block, not anything an enemy holds: coop_contact.c asks this for a
// contact's attacker, and an enemy's slot can keep naming a weapon this game's Link has since taken up.
static __thread uint64_t tl_blk_want;
static __thread int tl_blk_found;
static void held_block_is(uint64_t blk, uint64_t holder) { (void)holder; if (blk == tl_blk_want) tl_blk_found = 1; }
uint64_t coop_enemy_block_holder(uint64_t actor) {
    if (actor < 0x10000) return 0;
    uint64_t h = coop_enemy_holder(actor);
    if (h < 0x10000) return 0;
    uint32_t gen = 0;
    int kept = 0;
    if (coop_rd(actor + 0x10, &gen, 4)) {
        plat_mutex_lock(&held_mx);
        for (int i = 0; i < HKEEP_N && !kept; i++) kept = hkeep[i].actor == actor && hkeep[i].gen == gen && hkeep[i].holder == h && coop_sess_frame_no() - hkeep[i].frame < 180;
        plat_mutex_unlock(&held_mx);
    }
    if (kept) return h;
    tl_blk_want = actor, tl_blk_found = 0;
    held_blocks(NULL, NULL, h, held_block_is);
    return tl_blk_found ? h : 0;
}
// The enemy that holds an actor, or holds what it is fused to (0: none).
uint64_t coop_enemy_holder(uint64_t actor) {
    if (actor < 0x10000) return 0;
    int cur = atomic_load_explicit(&held_cur, memory_order_acquire);
    for (uint32_t h = (uint32_t)((actor >> 4) * 2654435761u) % HELD_N, k = 0; k < 32; k++, h = (h + 1) % HELD_N) {
        uint64_t v = atomic_load_explicit(&held_set[cur][h], memory_order_relaxed);
        if (v == actor) return atomic_load_explicit(&held_by[cur][h], memory_order_relaxed);
        if (!v) return 0;
    }
    return 0;
}
// Whether an actor is in an enemy's hand: in one of the equipment user's slots ([comps+0x230], the link at +0x20 +
// slot * 0x18 + 8) of the enemy that holds it or of the given enemy, or fused to what is in one, read as en_held_rebuild
// reads them. The held set (coop_enemy_holder) also has the projectiles an enemy's Shooter keeps ready, which are in
// no slot: an arrow a Bokoblin shot has its holder, and is not in its hand. The given enemy is asked as well because
// the held set is rebuilt four times a second, and a weapon just taken up may not be in it yet.
int coop_enemy_in_hand(uint64_t actor, uint64_t enemy) {
    if (actor < 0x10000) return 0;
    uint64_t who[2] = {coop_enemy_holder(actor), enemy};
    for (int i = 0; i < 2; i++) {
        uint64_t eu = who[i] > 1 ? coop_rd_ptr(coop_actor_comps(who[i]) + 0x230) : 0;
        // (a slot's link counts only while its id is its actor's, as en_equip_held reads it: after a let-go the copy's slot
        // link still named the dropped sword under another id, and that sword lying on the ground was taken for one in a
        // hand, build/survey-droppick3: "in another hand here", and a second made by name; the fused part's link likewise)
        for (int s = 0; eu && s < EN_EQ_N; s++) {
            uint64_t w = en_equip_held(eu, s);
            if (!w) continue;
            if (w == actor) return 1;
            uint64_t wc = coop_rd_ptr(coop_actor_comps(w) + 0x208), aref = wc ? coop_rd_ptr(wc + 0xb0 + 8) : 0;
            uint32_t lid = 0, aid = 0;
            if (aref && coop_rd_ptr(aref + 0x40) == actor && coop_rd(wc + 0xb0 + 0x10, &lid, 4) && coop_rd(actor + 0x10, &aid, 4) && lid == aid) return 1;
        }
    }
    return 0;
}
int coop_enemy_holds(uint64_t actor) {
    if (actor < 0x10000) return 0;
    _Atomic uint64_t *t = held_set[atomic_load_explicit(&held_cur, memory_order_acquire)];
    for (uint32_t h = (uint32_t)((actor >> 4) * 2654435761u) % HELD_N, k = 0; k < 32; k++, h = (h + 1) % HELD_N) {
        uint64_t v = atomic_load_explicit(&t[h], memory_order_relaxed);
        if (v == actor) return 1;
        if (!v) return 0;
    }
    return 0;
}
// Whether an enemy of a listed kind that this game has had for under 3 s stands within m of p: what is made beside it
// then is most likely its equipment on the way into its hand (the object mirror waits for it; coop_objects.c prop_fn).
// The young enemies' places are gathered once a frame (per thread), not walked for each object asked: coop_players.c
// prop_fn asks for every object it scans, and the walk of every cell was the co-op code's top function in the camp's
// profile (build/perf-camp6, about 0.1 ms a frame).
int coop_enemy_young_near(const float p[3], float m) {
    uint32_t frame = coop_sess_frame_no();
    static __thread uint32_t at_frame = UINT32_MAX;
    static __thread float young[32][3];
    static __thread int n_young;
    if (at_frame != frame) {
        at_frame = frame, n_young = 0;
        for (int i = 0; i < EN_MAP_N && n_young < 32; i++) {
            uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
            if (a > 1 && frame - en_map[i].born_frame <= 180 && coop_rd(a + COOP_ACTOR_POS, young[n_young], 12)) n_young++;
        }
    }
    for (int k = 0; k < n_young; k++) {
        const float *q = young[k];
        if ((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]) < m * m) return 1;
    }
    return 0;
}
// (test) Whether the actor name nm matches the n characters at pat, one entry of a '|'-separated list: its prefix, or,
// with a '$' as its last character, that exact name. The tests' lists took prefixes only, and "Enemy_Golem" took a
// placed Enemy_Golem_Fort_A as well as the setup's Talus (build/beh-night-golem-arm-throw): survey.ps1 now names the
// setup's toured enemy exactly
int coop_test_name_match(const char *nm, const char *pat, size_t n) {
    if (!n) return 0;
    if (pat[n - 1] == '$') return strlen(nm) == n - 1 && !strncmp(nm, pat, n - 1);
    return !strncmp(nm, pat, n);
}
// (test, TOTK_COOP_TEST_STRIKE, coop_notices.c) The live enemy this game has an actor of, of a listed kind, its name
// beginning with one of the '|'-separated prefixes (or equal to one ending in '$'), standing no more than max_up above p, nearest p horizontally within
// max_m, with life left: its actor, and its place in out; 0 none. *above (when given) is set when one nearer stood
// higher than that, and holds how far above the nearest such one stood.
uint64_t coop_enemy_nearest_named(const float p[3], const char *prefixes, float max_m, float max_up, float out[3], float *above) {
    if (!prefixes || !*prefixes) return 0;
    uint64_t best = 0;
    float bd = max_m * max_m, high_d = max_m * max_m;
    if (above) *above = 0;
    for (int i = 0; i < EN_MAP_N; i++) {
        uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
        float q[3];
        char nm[48];
        if (a <= 1 || !coop_actor_live(a) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) continue;
        float d = (q[0] - p[0]) * (q[0] - p[0]) + (q[2] - p[2]) * (q[2] - p[2]);
        if (d >= bd || en_hp_of(a) <= 0) continue;
        int high = q[1] - p[1] > max_up;
        if (high && d >= high_d) continue;
        coop_actor_name(a, nm, sizeof nm);
        int ok = 0;
        for (const char *s = prefixes; *s && !ok;) {
            const char *e = strchr(s, '|');
            size_t n = e ? (size_t)(e - s) : strlen(s);
            ok = coop_test_name_match(nm, s, n);
            s = e ? e + 1 : s + n;
        }
        if (!ok) continue;
        {   // (TOTK_COOP_TEST_STRIKE_AWAKE=1: not one whose slot 0 plays a Sleep or Hide clip. A buried Pebblit can be
            // neither struck nor lifted: in the lift pass over the test link every put chose one in SleepForward_A, and
            // no press of the 18 started a lift, build/lift-pass/net. =2: only one whose slot 0 plays Lifted, a
            // Pebblit held or just put down by the other player: the tester's case, PLAN.md "A Link's lift of a copy
            // enemy")
            static int awake = -1;
            if (awake < 0) { const char *v = cfg_get("TOTK_COOP_TEST_STRIKE_AWAKE"); awake = v && (*v == '1' || *v == '2') ? *v - '0' : 0; }
            char cmd[EN_SLOT_N][40];
            float clk[EN_SLOT_N];
            int read = awake && en_read_anim(a, cmd, clk);
            if (awake == 1 && read && (!strncmp(cmd[0], "Sleep", 5) || !strncmp(cmd[0], "Hide", 4))) continue;
            if (awake == 2 && !(read && !strcmp(cmd[0], "Lifted"))) continue;
        }
        if (high) {   // (too high to reach: noted, and the next nearest one is looked for)
            high_d = d;
            if (above) *above = q[1] - p[1];
            continue;
        }
        best = a, bd = d, memcpy(out, q, 12);
    }
    if (above && best && high_d >= bd) *above = 0;   // (said only when a higher one was nearer than the one found)
    return best;
}
// Every live enemy actor this game has of a listed kind whose name begins with prefix (for coop_players.c, the objects
// fixed to an enemy): up to max, their count.
int coop_enemy_list_named(const char *prefix, uint64_t *out, int max) {
    int n = 0;
    size_t pl = prefix ? strlen(prefix) : 0;
    if (!pl) return 0;
    for (int i = 0; i < EN_MAP_N && n < max; i++) {
        uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
        char nm[48];
        if (a <= 1 || !coop_actor_live(a)) continue;
        if (!strncmp(coop_actor_name(a, nm, sizeof nm), prefix, pl)) out[n++] = a;
    }
    return n;
}
// The projectiles an actor's Shooter component keeps ready ([comps+0x448]: slots of 0x38 at +0x20, count +0x2c, each
// with a count at +8 and records of 0xf8 at +0x10; a record's projectile is the link at +0x20) belong to the enemy
// that actor is or is held by: a flame from a rod's ruby has no link back to anyone in a copy's game.
// So do the projectiles of such a projectile's own Shooter, one level down, whatever its target, which makes them the
// owner's alone (coop_enemy_shot.c "A projectile's own shots"); never under a record's projectile that is an enemy of its own (a
// Stalnox's bone), whose Shooter is its own. The King Gleeok's huge beams keep their Drake_Icicles and Drake_Lightnings so, and
// each game's beam then makes its own. Held, they are not taken by the object sync (coop_enemy_holds): before, window
// 1's lightnings were sent as made objects, and with window 2's beam making its own, window 2 would show both and send
// its own back. A beam with no such target here leaves its shots to the object sync, as before.
                                     // held whatever its target ("A projectile's own shots")
static void held_shooter_at(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t of, uint64_t holder, int depth);
static void held_shooter(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t of, uint64_t holder) { held_shooter_at(t, by, of, holder, 0); }
static void held_shooter_at(_Atomic uint64_t *t, _Atomic uint64_t *by, uint64_t of, uint64_t holder, int depth) {
    uint64_t s = coop_rd_ptr(coop_actor_comps(of) + 0x448), tab = s ? coop_rd_ptr(s + 0x20) : 0;
    int32_t n = 0;
    if (!tab || !coop_rd(s + 0x2c, &n, 4) || n <= 0 || n > 32) return;
    for (int i = 0; i < n; i++) {
        uint64_t arr = coop_rd_ptr(tab + (uint64_t)i * 0x38 + 0x10);
        int32_t cnt = 0;
        if (!arr || !coop_rd(tab + (uint64_t)i * 0x38 + 8, &cnt, 4) || cnt <= 0 || cnt > 32) continue;
        for (int k = 0; k < cnt; k++) {
            uint64_t ref = coop_rd_ptr(arr + (uint64_t)k * 0xf8 + 0x28), proj = ref ? coop_rd_ptr(ref + 0x40) : 0;
            if (proj > 0x10000) held_put(t, by, proj, holder);
            if (proj > 0x10000 && !depth && !en_cell_of(proj)) held_shooter_at(t, by, proj, holder, 1);
        }
    }
}
static void test_flame(uint64_t a, void *arg) {   // (test) every live FireRodLv1Fire is asked about
    char nm[40] = "";
    (void)arg;
    if (!strcmp(coop_actor_name(a, nm, sizeof nm), "FireRodLv1Fire")) coop_enemy_shot_mirror(a);
}
void en_held_rebuild(void) {
    if (cfg_get("TOTK_COOP_EN_TEST_GMC")) coop_actors_live(test_flame, NULL);
    int to = !atomic_load(&held_cur);
    _Atomic uint64_t *t = held_set[to], *by = held_by[to];
    static int said;
    plat_mutex_lock(&held_mx);
    for (int i = 0; i < HELD_N; i++) atomic_store_explicit(&t[i], 0, memory_order_relaxed);
    plat_mutex_unlock(&held_mx);
    // What a Link holds is that Link's, whatever an enemy's slot still names: an enemy's slot can name the weapon it
    // dropped after a player took it up (the tester's play of 2026-11-22: player 1's Weapon_Sword_070 was held here as an
    // enemy's, and coop_contact.c took every sword blow of player 1's on a copy out as that enemy's). This game's Link and
    // the stand-ins, slots 0 to 2 (coop_players.c coop_link_held).
    uint64_t lh[3 * (1 + COOP_MAX_PLAYERS)];
    int nlh = 0;
    {
        uint64_t co[COOP_MAX_PLAYERS], me = coop_player_actor();
        int ids[COOP_MAX_PLAYERS], nco = coop_player_actors(co, ids, COOP_MAX_PLAYERS);
        for (int j = -1; j < nco; j++) {
            uint64_t L = j < 0 ? me : co[j];
            for (int k = 0; L && k < 3; k++) { uint64_t h = coop_link_held(L, k); if (h) lh[nlh++] = h; }
        }
    }
    for (int i = 0; i < EN_MAP_N; i++) {
        uint64_t a = atomic_load(&en_map[i].actor), eu;
        if (a > 1) {   // (test) an enemy whose name starts with TOTK_COOP_EN_TEST_GMC: its equipment user's first slot links, once
            static uint64_t did;
            const char *want = cfg_get("TOTK_COOP_EN_TEST_GMC");
            char nm[48] = "";
            if (want && did != a && !strncmp(coop_actor_name(a, nm, sizeof nm), want, strlen(want))) {
                uint64_t e0 = coop_rd_ptr(coop_actor_comps(a) + 0x230), w[9] = {0};
                did = a;
                if (e0) coop_rd(e0 + 0x20, w, sizeof w);
                rt_log("coop: en: equip: %s equipment user %llx; +0x20: %llx %llx %llx | %llx %llx %llx | %llx %llx %llx", nm, (unsigned long long)e0, (unsigned long long)w[0], (unsigned long long)w[1], (unsigned long long)w[2],
                       (unsigned long long)w[3], (unsigned long long)w[4], (unsigned long long)w[5], (unsigned long long)w[6], (unsigned long long)w[7], (unsigned long long)w[8]);
            }
        }
        if (a > 1) held_shooter(t, by, a, a);
        if (a > 1) held_blocks(t, by, a, NULL);   // (a Flux Construct's blocks: above)
        if (a <= 1 || !(eu = coop_rd_ptr(coop_actor_comps(a) + 0x230))) continue;
        // (test, TOTK_COOP_EN_TEST_HELD=1: every copy's slots name this game's Link's slot-0 weapon too, as an enemy's
        // slot named the weapon a player took up after it dropped it, the tester's play of 2026-11-22; =2 the same, put
        // in the table past the Link test above, so coop_contact.c's own test is the only one left: tools/coop/held_test.ps1)
        static int th = -1;
        if (th < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_HELD"); th = v && (*v == '1' || *v == '2') ? *v - '0' : 0; }
        int tslot = th && atomic_load_explicit(&en_map[i].state, memory_order_relaxed) == EM_COPY;
        for (int s = 0; s < EN_EQ_N + tslot; s++) {
            uint64_t ref = s < EN_EQ_N ? coop_rd_ptr(eu + 0x20 + (uint64_t)s * 0x18 + 8) : 0, w = s < EN_EQ_N ? (ref ? coop_rd_ptr(ref + 0x40) : 0) : coop_link_held(coop_player_actor(), 0);
            // (a live actor; the link's id word is not compared: a Wizzrobe's rod did not pass that test and its ruby was
            // then nobody's)
            if (!w || !coop_actor_live(w)) continue;
            // (but still the slot's own thing: the link's id word is the actor's generation, or the actor has an
            // equipment component ([comps+0x208], which every held thing seen has: the grass, the rod). A link left on a
            // reused record named another actor made there: in build/survey-grass1 an Octorok's slot 7, after its grass
            // went, named an Animal_Heron_A made 60 m off at that moment, with no component; read as held, it went into
            // the held table and the contact rules as the Octorok's)
            if (s < EN_EQ_N) {
                uint32_t lid = 0, wg = 0;
                int same = coop_rd(eu + 0x20 + (uint64_t)s * 0x18 + 0x10, &lid, 4) && coop_rd(w + 0x10, &wg, 4) && lid == wg;
                if (!same && !coop_rd_ptr(coop_actor_comps(w) + 0x208)) {
                    static _Atomic uint32_t n_stale;
                    uint32_t k0 = atomic_fetch_add(&n_stale, 1);
                    char en[48], wn[40];
                    if (k0 < 20 || !((k0 + 1) % 100))
                        rt_log("coop: en: equip: %s slot %d names %s (%llx), not its own (another generation, no equipment component): left out (%u so far)",
                               coop_actor_name(a, en, sizeof en), s, coop_actor_name(w, wn, sizeof wn), (unsigned long long)w, k0 + 1);
                    continue;
                }
            }
            int lk = 0;
            for (int j = 0; j < nlh && !lk && !(s == EN_EQ_N && th == 2); j++) lk = lh[j] == w;
            if (lk) {
                static _Atomic int said_lk;
                char en[48], wn[40];
                if (atomic_fetch_add(&said_lk, 1) < 20) rt_log("coop: en: equip: %s slot %d still names %s (%llx), which a Link holds: not the enemy's", coop_actor_name(a, en, sizeof en), s, coop_actor_name(w, wn, sizeof wn), (unsigned long long)w);
                continue;
            }
            held_put(t, by, w, a);
            held_shooter(t, by, w, a);
            if (coop_debug()) {   // (record, TOTK_COOP_DEBUG=1) each held actor once: what it is and what its attachment link reads
                static uint64_t seen[64];
                static int nseen;
                int was = 0;
                for (int k = 0; k < nseen; k++) was |= seen[k] == w;
                if (!was && nseen < 64) {
                    uint64_t wc0 = coop_rd_ptr(coop_actor_comps(w) + 0x208);
                    char wn[40] = "", en[48] = "";
                    seen[nseen++] = w;
                    rt_log("coop: en: equip: %s slot %d holds %s (%llx); its component +0x208 is %llx, link at +0xb0: %llx %llx %llx", coop_actor_name(a, en, sizeof en), s, coop_actor_name(w, wn, sizeof wn),
                           (unsigned long long)w, (unsigned long long)wc0, (unsigned long long)(wc0 ? coop_rd_ptr(wc0 + 0xb0) : 0), (unsigned long long)(wc0 ? coop_rd_ptr(wc0 + 0xb8) : 0), (unsigned long long)(wc0 ? coop_rd_ptr(wc0 + 0xc0) : 0));
                }
            }
            uint64_t wc = coop_rd_ptr(coop_actor_comps(w) + 0x208), aref = wc ? coop_rd_ptr(wc + 0xb0 + 8) : 0, att = aref ? coop_rd_ptr(aref + 0x40) : 0;
            if (coop_debug()) {   // (record) each weapon's attachment once: the actor the link gives, its name and state
                static uint64_t seen[64];
                static int nseen;
                int was = 0;
                for (int k = 0; k < nseen; k++) was |= seen[k] == w;
                if (!was && nseen < 64) {
                    char an[40] = "", wn[40] = "";
                    int32_t st = -1;
                    seen[nseen++] = w;
                    if (att) coop_rd(att + COOP_ACTOR_STATE, &st, 4);
                    rt_log("coop: en: equip: %s (%llx): its attachment link gives %llx %s, state %d", coop_actor_name(w, wn, sizeof wn), (unsigned long long)w, (unsigned long long)att, att ? coop_actor_name(att, an, sizeof an) : "-", (int)st);
                }
            }
            if (!att || !coop_actor_live(att)) continue;
            held_put(t, by, att, a);
            held_shooter(t, by, att, a);
            if (said < 6) {
                char wn[40] = "", an[40] = "", en[48] = "";
                said++;
                rt_log("coop: en: equip: %s holds %s with %s fused to it: both are its own, not loose objects", coop_actor_name(a, en, sizeof en), coop_actor_name(w, wn, sizeof wn), coop_actor_name(att, an, sizeof an));
            }
        }
    }
    plat_mutex_lock(&held_mx);
    for (int i = 0; i < HKEEP_N; i++) {   // (the blocks a shot launched lately, while still the same actor: en_held_keep_blocks)
        if (hkeep[i].actor && coop_sess_frame_no() - hkeep[i].frame < 180 && coop_actor_gen_is(hkeep[i].actor, hkeep[i].gen))
            held_put_nl(t, by, hkeep[i].actor, hkeep[i].holder);
    }
    plat_mutex_unlock(&held_mx);
    atomic_store_explicit(&held_cur, to, memory_order_release);
}

