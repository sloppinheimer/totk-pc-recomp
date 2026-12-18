// Co-op: the objects the players make, move and destroy, and their copies in the other games (moved from
// coop_players.c; the stand-ins stay there). What the two files give each other: coop_players_int.h.

#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "coop_math.h"
#include "cfg.h"
#include "coop_sess.h"
#include "coop_chars.h"
#include "coop_ctn.h"
#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_far.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_state.h"
#include "coop_notices.h"
#include "host.h"
#include "input.h"
#include "layout.h"
#include "platform/platform.h"
#include "coop_check.h"
#include "coop_chest.h"
#include "coop_dragon.h"
#include "coop_elem.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_ride.h"
#include "coop_roll.h"
#include "coop_enemy_loot.h"
#include "coop_enemy_rel.h"
#include "coop_ent.h"
#include "coop_ent_id.h"
#include "coop_korok.h"
#include "coop_markers.h"
#include "coop_mount.h"
#include "coop_players.h"
#include "coop_objects.h"
#include "coop_destroys.h"
#include "coop_standin_fx.h"
#include "coop_blast.h"
#include "coop_spawn.h"
#include "coop_star.h"
#include "coop_story.h"
#include "coop_world.h"

#include "coop_players_int.h"
#include "coop_enemy_held.h"

typedef struct {                       // a copy here of an object another player sent (arrow_copies)
    uint32_t id;
    int state;                     // FREE, WANTED, REQUESTED or LIVE
    char name[48];
    uint8_t flags;                 // the owner's CoopObj.flags
    uint8_t blowing;               // set off here (its life taken): runs its own update to do so
    uint8_t launched;              // a beam's copy (beam_copy): 0 new, 1 its start known, 2 flying on its own
    float b0[3], bv[3];            // ... its start, and its speed
    float lpos[3], lrot[9];        // with COOP_OBJ_LOCAL: its place in the owner's bow's frame
    float pos[3], rot[9];
    _Alignas(16) uint8_t handle[0x40], link[0x40];
    uint64_t actor, ref;
    int ticks;
    int keep_until;                // (taken_tick) an object handed over to its new owner: kept while its first report comes
    uint8_t adopted;               // a copy enemy's own drop, paired with this object (adopt_for)
    int pick_wait;                 // (taken_tick) an adopted one no longer listed: kept until then for its pick-up here
    uint8_t trail;                 // an arrow's copy (arrow_trail): 0 not flown, 1 its flight started here and flying, 2 ended,
                                   // 3 flying with none started here (nothing of it to stop)
    uint64_t tfo;                  // ... with trail 1: the flight object it was started on (its actor's; none other is touched);
                                   // with trail 2, one its stop could not undo (arrow_trail)
    uint8_t tsaid;                 // ... its first loose tick logged (arrow_trail)
    int tstill;                    // ... ticks its owner's reports have shown it not moving (arrow_report_moved)
    int tgo;                       // ... its owner's reports in a row that showed it flying
    float tlast[3];                // ... its place in the report before
    int tat;                       // ... and when that report was taken (taken_tick)
    uint32_t tgot;                 // its owner's reports of it taken (ObjPeer.objs_got)
    uint8_t tnew;                  // ... how many of them arrow_trail has not looked at yet (up to 8)
    uint32_t gen;                  // its actor's own id (coop_actor_id) when it became the copy (0 not read: fuse_take_copy)
    char att_name[COOP_FUSE_NAME]; // what its owner's has fused to it, as this one was made ("A fused object lying in the world")
    int32_t life, att_life;        // ... and its owner's lives, 0 not known
    int32_t ex;                    // ... and its weapon's modifier (CoopObj.ex)
    int att_off;                   // (taken_tick) since when its owner's has something else fused to it, 0 not
    uint8_t life_set;              // bit 0: the weapon's put, bit 1: the material's
    uint8_t att;                   // its attachment state as last logged (fuse_take_copy)
    int fuse_until;                // (taken_tick) unlisted while a Fuse of it is under way here: kept until then
    int fuse_ticks;                // ticks its attachment state stood at 2 or 3 while its steps could run (copy_fuse_busy)
} ObjCopy;
#define EHOLD_N 32
typedef struct { float me[3]; int cand[32], n_cand, n_first_near; uint8_t cand_loot[32]; } PropScan;   // cand_loot: a noted drop (coop_enemy_loot.c), made past the new-objects gate
#define AFX_N 24

// The other player's stand-in is TotK Online's kind (read for behaviour only), an actor of its own, PlayerPuppet
// (tools/coop/make_puppet_pack.py: Link's model, animations, equipment user and body, no Player component, so nothing
// of its own moves it or its gear).
// A copy the game would not make (handle status 4: in a play session, four fans of player 1's left 647 m behind
// when this Link fast travelled; their area was no longer loaded here). Each failure is released (coop_handle_release)
// and the copy asked for again only after 2 s, then 4, 8 ... up to 60 s; before, it was asked for every tick (1498
// failed requests in that session, each one's record leaked, until the game could make no actor at all).
#define FAIL_N 64
// ---- A dropped weapon, once (coop_enemy_copy.c, the end of the file) ------------------------------------------------
// A weapon a copy enemy dropped by its owner's word, kept 10 s for the owner's object of it: the first wanted copy of that
// name within 3 m of it takes it as its copy instead of a make by name. One this game's Link picked up first is told to
// the owner as a pick-up of that object (take_note), so its enemy cannot pick up a second. Not paired in 10 s and in no
// hand: deleted (its owner's game had none to send).
#define ADOPT_N 16
int coop_korok_left(const char *nm, const float p[3], int made), coop_korok_piece(const char *nm, const float p[3]), coop_korok_left_of(uint64_t actor, const char *nm, const float p[3], int made);   // coop_korok.c
// ---- The other players' arrow trails (facts/player.md, "Arrows": Trail; the lead's item, 2026-11-25) ----
// A shot arrow makes its trail once, as its flight starts: the flight state object (state 2 of the arrow's bullet part,
// vtable main+0x3693970; arrow_flight_obj says where it is kept), whose start main+0x1d24498 emits "ArrowTail" (or
// "LongThrow_ArrowTail" and "LongThrow_SonicWave") on the arrow's XLink user through main+0x4f4e40 and keeps the
// handles at +0x1b0 and +0x1c0, +0x1ed set once made [read]. An arrow's copy is placed, never shot, so it made none.
// And its actor is kept 300 m under the place it is drawn at (place_copy, so it cannot be picked up), so an effect made on it would be made there, where nothing shows it
// [guess: the two flag words in which net-builder found such an emit's pool entry different from a shot arrow's,
// +0x8 0x2 against 0x402 and +0x34 0x3 against 0xf, are taken here for its being out of view; not read]. So while its
// owner's arrow flies (its owner's reports show it moving over ARROW_FLY_M a tick, and it is neither nocked, nor fused,
// nor on the Link), the copy's actor is left at its place, where a flying arrow is not picked up, and the game's own
// flight start is run once on the copy's flight object; once its reports have shown it still for ARROW_STILL ticks
// (stuck; a tick with no new report counts to nothing, arrow_report_moved), the trail is stopped by its handles
// (main+0x6e34e8, which checks each half first), its start flag cleared for the actor's next arrow, and the copy goes
// under again. Seen flying again in ARROW_GO reports in a row, the start is run again. Counted.
// Its physics body is not moved with it: place_copy still sets the body 300 m under it every tick (SetTransform on the
// body, the arrow branch), so nothing in this game is touched, pushed or set off by the copy in flight; its calc is
// frozen, so its flight update casts no hits either [read: place_copy]. Only the actor's place is its own then: a
// pick-up goes by it, so for the moment it flies a Link standing in its path could be offered it (a nocked or stuck
// one, which is how a copy was taken before, stays under).
#define ARROW_FLY_M 0.3f
#define ARROW_STILL 6   // ticks its reports showed it not moving (arrow_report_moved)
#define ARROW_GO 2      // reports in a row that showed a stopped one flying again
// LOOT_SEND_M of a Link, not 20 m: a drop exists in both games wherever it lies within the enemy sync's reach (history/PLAN.md
// "Drops in both games wherever they lie": an archer's bow let go 35 m from both Links was never sent, net-builder's
// build\net-stop). said_why: the reason it was not sent, said once.
#define LOOT_SEND_M 100.0f
// A sky drop's block (coop_roll.c "The sky drops"), and a shooting star ("The shooting stars"): made about 150 m from its Link and 600 m up, and seen falling from far, so sent within
// SKY_SEND_M (3D) of a Link from its make on, not from when it is 100 m off: made then, it would appear in the other game in
// mid-fall near the ground.
#define SKY_SEND_M 800.0f   // (STAR_SEND_M, a shooting star's alone, is at the far rule below)
// A weapon of that name a player drops from the pouch while they hold its like: a new actor, as the one for a hand is, which is
// in its slot a moment later. So one first seen new, still in nobody's gear LOOSE_TICKS on, is new here as any other thing is (1).
#define LOOSE_TICKS 45
// ---- Two games and one placed thing (a barrel, a crate, a boulder: every game has its own, its key alike). ----------------
// The game whose Link moved it states it (props[].touched) while it has it loaded and any Link is within 20 m, at rest too.
//   - Stated by two, the one in which it moves now has it: a thing one player moved and left could not be lifted or pushed by
//     the other, held at the first one's place each frame by the lower number's word. Both: the lower number at once. Neither:
//     the lower number after a second, so that a game which only kept it for its mover (below) has given it back by then.
//   - Lifted by this Link, it is put nowhere by another's word.
//   - At rest in its mover's game for 300 ticks (two and a half seconds) and here where it is there, this Link within 3 m of it and no other: it is
//     not held, so this Link can push it, and then this game states it.
//   - Its mover's game has no word of it any more and its Link is not near it, or is not heard (unloaded, loading, gone): the
//     game that still has it states it from then on, where it stands. The mover's own is made anew from the map [inferred:
//     main+0x5993d0's callers all take the placement] and is put where it was left as its Link comes back. One game at a time
//     takes it so (the lower number first, the next half a second on). For ADOPT_GIVE ticks after that its mover's word, however
//     the numbers are, is followed at once, unless this game's Link is at it: a stall of the link, or of its mover's game, is
//     over, the mover may have put it elsewhere meanwhile, and the place kept here must not win.
//   - Only a loose body (dynamic): a door or a lift one game's mechanism moved is not handed on.
#define KEY_S 120             // a second of ticks
#define ADOPT_AT 150          // ticks with no word of it
#define ADOPT_NEXT 60
#define ADOPT_GIVE (10 * KEY_S)
// ---- world objects on the network (OBJS packets, coop_net.c). In the 30-a-second state, 24 objects were already
// 1.8 KB a packet; now an object is sent when it moved (1 cm) or turned, again once a second while it rests, and
// once with an empty name when it is gone; up to 100 entries a tick, COOP_OBJS_PER_PACKET to a packet. A receiver
// forgets an object not heard of for 2.5 s (a lost "gone").
#define OBJS_REFRESH 30
#define OBJS_PER_TICK 100
enum { L_FREE, L_MINE, L_DONE, L_OTHER, L_WAIT, L_MAKE };   // taken over here; picked up or broken here since; another's; the claim waited for; being made

// Each stand-in slot's copies of its player's objects (arrow_copies), by slot: kept apart from the slot so the
// object code can move to a file of its own (MIRS(s) is slot s's row).
static ObjCopy mir_of[COOP_MAX_PLAYERS][COOP_OBJS];
#define MIRS(sp) (mir_of[slot_index(sp)])
// A stand-in slot's identity, as the object code reads it (it reads no other field of a slot).
static ObjPeer obj_peer[COOP_MAX_PLAYERS];
#define PEER(sp) (&obj_peer[slot_index(sp)])
static _Atomic uint32_t n_fuse_made_gone, n_fuse_made_att;   // (this game's made objects fused here: gone, kept as the attachment)
// World objects (a copy, this game's made one, a placed one) that are this Link's gear's attachment now: one let go of
// again is sent as this game's made object (fuse_tick).
static struct { uint64_t actor; uint32_t gen; char name[48]; } fused_own[8];   // (gen: its id, coop_actor_id)
static int fused_own_n;
// A fused material told of, by the actor, generation and name it had then (fuse_died_tick: its actor may be gone).
int fused_own_had(uint64_t a, uint32_t gen, const char *nm) {
    int told = 0;
    for (int k = 0; k < 8; k++) told |= fused_own[k].actor == a && fused_own[k].gen == gen && !strcmp(fused_own[k].name, nm);
    return told;
}
void fused_own_put(uint64_t a, uint32_t gen, const char *nm) {
    fused_own[fused_own_n % 8].actor = a, fused_own[fused_own_n % 8].gen = gen;
    snprintf(fused_own[fused_own_n++ % 8].name, sizeof fused_own[0].name, "%s", nm);
}
int fused_own_has(uint64_t a, const char *nm) {
    for (int i = 0; i < 8; i++) if (a && fused_own[i].actor == a && fused_own[i].gen == coop_actor_id(a) && !strcmp(fused_own[i].name, nm)) return 1;
    return 0;
}
static void place_copy(Cpu *c, Slot *s, int k);
static void beam_copy(Cpu *c, Slot *s, int k, float m[12]);
#define COPY_WARMUP 5   // ticks a copy runs its own update after it is made (arrow_copies)
// Where a Link's bow is drawn: its model's world matrix (model +0x1f8, 3x4 rows), which the model push puts on the
// hand bone each frame. A nocked arrow is sent and shown in this frame (COOP_OBJ_LOCAL). 1 when it has a bow.
static int bow_frame(uint64_t link, float rot[9], float pos[3]) {
    uint64_t bow = link ? coop_eq_item(coop_eq_of_actor(link), 1) : 0;
    uint64_t model = bow ? coop_rd_ptr(coop_rd_ptr(coop_actor_comps(bow) + 0x8) + 0x28) : 0;
    float w[12];
    if (!model || !coop_rd(model + 0x1f8, w, sizeof w)) return 0;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) rot[i * 3 + j] = w[i * 4 + j];
        pos[i] = w[i * 4 + 3];
    }
    return 1;
}
// Picking up another player's item. A frozen copy could not be picked up
// (pickup_b_3rd.txt: three A presses beside a copied apple at rest, nothing). An item's copy (Item_, Weapon_) runs its
// own update instead; when it goes away here (state 7..11, or its actor is something else now: picked up), this game
// tells the owner (an OBJS packet with header word 1: the entries' ids, each with its owner's player id in flags),
// which deletes its own, and does not make the copy again while the owner still reports it (5 s).
// A bundle of arrows lying in the world to be picked up (Obj_ArrowBundle_A_01, _A_02: what a Bokoblin, a Lynel or an iron
// crate drops), not a shot arrow. "Arrow" in a name kept every such bundle out of the object mirror with the shot arrows,
// so an enemy's bundle lay in its owner's game alone (the tester's play of 2026-12-18). It is sent as an object as any
// drop; the name tests that mean a shot arrow (its sending by report_arrows, a copy held 300 m under, its placement and
// wake, take-over) go by shot_arrow. Its copy is an item's (pickable): never frozen, so it can be picked up.
// (arrow_trail still tests "Arrow": a bundle's copy falling over ARROW_FLY_M a look could be given a trail, not seen.)
static int arrow_bundle(const char *nm) { return !strncmp(nm, "Obj_ArrowBundle", 15); }
static int shot_arrow(const char *nm) { return strstr(nm, "Arrow") && !arrow_bundle(nm); }
static int pickable(const char *nm) { return !strncmp(nm, "Item_", 5) || !strncmp(nm, "Weapon_", 7) || arrow_bundle(nm); }
// What a player puts down out of the pouch and would pick up again [read: the actors with a PouchContentParam]: pickable's, and
// the fruits and seeds named otherwise. None of them goes off by lying there: a bomb flower goes off by a blow or fire, or at
// what it is thrown against, and one that has been is no longer alive.
static int put_item(const char *nm) {
    static const char *const other[] = {"BombFruit", "FireFruit", "IceFruit", "WaterFruit", "ElectricalFruit", "LightFruit", "ConfusionFruit", "SmokeFruit",
                                        "LightBall_Small", "LightBall_Large", "BoarMeat", "FldObj_Pinecone_A_01"};
    for (size_t i = 0; i < sizeof other / sizeof *other; i++) if (!strcmp(nm, other[i])) return 1;
    return pickable(nm);
}
// cap: a hand-over's entry is kept while reported, up to this (0 a pick-up's). first, told: when a pick-up's notice was
// first and last sent; it goes again each second while the owner still lists the object, for 30 s (take_again): the
// OBJS packets are not on the reliable channel, and one lost notice left the item in both games.
static struct { int owner; uint32_t id; int until, cap, first, told; } taken[32];
static int taken_tick;
static int was_taken(int owner, uint32_t id) {
    for (int i = 0; i < 32; i++) if (taken[i].id == id && taken[i].owner == owner && taken[i].until > taken_tick) return 1;
    return 0;
}
static void take_send(int owner, uint32_t id) {
    CoopObj o = {.id = id, .flags = (uint8_t)owner};
    snprintf(o.name, sizeof o.name, "taken");
    uint8_t pk[4 + sizeof o];
    uint16_t h[2] = {1, COOP_OBJS_TAKEN};
    memcpy(pk, h, 4), memcpy(pk + 4, &o, sizeof o);
    coop_net_objs_send(pk, sizeof pk);
}
static void take_note(int owner, uint32_t id) {
    int f = 0;
    for (int i = 0; i < 32; i++) if (taken[i].until < taken[f].until) f = i;
    taken[f].owner = owner, taken[f].id = id, taken[f].until = taken_tick + 300, taken[f].cap = 0;
    taken[f].first = taken[f].told = taken_tick;
    take_send(owner, id);
}
static _Atomic uint32_t n_take_again;
static void take_again(int owner, uint32_t id) {   // (the owner still lists an object whose pick-up it was told)
    for (int t = 0; t < 32; t++) {
        if (taken[t].owner != owner || taken[t].id != id || taken[t].until <= taken_tick || taken[t].cap) continue;
        if (taken_tick - taken[t].first > 1800 || taken_tick - taken[t].told < 60) continue;
        taken[t].told = taken_tick;
        if (taken[t].until < taken_tick + 120) taken[t].until = taken_tick + 120;
        take_send(owner, id);
        uint32_t n = atomic_fetch_add(&n_take_again, 1) + 1;
        if (n <= 20 || n % 100 == 0) rt_log("coop: player %d still lists object %u, taken here: told again (%u so far)", owner, id, n);
    }
}
// ("A dropped weapon, once") An object of the owner's whose copy here a copy enemy picked up, as the owner's enemy did:
// not made again while that copy is still in an enemy's hand here, though its owner lists it. The owner lists its
// weapon in its enemy's hand as well, so in build/survey-droppick4 game A let go of 15 such copies and its next listing
// made each of them again by name (Weapon_Sword_103, 106, 108 and 109 lying beside the copies holding their own). Not
// told to the owner, whose own enemy holds it there too. Once the copy enemy lets go of it again (its owner's next
// drop, which keeps the object's number), the entry ends and the object is wanted again, to be paired with that drop
// (adopt_for).
static _Atomic uint32_t n_pick_wait_hand, n_pick_wait_out, n_pick_wait_link;   // (an adopted drop's wait for its pick-up here: arrow_copies)
static struct { int owner; uint32_t id, gen; uint64_t actor; char name[48]; } ehold[EHOLD_N];
static void ehold_note(int owner, uint32_t id, uint64_t actor, const char *name) {
    int f = -1;
    for (int i = 0; i < EHOLD_N && f < 0; i++) if (ehold[i].actor && ehold[i].owner == owner && ehold[i].id == id) f = i;
    for (int i = 0; i < EHOLD_N && f < 0; i++) if (!ehold[i].actor) f = i;
    if (f < 0) f = (int)(id % EHOLD_N);
    ehold[f].owner = owner, ehold[f].id = id, ehold[f].actor = actor, ehold[f].gen = coop_actor_id(actor);
    snprintf(ehold[f].name, sizeof ehold[f].name, "%s", name);
}
static int ehold_skip(int owner, uint32_t id) {
    for (int i = 0; i < EHOLD_N; i++) {
        if (!ehold[i].actor || ehold[i].owner != owner || ehold[i].id != id) continue;
        if (coop_actor_named(ehold[i].actor, ehold[i].name) && ehold[i].gen == coop_actor_id(ehold[i].actor) && coop_enemy_hand_holder(ehold[i].actor)) return 1;
        ehold[i].actor = 0;
    }
    return 0;
}
static void place_copy(Cpu *c, Slot *s, int k);
// ---- An object handed over by a grab (plan 44.2 item 3). An object belongs to one game, which sends it; the others
// show a copy, put at the owner's place every tick (place_copy), and a move of a copy here was undone and never told
// (plan 43, note 10). So when this game's Link holds the copy of another game's object, this game takes it: the actor
// becomes this game's own made object under a new number of this game's and is sent from then on; its mirror slot is
// freed without deleting it; the object is not made again while its old owner still reports it (the taken list, 10 s);
// and the old owner is told (an OBJS packet with header word 2: the old number, the old owner's id in flags, the new
// number in the first word of pos), which makes its own actor the copy of the new number (obj_handover_apply).
static int obj_take_over(Slot *s, int k);   // (below, with the objects this game sends) runs none of its own update: put on its body bone by it, it was back on
static struct { int net_id; uint32_t id; int fails; uint64_t retry_ms; } fails_tab[FAIL_N];
static int fail_find(int net_id, uint32_t id, int make) {
    int free = -1;
    uint64_t now = plat_now_ns() / 1000000;
    for (int i = 0; i < FAIL_N; i++) {
        if (fails_tab[i].fails && fails_tab[i].net_id == net_id && fails_tab[i].id == id) return i;
        if (free < 0 && (!fails_tab[i].fails || now > fails_tab[i].retry_ms + 300000)) free = i;   // (old ones reused)
    }
    if (!make || free < 0) return -1;
    fails_tab[free].net_id = net_id, fails_tab[free].id = id, fails_tab[free].fails = 0, fails_tab[free].retry_ms = 0;
    return free;
}
static void copy_failed(const Slot *s, int k) {
    int i = fail_find(slot_net_id(s), MIRS(s)[k].id, 1);
    if (i < 0) return;
    int n = ++fails_tab[i].fails;
    uint64_t wait = n >= 6 ? 60000 : 2000ull << (n - 1);
    fails_tab[i].retry_ms = plat_now_ns() / 1000000 + wait;
    if (n <= 3 || n % 10 == 0)
        rt_log("coop: slot %d: the copy of object %u (%s) could not be made (%d times): asked for again in %llu s", slot_index(s),
               MIRS(s)[k].id, MIRS(s)[k].name, n, (unsigned long long)(wait / 1000));
}
static int copy_wait(const Slot *s, int k) {   // 1: a copy that failed is not asked for yet
    int i = fail_find(slot_net_id(s), MIRS(s)[k].id, 0);
    return i >= 0 && plat_now_ns() / 1000000 < fails_tab[i].retry_ms;
}

