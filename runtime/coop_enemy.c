// Co-op: the enemy sync (docs/coop/enemy-sync.md): the table, identity, ownership, messages and the record.
//
// One game runs each enemy (thinks it) and states it; in every other game that has the actor it is a copy that shows
// what is stated and does not think (coop_enemy_copy.c). Ownership is per enemy, by an (epoch, incarnation) pair that
// only rises (en_apply_owner), stated as CLAIM on the one reliable stream everything else of an enemy travels on.
//
// Threads. The net tick (coop_enemy_net, twice a frame, also in a menu and a load) reads the reliable messages and
// changes the table by them, keeps the peers, sends what is owed and ends offers. Phase 0 (coop_enemy_phase0, once a
// frame at GameDataMgr::calc, outside the parallel actor update) looks at this game's actors: binds them to entries,
// claims, offers, takes over. Both hold en_lock. An actor's own update thread (coop_enemy_precalc and the switch's
// hooks) reads only the map cell of its actor, whose fields the hooks need are atomic.
//
// (coop_world.c's older enemy sync leaves the kinds listed in kind_of to this file and goes on for the others.)
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_msg.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

void coop_lock_wait(PlatMutex *m);   // coop_spawn.c

// Whether the spawn sync (coop_spawn_sync.c) announces an enemy of that name made at run time and makes the others'
// one: a kind this sync takes, or a part actor of an enemy (a weak point, a dummy, a bullet), which is made beside its
// body as before. A whole enemy of a kind this sync does not take is each game's own: made in the other game too it
// stood there as a second, unsynced enemy (two baby Froxes, a play session, 2026-11-17).
static int kind_of(const char *nm);
int coop_mount_kind(const char *nm);   // coop_mount.c
int coop_enemy_test_kind(const char *nm);
// A weak point's actor name, whichever case its "p" has. A Talus's ore and Gohma's are WeakPoint
// (Enemy_DungeonBoss_Goron_WeakPoint); a weak point is its boss's part, spawn-synced and keyed by its relation to its
// boss (coop_enemy_rel.c), owned with it (en_part_of), not an enemy of its own. The lower-case form was taken for
// Colgera's Enemy_DungeonBoss_Rito_Weakpoint (_Up, _Down, _Spike); those are sub-models of its model file, not actors:
// no actor pack has the name, and its weak points are Obj_ThinFilmBoard_WeakPoint_*_DungeonBoss_Rito boards its
// WeakPointUser makes at its bones in each game [read: the RomFS index and its pack, docs/coop/boss-fights.md #4]. Kept
// so either spelling is a part.
int coop_weak_point_name(const char *nm) { return nm && (strstr(nm, "WeakPoint") || strstr(nm, "Weakpoint")); }
int coop_enemy_spawn_synced(const char *nm) {
    // (a horse or an animal made at run time: coop_mount.c; or a kind taken in by a
    // name that is no Enemy_ one, the Gloom Hands' MiasmaSwarm and MiasmaTentacle: PLAN.md "The Gloom Hands", gate A)
    if (strncmp(nm, "Enemy_", 6)) return coop_mount_kind(nm) != 0 || coop_enemy_test_kind(nm);
    return kind_of(nm) || coop_weak_point_name(nm) || strstr(nm, "Dummy") || strstr(nm, "Bullet") || strstr(nm, "Tornado") || strstr(nm, "Thorns") || strstr(nm, "SecretStone");
}


PlatMutex en_lock = PLAT_MUTEX_INIT;
En en_tab[EN_N];
EnCell en_map[EN_MAP_N];
_Atomic int en_active, en_world_stands;
int coop_enemy_world_stands(void) { return atomic_load(&en_world_stands) != 0; }

#define SEC 1000000000ull
uint64_t en_now(void) { return plat_now_ns(); }

// ---- Kinds -----------------------------------------------------------------------------------------------------------
// The Bokoblin shape (S 0): one actor with a character controller and the graph units the switch turns away.
static int kind_of(const char *nm);
// A kind whose name is no Enemy_ one (kind_of's 100, the Gloom Hands): coop_world.c's enemy list and the spawn sync take
// it too, whatever its name begins with.
int coop_enemy_test_kind(const char *nm) { return nm && kind_of(nm) == 100; }
static int kind_of(const char *nm) {
    // (the first four are one shape; the others were each tried by spawning one beside a Link with a second game
    // watching, and in a tester's session: made in the other game, followed, no leak.)
    static const char *const pre[] = { "Enemy_Bokoblin", "Enemy_Moriblin", "Enemy_Horablin", "Enemy_Lizalfos", "Enemy_Chuchu", "Enemy_Keese",
                                       "Enemy_Octarock", "Enemy_Wizzrobe", "Enemy_Zonau_Robot", "Enemy_Zonau_Golem", "Enemy_Assassin",
                                       // (2026-11-17, each spawned beside a Link with a second game watching, standing: made in the
                                       // other game, bound, followed with the same command in 98.7 to 100 % of samples, no leak.
                                       // Not fought yet. A baby Frox was 94 % and 25 cm off its pose and is left out.)
                                       "Enemy_LikeLike", "Enemy_Lynel", "Enemy_Treant", "Enemy_Zombie_", "Enemy_Toby",
                                       // (the same test: a Hinox, a Talus with its arms, a Frox, a cave boss: 96.5 to 98.6 %, no leak)
                                       "Enemy_Giant", "Enemy_Golem", "Enemy_Mogurudo", "Enemy_CaveMaster",
                                       // (the same test: a Fire Gleeok 99.8 %, a block construct 99.7 %; and the boss variants of
                                       // families above are no longer left out: a boss Bokoblin 99.7 %, an armoured Lynel 99.7 %,
                                       // a Gibdo boss with its parts 98.8 %)
                                       "Enemy_Drake", "Enemy_Zonau_BlockMaster",
                                       // (2026-11-17, the tester's call after a play session: every whole enemy is taken. These are
                                       // the rest of the census's actors with a brain and a life: the five dungeon bosses with
                                       // their Uncleared and Underground forms, Ganondorf and his Miasma form, Phantom Ganon,
                                       // Kohga's constructs, the Goron mid-boss, the sand worm, the dungeon practice construct,
                                       // the bee swarm; the Keese swarms come by "Enemy_Keese". What each was seen to do: spec B.32.)
                                       "Enemy_DungeonBoss_", "Enemy_Ganondorf", "Enemy_PhantomGanon", "Enemy_Kohga_", "Enemy_MiddleBoss_",
                                       "Enemy_Sandworm", "Enemy_CDungeon_", "Enemy_Bee_Swarm",
                                       // (2026-11-25, the lead: the Demon Dragon of the last fight, which no sync took, so each
                                       // game fought its own. Its parts come by the generic path: its WeakPointUser's four
                                       // Enemy_Dragon_Darkness_WeakPoint and its SecretStone, its Shooter's twelve Bullet_004 and
                                       // its holder's Bullet_006 at Muzzle [read: its pack], keyed by their relation and left out
                                       // above as parts. The exact name: coop_dragon.c takes the other dragons. Not run: the
                                       // fight is reached only at the story's end; docs/coop/boss-fights.md #5)
                                       "Enemy_Dragon_Darkness" };
    // (the Gloom Hands, PLAN.md "The Gloom Hands" step 5: the swarm and its hands, names that are no Enemy_ ones, taken
    // by default since the play build of 2026-11-23, gates A to D and step 3 passed)
    if (!strcmp(nm, "MiasmaSwarm") || !strcmp(nm, "MiasmaTentacle")) return 100;
    // (the story's two Gloom Spawn fights, the Deku Tree's and the last dungeon's, are the same swarm under their own
    // names [read: the pack list, docs/coop/boss-fights.md #3]; matched by "MiasmaSwarm" alone they were each game's own,
    // two bosses and two fights. The swarm's other code takes them by the prefix already (strncmp(e->name,
    // "MiasmaSwarm", 11)). Said once per name, the first time one is taken)
    if (!strcmp(nm, "MiasmaSwarm_DekuTree") || !strcmp(nm, "MiasmaSwarm_LastDungeon")) {
        static _Atomic int said[2];
        int k = nm[12] == 'L';
        if (!atomic_exchange(&said[k], 1)) rt_log("coop: en: kinds: %s, a story Gloom Spawn, taken as one enemy (docs/coop/boss-fights.md #3)", nm);
        return 100;
    }
    // (Not one whole enemy. A baby Frox is no longer left out: its copy plays its owner's command in 91 % of samples,
    // under the bar, but left out it was each game's own, two Froxes where the players saw one: a play session,
    // 2026-11-17.)
    // Not whole enemies, by the census's categories: weak points and secret stones (WeakPoint), dummies
    // (ObjectStaticActive), bullets, tornadoes and thorns (Shootable, ObjectGeneralActive), event starters (System).
    // Nor a Gleeok's three head marks or a Hinox's two leg marks (Enemy_Drake_Attention, Enemy_Giant_Attention, the
    // census's only attention actors): their enemy's ActorHolder holds them ("Head_Attention", MaxActors 3, bound to each
    // head's EyeBall bone; "Leg_Attention", MaxActors 2; the holder their parent), so every game's Gleeok or Hinox,
    // owner or copy, makes its own. Taken, the spawn sync also made the other game's in each game, standing free where
    // they were announced: six head marks in each game (the enemy survey's Drake run, 2026-11-19: its six pos and four
    // rot findings), and the Hinox's leg marks two in one game under one key (its Giant run: dup, pos, unpaired).
    if (coop_weak_point_name(nm) || strstr(nm, "Dummy") || strstr(nm, "Bullet") || strstr(nm, "Tornado") || strstr(nm, "Thorns") ||
        strstr(nm, "EventStarter") || strstr(nm, "SecretStone") || !strcmp(nm, "Enemy_Drake_Attention") ||
        !strcmp(nm, "Enemy_Giant_Attention"))
        return 0;
    for (unsigned i = 0; i < sizeof pre / sizeof *pre; i++)
        if (!strncmp(nm, pre[i], strlen(pre[i]))) {
            if (!strcmp(pre[i], "Enemy_Dragon_Darkness")) {   // (said once, the first time the Demon Dragon is taken)
                static _Atomic int said;
                if (!atomic_exchange(&said, 1)) rt_log("coop: en: kinds: %s, the Demon Dragon, taken as one enemy (docs/coop/boss-fights.md #5)", nm);
            }
            return (int)i + 1;
        }
    return coop_mount_kind(nm);   // horses and land animals (coop_mount.c)
}

