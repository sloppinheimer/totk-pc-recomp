// Co-op: what is destroyed, cut, felled, broken or set off in one game, told to the others and applied there; the
// session's destroy log for late joins; a destroy watched near this Link (moved from coop_objects.c). What it and the
// other player files give each other: coop_players_int.h.

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"
#include "coop_chars.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_notices.h"
#include "host.h"
#include "input.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_check.h"
#include "coop_enemy_carry.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_loot.h"
#include "coop_enemy_rel.h"
#include "coop_enemy_shot.h"
#include "coop_enemy_zstuck.h"
#include "coop_ent.h"
#include "coop_korok.h"
#include "coop_markers.h"
#include "coop_players.h"
#include "coop_destroys.h"
#include "coop_objects.h"
#include "coop_blast.h"
#include "coop_spawn.h"
#include "coop_world.h"

#include "coop_players_int.h"
#include "coop_enemy_held.h"

#define TARGET_WATCH_M 120.0f
// A Korok balloon or target on a pinwheel or a rail moves, and one made at run time is known by its name and the place each game
// first saw it (coop_world.c coop_world_actor_key; a placed one by its placement), so the two games' keys differ for it. A told break whose
// key is not here sets off the nearest live one of that name within TARGET_NEAR_M of the told place instead, one not
// already set off: a pinwheel's balloons are told apart by place, not by which one, so each told break takes one here and
// the Korok's count of them holds.
#define TARGET_NEAR_M 8.0f
#define TWATCH_N 2048
#define TWATCH_LIVE 1024

// An actor's Lumbered component: the entry of its component table with that class's vtable, 0 none; the entry's place is
// the same for every actor, so it is looked for once.
#define LUMBER_VT (MOD_MAIN_BASE + 0x3676238)
// ---- A thing taken away here on another game's word --------------------------------------------------------------------
// The map's record of a placed thing (P = [actor+0x370]) decides whether the map makes it again [read: facts/engine.md
// 4.6]: the streamer (main+0x5945f0, main+0x5f0cf0, main+0x2b04654) makes none whose P+0x98 has a bit of 0xa48681, and
// bits 0, 7 and 9 are among them. A delete with reason 0, the game's own destroy, sets 7 and 9; reason 3, the far unload,
// clears 9 and sets neither, so the map made the thing again at once (the tester's Hinox trees, 2026-11-30: the owner's
// record 1008b2d1 with no actor, the other game's 5008b050 with a new tree on its stump). So a placed thing another game
// destroyed, cut, fused or took goes with reason 0.
// - Three paths look past 7 and 9 (main+0x2b046f0, main+0x2b04838, and the list in main+0x65b710); the first two stop at
//   bit 0, the dead mark main+0x195321c puts there as a thing dies whose death's row says so (IsSetRespawnFlagToFalse of its
//   class's DeathReasonProcedures: true for what is picked up, broken, burned or blown up by the common table, false for
//   the AlwaysRespawn and RespawnDungeonObject ones) [read: ResidentCommon, main+0x1b4f390]. The third clears bit 0 itself.
//   So what goes here is given bit 0 by its own class's row for the same end (picked up, or its life taken; flag 0: no save
//   written), and a whole tree always, whose owner's has it.
// - An area made again (a travel, a save load) reads its records anew. A thing with a saved flag stays gone: nearly every
//   weapon and item (coop_gamedata.c shares the flag, unless its reset type is 0x50, each player's own). One without
//   stands again, in single play too: 31096 of the map's 31314 trees, both Hinox trees among them [read: GameDataList].
// - A thing made at run time has no record: reason 3, as before. Reason 0 takes its fused material, what it holds and its
//   linked children with it, the last by a death that drops (main+0xd183c0, main+0x1b6d8fc, main+0x1b1f650) [read];
//   the callers do that themselves where they want it. A placed thing the entity sync runs goes as the others (until
//   2026-11-30 with 3: the map made it again, and where this game ran it the unload offered it on); where this game runs it,
//   its going is told by the entity sync as the destroy it is (coop_ent_id.c EV_DELETE).
// - The tree hook (coop_players_tree_delete) tells a reason-0 delete of a cut tree to the others: set_off is put first, so
//   this one is never told again. A thing's drops come from its death, or from a node of its AI, never from its delete [read; the
//   drop main+0x1c78060's callers, up: main+0x1b4cad0, 1b4cfac, 1b50c0c and five nodes: callers.py].
// What became of it: its record is looked at each tick for five seconds. A "pg" row in check.jsonl as it is asked, one a
// second later and one at five seconds ("gone", "stands", "again": another actor on the record, "unloaded": the record is
// another's now), for this game's own destroys too, so once_check.py sees the thing go in each game, or not. With `ask`,
// one that still stands is asked again each second, five times: a lane of its lock can refuse the request (engine.md 4.1).
#define GONEW_N 64
// 1: the game marks a's placement dead at that end (a kind of facts/engine.md 5): the row of its class's table, as RequestDeath
// main+0x1b4b738 takes it (the table [[D+0x78]+0x150], D = [comps+0x1c8]; the row's name the kind's, the column "Data"), and the
// row's IsSetRespawnFlagToFalse (main+0x1b260e0 finds the byte through its parents).
#define ROW_OF 0x1b4d1a0
#define ROW_DEAD 0x1b260e0
#define KIND_NAMES 0x366f8b0
#define COLUMN_DATA 0x2bfaf12
#define GLOG_MSG_N 8   // (one message: COOP_CTR_PAYLOAD)

// set off here for another game's notice, or deleted here by this code: not told as destroyed. (Atomic: the enemy
// sync's copies note their gear deletes from the actors' own threads, coop_enemy_copy.c.)
static struct { _Atomic uint64_t a; _Atomic uint32_t no; } dkilled[64];   // (the actor and its id, +0x10: another one in its memory is none of them)
static _Atomic unsigned dkilled_n;
void dkilled_put(uint64_t a) {
    if (!a) return;
    unsigned k = atomic_fetch_add(&dkilled_n, 1) % 64;
    atomic_store(&dkilled[k].a, 0);
    atomic_store(&dkilled[k].no, coop_actor_id(a)), atomic_store_explicit(&dkilled[k].a, a, memory_order_release);
}
static int dtick;
// An actor this code deletes (a copy, a part made from another player's record, an enemy copy's gear): never told as
// destroyed, so the other game does not destroy its own original by that key (coop_autobuild.c; Phase 1 pair test,
// 2026-11-09). In the first camp play a Bokoblin copy's sword and shield, deleted here when its owner's enemy let go
// of them, were told as destroyed, and the owner's game took the life of its own dropped loot (history/PLAN.md step 4a).
int coop_dkilled_has(uint64_t a) {
    uint32_t no = a ? coop_actor_id(a) : 0;
    for (int i = 0; no && i < 64; i++)
        if (atomic_load_explicit(&dkilled[i].a, memory_order_acquire) == a && atomic_load_explicit(&dkilled[i].no, memory_order_relaxed) == no) return 1;
    return 0;
}
int tree_aligned(const char *nm) { size_t n = strlen(nm); return !strncmp(nm, "Obj_Tree", 8) && n > 14 && !strcmp(nm + n - 14, "_Trunk_Aligned"); }
int tree_stump(const char *nm) { size_t n = strlen(nm); return !strncmp(nm, "Obj_Tree", 8) && n > 6 && !strcmp(nm + n - 6, "_Stump"); }
// ---- destroyed placed objects. A bomb arrow broke a wall in one game and not in the other (a play session,
// 2026-11-05): a placed object going away was not synced. Every 10 ticks this game notes the placed objects (by key)
// within 20 m of its Link; one that goes away (state 7..11, same name) is told to the other games (an OBJS packet with
// header word 3: each entry's id is COOP_OBJ_KEYED | key, with its name), which set theirs off the same way: its life
// taken when it has one (it breaks with its own effect), else deleted. More than 4 going in one scan is an area
// going away (a fast travel, a save load): not told, but for one whose death was seen here ("A placed thing's death seen
// here": an area going away asks no death). Objects this game set off for another's notice are not told
// back. Links, people, animals, enemies, arrows, chests and the like are left out (prop_skip), and copies.
static struct { uint64_t actor; uint32_t key, gen; char name[48]; int seen; uint64_t wa; uint8_t worn, wrt, ws, stand; float pos[3]; } dwatch[512];   // (stand: a tree that is cut to a stump, "A tree's cut")
void dwatch_forget(uint64_t actor) { for (int i = 0; i < 512; i++) if (dwatch[i].actor == actor) dwatch[i].actor = 0; }   // (an actor that becomes another's: no destroy watched of it)
// What an enemy wears (coop_enemy_copy.c coop_enemy_worn_list, "What an enemy wears, gone by a blow"): noted at each scan
// with its enemy's identity and slot, by which its going is told (header word 5) instead of by this game's world key.
// The counts are logged with each one told or taken.
static struct { uint64_t obj, ha; uint8_t rt, slot; } worn_now[256];
static int worn_now_n;
static uint32_t worn_sent, worn_matched, worn_unmatched, worn_left, worn_with_enemy, worn_unlinked;   // (left: out of its slot alive; with_enemy: gone with its enemy)
static void worn_note(int i, uint64_t a) {
    dwatch[i].worn = 0;
    for (int k = 0; k < worn_now_n; k++)
        if (worn_now[k].obj == a) { dwatch[i].worn = 1, dwatch[i].wa = worn_now[k].ha, dwatch[i].wrt = worn_now[k].rt, dwatch[i].ws = worn_now[k].slot; return; }
}
static _Atomic uint32_t n_target_told, n_target_near, n_target_keydead;   // (Korok balloons and targets told as broken: destroy_watch; set off here
                                                                            // by the nearest of the name, its key not found here: destroy_apply)