// Autobuild. The game labels each device it makes for an autobuild with the string "ImaginaryAutoBuildedActor" at
// actor +0x18 (where other actors carry their own name) and sets actor +0x668 bit 0x10000000, both when it creates
// it (main+0x6898dc); its code tests the label by name (main+0x9e6af0, main+0x1b37958; the AI query
// QuerySpecialPowerIsImaginaryAutoBuildedActor). The label stays once the build is confirmed: devices made from
// Zonaite keep it, and the game draws them green.
// The preview, before the build is confirmed: the see-through devices; copied, it showed solid in the other game
//. A memory diff over a build found what confirming does
// to every device at once: actor +0x440 gains bit 0x10 and +0x5d0 (a position, NaN until then) is filled in.
int is_preview(uint64_t a) {
    uint32_t f440 = 0, p = 0;
    if (!coop_actor_imaginary(a) || !coop_rd(a + 0x440, &f440, 4) || !coop_rd(a + 0x5d0, &p, 4)) return 0;
    return !(f440 & 0x10) && p == 0x7fc00000;
}
// ---- arrows. A bow's arrow is an actor (NormalArrow...): made at the bow when it is drawn
// (1.4 m from Link), held there, and on release it flies (21 m in 0.12 s) and sticks where it hits (an arrow
// log, bow_shoot_3rd.txt). Each game reports the arrows that were first seen within 3 m of its own Link, up to
// COOP_OBJS, with position and rotation, in its state, and a fused arrow's material with them; the other games show a
// copy of each: made with the same name, then after COPY_WARMUP ticks its own update is off and it is put where the
// owner's is every tick (place_copy), so it does not fly, hit or get picked up here. A copy goes when its arrow is no
// longer reported.
// shot: has left the bow; enemy: shot by an enemy this game runs (sent as it flies, in the world)
static struct { uint64_t actor; uint32_t id, gen; int mine, seen, fused_to, shot, gone, enemy; char name[48]; } my_arrows[32];   // (gen: the actor's own id, coop_actor_id)
int my_arrow_is(uint64_t a) { for (int i = 0; i < 32; i++) if (my_arrows[i].actor == a && my_arrows[i].gen == coop_actor_id(a)) return 1; return 0; }   // (one of this Link's arrows)
// (coop_enemy_hitfx.c) 1 when that user is one of this Link's own arrows' ([[comps+0x80]+0x20], as a Hit's source names it)
int coop_link_arrow_user(uint64_t user) {
    for (int i = 0; user && i < 32; i++) {
        uint64_t a = my_arrows[i].actor, k = a && my_arrows[i].mine ? coop_actor_comps(a) : 0, u = k ? coop_rd_ptr(k + 0x80) : 0;
        if (u && coop_rd_ptr(u + 0x20) == user) return 1;
    }
    return 0;
}
static struct { uint64_t actor; int seen; } near_actors[64];   // other actors within 3 m of this Link, last tick seen
static uint32_t next_arrow_id = 1;
static int arrow_tick;
// Last tick ZR (npad bit 9) was held here. A bow is drawn with ZR: the first arrow is made on the press, and the next
// one goes on the bow 46 ticks after the release (bow_shoot_3rd.txt, 2026-11-05). An arrow made more than 3 s after
// ZR is not this Link's: each game made two arrows 0.45 m from each Link at load, and one with no other Link in yet
// took them as its own.
static int zr_tick = -1000;
// The fused materials set off here (arrow_copies), for 10 s: owner net id << 32 | number, and until when (ms). (Not
// for good: a game started again numbers its objects from 1 again.)
static struct { uint64_t key, until_ms; } blown[16];
static int blown_n;
int blown_recent(uint64_t key, uint64_t now_ms) { for (int i = 0; i < 16; i++) if (blown[i].key == key && now_ms < blown[i].until_ms) return 1; return 0; }
void blown_note(uint64_t key, uint64_t until_ms) { blown[blown_n % 16].key = key, blown[blown_n++ % 16].until_ms = until_ms; }
static int copies_live[COOP_MAX_PLAYERS];   // per slot, its copies in state 3 (arrow_copies): copy_of runs for every actor
// A copy's actor is still the one made: alive (state 2..6) and of the copy's name. The game can free a copy's actor
// (a paraglider's went away by itself) and give its memory to another; one not checked was still placed, woken and
// deleted (code review, 2026-11-06).
static int fix_kind(const char *nm);    // ("Objects fixed to an enemy", below)
// At most 32 copies asked for per player and second: another game could list 256 new objects again and again, and
// each is a create request of this game's actor manager.
static int create_budget(const Slot *s) {
    static CoopRate rate[COOP_MAX_PLAYERS];
    int i = slot_index(s);
    uint64_t now = plat_now_ns();
    return coop_rate_take(&rate[i], now, 32);
}
// A world object from the network with a usable place and rotation: finite, within 100 km of the map's middle (a
// local place within 100 m of its frame), a rotation of length near 1 (senders normalise it, coop_quat_unit_of_rot).
static int obj_sane(const CoopObj *o) {
    float lim = o->flags & (COOP_OBJ_LOCAL | COOP_OBJ_ONLINK) ? 100.0f : 1e5f, l2 = 0;
    for (int i = 0; i < 3; i++) if (!isfinite(o->pos[i]) || fabsf(o->pos[i]) > lim) return 0;
    for (int i = 0; i < 4; i++) { if (!isfinite(o->q[i])) return 0; l2 += o->q[i] * o->q[i]; }
    return l2 > 0.5f && l2 < 1.5f;
}
// (its id too: set with every actor a mirror slot is given; a same-named actor in a gone copy's memory is no copy)
static int copy_alive(const Slot *s, int k) { return coop_actor_named(MIRS(s)[k].actor, MIRS(s)[k].name) && coop_actor_id(MIRS(s)[k].actor) == MIRS(s)[k].gen; }
// A stand-in placed after its model phase (coop_players_phase): its copies carried on its Link (an arrow nocked, a
// fused material) put where they are on it.
void copies_place_on(Cpu *c, Slot *ps) {
    for (int k = 0; k < COOP_OBJS; k++)
        if (MIRS(ps)[k].state == LIVE && MIRS(ps)[k].ticks >= COPY_WARMUP && (MIRS(ps)[k].flags & (COOP_OBJ_LOCAL | COOP_OBJ_ONLINK))) {
            static int said_pc;
            if (said_pc++ < 20) rt_log("coop: stand-in: slot %d: copy %s placed on it after its model phase", slot_index(ps), MIRS(ps)[k].name);
            place_copy(c, ps, k);
        }
}
// A slot taken anew (slot_new): no object of its player is known yet, and none of its copies.
void copies_slot_new(Slot *s) { memset(PEER(s)->objs_want, 0, sizeof PEER(s)->objs_want), memset(MIRS(s), 0, sizeof MIRS(s)); }
// The live copy here of object id of slot o's player, 0 none.
uint64_t copy_actor_of(Slot *o, uint32_t id) {
    for (int k = 0; k < COOP_OBJS; k++) if (MIRS(o)[k].state == LIVE && MIRS(o)[k].id == id && copy_alive(o, k)) return MIRS(o)[k].actor;
    return 0;
}
int fuse_busy(uint64_t a) {   // a is being fused, or is an attachment: nothing of ours moves it
    int st = coop_att_state(a);
    return st == 2 || st == 3 || (st == 4 && coop_att_on_item(a));
}
// A copy is left alone while it is being fused, 5 s at most. The steps of states 2 and 3 settle in a tick (main+0x4756c4:
// refused main+0xb299bc, or asked main+0x1b22a7c, which writes 0 or 3; main+0x4756e4: main+0x4fd1bc, or main+0xb299bc, which
// writes 0, and 6 for a let-go); but they run in the item's own calc alone, and state 3 waits while the weapon's link does
// not resolve (main+0x475c58) [read]. Past the cap it is driven as any copy again, until its state changes.
static int copy_fuse_busy(const Slot *s, int k) {
    return fuse_busy(MIRS(s)[k].actor) && (MIRS(s)[k].fuse_ticks < 300 || coop_att_state(MIRS(s)[k].actor) == 4);
}
// A weapon's modifier, as a create is given it and its equipment component keeps it: K = [comps+0x208], K+0x4f8 the type
// and K+0x4fc the value, put there by its create step main+0xaaa240 from the instance parameters Equipment_ExEffectType
// and _ExEffectValue (by their murmur3), and read there by the pick-up (main+0x209ce1c) [read]. In a listing: the type in
// the top byte, the value in the rest; 0 none.
static int32_t weapon_ex(uint64_t a) {
    uint64_t k = coop_rd_ptr(coop_actor_comps(a) + 0x208);
    int32_t t = 0, v = 0;
    if (!k || !coop_rd(k + 0x4f8, &t, 4) || !coop_rd(k + 0x4fc, &v, 4) || t < 1 || t > 127 || v < 0 || v > 0xffffff) return 0;
    return t << 24 | v;
}
// A weapon of another player's made here: with its fused material, its durability and its modifier, as the pouch makes
// one (main+0x20af624: Life_InitLife; the two above; Life_AddMaxLife when the type is 3 or 4 and the value over 0) [read].
static int weapon_create(Cpu *c, const char *name, const char *att, const float pos[3], const float rot[9], uint8_t *handle, int32_t life, int32_t ex) {
    static _Alignas(16) struct { uint32_t cap, pad0; uint64_t entries; uint32_t count, pad1; FuseParam e[32]; } l;
    static char val[COOP_FUSE_NAME];
    memset(&l, 0, sizeof l);
    for (int i = 0; i < 32; i++) l.e[i].cap = (int32_t)sizeof l.e[i].name, l.e[i].name_p = (uint64_t)(uintptr_t)l.e[i].name;
    snprintf(val, sizeof val, "%s", att);
    l.cap = 32, l.entries = (uint64_t)(uintptr_t)l.e;
    if (att[0]) {
        l.e[0].type = 1, l.e[0].value = (uint64_t)(uintptr_t)val, l.count = 1;
        snprintf(l.e[0].name, sizeof l.e[0].name, "Equipment_Attachment");
    }
    int32_t ty = ex >> 24 & 0x7f, v = ex & 0xffffff;
    const struct { const char *name; int32_t v; int on; } p[4] = {
        {"Life_InitLife", life, life > 0}, {"Equipment_ExEffectType", ty, ty > 0}, {"Equipment_ExEffectValue", v, ty > 0}, {"Life_AddMaxLife", v, (ty == 3 || ty == 4) && v > 0}};
    for (int i = 0; i < 4; i++) {
        if (!p[i].on) continue;
        FuseParam *e = &l.e[l.count++];
        e->type = 2, e->value = (uint32_t)p[i].v;   // (2: an int, its value at +0x98: main+0x186f0e8, main+0xaf2b90)
        snprintf(e->name, sizeof e->name, "%s", p[i].name);
    }
    return coop_request_create_params(c, name, pos, rot, handle, l.count ? (uint64_t)(uintptr_t)&l : 0);
}
static void drop_gone_put(uint32_t n);          // ("What a leaving player's enemies dropped", below)
#define ORPHAN_N 16
static int left_take(Cpu *c, Slot *s, int k);   // ("What a leaving player's enemies dropped", below)
static int left_hold(const Slot *s, const CoopObj *o);
static int left_unloaded(const Slot *s, uint32_t n);
static int copy_unloaded(uint64_t a, uint32_t gen);   // ("A drop whose owner goes away", below)
static int away_drop(uint32_t id);
static void away_listed(int e, const CoopObj *o);
static int away_list(CoopObj *out, int n, int max);
static float near2_net(const float *q);
static struct { uint64_t actor; uint32_t gen; int until; } orphans[ORPHAN_N];   // materials whose item this code deleted
static void orphan_note(uint64_t a) {
    if (!a) return;
    int f = 0;
    for (int i = 0; i < ORPHAN_N; i++) if (!orphans[i].actor) { f = i; break; } else if (orphans[i].until < orphans[f].until) f = i;
    orphans[f].actor = a, orphans[f].gen = coop_actor_id(a), orphans[f].until = taken_tick + 180;
}
static void copy_delete(Cpu *c, Slot *s, int k) {   // a live copy, and what is fused to it
    uint64_t at = strncmp(MIRS(s)[k].name, "Weapon_", 7) ? 0 : coop_gear_attachment(MIRS(s)[k].actor);   // (a copy enemy's own drop has its own)
    coop_players_gone_delete(c, MIRS(s)[k].actor, "copy");   // (made here: the far unload; an adopted drop can be a placed weapon)
    orphan_note(at);
}
static void copy_lives(Slot *s, int k) {   // (a copy just made: its owner's lives, as soon as they are there to put)
    if (strncmp(MIRS(s)[k].name, "Weapon_", 7) || MIRS(s)[k].life_set == 3 || MIRS(s)[k].ticks > 300) return;
    if (!MIRS(s)[k].att_name[0]) MIRS(s)[k].life_set |= 2;
    if (!(MIRS(s)[k].life_set & 1)) {
        int have = coop_life_of(MIRS(s)[k].actor);
        if (!MIRS(s)[k].life || have >= 0) MIRS(s)[k].life_set |= 1;
        if (have > 0 && MIRS(s)[k].life > 0 && MIRS(s)[k].life < have) coop_set_life(MIRS(s)[k].actor, MIRS(s)[k].life);
    }
    uint64_t at = coop_gear_attachment(MIRS(s)[k].actor);
    if (at && !(MIRS(s)[k].life_set & 2)) {
        int have = coop_life_of(at);
        MIRS(s)[k].life_set |= 2;
        if (have > 0 && MIRS(s)[k].att_life > 0 && MIRS(s)[k].att_life < have) coop_set_life(at, MIRS(s)[k].att_life);
        char nm[48];
        static int said;
        if (said++ < 40) rt_log("coop: fuse: slot %d: the copy of object %u (%s) has %s fused to it, as its owner's", slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name, coop_actor_name(at, nm, sizeof nm));
    }
}
static _Atomic uint32_t n_fuse_copy;
// A copy of another player's object that this Link has fused: its owner is told, as a pick-up, and the actor is no copy
// any more (not placed, not deleted, not sent). Before, place_copy went on putting it, its body and its model at its
// owner's place each tick: the Fuse had gone through, the weapon looked as before and the attachment lay on the ground
// with no prompt (the tester's play of 2026-11-29). Asked first of every copy on each path that places or deletes one.
static int fuse_take_copy(Slot *s, int k) {
    uint64_t a = MIRS(s)[k].actor;
    char nm[48];
    if (MIRS(s)[k].state != LIVE || !a || (MIRS(s)[k].gen && coop_actor_id(a) != MIRS(s)[k].gen) || strcmp(coop_actor_name(a, nm, sizeof nm), MIRS(s)[k].name)) return 0;
    int st = coop_att_state(a);
    if (st != MIRS(s)[k].att) {
        static int said;
        if (said++ < 60) rt_log("coop: fuse: the copy of player %d's object %u (%s): its attachment state %d -> %d", slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].name, MIRS(s)[k].att, st);
        MIRS(s)[k].att = (uint8_t)st, MIRS(s)[k].fuse_ticks = 0;
    }
    if (!st || !coop_fuse_mine(a)) return 0;
    take_note(slot_net_id(s), MIRS(s)[k].id);
    fused_own_note(a, MIRS(s)[k].name);
    uint32_t n = atomic_fetch_add(&n_fuse_copy, 1) + 1;
    rt_log("coop: fuse: player %d's object %u (%s) is fused to this Link's gear here: its owner is told, as a pick-up, and it is no copy any more (%u so far)",
           slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].name, n);
    MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
    return 1;
}
static struct { uint64_t actor; char name[48]; uint32_t tick, gen; } adopt[ADOPT_N];   // tick: the session frame it was dropped
void coop_obj_adoptable(uint64_t a) {
    if (!a) return;
    int f = 0;
    for (int i = 0; i < ADOPT_N; i++) {
        if (adopt[i].actor == a) { f = i; break; }
        if (!adopt[i].actor || adopt[i].tick < adopt[f].tick) f = i;
    }
    adopt[f].actor = a, adopt[f].gen = coop_actor_id(a), adopt[f].tick = coop_sess_frame_no(), coop_actor_name(a, adopt[f].name, sizeof adopt[f].name);
}
int in_my_gear(uint64_t a) {
    uint64_t me = coop_player_actor(), eq = me ? coop_eq_of_actor(me) : 0;
    for (int row = 0; eq && row < 24; row++) if (coop_gear_row_actor(eq, row) == a) return 1;
    return 0;
}
// 1: the wanted copy k is this game's own dropped one (adopted, or taken by this Link first: told to the owner)
static int adopt_for(Slot *s, int k) {
    for (int i = 0; i < ADOPT_N; i++) {
        uint64_t a = adopt[i].actor;
        float p[3];
        if (!a || strcmp(adopt[i].name, MIRS(s)[k].name)) continue;
        if (!coop_actor_named(a, adopt[i].name) || adopt[i].gen != coop_actor_id(a) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) { adopt[i].actor = 0; continue; }
        float dx = p[0] - MIRS(s)[k].pos[0], dy = p[1] - MIRS(s)[k].pos[1], dz = p[2] - MIRS(s)[k].pos[2];
        if (dx * dx + dy * dy + dz * dz > 9.f) continue;
        adopt[i].actor = 0;
        if (in_my_gear(a) || coop_fuse_mine(a)) {
            rt_log("coop: slot %d: object %u (%s) is the copy's own drop this Link picked up (or fused) first: the owner is told, nothing made", slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name);
            take_note(slot_net_id(s), MIRS(s)[k].id);
            MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
            coop_enemy_drop_count(2);
            return 1;
        }
        MIRS(s)[k].actor = a, MIRS(s)[k].gen = coop_actor_id(a), MIRS(s)[k].state = LIVE, MIRS(s)[k].ticks = 0, MIRS(s)[k].adopted = 1, MIRS(s)[k].pick_wait = 0, MIRS(s)[k].att = 0, MIRS(s)[k].fuse_ticks = 0, MIRS(s)[k].fuse_until = 0;
        rt_log("coop: slot %d: object %u (%s) is the copy's own drop here, %.1f m off: taken as its copy, none made", slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name, sqrtf(dx * dx + dy * dy + dz * dz));
        coop_enemy_drop_count(1);
        return 1;
    }
    return 0;
}
static void adopt_sweep(Cpu *c) {   // (once a frame) drops never paired, 10 s on and in no hand: deleted
    static uint32_t last;
    uint32_t fr = coop_sess_frame_no();
    if (fr == last) return;
    last = fr;
    for (int i = 0; i < ADOPT_N; i++) {
        uint64_t a = adopt[i].actor;
        if (!a || fr - adopt[i].tick < 600) continue;
        adopt[i].actor = 0;
        if (!coop_actor_named(a, adopt[i].name) || adopt[i].gen != coop_actor_id(a) || coop_enemy_hand_holder(a) || in_my_gear(a) || fuse_busy(a)) continue;
        coop_deleted_here(a);
        coop_players_gone_delete(c, a, "drop");   // (a weapon off a rack is placed: its owner's game has it elsewhere)
        rt_log("coop: a copy's own dropped %s was never paired with its owner's object in 10 s: deleted", adopt[i].name);
        coop_enemy_drop_count(5);
    }
}
// A player's copies when it goes: those made deleted, and the create requests still on their way released (wiped
// with the table, they kept the actor manager's request records, which run out; code review, 2026-11-17).
void mir_release_all(Cpu *c, Slot *s) {
    for (int k = 0; k < COOP_OBJS; k++) {
        if (fuse_take_copy(s, k)) continue;   // (this Link's, on its weapon: not deleted with its owner's copies)
        if (left_take(c, s, k)) continue;     // (a drop: it stays)
        if (MIRS(s)[k].state == LIVE && copy_alive(s, k)) copy_delete(c, s, k);
        else if (MIRS(s)[k].state == REQUESTED) coop_handle_release(c, MIRS(s)[k].handle);
    }
    memset(MIRS(s), 0, sizeof MIRS(s)), copies_live[slot_index(s)] = 0, PEER(s)->world = 0;
}
int copy_of(uint64_t actor, Slot **out_s, int *out_k) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS && actor && copies_live[i]; k++)
            if (mir_of[i][k].state == LIVE && mir_of[i][k].actor == actor && mir_of[i][k].gen == coop_actor_id(actor)) { *out_s = slot_at(i), *out_k = k; return 1; }
    return 0;
}
// (record, TOTK_COOP_DEBUG=1) Why an Item_ or Obj_ actor near a nocked arrow of this Link, seen while ZR is held, was or
// was not taken as that arrow's fused material by arrow_track_fn's near-actor test, which this mirrors read-only (it
// takes nothing). In the first camp play a Farosh horn was never caught as fused and went out as a made object
// instead; which condition failed was not in the log (research players/P2 section 1). One line per actor, 60 in all.
// How near a nocked arrow a new actor must first be seen to be its fused material: an arrow's material sits at its
// AttachTransOffsetArrow from the arrow, at most 1.529 m among the 211 of the camp save's pouch (the dragons' parts,
// Item_Enemy_211 to 214; the next is 1.478 m). At 1.5 m the step 4a run missed a Farosh horn seen 1.53 m off and took the
// revival fairy instead.
#define FUSE_REACH2 (1.75f * 1.75f)
// What a stand-in's weapon, bow or shield has fused to it: by the item's own link, and by the material's. A material
// made with a stand-in's bow is an actor of this game that moves with that bow: with both Links on one spot it was new
// within FUSE_REACH2 of this Link's nocked arrow, and went out as that arrow's second BombFruit (four times in the play of
// 2026-11-30, each just after the owner's bow was told as fused and its stand-in's was made again; none went off).
static int standin_material(uint64_t a) {
    if (coop_fuse_standin_dev(a)) return 1;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        uint64_t eq = slot_actor(slot_at(i)) ? coop_eq_of_actor(slot_actor(slot_at(i))) : 0;
        if (!eq || !coop_eq_points_to(eq, slot_actor(slot_at(i)))) continue;   // (its own, never this Link's)
        for (int k = 0; k < 3; k++) if (coop_gear_attachment(coop_eq_item(eq, k)) == a) return 1;
    }
    return 0;
}
static void fuse_capture_diag(uint64_t a, const char *nm, const float p[3], float d2) {
    if (!coop_debug() || zr_tick != arrow_tick || (strncmp(nm, "Item_", 5) && strncmp(nm, "Obj_", 4))) return;
    float na2 = 1e18f;   // the nearest nocked arrow of this Link with no material yet
    for (int i = 0; i < 32; i++) {
        float r[3];
        if (my_arrows[i].actor && my_arrows[i].mine && !my_arrows[i].shot && my_arrows[i].fused_to == 0 && coop_rd(my_arrows[i].actor + COOP_ACTOR_POS, r, 12)) {
            float e = coop_dist2(p, r);
            if (e < na2) na2 = e;
        }
    }
    if (na2 > 9) return;   // (no such arrow within 3 m: not a candidate at all)
    int seen_before = 0;
    for (int i = 0; i < 64; i++) seen_before |= near_actors[i].actor == a && arrow_tick - near_actors[i].seen <= 30;
    static const char *const whys[] = {"beyond 3 m of this Link", "not new: already seen within 3 m of this Link",
                                       "more than 90 ticks after ZR", "in the first 30 ticks",
                                       "no nocked arrow without a material within 1.75 m", "of a name no game copies, or a stand-in's fused material", "taken"};
    int wi = d2 >= 9 ? 0 : seen_before ? 1 : arrow_tick - zr_tick > 90 ? 2 : arrow_tick < 30 ? 3 : na2 >= FUSE_REACH2 ? 4 : deny_name(nm) || standin_material(a) ? 5 : 6;
    // (once per actor and reason: an actor first seen beyond 3 m and then within it gives both lines; the low bits of
    // an actor's address are 0, so the reason goes there)
    static uint64_t said_a[32];
    static int said_n;
    uint64_t sk = a | (uint64_t)wi;
    for (int i = 0; i < 32; i++) if (said_a[i] == sk) return;
    if (said_n >= 60) return;
    said_a[said_n++ % 32] = sk;
    const char *why = whys[wi];
    rt_log("coop: arrow: fuse capture: %s (%llx), %.2f m from this Link, %.2f m from the nearest nocked arrow: %s",
           nm, (unsigned long long)a, sqrtf(d2), sqrtf(na2), why);
}
static int shot_effect_name(const char *nm);   // (below, with the shot effects)
static void arrow_track_fn(uint64_t a, void *arg) {
    char nm[48];
    coop_actor_name(a, nm, sizeof nm);
    Slot *cs;
    int ck;
    if (copy_of(a, &cs, &ck) || arrow_bundle(nm)) return;   // not one of the copies made here, nor a bundle lying there (report_props sends it)
    for (int i = 0; i < 32; i++)
        if (my_arrows[i].actor == a) {
            if (my_arrows[i].gen != coop_actor_id(a)) { my_arrows[i].actor = 0; continue; }   // (another actor in a gone one's memory)
            my_arrows[i].seen = arrow_tick;
            return;
        }
    float p[3], q[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(*(uint64_t *)arg + COOP_ACTOR_POS, q, 12)) return;
    float d2 = coop_dist2(p, q), dco = 1e18f;
    if (!strstr(nm, "Arrow")) {
        // A fused arrow's material is an actor of its own: on choosing BombFruit while drawing, a BombFruit was made
        // 1.0 m from the arrow, moved with it, and was gone once the arrow hit (bow_fuse_3rd.txt, 2026-11-05). An
        // actor first seen within FUSE_REACH2 of an arrow of this Link, while ZR is in use, is sent with the arrows. The
        // actors near this Link are kept, so one that was already there (the Link's own gear) is not taken.
        fuse_capture_diag(a, nm, p, d2);
        if (d2 >= 9) return;
        int free = -1;
        for (int i = 0; i < 64; i++) {
            // (a stale entry is not this actor: a new BombFruit got the address of one that had gone 2 s before and
            // was not taken for the next arrow's material, bow_fuse_3rd.txt)
            if (near_actors[i].actor == a && arrow_tick - near_actors[i].seen <= 30) { near_actors[i].seen = arrow_tick; return; }
            if (free < 0 && (!near_actors[i].actor || arrow_tick - near_actors[i].seen > 30)) free = i;
        }
        if (free >= 0) near_actors[free].actor = a, near_actors[free].seen = arrow_tick;
        if (arrow_tick - zr_tick > 90 || arrow_tick < 30 || !strcmp(nm, "Player") || !strncmp(nm, "Armor_", 6) ||
            !strncmp(nm, "Weapon_", 7) || !strncmp(nm, "Accessory_", 10) || !strncmp(nm, "PlayerRaul", 10) ||
            // (a scene's, a character's or an enemy's actor is never a material, as for the shield: the
            // fairy that revives a Link, Dm_Npc_RevivalFairy, was taken for an arrow's in the step 4a run, 2026-11-18)
            !strncmp(nm, "Dm_", 3) || !strncmp(nm, "Npc_", 4) || !strncmp(nm, "Enemy_", 6) ||
            // (nor a fused material's own field or the element system's product (shot_effect_name, below): a Farosh
            // horn's ExpandItemEnemyElectricField and ExpandFruitElectricWaterField, which woke by the next nocked
            // arrow, were taken for its material in the step 4a run, 2026-11-18)
            // (nor a name every receiver refuses (arrow_copies): PlayerCamera, EventCamera and CameraXLinkControl, coming
            // near a Link that had an arrow nocked, were sent as its arrow's materials to the end of the
            // record, 2026-11-30. Not prop_skip: its fused_name is this Link's own bow's material, the very thing looked for,
            // and its prop_skip_fixed has the dragons' back items, which can be on an arrow.)
            shot_effect_name(nm) || deny_name(nm) || standin_material(a)) return;
        int by = 0;
        for (int i = 0; i < 32 && !by; i++) {
            float r[3];
            if (my_arrows[i].actor && my_arrows[i].mine && my_arrows[i].fused_to == 0 && coop_rd(my_arrows[i].actor + COOP_ACTOR_POS, r, 12))
                by = coop_dist2(p, r) < FUSE_REACH2 ? (int)my_arrows[i].id : 0;
        }
        if (!by) return;
        for (int i = 0; i < 32; i++)
            if (!my_arrows[i].actor) {
                my_arrows[i].actor = a, my_arrows[i].gen = coop_actor_id(a), my_arrows[i].mine = 1, my_arrows[i].seen = arrow_tick, my_arrows[i].fused_to = by, my_arrows[i].shot = 0, my_arrows[i].gone = 0;
                my_arrows[i].id = next_arrow_id++;
                snprintf(my_arrows[i].name, sizeof my_arrows[i].name, "%s", nm);
                rt_log("coop: my arrow %d is fused with %s (%u, %llx)", by, nm, my_arrows[i].id, (unsigned long long)a);
                return;
            }
        return;
    }
    // Mine only when nearer this Link than any co-op Link: with both standing together, each game took the other
    // proxy's quiver arrows and the other's copies as its own, and the two fed each other (2026-11-05). A co-op Link
    // counts before it is LIVE too.
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        if (slot_actor(slot_at(i)) && coop_rd(slot_actor(slot_at(i)) + COOP_ACTOR_POS, r, 12)) {
            float e = coop_dist2(p, r);
            if (e < dco) dco = e;
        }
    }
    for (int i = 0; i < 32; i++)
        if (!my_arrows[i].actor) {
            my_arrows[i].actor = a, my_arrows[i].gen = coop_actor_id(a), my_arrows[i].mine = arrow_tick - zr_tick <= 90 && d2 < 9 && d2 < dco, my_arrows[i].seen = arrow_tick;
            my_arrows[i].fused_to = 0, my_arrows[i].shot = 0, my_arrows[i].gone = 0, my_arrows[i].enemy = 0;
            // (An enemy's arrow is not this mirror's: the enemy sync makes a copy's shot from its owner's shoot request,
            // coop_enemy_shot.c.)
            my_arrows[i].id = my_arrows[i].mine ? next_arrow_id++ : 0;
            snprintf(my_arrows[i].name, sizeof my_arrows[i].name, "%s", nm);
            if (my_arrows[i].mine) rt_log("coop: my arrow %u is %s (%llx)", my_arrows[i].id, nm, (unsigned long long)a);
            return;
        }
}
int report_arrows(Cpu *c, uint64_t me, CoopObj *out) {
    arrow_tick++;
    if (players_buttons() >> 9 & 1) zr_tick = arrow_tick;
    coop_actors_live(arrow_track_fn, &me);
    int n = 0;
    memset(out, 0, sizeof(CoopObj) * COOP_OBJS);
    // Whether the bow is in hand: an arrow near this Link is sent only while it is. After the bow was put away the
    // nocked arrow's copy stayed at the proxy's hand for a while: the arrow is still
    // there in this game for a moment.
    // (only on this Link's own EquipmentUser, and not while the game is paused: during a save load coop_eq_of_actor gave a
    // co-op Link's half-built one and main+0x3e322c on it crashed, load_3rd.txt; unknown counts as in hand)
    uint64_t eq = coop_eq_of_actor(me);
    int bow_out = 1;
    if (eq && !players_paused() && coop_eq_points_to(eq, me) && coop_gear_in_hand(c, eq, 3) == 0) bow_out = 0;
    float mp[3] = {0};
    coop_rd(me + COOP_ACTOR_POS, mp, 12);
    for (int i = 0; i < 32; i++) {
        if (!my_arrows[i].actor) continue;
        if (arrow_tick - my_arrows[i].seen > 30) { my_arrows[i].actor = 0; continue; }   // gone (not updated for 1 s)
        if (my_arrows[i].seen != arrow_tick) continue;
        char anm[48];   // another actor in its memory (below)
        if (strcmp(coop_actor_name(my_arrows[i].actor, anm, sizeof anm), my_arrows[i].name)) { my_arrows[i].actor = 0; continue; }
        // Going away (state 7..11: a fused material set off where its arrow hit): not sent, so the other games hear of
        // it at once (it stays in the live list about 0.5 s more, and the copy's blast came 1 s late, an impact
        // log, bow_fuse_3rd.txt). It is kept, no longer this Link's, so it is not taken again as new while it is
        // still listed; once alive again, its memory holds another actor of the same name (the game reuses a
        // BombFruit's for the next one), and the entry is forgotten so that one is taken as new. A name changed (above)
        // is another actor too. Kept as this Link's, a fused BombFruit's number was sent again after its blast, as a
        // new BombFruit 5 m off and then as the PouchPlayer at 0 0 0, and the other game set off a second blast there;
        // kept for good, the entry took every later BombFruit and the next bomb arrows were not sent (a play session,
        // 2026-11-06).
        int alive = coop_actor_live(my_arrows[i].actor);
        if (!alive) { my_arrows[i].gone = 1, my_arrows[i].mine = 0; continue; }
        if (my_arrows[i].gone) { my_arrows[i].actor = 0; continue; }
        // (taken before its stand-in's item had its link to it: let go of. near_actors has it, so it is not new again)
        if (my_arrows[i].mine && my_arrows[i].fused_to && standin_material(my_arrows[i].actor)) {
            rt_log("coop: my arrow %d's %s (%u) is what a stand-in's item has fused: not sent any more", my_arrows[i].fused_to, my_arrows[i].name, my_arrows[i].id);
            my_arrows[i].actor = 0;
            continue;
        }
        if (!my_arrows[i].mine || n >= COOP_OBJS) continue;
        CoopObj *o = &out[n];
        float r[9];
        if (!coop_rd(my_arrows[i].actor + COOP_ACTOR_POS, o->pos, 12) || !coop_rd(my_arrows[i].actor + COOP_ACTOR_ROT, r, 36)) continue;
        if (my_arrows[i].enemy) {   // an enemy's: in the world, whatever this Link's bow does
            o->id = my_arrows[i].id;
            coop_actor_name(my_arrows[i].actor, o->name, sizeof o->name);
            coop_quat_unit_of_rot(r, o->q);
            n++;
            continue;
        }
        // Nocked: within 1.5 m of the bow and never farther since it was made. Once farther it is shot for good: a
        // shot arrow lying near its owner was taken for a nocked one, sent on the bow, and followed the owner about
        // on the other screen.
        float br[9], bp[3];
        int on_bow = bow_frame(me, br, bp) && (o->pos[0] - bp[0]) * (o->pos[0] - bp[0]) + (o->pos[1] - bp[1]) * (o->pos[1] - bp[1]) +
                                                  (o->pos[2] - bp[2]) * (o->pos[2] - bp[2]) < 1.5f * 1.5f;
        if (!on_bow && bow_out) my_arrows[i].shot = 1;   // (made at the ZR press, it can come before the bow is in hand)
        if (my_arrows[i].fused_to)   // a fused material (about 1 m from its arrow) is nocked or shot as its arrow is
            for (int j = 0; j < 32; j++)
                if (my_arrows[j].actor && my_arrows[j].id == (uint32_t)my_arrows[i].fused_to) my_arrows[i].shot = my_arrows[j].shot;
        int nocked = !my_arrows[i].shot;
        if (!bow_out && nocked) continue;   // put away
        o->id = my_arrows[i].id;
        coop_actor_name(my_arrows[i].actor, o->name, sizeof o->name);
        if (my_arrows[i].fused_to) o->flags |= COOP_OBJ_FUSED;   // shown and kept out of reach as its arrow is
        // Within 2.5 m of this Link (nocked): sent in the frame of its bow's model, so the other games put it on the
        // proxy's bow as they show it. Sent as a world place, with this Link's own place in another packet, it shook
        // 0.3 m about the proxy's bow as the owner walked (bow_walk_3rd.txt); in the Link's frame it still trailed the
        // bow a little, which comes with the proxy's pose.
        float lp[3], lr[9], mp[3];
        if (nocked && coop_rd(me + COOP_ACTOR_POS, mp, 12) && bow_frame(me, lr, lp)) {
            float d[3] = {o->pos[0] - lp[0], o->pos[1] - lp[1], o->pos[2] - lp[2]};
            {
                float rl[9];
                for (int j = 0; j < 3; j++) o->pos[j] = lr[0 * 3 + j] * d[0] + lr[1 * 3 + j] * d[1] + lr[2 * 3 + j] * d[2];
                for (int a = 0; a < 3; a++)
                    for (int b = 0; b < 3; b++) rl[a * 3 + b] = lr[0 * 3 + a] * r[0 * 3 + b] + lr[1 * 3 + a] * r[1 * 3 + b] + lr[2 * 3 + a] * r[2 * 3 + b];
                memcpy(r, rl, sizeof rl);
                o->flags |= COOP_OBJ_LOCAL;
            }
        }
        coop_quat_unit_of_rot(r, o->q);
        n++;
    }
    return n;
}
// The arrow (its number, as "my arrow N is fused with" gives it) that actor a is the fused material of, of this Link's
// arrows; 0 none. coop_life.c logs how such a material ends here (coop_life_hook, the fused material's end).
int coop_my_arrow_fuse(uint64_t a, char *name, size_t n) {
    for (int i = 0; a && i < 32; i++)
        if (my_arrows[i].actor == a && my_arrows[i].gen == coop_actor_id(a) && my_arrows[i].mine && my_arrows[i].fused_to) { snprintf(name, n, "%s", my_arrows[i].name); return my_arrows[i].fused_to; }
    return 0;
}
static int key_missing(uint32_t id);
// A copy set off where its owner's went off: a fused arrow material where its arrow hit (arrow_copies), a made object
// its owner's game killed (destroy_apply's made-object part). Its life taken, or the death of kind 16 when it has no life component (a
// Farosh horn: arrow_copies says why), at the place its owner's was last stated; then left to go off (arrow_copies'
// "going off" branch lets it go after 3 s).
// A made object whose owner's death was stored as Burned, Frozen or Electrified (9, 10, 11: the notice's ex,
// coop_destroys.c mdied_stored_kind) is asked that death instead: taken by its life it dies of LifeDepleted here, which
// for a white Chuchu jelly that fire killed is its burst into an ice field, where its owner's dropped a red jelly and
// made none (the tour of 2026-12-18). Those three alone: RequestDeath rewrites none of them (main+0x1b4c45c touches 15
// and 16, and every kind only under D+0x2c bits 5 and 9 [read]), and its drop stays its owner's as before (setoff_put).
static int copy_death_kind(const CoopObj *o) {   // (another game's word: a kind of the three, else 0)
    int k = o && (o->ex & ~0xff) == 0x100 ? o->ex & 0xff : 0;
    return k >= 9 && k <= 11 ? k : 0;
}
static void copy_set_off(Cpu *c, Slot *s, int k, const char *what, int kind) {
    MIRS(s)[k].blowing = 1, MIRS(s)[k].ticks = COPY_WARMUP;   // ticks: from now on, how long it has been going off
    blown_note((uint64_t)slot_net_id(s) << 32 | MIRS(s)[k].id, plat_now_ns() / 1000000 + 10000);
    // back where it is shown first: its place and body were kept 300 m under it (place_copy), and it goes off there
    uint64_t a = MIRS(s)[k].actor;
    _Alignas(16) float mb[12];
    for (int r = 0; r < 3; r++) {
        for (int j = 0; j < 3; j++) mb[r * 4 + j] = MIRS(s)[k].rot[r * 3 + j];
        mb[r * 4 + 3] = MIRS(s)[k].pos[r];
    }
    memcpy((void *)(uintptr_t)(a + COOP_ACTOR_POS), MIRS(s)[k].pos, 12);
    uint64_t body = coop_main_body(a);
    if (body) coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_TRANSFORM, body, (uint64_t)(uintptr_t)mb, 0, 0);
    int life = coop_life_of(MIRS(s)[k].actor);
    setoff_put(a);   // (what its death drops is its owner's to leave: coop_enemy_loot.c "A drop once")
    // (a death the game refuses here, 0 back, is taken by the life as before)
    if (kind && !(coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DEATH, a, (uint64_t)kind, 0, 0) & 1)) kind = 0;
    if (!kind) coop_end_life(c, MIRS(s)[k].actor, life);   // (no life: the owner's death, above)
    static int said;
    if (said++ < 40) rt_log("coop: slot %d: %.2f s: %s %s (%u) went off in its owner's game: set off here (%s %d%s, at %.2f %.2f %.2f; wall %llu ms)",
                            slot_index(s), frame_step_world_us() / 1e6, what, MIRS(s)[k].name, MIRS(s)[k].id, kind ? "its owner's death kind" : "life", kind ? kind : life,
                            !kind && life < 0 ? ": no life component, so given the death request, kind 16" : "", MIRS(s)[k].pos[0],
                            MIRS(s)[k].pos[1], MIRS(s)[k].pos[2], (unsigned long long)(plat_now_ns() / 1000000));
}
// Player from's made object o went off there: its copy here, if this game has one, set off at o's place. 1 when it has
// one (set off now, or going already), 0 when there is none.
int copy_set_off_of(Cpu *c, int from, const CoopObj *o) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = slot_at(i);
        if (slot_state(s) != LIVE || slot_net_id(s) != from) continue;
        for (int k = 0; k < COOP_OBJS; k++) {
            if (MIRS(s)[k].id != o->id || !MIRS(s)[k].actor) continue;
            if (MIRS(s)[k].blowing || !copy_alive(s, k)) return 1;
            memcpy(MIRS(s)[k].pos, o->pos, 12);
            copy_set_off(c, s, k, "the made", !strcmp(MIRS(s)[k].name, o->name) ? copy_death_kind(o) : 0);   // (the kind only for the thing it names)
            return 1;
        }
    }
    return 0;
}
void arrow_copies(Cpu *c, Slot *s) {
    adopt_sweep(c);   // ("A dropped weapon, once")
    for (int k = 0; k < COOP_OBJS; k++) {   // copies whose arrow is gone
        if (!MIRS(s)[k].state) continue;
        if (fuse_take_copy(s, k)) continue;   // (fused to this Link's gear: its owner is told, whether it still lists it or not)
        if (MIRS(s)[k].state == LIVE && (MIRS(s)[k].att == 2 || MIRS(s)[k].att == 3) && MIRS(s)[k].fuse_ticks < 300) {
            uint32_t mk = 0;   // (not while its steps are stopped, as in a pause: the actor's masks main+0x420dbc passes to them)
            if (coop_rd(MIRS(s)[k].actor + 0x3fc, &mk, 4) && !(mk & 0xc4) && ++MIRS(s)[k].fuse_ticks == 300)
                rt_log("coop: fuse: the copy of player %d's object %u (%s) stands at attachment state %d for 5 s: driven again", slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].name, MIRS(s)[k].att);
        }
        int still = 0;
        for (int j = 0; j < COOP_OBJS && !still; j++) still = PEER(s)->objs_want[j].id == MIRS(s)[k].id && !((MIRS(s)[k].id & COOP_OBJ_KEYED) && !key_missing(MIRS(s)[k].id));   // (a keyed one's copy goes as its own one is here)
        if (still) { MIRS(s)[k].pick_wait = 0, MIRS(s)[k].fuse_until = 0; continue; }   // (listed again, as after its owner's next drop: a later wait starts anew)
        if (MIRS(s)[k].state == LIVE && copy_alive(s, k)) {   // (a Fuse of it under way: settled in a tick or two, kept 2 s at most)
            int fst = coop_att_state(MIRS(s)[k].actor);
            if ((fst == 2 || fst == 3) && !MIRS(s)[k].fuse_until) MIRS(s)[k].fuse_until = taken_tick + 120;
            if ((fst == 2 || fst == 3) && taken_tick < MIRS(s)[k].fuse_until) continue;
        }
        if (MIRS(s)[k].state == LIVE && MIRS(s)[k].keep_until > taken_tick) continue;   // (handed over here: obj_handover_apply)
        // A copy that is a part of a build (coop_ctn.c took it in where it stood) is the build's while it is one: not
        // deleted when its owner stops sending it as a plain object.
        if (MIRS(s)[k].state == LIVE && (coop_ctn_part(MIRS(s)[k].actor) || coop_ent_is(MIRS(s)[k].actor))) continue;
        // A thing that became an entity in its owner's game (it was glued) stops being listed a moment before its
        // statement arrives, and the entity sync then takes this copy over (coop_obj_entity). So a copy of something
        // that can be glued is kept a second after its owner stops listing it. Arrows, beams and fused gear go at once.
        if (MIRS(s)[k].state == LIVE && !strstr(MIRS(s)[k].name, "Arrow") && !is_beam(MIRS(s)[k].name) &&
            !pickable(MIRS(s)[k].name) && !strstr(MIRS(s)[k].name, "Capsule") &&   // (a thing its owner picked up goes at once: no second pick-up)
            !(MIRS(s)[k].flags & (COOP_OBJ_FUSED | COOP_OBJ_LOCAL | COOP_OBJ_ONLINK))) {
            static struct { int owner; uint32_t id; int since; } hold[512];
            int h = -1, fr = 0;
            for (int q = 0; q < 512; q++) {
                if (hold[q].id == MIRS(s)[k].id && hold[q].owner == slot_net_id(s) && taken_tick - hold[q].since < 300) h = q;
                if (hold[q].since < hold[fr].since) fr = q;
            }
            if (h < 0) h = fr, hold[h].owner = slot_net_id(s), hold[h].id = MIRS(s)[k].id, hold[h].since = taken_tick;
            if (taken_tick - hold[h].since < 30) continue;
        }
        // A shot arrow's fused material that goes in its owner's game went off where the arrow hit (a bomb flower's
        // blast; the tester's list: all arrow effects): its copy here is set off the same way, its life taken and its
        // own update let run, instead of being deleted. (A nocked one goes when the bow is put away: deleted.)
        // A material with no life component is set off by the death its owner's game gives it instead: Farosh's horn
        // (Item_Enemy_213) has no life (its pack has no life parameter, a DeathParam of Item_Enemy_ExpandChemical), and
        // taking it set nothing off (the fourth step 4a runs: six copies, "life -1", none went off, no field in A). In the
        // fifth run the owner's game ended each of its horns with the death request main+0x1953184(horn, 16, 0), from
        // main+0x196305c, then the death component's delete 20 ms later (coop_life.c fuse_end_log, every horn the same).
        // So the copy is given that request, kind 16. Only the horn was seen: another lifeless material may die
        // another way, and coop_life.c logs it.
        if (MIRS(s)[k].state == LIVE && MIRS(s)[k].actor && (MIRS(s)[k].flags & COOP_OBJ_FUSED) && !(MIRS(s)[k].flags & COOP_OBJ_LOCAL) &&
            !MIRS(s)[k].blowing && copy_alive(s, k)) {
            copy_set_off(c, s, k, "the fused", 0);
            continue;
        }
        // (A beam's copy is deleted when the owner's beam ends. Left to fly on 0.25 s so it could burst where it hits
        // here too, it flew on through the wall: a copy has no hit of its own, a play session, 2026-11-06. The burst
        // where the owner's beam hits is not shown here: what makes it is not found.)
        if (MIRS(s)[k].blowing && MIRS(s)[k].state == LIVE) {   // going off: left to do it, then let go (3 s)
            int alive = coop_actor_live(MIRS(s)[k].actor);
            if (++MIRS(s)[k].ticks < COPY_WARMUP + 180 && alive) continue;
            static int said_go;
            if (said_go++ < 40)
                rt_log("coop: slot %d: the copy of %s (%u) %s %d ticks after it was set off", slot_index(s), MIRS(s)[k].name, MIRS(s)[k].id,
                       alive ? "had not gone off" : "went off", MIRS(s)[k].ticks - COPY_WARMUP);
            if (copy_alive(s, k)) coop_players_gone_delete(c, MIRS(s)[k].actor, "copy");
            set_driven(MIRS(s)[k].actor);
            MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
            continue;
        }
        // A copy let go is not taken for this game's own object while it goes away: a fused BombFruit's copy, left
        // after its blast, was sent back as a placed BombFruit this game moved, and the other game showed a copy of it,
        // a bomb that could go off there.
        {   // ("A dropped weapon, once") its owner's enemy picked it up and this game's copy of that enemy holds it now
            if (MIRS(s)[k].actor && copy_alive(s, k) && coop_enemy_hand_holder(MIRS(s)[k].actor)) {
                if (MIRS(s)[k].pick_wait) atomic_fetch_add(&n_pick_wait_hand, 1);
                ehold_note(slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].actor, MIRS(s)[k].name), MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
                continue;
            }
            // An adopted drop its owner no longer lists: most likely its owner's enemy picked it up, and this game's copy
            // of that enemy picks up this one when the pick message comes (ENM_PICK, coop_enemy_fx.c pick_own) and shows
            // as holding it at the held set's next rebuild (four times a second). Kept 1.5 s for that, not deleted at
            // once; then deleted as before. (The Shooter's list misread of before, mended in 5c677a972, covered this gap
            // by chance.) Counted: waits ended in a hand here, waits run out.
            if (MIRS(s)[k].adopted && MIRS(s)[k].state == LIVE && copy_alive(s, k)) {
                if (!MIRS(s)[k].pick_wait) MIRS(s)[k].pick_wait = taken_tick + 90;
                {   // This Link picked it up meanwhile, while its owner's enemy holds the owner's: two in two hands. The
                    // pick-up itself is not refused (what keeps a lying item from a Link's pick-up is not read); it is
                    // settled as a pick-up by this Link first is (adopt_for): the owner is told, its own goes, and one
                    // weapon remains, this Link's. Counted (the lead's review of 09dd12d5: "refuse" asked, not built).
                    uint64_t me = coop_player_actor(), my_eq = me ? coop_eq_of_actor(me) : 0;
                    int mine = 0;
                    for (int row = 0; my_eq && row < 24 && !mine; row++) mine = coop_gear_row_actor(my_eq, row) == MIRS(s)[k].actor;
                    if (mine) {
                        atomic_fetch_add(&n_pick_wait_link, 1);
                        rt_log("coop: slot %d: the copy of object %u (%s), waiting for its pick-up here, was picked up by this Link: the owner is told (%u so far)",
                               slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name, atomic_load(&n_pick_wait_link));
                        take_note(slot_net_id(s), MIRS(s)[k].id);
                        MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
                        continue;
                    }
                }
                if (taken_tick < MIRS(s)[k].pick_wait) continue;
                atomic_fetch_add(&n_pick_wait_out, 1);
                static int said_pw;
                if (said_pw++ < 20) rt_log("coop: slot %d: the copy of object %u (%s), a copy's own drop, no longer listed and in no hand here after 1.5 s: deleted (%u waits ended in a hand, %u ran out)",
                                           slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name, atomic_load(&n_pick_wait_hand), atomic_load(&n_pick_wait_out));
            }
        }
        if (MIRS(s)[k].actor && copy_alive(s, k))   // (not another actor in its memory)
            copy_delete(c, s, k), set_driven(MIRS(s)[k].actor);
        if (MIRS(s)[k].state == REQUESTED) continue;   // its create is still pending: claimed (then deleted) once it is there
        MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
    }
    for (int j = 0; j < COOP_OBJS; j++) {   // new arrows, and where each one is now
        const CoopObj *o = &PEER(s)->objs_want[j];
        if (left_hold(s, o)) continue;
        if (!o->id || (o->flags & COOP_OBJ_ONENEMY) || ((o->id & COOP_OBJ_KEYED) && !key_missing(o->id))) continue;   // keyed: this game's own is moved (fixed to an enemy: fix_receive)
        if (coop_korok_left(o->name, o->pos, !(o->id & COOP_OBJ_KEYED))) continue;   // (a Korok's puzzle this player is not at, or that was solved without them: coop_korok.c)
        if (was_taken(slot_net_id(s), o->id)) {   // picked up here: the owner deletes its own
            // (a hand-over's old number: kept from being made again while its old owner still sends it, up to its cap;
            // 10 s alone was short for an owner in a menu, review 2 finding 14)
            take_again(slot_net_id(s), o->id);
            for (int t = 0; t < 32; t++)
                if (taken[t].owner == slot_net_id(s) && taken[t].id == o->id && taken[t].cap > taken_tick && taken[t].until < taken_tick + 90) taken[t].until = taken_tick + 90;
            continue;
        }
        if (ehold_skip(slot_net_id(s), o->id)) {   // in a copy enemy's hand here (ehold)
            static int said_eh;
            if (said_eh++ < 20) rt_log("coop: slot %d: object %u (%s) is still in a copy enemy's hand here: not made", slot_index(s), o->id, o->name);
            continue;
        }
        // set off here already: not made again (one was, and went off a second time, see report_arrows)
        if (blown_recent((uint64_t)slot_net_id(s) << 32 | o->id, plat_now_ns() / 1000000)) continue;
        // (the sender filters too, but a sender's filter is not a check; a chest only once its owner's chest record,
        // sent for a chest an enemy dropped alone, is in: coop_chest.c)
        if (deny_name(o->name) && !(coop_chest_name(o->name) && coop_chest_known(slot_net_id(s), o->id))) continue;
        int k = 0;
        while (k < COOP_OBJS && !(MIRS(s)[k].state && MIRS(s)[k].id == o->id)) k++;
        if (k == COOP_OBJS && ((o->flags & COOP_OBJ_AWAY) || left_unloaded(s, o->id))) continue;   // (its owner has unloaded it: a copy here is kept, none is made)
        if (k == COOP_OBJS) {
            for (k = 0; k < COOP_OBJS && MIRS(s)[k].state; k++) {}
            if (k == COOP_OBJS) continue;
            MIRS(s)[k].id = o->id, MIRS(s)[k].state = WANTED, MIRS(s)[k].ticks = 0, MIRS(s)[k].actor = 0, MIRS(s)[k].blowing = 0, MIRS(s)[k].launched = 0, MIRS(s)[k].adopted = 0, MIRS(s)[k].pick_wait = 0, MIRS(s)[k].trail = 0, MIRS(s)[k].tfo = 0, MIRS(s)[k].tstill = 0, MIRS(s)[k].tgo = 0, MIRS(s)[k].tnew = 0, MIRS(s)[k].att_name[0] = 0, MIRS(s)[k].life_set = 0, MIRS(s)[k].gen = 0, MIRS(s)[k].att = 0, MIRS(s)[k].fuse_ticks = 0, MIRS(s)[k].fuse_until = 0;
            memcpy(MIRS(s)[k].name, o->name, sizeof MIRS(s)[k].name), MIRS(s)[k].name[sizeof MIRS(s)[k].name - 1] = 0;
        }
        MIRS(s)[k].flags = o->flags;
        if (MIRS(s)[k].tgot != PEER(s)->objs_got[j]) {   // (new reports, each counted: arrow_trail; one in another entry, or a count gone round, is one)
            uint32_t n = PEER(s)->objs_got[j] - MIRS(s)[k].tgot;
            MIRS(s)[k].tgot = PEER(s)->objs_got[j];
            if (n > 8) n = 1;
            MIRS(s)[k].tnew = MIRS(s)[k].tnew + n > 8 ? 8 : MIRS(s)[k].tnew + n;
        }
        // (what is fused to it; a copy made before its owner's material was on, or after it came off, is made again)
        if (strcmp(MIRS(s)[k].att_name, o->att) && !MIRS(s)[k].adopted) {
            if (!MIRS(s)[k].att_off) MIRS(s)[k].att_off = taken_tick;
            if (MIRS(s)[k].state == LIVE && (taken_tick - MIRS(s)[k].att_off > 60 || !MIRS(s)[k].att_name[0]) && copy_alive(s, k) && !fuse_busy(MIRS(s)[k].actor) && !in_my_gear(MIRS(s)[k].actor)) {
                rt_log("coop: fuse: slot %d: object %u (%s) has %s fused to it now (was %s): its copy is made again", slot_index(s), o->id, o->name,
                       o->att[0] ? o->att : "nothing", MIRS(s)[k].att_name[0] ? MIRS(s)[k].att_name : "nothing");
                copy_delete(c, s, k), set_driven(MIRS(s)[k].actor);
                MIRS(s)[k].state = WANTED, MIRS(s)[k].actor = 0, MIRS(s)[k].ticks = 0;
            }
            if (MIRS(s)[k].state == WANTED) memcpy(MIRS(s)[k].att_name, o->att, sizeof MIRS(s)[k].att_name), MIRS(s)[k].life_set = 0, MIRS(s)[k].att_off = 0;
        } else MIRS(s)[k].att_off = 0;
        MIRS(s)[k].ex = o->ex;
        if (MIRS(s)[k].state == WANTED) MIRS(s)[k].life = o->life, MIRS(s)[k].att_life = o->att_life;
        if (o->flags & (COOP_OBJ_LOCAL | COOP_OBJ_ONLINK)) {   // in the owner's bow's or Link's frame: put on the proxy (place_copy)
            memcpy(MIRS(s)[k].lpos, o->pos, 12);
            coop_rot_of_quat(o->q, MIRS(s)[k].lrot);
            float pp[3] = {0}, pr[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            if (slot_actor(s) && ((o->flags & COOP_OBJ_ONLINK) || !bow_frame(slot_actor(s), pr, pp)))
                coop_rd(slot_actor(s) + COOP_ACTOR_POS, pp, 12), coop_rd(slot_actor(s) + COOP_ACTOR_ROT, pr, 36);
            for (int i = 0; i < 3; i++) MIRS(s)[k].pos[i] = pp[i] + pr[i * 3] * o->pos[0] + pr[i * 3 + 1] * o->pos[1] + pr[i * 3 + 2] * o->pos[2];
            memcpy(MIRS(s)[k].rot, pr, 36);
        } else {
            memcpy(MIRS(s)[k].pos, o->pos, 12);
            coop_rot_of_quat(o->q, MIRS(s)[k].rot);
        }
    }
    for (int k = 0; k < COOP_OBJS; k++) {
        // A copy taken into a build (coop_ctn.c): the build moves it, breaks it and ends it. The mirror neither places
        // nor deletes it, nor takes its going as a pick-up, until it is a plain object again.
        {
            if (MIRS(s)[k].state == LIVE && coop_ctn_part(MIRS(s)[k].actor)) continue;
        }
        // Being fused, or fused to an item (this Link's: fuse_take_copy, above; an enemy's is its enemy's): neither placed,
        // deleted as far, nor handed over. A Fuse cancelled or let go leaves it loose, and it is placed again.
        if (MIRS(s)[k].state == LIVE && copy_alive(s, k) && copy_fuse_busy(s, k)) continue;
        // Far from every player (coop_far.c): a live copy is deleted and goes back to wanted; a wanted one is not made
        // until it is nearer (TotK Online's server disposes of an actor 1000 m from every player).
        // (a shooting star's copy is kept to STAR_SEND_M, which is its send reach too (report_props): it flies some 700 m
        // from where it is made and lands about 950 m from its Links, and its copy was deleted at 1001 m on the way,
        // build/star-sync3)
#define STAR_SEND_M 1500.0f
        if (MIRS(s)[k].state == LIVE && !MIRS(s)[k].blowing && copy_alive(s, k) && coop_far_from_players(MIRS(s)[k].pos) &&
            (strcmp(MIRS(s)[k].name, COOP_STAR_NAME) || coop_far_nearest(MIRS(s)[k].pos) > STAR_SEND_M)) {
            rt_log("coop: far: slot %d: the copy of %s (%u) is %.0f m from every player: deleted", slot_index(s), MIRS(s)[k].name,
                   MIRS(s)[k].id, coop_far_nearest(MIRS(s)[k].pos));
            copy_delete(c, s, k), set_driven(MIRS(s)[k].actor);
            MIRS(s)[k].state = WANTED, MIRS(s)[k].actor = 0, MIRS(s)[k].ticks = 0, MIRS(s)[k].trail = 0, MIRS(s)[k].tfo = 0, MIRS(s)[k].tstill = 0, MIRS(s)[k].tgo = 0;
            continue;
        }
        if (MIRS(s)[k].state == WANTED && coop_far_from_players(MIRS(s)[k].pos)) continue;
        if (MIRS(s)[k].state == WANTED && ((MIRS(s)[k].flags & COOP_OBJ_AWAY) || copy_wait(s, k))) continue;
        if (MIRS(s)[k].state == WANTED && adopt_for(s, k)) continue;   // ("A dropped weapon, once")
        if (MIRS(s)[k].state == WANTED && !create_budget(s)) continue;
        if (MIRS(s)[k].state == WANTED && (coop_chest_name(MIRS(s)[k].name)
                                         ? coop_chest_create(c, slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].name, MIRS(s)[k].pos, MIRS(s)[k].rot, MIRS(s)[k].handle)
                                         : !strncmp(MIRS(s)[k].name, "Weapon_", 7) ? weapon_create(c, MIRS(s)[k].name, MIRS(s)[k].att_name, MIRS(s)[k].pos, MIRS(s)[k].rot, MIRS(s)[k].handle, MIRS(s)[k].life, MIRS(s)[k].ex)
                                         : coop_request_create(c, MIRS(s)[k].name, MIRS(s)[k].pos, MIRS(s)[k].rot, MIRS(s)[k].handle)))
            MIRS(s)[k].state = REQUESTED;
        else if (MIRS(s)[k].state == REQUESTED) {
            int st = coop_handle_status(MIRS(s)[k].handle);
            if (st == 4) {   // released, and asked for again only later: copy_failed
                coop_handle_release(c, MIRS(s)[k].handle);
                copy_failed(s, k);
                MIRS(s)[k].state = FREE;
            }
            else if (st == 3) {
                MIRS(s)[k].actor = coop_claim(c, MIRS(s)[k].handle, MIRS(s)[k].link, &MIRS(s)[k].ref);
                MIRS(s)[k].gen = coop_actor_id(MIRS(s)[k].actor);
                MIRS(s)[k].state = MIRS(s)[k].actor ? 3 : 0;
                static int said;
                if (MIRS(s)[k].actor && said++ < 20) rt_log("coop: slot %d: a copy of object %u (%s) is here", slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name);
                coop_census_maker(MIRS(s)[k].actor, 1);   // (the census: the mirror's copy, coop_check.c)
                if (MIRS(s)[k].actor && !strncmp(MIRS(s)[k].name, "Obj_SkyFallenBox", 16)) { coop_sky_copy_came(); }   // (coop_roll.c: the hold's guard)
                if (MIRS(s)[k].actor && !strcmp(MIRS(s)[k].name, COOP_STAR_NAME)) { coop_star_copy_came(); }   // (the same, for the stars)
                if (MIRS(s)[k].actor && coop_chest_name(MIRS(s)[k].name)) coop_chest_copy_made(slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].actor);
            }
        } else if (MIRS(s)[k].state == LIVE && ++MIRS(s)[k].ticks >= COPY_WARMUP) {
            // (unloaded by this game, in this Link's travel: neither picked up nor destroyed here. Told as that, its owner's
            // own went, though its world stands; wanted again)
            if (!copy_alive(s, k) && copy_unloaded(MIRS(s)[k].actor, MIRS(s)[k].gen)) {
                static int said_un;
                if (said_un++ < 20) rt_log("coop: away: slot %d: this game unloaded its copy of object %u (%s): its owner's stays", slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name);
                MIRS(s)[k].state = WANTED, MIRS(s)[k].actor = 0, MIRS(s)[k].ticks = 0, MIRS(s)[k].trail = 0, MIRS(s)[k].tfo = 0, MIRS(s)[k].tstill = 0, MIRS(s)[k].tgo = 0;
                continue;
            }
            copy_lives(s, k);
            if ((coop_hand_has(MIRS(s)[k].actor, RECALL_SITE_MIRROR) || coop_link_lifts() == MIRS(s)[k].actor) && obj_take_over(s, k)) continue;   // (held, lifted or rewound here: this game's now, plan 44.2 item 3)
            {   // ("A dropped weapon, once") picked up by a copy enemy here as its owner's was: the enemy's now
                if (coop_enemy_hand_holder(MIRS(s)[k].actor)) {
                    rt_log("coop: slot %d: the copy of object %u (%s) is in an enemy's hand here: let go of by the mirror", slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name);
                    ehold_note(slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].actor, MIRS(s)[k].name);
                    MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
                    coop_enemy_drop_count(4);
                    continue;
                }
            }
            // picked up here? An arrow's copy too: awake, a stuck arrow's copy could be picked up again and again
            //
            if (pickable(MIRS(s)[k].name) || strstr(MIRS(s)[k].name, "Arrow")) {
                int32_t st = 0;
                char nm[48];
                float me_p[3] = {1e9f, 1e9f, 1e9f}, *q = MIRS(s)[k].pos;
                uint64_t me = coop_player_actor();
                if (me) coop_rd(me + COOP_ACTOR_POS, me_p, 12);
                float d2 = coop_dist2(me_p, q);
                int gone = !coop_rd(MIRS(s)[k].actor + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 ||
                           strcmp(coop_actor_name(MIRS(s)[k].actor, nm, sizeof nm), MIRS(s)[k].name);
                if (gone && d2 > 9) { MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0; continue; }   // gone, not by this Link (3 m)
                // A weapon picked up with the hand empty is not deleted: the copy becomes this Link's own (the tester's
                // session, 2026-11-05: the owner kept its sword and picked it up again). It is this Link's now.
                int held = 0;
                uint64_t my_eq = me ? coop_eq_of_actor(me) : 0;
                for (int row = 0; my_eq && row < 24 && !held; row++) held = coop_gear_row_actor(my_eq, row) == MIRS(s)[k].actor;
                if (held) st = -1;
                if (gone || held) {
                    rt_log("coop: slot %d: the copy of object %u (%s) was picked up here (state %d, -1: now this Link's gear); the owner is told",
                           slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name, st);
                    take_note(slot_net_id(s), MIRS(s)[k].id);
                    MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
                    continue;
                }
            } else if (!strstr(MIRS(s)[k].name, "Arrow") && !(MIRS(s)[k].flags & COOP_OBJ_ONLINK) && !is_beam(MIRS(s)[k].name)) {
                // Destroyed here (a bomb flower's copy shot by this game's Link blew up, a play session,
                // 2026-11-05): the owner's own goes too (the same notice as a pick-up), so it cannot be picked up
                // there again; it went off there only when the copy of this Link's arrow happened to touch it.
                int32_t st = 0;
                char nm[48];
                if (!coop_rd(MIRS(s)[k].actor + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 ||
                    strcmp(coop_actor_name(MIRS(s)[k].actor, nm, sizeof nm), MIRS(s)[k].name)) {
                    // An autobuilt part's copy come apart with nobody here holding it with Ultrahand: an accident of
                    // this game's (the other player's stand-in put inside the contraption broke a plank off, and the
                    // whole contraption went in both games: autobuild_stick_3rd.txt pair test); made again, not passed
                    // on. Taken apart by this game's Link (Ultrahand holding in the last 2 s), the owner's comes apart too.
                    if ((MIRS(s)[k].flags & COOP_OBJ_AUTOBUILT) && frame_step_world_us() - coop_ultrahand_held_us() > 2000000) {
                        rt_log("coop: slot %d: the copy of autobuilt %u (%s) came apart here (state %d) with no Ultrahand on it here; made again",
                               slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name, st);
                        MIRS(s)[k].state = WANTED, MIRS(s)[k].actor = 0, MIRS(s)[k].ticks = 0;
                        continue;
                    }
                    rt_log("coop: slot %d: the copy of object %u (%s) went away here (state %d); the owner is told",
                           slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name, st);
                    take_note(slot_net_id(s), MIRS(s)[k].id);
                    MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
                    continue;
                }
            }
            place_copy(c, s, k);
        }
    }
    int live = 0;
    for (int k = 0; k < COOP_OBJS; k++) live += MIRS(s)[k].state == LIVE;
    copies_live[slot_index(s)] = live;
}
// A copy after its warmup runs no calc and no update phase (the hooks' part; returns 1 when actor is such a copy).
int copy_place(Cpu *c, uint64_t actor, uint64_t addr, int calc) {
    Slot *s;
    int k;
    (void)c, (void)addr, (void)calc;
    // A Zonai device's copy runs its own update, so a hit here (the proxy's sword) turns it on, with its effects;
    // so does an item's, so this game's Link can pick it up (pickable). Both are still put at the owner's place every
    // tick (place_copy).
    // An arrow's copy is frozen too, after it is woken (place_copy): running its update, a nocked arrow's copy at the
    // other player's bow could be picked up again and again, and a fused arrow's kept falling asleep and did not
    // show.
    // (a paraglider's copy from its first tick: it went away by itself about 0.5 s after it was made, glide.txt)
    return copy_of(actor, &s, &k) && (MIRS(s)[k].ticks >= COPY_WARMUP || (MIRS(s)[k].flags & COOP_OBJ_ONLINK)) &&
           strncmp(MIRS(s)[k].name, "SpObj_", 6) && !pickable(MIRS(s)[k].name) && !MIRS(s)[k].blowing && !is_beam(MIRS(s)[k].name) &&
           strcmp(MIRS(s)[k].name, "LightningStrike") &&   // (a strike's copy plays out by itself)
           !copy_fuse_busy(s, k);   // (the Fuse's own steps are its attachment component's, in its calc)
}
// A beam's copy. Made at scale 1, it showed much larger: the owner's beam is at 0.3 (actor +0x2e4..+0x2ec, set by the
// swing that makes it; a memory dump of both). Driven from the reports, its speed went
// 0, 50 and 100 m/s from tick to tick (the reports come unevenly), where the owner's beam goes a steady 50 m/s
// (+0x320 and +0x338, a beam log), and it spun much faster than the owner's. So it is put at its first
// place until it has moved 0.4 m, then given that way at 50 m/s and left to fly; put back on the reported place only
// when it is more than 3 m off.
static void beam_copy(Cpu *c, Slot *s, int k, float m[12]) {
    uint64_t actor = MIRS(s)[k].actor;
    float sc[3] = {0.3f, 0.3f, 0.3f};
    memcpy((void *)(uintptr_t)(actor + 0x2e4), sc, sizeof sc);
    uint64_t body = coop_main_body(actor);
    const float *q = MIRS(s)[k].pos;
    _Alignas(16) float v[4] = {0, 0, 0, 0}, w[4] = {0, 0, 0, 0};
    if (MIRS(s)[k].launched == 0) memcpy(MIRS(s)[k].b0, q, 12), MIRS(s)[k].launched = 1;
    if (MIRS(s)[k].launched == 1) {
        float d[3] = {q[0] - MIRS(s)[k].b0[0], q[1] - MIRS(s)[k].b0[1], q[2] - MIRS(s)[k].b0[2]};
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, actor, (uint64_t)(uintptr_t)m, 0, 0);
        if (l > 0.4f) {
            for (int i = 0; i < 3; i++) MIRS(s)[k].bv[i] = d[i] / l * 50.0f;
            MIRS(s)[k].launched = 2;
        }
    }
    if (MIRS(s)[k].launched == 2) {
        memcpy(v, MIRS(s)[k].bv, 12);
        memcpy((void *)(uintptr_t)(actor + 0x320), v, 12), memcpy((void *)(uintptr_t)(actor + 0x338), v, 12);
        float p[3] = {0};
        coop_rd(actor + COOP_ACTOR_POS, p, 12);
        float e2 = coop_dist2(p, q);
        if (!MIRS(s)[k].blowing && e2 > 9) coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, actor, (uint64_t)(uintptr_t)m, 0, 0);
    }
    if (body) {
        coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)v, 0, 0);
        coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_ANGULAR_VELOCITY, body, (uint64_t)(uintptr_t)w, 0, 0);
    }
}
static _Atomic uint32_t n_trail_made, n_trail_emitted, n_trail_noobj, n_trail_ended, n_trail_again;
// An arrow's flight object, 0 none. An arrow's bullet part keeps six state objects, all made at its init by one
// factory (main+0xe310e4, called by id through a delegate from main+0xb322fc) and kept at owner+0x38+8*id; each
// state has its owner at +0x50 and the arrow at +0x18. State 2 is the flight (0x1f8 bytes, vtable main+0x3693970,
// its update main+0x1d23a4c calls the start main+0x1d24498); state 3 is a 0x98-byte one (vtable main+0x3694268)
// [read: the factory and the init, lifted code]. The pointer at [[arrow+0x228]+0x3d8]+0x340 is the current state
// [inferred: the parked scan of 2026-11-08 found the flight there on a shot arrow, the play of 2026-12-18 found
// state 3 there on every copy, which is placed, never shot]. So the flight object is taken from the owner of
// whichever state is current, and exists from the arrow's init on. Its constructor sets the trail handles at +0x1b0
// and +0x1c0 to none (group 0xff, 0xffff) and +0x1ed to 0, so the start may be run on it though the copy never
// enters the flight [read]. Its owner, the arrow at its +0x18 and [[fo+0x50]+0x130] (main+0x1d24498 reads it with
// no check of its own) are checked.
#define ARROW_STATES 0x38   // owner+0x38+8*id: its state objects
#define ARROW_FLIGHT 2
#define ARROW_FLIGHT_VT 0x3693970
static uint64_t arrow_flight_obj(uint64_t actor, uint64_t *owner_out) {
    uint64_t comp = coop_rd_ptr(coop_actor_comps(actor) + 0x3d8), cur = comp ? coop_rd_ptr(comp + 0x340) : 0;
    uint64_t owner = cur ? coop_rd_ptr(cur + 0x50) : 0;
    if (owner_out) *owner_out = owner;
    if (!owner) return 0;
    // (the current state is one of its owner's six)
    int known = 0;
    for (int id = 0; id < 6; id++) known |= coop_rd_ptr(owner + ARROW_STATES + 8 * id) == cur;
    uint64_t fo = known ? coop_rd_ptr(owner + ARROW_STATES + 8 * ARROW_FLIGHT) : 0;
    uint64_t sh = fo ? coop_rd_ptr(fo + 0x50) : 0, lk;
    return fo && coop_rd_ptr(fo) == MOD_MAIN_BASE + ARROW_FLIGHT_VT && sh == owner && coop_rd_ptr(fo + 0x18) == actor && coop_rd(sh + 0x130, &lk, 8) ? fo : 0;
}
// One new report of an arrow's copy, d2 the square of how far it is from the report before and dt the ticks between the
// two: 1 when it flew, faster than ARROW_FLY_M a tick on the average, and *still set to 0; else 0, and when it moved no
// more than ARROW_FLY_M, the dt ticks counted to *still. The owner sends an arrow each tick while it moves over 1 cm, and
// once a second at rest (objs_send), so a stuck arrow's next report shows it still after up to OBJS_REFRESH ticks, while
// a flying one's reports, however late they come, show it far off; ticks with no report count to neither. Between the
// two (farther than a tick of flight, slower than one over dt: a report held up here, or an owner's game that stalled)
// it says nothing, and *still is kept.
static int arrow_report_moved(float d2, int dt, int *still) {
    if (dt < 1) dt = 1;
    float m = ARROW_FLY_M * dt;
    if (d2 > m * m) {
        *still = 0;
        return 1;
    }
    if (d2 <= ARROW_FLY_M * ARROW_FLY_M) *still = *still > 1000000 ? *still : *still + dt;
    return 0;
}
// A trail this copy started, undone on its flight object fo: both handle pairs stopped (main+0x6e34e8, which checks each
// half first), the handles set to none and the start flag cleared, as the constructor leaves them. The flight's enter
// (main+0x1d21fbc, its vtable slot 23) clears +0x1ed, and the copy never enters it; and a copy's actor is used again for
// its owner's next arrow (one component served two arrows in the play of 2026-12-18), so the next flight would find the
// flag set and make no trail.
static void arrow_trail_undo(Cpu *c, uint64_t fo) {
    static _Alignas(16) uint8_t pair[16];
    for (int q = 0; q < 2; q++) {
        memcpy(pair, (void *)(uintptr_t)(fo + 0x1b0 + 0x10 * q), 16);
        coop_fx_stop(c, (uint64_t)(uintptr_t)pair);
    }
    for (int q = 0; q < 4; q++) {
        ST8(fo + 0x1b0 + 8 * q, 0xff);
        ST16(fo + 0x1b2 + 8 * q, 0xffff);
    }
    ST8(fo + 0x1ed, 0);
}
static void arrow_trail(Cpu *c, Slot *s, int k) {
    uint64_t actor = MIRS(s)[k].actor;
    // Its first placed tick (place_copy runs from COPY_WARMUP; ticks start again for a new actor): its place taken as
    // the one before, so a copy first placed where its arrow already lies is not taken to have flown from 0 0 0 or from
    // where the last arrow of this slot was.
    if (MIRS(s)[k].ticks <= COPY_WARMUP) {
        MIRS(s)[k].tsaid = 0, MIRS(s)[k].tnew = 0, MIRS(s)[k].tat = taken_tick;
        memcpy(MIRS(s)[k].tlast, MIRS(s)[k].pos, 12);
        return;
    }
    if (!actor || !strstr(MIRS(s)[k].name, "Arrow") || (MIRS(s)[k].flags & (COOP_OBJ_LOCAL | COOP_OBJ_FUSED | COOP_OBJ_ONLINK)) || MIRS(s)[k].blowing) {
        MIRS(s)[k].tnew = 0, MIRS(s)[k].tat = taken_tick;
        memcpy(MIRS(s)[k].tlast, MIRS(s)[k].pos, 12);
        return;
    }
    // Only a new report of its owner's says whether it flies or stands: the listing is kept up to 75 ticks after the
    // last (objs_receive), and an ordinary gap in the reports of a flying arrow was taken for a stuck one, its trail
    // stopped for good (Codex's review, 2026-12-18).
    int reports = MIRS(s)[k].tnew;
    if (!reports) return;
    MIRS(s)[k].tnew = 0;
    float d[3] = {MIRS(s)[k].pos[0] - MIRS(s)[k].tlast[0], MIRS(s)[k].pos[1] - MIRS(s)[k].tlast[1], MIRS(s)[k].pos[2] - MIRS(s)[k].tlast[2]};
    int moved = arrow_report_moved(d[0] * d[0] + d[1] * d[1] + d[2] * d[2], taken_tick - MIRS(s)[k].tat, &MIRS(s)[k].tstill);
    memcpy(MIRS(s)[k].tlast, MIRS(s)[k].pos, 12);
    MIRS(s)[k].tat = taken_tick;
    // (reports taken in one tick each count: two that came together are two in a row)
    MIRS(s)[k].tgo = moved ? (MIRS(s)[k].tgo < 1000 ? MIRS(s)[k].tgo + reports : 1000) : 0;
    // Stopped, and flying again in ARROW_GO reports in a row (shot off what it stuck in, or stopped by a pause in the
    // reports that only looked still): its flight's start is run again below. The stop cleared the start flag and the
    // handles on the flight object it was started on, or, when it could not find that object then, kept it in tfo, and
    // the start undoes it there first if the actor's flight object is that one again.
    if (MIRS(s)[k].trail == 2 && MIRS(s)[k].tgo >= ARROW_GO) {
        MIRS(s)[k].trail = 0;
        uint32_t n = atomic_fetch_add(&n_trail_again, 1);
        if (n < 10 || (n & 255) == 0)
            rt_log("coop: arrow trail: the copy of player %d's %s %u flies again: its flight's start is run again (%u so)", slot_net_id(s), MIRS(s)[k].name,
                   MIRS(s)[k].id, n + 1);
    }
    if (!MIRS(s)[k].tsaid && MIRS(s)[k].trail == 0) {   // (loose, not yet seen to fly: how far it moved, its first such tick)
        static _Atomic uint32_t said;
        MIRS(s)[k].tsaid = 1;
        if (atomic_fetch_add(&said, 1) < 10)
            rt_log("coop: arrow trail: the copy of player %d's %s %u is loose (tick %d): it moved %.2f m since the tick before", slot_net_id(s),
                   MIRS(s)[k].name, MIRS(s)[k].id, MIRS(s)[k].ticks, sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]));
    }
    uint64_t comp = coop_rd_ptr(coop_actor_comps(actor) + 0x3d8), owner = 0, fo = arrow_flight_obj(actor, &owner);
    if (MIRS(s)[k].trail == 0 && moved && MIRS(s)[k].ticks > 1) {   // (its flight's start: at its place, the game's own start run on it)
        MIRS(s)[k].trail = 1;
        if (!fo) {
            MIRS(s)[k].trail = 3;
            uint32_t n = atomic_fetch_add(&n_trail_noobj, 1);
            uint64_t p = comp ? coop_rd_ptr(comp + 0x340) : 0, f2 = owner ? coop_rd_ptr(owner + ARROW_STATES + 8 * ARROW_FLIGHT) : 0;
            if (n < 10 || (n & 255) == 0)
                rt_log("coop: arrow trail: the copy of player %d's %s %u flies but has no flight object (component %llx, its +0x340 %llx, vtable main+%#llx; "
                       "owner %llx, its state 2 %llx, vtable main+%#llx): no trail (%u so)",
                       slot_net_id(s), MIRS(s)[k].name, MIRS(s)[k].id, (unsigned long long)comp, (unsigned long long)p,
                       (unsigned long long)(p ? coop_rd_ptr(p) - MOD_MAIN_BASE : 0), (unsigned long long)owner, (unsigned long long)f2,
                       (unsigned long long)(f2 ? coop_rd_ptr(f2) - MOD_MAIN_BASE : 0), n + 1);
            return;
        }
        memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), MIRS(s)[k].pos, 12);
        uint8_t was = LD8(fo + 0x1ed);
        if (was && MIRS(s)[k].tfo && fo == MIRS(s)[k].tfo) {   // (its own last start, not undone at its stop)
            arrow_trail_undo(c, fo);
            was = 0;
        }
        if (!was) coop_guest_call(c, MOD_MAIN_BASE + 0x1d24498, fo, 0, 0, 0);
        // (main+0x1d24498 returns without an emit when +0x1ed is already set, the arrow's XLink user is null, or the
        // actor its link [[fo+0x50]+0x130] names has an attachment state other than 4; it sets +0x1ed after an emit,
        // and in one case without one. The start is this copy's to undo when it set the flag here, whether or not the
        // ELink half names an entry (group 0xff is none, main+0x4f4e40): the SLink half, or the other pair, may have
        // been made alone. "Emitted" counts the ELink trail only)
        uint8_t h[16];
        memcpy(h, (void *)(uintptr_t)(fo + 0x1b0), 16);
        if (was || !LD8(fo + 0x1ed)) MIRS(s)[k].trail = 3;
        else MIRS(s)[k].tfo = fo;
        if (MIRS(s)[k].trail == 1 && h[0] != 0xff) atomic_fetch_add(&n_trail_emitted, 1);
        uint32_t n = atomic_fetch_add(&n_trail_made, 1);
        if (n < 10 || (n & 255) == 0)
            rt_log("coop: arrow trail: the copy of player %d's %s %u: its flight's start run here (its start flag %u, now %u; ELink handle %02x %04x %08x) (%u run, %u emitted, %u with no flight object, %u ended)",
                   slot_net_id(s), MIRS(s)[k].name, MIRS(s)[k].id, was, LD8(fo + 0x1ed), h[0], h[2] | h[3] << 8,
                   h[4] | h[5] << 8 | h[6] << 16 | (uint32_t)h[7] << 24, n + 1, atomic_load(&n_trail_emitted), atomic_load(&n_trail_noobj),
                   atomic_load(&n_trail_ended));
    } else if ((MIRS(s)[k].trail == 1 || MIRS(s)[k].trail == 3) && MIRS(s)[k].tstill >= ARROW_STILL) {   // (stuck: its trail stopped)
        // (its own start only: the flight object it was started on, still its actor's)
        // Not found (its flight object not read, or another), a start of its own is kept in tfo, for a restart on the
        // same object to undo first.
        int mine = MIRS(s)[k].trail == 1 && fo && fo == MIRS(s)[k].tfo;
        if (mine || MIRS(s)[k].trail == 3) MIRS(s)[k].tfo = 0;
        MIRS(s)[k].trail = 2;
        uint32_t n = atomic_load(&n_trail_ended);
        if (n < 10 || (n & 255) == 0)
            rt_log("coop: arrow trail: the copy of player %d's %s %u stands still: its trail stopped%s", slot_net_id(s), MIRS(s)[k].name, MIRS(s)[k].id,
                   mine ? "" : " (none was made here: nothing stopped)");
        if (fo && mine) arrow_trail_undo(c, fo);
        atomic_fetch_add(&n_trail_ended, 1);
    }
}
// Each tick, a copy is put where its arrow is: actor position and rotation, model matrix and the push to the model
// units, as the proxy. Done from the tick, not in one of its own updates: the game stopped calling a frozen arrow's
// calc after two frames (a fused BombFruit's went on), so in a hook only the BombFruit moved (TOTK_COOP_TEST_COPYLOG,
// 2026-11-05).
static void place_copy(Cpu *c, Slot *s, int k) {
    uint64_t actor = MIRS(s)[k].actor;
    if (!copy_alive(s, k)) {   // gone, or its memory is another actor's now: forgotten, nothing done to it
        MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
        return;
    }
    if (copy_fuse_busy(s, k)) return;   // (the game's own Fuse places it: also for the stand-in's phase, coop_players_phase)
    // An arrow's copy asks to sleep in its first tick (reason 0, through main+0x55251c: a write watch)
    // and sleeps from the third (actor state 6, its model's +0x244 6), where this game's own arrows stay awake (4); a
    // sleeping arrow is not drawn. It is woken as the actor state machine
    // (main+0x54cb00) wakes one: +0x28's reason bits at 0x10, then bit 19 set and the actor queued for the machine
    // (main+0x2ae413c). Frozen after its warmup (copy_place), it does not ask again.
    // (the paraglider's, the beam's, and a fused material's set off: asleep, it did not go off until this Link's camera
    // turned to it, about half the blasts did not show, and one came late enough to hurt this Link, a play session,
    // 2026-11-06)
    if (shot_arrow(MIRS(s)[k].name) || (MIRS(s)[k].flags & COOP_OBJ_ONLINK) || is_beam(MIRS(s)[k].name) || MIRS(s)[k].blowing) {
        int32_t st = 0;
        if (coop_rd(actor + COOP_ACTOR_STATE, &st, 4) && st == 6) {
            uint32_t w = LD32(actor + 0x28);
            ST32(actor + 0x28, (w & ~0x7ffu & ~0x80000u) | 0x10u);
            coop_guest_call(c, MOD_MAIN_BASE + 0x2ae413c, actor, 19, 0, 0);
            static int said;
            if (said++ < 6) rt_log("coop: the copy of arrow %u was asleep: woken", MIRS(s)[k].id);
        }
    }
    float m[12];
    for (int r = 0; r < 3; r++) {
        for (int j = 0; j < 3; j++) m[r * 4 + j] = MIRS(s)[k].rot[r * 3 + j];
        m[r * 4 + 3] = MIRS(s)[k].pos[r];
    }
    if (is_beam(MIRS(s)[k].name)) { beam_copy(c, s, k, m); return; }
    // An arrow the owner sends in its bow's frame (COOP_OBJ_LOCAL: nocked): put on the proxy's bow as it is drawn here
    // Put at the reported world place,
    // it lagged behind the proxy's bow as the owner moved.
    float pp[3], pr[9];
    if (((MIRS(s)[k].flags & COOP_OBJ_LOCAL) && slot_actor(s) && bow_frame(slot_actor(s), pr, pp)) ||
        ((MIRS(s)[k].flags & COOP_OBJ_ONLINK) && slot_actor(s) && coop_rd(slot_actor(s) + COOP_ACTOR_POS, pp, 12) && coop_rd(slot_actor(s) + COOP_ACTOR_ROT, pr, 36))) {
        const float *l = MIRS(s)[k].lpos, *lr = MIRS(s)[k].lrot;
        for (int i = 0; i < 3; i++) {   // on the proxy: P R_local, P t_local
            for (int j = 0; j < 3; j++) m[i * 4 + j] = pr[i * 3 + 0] * lr[0 * 3 + j] + pr[i * 3 + 1] * lr[1 * 3 + j] + pr[i * 3 + 2] * lr[2 * 3 + j];
            m[i * 4 + 3] = pp[i] + pr[i * 3 + 0] * l[0] + pr[i * 3 + 1] * l[1] + pr[i * 3 + 2] * l[2];
            MIRS(s)[k].pos[i] = m[i * 4 + 3];
        }
    }
    memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), MIRS(s)[k].pos, 12);
    memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_ROT), MIRS(s)[k].rot, 36);
    // An arrow's copy at the other player's bow could still be taken (it stayed there; a sparkling spot with an
    // invisible arrow was left where it was taken, and gave an arrow again each time the owner shot; the tester's
    // session, 2026-11-05). The pick-up goes by the actor's place: that is kept 300 m under it, as its body; it is
    // drawn from its model matrix, below.
    // (A material fused to an arrow too: it could be taken off the arrow the same way, a play session.)
    // (the paraglider too: held over the proxy, it is not ridden or taken)
    int arrowish = (shot_arrow(MIRS(s)[k].name) || (MIRS(s)[k].flags & (COOP_OBJ_FUSED | COOP_OBJ_ONLINK))) &&
                   !MIRS(s)[k].blowing;   // not one going off
    arrow_trail(c, s, k);   // (its trail: made at its flight's start, and its place its own while it flies)
    if (arrowish && MIRS(s)[k].trail != 1) {
        float low[3] = {MIRS(s)[k].pos[0], MIRS(s)[k].pos[1] - 300.0f, MIRS(s)[k].pos[2]};
        memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), low, 12);
    }
    uint64_t model = coop_rd_ptr(coop_rd_ptr(coop_actor_comps(actor) + 0x8) + 0x28);
    static int copylog = -1, n;   // TOTK_COOP_TEST_COPYLOG=1: where each copy is put, every 30th time (test)
    if (copylog < 0) copylog = cfg_get("TOTK_COOP_TEST_COPYLOG") != NULL;
    if (copylog && n++ % 8 == 0) {
        float mt[12] = {0};
        if (model) coop_rd(model + 0x1f8, mt, sizeof mt);
        float pp[3] = {0}, bp[3] = {0}, br[9];
        if (slot_actor(s)) coop_rd(slot_actor(s) + COOP_ACTOR_POS, pp, 12);
        if (slot_actor(s) && bow_frame(slot_actor(s), br, bp)) memcpy(pp, bp, 12);   // from its bow when it has one
        float dm = sqrtf((m[3] - pp[0]) * (m[3] - pp[0]) + (m[7] - pp[1]) * (m[7] - pp[1]) + (m[11] - pp[2]) * (m[11] - pp[2]));
        int32_t cst = 0;
        coop_rd(actor + COOP_ACTOR_STATE, &cst, 4);
        rt_log("coop: test: copy %.2f s %u %s at %.2f %.2f %.2f, model %llx at %.2f %.2f %.2f; put %.2f m from the proxy's bow; state %d", frame_step_world_us() / 1e6,
               MIRS(s)[k].id, MIRS(s)[k].name, MIRS(s)[k].pos[0], MIRS(s)[k].pos[1], MIRS(s)[k].pos[2], (unsigned long long)model, mt[3], mt[7], mt[11], dm, cst);
    }
    if (model) {
        memcpy((void *)(uintptr_t)(model + 0x1f8), m, sizeof m);
        coop_model_push(c, model);
    }
    // Its physics body too, so a Link can stand on it (ride_carry). Moved by speed,
    // not teleported: the body is given the speed that takes it from the last place sent to this one in the time
    // between (SetLinearVelocity main+0x567750, SetAngularVelocity main+0x25a1f0, both (body, float v[3]); found by
    // their "next_linear_velocity" / "next_angular_velocity" checks), so it is a moving floor to a Link standing on
    // it; teleported (COOP_FORCE_MATRIX) once a second, and when it is more than 1 m off, so it does not drift. The
    // body: [[[actor+0x228] +0x50] +0x20] +0x150 (as COOP_FORCE_MATRIX finds it). A moving body can push Links;
    if (arrowish) {
        // An arrow's copy could be taken once where it was first made, and left a "Take" prompt on the floor there
        //: its model is moved, but its body stayed. The body is kept 300 m under it,
        // out of any Link's reach, set on the body itself (main+0x25a450 (body, m), which the physics takes; the
        // actor's own ForceSetMatrix is applied in its update, which a frozen copy does not run); the frozen copy
        // does not take its place from the body.
        _Alignas(16) float mb[12];
        memcpy(mb, m, sizeof mb);
        mb[7] -= 300.0f;
        uint64_t body = coop_main_body(actor);
        if (body) coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_TRANSFORM, body, (uint64_t)(uintptr_t)mb, 0, 0);
        static int said;
        float bt[12] = {0};
        if (body) coop_rd(body + 0x98, bt, sizeof bt);   // its last transform (3x4 rows)
        if (said++ % 200 == 0 && said < 1000)
            rt_log("coop: arrow copy %u: its body %llx is kept 300 m under it (body at y %.2f, the copy at %.2f)", MIRS(s)[k].id,
                   (unsigned long long)body, bt[7], m[7]);
        return;
    }
    if (pickable(MIRS(s)[k].name)) {   // an item runs its own physics: its body is put with it each tick, not driven
        coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, actor, (uint64_t)(uintptr_t)m, 0, 0);
        // ForceSetMatrix takes in the actor's own update, which an item at rest no longer runs (it sleeps): a dropped
        // monster part's copy stayed 1.75 m off for minutes, a spear's 6.6 m (the sync audit, a play session,
        // 2026-11-06). More than 0.3 m off, its body and place are set at once, as an arrow copy's are.
        float ap[3];
        if (coop_rd(actor + COOP_ACTOR_POS, ap, 12) &&
            (ap[0] - m[3]) * (ap[0] - m[3]) + (ap[1] - m[7]) * (ap[1] - m[7]) + (ap[2] - m[11]) * (ap[2] - m[11]) > 0.09f) {
            _Alignas(16) float mb[12];
            memcpy(mb, m, sizeof mb);
            uint64_t bd = coop_main_body(actor);
            if (bd) coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_TRANSFORM, bd, (uint64_t)(uintptr_t)mb, 0, 0);
            memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), MIRS(s)[k].pos, 12);
        }
        // ... and stopped there: with its speed kept, a rolling apple's copy rolled on 1.5 m past where the owner's
        // came to rest (the sync audit, pickup test, 2026-11-06)
        uint64_t body = coop_main_body(actor);
        if (body) {
            _Alignas(16) float z[4] = {0, 0, 0, 0};
            coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)z, 0, 0);
            coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_ANGULAR_VELOCITY, body, (uint64_t)(uintptr_t)z, 0, 0);
        }
        return;
    }
    if (!shot_arrow(MIRS(s)[k].name)) {
        static struct { float pos[3], rot[9]; int64_t us, teleported; } last[COOP_MAX_PLAYERS][COOP_OBJS];
        typeof(&last[0][0]) l = &last[slot_index(s)][k];
        int64_t now = frame_step_world_us();
        uint64_t body = coop_main_body(actor);
        float dt = l->us ? (float)(now - l->us) / 1e6f : 0;
        float dx = MIRS(s)[k].pos[0] - l->pos[0], dy = MIRS(s)[k].pos[1] - l->pos[1], dz = MIRS(s)[k].pos[2] - l->pos[2];
        if (!l->us || !body || dt <= 0 || dt > 0.5f || dx * dx + dy * dy + dz * dz > 1 || now - l->teleported > 1000000) {
            coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, actor, (uint64_t)(uintptr_t)m, 0, 0);
            l->teleported = now;
        }
        static int said;
        if (said < 4) said++, rt_log("coop: ride: copy %u (%s) body %llx", MIRS(s)[k].id, MIRS(s)[k].name, (unsigned long long)body);
        if (body && dt > 0 && dt <= 0.5f) {
            _Alignas(16) float v[4] = {dx / dt, dy / dt, dz / dt, 0};
            // angular: the turn R_now * R_last^T as an axis times its angle, over dt
            const float *a = MIRS(s)[k].rot, *b = l->rot;
            float d[9];
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++) d[i * 3 + j] = a[i * 3 + 0] * b[j * 3 + 0] + a[i * 3 + 1] * b[j * 3 + 1] + a[i * 3 + 2] * b[j * 3 + 2];
            float ca = (d[0] + d[4] + d[8] - 1) * 0.5f;
            ca = ca > 1 ? 1 : ca < -1 ? -1 : ca;
            float ang = acosf(ca), sa = sinf(ang);
            _Alignas(16) float w[4] = {0, 0, 0, 0};
            if (ang > 1e-4f && sa > 1e-4f) {
                float f = ang / (2 * sa * dt);
                w[0] = (d[7] - d[5]) * f, w[1] = (d[2] - d[6]) * f, w[2] = (d[3] - d[1]) * f;
            }
            coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)v, 0, 0);
            coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_ANGULAR_VELOCITY, body, (uint64_t)(uintptr_t)w, 0, 0);
        }
        memcpy(l->pos, MIRS(s)[k].pos, 12), memcpy(l->rot, MIRS(s)[k].rot, 36), l->us = now;
    }
}
// ---- world objects (the tester's list: dropped items, Ultrahand, autobuild, Zonai devices; 2026-11-05). Two kinds:
// - Made by this Link: an actor first seen within 6 m of it, nearer it than any co-op Link (a dropped weapon is the
//   equipped one's own actor, first seen at the equip, so it counts once it is no longer in this Link's gear). Sent
//   while within 20 m of a Link (this one or a co-op one), by number, and shown in the other games as a frozen copy, as an arrow. A save load or a
//   streamed-in area makes many at once: more than 20 new near this Link in one tick are taken as the world's.
// - One every game has (a placed rock or plank): known everywhere by its key (name and where it was first seen, as
//   the enemies'). Once it moves in this game within 20 m of this Link while no co-op player's report moves it, it
//   is sent with its key while within 20 m, at rest too (a game without it shows a copy, which went away 1 s after
//   the object came to rest when only moves were sent); the other games force theirs to that place
//   (COOP_FORCE_MATRIX), and do not send it themselves while they do. Taken by the nearer Link only, a rock lifted
//   by A with B's Link nearer was sent by neither (B's was at rest). Two games sending one: the lower player id's
//   report wins.
// Not checked in a game yet: which actors Ultrahand, autobuild and the Zonai devices move or make; the tester tests it.
#define PROPS_N 256
// loot: made for a noted drop or a weapon an enemy of this game's let go of (coop_enemy_loot.c), sent while within
static struct { uint64_t actor; uint32_t key, id, gen; int seen, moved, born, made, touched, far, adopted, clash, clash_last, near_me, said, loot, drop, said_why, fuse_wait; float last[3]; char name[48]; } props[PROPS_N];   // (gen: its actor's id, coop_actor_id; far: touched, and no Link is near it now)
static int prop_is(int e, uint64_t a) { return a && props[e].actor == a && props[e].gen == coop_actor_id(a); }   // (that very actor, not another in its memory)
static int prop_alive(int e) { return coop_actor_named(props[e].actor, props[e].name) && props[e].gen == coop_actor_id(props[e].actor); }
// (drop: loot that is no auto placement's: what stays when its owner's player leaves, COOP_OBJ_DROP)
// (fuse_wait: since when a new object of a name that is fused to a Link's gear waits to be called made here, 0 not: a new
// attachment is on its item within a second, and is then nobody's loose object; report_props)
static struct { uint64_t actor; uint32_t gen; int until; } driven[64];   // actors this game forces to another's report
static int prop_tick;             // (the co-op tick's own count: two a frame)
int obj_tick(void) { return prop_tick; }
static int made_quiet_until;      // (report_props: until when a new object here is the world's)
static int props_stays_moved(uint64_t a, const char *nm);   // ("Two games and one placed thing")
// Keys another game moves that this game has no actor of (not loaded here, or keyed otherwise: its key is its name and the
// place this game first saw it at; the look for it goes over every actor, at rest too, since 2026-11-05). Those are shown as a
// copy instead, until its own one is here (props_receive).
static uint32_t missing_key[64];
static int missing_n;
static int key_missing(uint32_t id) {
    for (int i = 0; i < missing_n; i++) if (missing_key[i] == (id & ~COOP_OBJ_KEYED)) return 1;
    return 0;
}
static int is_driven(uint64_t a) {
    for (int i = 0; i < 64; i++) if (a && driven[i].actor == a && driven[i].until >= prop_tick && driven[i].gen == coop_actor_id(a)) return 1;
    return 0;
}
void set_driven(uint64_t a) {
    int free = 0;
    for (int i = 0; i < 64; i++) {
        if (driven[i].actor == a) { driven[i].gen = coop_actor_id(a), driven[i].until = prop_tick + 60; return; }
        if (driven[i].until < driven[free].until) free = i;
    }
    driven[free].actor = a, driven[free].gen = coop_actor_id(a), driven[free].until = prop_tick + 60;
}
// The same families, for report_props: a made entry of one of them ends as soon as its actor leaves the scan or is not
// awake (state 4), as a beam's does (is_beam). They are pooled and sleep (state 6) when done instead of going away, and
// report_props kept sending a made entry while its actor was in state 2..6: the dome above was sent 63 s after it
// ended. deny_pre keeps them from being taken at all; this ends one taken by any other way.
static int shot_effect_name(const char *nm) {
    return !strcmp(nm, "ElectricWaterBall") || !strncmp(nm, "Expand", 6) || !strcmp(nm, "IceWall_Piece") || !strcmp(nm, "SmokeBomb_Smoke");
}
int deny_name(const char *nm) {
    if (is_beam(nm)) return 0;
    if (deny_prefix(nm)) return 1;
    // Helpers that go with this Link and are not things in the world: EventCamera and CameraXLinkControl were sent
    // as moved objects (pair test, 2026-11-05).
    // (Not for Zonai devices: SpObj_ControlStick, the steering stick, has "Control" in it and was never sent.)
    static const char *const in[] = {"Camera", "Event", "Control", "Manager", "Sensor", "Area", "System"};
    for (size_t i = 0; i < sizeof in / sizeof *in && strncmp(nm, "SpObj_", 6); i++) if (strstr(nm, in[i])) return 1;
    return 0;
}
// Names never copied from another game, whatever it sends: the prefixes and words of prop_skip that are about the
// kind of thing, not about this Link's own gear. The receiver applies it too (arrow_copies, props_receive,
// destroy_apply): a sender's filter is not a check, and a copy of one of these crashed or hung a game before.
int prop_skip_fixed(const char *nm) {
    if (is_beam(nm)) return 0;
    // A horse's parts: its mane (every Horse_ actor is a Horse_Link_Mane*), saddle and reins. Each game's horse has
    // its own; sent as moved objects, a horse's mane hung in the air beside the other Link (suite case mount,
    // 2026-11-07).
    if (!strncmp(nm, "Horse_", 6) || !strncmp(nm, "GameRomHorseSaddle_", 19) || !strncmp(nm, "GameRomHorseReins_", 18)) return 1;
    if (coop_mount_kind(nm)) return 1;   // a horse the enemy sync takes (coop_mount.c)
    // (Parasail, the Link's paraglider, was left out here: a copy of it seemed to take the other game down with the
    // Ultrahand crash, which was the beam's race (beam_hook). It is sent in its Link's frame: COOP_OBJ_ONLINK.)
    // Sage_: the sages' companion spirits, and Weapon_Bow_128, Tulin's bow, which follow the Link: sent as moved
    // objects, their copies came and went over and over and the bow showed on the other Link (glide.txt on the Rito
    // save).

    // (UltraHand_Connection_Effect2: left out again, above)
    // (LightningStrike, a thunderstorm's strike, was left out here for a while; it is sent again, the one that hits
    // this Link, so the others see it struck: The tester's list, 2026-11-06. Its copy runs its own update, copy_place.)   // chests: each player's own
    if (deny_name(nm)) return 1;
    if (shot_arrow(nm)) return 1;   // (a bundle of arrows is a drop: arrow_bundle)
    if (coop_dragon_bind_name(nm)) return 1;   // a sky dragon's back items: each game its own twelve, synced by coop_dragon.c
    // An object fixed to an enemy (a fort Talus's board, "Objects fixed to an enemy" below) goes by its enemy, in its
    // frame, never as a world object: kept here as the safety net, so no game ever sends it by key or makes a copy of
    // it by name (a key is the name and the place this game first saw it run, and differs where the Taluses moved apart).
    if (fix_kind(nm) >= 0) return 1;
    if (!strncmp(nm, "Weapon_", 7)) {
        // a weapon's sheath, whatever its name (Weapon_Lsheath_103, Weapon_SpearSheath_109: only "Weapon_Sheath" was
        // left out, and the others went to the other game as dropped objects over and over; a play session)
        if (strstr(nm, "sheath") || strstr(nm, "Sheath")) return 1;
    }
    return 0;
}
static int prop_skip_base(const char *nm) { return prop_skip_fixed(nm) || gear_name(nm); }
int prop_skip(const char *nm) { return prop_skip_base(nm) || fused_name(nm); }
// A weapon of such a name that is no gear for sure, by the actor itself: a second one, lying in the world. By the name alone
// a Bokoblin's dropped sword was never sent while a Link held one of its kind, and one lying there already went away in
// the other game as soon as either Link drew its like. Not in this Link's gear, no stand-in's item; `loot`: a drop this
// game noted, or a placed thing.
int gear_loose(uint64_t a, const char *nm) {
    return gear_name(nm) && !prop_skip_fixed(nm) && !in_my_gear(a) && !coop_standin_item(a) && !old_item(a);
}
static int gear_loose_long(uint64_t a, const char *nm, int first) {
    static struct { uint64_t a; uint32_t id; int tick; } t[32];
    static int tn;
    int f = -1;
    if (!gear_name(nm)) return 0;
    uint32_t id = coop_actor_id(a);
    for (int i = 0; i < 32 && f < 0; i++) if (t[i].a == a && t[i].id == id) f = i;
    if (f < 0) {
        if (first && !coop_actor_placed(a)) f = tn++ % 32, t[f].a = a, t[f].id = id, t[f].tick = prop_tick;
        return 0;
    }
    if (!gear_loose(a, nm)) { t[f].a = 0; return 0; }   // (in a hand: never again)
    if (prop_tick - t[f].tick < LOOSE_TICKS) return 0;
    t[f].a = 0;
    return prop_tick - t[f].tick < LOOSE_TICKS + 120;
}