// ---- Reads of the game -----------------------------------------------------------------------------------------------
int en_alive(uint64_t a, uint32_t gen) {
    int32_t st = 0;
    uint32_t g = 0;
    return a > 1 && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 && coop_rd(a + 0x10, &g, 4) && g == gen;
}
uint64_t en_hash_of(uint64_t a) {
    uint64_t p = coop_rd_ptr(a + 0x370), h = 0;
    if (!p || !coop_rd(p + 0x88, &h, 8) || h == ~0ull) return 0;
    return h;
}
// An actor's keep range: the radius of the far test main+0x265928 (the actor's virtual +0x2b0, its answer turned into
// delete reason 3), which deletes it once every observer is beyond it (take_far, "A taker beyond the enemy's keep
// range"); -1 not read or not modelled, and the take then goes ahead as before. [read: main+0x265928; research
// zonai\sync-v3\m2\p8\unload-travel README "the range test"] The test takes the actor alone, however it was made: its
// placement record P = [actor+0x370] and R = [[P+0x18]+200], ActorInfo's radius record, for a placed enemy as for an
// area-made animal (ActorInfo.Product.143: Bokoblin_Guard_Junior, Bokoblin_Middle and Moriblin_Middle DisplayRadius
// 150, DeleteRadiusOffset 10, so 160 m; B took the camp Juniors 176 m off in build/beh-e1b-one-hand and its game deleted
// them as far 2 s later). What it reads, in its order:
//   - never far: actor+0x440 bit 21 clear (the test off); bit 29 without bit 26 and without actor+0x5ad bit 2 (kept
//     near); [P+0xd8]+0xba bit 0; DisplayRadius or DeleteRadiusOffset below 0 or NaN. -1 here: refusing a take for an
//     actor its game never deletes as far would leave it with an owner that does not run it.
//   - the base DisplayRadius + DeleteRadiusOffset (R+0xac, R+0xa8), scaled by the actor's scale P+0x70..0x78 by
//     ApplyScaleType (R+0x88: 0/1/2 times the largest axis capped at 100/10/2, 3 and others times the largest, 4 times
//     the length, 5 plus the largest, 6 plus the length, 7 plus x + y, 8 none; [P+0x18]+0xbc bit 1 with P+0x9c bits
//     1..3 at 0 or 1 adds the largest or the length instead);
//   - plus P+0x10 when it is above 0 (NaN 0; a negative one is left out, which only widens the range), plus 50 m
//     when P+0x9c bit 15 (70 for one placement hash), and at least 160 m when [P+0x18]+0xbe bit 0 and actor+0x66b
//     bit 4;
//   - two terms of the world's, read live from V = [[[main+0x395e008]]] (the object whose vtable +0x78 and observer
//     slots V+0x10.., mask V+0xa0, the test reads; three loads, main+0x265968..0x265974): -250 m when P+0x9c bit 4 and
//     the byte V+0xd1 is not 0 (main+0x265ccc..0x265cf0: with V+0xd1 at 0, bit 4 adds nothing), and -1500 m
//     (DAT_7102d01544, bytes 00 80 bb c4) when P+0x14 bit 18 and [V+0xa8]+0xed30 bit 20 (main+0x265cf8, the decompile's
//     plVar24[0x15]). Either makes the range 0 or less: the game then deletes the actor as far at any distance, and the
//     range is not read (a take changes nothing there);
//   - not modelled, so -1: the placement hashes of its table (-2000, 100, 120 or 220 m).
// Observer 0 is measured at that range, the others at 40 m more; [inferred: observer 0 is the one at this game's
// Link, as B's Link at 176 m was beyond the Juniors' 160 and they were deleted]. [inferred: the enemy classes keep this
// test as their virtual +0x2b0; main+0x265928 is its default, called by main+0x2f48a0 and main+0x9550f0 when the slot
// holds it.] Under KEEP_RANGE_MIN m is taken as a read gone wrong (no enemy's radius is that small), -1. Each name's
// range, or why it is not read, is logged once (keep_range_say).
#define KEEP_RANGE_MIN 10.f
#define FAR_WORLD_SLOT 0x395e008   // [[[main+]]] = V (keep_range_of; the actor manager slot, one load further)
static void keep_range_say(uint64_t a, float r, const char *why, float dr, float off, uint32_t ast, const float sc[3], float p10, uint32_t f440, uint16_t p9c, uint32_t p14, uint64_t V) {
    static uint32_t said[128];   // (each name once, with its parts or why it is not read: the proof of the read per kind)
    static _Atomic uint32_t n_said;
    char nm[48];
    coop_actor_name(a, nm, sizeof nm);
    uint32_t h = 2166136261u, n = atomic_load(&n_said);
    for (const char *s = nm; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    h = (h | 3) ^ (why ? 2 : 0);   // (once per name read and once not read: a world term that comes and goes shows both)
    for (uint32_t k = 0; k < n && k < 128; k++) if (said[k] == h) return;
    if (n >= 128) return;
    said[n] = h, atomic_store(&n_said, n + 1);
    if (why)
        rt_log("coop: en: own: %s keep range not read: %s; its take goes ahead as before (actor+0x440 %08x, P+0x9c %04x, P+0x14 %08x)", nm, why, f440, p9c, p14);
    else
        rt_log("coop: en: own: %s keep range %.1f m (DisplayRadius %.1f + DeleteRadiusOffset %.1f, scale type %u, scale %.2f %.2f %.2f, P+0x10 %.1f; actor+0x440 %08x, P+0x9c %04x, P+0x14 %08x)",
               nm, r, dr, off, ast, sc[0], sc[1], sc[2], p10, f440, p9c, p14);
    {   // (V's own words once: its +0xd1, and its observer 0 against this game's Link, the proof that V is the test's)
        static int v_said;
        uint64_t link = coop_player_actor();
        uint8_t d1 = 0;
        uint32_t mask = 0;
        float o0[3] = {0}, lp[3] = {0};
        if (!v_said && V && link && coop_rd(V + 0xd1, &d1, 1) && coop_rd(V + 0xa0, &mask, 4) && coop_rd(V + 0x10, o0, 12) && coop_rd(link + COOP_ACTOR_POS, lp, 12)) {
            v_said = 1;
            rt_log("coop: en: own: the far test's world V %llx: +0xd1 %u, observer mask %08x, observer 0 at %.1f %.1f %.1f, this game's Link at %.1f %.1f %.1f",
                   (unsigned long long)V, d1, mask, o0[0], o0[1], o0[2], lp[0], lp[1], lp[2]);
        }
    }
}
static float keep_range_of(uint64_t a) {
    uint64_t P = a ? coop_rd_ptr(a + 0x370) : 0, I = P ? coop_rd_ptr(P + 0x18) : 0, R = I ? coop_rd_ptr(I + 200) : 0;
    uint32_t f440 = 0, p14 = 0, ibc = 0, ast = 0;
    uint16_t p9c = 0;
    uint8_t f5ad = 0, f66b = 0, ibe = 0, dba = 0;
    float dr = -1, off = -1, sc[3] = {1, 1, 1}, p10 = 0, r = -1;
    uint64_t hash = 0, d8 = 0, V = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + FAR_WORLD_SLOT))), W = 0;
    uint8_t vd1 = 0;
    uint32_t wfl = 0;
    const char *why = NULL;
    static const uint64_t odd[] = { 0xbdc498f0b697e4fdull, 0x91d23958400ff1b9ull, 0xb3b35910830a7a39ull, 0xd96d392bfe06391full, 0xe13465e8025641b1ull,
                                    0xeed3f3ccb08202abull, 0x084605cd93612695ull, 0x297d1f5578fa3632ull, 0x39d722343a4a5761ull, 0x38948616355060a4ull,
                                    0x3d26c2653580ccd7ull, 0x6df24fd8024a31a9ull, 0x6e921180739f3878ull };
    if (!a || !P || !I) return -1;   // (no actor record to name: nothing to say)
    if (!R) why = "no ActorInfo radius record";
    else if (!coop_rd(a + 0x440, &f440, 4) || !coop_rd(a + 0x5ad, &f5ad, 1) || !coop_rd(a + 0x66b, &f66b, 1) || !coop_rd(P + 0x14, &p14, 4)
             || !coop_rd(P + 0x9c, &p9c, 2) || !coop_rd(P + 0x88, &hash, 8) || !coop_rd(P + 0x70, sc, 12) || !coop_rd(P + 0x10, &p10, 4)
             || !coop_rd(I + 0xbc, &ibc, 4) || !coop_rd(I + 0xbe, &ibe, 1) || !coop_rd(R + 0xac, &dr, 4) || !coop_rd(R + 0xa8, &off, 4)
             || !coop_rd(R + 0x88, &ast, 4))
        why = "a word of it did not read";
    else if (!(f440 >> 21 & 1)) why = "its far test is off (actor+0x440 bit 21 clear)";
    else if ((f440 >> 29 & 1) && !(f440 >> 26 & 1) && !(f5ad >> 2 & 1)) why = "it is kept near (actor+0x440 bit 29)";
    else if ((d8 = coop_rd_ptr(P + 0xd8)) && coop_rd(d8 + 0xba, &dba, 1) && (dba & 1)) why = "it is kept near ([P+0xd8]+0xba bit 0)";
    else if (!(dr >= 0) || !(off >= 0)) why = "DisplayRadius or DeleteRadiusOffset below 0 or NaN (never far)";
    else if ((p9c >> 4 & 1) && (!V || !coop_rd(V + 0xd1, &vd1, 1))) why = "P+0x9c bit 4 and the world V not read";
    else if ((p9c >> 4 & 1) && vd1) why = "P+0x9c bit 4 with V+0xd1 set (the world's -250 m: deleted as far at any distance)";
    else if ((p14 >> 18 & 1) && (!V || !coop_rd(V + 0xa8, &W, 8) || (W && !coop_rd(W + 0xed30, &wfl, 4)))) why = "P+0x14 bit 18 and the world V not read";
    else if ((p14 >> 18 & 1) && W && (wfl >> 20 & 1)) why = "P+0x14 bit 18 with [V+0xa8]+0xed30 bit 20 (the world's -1500 m: deleted as far at any distance)";
    else {
        for (size_t k = 0; k < sizeof odd / sizeof *odd; k++) if (hash == odd[k]) why = "its placement is in the far test's own table (not modelled)";
    }
    if (!why) {
        float big = fmaxf(sc[0], fmaxf(sc[1], sc[2])), len = sqrtf(sc[0] * sc[0] + sc[1] * sc[1] + sc[2] * sc[2]);
        int t9c = p9c >> 1 & 7;
        r = dr + off;
        if ((ibc >> 1 & 1) && t9c <= 1) r += t9c ? len : big;
        else switch (ast) {
            case 0: r *= fminf(big, 100); break;
            case 1: r *= fminf(big, 10); break;
            case 2: r *= fminf(big, 2); break;
            case 4: r *= len; break;
            case 5: r += big; break;
            case 6: r += len; break;
            case 7: r += sc[0] + sc[1]; break;
            case 8: break;
            default: r *= big; break;
        }
        if (isfinite(p10) && p10 > 0) r += p10;
        if (p9c >> 15 & 1) r += hash == 0x37ecab662853c6c8ull ? 70 : 50;
        if ((ibe & 1) && (f66b >> 4 & 1) && r < 160) r = 160;
        if (!isfinite(r) || r < KEEP_RANGE_MIN) why = "below the floor of 10 m (a read gone wrong)";
    }
    keep_range_say(a, r, why, dr, off, ast, sc, p10, f440, p9c, p14, V);
    return why ? -1 : r;
}
// The far gate of the actor's calc (S 4.1): closed, the game does not run its graphs.
int en_gate_open(uint64_t a) {
    uint64_t comps = en_comps(a), bsa = en_bsa(a);
    if (!bsa) return 1;
    uint8_t b = 0;
    if (coop_rd(bsa + 0x26ad, &b, 1) && (b & 0x20)) return 1;
    uint64_t A = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(bsa + 0x25f0) + 0x18) + 0x150), X = A ? coop_rd_ptr(A + 0x38) : 0;
    if (!A || !X) return 1;
    if (!coop_rd(A + 0x41, &b, 1) || !(b & 1)) return 1;
    if (!coop_rd(X + 0x2d2, &b, 1) || !(b & 1)) return 1;
    float r = 0, d2 = 0;
    if (!coop_rd(X + 0x264, &r, 4) || r < 0) return 1;
    uint64_t lod = coop_rd_ptr(comps + 0xb0);
    if (!lod || !coop_rd(lod + 0x84, &d2, 4)) return 1;
    return d2 <= r * r;
}
int32_t en_hp_of(uint64_t a) {
    uint64_t l = coop_rd_ptr(en_comps(a) + 0x2f8), h = l ? coop_rd_ptr(l + 0x1830) : 0;
    int32_t hp = -1;
    if (h) coop_rd(h + 8, &hp, 4);
    return hp;
}
void en_quat_of_rot(const float r[9], float q[4]) {   // rows r[0..2], r[3..5], r[6..8]; q = x, y, z, w
    float t = r[0] + r[4] + r[8];
    if (t > 0) { float s = sqrtf(t + 1) * 2; q[3] = s / 4, q[0] = (r[7] - r[5]) / s, q[1] = (r[2] - r[6]) / s, q[2] = (r[3] - r[1]) / s; }
    else if (r[0] > r[4] && r[0] > r[8]) { float s = sqrtf(1 + r[0] - r[4] - r[8]) * 2; q[3] = (r[7] - r[5]) / s, q[0] = s / 4, q[1] = (r[1] + r[3]) / s, q[2] = (r[2] + r[6]) / s; }
    else if (r[4] > r[8]) { float s = sqrtf(1 + r[4] - r[0] - r[8]) * 2; q[3] = (r[2] - r[6]) / s, q[0] = (r[1] + r[3]) / s, q[1] = s / 4, q[2] = (r[5] + r[7]) / s; }
    else { float s = sqrtf(1 + r[8] - r[0] - r[4]) * 2; q[3] = (r[3] - r[1]) / s, q[0] = (r[2] + r[6]) / s, q[1] = (r[5] + r[7]) / s, q[2] = s / 4; }
}
void en_rot_of_quat(const float q[4], float r[9]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    r[0] = 1 - 2 * (y * y + z * z), r[1] = 2 * (x * y - z * w), r[2] = 2 * (x * z + y * w);
    r[3] = 2 * (x * y + z * w), r[4] = 1 - 2 * (x * x + z * z), r[5] = 2 * (y * z - x * w);
    r[6] = 2 * (x * z - y * w), r[7] = 2 * (y * z + x * w), r[8] = 1 - 2 * (x * x + y * y);
}
void en_pose_of(uint64_t a, float pose[7]) {
    float r[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    memset(pose, 0, 28), pose[6] = 1;
    coop_rd(a + COOP_ACTOR_POS, pose, 12);
    if (coop_rd(a + COOP_ACTOR_ROT, r, 36)) en_quat_of_rot(r, pose + 3);
}

static uint64_t session_ns;   // when the session with a peer on this sync began (0: none)

// ---- The map: actor -> cell (S 1.1) -----------------------------------------------------------------------------------
static _Atomic uint64_t not_ours[8192];   // actors seen that are of no listed kind: (actor ^ generation << 44)
static uint32_t map_h(uint64_t a) { return (uint32_t)((a >> 4) * 2654435761u); }

EnCell *en_cell_of(uint64_t actor) {
    uint32_t h = map_h(actor) & (EN_MAP_N - 1);
    for (int k = 0; k < 64; k++, h = (h + 1) & (EN_MAP_N - 1)) {
        uint64_t a = atomic_load_explicit(&en_map[h].actor, memory_order_relaxed);
        if (a == actor) return &en_map[h];
        if (!a) return NULL;
    }
    return NULL;
}
int en_cell_state(uint64_t actor) {
    EnCell *m = actor > 1 ? en_cell_of(actor) : NULL;
    return m ? atomic_load_explicit(&m->state, memory_order_relaxed) : EM_FREE;
}
// For the other syncs (the element sync asks who decides for an enemy actor): 0 not an enemy this sync knows, 1 this
// game decides for it (it runs it for all, or it is unsynced and this game's own), 2 a copy of another game's enemy
// (or held for a moment before that is known).
int coop_enemy_role(uint64_t actor) {
    int st = en_cell_state(actor);
    return st == EM_FREE ? 0 : st == EM_COPY || st == EM_NEW ? 2 : 1;
}
// For the spawn sync (coop_spawn_sync.c dep_parent's callers): whether the actor is bound here as the copy of another
// game's enemy (not one held new, whose owner is not known yet).
int coop_enemy_is_copy(uint64_t actor) { return en_cell_state(actor) == EM_COPY; }
// The sync's identity of an enemy actor (placed: its placement hash and life number; made at run time: the spawn
// sync's key and EN_RT), for another sync that states something of it. 0: the actor is not bound to an entry.
int coop_enemy_key(uint64_t actor, uint64_t *a, uint32_t *b) {
    EnCell *m = actor > 1 ? en_cell_of(actor) : NULL;
    if (!m || !m->hash) return 0;
    *a = m->hash, *b = m->rt ? EN_RT : en_life_no();
    return 1;
}
// The cell of an actor at its calc, made when the actor is of a listed kind and has none. Only the actor's own update
// thread inserts it, so one actor is never inserted twice at once.
static EnCell *map_touch(uint64_t actor) {
    uint32_t gen = 0;
    {   // Test (TOTK_COOP_EN_TEST_BLIND=<s>): for that long after the session began this game takes none of its own
        // actors into the sync, as a player does who comes to a camp after the other has fought there.
        static int blind = -1;
        if (blind < 0) { const char *e = cfg_get("TOTK_COOP_EN_TEST_BLIND"); blind = e ? atoi(e) : 0; }
        if (blind && (!session_ns || en_now() - session_ns < (uint64_t)blind * SEC)) return NULL;
    }
    // (a plain load: this runs at the entry of the actor's calc, main+0x41bb20, whose own first block loads x0+0x5b4 and
    // x0+0x5ac unchecked, so x0 is a mapped actor whenever the game calls it; the checked read was a system call for every
    // actor's calc each frame. Read in the lifted C, f_700041bb20, 2026-11-17)
    memcpy(&gen, (const void *)(uintptr_t)(actor + 0x10), 4);
    EnCell *m = en_cell_of(actor);
    if (m) {
        if (atomic_load_explicit(&m->gen, memory_order_relaxed) == gen) return m;
        // another actor in a gone one's memory: the cell starts again, and phase 0 lets the old binding go
        void en_act_forget(int cell);   // coop_enemy_act.c: its action queues (the old actor's requests) let go of
        en_act_forget((int)(m - en_map) + 1);
        atomic_store(&m->pick_actor, 0), atomic_store(&m->pick_arg, 0);   // (a pick-up asked of the old actor's copy: not the new actor's)
        atomic_store(&m->en, -1);
        atomic_store(&m->state, EM_FREE);
        atomic_store(&m->actor, 1);
    }
    uint64_t tag = actor ^ ((uint64_t)gen << 44);
    _Atomic uint64_t *no = &not_ours[(map_h(actor) >> 3) & 8191];
    if (atomic_load_explicit(no, memory_order_relaxed) == tag) return NULL;
    // (an insect far from every Link: asked again in half a second, not refused for its life; below)
    // (keyed by actor and generation, 8192 slots of two ways, by a multiplicative hash of the key: many insects on a
    // few slots of a 1024 table asked again every frame; the lead's review of 5e937e896)
    static _Atomic uint64_t far_tag[8192];
    static _Atomic uint32_t far_frame[8192];
    uint32_t fh = (uint32_t)((tag * 0x9e3779b97f4a7c15ull) >> 51) & 8190;
    uint32_t fnow = coop_sess_frame_no();
    for (int w = 0; w < 2; w++)
        if (atomic_load_explicit(&far_tag[fh + w], memory_order_relaxed) == tag && fnow - atomic_load_explicit(&far_frame[fh + w], memory_order_relaxed) < 30) return NULL;
    char nm[64] = "";
    int kind = kind_of(coop_actor_name(actor, nm, sizeof nm));
    // An insect is taken only within AN_INSECT_M of a Link, this game's or another's (coop_mount.c small_animals: more are
    // placed than the table holds where they gather); a far one stays this game's own until a Link comes near.
    #define AN_INSECT_M 60.0f
    if (kind == KIND_SMALL && !strncmp(nm, "Animal_Insect_", 14)) {
        int coop_an_near_link(const float p[3], float r);
        void coop_an_insect_seen(int in);
        float p[3];
        int near = coop_rd(actor + COOP_ACTOR_POS, p, 12) && coop_an_near_link(p, AN_INSECT_M);
        coop_an_insect_seen(near);
        if (!near) {   // (into its own way, else the one asked longer ago)
            int w = atomic_load_explicit(&far_tag[fh + 1], memory_order_relaxed) == tag ? 1 : atomic_load_explicit(&far_tag[fh], memory_order_relaxed) == tag ? 0
                  : (fnow - atomic_load_explicit(&far_frame[fh + 1], memory_order_relaxed)) > (fnow - atomic_load_explicit(&far_frame[fh], memory_order_relaxed)) ? 1 : 0;
            atomic_store_explicit(&far_frame[fh + w], fnow, memory_order_relaxed);
            atomic_store_explicit(&far_tag[fh + w], tag, memory_order_relaxed);
            return NULL;
        }
    }
    if (!kind) {
        // (an animal or a horse the sync does not take: the checker's record lists it all the same, PLAN.md "Animals:
        // one world")
        int coop_check_wild_name(const char *nm);
        void coop_check_wild(uint64_t actor, uint32_t gen);
        if (coop_check_wild_name(nm)) coop_check_wild(actor, gen);
        atomic_store_explicit(no, tag, memory_order_relaxed);
        return NULL;
    }
    uint32_t h = map_h(actor) & (EN_MAP_N - 1);
    for (int k = 0; k < 64; k++, h = (h + 1) & (EN_MAP_N - 1)) {
        uint64_t a = atomic_load(&en_map[h].actor);
        if (a > 1 || !atomic_compare_exchange_strong(&en_map[h].actor, &a, actor)) continue;
        m = &en_map[h];
        atomic_store(&m->gen, gen), atomic_store(&m->en, -1);
        atomic_store(&m->run_frame, 0), atomic_store(&m->warm, 0), atomic_store(&m->warm_turned, 0), atomic_store(&m->warm_fb, 0), m->ev_perf = 0, m->ev_ease = 0;
        m->born_frame = coop_sess_frame_no();
        m->kind = (uint8_t)kind, m->hash_read = 0, m->hash = 0, m->rt = 0, m->retry = 0, m->new_ns = en_now();
        m->sw_on = m->sw_saved = m->body_static = m->body_type0 = 0, m->show_on = 0, m->new_put = 0;
        memset(m->rate_cmd, 0, sizeof m->rate_cmd);   // (another actor's stated rates are not put back on this one)
        atomic_store(&m->turned, 0), atomic_store(&m->leaks, 0);
        for (int k = 0; k < EN_EQ_N; k++) atomic_store(&m->eq_make[k], 0);
        m->own_drop = 0, m->own_drop_id = 0, m->own_drop_frame = 0, m->own_ask_frame = 0;   // ("A dropped weapon, once": not another actor's drop)
        atomic_store(&m->eq_pick_frame, 0), atomic_store(&m->eq_watch, 0), atomic_store(&m->eq_pend, 0), atomic_store(&m->eq_drives, 0), m->eq_said = 0;
        m->eq_made_frame = 0, memset(m->eq_tries, 0, sizeof m->eq_tries), memset(m->eq_att_tries, 0, sizeof m->eq_att_tries), memset(m->eq_try_frame, 0, sizeof m->eq_try_frame), memset(m->eq_first_frame, 0, sizeof m->eq_first_frame);
        { void en_act_forget(int cell); en_act_forget((int)(m - en_map) + 1); }   // (none of an earlier actor's requests)
        m->act_told = 0, m->clip_have = 0, m->clip_mark = 0, m->own_have = 0, atomic_store(&m->clip_ours, 0), atomic_store(&m->clip_red, 0), atomic_store(&m->clip_polls, 0);
        m->clip_c_since = m->clip_c_last = 0, m->clip_our_frame = m->clip_poll_frame = 0, m->lift_let = 0, m->lift_st = -1;
        atomic_store(&m->own_live_ns, en_now());   // (a new actor is not still: an_still counts from its first entries)
        atomic_store(&m->clip_maskc, 0), atomic_store(&m->clip_calls, 0), atomic_store(&m->clip_seen_c, 0);
        atomic_store(&m->eq_drop, 0), atomic_store(&m->hit_dmg, 0), atomic_store(&m->dying, 0), atomic_store(&m->part_dw_at, 0), atomic_store(&m->kill_req, 0), atomic_store(&m->put_away, 0), atomic_store(&m->flinch, 0), atomic_store(&m->rag_end, 0), atomic_store(&m->woke, 0);
        m->put_done = m->dc_saved = m->req_tries = m->pinned = 0, m->show_qev = m->qev_asked = 0, m->hit_ns = 0, m->show_dstate = 0, m->hp_written = 0;
        atomic_store(&m->death_word, 0), atomic_store(&m->death_sig_frame, 0), atomic_store(&m->orphan_frame, 0), atomic_store(&m->orphan_made, 0), m->orphan_back = 0, m->end_hold = 0;   // (an earlier actor's: kept, a later enemy's Die would be cut short)
        for (int k = 0; k < EN_SLOT_N; k++) m->slot_try[k] = 0, m->node_due[k] = 0, m->node_d8[k] = 0, m->was_cmd[k] = 0, m->was_clk[k] = 0, m->was_moved_ns[k] = 0;
        m->node_d8_on = 0, m->as_d8 = m->as_frame = m->sa_frame = m->as_run = 0;
        for (int k = 0; k < EN_SLOT_N; k++) m->nd_off[k] = m->nd_puts[k] = 0, m->nd_cmd[k] = 0;
        m->show_sns = m->s0_sns = 0, m->s0_frame = m->s0_try = m->s0_done = 0, m->s0_n = 0;
        m->node_said = 0, atomic_store(&m->lift_ask_ns, 0), atomic_store(&m->blow_ns, 0);
        // (nor an earlier actor's shown state or brain hold: a cell starts again for another actor in a gone one's memory,
        // and in the third survey's Golem_Little run game B, after its travel, asked a Little Construct copy at a gone
        // Bokoblin's address for the Bokoblin's brain verb 8 with force, took it over, and died in its AI's node tick
        // main+0x1920 0.2 s later [read: A's and B's logs; that the forced verb broke its graph is the B.37 reading])
        m->show_ntc = m->ntc_done = 0;
        m->show_verb = m->show_tgt = m->show_mem = m->show_rag = m->show_hide = m->show_mv = m->mv_done = m->show_tex = m->tex_keep = m->tex_put = m->show_hsm = m->show_hsm_on = m->verb_forced = m->show_gon = m->lod_held = 0, m->show_mat = m->mat_looked = 0, m->mat_unit = m->tex_unit = m->tex_actor = 0, m->show_bbn = 0, m->show_brn = -1, m->ai_vis = 0, m->ai_vis_app = 0, m->ai_bit = 0, m->ai_nohit = 0, m->ai_percept = 0, m->show_nohit = m->show_percept = m->nohit_app = m->percept_app = 0, m->show_shark = m->shark_app = m->seen_sent = m->seen_or = 0, m->seen_frame = m->seen_or_frame = 0, m->shark_actor = 0, m->show_hitb = 0, m->hb_looked = 0, m->hb_actor = 0, m->show_gauge = m->gauge_set = m->gauge_seed = 0, m->show_bur = m->bur_set = m->bur_seed = 0, m->bur_actor = m->bur_unit = 0, m->show_devon = 0, m->devon_frame = 0, m->unit_ctrl = 0, m->att_tries = m->att_checked = m->att_gave_up = 0, m->att_frame = 0, m->show_nslot = m->show_hold = m->show_teleport = 0;
        m->show_bhave = m->show_blink = 0, m->show_binfo = 0, m->show_gb = 0, m->show_wx = 0, m->show_cct = 0, m->show_slp = 0, m->show_sidx = -1, m->ho_arm = m->ho_on = 0, m->lp_left = 0, m->tk_probe = 0, m->tw_left = 0, m->tw_first = 0, m->gear_wrote = 0, memset(m->show_arm, 0, sizeof m->show_arm);
        memset(m->show_endcmd, 0, sizeof m->show_endcmd);   // (a reused cell keeps no last command of another: coop_enemy_fx.c copy_as_make)
        m->show_lift = m->lift_end = 0, m->show_dp = 0, m->dp_seen = 0, m->dp_have = 0, atomic_store(&m->dp_word, 0), atomic_store(&m->dp_here, 0);
        m->grace_verb = m->grace_tgt = 0, m->grace_frame = m->hold_frame = m->brain_log_frame = m->start_frame = 0, m->graph_started = 0, atomic_store(&m->tgt_back, 0);
        atomic_store(&m->atk_frame, 0), atomic_store(&m->prep_frame, 0), atomic_store(&m->fire_frame, 0);   // (an earlier actor's attacks: not this one's, "A fight's owner held steady")
        { void en_seq_cell_reset(int cell); en_seq_cell_reset((int)(m - en_map)); }   // (nor its Sequential steps: coop_enemy_seq.c)
        m->eq_seen = 0, m->eq_start_frame = 0;
        m->act_run = 0;   // (nor an earlier copy's running of its owner's action, read by coop_enemy_arm.c en_arm_hook)
        { void en_arm_cell_reset(int cell); en_arm_cell_reset((int)(m - en_map)); }   // (nor its parts' flight counts: coop_enemy_arm.c)
        { void en_arms_cell_reset(int cell); en_arms_cell_reset((int)(m - en_map)); }   // (nor the arms it stated or was to make: coop_enemy_arm.c)
        { void en_look_cell_reset(int cell); en_look_cell_reset((int)(m - en_map)); }   // (nor its look bones: coop_enemy_pose.c; kept by the address alone, another kind at a freed one's address would state bones of the old skeleton, PLAN.md D83)
        // held from its first frame while a session is on (S 4.2); phase 0 says what it is
        atomic_store(&m->state, atomic_load(&en_active) ? EM_NEW : EM_OWN);
        return m;
    }
    return NULL;   // (the run is full: the actor is the game's own, and its calc asks again)
}

// ---- The table -------------------------------------------------------------------------------------------------------
typedef struct { Enid id; uint32_t epoch; int32_t hp; float pose[7]; } EnRest;
typedef struct { uint64_t hash; uint32_t life_no; uint8_t flag; } EnTomb;
static EnRest rest[EN_REST_N];
static EnTomb tomb[EN_TOMB_N];
static int n_rest, n_tomb;
static uint32_t life_no = 1;          // 1 + the blood moons this session has stated
static uint32_t n_full, n_dropped, n_changes, n_full_ent, n_part_back;   // (n_full_ent: the entry table alone, of n_full's three tables; n_part_back: parts lost within 2 s of their claim, en_apply_owner)

static En *en_find(Enid id) {
    for (int i = 0; i < EN_N; i++) if (en_tab[i].used && enid_eq(en_tab[i].id, id)) return &en_tab[i];
    return NULL;
}
static En *en_by_hash(uint64_t hash) {
    for (int i = 0; i < EN_N; i++) if (en_tab[i].used && en_tab[i].id.a == hash) return &en_tab[i];
    return NULL;
}
static EnRest *rest_find(Enid id) {
    for (int i = 0; i < n_rest; i++) if (enid_eq(rest[i].id, id)) return &rest[i];
    return NULL;
}
static void rest_del(Enid id) {
    EnRest *r = rest_find(id);
    if (r) *r = rest[--n_rest];
}
static void rest_add(Enid id, uint32_t epoch, int32_t hp, const float pose[7]) {
    EnRest *r = rest_find(id);
    if (r && r->epoch >= epoch) return;
    if (!r) { if (n_rest >= EN_REST_N) { n_full++; return; } r = &rest[n_rest++]; }
    r->id = id, r->epoch = epoch, r->hp = hp, memcpy(r->pose, pose, 28);
}
static EnTomb *tomb_find(uint64_t hash, uint32_t no) {
    for (int i = 0; i < n_tomb; i++) if (tomb[i].hash == hash && tomb[i].life_no == no) return &tomb[i];
    return NULL;
}
int en_tomb_add(uint64_t hash, uint32_t no, int flag) {
    if (no < life_no || tomb_find(hash, no)) return 0;
    if (n_tomb >= EN_TOMB_N) { n_full++; return 0; }
    tomb[n_tomb].hash = hash, tomb[n_tomb].life_no = no, tomb[n_tomb].flag = (uint8_t)flag, n_tomb++;
    return 1;
}
int en_tombed(uint64_t hash) { return tomb_find(hash, life_no) != NULL; }

// ---- A placed part its enemy's AI deletes (an Evermean's disguise tree; research enemy/gaps R62, R64 3) -------------
// At its death an Evermean's node OneshotActorRequestDeleteCreator deletes its Dummy, the tree that made it (the delete
// request main+0x63baa8 from main+0x24f49c0) [read: R64 3]. The node runs only where the Evermean is run, and the Dummy
// is placed and no enemy of the sync (kind_of refuses "Dummy"), so the tree stood on in the other game, where it could
// wake an Evermean again. So the owner's game tombs the placement (flag 2: a part with no entry) and sends the
// tombstone; each game deletes its own actor of a tombed part's placement, 5 s after the tombstone (the copy's death
// plays to its end first: the Evermean depends on its Dummy [read: R64 3]), and again once a second while one is there
// (a player far off loads the tree later; a join gets the tombstones with the rest).
#define PART_TOMB 2
static _Atomic uint64_t creator_q[8];   // (any thread -> phase 0) placements of Dummies an enemy's AI here deleted
static struct { uint64_t hash, ns; } part_t[32];
static int n_part_t;
void en_creator_deleted(uint64_t a) {   // (coop_life.c, the delete request from an enemy's node: any thread)
    char nm[64] = "";
    if (a <= 0x10000 || !strstr(coop_actor_name(a, nm, sizeof nm), "Dummy")) return;
    uint64_t h = en_hash_of(a), z = 0;
    if (!h) return;
    for (int i = 0; i < 8; i++) if (atomic_compare_exchange_strong(&creator_q[i], &z, h) || (z = 0)) break;
    rt_log("coop: en: part tomb: %s %llx (placement %016llx) deleted by its enemy's AI here: tombed for the other games", nm, (unsigned long long)a, (unsigned long long)h);
}
static void part_t_add(uint64_t h) {
    for (int i = 0; i < n_part_t; i++) if (part_t[i].hash == h) return;
    if (n_part_t < 32) part_t[n_part_t].hash = h, part_t[n_part_t].ns = en_now(), n_part_t++;
}
typedef struct { uint64_t hash[32], kill[8]; int nh, nk; } PartScan;
static void part_scan_one(uint64_t a, const char *name, uint32_t key, void *arg) {
    (void)key;
    PartScan *ps = arg;
    int32_t st = 0;
    if (ps->nk >= 8 || !name || !strstr(name, "Dummy") || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) return;
    uint64_t h = en_hash_of(a);
    for (int i = 0; h && i < ps->nh; i++) if (ps->hash[i] == h) { ps->kill[ps->nk++] = a; return; }
}
static void part_tombs_phase0(Cpu *c, uint32_t frame) {   // (phase 0, under en_lock)
    for (int i = 0; i < 8; i++) {
        uint64_t h = atomic_exchange(&creator_q[i], 0);
        if (!h) continue;
        part_t_add(h);
        if (!en_tomb_add(h, life_no, PART_TOMB)) continue;
        static struct { uint8_t n, pad[7]; struct { uint64_t hash; uint32_t life_no; uint8_t flag, pad[3]; } r[1]; } t;
        t.n = 1, t.r[0].hash = h, t.r[0].life_no = life_no, t.r[0].flag = PART_TOMB;
        en_send_all(ENM_TOMBS, &t, (int)sizeof t);
    }
    if (!n_part_t || frame % 60) return;
    void coop_actors_all(void (*fn)(uint64_t actor, const char *name, uint32_t key, void *arg), void *arg);   // coop_world.c
    static PartScan ps;
    ps.nh = ps.nk = 0;
    uint64_t now = en_now();
    for (int i = 0; i < n_part_t; i++) if (now - part_t[i].ns >= 5 * SEC) ps.hash[ps.nh++] = part_t[i].hash;
    if (!ps.nh) return;
    coop_actors_all(part_scan_one, &ps);
    for (int k = 0; k < ps.nk; k++) {
        char nm[64] = "";
        rt_log("coop: en: part tomb: %s %llx (placement %016llx) is a tombed part here: deleted, as in the game that runs its enemy", coop_actor_name(ps.kill[k], nm, sizeof nm), (unsigned long long)ps.kill[k], (unsigned long long)en_hash_of(ps.kill[k]));
        coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, ps.kill[k], 0, 0, 0);
    }
}

uint32_t en_life_no(void) { return life_no; }
static void cell_unbind(En *e) {
    if (e->cell >= 0) {
        EnCell *m = &en_map[e->cell];
        if (atomic_load(&m->en) == (int16_t)(e - en_tab)) atomic_store(&m->en, -1), atomic_store(&m->state, EM_OWN), m->retry = 1;
    }
    e->actor = 0, e->gen = 0, e->cell = -1;
}
void en_delete_forget(int i);   // ("Gone: ended or offered", below)
static void en_free(En *e) {
    coop_mount_forget((int)(e - en_tab), e->cell);
    cell_unbind(e);
    en_delete_forget((int)(e - en_tab));   // (after the unbind, so no delete seen of its actor lands here after it; a note
                                           // that raced in anyway names this entry's id and epoch, not the next one's)
    memset(e, 0, sizeof *e);
    e->cell = -1;
}
void en_entry_free(En *e) { en_free(e); }
static En *en_alloc(Enid id) {
    for (int i = 0; i < EN_N; i++)
        if (!en_tab[i].used) {
            En *e = &en_tab[i];
            memset(e, 0, sizeof *e);
            e->used = 1, e->id = id, e->life = EN_LIVE, e->cell = -1, e->made_ns = en_now();
            return e;
        }
    static uint64_t said;
    n_full++, n_full_ent++;
    if (en_now() - said > 10 * SEC) said = en_now(), rt_log("coop: en: the table is full (%d entries): %016llx is not taken", EN_N, (unsigned long long)id.a);
    return NULL;
}
// A blood moon (enemy-sync.md 10.5, B.12): the life number rises to `no`; every tombstone, resting record and
// entry of a placement's earlier life is dropped (the moon resets the placements' dead flags and their enemies are
// made again, bound anew under the new number). Entries of enemies made at run time stay. Under en_lock.
// [open: a tombstone whose save flag the moon does not reset (reset masks 208 and 80: cave and sky ones) is dropped
// too; the mask is not read yet.]
static uint64_t moon_ns;
static void moon_apply(uint32_t no, const char *why) {
    if (no <= life_no) return;
    int tombs = n_tomb, rests = 0, ents = 0;
    life_no = no, moon_ns = en_now(), n_tomb = 0, n_part_t = 0;
    for (int i = 0; i < n_rest;) if (rest[i].id.b != EN_RT && rest[i].id.b < no) rest[i] = rest[--n_rest], rests++; else i++;
    for (int i = 0; i < EN_N; i++) if (en_tab[i].used && en_tab[i].id.b != EN_RT && en_tab[i].id.b < no) en_free(&en_tab[i]), ents++;
    rt_log("coop: en: moon: %s: life number %u now; %d tombstones, %d resting records and %d entries of the life before dropped", why, no, tombs, rests, ents);
}

