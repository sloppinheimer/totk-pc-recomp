// The sync of enemies made at run time. Its packets come in through the HIT channel's reader (coop_hitchan.c). The key it gives an enemy is that enemy's identity
// in the enemy sync (coop_world_spawn_key).
#include <math.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"
#include "coop_far.h"
#include "coop_game.h"
#include "coop_ctr.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_notices.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_enemy.h"
#include "coop_enemy_rel.h"
#include "coop_mount.h"
#include "coop_spawn.h"
#include "coop_test_spawn.h"
#include "coop_spawn_sync.h"
#include "coop_story.h"
#include "coop_world.h"


// Enemies made at run time (no place in the map: a night's Stalkoblins, a spawner's) are made in the other games
// too; each such actor's key is the one its maker gave it, kept here.
#define KEYED_N 128
// nh: the actor's name hash when it was given its key: one with another name at that address is another actor.
// id: its id then. The game writes [actor+0x10] in its base constructor main+0x689e50 alone: -1 first, then the manager's
// counter ([mgr+0x420], one more each), or, when the create gives a reference object, that object's own id ([ref+0x48])
// unless it is -1 [read]. The constructor runs in the create's worker, before the actor's state leaves 0 and before any
// hook or handle of ours sees it, so the id stands at every place here that keeps one. No later write to it was found
// (a search of the lifted code's stores, which cannot see one through every register); the game's own link test rests on
// it staying (main+0x155ec), and in the 6,434 copies the records of 2026-11-26 claimed, the id at the address was the
// link's at the claim and again at the first ready [seen]. Two actors can share an id through one reference object kept
// past the first (main+0x54c354 leaves its id while its +0x58 is set): they are not told apart here.
// Without it an animal made at a freed animal's address, of its name and before keyed_prune's next second, took that
// one's key and was never sent: in the records of 2026-11-26 and build/pose1130, 48 of 712 animals with a key had one
// first given 106 m to 5.6 km away, 46 of them at the very address that one's actor had.
// Threads: coop_spawn_key_child runs in coop_enemy_phase0, the rest in coop_tick. An entry of keyed, spawned_mine and
// made_held is taken by its used going 0 to 1 (entry_take), filled, then published by its actor (spawned_mine: its key),
// and let go of by the one whose exchange clears that: two threads never fill one entry, and neither clears what the
// other has put there since it looked.
static struct { _Atomic uint64_t actor; _Atomic uint32_t key; uint32_t nh; _Atomic uint32_t id, used; } keyed[KEYED_N];
static int entry_take(_Atomic uint32_t *used) {
    uint32_t z = 0;
    return !atomic_load_explicit(used, memory_order_relaxed) && atomic_compare_exchange_strong(used, &z, 1u);
}
static int entry_drop(_Atomic uint64_t *actor, _Atomic uint32_t *used, uint64_t a) {   // (1: it was a's and is free now)
    if (!a || atomic_load(actor) != a || !atomic_compare_exchange_strong(actor, &a, 0ull)) return 0;
    atomic_store(used, 0u);
    return 1;
}
static void keyed_drop(uint64_t a) {
    for (int i = 0; i < KEYED_N; i++) entry_drop(&keyed[i].actor, &keyed[i].used, a);
}
static uint32_t actor_id(uint64_t a) {   // (0: not known: it did not read, or the constructor's -1)
    uint32_t id = 0;
    return a && coop_rd(a + 0x10, &id, 4) && id != ~0u ? id : 0;
}
// Whether the actor at a is another than the one whose id was kept. Only two known ids that differ say so: one that did
// not read then or now loses nothing (no key dropped, nothing told gone), and is taken once it reads (keyed_prune,
// spawn_tick).
static int id_other(uint32_t kept, uint64_t a) {
    uint32_t id = kept ? actor_id(a) : 0;
    return id && id != kept;
}
uint32_t coop_world_spawn_key(uint64_t a) {   // 0: not an actor the spawn sync announced or made
    for (int i = 0; i < KEYED_N; i++)
        if (atomic_load_explicit(&keyed[i].actor, memory_order_acquire) == a)
            return keyed[i].nh == coop_world_name_hash(a) && !id_other(atomic_load_explicit(&keyed[i].id, memory_order_relaxed), a) ? atomic_load_explicit(&keyed[i].key, memory_order_relaxed) : 0;
    return 0;
}
// Whether an actor here other than a, alive (state 2 to 6) and of the name it was keyed under, holds that key (spawn_send)
static int key_held_by_other(uint32_t key, uint64_t a) {
    for (int i = 0; key && i < KEYED_N; i++) {
        uint64_t b = atomic_load_explicit(&keyed[i].actor, memory_order_acquire);
        if (b && b != a && atomic_load_explicit(&keyed[i].key, memory_order_relaxed) == key && keyed[i].nh == coop_world_name_hash(b) && !id_other(atomic_load_explicit(&keyed[i].id, memory_order_relaxed), b) &&
            coop_actor_live(b))
            return 1;
    }
    return 0;
}
// A log only, which changes nothing the sync does: the Talus arms not made by name here, as this game's own Talus of
// that place (in the world or being made) makes its own (spawn_make), are listed until this game keys an arm of its own
// under that key (keyed_set, as its own arm is found or sent with the same part key). One no arm of this game takes in
// 30 s is said in the log as missing here, with the counts (held, released, never), so a Talus whose relation never
// keys its arms shows (the lead's review of 38ce7a8d0); its Talus dying within the 30 s reads the same. A full list
// is said once and the arm counted as not followed, apart from the held count. Threads: spawn_make (from spawn_take
// and remake_tick) and spawn_tick run in coop_tick (coop_spawn.c, the thread that polls the gamepad); keyed_set runs
// there and also from coop_spawn_key_child in coop_enemy_phase0 (at GameDataMgr::calc). An entry is filled before its
// key is stored, and taken by a compare-exchange of the key, so each entry is counted as released or never once.
#define ARM_HELD_N 32
static struct { _Atomic uint32_t key; uint64_t ns; char name[48], talus[48]; } arm_held[ARM_HELD_N];
static _Atomic uint32_t arm_held_n, arm_released_n, arm_never_n, arm_unfollowed_n;
static void arm_held_add(uint32_t key, const char *name, const char *talus) {
    int f = -1;
    for (int i = 0; i < ARM_HELD_N; i++) {
        uint32_t x = atomic_load(&arm_held[i].key);
        if (x == key) return;   // (held already: a resent SPAWN)
        if (f < 0 && !x) f = i;
    }
    if (f < 0) {   // (full: not followed, counted apart, so held = released + never + still listed + this)
        uint32_t u = atomic_fetch_add(&arm_unfollowed_n, 1) + 1;
        if (u == 1 || !(u % 100))
            rt_log("coop: spawn sync: %s %08x: not made by name for this game's own %s; the list of such arms is full (%d): not followed (%u so far)", name, key, talus, ARM_HELD_N, u);
        return;
    }
    atomic_fetch_add(&arm_held_n, 1);
    arm_held[f].ns = plat_now_ns();
    snprintf(arm_held[f].name, sizeof arm_held[f].name, "%s", name);
    snprintf(arm_held[f].talus, sizeof arm_held[f].talus, "%s", talus);
    atomic_store(&arm_held[f].key, key);
}
static void arm_held_release(uint32_t key) {
    for (int i = 0; key && i < ARM_HELD_N; i++) {
        uint32_t want = key;
        if (atomic_load_explicit(&arm_held[i].key, memory_order_acquire) != key) continue;
        char nm[48];
        uint64_t ns = arm_held[i].ns;
        memcpy(nm, arm_held[i].name, sizeof nm);   // (read before the entry is let go of and filled again)
        if (atomic_compare_exchange_strong(&arm_held[i].key, &want, 0)) {
            uint32_t r = atomic_fetch_add(&arm_released_n, 1) + 1;
            if (r <= 20 || !(r % 100))
                rt_log("coop: spawn sync: %s %08x: this game's own arm of its Talus took the key after %.1f s (arms held for a Talus here: %u, released: %u, never: %u)",
                       nm, key, (double)(plat_now_ns() - ns) / 1e9, atomic_load(&arm_held_n), r, atomic_load(&arm_never_n));
        }
    }
}
static void arm_held_tick(uint64_t now) {
    for (int i = 0; i < ARM_HELD_N; i++) {
        uint32_t key = atomic_load(&arm_held[i].key), want = key;
        if (!key || now - arm_held[i].ns < 30000000000ull || !atomic_compare_exchange_strong(&arm_held[i].key, &want, 0)) continue;
        uint32_t n = atomic_fetch_add(&arm_never_n, 1) + 1;
        rt_log("coop: spawn sync: %s %08x: not made by name for this game's own %s, and no arm of its own here took its key in 30 s: missing here (arms held for a Talus here: %u, released: %u, never: %u)",
               arm_held[i].name, key, arm_held[i].talus, atomic_load(&arm_held_n), atomic_load(&arm_released_n), n);
    }
}
// An entry taken before its actor is there, for a copy asked for (made[].slot: its index + 1, 0 none free): the copy's SPAWN is
// answered as it is asked for, so nobody sends it again, and with no entry left at its claim it stood under no key.
static int keyed_reserve(void) {
    for (int i = 0; i < KEYED_N; i++) if (entry_take(&keyed[i].used)) return i + 1;
    return 0;
}
static void keyed_unreserve(int slot) { if (slot) atomic_store(&keyed[slot - 1].used, 0u); }
// Gives the actor a that key. 1: it has it; 0: every entry is taken, and nothing may be said or answered as if it had: each
// caller leaves what it was doing to be asked again. was: an actor that gives its key up to a (0 none): its entry serves a
// when a has none, so a full table does not stop the hand-over; it is keyed no more once this says 1, and keeps its key at
// 0. slot: an entry kept for a (keyed_reserve, 0 none), used or let go of here. One thread at a time (keyed_lk), so an
// actor has one entry, and one given here is not given again before this has answered.
static _Atomic int keyed_lk;
static void keyed_lock(void) { while (atomic_exchange_explicit(&keyed_lk, 1, memory_order_acquire)) {} }
static void keyed_unlock(void) { atomic_store_explicit(&keyed_lk, 0, memory_order_release); }
static int keyed_give(uint64_t a, uint32_t key, uint64_t was, int slot) {
    if (!a) return 0;
    uint32_t nh = coop_world_name_hash(a), id = actor_id(a);
    int f = -1;
    keyed_lock();
    for (int i = 0; i < KEYED_N && f < 0; i++) {   // (its own entry, taken back: entry_drop on the other thread leaves it meanwhile)
        uint64_t x = a;
        if (atomic_load(&keyed[i].actor) == a && atomic_compare_exchange_strong(&keyed[i].actor, &x, 0ull)) f = i;
    }
    for (int i = 0; was && i < KEYED_N && f < 0; i++) {
        uint64_t x = was;
        if (atomic_load(&keyed[i].actor) == was && atomic_compare_exchange_strong(&keyed[i].actor, &x, 0ull)) f = i;
    }
    if (f >= 0) keyed_unreserve(slot);
    else f = slot - 1;
    for (int i = 0; i < KEYED_N && f < 0; i++) if (entry_take(&keyed[i].used)) f = i;
    if (f >= 0) {
        keyed[f].nh = nh, atomic_store_explicit(&keyed[f].id, id, memory_order_relaxed), atomic_store_explicit(&keyed[f].key, key, memory_order_relaxed);
        atomic_store(&keyed[f].actor, a);
        if (was && was != a) keyed_drop(was);
    }
    keyed_unlock();
    if (f < 0) {
        static _Atomic uint32_t n_full;
        uint32_t n = atomic_fetch_add(&n_full, 1) + 1;
        if (n <= 20 || !(n % 1000)) rt_log("coop: spawn sync: no room to key %08x: asked again later (%u so far)", key, n);
        return 0;
    }
    arm_held_release(key);
    return 1;
}
static int keyed_set(uint64_t a, uint32_t key) { return keyed_give(a, key, 0, 0); }
// Entries of actors gone (or another actor at the address) let go of, once a second (spawn_tick).
static void keyed_prune(void) {
    for (int i = 0; i < KEYED_N; i++) {
        uint64_t a = atomic_load(&keyed[i].actor);
        if (!a) continue;
        uint32_t kept = atomic_load_explicit(&keyed[i].id, memory_order_relaxed), key = atomic_load_explicit(&keyed[i].key, memory_order_relaxed);
        if (coop_actor_live(a) && keyed[i].nh == coop_world_name_hash(a)) {
            if (!kept) atomic_store_explicit(&keyed[i].id, actor_id(a), memory_order_relaxed);   // (taken now that it reads)
            if (!id_other(kept, a)) continue;
            static uint32_t n;   // (another actor of its name there: before the id, it took the key)
            if (n++ < 40 || !(n % 100)) {
                char nm[48];
                rt_log("coop: spawn sync: %s %llx (id %08x) stands where %08x's actor (id %08x) stood: not that one (%u so far)",
                       coop_actor_name(a, nm, sizeof nm), (unsigned long long)a, actor_id(a), atomic_load(&keyed[i].key), kept, n);
            }
        }
        keyed_lock();   // (not one put there since, another actor made at that address keyed by the other thread too)
        if (atomic_load_explicit(&keyed[i].id, memory_order_relaxed) == kept && atomic_load_explicit(&keyed[i].key, memory_order_relaxed) == key) entry_drop(&keyed[i].actor, &keyed[i].used, a);
        keyed_unlock();
    }
}

// ---- enemies made at run time, made in the other games too (TotK Online's way: it registers every actor the game
// hands over from its create queue, 1.2.1 main+0xcd7d40, and the other games make one by name; read for behaviour).
// The game hands a new actor over at main+0x89841c (ActorCreateInfo::getActor returning to main+0x898420; found from
// the 1.2.1 site by its code). An Enemy_ with no map placement (its placement hash, [actor+0x370]+0x88 in 1.2.1, 0) is
// sent to the others (SPAWN_KIND: its key, name, place, rotation), and each makes one there with that key; when it goes
// away here without dying (unloaded), SPAWN_GONE deletes the others' (a death goes by the enemy sync).
// What the spawn sync announces and makes (coop_enemy_spawn_synced): the enemies the enemy sync takes, and their parts.
#define BORN_N 256   // (a load hands over hundreds; only enemies are kept)
// (actor: the actor | 1 when it came from the create mark, so the mark and the actor are taken by one compare-and-swap;
// an actor is 8-aligned. A mark byte read apart from the actor could be another entry's: the lead's review of 4314878ce)
static struct { _Atomic uint64_t actor; _Atomic uint64_t at_ns; } born[BORN_N];   // handed over here (spawn_tick)
static _Atomic unsigned born_n;
static _Atomic uint32_t n_mark_sent;   // (enemies sent from the create mark: ones the hand-over did not see)
static void born_add(uint64_t a, int mark) {
    if (!a || !coop_net_on()) return;
    char nm[48];
    coop_actor_name(a, nm, sizeof nm);
    if (!coop_enemy_spawn_synced(nm)) return;   // (an enemy too, whichever enemy sync is on: its key here is its identity there)
    if (!mark)   // (handed over at the create queue too: not counted as the mark's)
        for (int k = 0; k < BORN_N; k++) {
            uint64_t want = a | 1;
            atomic_compare_exchange_strong(&born[k].actor, &want, a);
        }
    unsigned i = atomic_fetch_add(&born_n, 1) % BORN_N;
    atomic_store_explicit(&born[i].actor, 0, memory_order_release);
    atomic_store_explicit(&born[i].at_ns, plat_now_ns(), memory_order_relaxed);
    atomic_store_explicit(&born[i].actor, a | (mark ? 1u : 0u), memory_order_release);
}
void coop_actor_created(uint64_t a) { born_add(a, 0); }   // coop_spawn.c, from the getActor hook (any thread)
// An enemy the game marks created (coop_ent_id.c coop_ent_created_hook, main+0x54cb00, any thread) goes the same way.
// The auto placement's members are not handed over at the getActor hook (coop_enemy_loot.c, build/roll-items2), so an
// auto-placed enemy was sent only by spawn_scan, after four scans half a second apart, and one that died sooner was
// never sent: pose-pack's build/phx-b2, A's rolled Enemy_Octarock_Snow made under A's Link at 29830.82, killed by its
// landing shockwave and gone at 29832.59, with B holding its own member there for player 1's roll ("en: roll" in B's
// log) and the census naming it at no key in A only. One handed over both ways is sent once (spawn_send: coop_world_spawn_key).
// (a whole enemy only: a part, a bullet or a weak point, goes as before, by spawn_scan once its relation to its enemy is
// known, coop_enemy_rel.c; sent from the mark 0.3 s on it could go under a place key before that)
// An animal of the sync (coop_mount.c coop_mount_kind: land animals, horses, and birds and fish)
// goes the same way: area-made animals are the auto placement's members too, and the roll-wolves run of 2026-11-24 had
// two Animal_Fox_A made in A and never sent (no "spawn sync" line names an animal in A's log) while B held its own for
// A's roll (build/roll-wolves in moblin-builder's worktree; why spawn_scan did not send them is logged now: animal_not_sent).
void coop_actor_marked(uint64_t a) {
    if (!coop_net_on() || !a) return;
    char nm[48];
    coop_actor_name(a, nm, sizeof nm);
    if (!strncmp(nm, "Animal_", 7) || !strncmp(nm, "GameRomHorse", 12)) {
        if (coop_mount_kind(nm)) born_add(a, 1);
        return;
    }
    if (strncmp(nm, "Enemy_", 6) || coop_enemy_part_name(nm) || strstr(nm, "_Arm_") || strstr(nm, "_Head"))
        return;
    born_add(a, 1);
}
static struct { uint32_t key; char name[48]; float pos[3]; int state; uint64_t actor, ref, ns; int from; uint8_t gone, lk_said; int slot; _Atomic uint32_t drop; uint32_t sess, pres;
                _Alignas(16) uint8_t handle[0x40], link[0x40]; } made[32];   // the copies being made here (state 1, 2 made;
                                                                             // gone: its GONE came before it was ready, spawn_tick; slot: keyed_reserve)