// (what is sent: the fused ones go by their state, not by name)
// A copy being made (requested, not claimed yet) near p: its actor shows up before copy_of knows it.
static int copy_pending_near(const float *p) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS; k++) {
            const float *q = mir_of[i][k].pos;
            if ((mir_of[i][k].state == WANTED || mir_of[i][k].state == REQUESTED) &&
                coop_dist2(p, q) < 1)
                return 1;
        }
    return 0;
}
// The copy being made here (requested, not claimed yet) that actor a is: the create's handle cell holds the pool record
// the request wrote, which is the actor's +0x1b8 (coop_enemy_loot.c coop_enemy_loot_bind reads it the same way). prop_fn.
static int copy_pending_is(uint64_t a) {
    uint64_t r = coop_rd_ptr(a + 0x1b8);
    if (!r) return 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS; k++)
            if (mir_of[i][k].state == REQUESTED && coop_rd_ptr((uint64_t)(uintptr_t)mir_of[i][k].handle) == r) return 1;
    return 0;
}
void coop_deleted_here(uint64_t a) { if (!coop_dkilled_has(a)) dkilled_put(a); }   // (asked again for one that declines: one entry of the 64)
void fuse_find_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    (void)key;
    FuseFind *f = arg;
    float q[3];
    if (f->n >= 4 || strcmp(nm, f->name) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) return;
    // (never one fused to another item, nor an object of the world that only has the name and lies there: this game's
    // made one, another player's copy, a placed one. By name and 1 m alone, a Link's own fused material and a stone
    // lying by were deleted with the stand-in's old item)
    Slot *cs;
    int ck, coop_obj_made_here(uint64_t actor), coop_actor_placed(uint64_t a);   // (below; coop_world.c)
    uint64_t on = coop_att_state(a) == 4 ? coop_link_actor(coop_att_comp(a) + 0x2f0) : 0;
    if ((on && on != f->item) || fused_own_has(a, nm) || copy_of(a, &cs, &ck) || coop_obj_made_here(a) || (!on && coop_actor_placed(a))) return;
    float dx = q[0] - f->at[0], dy = q[1] - f->at[1], dz = q[2] - f->at[2];
    if (dx * dx + dy * dy + dz * dz < (f->r2 > 0 ? f->r2 : 1.0f)) f->found[f->n++] = a;
}
static struct { double t; int owner; char name[40]; float p[3]; } afx[AFX_N];   // owner 0: this Link's
static int afx_n, afx_lost;
static struct { uint64_t actor; int awake_tick; float p[3]; } afx_seen[32];   // (p: where it was at the scan before)
static int is_attack_fx(const char *nm) {
    size_t n = strlen(nm);
    return is_beam(nm) || !strcmp(nm, "PlayerAttackGrave") || !strcmp(nm, "PlayerShockWave") ||
           !strncmp(nm, "PurificationWave", 16) || (!strncmp(nm, "Expand", 6) && n > 13 && !strcmp(nm + n - 13, "Field_Player"));
}
static void attack_fx_scan(uint64_t a, const char *nm, const float me_p[3]) {
    if (!players_audit_on() || !is_attack_fx(nm)) return;
    int32_t st = 0;
    float p[3];
    if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    int e = -1, free = -1;
    for (int i = 0; i < 32 && e < 0; i++) {
        if (afx_seen[i].actor == a) e = i;
        else if (free < 0 && (!afx_seen[i].actor || prop_tick - afx_seen[i].awake_tick > 60)) free = i;
    }
    if (st != 4) {   // (asleep, going away, or not ready: the next waking is a new one)
        if (e >= 0) afx_seen[e].actor = 0;
        return;
    }
    // (not seen awake in the scan before; or awake and 2 m or more from where it was: shot again from its pool while still
    // awake. A stand-in's wave pool held one actor, and the owner's third wave, 0.6 s after its second, reused it awake:
    // the stand-in shot it, and this scan noted nothing, coverage's build/survey-flock2)
    int woke = e < 0 || afx_seen[e].awake_tick < prop_tick - 1;
    if (!woke && e >= 0) {
        float dx = p[0] - afx_seen[e].p[0], dy = p[1] - afx_seen[e].p[1], dz = p[2] - afx_seen[e].p[2];
        woke = dx * dx + dy * dy + dz * dz >= 4.0f;
    }
    if (e < 0) e = free;
    if (e >= 0) afx_seen[e].actor = a, afx_seen[e].awake_tick = prop_tick, memcpy(afx_seen[e].p, p, 12);
    if (!woke) return;
    float d2 = coop_dist2(p, me_p);
    float dco = 1e18f;
    int near_owner[COOP_MAX_PLAYERS], nn = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        Slot *s = slot_at(i);
        if (slot_source(s) != SRC_NET || !slot_actor(s) || !coop_rd(slot_actor(s) + COOP_ACTOR_POS, r, 12)) continue;
        float q2 = coop_dist2(p, r);
        if (q2 < dco) dco = q2;
        if (q2 < 36) near_owner[nn++] = slot_net_id(s);
    }
    Slot *cs;
    int ck;
    // (a copy made here is another game's effect, and a grave shot here for a stand-in its owner's: never this Link's.
    // A note is this Link's or about the stand-ins near it, not both: in the second camp play both players cast at
    // once, each game noted its own grave about the other's stand-in too, and the audit matched each owner's grave
    // with the other game's own)
    // A PlayerAttackGrave or PlayerShockWave is told by its pool: this Link's own (grave_of, wave_of), or a stand-in's;
    // the Links may stand a metre apart, too near for distance to tell (the strike puts of the eleventh survey stood
    // both beside one enemy). Other names, and a grave while the Earthwake code is off, by distance.
    int copy = copy_of(a, &cs, &ck), own;
    uint64_t me_ch = coop_players_ew_channel(), me_w = wave_of(coop_player_actor());
    int wave = !strcmp(nm, "PlayerShockWave");
    if (!strcmp(nm, "PlayerAttackGrave") && me_ch) own = a == grave_of(me_ch - 0x378);
    else if (wave && me_w && (a == me_w || coop_players_standin_shot(a))) own = a == me_w;
    else {   // (a wave of neither pool is told by distance, and said: were this Link's own woken from another pool entry,
        // the pool test alone would note it about the stand-in, and the audit would find nothing missing)
        own = !copy && !coop_players_standin_shot(a) && d2 < 36 && d2 <= dco;
        static int said_w;
        if (wave && me_w && said_w++ < 10)
            rt_log("coop: wave: a PlayerShockWave %llx woke that is neither this Link's pool's (%llx) nor a stand-in's: told by distance, %s",
                   (unsigned long long)a, (unsigned long long)me_w, own ? "this Link's" : "about a stand-in");
    }
    double t = plat_now_ns() / 1e9;
    for (int k = -1; k < nn; k++) {
        int owner = k < 0 ? 0 : near_owner[k];
        if (k < 0 ? !own : own) continue;
        if (afx_n >= AFX_N) { afx_lost++; continue; }
        afx[afx_n].t = t, afx[afx_n].owner = owner, memcpy(afx[afx_n].p, p, 12);
        snprintf(afx[afx_n].name, sizeof afx[afx_n].name, "%s", nm);
        afx_n++;
    }
}
// This game's own shot effect (shot_effect_name: a fused material's field, the shock dome) waking, said once per waking,
// 40 lines: the one sign of them in a log, since none is sent (deny_pre) and so none is in the audit. A scripted run
// that fires an electric arrow in the rain tells by it that a dome was made, and by its
// distance whether it was sent (a made object is first seen within 6 m of its Link, the test dome 20 m: prop_fn).
// An entry is kept while its actor is awake (state 4) and seen by the scan, as attack_fx_scan keeps its own.
static void shot_effect_note(uint64_t a, const char *nm, const float me_p[3]) {
    static struct { uint64_t a; int awake_tick; } seen[32];
    static int said;
    int32_t st = 0;
    float p[3];
    Slot *cs;
    int ck;
    if (!shot_effect_name(nm) || copy_of(a, &cs, &ck) || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    int k = -1, free = -1;
    for (int i = 0; i < 32 && k < 0; i++)
        if (seen[i].a == a) k = i;
        else if (free < 0 && (!seen[i].a || prop_tick - seen[i].awake_tick > 60)) free = i;
    if (st != 4) {   // (asleep, going away, or not ready: its next waking is a new one)
        if (k >= 0) seen[k].a = 0;
        return;
    }
    int woke = k < 0 || seen[k].awake_tick < prop_tick - 1;   // (not seen awake in the scan before)
    if (k < 0 && (k = free) < 0) return;
    seen[k].a = a, seen[k].awake_tick = prop_tick;
    if (!woke || said++ >= 40) return;
    float d = coop_dist3(p, me_p);
    rt_log("coop: effect: this game's %s %llx woke %.1f m from this Link: not sent (each game makes its own or none)", nm,
           (unsigned long long)a, d);
}
static void prop_fn(uint64_t a, const char *nm, uint32_t key, int first, void *arg) {
    PropScan *ps = arg;
    attack_fx_scan(a, nm, ps->me);
    shot_effect_note(a, nm, ps->me);
    Slot *cs;
    int ck;
    {
        int late = gear_loose_long(a, nm, first);
        if (late) first = 1;
        const char *why = prop_skip_base(nm) && !late && !(coop_chest_name(nm) && coop_enemy_loot_noted(a, nm)) && !(coop_enemy_loot_ours(a, nm) && gear_loose(a, nm)) ? "its name is never sent (prop_skip)" : copy_of(a, &cs, &ck) ? "a copy of another game's object" : is_driven(a) ? "held at another game's report"
                          : coop_ent_ice_made(a, nm) ? "ice on water: each game makes its own"
                          // (any strike's blast, this game's own too: the element sync makes every strike in each game,
                          // so a mirrored one is a second blast at the same place. In build/storm-sync1 game A's second
                          // strike's blast, made beside a Bokoblin, was sent as "I made LightningStrike" and game B had
                          // its shown blast and the mirror's copy: three makes for two strikes)
                          : !strncmp(nm, "LightningStrike", 15) ? (coop_elem_shown_strike(a) ? "another game's lightning strike, shown here by the element sync" : "a lightning strike's blast, made in each game by the element sync")
                          : is_preview(a) ? "a preview" : old_item(a) ? "an old item" : coop_contraption_made(a) ? "a part of another player's contraption"
                          : coop_ent_is(a) ? "the device sync's" : blast_theirs(a, nm, NULL) ? "made here to go off for another game's" : cut_piece_made(a) ? "a piece of another game's tree cut, made here" : NULL;
        if (why) { coop_enemy_loot_refused(a, nm, why); return; }
    }
    for (int i = 0; i < 32; i++) if (my_arrows[i].actor == a && my_arrows[i].gen == coop_actor_id(a)) return;   // an arrow's fused material
    int32_t ast = 0;   // one going away (state 7..11) is not sent (a bomb after its blast, see arrow_copies)
    if (coop_rd(a + COOP_ACTOR_STATE, &ast, 4) && ast > 6 && !is_beam(nm)) { coop_enemy_loot_refused(a, nm, "going away"); return; }
    float p[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    // What a dying enemy of this game's dropped, and a weapon one let go of: this game's made object wherever it is
    // (coop_enemy_loot.c; the rules below kept every such weapon, and loot far from this Link, in this game alone).
    if (coop_enemy_loot_thrown(a)) return;   // (what a copy threw here: this game's own, gone when it rests)
    for (int i = 0; i < ADOPT_N; i++) if (adopt[i].actor == a && adopt[i].gen == coop_actor_id(a)) return;   // (what a copy dropped here by its owner's word: the copy of its owner's object to be, never this game's own: "A dropped weapon, once")
    // A copy of another game's object being made here runs before the mirror claims it, with no copy mark: one of a noted
    // drop's name beside its dropper took that drop's note. The tester's play of 2026-12-18: two Bokoblins died at one
    // spot, one in each game; game 2's Item_Enemy_77 note went to its copy of game 1's, which the mirror then claimed,
    // so game 2's own was never sent. Known by its create's pool record, it is left to the mirror's claim, and the note
    // waits for its own drop.
    if (copy_pending_is(a)) return;
    int loot = coop_enemy_loot_take(a, nm);
    if (!loot && !strncmp(nm, "Weapon_", 7) && coop_enemy_within(p, 3.0f)) return;   // an enemy's (in its hand, or just let go of)
    if (!loot && coop_enemy_holds(a)) return;   // coop_enemy_copy.c: held by an enemy, or fused to what one holds
    if (!loot && coop_enemy_young_near(p, 6.0f)) return;   // (or about to be: beside an enemy just made)
    float d2 = coop_dist2(p, ps->me);
    float dco = 1e18f;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        if (slot_actor(slot_at(i)) && coop_rd(slot_actor(slot_at(i)) + COOP_ACTOR_POS, r, 12)) {
            float e = coop_dist2(p, r);
            if (e < dco) dco = e;
        }
    }
    if (!loot && d2 > 400 && dco > 400) return;   // within 20 m of a Link, this one or a co-op one
    if (fuse_busy(a)) return;   // (fused to an item, or being fused: "A fused object")
    // The beam (is_beam): a pooled actor, reused, so not new to the key scan: taken as made by this Link whenever it is
    // awake (state 4) within 6 m and nearer it, with a new number each time it wakes, and forgotten when it sleeps.
    if (is_beam(nm)) {
        int32_t est = 0;
        coop_rd(a + COOP_ACTOR_STATE, &est, 4);
        int ie = -1;
        for (int i = 0; i < PROPS_N && ie < 0; i++) if (props[i].actor == a) ie = i;
        if (est != 4) {
            if (ie >= 0) props[ie].actor = 0;
            return;
        }

        if (ie < 0) {
            // within 6 m: this Link's. (Not "nearer it than a co-op Link" as other made objects: P1 standing in front of
            // P2 took P2's beams, which spawn 2.4 m ahead, for nobody's; a proxy makes no beam here, so any is ours.)
            if (d2 > 36) return;
            for (int i = 0; i < PROPS_N && ie < 0; i++) if (!props[i].actor) ie = i;
            if (ie < 0) return;
            memset(&props[ie], 0, sizeof props[ie]);
            props[ie].actor = a, props[ie].gen = coop_actor_id(a), props[ie].key = key, props[ie].made = 1, props[ie].born = prop_tick, props[ie].id = next_arrow_id++;
            snprintf(props[ie].name, sizeof props[ie].name, "%s", nm);
        }
        props[ie].seen = prop_tick, props[ie].near_me = 1;
        memcpy(props[ie].last, p, 12);
        return;
    }
    int e = -1, free = -1;
    for (int i = 0; i < PROPS_N && e < 0; i++) {
        // (an entry of another name or id at this address is another actor in a gone one's memory: the entry is let go,
        // so the new one is not sent under the old one's number; code review, 2026-11-06, and a placed crate in an old
        // crate's memory, the handed-over list of 2026-11-29)
        if (props[i].actor == a && (strcmp(props[i].name, nm) || props[i].gen != coop_actor_id(a))) props[i].actor = 0;
        if (props[i].actor == a) e = i;
        else if (free < 0 && (!props[i].actor || (prop_tick - props[i].seen > 30 && !props[i].made && !props[i].touched))) free = i;
    }
    if (e < 0) {
        // (full: one a Link moved that no Link is near is let go of, the longest unseen)
        if (free < 0)
            for (int i = 0; i < PROPS_N; i++)
                if (props[i].touched && props[i].far && !props[i].made && prop_tick - props[i].seen > 30 && (free < 0 || props[i].seen < props[free].seen)) free = i;
        if (free < 0) {
            static int said_full;
            if (!strncmp(nm, "SpObj_", 6) && said_full++ < 10) rt_log("coop: new %s here: the object table is full, not taken", nm);
            if (loot) coop_enemy_loot_refused(a, nm, "the object table was full");   // (a noted drop stays taken: asked again next time)
            return;
        }
        e = free;
        memset(&props[e], 0, sizeof props[e]);
        props[e].actor = a, props[e].gen = coop_actor_id(a), props[e].key = key, props[e].moved = -1000, memcpy(props[e].last, p, 12);
        snprintf(props[e].name, sizeof props[e].name, "%s", nm);
        if (loot && ps->n_cand < 32) ps->cand_loot[ps->n_cand] = 1, ps->cand[ps->n_cand++] = e;
        else if (first && d2 < 36) {
            ps->n_first_near++;
            // Nearer this Link than any stand-in: two Links on one spot each claimed nothing before that rule. A Zonai
            // device with no map placement that is no copy here can only have been made by this game (a capsule, the
            // pouch): it is this game's wherever the stand-in stands (plan 44.3, note 19: P2's stand-in stood by
            // three fans P1 made, and the third was nobody's and never sent).
            int mine = d2 < dco + 1 || (!strncmp(nm, "SpObj_", 6) && !coop_actor_placed(a));
            // (a tree is the map's and every game has it, and it runs only once it is touched, so it is first seen then.
            // Taken as made, the other game showed a second one on its own: "I made Obj_TreeBroadleaf_A_L", on that
            // tree's map placement to 0.4 mm, the tester's Hinox play, 2026-11-29. A stump is told with its tree's cut)
            // (nor is the trunk a giant pulled up, _Trunk_Aligned: made for its hand a moment before it is in it, so it was
            // taken as made within 6 m of this Link and shown beside the one the copy was given, "I made
            // Obj_TreeConiferous_A_01_Trunk_Aligned (number 3)", the tester's play of 2026-11-30. It is noted when let go)
            if (tree_whole(nm) || tree_stump(nm) || tree_aligned(nm)) mine = 0;
            // A thing made while this game plays an event (a quest's cart, a cutscene's prop) is its story's, made by the
            // game near this Link, not by this Link: left to this game unless a player holds it, when it becomes this
            // Link's made object as any held thing does (below). Before, one made within 6 m was taken as this Link's and
            // made in the other game, whose story never made it (docs/coop/story-moments.md "What a quest makes").
            // Counted.
            {
                static _Atomic uint32_t n_story_obj;
                if (mine && coop_story_event_playing() && !coop_hand_has(a, RECALL_SITE_KEYED) && !coop_link_lift_holds(a) && !coop_link_rides(a, nm)) {
                    uint32_t k = atomic_fetch_add(&n_story_obj, 1);
                    if (k < 40 || !((k + 1) % 100)) rt_log("coop: %s made %.1f m from this Link while this game plays an event: its story's, left to this game until a player holds it (%u so far)", nm, sqrtf(d2), k + 1);
                    mine = 0;
                }
            }
            if (mine && !copy_pending_near(p) && ps->n_cand < 32) ps->cand[ps->n_cand++] = e;
        }
        if (!strncmp(nm, "SpObj_", 6)) {   // (why a new Zonai device here is or is not a candidate: plan 47.3, note 22)
            static int said;
            if (said++ < 40)
                rt_log("coop: new %s here: first %d, %.1f m from this Link, %.1f m from a stand-in, placed %d, a copy pending near %d, candidates %d",
                       nm, first, sqrtf(d2), dco < 1e17f ? sqrtf(dco) : -1.0f, coop_actor_placed(a), copy_pending_near(p), ps->n_cand);
        }
    } else {
        // (a noted drop seen before it was taken, or taken and not made yet: a candidate again. And one made already as
        // this Link's before its note took it: report_props tells the note its number. A reserved drop's note takes its
        // actor only once it has run 70 frames past its bind (coop_enemy_loot.c pend_tick), and in the tour of
        // 2026-12-18, game B, a Fire Chuchu's jelly woke within that, about 1 m from this Link, and was made as object 1 by the
        // first-seen rule; its note was taken at the release and, with this entry made, never told, so it was given up
        // as "taken by the object mirror and never made" though game A had the copy)
        if (loot && (!props[e].made || !props[e].loot) && ps->n_cand < 32) ps->cand_loot[ps->n_cand] = 1, ps->cand[ps->n_cand++] = e;
        float dx = p[0] - props[e].last[0], dy = p[1] - props[e].last[1], dz = p[2] - props[e].last[2];
        if (dx * dx + dy * dy + dz * dz > 1e-4f) {
            props[e].moved = prop_tick, memcpy(props[e].last, p, 12);
            // Moved in this game: by this game's player only with a cause (plan 44.2 item 2; any move over 1 cm was
            // taken as this player's, and a spring the other player's stand-in stood on went to the wrong game: plan
            // 43, note 16). A placed object (a map placement, the same key in every game) is this player's when this
            // Link holds it, or when no co-op player's stand-in is within 3 m of it (a stand-in moves it in its own
            // game, which sends it). An object made at run time has a key of this game's alone: held here, it is taken
            // as this game's made object (sent by number), never sent by key.
            int held = coop_hand_has(a, RECALL_SITE_KEYED) || coop_link_lift_holds(a) || coop_link_rides(a, nm);   // (Ultrahand's grab or Recall's rewind, or this Link's own hands: coop_link_lift_holds)
            if (coop_actor_placed(a)) {
                // (nor one that settles as an area comes in about this Link, 600 ticks after a load or a travel, unless this Link is
                // at it: a thing made anew from the map went back there in the game that still had it where it was left)
                if (held || (dco > 9 && (d2 < 9 || prop_tick >= made_quiet_until))) props[e].touched = 1;
                if (held || d2 < 9) props[e].adopted = 0;   // (this Link's doing: this game's own word from here)
            } else if (held && !props[e].made && !coop_ctn_part(a))
                props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick - 10;
        }
    }
    // Nearer this Link, or as near within 1 m: two Links on one spot each claimed nothing (props test, 2026-11-05).
    props[e].seen = prop_tick, props[e].near_me = d2 < dco + 1;
}
static float near2_any(const float *q, const float *me_p) {   // squared distance to the nearest Link, this one or co-op
    float best = coop_dist2(q, me_p);
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        if (slot_actor(slot_at(i)) && coop_rd(slot_actor(slot_at(i)) + COOP_ACTOR_POS, r, 12)) {
            float e = coop_dist2(q, r);
            if (e < best) best = e;
        }
    }
    return best;
}
// ---- Objects fixed to an enemy. A fort Talus's two wooden boards (Obj_ShieldFenceWood_A_M_04): each placement's Phive
// ConstraintLink fixes it (Type Fixed, not breakable) to its Golem_Fort_A placement (Refer), and the Talus links to
// both (RespawnFlagSyncLink). These 12 placements are the map's only constraint links to an enemy (the Banc files of
// 1.4.3's MainField), and the only placements of the name. So each game's Talus carries its own boards: right in the
// copy's game only while the copy's body is where its owner's is. Sent as plain moved objects they were held to the
// sending game's place against the other's Talus (the enemy survey's Golem_Fort run, 2026-11-19: 1.46 m off while both
// Taluses got up), and a keyed send cannot name a board alike in both games (its key is where each game first saw it
// run). So the game that runs the Talus states each board's pose in the Talus's frame (its place and rotation, the
// actor's), named by the Talus's identity (coop_enemy_key) and the board's side (the lower or higher x in that frame);
// the game with the copy holds its own board there, in its copy's frame (set_driven, force_to). Which body of the Talus
// the constraint binds, so whether holding a board fights it, is not read [open]; the hold uses force_to's speed, as
// for a placed object another player moves.
typedef struct { const char *obj, *enemy; } FixKind;
static const FixKind fix_kinds[] = {{"Obj_ShieldFenceWood_A_M_04", "Enemy_Golem_Fort"}};
#define FIX_N 8
static struct { uint64_t enemy; uint32_t fold; uint64_t board[2]; int nb, kind, scan_tick, said_send, said_hold, sent_deck; uint64_t said_s[2]; } fixes[FIX_N];
static struct { uint64_t board, body; uint32_t id; int from, last, kf; char name[48]; } fix_held[FIX_N * 2];   // (for the audit's "held"; kf: its body made keyframed while held, its type before + 1)
static int fix_kind(const char *nm) {
    for (size_t i = 0; i < sizeof fix_kinds / sizeof *fix_kinds; i++) if (!strcmp(nm, fix_kinds[i].obj)) return (int)i;
    return -1;
}
static void local_of(uint64_t frame, uint64_t a, float lp[3], float lr[9]) {   // a's pose in frame's (R^T (p - P), R^T S)
    float p[3], r[9], q[3], s9[9];
    memset(lp, 0, 12), memset(lr, 0, 36);
    if (!coop_rd(frame + COOP_ACTOR_POS, p, 12) || !coop_rd(frame + COOP_ACTOR_ROT, r, 36) || !coop_rd(a + COOP_ACTOR_POS, q, 12) ||
        !coop_rd(a + COOP_ACTOR_ROT, s9, 36)) return;
    float d[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]};
    for (int j = 0; j < 3; j++) lp[j] = r[0 * 3 + j] * d[0] + r[1 * 3 + j] * d[1] + r[2 * 3 + j] * d[2];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) lr[i * 3 + j] = r[0 * 3 + i] * s9[0 * 3 + j] + r[1 * 3 + i] * s9[1 * 3 + j] + r[2 * 3 + i] * s9[2 * 3 + j];
}
// The frame a board is fixed in: its Talus's RigidBody_Fort, a kinematic body that follows the Talus's Fort bone and to
// which the board's constraint fixes it (research enemy/gaps/R48-rider-support-body.md 0.2: the Talus's actor frame, used
// first, moved 1.1 to 4.9 m against the deck in one turn), as the enemy sync finds it (coop_enemy_copy.c
// coop_enemy_deck_frame: the last of the Talus's bodies, RigidBody_Fort); the actor's frame when none is found.
// (on since its fifth repro at the fort Talus passed, 2026-11-20: boards within 0.03 to 0.04 m at the median, no two
// seconds running over 0.15 m; the first sent them in the actor's frame and picked two limb bodies.
// on in both games)
static int deck_of(uint64_t talus, uint64_t board, float P[3], float R[9]) {
    float q[3];
    if (coop_rd(board + COOP_ACTOR_POS, q, 12) && coop_enemy_deck_frame(talus, q, P, R)) return 1;
    return coop_rd(talus + COOP_ACTOR_POS, P, 12) && coop_rd(talus + COOP_ACTOR_ROT, R, 36) ? 0 : -1;
}
static void local_in(const float P[3], const float R[9], uint64_t a, float lp[3], float lr[9]) {   // a's pose in (P, R)
    float q[3], s9[9];
    memset(lp, 0, 12), memset(lr, 0, 36);
    if (!coop_rd(a + COOP_ACTOR_POS, q, 12) || !coop_rd(a + COOP_ACTOR_ROT, s9, 36)) return;
    float d[3] = {q[0] - P[0], q[1] - P[1], q[2] - P[2]};
    for (int j = 0; j < 3; j++) lp[j] = R[0 * 3 + j] * d[0] + R[1 * 3 + j] * d[1] + R[2 * 3 + j] * d[2];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) lr[i * 3 + j] = R[0 * 3 + i] * s9[0 * 3 + j] + R[1 * 3 + i] * s9[1 * 3 + j] + R[2 * 3 + i] * s9[2 * 3 + j];
}
typedef struct { const char *name; float at[3]; uint64_t found[4]; int n; } FixFind;
static void fix_find_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    (void)key;
    FixFind *ff = arg;
    float q[3];
    if (ff->n >= 4 || strcmp(nm, ff->name) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) return;
    float d2 = coop_dist2(q, ff->at);
    if (d2 < 15.f * 15.f) ff->found[ff->n++] = a;   // (9 m above, 6 m beside it on the map)
}
static int fix_board_ok(uint64_t a, const char *nm) {
    char n2[48];
    return a && coop_actor_live(a) && !strcmp(coop_actor_name(a, n2, sizeof n2), nm);
}
// Each tick: the enemies of each kind this game has, and their boards (looked for among every actor, at rest too,
// every 2 s until two are found).
static void fix_tick(void) {
    for (int f = 0; f < FIX_N; f++) {   // (gone, or another actor in its memory: let go)
        char nm[48];
        if (fixes[f].enemy && (!coop_actor_live(fixes[f].enemy) ||
                               strncmp(coop_actor_name(fixes[f].enemy, nm, sizeof nm), fix_kinds[fixes[f].kind].enemy, strlen(fix_kinds[fixes[f].kind].enemy))))
            memset(&fixes[f], 0, sizeof fixes[f]);
        for (int k = 0; k < fixes[f].nb; k++)
            if (!fix_board_ok(fixes[f].board[k], fix_kinds[fixes[f].kind].obj)) fixes[f].nb = 0, fixes[f].scan_tick = 0;
    }
    for (size_t kd = 0; kd < sizeof fix_kinds / sizeof *fix_kinds; kd++) {
        uint64_t en[FIX_N];
        int n = coop_enemy_list_named(fix_kinds[kd].enemy, en, FIX_N);
        for (int i = 0; i < n; i++) {
            int f = -1, free = -1;
            for (int k = 0; k < FIX_N && f < 0; k++) {
                if (fixes[k].enemy == en[i]) f = k;
                else if (free < 0 && !fixes[k].enemy) free = k;
            }
            if (f < 0 && (f = free) < 0) continue;
            if (!fixes[f].enemy) memset(&fixes[f], 0, sizeof fixes[f]), fixes[f].enemy = en[i], fixes[f].kind = (int)kd;
            uint64_t ha = 0;
            uint32_t hb = 0;
            fixes[f].fold = coop_enemy_key(en[i], &ha, &hb) ? (uint32_t)(ha ^ ha >> 32) & 0x3fffffffu : 0;
            if (fixes[f].nb >= 2 || (fixes[f].scan_tick && prop_tick - fixes[f].scan_tick < 120)) continue;
            fixes[f].scan_tick = prop_tick | 1;
            FixFind ff = {fix_kinds[kd].obj, {0, 0, 0}, {0}, 0};
            if (!coop_rd(en[i] + COOP_ACTOR_POS, ff.at, 12)) continue;
            coop_actors_all(fix_find_fn, &ff);
            if (ff.n > 2) ff.n = 2;   // (two on each fort Talus on the map)
            float x[2] = {0, 0}, lr[9], lp[3];
            // (side 0: the lower z in the enemy's frame; by x, as first written, the two differ by 7 cm and could be sorted
            // the other way round in the other game: research R48 0.7)
            for (int k = 0; k < ff.n; k++) local_of(en[i], ff.found[k], lp, lr), x[k] = lp[2];
            int swap = ff.n == 2 && x[1] < x[0];
            for (int k = 0; k < ff.n; k++) fixes[f].board[k] = ff.found[swap ? 1 - k : k];
            fixes[f].nb = ff.n;
            static int said;
            if (said++ < 12) rt_log("coop: fixed: %s %llx (identity %08x): %d of its %s found here (z %.2f and %.2f in its frame)", fix_kinds[kd].enemy,
                                    (unsigned long long)en[i], fixes[f].fold, ff.n, fix_kinds[kd].obj, swap ? x[1] : x[0], swap ? x[0] : x[1]);
        }
    }
}
// The game that runs the enemy: its boards, each in the enemy's frame, while within 20 m of a Link.
static int fix_report(const float me_p[3], CoopObj *out, int max) {
    int n = 0;
    for (int f = 0; f < FIX_N && n < max; f++) {
        if (!fixes[f].enemy || !fixes[f].fold || coop_enemy_role(fixes[f].enemy) != 1) continue;
        for (int k = 0; k < fixes[f].nb && n < max; k++) {
            float q[3], lp[3], lr[9];
            if (!coop_rd(fixes[f].board[k] + COOP_ACTOR_POS, q, 12) || near2_any(q, me_p) > 400) continue;
            float P[3], R[9];
            int deck = deck_of(fixes[f].enemy, fixes[f].board[k], P, R);
            if (deck < 0) continue;
            local_in(P, R, fixes[f].board[k], lp, lr);
            CoopObj *o = &out[n++];
            memset(o, 0, sizeof *o);
            o->id = COOP_OBJ_KEYED | fixes[f].fold << 1 | (uint32_t)k;
            snprintf(o->name, sizeof o->name, "%s", fix_kinds[fixes[f].kind].obj);
            o->flags = COOP_OBJ_ONENEMY | (deck == 1 ? COOP_OBJ_ONDECK : 0);
            memcpy(o->pos, lp, 12);
            coop_quat_unit_of_rot(lr, o->q);
            if (fixes[f].said_send < 8 && (fixes[f].said_send == 0 || (fixes[f].sent_deck != (deck == 1) && k == 0)))   // (the first, and each change of frame)
                fixes[f].said_send++, fixes[f].sent_deck = deck == 1, rt_log("coop: fixed: %s %08x side %d sent in its %s's %s frame (%.2f %.2f %.2f): this game runs the enemy", o->name, fixes[f].fold, k,
                       fix_kinds[fixes[f].kind].enemy, deck == 1 ? "deck body's" : "actor's", lp[0], lp[1], lp[2]);
        }
    }
    return n;
}
// The game with the copy: its own board held where the owner's is in the copy's frame.
// A board held on a copy's deck moves as its owner's does only if nothing else moves it: its placement's Fixed
// constraint binds it to the deck (research R48 0.1), and force_to drives a dynamic body by velocity toward the place,
// so the constraint and the hold met between the board's own rest and the owner's place [seen: in the fort Talus repro
// of 2026-11-20, game B's board sat 0.18 to 0.20 m off its owner's place on the deck for many seconds under a hold
// that asks 1 m/s for that gap; and at each change of owner, the new owner's board stood up to 0.4 m off its earlier
// place on the deck for a second or two while the copy's stayed at its own]. So while a board is held, its body is
// made keyframed, as a copy's main body is made static (main+0xae4300, the game's own motion-type call), which a
// constraint does not move and which follows the hold's velocities exactly; its own type comes back once it is not
// held (the enemy this game's again, or no longer stated).
// Any type but keyframed is made keyframed, a static body too, and a hold that finds its body not keyframed makes it so
// again whatever this game did before: in the survey gate's fort Talus record (batch 3, main d4018200) each game that
// became a copy again after a change of owner held its boards off its owner's place by 1.2 m (A, 17 s) and 0.7 to 3.6
// m (B, 5 and 7 s), with no "held keyframed" line, where its first copy spells had made them keyframed and held them
// within centimetres: the hold drove a body whose Fixed constraint pulled it back [seen: the records; read: this file,
// where only a dynamic body was made keyframed and only once per hold entry, and the release cleared the entry silently
// when the body was no longer keyframed]. The body's type is in the once-a-second board line.
static void fix_held_release(Cpu *c) {
    for (int k = 0; k < FIX_N * 2; k++) {
        if (!fix_held[k].kf || prop_tick - fix_held[k].last <= 2) continue;
        char nm[48];
        int ok = fix_board_ok(fix_held[k].board, fix_held[k].name), ty = ok ? coop_body_type(fix_held[k].body) : -1;
        static int said;
        if (ok && ty == 1) {
            coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_MOTION_TYPE, fix_held[k].body, (uint64_t)(fix_held[k].kf - 1), 0, 0);
            if (said++ < 24) rt_log("coop: fixed: %s %llx not held: its body's type %d again", coop_actor_name(fix_held[k].board, nm, sizeof nm), (unsigned long long)fix_held[k].board, fix_held[k].kf - 1);
        } else if (said++ < 24)   // (its type changed by something else meanwhile, or the board gone: left as it is)
            rt_log("coop: fixed: %s %llx not held: its body's type was %d already (%s), left", ok ? coop_actor_name(fix_held[k].board, nm, sizeof nm) : "a board", (unsigned long long)fix_held[k].board, ty,
                   ok ? "not keyframed" : "no longer a board here");
        fix_held[k].kf = 0;
    }
}
static void fix_receive(Cpu *c) {
    fix_held_release(c);
    static int said_none;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        if (slot_state(slot_at(i)) != LIVE || slot_source(slot_at(i)) != SRC_NET) continue;
        for (int j = 0; j < COOP_OBJS; j++) {
            const CoopObj *o = &obj_peer[i].objs_want[j];
            if (!(o->flags & COOP_OBJ_ONENEMY) || !(o->id & COOP_OBJ_KEYED)) continue;
            uint32_t fold = o->id >> 1 & 0x3fffffffu;
            int side = (int)(o->id & 1), f = -1;
            for (int k = 0; k < FIX_N && f < 0; k++) if (fixes[k].enemy && fixes[k].fold == fold && !strcmp(fix_kinds[fixes[k].kind].obj, o->name)) f = k;
            if (f < 0 || side >= fixes[f].nb || coop_enemy_role(fixes[f].enemy) != 2) {
                if (said_none++ < 20)
                    rt_log("coop: fixed: player %d's %s %08x side %d not held here: %s", slot_net_id(slot_at(i)), o->name, fold, side,
                           f < 0 ? "no enemy of that identity here" : side >= fixes[f].nb ? "its board not found here" : "the enemy is not a copy here");
                continue;
            }
            float p[3], r[9], lr[9], w[9], at[3], pn[3], rn[9];
            uint64_t b = fixes[f].board[side];
            int deck = deck_of(fixes[f].enemy, b, p, r);   // (the frame it was stated in: the copy's own deck body, or the actor's)
            memcpy(pn, p, 12), memcpy(rn, r, 36);
            if (deck == 1) {   // (held to the deck as drawn this frame; measured against it as drawn last frame: coop_enemy_ride.c deck_now)
                if (!coop_enemy_deck_frame_now(fixes[f].enemy, p, r, pn, rn)) memcpy(p, pn, 12), memcpy(r, rn, 36);
            }
            if (deck < 0 || (deck == 1) != !!(o->flags & COOP_OBJ_ONDECK)) {   // (another frame than the one stated: not held, rather than held wrong)
                static int said_frame;
                if (deck >= 0 && said_frame++ < 20) rt_log("coop: fixed: player %d's %s %08x side %d not held here: stated in its %s frame, which this game %s", slot_net_id(slot_at(i)), o->name, fold, side,
                                                          o->flags & COOP_OBJ_ONDECK ? "deck body's" : "actor's", o->flags & COOP_OBJ_ONDECK ? "does not find" : "would not use");
                continue;
            }
            coop_rot_of_quat(o->q, lr);
            for (int a = 0; a < 3; a++) {
                at[a] = p[a] + r[a * 3 + 0] * o->pos[0] + r[a * 3 + 1] * o->pos[1] + r[a * 3 + 2] * o->pos[2];
                for (int k = 0; k < 3; k++) w[a * 3 + k] = r[a * 3 + 0] * lr[0 * 3 + k] + r[a * 3 + 1] * lr[1 * 3 + k] + r[a * 3 + 2] * lr[2 * 3 + k];
            }
            float wq[4];
            coop_quat_unit_of_rot(w, wq);
            {   // (once a second, a board held in its deck body's frame: where it is in that frame before this frame's hold,
                // against where its owner's stands there; check.py boards_judged)
                uint64_t sec = plat_now_ns() / 1000000000ull;
                if (deck == 1 && fixes[f].said_s[side] != sec) {
                    float cp[3], cr[9];
                    fixes[f].said_s[side] = sec;
                    local_in(pn, rn, b, cp, cr);
                    uint64_t bd0 = coop_main_body(b);
                    int hk = -1;
                    for (int k = 0; k < FIX_N * 2 && hk < 0; k++) if (fix_held[k].board == b) hk = k;
                    rt_log("coop: fixed: board: %08x side %d (copy) at %.3f %.3f %.3f in its deck frame, its owner's %.3f %.3f %.3f; its body's type %d, %s", fold, side, cp[0], cp[1], cp[2], o->pos[0], o->pos[1], o->pos[2],
                           coop_body_type(bd0), hk >= 0 && fix_held[hk].kf ? "made keyframed here" : "not made keyframed here");
                }
            }
            set_driven(b);
            force_to(c, b, at, wq);
            int h = -1, free = 0;
            for (int k = 0; k < FIX_N * 2 && h < 0; k++) {
                if (fix_held[k].board == b) h = k;
                else if (fix_held[k].last < fix_held[free].last) free = k;
            }
            if (h < 0) h = free;
            if (fix_held[h].board != b) fix_held[h].kf = 0;
            fix_held[h].board = b, fix_held[h].id = o->id, fix_held[h].from = slot_net_id(slot_at(i)), fix_held[h].last = prop_tick;
            if (deck == 1) {   // (keyframed while held: above; again whenever its body is found not keyframed)
                uint64_t bd = coop_main_body(b);
                int ty = coop_body_type(bd);
                if (ty == 0 || ty == 2) {
                    coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_MOTION_TYPE, bd, 1, 0, 0);
                    if (!fix_held[h].kf || fix_held[h].body != bd) fix_held[h].kf = ty + 1;   // (its own type, put back once it is not held: the first one found)
                    fix_held[h].body = bd;
                    static int said;
                    if (said++ < 24) rt_log("coop: fixed: %s %08x side %d held keyframed (its body's type was %d)", o->name, fold, side, ty);
                }
            }
            snprintf(fix_held[h].name, sizeof fix_held[h].name, "%s", o->name);
            if (!fixes[f].said_hold++)
                rt_log("coop: fixed: player %d's %s %08x side %d held here in its copy %llx's frame, at %.2f %.2f %.2f", slot_net_id(slot_at(i)), o->name, fold, side,
                       (unsigned long long)fixes[f].enemy, at[0], at[1], at[2]);
        }
    }
}
// (audit) the world place of a board this game sends, by its id (0: none)
uint64_t fix_board_of(uint32_t id) {
    uint32_t fold = id >> 1 & 0x3fffffffu;
    for (int f = 0; f < FIX_N; f++)
        if (fixes[f].enemy && fixes[f].fold == fold && (int)(id & 1) < fixes[f].nb) return fixes[f].board[id & 1];
    return 0;
}
static void prop_bound_fn(uint64_t a, void *arg) {   // (an item this game's auto placement made, at rest: coop_enemy_loot_bound)
    char nm[48];
    float p[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    coop_actor_name(a, nm, sizeof nm);
    prop_fn(a, nm, coop_world_actor_key(a, nm, p), 1, arg);
}
static void fuse_own(int e);   // ("A fused object", below)
int report_props(uint64_t me, CoopObj *out, int max) {
    prop_tick++;
    static PropScan ps;
    memset(&ps, 0, sizeof ps);
    if (!coop_rd(me + COOP_ACTOR_POS, ps.me, 12)) return 0;
    coop_actors_keyed(prop_fn, &ps);
    coop_enemy_loot_bound(prop_bound_fn, &ps);   // (coop_enemy_loot.c: the auto placement's items, at rest too)
    fix_tick();   // (the objects fixed to an enemy, above)
    const float *me_p = ps.me;
    // More at once: a load or a streamed-in area, the world's own. A glider made 6+ at once (its parts): 20. And none
    // for 10 s after this Link moved more than 30 m in a tick or became another actor (a warp or a load: the area
    // comes in over several seconds, a few at a time).
    static uint64_t last_me;
    static float last_p[3];
    float jump = (ps.me[0] - last_p[0]) * (ps.me[0] - last_p[0]) + (ps.me[1] - last_p[1]) * (ps.me[1] - last_p[1]) +
                 (ps.me[2] - last_p[2]) * (ps.me[2] - last_p[2]);
    if (me != last_me || jump > 30 * 30) made_quiet_until = prop_tick + 600;
    last_me = me, memcpy(last_p, ps.me, 12);
    if (ps.n_cand && !(ps.n_first_near <= 20 && frame_step_world_us() > 20000000 && prop_tick >= made_quiet_until)) {
        static int said;   // (which test kept new objects from being this game's: note 19)
        if (said++ < 20) rt_log("coop: %d new objects near this Link (the first a %s) not taken as made here: %d new at once (20 at most), world time %.1f s (20 s at least), %s",
                                ps.n_cand, props[ps.cand[0]].name, ps.n_first_near, frame_step_world_us() / 1e6, prop_tick < made_quiet_until ? "within 10 s of a warp or load" : "no warp");
    }
    // (the paraglider whenever it is a candidate: its actor is new the first time it is opened and is kept and used
    // again; opened within the first 20 s after a load it was not taken, was never new again, and the other game
    // showed a stand-in gliding with nothing over it for the rest of the session, a play session, 2026-11-14)
    int take_all = ps.n_first_near <= 20 && frame_step_world_us() > 20000000 && prop_tick >= made_quiet_until;
    for (int i = 0; i < ps.n_cand; i++) {
        int e = ps.cand[i];
        // (a noted drop as well, a load or a warp or not: it is known to be this game's, coop_enemy_loot.c)
        if (props[e].made) {   // (made already, as this Link's: a drop all the same, its record told)
            if (ps.cand_loot[i] && !props[e].loot) {
                props[e].loot = 1, props[e].drop = coop_enemy_loot_made(props[e].actor, props[e].id);
                if (coop_chest_name(props[e].name)) coop_chest_own(props[e].actor, props[e].id);
            }
            continue;
        }
        // (a noted drop is loose for sure. Called made at once, an attachment stayed made while it was fused, and when a
        // stand-in's item was taken off, the horn knocked off it was sent as this game's, as on 2026-11-08)
        if (take_all && !ps.cand_loot[i] && fused_name(props[e].name)) { props[e].fuse_wait = prop_tick; continue; }
        if (take_all || ps.cand_loot[i] || !strncmp(props[e].name, "Parasail", 8)) props[e].made = 1, props[e].born = prop_tick, props[e].id = next_arrow_id++;
        if (ps.cand_loot[i] && props[e].made) {
            props[e].loot = 1, props[e].drop = coop_enemy_loot_made(props[e].actor, props[e].id);
            if (coop_chest_name(props[e].name)) coop_chest_own(props[e].actor, props[e].id);
        }
    }
    int n = 0;
    for (int e = 0; e < PROPS_N && n < max; e++) {
        if (!props[e].actor) continue;
        if (props[e].fuse_wait) {
            if (!prop_alive(e) || coop_att_state(props[e].actor)) props[e].fuse_wait = 0;   // (an attachment, or gone)
            else if (prop_tick - props[e].fuse_wait >= 60) props[e].fuse_wait = 0, props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick - 10;
        }
        if ((props[e].made || props[e].touched) && coop_fuse_mine(props[e].actor) && prop_alive(e)) {
            fuse_own(e);
            continue;
        }
        if ((props[e].made || props[e].touched) && props[e].seen != prop_tick) {
            // At rest it runs no calc and leaves the live list; it is still there until the game takes it away
            // (state 7..11) or the memory holds another actor. Sent while within 20 m of a Link (this one or a co-op
            // one: a glider flown 20 m from its maker with the other Link on it went away under that Link, ride
            // test at 5 m/s); one this Link moved is forgotten beyond that, or once another player moves it.
            char nm[48];
            float q[3];
            if (is_beam(props[e].name) || shot_effect_name(props[e].name)) {   // a beam out of the live list has ended (asleep or going away)
                props[e].actor = 0;
                continue;
            }
            if (!coop_actor_live(props[e].actor) || props[e].gen != coop_actor_id(props[e].actor) ||
                strcmp(coop_actor_name(props[e].actor, nm, sizeof nm), props[e].name)) { props[e].actor = 0; continue; }
            if (!props[e].made && is_driven(props[e].actor)) { props[e].touched = 0; continue; }
            // (and a Star Fragment, Item_Ore_J, a star's drop where it lands, often hundreds of metres off: sent from there too)
            // (the star's and the fragment's only while the stars' sync is on: off, a fragment is a drop as any, 100 m)
            int starish = (!strcmp(props[e].name, COOP_STAR_NAME) || !strcmp(props[e].name, "Item_Ore_J"));
            float reach = !props[e].loot ? 20.0f : starish && props[e].name[0] == 'F' ? STAR_SEND_M
                          : starish || !strncmp(props[e].name, "Obj_SkyFallenBox", 16) ? SKY_SEND_M : LOOT_SEND_M;
            int far = !coop_rd(props[e].actor + COOP_ACTOR_POS, q, 12) || fminf(near2_any(q, me_p), near2_net(q)) > reach * reach;
            // (one this Link moved is told of again when a Link comes near it, while this game has it: forgotten as the Links
            // walked off, it stood at its old place for the player who came to it next. "Two games and one placed thing")
            if (far && !props[e].made && !props_stays_moved(props[e].actor, props[e].name)) props[e].touched = 0;
            props[e].far = far;
            if (far && props[e].loot && !(props[e].said_why & 1)) {
                props[e].said_why |= 1;
                rt_log("coop: drop %s (number %08x) at rest over %.0f m from every Link: not sent while it is", props[e].name, props[e].id, reach);
            }
            if (far) continue;
        } else if (props[e].seen != prop_tick) continue;
        Slot *cs;
        int ck;
        uint32_t id = 0;
        // (prop_skip for a moved one too: a world wheel fused to a shield, sent as moved before it was known fused,
        // went on being sent, and the other game dragged its own full-size wheel along with the proxy; the tester's
        // session, 2026-11-06)
        if (fuse_busy(props[e].actor) && !coop_enemy_holds(props[e].actor)) {   // (fused, and not to this Link's gear: a stand-in's, no loose object of this game's any more)
            if (coop_att_state(props[e].actor) == 4) props[e].actor = 0;
            continue;
        }
        if (!props[e].made && prop_skip_base(props[e].name)) { props[e].touched = 0; continue; }
        if (props[e].made && shot_effect_name(props[e].name)) {   // (one asleep or going away has ended)
            int32_t est = 0;
            if (!coop_rd(props[e].actor + COOP_ACTOR_STATE, &est, 4) || est != 4) { props[e].actor = 0; continue; }
        }
        if (props[e].made) {
            if ((prop_tick - props[e].born < 10 && !is_beam(props[e].name)) ||
                (prop_skip_base(props[e].name) && !(props[e].loot && coop_chest_name(props[e].name)) && !gear_loose(props[e].actor, props[e].name))) continue;   // a copy made here is known by now; gear worn again (the beam at once: it is short)
            if (copy_of(props[e].actor, &cs, &ck)) { props[e].made = 0; continue; }
            if (props[e].drop && in_my_gear(props[e].actor)) drop_gone_put(props[e].id);   // (picked up into a hand: no delete says so)
            id = props[e].id;
        } else if (props[e].touched)
            id = obj_keyed_id(props[e].key);
        if (!id) continue;
        {   // A part of a build, or a device followed here, is the contraption core's: sent as the build (plan 44.2 item 1;
            // sent as an object too, the other game moved its part to this game's place while running the build, and the
            // two games chased each other's places: plan 43, note 15). Sent again once it is a plain object.
            if (coop_ctn_part(props[e].actor) || coop_ctn_follows(props[e].actor)) {
                if (!props[e].made) props[e].touched = 0;
                continue;
            }
        }
        {   // What an enemy holds, or what is fused to that, is its enemy's (coop_enemy_copy.c): not sent while it is, even
            // when it was sent before it was taken into the hand or fused (a new enemy's gem is made a moment before).
            // A drop (loot) is held only when it is in one of the enemy's slots or fused to what is in one
            // (coop_enemy_in_hand). The held set also lists the projectiles an enemy's Shooter keeps ready, which no
            // drop is; one listed only so is sent all the same, and says so once. (In build/drops-far2 and drops-far3
            // a boss's dropped horn was taken as in the hand, by this test too, of the one archer that had fused an
            // ElectricalFruit to its arrow and never picked the horn up, and the other game never showed it [guess: a
            // link left to the fruit, whose memory the horn took]; open, history/PLAN.md "Drops in both games wherever they lie")
            uint64_t lh = props[e].loot && coop_enemy_holds(props[e].actor) ? coop_enemy_holder(props[e].actor) : 0;
            int loot_shot = lh && !coop_enemy_in_hand(props[e].actor, lh);
            if (loot_shot && !(props[e].said_why & 4)) {
                char hn[48] = "?";
                coop_actor_name(lh, hn, sizeof hn);
                props[e].said_why |= 4;
                rt_log("coop: drop %s (number %08x) is listed by the enemy %s %llx in no slot (among its Shooter's ready projectiles): sent as a drop all the same",
                       props[e].name, props[e].id, hn, (unsigned long long)lh);
            }
            if (!loot_shot && coop_enemy_holds(props[e].actor)) {
                if (!props[e].made) props[e].touched = 0;
                if (props[e].loot && !(props[e].said_why & 2)) {   // (a drop made here and in an enemy's hand again: by whom)
                    uint64_t h = coop_enemy_holder(props[e].actor);
                    char hn[48] = "?";
                    if (h) coop_actor_name(h, hn, sizeof hn);
                    props[e].said_why |= 2;
                    rt_log("coop: drop %s (number %08x) is held by the enemy %s %llx: not sent while it is", props[e].name, props[e].id, hn, (unsigned long long)h);
                    coop_enemy_loot_held(props[e].actor, props[e].id, props[e].name, hn);
                }
                continue;
            }
        }
        CoopObj *o = &out[n];
        float r[9];
        if (!coop_rd(props[e].actor + COOP_ACTOR_POS, o->pos, 12) || !coop_rd(props[e].actor + COOP_ACTOR_ROT, r, 36)) continue;
        // A part made by an Autobuild is not sent as a plain object while the contraption core is on: in a build it
        // is the core's, and loose it is dying (the game kills a part broken off an Autobuilt build). Sent, the other
        // game made a copy of the dying part and made it again each time it went: a live fan flying off (plan 37,
        // note 13).
        {
            if (coop_actor_imaginary(props[e].actor)) continue;
            // (nor a device's own beam: every game's copy of the device fires its own, and the copy of the owner's
            // beam, made and destroyed beside it, is a candidate for the emitters that stayed dark, plan 37 note 14)
            if (!strcmp(props[e].name, "BeamosBeam")) continue;
        }
        o->id = id;
        coop_actor_name(props[e].actor, o->name, sizeof o->name);
        o->ex = 0, o->att[0] = 0, o->life = o->att_life = 0;
        if (!strncmp(o->name, "Weapon_", 7)) {   // (its durability and its modifier: a pick-up of the copy is of the same weapon)
            int lw = coop_life_of(props[e].actor);
            o->life = lw > 0 ? lw : 0, o->ex = weapon_ex(props[e].actor);
        }
        if (!strncmp(o->name, "Weapon_", 7)) {   // ("A fused object lying in the world")
            uint64_t at = coop_gear_attachment(props[e].actor);
            if (at && coop_actor_name(at, o->att, sizeof o->att)[0]) {
                int lw = coop_life_of(props[e].actor), la = coop_life_of(at);
                o->life = lw > 0 ? lw : 0, o->att_life = la > 0 ? la : 0;
            } else o->att[0] = 0;
        }
        o->flags = coop_actor_imaginary(props[e].actor) ? COOP_OBJ_AUTOBUILT : 0;   // (its copy taken apart by accident is made again: arrow_copies)
        if (props[e].made && props[e].drop) o->flags |= COOP_OBJ_DROP;
        else if (props[e].made && !props[e].loot && put_item(o->name) && !(o->flags & COOP_OBJ_AUTOBUILT) && !shot_arrow(o->name)) o->flags |= COOP_OBJ_STAYS;
        // The paraglider: sent in its Link's frame, so the other games hold it over the proxy as they show it (sent as
        // a world place it would trail the proxy, as a nocked arrow did).
        float lp[3], lr[9];
        if (!strncmp(o->name, "Parasail", 8)) {   // sent only while open: closed, it sleeps (state 6) far off (glide.txt)
            int32_t gst = 0;
            if (!coop_rd(props[e].actor + COOP_ACTOR_STATE, &gst, 4) || gst != 4) continue;
        }
        if (!strncmp(o->name, "Parasail", 8) && coop_rd(me + COOP_ACTOR_POS, lp, 12) && coop_rd(me + COOP_ACTOR_ROT, lr, 36)) {
            float d[3] = {o->pos[0] - lp[0], o->pos[1] - lp[1], o->pos[2] - lp[2]}, rl[9];
            for (int j = 0; j < 3; j++) o->pos[j] = lr[0 * 3 + j] * d[0] + lr[1 * 3 + j] * d[1] + lr[2 * 3 + j] * d[2];
            for (int a = 0; a < 3; a++)
                for (int b = 0; b < 3; b++) rl[a * 3 + b] = lr[0 * 3 + a] * r[0 * 3 + b] + lr[1 * 3 + a] * r[1 * 3 + b] + lr[2 * 3 + a] * r[2 * 3 + b];
            memcpy(r, rl, sizeof rl);
            o->flags |= COOP_OBJ_ONLINK;
        }
        coop_quat_unit_of_rot(r, o->q);
        static int said;
        if (!props[e].said && said < 60) {
            props[e].said = 1, said++;
            rt_log("coop: %s %s (%s %08x)", props[e].made ? "I made" : "I move", o->name, props[e].made ? "number" : "key",
                   props[e].made ? props[e].id : props[e].key);
        }
        if (o->flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS)) away_listed(e, o);
        n++;
    }
    n = away_list(out, n, max);   // ("A drop whose owner goes away")
    n += fix_report(me_p, out + n, max - n);   // (the objects fixed to an enemy this game runs, in its frame)
    return n;
}
// (the key and the name: by key alone, another actor with that key was taken, then refused for its name every scan,
// and forced to the place meanwhile; code review, 2026-11-06)
void keyfind_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    KeyFind *kf = arg;
    for (int i = 0; i < kf->n; i++)
        if (kf->key[i] == (key & ~COOP_OBJ_KEYED) && !kf->actor[i] && (!kf->name[i] || !strcmp(kf->name[i], nm)) && !coop_is_copy(a)) kf->actor[i] = a;   // 31 bits sent (a copy made where the thing first stood has its key: taken for it, it was deleted and made again in turn)
}
// Keys found here, kept while their actor still has that name: the scan of every actor runs only for new keys, and
// an object once moved here is no longer where its key says.
static struct { uint32_t key, gen; uint64_t actor; char name[48]; float pos[3], q[4], rep[3]; int last, from, rep_from, changed, rest; } key_found[128];   // (rep..changed: key_reported)
static int key_is(int k, uint64_t a) { return a && key_found[k].actor == a && key_found[k].gen == coop_actor_id(a); }
static uint64_t key_cached(uint32_t key, const char *name) {
    for (int i = 0; i < 128; i++)
        if (key_found[i].actor && key_found[i].key == key) {
            char nm[48];
            if (coop_actor_live(key_found[i].actor) && key_is(i, key_found[i].actor) &&
                !strcmp(coop_actor_name(key_found[i].actor, nm, sizeof nm), key_found[i].name) && !strcmp(nm, name))
                return key_found[i].actor;
            key_found[i].actor = 0;
        }
    return 0;
}
// The rotation that takes rb to ra (ra * rb^T) as axis * angle, in w; 0 for none.
// A placed object another player moves goes where they have it: by speed, so what stands on it is carried smoothly
// (teleported every tick, a Link standing on it jiggled heavily, the tester's autobuild test, 2026-11-05): the speed
// from the last place sent to this one, plus a fifth of a second's worth of the gap to where it is; teleported
// (COOP_FORCE_MATRIX) when it is more than 0.5 m off or has no physics body.
void force_to(Cpu *c, uint64_t a, const float pos[3], const float q[4]) {
    static struct { uint64_t actor; float pos[3], rot[9]; int64_t us; } last[128];
    float p[3], ar[9], r[9];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_ROT, ar, 36)) return;
    if (fuse_busy(a)) return;   // (fused to an item here, or being fused: this game's own placed one, while another player moved it)
    // far from every player (coop_far.c): not moved, the game's own (a placed object is never deleted for it)
    if (coop_far_from_players(p)) {
        static int said;
        if (said++ < 20) rt_log("coop: far: a placed object (%llx) is %.0f m from every player: not moved", (unsigned long long)a, coop_far_nearest(p));
        return;
    }
    coop_rot_of_quat(q, r);
    int k = 0, free = -1;
    int64_t now = frame_step_world_us();
    // (an entry not used for 1 s is free again: kept for good, after 128 objects new ones took each other's places
    // and were teleported each time instead of moved by speed; code review, 2026-11-06)
    for (; k < 128 && last[k].actor != a; k++) if (free < 0 && (!last[k].actor || now - last[k].us > 1000000)) free = k;
    if (k == 128) k = free >= 0 ? free : (int)((a >> 4) & 127), last[k].actor = a, last[k].us = 0;
    if (last[k].us == now) return;   // the tick runs twice at one world time: once a frame
    float dt = last[k].us ? (float)(now - last[k].us) / 1e6f : 0;
    float dx = p[0] - pos[0], dy = p[1] - pos[1], dz = p[2] - pos[2];
    uint64_t body = coop_main_body(a);
    if (!body || dx * dx + dy * dy + dz * dz > 0.25f || dt <= 0 || dt > 0.5f) {
        if (dx * dx + dy * dy + dz * dz >= 4e-4f || !body) {
            _Alignas(16) float m[12];
            for (int row = 0; row < 3; row++) {
                for (int j = 0; j < 3; j++) m[row * 4 + j] = r[row * 3 + j];
                m[row * 4 + 3] = pos[row];
            }
            coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, a, (uint64_t)(uintptr_t)m, 0, 0);
            // (an object at rest runs no update, where ForceSetMatrix takes: its body and place set at once too; a
            // rock part held at another's report stayed 12 m off, the sync audit, 2026-11-06)
            if (body && dx * dx + dy * dy + dz * dz > 0.09f) {
                coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_TRANSFORM, body, (uint64_t)(uintptr_t)m, 0, 0);
                memcpy((void *)(uintptr_t)(a + COOP_ACTOR_POS), pos, 12);
            }
        }
    } else {
        float wf[3], wc[3];
        coop_rot_delta(r, last[k].rot, wf), coop_rot_delta(r, ar, wc);
        _Alignas(16) float v[4] = {(pos[0] - last[k].pos[0]) / dt - dx * 5, (pos[1] - last[k].pos[1]) / dt - dy * 5,
                                   (pos[2] - last[k].pos[2]) / dt - dz * 5, 0};
        _Alignas(16) float w[4] = {wf[0] / dt + wc[0] * 5, wf[1] / dt + wc[1] * 5, wf[2] / dt + wc[2] * 5, 0};
        coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)v, 0, 0);
        coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_ANGULAR_VELOCITY, body, (uint64_t)(uintptr_t)w, 0, 0);
    }
    memcpy(last[k].pos, pos, 12), memcpy(last[k].rot, r, 36), last[k].us = now;
}
static void props_hold(Cpu *c);
static int key_yields(uint64_t a, int theirs, int from);
static int part_or_followed(uint64_t a) {
    return coop_ent_is(a) || coop_ctn_part(a) || coop_ctn_follows(a);
}
static int my_report(uint64_t a) {   // this game sends a as moved
    for (int e = 0; e < PROPS_N; e++) if (prop_is(e, a)) return props[e].touched && !props[e].made;
    return 0;
}
// A placed object that breaks under a blow and that destroy_watch tells: a tree, a crate (Kibako*), a barrel (any name
// with Barrel: Barrel, BarrelBomb*, DgnObj_*Barrel*), an ore deposit (Obj_Mineral*), a breakable boulder
// (Obj_RockBroken*), a cracked cave wall that a bomb opens (WallCrack, that name alone: the Hyrule Castle tower's
// TwnObj_HyruleCity_Tower_WallCrack_A_01 is another actor, not read). The families were read from the RomFS's actor
// packs; none falls under deny_name, deny_prefix or prop_skip's fixed names, so each passes destroy_apply and
// glog_name_ok on arrival. Not a switch, crystal, door, Korok target or NPC: a copy's blow on those is kept, as before
// (the lead's review of d655a261d).
// WallCrack (the tester's play, 2026-12-17): game 1's bomb broke one 23.5 m from its Link and game 2's stayed whole. Its
// death made its drops through coop_enemy_loot.c's drop hook, which hands the dropper to coop_players_broke, and that told
// nothing for a name not on this list; the watch of placed objects reaches 20 m. On the list it is told from the drop
// however far, a copy's blow on it is refused (coop_contact.c contacts_filter), and a blast set off here on another
// game's word leaves it to that game (coop_contact.c blast_breakables), as for a boulder.
int coop_obj_breakable(const char *nm) {
    return nm && (tree_whole(nm) || !strncmp(nm, "Kibako", 6) || strstr(nm, "Barrel") || !strncmp(nm, "Obj_Mineral", 11) || !strncmp(nm, "Obj_RockBroken", 14) ||
                  !strcmp(nm, "WallCrack"));
}
static void fuse_off_seen(uint64_t a, uint32_t kind);   // ("A fused material going off", below)
void coop_players_death_seen(uint64_t a, uint32_t kind) {   // (any thread: a death request's or a death component's hook)
    coop_star_death(a, kind);   // coop_star.c
    if (!a) return;
    if (kind == 1 || kind == 8 || kind == 16) fuse_off_seen(a, kind);
    if (kind == 7) fuse_source_died(a);
    placed_death_note(a, kind);   // (a placed thing's death: coop_destroys.c "A placed thing's death seen here")
    for (int e = 0; e < PROPS_N; e++) {
        if (props[e].actor != a || !props[e].made || !props[e].id || props[e].gen != coop_actor_id(a)) continue;
        if (coop_fuse_mine(a)) {   // (this Link's Fuse ends it, its replacement is what is fused: a destroy notice would set the copies off)
            uint32_t n = atomic_fetch_add(&n_fuse_made_gone, 1) + 1;
            rt_log("coop: fuse: my made %s (number %u) fused here went away: no longer listed, so every other game's copy goes (%u so far; %u kept as the attachment)",
                   props[e].name, props[e].id, n, atomic_load(&n_fuse_made_att));
            return;
        }
        CoopObj o;
        memset(&o, 0, sizeof o);
        o.id = props[e].id;
        snprintf(o.name, sizeof o.name, "%s", props[e].name);
        if (!coop_rd(a + COOP_ACTOR_POS, o.pos, 12)) memcpy(o.pos, props[e].last, 12);
        o.ex = kind <= 20 ? (int32_t)(0x100 | kind) : 0;   // (the kind asked; the one stored replaces it when told: mdied_stored_kind)
        mdied_put(&o, a);
        return;
    }
}
int obj_finite(const CoopObj *o) {
    for (int k = 0; k < 3; k++) if (!isfinite(o->pos[k])) return 0;
    for (int k = 0; k < 4; k++) if (!isfinite(o->q[k])) return 0;
    return 1;
}
int coop_obj_name_sent(const char *nm) { return !prop_skip(nm); }   // a made object of this name is sent to the others (coop_enemy_loot.c "A drop once")
// A name the object mirror sends as a made object (not prop_skip): coop_roll.c's one roll holds and notes only these.
int coop_players_obj_sent_name(const char *nm) { return nm && nm[0] && !prop_skip_base(nm); }
// Whether an actor is another player's object here: a placed object this game forces to another game's report
// (props_receive, is_driven), or the copy of an object another player made (a mirror slot, copy_of). The contact
// filter takes such an object's blows on an enemy copy out (coop_contact.c contacts_filter): the game that moves it has
// the same blow from its own object on its own actor of the enemy, and counts it there.
int coop_players_others_object(uint64_t a) {
    Slot *cs;
    int ck;
    return a && (is_driven(a) || copy_of(a, &cs, &ck));
}
// (coop_enemy_shot.c "A recalled projectile": another game's recalled projectile, followed here) a's pose driven to a
// place and rotation (rows) as a placed object another player moves is: marked driven, and force_to
void coop_players_follow_release(Cpu *c, uint64_t a) {   // (its driven mark cleared and its body's velocity zeroed)
    for (int i = 0; i < 64; i++) if (driven[i].actor == a) driven[i].until = prop_tick - 1, driven[i].actor = 0;
    uint64_t body = coop_main_body(a);
    if (!body) return;
    _Alignas(16) float z[4] = {0, 0, 0, 0};
    coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)z, 0, 0);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_ANGULAR_VELOCITY, body, (uint64_t)(uintptr_t)z, 0, 0);
}
// ---- A fused object (the lead, 2026-11-25; its trigger and its proof of 2026-11-29) ------------------------------------
// A player's Fuse takes a world object onto its weapon or shield. The source is read itself (fuse_busy, coop_fuse_mine,
// "A Fuse, read from its source" above): until 2026-11-29 this waited for the weapon create to name a material, which a
// Fuse never does (the create with a material is the equipping of an item fused before: the "fuse" of
// build/sessions/20261120-192157 was one, its record has the menu open), so no Fuse was ever told. By what the source is:
// - a copy of another player's object: its owner is told, as a pick-up (fuse_take_copy, on the copies' own paths);
// - this game's own made object (a props entry by number): told by its listing. Every other game deletes the copy of a made
//   object its owner no longer lists (arrow_copies), where a destroy notice by number would set the copy off (a bomb
//   flower's blast). Kept as the attachment: let go of by report_props (fuse_own). Killed for its replacement: its death is
//   not told (coop_players_death_seen);
// - a placed or keyed object: told to every game (OBJS kind 7, fuse_tell), and each deletes its own of that key, or of that
//   name within 2 m of the place, from within 40 m of the sender (rule 7), so it vanishes rather than breaks. Told three
//   times over 1.5 s (the packets are not on the reliable channel; the receiver takes it once), and put in the session's
//   gone log for a game that joins later or had not loaded it. Found by the attachment link of this Link's weapon and
//   shield, or, killed for its replacement, at its death (fuse_source_died) or as destroy_watch sees it go;
// - an entity (a Zonai device, a part of a build): coop_ent_id.c.
// Each kind 7 sender gets at most 30 a second here, as destroy_apply's notices (a Fuse sends three; a flood would cost two
// actor scans each). An attachment let go of again (its item gone, the material left lying) is this game's made object
// from then on, so it is not in one game only. A fused arrow's material is the arrow code's. Counted.
static _Atomic uint32_t n_fuse_seen, n_fuse_keyed, n_fuse_applied, n_fuse_far, n_fuse_missing, n_fuse_capped;
static void fuse_near_fn(uint64_t x, const char *n2, uint32_t key, void *arg) {
    struct { const char *name; float p[3], best; uint64_t actor; } *t = arg;
    float q[3];
    (void)key;
    if (strcmp(n2, t->name) || !coop_rd(x + COOP_ACTOR_POS, q, 12) || !coop_actor_live(x) || coop_dkilled_has(x) || fuse_busy(x)) return;
    float d2 = coop_dist2(q, t->p);
    if (d2 < t->best) t->best = d2, t->actor = x;
}
#define FUSE_REP 8
static struct { CoopObj o; int at, left; } fuse_rep[FUSE_REP];   // kind 7 notices still to be repeated
static int fuse_rep_n;
static void fuse_send(const CoopObj *o) {
    uint8_t pk[4 + sizeof *o];
    uint16_t h[2] = {1, COOP_OBJS_FUSE};
    memcpy(pk, h, 4), memcpy(pk + 4, o, sizeof *o);
    coop_net_objs_send(pk, sizeof pk);
}
void fuse_tell_keyed(uint32_t key, const char *name, const float pos[3], uint64_t a) {
    CoopObj o;
    memset(&o, 0, sizeof o);
    o.id = obj_keyed_id(key);
    snprintf(o.name, sizeof o.name, "%s", name);
    memcpy(o.pos, pos, 12);
    fuse_send(&o);
    fuse_rep[fuse_rep_n % FUSE_REP].o = o, fuse_rep[fuse_rep_n % FUSE_REP].at = prop_tick, fuse_rep[fuse_rep_n++ % FUSE_REP].left = 2;
    o.flags = COOP_OBJ_FUSED;   // (in the log: the notice, sent above, is a fuse by its kind)
    glog_add(&o, 1, 0);
    dkilled_put(a);   // (its going here is the fuse's, not a destroy to tell)
    uint32_t n = atomic_fetch_add(&n_fuse_keyed, 1) + 1;
    rt_log("coop: fuse: %s (key %08x) fused here: every game is told to take its own away (%u so far)", o.name, o.id & ~COOP_OBJ_KEYED, n);
}
void fused_own_note(uint64_t a, const char *nm) {
    if (fused_own_has(a, nm)) return;
    fused_own[fused_own_n % 8].actor = a, fused_own[fused_own_n % 8].gen = coop_actor_id(a);
    snprintf(fused_own[fused_own_n % 8].name, sizeof fused_own[0].name, "%s", nm);
    fused_own_n++;
}
static void fuse_own(int e) {   // an object this game sends, kept as the attachment of this Link's gear
    int had = fused_own_has(props[e].actor, props[e].name);
    fused_own_note(props[e].actor, props[e].name);
    if (props[e].made) {
        uint32_t n = atomic_fetch_add(&n_fuse_made_att, 1) + 1;
        rt_log("coop: fuse: my made %s (number %u) fused here is kept as the attachment: no longer listed, so every other game's copy goes (%u so far; %u went away)",
               props[e].name, props[e].id, n, atomic_load(&n_fuse_made_gone));
    } else if (!had)   // (a placed one this Link moved, sent by key)
        fuse_tell_keyed(props[e].key, props[e].name, props[e].last, props[e].actor);
    dwatch_forget(props[e].actor);
    props[e].actor = 0, props[e].touched = 0;
}
static struct { _Atomic uint64_t actor; _Atomic uint32_t gen; } fuse_set_off[8];   // set off here on their owner's word (fuse_off_apply)
static int fuse_set_off_n;
int fuse_is_set_off(uint64_t a) {
    for (int i = 0; i < 8; i++) if (atomic_load(&fuse_set_off[i].actor) == a && atomic_load(&fuse_set_off[i].gen) == coop_actor_id(a)) return 1;
    return 0;
}
uint32_t fuse_dev_flags(uint64_t my_eq) {
    uint32_t f = 0;
    for (int k = 0; my_eq && k < 2; k++) {
        uint64_t a = coop_gear_attachment(coop_eq_item(my_eq, k * 2));
        char nm[48];
        if (a && !strncmp(coop_actor_name(a, nm, sizeof nm), "SpObj_", 6) && coop_ctn_dev_on(a)) f |= 1u << (COOP_ST_FUSEDEV_SHIFT + k);
    }
    return f;
}
static void fuse_off_tick(void);   // ("A fused material going off", below)
void fuse_tick(Cpu *c) {
    static uint64_t last[2];
    static uint32_t last_gen[2];
    fuse_died_tick();
    uint64_t me = coop_player_actor(), eq = me ? coop_eq_of_actor(me) : 0;
    if (eq && coop_eq_points_to(eq, me)) fuse_names(eq);
    fuse_off_tick();
    for (int k = 0; k < 2; k++) {   // (the weapon's and the shield's)
        uint64_t a = coop_gear_attachment(coop_eq_item(eq, k * 2));
        char nm[48];
        if (a == last[k] && coop_actor_id(a) == last_gen[k]) continue;
        last[k] = a, last_gen[k] = coop_actor_id(a);
        if (!a || !coop_actor_name(a, nm, sizeof nm)[0]) continue;
        int told = fused_own_has(a, nm);
        if (!told) told = dwatch_tell_fused(a, nm);   // (a placed or keyed object noted near this Link before it was fused)
        // (a placed one the watch never notes, as one named like an item a Link holds: by its key alone. Its place is not
        // known any more, so the place sent is one nothing lies near, and no other of its name is taken for it)
        uint32_t key = !told && coop_actor_placed(a) && !coop_obj_made_here(a) ? coop_actor_world_key(a) : 0;
        float p[3];
        if (key && coop_rd(a + COOP_ACTOR_POS, p, 12)) p[1] -= 1000.0f, fused_own_note(a, nm), fuse_tell_keyed(key, nm, p, a);
    }
    for (int i = 0; i < ORPHAN_N; i++) {   // ("A fused object lying in the world": taken once its item is gone)
        uint64_t a = orphans[i].actor;
        if (!a) continue;
        if (coop_actor_id(a) != orphans[i].gen || !coop_actor_live(a)) { orphans[i].actor = 0; continue; }
        if (taken_tick >= orphans[i].until) {
            char nm[48];
            static int said;
            if (said++ < 20) rt_log("coop: fuse: %s, whose item was deleted here, is still there after 3 s (its state %d): left", coop_actor_name(a, nm, sizeof nm), coop_att_state(a));
            orphans[i].actor = 0;
            continue;
        }
        if (taken_tick % 10 || (coop_att_state(a) == 4 && coop_att_on_item(a))) continue;
        coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0);   // (a fused material, made at run time with its item)
        coop_deleted_here(a);
    }
    for (int i = 0; i < FUSE_REP; i++)
        if (fuse_rep[i].left && prop_tick - fuse_rep[i].at >= 45) fuse_rep[i].at = prop_tick, fuse_rep[i].left--, fuse_send(&fuse_rep[i].o);
    for (int i = 0; i < 8; i++) {   // (one let go of again: loose here, in no other game)
        uint64_t a = fused_own[i].actor;
        if (!a) continue;
        if (!coop_actor_named(a, fused_own[i].name) || coop_actor_id(a) != fused_own[i].gen) { fused_own[i].actor = 0; continue; }
        if (coop_att_state(a) || in_my_gear(a)) continue;
        fused_own[i].actor = 0;
        int e = -1;
        for (int j = 0; j < PROPS_N; j++) if (props[j].actor == a) props[j].actor = 0;
        for (int j = 0; j < PROPS_N && e < 0; j++) if (!props[j].actor) e = j;
        if (e < 0) continue;
        memset(&props[e], 0, sizeof props[e]);
        props[e].actor = a, props[e].gen = coop_actor_id(a), props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick, props[e].seen = prop_tick;
        props[e].near_me = 1, props[e].moved = prop_tick;
        snprintf(props[e].name, sizeof props[e].name, "%s", fused_own[i].name);
        coop_rd(a + COOP_ACTOR_POS, props[e].last, 12);
        rt_log("coop: fuse: %s came off this Link's gear and lies loose: sent as this game's (number %u)", props[e].name, props[e].id);
    }
}
// ---- A fused material going off ----------------------------------------------------------------------------------------
// What is fused to a Link's weapon or shield and goes off or breaks on it (a bomb flower at a blow, a time bomb, a barrel, a
// jelly): its game asks its death with kind 16 (its life, main+0x480fe8 and main+0x1b7150c), 8 (a Zonai device exploding) or
// 1 [read]; taken off or put away it is 12, replaced by a Fuse it is 7. Told as it dies (OBJS kind 8: its name and place,
// a number of its own, twice in case one is lost), and each other game sets off what its stand-in of that Link has fused, as
// a copy of a made object is set off (copy_set_off; the lead, 2026-11-23: every blast in every game). What is struck then
// is what any such blast strikes: an enemy loses life to it in the game that runs it alone, a placed breakable is the
// fusing game's (coop_contact.c blasts_filter: coop_players_blast_others, by dkilled). None on the stand-in (its item being
// made again): an explosive is made at the place and set off, as for a made object with no copy here.
static PlatMutex fuse_off_lk = PLAT_MUTEX_INIT;
static struct { uint64_t actor; uint32_t gen, id; uint64_t ns; CoopObj o; int left, at; } fuse_off[8];
static int fuse_off_n;
// A cannon's ball goes the same way: a ball shot by a cannon fused to this Link's gear, or by one of a build this game runs, is in
// this game alone (the stand-in's cannon does not shoot, a followed one gives none), and its blast comes to nothing on an enemy's
// copy (coop_contact.c): so where it went off one is made in each other game and set off, by the call the ball itself makes when
// it is shot into a wall (main+0x2207440: main+0x1b34b0c(its chemical component, 2, -1, no place)). One told as a made object
// already goes by its own death.
static int own_ball(uint64_t a) {
    char nm[48];
    if (strcmp(coop_actor_name(a, nm, sizeof nm), CANNON_BALL)) return 0;
    uint64_t t = coop_actor_comps(a), sb = t ? coop_rd_ptr(t + 0x440) : 0, d = sb ? coop_link_actor(sb + 0x70) : 0;
    if (!d || (!coop_fuse_mine(d) && !coop_ctn_runs_part(d))) return 0;
    for (int e = 0; e < PROPS_N; e++) if (props[e].actor == a && props[e].made && props[e].gen == coop_actor_id(a)) return 0;
    return 1;
}
static void fuse_off_seen(uint64_t a, uint32_t kind) {   // (any thread)
    if (!coop_fuse_mine(a) && !(kind == 8 && own_ball(a))) return;
    uint32_t g = coop_actor_id(a);
    uint64_t now = plat_now_ns();
    plat_mutex_lock(&fuse_off_lk);
    int dup = 0;   // (a death request and its death component both come)
    for (int i = 0; i < 8; i++) dup |= fuse_off[i].actor == a && fuse_off[i].gen == g && now - fuse_off[i].ns < 5000000000ull;
    if (!dup) {
        int i = fuse_off_n++ % 8;
        memset(&fuse_off[i], 0, sizeof fuse_off[i]);
        fuse_off[i].actor = a, fuse_off[i].gen = g, fuse_off[i].ns = now, fuse_off[i].left = 2;
        coop_actor_name(a, fuse_off[i].o.name, sizeof fuse_off[i].o.name);
        fuse_off[i].o.flags = (uint8_t)kind;
        if (!coop_rd(a + COOP_ACTOR_POS, fuse_off[i].o.pos, 12)) fuse_off[i].left = 0;
    }
    plat_mutex_unlock(&fuse_off_lk);
}
static void fuse_off_tick(void) {   // (the players tick: told)
    for (int i = 0; i < 8; i++) {
        CoopObj o;
        int send = 0;
        plat_mutex_lock(&fuse_off_lk);
        if (fuse_off[i].left && prop_tick - fuse_off[i].at >= 6) {
            if (!fuse_off[i].o.id) fuse_off[i].o.id = next_arrow_id++, send = 2;
            fuse_off[i].left--, fuse_off[i].at = prop_tick, o = fuse_off[i].o, send |= 1;
        }
        plat_mutex_unlock(&fuse_off_lk);
        if (!send) continue;
        uint8_t pk[4 + sizeof o];
        uint16_t h[2] = {1, COOP_OBJS_FUSE_OFF};
        memcpy(pk, h, 4), memcpy(pk + 4, &o, sizeof o);
        coop_net_objs_send(pk, sizeof pk);
        if (send & 2) rt_log("coop: fuse: %s fused to this Link's gear went off or broke (death kind %u): the others are told", o.name, o.flags);
    }
}
static void fuse_off_apply(Cpu *c, const CoopObj *o, int from) {   // (OBJS kind 8)
    static CoopRate rate[COOP_MAX_PLAYERS + 1];
    uint64_t now = plat_now_ns(), key = (uint64_t)(uint32_t)from << 32 | o->id;
    if (!coop_net_valid_id(from) || !o->name[0] || deny_prefix(o->name)) return;
    if (!isfinite(o->pos[0]) || !isfinite(o->pos[1]) || !isfinite(o->pos[2])) return;
    int ball = !strcmp(o->name, CANNON_BALL);   // (it flies far: 80 m/s)
    if (!coop_players_near_sender(from, o->pos, ball ? 150.0f : 40.0f)) return;
    if (blown_recent(key, now / 1000000)) return;   // (told twice: taken once)
    if (!coop_rate_take(&rate[from], now, 30)) return;
    blown_note(key, now / 1000000 + 10000);
    Slot *s = slot_for(SRC_NET, from);
    uint64_t eq = s && slot_state(s) == LIVE && slot_actor(s) ? coop_eq_of_actor(slot_actor(s)) : 0, d = 0;
    char nm[48];
    for (int k = 0; eq && k < 3 && !d; k += 2) {
        uint64_t a = coop_gear_attachment(coop_eq_item(eq, k));
        if (a && !strcmp(coop_actor_name(a, nm, sizeof nm), o->name)) d = a;
    }
    if (d) {
        int life = coop_life_of(d);
        atomic_store(&fuse_set_off[fuse_set_off_n % 8].gen, coop_actor_id(d)), atomic_store(&fuse_set_off[fuse_set_off_n++ % 8].actor, d);
        dkilled_put(d);   // (not told back, and its blast is the other game's)
        coop_set_off(c, d, o->name, life);
    } else if (ball || strstr(o->name, "Bomb")) {
        uint64_t me = coop_player_actor();
        float mp[3];
        if (me && coop_rd(me + COOP_ACTOR_POS, mp, 12) && coop_dist2(mp, o->pos) < 150.0f * 150.0f && blast_make(c, o->name, o->pos, 0, 0) && ball)
            rt_log("coop: fuse: the made %s (%u) went off in its owner's game: set off here (one is made, at %.2f %.2f %.2f; wall %lld ms)", o->name, o->id, o->pos[0], o->pos[1], o->pos[2], (long long)(now / 1000000));
    }
    static int said;
    if (said++ < 40) rt_log("coop: fuse: player %d's fused %s went off (death kind %u): %s", from, o->name, o->flags,
                            d ? "its stand-in's set off here" : ball || strstr(o->name, "Bomb") ? "none on its stand-in, one made here to go off" : "none on its stand-in here");
}
static void fuse_apply(Cpu *c, const CoopObj *o, int from) {   // (OBJS kind 7: another player fused a placed or keyed object)
    atomic_fetch_add(&n_fuse_seen, 1);
    {   // at most 30 a second from each player, its own budget beside destroy_apply's (a flood of these starves no destroy)
        static CoopRate rate[COOP_MAX_PLAYERS + 1];
        uint64_t now = plat_now_ns();
        if (!coop_net_valid_id(from)) return;
        if (!coop_rate_take(&rate[from], now, 30)) {
            uint32_t c2 = atomic_fetch_add(&n_fuse_capped, 1) + 1;
            if (c2 <= 20 || c2 % 1000 == 0) rt_log("coop: fuse: player %d sent over 30 fused-object notices in a second: the rest dropped (%u so far)", from, c2);
            return;
        }
    }
    static struct { uint32_t id; int from, at; } took[32];   // (taken already: the sender tells it three times)
    static int took_n;
    for (int i = 0; i < 32; i++) if (took[i].id == o->id && took[i].from == from && took[i].at && taken_tick - took[i].at < 300) return;
    if (!(o->id & COOP_OBJ_KEYED) || deny_name(o->name) || !isfinite(o->pos[0]) || !isfinite(o->pos[1]) || !isfinite(o->pos[2])) return;
    if (coop_korok_left(o->name, o->pos, 0)) return;   // (a Korok's puzzle this player is not at, or that was solved without them: coop_korok.c)
    KeyFind kf = {0};
    kf.key[0] = o->id & ~COOP_OBJ_KEYED, kf.name[0] = o->name, kf.n = 1;
    coop_actors_all(keyfind_fn, &kf);
    uint64_t a = kf.actor[0];
    char nm[48];
    float ap[3];
    if (a && (strcmp(coop_actor_name(a, nm, sizeof nm), o->name) || !coop_rd(a + COOP_ACTOR_POS, ap, 12))) a = 0;
    if (!a) {   // (the nearest live one of the name within 2 m of the place: TargetNear wants a life, so a plain scan)
        typedef struct { const char *name; float p[3], best; uint64_t actor; } Near;
        Near nr = {.name = o->name, .p = {o->pos[0], o->pos[1], o->pos[2]}, .best = 4.0f};
        coop_actors_all(fuse_near_fn, &nr);
        a = nr.actor;
        if (a) coop_rd(a + COOP_ACTOR_POS, ap, 12);
    }
    // (never one this Link or a stand-in holds or has fused. It was refused within 0.6 m of any item in a Link's hand, by
    // place alone: a stone beside this Link's sword stayed, and was in both games)
    CoopObj lg = *o;   // ("The session's destroys": kept where it is not taken now, and taken when it stands near this Link)
    lg.flags = COOP_OBJ_FUSED;
    int log = !a && obj_finite(o);   // (not one a Link or a stand-in holds or has fused: both fused it, both keep one)
    if (!a || coop_is_resident(a) || fuse_busy(a) || in_my_gear(a) || coop_standin_item(a) || !coop_att_comp(a)) {   // (no attachment component: nothing a Fuse takes)
        uint32_t n = atomic_fetch_add(&n_fuse_missing, 1) + 1;
        if (n <= 20) rt_log("coop: fuse: player %d fused %s (key %08x): none of it here (%u so far)", from, o->name, o->id & ~COOP_OBJ_KEYED, n);
        if (log) glog_add(&lg, 0, from), glog_took();
        return;
    }
    // (the place this game has it at, or, for a placed one found by its key, the place its fuser told: it can have been
    // moved here, and coop_players_near_sender measures the fuser's own Link against it)
    if (!coop_players_near_sender(from, ap, 40.0f) && !(a == kf.actor[0] && coop_actor_placed(a) && coop_players_near_sender(from, o->pos, 40.0f))) {
        uint32_t n = atomic_fetch_add(&n_fuse_far, 1) + 1;
        if (n <= 20) rt_log("coop: fuse: player %d fused %s (key %08x): its Link is over 40 m from this game's: refused (%u so far)", from, o->name, o->id & ~COOP_OBJ_KEYED, n);
        if (obj_finite(o)) glog_add(&lg, 0, from), glog_took();
        return;
    }
    coop_players_gone_delete(c, a, "fused");
    dkilled_put(a);
    if (obj_finite(o)) glog_add(&lg, 1, 0), glog_took();
    took[took_n % 32].id = o->id, took[took_n % 32].from = from, took[took_n++ % 32].at = taken_tick ? taken_tick : 1;
    uint32_t n = atomic_fetch_add(&n_fuse_applied, 1) + 1;
    rt_log("coop: fuse: player %d fused %s (key %08x): this game's taken away (%u so far; %u refused far, %u not here)", from, o->name, o->id & ~COOP_OBJ_KEYED, n,
           atomic_load(&n_fuse_far), atomic_load(&n_fuse_missing));
}
static int props_stays_moved(uint64_t a, const char *nm) {
    return coop_body_type(coop_main_body(a)) == 2 && !put_item(nm) && !tree_whole(nm);
}
static void undrive(uint64_t a) {
    for (int i = 0; i < 64; i++) if (driven[i].actor == a) driven[i].until = prop_tick - 1;
}
// Whether the place player `from` states of this thing changed in the last second.
static int key_reported(int k, int from, const float pos[3]) {
    float d2 = 0;
    for (int j = 0; j < 3; j++) d2 += (pos[j] - key_found[k].rep[j]) * (pos[j] - key_found[k].rep[j]);
    if (key_found[k].rep_from != from) key_found[k].rep_from = from, key_found[k].changed = prop_tick - 60, memcpy(key_found[k].rep, pos, 12);
    else if (d2 > 4e-4f) key_found[k].changed = prop_tick, memcpy(key_found[k].rep, pos, 12);
    return prop_tick - key_found[k].changed < 60;
}
// This game states it too: whether it follows player `from`'s word of it now (then it is this game's no more).
static int key_yields(uint64_t a, int theirs, int from) {
    for (int e = 0; e < PROPS_N; e++) {
        if (!prop_is(e, a)) continue;
        int mine = prop_tick - props[e].moved < 60;
        if (props[e].adopted && prop_tick - props[e].adopted < ADOPT_GIVE) {   // (kept for its mover, who states it again)
            props[e].touched = props[e].adopted = 0;
            continue;
        }
        if (mine != theirs ? mine : coop_net_id() < from) { props[e].clash = 0; return 0; }
        if (!mine && !theirs) {
            if (!props[e].clash || prop_tick - props[e].clash_last > KEY_S / 2) props[e].clash = prop_tick ? prop_tick : 1;
            props[e].clash_last = prop_tick;
            if (prop_tick - props[e].clash < KEY_S) return 0;
        }
        props[e].touched = props[e].adopted = props[e].clash = 0;
    }
    return 1;
}
static int key_rests(int k, uint64_t a, const float pos[3]) {
    float p[3], me[3], d2 = 0, m2 = 0;
    uint64_t l = coop_player_actor();
    if (prop_tick - key_found[k].changed < 300 || !l || !coop_rd(l + COOP_ACTOR_POS, me, 12) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return 0;
    for (int j = 0; j < 3; j++) d2 += (p[j] - pos[j]) * (p[j] - pos[j]), m2 += (p[j] - me[j]) * (p[j] - me[j]);
    return d2 < 0.09f && m2 < 9 && near2_net(p) > 9 && props_stays_moved(a, key_found[k].name);
}
static void key_adopt(int k) {
    uint64_t a = key_found[k].actor, age = 0;
    NetState st;
    int heard = coop_net_remote(key_found[k].from, &st, &age) && age < 1000000000ull;
    float p[3];
    key_found[k].last = 0;
    if (!props_stays_moved(a, key_found[k].name) || !coop_actor_placed(a) || coop_enemy_holds(a) || fuse_busy(a) || !coop_rd(a + COOP_ACTOR_POS, p, 12) ||
        (heard && coop_players_near_sender(key_found[k].from, p, 20.0f)) || prop_skip_base(key_found[k].name)) return;
    int e = -1;
    for (int i = 0; i < PROPS_N; i++) {
        if (prop_is(i, a)) { e = i; break; }
        if (e < 0 && (!props[i].actor || (prop_tick - props[i].seen > 30 && !props[i].made && !props[i].touched))) e = i;
    }
    if (e < 0 || (prop_is(e, a) && (props[e].made || props[e].touched))) return;
    memset(&props[e], 0, sizeof props[e]);
    props[e].actor = a, props[e].gen = coop_actor_id(a), props[e].key = key_found[k].key, props[e].seen = prop_tick - 1, props[e].moved = -1000, props[e].touched = 1, props[e].said = 1;
    props[e].adopted = prop_tick ? prop_tick : 1;
    memcpy(props[e].last, p, 12), snprintf(props[e].name, sizeof props[e].name, "%s", key_found[k].name);
    undrive(a);
    static uint32_t n;
    if (n++ < 40) rt_log("coop: %s (key %08x), which player %d moved, stands here at %.1f %.1f %.1f and no more in its game (%s): told from here now (%u so far)", key_found[k].name, key_found[k].key,
                         key_found[k].from, p[0], p[1], p[2], heard ? "its Link is elsewhere" : "not heard", n);
}
void props_receive(Cpu *c) {
    static KeyFind kf;
    kf.n = 0;
    const CoopObj *want[COOP_MAX_PLAYERS * COOP_OBJS];
    static int want_from[COOP_MAX_PLAYERS * COOP_OBJS];
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        if (slot_state(slot_at(i)) != LIVE || slot_source(slot_at(i)) != SRC_NET) continue;
        for (int j = 0; j < COOP_OBJS; j++)
            if ((obj_peer[i].objs_want[j].id & COOP_OBJ_KEYED) && !(obj_peer[i].objs_want[j].flags & COOP_OBJ_ONENEMY)) {   // (fixed to an enemy: fix_receive)
                want[kf.n] = &obj_peer[i].objs_want[j], want_from[kf.n] = slot_net_id(slot_at(i));
                kf.key[kf.n] = obj_peer[i].objs_want[j].id & ~COOP_OBJ_KEYED, kf.actor[kf.n] = 0, kf.name[kf.n] = obj_peer[i].objs_want[j].name, kf.n++;
            }
    }
    fix_receive(c);   // (the objects fixed to an enemy another game runs)
    // (props_hold runs after this tick's reports, at the end: run first, it put each reported object at the place of
    // the report before, and the new report was then dropped as the same world time; code review, 2026-11-06)
    if (!kf.n) { props_hold(c); return; }
    int need = 0;
    for (int i = 0; i < kf.n; i++) need |= !(kf.actor[i] = key_cached(kf.key[i], want[i]->name));
    static int last_scan = -1000;
    if (need && prop_tick - last_scan >= 15) {   // every actor, at rest too: at most twice a second
        last_scan = prop_tick;
        coop_actors_recent(keyfind_fn, &kf);   // (the shared look: coop_world.c)
        for (int i = 0; i < kf.n; i++)
            if (kf.actor[i] && !key_cached(kf.key[i], want[i]->name)) {
                static int slot;
                key_found[slot].key = kf.key[i], key_found[slot].actor = kf.actor[i], key_found[slot].gen = coop_actor_id(kf.actor[i]), key_found[slot].last = key_found[slot].rest = key_found[slot].rep_from = 0;
                coop_actor_name(kf.actor[i], key_found[slot].name, sizeof key_found[slot].name);
                slot = (slot + 1) % 128;
            }
    }
    for (int i = 0; i < kf.n; i++) {
        uint64_t a = kf.actor[i];
        static uint32_t said[64];
        static int n_said;
        int known = 0;
        for (int k = 0; k < n_said; k++) known |= said[k] == kf.key[i];
        if (!known && n_said < 64 && (a || last_scan == prop_tick)) {
            said[n_said++] = kf.key[i];
            rt_log("coop: a co-op player moves %s (key %08x)%s", want[i]->name, kf.key[i], a ? "" : ", not updated here: a copy");
        }
        if (!a) {
            if (last_scan == prop_tick && !key_missing(kf.key[i])) {   // a scan of every actor found none
                static int missing_next;   // (a ring: once full, each new key took slot 0, code review 2026-11-06)
                if (missing_n < 64) missing_key[missing_n++] = kf.key[i];
                else missing_key[missing_next++ % 64] = kf.key[i];
            }
            continue;
        }
        {   // only what that player's game may move: a kind it sends (prop_skip), here and going to within 100 m of its Link
            float ap[3];   // (not so: not moved here, so its copy, if one is shown, stays)
            if (deny_name(want[i]->name) || !coop_rd(a + COOP_ACTOR_POS, ap, 12) || !coop_players_near_sender(want_from[i], ap, 100.0f) ||
                !coop_players_near_sender(want_from[i], want[i]->pos, 100.0f)) continue;
        }
        // (its own one is here: no longer missing, so the copy made while it was not loaded goes. Kept missing for good, a
        // placed thing that loaded here after another player had moved it stood beside its copy, both at that player's place)
        for (int k = 0; k < missing_n; k++)
            if (missing_key[k] == kf.key[i]) {
                missing_key[k] = missing_key[--missing_n];
                static uint32_t n_back;
                if (n_back++ < 20) rt_log("coop: %s (key %08x) is here now: no longer shown as a copy (%u such)", want[i]->name, kf.key[i], n_back);
                break;
            }
        if (part_or_followed(a)) continue;   // (a build's part, or a followed device: the core's, plan 44.2 item 1)
        if (coop_korok_left_of(a, want[i]->name, want[i]->pos, 0)) continue;   // (a Korok's puzzle this player is not at, or that was solved without them: coop_korok.c)
        if (coop_enemy_holds(a)) continue;   // (an enemy's: its enemy's owner places it, coop_enemy_carry.c)
        int k = 0;
        while (k < 128 && !key_is(k, a)) k++;
        if (k == 128) continue;   // (found and pushed out of the table again in this pass: the next has it)
        int theirs = key_reported(k, want_from[i], want[i]->pos), mine = my_report(a);
        if (coop_link_lifts() == a) { undrive(a); continue; }   // (in this Link's hands: prop_fn sends it, and the game that had moved it yields)
        if (mine && !key_yields(a, theirs, want_from[i])) continue;   // this game sends it too, and wins
        // the last place sent, for after the reports stop
        memcpy(key_found[k].pos, want[i]->pos, 12), memcpy(key_found[k].q, want[i]->q, 16), key_found[k].last = prop_tick, key_found[k].from = want_from[i];
        if (key_rests(k, a, want[i]->pos)) { key_found[k].rest = prop_tick, undrive(a); continue; }
        set_driven(a);
        force_to(c, a, want[i]->pos, want[i]->q);
    }
    props_hold(c);
}
// The owner sends a moved object until 1 s after it stops; its copy here, moved by this game's physics in between,
// rolled on for 2 m after; held 2 s, it still slid 1 m down the slope after that (props test, 2026-11-05). For 5 s
// after the last report it is held at the last place sent.
static void props_hold(Cpu *c) {
    for (int k = 0; k < 128; k++) {
        int age = prop_tick - key_found[k].last;
        int turn = ADOPT_AT + ADOPT_NEXT * coop_net_id();   // (when this game may take it: the lower number first)
        if (!key_found[k].actor || !key_found[k].last || age < 1 || age > turn + 10) continue;
        if (!key_cached(key_found[k].key, key_found[k].name) || part_or_followed(key_found[k].actor)) continue;
        if (my_report(key_found[k].actor)) { key_found[k].last = 0; continue; }   // (this game's word of it now)
        if (age > turn) { key_adopt(k); continue; }
        if (age > ADOPT_AT) continue;
        if (coop_link_lifts() == key_found[k].actor || key_found[k].rest == key_found[k].last) { undrive(key_found[k].actor); continue; }
        // (nor one this Link holds or rewinds: held at the other game's last place for 5 s, a grab or a Recall of it in
        // that time was pulled back every tick)
        if (coop_hand_has(key_found[k].actor, RECALL_SITE_HOLD)) continue;
        // (an enemy's now: its enemy's owner places it, coop_enemy_carry.c, and the place last reported for it as a loose
        // object is stale for good. Kept, it was applied in any frame the held set missed it, and at its let-go within
        // ADOPT_AT: a copy's lifted barrel was put back on the ground where its owner's game had last reported it, four
        // times a second, coop_enemy_carry.c en_carry_held_refill. A new report sets it again)
        if (coop_enemy_holds(key_found[k].actor)) { key_found[k].last = 0; continue; }
        set_driven(key_found[k].actor);
        force_to(c, key_found[k].actor, key_found[k].pos, key_found[k].q);
    }
}
static int obj_take_over(Slot *s, int k) {
    uint64_t a = MIRS(s)[k].actor;
    const char *nm = MIRS(s)[k].name;
    // (not an arrow, a beam, a fused material, the paraglider or one going off: those follow their owner's Link)
    if (!copy_alive(s, k) || MIRS(s)[k].blowing || (MIRS(s)[k].flags & (COOP_OBJ_LOCAL | COOP_OBJ_ONLINK | COOP_OBJ_FUSED)) ||
        shot_arrow(nm) || is_beam(nm) || !strncmp(nm, "Parasail", 8))
        return 0;
    // (nor a part of a build: the build's own TAKE and GRANT decide who runs it; taken as an object, the part left its
    // build in one game and was sent by a number no game made, review 2 finding 13)
    if (coop_ctn_part(a)) return 0;
    int e = -1;
    for (int i = 0; i < PROPS_N && e < 0; i++) if (props[i].actor == a) props[i].actor = 0;
    for (int i = 0; i < PROPS_N && e < 0; i++) if (!props[i].actor) e = i;
    if (e < 0) return 0;
    memset(&props[e], 0, sizeof props[e]);
    props[e].actor = a, props[e].gen = coop_actor_id(a), props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick - 10, props[e].seen = prop_tick;
    props[e].near_me = 1, props[e].moved = prop_tick;
    snprintf(props[e].name, sizeof props[e].name, "%s", nm);
    coop_rd(a + COOP_ACTOR_POS, props[e].last, 12);
    int f = 0;   // (the old number not made again while its old owner still sends it)
    for (int i = 0; i < 32; i++) if (taken[i].until < taken[f].until) f = i;
    taken[f].owner = slot_net_id(s), taken[f].id = MIRS(s)[k].id, taken[f].until = taken_tick + 300, taken[f].cap = taken_tick + 1800, taken[f].first = taken[f].told = taken_tick;
    CoopObj o = {.id = MIRS(s)[k].id, .flags = (uint8_t)slot_net_id(s)};
    snprintf(o.name, sizeof o.name, "handed over");
    memcpy(&o.pos[0], &props[e].id, 4);
    uint8_t pk[4 + sizeof o];
    uint16_t h[2] = {1, COOP_OBJS_HANDOVER};
    memcpy(pk, h, 4), memcpy(pk + 4, &o, sizeof o);
    coop_net_objs_send(pk, sizeof pk);
    coop_star_taken_over(a);   // coop_star.c
    rt_log("coop: slot %d: the copy of %s (%08x) is held here: this game's now (number %u), its owner is told", slot_index(s), nm, MIRS(s)[k].id, props[e].id);
    MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
    return 1;
}
// The old owner's side: its object (by its number, or by key for a placed one it moved) is the new owner's now. Its
// actor stays where it is and becomes the copy of the new number, in a mirror slot taken with it.
static void obj_handover_apply(const CoopObj *o, int from) {
    uint32_t nid = 0;
    memcpy(&nid, &o->pos[0], 4);
    Slot *ns = slot_for(SRC_NET, from);
    if (o->flags != coop_net_id() || !nid || !ns) return;
    if (away_drop(o->id)) rt_log("coop: away: player %d took my object %u, which this game had unloaded: theirs now", from, o->id);
    for (int i = 0; i < PROPS_N; i++) {
        if (!props[i].actor || !prop_alive(i) ||
            !((props[i].made && props[i].id == o->id) ||
              (!props[i].made && (o->id & COOP_OBJ_KEYED) && (obj_keyed_id(props[i].key)) == o->id)))
            continue;
        int k = 0;
        while (k < COOP_OBJS && MIRS(ns)[k].state) k++;
        if (k == COOP_OBJS) {
            rt_log("coop: player %d took my %s (%08x): no free copy slot for it here, left as mine", from, props[i].name, o->id);
            return;
        }
        uint64_t a = props[i].actor;
        memset(&MIRS(ns)[k], 0, sizeof MIRS(ns)[k]);
        MIRS(ns)[k].id = nid, MIRS(ns)[k].state = LIVE, MIRS(ns)[k].actor = a, MIRS(ns)[k].gen = coop_actor_id(a), MIRS(ns)[k].ticks = COPY_WARMUP;
        MIRS(ns)[k].keep_until = taken_tick + 60;
        snprintf(MIRS(ns)[k].name, sizeof MIRS(ns)[k].name, "%s", props[i].name);
        coop_rd(a + COOP_ACTOR_POS, MIRS(ns)[k].pos, 12), coop_rd(a + COOP_ACTOR_ROT, MIRS(ns)[k].rot, 36);
        copies_live[slot_index(ns)]++;
        props[i].actor = 0;
        rt_log("coop: player %d took my %s (%08x) with Ultrahand: it is theirs now (their number %u), mine follows it", from, MIRS(ns)[k].name, o->id, nid);
        return;
    }
}
// Test (TOTK_COOP_TEST_PICKUP=1, or =sword for a Weapon_Sword_001, both games on the 100% save; pickup_b_3rd.txt in game B): at 21 s both Links are
// put on the flat ground the fan test uses, 1.2 m apart and facing each other (player 1 at z 1510.2 facing +z, the
// other at z 1511.4 facing -z); at 22 s player 1 makes an apple (Item_Fruit_A) between them, 0.5 m from the other;
// from 22 s to 40 s every 15 ticks both games log each Item_ actor within 3 m: the original, its copy, and whether
// the copy is still there after B tries to pick it up.
void pickup_test(Cpu *c, uint64_t me) {
    static int on = -1, made;
    static _Alignas(16) uint8_t handle[0x40], link[0x40];
    if (on < 0) on = cfg_get("TOTK_COOP_TEST_PICKUP") != NULL;
    if (!on) return;
    double now = frame_step_world_us() / 1e6;
    float p[3], r[9];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(me + COOP_ACTOR_ROT, r, 36)) return;
    static int put;
    if (!put && now > 21) {
        float m1[12] = {1, 0, 0, 31.5f, 0, 1, 0, 1514.8f, 0, 0, 1, 1510.2f}, m2[12] = {-1, 0, 0, 31.5f, 0, 1, 0, 1514.8f, 0, 0, -1, 1511.4f};
        coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)(coop_net_id() == 1 ? m1 : m2), 0, 0);
        put = 1;
    }
    if (coop_net_id() == 1 && !made && now > 22) {
        float at[3] = {31.5f, 1515.0f, 1510.9f}, rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        const char *what = !strcmp(cfg_get("TOTK_COOP_TEST_PICKUP"), "sword") ? "Weapon_Sword_001" : "Item_Fruit_A";
        made = coop_request_create(c, what, at, rot, handle) ? 1 : 0;
        rt_log("coop: test: pickup: %s asked for at %.2f %.2f %.2f (%d)", what, at[0], at[1], at[2], made);
    }
    if (made == 1 && coop_handle_status(handle) == 3) {
        uint64_t ref, a = coop_claim(c, handle, link, &ref);
        made = 2;
        rt_log("coop: test: pickup: apple is here (%llx)", (unsigned long long)a);
    }
    static int near_put;   // the other game: at 28.5 s (the apple rolls 9 m down to rest) its Link 0.5 m from the copy, facing it
    if (coop_net_id() != 1 && !near_put && now > 28.5)
        for (int k = 0; k < COOP_OBJS && !near_put; k++)
            if (mir_of[0][k].state == LIVE && pickable(mir_of[0][k].name)) {
                float q[3];
                if (!coop_rd(mir_of[0][k].actor + COOP_ACTOR_POS, q, 12)) continue;
                float m[12] = {0, 0, 1, q[0] - 0.5f, 0, 1, 0, q[1] + 0.1f, -1, 0, 0, q[2]};   // facing +x
                coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)m, 0, 0);
                near_put = 1;
                rt_log("coop: test: pickup: this Link put by the copy at %.2f %.2f %.2f", q[0], q[1], q[2]);
            }
    static int t;
    if (now < 22 || now > 40 || ++t % 15) return;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS; k++)
            if (mir_of[i][k].state && pickable(mir_of[i][k].name)) {
                char nm[48] = "";
                float q[3] = {0};
                uint64_t a = mir_of[i][k].actor;
                if (a) coop_actor_name(a, nm, sizeof nm), coop_rd(a + COOP_ACTOR_POS, q, 12);
                rt_log("coop: test: pickup %.2f s: copy %u state %d actor %llx (%s) at %.2f %.2f %.2f", now, mir_of[i][k].id,
                       mir_of[i][k].state, (unsigned long long)a, nm, q[0], q[1], q[2]);
            }
    for (int e = 0; e < PROPS_N; e++)
        if (props[e].actor && props[e].made && pickable(props[e].name)) {
            char nm[48] = "";
            float q[3] = {0};
            coop_actor_name(props[e].actor, nm, sizeof nm), coop_rd(props[e].actor + COOP_ACTOR_POS, q, 12);
            rt_log("coop: test: pickup %.2f s: mine %u actor %llx (%s) at %.2f %.2f %.2f, seen %d ticks ago", now, props[e].id,
                   (unsigned long long)props[e].actor, nm, q[0], q[1], q[2], prop_tick - props[e].seen);
        }
}
static struct { uint32_t id; float pos[3], q[4]; int tick, here; uint8_t flags; char att[COOP_FUSE_NAME]; } objs_sent[COOP_OBJS];
static int objs_sent_n, objs_tick;
void objs_send(const CoopObj *cur, int n) {
    static uint8_t pk[COOP_OBJS_PACKET_MAX];
    int in_pk = 0, budget = OBJS_PER_TICK;
    objs_tick++;
#define OBJS_PUT(o) do { memcpy(pk + 4 + in_pk * sizeof(CoopObj), (o), sizeof(CoopObj)); \
        if (++in_pk == COOP_OBJS_PER_PACKET) { uint16_t h[2] = {(uint16_t)in_pk, COOP_OBJS_LIST}; memcpy(pk, h, 4); \
            coop_net_objs_send(pk, 4 + in_pk * (int)sizeof(CoopObj)); in_pk = 0; } budget--; } while (0)
    for (int j = 0; j < objs_sent_n; j++) objs_sent[j].here = 0;
    // Marked here first, all of them: marked only by the loop that stops at the budget, the ones after it went for
    // gone, unsaid, and were sent as new the next tick (code review, 2026-11-06).
    for (int i = 0; i < n; i++)
        for (int j = 0; j < objs_sent_n; j++)
            if (objs_sent[j].id == cur[i].id) { objs_sent[j].here = 1; break; }
    for (int pass = 0; pass < 2; pass++)   // what changed first, then the once-a-second refreshes
        for (int i = 0; i < n && budget > 0; i++) {
            const CoopObj *o = &cur[i];
            int j = 0;
            while (j < objs_sent_n && objs_sent[j].id != o->id) j++;
            if (j < objs_sent_n) objs_sent[j].here = 1;
            int changed = j == objs_sent_n;
            if (!changed) {
                float dx = o->pos[0] - objs_sent[j].pos[0], dy = o->pos[1] - objs_sent[j].pos[1], dz = o->pos[2] - objs_sent[j].pos[2];
                float dq = fabsf(o->q[0] - objs_sent[j].q[0]) + fabsf(o->q[1] - objs_sent[j].q[1]) + fabsf(o->q[2] - objs_sent[j].q[2]) +
                           fabsf(o->q[3] - objs_sent[j].q[3]);
                changed = dx * dx + dy * dy + dz * dz > 1e-4f || dq > 2e-3f || strcmp(objs_sent[j].att, o->att) || objs_sent[j].flags != o->flags;
            }
            int due = !changed && objs_tick - objs_sent[j].tick >= OBJS_REFRESH;
            if (pass == 0 ? !changed : !due) continue;
            if (j == objs_sent_n) {
                if (objs_sent_n == COOP_OBJS) continue;
                objs_sent_n++, objs_sent[j].here = 1;
            }
            objs_sent[j].id = o->id, objs_sent[j].tick = objs_tick, objs_sent[j].flags = o->flags;
            memcpy(objs_sent[j].pos, o->pos, 12), memcpy(objs_sent[j].q, o->q, 16), memcpy(objs_sent[j].att, o->att, sizeof objs_sent[j].att);
            OBJS_PUT(o);
        }
    for (int j = 0; j < objs_sent_n;) {   // gone: said once, then forgotten
        if (objs_sent[j].here) { j++; continue; }
        if (budget <= 0) { j++; continue; }   // said when there is room (forgotten unsaid, its copy stayed)
        CoopObj gone = {.id = objs_sent[j].id};
        OBJS_PUT(&gone);
        objs_sent[j] = objs_sent[--objs_sent_n];
    }
    if (in_pk) {
        uint16_t h[2] = {(uint16_t)in_pk, COOP_OBJS_LIST};
        memcpy(pk, h, 4);
        coop_net_objs_send(pk, 4 + in_pk * (int)sizeof(CoopObj));
    }