// One moon for every game. Each game counts the days since its last moon by itself, in its save (W = [[main+0x395dc20]], the day
// record D = [W+0x98]: the count +0x7c; +8 bit 11 six days are over, bit 9 the moon is now, bit 10 it waits for another night),
// so two players' moons came on different nights: the enemies were made again in one game, and the other, whose save had
// them dead, had no actor for what it was then told of. The world's update asks bit 9 each frame and, when the event is
// allowed (main+0x5e1b94: no shrine, no other event), has DmF_SY_WorldReset played, whose end takes the bits and the count
// back (main+0x21c8584) [read: main+0x68ad80, 0x68b2d4, 0x21c6700, 0x21c84c0]. So a game that is told of another's moon puts
// its own on: the same event, as soon as its own rules let it, and the count is the same in both from then on. Its own start
// then states nothing: it is the one it was told of. Not when its own began within five minutes (one moon, both counts up).
// That +0x7c counts days and is the save's is inferred; that it is the field the class of [W+0xd0] with main+0x21c54a8 asks is
// read: the other four classes of that table answer 0 there, so in their maps the bit waits for the field.
// At most one an hour (a game short of memory calls moon after moon), and an ask whose bit is gone with no start, a save loaded
// over it, is dropped, so the next moon here is stated again (moon_watch).
// Not asked: while this game's own moon plays (W+0x60 bit 20, from the start to the done; the done main+0x21cd698 ->
// main+0x21c8584 takes bits 9 to 12 back and sets 12, so an ask then would come to nothing), nor where the game keeps its own
// from coming (+8 bit 13: main+0x21c84c0 sets bit 9 only without it). One that is coming already (bit 9) is the one asked for:
// nothing is written, and its start states nothing. Bit 10 is asked only by the clock's virtual +0xf0 when its first argument is
// 1 (main+0x21c54a8); the world's update asks with 0, bit 9 alone, and the done clears 10 with 9 [read].
// The word is written by the game's day change (main+0x21c84c0, in the world's update) and its done (under W+0x40) with a
// plain read and write, so it is written here at phase 0, outside the actors' update, with a compare and swap: a game write
// between our read and ours makes ours fail and be tried again next frame, and none of the game's is undone. Given up after
// 10 s (a session that ended before phase 0 ran again).
// moon_ask is under en_lock, in the enemies' message pass; moon_watch under en_lock, at phase 0.
#define MOON_ASK_NS (3600 * SEC)
static uint64_t moon_own_ns, moon_ask_ns, moon_want_ns;
static int moon_asked;   // (the next start here is another game's moon)
static uint64_t moon_day(uint32_t *f, uint32_t *wf) {   // the day record when it reads and is the clock's, 0 not
    uint64_t pp = coop_rd_ptr(MOD_MAIN_BASE + 0x395dc20), w = pp ? coop_rd_ptr(pp) : 0, day = w ? coop_rd_ptr(w + 0x98) : 0, clock = w ? coop_rd_ptr(w + 0xd0) : 0;
    if (!day || !clock || coop_rd_ptr(clock + 0x10) != day || !coop_rd(day + 8, f, 4) || !coop_rd(w + 0x60, wf, 4)) return 0;
    return day;
}
static int moon_ask(uint64_t now) {
    uint32_t f = 0, wf = 0;
    if ((moon_own_ns && now - moon_own_ns <= 300 * SEC) || (moon_ask_ns && now - moon_ask_ns <= MOON_ASK_NS)) return 0;
    if (!moon_day(&f, &wf) || (wf >> 20 & 1) || (f >> 13 & 1)) return 0;
    moon_ask_ns = now;
    if (f >> 9 & 1) moon_asked = 1;   // (coming already)
    else moon_want_ns = now ? now : 1;
    return 1;
}
static void moon_watch(void) {   // (phase 0, each frame)
    uint32_t f = 0, wf = 0;
    uint64_t day = moon_asked || moon_want_ns ? moon_day(&f, &wf) : 0;
    if (moon_want_ns) {
        if (en_now() - moon_want_ns > 10 * SEC || (day && ((wf >> 20 & 1) || (f >> 13 & 1)))) {
            moon_want_ns = 0;
            rt_log("coop: en: moon: the one another game told of was not put on here: %s", day ? "this game's own began, or it keeps one from coming" : "its days' record did not read for 10 s");
            return;
        }
        if (!day) return;
        uint32_t want = f | 1u << 9 | 1u << 11;
        if (!__atomic_compare_exchange_n((uint32_t *)(uintptr_t)(day + 8), &f, want, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return;   // (the game wrote it meanwhile: next frame)
        moon_want_ns = 0, moon_asked = 1;
        rt_log("coop: en: moon: the one another game told of is put on here");
        return;
    }
    if (!moon_asked || !day || (f >> 9 & 1) || (wf >> 20 & 1)) return;
    moon_asked = 0;
    rt_log("coop: en: moon: the one another game told of was taken back here (a save loaded): this game's next is its own");
}

void en_log_own(const En *e, const char *what, const char *why) {
    // (its time on the clock of the "pos:" lines, coop_sess_frame_ns: check.py's step judge cuts a tour step at a change
    // of owner by it)
    rt_log("coop: en: own: %s %016llx/%u epoch %u %s (%s) at %llu", e->name[0] ? e->name : "?", (unsigned long long)e->id.a, e->id.b, e->epoch, what, why, (unsigned long long)coop_sess_frame_ns());
}

// ---- Peers and sending ------------------------------------------------------------------------------------------------
// Messages waiting for one peer. A burst is queued whole before it is flushed: at most 7 claim messages, a DECL and
// an UNSYNCED per entry (256 each), 32 tombstone and 64 resting messages, 1024 names and SYNC_END, about 1,650. With
// 256, the names and SYNC_END at the end of a burst were dropped for good once a game knew some 200 names (a name is
// sent once per peer and never asked for again), and copies then played no command of those names (code review,
// 2026-11-17). Allocated per peer when it first is sent to (about 2.4 MB each).
#define OUT_N 2048
typedef struct { uint8_t type; uint16_t len; uint8_t d[COOP_CTR_PAYLOAD]; } OutMsg;
static struct {
    uint64_t inc;
    uint8_t ready, cap_bad, sync_end, burst_owed, was_loading, index_bad, state;
    uint64_t ready_ns, paused_ns, loading_ns, need_all_ns, said_ns;   // (paused_ns, loading_ns: since when it is paused, in a load; 0 not)
    OutMsg *out; uint32_t out_r, out_w;
} peer[COOP_MAX_PLAYERS + 1];
static uint64_t load_end_ns;
static uint32_t n_out_full;
// The queues' own lock, held for a few lines and over no other lock. en_send is called under en_lock (phase 0, the net
// tick) and without it (an actor's update: a let-go weapon, en_equip_event), so en_lock can't guard the queue's ends.
static PlatMutex out_lk = PLAT_MUTEX_INIT;

// The player id of the game that runs the enemy this actor is a copy of, 0 when it is no copy here (coop_elem.c: a
// reaction of this world into a copy is told to that game).
int en_owner_id_of(uint64_t actor) {
    EnCell *m = actor ? en_cell_of(actor) : NULL;
    if (!m || atomic_load(&m->state) != EM_COPY) return 0;
    int16_t ei = atomic_load(&m->en);
    return ei >= 0 && en_tab[ei].used ? en_peer_id(en_tab[ei].owner) : 0;
}
int en_peer_id(uint64_t inc) {
    for (int id = 1; inc && id <= COOP_MAX_PLAYERS; id++) if (peer[id].inc == inc) return id;
    return 0;
}
static _Atomic uint32_t n_type_sent[256];   // (TOTK_COOP_DEBUG: reliable messages queued by type, for out_flush's 5 s line)
void en_send(int id, int type, const void *d, int len) {
    if (id < 1 || id > COOP_MAX_PLAYERS || !peer[id].ready || len < 0 || len > (int)sizeof peer[id].out->d) return;
    atomic_fetch_add_explicit(&n_type_sent[type & 255], 1, memory_order_relaxed);
    plat_mutex_lock(&out_lk);
    if (!peer[id].out) peer[id].out = calloc(OUT_N, sizeof *peer[id].out);
    if (!peer[id].ready) ;   // (it left meanwhile: nothing queued for the next player on its id)
    else if (!peer[id].out || peer[id].out_w - peer[id].out_r >= OUT_N) n_out_full++;
    else {
        OutMsg *o = &peer[id].out[peer[id].out_w++ % OUT_N];
        o->type = (uint8_t)type, o->len = (uint16_t)len;
        memcpy(o->d, d, (size_t)len);
    }
    plat_mutex_unlock(&out_lk);
}
void en_send_all(int type, const void *d, int len) {
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) if (peer[id].ready) en_send(id, type, d, len);
}
// The free places in a player's queue, -1 when it is not ready: what en_send can queue to it now without a drop
// (coop_enemy_physfx.c spreads its burst over frames by it, per player).
int en_out_room_of(int id) {
    if (id < 1 || id > COOP_MAX_PLAYERS || !peer[id].ready) return -1;
    return peer[id].out ? OUT_N - (int)(peer[id].out_w - peer[id].out_r) : OUT_N;
}
static void out_flush(void) {
    static uint32_t deepest;   // (the most messages waiting for one player at a pass, for the 5 s line)
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        for (;;) {
            // (the message is read without out_lk: only this, under en_lock, moves out_r, and nothing writes over a place
            // not yet sent)
            plat_mutex_lock(&out_lk);
            OutMsg *o = peer[id].out && peer[id].out_r != peer[id].out_w ? &peer[id].out[peer[id].out_r % OUT_N] : NULL;
            plat_mutex_unlock(&out_lk);
            if (!o || !coop_ctr_send(id, o->type, COOP_CTR_RELIABLE, o->d, o->len)) break;   // (kept, in order, for the next pass)
            plat_mutex_lock(&out_lk);
            peer[id].out_r++;
            plat_mutex_unlock(&out_lk);
        }
        if (peer[id].out && peer[id].out_w - peer[id].out_r > deepest) deepest = peer[id].out_w - peer[id].out_r;
    }
    // (TOTK_COOP_DEBUG: what the reliable stream carries, the five busiest types a second over the last 5 s, and how
    // many messages waited at most: a reliable stream holds 64 in flight per round trip, so a type sent every frame
    // fills it over a long route; PLAN.md, "The pose stream over an internet link")
    static uint64_t said_ns;
    uint64_t now = plat_now_ns();
    if (coop_debug() && now - said_ns >= 5000000000ull) {
        double s = said_ns ? (double)(now - said_ns) / 1e9 : 5.0;
        uint32_t c[256];
        for (int t = 0; t < 256; t++) c[t] = atomic_exchange_explicit(&n_type_sent[t], 0, memory_order_relaxed);
        char line[200];
        int o = 0, total = 0;
        for (int t = 0; t < 256; t++) total += (int)c[t];
        for (int k = 0; k < 5; k++) {
            int best = -1;
            for (int t = 0; t < 256; t++) if (c[t] && (best < 0 || c[t] > c[best])) best = t;
            if (best < 0) break;
            o += snprintf(line + o, sizeof line - (size_t)o, " %d: %.0f/s", best, c[best] / s);
            c[best] = 0;
        }
        if (total || deepest) rt_log("coop: en: reliable: the last %.0f s, %.0f messages a second queued to the players (the busiest types:%s), at most %u waiting", s, total / s, o ? line : " none", deepest);
        { void en_seq_counts(char *out, int n); char sq[160]; en_seq_counts(sq, sizeof sq); if (strstr(sq, "seq: 0 stated, 0 bad, 0 take") != sq) rt_log("coop: en: %s", sq); }   // (coop_enemy_seq.c)
        said_ns = now, deepest = 0;
        {   // (one owner, two targets: coop_enemy_copy.c)
            extern _Atomic uint32_t en_two_changes, en_two_refused, en_two_held, en_two_written, en_two_noticed, en_two_calls, en_two_calls_player, en_two_struck, en_two_struck_held, en_two_struck_back;
            static uint32_t last_st[3];
            uint32_t sv[3] = {atomic_load(&en_two_struck), atomic_load(&en_two_struck_back), atomic_load(&en_two_struck_held)};
            if (memcmp(sv, last_st, sizeof sv)) rt_log("coop: en: two: struck: %u turned to the other player who struck them, %u turned back to this game's Link that struck them, %u struck hand-over offers held back (the enemy fights its striker here), in all", sv[0], sv[1], sv[2]);
            memcpy(last_st, sv, sizeof sv);
            extern _Atomic uint32_t en_two_ppos_asked, en_two_ppos_other;
            static uint32_t last_pp[2];
            uint32_t pv[2] = {atomic_load(&en_two_ppos_asked), atomic_load(&en_two_ppos_other)};
            if (memcmp(pv, last_pp, sizeof pv)) rt_log("coop: en: two: player place: %u asks of the resident player's place by enemies run here, %u answered with the other player's (the enemy's choice), in all", pv[0], pv[1]);
            memcpy(last_pp, pv, sizeof pv);
            extern _Atomic uint32_t en_two_cam_asked, en_two_cam_other;
            static uint32_t last_cm[2];
            uint32_t cv[2] = {atomic_load(&en_two_cam_asked), atomic_load(&en_two_cam_other)};
            if (memcmp(cv, last_cm, sizeof cv)) rt_log("coop: en: two: camera: %u asks of the camera by enemies run here, %u answered with the other player's camera (the enemy's choice), in all", cv[0], cv[1]);
            memcpy(last_cm, cv, sizeof cv);
            extern _Atomic uint32_t en_view_place_asked, en_view_place_yes;
            static uint32_t last_vp[2];
            uint32_t vp[2] = {atomic_load(&en_view_place_asked), atomic_load(&en_view_place_yes)};
            if (memcmp(vp, last_vp, sizeof vp)) rt_log("coop: en: view: place: %u asks whether a place is in view that this game's camera said no to, by enemies run here, %u answered yes by another player's camera, in all", vp[0], vp[1]);
            memcpy(last_vp, vp, sizeof vp);
            extern _Atomic uint32_t en_two_taken;
            static uint32_t last_tk;
            uint32_t tk = atomic_load(&en_two_taken);
            if (tk != last_tk) rt_log("coop: en: two: together: %u of the game's switches taken as the choice (the two players within 2 m of each other), in all", tk);
            last_tk = tk;
            static uint32_t last[7];
            uint32_t v[7] = {atomic_load(&en_two_changes), atomic_load(&en_two_refused), atomic_load(&en_two_held), atomic_load(&en_two_written), atomic_load(&en_two_noticed), atomic_load(&en_two_calls), atomic_load(&en_two_calls_player)};
            if (memcmp(v, last, sizeof v)) rt_log("coop: en: two: %u changes of the owner's choice, %u switches refused at the adopter, %u nearness offers held back, %u writes of slot 0, %u noticed by the other player only, %u calls of the adopter (%u on an enemy run here with a player parked), in all", v[0], v[1], v[2], v[3], v[4], v[5], v[6]);
            // (and whom the enemies run here fight now: slot 0 as STATE names it, this game's Link or another player's
            // stand-in, by name; the run's question in docs/coop/two-player-fight.md)
            uint64_t me = coop_ctr_me();
            int on_me = 0, on_si = 0;
            char names[200] = "";
            for (int i = 0; i < EN_N; i++) {
                En *e = &en_tab[i];
                if (!e->used || e->owner != me || e->life != EN_LIVE || !e->tgt_cur || e->tgt_cur == 0xff) continue;
                if (e->tgt_cur - 1 == coop_net_id()) on_me++;
                else {
                    on_si++;
                    size_t l = strlen(names);
                    if (l + 40 < sizeof names) snprintf(names + l, sizeof names - l, " %.24s>%u", e->name + (strncmp(e->name, "Enemy_", 6) ? 0 : 6), e->tgt_cur - 1);
                }
            }
            if (on_me || on_si) rt_log("coop: en: two: run here and fighting a player: %d this game's Link, %d another player's stand-in:%s", on_me, on_si, names);
            memcpy(last, v, sizeof v);
        }
    }
}

// ---- Messages ---------------------------------------------------------------------------------------------------------
typedef struct { Enid id; uint32_t epoch; uint8_t life, pad[3]; } MClaimRow;
typedef struct { uint8_t n, first, pad[6]; MClaimRow r[40]; } MClaim;
typedef struct { Enid id; uint32_t epoch, decl_no; int64_t ns; int32_t hp; uint8_t life, kind, pad[2]; char name[48]; float pose[7]; uint32_t pad2; } MDecl;
typedef struct { Enid id; uint32_t epoch; int32_t hp; float pose[7]; uint8_t dying, all, pad[2]; uint64_t to; } MRestRow;
typedef struct { uint8_t n, pad[7]; MRestRow r[16]; } MRows;
typedef struct { uint64_t hash; uint32_t life_no; uint8_t flag, pad[3]; } MTombRow;
typedef struct { uint8_t n, pad[7]; MTombRow r[64]; } MTombs;
typedef struct { Enid id; } MNeed;
typedef struct { uint32_t life_no, count; } MSyncEnd;
typedef struct { uint64_t key; uint32_t count, hash; } MIndex;
typedef struct { uint64_t hash; uint8_t why, pad[7]; } MUnsynced;
typedef struct { Enid id; uint32_t epoch, pad; } MLift;

// An enemy's Liftable state (its component [comps+0x300]: +0x30 bit 0 on, +0x34 the state; 6 thrown), -1 none or off.
static int lift_state_of(uint64_t a) {
    uint64_t lb = a ? coop_rd_ptr(en_comps(a) + 0x300) : 0;
    uint8_t on = 0;
    int32_t ls = -1;
    if (!lb || !coop_rd(lb + 0x30, &on, 1) || !(on & 1)) return -1;
    coop_rd(lb + 0x34, &ls, 4);
    return ls;
}
_Static_assert(sizeof(MClaim) <= 1100 && sizeof(MRows) <= 1100 && sizeof(MTombs) <= 1100 && sizeof(MDecl) <= 1100, "enemy messages fit one transport payload");

static void claim_send(int id, const En *e) {   // id 0: everyone
    MClaim m;
    memset(&m, 0, sizeof m);
    m.n = 1, m.r[0].id = e->id, m.r[0].epoch = e->epoch, m.r[0].life = e->life;
    int len = (int)(offsetof(MClaim, r) + sizeof m.r[0]);
    if (id) en_send(id, ENM_CLAIM, &m, len); else en_send_all(ENM_CLAIM, &m, len);
}
static void decl_send(int id, En *e) {
    MDecl m;
    memset(&m, 0, sizeof m);
    m.id = e->id, m.epoch = e->epoch, m.decl_no = ++e->decl_no, m.ns = (int64_t)coop_sess_frame_ns(), m.hp = e->hp, m.life = e->life, m.kind = e->kind;
    memcpy(m.name, e->name, sizeof m.name), memcpy(m.pose, e->pose, 28);
    if (id) en_send(id, ENM_DECL, &m, sizeof m); else en_send_all(ENM_DECL, &m, sizeof m);
}
static void row_send(int id, int type, const En *e, int all) {
    if (type == ENM_OFFER) en_mode_offer(e);   // (its mode first, in the same queue: the taker holds it at its take-over)
    MRows m;
    memset(&m, 0, sizeof m);
    m.n = 1, m.r[0].id = e->id, m.r[0].epoch = e->epoch, m.r[0].hp = e->hp, memcpy(m.r[0].pose, e->pose, 28);
    m.r[0].dying = e->life == EN_DYING, m.r[0].all = (uint8_t)all, m.r[0].to = type == ENM_OFFER ? e->offer_to : 0;
    int len = (int)(offsetof(MRows, r) + sizeof m.r[0]);
    if (id) en_send(id, type, &m, len); else en_send_all(type, &m, len);
}
static void unsynced_set(uint64_t hash, int why, int tell) {
    En *e = en_by_hash(hash);
    if (e && e->life == EN_UNSYNCED) return;
    if (!e) e = en_alloc((Enid){hash, life_no, 0});
    if (!e) return;
    cell_unbind(e);
    e->life = EN_UNSYNCED, e->owner = 0;
    rt_log("coop: en: unsynced: %016llx %s: %s", (unsigned long long)hash, e->name, why == 1 ? "the games' actors there have different names" : why == 2 ? "a graph node ran on its copy" : "a peer said so");
    if (tell) { MUnsynced m = {hash, (uint8_t)why, {0}}; en_send_all(ENM_UNSYNCED, &m, sizeof m); }
}

// Everything this game knows, to one peer: at its join, after its load, and when it asks (S 10.6, 11.3).
static void burst(int id) {
    MClaim cm;
    memset(&cm, 0, sizeof cm);
    cm.first = 1;
    uint32_t count = 0;
    uint64_t me = coop_ctr_me();
    for (int i = 0; i <= EN_N; i++) {
        En *e = i < EN_N ? &en_tab[i] : NULL;
        if (e && (!e->used || e->owner != me || e->life == EN_UNSYNCED)) continue;
        if (e) cm.r[cm.n].id = e->id, cm.r[cm.n].epoch = e->epoch, cm.r[cm.n].life = e->life, cm.n++, count++;
        if (cm.n == 40 || (!e && (cm.n || cm.first))) {
            en_send(id, ENM_CLAIM, &cm, (int)(offsetof(MClaim, r) + cm.n * sizeof cm.r[0]));
            cm.n = 0, cm.first = 0;
        }
    }
    for (int i = 0; i < EN_N; i++) if (en_tab[i].used && en_tab[i].owner == me && en_tab[i].life != EN_UNSYNCED) decl_send(id, &en_tab[i]);
    for (int i = 0; i < EN_N; i++)
        if (en_tab[i].used && en_tab[i].life == EN_UNSYNCED) { MUnsynced m = {en_tab[i].id.a, 3, {0}}; en_send(id, ENM_UNSYNCED, &m, sizeof m); }
    MTombs tm;
    memset(&tm, 0, sizeof tm);
    for (int i = 0; i <= n_tomb; i++) {
        if (i < n_tomb) tm.r[tm.n].hash = tomb[i].hash, tm.r[tm.n].life_no = tomb[i].life_no, tm.r[tm.n].flag = tomb[i].flag, tm.n++;
        if (tm.n == 64 || (i == n_tomb && tm.n)) en_send(id, ENM_TOMBS, &tm, (int)(offsetof(MTombs, r) + tm.n * sizeof tm.r[0])), tm.n = 0;
    }
    MRows rm;
    memset(&rm, 0, sizeof rm);
    for (int i = 0; i <= n_rest; i++) {
        if (i < n_rest) rm.r[rm.n].id = rest[i].id, rm.r[rm.n].epoch = rest[i].epoch, rm.r[rm.n].hp = rest[i].hp, memcpy(rm.r[rm.n].pose, rest[i].pose, 28), rm.n++;
        if (rm.n == 16 || (i == n_rest && rm.n)) en_send(id, ENM_REST, &rm, (int)(offsetof(MRows, r) + rm.n * sizeof rm.r[0])), rm.n = 0;
    }
    en_copy_burst(id);
    { void coop_korok_burst(int id); coop_korok_burst(id); }
    { void coop_star_burst(int id); coop_star_burst(id); }   // (the session's landed stars and their fragments: coop_star.c)
    { void coop_gone_burst(int id); coop_gone_burst(id); }   // (the session's destroyed placed objects and cut trees: coop_players.c)   // (the Koroks found in the session: coop_korok.c)
    MSyncEnd se = {life_no, count};
    en_send(id, ENM_SYNC_END, &se, sizeof se);
    rt_log("coop: en: everything stated to player %d: %u enemies of this game, %d tombstones, %d resting", id, count, n_tomb, n_rest);
}

// ---- Ownership (S 4) --------------------------------------------------------------------------------------------------
// The one place an owner or an epoch changes. 1: the pair was taken.
static int en_apply_owner(Enid id, uint64_t owner, uint32_t epoch, const char *why) {
    uint64_t me = coop_ctr_me();
    En *e = en_find(id), *eh = e ? NULL : en_by_hash(id.a);
    if (eh) {   // another life of that placement: the greater life number is the enemy
        if (id.b < eh->id.b) { n_dropped++; return 0; }
        en_free(eh);
    }
    EnRest *r = rest_find(id);
    uint32_t ce = e ? e->epoch : 0;
    uint64_t co = e ? e->owner : 0;
    if (r && r->epoch > ce) ce = r->epoch, co = 0;
    if (!(epoch > ce || (epoch == ce && owner > co))) { if (owner != co || epoch != ce) n_dropped++; return 0; }
    if (!e && !(e = en_alloc(id))) return 0;
    if (r) { if (!e->have_decl) e->hp = r->hp, memcpy(e->pose, r->pose, 28); rest_del(id); }
    uint64_t was = e->owner;
    // (a part this game claimed for its enemy under 2 s ago and now another game's: both games claim it, each for an
    // enemy it runs. This one stops claiming it as a part for 30 s: "Parts claimed by two games", own_pass)
    if (was == me && owner != me && e->part_take_ns && en_now() - e->part_take_ns < 2 * SEC) {
        e->part_back_ns = en_now() + 30 * SEC, n_part_back++;
        int pk = e->part_of - 1;
        if (n_part_back <= 40 || !(n_part_back % 100))
            rt_log("coop: en: own: %s %016llx claimed here as a part of %s %016llx and taken by another game within 2 s: not claimed as a part for 30 s (%u times so far)",
                   e->name, (unsigned long long)e->id.a, pk >= 0 && en_tab[pk].used ? en_tab[pk].name : "?", pk >= 0 && en_tab[pk].used ? (unsigned long long)en_tab[pk].id.a : 0ull, n_part_back);
    }
    { void coop_mount_owner_changes(const En *e, uint64_t owner); coop_mount_owner_changes(e, owner); }   // (who sits on it outlives the change: coop_mount.c "One rider, one owner")
    coop_mount_forget((int)(e - en_tab), e->cell);   // (the cell's shown ride too: coop_mount.c, coop_mount_forget)
    e->owner = owner, e->epoch = epoch, e->offered = 0, e->offer_to = 0, e->offer_seen_ns = 0, e->notrun_ns = 0, e->owner_ns = en_now();
    e->snap_w = 0, e->tele_seen = 0, e->unst_ns = 0;   // (the ring of states is the old owner's; a holder child's wait on it starts again)
    // (an_still counts from the change: its cell's mark was last set while it was a copy here, or at its bind, when
    // clip_drive kept no owner's mark; the lead's review of c3f385df4)
    if (owner == me && e->cell >= 0) atomic_store(&en_map[e->cell].own_live_ns, e->owner_ns);
    if (e->life == EN_UNSYNCED) e->life = EN_LIVE;
    if (was && was != owner) e->changes++, n_changes++;
    // (nothing of the earlier owner is shown, and the life last written to the actor as a copy is forgotten: kept, a
    // game that became a copy again took the difference to it for its own player's hit, sent it, and the enemy lost
    // that life at every change of owner)
    if (e->cell >= 0) en_map[e->cell].take_slots = owner == me ? en_map[e->cell].show_on : 0, en_map[e->cell].take_ns = en_now();   // (the copy's last stated slots, for the take-over's start: coop_enemy_copy.c)
    if (e->cell >= 0) en_map[e->cell].show_on = 0, en_map[e->cell].hp_written = 0, en_map[e->cell].show_rag = 0, atomic_store(&en_map[e->cell].state, owner == me ? EM_OWNED : EM_COPY);
    if (e->cell >= 0 && owner != me) atomic_store(&en_map[e->cell].orphan_frame, 0), atomic_store(&en_map[e->cell].orphan_made, 0);   // (another game's after all: its death is not this game's to end, coop_enemy_hit.c)
    if (e->cell >= 0) en_map[e->cell].lp_left = 0;   // (what is left of a take-over's air write is of that take-over: coop_enemy_copy.c leap_write)
    if (e->cell >= 0) en_map[e->cell].ev_perf = 0, en_map[e->cell].ev_ease = 0;   // (a copy's story event is its role's: coop_enemy_copy.c "A copy in a story event")
    if (e->cell >= 0) {   // (a copy again after this game ran it: its first states judge a new play against its own clip, coop_enemy_copy.c slots_apply)
        EnCell *gm = &en_map[e->cell];
        gm->give_on = owner != me && was == me;
        if (gm->give_on) gm->give_frame = coop_sess_frame_no(), gm->give_still = en_now() - atomic_load(&gm->own_live_ns) >= 250000000ull;
        for (int k = 0; k < EN_SLOT_N; k++) gm->nd_off[k] = gm->nd_puts[k] = 0, gm->nd_cmd[k] = 0;
        gm->node_d8_on = 0, gm->sa_frame = 0;   // (the node window and its count are the role's: coop_enemy_copy.c slots_apply)
        // (its AI's last show or hide request, when this game takes it over, is its old owner's as stated, not the one this
        // game's own AI made when it last ran it; and a copy applies its owner's next request afresh: coop_enemy_copy.c
        // "The AI's hide")
        if (owner == me && was && was != me) atomic_store(&gm->ai_vis, !gm->take_slots ? 0 : gm->show_hide & 2 ? 0x80 : gm->show_hide & 4 ? 0x81 : 0);
        atomic_store(&gm->ai_vis_app, 0);
        // (and its AI's no-hit and perception the same: kept from when this game last ran it, the new owner stated its own old
        // "no-hit" to the copies, which no Link of theirs could strike until its AI asked again; and a copy applies its
        // owner's again, this game's AI having asked others since it last did: coop_enemy_copy.c nohit_apply)
        if (owner == me && was && was != me)
            atomic_store(&gm->ai_nohit, !gm->take_slots ? 0 : gm->show_nohit & 0x9f), atomic_store(&gm->ai_percept, !gm->take_slots ? 0 : gm->show_percept & 0x81);
        gm->nohit_app = gm->percept_app = 0;
        if (was == me && owner != me) gm->ai_bit = (atomic_load(&gm->ai_vis) & 0x81) == 0x80;   // (its own AI had it hidden)
        gm->gauge_seed = was == me && owner != me;   // ("A hidden life gauge")
        gm->show_bur = 0, gm->bur_seed = was == me && owner != me;   // (coop_enemy_copy.c "A buried enemy")
    }
    if (e->cell >= 0 && owner == me) atomic_store(&en_map[e->cell].rag_end, 0);   // (its own again before the recovery came: its ragdoll is its own)
    if (e->cell >= 0 && owner == me) atomic_store(&en_map[e->cell].woke, 0);   // (a copy's mark: its own deaths are this game's now, coop_enemy_hit.c en_reserve_prepared)
    // (its own again: an ease armed when another game took it and not yet run, or still under way, is dropped, or the
    // next time it turns copy it glides from a stale offset: coop_enemy_copy.c, "The old owner's ease")
    if (e->cell >= 0 && owner == me) en_map[e->cell].ho_arm = 0, en_map[e->cell].ho_on = 0;
    if (owner != me) e->need_ns = en_now();
    en_log_own(e, owner == me ? (was ? "taken over by this game" : "claimed by this game") : was == me ? "another game's now: this game's is a copy" : "another game's", why);
    // (every hit's life taken once across the change: coop_enemy_hit.c, "A hand-over's life")
    if (owner == me && was && was != me) e->take_wait = 1, e->take_from = en_peer_id(was), e->take_ns = en_now(), e->take_c0 = e->cell >= 0 && en_alive(e->actor, e->gen) ? en_hp_of(e->actor) : -1;
    else e->take_wait = 0;
    if (was == me && owner != me) en_hit_hand_over(e);
    if (was == me && owner != me && e->cell >= 0) en_map[e->cell].ho_arm = 1;   // (its place eased onto the new owner's stream: coop_enemy_copy.c, "The old owner's ease")
    if (was == me && owner != me && e->cell >= 0) {   // (a hit that came between the offer and the claim: a flinch left on the copy, research R34 5b)
        uint64_t rag = coop_rd_ptr(en_comps(e->actor) + 0x3e8);
        int32_t rs = 0;
        uint8_t rq = 0;
        if (rag) coop_rd(rag + 0x20, &rs, 4), coop_rd(rag + 0x149, &rq, 1);
        static int said;
        if (said++ < 200) rt_log("coop: en: own: %016llx/%u became a copy with a hit of %d waiting, a flinch asked %d, requested of the ragdoll %d, ragdoll state %d", (unsigned long long)e->id.a, e->id.b, e->pend_dmg, (int)atomic_load(&en_map[e->cell].flinch), rq & 1, rs);
        // (in its own full ragdoll or its get-up: ended in its pre-calc, coop_enemy_hit.c en_hit_precalc. A copy runs
        // no AI, and only AI nodes end either: it lay on while the game that took it had none, PLAN.md step 4a items 7
        // and 8. A partial one, state 2, the ragdoll's own update ends.)
        if (rs == 3 || rs == 1) atomic_store(&en_map[e->cell].rag_end, 1);
    }
    return 1;
}

static int claims_allowed(uint64_t now) {
    if (now - load_end_ns < 2 * SEC) return 0;
    // Two games that came together would claim the same enemies in the same frame, and the smaller incarnation's
    // would be taken back a moment later: it waits half a second longer, so the other's claims are here first.
    uint64_t me = coop_ctr_me(), extra = 0;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) if (peer[id].ready && peer[id].inc > me) extra = SEC / 2;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        if (!peer[id].ready) continue;
        uint64_t since = peer[id].ready_ns > load_end_ns ? peer[id].ready_ns : load_end_ns;
        if (now - since < 2 * SEC + extra) return 0;
        if (!peer[id].sync_end && now - since < 5 * SEC) return 0;   // (a peer that does not answer in 5 s is not waited for)
    }
    return 1;
}