// ---- A tree's cut (the lead, 2026-11-25: "a tree one player cuts should fall or show as a stump in both games") ---------
// A standing tree's Lumbered component (tree_lumber) makes its stump and its trunk itself, asleep, at its place: when a
// giant asks it to get ready to be pulled up, or when a blow has hurt it [read: main+0x1baf714, asked by its update
// main+0xe2b5ac in its state 1]. In its state 2 it waits until both are there and wakes them (main+0x1baf93c), in its
// state 3 it lets the tree's death go on, and that death ends in the delete request main+0x63baa8 with reason 0, the
// component in its state 8 [read; facts/engine.md 4.5 and 5]. A low tree (type 3) has no pieces and dies. Until 2026-11-29 the game where a tree went looked for the pieces at its place a second after it had
// seen it going, and left out those that stood there before as an older cut's. The pieces are always there before, so
// none was ever found: a Hinox's tree, its stump made 4.7 s before, went out as a plain destroy with no pieces
// (the tester's Hinox play), and the other game took its life, which leaves a tree standing.
// Now the delete request itself is where it is read (coop_players_tree_delete, by coop_life.c): the component is whole
// then, its state says whether this is a cut or an area going away (1: not cut), its links say which actors its pieces
// are, and its pull request whether the trunk is an enemy's (the message 0x63830000: the enemy then has the trunk made
// into what it holds, which the equipment sync carries). The tick tells the tree at once (OBJS kind 3, COOP_OBJ_CUT) with
// its stump after it (COOP_OBJ_CUTPIECE), from anywhere loaded here. The trunk that falls is taken as this game's made
// object (coop_enemy_loot_letgo): one trunk, shown in the other games as any made thing, so what is cut from it is left
// once. A low tree is told as a plain destroy. The other game finds its tree by its key, or else the live one of its
// name nearest the place within 2 m, deletes it and makes the stump there by name; a tree this game cut already makes
// nothing. The stumps made so are kept out of the object mirror (prop_fn). A tree that goes without having been cut is
// not told. Counted: cuts told, applied, made pieces, not found, not cut.
// ---- A tree felled anywhere (the lead, 2026-11-25) ----
// dwatch notes placed objects within 20 m of this Link, so a tree felled farther away was never told: a thunderstorm
// strike in one game felled a tree 38 m from the Links (move-tour-findings.md b7). The delete request is seen wherever
// the tree is loaded. Each other game takes it live when its sender's Link is within 40 m (destroy_apply), otherwise
// from the gone log when the tree stands within GLOG_REACH_M of its Link (glog_tick). A whole tree beyond 20 m is still
// noted in twatch: more than 4 of them going in one scan is an area going away, for the struck objects below.
// twatch is keyed by actor in an open-addressed table (linear probing, a power of two in size, at most half full): a
// dense forest lists hundreds of far trees each scan, and a linear search took up to a million compares every 10 ticks
// on the game thread (the lead's review). A removed entry is a tombstone (TW_DEAD) until the table is rebuilt (more
// than a quarter tombstones). An entry is live when its actor is above TW_DEAD.
static struct { uint32_t key; int at; } dsent[32];   // (destroy_watch: told already; an actor going away was seen twice, or in both watches)
static int dsent_n;
#define TW_DEAD 1ull
static struct { uint64_t actor, struck_ns; uint32_t key, gen; char name[48]; int seen; } twatch[TWATCH_N];   // (struck_ns: when this game's enemy last struck it, 0 a far tree)
static int tw_live, tw_dead;
static _Atomic uint32_t n_tw_noted, n_tw_full, n_tw_streamed, n_tw_rehash;
static uint32_t tw_home(uint64_t a) { return (uint32_t)(((a >> 4) * 0x9E3779B97F4A7C15ull) >> 53) & (TWATCH_N - 1); }   // (11 bits)
static void tw_clear(void) { memset(twatch, 0, sizeof twatch), tw_live = 0, tw_dead = 0; }
static void tw_del(int i) {
    if (twatch[i].actor <= TW_DEAD) return;
    twatch[i].actor = TW_DEAD, tw_live--, tw_dead++;
}
static void tw_put(uint64_t a, uint32_t gen, uint32_t key, const char *nm, int seen, uint64_t struck_ns) {   // (a new one: the caller knows it is absent and there is room)
    uint32_t i = tw_home(a);
    while (twatch[i].actor > TW_DEAD) i = (i + 1) & (TWATCH_N - 1);
    if (twatch[i].actor == TW_DEAD) tw_dead--;
    twatch[i].actor = a, twatch[i].gen = gen, twatch[i].key = key, twatch[i].seen = seen, twatch[i].struck_ns = struck_ns;
    snprintf(twatch[i].name, sizeof twatch[i].name, "%s", nm);
    tw_live++;
}
static void tw_rehash(void) {
    static struct { uint64_t actor, struck_ns; uint32_t key, gen; char name[48]; int seen; } old[TWATCH_N];
    memcpy(old, twatch, sizeof old);
    tw_clear();
    for (int i = 0; i < TWATCH_N; i++) if (old[i].actor > TW_DEAD) tw_put(old[i].actor, old[i].gen, old[i].key, old[i].name, old[i].seen, old[i].struck_ns);
    atomic_fetch_add(&n_tw_rehash, 1);
}
// struck_ns: 0 for a far tree (noted by its distance), else when this game's enemy struck a placed breakable
static void twatch_note(uint64_t a, const char *nm, uint32_t key, int now, uint64_t struck_ns) {
    if (a <= TW_DEAD) return;
    uint32_t i = tw_home(a);
    for (int n = 0; n < TWATCH_N && twatch[i].actor; n++, i = (i + 1) & (TWATCH_N - 1))   // (to the first empty slot: past tombstones)
        if (twatch[i].actor == a) {
            if (twatch[i].gen != coop_actor_id(a)) twatch[i].gen = coop_actor_id(a), twatch[i].key = key & ~COOP_OBJ_KEYED, twatch[i].struck_ns = 0, snprintf(twatch[i].name, sizeof twatch[i].name, "%s", nm);   // (another in its memory)
            twatch[i].seen = now; if (struck_ns) twatch[i].struck_ns = struck_ns; return;
        }
    if (tw_live >= TWATCH_LIVE) { atomic_fetch_add(&n_tw_full, 1); return; }
    if (tw_dead > TWATCH_N / 4) tw_rehash();
    tw_put(a, coop_actor_id(a), key & ~COOP_OBJ_KEYED, nm, now, struck_ns);
    atomic_fetch_add(&n_tw_noted, 1);
}
// ---- A placed object this game's enemy breaks (the lead, 2026-11-25) ----
// Since an enemy's copy no longer breaks placed objects in its own game (coop_contact.c contacts_filter, "A copy's
// blow"), the game whose enemy breaks one tells it from anywhere it is loaded, by the trees' rule: contacts_filter
// (the hit update's thread) hands each placed actor that the enemy sync does not know, struck by an enemy this game
// decides for or by what one holds, to this ring. The tick notes it in twatch with the blow's time. Its going (state
// 7..11) within 10 s of the blow is a break by that blow and is told as a destroy (OBJS kind 3; the gone log takes
// it). An area going away (more than 4 far ones going in one scan) tells none. A break within 20 m of this Link is
// dwatch's, as before, and the told-already list keeps it to one notice. Counted.
// The ring keeps the blow's time, taken where the blow is seen: the ring is drained only at destroy_watch's scan
// (every 10th tick), and an object a blow breaks at once is going (state 7..11) by then. It is told at the drain when
// its blow is fresh, as the lead's review of 36dad3037 asked (the drain took only standing ones, and such a break was
// never told). The breakables (coop_obj_breakable) are what the copy's blow is refused on (coop_contact.c), and what
// this path tells: nothing else's break is refused in a copy's game, so nothing else needs telling.
#define TW_STRUCK_N 32
static PlatMutex tw_struck_lk = PLAT_MUTEX_INIT;
static struct { uint64_t a, ns; } tw_struck_in[TW_STRUCK_N];
static int tw_struck_n;
static _Atomic uint32_t n_tw_struck, n_tw_struck_lost, n_tw_struck_told, n_tw_struck_late, n_tw_struck_at_once;
void coop_players_struck_by_mine(uint64_t a) {   // (any thread: the hit update's)
    uint64_t now = plat_now_ns();
    plat_mutex_lock(&tw_struck_lk);
    int dup = -1;
    for (int i = 0; i < tw_struck_n && dup < 0; i++) if (tw_struck_in[i].a == a) dup = i;
    if (dup >= 0) tw_struck_in[dup].ns = now;
    else if (tw_struck_n < TW_STRUCK_N) tw_struck_in[tw_struck_n].a = a, tw_struck_in[tw_struck_n++].ns = now;
    else atomic_fetch_add(&n_tw_struck_lost, 1);
    plat_mutex_unlock(&tw_struck_lk);
}
static void dnote_told(uint32_t key);   // ("A placed thing's death seen here", below)
// (one struck object's break, told: into gone, with dsent and its count; o filled by the caller)
static void struck_told(const CoopObj *o, const float *p) {
    dsent[dsent_n % 32].key = o->id & ~COOP_OBJ_KEYED, dsent[dsent_n % 32].at = dtick, dsent_n++;
    dnote_told(o->id);
    uint32_t n = atomic_fetch_add(&n_tw_struck_told, 1) + 1;
    if (n <= 40 || n % 50 == 0)
        rt_log("coop: %s (key %08x) broken by this game's enemy, %.0f m from this Link: the others are told (%u told, %u of them gone at the drain, %u gone over 10 s after the blow, %u struck, %u lost: the ring full)",
               o->name, o->id & ~COOP_OBJ_KEYED, coop_dist3(o->pos, p),
               n, atomic_load(&n_tw_struck_at_once), atomic_load(&n_tw_struck_late), atomic_load(&n_tw_struck), atomic_load(&n_tw_struck_lost));
}
// (trees deleted here by a cut notice: their pieces are made, each name once, near the tree's place; valid 0 an empty
// entry, so no key matches one before any cut)
static struct { uint32_t key; int tick; uint8_t valid, made; char name[48]; float pos[3]; } cut_ok[16];
static int cut_ok_at;   // (the next slot: one ring for destroy_apply's cuts and the gone log's, glog_tick)
static struct { uint64_t a; uint32_t no; } cut_made[32];  // (the pieces made here, each its actor and id: not this game's made objects)
static _Atomic uint32_t n_cut_told, n_cut_pieces_told, n_cut_trunks, n_cut_not, n_cut_lost, n_cut_applied, n_cut_near, n_cut_missing, n_cut_pieces_made, n_cut_pieces_failed;
int tree_whole(const char *nm) { return !strncmp(nm, "Obj_Tree", 8) && !strstr(nm, "_Stump") && !strstr(nm, "_Trunk"); }
int cut_piece_made(uint64_t a) { for (int i = 0; i < 32; i++) if (a && cut_made[i].a == a && cut_made[i].no == coop_actor_id(a)) return 1; return 0; }
static uint64_t tree_lumber(uint64_t a) {
    static _Atomic int at = -1;
    uint64_t t[0x520 / 8], k = coop_actor_comps(a);
    int i = atomic_load_explicit(&at, memory_order_relaxed);
    if (!k) return 0;
    if (i >= 0) {
        uint64_t l = coop_rd_ptr(k + (uint64_t)i * 8);
        return l && coop_rd_ptr(l) == LUMBER_VT ? l : 0;
    }
    if (!coop_rd(k, t, sizeof t)) return 0;
    for (i = 0; i < 0x520 / 8; i++)
        if (t[i] > 0x10000 && !(t[i] & 7) && coop_rd_ptr(t[i]) == LUMBER_VT) { atomic_store(&at, i); return t[i]; }
    return 0;
}
// Its type (its parameter's LumberedType: 0 a standing tree, 1 a trunk, 2 a stump, 3 a low tree), -1 not read. A
// parameter that does not state it has its parent's (main+0x1ab18dc walks up the same way).
static int tree_type(uint64_t lumber) {
    uint64_t p = coop_rd_ptr(coop_rd_ptr(lumber + 0x50) + 0x150);
    for (int i = 0; p && i < 8; i++) {
        uint8_t own = 0;
        int32_t ty = 0;
        uint32_t no = 0, want = 0;
        if (!coop_rd(p + 0x9a, &own, 1) || !coop_rd(p + 0x90, &ty, 4) || !coop_rd(p + 0x20, &want, 4)) return -1;
        uint64_t up = (own & 1) || !coop_rd_ptr(p + 0x10) ? 0 : coop_rd_ptr(p + 0x18);
        uint64_t par = up && coop_rd(up + 0xc, &no, 4) && no == want ? coop_rd_ptr(up) : 0;
        if (!par) return ty >= 0 && ty <= 4 ? ty : -1;
        p = par;
    }
    return -1;
}
static int tree_stands(uint64_t a) {   // a tree that is cut to a stump: standing, with pieces of its own
    uint64_t l = tree_lumber(a);
    uint32_t n = 0;
    return l && tree_type(l) == 0 && coop_rd(l + 0x20, &n, 4) && n > 0;
}
// What went here by another game's word (a placed thing, a made object's copy), its actor and id: the other game's drop
// is the one that stays (coop_enemy_loot.c), and a low tree that dies of it is not told back.
static struct { _Atomic uint64_t a; _Atomic uint32_t no; int from; uint64_t tag; } setoff[64];
static _Atomic unsigned setoff_n;
static int so_from;         // (game thread) the player whose word is being applied, 0 not known
static uint64_t so_tag;     // ... and what it names, the same in every game that applies it
void setoff_put(uint64_t a) {
    unsigned k = atomic_fetch_add(&setoff_n, 1) % 64;
    atomic_store(&setoff[k].a, 0);
    setoff[k].from = so_from, setoff[k].tag = so_tag;
    atomic_store(&setoff[k].no, coop_actor_id(a)), atomic_store_explicit(&setoff[k].a, a, memory_order_release);
}
int coop_players_set_off_here(uint64_t a) {   // (any thread)
    uint32_t no = coop_actor_id(a);
    for (int i = 0; no && i < 64; i++)
        if (atomic_load_explicit(&setoff[i].a, memory_order_acquire) == a && atomic_load_explicit(&setoff[i].no, memory_order_relaxed) == no) return 1;
    return 0;
}
// (coop_enemy_loot.c) on whose word it was set off, and its name in every game it was (0 neither known).
int coop_players_set_off_by(uint64_t a, uint64_t *tag) {
    uint32_t no = coop_actor_id(a);
    *tag = 0;
    for (int i = 0; no && i < 64; i++)
        if (atomic_load_explicit(&setoff[i].a, memory_order_acquire) == a && atomic_load_explicit(&setoff[i].no, memory_order_relaxed) == no) { *tag = setoff[i].tag; return setoff[i].from; }
    return 0;
}
static struct { uint64_t a, place, hash; uint32_t no; int tick, said, tries; uint8_t used, ask; char name[48], why[16]; float pos[3]; } gonew[GONEW_N];
static int gonew_at;
static _Atomic uint32_t n_gone_asked, n_gone_ok, n_gone_again, n_gone_stands, n_gone_unloaded;
static int gone_state(int i, uint32_t *rec, uint64_t *occ) {   // 0 gone, 1 stands, 2 another on its record, 3 the record is another's
    uint64_t h = 0, o = 0;
    int32_t st = 0;
    *rec = 0, *occ = 0;
    int here = coop_actor_id(gonew[i].a) == gonew[i].no && coop_actor_live(gonew[i].a);
    if (!gonew[i].place || !coop_rd(gonew[i].place + 0x88, &h, 8) || h != gonew[i].hash || !coop_rd(gonew[i].place + 0x98, rec, 4)) return here ? 1 : 3;
    coop_rd(gonew[i].place + 0x20, &o, 8), *occ = o &= ~3ull;   // (the actor on the record, its two low bits flags)
    if (here) return 1;
    return o > 0x10000 && !(o == gonew[i].a && coop_actor_id(o) == gonew[i].no) && coop_rd(o + COOP_ACTOR_STATE, &st, 4) && st < 7 ? 2 : 0;
}
static void gone_row(int i, const char *state, int answer, uint32_t rec, uint64_t occ) {
    coop_census_placed(gonew[i].name, gonew[i].hash, gonew[i].pos, gonew[i].why, state, answer, rec, occ, (float)(obj_tick() - gonew[i].tick) / 60.0f);
}
static void gone_watch(uint64_t a, uint32_t no, uint64_t place, uint64_t hash, const char *name, const float pos[3], const char *why, int ask) {
    if (!hash) return;
    int i = -1;
    for (int k = 0; k < GONEW_N && i < 0; k++) if (gonew[k].used && gonew[k].hash == hash && gonew[k].no == no) i = k;
    if (i < 0) for (int k = 0; k < GONEW_N && i < 0; k++) if (!gonew[k].used) i = k;
    if (i < 0) i = gonew_at++ % GONEW_N;
    memset(&gonew[i], 0, sizeof gonew[i]);
    gonew[i].a = a, gonew[i].no = no, gonew[i].place = place, gonew[i].hash = hash, gonew[i].tick = obj_tick(), gonew[i].ask = (uint8_t)ask, gonew[i].used = 1;
    snprintf(gonew[i].name, sizeof gonew[i].name, "%s", name), snprintf(gonew[i].why, sizeof gonew[i].why, "%s", why), memcpy(gonew[i].pos, pos, 12);
    uint32_t rec;
    uint64_t occ;
    gone_state(i, &rec, &occ);
    gone_row(i, "asked", -1, rec, occ);
}
// A delete with reason 0 asks each child's own death, kind 16, where it has one (component +0x118, main+0x1b1f650: the count at
// +0x30, the links at [+0x38], 0x28 each), and a death that is a kill marks its placement dead and, where that has a saved
// flag, writes this player's save (main+0x1b4f390). Not on another game's word: its death controller's bit 1 (+0x2c, main+0x1b4f348:
// the kill is recorded already) is set first. The actor itself dies no death here, so nothing of its own is recorded.
// The bit is the child's for that delete alone: one refused takes it back at once, and a child that lives two seconds after one
// that was taken (the other code paths let it go: it outlives what it hung on) gets it back, its own later death recorded.
#define GONE_KIDS 64
static struct { uint64_t ch, dc; uint32_t no; int tick; } gone_kid[GONE_KIDS];   // (tick -1: its delete's answer is not known)
static int gone_kid_at;
static void gone_kid_back(int i) {
    uint64_t ch = gone_kid[i].ch;
    uint16_t w = 0;
    if (coop_actor_id(ch) == gone_kid[i].no && coop_actor_live(ch) && coop_rd_ptr(coop_actor_comps(ch) + 0x1c8) == gone_kid[i].dc &&
        coop_rd(gone_kid[i].dc + 0x2c, &w, 2) && (w & 2)) {
        static int said;
        if (said++ < 20) rt_log("coop: gone: a child %llx lives on (its delete %s): its kill is recorded again", (unsigned long long)ch, gone_kid[i].tick < 0 ? "was refused" : "was taken 2 s ago");
        w &= (uint16_t)~2u, mem_guest_write(gone_kid[i].dc + 0x2c, &w, 2);
    }
    gone_kid[i].ch = 0;
}
static void gone_kids_answer(int took, int now) {
    for (int i = 0; i < GONE_KIDS; i++) {
        if (!gone_kid[i].ch || gone_kid[i].tick >= 0) continue;
        if (took) gone_kid[i].tick = now;
        else gone_kid_back(i);
    }
}
static void gone_kids_tick(int now) { for (int i = 0; i < GONE_KIDS; i++) if (gone_kid[i].ch && gone_kid[i].tick >= 0 && now - gone_kid[i].tick >= 120) gone_kid_back(i); }
static void gone_children(uint64_t a, const char *nm) {
    uint64_t comp = coop_rd_ptr(coop_actor_comps(a) + 0x118), list = comp ? coop_rd_ptr(comp + 0x38) : 0;
    int32_t n = 0;
    if (!list || !coop_rd(comp + 0x30, &n, 4)) return;
    for (int i = 0; i < n && i < 64; i++) {
        uint64_t ch = coop_link_actor(list + 0x28ull * (uint64_t)i);
        uint32_t pf = 0;
        uint16_t w = 0;
        if (!ch) continue;
        uint64_t dc = coop_rd_ptr(coop_actor_comps(ch) + 0x1c8), rec = coop_rd_ptr(ch + 0x370);
        if (!dc || !coop_rd(dc + 0x2c, &w, 2)) continue;
        if (!(w & 2)) {
            int k = gone_kid_at++ % GONE_KIDS;
            if (gone_kid[k].ch) gone_kid_back(k);
            gone_kid[k].ch = ch, gone_kid[k].dc = dc, gone_kid[k].no = coop_actor_id(ch), gone_kid[k].tick = -1;
            w |= 2, mem_guest_write(dc + 0x2c, &w, 2);
        }
        if (rec) coop_rd(rec + 0x14, &pf, 4);
        static int said;
        char cn[48];
        if (said++ < 20) rt_log("coop: gone: %s's child %s goes with it, its kill not recorded%s", nm, coop_actor_name(ch, cn, sizeof cn), pf & 0x28 ? " (its placement has a saved flag)" : "");
    }
}
static int gone_marks_dead(Cpu *c, uint64_t a, int kind) {
    uint64_t D = coop_rd_ptr(coop_actor_comps(a) + 0x1c8), h = D ? coop_rd_ptr(D + 0x78) : 0, tab = h ? coop_rd_ptr(h + 0x150) : 0;
    uint64_t row_name = coop_rd_ptr(MOD_MAIN_BASE + KIND_NAMES + 8ull * (uint64_t)kind), col = MOD_MAIN_BASE + COLUMN_DATA;
    uint8_t b = 0;
    if (!tab || !row_name) return 0;
    uint64_t row = coop_guest_call(c, MOD_MAIN_BASE + ROW_OF, tab, (uint64_t)(uintptr_t)&row_name, (uint64_t)(uintptr_t)&col, 0);
    uint64_t p = row > 0x10000 ? coop_guest_call(c, MOD_MAIN_BASE + ROW_DEAD, row, 0, 0, 0) : 0;
    return p > 0x10000 && coop_rd(p, &b, 1) && b;
}
static int gone_request(Cpu *c, uint64_t a, const char *nm, const char *why) {
    setoff_put(a);
    gone_children(a, nm);
    int took = !strcmp(why, "taken") || !strncmp(why, "fused", 5) || !strcmp(why, "drop") || !strcmp(why, "copy");
    int dead = tree_whole(nm) || !strncmp(why, "fused", 5) || gone_marks_dead(c, a, took ? 7 : 16);   // (what is fused, the attachment marks itself, whatever its class: main+0x473ac0)
    if (dead) coop_guest_call(c, MOD_MAIN_BASE + COOP_PLACE_SET_DEAD, a, 0, 0, 0);
    static int said_dead;
    if (said_dead++ < 40) rt_log("coop: gone: %s (%s): its placement %s", nm, why, dead ? "marked dead, as its own death marks it" : "not marked dead: its death does not either");
    int r = (int)(coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, 0, 0, 0) & 1);
    gone_kids_answer(r, obj_tick());
    return r;
}
// (game thread) a goes here; `why` names it in the record. The request's answer (0: refused, or going already).
int coop_players_gone_delete(Cpu *c, uint64_t a, const char *why) {
    char nm[48];
    float p[3] = {0};
    uint64_t h = a ? coop_actor_hash(a) : 0;
    if (!h) return a ? (int)(coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0) & 1) : 0;
    coop_actor_name(a, nm, sizeof nm), coop_rd(a + COOP_ACTOR_POS, p, 12);
    dkilled_put(a);
    atomic_fetch_add(&n_gone_asked, 1);
    gone_watch(a, coop_actor_id(a), coop_rd_ptr(a + 0x370), h, nm, p, why, 1);
    return gone_request(c, a, nm, why);
}
static void trunk_tick(Cpu *c);   // ("Two players cutting one tree", below)
void gone_tick(Cpu *c) {   // (once a tick, game thread)
    static const char *const what[4] = {"gone", "stands", "again", "unloaded"};
    gone_kids_tick(obj_tick());
    trunk_tick(c);
    for (int i = 0; i < GONEW_N; i++) {
        if (!gonew[i].used) continue;
        int dt = obj_tick() - gonew[i].tick;
        if (dt < 1) continue;
        uint32_t rec;
        uint64_t occ;
        int s = gone_state(i, &rec, &occ), due = dt >= (gonew[i].said ? 300 : 60);
        if (s == 1 && gonew[i].ask && gonew[i].tries < 5) {   // (asked again each second, its verdict put off)
            if (dt >= 60 * (gonew[i].tries + 1)) {
                int r = gone_request(c, gonew[i].a, gonew[i].name, gonew[i].why);
                gonew[i].tries++, dkilled_put(gonew[i].a);
                gone_row(i, "asked again", r, rec, occ);
                rt_log("coop: gone: %s (%s) still stands %.1f s after its delete was asked: asked again (answer %d, record %08x)", gonew[i].name, gonew[i].why, dt / 60.0f, r, rec);
            }
            continue;
        }
        if (s < 2 && !due) continue;
        gone_row(i, what[s], -1, rec, occ);
        static int said;
        if (said++ < 400)
            rt_log("coop: gone: %s at %.1f %.1f %.1f (%s): %s %.1f s on (record %08x, on it %llx)", gonew[i].name, gonew[i].pos[0], gonew[i].pos[1], gonew[i].pos[2], gonew[i].why,
                   s == 0 ? "gone" : s == 1 ? "STILL STANDS" : s == 2 ? "MADE AGAIN by the map" : "its area unloaded", dt / 60.0f, rec, (unsigned long long)occ);
        if (s) atomic_fetch_add(s == 1 ? &n_gone_stands : s == 2 ? &n_gone_again : &n_gone_unloaded, 1);
        else if (!gonew[i].said) atomic_fetch_add(&n_gone_ok, 1);
        if (s >= 2 || dt >= 300) gonew[i].used = 0;
        gonew[i].said = 1;
    }
    static uint32_t said_n;
    uint32_t n = atomic_load(&n_gone_again) + atomic_load(&n_gone_stands);
    if (n != said_n) {
        said_n = n;
        rt_log("coop: gone: %u placed things asked away here; of these and this game's own %u gone a second on, %u made again, %u left standing, %u unloaded", atomic_load(&n_gone_asked),
               atomic_load(&n_gone_ok), atomic_load(&n_gone_again), atomic_load(&n_gone_stands), atomic_load(&n_gone_unloaded));
    }
}
// The trees cut here since the last tick (coop_players_tree_delete, on the tree's own thread; told by tree_tell).
#define FELLED_N 32
typedef struct { uint64_t a, stump, trunk, place, hash; uint32_t key, no, stump_no, trunk_no; uint8_t low, pulled, uncut; char name[48]; float pos[3], q[4]; } Felled;
static Felled felled[FELLED_N];
static int felled_n;
static PlatMutex felled_lk = PLAT_MUTEX_INIT;
// An actor's delete is asked (main+0x63baa8's entry, before it runs; any thread): a tree that was cut is kept for the
// tick. Only reason 0, a destroy; the others are an area going away (facts/engine.md 4.2).
// A tree that dies without having been cut (fire, a strike of lightning, a blast: its component in state 1 or 2, or it
// has no pieces) is kept too, as one without pieces: this delete is a death's when it returns to one of the death's own
// calls (main+0x1b4b8f4, 0x1b4be78, 0x1b4bf24, 0x1b4c17c, 0x1b4c2fc) or the death component says it is dying, with a kind
// (D = [comps+0x1c8], the word at +0x20, read as main+0xd183c0 reads it) [read; no record has one]. Any other delete of
// an uncut tree is not told: an Evermean's of its tree (main+0x24f49c0) is coop_enemy.c's.
static int tree_dies(uint64_t a, uint64_t ret) {
    uint64_t d = coop_rd_ptr(coop_actor_comps(a) + 0x1c8);
    uint32_t w = 0;
    return ret == 0x1b4b8f4 || ret == 0x1b4be78 || ret == 0x1b4bf24 || ret == 0x1b4c17c || ret == 0x1b4c2fc ||
           (d && coop_rd(d + 0x20, &w, 4) && (w & 0xc000) != 0x4000 && (w & 0xe) && (w & 1) && (w >> 4 & 0x1f) < 0x15);
}
void coop_players_tree_delete(uint64_t a, uint32_t reason, uint64_t ret) {
    char nm[48], pn[48];
    int32_t ls = 0;
    uint32_t n = 0, pm = 0, key;
    uint8_t pf = 0;
    float p[3], m[9];
    if (reason || a < 0x10000 || !tree_whole(coop_actor_name(a, nm, sizeof nm))) return;
    if (!coop_actor_live(a)) return;   // (going already: the request does nothing)
    uint64_t l = tree_lumber(a), list;
    int ty = l ? tree_type(l) : -1, uncut;
    if (ty != 0 && ty != 3) return;
    if (coop_players_set_off_here(a)) return;   // (this code's own delete on another game's word: never told again)
    if (!coop_rd(l + 0x44, &ls, 4) || !coop_rd(l + 0x20, &n, 4)) return;
    uncut = (!ty && !n) || ls < (ty ? 2 : 3);   // (1: never cut; 2: its pieces not woken; one with none is never cut)
    if (uncut && !tree_dies(a, ret)) { atomic_fetch_add(&n_cut_not, 1); return; }
    if (!(key = coop_actor_world_key(a)) || !coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, m, 36)) return;
    coop_rd(l + 0x19dc, &pf, 1), coop_rd(l + 0x19e0, &pm, 4);
    list = coop_rd_ptr(l + 0x28);
    Felled f;
    memset(&f, 0, sizeof f);
    f.no = coop_actor_id(a), f.place = coop_rd_ptr(a + 0x370), f.hash = coop_actor_hash(a);
    f.a = a, f.key = key & ~COOP_OBJ_KEYED, f.low = ty == 3 || uncut, f.uncut = (uint8_t)uncut, f.pulled = !uncut && pf && pm == 0x63830000u;
    memcpy(f.name, nm, sizeof nm), memcpy(f.pos, p, 12), coop_quat_of_rot(m, f.q);
    size_t tl = strlen(nm);
    for (uint32_t i = 0; list && i < n && i < 4; i++) {   // (each 0x28: the name, the create's handle, its actor's link)
        uint64_t x = coop_link_actor(list + i * 0x28 + 0x10);
        if (!x) continue;
        coop_actor_name(x, pn, sizeof pn);
        if (strncmp(pn, nm, tl)) continue;
        if (!strcmp(pn + tl, "_Stump")) f.stump = x, f.stump_no = coop_actor_id(x);
        else if (!strcmp(pn + tl, "_Trunk")) f.trunk = x, f.trunk_no = coop_actor_id(x);
    }
    plat_mutex_lock(&felled_lk);
    int dup = 0;
    for (int i = 0; i < felled_n; i++) dup |= felled[i].a == a;
    if (!dup && felled_n >= FELLED_N) atomic_fetch_add(&n_cut_lost, 1);
    else felled[felled_n++] = f;
    plat_mutex_unlock(&felled_lk);
}
#define CUTMK_N 6
static struct { _Alignas(16) uint8_t handle[0x40], link[0x40]; int state, frames; char name[48]; } cutmk[CUTMK_N];
static void cut_make(Cpu *c, const CoopObj *o) {
    int k = -1;
    for (int i = 0; i < CUTMK_N && k < 0; i++) if (!cutmk[i].state) k = i;
    float m[9];
    coop_rot_of_quat(o->q, m);
    if (k < 0 || !isfinite(o->pos[0]) || !isfinite(o->pos[1]) || !isfinite(o->pos[2])) { atomic_fetch_add(&n_cut_pieces_failed, 1); return; }
    memset(&cutmk[k], 0, sizeof cutmk[k]);
    if (!coop_request_create(c, o->name, o->pos, m, cutmk[k].handle)) { atomic_fetch_add(&n_cut_pieces_failed, 1); return; }
    cutmk[k].state = 1;
    snprintf(cutmk[k].name, sizeof cutmk[k].name, "%s", o->name);
}
void cut_tick(Cpu *c) {   // (the pieces' creates: claimed when made, released when not made in 3 s)
    for (int k = 0; k < CUTMK_N; k++) {
        if (cutmk[k].state != 1) continue;
        int st = coop_handle_status(cutmk[k].handle);
        if (st == 3) {
            uint64_t ref = 0, a = coop_claim(c, cutmk[k].handle, cutmk[k].link, &ref);
            static int at;
            if (a) cut_made[at % 32].no = coop_actor_id(a), cut_made[at++ % 32].a = a, atomic_fetch_add(&n_cut_pieces_made, 1);
            else atomic_fetch_add(&n_cut_pieces_failed, 1), coop_handle_release(c, cutmk[k].handle);
            cutmk[k].state = 0;
        } else if (++cutmk[k].frames > 180) {
            coop_handle_release(c, cutmk[k].handle), cutmk[k].state = 0, atomic_fetch_add(&n_cut_pieces_failed, 1);
        }
    }
    static uint32_t said_at;
    uint32_t told = atomic_load(&n_cut_told), app = atomic_load(&n_cut_applied);
    if ((told || app) && told + app != said_at) {
        said_at = told + app;
        rt_log("coop: tree cut: %u cuts told (%u pieces), %u applied here (%u found by place, not key), %u not found; %u pieces made here, %u not made",
               told, atomic_load(&n_cut_pieces_told), app, atomic_load(&n_cut_near), atomic_load(&n_cut_missing), atomic_load(&n_cut_pieces_made), atomic_load(&n_cut_pieces_failed));
        rt_log("coop: tree cut: %u trunks taken as this game's made objects, %u trees' deletes asked uncut, %u cuts past the list",
               atomic_load(&n_cut_trunks), atomic_load(&n_cut_not), atomic_load(&n_cut_lost));
    }
}
static void target_near_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    TargetNear *t = arg;
    float q[3];
    (void)key;
    if (strcmp(nm, t->name) || !coop_rd(a + COOP_ACTOR_POS, q, 12) || coop_dkilled_has(a)) return;
    if (coop_life_of(a) <= 0) return;
    float d2 = coop_dist2(q, t->p);
    if (d2 < t->best) t->best = d2, t->actor = a;
}
static void dwatch_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    const float *me = arg;
    float p[3];
    Slot *cs;
    int ck;
    if (coop_ent_is(a) || (prop_skip(nm) && !(gear_name(nm) && coop_actor_placed(a) && gear_loose(a, nm))) || is_beam(nm) || !strncmp(nm, "Parasail", 8) || copy_of(a, &cs, &ck) || coop_is_resident(a) || old_item(a) ||
        coop_contraption_made(a) || is_preview(a) || coop_enemy_arrow_fruit(a) || cut_piece_made(a) || fuse_busy(a) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    float d2 = coop_dist2(p, me);
    // (a Korok's balloon or target, FldObj_KorokTarget_A_01: a placed actor of its own, with a life and a death, mostly
    // shot from farther than 20 m: noted within TARGET_WATCH_M, so its break is told; docs/coop/puzzles-and-shrines.md
    // "E")
    if (d2 > 400 && tree_whole(nm)) { twatch_note(a, nm, key, dtick, 0); return; }   // ("A tree felled anywhere")
    if (d2 > 400 && !(!strncmp(nm, "FldObj_KorokTarget", 18) && d2 <= TARGET_WATCH_M * TARGET_WATCH_M)) return;
    if (my_arrow_is(a)) return;
    int free = -1;
    for (int i = 0; i < 512; i++) {
        if (dwatch[i].actor == a && dwatch[i].gen != coop_actor_id(a)) dwatch[i].actor = 0, free = i;   // (another in its memory: noted anew)
        if (dwatch[i].actor == a) { dwatch[i].seen = dtick, memcpy(dwatch[i].pos, p, 12); worn_note(i, a); return; }
        if (free < 0 && !dwatch[i].actor) free = i;
    }
    if (free < 0) return;
    dwatch[free].actor = a, dwatch[free].gen = coop_actor_id(a), dwatch[free].key = key & ~COOP_OBJ_KEYED, dwatch[free].seen = dtick, memcpy(dwatch[free].pos, p, 12);
    snprintf(dwatch[free].name, sizeof dwatch[free].name, "%s", nm);
    dwatch[free].stand = tree_whole(nm) && tree_stands(a);
    worn_note(free, a);
}
// A made object of this game's (a thing this Link held and let go: a thrown BombFruit, a bomb flower, a Chuchu jelly)
// that the game killed, by a death request or its death component (coop_life.c): it went off or broke, as a pick-up,
// which deletes it, never does. Every other game holds a copy of it (arrow_copies), which was let go when this game no
// longer listed it, so no blast happened there and an enemy another game runs took none of it (the lead, 2026-11-23:
// "make every blast go off in every game"). Told at once as a destroy notice by its number (no COOP_OBJ_KEYED), which
// sets the copy off there (destroy_apply's made-object part). Not a fused arrow material: its copy goes off by arrow_copies already.
static PlatMutex mdied_lk = PLAT_MUTEX_INIT;
static CoopObj mdied[COOP_OBJS_PER_PACKET];
static struct { uint64_t a; uint32_t no; } mdied_of[COOP_OBJS_PER_PACKET];   // (each one's actor and its id then)
static int mdied_n;
// A made object of this Link's that died here, queued to be told (coop_players_death_seen), once: a death request and
// its death component both come (the first test sent number 1 four times, and the other game made three more BombFruit).
void mdied_put(const CoopObj *o, uint64_t a) {
    static uint32_t told[32];
    static int told_n;
    plat_mutex_lock(&mdied_lk);
    int dup = 0;
    for (int i = 0; i < 32; i++) dup |= told[i] == o->id;
    if (!dup && mdied_n < COOP_OBJS_PER_PACKET) mdied_of[mdied_n].a = a, mdied_of[mdied_n].no = coop_actor_id(a), mdied[mdied_n++] = *o, told[told_n++ % 32] = o->id;
    plat_mutex_unlock(&mdied_lk);
}
// The kind a made object's death was stored with, which its copies die of (coop_objects.c copy_set_off): the request's
// hook sees the kind asked, and RequestDeath (main+0x1b4b738) rewrites a LifeDepleted (16) to Burned (9), Frozen (10) or
// Electrified (11) by the actor's conditions and element (main+0x1b4c45c) before it stores it in the death word D+0x20:
// bit 0 set once stored, the kind in bits 4 to 8, the second cause in bits 9 to 13 (main+0x1b4fc08) [read]. A white
// Chuchu jelly that fire killed in its owner's game dropped a red one and made no ice field, while its copy, set off by
// its life (asked 16, not burning there), burst into its ice field (the tour of 2026-12-18, three times) [seen]; that the
// owner's was stored as Burned is [inferred]. Read when the death is told, the tick after it: a death whose record
// deletes the actor inside the request stores nothing and is not rewritten, and the kind asked stays.
static void mdied_stored_kind(CoopObj *o, uint64_t a, uint32_t no) {
    uint64_t D = a > 0x10000 && no && coop_actor_id(a) == no && coop_actor_live(a) ? coop_rd_ptr(coop_actor_comps(a) + 0x1c8) : 0;
    uint32_t w = 0;
    if (D && coop_rd(D + 0x20, &w, 4) && (w & 1)) o->ex = (int32_t)(0x100 | (w >> 4 & 0x1f));
}
// A placed source this Link's Fuse killed for its replacement (death kind 7, right as its links are set, so coop_fuse_mine is
// true at the hook): destroy_watch sees it only at its scan each 10 ticks, if it is still there then, and the weapon's own
// link gives the replacement. Freed between two scans, nobody was told and the other game kept its bomb flower. Noted at
// the death itself; fuse_tick tells it, once (gaps-fuse's reading, 2026-11-30: main+0x1953184 from main+0x475ccc). Under mdied_lk.
static struct { uint64_t actor; uint32_t gen, key; char name[48]; } fdied[8];
static int fdied_n;
void fuse_source_died(uint64_t a) {
    static struct { uint64_t actor; uint32_t gen; } seen[16];   // (the request's hook and the component's both come)
    static int seen_n;
    if (!coop_fuse_mine(a) || coop_obj_made_here(a) || !coop_actor_placed(a)) return;
    char nm[48];
    uint32_t key = coop_actor_world_key(a), gen = coop_actor_id(a);
    if (!key || !coop_actor_name(a, nm, sizeof nm)[0]) return;
    plat_mutex_lock(&mdied_lk);
    int dup = 0;
    for (int i = 0; i < 16; i++) dup |= seen[i].actor == a && seen[i].gen == gen;
    if (!dup && fdied_n < 8) {
        seen[seen_n % 16].actor = a, seen[seen_n++ % 16].gen = gen;
        fdied[fdied_n].actor = a, fdied[fdied_n].gen = gen, fdied[fdied_n].key = key;
        snprintf(fdied[fdied_n++].name, sizeof fdied[0].name, "%s", nm);
    }
    plat_mutex_unlock(&mdied_lk);
}
// ---- A placed thing's death seen here (the tester's play, 2026-12-17: a cracked cave wall) ----------------------------
// A death is a death request (facts/engine.md 5); an area going away deletes with reasons 3 to 6 and asks no death
// (facts/engine.md 4.2 to 4.4). So a placed thing whose death the game asked here, and that goes within DNOTE_NS of it,
// broke here, whatever else goes in the same scan: destroy_watch tells such a one from within 20 m even when more than 4
// go at once (a bomb that breaks a wall takes the plants around it too), though not in the quiet after a warp or a load.
// Noted at the hook (coop_objects.c coop_players_death_seen, any thread). The request's hook comes before the game can
// refuse it, so a death alone is not enough: every death ends in a delete with reason 0 (facts/engine.md 5), and an
// unload or a reset asks 3 to 6, so the note must also have seen that the delete the game accepted for that very actor
// was a reason-0 one (coop_players_placed_delete, from the delete request's hook). Not noted: what is eaten, picked up or unequipped
// (kinds 6, 7, 12), a tree (its own path, "A tree's cut"), names deny_name refuses (enemies, animals, NPCs: fixed tables,
// safe on the hook's thread). What reads the game thread's own tables (prop_skip: gear and fused names; made objects) is
// asked on the game thread, at the watch (dwatch_fn has asked it of what it notes) and at the judge. Each note is judged
// once, DNOTE_NS after the death: one that went, was not told by any path and was not set off here on another game's
// word is logged with its distance from this Link and the likely reason, so a play shows which gap let it through.
#define DNOTE_N 32
#define DNOTE_NS 10000000000ull
#define DNOTE_GOING 1   // (destroy_watch saw it going within 20 m)
#define DNOTE_QUIET 2   // (that scan was in the quiet after a warp or a load)
typedef struct { uint64_t a, ns; uint32_t no, key, kind; uint8_t used, told, seen, asked, why; float pos[3], me[3]; char name[48]; } DNote;   // (asked: a delete asked
                                                                                                                                             // the game could accept; why: the
                                                                                                                                             // reason of the last such ask)