#undef OBJS_PUT
}
// ---- What a leaving player's enemies dropped (the tester, 2026-11-30: "They stay") --------------------------------------
// A drop is its owner's game's made object, shown elsewhere as copies, and every copy went with its owner. Now a drop
// (COOP_OBJ_DROP in its listing: what an enemy, a broken thing or a dragon left, coop_enemy_loot.c) stays with the players
// who go on:
// - The leave. A clean leave (LEAVE), a crash or a lost link (6 s without a state) and this game's own end of session all
//   come to mir_release_all. A silent owner's drops are kept listed until then (objs_receive: unheard for 1.25 s they went
//   before the leave was known). One game takes each over: of the players still here the one with the lowest number; the
//   others keep their copy as it is until that game's claim comes, or take it themselves 2 s on. The copy itself, where it
//   stands, becomes the taker's made object (its number, listing and pick-up are as any made object's), and another's copy
//   becomes the copy of that, so nothing is made anew. A drop this game had not made its copy of yet is made by the taker.
// - What it is: a copy is made with its weapon's durability, its modifier and its fused material (weapon_create), a chest
//   with its drop table and drop actor (coop_chest.c), each item is one actor. A drop of a copy enemy's own hand that was
//   paired with its owner's (adopted) has another modifier than the owner's: it is made anew when they differ.
// - Coming back. Each game states its world, a random number drawn once a process (a player's number and its incarnation
//   change with every join), and names a drop by its owner's world and number. A player who was only cut off lists its own
//   still lying: the taker's becomes a copy of that again, in place. One this game's player picked up meanwhile: the owner
//   is told, as of any pick-up (take_note), and its own goes. One the owner picked up or broke meanwhile: it says so
//   (drop_gone), and the taker's goes. Both picked it up: each keeps its own, which nothing can undo. A process begun anew
//   has another world: nothing of the old one lies in it.
// - Two takers (each saw the other's leave as well, or neither the lowest): the claims meet, the lower number's stays.
// - Not these: what the leaving player threw, dropped or held, its arrows, bombs and devices (made, not drops), its
//   stand-in's gear (no objects), what its auto placement made (this game's own makes those now), what an enemy holds (the
//   enemy sync's). They go as before.
// - A travel or an unload is no leave: "A drop whose owner goes away", below.
// What travels: OBJS kind 9, entries of a CoopObj (flags: what it says; pos[0]: the number; q: the world; id: the
// sender's number). Checked: a world is its sender's word about itself alone and no other player here may have it, a
// claim on a player's drop counts only while that player is not heard, one pick-up's word only of the sender's own.
enum { LEFT_HELLO = 1, LEFT_CLAIM, LEFT_GONE, LEFT_AWAY };   // (LEFT_AWAY: "A drop whose owner goes away")
#define LEFT_N 128
static struct {
    uint64_t w, by_w, actor;           // its owner's world; who has it now (L_OTHER); its actor here
    uint32_t n, by_n, my_n, gen;       // its owner's number; the number it has there; this game's
    int st, owner, at, tries;          // owner: its owner's player number then; at: left_now of its state
    int unl;                           // taken over from an owner that unloaded it: its number never comes back, whatever late packet lists it
    int say, thrown;                   // say: its claim said until then, its owner here or not; thrown: no drop, what its owner's player put there
    char name[48], att[COOP_FUSE_NAME];
    float pos[3], rot[9];
    int32_t life, att_life, ex;
} left_[LEFT_N];
static int left_now, left_say;   // ticks; until when the claims are said again
static _Atomic uint32_t n_left_took, n_left_made, n_left_back, n_left_yield, n_left_lost;
uint64_t coop_left_world(void) {
    static uint64_t w;
    while (!w) {
        w = plat_unix_time_ns() ^ ((uint64_t)plat_process_id() << 40) ^ plat_now_ns() * 0x9e3779b97f4a7c15ull;
        w = (w ^ (w >> 30)) * 0xbf58476d1ce4e5b9ull, w = (w ^ (w >> 27)) * 0x94d049bb133111ebull, w ^= w >> 31;
    }
    return w;
}
static int left_find(uint64_t w, uint32_t n) { for (int i = 0; i < LEFT_N; i++) if (left_[i].st && w && left_[i].w == w && left_[i].n == n) return i; return -1; }
static int left_new(uint64_t w, uint32_t n) {
    int f = -1;
    for (int i = 0; i < LEFT_N && f < 0; i++) if (!left_[i].st) f = i;
    for (int i = 0; i < LEFT_N && f < 0; i++) if (left_[i].st == L_OTHER) f = i;
    for (int i = 0; i < LEFT_N && f < 0; i++) if (left_[i].st == L_DONE) f = i;
    if (f < 0) return -1;
    memset(&left_[f], 0, sizeof left_[f]);
    left_[f].w = w, left_[f].n = n, left_[f].at = left_now;
    return f;
}
static int left_unloaded(const Slot *s, uint32_t n) { int i = left_find(PEER(s)->world, n); return i >= 0 && left_[i].unl; }
static Slot *left_slot(uint64_t w) {   // the player here whose world that is
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) if (w && obj_peer[i].world == w && slot_source(slot_at(i)) == SRC_NET && slot_state(slot_at(i)) != FREE && slot_state(slot_at(i)) != LET_GO) return slot_at(i);
    return NULL;
}
static int heard_2s(int id, void *u) {
    (void)u;
    NetState st;
    uint64_t age = 0;
    return coop_net_remote(id, &st, &age) && age < COOP_STATE_FRESH_NS;
}
static int left_first(void) {   // the lowest player number here (this game's own when it is in no session)
    return coop_net_on() && coop_net_id() ? coop_net_lowest(heard_2s, NULL) : 0;
}
static int left_alive(int i) {
    return left_[i].actor && coop_actor_id(left_[i].actor) == left_[i].gen && coop_actor_live(left_[i].actor);
}
// This game's own drops that were picked up or broken here, by their numbers (coop_life.c's delete hook, any thread; a
// weapon taken into this Link's gear is no delete). Said to a player who comes, which may have taken one over.
#define DROP_GONE_N 128
static uint32_t drop_gone[DROP_GONE_N];
static unsigned drop_gone_n;
static PlatMutex drop_gone_lk = PLAT_MUTEX_INIT;
int coop_drop_taken(uint32_t n) {
    int had = 0;
    plat_mutex_lock(&drop_gone_lk);
    for (int i = 0; i < DROP_GONE_N && !had; i++) had = n && drop_gone[i] == n;
    plat_mutex_unlock(&drop_gone_lk);
    return had;
}
static void drop_gone_put(uint32_t n) {
    if (!n || coop_drop_taken(n)) return;
    plat_mutex_lock(&drop_gone_lk);
    drop_gone[drop_gone_n++ % DROP_GONE_N] = n;
    plat_mutex_unlock(&drop_gone_lk);
}
static void unload_seen(uint64_t a, uint32_t reason, int ours);   // ("A drop whose owner goes away", below)
void coop_players_drop_deleted(uint64_t a, uint32_t reason, int ours) {   // (a delete request's entry: reason 0 is a pick-up's or a break's, 3 to 6 an unload's; ours: this code's call, which passes 3 as well)
    if (a) unload_seen(a, reason, ours);
    coop_star_deleted(a, reason, ours);   // coop_star.c
    if (reason || !a) return;
    for (int e = 0; e < PROPS_N; e++) if (props[e].actor == a && props[e].made && props[e].drop && props[e].gen == coop_actor_id(a)) drop_gone_put(props[e].id);
}
// Whether another game's drop of this number is not to be made here now: its world not stated yet (5 s at most).
static int left_hold(const Slot *s, const CoopObj *o) { return (o->flags & COOP_OBJ_DROP) && !PEER(s)->world && slot_live_ticks(s) < 300; }
static void left_fill(int i, const char *name, const char *att, const float pos[3], const float rot[9], int32_t life, int32_t att_life, int32_t ex) {
    snprintf(left_[i].name, sizeof left_[i].name, "%s", name), snprintf(left_[i].att, sizeof left_[i].att, "%s", att);
    memcpy(left_[i].pos, pos, 12), memcpy(left_[i].rot, rot, 36);
    left_[i].life = life, left_[i].att_life = att_life, left_[i].ex = ex;
}
// Its actor here, from now on this game's made object and a drop of this game's. 0: no room in the table.
static int left_mine(int i) {
    uint64_t a = left_[i].actor;
    int e = -1;
    for (int j = 0; j < PROPS_N; j++) if (props[j].actor == a) props[j].actor = 0;
    for (int j = 0; j < PROPS_N && e < 0; j++) if (!props[j].actor) e = j;
    if (e < 0) return 0;
    memset(&props[e], 0, sizeof props[e]);
    props[e].actor = a, props[e].gen = coop_actor_id(a), props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick - 10, props[e].seen = prop_tick;
    props[e].near_me = 1, props[e].moved = prop_tick, props[e].loot = props[e].drop = !left_[i].thrown;
    snprintf(props[e].name, sizeof props[e].name, "%s", left_[i].name);
    if (!coop_rd(a + COOP_ACTOR_POS, props[e].last, 12)) memcpy(props[e].last, left_[i].pos, 12);
    for (int k = 0; k < 64; k++) if (driven[k].actor == a) driven[k].actor = 0;
    coop_enemy_loot_adopt(a);
    left_[i].my_n = props[e].id, left_[i].st = L_MINE, left_[i].at = left_now;
    if (coop_chest_name(left_[i].name)) coop_chest_move(left_[i].owner, left_[i].n, coop_net_id(), props[e].id);
    // (a drop the leaving game had itself taken over from a third: that one's name for it is ours to know as well)
    for (int j = 0; j < LEFT_N; j++)
        if (j != i && left_[j].st == L_OTHER && left_[j].by_w == left_[i].w && left_[j].by_n == left_[i].n)
            left_[j].st = L_MINE, left_[j].actor = a, left_[j].gen = left_[i].gen, left_[j].my_n = props[e].id, left_[j].at = left_now;
    uint32_t n = atomic_fetch_add(&n_left_took, 1) + 1;
    if (n <= 100) rt_log("coop: left: player %d's %s (number %u) stays: this game's now (number %u; %u so far)", left_[i].owner, left_[i].name, left_[i].n, props[e].id, n);
    left_say = left_now + 600;
    return 1;
}
// An actor here is, from now on, the copy of a player's object n (as a hand-over's: obj_handover_apply).
static int left_copy_of(Slot *ns, uint32_t n, uint64_t a, const char *name) {
    int k = 0;
    while (k < COOP_OBJS && MIRS(ns)[k].state) k++;
    if (k == COOP_OBJS) return 0;
    for (int j = 0; j < PROPS_N; j++) if (props[j].actor == a) props[j].actor = 0;
    memset(&MIRS(ns)[k], 0, sizeof MIRS(ns)[k]);
    MIRS(ns)[k].id = n, MIRS(ns)[k].state = LIVE, MIRS(ns)[k].actor = a, MIRS(ns)[k].gen = coop_actor_id(a), MIRS(ns)[k].ticks = COPY_WARMUP, MIRS(ns)[k].flags = COOP_OBJ_DROP;
    MIRS(ns)[k].keep_until = taken_tick + 180;
    snprintf(MIRS(ns)[k].name, sizeof MIRS(ns)[k].name, "%s", name);
    coop_rd(a + COOP_ACTOR_POS, MIRS(ns)[k].pos, 12), coop_rd(a + COOP_ACTOR_ROT, MIRS(ns)[k].rot, 36);
    uint64_t at = strncmp(name, "Weapon_", 7) ? 0 : coop_gear_attachment(a);
    if (at) coop_actor_name(at, MIRS(ns)[k].att_name, sizeof MIRS(ns)[k].att_name);
    MIRS(ns)[k].life_set = 3;
    copies_live[slot_index(ns)]++;
    return 1;
}
static int left_in_use(uint64_t a) {   // in a hand here: this Link's gear, its Ultrahand, fused to its gear, an enemy's
    return in_my_gear(a) || coop_held_here(a) || fuse_busy(a) || coop_link_lift_holds(a) || coop_enemy_hand_holder(a) != 0;
}
static void left_forget(uint64_t a) { for (int j = 0; j < LEFT_N; j++) if (a && left_[j].actor == a) left_[j].st = L_FREE, left_[j].actor = 0; }
// (mir_release_all: player s goes) its copy k here, or the one wanted. 1: kept or taken over, nothing of it to delete.
static int left_take(Cpu *c, Slot *s, int k) {
    if (!(MIRS(s)[k].flags & COOP_OBJ_DROP) || MIRS(s)[k].blowing || !MIRS(s)[k].state) return 0;
    if (!strcmp(MIRS(s)[k].name, COOP_STAR_NAME)) return 0;   // (a star run again from where it lies would fly off: coop_star.c keeps what it leaves)
    int i = left_find(PEER(s)->world, MIRS(s)[k].id), alive = MIRS(s)[k].state == LIVE && copy_alive(s, k);
    if (i >= 0 && left_[i].st != L_FREE) return 0;   // (another game's already, or done with)
    if (MIRS(s)[k].state == LIVE && !alive) return 0;
    if (alive && (left_in_use(MIRS(s)[k].actor) || copy_fuse_busy(s, k))) return 0;
    if ((i = left_new(PEER(s)->world, MIRS(s)[k].id)) < 0) {
        atomic_fetch_add(&n_left_lost, 1);
        rt_log("coop: left: player %d's %s (number %u) goes: the table of taken-over drops is full", slot_net_id(s), MIRS(s)[k].name, MIRS(s)[k].id);
        return 0;
    }
    left_fill(i, MIRS(s)[k].name, MIRS(s)[k].att_name, MIRS(s)[k].pos, MIRS(s)[k].rot, MIRS(s)[k].life, MIRS(s)[k].att_life, MIRS(s)[k].ex);
    left_[i].owner = slot_net_id(s);
    if (MIRS(s)[k].state == REQUESTED) coop_handle_release(c, MIRS(s)[k].handle);
    if (alive) {
        left_[i].actor = MIRS(s)[k].actor, left_[i].gen = coop_actor_id(MIRS(s)[k].actor);
        if (MIRS(s)[k].adopted && weapon_ex(left_[i].actor) != left_[i].ex) copy_delete(c, s, k), left_[i].actor = 0;   // (its own enemy's weapon, of another modifier: made anew as its owner's was)
    }
    MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
    int first = left_first();
    if (first && first != coop_net_id()) left_[i].st = L_WAIT;
    else if (!left_[i].actor) left_[i].st = L_MAKE;
    else if (!left_mine(i)) left_[i].st = L_WAIT;   // (no room: tried again)
    if (left_[i].actor && left_[i].st == L_WAIT) set_driven(left_[i].actor);
    return 1;
}
// (coop_enemy_loot.c) A drop this game refused to make, since another's was to be sent, and that game left before it sent
// it: made here, by the lowest player number here, the others waiting for its claim. w, n: its name in every game that
// refused it (0: only this game's).
void coop_left_make(const char *name, const float pos[3], uint64_t w, uint32_t n, int owner) {
    static const float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (left_find(w, n) >= 0) return;
    int i = left_new(w, n), first = left_first();
    if (i < 0 || (!w && first && first != coop_net_id())) { if (i >= 0) left_[i].st = L_FREE; return; }
    left_fill(i, name, "", pos, rot, 0, 0, 0);
    left_[i].owner = owner, left_[i].st = first && first != coop_net_id() ? L_WAIT : L_MAKE;
}
// How many drops of that name player `from` (0: anyone) lists within m of p, first listed within the last `ticks`
// (coop_enemy_loot.c: whether a refused one came).
int coop_left_listed(int from, const char *name, const float p[3], float m, int ticks) {
    int n = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = slot_at(i);
        for (int j = 0; slot_source(s) == SRC_NET && slot_state(s) != FREE && (!from || slot_net_id(s) == from) && j < COOP_OBJS; j++) {
            const CoopObj *o = &PEER(s)->objs_want[j];
            if (!o->id || !(o->flags & COOP_OBJ_DROP) || strcmp(o->name, name) || taken_tick - PEER(s)->objs_first[j] > ticks) continue;
            float d2 = 0;
            for (int k = 0; k < 3; k++) d2 += (o->pos[k] - p[k]) * (o->pos[k] - p[k]);
            n += d2 <= m * m;
        }
    }
    return n;
}
#define LEFT_MK 8
static struct { _Alignas(16) uint8_t handle[0x40], link[0x40]; int i, frames; } left_mk[LEFT_MK];   // (i: the entry + 1)
static void left_make_tick(Cpu *c) {
    for (int k = 0; k < LEFT_MK; k++) {
        if (!left_mk[k].i) {
            int i = -1;
            for (int j = 0; j < LEFT_N && i < 0; j++) {
                int busy = left_[j].st != L_MAKE || left_[j].at > left_now;
                for (int q = 0; q < LEFT_MK; q++) busy |= left_mk[q].i == j + 1;
                if (!busy) i = j;
            }
            if (i < 0) continue;
            memset(&left_mk[k], 0, sizeof left_mk[k]);
            int ok = coop_chest_name(left_[i].name) ? coop_chest_create(c, left_[i].owner, left_[i].n, left_[i].name, left_[i].pos, left_[i].rot, left_mk[k].handle)
                     : !strncmp(left_[i].name, "Weapon_", 7) ? weapon_create(c, left_[i].name, left_[i].att, left_[i].pos, left_[i].rot, left_mk[k].handle, left_[i].life, left_[i].ex)
                                                             : coop_request_create(c, left_[i].name, left_[i].pos, left_[i].rot, left_mk[k].handle);
            if (ok) left_mk[k].i = i + 1;
            else if (++left_[i].tries < 20) left_[i].at = left_now + 60;   // (its pack not loaded, or a load: asked again each second)
            else {
                atomic_fetch_add(&n_left_lost, 1);
                rt_log("coop: left: %s of player %d (number %u) could not be made here", left_[i].name, left_[i].owner, left_[i].n);
                left_[i].st = L_FREE;
            }
            continue;
        }
        int i = left_mk[k].i - 1, st = coop_handle_status(left_mk[k].handle);
        if (st == 3) {
            uint64_t ref = 0, a = coop_claim(c, left_mk[k].handle, left_mk[k].link, &ref);
            left_mk[k].i = 0;
            if (left_[i].st != L_MAKE) { if (a) coop_deleted_here(a), coop_players_gone_delete(c, a, "left"); continue; }   // (its owner came back, or another's claim came, meanwhile)
            if (!a) { left_[i].at = left_now + 60; continue; }
            left_[i].actor = a, left_[i].gen = coop_actor_id(a);
            if (coop_chest_name(left_[i].name)) coop_chest_copy_made(left_[i].owner, left_[i].n, a);
            atomic_fetch_add(&n_left_made, 1);
            if (!left_mine(i)) left_[i].st = L_WAIT, set_driven(a);
        } else if (st == 4 || ++left_mk[k].frames > 600) {
            coop_handle_release(c, left_mk[k].handle), left_mk[k].i = 0;
            if (left_[i].st == L_MAKE) left_[i].at = left_now + 60, left_[i].tries++;
        }
    }
}
// Its owner lists it again: this game's becomes its copy, where it stands. In a hand here it is this game's: told so.
static void left_back(Slot *s, int i) {
    uint64_t a = left_[i].actor;
    int mine = left_[i].st == L_MINE, live = left_alive(i);
    uint32_t my_n = left_[i].my_n, n = left_[i].n;
    char nm[48];
    memcpy(nm, left_[i].name, sizeof nm);
    if (live && left_in_use(a)) {
        take_note(slot_net_id(s), n);
        left_[i].st = L_DONE, left_[i].at = left_now;
        rt_log("coop: left: player %d lists its %s (number %u) again, and it is in a hand here: told so", slot_net_id(s), nm, n);
        return;
    }
    if (live && left_copy_of(s, n, a, nm) && coop_chest_name(nm)) coop_chest_move(mine ? coop_net_id() : left_[i].owner, mine ? my_n : n, slot_net_id(s), n);
    if (a) left_forget(a);
    left_[i].st = L_FREE, left_[i].actor = 0;
    atomic_fetch_add(&n_left_back, 1);
    rt_log("coop: left: player %d lists its %s (number %u) again: %s", slot_net_id(s), nm, n, live ? "this game's is its copy again" : "none of it here yet");
}
// Player p's claim: it has w's drop n, as its own number m.
static void left_claimed(Cpu *c, Slot *p, uint64_t w, uint32_t n, uint32_t m) {
    Slot *os = left_slot(w);
    NetState st;
    uint64_t age = 0;
    int away = left_find(w, n) >= 0 && left_[left_find(w, n)].unl;   // (unloaded by its owner, which names who has it: "A drop whose owner goes away")
    for (int j = 0; os && j < COOP_OBJS; j++) away |= PEER(os)->objs_want[j].id == n && (PEER(os)->objs_want[j].flags & COOP_OBJ_AWAY);
    if (os && !away && coop_net_remote(slot_net_id(os), &st, &age) && age < 1000000000ull) return;   // (its owner is here: its own word counts)
    int i = left_find(w, n), me = coop_net_id();
    if (os) {   // (its leave not seen here yet)
        for (int j = 0; j < COOP_OBJS; j++) if (PEER(os)->objs_want[j].id == n && (PEER(os)->objs_want[j].flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS))) PEER(os)->objs_want[j].id = 0;
        for (int k = 0; k < COOP_OBJS; k++) {
            if (MIRS(os)[k].state != LIVE || MIRS(os)[k].id != n || !(MIRS(os)[k].flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS)) || !copy_alive(os, k)) continue;
            uint64_t a = MIRS(os)[k].actor;
            char nm[48];
            memcpy(nm, MIRS(os)[k].name, sizeof nm);
            MIRS(os)[k].state = FREE, MIRS(os)[k].actor = 0;
            if (left_copy_of(p, m, a, nm) && coop_chest_name(nm)) coop_chest_move(slot_net_id(os), n, slot_net_id(p), m);
        }
    }
    if (i < 0 && (i = left_new(w, n)) < 0) return;
    if (left_[i].st == L_MINE && slot_net_id(p) > me) { left_say = left_now + 600, left_[i].say = left_now + 300; return; }   // (theirs goes, on this game's claim)
    if (left_[i].st == L_DONE) take_note(slot_net_id(p), m);   // (picked up here: theirs goes)
    else if ((left_[i].st == L_MINE || left_[i].st == L_WAIT) && left_alive(i)) {
        uint64_t a = left_[i].actor;
        int mine = left_[i].st == L_MINE, use = left_in_use(a);
        if (use) take_note(slot_net_id(p), m);
        else if (left_copy_of(p, m, a, left_[i].name)) { if (coop_chest_name(left_[i].name)) coop_chest_move(mine ? me : left_[i].owner, mine ? left_[i].my_n : n, slot_net_id(p), m); }
        else coop_deleted_here(a), coop_players_gone_delete(c, a, "left");
        if (mine) atomic_fetch_add(&n_left_yield, 1);
        rt_log("coop: left: player %d has %s (its owner's number %u) as its own number %u: %s", slot_net_id(p), left_[i].name, n, m, use ? "in a hand here, told so" : "this game's is its copy");
        for (int j = 0; j < LEFT_N; j++) if (j != i && left_[j].st == L_MINE && left_[j].actor == a) left_[j].st = L_OTHER, left_[j].by_w = PEER(p)->world, left_[j].by_n = m, left_[j].actor = 0;
    }
    left_[i].st = L_OTHER, left_[i].by_w = PEER(p)->world, left_[i].by_n = m, left_[i].actor = 0, left_[i].at = left_now;
    if (away) left_[i].unl = 1;
}
// Player p picked up or broke its own drop n, which this game may have taken over meanwhile.
static void left_gone(Cpu *c, Slot *p, uint32_t n) {
    int i = left_find(PEER(p)->world, n);
    if (i < 0 || (left_[i].st != L_MINE && left_[i].st != L_WAIT && left_[i].st != L_MAKE)) return;
    uint64_t a = left_[i].actor;
    int live = left_[i].st != L_MAKE && left_alive(i), use = live && left_in_use(a);
    rt_log("coop: left: player %d picked up or broke its %s (number %u) while it was away: %s", slot_net_id(p), left_[i].name, n, use ? "in a hand here too, both have one" : "this game's goes");
    if (live && !use) {
        uint64_t at = strncmp(left_[i].name, "Weapon_", 7) ? 0 : coop_gear_attachment(a);
        for (int j = 0; j < PROPS_N; j++) if (props[j].actor == a) props[j].actor = 0;
        coop_deleted_here(a), coop_players_gone_delete(c, a, "left"), orphan_note(at), set_driven(a);
    }
    if (a) left_forget(a);
    left_[i].st = L_FREE, left_[i].actor = 0;
}
static void away_claimed(int from, uint32_t n, uint32_t m);   // ("A drop whose owner goes away", below)
static void away_take(Cpu *c, Slot *s, uint32_t n);
static void left_msg(Cpu *c, const CoopObj *o, int from) {   // (OBJS kind 9)
    static CoopRate rate[COOP_MAX_PLAYERS + 1];
    uint64_t now = plat_now_ns(), w;
    uint32_t n;
    if (!coop_net_valid_id(from)) return;
    if (!coop_rate_take(&rate[from], now, 4 * (LEFT_N + DROP_GONE_N))) return;
    memcpy(&n, &o->pos[0], 4), memcpy(&w, &o->q[0], 8);
    if (o->flags == LEFT_CLAIM && w == coop_left_world()) { if (o->id) away_claimed(from, n, o->id); return; }   // (of this game's own, unloaded here)
    Slot *s = slot_for(SRC_NET, from);
    if (!s || !w || !o->id) return;
    if (o->flags == LEFT_HELLO) {
        Slot *os = left_slot(w);
        // (a player states one world for as long as they are here: a process has one. Another one is taken only when it names no
        // player who is gone, whose kept drops its LEFT_GONE could end. One who leaves and comes back as a gone player cannot
        // be told from that player: every game has heard every world)
        int other = PEER(s)->world && PEER(s)->world != w, gone = 0;
        for (int i = 0; other && i < LEFT_N && !gone; i++) gone = left_[i].st && left_[i].w == w;
        if (gone) {
            static uint32_t n_ref;
            if (n_ref++ < 20) rt_log("coop: left: player %d, whose world is known, states a gone player's: not taken (%u so far)", from, n_ref);
            return;
        }
        if (w != coop_left_world() && (!os || os == s)) PEER(s)->world = w;
        return;
    }
    if (!PEER(s)->world) return;
    if (o->flags == LEFT_CLAIM && w != coop_left_world() && w != PEER(s)->world) left_claimed(c, s, w, n, o->id);
    else if (o->flags == LEFT_GONE && w == PEER(s)->world) left_gone(c, s, n);
    else if (o->flags == LEFT_AWAY && w == PEER(s)->world && n == (uint32_t)coop_net_id()) away_take(c, s, o->id);
}
static void left_send(int what, uint32_t id, uint32_t n, uint64_t w) {   // (id 0: what is waiting goes)
    static uint8_t pk[COOP_OBJS_PACKET_MAX];
    static int in_pk;
    if (id) {
        CoopObj o;
        memset(&o, 0, sizeof o);
        o.id = id, o.flags = (uint8_t)what;
        snprintf(o.name, sizeof o.name, "left");
        memcpy(&o.pos[0], &n, 4), memcpy(&o.q[0], &w, 8);
        memcpy(pk + 4 + in_pk++ * sizeof o, &o, sizeof o);
    }
    if (in_pk && (!id || in_pk == COOP_OBJS_PER_PACKET)) {
        uint16_t h[2] = {(uint16_t)in_pk, COOP_OBJS_LEFT};
        memcpy(pk, h, 4);
        coop_net_objs_send(pk, 4 + in_pk * (int)sizeof(CoopObj));
        in_pk = 0;
    }
}
// ---- A drop whose owner goes away (the tester, 2026-11-30: "It stays") ---------------------------------------------------
// A drop, or an item or weapon its owner's player put there, unloaded by its owner's game alone (that Link travelled, walked
// out of its range, went into a shrine, the Depths or the sky, or loaded a save) stays for a player beside it, by W7's
// take-over:
// - Told by the delete's reason [read: main+0x63baa8, which the plain, the deferred (its reason kept at +0x444) and
//   the teardown's deletes all call; facts/engine.md 4.2]: 3, 5 far, 4 a load's teardown, 6 a map unit. 0, 8, 9 are its destroy or pick-up,
//   1, 2 a create's; 7 and 10 are not read and count as none. This code deletes run-time actors with 3 as well: its calls
//   return to RT_RET_HOST and are not counted. A request can be refused and is asked again each frame: what is noted
//   counts only once its actor is seen gone, and only if it was listed within the last 10 ticks, loose then, with the
//   place, weapon and material listed (at_list). A placed actor is not handed over: its own game makes it again.
// - While no one has it the owner goes on listing it as it was (COOP_OBJ_AWAY), so every copy is kept and none is made, at
//   most 10 s, and asks one player by name (LEFT_AWAY), 1.5 s each in turn: those in the map it lay in and within AWAY_M
//   of it, the nearest first. With none, its listing ends after 2 s and the copies go, as before.
// - Asked, a player's game takes its copy over when it stands alive and in no hand there, its Link is within AWAY_M and
//   in no load. It never makes one: what no player has loaded goes. The claim ends the owner's listing; every other copy
//   becomes the copy of the taker's, and the owner's game makes its copy when the taker lists it.
// - From then on it is the taker's made object: the single game's own lapse and range rules are its actor's, in the
//   taker's game, and it can be handed on in turn. A game that unloaded it itself takes it back only within 30 m.
// - In follow mode the two Links travel together, the follower some seconds later (7 s in play-20261129-hinox): a player
//   whose game follows this one's, or whom this game follows, is never asked, nor takes (away_with; not with F9 on).
// - A copy this game unloaded (its own Link's travel) is wanted again, with no word of a pick-up or a destroy to its owner.
// - Not these: what is no item and no weapon and was no drop (a felled thing a player moved, a Zonai device, an autobuilt
//   part): driven by what holds or built them. A carried box is the map's, so every game has its own, where it was left. Arrows, whose number is the arrow code's. What the auto placement made: each game makes its own.
#define AWAY_M 100.0f     // (as far as a drop at rest is sent, LOOT_SEND_M)
#define AWAY_N 256        // (an area's objects all at once, with the tick stopped in the load)
#define AWAY_TICKS 600
#define AWAY_ASK 90
static struct { CoopObj o; uint16_t map; uint32_t gen; int tick; } at_list[PROPS_N];   // (an entry's last listing)
static struct { CoopObj o; uint64_t actor; uint32_t gen; uint16_t map; int st, tick, said; } away[AWAY_N];   // st: 1 asked to unload, 2 unloaded and listed on
static struct { uint64_t actor; uint32_t gen; } unloaded_[256];                          // (copies of others' this game unloaded)
static unsigned unloaded_n, away_lost;
static struct { char name[48]; float pos[3]; int tick; } away_was[32];                   // (what this game unloaded, lately)
static unsigned away_was_n;
static PlatMutex away_lk = PLAT_MUTEX_INIT;
static void away_listed(int e, const CoopObj *o) {
    plat_mutex_lock(&away_lk);
    at_list[e].o = *o, at_list[e].map = coop_map_here(), at_list[e].gen = props[e].gen;
    at_list[e].tick = coop_actor_placed(props[e].actor) ? 0 : prop_tick;
    plat_mutex_unlock(&away_lk);
}
static void unload_seen(uint64_t a, uint32_t reason, int ours) {   // (the delete request's hook, any thread)
    int32_t st = 0;
    uint32_t w28 = 0, id = coop_actor_id(a);
    if (!id || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || (st >= 7 && st <= 11) || (coop_rd(a + 0x28, &w28, 4) && (w28 >> 17 & 1))) return;   // (going already: the request is refused)
    int un = reason >= 3 && reason <= 6 && !ours;
    plat_mutex_lock(&away_lk);
    for (int i = 0; i < AWAY_N; i++) if (away[i].st == 1 && away[i].actor == a && away[i].gen == id) { away[i].tick = prop_tick; if (!un) away[i].st = 0; goto out; }
    for (int i = 0; i < 256; i++) if (unloaded_[i].actor == a && unloaded_[i].gen == id) { if (!un) unloaded_[i].actor = 0; goto out; }
    if (!un) goto out;
    for (int e = 0; e < PROPS_N; e++) {
        if (props[e].actor != a || props[e].gen != id || !props[e].made) continue;
        if (at_list[e].gen != id || at_list[e].o.id != props[e].id || !at_list[e].tick || prop_tick - at_list[e].tick > 10) goto out;
        int f = 0;
        while (f < AWAY_N && away[f].st) f++;
        if (f == AWAY_N) { away_lost++; goto out; }
        memset(&away[f], 0, sizeof away[f]);
        away[f].o = at_list[e].o, away[f].map = at_list[e].map, away[f].actor = a, away[f].gen = id, away[f].st = 1, away[f].tick = prop_tick;
        goto out;
    }
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; copies_live[i] && k < COOP_OBJS; k++)
            if (mir_of[i][k].state == LIVE && mir_of[i][k].actor == a && mir_of[i][k].gen == id) { unloaded_[unloaded_n].actor = a, unloaded_[unloaded_n].gen = id, unloaded_n = (unloaded_n + 1) % 256; goto out; }
    for (int i = 0; i < LEFT_N; i++)
        if (left_[i].st == L_WAIT && left_[i].actor == a && left_[i].gen == id) { unloaded_[unloaded_n].actor = a, unloaded_[unloaded_n].gen = id, unloaded_n = (unloaded_n + 1) % 256; goto out; }