// Each kind's base far range, DisplayRadius + DeleteRadiusOffset of its ActorInfo row R = [[[actor+0x370]+0x18]+200]
// (R+0xac, R+0xa8: the far unload's base, docs/coop/facts/engine.md 4.3, keep_range_of above), noted by name as any
// actor of it binds here (bind), for remake_pass, which has no actor to read it from. The base alone, as coop_animal.c
// orphans: the per-actor additions of keep_range_of only widen it but for a scale under 1. 0: not seen yet.
#define FAR_KIND_N 256
static struct { uint32_t h; float m; } far_kind[FAR_KIND_N];
static uint32_t far_kind_h(const char *nm) {
    uint32_t h = 2166136261u;
    for (const char *s = nm; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h | 1;
}
static void far_kind_note(uint64_t a) {
    uint64_t P = a ? coop_rd_ptr(a + 0x370) : 0, I = P ? coop_rd_ptr(P + 0x18) : 0, R = I ? coop_rd_ptr(I + 200) : 0;
    float dr = -1, off = -1;
    char nm[48];
    if (!R || !coop_rd(R + 0xac, &dr, 4) || !coop_rd(R + 0xa8, &off, 4) || !(dr >= 0) || !(off >= 0) || !(dr + off >= KEEP_RANGE_MIN) ||
        !coop_actor_name(a, nm, sizeof nm)[0])
        return;
    uint32_t h = far_kind_h(nm), k = h % FAR_KIND_N;
    for (int n = 0; n < FAR_KIND_N; n++, k = (k + 1) % FAR_KIND_N) {
        if (far_kind[k].h == h) return;
        if (!far_kind[k].h) { far_kind[k].m = dr + off, far_kind[k].h = h; return; }
    }
}
static float far_kind_m(const char *nm) {
    uint32_t h = far_kind_h(nm), k = h % FAR_KIND_N;
    for (int n = 0; n < FAR_KIND_N && far_kind[k].h; n++, k = (k + 1) % FAR_KIND_N)
        if (far_kind[k].h == h) return far_kind[k].m;
    return 0;
}
static void bind(En *e, EnCell *m, uint64_t actor, int state) {
    if (e->cell >= 0 && &en_map[e->cell] != m) cell_unbind(e);
    if (e->actor != actor) far_kind_note(actor);
    e->actor = actor, e->gen = atomic_load(&m->gen), e->cell = (int16_t)(m - en_map);
    atomic_store(&m->en, (int16_t)(e - en_tab));
    m->show_on = 0, m->hp_written = 0, m->show_rag = 0;   // (nothing of an earlier owner is shown)
    atomic_store(&m->two_choice, 0), m->two_struck_ns = 0, atomic_store(&m->two_own_ns, 0), atomic_store(&m->two_own_aid, 0);   // (no choice of an earlier time as owner is kept: coop_enemy_copy.c "One owner, two targets")
    atomic_store(&m->state, (uint8_t)state);
    m->retry = 0;
}
// (its calc ran, its far gate is open, and a graph runner of it was entered in the last second and a half: the gate as
// read here was open for an enemy 70 m off that no runner came for, and the game that "ran" it took it)
static int cell_runs(EnCell *m, uint64_t actor, uint32_t frame) {
    return frame - atomic_load(&m->frame) < 30 && en_gate_open(actor) && frame - atomic_load(&m->run_frame) < 90;
}
static int runs(const En *e, uint32_t frame) {   // S 4.1, without its waiting time
    if (e->cell < 0 || !en_alive(e->actor, e->gen)) return 0;
    return cell_runs(&en_map[e->cell], e->actor, frame);
}
// For the mismatch checker (coop_check.c): whether this game runs the actor of a cell, by the test the ownership pass
// uses (any thread; reads only).
int coop_enemy_cell_runs(EnCell *m) {
    uint64_t a = atomic_load(&m->actor);
    return a > 1 && cell_runs(m, a, coop_sess_frame_no());
}

// An actor this game has and nobody has stated: what it is (S 4.2).
// (the log's: why an enemy this game made at run time and sent to the others is left unclaimed here, once a cell. A Keese
// swarm's later body that game A sent was never claimed by A and was claimed by B's copy five seconds on, and outlived
// A's own body there: build/survey-swarm2, key 09241638.)
static void unclaimed_why(EnCell *m, uint64_t actor, const char *why) {
    int coop_spawn_sent_here(uint32_t key);   // coop_spawn_sync.c
    if (!m->rt || !m->hash || m->why_actor == actor || !coop_spawn_sent_here(m->hash)) return;
    m->why_actor = actor;
    static _Atomic int said;
    char nm[48];
    if (atomic_fetch_add(&said, 1) < 40) rt_log("coop: en: own: %s %08x, made and sent by this game, is not claimed here: %s", coop_actor_name(actor, nm, sizeof nm), (unsigned)m->hash, why);
}
// An enemy whose actor first shows up within 4 m of a Link, this game's or a stand-in, logged once per actor with what it
// is and how it came: the tester's Stalnox play (bug list #5) saw "a giant skeleton spawns on Link and vanishes", and no
// saved play's log holds it (only build/sessions/20261122-205154 had a Stalnox, a surface one never made by name). The
// line names its key (a placement, a run-time key, none yet) and its cell's state, so the next play tells a create at a
// Link's place from the game's own spawn there. Counted.
static void near_link_note(EnCell *m, uint64_t actor, int st) {
    static uint64_t said_actor[EN_MAP_N];
    static _Atomic uint32_t n_near;
    int ci = (int)(m - en_map);
    if (ci < 0 || ci >= EN_MAP_N || said_actor[ci] == actor) return;
    said_actor[ci] = actor;
    float p[3], q[3];
    if (!coop_rd(actor + COOP_ACTOR_POS, p, 12)) return;
    uint64_t coop_player_standin(int net_id);   // coop_players.c
    for (int k = 0; k <= 8; k++) {   // (0 this game's Link; 1 to 8 the stand-ins by net id)
        uint64_t l = !k ? coop_player_actor() : coop_player_standin(k);
        if (!l || l == actor || !coop_rd(l + COOP_ACTOR_POS, q, 12)) continue;
        float d = sqrtf((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]));
        if (d > 4.0f) continue;
        uint32_t n = atomic_fetch_add(&n_near, 1) + 1;
        char nm[64];
        if (n <= 60 || !(n % 100))
            rt_log("coop: en: near a Link: %s %llx first shows up %.1f m from %s (cell state %d, key %08llx%s; %u so far)", coop_actor_name(actor, nm, sizeof nm), (unsigned long long)actor, d,
                   !k ? "this game's Link" : "a stand-in", st, (unsigned long long)m->hash, !m->hash ? " none yet" : m->rt ? " run-time" : " placed", n);
        return;
    }
}
static void cell_resolve(EnCell *m, uint64_t now, uint32_t frame) {
    uint64_t actor = atomic_load(&m->actor), me = coop_ctr_me();
    int st = atomic_load(&m->state);
    near_link_note(m, actor, st);
    if (!m->hash) {   // (looked at again while it has none: a run-time enemy's key comes when the spawn sync has announced it)
        uint32_t coop_world_spawn_key(uint64_t a);   // coop_world.c
        m->hash = en_hash_of(actor), m->rt = 0;
        if (!m->hash) m->hash = coop_world_spawn_key(actor), m->rt = m->hash != 0;
    }
    if (!m->hash) {   // made at run time and not announced (yet): the game's own; a new one is held half a second for its key
        if (st != EM_NEW || now - m->new_ns > SEC / 2) atomic_store(&m->state, EM_OWN);
        return;
    }
    uint32_t idb = m->rt ? EN_RT : life_no;
    En *e = en_by_hash(m->hash);
    if (e) {
        char nm[64] = "";
        coop_actor_name(actor, nm, sizeof nm);
        if (e->life == EN_UNSYNCED || e->id.b != idb) { unclaimed_why(m, actor, "its entry is unsynced or of another life"); atomic_store(&m->state, EM_OWN); return; }
        if (e->cell >= 0 && &en_map[e->cell] != m && en_alive(e->actor, e->gen)) { unclaimed_why(m, actor, "another actor here holds its entry"); atomic_store(&m->state, EM_OWN); return; }   // (a second actor of one placement)
        if (e->have_decl && strcmp(e->name, nm)) { unclaimed_why(m, actor, "its entry has another name"); unsynced_set(m->hash, 1, 1); atomic_store(&m->state, EM_OWN); return; }
        if (!e->name[0]) snprintf(e->name, sizeof e->name, "%s", nm);
        bind(e, m, actor, e->owner == me ? EM_OWNED : EM_COPY);
        en_log_own(e, e->owner == me ? "this game's actor bound to its own entry" : "this game's actor is its copy", "the actor appeared");
        return;
    }
    if (atomic_load(&m->put_away)) { atomic_store(&m->state, EM_OWN); return; }   // (an actor being put away: not claimed again; coop_animal.c ENM_AN_LEFT)
    if (!m->rt && en_tombed(m->hash)) {   // it died this session in another game: the placement's actor here is put away (S 9.4)
        atomic_store(&m->state, EM_OWN), atomic_store(&m->put_away, 1);
        return;
    }
    int allowed = claims_allowed(now);
    uint32_t rf = atomic_load(&m->run_frame);
    if (st == EM_NEW && !rf && now - m->new_ns < SEC / 2) return;   // (a new actor: its runners have not come yet)
    // (one made here for another game, the maker's claim still to come: held as it was made, the same five seconds as below,
    // and not judged "not run" meanwhile. Two insects made here while this game sat in its menu were judged so, as no runner
    // comes in a stand, ran free by this game's own AI for a second and a half after it, 1.7 and 6.7 m from their maker's,
    // which stood still and did not run them, and were claimed there: the maker's stepped onto them, 1.74 and 7.47 m
    // (build/pose58b/Lynel, 11901 to 11903.55, PLAN.md E38))
    { int coop_spawn_made_for_other(uint64_t actor); if (st == EM_NEW && m->rt && now - m->new_ns < 5 * SEC && coop_spawn_made_for_other(actor)) return; }   // coop_spawn_sync.c
    if (frame - atomic_load(&m->frame) >= 30 || !en_gate_open(actor) || !rf || frame - rf >= 90) {   // not run here: the game's own, looked at again
        unclaimed_why(m, actor, frame - atomic_load(&m->frame) >= 30 ? "not seen for 30 frames" : !en_gate_open(actor) ? "its gate is shut" : !rf ? "never run here" : "not run for 90 frames");
        atomic_store(&m->state, EM_OWN);
        return;
    }
    if (!allowed) {   // a join or a load is being answered: a new actor stays held, at most 5 s; one that thinks goes on
        if (st == EM_NEW && now - m->new_ns > 5 * SEC) unclaimed_why(m, actor, "claims held (a join or a load answered) for 5 s"), atomic_store(&m->state, EM_OWN);
        return;
    }
    {   // The game that made an enemy at run time keeps it (B.37). This game's actor of another game's announcement
        // (the spawn sync made it here) is not claimed here: its maker claims it, and this one becomes its copy when
        // that claim comes. Both claiming, the maker's own new enemy became a copy a second after it was made, and
        // its brain was asked for its owner's verb before its graph had started. Five seconds without a claim (its
        // maker is gone, or does not run it) and it is claimed here after all.
        int coop_spawn_made_for_other(uint64_t actor);   // coop_spawn_sync.c
        if (m->rt && coop_spawn_made_for_other(actor) && now - m->new_ns < 5 * SEC) return;
    }
    Enid id = {m->hash, idb, 0};
    EnRest *r = rest_find(id);
    if (r) {   // (nor a rested one beyond its keep range of this game's Link: its own game deletes it as far in a moment, and an
        // offer refused by that rule (take_far) that rested would be claimed here all the same. A first claim is as
        // before, so a new actor of this game's own is never left unsynced by a range not read for its kind. Looked at
        // again)
        uint64_t link = coop_player_actor();
        float lp[3], ap[3], range = keep_range_of(actor);
        if (range > 0 && link && coop_rd(link + COOP_ACTOR_POS, lp, 12) && coop_rd(actor + COOP_ACTOR_POS, ap, 12)
            && (lp[0] - ap[0]) * (lp[0] - ap[0]) + (lp[1] - ap[1]) * (lp[1] - ap[1]) + (lp[2] - ap[2]) * (lp[2] - ap[2]) > range * range) {
            unclaimed_why(m, actor, "this game's Link is beyond its keep range");
            atomic_store(&m->state, EM_OWN);
            return;
        }
    }
    uint32_t epoch = 1 + (r ? r->epoch : 0);
    if (!en_apply_owner(id, me, epoch, "nobody had it")) { atomic_store(&m->state, EM_OWN); return; }
    e = en_find(id);
    coop_actor_name(actor, e->name, sizeof e->name);
    e->kind = m->kind, e->have_decl = 1;
    e->hp = en_hp_of(actor), en_pose_of(actor, e->pose);
    double hold = st == EM_NEW ? coop_sess_hold_s() : 0;   // (an actor that already thinks is not stopped for the hold)
    e->hold_until_ns = now + (uint64_t)(hold * 1e9);
    bind(e, m, actor, hold > 0 ? EM_HELD : EM_OWNED);
    claim_send(0, e), decl_send(0, e);
}

// ---- An enemy's parts follow their enemy (the tester's Talus and Stalkoblin plays, 2026-11-20). A Talus's four arms and
// its weak point, and a Stal enemy's head, are actors of their own with entries of their own, and each was handed over
// by distance by itself: a Talus run by one game had its arms run by the other, and a Stalkoblin's head came off in the
// game that ran the head while its body, run by the other, lifted it back on [seen: both plays' logs]. The arm is the
// Talus's own Shooter's actor, made once and slept and woken again for each throw [read: research enemy/moves
// Talus-arms.md], so a part belongs to its enemy for its whole life. Its enemy: a Talus arm's or weak point's the nearest
// entry of a Talus (Enemy_Golem, not a Pebblit) within 40 m; a Stal head's the nearest of its body's name (the head's
// without "_Head") within 25 m [guess: by name and place; no field naming the body is read]. Looked for once a second.
// A part is then never offered by itself (handover, the "no longer runs it" offer), and the game that runs its enemy
// claims it (own_pass), at most once a second and only when that enemy is 2 m nearer to it than any other it could be
// (part_sure: two games that each took another of three Stal bodies of one name for the head's would claim it from each
// other every second).
// A holder slot's or a Shooter reserve's child of an enemy, by the game's own relation (coop_enemy_rel.c).
static int en_reserve_child(uint64_t actor) {
    int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb);   // coop_enemy_rel.c
    uint64_t pa = 0;
    uint32_t pb = 0;
    return coop_enemy_rel_parent(actor, &pa, &pb);
}

// ---- Groups by the map's links (the finale read, 2026-11-25; docs/coop/boss-fights.md) --------------------------------
// A placement's map links are kept in one table, [[main+0x395dfe8]+0x240] (its count at +0x20, entries of 0x20 at +0x28):
// a placement record P's first link is the entry [P+0xf0], and each entry holds the next index at +0 (0x7fffffff ends),
// the source at +8 (the same along one chain) and the target's placement record at +0x10, whose +0x20 is its actor
// binding (bits 0 and 1 flags) [read: main+0x267b79c, a walk of them looking for an "IsBoss" target; main+0x2b04a58 makes
// an actor link from a target's record; QueryPhantomGanonGetBattleInfo, main+0x26d525c, reaches its army manager by its
// links]. An actor's own record is [actor+0x370] (en_hash_of). The finale's two groups are made so: Enemy_Ganondorf_Miasma
// links to its four Ganondorf_Miasma_Parturition, and each of the five Enemy_PhantomGanon links to
// Enemy_Army_Manager_005_Uncleared, which holds their meta AI (who attacks when) and is no enemy of the sync [read: E-4].
// Their members were each owned by whichever game was nearest, so the boss's AI hid and showed clones another game ran,
// and two games' meta AIs each gave one Phantom Ganon a turn. So, as a part follows its enemy (en_part_of), a placed
// enemy is owned with:
//   - the boss whose map links name it (a boss's linked minions; the boss one of lg_boss's names), unless either is a
//     mount (coop_mount_claim's);
//   - or, when it and others link to the same Phantom Ganon army manager (Enemy_Army_Manager_005*, the one whose
//     ArmyManagerParam has IsPhantomGanonMode and holds the meta AI; no enemy of the sync), the one of them with the
//     least placement hash, so one game runs the whole army and its meta AI's turns are the only ones.
// Only these two: links between ordinary enemies are common and mean other things (in all the Banc files, Bokoblin to
// Bokoblin by Reference 270 and by RespawnFlagSyncLink 250, Bokoblin to a fort Golem 84, an Aerocuda's Lift 45: a lookout
// is no minion of its Talus, and the rider rule already owns it with its platform). The army managers' members are
// 330 enemies over the map (Bokoblins 142, Zonai constructs 92, Moblins 22, Lizalfos 18, Gibdos 16, the five Phantom
// Ganons and others) [read: a count over the Banc files, 2026-11-25]. Those are not grouped: an enemy fights the player
// of the game that runs it (the hand-over's notes), and an army spread over a camp would ignore the other player where
// that game does not run it; the Phantom Ganons fight in one arena under one meta AI.
// Rebuilt once a second in phase 0 under en_lock; counted, and each new member logged once.
static int16_t lg_parent[EN_N];   // 1 + the entry it is owned with, 0 none
static uint8_t lg_why[EN_N];      // 1 a linked minion, 2 a member of a manager's group
static uint64_t lg_ns;
static int lg_boss(const char *n) {   // (a boss whose linked placed enemies are its minions)
    static const char *const pre[] = {"Enemy_Ganondorf", "Enemy_DungeonBoss_", "Enemy_MiddleBoss_", "Enemy_Kohga_", "Enemy_CDungeon_"};
    for (size_t k = 0; k < sizeof pre / sizeof *pre; k++) if (!strncmp(n, pre[k], strlen(pre[k]))) return 1;
    return 0;
}
static uint32_t n_lg_minion, n_lg_army, n_lg_mount;
static int lg_targets(uint64_t P, uint64_t *out, int max) {   // the targets' placement records of P's map links
    uint64_t gp = coop_rd_ptr(MOD_MAIN_BASE + 0x395dfe8), g = gp ? coop_rd_ptr(gp) : 0, tab = g ? coop_rd_ptr(g + 0x240) : 0;
    uint32_t n = 0, i = 0x7fffffff;
    uint64_t arr = tab ? coop_rd_ptr(tab + 0x28) : 0, src0 = 0;
    if (!arr || !coop_rd(tab + 0x20, &n, 4) || !coop_rd(P + 0xf0, &i, 4)) return 0;
    int k = 0;
    for (int guard = 0; i != 0x7fffffff && i < n && k < max && guard < 64; guard++) {
        uint64_t e = arr + (uint64_t)i * 0x20, src = 0, tgt = 0;
        if (!coop_rd(e + 8, &src, 8)) break;
        if (!guard) src0 = src;
        else if (src != src0) break;   // (another source's chain)
        if (coop_rd(e + 0x10, &tgt, 8) && tgt > 0x10000) out[k++] = tgt;
        if (!coop_rd(e, &i, 4)) break;
    }
    return k;
}
static void lg_refresh(uint64_t now) {
    if (lg_ns && now - lg_ns < SEC) return;
    lg_ns = now;
    int coop_mount_kind(const char *nm);   // coop_mount.c
    static int16_t was[EN_N];
    memcpy(was, lg_parent, sizeof was);
    memset(lg_parent, 0, sizeof lg_parent), memset(lg_why, 0, sizeof lg_why);
    enum { ARMY_N = 16, ARMY_M = 16 };
    struct { uint64_t mgr; int n; int16_t m[ARMY_M]; } army[ARMY_N];
    int na = 0;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->id.b == EN_RT || e->life != EN_LIVE || e->cell < 0 || !en_alive(e->actor, e->gen)) continue;
        uint64_t P = coop_rd_ptr(e->actor + 0x370), tg[16];
        int nt = P ? lg_targets(P, tg, 16) : 0;
        for (int t = 0; t < nt; t++) {
            uint64_t ta = coop_rd_ptr(tg[t] + 0x20) & ~3ull;
            if (ta < 0x10000 || ta == e->actor) continue;
            EnCell *bm = en_cell_of(ta);
            int16_t j = bm ? atomic_load(&bm->en) : -1;
            if (j >= 0 && j < EN_N && en_tab[j].used && j != i && en_tab[j].life == EN_LIVE) {   // a linked minion of e, when e is a boss
                if (!lg_boss(e->name)) continue;
                if (coop_mount_kind(e->name) || coop_mount_kind(en_tab[j].name)) { n_lg_mount++; continue; }
                if (lg_parent[j] || lg_parent[i] == 1 + j) continue;   // (one owner group each; no pair both ways)
                lg_parent[j] = (int16_t)(1 + i), lg_why[j] = 1;
                continue;
            }
            char nm[48];
            if (bm || strncmp(coop_actor_name(ta, nm, sizeof nm), "Enemy_Army_Manager_005", 22)) continue;   // (the Phantom Ganon army manager, no entry of the sync)
            int a = 0;
            while (a < na && army[a].mgr != ta) a++;
            if (a == na && na < ARMY_N) army[na].mgr = ta, army[na].n = 0, na++;
            if (a < na && army[a].n < ARMY_M) {
                int dup = 0;
                for (int q = 0; q < army[a].n; q++) dup |= army[a].m[q] == i;
                if (!dup) army[a].m[army[a].n++] = (int16_t)i;
            }
        }
    }
    for (int a = 0; a < na; a++) {   // (each manager's members owned with the least placement hash among them)
        if (army[a].n < 2) continue;
        int16_t anc = army[a].m[0];
        for (int q = 1; q < army[a].n; q++) if (en_tab[army[a].m[q]].id.a < en_tab[anc].id.a) anc = army[a].m[q];
        for (int q = 0; q < army[a].n; q++) {
            int16_t mi = army[a].m[q];
            if (mi != anc && !lg_parent[mi]) lg_parent[mi] = (int16_t)(1 + anc), lg_why[mi] = 2;
        }
    }
    for (int i = 0; i < EN_N; i++) {
        if (!lg_parent[i] || lg_parent[i] == was[i]) continue;
        uint32_t k = lg_why[i] == 1 ? n_lg_minion++ : n_lg_army++;
        const En *b = &en_tab[lg_parent[i] - 1];
        if (k < 40 || !((k + 1) % 100))
            rt_log("coop: en: own: %s %016llx is owned with %s %016llx: %s (%u linked minions, %u army members so far; %u mount pairs left out)", en_tab[i].name, (unsigned long long)en_tab[i].id.a, b->name, (unsigned long long)b->id.a,
                   lg_why[i] == 1 ? "its map links name it, its boss's" : "it and that one link to the same army manager", n_lg_minion, n_lg_army, n_lg_mount);
    }
}
static int talus_body(const char *n) { return !strncmp(n, "Enemy_Golem", 11) && strncmp(n, "Enemy_Golem_Little", 18) && !strstr(n, "_Arm_") && !strstr(n, "WeakPoint"); }
static int en_part_of(En *e, uint64_t now) {   // its enemy's index, -1 none
    if (e->part_ns && now - e->part_ns < SEC) {
        int k = e->part_of - 1;
        return k >= 0 && en_tab[k].used ? k : -1;
    }
    e->part_ns = now, e->part_of = 0, e->part_sure = 0;
    {   // (the game's own relation: a holder slot's or a Shooter reserve's child of its parent, coop_enemy_rel.c)
        int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb);
        uint64_t pa = 0;
        uint32_t pb = 0;
        if (e->actor && coop_enemy_rel_parent(e->actor, &pa, &pb)) {
            Enid pid = {pa, pb, 0};
            En *b = en_find(pid);
            // (not a rider in its mount's holder: a ridden horse goes to its rider's game (coop_mount_claim), and with
            // the rider taken as the horse's part the two rules pulled the pair opposite ways, each game holding one
            // and claiming the other every second: Stal Bokoblin 3524ff392aea3115 and its horse 2c037d15 changed owner
            // 159 and 148 times in one run, build/moves-b10-Bokoblin_Bone_D in the step2-refusals worktree. The
            // mount's rule alone decides the pair; counted)
            int coop_mount_kind(const char *nm);   // coop_mount.c: 0 not a mount
            if (b && b != e && b->life == EN_LIVE && coop_mount_kind(b->name)) {
                static uint32_t n_rider;
                if (!(n_rider++ % 100)) rt_log("coop: en: own: %s %016llx rides %s %016llx: not its part, its mount goes with it instead (%u looks)", e->name, (unsigned long long)e->id.a, b->name, (unsigned long long)b->id.a, n_rider);
                b = NULL;
            }
            if (b && b != e && b->life == EN_LIVE) {
                e->part_of = (int16_t)(b - en_tab + 1), e->part_sure = 1;
                return (int)(b - en_tab);
            }
        }
    }
    if (e->id.b != EN_RT) {   // (a group by the map's links: "Groups by the map's links")
        lg_refresh(now);
        int k = lg_parent[e - en_tab] - 1;
        if (k >= 0 && k < EN_N && en_tab[k].used && &en_tab[k] != e && en_tab[k].life == EN_LIVE) {
            e->part_of = (int16_t)(k + 1), e->part_sure = 1;
            return k;
        }
    }
    const char *n = e->name;
    char body[64] = "";
    float near = 0;
    if (!strncmp(n, "Enemy_Golem", 11) && (strstr(n, "_Arm_") || strstr(n, "WeakPoint"))) near = 40;
    else if (strstr(n, "_Bone_") && strstr(n, "_Head")) {
        const char *h = strstr(n, "_Head");
        snprintf(body, sizeof body, "%.*s%s", (int)(h - n), n, h + 5);
        near = 25;
    }
    if (!near) return -1;
    int best = -1;
    float bd = near * near, second = 1e30f;
    for (int i = 0; i < EN_N; i++) {
        En *b = &en_tab[i];
        if (!b->used || b == e || b->life != EN_LIVE || !b->name[0] || (body[0] ? strcmp(b->name, body) : !talus_body(b->name))) continue;
        float d = 0;
        for (int k = 0; k < 3; k++) d += (b->pose[k] - e->pose[k]) * (b->pose[k] - e->pose[k]);
        if (d < bd) second = bd < near * near ? bd : second, bd = d, best = i;
        else if (d < second) second = d;
    }
    e->part_of = (int16_t)(best + 1);
    e->part_sure = best >= 0 && (second >= 1e29f || sqrtf(second) - sqrtf(bd) >= 2.0f);
    return best;
}
static void take(En *e, const char *why, uint64_t now) {
    {   // (a placed enemy this game would not place by its own flags is shown here as another game's, never owned here:
        // coop_enemy_placed.c)
        int en_placed_forced(uint64_t hash);
        void en_placed_guarded(void);
        if (e->id.b != EN_RT && en_placed_forced(e->id.a)) { en_placed_guarded(); return; }
    }
    if (!en_apply_owner(e->id, coop_ctr_me(), e->epoch + 1, why)) return;
    e->have_decl = 1, e->hold_until_ns = 0;
    e->hp = en_hp_of(e->actor), en_pose_of(e->actor, e->pose);
    claim_send(0, e), decl_send(0, e);
    (void)now;
}
#define GONE_NEAR_M 30.0f   // (own_pass, "Gone: ended or offered", the fallback when no delete was seen)
// ---- Gone: ended or offered ------------------------------------------------------------------------------------------
// An enemy this game runs whose actor went away is ended in every game when the game itself ended it, and offered to
// the others when it was only unloaded. The delete request (main+0x63baa8) and its deferring form (main+0x63b6b0) are
// seen at their entry (coop_life.c) with their reason and caller, noted here per entry: an AI node's own delete
// (OneShotGenericDeleteThisActor and its far form: the calls returning to main+0x2534c7c, 0x2534c98, 0x2534d34,
// 0x2534d50, and a bird's take-off main+0x2239e78 [read: coop_animal.c's notes, research animals/C 1a, 1b]) ends it;
// the lifetime function's unload (main+0x9550f0, its calls returning to main+0x955a20 and 0x955ef0 [read: coop_life.c's
// notes, research R23]) offers it; an AI delete noted first is kept over the deferred runner's later request. When
// neither was seen in the last 10 s, the fallback: ended when it went within GONE_NEAR_M of this game's Link in a running
// world, offered otherwise. Each way counted, with the caller logged (the Gloom swarm's own end not read yet).
// A note names the entry's id and epoch as they were at the request (read without the entry lock, on the game thread
// that asked): a note that names another entry than the one judged, or a torn read, is not used (counted). An AI
// delete counts only when the actor is gone within DEL_AI_FRAMES of its request: one the actor survived (a fading
// delete, a request refused) and a later unload are the unload's, not the AI's (the lead's review of e6424dc7f).
enum { DEL_NONE, DEL_AI, DEL_UNLOAD, DEL_OTHER };
#define DEL_AI_FRAMES 120u   // (about 2 s at 60 frames a second)
static _Atomic uint64_t del_seen[EN_N];   // frame << 32 | kind << 24 | reason << 16, by entry (a game thread writes, phase 0 reads)
static _Atomic uint64_t del_lr[EN_N], del_ida[EN_N], del_idb[EN_N];   // (del_idb: id.b << 32 | epoch)
static uint32_t n_gone_ai, n_gone_unload, n_gone_near, n_gone_far;
static _Atomic uint32_t n_del_other_entry, n_del_ai_late;
void en_delete_seen(uint64_t a, uint64_t reason, uint64_t ret_off) {
    EnCell *m = a > 0x10000 ? en_cell_of(a) : NULL;
    if (!m || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_OWNED) return;
    int16_t ei = atomic_load_explicit(&m->en, memory_order_relaxed);
    if (ei < 0 || ei >= EN_N) return;
    const En *e = &en_tab[ei];
    uint64_t ida = e->id.a, idb = (uint64_t)e->id.b << 32 | e->epoch;
    if (!e->used || atomic_load_explicit(&m->en, memory_order_relaxed) != ei) return;   // (freed or moved meanwhile)
    int kind = ret_off == 0x2534c7c || ret_off == 0x2534c98 || ret_off == 0x2534d34 || ret_off == 0x2534d50 || ret_off == 0x2239e78 ? DEL_AI :
               ret_off == 0x955a20 || ret_off == 0x955ef0 ? DEL_UNLOAD : DEL_OTHER;
    uint64_t was = atomic_load(&del_seen[ei]), fr = coop_sess_frame_no();
    if ((int)(was >> 24 & 0xff) == DEL_AI && fr - (uint32_t)(was >> 32) < DEL_AI_FRAMES && kind != DEL_AI &&
        atomic_load(&del_ida[ei]) == ida && atomic_load(&del_idb[ei]) == idb) return;   // (the AI's own kept over a later deferred request)
    // (an animal's first ask by another caller than the deferred runner, which asks again each frame and so is all the note keeps:
    // a fly's that escaped 0.07 s after its take and was gone 2.6 s on, E43, has no asker in the record)
    if (kind == DEL_OTHER && ret_off != 0x2fc560 && ret_off != 0x2fd080 && en_kind_animal(e->kind)) {
        static _Atomic uint32_t n_ask;
        uint32_t k = atomic_fetch_add(&n_ask, 1) + 1;
        if (k <= 40 || !(k % 500)) rt_log("coop: en: own: %s %016llx epoch %u: its delete asked here by main+%#llx (reason %u, no AI node known to ask it; %u so far)", e->name, (unsigned long long)ida, e->epoch, (unsigned long long)ret_off, (unsigned)reason, k);
    }
    atomic_store(&del_seen[ei], 0);
    atomic_store(&del_ida[ei], ida), atomic_store(&del_idb[ei], idb), atomic_store(&del_lr[ei], ret_off);
    atomic_store(&del_seen[ei], fr << 32 | (uint64_t)kind << 24 | (reason & 0xff) << 16);
}
void en_delete_forget(int i) { if (i >= 0 && i < EN_N) atomic_store(&del_seen[i], 0), atomic_store(&del_lr[i], 0), atomic_store(&del_ida[i], 0), atomic_store(&del_idb[i], 0); }
static int del_kind(const En *e, uint32_t *reason, uint64_t *lr) {   // (phase 0) the delete seen for this entry in the last 10 s
    int i = (int)(e - en_tab);
    uint64_t v = atomic_load(&del_seen[i]);
    *reason = (uint32_t)(v >> 16 & 0xff), *lr = atomic_load(&del_lr[i]);
    uint32_t age = coop_sess_frame_no() - (uint32_t)(v >> 32);
    if (!v || age >= 600) return DEL_NONE;
    if (atomic_load(&del_ida[i]) != e->id.a || atomic_load(&del_idb[i]) != ((uint64_t)e->id.b << 32 | e->epoch) || atomic_load(&del_seen[i]) != v) {
        atomic_fetch_add(&n_del_other_entry, 1);
        return DEL_NONE;
    }
    int k = (int)(v >> 24 & 0xff);
    if (k == DEL_AI && age >= DEL_AI_FRAMES) { atomic_fetch_add(&n_del_ai_late, 1); return DEL_NONE; }   // (the actor outlived its AI's delete)
    return k;
}
static void gone(En *e, const char *why) {
    row_send(0, ENM_GONE, e, 0);
    en_log_own(e, "let go: it rests", why);
    rest_add(e->id, e->epoch, e->hp, e->pose);
    en_free(e);
}