static DNote dnote[DNOTE_N];
static int dnote_at;
static PlatMutex dnote_lk = PLAT_MUTEX_INIT;
static _Atomic uint32_t n_dnote, n_dnote_lost, n_dnote_told, n_dnote_crowd, n_dnote_stood, n_dnote_setoff, n_dnote_untold;
void placed_death_note(uint64_t a, uint32_t kind) {   // (any thread: a death request's or a death component's hook)
    char nm[48];
    uint32_t key;
    float p[3], mp[3] = {0};
    if (a < 0x10000 || kind == 6 || kind == 7 || kind == 12 || !coop_actor_placed(a) || !coop_actor_name(a, nm, sizeof nm)[0] ||
        tree_whole(nm) || deny_name(nm) || !(key = coop_actor_world_key(a)) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    uint32_t no = coop_actor_id(a);
    uint64_t me = coop_player_actor();
    if (me) coop_rd(me + COOP_ACTOR_POS, mp, 12);
    uint64_t now = plat_now_ns();
    plat_mutex_lock(&dnote_lk);
    int dup = 0;
    for (int i = 0; i < DNOTE_N && !dup; i++) dup = dnote[i].used && dnote[i].a == a && dnote[i].no == no;   // (the request's hook and the component's both come)
    if (!dup) {
        DNote *d = &dnote[dnote_at++ % DNOTE_N];
        if (d->used) atomic_fetch_add(&n_dnote_lost, 1);   // (overwritten before it was judged)
        memset(d, 0, sizeof *d);
        d->a = a, d->ns = now, d->no = no, d->key = key & ~COOP_OBJ_KEYED, d->kind = kind, d->used = 1;
        memcpy(d->pos, p, 12), memcpy(d->me, mp, 12);
        snprintf(d->name, sizeof d->name, "%s", nm);
        atomic_fetch_add(&n_dnote, 1);
    }
    plat_mutex_unlock(&dnote_lk);
}
// Accepted unloads (3 to 6) of placed objects, by actor and id: a placed object that goes alone in a small scan is
// told as a break unless its accepted delete was an unload's, death noted or not (Codex's review of 2026-12-18).
#define UNL_N 256
static struct { uint64_t a; uint32_t no; } unl[UNL_N];
static int unl_at;
int coop_players_placed_delete_watched(uint64_t a, uint32_t reason) {   // (any thread, before the request runs)
    return a >= 0x10000 && (reason == 0 || (reason >= 3 && reason <= 6)) && coop_actor_placed(a);
}
void coop_players_placed_delete(uint64_t a, uint32_t reason) {   // (any thread: a delete request the game accepted, w0 1)
    if (a < 0x10000 || (reason != 0 && (reason < 3 || reason > 6))) return;
    uint32_t no = coop_actor_id(a);
    plat_mutex_lock(&dnote_lk);
    if (reason) unl[unl_at].a = a, unl[unl_at].no = no, unl_at = (unl_at + 1) % UNL_N;
    for (int i = 0; i < DNOTE_N; i++)
        if (dnote[i].used && dnote[i].a == a && dnote[i].no == no) {
            // (the game accepts one delete of an actor (facts/engine.md 4.1), so this is its reason)
            dnote[i].asked = 1, dnote[i].why = (uint8_t)reason;
        }
    plat_mutex_unlock(&dnote_lk);
}
// Whether a's death (that very actor) was noted within DNOTE_NS and ended in a destroy's delete, no unload's; the note
// gets the bits of `seen`. (The age is signed: a note made on another thread after `now` was read is new, not old.)
static int dnote_died(uint64_t a, uint32_t no, uint64_t now, uint8_t seen) {
    int r = 0;
    plat_mutex_lock(&dnote_lk);
    for (int i = 0; i < DNOTE_N; i++)
        if (dnote[i].used && dnote[i].a == a && dnote[i].no == no && (int64_t)(now - dnote[i].ns) < (int64_t)DNOTE_NS) {
            dnote[i].seen |= seen;
            r |= dnote[i].asked && dnote[i].why == 0;
        }
    plat_mutex_unlock(&dnote_lk);
    return r;
}
// Whether a's accepted delete was an unload's (3 to 6), its death noted or not: not a break, whatever the scan.
static int dnote_unloaded(uint64_t a, uint32_t no) {
    int r = 0;
    plat_mutex_lock(&dnote_lk);
    for (int i = 0; i < DNOTE_N; i++) r |= dnote[i].used && dnote[i].a == a && dnote[i].no == no && dnote[i].asked && dnote[i].why != 0;
    for (int i = 0; i < UNL_N && !r; i++) r = unl[i].a == a && unl[i].no == no;
    plat_mutex_unlock(&dnote_lk);
    return r;
}
static void dnote_told(uint32_t key) {   // (a destroy of this key was sent: its noted death is told)
    plat_mutex_lock(&dnote_lk);
    for (int i = 0; i < DNOTE_N; i++) if (dnote[i].used && dnote[i].key == (key & ~COOP_OBJ_KEYED)) dnote[i].told = 1;
    plat_mutex_unlock(&dnote_lk);
}
static int dkilled_was(uint64_t a, uint32_t no) {   // (dkilled by the actor and id noted then: by now its memory may be another's)
    for (int i = 0; i < 64; i++)
        if (atomic_load_explicit(&dkilled[i].a, memory_order_acquire) == a && atomic_load_explicit(&dkilled[i].no, memory_order_relaxed) == no) return 1;
    return 0;
}
static void dnote_judge(uint64_t now) {   // (game thread, at destroy_watch's scan)
    DNote d[DNOTE_N];
    int n = 0;
    plat_mutex_lock(&dnote_lk);
    for (int i = 0; i < DNOTE_N; i++)
        if (dnote[i].used && (int64_t)(now - dnote[i].ns) >= (int64_t)DNOTE_NS) d[n++] = dnote[i], dnote[i].used = 0;
    plat_mutex_unlock(&dnote_lk);
    for (int k = 0; k < n; k++) {
        if (d[k].told) { atomic_fetch_add(&n_dnote_told, 1); continue; }
        if (dkilled_was(d[k].a, d[k].no)) { atomic_fetch_add(&n_dnote_setoff, 1); continue; }   // (set off here on another game's word)
        if (prop_skip(d[k].name) || !d[k].asked || d[k].why != 0) continue;   // (gear, fused materials and what no destroy carries; an unload, or no destroy's delete seen)
        int32_t st = 0;
        char nm[48];
        if (coop_actor_id(d[k].a) == d[k].no && coop_rd(d[k].a + COOP_ACTOR_STATE, &st, 4) && COOP_STATE_LIVE(st) && !strcmp(coop_actor_name(d[k].a, nm, sizeof nm), d[k].name)) {
            atomic_fetch_add(&n_dnote_stood, 1);   // (its death refused, or not ended: it stands)
            continue;
        }
        uint32_t u = atomic_fetch_add(&n_dnote_untold, 1) + 1;
        float dist = sqrtf(coop_dist2(d[k].pos, d[k].me));
        int brk = coop_obj_breakable(d[k].name);
        const char *why = d[k].seen & DNOTE_QUIET ? "the watch saw it go in the quiet after a warp or a load"
                        : d[k].seen & DNOTE_GOING ? "the watch saw it go but sent nothing"
                        : dist > 20.0f && !brk    ? "beyond the watch's 20 m and not on the breakable list (coop_obj_breakable)"
                        : dist > 20.0f            ? "beyond the watch's 20 m, and no drop of it told it"
                                                  : "within 20 m, but the watch did not see it go (not noted, or gone between two scans)";
        if (u <= 30 || u % 50 == 0)
            rt_log("coop: %s (key %08x) died here (death kind %u) %.1f m from this Link and went, and the others were not told: %s (deaths noted %u: told %u, "
                   "told in a crowded scan %u, set off on another's word %u, still standing %u, not told %u, overwritten %u)",
                   d[k].name, d[k].key, d[k].kind, dist, why, atomic_load(&n_dnote), atomic_load(&n_dnote_told), atomic_load(&n_dnote_crowd),
                   atomic_load(&n_dnote_setoff), atomic_load(&n_dnote_stood), u, atomic_load(&n_dnote_lost));
    }
}
// ---- The session's destroys (late join and rejoin; the lead, 2026-11-25) ---------------------------------------------
// A placed object destroyed or a tree cut is told once (OBJS kind 3), and taken only by a game that has it loaded with
// its destroyer's Link within 40 m (destroy_apply). A player who joins late or comes back, or a game that had not loaded
// it then, kept it whole for good. So each game keeps a log of the session's destroys, its own and the others' (the
// key, name and place; a cut tree's pieces with their place and turn), up to GLOG_N (the oldest dropped, counted):
//   - stamped with the enemy sync's life number (a Blood Moon steps it and brings the world's objects back): an entry
//     of an older life is dropped;
//   - sent whole to a player in the enemy sync's burst (coop_enemy.c burst: a join, a return, a load), ENM_GONELOG;
//   - an entry not done here (heard of, or told while not loaded here) is applied when the object stands here: its
//     key and name, a standing actor (state 2 to 6) within GLOG_NEAR_M of the logged place, and none of the guards of
//     destroy_apply (a resident, a held or fused thing, what an enemy holds): its life taken or it is deleted, as a live
//     destroy is, so the game keeps it gone as it keeps its own; a tree is deleted and its logged pieces made;
//     what another player fused (COOP_OBJ_FUSED) is deleted, and never set off;
//   - the last event of one thing is the one kept (glog_add_locked);
//   - an entry done here whose object stands here again (by key, name and place, alive, GLOG_BACK_NS after) came back
//     by the game's own rule and is dropped, so no later joiner is told it.
// What another game sends is checked here (README rule 7): its sender, its life number, the counts within the bytes,
// each place and turn finite, a name of the object mirror's kinds (not deny_name, not prop_skip), a cut naming a whole
// tree and its pieces that tree's _Stump or _Trunk within 4 m, a fuse never with a cut and only of what a Fuse can take
// (glog_fused_ok). Counted on a line every 30 s.
// The accepted risk: a heard entry is applied to an object within GLOG_REACH_M of this Link on its sender's word alone,
// where a live destroy needs the sender's Link within 40 m of the object (destroy_apply, coop_players_near_sender): a late joiner's
// game cannot check where another Link was when it broke a thing. What bounds it: only a name a live destroy could
// have sent (glog_name_ok: what dwatch_fn notes, no Npc, Enemy_, Animal_ or other kind deny_name or prop_skip
// refuses, no beam, no paraglider), never an actor the entity sync runs (coop_ent_is: a thing with a life of its own;
// a breakable's life is the destroy's own), and at most GLOG_PER_SENDER new entries from one sender in a life, counted.
#define GLOG_N 512
#define GLOG_PER_SENDER 600
#define GLOG_NEAR_M 2.0f
#define GLOG_REACH_M 150.0f
#define GLOG_BACK_NS 30000000000ull
typedef struct { CoopObj o, pc[2]; uint8_t used, npc, here, back; uint32_t life, seq; uint64_t done_ns; } GLog;   // back: done here, and stands again by the game's own rule: not sent, not done, and no catch-up's word is taken on it
static GLog glog[GLOG_N];
static PlatMutex glog_lk = PLAT_MUTEX_INIT;
static uint32_t glog_seq;
static _Atomic uint32_t n_gl_own, n_gl_took, n_gl_pending, n_gl_heard, n_gl_applied, n_gl_cut_applied, n_gl_back, n_gl_old, n_gl_moon,
    n_gl_refused, n_gl_guard, n_gl_sent, n_gl_msgs_sent, n_gl_inbox_full, n_gl_capped, n_gl_dropped, n_gl_msgs_dropped, n_gl_ent;
void glog_took(void) { atomic_fetch_add(&n_gl_took, 1); }   // (a fused material's gone log taken: fuse_apply)
static uint32_t glog_from_n[COOP_MAX_PLAYERS + 1], glog_from_life;   // (under glog_lk: new entries each sender added in this life)
// (an entry: the object, done here or not; pieces of a cut tree added by glog_piece. Under glog_lk, on the co-op tick:
// only a name of the object mirror's kinds, a finite place, and a cut naming a whole tree)
static int glog_piece_ok(const CoopObj *t, const CoopObj *p);
// (a name a live destroy could have sent: dwatch_fn notes no prop_skip or deny_name kind, no beam, no paraglider;
// a cut names a whole tree)
static int glog_name_ok(const CoopObj *o) {
    // (what was fused: never with a cut, nor a tree. Its name is a gear's or a fused material's from that moment on, so
    // these two rules of prop_skip are left out for it, and nothing else. A peer's word picks this, so what the mark then
    // takes is held to the thing itself, glog_fused_ok)
    if (o->flags & COOP_OBJ_FUSED && (o->flags & COOP_OBJ_CUT || tree_whole(o->name))) return 0;
    return o->name[0] && !deny_name(o->name) && !(o->flags & COOP_OBJ_FUSED ? prop_skip_fixed(o->name) : prop_skip(o->name)) && !is_beam(o->name) && strncmp(o->name, "Parasail", 8) &&
           (!(o->flags & COOP_OBJ_CUT) || tree_whole(o->name));
}
// Whether the thing a is one a Fuse can take: it has the attachment component (facts/player.md 9), and one of a name that
// only the mark lets through (gear_name, fused_name) is the map's, so no Link's, stand-in's or enemy's thing goes by it.
static int glog_fused_ok(uint64_t a, const char *nm) {
    return coop_att_comp(a) && (!prop_skip(nm) || coop_actor_placed(a));
}
// from: 0 for this game's own (a destroy here, or a notice taken), else the catch-up's sender, held to GLOG_PER_SENDER
// new entries in a life. live: told now, not heard in a catch-up, which says no more than what is known already. What
// happened to one thing last is what stays: an entry not done here takes the newer event (a fuse, a cut, a destroy), and
// one done here over GLOG_BACK_NS ago, whose thing had come back, is a new one. Within that time it is the same going,
// told by both games, and stays as it is.
static void glog_add_locked(const CoopObj *o, int here, int from, int live) {
    if (!(o->id & COOP_OBJ_KEYED) || !o->name[0] || !strncmp(o->name, "FldObj_KorokTarget", 18)) return;   // (a Korok target's key moves with it)
    if (!obj_finite(o) || !glog_name_ok(o)) { atomic_fetch_add(&n_gl_refused, 1); return; }
    if (coop_korok_piece(o->name, o->pos)) return;   // (a Korok's puzzle: what broke of it comes back by the game's own rule: coop_korok.c)
    uint32_t life = en_life_no();
    if (glog_from_life != life) glog_from_life = life, memset(glog_from_n, 0, sizeof glog_from_n);
    GLog *g = NULL, *old = NULL;
    for (int i = 0; i < GLOG_N; i++) {
        if (glog[i].used && glog[i].o.id == o->id && !strcmp(glog[i].o.name, o->name)) { g = &glog[i]; break; }
        if (!glog[i].used) { if (!old || old->used) old = &glog[i]; }
        else if (!old || (old->used && glog[i].seq < old->seq)) old = &glog[i];
    }
    if (g && g->life == life && g->back && !live) return;   // (another game's log has it as gone yet: it came back here since, and is not felled again)
    int fresh = !g || g->life != life || g->back;   // (one heard again in a new life is a new entry: the world came back between)
    if (fresh && coop_net_valid_id(from) && glog_from_n[from] >= GLOG_PER_SENDER) { atomic_fetch_add(&n_gl_capped, 1); return; }
    if (fresh && coop_net_valid_id(from)) glog_from_n[from]++;
    if (!g) {
        if (old->used) atomic_fetch_add(&n_gl_old, 1);
        g = old;
    }
    // (COOP_OBJ_FUSED: fused away, not destroyed. Where it stands it is deleted, never set off, so a barrel does not go off
    // and a crate leaves nothing)
    uint8_t fl = (uint8_t)(o->flags & (COOP_OBJ_CUT | COOP_OBJ_FUSED));
    if (!fresh && live && (g->here ? plat_now_ns() - g->done_ns > GLOG_BACK_NS : g->o.flags != fl)) fresh = 1;
    if (fresh) {
        memset(g, 0, sizeof *g);
        g->used = 1, g->o = *o, g->o.flags = fl, g->o.life = 0;   // (how it was cut is the live notice's alone)
    }
    g->life = life, g->seq = ++glog_seq;
    if (here && !g->here) g->here = 1, g->done_ns = plat_now_ns();
}
static void glog_add_as(const CoopObj *o, int here, int from, int live) {
    plat_mutex_lock(&glog_lk);
    glog_add_locked(o, here, from, live);
    plat_mutex_unlock(&glog_lk);
}
void glog_add(const CoopObj *o, int here, int from) { glog_add_as(o, here, from, 1); }
static void glog_piece(const CoopObj *pc) {   // (a cut tree's piece, to its tree's entry: once each name)
    plat_mutex_lock(&glog_lk);
    for (int i = 0; i < GLOG_N; i++) {
        GLog *g = &glog[i];
        if (!g->used || g->o.id != pc->id || !(g->o.flags & COOP_OBJ_CUT) || g->npc >= 2) continue;
        if (g->npc == 1 && !strcmp(g->pc[0].name, pc->name)) break;
        if (!glog_piece_ok(&g->o, pc)) { atomic_fetch_add(&n_gl_refused, 1); break; }   // (its tree's _Stump or _Trunk, within 4 m)
        g->pc[g->npc] = *pc, g->pc[g->npc].flags = COOP_OBJ_CUTPIECE, g->npc++;
        break;
    }
    plat_mutex_unlock(&glog_lk);
}
// (a piece checked against its tree: that tree's _Stump or _Trunk, within 4 m of it)
_Static_assert(8 + GLOG_MSG_N * sizeof(CoopObj) <= COOP_CTR_PAYLOAD, "a gone log message fits one reliable message");
static int glog_piece_ok(const CoopObj *t, const CoopObj *p) {
    size_t tl = strlen(t->name);
    float d2 = 0;
    for (int k = 0; k < 3; k++) d2 += (p->pos[k] - t->pos[k]) * (p->pos[k] - t->pos[k]);
    return obj_finite(p) && !strncmp(p->name, t->name, tl) && (!strcmp(p->name + tl, "_Stump") || !strcmp(p->name + tl, "_Trunk")) && d2 <= 16.0f;
}
// The burst's part (coop_enemy.c burst, phase 0): every entry of this life, GLOG_MSG_N records to a message, a cut tree
// with its pieces in one message after it. Message: u32 life number, u8 sender's number, u8 records, u16 0; records.
// A message the queue has no room for is dropped whole and counted (en_send drops past OUT_N): a tree and its pieces go
// in one message, so no piece goes without its tree.
void coop_gone_burst(int id) {
    static uint8_t buf[8 + GLOG_MSG_N * sizeof(CoopObj)];
    static GLog snap[GLOG_N];
    int ns = 0;
    uint32_t life = en_life_no();
    plat_mutex_lock(&glog_lk);
    for (int i = 0; i < GLOG_N; i++) if (glog[i].used && glog[i].life == life && !glog[i].back) snap[ns++] = glog[i];
    plat_mutex_unlock(&glog_lk);
    int n = 0, ne = 0, msgs = 0, sent = 0, dropped = 0, mdropped = 0;   // (ne: the entries, trees and other objects, in the message)
    for (int i = 0; i <= ns; i++) {
        int need = i < ns ? 1 + (snap[i].o.flags & COOP_OBJ_CUT ? snap[i].npc : 0) : 0;
        if (n && (i == ns || n + need > GLOG_MSG_N)) {
            uint8_t hd[8] = {0};
            memcpy(hd, &life, 4), hd[4] = (uint8_t)coop_net_id(), hd[5] = (uint8_t)n;
            memcpy(buf, hd, 8);
            if (en_out_room_of(id) < 1) dropped += ne, mdropped++;
            else en_send(id, ENM_GONELOG, buf, 8 + n * (int)sizeof(CoopObj)), sent += ne, msgs++;
            n = 0, ne = 0;
        }
        if (i == ns) break;
        memcpy(buf + 8 + n * sizeof(CoopObj), &snap[i].o, sizeof(CoopObj)), n++, ne++;
        for (int k = 0; k < need - 1; k++) memcpy(buf + 8 + n * sizeof(CoopObj), &snap[i].pc[k], sizeof(CoopObj)), n++;
    }
    atomic_fetch_add(&n_gl_sent, (uint32_t)sent), atomic_fetch_add(&n_gl_msgs_sent, (uint32_t)msgs);
    atomic_fetch_add(&n_gl_dropped, (uint32_t)dropped), atomic_fetch_add(&n_gl_msgs_dropped, (uint32_t)mdropped);
    if (ns) rt_log("coop: gone log: %d destroys of this life sent to player %d (%d messages), %d dropped (%d messages: its queue full)", sent, id, msgs, dropped, mdropped);
}
// Heard (en_fx_msg, the net thread): the sender, the life number and the size checked here; each record in the inbox,
// checked against the names on the tick (glog_tick).
#define GLOG_IN_N 1024
static struct { CoopObj o; uint8_t from; } glog_in[GLOG_IN_N];
static int glog_in_n;
int coop_gone_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_GONELOG) return 0;
    uint32_t life;
    if (m->len < 8 || !coop_net_from_other(m->from_id)) { atomic_fetch_add(&n_gl_refused, 1); return 1; }
    memcpy(&life, m->d, 4);
    int n = m->d[5];
    if (m->d[4] != m->from_id || n < 1 || n > GLOG_MSG_N || m->len != 8 + n * (int)sizeof(CoopObj)) { atomic_fetch_add(&n_gl_refused, 1); return 1; }
    if (life != en_life_no()) { atomic_fetch_add(&n_gl_moon, (uint32_t)n); return 1; }   // (another life's: the world is back there or here)
    plat_mutex_lock(&glog_lk);
    for (int i = 0; i < n; i++) {
        if (glog_in_n >= GLOG_IN_N) { atomic_fetch_add(&n_gl_inbox_full, (uint32_t)(n - i)); break; }
        memcpy(&glog_in[glog_in_n].o, m->d + 8 + i * sizeof(CoopObj), sizeof(CoopObj));
        glog_in[glog_in_n].o.name[sizeof glog_in[0].o.name - 1] = 0, glog_in[glog_in_n++].from = (uint8_t)m->from_id;
    }
    plat_mutex_unlock(&glog_lk);
    return 1;
}
static struct { uint64_t a; uint32_t no; int tick; } lowfell[16];   // (trees whose life another game's word took: lowfell_tick)
static unsigned lowfell_n;
static int placed_guard(uint64_t a);                       // (below, destroy_apply's guards)
static void placed_set_off(Cpu *c, uint64_t a);
static void cut_make(Cpu *c, const CoopObj *o);
void glog_tick(Cpu *c, uint64_t me) {   // (the co-op tick)
    static int tick;
    static uint64_t said_ns;
    {   // the inbox: each record checked by name, then logged as not done here
        static struct { CoopObj o; uint8_t from; } in[GLOG_IN_N];
        int nin;
        plat_mutex_lock(&glog_lk);
        nin = glog_in_n, memcpy(in, glog_in, (size_t)nin * sizeof in[0]), glog_in_n = 0;
        plat_mutex_unlock(&glog_lk);
        for (int i = 0; i < nin; i++) {
            CoopObj *o = &in[i].o;
            if (o->flags & COOP_OBJ_CUTPIECE) {   // (a piece: right after its tree in the same message)
                if (i > 0 && (in[i - 1].o.flags & COOP_OBJ_CUT) && in[i - 1].o.id == o->id && in[i - 1].from == in[i].from && glog_piece_ok(&in[i - 1].o, o)) glog_piece(o);   // (to its tree's entry: none when the tree was refused or capped)
                else if (i > 1 && (in[i - 2].o.flags & COOP_OBJ_CUT) && in[i - 2].o.id == o->id && in[i - 2].from == in[i].from && glog_piece_ok(&in[i - 2].o, o)) glog_piece(o);
                else atomic_fetch_add(&n_gl_refused, 1);
                continue;
            }
            if (!(o->id & COOP_OBJ_KEYED) || !obj_finite(o) || !glog_name_ok(o) || (o->flags & ~(COOP_OBJ_CUT | COOP_OBJ_FUSED))) { atomic_fetch_add(&n_gl_refused, 1); continue; }
            atomic_fetch_add(&n_gl_heard, 1);
            glog_add_as(o, 0, in[i].from, 0);
        }
    }
    if (++tick % 30) return;
    float mp[3];
    if (!me || !coop_rd(me + COOP_ACTOR_POS, mp, 12)) return;
    // the entries within reach of this Link: not done here (to apply), or done here a while ago (come back?)
    // (the ones not done here first, then the done-here ones past GLOG_BACK_NS in what room is left; each pass starts
    // where the last scan's stopped, so neither kind starves the other or itself: the reviewer of a97b75f7a)
    static GLog near[64];
    static int near_i[64];
    static int start[2];
    int nn = 0;
    uint32_t life = en_life_no(), pend = 0;
    uint64_t now = plat_now_ns();
    plat_mutex_lock(&glog_lk);
    for (int i = 0; i < GLOG_N; i++) {
        GLog *g = &glog[i];
        if (!g->used) continue;
        if (g->life < life) { g->used = 0; atomic_fetch_add(&n_gl_moon, 1); continue; }   // (a Blood Moon since: the world is back)
        pend += g->life == life && !g->here && !g->back;
    }
    for (int pass = 0; pass < 2; pass++) {
        int last = -1;
        for (int j = 0; j < GLOG_N && nn < 64; j++) {
            int i = (start[pass] + j) % GLOG_N;
            GLog *g = &glog[i];
            if (!g->used || g->life != life || g->back || g->here != pass || (pass && now - g->done_ns < GLOG_BACK_NS)) continue;
            float d2 = 0;
            for (int k = 0; k < 3; k++) d2 += (g->o.pos[k] - mp[k]) * (g->o.pos[k] - mp[k]);
            if (d2 > GLOG_REACH_M * GLOG_REACH_M) continue;
            near[nn] = *g, near_i[nn++] = i, last = i;
        }
        start[pass] = nn >= 64 && last >= 0 ? (last + 1) % GLOG_N : 0;
    }
    plat_mutex_unlock(&glog_lk);
    atomic_store(&n_gl_pending, pend);
    if (nn) {
        static KeyFind kf;
        memset(&kf, 0, sizeof kf);
        for (int i = 0; i < nn; i++) kf.key[i] = near[i].o.id & ~COOP_OBJ_KEYED, kf.name[i] = near[i].o.name;
        kf.n = nn;
        coop_actors_all(keyfind_fn, &kf);
        for (int i = 0; i < nn; i++) {
            uint64_t a = kf.actor[i];
            float p[3];
            if (!a || coop_dkilled_has(a) || !coop_actor_live(a) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) continue;
            float d2 = 0;
            for (int k = 0; k < 3; k++) d2 += (p[k] - near[i].o.pos[k]) * (p[k] - near[i].o.pos[k]);
            // (a placed one is that very thing by its key, wherever each game has it: one that was moved and then destroyed stands at
            // its old place here. And its key moved with it before 2026-12-01)
            if (d2 > GLOG_NEAR_M * GLOG_NEAR_M && !coop_actor_placed(a)) continue;
            GLog *g = &near[i];
            int drop = 0, done = 0;
            if (g->here) {   // (done here, and standing again: back by the game's own rule)
                if (coop_life_of(a) != 0) drop = 2, atomic_fetch_add(&n_gl_back, 1);
            } else if (coop_ent_is(a)) {   // (an actor the entity sync runs: a thing with a life of its own, never a live destroy's)
                drop = 1, atomic_fetch_add(&n_gl_ent, 1);
            } else if (placed_guard(a) || coop_korok_piece(g->o.name, g->o.pos)) {
                drop = 1, atomic_fetch_add(&n_gl_guard, 1);
            } else if (g->o.flags & COOP_OBJ_FUSED) {   // (deleted or left, whatever else it says: never set off, never cut)
                if (!glog_fused_ok(a, g->o.name) || fuse_busy(a) || in_my_gear(a)) drop = 1, atomic_fetch_add(&n_gl_guard, 1);
                else {
                    coop_players_gone_delete(c, a, "fused, log");
                    dkilled_put(a);
                    done = 1, atomic_fetch_add(&n_gl_applied, 1);
                    rt_log("coop: gone log: %s (key %08x) fused in another game earlier: taken away here", g->o.name, g->o.id & ~COOP_OBJ_KEYED);
                }
            } else if (g->o.flags & COOP_OBJ_CUT) {
                coop_players_gone_delete(c, a, "cut, log");
                {   // (recorded as destroy_apply's cut is, so a live notice's pieces of this cut are taken, and none made twice)
                    int ci = cut_ok_at++ % 16;
                    size_t tl = strlen(g->o.name);
                    cut_ok[ci].key = g->o.id & ~COOP_OBJ_KEYED, cut_ok[ci].tick = obj_tick(), cut_ok[ci].valid = 1, cut_ok[ci].made = 0;
                    snprintf(cut_ok[ci].name, sizeof cut_ok[ci].name, "%s", g->o.name), memcpy(cut_ok[ci].pos, p, 12);
                    for (int k = 0; k < g->npc; k++) cut_ok[ci].made |= (uint8_t)(!strcmp(g->pc[k].name + tl, "_Stump") ? 1 : !strcmp(g->pc[k].name + tl, "_Trunk") ? 2 : 0);
                }
                for (int k = 0; k < g->npc; k++) cut_make(c, &g->pc[k]);
                done = 1, atomic_fetch_add(&n_gl_cut_applied, 1);
                rt_log("coop: gone log: %s (key %08x) cut in another game earlier: cut here, %d pieces made", g->o.name, g->o.id & ~COOP_OBJ_KEYED, g->npc);
            } else {
                placed_set_off(c, a);
                done = 1, atomic_fetch_add(&n_gl_applied, 1);
                rt_log("coop: gone log: %s (key %08x) destroyed in another game earlier: set off here", g->o.name, g->o.id & ~COOP_OBJ_KEYED);
            }
            plat_mutex_lock(&glog_lk);
            GLog *t = &glog[near_i[i]];
            if (t->used && t->o.id == g->o.id && !strcmp(t->o.name, g->o.name) && t->life == g->life && t->o.flags == g->o.flags) {
                if (drop == 2) t->back = 1;
                else if (drop) t->used = 0;
                else if (done) t->here = 1, t->done_ns = now;
            }
            plat_mutex_unlock(&glog_lk);
        }
    }
    if (now - said_ns > 30000000000ull && (n_gl_own || n_gl_heard || n_gl_took)) {
        said_ns = now;
        rt_log("coop: gone log: %u destroyed here, %u taken from a notice, %u heard in catch-ups (%u refused, %u of another life, %u past the inbox); %u applied, %u trees cut, %u not done here yet; %u back (dropped), %u guarded (dropped), %u entities (dropped), %u past a sender's cap, %u oldest dropped (log full); %u sent in %u messages, %u not sent (%u messages: a queue full)",
               atomic_load(&n_gl_own), atomic_load(&n_gl_took), atomic_load(&n_gl_heard), atomic_load(&n_gl_refused), atomic_load(&n_gl_moon), atomic_load(&n_gl_inbox_full),
               atomic_load(&n_gl_applied), atomic_load(&n_gl_cut_applied), atomic_load(&n_gl_pending), atomic_load(&n_gl_back), atomic_load(&n_gl_guard), atomic_load(&n_gl_ent),
               atomic_load(&n_gl_capped), atomic_load(&n_gl_old), atomic_load(&n_gl_sent), atomic_load(&n_gl_msgs_sent), atomic_load(&n_gl_dropped), atomic_load(&n_gl_msgs_dropped));
    }
}
static void destroy_watch(uint64_t me);
static void fuse_tell(int i);             // ("A fused object", below)
// destroy_watch's time on the game thread (the lead's review of the far trees: a play shows the cost), once a minute:
// its scans (every 10th tick does the work), their time in all and the longest, and the far trees watched.
void destroy_watch_timed(uint64_t me) {
    static uint64_t since, total, worst;
    static uint32_t calls;
    uint64_t t0 = plat_now_ns();
    destroy_watch(me);
    uint64_t d = plat_now_ns() - t0;
    total += d, calls++;
    if (d > worst) worst = d;
    if (!since) since = t0;
    if (t0 - since >= 60000000000ull) {
        rt_log("coop: destroy watch: %u calls in the last minute (one a tick, its scan every 10th), %.2f ms in all, %.3f ms the longest; far trees watched %d (%u not noted: full, %u table rebuilds)",
               calls, total / 1e6, worst / 1e6, tw_live, atomic_load(&n_tw_full), atomic_load(&n_tw_rehash));
        since = t0, total = 0, worst = 0, calls = 0;
    }
}
// Two players cutting one tree in the same moment: each game cut its own before the other's word came, each has a stump,
// and each took its trunk as its made object. The lower player number's trunk stays: the other game, told of a cut of a
// tree it cut itself within 5 s, deletes its own trunk, unless somebody holds it by then or another player has taken it over, and
// no other game lists it. A tree an enemy pulled up (the notice's life 1, nothing else reads it: tree_tell, net version 58) has its
// trunk in that enemy's hand, which nobody can give up: whatever the numbers, the trunk cut here goes. Either word can come first: a
// cut told before this game has told its own (the same tick's) is kept for the 5 s as well.
static struct { uint64_t a; uint32_t key, no; int tick; } my_trunks[16];
static int my_trunks_n;
static struct { uint32_t key; int tick, from, pulled; } cut_in[16];   // (cuts told of trees that do not stand here)
static int cut_in_n;
static void trunk_note(uint32_t key, int from, int pulled) { int k = cut_in_n++ % 16; cut_in[k].key = key, cut_in[k].tick = obj_tick(), cut_in[k].from = from, cut_in[k].pulled = pulled; }
static void trunk_tick(Cpu *c) {   // (once a tick)
    for (int n = 0; n < 16; n++) {
        if (!cut_in[n].key || obj_tick() - cut_in[n].tick > 300 || !(cut_in[n].pulled || cut_in[n].from < coop_net_id())) continue;
        for (int i = 0; i < 16; i++) {
            int own = 0;
            uint32_t id = 0;
            uint64_t a = my_trunks[i].a;
            if (!a || my_trunks[i].key != cut_in[n].key || obj_tick() - my_trunks[i].tick > 300) continue;
            my_trunks[i].a = 0;
            if (coop_actor_id(a) != my_trunks[i].no || !coop_actor_live(a)) continue;   // (gone, or cut on into its wood)
            int held = coop_held_here(a) || fuse_busy(a) || in_my_gear(a) || coop_enemy_hand_holder(a) != 0 || (coop_obj_ident(a, &own, &id) && own != coop_net_id());
            rt_log("coop: tree cut: player %d's game has the same tree (key %08x) %s in the same moment: this game's trunk %s", cut_in[n].from, cut_in[n].key,
                   cut_in[n].pulled ? "pulled up by an enemy" : "cut", held ? "stays, it is held" : "goes, theirs is the one");
            if (!held) coop_deleted_here(a), coop_players_gone_delete(c, a, "trunk");
        }
    }
}
// ("A tree's cut") The trees cut here since the last tick: told at once, each with its stump, whatever the scan's own
// beat or quiet (a cut is no area going away); its trunk, unless an enemy pulled it up, is this game's made object.
static void tree_tell(uint64_t me) {
    static Felled f[FELLED_N];
    int n;
    plat_mutex_lock(&felled_lk);
    n = felled_n, memcpy(f, felled, sizeof f), felled_n = 0;
    plat_mutex_unlock(&felled_lk);
    float mp[3];
    if (!n || !coop_rd(me + COOP_ACTOR_POS, mp, 12)) return;
    for (int k = 0; k < n; k++) {
        Slot *cs;
        int ck, dup = 0, near = -1;
        float d = coop_dist3(f[k].pos, mp);
        for (int i = 0; i < 512 && near < 0; i++) if (dwatch[i].actor == f[k].a) near = i;
        if (near >= 0) f[k].key = dwatch[near].key, dwatch[near].actor = 0;   // (the key it was noted by; told here, not by the watch)
        for (int i = 0; i < 32; i++) dup |= dsent[i].key == f[k].key && dtick - dsent[i].at < 120;
        if (dup || copy_of(f[k].a, &cs, &ck) || coop_ent_is(f[k].a)) continue;
        dsent[dsent_n % 32].key = f[k].key, dsent[dsent_n % 32].at = dtick, dsent_n++;
        CoopObj o[2];
        int no = 1, trunk = 0;
        memset(o, 0, sizeof o);
        o[0].id = COOP_OBJ_KEYED | f[k].key, o[0].flags = f[k].low ? 0 : COOP_OBJ_CUT, o[0].life = !f[k].low && f[k].pulled;
        snprintf(o[0].name, sizeof o[0].name, "%s", f[k].name), memcpy(o[0].pos, f[k].pos, 12);
        if (!f[k].low && f[k].stump && coop_actor_id(f[k].stump) == f[k].stump_no && coop_actor_live(f[k].stump)) {
            float m[9];   // (its own place, else its tree's)
            o[1].id = o[0].id, o[1].flags = COOP_OBJ_CUTPIECE;
            coop_actor_name(f[k].stump, o[1].name, sizeof o[1].name);
            if (!coop_rd(f[k].stump + COOP_ACTOR_POS, o[1].pos, 12)) memcpy(o[1].pos, f[k].pos, 12);
            if (coop_rd(f[k].stump + COOP_ACTOR_ROT, m, 36)) coop_quat_of_rot(m, o[1].q);
            else memcpy(o[1].q, f[k].q, 16);
            no = 2;
        }
        if (!f[k].pulled && f[k].trunk && coop_actor_id(f[k].trunk) == f[k].trunk_no && coop_actor_live(f[k].trunk)) {
            trunk = coop_enemy_loot_letgo(f[k].trunk, f[k].name, f[k].pos, 0) != 0;
            if (trunk) my_trunks[my_trunks_n % 16].a = f[k].trunk, my_trunks[my_trunks_n % 16].no = f[k].trunk_no, my_trunks[my_trunks_n % 16].key = f[k].key, my_trunks[my_trunks_n++ % 16].tick = obj_tick();
        }
        uint8_t pk[4 + sizeof o];
        uint16_t h[2] = {(uint16_t)no, COOP_OBJS_DESTROY};
        memcpy(pk, h, 4), memcpy(pk + 4, o, no * sizeof o[0]);
        coop_net_objs_send(pk, 4 + no * (int)sizeof o[0]);
        glog_add(&o[0], 1, 0), atomic_fetch_add(&n_gl_own, 1);   // ("The session's destroys": as done here, with its stump)
        if (no == 2) glog_piece(&o[1]);
        atomic_fetch_add(&n_cut_told, 1), atomic_fetch_add(&n_cut_pieces_told, (uint32_t)(no - 1)), atomic_fetch_add(&n_cut_trunks, (uint32_t)trunk);
        gone_watch(f[k].a, f[k].no, f[k].place, f[k].hash, f[k].name, f[k].pos, "cut here", 0);
        static int said;
        if (said++ < 200)
            rt_log("coop: tree cut: %s (key %08x) was %s here, %.0f m from this Link: the others are told, %s its stump; its trunk: %s", f[k].name, f[k].key,
                   f[k].uncut ? "destroyed uncut" : f[k].low ? "felled (a low tree)" : f[k].pulled ? "pulled up by an enemy" : "cut", d, no == 2 ? "with" : "without",
                   f[k].low ? "it has none" : f[k].pulled ? "in the enemy's hand" : trunk ? "this game's made object" : "none found, or noted already");
    }
}
// A crate, barrel, ore deposit or boulder whose death makes its drops here (coop_enemy_loot.c, main+0x1c78060): a break for
// sure, however far off and however many at once, which the watch cannot know (it tells none when more than four go in one
// scan, and none past 20 m but what this game's enemies struck). So it is told: both games' drops of one that went in both are
// then settled (coop_enemy_loot_yield), and it goes in the other game too.
#define BROKE_N 64
typedef struct { CoopObj o; uint64_t a, place, hash; uint32_t no; } Broke;
static Broke broke_in[BROKE_N];
static int broke_n;
static PlatMutex broke_lk = PLAT_MUTEX_INIT;
static _Atomic uint32_t n_broke, n_broke_lost;
void coop_players_broke(uint64_t a) {   // (any thread: the drop's)
    Broke b;
    memset(&b, 0, sizeof b);
    uint32_t key;
    char nm[48];
    if (a < 0x10000 || !coop_obj_breakable(coop_actor_name(a, nm, sizeof nm)) || tree_whole(nm) || !(b.hash = coop_actor_hash(a)) || !(key = coop_actor_world_key(a)) ||
        coop_ent_is(a) || coop_dkilled_has(a) || !coop_rd(a + COOP_ACTOR_POS, b.o.pos, 12) || !isfinite(b.o.pos[0])) return;
    b.o.id = COOP_OBJ_KEYED | (key & ~COOP_OBJ_KEYED), b.a = a, b.no = coop_actor_id(a), b.place = coop_rd_ptr(a + 0x370);
    snprintf(b.o.name, sizeof b.o.name, "%s", nm);
    plat_mutex_lock(&broke_lk);
    if (broke_n < BROKE_N) broke_in[broke_n++] = b;
    else atomic_fetch_add(&n_broke_lost, 1);
    plat_mutex_unlock(&broke_lk);
}
static void broke_tell(void) {   // (each tick, game thread)
    static Broke b[BROKE_N];
    plat_mutex_lock(&broke_lk);
    int n = broke_n;
    memcpy(b, broke_in, sizeof b[0] * (size_t)n), broke_n = 0;
    plat_mutex_unlock(&broke_lk);
    for (int i = 0; i < n;) {
        uint8_t pk[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
        uint16_t h[2] = {0, COOP_OBJS_DESTROY};
        for (; i < n && h[0] < COOP_OBJS_PER_PACKET; i++) {
            Slot *cs;
            int ck, dup = 0;
            uint32_t key = b[i].o.id & ~COOP_OBJ_KEYED;
            for (int k = 0; k < 32; k++) dup |= dsent[k].key == key && dsent[k].at && dtick - dsent[k].at < 120;
            if (dup || copy_of(b[i].a, &cs, &ck)) continue;
            dsent[dsent_n % 32].key = key, dsent[dsent_n % 32].at = dtick ? dtick : 1, dsent_n++;
            memcpy(pk + 4 + h[0]++ * sizeof(CoopObj), &b[i].o, sizeof(CoopObj));
            glog_add(&b[i].o, 1, 0), atomic_fetch_add(&n_gl_own, 1);
            dnote_told(key);
            gone_watch(b[i].a, b[i].no, b[i].place, b[i].hash, b[i].o.name, b[i].o.pos, "broke here", 0);
            uint32_t k = atomic_fetch_add(&n_broke, 1) + 1;
            if (k <= 40 || k % 50 == 0) rt_log("coop: %s (key %08x) broke here with its drops: the others are told (%u so far, %u lost)", b[i].o.name, key, k, atomic_load(&n_broke_lost));
        }
        memcpy(pk, h, 4);
        if (h[0]) coop_net_objs_send(pk, 4 + h[0] * (int)sizeof(CoopObj));
    }
}
static void destroy_watch(uint64_t me) {
    tree_tell(me);
    broke_tell();
    {   // (the made objects killed since the last tick: told at once, whatever the scan's own beat or quiet)
        CoopObj gone[COOP_OBJS_PER_PACKET];
        plat_mutex_lock(&mdied_lk);
        int ng = mdied_n;
        memcpy(gone, mdied, sizeof gone), mdied_n = 0;
        for (int i = 0; i < ng; i++) mdied_stored_kind(&gone[i], mdied_of[i].a, mdied_of[i].no);
        plat_mutex_unlock(&mdied_lk);
        if (ng) {
            uint8_t pk[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
            uint16_t h[2] = {(uint16_t)ng, COOP_OBJS_DESTROY};
            memcpy(pk, h, 4), memcpy(pk + 4, gone, ng * sizeof(CoopObj));
            coop_net_objs_send(pk, 4 + ng * (int)sizeof(CoopObj));
            for (int i = 0; i < ng; i++) rt_log("coop: my made %s (number %u) went off or broke here (death kind %d); the others are told", gone[i].name, gone[i].id, gone[i].ex & 0x100 ? gone[i].ex & 0xff : -1);
        }
    }
    if (++dtick % 10) return;
    float p[3];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12)) return;
    // A save load or a warp unloads the area over several scans: when this Link's actor changes or it moves more than
    // 30 m between scans, what is noted is forgotten and nothing is told for 3 s.
    static uint64_t last_me;
    static float last_p[3];
    static int quiet_until;
    float jump = coop_dist2(p, last_p);
    if (me != last_me || jump > 30 * 30) {
        memset(dwatch, 0, sizeof dwatch), tw_clear();
        quiet_until = dtick + 180;
    }
    last_me = me, memcpy(last_p, p, 12);
    CoopObj gone[COOP_OBJS_PER_PACKET], gone_w[COOP_OBJS_PER_PACKET];
    struct { uint64_t a, place, hash; uint32_t no; } gw[COOP_OBJS_PER_PACKET] = {{0}};   // (of gone[]: watched once it is told, not when an area goes)
    uint32_t wkey[COOP_OBJS_PER_PACKET];   // (of gone_w[]: its world key, for dnote_told)
    CoopObj gone_d[DNOTE_N];   // (the ones whose death was seen here, apart: a crowded scan tells these alone, and eight
    int nd = 0;                // others ahead of them in gone[] must not crowd them out; as many as the notes)
    struct { uint64_t a, place, hash; uint32_t no; } gwd[DNOTE_N];
    uint8_t ds_snap[sizeof dsent];   // (the told-already marks before this scan's: a crowded scan puts them back)
    int ds_snap_n = dsent_n;
    memcpy(ds_snap, dsent, sizeof dsent);
    int ng = 0, nw = 0, going = 0;
    uint64_t scan_ns = plat_now_ns();
    dnote_judge(scan_ns);
    for (int i = 0; i < 512; i++) {   // the ones noted before: still there?
        if (!dwatch[i].actor) continue;
        int32_t st = 0;
        char nm[48];
        int read = coop_rd(dwatch[i].actor + COOP_ACTOR_STATE, &st, 4);
        int same = read && dwatch[i].gen == coop_actor_id(dwatch[i].actor) && !strcmp(coop_actor_name(dwatch[i].actor, nm, sizeof nm), dwatch[i].name);
        if (same && COOP_STATE_LIVE(st)) continue;
        if (same && st >= 7 && st <= 11) {
            going++;
            int died = dnote_died(dwatch[i].actor, dwatch[i].gen, scan_ns, DNOTE_GOING | (dtick < quiet_until ? DNOTE_QUIET : 0));
            int ours = 0;
            if (!dwatch[i].worn && !coop_obj_made_here(dwatch[i].actor) && coop_fuse_mine(dwatch[i].actor)) fuse_tell(i);   // (this Link's Fuse ends it: told as fused, not as destroyed)
            ours |= coop_dkilled_has(dwatch[i].actor);
            for (int k = 0; k < 32; k++) ours |= dsent[k].key == dwatch[i].key && dtick - dsent[k].at < 120;
            if (!ours) dsent[dsent_n % 32].key = dwatch[i].key, dsent[dsent_n % 32].at = dtick, dsent_n++;
            int went = dwatch[i].worn ? coop_enemy_worn_went(dwatch[i].wa, dwatch[i].wrt, dwatch[i].ws, dwatch[i].actor) : -1;
            if (!ours && went == 0) ours = 1, worn_with_enemy++;   // (with its enemy's death or removal: not a worn object's destroy, nor a placed one's)
            // (told only when its enemy is alive and that slot still links it as it goes (went 1) [the lead's review of
            // 42a81b2f]. Out of its slot first (went 2: a drop, or the game unlinking it before its state reached 7, which
            // the read did not settle: the slot is an actor link set by main+0x1b0614, resolved by main+0x1afbe4 to none
            // from state 7) it is told as a loose object, as before, and counted, so a play log shows how many those were)
            if (!ours && went == 2) {
                worn_unlinked++;
                static int said;
                if (said++ < 40) rt_log("coop: worn: %s went out of slot %u of enemy %016llx (its link cleared first): told as a loose object (worn objects gone unlinked: %u)", dwatch[i].name, dwatch[i].ws, (unsigned long long)dwatch[i].wa, worn_unlinked);
                dwatch[i].worn = 0;
            }
            if (!ours && dwatch[i].worn && nw < COOP_OBJS_PER_PACKET) {   // (worn: by its enemy and slot; id 1 + slot, 0x100 made at
                wkey[nw] = dwatch[i].key;                                  // run time, the enemy's identity in q's first 8 bytes)
                CoopObj *o = &gone_w[nw++];
                memset(o, 0, sizeof *o);
                o->id = 1u + dwatch[i].ws | (dwatch[i].wrt ? 0x100u : 0);
                memcpy(o->q, &dwatch[i].wa, 8);
                snprintf(o->name, sizeof o->name, "%s", dwatch[i].name);
                coop_rd(dwatch[i].actor + COOP_ACTOR_POS, o->pos, 12);
            } else if (!ours && dwatch[i].stand) {   // ("A tree's cut": its delete request told a cut one; this one went uncut)
                static int said_uncut;
                if (said_uncut++ < 20) rt_log("coop: tree cut: %s (key %08x) went here without having been cut: not told", dwatch[i].name, dwatch[i].key);
            } else if (!ours && !dwatch[i].worn && died && nd < DNOTE_N) {   // (kept apart too, for a crowded scan)
                CoopObj *o = &gone_d[nd];
                memset(o, 0, sizeof *o);
                o->id = COOP_OBJ_KEYED | dwatch[i].key;
                snprintf(o->name, sizeof o->name, "%s", dwatch[i].name);
                coop_rd(dwatch[i].actor + COOP_ACTOR_POS, o->pos, 12);
                gwd[nd].a = dwatch[i].actor, gwd[nd].no = coop_actor_id(dwatch[i].actor), gwd[nd].place = coop_rd_ptr(dwatch[i].actor + 0x370), gwd[nd].hash = coop_actor_hash(dwatch[i].actor);
                nd++;
            }
            if (!ours && !dwatch[i].worn && !dwatch[i].stand && ng < COOP_OBJS_PER_PACKET && !dnote_unloaded(dwatch[i].actor, dwatch[i].gen)) {   // (a noted death whose accepted delete was an unload's: not told)
                CoopObj *o = &gone[ng++];
                memset(o, 0, sizeof *o);
                o->id = COOP_OBJ_KEYED | dwatch[i].key;
                snprintf(o->name, sizeof o->name, "%s", dwatch[i].name);
                coop_rd(dwatch[i].actor + COOP_ACTOR_POS, o->pos, 12);
                uint64_t ph = coop_actor_hash(dwatch[i].actor);
                gw[ng - 1].a = dwatch[i].actor, gw[ng - 1].no = coop_actor_id(dwatch[i].actor), gw[ng - 1].place = coop_rd_ptr(dwatch[i].actor + 0x370), gw[ng - 1].hash = ph;
                if (!strncmp(dwatch[i].name, "FldObj_KorokTarget", 18)) {
                    uint32_t n = ++n_target_told;
                    if (n <= 20 || n % 50 == 0) rt_log("coop: korok target: %s key %08x broke here: told (Korok targets told: %u)", dwatch[i].name, dwatch[i].key, n);
                }
            }
        }
        dwatch[i].actor = 0;
    }
    {   // ("A placed object this game's enemy breaks", "A tree felled anywhere")
        // the ring: a standing one into twatch with its blow's time; one going already (state 7..11) with a blow under
        // 10 s old is a break by it, told below with the far ones
        uint64_t now_ns = plat_now_ns();
        struct { uint64_t a, ns; } sa[TW_STRUCK_N];
        int nsa;
        plat_mutex_lock(&tw_struck_lk);
        nsa = tw_struck_n, memcpy(sa, tw_struck_in, sizeof sa), tw_struck_n = 0;
        plat_mutex_unlock(&tw_struck_lk);
        CoopObj dg[TW_STRUCK_N];
        int ndg = 0, ndg_unl = 0;
        for (int i = 0; i < nsa; i++) {
            char nm[48];
            Slot *cs;
            int ck;
            int32_t st = 0;
            uint32_t key;
            uint64_t x = sa[i].a;
            if (!coop_rd(x + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 11 || !coop_actor_name(x, nm, sizeof nm)[0] || !coop_obj_breakable(nm) || tree_whole(nm) ||
                coop_ent_is(x) || prop_skip(nm) || deny_name(nm) || copy_of(x, &cs, &ck) || coop_is_resident(x) || coop_dkilled_has(x) || !(key = coop_actor_world_key(x)))
                continue;
            atomic_fetch_add(&n_tw_struck, 1);
            if (st <= 6) { twatch_note(x, nm, key, dtick, sa[i].ns); continue; }
            if (now_ns - sa[i].ns > 10000000000ull) { atomic_fetch_add(&n_tw_struck_late, 1); continue; }
            if (dnote_unloaded(x, coop_actor_id(x))) { ndg_unl++; continue; }   // (struck, then unloaded: no break; still counted as going for far_quiet)
            int ours = 0;
            for (int k = 0; k < 32; k++) ours |= dsent[k].key == (key & ~COOP_OBJ_KEYED) && dtick - dsent[k].at < 120;
            if (ours) continue;
            CoopObj *o = &dg[ndg++];
            memset(o, 0, sizeof *o);
            o->id = COOP_OBJ_KEYED | (key & ~COOP_OBJ_KEYED);
            snprintf(o->name, sizeof o->name, "%s", nm);
            coop_rd(x + COOP_ACTOR_POS, o->pos, 12);
            for (int j = 0; j < 512; j++) if (dwatch[j].actor == x) dwatch[j].actor = 0;   // (told here: not again by dwatch)
        }
        int fi[TWATCH_N > 64 ? 64 : TWATCH_N], nf = 0, nfgo = 0;
        for (int i = 0; i < TWATCH_N; i++) {
            if (twatch[i].actor <= TW_DEAD) continue;
            int32_t st = 0;
            char nm[48];
            int same = coop_rd(twatch[i].actor + COOP_ACTOR_STATE, &st, 4) && twatch[i].gen == coop_actor_id(twatch[i].actor) && !strcmp(coop_actor_name(twatch[i].actor, nm, sizeof nm), twatch[i].name);
            if (same && COOP_STATE_LIVE(st)) continue;
            if (same && st >= 7 && st <= 11) {
                nfgo++;
                int ours = 0;
                ours |= coop_dkilled_has(twatch[i].actor);
                for (int k = 0; k < 32; k++) ours |= dsent[k].key == twatch[i].key && dtick - dsent[k].at < 120;
                if (!ours && nf < 64) { fi[nf++] = i; continue; }   // (cleared below)
            }
            tw_del(i);
        }
        // An area going away: more than 4 far ones going in one scan, the struck ones going at the drain among them, or
        // dwatch's own signs (more than 4 near ones going, or the quiet after a warp or a load). None is told then.
        int far_quiet = nfgo + ndg + ndg_unl > 4 || going > 4 || dtick < quiet_until;
        if (far_quiet) atomic_fetch_add(&n_tw_streamed, (uint32_t)(nf + ndg));
        for (int j = 0; j < ndg && !far_quiet; j++) {
            if (ng >= COOP_OBJS_PER_PACKET) break;
            gone[ng++] = dg[j];
            atomic_fetch_add(&n_tw_struck_at_once, 1);
            struck_told(&dg[j], p);
        }
        for (int j = 0; j < nf; j++) {
            int i = fi[j];
            if (twatch[i].struck_ns) {   // (a placed breakable this game's enemy struck: a break when it goes within 10 s of the blow)
                if (far_quiet) { tw_del(i); continue; }
                if (now_ns - twatch[i].struck_ns > 10000000000ull) { atomic_fetch_add(&n_tw_struck_late, 1); tw_del(i); continue; }
                if (dnote_unloaded(twatch[i].actor, twatch[i].gen)) { tw_del(i); continue; }   // (struck, then unloaded: no break)
                int dup = 0;   // (struck again before it went: the strike ring above may have put it in already; Codex's review)
                for (int g = 0; g < ng && !dup; g++) dup = gone[g].id == (COOP_OBJ_KEYED | twatch[i].key);
                if (!dup && ng < COOP_OBJS_PER_PACKET) {
                    CoopObj *o = &gone[ng++];
                    memset(o, 0, sizeof *o);
                    o->id = COOP_OBJ_KEYED | twatch[i].key;
                    snprintf(o->name, sizeof o->name, "%s", twatch[i].name);
                    coop_rd(twatch[i].actor + COOP_ACTOR_POS, o->pos, 12);
                    struck_told(o, p);
                }
                tw_del(i);
                continue;
            }
            tw_del(i);
        }
    }
    {
        static uint64_t o[256], ha[256];
        static uint8_t rt[256], sl[256];
        static uint64_t prev[256], prev_ha[256];
        static uint8_t prev_sl[256];
        static int prev_n;
        worn_now_n = coop_enemy_worn_list(o, ha, rt, sl, 256);
        for (int k = 0; k < prev_n; k++) {   // (worn at the last scan, in no slot now and still there: dropped, disarmed or picked up)
            int still = 0;
            for (int j = 0; j < worn_now_n && !still; j++) still = o[j] == prev[k];
            char pn[48];
            if (still || !coop_actor_live(prev[k])) continue;
            worn_left++;
            static int said;
            if (said++ < 40)
                rt_log("coop: worn: %s left slot %u of enemy %016llx alive (a drop, a disarm or a pick-up): not told as gone (worn objects left alive: %u; gone with their enemy: %u)",
                       coop_actor_name(prev[k], pn, sizeof pn), prev_sl[k], (unsigned long long)prev_ha[k], worn_left, worn_with_enemy);
        }
        prev_n = worn_now_n;
        memcpy(prev, o, sizeof(uint64_t) * (size_t)worn_now_n), memcpy(prev_ha, ha, sizeof(uint64_t) * (size_t)worn_now_n), memcpy(prev_sl, sl, (size_t)worn_now_n);
        for (int k = 0; k < worn_now_n; k++) worn_now[k].obj = o[k], worn_now[k].ha = ha[k], worn_now[k].rt = rt[k], worn_now[k].slot = sl[k];
    }
    coop_actors_recent(dwatch_fn, p);   // (the shared look: coop_world.c)
    for (int i = 0; i < 512; i++) if (dwatch[i].actor && dtick - dwatch[i].seen > 60) dwatch[i].actor = 0;   // out of reach
    {
        uint64_t now_ns = plat_now_ns();
        for (int i = 0; i < TWATCH_N; i++)   // (a tree unloaded, or within 20 m now: dwatch's; a struck one 10 s after its last blow)
            if (twatch[i].actor > TW_DEAD && (twatch[i].struck_ns ? now_ns - twatch[i].struck_ns > 10000000000ull : dtick - twatch[i].seen > 60)) tw_del(i);
    }
    if (dtick < quiet_until) { CoopObj drop[COOP_OBJS_PER_PACKET]; while (coop_enemy_wp_gone(drop, COOP_OBJS_PER_PACKET)) {} return; }   // (an area going away: its weak points sent nothing)
    if (going > 4) {   // more at once: an area going away, not a blast; but what died here broke here ("A placed thing's death seen here")
        CoopObj drop[COOP_OBJS_PER_PACKET];
        while (coop_enemy_wp_gone(drop, COOP_OBJS_PER_PACKET)) {}
        // (the far and struck ones were not added in such a scan: far_quiet, so the only marks this scan made are the
        // watch's own for what goes. They are taken back, ring and cursor, so a later notice of what is not sent, a drop's,
        // is not held back, and the marks of earlier sends stay; then the ones sent are marked)
        memcpy(dsent, ds_snap, sizeof dsent), dsent_n = ds_snap_n;
        for (int j0 = 0; j0 < nd; j0 += COOP_OBJS_PER_PACKET) {
            int m = nd - j0 < COOP_OBJS_PER_PACKET ? nd - j0 : COOP_OBJS_PER_PACKET;
            uint8_t pkd[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
            uint16_t h[2] = {(uint16_t)m, COOP_OBJS_DESTROY};
            memcpy(pkd, h, 4), memcpy(pkd + 4, gone_d + j0, m * sizeof(CoopObj));
            coop_net_objs_send(pkd, 4 + m * (int)sizeof(CoopObj));
            for (int j = j0; j < j0 + m; j++) {
                const CoopObj *o = &gone_d[j];
                dsent[dsent_n % 32].key = o->id & ~COOP_OBJ_KEYED, dsent[dsent_n % 32].at = dtick, dsent_n++;
                glog_add(o, 1, 0), atomic_fetch_add(&n_gl_own, 1);
                if (gwd[j].hash) gone_watch(gwd[j].a, gwd[j].no, gwd[j].place, gwd[j].hash, o->name, o->pos, "gone here", 0);
                dnote_told(o->id);
                uint32_t n = atomic_fetch_add(&n_dnote_crowd, 1) + 1;
                if (n <= 40 || n % 50 == 0) rt_log("coop: %s (key %08x) went with %d others in one scan, but its death was seen here: the others are told (%u so far)", o->name, o->id & ~COOP_OBJ_KEYED, going - 1, n);
            }
        }
        return;
    }
    {   // (an enemy's weak point broken here: coop_enemy_rel.c "A weak point's break, carried", kind 6)
        CoopObj wg[COOP_OBJS_PER_PACKET];
        int nwg = coop_enemy_wp_gone(wg, COOP_OBJS_PER_PACKET);
        if (nwg) {
            uint8_t pk6[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
            uint16_t h[2] = {(uint16_t)nwg, COOP_OBJS_WEAKPOINT};
            memcpy(pk6, h, 4), memcpy(pk6 + 4, wg, nwg * sizeof(CoopObj));
            coop_net_objs_send(pk6, 4 + nwg * (int)sizeof(CoopObj));
        }
    }
    if (!ng && !nw) return;
    uint8_t pk[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
    if (ng) {
        uint16_t h[2] = {(uint16_t)ng, COOP_OBJS_DESTROY};
        memcpy(pk, h, 4), memcpy(pk + 4, gone, ng * sizeof(CoopObj));
        coop_net_objs_send(pk, 4 + ng * (int)sizeof(CoopObj));
        for (int i = 0; i < ng; i++) {   // ("The session's destroys": logged as done here, a cut with its pieces)
            if (gone[i].flags & COOP_OBJ_CUTPIECE) glog_piece(&gone[i]);
            else glog_add(&gone[i], 1, 0), atomic_fetch_add(&n_gl_own, 1);
            if (gw[i].hash) gone_watch(gw[i].a, gw[i].no, gw[i].place, gw[i].hash, gone[i].name, gone[i].pos, "gone here", 0);
            dnote_told(gone[i].id);
        }
        for (int i = 0; i < ng; i++) rt_log("coop: %s (key %08x) was destroyed here; the others are told", gone[i].name, gone[i].id & ~COOP_OBJ_KEYED);
    }
    if (nw) {
        uint16_t h[2] = {(uint16_t)nw, COOP_OBJS_WORN};
        memcpy(pk, h, 4), memcpy(pk + 4, gone_w, nw * sizeof(CoopObj));
        coop_net_objs_send(pk, 4 + nw * (int)sizeof(CoopObj));
        for (int i = 0; i < nw; i++) {
            dnote_told(wkey[i]);
            uint64_t ha;
            memcpy(&ha, gone_w[i].q, 8);
            worn_sent++;
            rt_log("coop: worn: %s in slot %u of enemy %016llx%s went here in its slot, its enemy alive; the others are told by its enemy and slot (worn destroys: %u sent, %u matched here, %u not matched; left alive %u, gone with their enemy %u, gone unlinked %u)",
                   gone_w[i].name, (gone_w[i].id & 0xff) - 1, (unsigned long long)ha, gone_w[i].id & 0x100 ? " (made at run time)" : "",
                   worn_sent, worn_matched, worn_unmatched, worn_left, worn_with_enemy, worn_unlinked);
        }
    }
}
// Another game's notice of what an enemy wore, gone there: what this game's enemy of that identity holds in that slot
// goes too, as the placed objects' notice sets one off (its life taken when it has one, else deleted). A copy's own
// break reaches its owner so, and the owner's (that one or its own) reaches the copy: neither is held back.
void worn_apply(Cpu *c, const CoopObj *o, int from) {
    static CoopRate rate[COOP_MAX_PLAYERS + 1];
    uint64_t now = plat_now_ns();
    if (!coop_net_valid_id(from) || deny_name(o->name)) return;
    if (!coop_rate_take(&rate[from], now, 30)) return;
    uint64_t ha, enemy;
    memcpy(&ha, o->q, 8);
    int slot = (int)(o->id & 0xff) - 1, rt = (o->id & 0x100) != 0, here = 0;
    uint64_t a = coop_enemy_worn_held(ha, rt, slot, &enemy, &here);
    char nm[48] = "";
    float ap[3] = {0};
    if (!a || strcmp(coop_actor_name(a, nm, sizeof nm), o->name) || !coop_rd(a + COOP_ACTOR_POS, ap, 12) || !coop_players_near_sender(from, ap, 40.0f)) {
        worn_unmatched++;
        rt_log("coop: worn: player %d's %s in slot %d of enemy %016llx went: not matched here (%s; worn destroys: %u sent, %u matched here, %u not matched)", from, o->name, slot,
               (unsigned long long)ha, !enemy ? "no such enemy here" : !a ? "its slot holds nothing" : nm[0] && strcmp(nm, o->name) ? "its slot holds another" : "too far from that player",
               worn_sent, worn_matched, worn_unmatched);
        return;
    }
    int life = coop_life_of(a);
    if (life > 0) coop_set_life(a, 0);
    else coop_players_gone_delete(c, a, "worn");
    dkilled_put(a);   // (not told back)
    worn_matched++;
    rt_log("coop: worn: player %d's %s in slot %d of enemy %016llx went: this game's goes too (%s; this game %s the enemy; worn destroys: %u sent, %u matched here, %u not matched)", from,
           o->name, slot, (unsigned long long)ha, life > 0 ? "life taken" : "deleted", here ? "runs" : "shows a copy of", worn_sent, worn_matched, worn_unmatched);
}
static void fuse_tell(int i) {   // a placed or keyed object noted near this Link (dwatch): its place is where it was last seen loose
    if (fused_own_has(dwatch[i].actor, dwatch[i].name)) return;
    fused_own_note(dwatch[i].actor, dwatch[i].name);
    fuse_tell_keyed(dwatch[i].key, dwatch[i].name, dwatch[i].pos, dwatch[i].actor);
}
// A placed or keyed object noted near this Link (dwatch) that is now fused: told as this Link's fused material, from where
// it was last seen loose; 1 when one was told.
int dwatch_tell_fused(uint64_t a, const char *nm) {
    for (int i = 0; i < 512; i++) {
        if (dwatch[i].actor != a || dwatch[i].gen != coop_actor_id(a) || dwatch[i].worn || strcmp(dwatch[i].name, nm) || coop_obj_made_here(a)) continue;
        fuse_tell(i);
        dwatch[i].actor = 0;
        return 1;
    }
    return 0;
}
// What fuse_source_died noted: told by the key and place the watch saw it loose with, else by its key alone (as fuse_tick's).
// The actor may be freed already, another's memory: so by the id noted, never by what is there now.
void fuse_died_tick(void) {
    typeof(fdied[0]) d[8];
    plat_mutex_lock(&mdied_lk);
    int n = fdied_n;
    memcpy(d, fdied, sizeof d), fdied_n = 0;
    plat_mutex_unlock(&mdied_lk);
    for (int i = 0; i < n; i++) {
        float p[3] = {0};
        coop_rd(coop_player_actor() + COOP_ACTOR_POS, p, 12), p[1] -= 1000.0f;   // (a place nothing lies near)
        int told = 0, live = coop_actor_id(d[i].actor) == d[i].gen;
        told = fused_own_had(d[i].actor, d[i].gen, d[i].name);
        if (told) continue;   // (destroy_watch's fuse_tell had it)
        for (int k = 0; k < 512; k++)
            if (dwatch[k].actor == d[i].actor && dwatch[k].gen == d[i].gen && !dwatch[k].worn && !strcmp(dwatch[k].name, d[i].name)) {
                memcpy(p, dwatch[k].pos, 12), d[i].key = dwatch[k].key, dwatch[k].actor = 0;
                break;
            }
        fused_own_put(d[i].actor, d[i].gen, d[i].name);
        fuse_tell_keyed(d[i].key, d[i].name, p, live ? d[i].actor : 0);
    }
}
// Whether the thing of that key went here by this game's own doing in the last 5 s: told already (dsent), or noted near
// this Link and not standing any more, and not set off on another game's word.
static int own_gone(uint32_t key) {
    for (int i = 0; i < 32; i++) if (dsent[i].key == key && dsent[i].at && dtick - dsent[i].at < 300) return 1;
    for (int i = 0; i < 512; i++) {
        int32_t st = 0;
        if (!dwatch[i].actor || dwatch[i].key != key || coop_dkilled_has(dwatch[i].actor)) continue;
        if (dwatch[i].gen != coop_actor_id(dwatch[i].actor) || !coop_rd(dwatch[i].actor + COOP_ACTOR_STATE, &st, 4) || st > 6) return 1;
    }
    return 0;
}
static void destroy_apply(Cpu *c, const CoopObj *o, int from) {
    {   // at most 30 a second from each player (its sender sends at most 4 a scan, a scan every 10 ticks), the made
        // objects' notices among them (the lead's review: a repeated notice made bombs over and over)
        static CoopRate rate[COOP_MAX_PLAYERS + 1];
        uint64_t now = plat_now_ns();
        if (!coop_net_valid_id(from) || deny_name(o->name) || o->flags & COOP_OBJ_FUSED) return;   // (no destroy is a fuse: kind 7's)
        coop_rate_window(&rate[from], now);
        if (!(o->flags & COOP_OBJ_CUTPIECE) && rate[from].n++ >= 30) return;   // (a tree and its pieces count as one: the pieces are bound to its cut below)
    }
    if (!(o->id & COOP_OBJ_KEYED)) {   // (another player's made object killed there: its copy here set off, coop_players_death_seen)
        uint64_t bkey = (uint64_t)(uint32_t)from << 32 | o->id, now_ms = plat_now_ns() / 1000000;
        if (!isfinite(o->pos[0]) || !isfinite(o->pos[1]) || !isfinite(o->pos[2])) return;   // (a place that is no number: nothing)
        if (blown_recent(bkey, now_ms)) return;   // (set off already)
        if (copy_set_off_of(c, from, o)) return;
        // (no copy of it here: made here at its place and set off at once, when this Link is within 150 m of it; farther,
        // this game has not loaded what it would strike)
        uint64_t me = coop_player_actor();
        float mp[3];
        int near = me && coop_rd(me + COOP_ACTOR_POS, mp, 12) &&
                   coop_dist2(mp, o->pos) < 150.0f * 150.0f;
        // (only an explosive: a shield or a board that broke there is not made here to break again; in the first test run
        // a broken Weapon_Shield_035 of the other game's was made here twice)
        int bomb = strstr(o->name, "Bomb") != NULL;
        // (recorded before the blast is asked: one notice of a number makes one blast here, whatever its request does)
        if (near && bomb) blown_note(bkey, now_ms + 10000);
        int made = near && bomb && blast_make(c, o->name, o->pos, 0, 0);
        if (!bomb && near && coop_enemy_loot_thrown_word(c, o->name, o->pos)) return;
        static int said_nc;
        if (said_nc++ < 40) rt_log("coop: player %d's made %s (number %u) went off or broke there: no copy of it here, %s (at %.1f %.1f %.1f)", from, o->name, o->id,
                                   made ? "one made here to go off" : !bomb ? "no explosive: nothing made" : near ? "none could be asked" : "farther than 150 m: nothing made", o->pos[0], o->pos[1], o->pos[2]);
        return;
    }
    if (o->flags & COOP_OBJ_CUTPIECE) glog_piece(o);   // ("The session's destroys": to its tree's entry; checked below for the making only)
    if (o->flags & COOP_OBJ_CUTPIECE) {   // ("A tree's cut": a piece, made here when its tree was deleted here by the notice)
        // (only that cut tree's _Stump or _Trunk, within 4 m of its place, each once per cut: a repeated packet makes
        // nothing twice, and no other name or place is made on a peer's word)
        for (int i = 0; i < 16; i++) {
            if (!cut_ok[i].valid || cut_ok[i].key != (o->id & ~COOP_OBJ_KEYED) || obj_tick() - cut_ok[i].tick >= 120) continue;
            size_t tl = strlen(cut_ok[i].name);
            int bit = strncmp(o->name, cut_ok[i].name, tl) ? 0 : !strcmp(o->name + tl, "_Stump") ? 1 : !strcmp(o->name + tl, "_Trunk") ? 2 : 0;
            float d2 = (o->pos[0] - cut_ok[i].pos[0]) * (o->pos[0] - cut_ok[i].pos[0]) + (o->pos[1] - cut_ok[i].pos[1]) * (o->pos[1] - cut_ok[i].pos[1]) +
                       (o->pos[2] - cut_ok[i].pos[2]) * (o->pos[2] - cut_ok[i].pos[2]);
            if (!bit || (cut_ok[i].made & bit) || !(d2 <= 16.0f)) { atomic_fetch_add(&n_cut_pieces_failed, 1); return; }
            cut_ok[i].made |= (uint8_t)bit;
            cut_make(c, o);
            return;
        }
        return;
    }
    if (obj_finite(o) && coop_korok_left(o->name, o->pos, 0)) {   // (a Korok's puzzle this player is not at, or that was solved without them: coop_korok.c)
        static int said_kl;
        if (said_kl++ < 40) rt_log("coop: player %d destroyed %s (key %08x): a Korok's, this player not there: left", from, o->name, o->id & ~COOP_OBJ_KEYED);
        return;
    }
    KeyFind kf = {0};
    kf.key[0] = o->id & ~COOP_OBJ_KEYED, kf.name[0] = o->name, kf.n = 1;
    coop_actors_all(keyfind_fn, &kf);
    uint64_t a = kf.actor[0];
    if (o->flags & COOP_OBJ_CUT) {   // ("A tree's cut": its tree here by its key, or the live one of its name within 2 m)
        if (!tree_whole(o->name)) { atomic_fetch_add(&n_cut_missing, 1); return; }   // (a cut names a whole tree, nothing else)
        if (!a && isfinite(o->pos[0]) && isfinite(o->pos[1]) && isfinite(o->pos[2])) {
            TargetNear tn = {.name = o->name, .p = {o->pos[0], o->pos[1], o->pos[2]}, .best = 4.0f};
            coop_actors_all(target_near_fn, &tn);
            if ((a = tn.actor)) atomic_fetch_add(&n_cut_near, 1);
        }
        char tn2[48];
        float tp[3];
        if (!a || strcmp(coop_actor_name(a, tn2, sizeof tn2), o->name) || !coop_actor_live(a) ||
            !coop_rd(a + COOP_ACTOR_POS, tp, 12) || !coop_players_near_sender(from, tp, 40.0f)) {   // (as any placed object's destroy: its sender's Link within 40 m)
            atomic_fetch_add(&n_cut_missing, 1);
            trunk_note(o->id & ~COOP_OBJ_KEYED, from, o->life == 1);
            rt_log("coop: tree cut: player %d cut %s (key %08x): none standing here by its key or within 2 m, or its sender's Link over 40 m from it (cut here already, or not loaded): nothing made", from, o->name, o->id & ~COOP_OBJ_KEYED);
            if (obj_finite(o)) glog_add(o, 0, from), atomic_fetch_add(&n_gl_took, 1);   // ("The session's destroys": cut when it stands here)
            return;
        }
        coop_players_gone_delete(c, a, "cut");
        int ci = cut_ok_at++ % 16;
        cut_ok[ci].key = o->id & ~COOP_OBJ_KEYED, cut_ok[ci].tick = obj_tick(), cut_ok[ci].valid = 1, cut_ok[ci].made = 0;
        snprintf(cut_ok[ci].name, sizeof cut_ok[ci].name, "%s", o->name), memcpy(cut_ok[ci].pos, tp, 12);
        atomic_fetch_add(&n_cut_applied, 1);
        rt_log("coop: tree cut: player %d cut %s (key %08x): this game's deleted, its pieces made here", from, o->name, o->id & ~COOP_OBJ_KEYED);
        glog_add(o, 1, 0), atomic_fetch_add(&n_gl_took, 1);
        return;
    }
    char nm[48];
    int ktarget = !strncmp(o->name, "FldObj_KorokTarget", 18);   // (a Korok balloon or target: "E")
    // (one found by its key but already set off here, by an earlier break's nearest pick, or with no life left: the
    // nearest live one instead, so the second break does not ask a dead one's delete and leave its own alive; the
    // lead's review of e51a4e3df)
    if (a && ktarget) {
        if (coop_dkilled_has(a) || coop_life_of(a) <= 0) {
            uint32_t n = ++n_target_keydead;
            rt_log("coop: korok target: player %d's %s (key %08x) found here by its key already set off: the nearest live one sought (%u so far)",
                   from, o->name, o->id & ~COOP_OBJ_KEYED, n);
            a = 0;
        }
    }
    if (!a && ktarget && isfinite(o->pos[0]) && isfinite(o->pos[1]) && isfinite(o->pos[2])) {
        TargetNear tn = {.name = o->name, .p = {o->pos[0], o->pos[1], o->pos[2]}, .best = TARGET_NEAR_M * TARGET_NEAR_M};
        coop_actors_all(target_near_fn, &tn);
        if ((a = tn.actor)) {
            uint32_t n = ++n_target_near;
            rt_log("coop: korok target: player %d's %s (key %08x) not here by its key: the nearest of the name, %.1f m off, taken (%u so far)",
                   from, o->name, o->id & ~COOP_OBJ_KEYED, sqrtf(tn.best), n);
        }
    }
    // (never a Link's gear or a stand-in's, nor one of a name their gear has: a fused stick deleted in the other game
    // was told as destroyed, and the stand-in's held stick of that name broke here. Nor what
    // an enemy here holds or drives: in the tester's play of 2026-11-22 game 1's destroy of a Yiga vehicle's wing took
    // the life of game 2's wing glued in its own vehicle, "player 1 destroyed SpObj_LiftGeneratorWing_A_01 (key
    // 70d26726): set off here too"; its enemy's owner states what is left of it, coop_enemy_carry.c)
    float ap[3] = {0};
    // (one an enemy run here holds is applied after all: the player there broke the copy's part, and this game's gone
    // list then tells every other game: coop_enemy_carry.c "A part destroyed")
    int named = a && !strcmp(coop_actor_name(a, nm, sizeof nm), o->name);
    if (named && placed_guard(a)) {
        rt_log("coop: player %d destroyed %s (key %08x): one not to destroy here", from, o->name, o->id & ~COOP_OBJ_KEYED);
        return;
    }
    if (!named || !coop_rd(a + COOP_ACTOR_POS, ap, 12) || !coop_players_near_sender(from, ap, ktarget ? TARGET_WATCH_M + 10.0f : 40.0f)) {   // (a Korok target is told from up to TARGET_WATCH_M)
        if (!named && obj_finite(o) && coop_players_near_sender(from, o->pos, 100.0f) && coop_enemy_loot_thrown_word(c, o->name, o->pos)) return;
        rt_log("coop: player %d destroyed %s (key %08x): not here (or its sender's Link far from it)", from, o->name, o->id & ~COOP_OBJ_KEYED);
        if (obj_finite(o) && from < coop_net_id() && own_gone(o->id & ~COOP_OBJ_KEYED)) coop_enemy_loot_yield(o->name, o->pos, from);   // (broken here too, in the same moment: theirs is the drop that stays)
        if (!ktarget && obj_finite(o)) glog_add(o, 0, from), atomic_fetch_add(&n_gl_took, 1);   // ("The session's destroys": set off when it stands here; held to its sender's cap, its Link unchecked)
        return;
    }
    int life = coop_life_of(a);
    placed_set_off(c, a);
    if (!ktarget) glog_add(o, 1, 0), atomic_fetch_add(&n_gl_took, 1);
    rt_log("coop: player %d destroyed %s (key %08x): set off here too (%s)", from, o->name, o->id & ~COOP_OBJ_KEYED, life > 0 ? "life taken" : "deleted");
}
// Another player's destroy applied here, with what its set-offs name (so_from, so_tag) while it runs (objs_receive).
void destroy_apply_from(Cpu *c, const CoopObj *o, int from) {
    so_from = from, so_tag = (uint64_t)o->id << 8 ^ (o->id & COOP_OBJ_KEYED ? 0 : (uint64_t)from);
    destroy_apply(c, o, from);
    so_from = 0, so_tag = 0;
}
// (destroy_apply's guards: never a Link's gear or a stand-in's, nor one of a name their gear has, nor, with
// what an enemy here holds or drives and does not run here; see destroy_apply)
static int placed_guard(uint64_t a) {
    char nm[48];
    coop_actor_name(a, nm, sizeof nm);
    // (by name and nearness, fuse_on_held; a placed one, which no gear is, by itself)
    int held = coop_actor_placed(a) ? in_my_gear(a) || coop_standin_item(a) || fuse_busy(a) : fuse_on_held(a);
    return coop_is_resident(a) || !strncmp(nm, "Parasail", 8) || held || coop_enemy_arrow_fruit(a) ||
           (coop_enemy_holds(a) && !coop_carry_held_run_here(a));
}
static void placed_set_off(Cpu *c, uint64_t a) {   // (its life taken when it has one, so it breaks with its own effect; else deleted)
    char nm[48];
    int tree = tree_whole(coop_actor_name(a, nm, sizeof nm)), stand = tree && tree_stands(a);
    uint64_t hh = coop_enemy_hand_holder(a);
    if (!hh || coop_enemy_role(hh) != 1) setoff_put(a);   // (its drop is the other game's: "A drop once"; not for what an enemy run here holds, whose copy's drop is not made)
    if (coop_life_of(a) > 0 && !stand) {   // (its own death then marks its record, as in the game it was destroyed in)
        uint64_t ph = coop_actor_hash(a);
        float gp[3] = {0};
        if (ph && coop_rd(a + COOP_ACTOR_POS, gp, 12)) gone_watch(a, coop_actor_id(a), coop_rd_ptr(a + 0x370), ph, nm, gp, "set off", 0);
        coop_set_life(a, 0);
        if (tree) lowfell[lowfell_n % 16].a = a, lowfell[lowfell_n % 16].no = coop_actor_id(a), lowfell[lowfell_n++ % 16].tick = obj_tick();
    } else coop_players_gone_delete(c, a, "destroyed");
    dkilled_put(a);
}
// A tree whose life was taken by another game's word and which still stands a second later is deleted: the life alone has
// left one standing (build/moves-b12-Giant_Bone_Night; the tester's Hinox play). Why its component does not act on it
// is not read.
void lowfell_tick(Cpu *c) {
    for (int i = 0; i < 16; i++) {
        if (!lowfell[i].a || obj_tick() - lowfell[i].tick < 60) continue;
        uint64_t a = lowfell[i].a;
        lowfell[i].a = 0;
        if (coop_actor_id(a) != lowfell[i].no || !coop_actor_live(a)) continue;
        static uint32_t n;
        char nm[48];
        if (n++ < 20) rt_log("coop: tree cut: %s still stands a second after its life was taken by another game's word: deleted (%u so far)", coop_actor_name(a, nm, sizeof nm), n);
        coop_players_gone_delete(c, a, "left standing");
    }
}