out:
    plat_mutex_unlock(&away_lk);
}
static int copy_unloaded(uint64_t a, uint32_t gen) {
    int had = 0;
    plat_mutex_lock(&away_lk);
    for (int i = 0; i < 256 && !had; i++) had = a && unloaded_[i].actor == a && unloaded_[i].gen == gen;
    plat_mutex_unlock(&away_lk);
    return had;
}
int coop_away_has(uint32_t id) {
    int had = 0;
    plat_mutex_lock(&away_lk);
    for (int i = 0; i < AWAY_N && !had; i++) had = away[i].st && away[i].o.id == id;
    plat_mutex_unlock(&away_lk);
    return had;
}
static int away_drop(uint32_t id) {   // (another player has picked it up or lifted it: no more of it here) 1: it was one
    int had = 0;
    plat_mutex_lock(&away_lk);
    for (int i = 0; i < AWAY_N; i++) if (away[i].st == 2 && away[i].o.id == id) away[i].st = 0, had = 1;
    plat_mutex_unlock(&away_lk);
    return had;
}
static void away_claimed(int from, uint32_t n, uint32_t m) {   // player from has this game's unloaded object n as its m
    if (!coop_net_valid_id(from) || !away_drop(n)) return;
    Slot *p = slot_for(SRC_NET, from);
    coop_chest_move(coop_net_id(), n, from, m);
    rt_log("coop: away: player %d has my object %u, which this game unloaded, as its own number %u (a slot for it: %d)", from, n, m, p != NULL);
}
// The squared distance to the nearest other player by its own state: in a travel the stand-ins go with the area, and a drop
// beside the one who stays was taken for far from every Link and no longer listed.
static float near2_net(const float *q) {
    static NetState st;
    static float at[COOP_MAX_PLAYERS + 1][3];   // (the players' places, read once a tick)
    static int n, tick = -1;
    float best = 1e18f;
    uint16_t here = coop_map_here();
    if (tick != prop_tick) {
        tick = prop_tick, n = 0;
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
            uint64_t age = 0;
            if (id != coop_net_id() && coop_net_remote(id, &st, &age) && age <= 6000000000ull && st.map == here) memcpy(at[n++], st.pos, 12);
        }
    }
    for (int i = 0; i < n; i++) {
        float d = coop_dist2(q, at[i]);
        if (d < best) best = d;
    }
    return best;
}
// Follow mode (coop_follow.c): whether this game's Link keeps with the leader's, whatever holds it up for the moment (a menu,
// the leader's load, a mount). Not while the pad moves only the game in focus (F9): the player then moves one on purpose.
int away_follows(void) {
    int input_pad_focus_only(void);   // input.c
    const char *v = cfg_get("TOTK_COOP_FOLLOW"), *me = cfg_get("TOTK_COOP_NAME");
    return v && *v && !(me && !strncmp(me, v, 16)) && !input_pad_focus_only();
}
static int away_with(int id) {   // that player's Link and this game's travel together: it follows this one's game, or this follows it
    static NetState st;
    uint64_t age = 0;
    if (coop_net_remote(id, &st, &age) && (st.flags & COOP_ST_FOLLOWS_AWAY)) return 1;
    if (!away_follows()) return 0;
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][COOP_NAME_SIZE];
    const char *v = cfg_get("TOTK_COOP_FOLLOW");
    int n = coop_net_players(ids, names, COOP_MAX_PLAYERS);
    for (int i = 0; v && i < n; i++) if (ids[i] == id && !strncmp(names[i], v, 16)) return 1;
    return 0;
}
// The player asked for away[i] now: the k-th nearest of those who may have it. 0 none. *sure: every player's state is fresh.
static int away_who(int i, int k, int *sure) {
    static NetState st;
    float d[COOP_MAX_PLAYERS + 1];
    int n = 0;
    *sure = 1;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        uint64_t age = 0;
        const float *q = away[i].o.pos;
        d[id] = -1;
        if (id == coop_net_id() || !coop_net_remote(id, &st, &age)) continue;
        if (age > 1000000000ull) *sure = 0;
        if (age > 3000000000ull || st.map != away[i].map || away_with(id)) continue;
        float e = coop_dist2(q, st.pos);
        if (e <= AWAY_M * AWAY_M) d[id] = e, n++;
    }
    for (int left = n ? k % n : -1; left >= 0; left--) {
        int b = 0;
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) if (d[id] >= 0 && (!b || d[id] < d[b])) b = id;
        if (!left) return b;
        d[b] = -1;
    }
    return 0;
}
static void left_send(int what, uint32_t id, uint32_t n, uint64_t w);
// (report_props, on the game thread) What was asked to unload and is gone is listed on, and one player asked to have it.
static int away_list(CoopObj *out, int n, int max) {
    int asked = 0;
    static unsigned lost_said;
    plat_mutex_lock(&away_lk);
    for (int i = 0; i < AWAY_N; i++) {
        if (away[i].st == 1) {
            uint64_t a = away[i].actor;
            int there = coop_actor_id(a) == away[i].gen && coop_actor_live(a);
            if (there && (prop_tick - away[i].tick > 60 || in_my_gear(a))) away[i].st = 0;   // (no longer asked, or taken into a hand)
            if (there) continue;
            if (coop_drop_taken(away[i].o.id)) { away[i].st = 0; continue; }   // (picked up or broken: said so already)
            for (int e = 0; e < PROPS_N; e++) if (props[e].made && props[e].id == away[i].o.id) props[e].actor = 0;
            away[i].st = 2, away[i].tick = prop_tick, away[i].said = 0, away[i].o.flags |= COOP_OBJ_AWAY;
            unsigned w = away_was_n++ % 32;
            snprintf(away_was[w].name, sizeof away_was[w].name, "%s", away[i].o.name), memcpy(away_was[w].pos, away[i].o.pos, 12), away_was[w].tick = prop_tick;
        }
        if (away[i].st != 2) continue;
        int t = prop_tick - away[i].tick, sure = 0, who = away_who(i, t / AWAY_ASK, &sure);
        if (t > AWAY_TICKS || (!who && sure && t > 120)) {
            rt_log("coop: away: my %s (number %u), unloaded here, goes: %s", away[i].o.name, away[i].o.id, who ? "no player took it in 10 s" : "no player is beside it");
            away[i].st = 0;
            continue;
        }
        if (n < max) out[n++] = away[i].o;
        if (!who || t % 30 > 1) continue;   // (two ticks running: the packets are not on the reliable channel)
        if (!away[i].said) rt_log("coop: away: this game unloaded my %s (number %u); player %d is beside it and is asked to have it", away[i].o.name, away[i].o.id, who);
        away[i].said = 1;
        left_send(LEFT_AWAY, away[i].o.id, (uint32_t)who, coop_left_world()), asked = 1;
    }
    unsigned lost = away_lost;
    plat_mutex_unlock(&away_lk);
    if (asked) left_send(0, 0, 0, 0);
    if (lost != lost_said) lost_said = lost, rt_log("coop: away: %u objects unloaded here past the table's room: they go", lost);
    return n;
}
// Player s's game unloaded its object n and names this one to have it.
static void away_take(Cpu *c, Slot *s, uint32_t n) {
    int i = left_find(PEER(s)->world, n), k = 0;
    if (i >= 0 && left_[i].st == L_MINE) {   // (asked again: the claim was lost)
        left_[i].say = left_now + 300;
        left_send(LEFT_CLAIM, left_[i].my_n, n, PEER(s)->world), left_send(0, 0, 0, 0);
        return;
    }
    if (i >= 0 && left_[i].st == L_DONE) { take_note(slot_net_id(s), n); return; }   // (had here since, and picked up)
    if (i >= 0 || away_with(slot_net_id(s)) || coop_sess_loading() || was_taken(slot_net_id(s), n)) return;
    while (k < COOP_OBJS && !(MIRS(s)[k].state == LIVE && MIRS(s)[k].id == n)) k++;
    if (k == COOP_OBJS || !(MIRS(s)[k].flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS)) || MIRS(s)[k].blowing || !copy_alive(s, k)) return;
    uint64_t a = MIRS(s)[k].actor, me = coop_player_actor();
    const char *nm = MIRS(s)[k].name;
    float p[3], q[3], d2 = 0;
    if (left_in_use(a) || copy_fuse_busy(s, k) || !me || !coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) return;
    // (by this game's own rule, not the sender's mark: what may be another game's to run)
    int thrown = !(MIRS(s)[k].flags & COOP_OBJ_DROP);
    if (shot_arrow(nm) || is_beam(nm) || shot_effect_name(nm) || !strncmp(nm, "Parasail", 8) || !strncmp(nm, "SpObj_", 6) || !strcmp(nm, COOP_STAR_NAME) || (thrown && !put_item(nm))) return;
    for (int j = 0; j < 3; j++) d2 += (p[j] - q[j]) * (p[j] - q[j]);
    if (d2 > AWAY_M * AWAY_M * 1.44f) return;
    for (int w = 0; w < 32; w++) {   // (this game unloaded it itself a moment ago: only if its Link is near it again)
        float e = 0;
        for (int j = 0; j < 3; j++) e += (away_was[w].pos[j] - q[j]) * (away_was[w].pos[j] - q[j]);
        if (away_was[w].name[0] && prop_tick - away_was[w].tick < 3600 && e < 9 && d2 > 900 && !strcmp(away_was[w].name, nm)) return;
    }
    if (MIRS(s)[k].adopted && weapon_ex(a) != MIRS(s)[k].ex) return;   // (a copy enemy's own weapon, of another modifier than its owner's)
    if ((i = left_new(PEER(s)->world, n)) < 0) return;
    left_fill(i, nm, MIRS(s)[k].att_name, q, MIRS(s)[k].rot, MIRS(s)[k].life, MIRS(s)[k].att_life, MIRS(s)[k].ex);
    left_[i].owner = slot_net_id(s), left_[i].thrown = thrown, left_[i].unl = 1, left_[i].actor = a, left_[i].gen = coop_actor_id(a);
    if (!left_mine(i)) { left_[i].st = L_FREE, left_[i].actor = 0; return; }   // (no room: asked again)
    MIRS(s)[k].state = FREE, MIRS(s)[k].actor = 0;
    for (int j = 0; j < COOP_OBJS; j++) if (PEER(s)->objs_want[j].id == n) PEER(s)->objs_want[j].id = 0;
    left_[i].say = left_now + 300;
    left_send(LEFT_CLAIM, left_[i].my_n, n, PEER(s)->world), left_send(0, 0, 0, 0);
    rt_log("coop: away: player %d's game unloaded its %s (number %u): it stays, this game's now (number %u)", slot_net_id(s), left_[i].name, n, left_[i].my_n);
}
void left_tick(Cpu *c) {   // (once a tick, before the copies are placed; in a session or not)
    static uint32_t was;
    uint32_t here = 0;
    int on = coop_net_on() && coop_net_id();
    left_now++;
    for (int id = 1; on && id <= COOP_MAX_PLAYERS; id++) {
        NetState st;
        uint64_t age = 0;
        if (coop_net_remote(id, &st, &age)) here |= 1u << id;
    }
    if (here & ~was) left_say = left_now + 600;   // (somebody came: the claims and the pick-ups are said for 10 s)
    was = here;
    for (int i = 0; i < LEFT_N; i++) {
        if (!left_[i].st) continue;
        Slot *os = left_slot(left_[i].w);
        int lists = 0;
        for (int j = 0; os && slot_state(os) == LIVE && !left_[i].unl && j < COOP_OBJS && !lists; j++) lists = PEER(os)->objs_want[j].id == left_[i].n && (PEER(os)->objs_want[j].flags & COOP_OBJ_DROP) && !(PEER(os)->objs_want[j].flags & COOP_OBJ_AWAY);   // (one unloaded there does not come back)
        if (left_[i].st == L_MINE && !left_alive(i)) left_[i].st = coop_drop_taken(left_[i].my_n) ? L_DONE : L_FREE;   // (picked up or broken here, or unloaded with its place)
        if (left_[i].st == L_MINE && in_my_gear(left_[i].actor)) left_[i].st = L_DONE, drop_gone_put(left_[i].my_n);
        if (left_[i].st == L_WAIT && left_[i].actor && !left_alive(i)) left_[i].st = copy_unloaded(left_[i].actor, left_[i].gen) ? L_FREE : L_DONE;
        if (lists && left_[i].st == L_DONE) take_note(slot_net_id(os), left_[i].n), left_[i].st = L_FREE;   // (told again while its owner lists it: take_again)
        else if (lists && left_[i].st == L_OTHER) left_[i].st = L_FREE;
        else if (lists && left_[i].st) left_back(os, i);
        if (left_[i].st != L_WAIT) continue;
        if (left_[i].actor) set_driven(left_[i].actor);   // (nobody's object while its claim is waited for)
        if (left_now - left_[i].at < 120) continue;
        int first = left_first();
        if (first && first != coop_net_id() && left_now - left_[i].at < 240) continue;
        if (!left_[i].actor) left_[i].st = L_MAKE, left_[i].at = left_now;
        else left_mine(i);
    }
    left_make_tick(c);
    if (!on || !here || left_now % 60) return;
    left_send(LEFT_HELLO, 1, 0, coop_left_world());
    for (int i = 0; i < LEFT_N; i++) if (left_[i].st == L_MINE && left_[i].my_n && left_now < left_[i].say) left_send(LEFT_CLAIM, left_[i].my_n, left_[i].n, left_[i].w);
    if (left_now < left_say) {
        for (int i = 0; i < LEFT_N; i++)
            if ((left_[i].st == L_MINE || left_[i].st == L_DONE) && left_[i].w && left_[i].my_n && !left_slot(left_[i].w)) left_send(LEFT_CLAIM, left_[i].my_n, left_[i].n, left_[i].w);
        uint32_t g[DROP_GONE_N];
        plat_mutex_lock(&drop_gone_lk);
        memcpy(g, drop_gone, sizeof g);
        plat_mutex_unlock(&drop_gone_lk);
        for (int i = 0; i < DROP_GONE_N; i++) if (g[i]) left_send(LEFT_GONE, g[i], g[i], coop_left_world());
    }
    left_send(0, 0, 0, 0);
}
void objs_receive(Cpu *c) {
    static int rtick;
    taken_tick++;
    static uint8_t pk[COOP_OBJS_PACKET_MAX];
    int from = 0, n;
    rtick++;
    while ((n = coop_net_objs_take(pk, sizeof pk, &from)) != 0) {
        if (n < 4) continue;
        uint16_t h[2];
        memcpy(h, pk, 4);
        if (h[0] > COOP_OBJS_PER_PACKET || 4 + h[0] * (int)sizeof(CoopObj) > n) continue;
        if (h[1] == COOP_OBJS_LEFT) {   // ("What a leaving player's enemies dropped")
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                left_msg(c, &o, from);
            }
            continue;
        }
        if (h[1] == COOP_OBJS_CHEST) {   // a chest an enemy dropped: its owner's record, or a claim that another player opened it (coop_chest.c)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                coop_chest_receive(c, &o, from);
            }
            continue;
        }
        if (h[1] == COOP_OBJS_FUSE) {   // a placed or keyed object another player fused ("A fused object")
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                o.name[sizeof o.name - 1] = 0;
                fuse_apply(c, &o, from);
            }
            continue;
        }
        if (h[1] == COOP_OBJS_FUSE_OFF) {   // what another player's Link had fused went off on it ("A fused material going off")
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                o.name[sizeof o.name - 1] = 0;
                fuse_off_apply(c, &o, from);
            }
            continue;
        }
        if (h[1] == COOP_OBJS_WEAKPOINT) {   // an enemy's weak point broken in another player's game (coop_enemy_rel.c coop_enemy_wp_apply)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                o.name[sizeof o.name - 1] = 0;
                coop_enemy_wp_apply(&o, from);
            }
            continue;
        }
        if (h[1] == COOP_OBJS_WORN) {   // what an enemy wore, gone in another player's game (destroy_watch, worn_apply)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                o.name[sizeof o.name - 1] = 0;
                worn_apply(c, &o, from);
            }
            continue;
        }
        if (h[1] == COOP_OBJS_DESTROY) {   // another player's placed objects destroyed there (destroy_watch)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                o.name[sizeof o.name - 1] = 0;
                destroy_apply_from(c, &o, from);
            }
            continue;
        }
        if (h[1] == COOP_OBJS_HANDOVER) {   // another player took objects of this game's with Ultrahand (obj_take_over)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                obj_handover_apply(&o, from);
            }
            continue;
        }
        if (h[1] == COOP_OBJS_TAKEN) {   // another player picked up objects: this game's own ones are deleted (take_note)
            for (int e = 0; e < h[0]; e++) {
                CoopObj o;
                memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
                if (o.flags != coop_net_id()) continue;
                if (away_drop(o.id)) rt_log("coop: away: player %d picked up my object %u, which this game had unloaded", from, o.id);
                for (int i = 0; i < 32; i++)   // an arrow of this Link's (picked up where it stuck)
                    if (my_arrows[i].actor && my_arrows[i].mine && my_arrows[i].id == o.id && my_arrows[i].gen == coop_actor_id(my_arrows[i].actor) && coop_actor_named(my_arrows[i].actor, my_arrows[i].name)) {
                        rt_log("coop: player %d picked up my arrow (number %u); mine is deleted", from, o.id);
                        coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, my_arrows[i].actor, COOP_DELETE_REASON, 0, 0);   // (a shot arrow: made at run time)
                        my_arrows[i].actor = 0;
                    }
                for (int i = 0; i < PROPS_N; i++)   // one it made (by number) or a placed one it moved (by key)
                    // (never a resident actor or the paraglider, which both Links here use: deleting the paraglider for
                    // a copy of it that went away by itself in the other game took this game down, glide.txt)
                    // (and only while it is still that object: an entry can outlive its actor, code review 2026-11-06)
                    if (props[i].actor && !coop_is_resident(props[i].actor) && strncmp(props[i].name, "Parasail", 8) &&
                        prop_alive(i) &&
                        ((props[i].made && props[i].id == o.id) ||
                                           (!props[i].made && (o.id & COOP_OBJ_KEYED) && (obj_keyed_id(props[i].key)) == o.id))) {
                        // Both Links took it at once (this one picked it up or fused it before the notice came): what
                        // this Link holds is never deleted out of its hand or off its weapon. Both keep one; counted.
                        // (Settling it needs the fuser to wait for the owner's word: entity-sync.md "A fused world object".)
                        if (in_my_gear(props[i].actor) || coop_fuse_mine(props[i].actor)) {
                            static _Atomic uint32_t n_both;
                            uint32_t nb = atomic_fetch_add(&n_both, 1) + 1;
                            if (nb <= 40) rt_log("coop: player %d took my %s (%08x) as this Link did: mine is kept, so both have one (%u so far)", from, props[i].name, o.id, nb);
                            if (props[i].made && props[i].drop) drop_gone_put(props[i].id);
                            continue;
                        }
                        rt_log("coop: player %d picked up or destroyed my %s (%08x); mine is deleted", from, props[i].name, o.id);
                        uint64_t at = strncmp(props[i].name, "Weapon_", 7) ? 0 : coop_gear_attachment(props[i].actor);   // (what is fused to it goes with it)
                        if (props[i].made && props[i].drop) drop_gone_put(props[i].id);   // (a player it was taken over from is told so when they come back)
                        coop_players_gone_delete(c, props[i].actor, "taken");
                        orphan_note(at);
                        set_driven(props[i].actor);   // not taken for a new object of this game's while it goes away
                        props[i].actor = 0;
                    }
            }
            continue;
        }
        if (h[1]) {   // (a kind this build does not know: no listing)
            static uint32_t n_kind;
            if (n_kind++ < 10) rt_log("coop: objects of kind %u from player %d: not known here, not taken (%u so far)", h[1], from, n_kind);
            continue;
        }
        Slot *s = slot_for(SRC_NET, from);
        if (!s) continue;
        for (int e = 0; e < h[0]; e++) {
            CoopObj o;
            memcpy(&o, pk + 4 + e * sizeof(CoopObj), sizeof o);
            if (!o.id) continue;
            o.name[sizeof o.name - 1] = 0;
            // (the material: a name that may be made, on a weapon only; the lives a number of a sane size)
            o.att[sizeof o.att - 1] = 0;
            if (strncmp(o.name, "Weapon_", 7) || deny_prefix(o.att)) o.att[0] = 0;
            if (o.life < 0 || o.life > 10000000) o.life = 0;
            if (strncmp(o.name, "Weapon_", 7) || o.ex < 0) o.ex = 0;
            if (o.att_life < 0 || o.att_life > 10000000) o.att_life = 0;
            if (o.name[0] && !obj_sane(&o)) continue;   // (a place or rotation that is not a number, or far off the map)
            int j = 0, free = -1;
            for (; j < COOP_OBJS && PEER(s)->objs_want[j].id != o.id; j++)
                if (free < 0 && !PEER(s)->objs_want[j].id) free = j;
            if (!o.name[0]) {   // gone
                if (j < COOP_OBJS) PEER(s)->objs_want[j].id = 0;
                continue;
            }
            if (j == COOP_OBJS) j = free;
            if (j < 0) continue;
            if (PEER(s)->objs_want[j].id != o.id) PEER(s)->objs_first[j] = taken_tick;
            PEER(s)->objs_want[j] = o, PEER(s)->objs_heard[j] = rtick, PEER(s)->objs_got[j]++;
        }
    }
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int j = 0; j < COOP_OBJS; j++)
            if (obj_peer[i].objs_want[j].id && rtick - obj_peer[i].objs_heard[j] > 75) {
                // (a drop of a player not heard just now is kept listed until it is heard again or has left: unheard for 1.25 s,
                // it went long before a lost link or a crash is known, 6 s. One whose "gone" alone was lost goes, its player heard)
                NetState st;
                uint64_t age = 0;
                int quiet = (obj_peer[i].objs_want[j].flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS)) && slot_source(slot_at(i)) == SRC_NET && (!coop_net_remote(slot_net_id(slot_at(i)), &st, &age) || age > 500000000ull);
                if (quiet) obj_peer[i].objs_heard[j] = rtick;
                else obj_peer[i].objs_want[j].id = 0;
            }
}
int ride_objects(RideObj *out, int max, const float near[3]) {
    int n = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS && n < max && copies_live[i]; k++)
            // not ridden: arrows, and items (an item's copy runs its own physics and is put back at its owner's
            // place; a Link carried by it went through the floor)
            if (mir_of[i][k].state == LIVE && mir_of[i][k].ticks >= COPY_WARMUP && !strstr(mir_of[i][k].name, "Arrow") &&
                !pickable(mir_of[i][k].name) && !(mir_of[i][k].flags & COOP_OBJ_ONLINK) && !is_beam(mir_of[i][k].name)) {
                if (coop_ctn_part(mir_of[i][k].actor)) continue;   // (a build's part: below, at its place now)
                out[n].actor = mir_of[i][k].actor, out[n].owner = slot_net_id(slot_at(i)), out[n].id = mir_of[i][k].id, out[n].native = 0;
                out[n].reach = 1.6f, out[n].top = 1.6f;
                memcpy(out[n].pos, mir_of[i][k].pos, 12), memcpy(out[n].rot, mir_of[i][k].rot, 36);
                n++;
            }
    // The parts of builds, whichever game runs them, at their place in this game now, named as the other games know
    // them (coop_obj_ident). Only loose copies were listed: a Link on a build sent no ride, and the other games placed
    // its stand-in from its state 60 ms behind while the build was at its runner's present, so it trailed the build
    // (plan 37 note 6c, 43 note 18; research notes sync-v3/p6/riderlag).
    {
        static uint64_t parts[512];
        int np = coop_ctn_parts_all(parts, 512);
        // (only parts near this Link, 4 m across: 64 entries filled from the registry's order crowded out the one it
        // stood on, and the keyed objects after them; and only live ones: the list is rebuilt at actor phase 0, review 2
        // findings 6 and 7)
        for (int j = 0; j < np && n < max; j++) {
            int owner = 0;
            uint32_t id = 0;
            if (!coop_actor_live(parts[j]) || !coop_rd(parts[j] + COOP_ACTOR_POS, out[n].pos, 12)) continue;
            float dx = out[n].pos[0] - near[0], dz = out[n].pos[2] - near[2];
            if (dx * dx + dz * dz > 16.0f || !coop_rd(parts[j] + COOP_ACTOR_ROT, out[n].rot, 36) || !coop_obj_ident(parts[j], &owner, &id) || !id) continue;
            // (an entity carries the Link by its own physics, owned here or a copy: listed so the ride is sent, never
            // moved by ride_carry, which moved the Link a second time each tick, finding 5)
            if (!ctn_part_solid(parts[j])) continue;
            int built = coop_ctn_part(parts[j]);
            out[n].actor = parts[j], out[n].owner = owner, out[n].id = id, out[n].native = 1;
            out[n].reach = built ? 3.5f : 1.6f, out[n].top = built ? 2.5f : 1.6f;
            n++;
        }
    }
    {   // placed lifts the game moves (coop_story.c, "Lifts"): their own bodies carry the Link
        uint64_t lifts[8];
        int nl = coop_lifts_near(near, lifts, 8);
        for (int j = 0; j < nl && n < max; j++) {
            uint32_t id = coop_lift_id(lifts[j]);
            if (!id || !coop_rd(lifts[j] + COOP_ACTOR_POS, out[n].pos, 12) || !coop_rd(lifts[j] + COOP_ACTOR_ROT, out[n].rot, 36)) continue;
            out[n].actor = lifts[j], out[n].owner = COOP_RIDE_LIFT, out[n].id = id, out[n].native = 1;
            out[n].reach = coop_lift_reach(), out[n].top = coop_lift_top();
            n++;
        }
    }
    for (int k = 0; k < 128 && n < max; k++)
        if (key_is(k, key_found[k].actor) && key_found[k].last && prop_tick - key_found[k].last < 150 && !pickable(key_found[k].name)) {
            out[n].actor = key_found[k].actor, out[n].owner = key_found[k].from, out[n].id = COOP_OBJ_KEYED | key_found[k].key, out[n].native = 0;
            out[n].reach = 1.6f, out[n].top = 1.6f;
            memcpy(out[n].pos, key_found[k].pos, 12), coop_rot_of_quat(key_found[k].q, out[n].rot);
            n++;
        }
    return n;
}
// The object this game made or moved that a player says it rides (its id: a made one's number, or a placed one's key).
uint64_t prop_ridden(uint32_t ride_id) {
    for (int e = 0; e < PROPS_N; e++)
        if (props[e].actor && prop_is(e, props[e].actor) && ((props[e].made && props[e].id == ride_id) ||
                               (!props[e].made && props[e].touched && (obj_keyed_id(props[e].key)) == ride_id)))
            return props[e].actor;
    return 0;
}
// ---- an object's number across the games. An object this game sends (made here, or
// a placed one it moves): this player and its number (made) or COOP_OBJ_KEYED | its key. A copy of another player's:
// that player and the number it sends. A placed one another player moves: that player and its key. Any other actor
// with a name: COOP_OBJ_KEYED | its key (coop_world.c coop_actor_world_key: by its placement, the same in every game, wherever it
// is; one made at run time by where it is), owner this player. 0 for none.
// Run on the co-op tick only (the tables are the tick's).
// For coop_life.c (on the co-op tick): the objects this game sends (made here, or placed ones it moves) whose actor is
// still that object; whether an actor is a copy of another player's object; and a copy made again (deleted here and
// wanted anew, as a copy far from every player is), which parts it from what this game bonded it to.
int coop_own_sent_objects(uint64_t *out, int max) {
    int n = 0;
    for (int e = 0; e < PROPS_N && n < max; e++)
        if (props[e].actor && (props[e].made || props[e].touched) && prop_alive(e)) out[n++] = props[e].actor;
    return n;
}
int coop_is_copy(uint64_t a) {
    Slot *cs;
    int ck;
    return copy_of(a, &cs, &ck) || coop_contraption_made(a);
}
// (coop_star.c) this game's made object of that name, 0 none; another game's, its copy here within m of p, past its warm-up.
uint64_t coop_made_named(const char *nm) {
    for (int e = 0; e < PROPS_N; e++) if (props[e].made && props[e].actor && !strcmp(props[e].name, nm) && prop_alive(e)) return props[e].actor;
    return 0;
}
uint64_t coop_mirror_named(const char *nm, const float p[3], float m) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS && copies_live[i]; k++) {
            const float *q = mir_of[i][k].pos;
            if (mir_of[i][k].state == LIVE && mir_of[i][k].ticks >= COPY_WARMUP && !strcmp(mir_of[i][k].name, nm) && copy_alive(slot_at(i), k) &&
                coop_dist2(q, p) <= m * m) return mir_of[i][k].actor;
        }
    return 0;
}
int coop_obj_ident(uint64_t a, int *owner, uint32_t *id) {
    if (!a) return 0;
    if (coop_ent_ride_name(a, id)) { *owner = COOP_RIDE_ENTITY; return 1; }   // (an entity: named by its Eid in every game)
    for (int e = 0; e < PROPS_N; e++)
        if (prop_is(e, a) && (props[e].made || props[e].touched)) {
            *owner = coop_net_id();
            *id = props[e].made ? props[e].id : obj_keyed_id(props[e].key);
            return 1;
        }
    Slot *cs;
    int ck;
    if (copy_of(a, &cs, &ck)) { *owner = slot_net_id(cs), *id = MIRS(cs)[ck].id; return 1; }
    for (int k = 0; k < 128; k++)
        if (key_is(k, a) && key_found[k].last) { *owner = key_found[k].from, *id = COOP_OBJ_KEYED | key_found[k].key; return 1; }
    uint32_t key = coop_actor_world_key(a);
    if (!key) return 0;
    *owner = coop_net_id(), *id = obj_keyed_id(key);
    return 1;
}
// The actor here that coop_obj_ident's (owner, id) names in its owner's game, with that name; 0 if none (yet). A key
// not found among the objects known here scans every actor (coop_actors_all) at most once a second.
uint64_t coop_obj_find(int owner, uint32_t id, const char *name) {
    if (!id) return 0;
    if (!(id & COOP_OBJ_KEYED) && owner == coop_net_id()) {
        for (int e = 0; e < PROPS_N; e++)
            if (props[e].actor && props[e].made && props[e].id == id && prop_alive(e) && !strcmp(props[e].name, name)) return props[e].actor;
        return 0;
    }
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {   // a copy here of that player's object (a keyed one too, where this game lacks it)
        if (slot_state(slot_at(i)) == FREE || slot_source(slot_at(i)) != SRC_NET) continue;
        if (!(id & COOP_OBJ_KEYED) && slot_net_id(slot_at(i)) != owner) continue;
        for (int k = 0; k < COOP_OBJS; k++)
            if (mir_of[i][k].state == LIVE && mir_of[i][k].id == id && copy_alive(slot_at(i), k)) return mir_of[i][k].actor;
    }
    if (!(id & COOP_OBJ_KEYED)) return 0;
    uint32_t key = id & ~COOP_OBJ_KEYED;
    for (int e = 0; e < PROPS_N; e++)
        if (props[e].actor && (props[e].key & ~COOP_OBJ_KEYED) == key && prop_alive(e) && !strcmp(props[e].name, name)) return props[e].actor;
    uint64_t a = key_cached(key, name);
    if (a) return a;
    static int64_t last_scan = -1000000000;
    int64_t now = frame_step_world_us();
    if (now - last_scan < 1000000) return 0;
    last_scan = now;
    static KeyFind kf;
    kf.n = 1, kf.key[0] = key, kf.actor[0] = 0, kf.name[0] = name;
    coop_actors_all(keyfind_fn, &kf);
    return kf.actor[0];
}
uint64_t made_actor(uint32_t id) {   // the actor of an object this game sends, by its number or key
    for (int i = 0; i < 32; i++) if (my_arrows[i].actor && my_arrows[i].mine && my_arrows[i].id == id) return my_arrows[i].actor;
    for (int e = 0; e < PROPS_N; e++) {
        if (!props[e].actor || !prop_is(e, props[e].actor)) continue;
        if (props[e].made && props[e].id == id) return props[e].actor;
        if (!props[e].made && (id & COOP_OBJ_KEYED) && (obj_keyed_id(props[e].key)) == id) return props[e].actor;
    }
    return 0;
}
// The audit line's part on this Link's attack effects since the last line, and those shown about each stand-in (audit_tick).
void obj_audit_fx(FILE *f) {
    int first;
    // this Link's attack effects since the last line, and those shown about each stand-in (attack_fx_scan)
    fputs("],\"fx\":[", f);
    first = 1;
    for (int i = 0; i < afx_n; i++) {
        if (afx[i].owner) continue;
        fprintf(f, "%s{\"t\":%.3f,\"name\":", first ? "" : ",", afx[i].t);
        first = 0;
        coop_audit_str(f, afx[i].name);
        audit_vec(f, "p", afx[i].p);
        fputc('}', f);
    }
    fputs("],\"fx_near\":[", f);
    first = 1;
    for (int i = 0; i < afx_n; i++) {
        if (!afx[i].owner) continue;
        fprintf(f, "%s{\"t\":%.3f,\"owner\":%d,\"name\":", first ? "" : ",", afx[i].t, afx[i].owner);
        first = 0;
        coop_audit_str(f, afx[i].name);
        audit_vec(f, "p", afx[i].p);
        fputc('}', f);
    }
    fprintf(f, "],\"fx_lost\":%d", afx_lost);
    afx_n = 0;
}
// The audit line's part on the copies shown here of the others' objects (audit_tick).
void obj_audit_copies(FILE *f) {
    int first;
    // the copies shown here of the others' objects (where they are shown) and the placed objects held here at
    // another game's report
    fputs(",\"copies\":[", f);   // (the sent list was closed before the attack effects)
    first = 1;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS; k++) {
            Slot *s = slot_at(i);
            if (MIRS(s)[k].state != LIVE || !MIRS(s)[k].actor) continue;
            float q[3];
            memcpy(q, MIRS(s)[k].pos, 12);   // where it is put (an arrow's actor is kept 300 m under)
            int arrowish = shot_arrow(MIRS(s)[k].name) || (MIRS(s)[k].flags & (COOP_OBJ_FUSED | COOP_OBJ_ONLINK));
            if (!arrowish || MIRS(s)[k].blowing) coop_rd(MIRS(s)[k].actor + COOP_ACTOR_POS, q, 12);
            fprintf(f, "%s{\"owner\":%d,\"id\":%u,\"name\":", first ? "" : ",", slot_net_id(s), MIRS(s)[k].id);
            first = 0;
            coop_audit_str(f, MIRS(s)[k].name);
            fprintf(f, ",\"alive\":%d,\"blowing\":%d", copy_alive(s, k), MIRS(s)[k].blowing);
            audit_vec(f, "p", q);
            fputc('}', f);
        }
    fputs("]", f);
}
// The audit line's part on the objects held here at another game's report (audit_tick).
void obj_audit_held(FILE *f) {
    int first;
    fputs(",\"held\":[", f);
    first = 1;
    for (int k = 0; k < 128; k++) {
        if (!key_is(k, key_found[k].actor) || !key_found[k].last || prop_tick - key_found[k].last > 60) continue;
        float q[3];
        if (!coop_rd(key_found[k].actor + COOP_ACTOR_POS, q, 12)) continue;
        fprintf(f, "%s{\"owner\":%d,\"id\":%u,\"name\":", first ? "" : ",", key_found[k].from, COOP_OBJ_KEYED | key_found[k].key);
        first = 0;
        coop_audit_str(f, key_found[k].name);
        audit_vec(f, "p", q);
        fputc('}', f);
    }
    for (int k = 0; k < FIX_N * 2; k++) {   // (and the boards held here in an enemy copy's frame: fix_receive)
        float q[3];
        if (!fix_held[k].board || prop_tick - fix_held[k].last > 60 || !coop_rd(fix_held[k].board + COOP_ACTOR_POS, q, 12)) continue;
        fprintf(f, "%s{\"owner\":%d,\"id\":%u,\"name\":", first ? "" : ",", fix_held[k].from, fix_held[k].id);
        first = 0;
        coop_audit_str(f, fix_held[k].name);
        audit_vec(f, "p", q);
        fputc('}', f);
    }
    fputs("]", f);   // (enemies: the mismatch checker's own record, coop_check.c)
}