// The hand-over. An enemy fights the player of the game that runs it: no other
// player is noticed there. So an enemy this game runs is offered to the game of another player whose Link is within
// HAND_M of it and HAND_GAIN_M nearer to it than this game's: not in its first HAND_HOLD s with this game, not in the
// middle of an interrupt action (S 4.6), and not again for 10 s when that game did not take it. A player who strikes
// it gets it sooner: for 5 s after another player's hit the enemy is offered to that player's game while this game's
// Link is over HAND_FAR_M away, after 3 s with this game; so an enemy turns on the player who attacks it while its
// owner's player stands off (the rules' gate and budget: below). Never while a hit or a flinch is under way here:
// the flinch is the game's native partial ragdoll (facts/enemies.md 8), not an interrupt action, and it plays only on
// the actor of the game that applies the hit. Offered in the pass that applies the striker's hit, it played in the
// game that gave the enemy away and never in the striker's, where the enemy then ran (research R34 5b). So no offer
// while the entry has a hit not yet applied (pend_dmg, applied by en_hit_phase0 after this pass), a flinch asked of
// pre-calc and not yet handed to the ragdoll (EnCell.flinch), a flinch requested of the ragdoll and not yet started
// (rag+0x149 bit 0), or a ragdoll state other than none (rag+0x20); the first pass after the flinch ends offers it.
#define HAND_FAR_M 15.f
#define HAND_M 35.f
#define HAND_GAIN_M 6.f
#define HAND_HOLD 6
// (The struck rule had a margin instead, the striker's Link 1.5 m nearer: with "nearer at
// all" two Links striking from the same distance passed the enemy back and forth, the Lynel play's offers at 2.0 m and
// 2.0 m and the Hinox's five changes in 13 s at 4.0 m each [seen]. The gate below holds those: both Links in the fight.)
// In a fight both players stand in, the owner's player stays in it. The Lynel run of 2026-11-22 (build/run-place-lynel,
// the survey's Lynel place with the hand-over on; 59.9 fps) made 8 offers in 103 s, 5 inside 60 s, each to a Link 2.8
// to 20 m nearer while this game's own stood 5.5 to 27.7 m off; the Lynel charges from one Link to the other, so the
// nearer one changes every few seconds. In the tester's Lynel play (build/sessions/20261122-083744) 3 of 10 went to a
// striker farther off than this game's Link, which stood past 15 m. Each change is a take-over in the other game, with
// its restores and, there, a Lynel left standing [seen]. So an offer by distance or by a blow is made only while this
// game's Link is past HAND_FAR_M, out of the fight: by distance to a Link nearer than it by HAND_GAIN_M, by a blow to the
// striker wherever it stands within 80 m (an enemy turns on the player who strikes it from afar, an archer: edd71000;
// those were the play's 3 offers to a farther Link). And an enemy offered to one game HAND_BUDGET times in the last
// HAND_BUDGET_S seconds is not offered by either rule until the oldest of those is HAND_BUDGET_S + HAND_TAKE_S old,
// unless its player has left the place: this game's Link past HAND_M while the Link it goes to is within HAND_FAR_M, in
// the fight. (Past HAND_M alone let a roaming enemy through: a Molduga leaping and swimming 20 to 50 m between two Links
// 20 m apart stood 48.7 and 35.2 m from its owner's unmoved Link, two of five changes in 80 s, the survey's
// build/pass-lyn/Sandworm, 2026-11-22. With the Links that close, the enemy within HAND_FAR_M of one is never past HAND_M
// of the other.) The changes are timed where the other game takes the enemy, a moment after the offer; counted from the
// offers alone, that run's fourth change came 60 s after the first's offer and inside 60 s of its take: HAND_TAKE_S
// covers the take. The count is of offers to one game, each counted by the game that made it
// and the game it was for (hand_ns): a stand's offers go to everyone and are not counted, so menus spend none of it; a
// lifter's are (they are rare). Neither the stand's nor the lifter's offers are held by these rules.
#define HAND_BUDGET 3
#define HAND_BUDGET_S 60
#define HAND_TAKE_S 5
#define STEADY_HOLD_S 20
static int struck_any_test(void) {   // (TOTK_COOP_EN_TEST_HAND_STRUCK=1, below: a blow meets a hand-over whatever the rules)
    static int on = -1;
    if (on < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_HAND_STRUCK"); on = v && *v == '1'; }
    return on;
}
// An animal (PLAN.md "Animals: one world", design 8) notices only the Link of the game that runs it, by sight to 50 m
// (facts/horses-animals.md 7), so it is offered to a nearer player within HAND_AN_M, not HAND_M. A pack is run by one
// game: wolf orders are a noise and a dying wolf's message reaches predators within 30 m, both only among one game's
// animals (research animals/C 3). So an animal goes to the game that runs most of its pack (its mates: those of its own
// name within HAND_PACK_M of it, each counted for the game it was just offered to, else its owner's), offered there at
// once while that game runs more of them than this one, or as many and its player number is lower: the pack gathers in
// one game and never swaps both ways.
#define HAND_AN_M 50.f
#define HAND_PACK_M 30.f
static int pack_to(const En *e, uint64_t now) {
    uint64_t me = coop_ctr_me();
    int n[COOP_MAX_PLAYERS + 1] = {0}, mine = 1;   // (this one is this game's)
    for (int i = 0; i < EN_N; i++) {
        const En *f = &en_tab[i];
        if (!f->used || f == e || f->kind != e->kind || f->life != EN_LIVE || strcmp(f->name, e->name)) continue;
        float d = 0;
        for (int k = 0; k < 3; k++) d += (f->pose[k] - e->pose[k]) * (f->pose[k] - e->pose[k]);
        if (d > HAND_PACK_M * HAND_PACK_M) continue;
        uint64_t who = f->offered && !f->offer_all && now - f->offer_ns < 2 * SEC ? f->offer_to : f->owner;
        if (who == me) { mine++; continue; }
        int r = who ? coop_ctr_route(who) : 0;
        if (r > 0 && r <= COOP_MAX_PLAYERS) n[r]++;
    }
    int best = 0;
    for (int r = 1; r <= COOP_MAX_PLAYERS; r++) if (n[r] && (!best || n[r] > n[best])) best = r;
    if (!best || n[best] < mine || (n[best] == mine && best > coop_net_id())) return 0;
    return best;
}
static float hand_me[3], hand_them[COOP_MAX_PLAYERS][3];
static int hand_ids[COOP_MAX_PLAYERS], hand_n, hand_have_me;
// The place the distance hand-over measures from. A warp (a Yiga's TeleportMove: research notes coverage\play-1809-
// ambush-read.md, section 4) stands the actor one frame each at three or four spots 15 to 25 m from where it was before
// it lands, and in the tester's play of 2026-11-22 the hand-over offered a Yiga from one of those spots ("its Link is
// 15.8 m from it, this game's 22.0 m") and the new owner's AI began the warp again. So a step of HAND_WARP_M or more
// between two looks starts a warp, and until 0.75 s (HAND_WARP_NS) passes with no such step the place stays the last one before
// it; then it is where the warp landed.
#define HAND_WARP_M 10.0f
#define HAND_WARP_NS 750000000ull
static const float *hand_place(En *e, uint64_t now) {
    float d = 0;
    for (int k = 0; k < 3; k++) d += (e->pose[k] - e->hand_last[k]) * (e->pose[k] - e->hand_last[k]);
    if (!e->hand_have || now - e->look_ns > 500000000ull) e->hand_have = 1, memcpy(e->hand_at, e->pose, 12), e->warp_until_ns = 0;   // (no look for 0.5 s: a take-over, a load; begin again)
    else if (d >= HAND_WARP_M * HAND_WARP_M) {
        if (!e->warp_until_ns || now >= e->warp_until_ns) memcpy(e->hand_at, e->hand_last, 12);   // (the warp's start: its place before it)
        e->warp_until_ns = now + HAND_WARP_NS;
    } else if (!e->warp_until_ns || now >= e->warp_until_ns) e->warp_until_ns = 0, memcpy(e->hand_at, e->pose, 12);
    memcpy(e->hand_last, e->pose, 12), e->look_ns = now;
    return e->hand_at;
}

static void handover(En *e, uint64_t now) {
    int struck = e->hit_by_ns && now - e->hit_by_ns < 5 * SEC ? e->hit_by : 0;
    if (en_part_of(e, now) >= 0) return;   // (a part goes with its enemy: "An enemy's parts follow their enemy")
    {   // Test (TOTK_COOP_EN_TEST_OFFER_HOLD=<frames>[,<times>]): a Gloom swarm offered to the first other game that runs
        // once one of its hands here has held someone that many frames since its catch, at most <times> times (default
        // 1): a change of owner in the middle of a hold by a rule other than a stand, the moment the hands were run by two
        // games at once in build/gd-held (PLAN.md "The hands run by two games at once"); the hold's own release
        // (coop_enemy_swarm.c coop_swarm_held_phase0) is what is tested
        static int hon = -1, hfr, hmax = 1, hdone;
        if (hon < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_OFFER_HOLD"); hon = v && sscanf(v, "%d,%d", &hfr, &hmax) >= 1; }
        if (hon && hdone < hmax && !strncmp(e->name, "MiasmaSwarm", 11) && hand_n && peer[hand_ids[0]].ready && coop_sess_peer(hand_ids[0]) == COOP_SESS_RUNS) {
            int coop_swarm_held_frames(void);
            int held = coop_swarm_held_frames();
            if (held >= hfr) {
                int to = hand_ids[0];
                hdone++;
                e->offered = 1, e->offer_all = 0, e->offer_to = peer[to].inc, e->offer_ns = now, e->hit_by_ns = 0;
                row_send(to, ENM_OFFER, e, 0);
                rt_log("coop: en: own: %s %016llx/%u epoch %u offered to player %d (test: TOTK_COOP_EN_TEST_OFFER_HOLD, a hand here holding for %d frames)", e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, to, held);
                return;
            }
        }
    }
    {   // Test (TOTK_COOP_EN_TEST_OFFER_IN=<clip>,<clock>): offered to the first other game that runs, whatever the
        // distances, once its slot 0 plays that clip at that clock or later and it has been this game's 2 s: a
        // take-over in the middle of a move (the Molduga's leap, PLAN.md "The take-over resumes the owner's step")
        static int ton = -1;
        static char tname[40];
        static float tclk;
        if (ton < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_OFFER_IN"); ton = v && sscanf(v, "%39[^,],%f", tname, &tclk) == 2; }
        // (TOTK_COOP_EN_TEST_OFFER_HELD=1: offered the same way once it holds a beam, a held shot of its own Shooter, for the
        // held beam's end at a change of owner: coop_enemy_shot.c en_shot_end_held; slot 0 shows a Gleeok's body, not its
        // heads' beam clips)
        static int thon = -1;
        if (thon < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_OFFER_HELD"); thon = v && *v == '1'; }
        if (thon && hand_n && now - e->owner_ns >= 2 * SEC && peer[hand_ids[0]].ready && coop_sess_peer(hand_ids[0]) == COOP_SESS_RUNS) {
            int en_shot_held_n(uint64_t actor);   // coop_enemy_shot.c
            int held = e->actor ? en_shot_held_n(e->actor) : 0;
            if (held > 0) {
                int to = hand_ids[0];
                e->offered = 1, e->offer_all = 0, e->offer_to = peer[to].inc, e->offer_ns = now, e->hit_by_ns = 0;
                row_send(to, ENM_OFFER, e, 0);
                rt_log("coop: en: own: %s %016llx/%u epoch %u offered to player %d (test: TOTK_COOP_EN_TEST_OFFER_HELD, %d held shots)", e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, to, held);
                return;
            }
        }
        if (ton && hand_n && now - e->owner_ns >= 2 * SEC && peer[hand_ids[0]].ready && coop_sess_peer(hand_ids[0]) == COOP_SESS_RUNS) {
            char cmd[EN_SLOT_N][40];
            float clk[EN_SLOT_N];
            int ns = en_read_anim(e->actor, cmd, clk);
            if (ns && !strcmp(cmd[0], tname) && clk[0] >= tclk) {
                int to = hand_ids[0];
                e->offered = 1, e->offer_all = 0, e->offer_to = peer[to].inc, e->offer_ns = now, e->hit_by_ns = 0;
                row_send(to, ENM_OFFER, e, 0);
                rt_log("coop: en: own: %s %016llx/%u epoch %u offered to player %d (test: TOTK_COOP_EN_TEST_OFFER_IN, %s at %.1f)", e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, to, cmd[0], clk[0]);
                return;
            }
        }
    }
    const float *at = hand_place(e, now);   // (where it is for the distances: not a warp's passing spots)
    { int coop_mount_own_keep(const En *e); if (coop_mount_own_keep(e)) return; }   // (this game's player's own horse: kept here, coop_mount.c)
    if (!hand_have_me || !hand_n || now - e->owner_ns < (struck ? 3 : HAND_HOLD) * SEC || (!struck && now < e->no_offer_until_ns)) return;
    // A fight's owner held steady (PLAN.md, the tester's King Gleeok fight: about 23 changes in ten minutes, nearly all
    // by the blow rule, as a boss that flies 30 to 90 m around two Links keeps this game's Link past HAND_FAR_M; each
    // take-over restarted its AI).
    uint32_t fr = coop_sess_frame_no();
    EnCell *mc = e->cell >= 0 ? &en_map[e->cell] : NULL;
    uint32_t atk = mc ? atomic_load(&mc->atk_frame) : 0, prep = mc ? atomic_load(&mc->prep_frame) : 0, fire = mc ? atomic_load(&mc->fire_frame) : 0;
    // (in this game's fight: this player took its life in the last 10 s, or it targets this Link while this player
    // acts, a blow of this Link's on anything in the last 30 s and this game not in a menu. An enemy that targets a Link
    // in a menu, dead or idle, while the other player fights it, is not held by it: the review of c83f5203)
    uint64_t coop_contact_link_blow_ns(void);   // coop_contact.c
    uint64_t lb = coop_contact_link_blow_ns();
    int coop_stood_for_ms(void);   // coop_players.c
    int acting = lb && now >= lb && now - lb < 30 * SEC && coop_stood_for_ms() < 0;
    int fight = (e->mine_hit_ns && now - e->mine_hit_ns < 10 * SEC) || (acting && e->tgt_me_ns && now - e->tgt_me_ns < 10 * SEC);
    int attacking = (atk && fr - atk < 60) || (fire && fr - fire < 60) || (prep && (int32_t)(prep - fire) > 0 && fr - prep < 300);
    float dm = 0, best = 1e30f;
    int to = 0;
    for (int k = 0; k < 3; k++) dm += (at[k] - hand_me[k]) * (at[k] - hand_me[k]);
    dm = sqrtf(dm);
    for (int i = 0; i < hand_n; i++) {
        float d = 0;
        for (int k = 0; k < 3; k++) d += (at[k] - hand_them[i][k]) * (at[k] - hand_them[i][k]);
        d = sqrtf(d);
        if (struck ? hand_ids[i] == struck : d < best) best = d, to = hand_ids[i];
    }
    int an = en_kind_animal(e->kind), pk = an && !struck ? pack_to(e, now) : 0;
    if (pk > 0 && pk <= COOP_MAX_PLAYERS) {   // (its pack's game: HAND_PACK_M above)
        for (int i = 0; i < hand_n; i++)
            if (hand_ids[i] == pk) {
                float d = 0;
                for (int k = 0; k < 3; k++) d += (e->pose[k] - hand_them[i][k]) * (e->pose[k] - hand_them[i][k]);
                best = sqrtf(d), to = pk;
            }
    } else pk = 0;
    float reach = struck ? 80.f : an ? HAND_AN_M : HAND_M;
    // (each return before the margin's own clears its start, so the margin's 2 s are 2 s without a break: the lead's
    // review of 77816a86)
    if (!to || !peer[to].ready || (!pk && best >= reach) || coop_sess_peer(to) != COOP_SESS_RUNS) { e->near_since_ns = 0; return; }   // (a blow from afar counts: an arrow)
    {   // (one owner, two targets, coop_enemy_copy.c: an enemy whose slot 0 names another player's stand-in already fights
        // that player here, so no nearness offer moves it away mid-fight; a blow's offer stays)
        extern _Atomic uint32_t en_two_held;
        // (and with the struck turn on, an enemy struck by another player that fights that player here (slot 0 names its
        // stand-in: coop_enemy_copy.c two_choose) is not offered to it either: its flinch is its own here (blows whole),
        // and the offer would only change its owner. An animal's struck offer stays: an animal notices only its own
        // game's Link, so its reaction can run only where the striker is.)
        extern _Atomic uint32_t en_two_struck_held;
        if (struck && !en_kind_animal(e->kind) && e->tgt_cur == (uint8_t)(1 + struck)) {
            static uint64_t sheld_ns[EN_N];
            int ix = (int)(e - en_tab);
            if (ix >= 0 && ix < EN_N && now - sheld_ns[ix] > 10 * SEC) sheld_ns[ix] = now, atomic_fetch_add(&en_two_struck_held, 1);
            e->near_since_ns = 0;
            return;
        }
        if (!struck && e->tgt_cur && e->tgt_cur != 0xff && e->tgt_cur - 1 != coop_net_id()) {
            static uint64_t held_ns[EN_N];   // (counted once an enemy in 10 s)
            int ix = (int)(e - en_tab);
            if (ix >= 0 && ix < EN_N && now - held_ns[ix] > 10 * SEC) held_ns[ix] = now, atomic_fetch_add(&en_two_held, 1);
            e->near_since_ns = 0;
            return;
        }
    }
    // (An enemy that has noticed nobody goes to a Link that walks up to it, however near this game's stands. It notices its
    // own game's Link alone: a stand-in is in no enemy's sight list, and its terror does not pass the notice's affiliation
    // test (two-player-fight.md 8), so behind this game's Link at 12 m, or within 20 s of a claim, the other player stood in
    // front of it and it did nothing (PLAN.md D116). No fight is moved: slots 0 and 6 name nobody. The margin, its 2 s, the
    // 6 s since a change and the budget stay.)
    int en_idle_here(uint64_t actor);   // coop_enemy_copy.c
    int idle = !struck && !an && best <= HAND_FAR_M && !e->tgt_cur && en_idle_here(e->actor);
    {   // (its player left the place for the other's fight: only the attack waits)
        int gone = dm > HAND_M && best <= HAND_FAR_M;
        if (!gone && !idle && now - e->owner_ns < STEADY_HOLD_S * SEC) { e->near_since_ns = 0; return; }   // (a hold after any change: 20 s)
        if (!gone && fight && !(struck && (an || struck_any_test()))) { e->near_since_ns = 0; return; }   // (this game's player is in its fight: it stays; a struck animal goes: below)
        if (attacking) { e->near_since_ns = 0; return; }   // (no change mid-attack or mid-aim, nor 1 s after)
    }
    // Test (TOTK_COOP_EN_TEST_HAND_STRUCK=1): an enemy struck by another game's player is offered to it whatever the
    // distances, so a blow meets a hand-over (coop_enemy_hit.c, "A hand-over's life")
    static int struck_any = -1;
    if (struck_any < 0) { const char *v = cfg_get("TOTK_COOP_EN_TEST_HAND_STRUCK"); struck_any = v && *v == '1'; }
    // An animal struck by another game's player is offered to that game even with this game's Link near: an animal
    // notices only its own game's Link (design 8), so its reaction to the blow, a Kokko's count to its anger and the
    // swarm at the one who struck it, can run only where the striker is (coop_enemy_hit.c, a blow of no damage). But not
    // while this game's own Link strikes it too (a blow of this Link's in the last AN_STRUCK_HOLD_S with this Link within
    // AN_STRUCK_NEAR_M of it): two players taking turns would pass it back and forth every 3 s (the lead's review of
    // f13bead54). Then it stays here, and its anger and swarm are at this game's Link, the one its own AI notices; the
    // offers held back are counted.
    #define AN_STRUCK_HOLD_S 4
    #define AN_STRUCK_NEAR_M 8.f
    if (struck && an && !pk && lb && now >= lb && now - lb < AN_STRUCK_HOLD_S * SEC && dm <= AN_STRUCK_NEAR_M) {
        static _Atomic uint32_t n_held;
        uint32_t k = atomic_fetch_add(&n_held, 1) + 1;
        if (k <= 20 || !(k % 100))
            rt_log("coop: en: hand: %s %016llx struck by player %d is kept here: this game's Link struck it too, %.1f s ago, %.1f m off (%u offers held so far)", e->name,
                   (unsigned long long)e->id.a, struck, (now - lb) / 1e9, dm, k);
        e->near_since_ns = 0;
        return;
    }
    if (!pk && !(struck && (struck_any || an)) && ((dm <= HAND_FAR_M && !idle) || (!struck && best + HAND_GAIN_M >= dm))) { e->near_since_ns = 0; return; }   // (this Link out of the fight; by distance the other nearer: above)
    if (!struck && !pk) {   // (the steady rule's margin: nearer by a third of this game's distance at least, for 2 s running)
        float gain = dm / 3 > HAND_GAIN_M ? dm / 3 : HAND_GAIN_M;
        if (best + gain >= dm) { e->near_since_ns = 0; return; }
        if (!e->near_since_ns) e->near_since_ns = now;
        if (now - e->near_since_ns < 2 * SEC) return;
    }
    {   // (the owner's budget of changes: HAND_BUDGET above)
        uint64_t oldest = ~0ull;
        int recent = 0;
        for (int k = 0; k < 3; k++)
            if (e->hand_ns[k] && now - e->hand_ns[k] < (uint64_t)(HAND_BUDGET_S + HAND_TAKE_S) * SEC) { recent++; if (e->hand_ns[k] < oldest) oldest = e->hand_ns[k]; }
        int left = dm > HAND_M && best <= HAND_FAR_M;   // (its player has left the place, the other's in the fight: above)
        if (recent >= HAND_BUDGET && !left) {
            static int said;   // (once per enemy and epoch, as the held offer's line)
            static uint64_t said_id;
            static uint32_t said_ep;
            if ((said_id != e->id.a || said_ep != e->epoch) && said++ < 60)
                said_id = e->id.a, said_ep = e->epoch,
                rt_log("coop: en: own: %s %016llx/%u epoch %u kept from player %d for %.0f s: offered to one game %d times in %d s (its Link %.1f m from it, this game's %.1f m)",
                       e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, to, (double)(oldest + (uint64_t)(HAND_BUDGET_S + HAND_TAKE_S) * SEC - now) / SEC, recent, HAND_BUDGET_S + HAND_TAKE_S, best, dm);
            return;
        }
    }
    uint8_t status = 0;
    uint64_t bsa = en_bsa(e->actor);
    if (bsa && coop_rd(bsa + 0x26a8, &status, 1) && (status == 1 || status == 2)) return;
    {   // (no hit, flinch or ragdoll under way: see above)
        uint64_t rag = coop_rd_ptr(en_comps(e->actor) + 0x3e8);
        int32_t rs = 0;
        uint8_t rq = 0;
        if (rag) coop_rd(rag + 0x20, &rs, 4), coop_rd(rag + 0x149, &rq, 1);
        int flinch = e->cell >= 0 && atomic_load(&en_map[e->cell].flinch);
        int owed = en_blow_hold_on() && en_blow_owed(e->id, e->actor);   // (a blow sent whole waits here: coop_enemy_hit.c, "A hand-over's life")
        if (e->pend_dmg || owed || flinch || (rq & 1) || rs) {
            static int said;   // (not again for the enemy and epoch last said: this is asked every frame while a flinch lasts)
            static uint64_t said_id;
            static uint32_t said_ep;
            if ((said_id != e->id.a || said_ep != e->epoch) && said++ < 60)
                said_id = e->id.a, said_ep = e->epoch, rt_log("coop: en: own: %s %016llx/%u epoch %u not offered to player %d yet: a hit of %d waiting, a blow waiting %d, a flinch asked %d, requested of the ragdoll %d, ragdoll state %d", e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, to, e->pend_dmg, owed, flinch, rq & 1, rs);
            return;
        }
    }
    // Nor while it is not drawn: a Wizzrobe handed over in its unseen flight stayed in it for good in the game that
    // took it (its graphs there started from nothing in the middle of the warp; a play session, 2026-11-16).
    if (e->cur.hide & 3) return;   // (bit 2, its AI asked it drawn, is no hide: coop_enemy_copy.c "The AI's hide")
    // Nor while it is lifted, carried or thrown (its Liftable state above 0): its lift is this game's lifter's, and its
    // copies follow it by this game's states (ENM_LIFT gave it here for that).
    if (lift_state_of(e->actor) > 0) return;
    // Nor a Gloom Hands swarm while one of its hands is in a hold: a hold torn across games
    // would leave its stand-in seated on a hand no game holds it with (coop_enemy_swarm.c).
    { int coop_swarm_holding(void); if (!strncmp(e->name, "MiasmaSwarm", 11) && coop_swarm_holding()) return; }
    e->offered = 1, e->offer_all = 0, e->offer_to = peer[to].inc, e->offer_ns = now, e->hit_by_ns = 0;
    row_send(to, ENM_OFFER, e, 0);
    e->hand_ns[e->hand_w++ % 3] = now;   // (the budget's count: HAND_BUDGET)
    rt_log("coop: en: own: %s %016llx/%u epoch %u offered to player %d (its Link is %.1f m from it, this game's %.1f m; %s, %s; attack armed %d frames ago, shot prepared %d, shot %d%s)",
           e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, to, best, dm, struck ? "by its blow" : "by distance", fight ? "this game's player in its fight" : "this game's player out of its fight",
           atk ? (int)(fr - atk) : -1, prep ? (int)(fr - prep) : -1, fire ? (int)(fr - fire) : -1, pk ? "; with its pack" : "");
}

// ---- An animal goes to the nearer player's game (the lead's decision of 2026-11-25, after the behaviour tour's beh-p4
// runs). An animal its own game parked was offered to every game once its runner stopped ("this game no longer runs it",
// own_pass), and the first game that ran it took it, nearer or not: Fox_A 17e725da in build/beh-p4-unarmed-bokoblin,
// parked by game B's own AI 34.8 m from B's Link (ModelOnlyLOD_Wait, brain verb 18, the reduced body on 61 of 61 calc
// entries, no AS_update), went to game A, whose copy ran and whose Link was 70.6 m off; A's AI ran it a second (its four
// FootSteps, which B's copy never made) and parked it again. So for an animal:
// - one this game no longer runs while its actor lives here is offered only to a running game whose Link is nearer by
//   AN_GAIN_M, and kept here with none: an offer to every game that no nearer one took would rest in 2 s, and the first
//   game to run it would claim it, the farther one among them;
// - one this game runs but leaves still for AN_STILL_NS (an_still: the reduced body or its LOD's thinning mask on every
//   calc entry, and no AS_update, ours or the game's) is offered so too;
// The rule is the offering game's: the game an offer to it alone goes to takes it as before. An offer to every game
// still comes for an animal whose actor is gone in its owner's game (and in that game's menu or load, as for any enemy),
// and any game takes it: its owner has no actor to run, and a farther game refusing it would claim it all the same once
// it rested 2 s, as the first game to run it.
// Not a horse this game's actor sits on or its player's own horse (coop_mount_keep, coop_mount_own_keep), nor what this
// Link stands on, nor one with a blow or a lift under way. The offers' budget is the hand-over's (HAND_BUDGET), and the
// offer's line is the hand-over's own ("offered to player N"), which check.py counts as a hand-over to a nearer player.
// Counted in the kept and offered lines.
#define AN_GAIN_M 6.f
#define AN_STILL_NS 1000000000ull
static _Atomic uint32_t n_an_kept, n_an_offered;
int en_touched_here(const En *e);   // (below)
static int an_rule(const En *e) {
    int coop_mount_own_keep(const En *e);   // coop_mount.c: this game's player's own horse
    return en_kind_animal(e->kind) && !coop_mount_keep(e) && !coop_mount_own_keep(e) && !en_touched_here(e);
}
// The running game whose Link is nearest the animal, when it is nearer than this game's by gain: its peer id, else 0;
// the two distances out.
static int an_nearer(const En *e, float gain, float *dme, float *dthem) {
    float dm = 0, best = 1e30f;
    int to = 0;
    *dme = *dthem = -1;
    if (!hand_have_me) return 0;
    for (int k = 0; k < 3; k++) dm += (e->pose[k] - hand_me[k]) * (e->pose[k] - hand_me[k]);
    dm = sqrtf(dm);
    for (int i = 0; i < hand_n; i++) {
        int id = hand_ids[i];
        if (id <= 0 || id > COOP_MAX_PLAYERS || !peer[id].ready || coop_sess_peer(id) != COOP_SESS_RUNS) continue;
        float d = 0;
        for (int k = 0; k < 3; k++) d += (e->pose[k] - hand_them[i][k]) * (e->pose[k] - hand_them[i][k]);
        d = sqrtf(d);
        if (d < best) best = d, to = id;
    }
    *dme = dm, *dthem = to ? best : -1;
    return to && best + gain < dm ? to : 0;
}
// (run here) Its game has left its clip still for AN_STILL_NS (coop_enemy_copy.c clip_drive's own_live_ns)
static int an_still(const En *e, uint64_t now) {
    if (e->cell < 0 || atomic_load(&en_map[e->cell].state) != EM_OWNED) return 0;
    uint64_t lv = atomic_load_explicit(&en_map[e->cell].own_live_ns, memory_order_relaxed);
    return lv && now > lv && now - lv >= AN_STILL_NS;
}
// Offered to that game alone, as the hand-over offers (handover's end), when nothing holds it here: 1 offered
static int an_offer(En *e, int to, uint64_t now, const char *why, float dm, float best) {
    if (e->pend_dmg || (en_blow_hold_on() && en_blow_owed(e->id, e->actor)) || (e->cell >= 0 && atomic_load(&en_map[e->cell].flinch)) || lift_state_of(e->actor) > 0) return 0;
    int recent = 0;
    for (int k = 0; k < 3; k++)
        if (e->hand_ns[k] && now - e->hand_ns[k] < (uint64_t)(HAND_BUDGET_S + HAND_TAKE_S) * SEC) recent++;
    if (recent >= HAND_BUDGET) return 0;
    e->offered = 1, e->offer_all = 0, e->offer_to = peer[to].inc, e->offer_ns = now, e->hit_by_ns = 0;
    row_send(to, ENM_OFFER, e, 0);
    e->hand_ns[e->hand_w++ % 3] = now;
    uint32_t n = atomic_fetch_add(&n_an_offered, 1) + 1;
    rt_log("coop: en: own: %s %016llx/%u epoch %u offered to player %d (its Link is %.1f m from it, this game's %.1f m; an animal %s; %u so offered)",
           e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, to, best, dm, why, n);
    return 1;
}

// ---- A taker beyond the enemy's keep range (the lead's item of 2026-11-25, moblin-builder's read of the survey's
// build/beh-e1b-one-hand): game A's world stood and it offered its enemies to every game ("this game's world stands");
// game B took three camp Guard Juniors 176 m from its Link, its own game deleted them as far 2 s later (reason 3, from
// main+0x2fd080), and A took them back 9 s after: for those 9 s the enemies had no actor in B, and A's bow Bokoblin's
// prepares had nothing to replay on. An actor's far delete comes when every observer is beyond its range (keep_range_of:
// the far test main+0x265928, read for any actor, placed or made; [inferred: that the enemy classes keep that test, the
// default of their virtual +0x2b0, as the 176 m delete of 160 m Juniors and an Insect_H, 55 m, deleted at 58 m by the
// same caller (build/beh-p4-unarmed-bokoblin) fit]). So the game that is to take an enemy offered to it, or whose
// owner has been paused or is in a load, takes it only while its own Link is within that range of its actor here;
// beyond it, the enemy stays with its owner (an offer refused here rests or goes to another game). And a game in range
// waits TAKE_NEAR_NS while another running player's Link, not the owner's, is nearer and in range too, so the nearest
// game takes it. That nearer game counts only when it has an actor to take: no game knows another's actors, so a placed
// enemy counts (its placement makes it in every game near it), and one made at run time only within REMAKE_M of that
// game's Link (remake_pass makes it there; beyond, it may have none, and the wait would only hold the take). A placed
// one that game lacks all the same still holds the take TAKE_NEAR_NS. Animals and enemies alike; an actor whose range
// is not read is taken as before. Counted. Returns 0 take, 1 not (beyond its
// range), 2 not yet (a nearer game first).
#define TAKE_NEAR_NS 750000000ull
#define REMAKE_M 60.f   // (remake_pass)
static int take_far(const En *e, uint64_t now, int owner_id, uint64_t due_ns) {
    float p[3], range;
    if (e->cell < 0 || !hand_have_me || !en_alive(e->actor, e->gen) || !coop_rd(e->actor + COOP_ACTOR_POS, p, 12) || !((range = keep_range_of(e->actor)) > 0)) return 0;
    float dm = 0;
    for (int k = 0; k < 3; k++) dm += (p[k] - hand_me[k]) * (p[k] - hand_me[k]);
    dm = sqrtf(dm);
    static _Atomic uint32_t n_far, n_wait;
    if (dm > range) {
        static Enid said_id[EN_N];
        static uint32_t said_ep[EN_N];
        int ix = (int)(e - en_tab);
        if (!enid_eq(said_id[ix], e->id) || said_ep[ix] != e->epoch) {   // (said once per entry and epoch)
            said_id[ix] = e->id, said_ep[ix] = e->epoch;
            uint32_t n = atomic_fetch_add(&n_far, 1) + 1;
            if (n <= 40 || !(n % 200))
                rt_log("coop: en: own: %s %016llx/%u epoch %u not taken from player %d: this game's Link %.0f m from it, beyond its keep range %.0f m (%u so held)",
                       e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, owner_id, dm, range, n);
        }
        return 1;
    }
    if (now - due_ns >= TAKE_NEAR_NS) return 0;
    for (int i = 0; i < hand_n; i++) {
        int id = hand_ids[i];
        if (id == owner_id || id <= 0 || id > COOP_MAX_PLAYERS || !peer[id].ready || coop_sess_peer(id) != COOP_SESS_RUNS) continue;
        float d = 0;
        for (int k = 0; k < 3; k++) d += (p[k] - hand_them[i][k]) * (p[k] - hand_them[i][k]);
        if (d < dm * dm && d <= range * range && (e->id.b != EN_RT || d <= REMAKE_M * REMAKE_M)) { atomic_fetch_add(&n_wait, 1); return 2; }
    }
    return 0;
}

// A game whose world stands (a menu) offers every enemy it runs to every game once it has stood STAND_OFFER_MS, from
// the moment its clock and its Link last moved (coop_players.c coop_stood_for_ms). Its states then hold the enemy where
// it stood, and each other game shows that until it takes the enemy over or the owner runs again: in the tester's
// replay of the camp (build/play4) B's copies stood 1.5 s, and the Dark Bokoblin 4.1 s, which the tester saw. The "no
// longer runs it" offer below comes 2.0 s into a stand (no graph runner for 90 frames, then half a second), and up to
// 10 s later after a take (no_offer_until_ns: the Dark Bokoblin's). The limit weighs a hand-over at each short stand
// against the freeze: of the 48 stands timed in the play1 to play4 logs (each "this Link is paused" to "runs"), 14
// were under 0.75 s and keep their owner; each longer one hands over, and its copies stand about STAND_OFFER_MS plus
// the offer's passage (0.03 to 0.07 s on one PC), under the mismatch checker's 1 s (tools/coop/check.py, freezes). A
// game whose own world stands takes nothing offered: it would run nothing it took (four play4 stands came in both
// games within 50 ms).
#define STAND_OFFER_MS 750

// ---- What this game's Link stands on or climbs is this game's (PLAN.md "A Link flung off the fort Talus at a
// take-over", design (a); spec 4.6's mount rule widened). The Talus play: game 2 offered the fort Talus by distance to
// game 1, whose Link stood on it; game 1's first own frames threw its Link at 156 m/s. Only the game whose Link touches
// an enemy has that Link and the enemy's bodies in one physics world; a copy's bodies are teleported and carry no one.
// So the entry this Link stands on or climbs (coop_enemy_copy.c en_touch_scan, held 1 s after its last contact; a
// part's enemy for a part) is not offered by distance, by a blow or to a lifter while this game runs it, and is claimed
// by this game after TOUCH_CLAIM_NS of unbroken contact while another game runs it, unless that game states that its own
// Link touches it (EnState.gb bit 1): two Links on one enemy leave it with its owner.
// That statement is read from the newest state of the current owner and epoch (owner_touch), never from show_gb, which
// holds what this game last played as a copy: in a game that has just lost the enemy it is the state of the owner
// before it, and for a game that had taken it by touch its bit 1 was clear by construction. The Talus
// (Enemy_Golem_Junior) at a 150 ms round trip (build/inet-150g, Golem) changed owner 12 times in one run, 6 of them so:
// "another game's now" followed in the same pass, no state taken between, by "taken over by this game (this game's
// Link stands on it)", its Link still on it, in both games (one in build/inet-150, none in the LAN and 80 ms runs).
// The other 6 are takes by the rule: each came after the owner's Link had been off the Talus 1 s ("this Link is off",
// its bit cleared so) while this game's Link stood on it unbroken (read 2026-11-25 from both games' touch and own
// lines). Each touch take is now logged with the owner's newest state (own_pass).
// Until a state of the new epoch comes the owner's touch is not known and nothing is claimed by touch, for at most
// OWNER_TOUCH_WAIT_NS: within EN_SEEN_M an owner states an enemy every frame (coop_enemy_copy.c, the send rule), so its
// first state comes one way of the link after its claim; an owner that states nothing for that long states no touch.
// What stays: a Link that lands on an enemy after another game's Link still claims it if the owner's touch bit has not
// reached this game TOUCH_CLAIM_NS after the landing, the newest state being one way of the link old (75 ms at a
// 150 ms round trip, plus its jitter), against 100 ms.
#define TOUCH_CLAIM_NS 100000000ull
#define OWNER_TOUCH_WAIT_NS 1000000000ull
// 1: the owner states its own Link's touch, or its first state since the change has not come yet; 0: it states none.
static int owner_touch(const En *e, uint64_t now) {
    if (e->snap_w) return (e->st[(e->snap_w - 1) % EN_SNAP_N].gb & 2) != 0;   // (the ring takes only the current epoch's states: coop_enemy_copy.c)
    return now - e->owner_ns < OWNER_TOUCH_WAIT_NS;
}
// 1: the owner's newest state of this epoch states it lifted, carried or thrown (its Liftable state above 0, EnState.lift).
// Such an enemy is its lifter's game's (ENM_LIFT gave it there; the offer by distance holds it the same way, offer_to):
// this game's Link touching it does not claim it. The behaviour tour's unarmed-bokoblin record: B's Link lifted the
// Bokoblin_Middle dfd5a7b4 (B took it at A's offer, its Liftable state 2 at 97903.2), A's Link touched it 118 ms and
// A took it by touch at 97903.66; B's lifter carried B's actor, now a copy, 6 m up off its owner's place for a second
// and it then jumped 8.5 m back to it (check.py: stutter 2.3x, error max 8.8 m, the old owner's view back 2.75 m).
// Only a state under OWNER_LIFT_AGE_NS old counts: a paused or silent owner's last lifted state would otherwise keep the
// enemy from this game's touch until the paused take-over (the lead's review of b54d530db).
#define OWNER_LIFT_AGE_NS 1000000000ull
static int owner_lifted(const En *e, uint64_t now) {
    if (!e->snap_w || !e->st_new_ns || now - e->st_new_ns > OWNER_LIFT_AGE_NS) return 0;
    uint8_t l = e->st[(e->snap_w - 1) % EN_SNAP_N].lift;
    return (l & 0x80) && (l & 0x7f) > 0 && (l & 0x7f) < 16;
}
// The precedence of the ownership rules for an enemy (the review of cbc1408b): this game's Link's touch first, then a
// rider going with its platform, then the fight and the steady rule, then distance. A rider follows its root platform:
// the chain of what it stands on walked up to the enemy that stands on none (at most 4 steps), refused when it comes
// back on itself (A on B in one game and B on A in the other would pass the two back and forth). Only while the root's
// owner is available: this game, or a peer that runs (or has been paused under 60 s, known); else the normal rules.
static En *rider_root(En *e) {
    int en_rider_platform(const En *p, Enid *pid);   // coop_enemy_copy.c
    En *seen[6] = {e}, *cur = e;
    int n = 1;
    for (int k = 0; k < 4; k++) {
        Enid pid;
        if (!en_rider_platform(cur, &pid)) break;
        En *pl = en_find(pid);
        if (!pl || pl->life != EN_LIVE) break;
        for (int i = 0; i < n; i++) if (seen[i] == pl) return NULL;   // (a cycle: no platform to follow)
        seen[n++] = pl, cur = pl;
    }
    return cur == e ? NULL : cur;
}
static int owner_available(const En *pl, uint64_t me, uint64_t now) {
    if (pl->owner == me) return 1;
    int id = en_peer_id(pl->owner), ps = id ? coop_sess_peer(id) : COOP_SESS_GONE;
    return ps == COOP_SESS_RUNS || (ps == COOP_SESS_PAUSED && peer[id].paused_ns && now - peer[id].paused_ns < 60 * SEC);
}
static int16_t tch_idx = -1;   // (own_pass) the entry this Link touches, -1 none
static uint64_t tch_since;
static int tch_climb_now;
static void touch_resolve(uint64_t now) {
    uint64_t en_touch_raw(uint64_t now, uint64_t *first_ns, int *climb);   // coop_enemy_copy.c
    uint64_t f = 0;
    int cl = 0;
    uint64_t a = en_touch_raw(now, &f, &cl);   // (f: the current unbroken contact's start, 0 when held only)
    EnCell *m = a ? en_cell_of(a) : NULL;
    int16_t i = m ? atomic_load(&m->en) : (int16_t)-1;
    tch_idx = -1;
    if (i >= 0 && en_tab[i].used && en_tab[i].life == EN_LIVE) {
        int p = en_part_of(&en_tab[i], now);
        tch_idx = p >= 0 ? (int16_t)p : i;
    }
    tch_since = f, tch_climb_now = cl;
}
int en_touched_here(const En *e) { return tch_idx >= 0 && e == &en_tab[tch_idx]; }

// Every entry against this game's actors and the peers' states (S 4.4 to 4.6).
static int swarm_word_held(const En *e) { int coop_swarm_word_held(const char *name); return coop_swarm_word_held(e->name); }
static void own_pass(uint64_t now, uint32_t frame) {
    int coop_stood_for_ms(void);   // coop_players.c
    int stood_ms = coop_stood_for_ms();
    // (the frame this pass first saw the stand: an enemy whose graph runner was entered since then still runs here,
    // whatever the clock says; one is entered every frame for an enemy in a fight)
    static uint32_t stand_frame;
    if (stood_ms < 0) stand_frame = 0;
    else if (!stand_frame) stand_frame = frame ? frame : 1;
    uint64_t me = coop_ctr_me(), link = coop_player_actor();
    hand_have_me = link && coop_rd(link + COOP_ACTOR_POS, hand_me, 12);
    hand_n = coop_player_positions_ids(hand_them, hand_ids, COOP_MAX_PLAYERS);
    coop_mount_scan();   // who of this game sits on what (coop_mount.c)
    touch_resolve(now);   // what this Link stands on or climbs (above)
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->life == EN_UNSYNCED) continue;
        if (e->cell >= 0 && (!en_alive(e->actor, e->gen) || atomic_load(&en_map[e->cell].en) != i)) cell_unbind(e);
        int r = runs(e, frame);
        // (this game's world stands for this enemy: no runner of it entered since this pass first saw the stand)
        // (and no hit of another game's waiting: it is applied after this pass, en_hit_phase0, and an offer in the
        // pass that applies one left its flinch in the game that gave the enemy away, research R34 5b)
        int stands = stood_ms >= STAND_OFFER_MS && e->cell >= 0 && !e->pend_dmg && !(en_blow_hold_on() && en_blow_owed(e->id, e->cell >= 0 ? e->actor : 0)) && (int32_t)(stand_frame - atomic_load(&en_map[e->cell].run_frame)) > 0;
        if (e->owner == me) {
            if (e->cell >= 0 && atomic_load(&en_map[e->cell].state) == EM_HELD && now >= e->hold_until_ns) atomic_store(&en_map[e->cell].state, EM_OWNED);
            if (e->cell >= 0) e->hp = en_hp_of(e->actor), en_pose_of(e->actor, e->pose);
            {   // (for the steady rule, "A fight's owner held steady": it targets this game's Link, this game's player takes its life;
                // nothing carried from before this game took it, as its life before was another game's)
                if (e->steady_epoch != e->epoch || e->steady_owner != e->owner) e->steady_epoch = e->epoch, e->steady_owner = e->owner, e->hp_prev = e->hp, e->mine_hit_ns = 0, e->tgt_me_ns = 0, e->menu_hold_ns = 0, e->near_since_ns = 0;   // (once per ownership, however late its first pass: the review of 429564c5)
                if (e->tgt_cur && e->tgt_cur == 1 + coop_net_id()) e->tgt_me_ns = now;
                uint64_t coop_contact_link_blow_ns(void);   // coop_contact.c
                uint64_t lb = coop_contact_link_blow_ns();
                if (e->hp_prev > 0 && e->hp < e->hp_prev && lb && now >= lb && now - lb < SEC / 2) e->mine_hit_ns = now;
                e->hp_prev = e->hp;
            }
            if (e->life == EN_DYING && e->cell < 0) { en_dead(e, "its actor is gone"); continue; }
            {   // A holder or reserve child's death ends in its sleep, and its next use wakes the same actor: a Talus's
                // thrown arm asks its own death at its landing, its death table puts it back to sleep, and the next
                // throw's prepare wakes it (research enemy/moves Talus-arms.md 2 and 5). Awake again with no death word,
                // it lives again here and in the other games (coop_enemy_hit.c en_reserve_woke). Its entry stayed
                // "dying" for the rest of the survey's talus-throw run: the copy, woken by the replayed prepare, was
                // asked its death again and slept while its owner's arm was thrown (PLAN.md "The survey's forced moves").
                int en_reserve_woke(En *e);   // coop_enemy_hit.c
                if (e->life == EN_DYING && en_reserve_woke(e)) continue;
            }
            if (e->life != EN_LIVE) continue;
            int rider_held = 0;   // (and a rider on such an enemy, as it goes with its platform: the fort run's lookouts went to B at each of A's menus and came back)
            if (stands) {
                int en_rider_platform(const En *p, Enid *pid);   // coop_enemy_copy.c
                Enid pid;
                En *pl = en_rider_platform(e, &pid) ? en_find(pid) : NULL;
                rider_held = pl && pl != e && pl->owner == me && en_touched_here(pl);
            }
            if (stands && (en_touched_here(e) || rider_held)) {   // (what this Link stands on or climbs stays this game's through its menu, as a
                // ridden mount: the lead's decision (i), 2026-11-23; logged with its length, for the checker)
                if (!e->menu_hold_ns) {
                    e->menu_hold_ns = now;
                    en_log_own(e, "held through this game's menu", rider_held ? "it stands on what this game's Link stands on or climbs" : "this game's Link stands on or climbs it");
                }
                continue;
            }
            if (e->menu_hold_ns && !stands) {
                char why[64];
                snprintf(why, sizeof why, "after %.1f s", (double)(now - e->menu_hold_ns) / SEC);
                en_log_own(e, "menu hold ended", why);
                e->menu_hold_ns = 0;
            }
            {   // (a Gloom swarm and its hands whose hand holds someone: kept through this game's stand, the hold pausing
                // with its world, as a ridden mount; step 3 of PLAN.md "The Gloom Hands", the lead's decision, 2026-11-23.
                // The same rule as the menu hold of what this game's Link stands on, touch_claims)
                int coop_swarm_keep_through_stand(const char *name);
                static uint8_t kept[EN_N];
                int i = (int)(e - en_tab);
                if (stands && coop_swarm_keep_through_stand(e->name)) {
                    if (!kept[i]) kept[i] = 1, en_log_own(e, "held through this game's stand", "one of its hands holds someone");
                    continue;
                }
                if (kept[i] && !stands) kept[i] = 0, en_log_own(e, "stand hold ended", "this game runs again");
            }
            {   // (an animal its own AI asked deleted: offered to no game, by distance, with its pack or as this game's world
                // stands, while its actor runs on and after; its owner ends it in every game, coop_animal.c ENM_AN_LEFT. Only
                // the not-run offer was held back: a doe its AI asked deleted went to the other game with its pack while it
                // still ran here, and that game ran it 21 s after its owner's was gone, build/survey-animals-r8-Animals_Deer)
                int coop_an_leaving(const En *e);
                if (coop_an_leaving(e)) {
                    if (e->offered) e->offered = 0, e->offer_to = 0, e->offer_all = 0, en_log_own(e, "offer withdrawn", "its own AI asked it deleted");
                    continue;
                }
            }
            if (stands && !coop_mount_keep(e)) {   // offered to every game at once (above; not a horse this game's actor
                // sits on, whose rider is in the menu: coop_mount.c). Not held for a ragdoll: one does not move on
                // while the world stands, and this game's copy is recovered at the switch (en_apply_owner). Nor kept
                // back for 10 s after a take: that keeps two running games from passing an enemy back and forth.
                if (e->offered && e->offer_to) e->offered = 0, e->offer_to = 0;   // (an offer to a nearer player gives way)
                if (!e->offered) {
                    e->offered = 1, e->offer_all = 0, e->offer_ns = now;
                    row_send(0, ENM_OFFER, e, 0);
                    en_log_own(e, "offered", "this game's world stands");
                }
                continue;   // (withdrawn when this game runs it again; with nobody taking it in 2 s it rests: the net tick)
            }
            {   // A rider goes with its platform (the fort Talus run, build/talus-on3: the lookouts on A's walking Talus were
                // B's, and B's copies of the deck carried B's riders 0.6 to 1.4 m off at p95, the boards 0.6 m off for
                // seconds): a rider that stands on an enemy another game runs is not offered by itself; that game claims
                // it (below), as a part's enemy's game does.
                En *pl = !en_touched_here(e) ? rider_root(e) : NULL;
                if (pl && pl->owner != me && owner_available(pl, me, now)) {
                    if (e->offered && !e->offer_all) e->offered = 0, e->offer_to = 0, en_log_own(e, "offer withdrawn", "a rider goes with its platform");
                    continue;
                }
            }
            if (en_part_of(e, now) >= 0) {   // (a part: never offered by itself; the game that runs its enemy claims it, below)
                if (e->offered && !e->offer_all) e->offered = 0, e->offer_to = 0, en_log_own(e, "offer withdrawn", "a part goes with its enemy");
                continue;
            }
            if (r) {
                e->notrun_ns = 0;
                if (e->offered && !e->offer_all && !e->offer_to) e->offered = 0, en_log_own(e, "offer withdrawn", "this game runs it again");
                if (e->offered && e->offer_to && now - e->offer_ns >= 2 * SEC)   // the nearer player's game did not take it: not asked again for 10 s
                    e->offered = 0, e->offer_to = 0, e->no_offer_until_ns = now + 10 * SEC, en_log_own(e, "offer withdrawn", "the nearer player's game did not take it");
                if (!e->offered && an_rule(e) && an_still(e, now) && now - e->owner_ns >= HAND_HOLD * SEC && now >= e->no_offer_until_ns) {   // (an animal its game leaves still: "An animal goes to the nearer player's game")
                    float dm, db;
                    int to = an_nearer(e, AN_GAIN_M, &dm, &db);
                    if (to && an_offer(e, to, now, "its game leaves still", dm, db)) continue;
                }
                if (!e->offered && !coop_mount_keep(e) && !en_touched_here(e)) handover(e, now);   // (not a horse this game's actor sits on: coop_mount.c; nor what this Link stands on or climbs)
                continue;
            }
            if (e->cell >= 0 && an_rule(e)) {   // (an animal this game no longer runs, its actor here: to a nearer player's game alone, or kept; above)
                if (!e->notrun_ns) e->notrun_ns = now;
                if (e->offered && e->offer_to && now - e->offer_ns >= 2 * SEC)
                    e->offered = 0, e->offer_to = 0, e->no_offer_until_ns = now + 10 * SEC, en_log_own(e, "offer withdrawn", "the nearer player's game did not take it");
                if (e->offered && !e->offer_to && !e->offer_all) e->offered = 0, en_log_own(e, "offer withdrawn", "an animal goes to a nearer player's game alone");
                // (and HAND_HOLD after a take, as the still offer above: two players circling it at the 6 m edge would pass
                // it on at every crossing, up to the budget's 3 in 65 s; the lead's review of c3f385df4)
                if (!e->offered && now - e->notrun_ns >= SEC / 2 && now >= e->no_offer_until_ns && now - e->owner_ns >= HAND_HOLD * SEC) {
                    float dm, db;
                    int to = an_nearer(e, AN_GAIN_M, &dm, &db);
                    if (!to || !an_offer(e, to, now, "this game no longer runs", dm, db)) {
                        static Enid kept_id[EN_N];
                        static uint32_t kept_ep[EN_N];
                        int ix = (int)(e - en_tab);
                        if (!enid_eq(kept_id[ix], e->id) || kept_ep[ix] != e->epoch) {   // (said once per entry and epoch)
                            kept_id[ix] = e->id, kept_ep[ix] = e->epoch;
                            uint32_t n = atomic_fetch_add(&n_an_kept, 1) + 1;
                            if (n <= 40 || !(n % 200))
                                rt_log("coop: en: own: %s %016llx/%u epoch %u kept: an animal this game no longer runs, %s (this game's Link %.1f m from it, the nearest other %.1f m; %u so kept)",
                                       e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, to ? "its offer held (the budget, a blow or a lift)" : "no running player's Link nearer", dm, db, n);
                        }
                    }
                }
                continue;
            }
            if (e->offered && e->offer_to) e->offered = 0, e->offer_to = 0;   // (no longer run here: the open offer below takes over)
            {   // Gone: ended or offered (by the delete seen: above, at GONE_NEAR_M). Why: an enemy unloaded goes far from its game's
                // Link or in a load; one whose actor goes away within GONE_NEAR_M of a Link that stands in a running world
                // was ended by the game itself (its AI's delete, a form it leaves). Offered, another game's copy, whose AI
                // is off and never ends it, took it over and ran it on alone: a Gloom swarm in game B, its owner, ended
                // by its own AI (its death drop, then a new swarm in its place, at 24490 s), was taken over by game A
                // and shown there only for 88 s (build/moves-b4-Gloom in the step2-refusals worktree; boss-fights.md
                // gap 6). The owner's game tells every game to put its copy away (ENM_AN_LEFT, reason 4: coop_animal.c),
                // as an animal its AI deleted. Counted.
                float d2 = 0;
                for (int k = 0; k < 3; k++) d2 += (e->pose[k] - hand_me[k]) * (e->pose[k] - hand_me[k]);
                if (e->cell < 0 && !e->offered) {
                    uint32_t why = 0;
                    uint64_t lr = 0;
                    int dk = del_kind(e, &why, &lr), end = 0;
                    const char *how;
                    if (dk == DEL_AI) end = 1, n_gone_ai++, how = "its own AI deleted it";
                    else if (dk == DEL_UNLOAD) n_gone_unload++, how = "unloaded";
                    else if (hand_have_me && stood_ms < 0 && !coop_sess_loading() && d2 <= GONE_NEAR_M * GONE_NEAR_M) end = 1, n_gone_near++, how = dk == DEL_OTHER ? "deleted by another caller, near this game's Link" : "no delete seen, near this game's Link";
                    else n_gone_far++, how = dk == DEL_OTHER ? "deleted by another caller, far" : "no delete seen, far";
                    static uint32_t said;
                    if (said++ < 60 || !(said % 200))
                        rt_log("coop: en: own: %s %016llx/%u epoch %u gone here: %s (reason %u, from main+%#llx; %.0f m from this game's Link): %s (ended: AI %u, near %u; offered: unload %u, far %u; notes not used: another entry's %u, an AI delete the actor outlived %u)",
                               e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, how, why, (unsigned long long)lr, hand_have_me ? sqrtf(d2) : -1.f,
                               end ? "ended in every game" : "offered", n_gone_ai, n_gone_near, n_gone_unload, n_gone_far, atomic_load(&n_del_other_entry), atomic_load(&n_del_ai_late));
                    if (end) {
                        void coop_an_end_near(En *e, float d);   // coop_animal.c
                        coop_an_end_near(e, sqrtf(d2));
                        continue;
                    }
                }
            }
            if (!e->notrun_ns) e->notrun_ns = now;
            // Not held while its ragdoll lies (as an offer to a nearer player is, handover): this game runs no graph of
            // it now, so no Recover node ends a full ragdoll here, and waiting only delays the offer (the 3 s hold of
            // PLAN.md step 4a item 7 ran to its bound in the first step 4a run). This game's copy is recovered at the
            // switch instead (en_apply_owner, rag_end).
            // (not one this game's actor sits on while this game's world stands, as the stand's own offer, above: a paused
            // rider's horse was offered 1.8 s into the pause, run half a second by the other game's AI under the rider, and
            // taken back: build/pose58b/Animals_Horse_Mount, 12450.21 to 12452.56, PLAN.md E39)
            // (nor held ten seconds after a take when its actor is gone here, deleted by its own game: it can run it no more,
            // and the other game's copy stood unstated till then, 7 s: a fly taken over at 37602.86 and gone at 37605.5,
            // build/run3-1201/Treant_D, 2b2f74aebc1767d0, PLAN.md E43. The wait is for one that comes and goes here: half a second)
            if (!e->offered && (e->cell < 0 || now - e->notrun_ns >= SEC / 2) && (now >= e->no_offer_until_ns || (e->cell < 0 && now - e->notrun_ns >= SEC / 2)) && !(e->cell >= 0 && stood_ms >= 0 && coop_mount_keep(e))) {
                e->offered = 1, e->offer_all = 0, e->offer_ns = now;
                row_send(0, ENM_OFFER, e, 0);
                en_log_own(e, "offered", e->cell < 0 ? "this game's actor is gone" : "this game no longer runs it");
            }
            continue;   // (the offer's end is the net tick's: it also comes in a load)
        }
        if (e->life == EN_LIVE && e->cell >= 0 && e->owner != me) {   // (a lifter here would lift this copy: its owner is asked for it)
            uint64_t ask = atomic_load(&en_map[e->cell].lift_ask_ns);
            int to = en_peer_id(e->owner);
            if (ask && now - ask < SEC / 2 && (!e->lift_sent_ns || now - e->lift_sent_ns >= SEC) && to && peer[to].ready) {
                MLift l;
                memset(&l, 0, sizeof l);
                l.id = e->id, l.epoch = e->epoch;
                en_send(to, ENM_LIFT, &l, sizeof l);
                e->lift_sent_ns = now;
                rt_log("coop: en: own: %s %016llx/%u epoch %u: a lifter of this game would lift it: player %d asked for it", e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, to);
            }
        }
        {   // (a part of an enemy this game runs: claimed for it, whatever runs the part: "An enemy's parts follow their enemy")
            // (and one lying in its reserve after a death, asleep, or woken here for its next use: a Talus's thrown arm
            // between two throws, which the game that runs its enemy wakes for the next throw, so it runs it from then;
            // not one still in its death, whose copy waits at its third phase for its owner's: PLAN.md "The survey's
            // forced moves")
            int32_t ast = 0;
            int resting = e->life == EN_DYING && e->cell >= 0 && e->actor && en_reserve_child(e->actor) &&
                          ((coop_rd(e->actor + COOP_ACTOR_STATE, &ast, 4) && ast == 6) || atomic_load(&en_map[e->cell].woke));
            int pk = (e->life == EN_LIVE || resting) && e->cell >= 0 ? en_part_of(e, now) : -1;
            // Parts claimed by two games: each game names a part's enemy from its own reading (the game's relation of a
            // holder slot or reserve, else name and place), and a part each game took for an enemy it runs was claimed by
            // both every second: a Stal Bokoblin changed owner 159 times in one run by this rule alone (build/moves-
            // b10-Bokoblin_Bone_D in the step2-refusals worktree, 3524ff392aea3115, "a part goes with its enemy" in both
            // games). The game that loses a part within 2 s of claiming it backs off for 30 s (en_apply_owner), so the
            // last claim stands; counted and logged with the enemy this game named.
            if (pk >= 0 && e->part_sure && en_tab[pk].owner == me && en_tab[pk].life == EN_LIVE && now >= e->part_back_ns) {
                if (!e->part_take_ns || now - e->part_take_ns >= SEC) e->part_take_ns = now, take(e, "its enemy is this game's: a part goes with its enemy", now);
                continue;
            }
            if (pk >= 0) continue;   // (its enemy is another game's: that game claims it, not this one by distance or offer)
        }
        if (e->life == EN_DYING && r && e->cell >= 0 && e->actor) {   // (its owner's game left as it lay dying: coop_enemy_hit.c)
            void en_orphan_take(En *e, int made);
            int oid = en_peer_id(e->owner), first = 1;
            if (!oid || coop_sess_peer(oid) == COOP_SESS_GONE) {
                // (its owner's last stated death: at its commit, phase 7, or after it the drops are made and were that game's to
                // tell; read before the take, which lets its states go)
                uint32_t ds = e->snap_w ? e->st[(e->snap_w - 1) % EN_SNAP_N].dstate : 0;
                // (of two games that stay, the lower number takes it, the other only if it has not within a second: both at once
                // would give the drops back in both until one of the claims fell)
                if (!e->orphan_ns || now - e->orphan_ns > 5 * SEC) e->orphan_ns = now;
                for (int k = 1; k < coop_net_id(); k++) if (k != oid && coop_sess_peer(k) == COOP_SESS_RUNS) first = 0;
                if (!first && now - e->orphan_ns < SEC) continue;
                take(e, "its owner left as it lay dying", now);
                if (e->owner == me) en_orphan_take(e, (ds & 1) && ((ds >> 1) & 7) == 7);   // (the take stood)
            } else e->orphan_ns = 0;
            continue;
        }
        if (e->life != EN_LIVE || !r) continue;
        if (coop_mount_claim(e)) { take(e, "this game's actor sits on it", now); continue; }   // (a ridden horse is its rider's game's: coop_mount.c)
        { int coop_mount_own_back(const En *e, uint64_t now); if (coop_mount_own_back(e, now)) { take(e, "this game's player's own horse, no one on it", now); continue; } }
        int coop_mount_other_rider(const En *e);   // coop_mount.c
        int ridden = coop_mount_other_rider(e);   // (another player's Link rides it: no touch or platform of this game's takes it)
        // (its owner states its own Link's touch: kept whatever the owner's state, as the paused take-over keeps it, until
        // the owner has been paused 60 s: an alt-tabbed owner holds nothing for good; the review of 8a05defe)
        int opeer = en_peer_id(e->owner), ops = opeer ? coop_sess_peer(opeer) : COOP_SESS_GONE;
        int own_touch = owner_touch(e, now) && (ops == COOP_SESS_RUNS ||
                        (ops == COOP_SESS_PAUSED && peer[opeer].paused_ns && now - peer[opeer].paused_ns <= 60 * SEC));   // (not a silent one, nor one whose pause is not known: the review of cbc1408b)
        if (en_touched_here(e) && tch_since && now - tch_since >= TOUCH_CLAIM_NS && !own_touch && stood_ms < 0 && owner_lifted(e, now)) {   // (lifted by its owner's game's lifter: kept there, owner_lifted; said once per enemy and epoch, lift_kept_ep)
            static int said_n;
            if (e->lift_kept_ep != e->epoch + 1 && said_n++ < 200)
                e->lift_kept_ep = e->epoch + 1, rt_log("coop: en: own: %s %016llx/%u epoch %u: this game's Link touches it, but its owner states it lifted (Liftable %u): kept there",
                                                             e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, (unsigned)(e->st[(e->snap_w - 1) % EN_SNAP_N].lift & 0x7f));
        } else if (en_touched_here(e) && tch_since && now - tch_since >= TOUCH_CLAIM_NS && !own_touch && !ridden && stood_ms < 0) {   // (above: what this Link touches, unbroken for 0.1 s; never while this game sits in a menu, whose stand has just offered it: the fort Talus run passed it back and forth 31 times so)
            {   // (what the take judged: how long ago the owner changed, and its newest state's age and touch bit)
                static int said_tt;
                const EnState *ns = e->snap_w ? &e->st[(e->snap_w - 1) % EN_SNAP_N] : NULL;
                if (said_tt++ < 60)
                    rt_log("coop: en: own: touch take of %s %016llx/%u epoch %u: owner changed %lld ms ago, contact %lld ms, %u states of this epoch, newest from %lld ms ago gb %02x",
                           e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, (long long)((now - e->owner_ns) / 1000000), (long long)((now - tch_since) / 1000000),
                           e->snap_w, ns ? (long long)((e->st_new_ns ? now - e->st_new_ns : 0) / 1000000) : -1ll, ns ? ns->gb : 0);
            }
            take(e, tch_climb_now ? "this game's Link climbs it" : "this game's Link stands on it", now);
            continue;
        }
        {   // (after the touch: a rider on an enemy this game runs is this game's, as its root platform; on another game's,
            // while that game is available, that game's; else the normal rules below)
            En *pl = !en_touched_here(e) && !ridden ? rider_root(e) : NULL;
            if (pl && owner_available(pl, me, now)) {
                if (pl->owner == me && (!e->rider_take_ns || now - e->rider_take_ns >= SEC)) {
                    e->rider_take_ns = now;
                    take(e, "it stands on an enemy this game runs", now);
                }
                if (pl->owner == me || pl->owner != e->owner) continue;
            }
        }
        int id = en_peer_id(e->owner), ps = id ? coop_sess_peer(id) : COOP_SESS_GONE;
        int here_stands = stood_ms >= 0;   // (this game sits in a menu: it takes nothing offered or paused, see above)
        // (an offer seen meanwhile is dropped: its owner may run the enemy again before this game does, and a withdrawn
        // offer sends nothing; with nobody taking it, the enemy rests in 2 s and the first game that runs claims it)
        if (here_stands) e->offer_seen_ns = 0;
        int far = e->offer_seen_ns && now - e->offer_seen_ns < 3 * SEC && !here_stands ? take_far(e, now, id, e->offer_seen_ns) : 0;
        if (far == 1) e->offer_seen_ns = 0;   // (beyond its keep range: not taken; take_far)
        if (far == 2) continue;               // (a nearer player's game in range takes it first)
        if (e->offer_seen_ns && now - e->offer_seen_ns < 3 * SEC && !here_stands) take(e, "its owner offered it and this game runs it", now), e->no_offer_until_ns = now + 10 * SEC;
        else if (far == 1) continue;
        // (its owner left: taken whatever the range. Nobody else runs it, and the owner's game will not come back for it.
        // A game beyond its keep range then deletes its actor as far in a moment; it offers the enemy to everyone ("this
        // game's actor is gone"), a game in range takes it, and with none it rests 2 s later (gone), to be claimed by the
        // first game in range that runs it (cell_resolve))
        else if (!id || ps == COOP_SESS_GONE) take(e, "its owner left", now);
        else if (ps == COOP_SESS_LOADING) {   // (a loading owner comes back: beyond the keep range it stays the owner's, as a
            // paused owner's enemy does; its game offers what it runs at the load's start, and those offers are judged by
            // range too. The original defect of take_far: a far game took it and its own game deleted it 2 s later)
            if (take_far(e, now, id, peer[id].loading_ns ? peer[id].loading_ns : now)) continue;
            take(e, "its owner is in a load", now);
        }
        else if (ps == COOP_SESS_PAUSED && peer[id].paused_ns && !here_stands && !coop_mount_ridden(e) && !swarm_word_held(e) && (!owner_touch(e, now) || now - peer[id].paused_ns > 60 * SEC)) {   // (its rider is in a menu: coop_mount.c; nor one its owner's Link stands on or climbs, held through that menu; nor a Gloom swarm whose hand its owner states holding someone: kept through that stand, step 3)
            uint64_t p = now - peer[id].paused_ns;
            int due5 = p >= 5 * SEC, dueh = !due5 && p >= SEC && e->my_hit_ns && now - e->my_hit_ns < 5 * SEC;
            if ((due5 || dueh) && take_far(e, now, id, peer[id].paused_ns + (due5 ? 5 * SEC : SEC))) continue;   // (beyond its keep range, or a nearer game in range first: take_far)
            if (due5) take(e, "its owner has been paused 5 s", now);
            else if (dueh) take(e, "its owner is paused and this player fights it", now);
        }
    }
}

// An enemy made at run time that lives on in another game and has no actor here (its actor went: unloaded, or its own
// far delete while this game ran it) is made again here, as a copy, when the owner's latest state places it within
// REMAKE_M of this game's Link (research R30 3, PLAN.md step 3 part 5). Nothing else would: the spawn sync makes a copy
// only on its maker's one SPAWN, and an entry binds only to an actor that appears. The spawn sync makes it by name at
// that place under the same key (coop_spawn_sync.c coop_spawn_remake); cell_resolve then finds the entry by the key
// and binds it as the copy, and far_sweep deletes it when far, as any copy made for another game. Not asked again for
// an entry within 10 s (a create takes up to 10 s; one the game unloads again would be asked every frame).
// [guess: 60 m is inside a Bokoblin's own unload radius; facts/enemies.md 13.5 leaves those radii open.] (REMAKE_M is
// defined above take_far, which uses it too.)
#define POOL_WAIT_NS (5 * SEC)
#define REMAKE_BURST 3
#define REMAKE_BURST_NS (60 * SEC)
static void remake_pass(uint64_t now) {
    int coop_spawn_remake(uint32_t key, const char *name, const float pos[3], const float rot[9], int from);   // coop_spawn_sync.c
    int en_owner_place(const En *e, float pos[3], float quat[4]);   // coop_enemy_copy.c
    uint64_t me = coop_ctr_me(), link = coop_player_actor();
    float lp[3];
    if (!link || !coop_rd(link + COOP_ACTOR_POS, lp, 12)) return;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->id.b != EN_RT || e->life != EN_LIVE || !e->owner || e->owner == me || e->cell >= 0) continue;
        if (!e->have_decl || !e->name[0] || (e->id.a >> 32) || (e->remake_ns && now - e->remake_ns < 10 * SEC)) continue;
        // (not a part of one of this game's enemies by its relation key: a Shooter's reserve or a holder's child comes from
        // this game's own copy of its parent, woken by the shot or holder replay, never made by name. A Stalnox's Chin,
        // woken by its owner's prepare, was made here by name a frame before the replayed prepare woke this game's own:
        // two Chins in game A, the one made by name never back in a reserve, its copy in B asleep (build/survey-parts,
        // part-place 4 and 12 s; the tester's "ripped bones in one game only"))
        int coop_enemy_rel_key_known(uint32_t key);   // coop_enemy_rel.c
        int coop_enemy_rel_pool_key(uint32_t key);   // coop_enemy_rel.c
        int coop_enemy_rel_dummy_key(uint32_t key);   // coop_enemy_rel.c: an Evermean's, whose tree stands here
        int known = coop_enemy_rel_key_known((uint32_t)e->id.a), pool = !known && (coop_enemy_rel_pool_key((uint32_t)e->id.a) || (!strncmp(e->name, "Enemy_Treant", 12) && coop_enemy_rel_dummy_key((uint32_t)e->id.a)));
        // (a pool wait is held POOL_WAIT_NS at most, from its first pass for that enemy: an owner that never states its
        // count would leave the part unmade for good; past it the part is made by name as before, counted)
        static uint64_t pool_since[EN_N], pool_last[EN_N];
        static Enid pool_for[EN_N];
        static unsigned n_pool_late;
        // (a look comes every 10 s while it waits: a longer time since the last is a new wait, of the same enemy too)
        if (pool && (!enid_eq(pool_for[i], e->id) || now - pool_last[i] > 15 * SEC)) pool_for[i] = e->id, pool_since[i] = now;
        if (pool) pool_last[i] = now;
        if (pool && now - pool_since[i] > POOL_WAIT_NS) {
            pool = 0;
            if (n_pool_late++ < 20) rt_log("coop: en: own: %s %016llx/%u: its Shooter's pool record, or its tree's Evermean, not made here after %llu s of waiting: made by name as before (%u so far)", e->name, (unsigned long long)e->id.a, e->id.b, (unsigned long long)(POOL_WAIT_NS / SEC), n_pool_late);
        }
        if (known || pool) {   // (pool: a record of this game's enemy's Shooter not made yet here; its grow to its owner's count makes it)
            static int said_rk;
            static unsigned n_pool;
            n_pool += pool;
            if (said_rk++ < 40) rt_log("coop: en: own: %s %016llx/%u lives on in player %d's game and has no actor here: a part of this game's own enemy by its relation%s, not made by name (its parent's replay wakes this game's own; %u waits on a pool so far)", e->name, (unsigned long long)e->id.a, e->id.b, en_peer_id(e->owner),
                                       pool ? " (a record of its Shooter's pool, or its tree's Evermean, not made here yet)" : "", n_pool);
            e->remake_ns = now;
            continue;
        }
        int id = en_peer_id(e->owner);
        if (!id || coop_sess_peer(id) != COOP_SESS_RUNS) continue;
        float pos[3], quat[4], r[9];
        if (!en_owner_place(e, pos, quat)) continue;
        float d = sqrtf((pos[0] - lp[0]) * (pos[0] - lp[0]) + (pos[1] - lp[1]) * (pos[1] - lp[1]) + (pos[2] - lp[2]) * (pos[2] - lp[2]));
        if (d > REMAKE_M) continue;
        // (nor beyond its kind's own far range of this Link (far_kind_m): this game's far unload deletes an actor there
        // as soon as it is made, and the re-make asked it again 10 s later, round and round. An insect's is under
        // REMAKE_M: Insect_H's DisplayRadius 45 + DeleteRadiusOffset 10, so 55 m; Insect_E and _Q 50 (1.4.3's
        // RSDB/ActorInfo). A kind no actor of which has bound here yet goes by REMAKE_M as before.)
        // (measured across the ground: the far test's metric for these rows, R+0xb0, is not read, and a horizontal test
        // only errs toward a re-make, one a 10 s. Measured in 3D, Insect_H de388904 owned by B, 53 m from A's Link
        // across the ground and 55.7 m in 3D, was not made again and missing in A for 12 s, build/review-lynel.)
        float fk = far_kind_m(e->name), dh = sqrtf((pos[0] - lp[0]) * (pos[0] - lp[0]) + (pos[2] - lp[2]) * (pos[2] - lp[2]));
        if (fk > 0 && dh > fk) {
            static unsigned n_far_kind;
            if (n_far_kind++ < 20 || !(n_far_kind % 500))
                rt_log("coop: en: own: %s %016llx/%u lives on in player %d's game and has no actor here: not made again, its owner's place %.1f m from this Link across the ground is beyond its kind's far range %.0f m (%u so far)",
                       e->name, (unsigned long long)e->id.a, e->id.b, id, dh, fk, n_far_kind);
            e->remake_ns = now;
            continue;
        }
        // (at most REMAKE_BURST re-makes of one entry within REMAKE_BURST_NS of its first, then none for REMAKE_BURST_NS: a copy this game's
        // far unload deletes at once, as one made past its kind's far range by a metric other than the one above (the
        // game's, R+0xb0, is not read), would else be made again every 10 s for as long as its owner stays there; the
        // lead's review of 99865dc6e. Counted.)
        // (the count runs from its first re-make; the third within REMAKE_BURST_NS starts a wait of REMAKE_BURST_NS from then)
        static Enid burst_id[EN_N];
        static uint64_t burst_t0[EN_N], burst_until[EN_N];
        static uint8_t burst_n[EN_N];
        static unsigned n_burst;
        if (!enid_eq(burst_id[i], e->id)) burst_id[i] = e->id, burst_t0[i] = now, burst_n[i] = 0, burst_until[i] = 0;
        if (burst_until[i] && now < burst_until[i]) { e->remake_ns = now; continue; }
        if (burst_until[i] || now - burst_t0[i] > REMAKE_BURST_NS) burst_t0[i] = now, burst_n[i] = 0, burst_until[i] = 0;
        if (burst_n[i] >= REMAKE_BURST) {
            burst_until[i] = now + REMAKE_BURST_NS;
            if (n_burst++ < 20 || !(n_burst % 200))
                rt_log("coop: en: own: %s %016llx/%u made again %u times in %.0f s: not again for %llu s (%u so far)", e->name, (unsigned long long)e->id.a, e->id.b,
                       REMAKE_BURST, (double)(now - burst_t0[i]) / 1e9, (unsigned long long)(REMAKE_BURST_NS / SEC), n_burst);
            e->remake_ns = now;
            continue;
        }
        en_rot_of_quat(quat, r);
        e->remake_ns = now;
        burst_n[i]++;
        if (coop_spawn_remake((uint32_t)e->id.a, e->name, pos, r, id))
            rt_log("coop: en: own: %s %016llx/%u lives on in player %d's game and has no actor here: made again here, at its owner's place %.1f m from this Link", e->name, (unsigned long long)e->id.a, e->id.b, id, d);
    }
}
// For the spawn sync (coop_spawn_sync.c, its tick): whether another game owns a live entry of the enemy of that key made
// at run time. Its maker then does not send SPAWN_GONE when its own actor goes: the other game fights it. The table is
// read under en_lock; when the lock is busy the answer is 2, "not known now": the caller sends nothing and asks again
// on its next tick (a torn read without the lock could have sent a GONE that deletes the enemy another game fights).
int coop_enemy_rt_kept_elsewhere(uint32_t key) {
    if (!plat_mutex_trylock(&en_lock)) return 2;
    uint64_t me = coop_ctr_me();
    int kept = 0;
    for (int i = 0; i < EN_N && !kept; i++) {
        const En *e = &en_tab[i];
        if (e->used && e->id.a == key && e->id.b == EN_RT && e->life == EN_LIVE && e->owner && e->owner != me) kept = 1;
    }
    plat_mutex_unlock(&en_lock);
    return kept;
}
// (the same, a dying one counted too: a Stal head knocked off and struck dead within a second still falls and dies in
// its owner's game, so a copy wakes its own to show it; coop_enemy_copy.c "A Stal head")
int coop_enemy_rt_shown_elsewhere(uint32_t key) {
    if (!plat_mutex_trylock(&en_lock)) return 2;
    uint64_t me = coop_ctr_me();
    int kept = 0;
    for (int i = 0; i < EN_N && !kept; i++) {
        const En *e = &en_tab[i];
        if (e->used && e->id.a == key && e->id.b == EN_RT && (e->life == EN_LIVE || e->life == EN_DYING) && e->owner && e->owner != me) kept = 1;
    }
    plat_mutex_unlock(&en_lock);
    return kept;
}