// The game's own link to a copy, which its claim fills (main+0x1877160 -> main+0x61aa24(link, actor, 1): link+8 the
// actor's reference object [actor+0x1a8], link+0x10 the actor's id [actor+0x10] then, and a count on the reference
// object at +0x50 [ghidra]); live while [ref+0x48] is that id, its actor [ref+0x40] (coop_enemy_rel.c, "an actor link").
// The GONE-while-made delete goes by it (spawn_tick). Said in the log at the copy's claim, its first ready, a GONE for
// it, its delete and where it is let go of: build/parts-del1 read the copy's id, live, at each (the lead's review of
// 64c2753ee).
static int made_link(int k, uint32_t *id, uint32_t *rid, uint64_t *ra) {
    uint64_t ref = 0;
    memcpy(&ref, made[k].link + 8, 8);
    memcpy(id, made[k].link + 0x10, 4);
    *rid = 0, *ra = 0;
    if (!ref || !coop_rd(ref + 0x48, rid, 4)) return 0;
    *ra = coop_rd_ptr(ref + 0x40);
    return *id != ~0u && *rid == *id;
}
// The claim's link let go of once its slot is (its delete, its let-go, or before the slot's next claim, for a slot
// another path cleared): main+0x1aff9c(link), the game's own release, which takes its count back off the reference
// object (+0x50, main+0x1b9b8c), clears the hold its claim took (+0x4c, which main+0x61aa24 refuses another link of
// that kind while set) and sets the id to -1 [ghidra]. Before, each copy made here left both on its reference object
// (the lead's review of c0ac041f5).
static void made_link_release(Cpu *c, int k) {
    uint64_t ref = 0;
    uint32_t id = ~0u;
    memcpy(&ref, made[k].link + 8, 8), memcpy(&id, made[k].link + 0x10, 4);
    if (ref && id != ~0u) coop_guest_call(c, MOD_MAIN_BASE + COOP_LINK_FREE, (uint64_t)(uintptr_t)made[k].link, 0, 0, 0);
    memset(made[k].link, 0, sizeof made[k].link);
    memcpy(made[k].link + 0x10, &(uint32_t){~0u}, 4);
}
// A made[] slot cleared, on every path (its delete, its let-go, a claim or make that failed, coop_spawn_key_child's hand
// over, its player gone, made_peer_check): the claim's link released first (made_link_release). On spawn_tick's thread
// alone (coop_tick): coop_spawn_key_child, which runs in coop_enemy_phase0 at GameDataMgr::calc, a thread not shown to be
// this one, only sets the slot's drop to the key it saw, and spawn_tick clears it while the slot still holds that key's
// made copy (the lead's reviews of edaad5957 and 2a13d5e19).
static void made_clear(Cpu *c, int k) {
    made_link_release(c, k);
    keyed_unreserve(made[k].slot);   // (never claimed)
    made[k].state = 0, made[k].actor = 0, made[k].gone = 0, made[k].lk_said = 0, made[k].slot = 0;
    atomic_store(&made[k].drop, 0u);
}
// Keys whose copy was let go of here at its 10 s (spawn_tick), for a GONE that comes after and finds no copy by its
// key (spawn_take: keyed_prune may have let go of its key): said in the log, once a key.
static struct { uint32_t key; uint64_t ns; char name[48]; uint8_t gone; } let_go[64];
static int let_go_n;
// Whether the actor at a is the copy made[k] claimed (or the one it is still making, matched by name and place): by the id
// its claim's link keeps, so an actor made at the address of a copy freed in its first ten seconds is not it.
static int made_is(int k, uint64_t a) {
    uint32_t id = 0;
    if (!made[k].state || made[k].actor != a) return 0;
    if (made[k].state == 2) memcpy(&id, made[k].link + 0x10, 4);
    return !id_other(id == ~0u ? 0 : id, a);
}
static void made_link_say(int k, const char *when) {
    uint32_t id = 0, rid = 0, ag = 0;
    uint64_t ra = 0, a = made[k].actor;
    int live = made_link(k, &id, &rid, &ra);
    int32_t st = -1;
    int ard = a && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && coop_rd(a + 0x10, &ag, 4);
    rt_log("coop: spawn sync: %s %08x for player %d: link %s: id %08x, ref+0x48 %08x (%s), ref+0x40 %s; at the copy's address: %s state %d, +0x10 %08x%s",
           made[k].name, made[k].key, made[k].from, when, id, rid, live ? "live" : "dead",
           !ra ? "0" : ra == a ? "the copy" : "another actor", ard ? "" : "(unread)", st, ag,
           made[k].gone ? " (its GONE came while it was made)" : "");
}
static struct { _Atomic uint32_t key, used; uint64_t actor; uint32_t id; uint8_t dead; float pos[3]; } spawned_mine[64];   // (id: actor_id then; pos: the place its SPAWN gave, sent_again)
// Whether this game made the enemy of that key at run time and sent it (spawned_mine): coop_animal.c, an area-made
// animal another game made is not its sequence's here; coop_enemy.c, the maker claims it, not this game. A read of keys only: a torn read at worst answers a frame late.
int coop_spawn_made_here(uint32_t key) {
    for (int k = 0; k < 64; k++) if (key && spawned_mine[k].key == key) return 1;
    return 0;
}   // enemies this game made at run time and sent; dead: seen at life 0
static void sp_send(const SpawnPacket *sp);   // (SPAWN and SPAWN_GONE kept until answered: below, "acknowledged")
static void sp_resend(void);
static void sp_acked(const SpawnPacket *a, int from);
// The copies made here for another game, after made[] let go of them: deleted once far from every player (coop_far.c),
// as TotK Online's server disposes of an actor 1000 m from every player and its client deletes a runtime-made one.
static struct { _Atomic uint64_t actor; _Atomic uint32_t used; uint32_t key, id; int from; char name[48]; } made_held[64];   // (id: actor_id then)
static void made_held_drop(int k, uint64_t a) { entry_drop(&made_held[k].actor, &made_held[k].used, a); }
// The key of the enemy TOTK_COOP_TEST_SPAWN made (coop_test_spawn.c), in the game that made it (set when it is announced)
// and in the others (its SPAWN carries a mark: SpawnPacket.pad 1). coop_life.c keeps that enemy from its own AI's far
// delete in every game, so the session test does not bounce it between games (history/PLAN.md step 3 part 5).
static _Atomic uint32_t test_foe_key;
int coop_spawn_is_test_foe(uint64_t a) {
    uint32_t k = atomic_load_explicit(&test_foe_key, memory_order_relaxed);
    return k && a && coop_world_spawn_key(a) == k;
}
int coop_spawn_made_for_other(uint64_t actor) {
    for (int k = 0; actor && k < 64; k++) if (made_held[k].actor == actor && !id_other(made_held[k].id, actor)) return 1;
    return 0;
}
static void made_held_add(uint32_t key, uint64_t a, int from, const char *name) {
    for (int k = 0; k < 64; k++) made_held_drop(k, a);   // (an entry of one freed at this address)
    int f = -1;
    for (int k = 0; k < 64 && f < 0; k++) if (entry_take(&made_held[k].used)) f = k;
    if (f < 0) return;   // (full: not swept)
    made_held[f].id = actor_id(a), made_held[f].key = key, made_held[f].from = from;
    snprintf(made_held[f].name, sizeof made_held[f].name, "%s", name);
    atomic_store(&made_held[f].actor, a);   // (last: coop_spawn_key_child reads these on another thread)
}
// The actor's parent by the game's update dependencies, as main+0x281168 walks them (docs/coop/facts/engine.md 2.3):
// the actor's ring at +0x1c0 holds u16 indices (capacity +0x1c8, first +0x1cc, count +0x1d0) into the edge table at
// [[main+0x395da68]]+0x2f8 (16-byte {parent, child} entries, count +0x2f0); the first edge whose child is the actor
// names its parent. Read without the table's lock (+0x328): a torn read gives a wrong parent or none, and only decides
// whether a part is sent. 0: none read.
static uint64_t dep_parent(uint64_t a) {
    uint64_t sys = coop_rd_ptr(MOD_MAIN_BASE + COOP_EDGE_TABLE_SLOT);
    sys = sys ? coop_rd_ptr(sys) : 0;
    uint64_t ring = coop_rd_ptr(a + 0x1c0), edges = sys ? coop_rd_ptr(sys + 0x2f8) : 0;
    int32_t cap = 0, first = 0, n = 0;
    uint32_t ne = 0;
    if (!ring || !edges || !coop_rd(a + 0x1c8, &cap, 4) || !coop_rd(a + 0x1cc, &first, 4) || !coop_rd(a + 0x1d0, &n, 4) ||
        !coop_rd(sys + 0x2f0, &ne, 4) || cap <= 0 || n <= 0 || n > cap || n > 64 || first < 0 || first >= cap)
        return 0;
    for (int i = 0; i < n; i++) {
        int j = first + i;
        if (j >= cap) j -= cap;
        uint16_t idx = 0;
        uint64_t e[2];
        if (!coop_rd(ring + (uint64_t)j * 2, &idx, 2) || idx >= ne || !coop_rd(edges + (uint64_t)idx * 16, e, 16)) continue;
        if (e[1] == a && e[0] && e[0] != a) return e[0];
    }
    return 0;
}
// A part made here by this game's copy of an enemy, its update parent (a Talus's arms, a weak point): the copy's AI is
// switched off, so its own body made it, and the owner's game, whose enemy makes its own, sends that one; its SPAWN
// gives this one its key (spawn_make). Sent from here, the owner's game made a second one, standing free where this one
// was announced: the enemy survey's Golem run, 2026-11-19, where A's Talus made its four arms and sent them, B made the
// four for A, then B's own Talus made its four (history/PLAN.md "Survey", item 1's follow-up).
static uint64_t part_of_copy(uint64_t a) {
    uint64_t p = dep_parent(a);
    return p && coop_enemy_is_copy(p) ? p : 0;
}
// Copies made here for another game that this game's own actor of their key replaced (spawn_send): deleted by
// spawn_tick, which has the guest's CPU.
static _Atomic uint64_t doomed[8];
// Once a second: each copy still that actor (alive, its name, its key) and far from every player is deleted with the
// game's own delete request; one gone or another actor now is forgotten.
static void far_sweep(Cpu *c) {
    static uint64_t last;
    uint64_t now = plat_now_ns();
    if (now - last < 1000000000ull) return;
    last = now;
    for (int k = 0; k < 64; k++) {
        uint64_t a = made_held[k].actor;
        if (!a) continue;
        char nm[48];
        if (!coop_actor_live(a) || strcmp(coop_actor_name(a, nm, sizeof nm), made_held[k].name) ||
            coop_world_spawn_key(a) != made_held[k].key) {
            made_held_drop(k, a);
            continue;
        }
        float d = 0;
        if (!coop_far_actor(a, &d)) continue;
        coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0);
        keyed_drop(a);
        rt_log("coop: far: %s %08x made here for player %d is %.0f m from every player: deleted", made_held[k].name,
               made_held[k].key, made_held[k].from, d);
        made_held_drop(k, a);
    }
}
// Test (TOTK_COOP_TEST_FAR_COPY=<s>[,name]): at that world time, a SPAWN as if the other player had sent one, of a
// Bokoblin (or that actor) 4 m in front of this Link, goes through spawn_take: a copy made here for that player, as
// the spawn sync makes them (the test spawn TOTK_COOP_TEST_SPAWN does not pass the create queues, so it is no spawn
// sync). With TOTK_COOP_TEST_FAR in both games, far_sweep then deletes it (tools/coop/far_3rd.txt).
static void far_copy_test(Cpu *c) {
    static int done;
    const char *v = cfg_get("TOTK_COOP_TEST_FAR_COPY");
    uint64_t me = coop_player_actor();
    if (done || !v || !me || frame_step_world_us() < (int64_t)(atof(v) * 1e6)) return;
    int other = 0, ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][COOP_NAME_SIZE];
    if (coop_net_players(ids, names, COOP_MAX_PLAYERS) > 0) other = ids[0];
    if (!other || !coop_ctr_incarnation(other)) return;   // (waits for the other player, and for its run to be known: spawn_take)
    done = 1;
    SpawnPacket sp = {.kind = SPAWN_KIND, .inc = coop_ctr_incarnation(other)};
    const char *nm = strchr(v, ',') ? strchr(v, ',') + 1 : "Enemy_Bokoblin_Junior";
    snprintf(sp.name, sizeof sp.name, "%s", nm);
    float p[3], r[9];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(me + COOP_ACTOR_ROT, r, 36)) return;
    for (int i = 0; i < 3; i++) sp.pos[i] = p[i] + 4 * r[i * 3 + 2];   // 4 m along the Link's forward (rotation column z)
    memcpy(sp.rot, r, 36);
    sp.key = coop_world_enemy_key(sp.name, sp.pos);
    rt_log("coop: test: far copy: %s %08x as if from player %d, at %.1f %.1f %.1f", sp.name, sp.key, other, sp.pos[0], sp.pos[1], sp.pos[2]);
    spawn_take(c, &sp, other);
}
// An enemy of this game sent to the others when it is placed nowhere in the map (every game has those) and is no
// copy of another's (made here for a player, or handed over to this game). From the create queues (born) and, since
// those never handed over an enemy in play (TOTK_COOP_TEST_BORN: only effects and prefab sets; a Keese in one game only,
// A play session, 2026-11-07), from the scan of the live enemies too (spawn_scan).
// A Talus arm's key: its Talus's identity in the enemy sync and the arm's name, the same in every game. Each game's Talus
// makes its four arms once, slept and woken for each throw [read: research enemy/moves Talus-arms.md, sections 1, 2
// and 5], and each was keyed where this game first saw it run: an arm the key let go of (keyed_prune, at its sleep)
// came back under a new key at its next wake, the other games made a new arm for it by name, and each game came to
// show four arms of its own and four of the other's (the tester's Talus play, 2026-11-20; and the ids of the Fort records
// [seen]). Keyed by its Talus, this game's arm and every other game's arm of that Talus and name are one: a SPAWN of it
// finds this game's own (spawn_make), and a key let go of is given back the same. Its Talus: the nearest live
// Enemy_Golem body (not a Pebblit) within 40 m that the enemy sync knows [guess: by place; the update-dependency edge to
// it comes only at the arm's first prepare, research Talus-arms.md section 4]. 0: not an arm, or no Talus known.
static uint32_t part_key(uint64_t a, const char *nm) {
    if (!en_talus_arm(nm)) return 0;
    float p[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) return 0;
    uint64_t best = 0, ha = 0;
    uint32_t hb = 0;
    float bd = 40;
    for (int i = 0; i < coop_world_enemy_n(); i++) {
        uint64_t t = coop_world_enemy_at(i);
        char tn[48];
        float q[3], d;
        coop_actor_name(t, tn, sizeof tn);
        if (!en_talus_body(tn)) continue;
        if (!coop_actor_live(t) || !coop_rd(t + COOP_ACTOR_POS, q, 12) || (d = coop_dist3(p, q)) > bd) continue;
        uint64_t xa = 0;
        uint32_t xb = 0;
        if (!coop_enemy_key(t, &xa, &xb)) continue;
        best = t, bd = d, ha = xa, hb = xb;
    }
    if (!best) return 0;
    uint32_t h = COOP_FNV_SEED ^ 0x41u;   // (FNV-1a of the Talus's identity and the arm's name)
    h = coop_fnv1a(h, &ha, 8), h = coop_fnv1a(h, &hb, 4);   // (their bytes low first)
    h = coop_fnv1a_str(h, nm);
    return h ? h : 1;
}
typedef struct { const char *name; uint32_t key; uint64_t found; } ArmFind;
static void arm_find_fn(uint64_t a, const char *nm, uint32_t wkey, void *arg) {   // (coop_actors_all: this game's arm of that key)
    ArmFind *f = arg;
    (void)wkey;
    if (f->found || strcmp(nm, f->name) || part_key(a, nm) != f->key || (coop_world_spawn_key(a) && coop_world_spawn_key(a) != f->key)) return;
    f->found = a;
}
static int reserve_child_name(const char *nm) {
    if (en_talus_arm(nm)) return 1;
    if (en_stal_head(nm)) return 1;
    // (a Talus's weak point, its WeakPointUser's actor, and an Evermean's Real, its Dummy's holder child: coop_enemy_rel.c
    // walk_weakpoints, walk_dummies. A Real whose Dummy has neither a placement nor a spawn key is never sent: each game's
    // own Dummy makes its own.)
    if (en_talus_ore(nm)) return 1;
    if (en_is_treant(nm) && !strstr(nm, "_Dummy")) return 1;
    // An enemy's shots, the census's Shooter reserves of enemy names (research enemy/gaps/R3-data q1_child_actors.tsv,
    // "shootable"): bullets, tar, tornadoes and a Stal Hinox's thrown bones, all from their Shooter's own table (R65),
    // which the relation walks. Each game's parent makes its own reserve at its load, the same in every game, and a
    // shot is the parent's Shooter's own record put to use, which the copies replay on their own record
    // (coop_enemy_shot.c). Sent under a place key before the relation knew them, they were made by name in the other
    // game, where no Shooter record stands behind them: the Gerudo boss's tornado's first calc reads its direction from
    // its record (main+0x232153c: the shootable [comps+0x440] finds it through its shooter link, +0x70, by main+0x1bf6488)
    // and game B read address 0x7c (build/survey-ds-gerudo, 2026-11-23); the Rito boss's tornado and SpreadBullets and
    // the Stalnox's Rib, Chin and Arm_L were made twice the same way (build/survey-ds-rito, build/survey-parts).
    // (the census's names exactly: a broader "Bullet" took Enemy_MiasmaBullet too, which no census enemy shoots, so it
    // would never have been sent)
    static const char *const w[] = {"Attention", "Giant_Bone_Eye", "Keese_Cadaver", "DungeonBoss_Rito_Thorns",
                                    "CaveMaster_Bullet", "Dragon_Darkness_Bullet_00", "DungeonBoss_Gerudo_Tornado",
                                    "DungeonBoss_Rito_SpreadBullet", "DungeonBoss_Rito_Tornado", "DungeonBoss_Zora_Bullet_",
                                    "LikeLike_Bullet", "MiddleBoss_Goron_Bullet", "Zombie_Bullet",
                                    "Giant_Bone_Arm", "Giant_Bone_Chin", "Giant_Bone_Rib"};
    for (size_t i = 0; i < sizeof w / sizeof *w; i++) if (strstr(nm, w[i])) return 1;
    return 0;
}
static _Atomic uint32_t n_copy_not_sent;   // (actors the enemy sync binds as another game's copy: not announced)
// Why an animal of the sync made here was not sent, once per name and reason (the roll-wolves foxes, above coop_actor_marked).
static void animal_not_sent(const char *nm, const char *why) {
    static struct { uint32_t h; } said[64];
    if (strncmp(nm, "Animal_", 7)) return;
    uint32_t h = COOP_FNV_SEED;
    h = coop_fnv1a_str(h, nm);
    h = coop_fnv1a_str(h, why);
    for (int k = 0; k < 64; k++) {
        if (said[k].h == h) return;
        if (!said[k].h) { said[k].h = h; rt_log("coop: spawn sync: %s made here not sent: %s (said once per name and reason)", nm, why); return; }
    }
}
// ---- A summon held until it wakes (the lead, 2026-11-26; build/wiz-kids3) ----------------------------------------------
// A Wizzrobe's holder makes its Keese and Chuchu asleep (state 3) at its holder create, in the game that runs it, and
// its summon wakes one later. Sent at its make, asleep, it went to a game whose copy Wizzrobe held no such child yet,
// which made one by name (spawn_make), and that one ran: in build/wiz-kids3 B's Wizzrobe made its Chuchu at 164124.7,
// "made here ... sent to the others", A made it by name, and it fought in A 26 s while B's slept, nobody's summon
// ("missing ... in A only 59 s"). So a holder child of a summon's kind (summon_kid: Enemy_Keese* but a swarm's
// Keese_Cadaver, Enemy_Chuchu*) asleep at its send is held, keyed by its relation as before, and sent once it is awake
// here while this game runs it and its parent (coop_spawn_key_child, which the relation's walk calls for each live child
// every ten frames); a game whose parent holds its own child takes the key on its own walk, as before. Counted.
// No list of held ones is kept (the lead's review of 60b623ccf: a list leaked its slots when a held summon died asleep,
// its holder went or its parent turned copy, matched a reused address, and was raced by two threads; and a summon the
// relation keyed before spawn_send saw it was never held, so never sent): a summon is held simply by not being sent
// asleep, and summon_late_tick, twice a second on the spawn sync's own tick (spawn_send's and spawned_mine's thread),
// sends any summon of this game's own that is awake, keyed by its relation and not sent yet (in no spawned_mine slot),
// whichever of the two keyed it first. Not one another game runs live under its key (coop_enemy_rt_kept_elsewhere: its
// owner's, taken here by this game's own child, "takes the key of the one made here", which sent again would give one
// key two owners and its going a SPAWN_GONE of the other's: the lead's second review). One that dies or goes asleep is
// never sent. Other holder children made asleep (a Stal's head, a Stalnox's eye, a Keese swarm's bodies and members, an
// Evermean's Real) are no summon_kid and go at their make as before: every game's own parent holds its own of them.
static int summon_kid(uint64_t a, const char *nm) {
    if (strncmp(nm, "Enemy_Chuchu", 12) && (strncmp(nm, "Enemy_Keese", 11) || strstr(nm, "Cadaver"))) return 0;
    uint64_t par = coop_enemy_rel_holder_parent(a, NULL, 0);
    char pn[48];
    // (a Keese swarm's members, Keese_AllDay in its slot Keese_AllDays, are its own in every game, placed or made with it,
    // as its bodies are: no summon; the "en: rel:" lines of build/night-moves/Chuchu, play-2100-swarm in both games)
    return par && strncmp(coop_actor_name(par, pn, sizeof pn), "Enemy_Keese_Swarm", 17);
}
static int asleep_st(uint64_t a) {
    int32_t st = 0;
    return coop_rd(a + COOP_ACTOR_STATE, &st, 4) && COOP_STATE_ASLEEP(st);
}
static _Atomic uint32_t n_held, n_held_sent;
static __thread int send_late;   // (this thread's spawn_send: a held summon now awake, keyed by its relation already)
static __thread int send_soft;   // (set by spawn_send when it said no for now only: a read failed, it fell asleep, or no room to key it)
// The keys this game's own actor took from a copy made here for another game ("takes the key of the one made here"):
// that game made the enemy first and owns it, though its first state may not have come yet (an entry of the enemy sync
// is made by its owner's first state, coop_enemy.c en_apply_owner, never at the SPAWN's receipt), so its
// coop_enemy_rt_kept_elsewhere is 0 until then. summon_late_tick never sends one of these keys (the lead's third
// review). The last 64, any thread.
static _Atomic uint32_t taken_key[64];
static _Atomic uint32_t taken_n;
static void taken_note(uint32_t key) { atomic_store(&taken_key[atomic_fetch_add(&taken_n, 1) % 64], key); }
static int taken_has(uint32_t key) {
    for (int i = 0; i < 64; i++) if (key && atomic_load(&taken_key[i]) == key) return 1;
    return 0;
}
static void show_note(uint64_t a, const char *nm);   // (below: the radius an animal of its kind is shown in)
static uint32_t asleep_own(const char *nm, const float p[3]);
static void asleep_drop(uint32_t key, const char *why);   // (below: a SPAWN held for later, let go of)
// A SPAWN's pad for this game's actor a: bit 0 the test enemy (every game keeps it from its far delete); a horse's coat
// and feet, as its game drew or took them from the save, bits 8..15 coat + 1, 16..19 feet + 1, which the copy is made
// with (spawn_make; coop_mount.c coop_horse_look).
static uint32_t sp_pad(uint64_t a, const char *nm) {
    uint32_t pad = a == coop_spawn_test_foe() ? 1u : 0u;
    int coat = 0, feet = 0;
    if (!strncmp(nm, "GameRomHorse", 12) && coop_horse_look(a, &coat, &feet)) pad |= (uint32_t)(coat + 1) << 8 | (uint32_t)(feet + 1) << 16;
    return pad;
}
// This game's own actor, sent under its key from one place and marked made again (the create mark or the create queue's
// hand-over, spawn_tick) SENT_AGAIN_M or more from it, is sent again where it stands, under the same key. The enemy
// survey of 2026-12-18 (build/survey-2026-12-18/Zonau_Robot): A's Animal_Heron_A 15f64cf18 was sent as bcf47ad6 at
// 111.7 133.5 528.4, 152 m from A's Link, 1 to 3 s before both Links were put 2.8 km away; 21 s later the game marked it
// made at 1946 143 2462, A's enemy sync claimed it there under that key, and spawn_send turned the mark away ("it has a
// key already"). B made none: no request of that key in its log, the heron's 90 m having kept it for later at the old
// place (asleep_keep, whose line stops at its 20th), where no Link came; nor did the enemy sync's re-make (no line of
// it names the key). In between A sent no GONE of the key and keyed_prune kept it, with spawned_mine holding at most 33
// of its 64 entries, so the address read a live Animal_Heron_A of no other id at every tick: one actor, kept asleep and
// put at the new place as it woke [inferred: its id and its first place's census line were not recorded, 152 m being
// past the census's 150 m, coop_check.c CENSUS_M].
// Not keyed again: the enemy sync had claimed it under that key 0.3 s before, and its entry keeps the key it took
// (coop_enemy.c cell_resolve); a new key would leave that entry claimed and the copies made under both. The other
// game takes the SPAWN again: a key it holds already is kept as it is (spawn_take, "have it": a copy follows its owner's
// state), and one it holds for later is held at the new place, or made there and the old place let go of (asleep_drop).
// An actor made at the freed address of another of its name and id is sent again the same way, by its place alone.
// Each line gives the id kept at the first send and the id now, so a later run tells the two apart. 1: sent again.
#define SENT_AGAIN_M 20.f
static int sent_again(uint64_t a, const char *nm, uint32_t key) {
    float p[3], r[9];
    for (int k = 0; k < 64; k++) {
        if (!key || atomic_load_explicit(&spawned_mine[k].key, memory_order_acquire) != key || spawned_mine[k].actor != a || id_other(spawned_mine[k].id, a)) continue;
        // (not while another game runs it and this one is its copy: its place is that game's, spawn_send)
        if (coop_enemy_is_copy(a) || !coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, r, 36)) return 0;
        float d = coop_dist3(spawned_mine[k].pos, p);
        if (!(d >= SENT_AGAIN_M)) return 0;
        SpawnPacket sp = {.key = key, .kind = SPAWN_KIND, .pad = sp_pad(a, nm)};
        snprintf(sp.name, sizeof sp.name, "%s", nm), memcpy(sp.pos, p, 12), memcpy(sp.rot, r, 36);
        float was[3];
        memcpy(was, spawned_mine[k].pos, 12), memcpy(spawned_mine[k].pos, p, 12);
        if (coop_life_of(a) != 0) spawned_mine[k].dead = 0;   // (alive now: its going is told again, spawn_tick)
        sp_send(&sp);   // (it replaces the first SPAWN's resends, if any are left: sp_out)
        static _Atomic uint32_t n;
        uint32_t c = atomic_fetch_add(&n, 1) + 1;
        if (c <= 40 || !(c % 100))
            rt_log("coop: spawn sync: %s %llx %08x marked made at %.1f %.1f %.1f, %.0f m from %.1f %.1f %.1f, where its key was sent (id %08x then, %08x now): sent again where it stands, under that key (%u so far)",
                   nm, (unsigned long long)a, key, p[0], p[1], p[2], d, was[0], was[1], was[2], spawned_mine[k].id, actor_id(a), c);
        return 1;
    }
    return 0;
}
static int spawn_send(uint64_t a, const char *nm) {
    if (coop_actor_placed(a)) { animal_not_sent(nm, "it has a placement hash ([actor+0x370]+0x88), so is taken as placed in every game"); return 0; }   // placed in the map: every game has it
    {   // (the enemy sync's copy of another game's enemy is never announced as this game's: a copy the sync binds before its
        // key reached keyed[] (its make's claim comes later than the 0.3 s of a create mark's hand-over) would go back to
        // its owner's game as a new enemy; the lead's review of 4314878ce)
        if (coop_enemy_is_copy(a)) {
            uint32_t k = atomic_fetch_add(&n_copy_not_sent, 1);
            if (k < 20 || !((k + 1) % 100)) rt_log("coop: spawn sync: %s %llx is the enemy sync's copy of another game's: not sent (%u so far)", nm, (unsigned long long)a, k + 1);
            return 0;
        }
    }
    if (coop_world_spawn_key(a) && !(send_late && coop_world_spawn_key(a) == coop_enemy_rel_key(a))) { animal_not_sent(nm, "it has a key already (sent, a copy, or taken over)"); return 0; }   // known by a key already (sent, a copy, or taken over)
    for (int k = 0; k < 64; k++) if (spawned_mine[k].key && spawned_mine[k].actor == a && !id_other(spawned_mine[k].id, a)) return 0;
    int ours = 0;   // a copy this game made for another
    for (int k = 0; k < 32 && !ours; k++) if (made_is(k, a)) ours = 1;
    float p[3], r[9];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, r, 36)) { send_soft = 1; return 0; }
    for (int k = 0; k < 32 && !ours; k++)
        if (made[k].state == 1 && !strcmp(made[k].name, nm) && coop_dist3(made[k].pos, p) < 2) ours = 1, made[k].actor = a;
    if (ours) { animal_not_sent(nm, "it is a copy this game made for another"); return 0; }
    uint32_t pkey = coop_enemy_rel_key(a);
    // (A Talus arm is never sent under its part key, the key of its Talus and name, before the relation walk keys it: the
    // walk keyed every one so sent within the second (39 of 39 in the saved logs that have the walk), and its GONE then
    // followed, so the other game made the arm by name for nothing and deleted it: build/night-moves Golem_D and
    // Octarock, B's arms of its Talus as it loaded, made in A before A's own Talus stood ("made by ? (its parent by the
    // relation)" in the census). Keyed by its relation, it is no one's to send either: every game's own Talus makes and
    // keys its own four, which take the key on their own walk.)
    // (a reserve or holder child whose relation is not known yet, its parent not walked, is not sent under a place key:
    // coop_enemy_rel.c keys it by its relation within ten frames of its parent's entry, and a scan that sees it run then
    // sends it by that key. By name, the census's reserve and holder children (research enemy/gaps/R3-data
    // q1_child_actors.tsv): a Talus's arms, a Stal head, a Hinox's eye and attention points, a Gleeok's attention, a Keese
    // swarm's cadavers; summons such as a Wizzrobe's Keese bear ordinary names and are sent once their parent is known)
    if (!pkey && reserve_child_name(nm)) return 0;
    if (pkey && !send_late && asleep_st(a) && summon_kid(a, nm)) {   // (held until it wakes: above)
        uint32_t k = atomic_fetch_add(&n_held, 1);
        if (k < 40) rt_log("coop: spawn sync: %s %llx %08x, a summon asleep in its holder: not sent while it sleeps (%u asks so far)", nm, (unsigned long long)a, pkey, k + 1);
        send_soft = 1;
        return 0;
    }
    // A disguised Yiga's enemy: its NPC's holder makes it with the NPC, asleep, in every game (slot Identity; a slot that does
    // not say IsCreateFirstWithHolder makes its children so, as a Stal's BoneHead does), and the reveal wakes it
    // (EventReplaceWithActorInHolder: OneShotActorHolderTryCancelSleepActor) [read: the packs, NpcAssassin.event.root]. Its
    // NPC is no enemy, so no relation keys it, and sent at its make it was made by name, awake, in a game that had not
    // loaded that traveller yet or had it elsewhere. So a Yiga asleep is not sent; one the reveal woke is seen running by
    // spawn_scan and goes then.
    if (!pkey && !strncmp(nm, "Enemy_Assassin_", 15) && asleep_st(a)) {
        static _Atomic uint32_t n_yiga;
        uint32_t k = atomic_fetch_add(&n_yiga, 1);
        if (k < 20) rt_log("coop: spawn sync: %s %llx is asleep (a disguised Yiga's, in its NPC's holder): not sent until it wakes (%u asks so far)", nm, (unsigned long long)a, k + 1);
        send_soft = 1;
        return 0;
    }
    SpawnPacket sp = {.key = pkey ? pkey : coop_world_enemy_key(nm, p), .kind = SPAWN_KIND};
    {   // (one made while this game plays an event, a quest's or a cutscene's: announced as any, so the other game has
        // its copy, which fights both players; counted and named: docs/coop/story-moments.md "What a quest makes")
        static _Atomic uint32_t n_story;
        if (coop_story_event_playing()) {
            uint32_t k = atomic_fetch_add(&n_story, 1);
            if (k < 40 || !((k + 1) % 100)) rt_log("coop: spawn sync: %s %llx made while this game plays an event (a quest's or a cutscene's): announced, the others show its copy (%u so far)", nm, (unsigned long long)a, k + 1);
        }
    }

    // This game's own actor where a copy made here for another game stands, of its key or its name within 3 m: that
    // game sent its own first, and this one is the same enemy made here by this game's own spawner. It takes the copy's
    // key and the copy goes; sent, both would carry the key (the enemy survey's Bone Moblin run: B made A's Evermean
    // f605277f at A's word, then its own Dummy woke one at the same place, sent under the same key, two in B for 81 s;
    // and the Golem run's arms, above).
    for (int k = 0; k < 64; k++) {
        uint64_t b = made_held[k].actor;
        int32_t st = 0;
        float q[3];
        if (!b || b == a || strcmp(made_held[k].name, nm) || coop_world_spawn_key(b) != made_held[k].key || !coop_rd(b + COOP_ACTOR_STATE, &st, 4) ||
            st < 2 || st > 6)
            continue;
        if (pkey && made_held[k].key != pkey) continue;   // (an arm takes only its own key's copy)
        if (made_held[k].key != sp.key && (!coop_rd(b + COOP_ACTOR_POS, q, 12) || coop_dist3(q, p) > 3)) continue;   // (sp.key is still the place key here: the salt below comes after this match)
        uint32_t key = made_held[k].key;
        int from = made_held[k].from;
        if (!keyed_give(a, key, b, 0)) { send_soft = 1; return 0; }   // (the copy stays, under its key: asked again)
        made_held_drop(k, b);
        for (int i = 0; i < 8; i++) {
            uint64_t z = 0;
            if (atomic_compare_exchange_strong(&doomed[i], &z, b)) break;
        }
        taken_note(key);
        rt_log("coop: spawn sync: %s %08x: this game's own one takes the key of the one made here for player %d, which goes", nm,
               key, from);
        return 0;
    }
    if (!pkey && !strncmp(nm, "Animal_", 7)) {   // (one another game sent that waits here, out of both Links' sight then: this is that one)
        uint32_t key = asleep_own(nm, p);
        if (key) {
            if (!keyed_set(a, key)) { send_soft = 1; return 0; }   // (the place stays kept: asked again)
            asleep_drop(key, "by this game's own one");
            taken_note(key);
            show_note(a, nm);
            rt_log("coop: spawn sync: %s %08x: this game's own one takes the key of the one kept here for later", nm, key);
            return 0;
        }
    }
    // (a place key another live actor here holds already: several made at one spot at once take one key by name and
    // place, and the others got one copy for all. moves-r7's Bokoblin_D: B's Depths made three Enemy_Bokoblin_Bone_Junior
    // at -4271.8 -388.4 3322.4 in one frame, all sent as f61215f2; A made one, B's enemy sync claimed one ("another actor
    // here holds its entry" for the others), and two Stalkoblins ran in B alone for the whole run, throwing rocks and
    // striking A's stand-in with no copy in A. The next one takes the key folded with a count: the first count whose key
    // no live actor here holds. That pairs by count only: the count depends on which actors here are keyed and alive when
    // this one is sent, not on the order the game made them, so of siblings made at one spot the games may pair the k-th
    // of one with another of the other's, and the state of one lands on a sibling (the same name at the same spot). One
    // made in both games alone still pairs by its place key (spawn_take). Taken after the match above, which looks for a
    // copy made here for another game under the place key itself, at any distance, so a copy carried off its spot is
    // still taken over and not answered with a second enemy under a salted key (the lead's review of 02b0114c0).)
    if (!pkey) {
        uint32_t salt = 0, base = sp.key;
        while (salt < 15 && key_held_by_other(sp.key, a)) {
            uint32_t h = (base ^ ++salt) * COOP_FNV_PRIME;
            sp.key = h ? h : 1;
        }
        static _Atomic uint32_t said, capped;
        if (salt == 15 && key_held_by_other(sp.key, a)) {   // (16 alive at one spot under one name: sent under a held key, one copy for two)
            uint32_t k = atomic_fetch_add(&capped, 1);
            rt_log("coop: spawn sync: %s %llx: its place key %08x and its 15 counted keys are all live actors' here; sent under %08x, which another holds (%u so far)",
                   nm, (unsigned long long)a, base, sp.key, k + 1);
        } else if (salt) {
            uint32_t k = atomic_fetch_add(&said, 1);
            if (k < 20 || !((k + 1) % 100))
                rt_log("coop: spawn sync: %s %llx: its place key %08x is another live actor's here; keyed %08x (number %u made there; %u so far)",
                       nm, (unsigned long long)a, base, sp.key, salt + 1, k + 1);
        }
    }
    uint64_t par = part_of_copy(a);
    if (par) {   // (a part this game's copy of an enemy made, not one made here for another game's: not sent, part_of_copy says why)
        static _Atomic int said;
        char pn[48];
        if (atomic_fetch_add(&said, 1) < 20)
            rt_log("coop: spawn sync: %s %llx is a part of this game's copy %s %llx: its owner's game sends its own; not sent", nm,
                   (unsigned long long)a, coop_actor_name(par, pn, sizeof pn), (unsigned long long)par);
        return 0;
    }
    {   // (a boss's part, or a boss, sent by its place: no relation keys it to its boss here. A boss's weak points, thorns
        // and shots are its holder children or Shooter reserves, keyed alike in every game by their relation and made by
        // its own copy (Colgera's thorns and shots, Gohma's weak point: build/survey-bossshots2, moves-b14). One keyed by
        // none is made by name in the other game beside that game's own: counted, so a temple play names any such part
        // (docs/coop/boss-fights.md #4))
        static _Atomic uint32_t n_boss_place;
        if (!strncmp(nm, "Enemy_DungeonBoss_", 18) && !coop_enemy_rel_key(a)) {
            uint32_t nb = atomic_fetch_add(&n_boss_place, 1) + 1;
            if (nb <= 20 || !(nb % 50)) rt_log("coop: spawn sync: %s %llx, a boss's part or a boss, is sent by its place: no relation keys it to its boss (%u so far)", nm, (unsigned long long)a, nb);
        }
    }
    snprintf(sp.name, sizeof sp.name, "%s", nm), memcpy(sp.pos, p, 12), memcpy(sp.rot, r, 36);
    // (not sent without its key here: spawn_tick told its going at once, and spawn_scan, which finds it still unkeyed, sent
    // it again, over and over)
    if (!keyed_set(a, sp.key)) { send_soft = 1; return 0; }
    show_note(a, nm);
    {   // (the test enemy: marked, so every game keeps it from its far delete)
        sp.pad = sp_pad(a, nm);
        if (sp.pad & 1) atomic_store(&test_foe_key, sp.key);
    }
    int f = -1;
    for (int k = 0; k < 64 && f < 0; k++) if (entry_take(&spawned_mine[k].used)) f = k;
    if (f >= 0) {   // (full: its going away is not told; the key last: spawn_tick reads an entry that has one)
        spawned_mine[f].actor = a, spawned_mine[f].id = actor_id(a), spawned_mine[f].dead = 0, memcpy(spawned_mine[f].pos, p, 12);
        atomic_store(&spawned_mine[f].key, sp.key);
    }
    sp_send(&sp);   // (kept until answered: sp_out)
    rt_log("coop: spawn sync: %s %08x made here at %.1f %.1f %.1f: sent to the others", nm, sp.key, p[0], p[1], p[2]);
    return 1;
}
// Twice a second: each live enemy here (dup_count's list) seen in SCAN_SETTLE scans running goes to spawn_send, which
// sends only one that is placed nowhere in the map and has no key yet. An enemy both games made at one place has one
// key in both: the game that gets the other's packet keeps its own under that key and makes no second (spawn_take).
// Needs another player here.
// The candidates are the actors that could be sent: made at run time (no placement hash) as well as unkeyed. The placed
// ones were counted here too and let go only in spawn_send, so at a busy place they filled the 64 places of the count,
// each going round from 1 to 4 and back, and an actor later in the live list never had 4 scans running: never sent
// [read: this function and spawn_send; the roll-wolves run's two Animal_Fox_A made in A at the save's start place and
// never sent (build/roll-wolves in moblin-builder's worktree), the likely case]. Now a placed actor is no candidate, the
// count holds SCAN_N, and a candidate past it is counted ("scan full").
#define SCAN_SETTLE 4
#define SCAN_N 256
static _Atomic uint32_t n_scan_full;
static void spawn_scan(void) {
    static uint64_t last;
    static uint64_t seen[SCAN_N];
    static int seen_n[SCAN_N];
    static int nseen;
    uint64_t now = plat_now_ns();
    if (now - last < 500000000ull) return;
    last = now;
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][COOP_NAME_SIZE];
    if (coop_net_players(ids, names, COOP_MAX_PLAYERS) <= 0) { nseen = 0; return; }
    static uint64_t next[SCAN_N];
    static int next_n[SCAN_N];
    int nnext = 0;
    for (int i = 0; i < coop_world_enemy_n(); i++) {
        uint64_t a = coop_world_enemy_at(i);
        char nm[48];
        if (!coop_actor_live(a) || coop_world_spawn_key(a)) continue;
        if (!coop_enemy_spawn_synced(coop_actor_name(a, nm, sizeof nm))) continue;
        if (coop_actor_placed(a)) { animal_not_sent(nm, "it has a placement hash ([actor+0x370]+0x88), so is taken as placed in every game"); continue; }   // (placed: every game has it, above)
        int was = 0;
        for (int k = 0; k < nseen; k++) if (seen[k] == a) was = seen_n[k];
        // (an animal too. Sent at its second look (9aa5c2cd0, taken back), this game's own one was keyed before the other game's SPAWN of
        // the same animal came, when that game made it up to 1.7 s later or its first packet was lost: spawn_make gives the
        // other's key to one not keyed alone, so each game then made a copy of the other's, two in both. 34 animals of the logs
        // are such pairs, 21 of them keyed so while they waited here)
        if (was + 1 >= SCAN_SETTLE) { spawn_send(a, nm); continue; }
        if (nnext < SCAN_N) next[nnext] = a, next_n[nnext++] = was + 1;
        else {
            uint32_t k = atomic_fetch_add(&n_scan_full, 1) + 1;
            if (k <= 10 || !(k % 1000)) rt_log("coop: spawn sync: scan full: %s %llx not counted this scan (%d candidates; %u so far)", nm, (unsigned long long)a, SCAN_N, k);
        }
    }
    memcpy(seen, next, (size_t)nnext * sizeof next[0]), memcpy(seen_n, next_n, (size_t)nnext * sizeof next_n[0]), nseen = nnext;
}
static void remake_tick(Cpu *c);   // (below: the enemy sync's re-makes made)
static void asleep_tick(Cpu *c, uint64_t now);   // (below: an animal its maker has asleep)
// A slot whose player left, by the net layer's own word, not by a frame's player count (coop_others_here, whose one frame
// at 0 for a seat freed by a load or a stale state had cleared every slot: the lead's review of 2a13d5e19): this game's
// session changed since the make (coop_net_session: a join, another id, the session's end), or its player is not here and
// its presence changed since (coop_net_presence: its LEAVE, 6 s silent, no longer seated). A player whose first state came
// after its SPAWN is here, so its presence changing then does not count. Each such slot is cleared, its link released and
// a pending request given up. Run by spawn_tick, and each frame with no other player by coop_spawn_sync_alone
// (coop_world_tick, the one thread: coop_tick -> coop_players_tick -> coop_world_tick, which also runs spawn_tick through
// peer_tick [read: coop_spawn.c coop_tick, coop_players.c coop_players_tick, coop_world.c]).
static void asleep_prune(void);
static void made_peer_check(Cpu *c) {
    uint32_t sess = coop_net_session();
    for (int k = 0; k < 32; k++) {
        if (!made[k].state || (made[k].sess == sess && (coop_net_live(made[k].from) || coop_net_presence(made[k].from) == made[k].pres))) continue;
        rt_log("coop: spawn sync: %s %08x for player %d: %s: let go of here, its link released", made[k].name, made[k].key, made[k].from,
               made[k].sess != sess ? "this game's session changed" : "its player left");
        if (made[k].state == 1) coop_handle_release(c, made[k].handle);
        made_clear(c, k);
    }
}
void coop_spawn_sync_alone(Cpu *c) { made_peer_check(c), asleep_prune(); }
// A summon of this game's own sent once it is awake (above, "A summon held until it wakes"), twice a second. A send
// spawn_send refuses (placed, a part of a copy, one made here for another game) is not asked again for that actor and
// key (late_no, purged of any entry whose actor no longer carries that key), and said once; one it put off only (a read
// failed, or it fell asleep: send_soft) is asked again on the next tick. With spawned_mine full, nothing is sent and
// that is said once. A key another game made first is never sent: one this game's own actor took from a copy made here
// (taken_has), or one a copy made here for another game still carries (made_held, made[]), whatever the enemy sync's
// table says yet (coop_enemy_rt_kept_elsewhere, which knows it only from its owner's first state on).
static void summon_late_tick(void) {
    static uint64_t last;
    static struct { uint64_t a; uint32_t key; } late_no[32];
    static int said_full;
    uint64_t now = plat_now_ns();
    if (now - last < 500000000ull) return;
    last = now;
    for (int j = 0; j < 32; j++)
        if (late_no[j].a && coop_world_spawn_key(late_no[j].a) != late_no[j].key) late_no[j].a = 0;
    uint64_t ch[128], par[128];
    uint32_t ks[128];
    int n = coop_enemy_rel_list(ch, ks, par, 128);
    for (int i = 0; i < n; i++) {
        uint64_t a = ch[i];
        char nm[48];
        if (coop_world_spawn_key(a) != ks[i] || asleep_st(a) || coop_enemy_is_copy(a) || !par[i] || coop_enemy_is_copy(par[i])) continue;
        if (!summon_kid(a, coop_actor_name(a, nm, sizeof nm))) continue;
        int mine = 0, free_slot = 0, no = 0;
        for (int k = 0; k < 64; k++) {
            if (spawned_mine[k].key && spawned_mine[k].actor == a && !id_other(spawned_mine[k].id, a)) mine = 1;
            if (!atomic_load(&spawned_mine[k].used)) free_slot = 1;
        }
        for (int j = 0; j < 32; j++) if (late_no[j].a == a && late_no[j].key == ks[i]) no = 1;
        if (mine || no) continue;
        if (!free_slot) {
            if (!said_full++) rt_log("coop: spawn sync: %s %llx %08x, a summon of this game's own, is awake here: not sent, the list of this game's sent enemies is full (said once)", nm, (unsigned long long)a, ks[i]);
            continue;
        }
        int others = taken_has(ks[i]);
        for (int k = 0; k < 64 && !others; k++) if (made_held[k].actor && made_held[k].key == ks[i]) others = 1;
        for (int k = 0; k < 32 && !others; k++) if (made[k].state && made[k].key == ks[i]) others = 1;
        if (others || coop_enemy_rt_kept_elsewhere(ks[i])) continue;   // (another game's under that key, or the lock busy: not this game's to send)
        send_late = 1, send_soft = 0;
        int sent = spawn_send(a, nm);
        send_late = 0;
        if (!sent && send_soft) continue;   // (put off only: asked again on the next tick)
        if (!sent)
            for (int j = 0; j < 32; j++) if (!late_no[j].a) { late_no[j].a = a, late_no[j].key = ks[i]; break; }
        uint32_t k2 = atomic_fetch_add(&n_held_sent, 1) + 1;
        if (k2 <= 40 || (!sent && k2 <= 200)) rt_log("coop: spawn sync: %s %llx %08x, a summon of this game's own, is awake here: %s (%u asked so far)", nm, (unsigned long long)a, ks[i], sent ? "sent" : "not sent (spawn_send said why; not asked again)", k2);
    }
}
void spawn_tick(Cpu *c) {
    made_peer_check(c);
    sp_resend();
    far_copy_test(c);
    far_sweep(c);
    for (int i = 0; i < 8; i++) {   // (copies this game's own actors replaced: spawn_send)
        uint64_t b = atomic_exchange(&doomed[i], 0);
        if (b) coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, b, COOP_DELETE_REASON, 0, 0);
    }
    uint64_t now = plat_now_ns();
    static uint64_t pruned;
    if (now - pruned > 1000000000ull) pruned = now, keyed_prune(), arm_held_tick(now);
    for (int i = 0; i < BORN_N; i++) {   // new enemies 0.3 s on (its place settled); not ready by 3 s: let go of
        uint64_t raw = atomic_load_explicit(&born[i].actor, memory_order_acquire), a = raw & ~1ull;
        int mark = (int)(raw & 1);
        uint64_t at = atomic_load_explicit(&born[i].at_ns, memory_order_relaxed);
        if (!a || now - at < 300000000ull) continue;
        char nm[48];
        coop_actor_name(a, nm, sizeof nm);
        int ready = coop_enemy_spawn_synced(nm) && coop_actor_live(a);
        if (!ready && now - at < 3000000000ull) continue;
        uint64_t want = raw;   // taken (unless another was handed over into the slot meanwhile)
        if (!atomic_compare_exchange_strong(&born[i].actor, &want, 0) || !ready) continue;
        static int said;
        if (!mark && said++ < 40) rt_log("coop: spawn sync: %s %llx handed over", nm, (unsigned long long)a);
        if (sent_again(a, nm, coop_world_spawn_key(a))) continue;   // (sent before from a place it no longer stands at)
        if (spawn_send(a, nm) && mark) {
            uint32_t k = atomic_fetch_add(&n_mark_sent, 1);
            if (k < 40 || !((k + 1) % 100))
                rt_log("coop: spawn sync: %s %llx sent from its create mark, not handed over at the create queue (an auto-placed one; %u so far)", nm, (unsigned long long)a, k + 1);
        }
    }
    spawn_scan();
    summon_late_tick();
    remake_tick(c);
    asleep_tick(c, now);
    now = plat_now_ns();   // (again: a create remake_tick asked just now is stamped after the first read, and the made[] loop's
                           // unsigned "given up after 10 s" test wrapped and cancelled it in the same tick: research R36 3)
    for (int k = 0; k < 32; k++) {   // the copies being made; made ones let go of 10 s on (handed over by then)
        uint32_t dk = atomic_exchange(&made[k].drop, 0u);
        if (dk && dk == made[k].key && made[k].state == 2) {   // (coop_spawn_key_child's: this game's own child took its key, the
            made_clear(c, k);                                  // copy goes by doomed[]; tagged with the key it saw, so a slot
            continue;                                          // cleared and filled again meanwhile is not dropped)
        }
        // (its GONE came while it was made: spawn_take. The copy is told by the game's own link its claim filled
        // (made_link): live, as the game's own ActorLink test reads it (main+0x1b2f20: the link's id not -1, [ref+0x48]
        // that id, [ref+0x40] not 0), and naming the copy's address ([ref+0x40] == made[k].actor). Not by its key: keyed_prune
        // lets go of the key of an actor under state 2, so a copy claimed not yet ready can read coop_world_spawn_key 0 for good, and
        // was then dropped at the 10 s below and never deleted, a copy left in this game alone. Nor by its name, which can
        // read "" while it is not ready and which this game's own enemy of that name at a freed copy's address would
        // share, nor by +0x10 read at the address after the claim, which would be that enemy's (the lead's reviews of
        // 38ce7a8d0, 164547af7 and 64c2753ee). A freed copy's link does not read live with another actor: its id is the
        // copy's +0x10 at the claim (main+0x61aa24 copies [actor+0x10] to link+0x10 [ghidra]), and [ref+0x48] is the id of
        // the actor the reference object serves now, so it reads live only for an actor of the copy's own id, which no
        // other actor has [seen: ids given in order, build/parts-del1 319 to 325 over its copies; the game's own links
        // rest on the same test; the code that gives ids is not read]. Another key at the address is another actor's, or
        // this one keyed again: not deleted. One live and still under state 2 at 10 s is waited for up to 60 s, said in
        // the log if it never gets there)
        if (made[k].state == 2 && made[k].actor && !(made[k].lk_said & 1)) {   // (the link at the copy's first ready: made_link)
            uint32_t id = 0, rid = 0;
            uint64_t ra = 0;
            static int n_lk;
            if (coop_actor_live(made[k].actor)) {
                made[k].lk_said |= 1;
                int live = made_link(k, &id, &rid, &ra);
                if (made[k].gone || !live || ra != made[k].actor || n_lk++ < 40) made_link_say(k, "at its first ready");
            }
        }
        if (made[k].state == 2 && made[k].gone && made[k].actor) {
            uint64_t a = made[k].actor;
            int32_t st = 0;
            uint32_t ka = coop_world_spawn_key(a), id = 0, rid = 0;
            uint64_t ra = 0;
            // (the copy itself: its claim's link live and naming its address, and the actor at the address carrying the
            // link's id, the copy's own. A freed copy fails the first: the actor manager's delete pass main+0x54c354, at
            // the actor's state 7 to 8 and before its destructor (vtable +0x70) and its free, takes the reference
            // object's lock and writes 0 to its +0x40 always, -1 to its +0x48 and 0 to +0x4c and +0x50 unless its byte
            // +0x58 is set, and 0 to actor+0x1a8 [ghidra]; so from its free on [ref+0x40] is 0, or another actor's should
            // the object serve one later, never the copy's address while the copy is gone. The +0x10 test covers an
            // actor made later at the address whose own reference object is this one again. A pass that frees the copy
            // between this read and the delete request below is not ruled out: which thread runs main+0x54c354 is not
            // read (facts/enemies.md, the slot link: +0x40 alone can read a later actor at a freed address, which the
            // id tests rule out))
            int live = made_link(k, &id, &rid, &ra) && ra == a && coop_actor_gen_is(a, id);
            int ours = live && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && (!ka || ka == made[k].key);
            uint64_t age = now - made[k].ns;
            if (ours && st >= 0 && st < 2 && age > 10000000000ull) {
                if (age < 60000000000ull) continue;   // (not ready yet: the 10 s let-go below waits for it)
                rt_log("coop: spawn sync: %s %08x for player %d: gone in its owner's game, never ready here in 60 s: let go of, not deleted", made[k].name, made[k].key, made[k].from);
            }
            if (ours && COOP_STATE_LIVE(st)) {
                coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0);
                keyed_drop(a);
                for (int i = 0; i < 64; i++) made_held_drop(i, a);
                made_link_say(k, "at its delete");
                rt_log("coop: spawn sync: %s %08x for player %d: deleted as made (its owner's game had let it go)", made[k].name, made[k].key, made[k].from);
                made_clear(c, k);
                continue;
            }
            if (ka && ka != made[k].key) made[k].gone = 0;   // (keyed again meanwhile: not this copy's to delete)
        }
        if (made[k].state == 2 && now - made[k].ns > 10000000000ull) {
            // (said with a reason where it may leave a copy or show a free: its GONE came and no delete was made, its
            // link reads dead, or the address reads a state outside 0 to 6; the line gives +0x40, +0x48 and the
            // address's +0x10 then, so a copy freed before its let-go shows what its link reads after the free)
            uint32_t id = 0, rid = 0;
            uint64_t ra = 0;
            int32_t st = -1;
            int live = made_link(k, &id, &rid, &ra), srd = coop_rd(made[k].actor + COOP_ACTOR_STATE, &st, 4);
            static int n_drop;
            if (made[k].gone) made_link_say(k, "as it is let go of, not deleted: its GONE came while it was made");
            else if ((!live || !srd || st < 0 || st > 6) && n_drop++ < 40)
                made_link_say(k, !live ? "as it is let go of: the link reads dead" : "as it is let go of: a state outside 0 to 6 at its address");
            {
                int f = let_go_n++ % 64;
                let_go[f].key = made[k].key, let_go[f].ns = now, let_go[f].gone = made[k].gone;
                snprintf(let_go[f].name, sizeof let_go[f].name, "%s", made[k].name);
            }
            made_clear(c, k);
        }
        if (made[k].state != 1) continue;
        int st = coop_handle_status(made[k].handle);
        if (st == 3) {
            made_link_release(c, k);   // (none should be left: every clear is made_clear's; kept for a slot filled another way)
            uint64_t a = coop_claim(c, made[k].handle, made[k].link, &made[k].ref);
            if (a) made[k].actor = a, made[k].state = 2, made[k].ns = now, keyed_give(a, made[k].key, 0, made[k].slot), made[k].slot = 0, made_held_add(made[k].key, a, made[k].from, made[k].name), made[k].lk_said = 0;
            else made_clear(c, k);
            if (a) show_note(a, made[k].name);
            rt_log("coop: spawn sync: %s %08x for player %d %s", made[k].name, made[k].key, made[k].from, a ? "made here" : "not made");
            static int n_lk;
            if (a && (made[k].gone || n_lk++ < 40)) made_link_say(k, "at its claim");   // (the link: made_link)
        } else if (st > 3 || now - made[k].ns > 10000000000ull) {
            coop_handle_release(c, made[k].handle);   // (failed or given up: its record freed, coop_game.h)
            made_clear(c, k);
            rt_log("coop: spawn sync: %s %08x could not be made (%d)", made[k].name, made[k].key, st);
        }
    }
    // this game's spawned enemies gone (unloaded, not dead): the others' copies go too. One seen dead before it went is
    // left to the enemy sync, whose death the copies are still playing.
    for (int k = 0; k < 64; k++) {
        if (!spawned_mine[k].key) continue;
        uint64_t a = spawned_mine[k].actor;
        char nm[48];
        int alive = coop_actor_live(a) && coop_enemy_spawn_synced(coop_actor_name(a, nm, sizeof nm)) && !id_other(spawned_mine[k].id, a);
        if (alive && !spawned_mine[k].id) spawned_mine[k].id = actor_id(a);   // (taken now that it reads)
        if (alive && coop_life_of(a) == 0) spawned_mine[k].dead = 1;
        if (alive && coop_world_spawn_key(a) == spawned_mine[k].key) continue;
        if (!spawned_mine[k].dead && (!alive || coop_life_of(a) != 0)) {
            // (not while another game owns it alive: that game fights it, and its going here is this game's alone; this
            // game makes it again when its Link comes near, coop_enemy.c remake_pass)
            int kept = coop_enemy_rt_kept_elsewhere(spawned_mine[k].key);
            if (kept == 2) continue;   // (asked again on the next tick)
            if (kept) rt_log("coop: spawn sync: %08x gone here, but another game runs it: the others keep theirs", spawned_mine[k].key);
            else {
                SpawnPacket sp = {.key = spawned_mine[k].key, .kind = SPAWN_GONE};
                sp_send(&sp);   // (kept until answered: sp_out)
                rt_log("coop: spawn sync: %08x gone here: the others go too", sp.key);
            }
        }
        atomic_store(&spawned_mine[k].key, 0u), atomic_store(&spawned_mine[k].used, 0u);   // (free last: the rest is the next one's to write)
    }
}
// (coop_enemy_rel.c) a holder or reserve child keyed by its relation: an actor of another key here is keyed again (its
// old key's announcement goes as "gone" on the next tick, spawned_mine), unless that key's copy is one made here for
// another game (made_held), which stays as it is.
void coop_spawn_key_child(uint64_t a, uint32_t key) {
    uint32_t k = coop_world_spawn_key(a);
    if (!a || !key) return;
    for (int i = 0; i < 64; i++) if (made_held[i].actor == a && !id_other(made_held[i].id, a)) return;
    for (int i = 0; i < 32; i++) if (made_is(i, a)) return;   // (a itself one made here)
    // (one made here by name for that key before this game's own child had it, e.g. a re-make of an Evermean before its
    // Dummy here woke its own: this game's own child takes the key and the made one goes, as in spawn_send; else the two
    // stood under one key, the made one its owner's copy and this game's own running on as its own [seen: the Treant
    // census run, 2026-11-21])
    int took = 0;
    for (int k = 0; k < 64 + 32; k++) {   // (made_held, then made[]: a copy still in made[] is let go of there)
        uint64_t b = k < 64 ? made_held[k].actor : made[k - 64].actor;
        uint32_t bk = k < 64 ? made_held[k].key : made[k - 64].key;
        if (!b || b == a || bk != key || (k >= 64 && made[k - 64].state != 2) || coop_world_spawn_key(b) != key || !coop_actor_live(b)) continue;
        if (!keyed_give(a, key, b, 0)) return;   // (the made one stays, under its key: the relation's walk calls again in ten frames)
        took = 1;
        if (k < 64) made_held_drop(k, b);
        else atomic_store(&made[k - 64].drop, bk);   // (cleared by spawn_tick, on its own thread, if still that key's: made_clear)
        for (int i = 0; i < 8; i++) {
            uint64_t z = 0;
            if (atomic_compare_exchange_strong(&doomed[i], &z, b)) break;
        }
        char nm0[48];
        taken_note(key);
        rt_log("coop: spawn sync: %s %08x: this game's own child of its relation takes the key of the one made here by name, which goes", coop_actor_name(a, nm0, sizeof nm0), key);
    }
    if (k == key) return;   // (keyed already: the check above runs at each call, for a copy whose making ended after)
    // A second child of one place, with a key of its own (coop_enemy_rel.c rel_put: a Keese swarm's later fallen body)
    // has no copy in the other games, whose own child of that place is the first body's: it is sent by that key, so they
    // make it by name where it stands. Keyed only, as a first child is, it went to no one: born dying, it is no enemy the
    // re-make makes again ("missing: in A only" for the five later bodies of build/survey-swarm, 2026-11-22).
    if (!k && coop_enemy_rel_derived(a)) {
        char nm1[48];
        send_late = took;   // (keyed above already, by its relation)
        int sent = spawn_send(a, coop_actor_name(a, nm1, sizeof nm1));
        send_late = 0;
        if (sent) return;
    }
    if (!keyed_set(a, key)) return;   // (no room: the relation's walk calls again in ten frames)
    static int said;
    char nm[48];
    if (said++ < 40) rt_log("coop: spawn sync: %s %llx keyed %08x by its relation to its enemy (was %08x)", coop_actor_name(a, nm, sizeof nm), (unsigned long long)a, key, k);
}
// The create part of a SPAWN, shared by spawn_take and the enemy sync's re-make: nothing when an actor of that key is
// here or being made; for a SPAWN, this game's own actor of that name within 3 m takes the key; else one is made by
// name there. A re-make (remake 1) adopts none: it is placed at the owner's live place, which in a camp of enemies of
// one name can be within 3 m of an unrelated one of this game's, and that one would then carry the key (no copy made,
// and a later SPAWN_GONE of the key would delete this game's own enemy).
// ---- SPAWN and SPAWN_GONE acknowledged (history/PLAN.md "Every reliable message, audited") -----------------------------------
// They go on the HIT channel, single datagrams nobody acknowledged, so over a lossy link one in a hundred was lost at
// 1 %: a lost SPAWN left the other game without the enemy until the enemy sync's re-make, a lost SPAWN_GONE left its
// copy standing. Each is now kept until every other player here has answered it with SPAWN_ACK, and sent again 0.25,
// 0.5, 1 and 2 s after: a repeat is safe, as spawn_make makes nothing for a key it holds or is making (made[]), and a
// GONE deletes only an actor still under its key. Past the last try it is let go, said in the log.
// Each carries its sender's revision (SpawnPacket.to), one count for all its keys, so a later word about a key always has
// the higher one, a key made again after its GONE too; a resend keeps its own. The answer gives it back (its pad). The
// channel keeps no order: spawn_take ignores a word older than the newest it took of that key from that player (rev_in).
// The count says nothing between two runs of a game, so each word also names its sender's run (SpawnPacket.inc, its
// incarnation, coop_ctr.h), checked before any revision (run_ok). Told by how far apart two counts were,
// a late GONE of a player's run before was newer than its new run's SPAWN, as that SPAWN was newer than it, and deleted
// the new copy. An answer names the run of the word it answers
// too (SpawnPacket.of). Stamped at each send, a resend too: this game's incarnation changes as it joins again, its words
// still hold, and its count goes on.
// Revision 0 is none (a game without revisions, far_copy_test): taken as it comes.
#define SP_OUT_N 64
static struct { SpawnPacket p; uint64_t sent_ns; uint32_t acked; uint8_t tries, used; } sp_out[SP_OUT_N];
static _Atomic uint32_t sp_n_sent, sp_n_resent, sp_n_acked, sp_n_given_up;
static _Atomic uint32_t sp_rev;
static void sp_send(const SpawnPacket *word) {
    SpawnPacket p = *word, *sp = &p;
    p.inc = coop_ctr_me();
    do p.to = atomic_fetch_add(&sp_rev, 1) + 1; while (!p.to);
    coop_net_hit_send(sp, sizeof *sp);
    atomic_fetch_add(&sp_n_sent, 1);
    // (a SPAWN and a GONE of one key are never both kept: the newer replaces the older's resends. Kept side by side, a
    // SPAWN resent after its enemy's GONE made a copy of an enemy already gone, and a GONE resent after the key was made
    // again deleted the new copy, which is under that same key: a review of 3449c799)
    for (int k = 0; k < SP_OUT_N; k++)
        if (sp_out[k].used && sp_out[k].p.key == sp->key && sp_out[k].p.kind != sp->kind) sp_out[k].used = 0;
    int f = -1;
    for (int k = 0; k < SP_OUT_N; k++) {
        if (sp_out[k].used && sp_out[k].p.key == sp->key && sp_out[k].p.kind == sp->kind) { f = k; break; }   // (the same again: sent anew)
        if (!sp_out[k].used && f < 0) f = k;
    }
    if (f < 0) return;   // (full: sent once, as before)
    sp_out[f].p = *sp, sp_out[f].sent_ns = plat_now_ns(), sp_out[f].acked = 0, sp_out[f].tries = 0, sp_out[f].used = 1;
}
static void sp_acked(const SpawnPacket *a, int from) {
    if (a->of != coop_ctr_me()) return;   // (the answer to a word of another run of this seat's)
    for (int k = 0; k < SP_OUT_N; k++)
        if (sp_out[k].used && sp_out[k].p.key == a->key && sp_out[k].p.kind == a->to && from > 0 && from < 32 &&
            (!a->pad || a->pad == sp_out[k].p.to) &&                           // (the answer to an older word of the key is not this one's)
            (a->to != SPAWN_KIND || !memcmp(sp_out[k].p.pos, a->pos, 12))) {   // (nor is one that names the key's older place, sent_again)
            if (!(sp_out[k].acked >> from & 1)) atomic_fetch_add(&sp_n_acked, 1);
            sp_out[k].acked |= 1u << from;
        }
}
static void sp_resend(void) {   // (from spawn_tick: each kept packet some other player here has not answered)
    // (from the first send: sent again at 0.25, 0.5, 1 and 2 s, and let go at 4 s, so the last one's answer has 2 s to come)
    static const uint64_t after[5] = {250000000ull, 500000000ull, 1000000000ull, 2000000000ull, 4000000000ull};
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][COOP_NAME_SIZE];
    int np = coop_net_players(ids, names, COOP_MAX_PLAYERS);
    uint64_t now = plat_now_ns();
    for (int k = 0; k < SP_OUT_N; k++) {
        if (!sp_out[k].used) continue;
        int all = 1;
        for (int i = 0; i < np; i++) if (ids[i] > 0 && ids[i] < 32 && !(sp_out[k].acked >> ids[i] & 1)) all = 0;
        if (all) { sp_out[k].used = 0; continue; }
        if (now - sp_out[k].sent_ns < after[sp_out[k].tries < 4 ? sp_out[k].tries : 4]) continue;
        if (sp_out[k].tries >= 4) {
            sp_out[k].used = 0, atomic_fetch_add(&sp_n_given_up, 1);
            rt_log("coop: spawn sync: %08x %s not answered after 5 sends: let go", sp_out[k].p.key, sp_out[k].p.kind == SPAWN_GONE ? "gone" : "made");
            continue;
        }
        sp_out[k].p.inc = coop_ctr_me();
        coop_net_hit_send(&sp_out[k].p, sizeof sp_out[k].p);
        sp_out[k].tries++, atomic_fetch_add(&sp_n_resent, 1);
    }
    static uint64_t said_ns;
    if (now - said_ns > 5000000000ull && (atomic_load(&sp_n_sent) || atomic_load(&sp_n_resent))) {
        said_ns = now;
        rt_log("coop: spawn sync: sent %u SPAWN and SPAWN_GONE, %u sent again, %u answers, %u let go unanswered (since the start)",
               atomic_load(&sp_n_sent), atomic_load(&sp_n_resent), atomic_load(&sp_n_acked), atomic_load(&sp_n_given_up));
    }
}

