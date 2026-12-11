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
#include "coop_disguise.h"
#include "coop_dragon.h"
#include "coop_elem.h"
#include "coop_enemy_carry.h"
#include "coop_enemy_copy.h"
#include "coop_enemy_fx.h"
#include "coop_enemy_loot.h"
#include "coop_enemy_rel.h"
#include "coop_enemy_shot.h"
#include "coop_enemy_swarm.h"
#include "coop_enemy_zstuck.h"
#include "coop_ent.h"
#include "coop_ent_bench.h"
#include "coop_ent_fuse.h"
#include "coop_ent_id.h"
#include "coop_ent_log.h"
#include "coop_follow.h"
#include "coop_korok.h"
#include "coop_markers.h"
#include "coop_mount.h"
#include "coop_plates.h"
#include "coop_players.h"
#include "coop_standin_fx.h"
#include "coop_blast.h"
#include "coop_hostworld.h"
#include "coop_relay.h"
#include "coop_sage.h"
#include "coop_spawn.h"
#include "coop_standin_anim.h"
#include "coop_standin_pose.h"
#include "coop_star.h"
#include "coop_story.h"
#include "coop_watch_win.h"
#include "coop_world.h"

#include "coop_players_int.h"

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
static int fused_own_had(uint64_t a, uint32_t gen, const char *nm) {
    int told = 0;
    for (int k = 0; k < 8; k++) told |= fused_own[k].actor == a && fused_own[k].gen == gen && !strcmp(fused_own[k].name, nm);
    return told;
}
static void fused_own_put(uint64_t a, uint32_t gen, const char *nm) {
    fused_own[fused_own_n % 8].actor = a, fused_own[fused_own_n % 8].gen = gen;
    snprintf(fused_own[fused_own_n++ % 8].name, sizeof fused_own[0].name, "%s", nm);
}
static int fused_own_has(uint64_t a, const char *nm) {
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
static int pickable(const char *nm) { return !strncmp(nm, "Item_", 5) || !strncmp(nm, "Weapon_", 7); }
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
static int is_preview(uint64_t a) {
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
static int my_arrow_is(uint64_t a) { for (int i = 0; i < 32; i++) if (my_arrows[i].actor == a && my_arrows[i].gen == coop_actor_id(a)) return 1; return 0; }   // (one of this Link's arrows)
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
static int blown_recent(uint64_t key, uint64_t now_ms) { for (int i = 0; i < 16; i++) if (blown[i].key == key && now_ms < blown[i].until_ms) return 1; return 0; }
static void blown_note(uint64_t key, uint64_t until_ms) { blown[blown_n % 16].key = key, blown[blown_n++ % 16].until_ms = until_ms; }
static int copies_live[COOP_MAX_PLAYERS];   // per slot, its copies in state 3 (arrow_copies): copy_of runs for every actor
// A copy's actor is still the one made: alive (state 2..6) and of the copy's name. The game can free a copy's actor
// (a paraglider's went away by itself) and give its memory to another; one not checked was still placed, woken and
// deleted (code review, 2026-11-06).
static int deny_name(const char *nm);   // below, with prop_skip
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
// local place within 100 m of its frame), a rotation of length near 1 (senders normalise it, mat_quat).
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
        if (MIRS(ps)[k].state == 3 && MIRS(ps)[k].ticks >= COPY_WARMUP && (MIRS(ps)[k].flags & (COOP_OBJ_LOCAL | COOP_OBJ_ONLINK))) {
            static int said_pc;
            if (said_pc++ < 20) rt_log("coop: stand-in: slot %d: copy %s placed on it after its model phase", slot_index(ps), MIRS(ps)[k].name);
            place_copy(c, ps, k);
        }
}
// A slot taken anew (slot_new): no object of its player is known yet, and none of its copies.
void copies_slot_new(Slot *s) { memset(PEER(s)->objs_want, 0, sizeof PEER(s)->objs_want), memset(MIRS(s), 0, sizeof MIRS(s)); }
// The live copy here of object id of slot o's player, 0 none.
uint64_t copy_actor_of(Slot *o, uint32_t id) {
    for (int k = 0; k < COOP_OBJS; k++) if (MIRS(o)[k].state == 3 && MIRS(o)[k].id == id && copy_alive(o, k)) return MIRS(o)[k].actor;
    return 0;
}
static int fuse_busy(uint64_t a) {   // a is being fused, or is an attachment: nothing of ours moves it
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
static void fused_own_note(uint64_t a, const char *nm);   // ("A fused object", below)
// A copy of another player's object that this Link has fused: its owner is told, as a pick-up, and the actor is no copy
// any more (not placed, not deleted, not sent). Before, place_copy went on putting it, its body and its model at its
// owner's place each tick: the Fuse had gone through, the weapon looked as before and the attachment lay on the ground
// with no prompt (the tester's play of 2026-11-29). Asked first of every copy on each path that places or deletes one.
static int fuse_take_copy(Slot *s, int k) {
    uint64_t a = MIRS(s)[k].actor;
    char nm[48];
    if (MIRS(s)[k].state != 3 || !a || (MIRS(s)[k].gen && coop_actor_id(a) != MIRS(s)[k].gen) || strcmp(coop_actor_name(a, nm, sizeof nm), MIRS(s)[k].name)) return 0;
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
    MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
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
static int in_my_gear(uint64_t a) {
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
            MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
            coop_enemy_drop_count(2);
            return 1;
        }
        MIRS(s)[k].actor = a, MIRS(s)[k].gen = coop_actor_id(a), MIRS(s)[k].state = 3, MIRS(s)[k].ticks = 0, MIRS(s)[k].adopted = 1, MIRS(s)[k].pick_wait = 0, MIRS(s)[k].att = 0, MIRS(s)[k].fuse_ticks = 0, MIRS(s)[k].fuse_until = 0;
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
        if (MIRS(s)[k].state == 3 && copy_alive(s, k)) copy_delete(c, s, k);
        else if (MIRS(s)[k].state == 2) coop_handle_release(c, MIRS(s)[k].handle);
    }
    memset(MIRS(s), 0, sizeof MIRS(s)), copies_live[slot_index(s)] = 0, PEER(s)->world = 0;
}
int copy_of(uint64_t actor, Slot **out_s, int *out_k) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++)
        for (int k = 0; k < COOP_OBJS && actor && copies_live[i]; k++)
            if (mir_of[i][k].state == 3 && mir_of[i][k].actor == actor && mir_of[i][k].gen == coop_actor_id(actor)) { *out_s = slot_at(i), *out_k = k; return 1; }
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
            float e = (p[0] - r[0]) * (p[0] - r[0]) + (p[1] - r[1]) * (p[1] - r[1]) + (p[2] - r[2]) * (p[2] - r[2]);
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
    if (copy_of(a, &cs, &ck)) return;   // not one of the copies made here
    for (int i = 0; i < 32; i++)
        if (my_arrows[i].actor == a) {
            if (my_arrows[i].gen != coop_actor_id(a)) { my_arrows[i].actor = 0; continue; }   // (another actor in a gone one's memory)
            my_arrows[i].seen = arrow_tick;
            return;
        }
    float p[3], q[3];
    if (!coop_rd(a + COOP_ACTOR_POS, p, 12) || !coop_rd(*(uint64_t *)arg + COOP_ACTOR_POS, q, 12)) return;
    float d2 = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]), dco = 1e18f;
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
                by = (p[0] - r[0]) * (p[0] - r[0]) + (p[1] - r[1]) * (p[1] - r[1]) + (p[2] - r[2]) * (p[2] - r[2]) < FUSE_REACH2 ? (int)my_arrows[i].id : 0;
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
            float e = (p[0] - r[0]) * (p[0] - r[0]) + (p[1] - r[1]) * (p[1] - r[1]) + (p[2] - r[2]) * (p[2] - r[2]);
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
    // (only on this Link's own EquipmentUser, and not while the game is paused: during a save load eq_of_actor gave a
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
        int32_t ast = 0;
        int alive = coop_rd(my_arrows[i].actor + COOP_ACTOR_STATE, &ast, 4) && ast >= 2 && ast <= 6;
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
// its owner's game killed (made_died_apply). Its life taken, or the death of kind 16 when it has no life component (a
// Farosh horn: arrow_copies says why), at the place its owner's was last stated; then left to go off (arrow_copies'
// "going off" branch lets it go after 3 s).
static void setoff_put(uint64_t a);   // ("A tree's cut", below)
static void copy_set_off(Cpu *c, Slot *s, int k, const char *what) {
    MIRS(s)[k].blowing = 1, MIRS(s)[k].ticks = COPY_WARMUP;   // ticks: from now on, how long it has been going off
    blown[blown_n % 16].key = (uint64_t)slot_net_id(s) << 32 | MIRS(s)[k].id, blown[blown_n++ % 16].until_ms = plat_now_ns() / 1000000 + 10000;
    // back where it is shown first: its place and body were kept 300 m under it (place_copy), and it goes off there
    uint64_t a = MIRS(s)[k].actor;
    _Alignas(16) float mb[12];
    for (int r = 0; r < 3; r++) {
        for (int j = 0; j < 3; j++) mb[r * 4 + j] = MIRS(s)[k].rot[r * 3 + j];
        mb[r * 4 + 3] = MIRS(s)[k].pos[r];
    }
    memcpy((void *)(uintptr_t)(a + COOP_ACTOR_POS), MIRS(s)[k].pos, 12);
    uint64_t phys = coop_rd_ptr(coop_actor_comps(a) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0, body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
    if (body) coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, body, (uint64_t)(uintptr_t)mb, 0, 0);
    int life = coop_life_of(MIRS(s)[k].actor);
    setoff_put(a);   // (what its death drops is its owner's to leave: coop_enemy_loot.c "A drop once")
    if (life >= 0) coop_set_life(MIRS(s)[k].actor, 0);
    else coop_guest_call(c, MOD_MAIN_BASE + 0x1953184, MIRS(s)[k].actor, 16, 0, 0);   // (no life: the owner's death, above)
    static int said;
    if (said++ < 40) rt_log("coop: slot %d: %.2f s: %s %s (%u) went off in its owner's game: set off here (life %d%s, at %.2f %.2f %.2f; wall %llu ms)",
                            slot_index(s), frame_step_world_us() / 1e6, what, MIRS(s)[k].name, MIRS(s)[k].id, life,
                            life < 0 ? ": no life component, so given the death request, kind 16" : "", MIRS(s)[k].pos[0],
                            MIRS(s)[k].pos[1], MIRS(s)[k].pos[2], (unsigned long long)(plat_now_ns() / 1000000));
}
// Player from's made object o went off there: its copy here, if this game has one, set off at o's place. 1 when it has
// one (set off now, or going already), 0 when there is none.
static int copy_set_off_of(Cpu *c, int from, const CoopObj *o) {
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        Slot *s = slot_at(i);
        if (slot_state(s) != LIVE || slot_net_id(s) != from) continue;
        for (int k = 0; k < COOP_OBJS; k++) {
            if (MIRS(s)[k].id != o->id || !MIRS(s)[k].actor) continue;
            if (MIRS(s)[k].blowing || !copy_alive(s, k)) return 1;
            memcpy(MIRS(s)[k].pos, o->pos, 12);
            copy_set_off(c, s, k, "the made");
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
        if (MIRS(s)[k].state == 3 && (MIRS(s)[k].att == 2 || MIRS(s)[k].att == 3) && MIRS(s)[k].fuse_ticks < 300) {
            uint32_t mk = 0;   // (not while its steps are stopped, as in a pause: the actor's masks main+0x420dbc passes to them)
            if (coop_rd(MIRS(s)[k].actor + 0x3fc, &mk, 4) && !(mk & 0xc4) && ++MIRS(s)[k].fuse_ticks == 300)
                rt_log("coop: fuse: the copy of player %d's object %u (%s) stands at attachment state %d for 5 s: driven again", slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].name, MIRS(s)[k].att);
        }
        int still = 0;
        for (int j = 0; j < COOP_OBJS && !still; j++) still = PEER(s)->objs_want[j].id == MIRS(s)[k].id && !((MIRS(s)[k].id & COOP_OBJ_KEYED) && !key_missing(MIRS(s)[k].id));   // (a keyed one's copy goes as its own one is here)
        if (still) { MIRS(s)[k].pick_wait = 0, MIRS(s)[k].fuse_until = 0; continue; }   // (listed again, as after its owner's next drop: a later wait starts anew)
        if (MIRS(s)[k].state == 3 && copy_alive(s, k)) {   // (a Fuse of it under way: settled in a tick or two, kept 2 s at most)
            int fst = coop_att_state(MIRS(s)[k].actor);
            if ((fst == 2 || fst == 3) && !MIRS(s)[k].fuse_until) MIRS(s)[k].fuse_until = taken_tick + 120;
            if ((fst == 2 || fst == 3) && taken_tick < MIRS(s)[k].fuse_until) continue;
        }
        if (MIRS(s)[k].state == 3 && MIRS(s)[k].keep_until > taken_tick) continue;   // (handed over here: obj_handover_apply)
        // A copy that is a part of a build (coop_ctn.c took it in where it stood) is the build's while it is one: not
        // deleted when its owner stops sending it as a plain object.
        if (MIRS(s)[k].state == 3 && (coop_ctn_part(MIRS(s)[k].actor) || coop_ent_is(MIRS(s)[k].actor))) continue;
        // A thing that became an entity in its owner's game (it was glued) stops being listed a moment before its
        // statement arrives, and the entity sync then takes this copy over (coop_obj_entity). So a copy of something
        // that can be glued is kept a second after its owner stops listing it. Arrows, beams and fused gear go at once.
        if (MIRS(s)[k].state == 3 && !strstr(MIRS(s)[k].name, "Arrow") && strcmp(MIRS(s)[k].name, "PlayerBeam") &&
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
        if (MIRS(s)[k].state == 3 && MIRS(s)[k].actor && (MIRS(s)[k].flags & COOP_OBJ_FUSED) && !(MIRS(s)[k].flags & COOP_OBJ_LOCAL) &&
            !MIRS(s)[k].blowing && copy_alive(s, k)) {
            copy_set_off(c, s, k, "the fused");
            continue;
        }
        // (A beam's copy is deleted when the owner's beam ends. Left to fly on 0.25 s so it could burst where it hits
        // here too, it flew on through the wall: a copy has no hit of its own, a play session, 2026-11-06. The burst
        // where the owner's beam hits is not shown here: what makes it is not found.)
        if (MIRS(s)[k].blowing && MIRS(s)[k].state == 3) {   // going off: left to do it, then let go (3 s)
            int alive = coop_actor_live(MIRS(s)[k].actor);
            if (++MIRS(s)[k].ticks < COPY_WARMUP + 180 && alive) continue;
            static int said_go;
            if (said_go++ < 40)
                rt_log("coop: slot %d: the copy of %s (%u) %s %d ticks after it was set off", slot_index(s), MIRS(s)[k].name, MIRS(s)[k].id,
                       alive ? "had not gone off" : "went off", MIRS(s)[k].ticks - COPY_WARMUP);
            if (copy_alive(s, k)) coop_players_gone_delete(c, MIRS(s)[k].actor, "copy");
            set_driven(MIRS(s)[k].actor);
            MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
            continue;
        }
        // A copy let go is not taken for this game's own object while it goes away: a fused BombFruit's copy, left
        // after its blast, was sent back as a placed BombFruit this game moved, and the other game showed a copy of it,
        // a bomb that could go off there.
        {   // ("A dropped weapon, once") its owner's enemy picked it up and this game's copy of that enemy holds it now
            if (MIRS(s)[k].actor && copy_alive(s, k) && coop_enemy_hand_holder(MIRS(s)[k].actor)) {
                if (MIRS(s)[k].pick_wait) atomic_fetch_add(&n_pick_wait_hand, 1);
                ehold_note(slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].actor, MIRS(s)[k].name), MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
                continue;
            }
            // An adopted drop its owner no longer lists: most likely its owner's enemy picked it up, and this game's copy
            // of that enemy picks up this one when the pick message comes (ENM_PICK, coop_enemy_fx.c pick_own) and shows
            // as holding it at the held set's next rebuild (four times a second). Kept 1.5 s for that, not deleted at
            // once; then deleted as before. (The Shooter's list misread of before, mended in 5c677a972, covered this gap
            // by chance.) Counted: waits ended in a hand here, waits run out.
            if (MIRS(s)[k].adopted && MIRS(s)[k].state == 3 && copy_alive(s, k)) {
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
                        MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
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
        if (MIRS(s)[k].state == 2) continue;   // its create is still pending: claimed (then deleted) once it is there
        MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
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
        int went = 0;   // set off here already: not made again (one was, and went off a second time, see report_arrows)
        for (int b = 0; b < 16 && !went; b++)
            went = blown[b].key == ((uint64_t)slot_net_id(s) << 32 | o->id) && blown[b].until_ms > plat_now_ns() / 1000000;
        if (went) continue;
        // (the sender filters too, but a sender's filter is not a check; a chest only once its owner's chest record,
        // sent for a chest an enemy dropped alone, is in: coop_chest.c)
        if (deny_name(o->name) && !(coop_chest_name(o->name) && coop_chest_known(slot_net_id(s), o->id))) continue;
        int k = 0;
        while (k < COOP_OBJS && !(MIRS(s)[k].state && MIRS(s)[k].id == o->id)) k++;
        if (k == COOP_OBJS && ((o->flags & COOP_OBJ_AWAY) || left_unloaded(s, o->id))) continue;   // (its owner has unloaded it: a copy here is kept, none is made)
        if (k == COOP_OBJS) {
            for (k = 0; k < COOP_OBJS && MIRS(s)[k].state; k++) {}
            if (k == COOP_OBJS) continue;
            MIRS(s)[k].id = o->id, MIRS(s)[k].state = 1, MIRS(s)[k].ticks = 0, MIRS(s)[k].actor = 0, MIRS(s)[k].blowing = 0, MIRS(s)[k].launched = 0, MIRS(s)[k].adopted = 0, MIRS(s)[k].pick_wait = 0, MIRS(s)[k].trail = 0, MIRS(s)[k].tstill = 0, MIRS(s)[k].att_name[0] = 0, MIRS(s)[k].life_set = 0, MIRS(s)[k].gen = 0, MIRS(s)[k].att = 0, MIRS(s)[k].fuse_ticks = 0, MIRS(s)[k].fuse_until = 0;
            memcpy(MIRS(s)[k].name, o->name, sizeof MIRS(s)[k].name), MIRS(s)[k].name[sizeof MIRS(s)[k].name - 1] = 0;
        }
        MIRS(s)[k].flags = o->flags;
        // (what is fused to it; a copy made before its owner's material was on, or after it came off, is made again)
        if (strcmp(MIRS(s)[k].att_name, o->att) && !MIRS(s)[k].adopted) {
            if (!MIRS(s)[k].att_off) MIRS(s)[k].att_off = taken_tick;
            if (MIRS(s)[k].state == 3 && (taken_tick - MIRS(s)[k].att_off > 60 || !MIRS(s)[k].att_name[0]) && copy_alive(s, k) && !fuse_busy(MIRS(s)[k].actor) && !in_my_gear(MIRS(s)[k].actor)) {
                rt_log("coop: fuse: slot %d: object %u (%s) has %s fused to it now (was %s): its copy is made again", slot_index(s), o->id, o->name,
                       o->att[0] ? o->att : "nothing", MIRS(s)[k].att_name[0] ? MIRS(s)[k].att_name : "nothing");
                copy_delete(c, s, k), set_driven(MIRS(s)[k].actor);
                MIRS(s)[k].state = 1, MIRS(s)[k].actor = 0, MIRS(s)[k].ticks = 0;
            }
            if (MIRS(s)[k].state == 1) memcpy(MIRS(s)[k].att_name, o->att, sizeof MIRS(s)[k].att_name), MIRS(s)[k].life_set = 0, MIRS(s)[k].att_off = 0;
        } else MIRS(s)[k].att_off = 0;
        MIRS(s)[k].ex = o->ex;
        if (MIRS(s)[k].state == 1) MIRS(s)[k].life = o->life, MIRS(s)[k].att_life = o->att_life;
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
            if (MIRS(s)[k].state == 3 && coop_ctn_part(MIRS(s)[k].actor)) continue;
        }
        // Being fused, or fused to an item (this Link's: fuse_take_copy, above; an enemy's is its enemy's): neither placed,
        // deleted as far, nor handed over. A Fuse cancelled or let go leaves it loose, and it is placed again.
        if (MIRS(s)[k].state == 3 && copy_alive(s, k) && copy_fuse_busy(s, k)) continue;
        // Far from every player (coop_far.c): a live copy is deleted and goes back to wanted; a wanted one is not made
        // until it is nearer (TotK Online's server disposes of an actor 1000 m from every player).
        // (a shooting star's copy is kept to STAR_SEND_M, which is its send reach too (report_props): it flies some 700 m
        // from where it is made and lands about 950 m from its Links, and its copy was deleted at 1001 m on the way,
        // build/star-sync3)
#define STAR_SEND_M 1500.0f
        if (MIRS(s)[k].state == 3 && !MIRS(s)[k].blowing && copy_alive(s, k) && coop_far_from_players(MIRS(s)[k].pos) &&
            (strcmp(MIRS(s)[k].name, "FldObj_ShootingStar") || coop_far_nearest(MIRS(s)[k].pos) > STAR_SEND_M)) {
            rt_log("coop: far: slot %d: the copy of %s (%u) is %.0f m from every player: deleted", slot_index(s), MIRS(s)[k].name,
                   MIRS(s)[k].id, coop_far_nearest(MIRS(s)[k].pos));
            copy_delete(c, s, k), set_driven(MIRS(s)[k].actor);
            MIRS(s)[k].state = 1, MIRS(s)[k].actor = 0, MIRS(s)[k].ticks = 0;
            continue;
        }
        if (MIRS(s)[k].state == 1 && coop_far_from_players(MIRS(s)[k].pos)) continue;
        if (MIRS(s)[k].state == 1 && ((MIRS(s)[k].flags & COOP_OBJ_AWAY) || copy_wait(s, k))) continue;
        if (MIRS(s)[k].state == 1 && adopt_for(s, k)) continue;   // ("A dropped weapon, once")
        if (MIRS(s)[k].state == 1 && !create_budget(s)) continue;
        if (MIRS(s)[k].state == 1 && (coop_chest_name(MIRS(s)[k].name)
                                         ? coop_chest_create(c, slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].name, MIRS(s)[k].pos, MIRS(s)[k].rot, MIRS(s)[k].handle)
                                         : !strncmp(MIRS(s)[k].name, "Weapon_", 7) ? weapon_create(c, MIRS(s)[k].name, MIRS(s)[k].att_name, MIRS(s)[k].pos, MIRS(s)[k].rot, MIRS(s)[k].handle, MIRS(s)[k].life, MIRS(s)[k].ex)
                                         : coop_request_create(c, MIRS(s)[k].name, MIRS(s)[k].pos, MIRS(s)[k].rot, MIRS(s)[k].handle)))
            MIRS(s)[k].state = 2;
        else if (MIRS(s)[k].state == 2) {
            int st = coop_handle_status(MIRS(s)[k].handle);
            if (st == 4) {   // released, and asked for again only later: copy_failed
                coop_handle_release(c, MIRS(s)[k].handle);
                copy_failed(s, k);
                MIRS(s)[k].state = 0;
            }
            else if (st == 3) {
                MIRS(s)[k].actor = coop_claim(c, MIRS(s)[k].handle, MIRS(s)[k].link, &MIRS(s)[k].ref);
                MIRS(s)[k].gen = coop_actor_id(MIRS(s)[k].actor);
                MIRS(s)[k].state = MIRS(s)[k].actor ? 3 : 0;
                static int said;
                if (MIRS(s)[k].actor && said++ < 20) rt_log("coop: slot %d: a copy of object %u (%s) is here", slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name);
                coop_census_maker(MIRS(s)[k].actor, 1);   // (the census: the mirror's copy, coop_check.c)
                if (MIRS(s)[k].actor && !strncmp(MIRS(s)[k].name, "Obj_SkyFallenBox", 16)) { coop_sky_copy_came(); }   // (coop_enemy_fx.c: the hold's guard)
                if (MIRS(s)[k].actor && !strcmp(MIRS(s)[k].name, "FldObj_ShootingStar")) { coop_star_copy_came(); }   // (the same, for the stars)
                if (MIRS(s)[k].actor && coop_chest_name(MIRS(s)[k].name)) coop_chest_copy_made(slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].actor);
            }
        } else if (MIRS(s)[k].state == 3 && ++MIRS(s)[k].ticks >= COPY_WARMUP) {
            // (unloaded by this game, in this Link's travel: neither picked up nor destroyed here. Told as that, its owner's
            // own went, though its world stands; wanted again)
            if (!copy_alive(s, k) && copy_unloaded(MIRS(s)[k].actor, MIRS(s)[k].gen)) {
                static int said_un;
                if (said_un++ < 20) rt_log("coop: away: slot %d: this game unloaded its copy of object %u (%s): its owner's stays", slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name);
                MIRS(s)[k].state = 1, MIRS(s)[k].actor = 0, MIRS(s)[k].ticks = 0;
                continue;
            }
            copy_lives(s, k);
            if ((coop_hand_has(MIRS(s)[k].actor, RECALL_SITE_MIRROR) || coop_link_lifts() == MIRS(s)[k].actor) && obj_take_over(s, k)) continue;   // (held, lifted or rewound here: this game's now, plan 44.2 item 3)
            {   // ("A dropped weapon, once") picked up by a copy enemy here as its owner's was: the enemy's now
                if (coop_enemy_hand_holder(MIRS(s)[k].actor)) {
                    rt_log("coop: slot %d: the copy of object %u (%s) is in an enemy's hand here: let go of by the mirror", slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name);
                    ehold_note(slot_net_id(s), MIRS(s)[k].id, MIRS(s)[k].actor, MIRS(s)[k].name);
                    MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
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
                float d2 = (me_p[0] - q[0]) * (me_p[0] - q[0]) + (me_p[1] - q[1]) * (me_p[1] - q[1]) + (me_p[2] - q[2]) * (me_p[2] - q[2]);
                int gone = !coop_rd(MIRS(s)[k].actor + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 ||
                           strcmp(coop_actor_name(MIRS(s)[k].actor, nm, sizeof nm), MIRS(s)[k].name);
                if (gone && d2 > 9) { MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0; continue; }   // gone, not by this Link (3 m)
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
                    MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
                    continue;
                }
            } else if (!strstr(MIRS(s)[k].name, "Arrow") && !(MIRS(s)[k].flags & COOP_OBJ_ONLINK) && strcmp(MIRS(s)[k].name, "PlayerBeam")) {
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
                    if ((MIRS(s)[k].flags & COOP_OBJ_AUTOBUILT) && frame_step_world_us() - atomic_load(&coop_ultrahand_hold_us) > 2000000) {
                        rt_log("coop: slot %d: the copy of autobuilt %u (%s) came apart here (state %d) with no Ultrahand on it here; made again",
                               slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name, st);
                        MIRS(s)[k].state = 1, MIRS(s)[k].actor = 0, MIRS(s)[k].ticks = 0;
                        continue;
                    }
                    rt_log("coop: slot %d: the copy of object %u (%s) went away here (state %d); the owner is told",
                           slot_index(s), MIRS(s)[k].id, MIRS(s)[k].name, st);
                    take_note(slot_net_id(s), MIRS(s)[k].id);
                    MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
                    continue;
                }
            }
            place_copy(c, s, k);
        }
    }
    int live = 0;
    for (int k = 0; k < COOP_OBJS; k++) live += MIRS(s)[k].state == 3;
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
           strncmp(MIRS(s)[k].name, "SpObj_", 6) && !pickable(MIRS(s)[k].name) && !MIRS(s)[k].blowing && strcmp(MIRS(s)[k].name, "PlayerBeam") &&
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
    uint64_t phys = coop_rd_ptr(coop_actor_comps(actor) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
    uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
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
        float e2 = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]);
        if (!MIRS(s)[k].blowing && e2 > 9) coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, actor, (uint64_t)(uintptr_t)m, 0, 0);
    }
    if (body) {
        coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)v, 0, 0);   // SetLinearVelocity
        coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)w, 0, 0);   // SetAngularVelocity
    }
}
static _Atomic uint32_t n_trail_made, n_trail_noobj, n_trail_ended;
static void arrow_trail(Cpu *c, Slot *s, int k) {
    uint64_t actor = MIRS(s)[k].actor;
    if (!actor || !strstr(MIRS(s)[k].name, "Arrow") || (MIRS(s)[k].flags & (COOP_OBJ_LOCAL | COOP_OBJ_FUSED | COOP_OBJ_ONLINK)) || MIRS(s)[k].blowing) {
        memcpy(MIRS(s)[k].tlast, MIRS(s)[k].pos, 12);
        return;
    }
    float d[3] = {MIRS(s)[k].pos[0] - MIRS(s)[k].tlast[0], MIRS(s)[k].pos[1] - MIRS(s)[k].tlast[1], MIRS(s)[k].pos[2] - MIRS(s)[k].tlast[2]};
    int moved = d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > ARROW_FLY_M * ARROW_FLY_M;
    memcpy(MIRS(s)[k].tlast, MIRS(s)[k].pos, 12);
    MIRS(s)[k].tstill = moved ? 0 : MIRS(s)[k].tstill + 1;
    uint64_t comp = coop_rd_ptr(coop_actor_comps(actor) + 0x3d8), fo = comp ? comp + 0x340 : 0;
    if (fo && coop_rd_ptr(fo) != MOD_MAIN_BASE + 0x3693970) fo = 0;
    if (MIRS(s)[k].trail == 0 && moved && MIRS(s)[k].ticks > 1) {   // (its flight's start: at its place, the game's own start run on it)
        MIRS(s)[k].trail = 1;
        if (!fo) { atomic_fetch_add(&n_trail_noobj, 1); return; }
        memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), MIRS(s)[k].pos, 12);
        coop_guest_call(c, MOD_MAIN_BASE + 0x1d24498, fo, 0, 0, 0);
        uint32_t n = atomic_fetch_add(&n_trail_made, 1);
        if (n < 10 || (n & 255) == 0)
            rt_log("coop: arrow trail: the copy of player %d's %s %u: its flight's start run here, its trail made (%u made, %u with no flight object, %u ended)",
                   slot_net_id(s), MIRS(s)[k].name, MIRS(s)[k].id, n + 1, atomic_load(&n_trail_noobj), atomic_load(&n_trail_ended));
    } else if (MIRS(s)[k].trail == 1 && MIRS(s)[k].tstill >= ARROW_STILL) {   // (stuck: its trail stopped)
        MIRS(s)[k].trail = 2;
        if (fo) {
            static _Alignas(16) uint8_t pair[16];
            for (int q = 0; q < 2; q++) {
                memcpy(pair, (void *)(uintptr_t)(fo + 0x1b0 + 0x10 * q), 16);
                coop_fx_stop(c, (uint64_t)(uintptr_t)pair);
            }
        }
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
        MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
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
    if (strstr(MIRS(s)[k].name, "Arrow") || (MIRS(s)[k].flags & COOP_OBJ_ONLINK) || !strcmp(MIRS(s)[k].name, "PlayerBeam") || MIRS(s)[k].blowing) {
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
    if (!strcmp(MIRS(s)[k].name, "PlayerBeam")) { beam_copy(c, s, k, m); return; }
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
    int arrowish = (strstr(MIRS(s)[k].name, "Arrow") || (MIRS(s)[k].flags & (COOP_OBJ_FUSED | COOP_OBJ_ONLINK))) &&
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
        ST8(model + 0x240, LD8(model + 0x240) | 1);
        coop_guest_call(c, MOD_MAIN_BASE + COOP_MODEL_PUSH, model, 0, 0, 0);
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
        uint64_t phys = coop_rd_ptr(coop_actor_comps(actor) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
        uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
        if (body) coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, body, (uint64_t)(uintptr_t)mb, 0, 0);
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
            uint64_t ph = coop_rd_ptr(coop_actor_comps(actor) + 0x50), ct = ph ? coop_rd_ptr(ph + 0x20) : 0, bd = ct ? coop_rd_ptr(ct + 0x150) : 0;
            if (bd) coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, bd, (uint64_t)(uintptr_t)mb, 0, 0);
            memcpy((void *)(uintptr_t)(actor + COOP_ACTOR_POS), MIRS(s)[k].pos, 12);
        }
        // ... and stopped there: with its speed kept, a rolling apple's copy rolled on 1.5 m past where the owner's
        // came to rest (the sync audit, pickup test, 2026-11-06)
        uint64_t phys = coop_rd_ptr(coop_actor_comps(actor) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
        uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
        if (body) {
            _Alignas(16) float z[4] = {0, 0, 0, 0};
            coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)z, 0, 0);   // SetLinearVelocity
            coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)z, 0, 0);   // SetAngularVelocity
        }
        return;
    }
    if (!strstr(MIRS(s)[k].name, "Arrow")) {
        static struct { float pos[3], rot[9]; int64_t us, teleported; } last[COOP_MAX_PLAYERS][COOP_OBJS];
        typeof(&last[0][0]) l = &last[slot_index(s)][k];
        int64_t now = frame_step_world_us();
        uint64_t phys = coop_rd_ptr(coop_actor_comps(actor) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
        uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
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
            coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)w, 0, 0);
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
static int cut_piece_made(uint64_t a);   // ("A tree's cut", below)
// Keys another game moves that this game has no actor of (not loaded here, or keyed otherwise: its key is its name and the
// place this game first saw it at; the look for it goes over every actor, at rest too, since 2026-11-05). Those are shown as a
// copy instead, until its own one is here (props_receive).
static uint32_t missing_key[64];
static int missing_n;
static int key_missing(uint32_t id) {
    for (int i = 0; i < missing_n; i++) if (missing_key[i] == (id & ~COOP_OBJ_KEYED)) return 1;
    return 0;
}
int is_driven(uint64_t a) {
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
static int deny_name(const char *nm) {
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
static int prop_skip_fixed(const char *nm) {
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
    if (strstr(nm, "Arrow")) return 1;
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
int prop_skip_base(const char *nm) { return prop_skip_fixed(nm) || gear_name(nm); }
static int prop_skip(const char *nm) { return prop_skip_base(nm) || fused_name(nm); }
// A weapon of such a name that is no gear for sure, by the actor itself: a second one, lying in the world. By the name alone
// a Bokoblin's dropped sword was never sent while a Link held one of its kind, and one lying there already went away in
// the other game as soon as either Link drew its like. Not in this Link's gear, no stand-in's item; `loot`: a drop this
// game noted, or a placed thing.
static int gear_loose(uint64_t a, const char *nm) {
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
            if ((mir_of[i][k].state == 1 || mir_of[i][k].state == 2) &&
                (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]) < 1)
                return 1;
        }
    return 0;
}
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
// of them, were told as destroyed, and the owner's game took the life of its own dropped loot (PLAN.md step 4a).
int dkilled_has(uint64_t a) {
    uint32_t no = a ? coop_actor_id(a) : 0;
    for (int i = 0; no && i < 64; i++)
        if (atomic_load_explicit(&dkilled[i].a, memory_order_acquire) == a && atomic_load_explicit(&dkilled[i].no, memory_order_relaxed) == no) return 1;
    return 0;
}
void coop_deleted_here(uint64_t a) { if (!dkilled_has(a)) dkilled_put(a); }   // (asked again for one that declines: one entry of the 64)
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
    return !strcmp(nm, "PlayerBeam") || !strcmp(nm, "PlayerAttackGrave") || !strcmp(nm, "PlayerShockWave") ||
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
    float d2 = (p[0] - me_p[0]) * (p[0] - me_p[0]) + (p[1] - me_p[1]) * (p[1] - me_p[1]) + (p[2] - me_p[2]) * (p[2] - me_p[2]);
    float dco = 1e18f;
    int near_owner[COOP_MAX_PLAYERS], nn = 0;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        Slot *s = slot_at(i);
        if (slot_source(s) != SRC_NET || !slot_actor(s) || !coop_rd(slot_actor(s) + COOP_ACTOR_POS, r, 12)) continue;
        float q2 = (p[0] - r[0]) * (p[0] - r[0]) + (p[1] - r[1]) * (p[1] - r[1]) + (p[2] - r[2]) * (p[2] - r[2]);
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
// that fires an electric arrow in the rain tells by it that a dome was made (tools/coop/step4a_run.ps1), and by its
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
    float d = sqrtf((p[0] - me_p[0]) * (p[0] - me_p[0]) + (p[1] - me_p[1]) * (p[1] - me_p[1]) + (p[2] - me_p[2]) * (p[2] - me_p[2]));
    rt_log("coop: effect: this game's %s %llx woke %.1f m from this Link: not sent (each game makes its own or none)", nm,
           (unsigned long long)a, d);
}
static int tree_whole(const char *nm);   // ("A tree's cut", below)
static int tree_aligned(const char *nm) { size_t n = strlen(nm); return !strncmp(nm, "Obj_Tree", 8) && n > 14 && !strcmp(nm + n - 14, "_Trunk_Aligned"); }
static int tree_stump(const char *nm) { size_t n = strlen(nm); return !strncmp(nm, "Obj_Tree", 8) && n > 6 && !strcmp(nm + n - 6, "_Stump"); }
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
    int loot = coop_enemy_loot_take(a, nm);
    if (!loot && !strncmp(nm, "Weapon_", 7) && coop_enemy_within(p, 3.0f)) return;   // an enemy's (in its hand, or just let go of)
    if (!loot && coop_enemy_holds(a)) return;   // coop_enemy_copy.c: held by an enemy, or fused to what one holds
    if (!loot && coop_enemy_young_near(p, 6.0f)) return;   // (or about to be: beside an enemy just made)
    float d2 = (p[0] - ps->me[0]) * (p[0] - ps->me[0]) + (p[1] - ps->me[1]) * (p[1] - ps->me[1]) + (p[2] - ps->me[2]) * (p[2] - ps->me[2]);
    float dco = 1e18f;
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        if (slot_actor(slot_at(i)) && coop_rd(slot_actor(slot_at(i)) + COOP_ACTOR_POS, r, 12)) {
            float e = (p[0] - r[0]) * (p[0] - r[0]) + (p[1] - r[1]) * (p[1] - r[1]) + (p[2] - r[2]) * (p[2] - r[2]);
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
        // (a noted drop seen before it was taken, or taken and not made yet: a candidate again)
        if (loot && !props[e].made && ps->n_cand < 32) ps->cand_loot[ps->n_cand] = 1, ps->cand[ps->n_cand++] = e;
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
    float best = (q[0] - me_p[0]) * (q[0] - me_p[0]) + (q[1] - me_p[1]) * (q[1] - me_p[1]) + (q[2] - me_p[2]) * (q[2] - me_p[2]);
    for (int i = 0; i < COOP_MAX_PLAYERS; i++) {
        float r[3];
        if (slot_actor(slot_at(i)) && coop_rd(slot_actor(slot_at(i)) + COOP_ACTOR_POS, r, 12)) {
            float e = (q[0] - r[0]) * (q[0] - r[0]) + (q[1] - r[1]) * (q[1] - r[1]) + (q[2] - r[2]) * (q[2] - r[2]);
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
    float d2 = (q[0] - ff->at[0]) * (q[0] - ff->at[0]) + (q[1] - ff->at[1]) * (q[1] - ff->at[1]) + (q[2] - ff->at[2]) * (q[2] - ff->at[2]);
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
        int32_t st = 0;
        if (fixes[f].enemy && (!coop_rd(fixes[f].enemy + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 ||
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
        int ok = fix_board_ok(fix_held[k].board, fix_held[k].name), ty = ok ? coop_enemy_body_type(fix_held[k].body) : -1;
        static int said;
        if (ok && ty == 1) {
            coop_guest_call(c, MOD_MAIN_BASE + 0xae4300, fix_held[k].body, (uint64_t)(fix_held[k].kf - 1), 0, 0);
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
            if (deck == 1) {   // (held to the deck as drawn this frame; measured against it as drawn last frame: coop_enemy_copy.c deck_now)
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
                    uint64_t ph0 = coop_rd_ptr(coop_actor_comps(b) + 0x50), ct0 = ph0 ? coop_rd_ptr(ph0 + 0x20) : 0, bd0 = ct0 ? coop_rd_ptr(ct0 + 0x150) : 0;
                    int hk = -1;
                    for (int k = 0; k < FIX_N * 2 && hk < 0; k++) if (fix_held[k].board == b) hk = k;
                    rt_log("coop: fixed: board: %08x side %d (copy) at %.3f %.3f %.3f in its deck frame, its owner's %.3f %.3f %.3f; its body's type %d, %s", fold, side, cp[0], cp[1], cp[2], o->pos[0], o->pos[1], o->pos[2],
                           coop_enemy_body_type(bd0), hk >= 0 && fix_held[hk].kf ? "made keyframed here" : "not made keyframed here");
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
                uint64_t ph = coop_rd_ptr(coop_actor_comps(b) + 0x50), ct = ph ? coop_rd_ptr(ph + 0x20) : 0, bd = ct ? coop_rd_ptr(ct + 0x150) : 0;
                int ty = coop_enemy_body_type(bd);
                if (ty == 0 || ty == 2) {
                    coop_guest_call(c, MOD_MAIN_BASE + 0xae4300, bd, 1, 0, 0);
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
            int32_t st = 0;
            char nm[48];
            float q[3];
            if (is_beam(props[e].name) || shot_effect_name(props[e].name)) {   // a beam out of the live list has ended (asleep or going away)
                props[e].actor = 0;
                continue;
            }
            if (!coop_rd(props[e].actor + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || props[e].gen != coop_actor_id(props[e].actor) ||
                strcmp(coop_actor_name(props[e].actor, nm, sizeof nm), props[e].name)) { props[e].actor = 0; continue; }
            if (!props[e].made && is_driven(props[e].actor)) { props[e].touched = 0; continue; }
            // (and a Star Fragment, Item_Ore_J, a star's drop where it lands, often hundreds of metres off: sent from there too)
            // (the star's and the fragment's only while the stars' sync is on: off, a fragment is a drop as any, 100 m)
            int starish = (!strcmp(props[e].name, "FldObj_ShootingStar") || !strcmp(props[e].name, "Item_Ore_J"));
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
            id = COOP_OBJ_KEYED | (props[e].key & ~COOP_OBJ_KEYED);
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
            // link left to the fruit, whose memory the horn took]; open, PLAN.md "Drops in both games wherever they lie")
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
        else if (props[e].made && !props[e].loot && put_item(o->name) && !(o->flags & COOP_OBJ_AUTOBUILT) && !strstr(o->name, "Arrow")) o->flags |= COOP_OBJ_STAYS;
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
static void keyfind_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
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
    uint64_t phys = coop_rd_ptr(coop_actor_comps(a) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0;
    uint64_t body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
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
                coop_guest_call(c, MOD_MAIN_BASE + 0x25a450, body, (uint64_t)(uintptr_t)m, 0, 0);
                memcpy((void *)(uintptr_t)(a + COOP_ACTOR_POS), pos, 12);
            }
        }
    } else {
        float wf[3], wc[3];
        coop_rot_delta(r, last[k].rot, wf), coop_rot_delta(r, ar, wc);
        _Alignas(16) float v[4] = {(pos[0] - last[k].pos[0]) / dt - dx * 5, (pos[1] - last[k].pos[1]) / dt - dy * 5,
                                   (pos[2] - last[k].pos[2]) / dt - dz * 5, 0};
        _Alignas(16) float w[4] = {wf[0] / dt + wc[0] * 5, wf[1] / dt + wc[1] * 5, wf[2] / dt + wc[2] * 5, 0};
        coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)v, 0, 0);   // SetLinearVelocity
        coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)w, 0, 0);   // SetAngularVelocity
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
// ---- destroyed placed objects. A bomb arrow broke a wall in one game and not in the other (a play session,
// 2026-11-05): a placed object going away was not synced. Every 10 ticks this game notes the placed objects (by key)
// within 20 m of its Link; one that goes away (state 7..11, same name) is told to the other games (an OBJS packet with
// header word 3: each entry's id is COOP_OBJ_KEYED | key, with its name), which set theirs off the same way: its life
// taken when it has one (it breaks with its own effect), else deleted. More than 4 going in one scan is an area
// going away (a fast travel, a save load): not told. Objects this game set off for another's notice are not told
// back. Links, people, animals, enemies, arrows, chests and the like are left out (prop_skip), and copies.
static struct { uint64_t actor; uint32_t key, gen; char name[48]; int seen; uint64_t wa; uint8_t worn, wrt, ws, stand; float pos[3]; } dwatch[512];   // (stand: a tree that is cut to a stump, "A tree's cut")
static void dwatch_forget(uint64_t actor) { for (int i = 0; i < 512; i++) if (dwatch[i].actor == actor) dwatch[i].actor = 0; }   // (an actor that becomes another's: no destroy watched of it)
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
// A placed object that breaks under a blow and that destroy_watch tells: a tree, a crate (Kibako*), a barrel (any name
// with Barrel: Barrel, BarrelBomb*, DgnObj_*Barrel*), an ore deposit (Obj_Mineral*), a breakable boulder
// (Obj_RockBroken*). The families were read from the RomFS's actor packs; none falls under deny_name, deny_prefix or
// prop_skip's fixed names, so each passes destroy_apply and glog_name_ok on arrival. Not a switch, crystal, door, Korok
// target or NPC: a copy's blow on those is kept, as before (the lead's review of d655a261d).
static int tree_whole(const char *nm);   // (below, "A tree's cut")
int coop_obj_breakable(const char *nm) {
    return nm && (tree_whole(nm) || !strncmp(nm, "Kibako", 6) || strstr(nm, "Barrel") || !strncmp(nm, "Obj_Mineral", 11) || !strncmp(nm, "Obj_RockBroken", 14));
}
// (one struck object's break, told: into gone, with dsent and its count; o filled by the caller)
static void struck_told(const CoopObj *o, const float *p) {
    dsent[dsent_n % 32].key = o->id & ~COOP_OBJ_KEYED, dsent[dsent_n % 32].at = dtick, dsent_n++;
    uint32_t n = atomic_fetch_add(&n_tw_struck_told, 1) + 1;
    if (n <= 40 || n % 50 == 0)
        rt_log("coop: %s (key %08x) broken by this game's enemy, %.0f m from this Link: the others are told (%u told, %u of them gone at the drain, %u gone over 10 s after the blow, %u struck, %u lost: the ring full)",
               o->name, o->id & ~COOP_OBJ_KEYED, sqrtf((o->pos[0] - p[0]) * (o->pos[0] - p[0]) + (o->pos[1] - p[1]) * (o->pos[1] - p[1]) + (o->pos[2] - p[2]) * (o->pos[2] - p[2])),
               n, atomic_load(&n_tw_struck_at_once), atomic_load(&n_tw_struck_late), atomic_load(&n_tw_struck), atomic_load(&n_tw_struck_lost));
}
// (trees deleted here by a cut notice: their pieces are made, each name once, near the tree's place; valid 0 an empty
// entry, so no key matches one before any cut)
static struct { uint32_t key; int tick; uint8_t valid, made; char name[48]; float pos[3]; } cut_ok[16];
static int cut_ok_at;   // (the next slot: one ring for destroy_apply's cuts and the gone log's, glog_tick)
static struct { uint64_t a; uint32_t no; } cut_made[32];  // (the pieces made here, each its actor and id: not this game's made objects)
static _Atomic uint32_t n_cut_told, n_cut_pieces_told, n_cut_trunks, n_cut_not, n_cut_lost, n_cut_applied, n_cut_near, n_cut_missing, n_cut_pieces_made, n_cut_pieces_failed;
static int tree_whole(const char *nm) { return !strncmp(nm, "Obj_Tree", 8) && !strstr(nm, "_Stump") && !strstr(nm, "_Trunk"); }
static int cut_piece_made(uint64_t a) { for (int i = 0; i < 32; i++) if (a && cut_made[i].a == a && cut_made[i].no == coop_actor_id(a)) return 1; return 0; }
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
static void setoff_put(uint64_t a) {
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
        uint64_t hold = coop_rd_ptr(list + 0x28ull * (uint64_t)i + 8), ch = hold ? coop_rd_ptr(hold + 0x40) : 0;
        uint32_t id = 0, hid = 1, pf = 0;
        uint16_t w = 0;
        if (!ch || !coop_rd(list + 0x28ull * (uint64_t)i + 0x10, &id, 4) || !coop_rd(hold + 0x48, &hid, 4) || id != hid) continue;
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
    uint64_t coop_actor_hash(uint64_t a), h = a ? coop_actor_hash(a) : 0;   // coop_world.c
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
    int32_t st = 0, ls = 0;
    uint32_t n = 0, pm = 0, key;
    uint8_t pf = 0;
    float p[3], m[9];
    if (reason || a < 0x10000 || !tree_whole(coop_actor_name(a, nm, sizeof nm))) return;
    if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) return;   // (going already: the request does nothing)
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
        uint64_t ref = coop_rd_ptr(list + i * 0x28 + 0x18), x = ref ? coop_rd_ptr(ref + 0x40) : 0;
        uint32_t lid = 0, rid = 0;
        if (!x || !coop_rd(list + i * 0x28 + 0x20, &lid, 4) || !coop_rd(ref + 0x48, &rid, 4) || lid != rid) continue;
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
    if (strcmp(nm, t->name) || !coop_rd(a + COOP_ACTOR_POS, q, 12) || dkilled_has(a)) return;
    if (coop_life_of(a) <= 0) return;
    float d2 = (q[0] - t->p[0]) * (q[0] - t->p[0]) + (q[1] - t->p[1]) * (q[1] - t->p[1]) + (q[2] - t->p[2]) * (q[2] - t->p[2]);
    if (d2 < t->best) t->best = d2, t->actor = a;
}
static void dwatch_fn(uint64_t a, const char *nm, uint32_t key, void *arg) {
    const float *me = arg;
    float p[3];
    Slot *cs;
    int ck;
    if (coop_ent_is(a) || (prop_skip(nm) && !(gear_name(nm) && coop_actor_placed(a) && gear_loose(a, nm))) || is_beam(nm) || !strncmp(nm, "Parasail", 8) || copy_of(a, &cs, &ck) || coop_is_resident(a) || old_item(a) ||
        coop_contraption_made(a) || is_preview(a) || coop_enemy_arrow_fruit(a) || cut_piece_made(a) || fuse_busy(a) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    float d2 = (p[0] - me[0]) * (p[0] - me[0]) + (p[1] - me[1]) * (p[1] - me[1]) + (p[2] - me[2]) * (p[2] - me[2]);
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
// sets the copy off there (made_died_apply). Not a fused arrow material: its copy goes off by arrow_copies already.
static PlatMutex mdied_lk = PLAT_MUTEX_INIT;
static CoopObj mdied[COOP_OBJS_PER_PACKET];
static int mdied_n;
// A made object of this Link's that died here, queued to be told (coop_players_death_seen), once: a death request and
// its death component both come (the first test sent number 1 four times, and the other game made three more BombFruit).
static void mdied_put(const CoopObj *o) {
    static uint32_t told[32];
    static int told_n;
    plat_mutex_lock(&mdied_lk);
    int dup = 0;
    for (int i = 0; i < 32; i++) dup |= told[i] == o->id;
    if (!dup && mdied_n < COOP_OBJS_PER_PACKET) mdied[mdied_n++] = *o, told[told_n++ % 32] = o->id;
    plat_mutex_unlock(&mdied_lk);
}
static void fuse_off_seen(uint64_t a, uint32_t kind);   // ("A fused material going off", below)
// A placed source this Link's Fuse killed for its replacement (death kind 7, right as its links are set, so coop_fuse_mine is
// true at the hook): destroy_watch sees it only at its scan each 10 ticks, if it is still there then, and the weapon's own
// link gives the replacement. Freed between two scans, nobody was told and the other game kept its bomb flower. Noted at
// the death itself; fuse_tick tells it, once (gaps-fuse's reading, 2026-11-30: main+0x1953184 from main+0x475ccc). Under mdied_lk.
static struct { uint64_t actor; uint32_t gen, key; char name[48]; } fdied[8];
static int fdied_n;
static void fuse_source_died(uint64_t a) {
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
void coop_players_death_seen(uint64_t a, uint32_t kind) {   // (any thread: a death request's or a death component's hook)
    coop_star_death(a, kind);   // coop_star.c
    if (!a) return;
    if (kind == 1 || kind == 8 || kind == 16) fuse_off_seen(a, kind);
    if (kind == 7) fuse_source_died(a);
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
        mdied_put(&o);
        return;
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
static void glog_took(void) { atomic_fetch_add(&n_gl_took, 1); }   // (a fused material's gone log taken: fuse_apply)
static uint32_t glog_from_n[COOP_MAX_PLAYERS + 1], glog_from_life;   // (under glog_lk: new entries each sender added in this life)
static int obj_finite(const CoopObj *o) {
    for (int k = 0; k < 3; k++) if (!isfinite(o->pos[k])) return 0;
    for (int k = 0; k < 4; k++) if (!isfinite(o->q[k])) return 0;
    return 1;
}
// (an entry: the object, done here or not; pieces of a cut tree added by glog_piece. Under glog_lk, on the co-op tick:
// only a name of the object mirror's kinds, a finite place, and a cut naming a whole tree)
static int deny_name(const char *nm);
static int prop_skip(const char *nm);
static int tree_whole(const char *nm);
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
    if (fresh && from >= 1 && from <= COOP_MAX_PLAYERS && glog_from_n[from] >= GLOG_PER_SENDER) { atomic_fetch_add(&n_gl_capped, 1); return; }
    if (fresh && from >= 1 && from <= COOP_MAX_PLAYERS) glog_from_n[from]++;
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
static void glog_add(const CoopObj *o, int here, int from) { glog_add_as(o, here, from, 1); }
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
static int tree_whole(const char *nm);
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
    if (m->len < 8 || m->from_id < 1 || m->from_id > COOP_MAX_PLAYERS || m->from_id == coop_net_id()) { atomic_fetch_add(&n_gl_refused, 1); return 1; }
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
int coop_obj_name_sent(const char *nm) { return !prop_skip(nm); }   // a made object of this name is sent to the others (coop_enemy_loot.c "A drop once")
static struct { uint64_t a; uint32_t no; int tick; } lowfell[16];   // (trees whose life another game's word took: lowfell_tick)
static unsigned lowfell_n;
static int placed_guard(uint64_t a);                       // (below, destroy_apply's guards)
static void placed_set_off(Cpu *c, uint64_t a);
static void cut_make(Cpu *c, const CoopObj *o);
static int deny_name(const char *nm);
static int prop_skip(const char *nm);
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
            int32_t st = 0;
            float p[3];
            if (!a || dkilled_has(a) || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(a + COOP_ACTOR_POS, p, 12)) continue;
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
            int32_t st = 0;
            int own = 0;
            uint32_t id = 0;
            uint64_t a = my_trunks[i].a;
            if (!a || my_trunks[i].key != cut_in[n].key || obj_tick() - my_trunks[i].tick > 300) continue;
            my_trunks[i].a = 0;
            if (coop_actor_id(a) != my_trunks[i].no || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) continue;   // (gone, or cut on into its wood)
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
        float d = sqrtf((f[k].pos[0] - mp[0]) * (f[k].pos[0] - mp[0]) + (f[k].pos[1] - mp[1]) * (f[k].pos[1] - mp[1]) + (f[k].pos[2] - mp[2]) * (f[k].pos[2] - mp[2]));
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
        coop_ent_is(a) || dkilled_has(a) || !coop_rd(a + COOP_ACTOR_POS, b.o.pos, 12) || !isfinite(b.o.pos[0])) return;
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
        plat_mutex_unlock(&mdied_lk);
        if (ng) {
            uint8_t pk[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
            uint16_t h[2] = {(uint16_t)ng, COOP_OBJS_DESTROY};
            memcpy(pk, h, 4), memcpy(pk + 4, gone, ng * sizeof(CoopObj));
            coop_net_objs_send(pk, 4 + ng * (int)sizeof(CoopObj));
            for (int i = 0; i < ng; i++) rt_log("coop: my made %s (number %u) went off or broke here; the others are told", gone[i].name, gone[i].id);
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
    float jump = (p[0] - last_p[0]) * (p[0] - last_p[0]) + (p[1] - last_p[1]) * (p[1] - last_p[1]) + (p[2] - last_p[2]) * (p[2] - last_p[2]);
    if (me != last_me || jump > 30 * 30) {
        memset(dwatch, 0, sizeof dwatch), tw_clear();
        quiet_until = dtick + 180;
    }
    last_me = me, memcpy(last_p, p, 12);
    CoopObj gone[COOP_OBJS_PER_PACKET], gone_w[COOP_OBJS_PER_PACKET];
    struct { uint64_t a, place, hash; uint32_t no; } gw[COOP_OBJS_PER_PACKET] = {{0}};   // (of gone[]: watched once it is told, not when an area goes)
    int ng = 0, nw = 0, going = 0;
    for (int i = 0; i < 512; i++) {   // the ones noted before: still there?
        if (!dwatch[i].actor) continue;
        int32_t st = 0;
        char nm[48];
        int read = coop_rd(dwatch[i].actor + COOP_ACTOR_STATE, &st, 4);
        int same = read && dwatch[i].gen == coop_actor_id(dwatch[i].actor) && !strcmp(coop_actor_name(dwatch[i].actor, nm, sizeof nm), dwatch[i].name);
        if (same && st >= 2 && st <= 6) continue;
        if (same && st >= 7 && st <= 11) {
            going++;
            int ours = 0;
            if (!dwatch[i].worn && !coop_obj_made_here(dwatch[i].actor) && coop_fuse_mine(dwatch[i].actor)) fuse_tell(i);   // (this Link's Fuse ends it: told as fused, not as destroyed)
            ours |= dkilled_has(dwatch[i].actor);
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
                CoopObj *o = &gone_w[nw++];                                // run time, the enemy's identity in q's first 8 bytes)
                memset(o, 0, sizeof *o);
                o->id = 1u + dwatch[i].ws | (dwatch[i].wrt ? 0x100u : 0);
                memcpy(o->q, &dwatch[i].wa, 8);
                snprintf(o->name, sizeof o->name, "%s", dwatch[i].name);
                coop_rd(dwatch[i].actor + COOP_ACTOR_POS, o->pos, 12);
            } else if (!ours && dwatch[i].stand) {   // ("A tree's cut": its delete request told a cut one; this one went uncut)
                static int said_uncut;
                if (said_uncut++ < 20) rt_log("coop: tree cut: %s (key %08x) went here without having been cut: not told", dwatch[i].name, dwatch[i].key);
            } else if (!ours && !dwatch[i].worn && ng < COOP_OBJS_PER_PACKET) {
                CoopObj *o = &gone[ng++];
                memset(o, 0, sizeof *o);
                o->id = COOP_OBJ_KEYED | dwatch[i].key;
                snprintf(o->name, sizeof o->name, "%s", dwatch[i].name);
                coop_rd(dwatch[i].actor + COOP_ACTOR_POS, o->pos, 12);
                uint64_t coop_actor_hash(uint64_t a), ph = coop_actor_hash(dwatch[i].actor);   // coop_world.c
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
        int ndg = 0;
        for (int i = 0; i < nsa; i++) {
            char nm[48];
            Slot *cs;
            int ck;
            int32_t st = 0;
            uint32_t key;
            uint64_t x = sa[i].a;
            if (!coop_rd(x + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 11 || !coop_actor_name(x, nm, sizeof nm)[0] || !coop_obj_breakable(nm) || tree_whole(nm) ||
                coop_ent_is(x) || prop_skip(nm) || deny_name(nm) || copy_of(x, &cs, &ck) || coop_is_resident(x) || dkilled_has(x) || !(key = coop_actor_world_key(x)))
                continue;
            atomic_fetch_add(&n_tw_struck, 1);
            if (st <= 6) { twatch_note(x, nm, key, dtick, sa[i].ns); continue; }
            if (now_ns - sa[i].ns > 10000000000ull) { atomic_fetch_add(&n_tw_struck_late, 1); continue; }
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
            if (same && st >= 2 && st <= 6) continue;
            if (same && st >= 7 && st <= 11) {
                nfgo++;
                int ours = 0;
                ours |= dkilled_has(twatch[i].actor);
                for (int k = 0; k < 32; k++) ours |= dsent[k].key == twatch[i].key && dtick - dsent[k].at < 120;
                if (!ours && nf < 64) { fi[nf++] = i; continue; }   // (cleared below)
            }
            tw_del(i);
        }
        // An area going away: more than 4 far ones going in one scan, the struck ones going at the drain among them, or
        // dwatch's own signs (more than 4 near ones going, or the quiet after a warp or a load). None is told then.
        int far_quiet = nfgo + ndg > 4 || going > 4 || dtick < quiet_until;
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
                if (ng < COOP_OBJS_PER_PACKET) {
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
            int32_t st = 0;
            char pn[48];
            if (still || !coop_rd(prev[k] + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) continue;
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
    if (going > 4 || dtick < quiet_until) { CoopObj drop[COOP_OBJS_PER_PACKET]; while (coop_enemy_wp_gone(drop, COOP_OBJS_PER_PACKET)) {} return; }   // (an area going away: its weak points sent nothing)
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
    if ((!ng && !nw) || going > 4 || dtick < quiet_until) return;   // more at once: an area going away, not a blast
    uint8_t pk[4 + COOP_OBJS_PER_PACKET * sizeof(CoopObj)];
    if (ng) {
        uint16_t h[2] = {(uint16_t)ng, COOP_OBJS_DESTROY};
        memcpy(pk, h, 4), memcpy(pk + 4, gone, ng * sizeof(CoopObj));
        coop_net_objs_send(pk, 4 + ng * (int)sizeof(CoopObj));
        for (int i = 0; i < ng; i++) {   // ("The session's destroys": logged as done here, a cut with its pieces)
            if (gone[i].flags & COOP_OBJ_CUTPIECE) glog_piece(&gone[i]);
            else glog_add(&gone[i], 1, 0), atomic_fetch_add(&n_gl_own, 1);
            if (gw[i].hash) gone_watch(gw[i].a, gw[i].no, gw[i].place, gw[i].hash, gone[i].name, gone[i].pos, "gone here", 0);
        }
        for (int i = 0; i < ng; i++) rt_log("coop: %s (key %08x) was destroyed here; the others are told", gone[i].name, gone[i].id & ~COOP_OBJ_KEYED);
    }
    if (nw) {
        uint16_t h[2] = {(uint16_t)nw, COOP_OBJS_WORN};
        memcpy(pk, h, 4), memcpy(pk + 4, gone_w, nw * sizeof(CoopObj));
        coop_net_objs_send(pk, 4 + nw * (int)sizeof(CoopObj));
        for (int i = 0; i < nw; i++) {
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
static void worn_apply(Cpu *c, const CoopObj *o, int from) {
    static CoopRate rate[COOP_MAX_PLAYERS + 1];
    uint64_t now = plat_now_ns();
    if (from < 1 || from > COOP_MAX_PLAYERS || deny_name(o->name)) return;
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
// (coop_enemy_shot.c "A recalled projectile": another game's recalled projectile, followed here) a's pose driven to a
// place and rotation (rows) as a placed object another player moves is: marked driven, and force_to
void coop_players_follow_release(Cpu *c, uint64_t a) {   // (its driven mark cleared and its body's velocity zeroed)
    for (int i = 0; i < 64; i++) if (driven[i].actor == a) driven[i].until = prop_tick - 1, driven[i].actor = 0;
    uint64_t phys = coop_rd_ptr(coop_actor_comps(a) + 0x50), ctl = phys ? coop_rd_ptr(phys + 0x20) : 0, body = ctl ? coop_rd_ptr(ctl + 0x150) : 0;
    if (!body) return;
    _Alignas(16) float z[4] = {0, 0, 0, 0};
    coop_guest_call(c, MOD_MAIN_BASE + COOP_SET_LINEAR_VELOCITY, body, (uint64_t)(uintptr_t)z, 0, 0);   // SetLinearVelocity
    coop_guest_call(c, MOD_MAIN_BASE + 0x25a1f0, body, (uint64_t)(uintptr_t)z, 0, 0);   // SetAngularVelocity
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
    int32_t st = 0;
    (void)key;
    if (strcmp(n2, t->name) || !coop_rd(x + COOP_ACTOR_POS, q, 12) || !coop_rd(x + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || dkilled_has(x) || fuse_busy(x)) return;
    float d2 = (q[0] - t->p[0]) * (q[0] - t->p[0]) + (q[1] - t->p[1]) * (q[1] - t->p[1]) + (q[2] - t->p[2]) * (q[2] - t->p[2]);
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
static void fuse_tell_keyed(uint32_t key, const char *name, const float pos[3], uint64_t a) {
    CoopObj o;
    memset(&o, 0, sizeof o);
    o.id = COOP_OBJ_KEYED | (key & ~COOP_OBJ_KEYED);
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
static void fused_own_note(uint64_t a, const char *nm);
static void fuse_tell(int i) {   // a placed or keyed object noted near this Link (dwatch): its place is where it was last seen loose
    if (fused_own_has(dwatch[i].actor, dwatch[i].name)) return;
    fused_own_note(dwatch[i].actor, dwatch[i].name);
    fuse_tell_keyed(dwatch[i].key, dwatch[i].name, dwatch[i].pos, dwatch[i].actor);
}
// A placed or keyed object noted near this Link (dwatch) that is now fused: told as this Link's fused material, from where
// it was last seen loose; 1 when one was told.
static int dwatch_tell_fused(uint64_t a, const char *nm) {
    for (int i = 0; i < 512; i++) {
        if (dwatch[i].actor != a || dwatch[i].gen != coop_actor_id(a) || dwatch[i].worn || strcmp(dwatch[i].name, nm) || coop_obj_made_here(a)) continue;
        fuse_tell(i);
        dwatch[i].actor = 0;
        return 1;
    }
    return 0;
}
static void fused_own_note(uint64_t a, const char *nm) {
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
// What fuse_source_died noted: told by the key and place the watch saw it loose with, else by its key alone (as fuse_tick's).
// The actor may be freed already, another's memory: so by the id noted, never by what is there now.
static void fuse_died_tick(void) {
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
        int32_t st = 0;
        if (!a) continue;
        if (coop_actor_id(a) != orphans[i].gen || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) { orphans[i].actor = 0; continue; }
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
    if (from < 1 || from > COOP_MAX_PLAYERS || !o->name[0] || deny_prefix(o->name)) return;
    if (!isfinite(o->pos[0]) || !isfinite(o->pos[1]) || !isfinite(o->pos[2])) return;
    int ball = !strcmp(o->name, CANNON_BALL);   // (it flies far: 80 m/s)
    if (!coop_players_near_sender(from, o->pos, ball ? 150.0f : 40.0f)) return;
    for (int i = 0; i < 16; i++) if (blown[i].key == key && now / 1000000 < blown[i].until_ms) return;   // (told twice: taken once)
    if (!coop_rate_take(&rate[from], now, 30)) return;
    blown[blown_n % 16].key = key, blown[blown_n++ % 16].until_ms = now / 1000000 + 10000;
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
        if (!strncmp(o->name, "SpObj_", 6)) coop_guest_call(c, MOD_MAIN_BASE + 0x1953184, d, 8, 0, 0);
        else if (life >= 0) coop_set_life(d, 0);
        else coop_guest_call(c, MOD_MAIN_BASE + 0x1953184, d, 16, 0, 0);
    } else if (ball || strstr(o->name, "Bomb")) {
        uint64_t me = coop_player_actor();
        float mp[3];
        if (me && coop_rd(me + COOP_ACTOR_POS, mp, 12) && (mp[0] - o->pos[0]) * (mp[0] - o->pos[0]) + (mp[1] - o->pos[1]) * (mp[1] - o->pos[1]) + (mp[2] - o->pos[2]) * (mp[2] - o->pos[2]) < 150.0f * 150.0f && blast_make(c, o->name, o->pos, 0, 0) && ball)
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
        if (from < 1 || from > COOP_MAX_PLAYERS) return;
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
// Whether the thing of that key went here by this game's own doing in the last 5 s: told already (dsent), or noted near
// this Link and not standing any more, and not set off on another game's word.
static int own_gone(uint32_t key) {
    for (int i = 0; i < 32; i++) if (dsent[i].key == key && dsent[i].at && dtick - dsent[i].at < 300) return 1;
    for (int i = 0; i < 512; i++) {
        int32_t st = 0;
        if (!dwatch[i].actor || dwatch[i].key != key || dkilled_has(dwatch[i].actor)) continue;
        if (dwatch[i].gen != coop_actor_id(dwatch[i].actor) || !coop_rd(dwatch[i].actor + COOP_ACTOR_STATE, &st, 4) || st > 6) return 1;
    }
    return 0;
}
static void destroy_apply(Cpu *c, const CoopObj *o, int from) {
    {   // at most 30 a second from each player (its sender sends at most 4 a scan, a scan every 10 ticks), the made
        // objects' notices among them (the lead's review: a repeated notice made bombs over and over)
        static CoopRate rate[COOP_MAX_PLAYERS + 1];
        uint64_t now = plat_now_ns();
        if (from < 1 || from > COOP_MAX_PLAYERS || deny_name(o->name) || o->flags & COOP_OBJ_FUSED) return;   // (no destroy is a fuse: kind 7's)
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
                   (mp[0] - o->pos[0]) * (mp[0] - o->pos[0]) + (mp[1] - o->pos[1]) * (mp[1] - o->pos[1]) + (mp[2] - o->pos[2]) * (mp[2] - o->pos[2]) < 150.0f * 150.0f;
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
        int32_t tst = 0;
        float tp[3];
        if (!a || strcmp(coop_actor_name(a, tn2, sizeof tn2), o->name) || !coop_rd(a + COOP_ACTOR_STATE, &tst, 4) || tst < 2 || tst > 6 ||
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
        if (dkilled_has(a) || coop_life_of(a) <= 0) {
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
static void destroy_apply_from(Cpu *c, const CoopObj *o, int from) {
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
    uint64_t coop_enemy_hand_holder(uint64_t actor), hh = coop_enemy_hand_holder(a);   // coop_enemy_copy.c
    if (!hh || coop_enemy_role(hh) != 1) setoff_put(a);   // (its drop is the other game's: "A drop once"; not for what an enemy run here holds, whose copy's drop is not made)
    if (coop_life_of(a) > 0 && !stand) {   // (its own death then marks its record, as in the game it was destroyed in)
        uint64_t coop_actor_hash(uint64_t a), ph = coop_actor_hash(a);   // coop_world.c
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
        int32_t st = 0;
        if (!lowfell[i].a || obj_tick() - lowfell[i].tick < 60) continue;
        uint64_t a = lowfell[i].a;
        lowfell[i].a = 0;
        if (coop_actor_id(a) != lowfell[i].no || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) continue;
        static uint32_t n;
        char nm[48];
        if (n++ < 20) rt_log("coop: tree cut: %s still stands a second after its life was taken by another game's word: deleted (%u so far)", coop_actor_name(a, nm, sizeof nm), n);
        coop_players_gone_delete(c, a, "left standing");
    }
}
static int props_stays_moved(uint64_t a, const char *nm) {
    return coop_enemy_body_type(coop_main_body(a)) == 2 && !put_item(nm) && !tree_whole(nm);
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
        if (coop_enemy_holds(key_found[k].actor)) continue;
        set_driven(key_found[k].actor);
        force_to(c, key_found[k].actor, key_found[k].pos, key_found[k].q);
    }
}
static int obj_take_over(Slot *s, int k) {
    uint64_t a = MIRS(s)[k].actor;
    const char *nm = MIRS(s)[k].name;
    // (not an arrow, a beam, a fused material, the paraglider or one going off: those follow their owner's Link)
    if (!copy_alive(s, k) || MIRS(s)[k].blowing || (MIRS(s)[k].flags & (COOP_OBJ_LOCAL | COOP_OBJ_ONLINK | COOP_OBJ_FUSED)) ||
        strstr(nm, "Arrow") || is_beam(nm) || !strncmp(nm, "Parasail", 8) || !strcmp(nm, "PlayerBeam"))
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
    MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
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
              (!props[i].made && (o->id & COOP_OBJ_KEYED) && (COOP_OBJ_KEYED | (props[i].key & ~COOP_OBJ_KEYED)) == o->id)))
            continue;
        int k = 0;
        while (k < COOP_OBJS && MIRS(ns)[k].state) k++;
        if (k == COOP_OBJS) {
            rt_log("coop: player %d took my %s (%08x): no free copy slot for it here, left as mine", from, props[i].name, o->id);
            return;
        }
        uint64_t a = props[i].actor;
        memset(&MIRS(ns)[k], 0, sizeof MIRS(ns)[k]);
        MIRS(ns)[k].id = nid, MIRS(ns)[k].state = 3, MIRS(ns)[k].actor = a, MIRS(ns)[k].gen = coop_actor_id(a), MIRS(ns)[k].ticks = COPY_WARMUP;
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
            if (mir_of[0][k].state == 3 && pickable(mir_of[0][k].name)) {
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
    MIRS(ns)[k].id = n, MIRS(ns)[k].state = 3, MIRS(ns)[k].actor = a, MIRS(ns)[k].gen = coop_actor_id(a), MIRS(ns)[k].ticks = COPY_WARMUP, MIRS(ns)[k].flags = COOP_OBJ_DROP;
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
    if (!strcmp(MIRS(s)[k].name, "FldObj_ShootingStar")) return 0;   // (a star run again from where it lies would fly off: coop_star.c keeps what it leaves)
    int i = left_find(PEER(s)->world, MIRS(s)[k].id), alive = MIRS(s)[k].state == 3 && copy_alive(s, k);
    if (i >= 0 && left_[i].st != L_FREE) return 0;   // (another game's already, or done with)
    if (MIRS(s)[k].state == 3 && !alive) return 0;
    if (alive && (left_in_use(MIRS(s)[k].actor) || copy_fuse_busy(s, k))) return 0;
    if ((i = left_new(PEER(s)->world, MIRS(s)[k].id)) < 0) {
        atomic_fetch_add(&n_left_lost, 1);
        rt_log("coop: left: player %d's %s (number %u) goes: the table of taken-over drops is full", slot_net_id(s), MIRS(s)[k].name, MIRS(s)[k].id);
        return 0;
    }
    left_fill(i, MIRS(s)[k].name, MIRS(s)[k].att_name, MIRS(s)[k].pos, MIRS(s)[k].rot, MIRS(s)[k].life, MIRS(s)[k].att_life, MIRS(s)[k].ex);
    left_[i].owner = slot_net_id(s);
    if (MIRS(s)[k].state == 2) coop_handle_release(c, MIRS(s)[k].handle);
    if (alive) {
        left_[i].actor = MIRS(s)[k].actor, left_[i].gen = coop_actor_id(MIRS(s)[k].actor);
        if (MIRS(s)[k].adopted && weapon_ex(left_[i].actor) != left_[i].ex) copy_delete(c, s, k), left_[i].actor = 0;   // (its own enemy's weapon, of another modifier: made anew as its owner's was)
    }
    MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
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
            if (MIRS(os)[k].state != 3 || MIRS(os)[k].id != n || !(MIRS(os)[k].flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS)) || !copy_alive(os, k)) continue;
            uint64_t a = MIRS(os)[k].actor;
            char nm[48];
            memcpy(nm, MIRS(os)[k].name, sizeof nm);
            MIRS(os)[k].state = 0, MIRS(os)[k].actor = 0;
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
    if (from < 1 || from > COOP_MAX_PLAYERS) return;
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
            if (mir_of[i][k].state == 3 && mir_of[i][k].actor == a && mir_of[i][k].gen == id) { unloaded_[unloaded_n].actor = a, unloaded_[unloaded_n].gen = id, unloaded_n = (unloaded_n + 1) % 256; goto out; }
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
    if (from < 1 || from > COOP_MAX_PLAYERS || !away_drop(n)) return;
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
    uint16_t coop_map_here(void), here = coop_map_here();
    if (tick != prop_tick) {
        tick = prop_tick, n = 0;
        for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
            uint64_t age = 0;
            if (id != coop_net_id() && coop_net_remote(id, &st, &age) && age <= 6000000000ull && st.map == here) memcpy(at[n++], st.pos, 12);
        }
    }
    for (int i = 0; i < n; i++) {
        float d = (q[0] - at[i][0]) * (q[0] - at[i][0]) + (q[1] - at[i][1]) * (q[1] - at[i][1]) + (q[2] - at[i][2]) * (q[2] - at[i][2]);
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
        float e = (q[0] - st.pos[0]) * (q[0] - st.pos[0]) + (q[1] - st.pos[1]) * (q[1] - st.pos[1]) + (q[2] - st.pos[2]) * (q[2] - st.pos[2]);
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
    while (k < COOP_OBJS && !(MIRS(s)[k].state == 3 && MIRS(s)[k].id == n)) k++;
    if (k == COOP_OBJS || !(MIRS(s)[k].flags & (COOP_OBJ_DROP | COOP_OBJ_STAYS)) || MIRS(s)[k].blowing || !copy_alive(s, k)) return;
    uint64_t a = MIRS(s)[k].actor, me = coop_player_actor();
    const char *nm = MIRS(s)[k].name;
    float p[3], q[3], d2 = 0;
    if (left_in_use(a) || copy_fuse_busy(s, k) || !me || !coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_rd(a + COOP_ACTOR_POS, q, 12)) return;
    // (by this game's own rule, not the sender's mark: what may be another game's to run)
    int thrown = !(MIRS(s)[k].flags & COOP_OBJ_DROP);
    if (strstr(nm, "Arrow") || is_beam(nm) || shot_effect_name(nm) || !strncmp(nm, "Parasail", 8) || !strncmp(nm, "SpObj_", 6) || !strcmp(nm, "FldObj_ShootingStar") || (thrown && !put_item(nm))) return;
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
    MIRS(s)[k].state = 0, MIRS(s)[k].actor = 0;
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
                                           (!props[i].made && (o.id & COOP_OBJ_KEYED) && (COOP_OBJ_KEYED | (props[i].key & ~COOP_OBJ_KEYED)) == o.id))) {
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
            PEER(s)->objs_want[j] = o, PEER(s)->objs_heard[j] = rtick;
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
            if (mir_of[i][k].state == 3 && mir_of[i][k].ticks >= COPY_WARMUP && !strstr(mir_of[i][k].name, "Arrow") &&
                !pickable(mir_of[i][k].name) && !(mir_of[i][k].flags & COOP_OBJ_ONLINK) && strcmp(mir_of[i][k].name, "PlayerBeam")) {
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
            int32_t st = 0;
            if (!coop_rd(parts[j] + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6 || !coop_rd(parts[j] + COOP_ACTOR_POS, out[n].pos, 12)) continue;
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
                               (!props[e].made && props[e].touched && (COOP_OBJ_KEYED | (props[e].key & ~COOP_OBJ_KEYED)) == ride_id)))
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
            if (mir_of[i][k].state == 3 && mir_of[i][k].ticks >= COPY_WARMUP && !strcmp(mir_of[i][k].name, nm) && copy_alive(slot_at(i), k) &&
                (q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]) + (q[2] - p[2]) * (q[2] - p[2]) <= m * m) return mir_of[i][k].actor;
        }
    return 0;
}
int coop_obj_ident(uint64_t a, int *owner, uint32_t *id) {
    if (!a) return 0;
    if (coop_ent_ride_name(a, id)) { *owner = COOP_RIDE_ENTITY; return 1; }   // (an entity: named by its Eid in every game)
    for (int e = 0; e < PROPS_N; e++)
        if (prop_is(e, a) && (props[e].made || props[e].touched)) {
            *owner = coop_net_id();
            *id = props[e].made ? props[e].id : COOP_OBJ_KEYED | (props[e].key & ~COOP_OBJ_KEYED);
            return 1;
        }
    Slot *cs;
    int ck;
    if (copy_of(a, &cs, &ck)) { *owner = slot_net_id(cs), *id = MIRS(cs)[ck].id; return 1; }
    for (int k = 0; k < 128; k++)
        if (key_is(k, a) && key_found[k].last) { *owner = key_found[k].from, *id = COOP_OBJ_KEYED | key_found[k].key; return 1; }
    uint32_t key = coop_actor_world_key(a);
    if (!key) return 0;
    *owner = coop_net_id(), *id = COOP_OBJ_KEYED | (key & ~COOP_OBJ_KEYED);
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
            if (mir_of[i][k].state == 3 && mir_of[i][k].id == id && copy_alive(slot_at(i), k)) return mir_of[i][k].actor;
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
        if (!props[e].made && (id & COOP_OBJ_KEYED) && (COOP_OBJ_KEYED | (props[e].key & ~COOP_OBJ_KEYED)) == id) return props[e].actor;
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
            if (MIRS(s)[k].state != 3 || !MIRS(s)[k].actor) continue;
            float q[3];
            memcpy(q, MIRS(s)[k].pos, 12);   // where it is put (an arrow's actor is kept 300 m under)
            int arrowish = strstr(MIRS(s)[k].name, "Arrow") || (MIRS(s)[k].flags & (COOP_OBJ_FUSED | COOP_OBJ_ONLINK));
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
        MIRS(cs)[ck].state = 0, MIRS(cs)[ck].actor = 0;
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