// For a copy's own holder child (coop_enemy_copy.c holder_kid_follow): 1 to wake it, when another game runs a live entry
// of the run-time enemy of that key whose owner's latest state, at most AWAKE_FRESH_NS old, says its actor is awake
// (EnState.slp stated, its asleep bit clear), or that has gone unstated (no state yet, or its sleep not stated) for
// UNSTATED_WAIT_NS since the first ask that found it so (the lead, 2026-11-26); 0 when none, it sleeps, its latest state
// is older (a dead or despawned owner's child stays live here, its last state awake, until its life change comes: the
// lead's review), or the wait runs; 2 when the lock is busy (asked again later). The wait's start is the entry's own
// (unst_ns, under en_lock: any calc thread asks), cleared once it is stated and at an owner change (en_apply_owner), and
// gone with the entry. Read off the
// entry, not the child's cell: a child asleep here runs no calc and has no cell until it wakes (build/wiz-kids2: B's
// Keese "has no actor here" through the whole summon, so a wake that waited for its cell never came).
#define AWAKE_FRESH_NS 500000000ull
#define UNSTATED_WAIT_NS 2000000000ull
int coop_enemy_rt_awake_elsewhere(uint32_t key) {
    if (!plat_mutex_trylock(&en_lock)) return 2;
    uint64_t me = coop_ctr_me(), now = en_now();
    int r = 0;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->id.a != key || e->id.b != EN_RT || e->life != EN_LIVE || !e->owner || e->owner == me) continue;
        uint8_t sl = e->snap_w ? e->st[(e->snap_w - 1) % EN_SNAP_N].slp : 0;
        if (sl & 0x80) e->unst_ns = 0, r = !(sl & 1) && e->st_new_ns && now - e->st_new_ns <= AWAKE_FRESH_NS;
        else {
            if (!e->unst_ns) e->unst_ns = now;
            r = now - e->unst_ns >= UNSTATED_WAIT_NS;
        }
        break;
    }
    plat_mutex_unlock(&en_lock);
    return r;
}