// ---- The entity sync (coop_ent*.c) and this file's tables: called on the co-op tick --------------------------------------------
// An actor that is an entity now leaves this file: every row for it is freed, with no notice to the other games and
// no delete. A copy's (owner, number) is noted as taken, so the copy is not made again while its owner still lists it.
void coop_obj_entity(uint64_t actor) {
    Slot *cs;
    int ck;
    if (!actor) return;
    for (int e = 0; e < PROPS_N; e++) if (props[e].actor == actor) memset(&props[e], 0, sizeof props[e]);
    if (copy_of(actor, &cs, &ck)) {
        int f = 0;
        for (int i = 0; i < 32; i++) if (taken[i].until < taken[f].until) f = i;
        taken[f].owner = slot_net_id(cs), taken[f].id = MIRS(cs)[ck].id, taken[f].until = taken_tick + 300, taken[f].cap = taken_tick + 1800;
        MIRS(cs)[ck].state = FREE, MIRS(cs)[ck].actor = 0;
    }
    for (int k = 0; k < 128; k++) if (key_found[k].actor == actor) key_found[k].actor = 0, key_found[k].last = 0;
    dwatch_forget(actor);
}
// A device another creator than a capsule or an Autobuild made here: this file's own test of "made by this game" (the
// row it keeps for an object it took as made here).
int coop_obj_made_here(uint64_t actor) {
    for (int e = 0; actor && e < PROPS_N; e++) if (prop_is(e, actor) && props[e].made) return 1;
    return 0;
}

// An object this Link made that came by another way than its own throw (a blast this game made for it,
// coop_blast.c): listed as made here, so it is sent to the other games as this Link's (as obj_take_over makes one).
void coop_players_made_object(uint64_t actor, const char *name, const float pos[3]) {
    int e = -1;
    for (int i = 0; i < PROPS_N && e < 0; i++) if (!props[i].actor) e = i;
    if (e < 0) return;
    memset(&props[e], 0, sizeof props[e]);
    props[e].actor = actor, props[e].gen = coop_actor_id(actor), props[e].made = 1, props[e].id = next_arrow_id++, props[e].born = prop_tick - 10, props[e].seen = prop_tick;
    props[e].near_me = 1, props[e].moved = prop_tick;
    snprintf(props[e].name, sizeof props[e].name, "%s", name), memcpy(props[e].last, pos, 12);
}