static void sp_answer(const SpawnPacket *sp, int from) {   // (its kind, place, revision and run back: sp_acked)
    SpawnPacket ack = {.key = sp->key, .to = sp->kind, .kind = SPAWN_ACK, .pad = sp->to, .inc = coop_ctr_me(), .of = sp->inc};
    memcpy(ack.pos, sp->pos, 12);
    coop_net_hit_send(&ack, sizeof ack);
}
// The newest revision taken of each key from each player (at: the order they were taken in). Full: the one taken longest ago
// goes. Not let go of with the player's presence: that changes at its first STATE too, after words of its own were taken, and
// a word still queued here from before it left is read after (the review of b732c453). An entry counts for its run alone
// (inc: the sender's); the next run's first word of the key takes its place.
#define REV_IN_N 256
static struct { uint64_t inc; uint32_t key, rev, at; } rev_in[COOP_MAX_PLAYERS + 1][REV_IN_N];
static int rev_cmp(uint32_t key, uint32_t rev, int from, uint64_t inc) {   // against the newest taken of that run: -1 older, 0 the same, 1 newer, or none taken
    for (int k = 0; rev && k < REV_IN_N; k++)
        if (rev_in[from][k].key == key && rev_in[from][k].inc == inc) return rev == rev_in[from][k].rev ? 0 : (int32_t)(rev - rev_in[from][k].rev) < 0 ? -1 : 1;
    return 1;
}
static void rev_note(uint32_t key, uint32_t rev, int from, uint64_t inc) {   // (taken: rev_cmp said it is not older)
    static uint32_t n;
    if (!rev) return;
    int f = 0;
    for (int k = 0; k < REV_IN_N; k++) {
        if (rev_in[from][k].key == key) { f = k; break; }
        if (rev_in[from][k].at < rev_in[from][f].at) f = k;   // (a free one's at is 0)
    }
    rev_in[from][f].key = key, rev_in[from][f].rev = rev, rev_in[from][f].inc = inc, rev_in[from][f].at = ++n;
}
// The run whose word was last taken in each seat, and the last RUN_OLD_N before it, in this session of this game's. An incarnation is drawn anew at each join, so one
// that another took over from does not come back to a seat. But a late packet of it has the CTR channel name it again for
// a while (coop_ctr.c receive takes any other incarnation for a new one), and its late SPAWN and GONE would undo the new run's:
// refused for RUN_OLD_NS. Not for good: should the late one have been the first heard here, the true one is the one before.
// (One whose words were never taken here is not known for an old one.)
#define RUN_OLD_NS 60000000000ull
#define RUN_OLD_N 4
static struct { uint64_t inc, old[RUN_OLD_N], old_ns[RUN_OLD_N]; uint32_t sess, n; } seat_run[COOP_MAX_PLAYERS + 1];
// Whether a word is one to take by its sender's run: the run in that seat now, as the CTR channel knows it. With none known
// (its sender's LEAVE read before its last GONE), a GONE of the last run heard there still counts: refused, no one would
// send it again. A player who joined again speaks under its new run of what it sent under the one before.
static int run_ok(const SpawnPacket *sp, int from) {
    uint64_t now = coop_ctr_incarnation(from), t = plat_now_ns();
    if (seat_run[from].sess != coop_net_session()) memset(&seat_run[from], 0, sizeof seat_run[from]), seat_run[from].sess = coop_net_session();
    if (!sp->inc) return 0;
    for (int i = 0; i < RUN_OLD_N; i++) if (sp->inc == seat_run[from].old[i] && t - seat_run[from].old_ns[i] < RUN_OLD_NS) return 0;
    return now ? now == sp->inc : sp->kind == SPAWN_GONE && sp->inc == seat_run[from].inc;
}
static void run_note(uint64_t inc, int from) {   // (of a word taken: run_ok said it may be)
    if (seat_run[from].inc == inc) return;
    uint32_t i = seat_run[from].n++ % RUN_OLD_N;
    seat_run[from].old[i] = seat_run[from].inc, seat_run[from].old_ns[i] = plat_now_ns(), seat_run[from].inc = inc;
}
static void sp_taken(const SpawnPacket *sp, int from) {
    for (int k = 0; sp->kind == SPAWN_KIND && k < 32; k++)   // (a SPAWN after a GONE of a copy being made: the newer word)
        if (made[k].state && made[k].key == sp->key && made[k].gone) {
            made[k].gone = 0;
            rt_log("coop: spawn sync: %s %08x made again in player %d game: kept", made[k].name, sp->key, from);
        }
    run_note(sp->inc, from), rev_note(sp->key, sp->to, from, sp->inc), sp_answer(sp, from);
}
// Whether the game has taken a delete of that actor (+0x28 bit 17: docs/coop/facts/engine.md). It can stand on at state 2 to 6
// a while, so a SPAWN right after its GONE found it "here", and it then went (the review of 48ee98a9).
static int del_taken(uint64_t a) {
    uint32_t f = 0;
    return coop_rd(a + 0x28, &f, 4) && (f >> 17 & 1);
}
// Whether made[k] is being made under that key, or was made and is not going away: the copy its claim's link names, not an
// actor made since at the address of one that went (made_is).
static int made_here(int k, uint32_t key) {
    int32_t st = 0;
    if (!made[k].state || made[k].key != key) return 0;
    return made[k].state == 1 || (made_is(k, made[k].actor) && coop_rd(made[k].actor + COOP_ACTOR_STATE, &st, 4) && st < 7 && !del_taken(made[k].actor));
}