// The place another game's run-time enemy of that key is stated at (its entry's pose), for a copy woken from this game's
// own sleeping child (coop_enemy_copy.c holder_kid_follow). 1 when known.
int coop_enemy_rt_place(uint32_t key, float out[3]) {
    if (!plat_mutex_trylock(&en_lock)) return 0;
    uint64_t me = coop_ctr_me();
    int got = 0;
    for (int i = 0; i < EN_N && !got; i++) {
        const En *e = &en_tab[i];
        if (e->used && e->id.a == key && e->id.b == EN_RT && (e->life == EN_LIVE || e->life == EN_DYING) && e->owner && e->owner != me &&
            (e->pose[0] != 0 || e->pose[1] != 0 || e->pose[2] != 0))
            memcpy(out, e->pose, 12), got = 1;
    }
    plat_mutex_unlock(&en_lock);
    return got;
}

// ---- Messages taken (the net tick) --------------------------------------------------------------------------------------
static void peer_left(uint64_t inc) {
    uint64_t now = en_now();
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner != inc || e->life == EN_UNSYNCED) continue;
        if (e->cell >= 0) continue;   // (this game has its actor: phase 0 takes it over if it runs it)
        en_log_own(e, "rests", "its owner left and this game has no actor for it");
        rest_add(e->id, e->epoch, e->hp, e->pose);
        en_free(e);
    }
    (void)now;
}

static void take_msg(const CoopCtrMsg *m) {
    int from = en_peer_id(m->from);
    uint64_t now = en_now(), me = coop_ctr_me();
    if (!from) { n_dropped++; return; }
    switch (m->type) {
    case ENM_CLAIM: {
        const MClaim *c = (const MClaim *)m->d;
        if (m->len < (int)offsetof(MClaim, r) || c->n > 40 || m->len != (int)(offsetof(MClaim, r) + c->n * sizeof c->r[0])) break;
        if (c->first)   // the first of a full statement: what its sender does not name again it no longer has
            for (int i = 0; i < EN_N; i++) if (en_tab[i].used && en_tab[i].owner == m->from) en_tab[i].stale = 1;
        for (int k = 0; k < c->n; k++) {
            if (c->r[k].id.b < life_no) { n_dropped++; continue; }
            en_apply_owner(c->r[k].id, m->from, c->r[k].epoch, "its claim");
            En *e = en_find(c->r[k].id);
            if (e && e->owner == m->from && e->epoch == c->r[k].epoch) e->stale = 0;
        }
        break;
    }
    case ENM_DECL: {
        const MDecl *d = (const MDecl *)m->d;
        if (m->len != (int)sizeof *d) break;
        En *e = en_find(d->id);
        if (!e || e->owner != m->from || e->epoch != d->epoch) { n_dropped++; break; }
        memcpy(e->name, d->name, sizeof e->name), e->name[sizeof e->name - 1] = 0;
        e->hp = d->hp, memcpy(e->pose, d->pose, 28), e->kind = d->kind, e->have_decl = 1, e->need_ns = 0;
        if (d->life > e->life && d->life <= EN_DEAD) e->life = d->life;   // (life only moves forward)
        if (e->cell >= 0) {
            char nm[64] = "";
            coop_actor_name(e->actor, nm, sizeof nm);
            if (strcmp(nm, e->name)) unsynced_set(e->id.a, 1, 1);
        }
        break;
    }
    case ENM_OFFER: case ENM_GONE: case ENM_REST: {
        const MRows *r = (const MRows *)m->d;
        if (m->len < (int)offsetof(MRows, r) || r->n > 16 || m->len != (int)(offsetof(MRows, r) + r->n * sizeof r->r[0])) break;
        for (int k = 0; k < r->n; k++) {
            const MRestRow *w = &r->r[k];
            En *e = en_find(w->id);
            if (m->type == ENM_REST) { if (!e && w->id.b >= life_no) rest_add(w->id, w->epoch, w->hp, w->pose); continue; }
            if (!e || e->owner != m->from || e->epoch != w->epoch) { n_dropped++; continue; }
            e->hp = w->hp, memcpy(e->pose, w->pose, 28);
            if (m->type == ENM_OFFER) {
                if (!w->to || w->to == me) e->offer_seen_ns = now;
                if (w->to == me) e->hand_ns[e->hand_w++ % 3] = now;   // (an offer to this game alone: handover's budget, HAND_BUDGET)
            }
            else {
                en_log_own(e, "rests", "its owner let it go");
                rest_add(e->id, e->epoch, e->hp, e->pose);
                en_free(e);
            }
        }
        break;
    }
    case ENM_MODE: {   // its owner's mode, kept for a take-over (coop_enemy_mode.c)
        if (m->len < (int)(sizeof(Enid) + 4)) break;
        Enid id;
        uint32_t ep;
        memcpy(&id, m->d, sizeof id), memcpy(&ep, m->d + sizeof id, 4);
        En *e = en_find(id);
        if (!e || e->owner != m->from || e->epoch != ep) { n_dropped++; break; }
        en_mode_take(e, m->d, m->len);
        break;
    }
    case ENM_LIFT: {   // another game's lifter would lift this game's enemy (PLAN.md 6.2's design item): offered to that game
        const MLift *l = (const MLift *)m->d;
        if (m->len != (int)sizeof *l) break;
        En *e = en_find(l->id);
        if (!e || e->owner != me || e->epoch != l->epoch || e->life != EN_LIVE || e->cell < 0) { n_dropped++; break; }
        // (given up unless it is lifted, carried or thrown here (Liftable state above 0), a hit, flinch or ragdoll is
        // under way, it is not drawn, this game's Link sits on it, or the asker is paused or loading. Not kept for an
        // interrupt action, as the distance hand-over keeps one: that wait is for a move a take-over would restart
        // from its root, and a lift starts the lifter's own Lifted action in its game. The tester at the Pebblits,
        // 2026-11-22: a Pebblit this game's Link had put down lay in its Lifted action, an interrupt, for about 3 s,
        // and both of the other Link's presses then were kept for it. PLAN.md "A Link's lift of a copy enemy")
        int ls = lift_state_of(e->actor);
        uint64_t rag = coop_rd_ptr(en_comps(e->actor) + 0x3e8);
        int32_t rs = 0;
        uint8_t rq = 0;
        if (rag) coop_rd(rag + 0x20, &rs, 4), coop_rd(rag + 0x149, &rq, 1);
        const char *no = ls > 0 ? "it is lifted, carried or thrown here" : e->pend_dmg || (en_blow_hold_on() && en_blow_owed(e->id, e->actor)) || atomic_load(&en_map[e->cell].flinch) || (rq & 1) || rs ? "a hit, flinch or ragdoll is under way here" :
                         e->cur.hide & 3 ? "it is not drawn" :
                         coop_sess_peer(from) != COOP_SESS_RUNS ? "that game does not run" : coop_mount_keep(e) ? "this game's Link sits on it" :
                         en_touched_here(e) ? "this game's Link stands on or climbs it" : NULL;
        if (no) {
            static int said_no;
            if (said_no++ < 40) rt_log("coop: en: own: %s %016llx/%u epoch %u: player %d's lifter would lift it: kept (%s)", e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, from, no);
            break;
        }
        if (e->offered && e->offer_to == peer[from].inc) break;
        e->offered = 1, e->offer_all = 0, e->offer_to = peer[from].inc, e->offer_ns = now, e->hit_by_ns = 0;
        row_send(from, ENM_OFFER, e, 0);
        rt_log("coop: en: own: %s %016llx/%u epoch %u offered to player %d, whose lifter would lift it (Liftable state %d)", e->name, (unsigned long long)e->id.a, e->id.b, e->epoch, from, ls);
        break;
    }
    case ENM_TOMBS: {
        const MTombs *t = (const MTombs *)m->d;
        if (m->len < (int)offsetof(MTombs, r) || t->n > 64 || m->len != (int)(offsetof(MTombs, r) + t->n * sizeof t->r[0])) break;
        for (int k = 0; k < t->n; k++) {
            en_tomb_add(t->r[k].hash, t->r[k].life_no, t->r[k].flag);
            if (t->r[k].flag == PART_TOMB && t->r[k].life_no >= life_no) part_t_add(t->r[k].hash);   // (a placed part: its actor here deleted, part_tombs_phase0)
        }
        break;
    }
    case ENM_NEED: {
        const MNeed *n = (const MNeed *)m->d;
        if (m->len != (int)sizeof *n) break;
        if (!n->id.a) { peer[from].burst_owed = 1; break; }
        En *e = en_find(n->id);
        EnRest *r = rest_find(n->id);
        if (e && e->owner == me) claim_send(from, e), decl_send(from, e);
        else if (r) {
            MRows rm;
            memset(&rm, 0, sizeof rm);
            rm.n = 1, rm.r[0].id = r->id, rm.r[0].epoch = r->epoch, rm.r[0].hp = r->hp, memcpy(rm.r[0].pose, r->pose, 28);
            en_send(from, ENM_REST, &rm, (int)(offsetof(MRows, r) + sizeof rm.r[0]));
        }
        break;
    }
    case ENM_MOON: {   // another game's blood moon began
        const MSyncEnd *s = (const MSyncEnd *)m->d;
        // (at most 64 lives ahead: a number near the top freed every entry, refused every later claim, and its +1 then
        // wrapped; code review, 2026-11-17. A game that joined late is several moons behind, so not only the next.)
        if (m->len == (int)sizeof *s && s->life_no > life_no && s->life_no <= life_no + 64) {
            moon_apply(s->life_no, "another game's blood moon");
            rt_log("coop: en: moon: %s", moon_ask(en_now()) ? "this game's own is asked for, as soon as its rules let it" : "this game's own is not asked for (its own just began or plays, the game keeps one from coming, or its days' record did not read)");
        }
        break;
    }
    case ENM_SYNC_END: {
        const MSyncEnd *s = (const MSyncEnd *)m->d;
        if (m->len != (int)sizeof *s) break;
        if (s->life_no > life_no && s->life_no <= life_no + 64) life_no = s->life_no;   // (as MOON: a late joiner catches up)
        int stale = 0;
        for (int i = 0; i < EN_N; i++)
            if (en_tab[i].used && en_tab[i].owner == m->from && en_tab[i].stale) {
                en_log_own(&en_tab[i], "rests", "its owner's full statement did not name it");
                rest_add(en_tab[i].id, en_tab[i].epoch, en_tab[i].hp, en_tab[i].pose);
                en_free(&en_tab[i]), stale++;
            }
        peer[from].sync_end = 1, peer[from].index_bad = 0;
        rt_log("coop: en: player %d stated everything: %u enemies it runs (%d of this game's entries for it were stale)", from, s->count, stale);
        break;
    }
    case ENM_UNSYNCED: {
        const MUnsynced *u = (const MUnsynced *)m->d;
        if (m->len == (int)sizeof *u) unsynced_set(u->hash, 3, 0);
        break;
    }
    default: {
        void en_hit_msg(const CoopCtrMsg *m, int from);   // coop_enemy_hit.c: events, hits, deaths
        int coop_an_msg(const CoopCtrMsg *msg, int from);   // coop_animal.c: an animal gone without dying
        if (!en_copy_msg(m, from) && !en_shot_msg(m, from) && !coop_an_msg(m, from)) en_hit_msg(m, from);
    }
    }
}

static uint32_t fnv(uint32_t h, const void *p, size_t n) {
    for (const uint8_t *b = p; n--; b++) h = (h ^ *b) * 16777619u;
    return h;
}
static uint32_t index_of(uint64_t owner, uint32_t *count) {
    uint32_t x = 0, n = 0;
    for (int i = 0; i < EN_N; i++) {
        const En *e = &en_tab[i];
        if (!e->used || e->owner != owner || e->life != EN_LIVE) continue;
        uint32_t h = fnv(2166136261u, &e->id.a, 8);
        h = fnv(h, &e->id.b, 4), h = fnv(h, &e->epoch, 4);
        x ^= h, n++;
    }
    *count = n;
    return x;
}

static void deactivate(int keep_table) {
    for (int i = 0; i < EN_MAP_N; i++)
        if (atomic_load(&en_map[i].actor) > 1) atomic_store(&en_map[i].en, -1), atomic_store(&en_map[i].state, EM_OWN), en_map[i].retry = 1;
    for (int i = 0; i < EN_N; i++) {
        if (!en_tab[i].used) continue;
        if (keep_table) en_tab[i].actor = 0, en_tab[i].gen = 0, en_tab[i].cell = -1;
        else memset(&en_tab[i], 0, sizeof en_tab[i]), en_tab[i].cell = -1;
    }
    if (!keep_table) n_rest = n_tomb = 0, life_no = 1;
}

// The watch on the net tick: where it is (0: not in coop_enemy_net) and when it was last entered and left. An actor's
// calc says so once when the tick has not come round for 3 s while the game runs.
static _Atomic int tick_stage;
static _Atomic uint64_t tick_in_ns, tick_out_ns;
#define STAGE(n) atomic_store_explicit(&tick_stage, n, memory_order_relaxed)

void coop_enemy_net(void) {
    atomic_store(&tick_in_ns, en_now()), STAGE(1);
    static int opened;
    if (!opened) opened = 1, coop_msg_open(COOP_MSG_ENEMY), rt_log("coop: en: the enemy sync is on for the kinds it lists; coop_world.c's older one keeps the others"),
                     rt_log("coop: mount: on (horses and land animals are kinds of the enemy sync)"), rt_log("coop: en: flock: the members' carry is on");   // (check.py knows a run with them by these)
    coop_lock_wait(&en_lock);
    STAGE(2);
    uint64_t now = en_now(), me = coop_ctr_me();
    int my_id = coop_net_id(), any = 0, bad = 0;
    {   // (join and leave events: read from the peers' state below, by incarnation and presence. One kind is not seen
        // there: a player whose streams started again (coop_ctr.c "Streams started again") stays here under the same
        // incarnation, while its game let this one go and now states everything it runs again; what was in flight both
        // ways is lost. Its "left" event with its incarnation unchanged and still here: everything run here is stated
        // to it again, as at a join (burst). Counted.)
        uint64_t inc;
        int id, joined;
        static uint32_t n_restated;
        while (coop_msg_peer_event(COOP_MSG_ENEMY, &inc, &id, &joined))
            if (!joined && id >= 1 && id <= COOP_MAX_PLAYERS && inc && peer[id].inc == inc && peer[id].ready && coop_net_live(id) && coop_ctr_incarnation(id) == inc) {
                peer[id].burst_owed = 1, peer[id].sync_end = 0, n_restated++;
                rt_log("coop: en: player %d's streams started again: everything run here is stated to it again (%u times so far)", id, n_restated);
            }
    }
    STAGE(3);
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        uint64_t inc = id != my_id && me && coop_net_live(id) ? coop_ctr_incarnation(id) : 0;
        if (peer[id].inc && peer[id].inc != inc) {   // it left (or came back as another incarnation)
            uint64_t was = peer[id].inc;
            if (peer[id].ready) rt_log("coop: en: player %d left", id);
            plat_mutex_lock(&out_lk);
            OutMsg *out = peer[id].out;
            memset(&peer[id], 0, sizeof peer[id]);
            peer[id].out = out;
            plat_mutex_unlock(&out_lk);
            peer_left(was);
        }
        if (!inc) continue;
        peer[id].inc = inc;
        CoopCtrHb hb;
        uint64_t age = 0;
        if (!coop_ctr_hb(id, &hb, &age)) continue;   // (no heartbeat yet: what it runs is not known)
        if (!(hb.flags & COOP_CTR_HB_ENEMY)) {
            if (!peer[id].cap_bad) {
                void coop_notice_enemy_sync(int id);   // coop_notices.c: said on screen too
                rt_log("coop: en: player %d does not run this enemy sync (an older build): no enemy is synced while it is here", id);
                coop_notice_enemy_sync(id);
            }
            peer[id].cap_bad = 1, peer[id].ready = 0, bad = 1;
            continue;
        }
        if (!peer[id].ready) peer[id].ready = 1, peer[id].ready_ns = now, peer[id].burst_owed = 1, peer[id].sync_end = 0, rt_log("coop: en: player %d runs this enemy sync", id);
        int ps = coop_sess_peer(id);
        if (ps != peer[id].state) {
            static const char *const word[] = { "runs", "is paused", "is in a load", "is silent", "is gone" };
            rt_log("coop: en: player %d %s", id, word[ps]);
            peer[id].state = (uint8_t)ps;
        }
        if (ps == COOP_SESS_PAUSED) { if (!peer[id].paused_ns) peer[id].paused_ns = now; } else peer[id].paused_ns = 0;
        if (ps == COOP_SESS_LOADING) { if (!peer[id].loading_ns) peer[id].loading_ns = now; } else peer[id].loading_ns = 0;
        if (ps == COOP_SESS_LOADING) peer[id].was_loading = 1;
        else if (ps == COOP_SESS_RUNS && peer[id].was_loading) peer[id].was_loading = 0, peer[id].burst_owed = 1;   // it ran again after a load
        any = 1;
    }
    STAGE(4);
    int session = any && !bad, loading = coop_sess_loading();
    static int was_session, was_loading;
    if (!session) {
        if (was_session) { void coop_enemy_arm_flush(void); coop_enemy_arm_flush(); }   // (its copy parts' open flights judged: coop_enemy_arm.c)
        if (was_session) deactivate(0), rt_log("coop: en: no session: every enemy is this game's own, the table is empty");
        was_session = 0, session_ns = 0;
        atomic_store(&en_active, 0);
        CoopCtrMsg m;
        while (coop_msg_recv(COOP_MSG_ENEMY, &m)) { }
        plat_mutex_unlock(&en_lock);
        STAGE(0), atomic_store(&tick_out_ns, en_now());
        return;
    }
    was_session = 1;
    if (!session_ns) session_ns = now;
    if (loading && !was_loading) deactivate(1), rt_log("coop: en: this game is in a load: its copies are let go and its enemies offered");
    if (!loading && was_loading) {
        load_end_ns = now;
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) peer[id].sync_end = 0;
        rt_log("coop: en: this game's load ended: it claims nothing until every peer has stated what it has");
    }
    was_loading = loading;
    atomic_store(&en_active, !loading);

    static CoopCtrMsg m;
    STAGE(5);
    while (coop_msg_recv(COOP_MSG_ENEMY, &m)) take_msg(&m);
    STAGE(6);

    for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
        if (peer[id].ready && peer[id].burst_owed && !loading) peer[id].burst_owed = 0, burst(id);

    // Offers end here: a load offers everything at once, and an offer nobody took in 2 s lets the enemy rest (S 4.5).
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner != me || e->life != EN_LIVE) continue;
        if (loading && (!e->offered || e->offer_to)) e->offer_to = 0, e->offered = 1, e->offer_all = 1, e->offer_ns = now, row_send(0, ENM_OFFER, e, 1), en_log_own(e, "offered", "this game is in a load");
        if (e->offered && !e->offer_to && now - e->offer_ns >= 2 * SEC) gone(e, "nobody claimed it in 2 s");
    }
    // An entry of another game with no declaration: asked for (S 11.4).
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner == me || e->have_decl || !e->need_ns || now - e->need_ns < SEC / 2) continue;
        MNeed n = {e->id};
        en_send(en_peer_id(e->owner), ENM_NEED, &n, sizeof n);
        e->need_ns = now + 3 * SEC - SEC / 2;
    }
    {   // INDEX (S 11.3): what this game runs, every 2 s; a peer whose table differs twice in a row asks for everything
        static uint64_t sent_ns;
        if (now - sent_ns >= 2 * SEC && !loading) {
            sent_ns = now;
            MIndex ix = {0, 0, 0};
            ix.hash = index_of(me, &ix.count);
            for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
                if (!peer[id].ready) continue;
                if (peer[id].out_r == peer[id].out_w) coop_ctr_send(id, ENM_INDEX, 0, &ix, sizeof ix);   // (not while something is owed to it)
                MIndex theirs;
                uint64_t age = 0;
                if (!peer[id].sync_end || coop_ctr_latest(id, ENM_INDEX, 0, &theirs, sizeof theirs, &age) != (int)sizeof theirs || age > 3 * SEC) continue;
                uint32_t n = 0, h = index_of(peer[id].inc, &n);
                if (n == theirs.count && h == theirs.hash) { peer[id].index_bad = 0; continue; }
                if (++peer[id].index_bad >= 2 && now - peer[id].need_all_ns > 10 * SEC) {
                    MNeed nd = {{0, 0, 0}};
                    peer[id].need_all_ns = now, peer[id].index_bad = 0;
                    en_send(id, ENM_NEED, &nd, sizeof nd);
                    rt_log("coop: en: this game's table of player %d's enemies differs from its own (%u here, %u there): asked for everything", id, n, theirs.count);
                }
            }
        }
    }
    STAGE(7);
    out_flush();
    STAGE(8);
    {   // The record, once a second: the table as counts and one number two games with equal tables agree on.
        static uint64_t said_ns;
        if (now - said_ns >= SEC) {
            said_ns = now;
            int live = 0, mine = 0, bound = 0, uns = 0;
            uint32_t h = 0;
            for (int i = 0; i < EN_N; i++) {
                const En *e = &en_tab[i];
                if (!e->used) continue;
                if (e->life == EN_UNSYNCED) { uns++; continue; }
                live++, mine += e->owner == me, bound += e->cell >= 0;
                uint32_t x = fnv(2166136261u, &e->id.a, 8);
                x = fnv(x, &e->id.b, 4), x = fnv(x, &e->owner, 8), x = fnv(x, &e->epoch, 4), x = fnv(x, &e->life, 1);
                h ^= x;
            }
            // (the most entries in use at once since the session began, and the entries refused for a full table:
            // PLAN.md "Animals: one world", item 7, whether horses, animals and enemies fit EN_N)
            static int peak;
            if (live + uns > peak) peak = live + uns;
            rt_log("coop: en: table: %d entries (%d this game's, %d with an actor here), %d unsynced, %d resting, %d tombstones; table number %08x; "
                   "%u changes of owner, %u messages dropped, %u not sent (queue full), %u table full; peak %d of %d entries, %u entries refused",
                   live, mine, bound, uns, n_rest, n_tomb, h, n_changes, n_dropped, n_out_full, n_full, peak, EN_N, n_full_ent);
        }
    }
    plat_mutex_unlock(&en_lock);
    STAGE(0), atomic_store(&tick_out_ns, en_now());
}

// ---- Phase 0 ----------------------------------------------------------------------------------------------------------
void coop_enemy_phase0(Cpu *c) {
    { void en_jav_sweep(Cpu *c); en_jav_sweep(c); }   // (coop_enemy_fx.c: the perfect-dodge permissions held for copies, checked every frame; no en_lock)
    coop_lock_wait(&en_lock);
    if (!atomic_load(&en_active)) { plat_mutex_unlock(&en_lock); return; }
    uint64_t now = en_now();
    uint32_t frame = coop_sess_frame_no();
    {   // Test (TOTK_COOP_EN_TEST_SHADOW=1, in one game): this game's Link is put where the first other player's stand-in
        // stands, every frame, so that whatever strikes that player in the game that runs the enemy would strike this
        // Link from the enemy's copy here: the measure of whether a copy's blow hurts this game's player.
        static int on = -1;
        if (on < 0) on = cfg_get("TOTK_COOP_EN_TEST_SHADOW") != NULL;
        if (on) {
            int coop_player_actors(uint64_t *actors, int *net_ids, int max);   // coop_players.c
            uint64_t co[1], link = coop_player_actor();
            int ids[1];
            float p[3];
            if (link && coop_player_actors(co, ids, 1) == 1 && co[0] && coop_rd(co[0] + COOP_ACTOR_POS, p, 12)) {
                memcpy((void *)(uintptr_t)(link + COOP_ACTOR_POS), p, 12);
                static int said;
                if (!said++) rt_log("coop: en: test: this Link is kept where player %d's stand-in stands (%.1f %.1f %.1f)", ids[0], p[0], p[1], p[2]);
            }
        }
    }
    moon_watch();
    {   // The record: this game's Link's life at each change (what an owner's and a copy's attacks take from it).
        static int32_t was = -1;
        static int said;
        uint64_t link = coop_player_actor();
        int coop_life_of(uint64_t a);   // coop_players.c
        int32_t hp = link ? coop_life_of(link) : -1;
        if (hp != was && hp >= 0 && was >= 0 && said++ < 300) rt_log("coop: en: this Link's life %d -> %d", was, hp);
        if (hp >= 0) was = hp;
    }
    for (int i = 0; i < EN_MAP_N; i++) {
        EnCell *m = &en_map[i];
        uint64_t a = atomic_load(&m->actor);
        if (a <= 1) continue;
        if (!en_alive(a, atomic_load(&m->gen))) {
            int32_t st = 0;
            // (an actor not ready yet, state 0 or 1, keeps its cell; one going away or gone gives it up)
            if (coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st < 2 && frame - atomic_load(&m->frame) < 600) continue;
            int16_t ei = atomic_load(&m->en);
            if (ei >= 0 && en_tab[ei].used && en_tab[ei].cell == i) en_tab[ei].actor = 0, en_tab[ei].gen = 0, en_tab[ei].cell = -1;
            atomic_store(&m->en, -1), atomic_store(&m->state, EM_FREE), atomic_store(&m->actor, 1);
            continue;
        }
        int st = atomic_load(&m->state);
        // (a copy that ended as its owner did and was not removed in its time: this game's own again, as a freed cell is)
        if (st == EM_COPY && m->end_hold && atomic_load(&m->en) < 0 && (int32_t)(frame - m->end_hold) > 0) {
            m->end_hold = 0, m->retry = 1, atomic_store(&m->state, EM_OWN), st = EM_OWN;
            static int said_eh;
            if (said_eh++ < 20) rt_log("coop: en: death: the copy %llx, ended as its owner did, was not removed in 2 s: this game's own again", (unsigned long long)a);
        }
        if (st == EM_NEW || st == EM_OWN) cell_resolve(m, now, frame);
    }
    { void en_touch_scan(Cpu *c, uint64_t now); en_touch_scan(c, now); }   // (what this Link stands on or climbs, for own_pass: coop_enemy_copy.c)
    own_pass(now, frame);
    en_mode_phase0();   // (its enemies' modes: coop_enemy_mode.c)
    remake_pass(now);
    en_hit_phase0();
    en_copy_phase0(c);
    en_shot_phase0();
    { void en_pose_phase0(void); en_pose_phase0(); }   // coop_enemy_pose.c
    { void en_loot_phase0(Cpu *c); en_loot_phase0(c); }   // coop_enemy_loot.c
    { void en_rel_phase0(void); en_rel_phase0(); }        // coop_enemy_rel.c: each enemy's holder and reserve children
    { void en_placed_phase0(void); en_placed_phase0(); }  // coop_enemy_placed.c: placed enemies other games run here
    part_tombs_phase0(c, coop_sess_frame_no());          // a placed part its enemy's AI deleted (an Evermean's tree)
    { void en_fx_phase0(Cpu *c); en_fx_phase0(c); }       // coop_enemy_fx.c
    out_flush();
    plat_mutex_unlock(&en_lock);
}

// ---- The actor's own thread --------------------------------------------------------------------------------------------
// The entry of an actor's calc (main+0x41bb20, x0 the actor), before the older handlers of that address.
int coop_enemy_calc(Cpu *c) {
    uint64_t actor = c->x[0];
    {
        static _Atomic uint64_t said_ns;
        uint64_t now = en_now(), in = atomic_load_explicit(&tick_in_ns, memory_order_relaxed), out = atomic_load_explicit(&tick_out_ns, memory_order_relaxed), said = atomic_load_explicit(&said_ns, memory_order_relaxed);
        if (in && now > in + 3 * SEC && now > out + 3 * SEC && now > said + 10 * SEC && atomic_compare_exchange_strong(&said_ns, &said, now))
            rt_log("coop: en: the net tick has not come round for %.1f s: it %s (stage %d)", (double)(now - in) / 1e9, out >= in ? "is not called" : "stands inside the enemy sync", atomic_load(&tick_stage));
    }
    { int coop_sage_calc(Cpu *c, uint64_t actor); if (coop_sage_calc(c, actor)) return 0; }   // (a Sage copy: its brain emptied from its first calc, coop_sage.c)
    EnCell *m = actor ? map_touch(actor) : NULL;
    if (!m) return 0;
    atomic_store_explicit(&m->frame, coop_sess_frame_no(), memory_order_relaxed);
    en_copy_precalc(c, actor, m);
    { void en_slow_calc(Cpu *c, uint64_t actor, EnCell *m); en_slow_calc(c, actor, m); }   // (another game's slow motion on this game's own enemy: coop_enemy_copy.c)
    { void en_test_verb(Cpu *c, uint64_t actor, EnCell *m); en_test_verb(c, actor, m); }   // (TOTK_COOP_TEST_VERB, coop_enemy_act.c)
    { void en_test_behave(Cpu *c, uint64_t actor, EnCell *m); en_test_behave(c, actor, m); }   // (TOTK_COOP_TEST_BEHAVE, coop_enemy_act.c)
    return 0;
}

// The blood moon's start in this game (main+0x21cd650, from en_copy_hook): the life number goes up by one and every
// game is told, so each drops what the moon brings back. Not twice for one moon: a game told of the moon less than
// five minutes ago does not raise the number again when its own moon begins.
void en_moon_local(void) {
    coop_lock_wait(&en_lock);
    int asked = moon_asked;   // (the moon it was told of: stated already)
    moon_asked = 0, moon_want_ns = 0, moon_own_ns = en_now();
    if (asked) rt_log("coop: en: moon: the one another game told of begins here");
    if (!asked && atomic_load(&en_active) && (!moon_ns || en_now() - moon_ns > 300 * SEC)) {
        MSyncEnd se = {life_no + 1, 0};
        moon_apply(se.life_no, "this game's blood moon");
        en_send_all(ENM_MOON, &se, sizeof se);
    }
    plat_mutex_unlock(&en_lock);
}

// Every enemy message number once (the build refuses one taken twice: a duplicate case value is a compile error). ENM_AIM
// was 81 beside ENM_BLOW for a day, and the aim's reader took every blow sent whole and dropped it: no copy's player's
// blow reached its owner's damage step (2026-11-24). A new ENM_* number goes in coop_enemy.h ENM_ALL alone.
__attribute__((unused)) static int enm_numbers_once(int t) {   // (from coop_enemy.h ENM_ALL)
    switch (t) {
#define ENM_CASE(n) case n:
        ENM_ALL(ENM_CASE)
#undef ENM_CASE
        return 1;
    default: return 0;
    }
}