// A horse's look for spawn_make, from its SPAWN's pad (bits 8..15 coat + 1, 16..19 feet + 1; 0 none): the copy is made with
// OverwriteColorType and OverwriteFootType in its instance list, as the owned-horse manager makes it (main+0x981330), so
// its init takes them, not a draw of its own (coop_mount.c coop_horse_look). The list as coop_chest.c builds it; an int
// entry: type 2, its name in the buffer [+8] (capacity +0x10), its value a u32 at +0x98 [read: main+0xaf2b90].
static uint32_t make_look;
typedef struct { uint32_t type, pad0; uint64_t name_p; int32_t cap; char name[0x80]; uint8_t pad1[0x98 - 0x14 - 0x80]; uint64_t value; uint8_t rest[200 - 0xa0]; } LookParam;
_Static_assert(sizeof(LookParam) == 200, "an instance parameter is 200 bytes");
typedef struct { uint32_t cap, pad0; uint64_t entries; uint32_t count, pad1; LookParam e[4]; } LookParams;
static void look_add(LookParams *l, const char *key, int32_t v) {
    LookParam *p = &l->e[l->count++];
    memset(p, 0, sizeof *p);
    p->type = 2, p->cap = (int32_t)sizeof p->name, p->name_p = (uint64_t)(uintptr_t)p->name, p->value = (uint32_t)v;
    snprintf(p->name, sizeof p->name, "%s", key);
}
// The init takes an override as it is, as the frame of its collar and foot animations (main+0xc2a2cc): only what the
// init draws itself is taken, coat 0..40 and feet 0..2 (coop_mount.c HORSE_COAT_MAX); anything else from a packet is
// refused (made by name, its own draw) and counted (the lead's review of 3fe411811, rule 7).
static _Atomic uint32_t n_look_made, n_look_bad;
static int horse_create(Cpu *c, const char *name, const float pos[3], const float rot[9], uint8_t *handle) {
    uint32_t lk = make_look;
    int coat = (int)((lk >> 8) & 0xff) - 1, feet = (int)((lk >> 16) & 0xf) - 1;
    if (!strncmp(name, "GameRomHorse", 12) && lk && (coat < 0 || coat > 40 || feet < 0 || feet > 2)) {
        uint32_t k = atomic_fetch_add(&n_look_bad, 1) + 1;
        if (k <= 20) rt_log("coop: spawn sync: %s's stated coat %d and feet %d are out of the game's ranges (0..40, 0..2): made with its own (%u so far)", name, coat, feet, k);
        coat = feet = -1;
    }
    if (strncmp(name, "GameRomHorse", 12) || coat < 0 || feet < 0) return coop_request_create(c, name, pos, rot, handle);
    static _Alignas(16) LookParams l;
    memset(&l, 0, offsetof(LookParams, e));
    l.cap = 4, l.entries = (uint64_t)(uintptr_t)l.e;
    look_add(&l, "OverwriteColorType", coat), look_add(&l, "OverwriteFootType", feet);
    int r = coop_request_create_params(c, name, pos, rot, handle, (uint64_t)(uintptr_t)&l);
    if (r) {
        uint32_t k = atomic_fetch_add(&n_look_made, 1) + 1;
        if (k <= 20) rt_log("coop: spawn sync: %s made with its owner's coat %d and feet %d (%u so far)", name, coat, feet, k);
    }
    return r;
}
// An animal's copy that stands where its SPAWN put it, far from its owner, asked again by the enemy sync (remake_pass):
// deleted, so the re-make below makes it at its owner's place. The maker's SPAWN carries the place the game first made
// the animal at, and an insect's spawner then puts it elsewhere: Insect_H dbe9491d was "made here at -151.7 128.6
// 473.0" in game B and first listed by B at 51.6 134.1 537.0, 210 m on (build/night-moves/Bokoblin), 22 of the 171
// listed insects the move tour records' games made 20 m or more from their SPAWN's place. The copy, made at that place
// and run by no AI, stays there; the enemy sync never bound it ("lives on in player 2's game and has no actor here": a
// game's own insects were first listed within their kind's ActorInfo CalcRadius, 45 m for an Insect_H, of its Link in
// 170 of those 171 cases, a correlation; the CalcRadius's use as the update's bound is not read), and
// each re-make found the key's actor alive and made nothing: the owner's insect missing here 37 s while it stood 41 to
// 49 m from this Link (8 such misses in those records, 27 to 43 m from the Link, 3 to 48 s). far_sweep keeps it, being
// under COOP_FAR_M. Only an animal's (a part, an arm or a child is its parent's), only a ready one (state 2 to 6; one
// being made counts as before), and only REMAKE_STALE_M or more from its owner's place (one nearer is where its owner
// is and wakes as this Link nears it). Its key, its made[] slot and its far_sweep entry are let go of with it.
#define REMAKE_STALE_M 20.f
static void remake_stale(Cpu *c, uint32_t key, const char *name, const float pos[3]) {
    if (strncmp(name, "Animal_", 7)) return;
    for (int i = 0; i < KEYED_N; i++) {
        uint64_t a = atomic_load(&keyed[i].actor);
        float q[3];
        char nm[48];
        if (!a || atomic_load(&keyed[i].key) != key || coop_world_spawn_key(a) != key || !coop_actor_live(a) ||
            strcmp(coop_actor_name(a, nm, sizeof nm), name) || !coop_rd(a + COOP_ACTOR_POS, q, 12))
            continue;
        float d = coop_dist3(q, pos);
        if (!(d >= REMAKE_STALE_M)) continue;
        // (only a copy this game made for another game's SPAWN: keyed[] holds this game's own animals too, the ones it
        // made and sent. One of those another game took over and runs is asked again here once its own actor here is
        // asleep (no update, no cell), and it is this game's own: never deleted)
        int copy = 0;
        for (int k = 0; k < 32 && !copy; k++) copy = made[k].state && made[k].key == key && made[k].actor == a;
        for (int k = 0; k < 64 && !copy; k++) copy = made_held[k].actor == a && made_held[k].key == key;
        if (!copy) {
            static _Atomic uint32_t n_own;
            uint32_t n = atomic_fetch_add(&n_own, 1) + 1;
            if (n <= 20 || !(n % 200))
                rt_log("coop: spawn sync: %s %08x: its actor here stands %.0f m from its owner's place but is this game's own (not made here for another game): kept (%u so far)",
                       name, key, d, n);
            continue;
        }
        coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0);
        keyed_drop(a);
        for (int k = 0; k < 32; k++)
            if (made[k].state && made[k].key == key && made[k].actor == a) made_clear(c, k);
        for (int k = 0; k < 64; k++)
            made_held_drop(k, a);
        static _Atomic uint32_t n_stale;
        uint32_t n = atomic_fetch_add(&n_stale, 1) + 1;
        if (n <= 40 || !(n % 200))
            rt_log("coop: spawn sync: %s %08x: its copy here stood %.0f m from its owner's place, where its SPAWN put it: deleted, made again there (%u so far)",
                   name, key, d, n);
        return;
    }
}
// (one of that key held for later is let go of by the caller, asleep_drop, once this says 1: its sender was answered as it was
// kept, so one let go of with no copy asked for was lost)
// (0: it could not be asked for now, no free made[] slot, the create refused, or no room to key this game's own one or
// the copy (keyed_give, keyed_reserve); 1: here, being made, or not to be made)
static int spawn_make(Cpu *c, uint32_t key, const char *name, const float pos_in[3], const float rot[9], int from, const char *why, int remake) {
    float pos[3];
    memcpy(pos, pos_in, sizeof pos);
    if (remake) remake_stale(c, key, name, pos);   // (an animal's copy left where its SPAWN put it: below)
    // (An actor of that key, or one made for it, counts until it is going away (state 7 on); one not ready yet counts: the session run's first re-make found
    // the actor just deleted still keyed, and the one made 10 s before still in made[] at state 2, and asked nothing
    // until its next try 10 s later, research R36 3.)
    for (int i = 0; i < KEYED_N; i++) {
        uint64_t a = atomic_load(&keyed[i].actor);
        int32_t st = 0;
        if (a && keyed[i].key == key && coop_world_spawn_key(a) == key && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st < 7 && !del_taken(a)) return 1;   // (have it: alive, or made and not ready yet)
    }
    for (int k = 0; k < 32; k++) if (made_here(k, key)) return 1;   // (being made, or made and not going away)
    {   // A holder or reserve child: this game's own child of that relation key (coop_enemy_rel.c), asleep or not, takes
        // it; one this game's parent does not have (a summon its AI made) is made by name below. A re-make too.
        uint64_t own = coop_enemy_rel_child(key);
        if (own && (!coop_world_spawn_key(own) || coop_world_spawn_key(own) == key)) {
            if (!keyed_set(own, key)) return 0;
            rt_log("coop: spawn sync: %s %08x %s: this game's own child of that relation takes its key", name, key, why);
            return 1;
        }
    }
    // A Gloom Hands' actor (MiasmaSwarm, MiasmaTentacle) is never made by name: a hand lives only beside its swarm, which
    // links it at its first update by its own AI, and one made by name crashed the other game (main+0x4f2894: research
    // enemy/gaps/R74). Each game's swarm holds its own hands, which take their keys above.
    if (en_is_miasma(name)) {
        static int said;
        if (said++ < 20) rt_log("coop: spawn sync: %s %08x %s: not made by name (a Gloom hand comes only from its own swarm)", name, key, why);
        return 1;
    }
    // A Talus arm: this game's own arm of that Talus and name, wherever it stands and asleep or not (part_key, over every
    // actor: a slept arm runs no calc and is in no live list), takes the key; none is made by name while a Talus of this
    // game is within 40 m (its own arm is that one, made by its Talus, and is keyed when it next runs). For the enemy
    // sync's re-make too: the arm's key names its Talus and its name exactly, and the re-make had made a second arm
    // ("lives on in player 2's game and has no actor here: made again here", the tester's Talus play). Nor is one made by
    // name with no Talus here: an arm comes only from its own Talus, which makes its four at its load (the relation then
    // keys them), and every game's Talus makes its own. Made by name before this game's Talus stood, the re-make's arm
    // stood 0.8 s, asleep, bound as the copy and drawn at its owner's place for its last 0.05 s, and went as this game's
    // Talus loaded and its own arm took the key (build/night-moves Golem_D, A's 4f7bbecd and 717bb9d9, made at 166767.0).
    if (en_talus_arm(name)) {
        ArmFind af = {name, key, 0};
        coop_actors_all(arm_find_fn, &af);
        if (af.found) {
            if (!keyed_set(af.found, key)) return 0;
            rt_log("coop: spawn sync: %s %08x %s: this game's own arm of that Talus takes its key", name, key, why);
            return 1;
        }
        for (int i = 0; i < coop_world_enemy_n(); i++) {
            uint64_t t = coop_world_enemy_at(i);
            char tn[48];
            float q[3];
            coop_actor_name(t, tn, sizeof tn);
            if (!en_talus_body(tn) || !coop_rd(t + COOP_ACTOR_POS, q, 12) || coop_dist3(q, pos) > 40)
                continue;
            static int said;
            if (said++ < 20) rt_log("coop: spawn sync: %s %08x %s: not made by name: this game's own %s here makes its own arms (keyed when one runs)", name, key, why, tn);
            arm_held_add(key, name, tn);
            return 1;
        }
        // (a Talus this game is making for the same game, not in the world's list yet, makes its own arms too: its SPAWN
        // came just before its arms', as a Talus made at run time sends itself and then its arms under their part keys.
        // Made by name, they stood beside that Talus's own as a second set: build/moves-r2 Golem_Fort_D, B's three by-name
        // arms of A's Fort Talus at 89323.5, its parts 4 in A and 7 in B for 142 s.)
        for (int k = 0; k < 32; k++) {
            if (!made[k].state || made[k].gone || !en_talus_body(made[k].name) || coop_dist3(made[k].pos, pos) > 40)
                continue;
            static int said;
            if (said++ < 20) rt_log("coop: spawn sync: %s %08x %s: not made by name: the %s being made here makes its own arms (keyed when one runs)", name, key, why, made[k].name);
            arm_held_add(key, name, made[k].name);
            return 1;
        }
        static _Atomic uint32_t n_arm_alone;
        uint32_t u = atomic_fetch_add(&n_arm_alone, 1) + 1;
        if (u <= 20 || !(u % 100)) rt_log("coop: spawn sync: %s %08x %s: not made by name: no Talus of this game stands within 40 m, and an arm comes only from its own Talus (%u so far)", name, key, why, u);
        return 1;
    }
    // This game's own spawner made one of that name at that place (both games run the same spawners): that one
    // takes the key, no second is made.
    for (int i = 0; !remake && i < coop_world_enemy_n(); i++) {
        uint64_t a = coop_world_enemy_at(i);
        int32_t st = 0;
        float q[3];
        char nm[48];
        if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || coop_world_spawn_key(a) || del_taken(a) || !coop_rd(a + COOP_ACTOR_POS, q, 12) ||
            coop_dist3(q, pos) > 3 || strcmp(coop_actor_name(a, nm, sizeof nm), name))
            continue;
        if (!keyed_set(a, key)) return 0;
        rt_log("coop: spawn sync: %s %08x %s: this game's own one there takes its key", name, key, why);
        return 1;
    }
    // A part of that name this game's copy of an enemy made (part_of_copy), the nearest within 20 m: the owner's part,
    // made at its own enemy's pose, can stand farther from this one than 3 m (a Gleeok's heads in the survey's Drake run
    // were 1 to 6 m apart in the two games).
    uint64_t best = 0;
    float bd = 20;
    for (int i = 0; !remake && i < coop_world_enemy_n(); i++) {
        uint64_t a = coop_world_enemy_at(i);
        float q[3], d;
        char nm[48];
        if (!coop_actor_live(a) || coop_world_spawn_key(a) || del_taken(a) || !coop_rd(a + COOP_ACTOR_POS, q, 12) ||
            (d = coop_dist3(q, pos)) > bd || strcmp(coop_actor_name(a, nm, sizeof nm), name) || !part_of_copy(a))
            continue;
        best = a, bd = d;
    }
    if (best) {
        if (!keyed_set(best, key)) return 0;
        rt_log("coop: spawn sync: %s %08x %s: this game's copy's own part, %.1f m off, takes its key", name, key, why, bd);
        return 1;
    }
    // A mount this game's copy of a rider sits on, the nearest within 20 m (a Stal Bokoblin's copy makes and rides its own
    // Stal horse; the carry puts it at its owner's horse's place, coop_enemy_carry.c): it takes the owner's horse's key.
    // Before, one within 3 m took it and the rest were made again by name beside it: the move tour's Bokoblin_Bone_D had
    // its Stal horses 3 in A and 2 in B unpaired, A's own horses 3.2 to 5.5 m off its owner's at B's SPAWN
    // (build/moves-b10-Bokoblin_Bone_D in the step2-refusals worktree, A's "carry" and "spawn sync" lines).
    {
        static _Atomic uint32_t n_ridden;
        uint64_t mb = 0;
        float md = 20;
        for (int i = 0; !remake && i < coop_world_enemy_n(); i++) {
            uint64_t a = coop_world_enemy_at(i);
            float q[3], d;
            char nm[48];
            if (!coop_actor_live(a) || coop_world_spawn_key(a) || del_taken(a) || !coop_rd(a + COOP_ACTOR_POS, q, 12) ||
                (d = coop_dist3(q, pos)) > md || strcmp(coop_actor_name(a, nm, sizeof nm), name) || !coop_mount_copy_rider_of(a))
                continue;
            mb = a, md = d;
        }
        if (mb) {
            if (!keyed_set(mb, key)) return 0;
            rt_log("coop: spawn sync: %s %08x %s: the mount this game's copy of its rider sits on, %.1f m off, takes its key (%u so far)", name, key, why, md,
                   atomic_fetch_add(&n_ridden, 1) + 1);
            return 1;
        }
    }
    for (int k = 0; k < 32; k++) {
        if (made[k].state) continue;
        memset(made[k].handle, 0, sizeof made[k].handle);
        snprintf(made[k].name, sizeof made[k].name, "%s", name);   // (kept: the create may read it later)
        int slot = keyed_reserve();
        if (!slot) return 0;
        if (!horse_create(c, made[k].name, pos, rot, made[k].handle)) { keyed_unreserve(slot); return 0; }
        made[k].slot = slot;
        made[k].key = key, made[k].state = 1, made[k].actor = 0, made[k].ns = plat_now_ns(), made[k].from = from, made[k].gone = 0;
        made[k].sess = coop_net_session(), made[k].pres = coop_net_presence(from);   // (made_peer_check)
        memcpy(made[k].pos, pos, 12);
        rt_log("coop: spawn sync: %s %08x %s: requested here", made[k].name, key, why);
        return 1;
    }
    return 0;
}
// The enemy sync's re-make (coop_enemy.c remake_pass, at phase 0): an enemy made at run time that another game runs
// and this game has no actor of, asked to be made again here at its owner's place under its key. Queued, and made by
// spawn_tick on the HIT channel's tick through spawn_make, without the checks of spawn_take that are about another
// game's word (the name is the enemy sync's declared one, still one the spawn sync makes). 1: queued.
#define REMAKE_N 8
static struct { _Atomic int state; uint32_t key; int from; char name[48]; float pos[3], rot[9]; uint32_t look; } remake[REMAKE_N];   // 0 free, 1 being filled, 2 due
// A horse's look by its key, as its SPAWN told it (spawn_take), for a copy made again (remake_tick): the lead's review of
// 3fe411811. Kept for the last LOOK_N horses.
#define LOOK_N 64
static struct { uint32_t key, look; } looks[LOOK_N];
static unsigned looks_n;
static void look_keep(uint32_t key, uint32_t look) {
    if (!key || !look) return;
    for (int i = 0; i < LOOK_N; i++) if (looks[i].key == key) { looks[i].look = look; return; }
    looks[looks_n++ % LOOK_N].key = key, looks[(looks_n - 1) % LOOK_N].look = look;
}
static uint32_t look_of(uint32_t key) {
    for (int i = 0; key && i < LOOK_N; i++) if (looks[i].key == key) return looks[i].look;
    return 0;
}
int coop_spawn_remake(uint32_t key, const char *name, const float pos[3], const float rot[9], int from) {
    if (!name || !coop_enemy_spawn_synced(name)) return 0;
    for (int i = 0; i < REMAKE_N; i++) if (atomic_load_explicit(&remake[i].state, memory_order_acquire) == 2 && remake[i].key == key) return 1;
    for (int i = 0; i < REMAKE_N; i++) {
        int z = 0;
        if (!atomic_compare_exchange_strong(&remake[i].state, &z, 1)) continue;
        remake[i].key = key, remake[i].from = from;
        snprintf(remake[i].name, sizeof remake[i].name, "%s", name);
        memcpy(remake[i].pos, pos, 12), memcpy(remake[i].rot, rot, 36), remake[i].look = look_of(key);
        atomic_store_explicit(&remake[i].state, 2, memory_order_release);
        return 1;
    }
    return 0;
}
static void remake_tick(Cpu *c) {
    for (int i = 0; i < REMAKE_N; i++) {
        if (atomic_load_explicit(&remake[i].state, memory_order_acquire) != 2) continue;
        make_look = remake[i].look;
        if (spawn_make(c, remake[i].key, remake[i].name, remake[i].pos, remake[i].rot, remake[i].from, "made again for the enemy sync", 1)) asleep_drop(remake[i].key, "made again for the enemy sync");
        make_look = 0;
        atomic_store_explicit(&remake[i].state, 0, memory_order_release);
    }
}
// An animal its maker's game has asleep is made here only once a Link is near enough to see it. The auto placement makes its
// animals up to 180 m off and leaves each in state 3 till that game's Link is within its kind's radius [inferred: the census
// lists what ran in the last second, and no such one was ever listed]; a copy made here by
// request is awake from birth. So an insect stood in one game alone past that radius, run by that game's own AI with no
// owner. In runs 1b to 3 of 2026-11-30 and 12-01 (build/run1b-1130, run2-1130, run3-1201) 14 of 14 insects made within 45 m
// of their maker's Link were listed there within 2.4 s, and none of the 103 made at 46 m and more in the minute after.
// Now such a SPAWN waits here till this game's Link or its maker's is within the kind's DisplayRadius (the ActorInfo row's
// +0xac: coop_enemy.c keep_range_of; an insect's 45 m), noted by name off an animal of it this game had. Not known: made
// at once, as before. It goes with its GONE, its player or the session; an owner's claim makes it by the enemy sync's
// re-make (coop_enemy.c remake_pass). Full: made at once. On spawn_tick's thread alone.
// The distance is the row's own metric, its DisplayRadiusDistanceType (R+0xb0, coop_math.h coop_dist_kind), which for
// every animal is across the ground [read: the row's default, docs/coop/facts/engine.md 4.3]. Measured in 3D, a fox on a
// cliff 76 m above both Links, 30 m from A's Link and 36 m from B's across the ground (82 and 84 m in 3D, past its 80),
// was held here in A while B's game ran its own, awake, a second after making it: missing in A for 105 s
// (build/survey-2026-12-18/LikeLike, Animal_Fox_A e960540f).
#define ASLEEP_N 128
#define SHOW_N 64
static struct { SpawnPacket sp; int from; uint32_t sess, pres; uint8_t used; } asleep[ASLEEP_N];
static struct { uint32_t h; float m; int metric; } show_kind[SHOW_N];
static uint32_t n_asleep, n_asleep_made, n_asleep_gone;
static uint32_t show_h(const char *nm) {
    uint32_t h = COOP_FNV_SEED;
    h = coop_fnv1a_str(h, nm);
    return h | 1;
}
static float show_m(const char *nm, int *metric) {
    uint32_t h = show_h(nm);
    for (int k = 0; k < SHOW_N && show_kind[k].h; k++)
        if (show_kind[k].h == h) { if (metric) *metric = show_kind[k].metric; return show_kind[k].m; }
    return 0;
}
static void show_note(uint64_t a, const char *nm) {
    if (strncmp(nm, "Animal_", 7) || show_m(nm, NULL) > 0) return;
    uint64_t P = a ? coop_rd_ptr(a + 0x370) : 0, I = P ? coop_rd_ptr(P + 0x18) : 0, R = I ? coop_rd_ptr(I + 200) : 0;
    float dr = 0;
    int32_t metric = 1;
    if (!R || !coop_rd(R + 0xac, &dr, 4) || !(dr >= 20 && dr <= 500)) return;
    if (!coop_rd(R + 0xb0, &metric, 4) || metric < 0 || metric > 11) metric = 1;   // (not read: the default, across the ground)
    for (int k = 0; k < SHOW_N; k++) {
        if (show_kind[k].h) continue;
        show_kind[k].m = dr, show_kind[k].metric = metric, show_kind[k].h = show_h(nm);
        rt_log("coop: spawn sync: %s: shown within %.0f m of a Link (distance type %d%s)", nm, dr, metric, metric == 1 ? ", across the ground" : "");
        return;
    }
}
static int asleep_far(const SpawnPacket *sp, int from) {   // 1: out of both Links' sight
    int metric = 1;
    float m = strncmp(sp->name, "Animal_", 7) || (sp->pad & 1) ? 0 : show_m(sp->name, &metric), p[3];
    uint64_t link = coop_player_actor(), age;
    NetState st;
    if (!(m > 0) || !link || !coop_rd(link + COOP_ACTOR_POS, p, 12) || coop_dist_kind(metric, p, sp->pos) <= m) return 0;
    return coop_net_remote(from, &st, &age) && age < COOP_STATE_FRESH_NS && coop_dist_kind(metric, st.pos, sp->pos) > m;
}
static int asleep_keep(const SpawnPacket *sp, int from) {   // (spawn_take) 1: kept for later
    if (!asleep_far(sp, from)) return 0;
    // (nor one of a key being made here, or made and not let go of: a SPAWN of it again from another place, sent_again,
    // kept for later, could give that key to this game's own animal there, asleep_own, and the copy being made would
    // take it too at its claim; spawn_make, which finds it in made[], makes nothing)
    for (int k = 0; k < 32; k++) if (made[k].state && made[k].key == sp->key) return 0;
    int f = -1;
    for (int k = 0; k < ASLEEP_N; k++) {
        if (asleep[k].used && asleep[k].sp.key == sp->key) { f = k; break; }
        if (!asleep[k].used && f < 0) f = k;
    }
    if (f < 0) return 0;
    asleep[f].sp = *sp, asleep[f].from = from, asleep[f].sess = coop_net_session(), asleep[f].pres = coop_net_presence(from), asleep[f].used = 1;
    n_asleep++;
    if (n_asleep <= 20 || !(n_asleep % 200))
        rt_log("coop: spawn sync: %s %08x made in player %d game, out of both Links' sight: made here when one is near (%u so far, %u made since, %u gone before)",
               sp->name, sp->key, from, n_asleep, n_asleep_made, n_asleep_gone);
    return 1;
}
static void asleep_gone(uint32_t key) {
    for (int k = 0; k < ASLEEP_N; k++) if (asleep[k].used && asleep[k].sp.key == key) asleep[k].used = 0, n_asleep_gone++;
}
// A key held for later that spawn_make is asked to make now (spawn_take, its owner's SPAWN again from a new place near a
// Link; the enemy sync's re-make; asleep_tick, which let go of its own entry first) is let go of here. spawn_make never
// read this table, so the old place stayed held: asleep_tick would make the key there once a Link came near it, and
// spawn_send would give it to this game's own animal there (asleep_own), though its owner's stands elsewhere.
static uint32_t n_asleep_dropped;
static void asleep_drop(uint32_t key, const char *why) {
    for (int k = 0; k < ASLEEP_N; k++) {
        if (!asleep[k].used || asleep[k].sp.key != key) continue;
        asleep[k].used = 0, n_asleep_dropped++;
        if (n_asleep_dropped <= 20 || !(n_asleep_dropped % 200))
            rt_log("coop: spawn sync: %s %08x held for later at %.1f %.1f %.1f: let go of, as it is made now (%s; %u so far)", asleep[k].sp.name, key, asleep[k].sp.pos[0],
                   asleep[k].sp.pos[1], asleep[k].sp.pos[2], why, n_asleep_dropped);
    }
}
// Let go of with its player or the session. Its player was here as it was kept (asleep_far), so any change of its presence since
// is its going: its LEAVE, its seat's, or 6 s of silence (coop_net.c set_live). Here again or not: what it made may have gone
// meanwhile, its GONE with it. Run with no other player too: a player that went and came back between two ticks was "here", and
// an animal it had made before stayed kept for the rest of the session (the review of 2b9a3a3be).
static void asleep_prune(void) {
    uint32_t sess = coop_net_session();
    for (int k = 0; k < ASLEEP_N; k++)
        if (asleep[k].used && (asleep[k].sess != sess || coop_net_presence(asleep[k].from) != asleep[k].pres)) asleep[k].used = 0, n_asleep_gone++;
}
// This game's own one of that name where one waits: both games made it, and it takes the key the other sent (spawn_send), as
// it would that of the copy made here; it is let go of there (asleep_drop), once keyed. 0: none.
static uint32_t asleep_own(const char *nm, const float p[3]) {
    for (int k = 0; k < ASLEEP_N; k++) {
        if (!asleep[k].used || strcmp(asleep[k].sp.name, nm) || coop_dist3(asleep[k].sp.pos, p) > 3) continue;
        return asleep[k].sp.key;
    }
    return 0;
}
static void asleep_tick(Cpu *c, uint64_t now) {   // twice a second, at most 8 made in one
    static uint64_t last;
    asleep_prune();
    if (now - last < 500000000ull) return;
    last = now;
    for (int k = 0, n = 0; k < ASLEEP_N && n < 8; k++) {
        if (!asleep[k].used) continue;
        NetState st;
        uint64_t age;
        if (asleep_far(&asleep[k].sp, asleep[k].from)) continue;
        if (!coop_player_actor() || !coop_net_remote(asleep[k].from, &st, &age) || age >= COOP_STATE_FRESH_NS) continue;   // (a Link of the two is not known now: asked again)
        asleep[k].used = 0, n++;
        make_look = 0;
        if (spawn_make(c, asleep[k].sp.key, asleep[k].sp.name, asleep[k].sp.pos, asleep[k].sp.rot, asleep[k].from, "made in the other game before, near a Link now", 0)) n_asleep_made++;
        else asleep[k].used = 1;   // (no slot to make it in now: its sender was answered as it was kept, so it is asked again here)
    }
}
// Whether a GONE of that key from that player may delete what has it here: not an enemy this game made and announced
// (another game's word never deletes it: README rule 7), and, for a copy made here, only the word of the player whose
// SPAWN made it. A key no table here names is left to the tables below, which find nothing of it to delete.
static int gone_sender_ok(uint32_t key, int from) {
    if (coop_spawn_made_here(key)) return 0;
    for (int k = 0; k < 64; k++)
        if (atomic_load_explicit(&made_held[k].actor, memory_order_acquire) && made_held[k].key == key && made_held[k].from != from) return 0;
    for (int k = 0; k < 32; k++)
        if (made[k].state && made[k].key == key && made[k].from != from) return 0;
    return 1;
}
void spawn_take(Cpu *c, const SpawnPacket *sp, int from) {
    if (!coop_net_valid_id(from)) return;
    // One of a run before, or of the seat's player before, is refused unanswered, and so is one that comes before the CTR
    // channel heard its sender: it is sent again.
    if (!run_ok(sp, from)) {
        static uint32_t n_run;
        if (++n_run <= 20 || !(n_run % 200))
            rt_log("coop: spawn sync: a %s of %08x from player %d is not of the run known in that seat (%016llx): refused (%u so far)",
                   sp->kind == SPAWN_GONE ? "GONE" : sp->kind == SPAWN_ACK ? "answer" : "SPAWN", sp->key, from, (unsigned long long)sp->inc, n_run);
        return;
    }
    if (sp->kind == SPAWN_ACK) { sp_acked(sp, from); return; }
    if (!sp->key) {   // (no key is 0: part_key and the place key give 1 for it; a 0 from the network is refused unanswered,
                      // its sender letting it go after its five sends, sp_resend)
        static int said;
        if (said++ < 5) rt_log("coop: spawn sync: a %s of key 0 from player %d: refused", sp->kind == SPAWN_GONE ? "GONE" : "SPAWN", from);
        return;
    }
    if (sp->kind == SPAWN_KIND) {   // (one no game of this build sends: refused, before it changes anything)
        if ((sp->pad & 0xfff000feu) || memchr(sp->name, 0, sizeof sp->name) == NULL || !coop_enemy_spawn_synced(sp->name)) return;
        for (int i = 0; i < 3; i++) if (!isfinite(sp->pos[i]) || fabsf(sp->pos[i]) > 1e5f) return;   // (a NaN place matched any enemy's below;
        for (int i = 0; i < 9; i++) if (!isfinite(sp->rot[i]) || fabsf(sp->rot[i]) > 1e3f) return;   // a matrix may carry scale)
    }
    // Its sender sends a word again until every player has answered it (sp_out). A GONE is answered at once. A SPAWN is
    // answered once it is taken: its enemy here or asked for, or kept for later. One refused for now only (its sender's place
    // here still the one from before a warp, the rate, no slot to make it in) is not, so it comes again: answered before
    // those checks, it was lost, and the key's older place stayed kept (the review of cc5a298d). One never to be taken is
    // not answered either, and ends with its five sends. An older word than the newest taken, or a SPAWN taken already, is
    // answered and changes nothing.
    int newer = rev_cmp(sp->key, sp->to, from, sp->inc);
    if (newer < 0 || (!newer && sp->kind == SPAWN_KIND)) {
        static uint32_t n_old;
        if (newer < 0 && (++n_old <= 20 || !(n_old % 200)))
            rt_log("coop: spawn sync: an older %s of %08x from player %d came after a newer word of it: ignored (%u so far)", sp->kind == SPAWN_GONE ? "GONE" : "SPAWN", sp->key, from, n_old);
        sp_answer(sp, from);
        return;
    }
    if (sp->kind == SPAWN_GONE) sp_taken(sp, from);
    if (sp->kind == SPAWN_GONE && !gone_sender_ok(sp->key, from)) {   // (answered above, so its sender stops sending it)
        static int said;
        if (said++ < 20) rt_log("coop: spawn sync: a GONE of %08x from player %d: not that player's enemy here, refused", sp->key, from);
        return;
    }
    // A copy being made whose GONE came is kept at a later SPAWN of the player it is made for (sp_taken). Another player's is
    // not answered, so it comes again once that copy is gone.
    for (int k = 0; sp->kind == SPAWN_KIND && k < 32; k++)
        if (made[k].state && made[k].key == sp->key && made[k].gone && made[k].from != from) return;
    for (int i = 0; i < KEYED_N; i++)
        if (keyed[i].key == sp->key && atomic_load(&keyed[i].actor)) {
            uint64_t a = atomic_load(&keyed[i].actor);
            if (sp->kind == SPAWN_GONE && coop_world_spawn_key(a) == sp->key) {   // (still that enemy: alive, its name, that key)
                if (!coop_actor_live(a)) break;   // (not ready: made[] below)
                coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0);
                entry_drop(&keyed[i].actor, &keyed[i].used, a);
                for (int k = 0; k < 64; k++) made_held_drop(k, a);   // (its entry would refuse a later GONE of the key from another player)
                rt_log("coop: spawn sync: %08x gone in player %d game: deleted here", sp->key, from);
                return;
            }
            if (sp->kind == SPAWN_GONE) break;
            // (have it; an actor gone whose entry keyed_prune has not let go of yet is not it, nor is one not ready that
            // made[] does not hold: not answered, so the SPAWN comes again)
            int have = coop_world_spawn_key(a) == sp->key && coop_actor_live(a) && !del_taken(a);
            for (int k = 0; k < 32 && !have; k++) have = made_here(k, sp->key);
            if (have) sp_taken(sp, from);
            return;
        }
    // A GONE for a copy still being made here (made[], not keyed until its make is claimed) or claimed and not ready yet
    // was answered and let go of, and the copy stood on under a key its owner had let go: build/moves-r2 Golem_Fort_D, B
    // took A's three GONEs of its Talus's arms' part keys while making them, deleted none, and the arms stood 142 s. The
    // copy is now marked and deleted once ready (spawn_tick); a SPAWN of that key taken later clears the mark, the newer
    // of the two winning as in sp_send.
    for (int k = 0; k < 32; k++) {
        if (!made[k].state || made[k].key != sp->key) continue;
        if (sp->kind == SPAWN_GONE && !made[k].gone) {
            made[k].gone = 1;
            rt_log("coop: spawn sync: %s %08x gone in player %d game while being made here: deleted once made", made[k].name, sp->key, from);
            if (made[k].state == 2) made_link_say(k, "at its GONE");
        }
    }
    if (sp->kind == SPAWN_GONE) {
        asleep_gone(sp->key);
        for (int i = 0; i < 64; i++)
            if (let_go[i].key && let_go[i].key == sp->key) {
                rt_log("coop: spawn sync: %s %08x gone in player %d game, %.1f s after its copy here was let go of at its 10 s%s, and no actor here has its key now: either that copy went since, or it is left here with its key let go of (keyed_prune); not told apart",
                       let_go[i].name, sp->key, from, (double)(plat_now_ns() - let_go[i].ns) / 1e9, let_go[i].gone ? " (its GONE came while it was made too)" : "");
                let_go[i].key = 0;
            }
        return;
    }
    {   // At most 32 a second from a player, and within 500 m of where it last stood: one game asked this one for any
        // number of enemies anywhere (code review, 2026-11-17). Its own spawners make what it announces, near it.
        static CoopRate rate[COOP_MAX_PLAYERS + 1];
        NetState st;
        uint64_t age, now = plat_now_ns();
        if (!coop_net_remote(from, &st, &age)) return;
        float d2 = 0;
        for (int i = 0; i < 3; i++) d2 += (sp->pos[i] - st.pos[i]) * (sp->pos[i] - st.pos[i]);
        if (age < COOP_STATE_FRESH_NS && d2 > 500.0f * 500.0f) return;   // (a place over 2 s old may be from before a warp)
        if (!coop_rate_take(&rate[from], now, 32)) return;   // (a camp loaded at once announces a few dozen)
    }
    if (sp->pad & 1) atomic_store(&test_foe_key, sp->key);   // (the test enemy, kept from its far delete here too)
    if (asleep_keep(sp, from)) { sp_taken(sp, from); return; }
    make_look = sp->pad & 0x000fff00u;   // (a horse's coat and feet: spawn_make)
    look_keep(sp->key, make_look);
    char why[32];
    snprintf(why, sizeof why, "made in player %d game", from);
    if (spawn_make(c, sp->key, sp->name, sp->pos, sp->rot, from, why, 0)) asleep_drop(sp->key, why), sp_taken(sp, from);
    make_look = 0;
}
