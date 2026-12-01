// Co-op horses and animals: kinds of the enemy sync, and what they need besides it (docs/coop/facts/horses-animals.md).
//
// A horse or a land animal is an entry of the enemy sync's table like an enemy (coop_enemy.c kind_of takes the names
// coop_mount_kind gives), so its identity, owner, copy switch, pose, animation commands, life and death are that
// sync's. This file adds:
// - the gait values (spec 7): the floats of the animation sequence's blackboard that choose the clip inside a command
//   (a turn, a slope, the gear), which the AI writes each frame and a copy's AI does not;
// - a horse's tack (spec 4.5): what its equipment slots 0xf, 0x10 and 0x11 hold (mane, reins, saddle);
// - riding (spec 4.6, 5, 6): who sits on a horse, where, and what an enemy rides; a ridden horse is run by the game
//   whose actor sits on it, a remote rider's stand-in is put on this game's copy of the horse, a copy rider is seated
//   on it by the game's own ride call;
// - wild herds (spec 4.3): one game makes a tag's herd.
// These travel in MOUNT (type 70, unreliable, the latest per entry), sent with the entry's STATE, so an enemy's state
// does not grow.
#include <math.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

void coop_lock_wait(PlatMutex *m);   // coop_spawn.c

#define SEC 1000000000ull
#define GAIT_N 12   // (KIND_HORSE and KIND_ANIMAL: coop_enemy.h)
#define FN_RIDE 0x502e60    // (rider component, mount link, type, seat): seat a rider (research R20, H3)
#define FN_GET_OFF 0xc448c8 // (rider component, flag, flags*): take a rider off
#define FN_TACK 0xc48ac0    // (equipment user, slot, &name, dye, 0, 1): what a horse's tack node calls (H2 section 4)
#define FN_HERD 0xd7ff68    // ExecuteWildHorseCreate's update: makes a tag's whole herd in one call (H2 section 3.2)
#define TACK_SLOT0 0xf      // mane 0xf, reins 0x10, saddle 0x11

uint64_t coop_player_standin(int net_id);   // coop_players.c


// ---- Kinds (spec 2; research H1: the actors with a brain and a life) -----------------------------------------------------
// Horses: every GameRomHorse but the tack (37 actors: Epona, the Lord of the Mountain, the giant, skeleton, golden and
// patterned horses, the ridable donkey). Animals by full name: a variant of a name without a brain (a rupee rabbit made
// by a cave boss, a sand seal that does not move) is not taken. Left out: fish, insects, birds, swarms, the scenery
// horses and event donkeys (Animal_Horse_*, Animal_Donkey_*: no brain, no life).
static const char *const animals[] = {
    "Animal_Bear_A", "Animal_Bear_B", "Animal_Boar_A", "Animal_Boar_B", "Animal_Bull_A", "Animal_Cassowary_A", "Animal_SkyCassowary_A",
    "Animal_Cow_A", "Animal_Deer_A", "Animal_Doe_A", "Animal_Elk_A", "Animal_Dog_A", "Animal_Dog_B", "Animal_Dog_C", "Animal_Fox_A",
    "Animal_Fox_B", "Animal_Goat_A", "Animal_WildGoat_A", "Animal_Sheep_A", "Animal_Kokko_A", "Animal_Kokko_B", "Animal_Kokko_B2",
    "Animal_Kokko_C", "Animal_Kokko_C2", "Animal_Kokko_D", "Animal_Kokko_E", "Animal_Kokko_E2", "Animal_Kokko_E3", "Animal_Kokko_E4",
    "Animal_Pao_A", "Animal_RupeeRabbit_A", "Animal_Squirrel_A", "Animal_Sunazarashi_A", "Animal_Sunazarashi_B", "Animal_Sunazarashi_C",
    "Animal_SunazarashiSP_A", "Animal_SunazarashiSP_C", "Animal_Wolf_A", "Animal_Wolf_B", "Animal_Wolf_C",
};
// The riding of an enemy with a seat (a Lynel): the Link's seat
// claim main+0x502e60 is the horse's (research enemy/gaps/R42: RidableType 3 is in the Player's mask 0x101b, the same
// call as a horse's, type 1, seat 0) [read], so the horse's rules carry it: this game takes the enemy its Link sits on
// (coop_mount_claim, own_pass), keeps it while ridden (coop_mount_keep), states the rider and its place in the enemy's
// frame (MOUNT), and the other game puts the rider's stand-in there (coop_mount_place) and refuses its own seat claim
// on it (the ride hook). The Lynel's rodeo and struggle are its brain's, run in the rider's game, and its clips reach
// the other game by STATE. The gaits, the tack and the herds stay the horses'.
static int ride_on(void) { return 1; }
// The enemies that eat a Link into their seat ride the same rules: a Link eaten is
// seated by its own Player AI's Eaten decision (main+0x2785b7c) through the same seat claim, main+0x502e60(its Rider, a
// link to the eater, kind 1, seat 0) [read: research R75, coop_enemy_swarm.c gate D], into the eater's Ridable seat:
// "Predation" for the Like Likes (bone Attach) and "PredationMogurudo" for the Froxes (bone Link_Root, 4 m off), the only
// Enemy packs with such a seat besides the rides (every Enemy pack's RidableParam, 2026-11-23). So the owner states
// its Link in the eater's seat with its place in the seat bone's frame (MOUNT, seat_rel), and the other game puts that
// player's stand-in there on its copy of the eater each frame (RIDE_SEAT), not outside the copy's mouth where its
// player's own actor place is (the tester's play of 2026-11-22: a Frox's eaten Link in window 2). The eater is kept in
// the game whose Link it holds (coop_mount_keep). [guess: that the eaten Link's ModelBind binds it to the seat's saddle
// bone as a Lynel's rider's does; the mount line gives the bone. Not covered: a stand-in eaten by the other game's
// eater, which needs the stand-in seated as the Gloom hand's hold seats it]
static int eater_enemy(const char *nm) { return nm && (!strncmp(nm, "Enemy_LikeLike_", 15) || !strncmp(nm, "Enemy_Mogurudo_Junior", 21) || !strncmp(nm, "Enemy_Mogurudo_Middle", 21) || !strncmp(nm, "Enemy_Mogurudo_Senior", 21)); }
static int seatable_enemy(const char *nm) { return nm && ((!strncmp(nm, "Enemy_Lynel", 11)) || (eater_enemy(nm))); }
static int is_horse(const char *nm) {
    return !strncmp(nm, "GameRomHorse", 12) && strncmp(nm + 12, "Saddle", 6) && strncmp(nm + 12, "Reins", 5);
}
// Birds and fish, as one animal each in every game (PLAN.md "Animals: one world", design item 1; the lead's queue of
// 2026-11-25: herons, little birds, fish), inside
// the animals' budget. Every actor of the
// classes that are made one by one, placed or area-made (research horses/H1-data H1_origin_per_actor.tsv, by family):
// the area-made ones then go under the one roll (coop_enemy_fx.c roll_kind takes what the spawn sync announces), so one
// game rolls them. Since 2026-11-25 (the lead's word: all animals synced) also the insects, taken into the enemy table
// only within AN_INSECT_M of a Link (coop_enemy.c, the cell's admission; 1,973 are placed, research animals/B Q6, more
// than its EN_N entries hold where they gather), and the bird swarms (Animal_*_Swarm: one actor of up to 100 members,
// which coop_enemy_flock.c carries, design 5; their cadavers are the swarm's holder children, keyed by the relation as a
// Keese swarm's are, coop_enemy_rel.c). Left out: Animal_Insect_EP, an effect with no body or AI. The birds', fish's and
// insects' bodies are character controllers moved only by AI nodes, so the copy switch and put hold them [read:
// research animals/B Q1].
static const char *const small_animals[] = {
    "Animal_LittleBird_A", "Animal_LittleBird_B", "Animal_LittleBird_C", "Animal_LittleBird_D", "Animal_LittleBird_E", "Animal_LittleBird_F",
    "Animal_LittleBird_G", "Animal_Heron_A", "Animal_Heron_B", "Animal_Crow_A", "Animal_Gull_A", "Animal_Hawk_A", "Animal_Pigeon_A",
    "Animal_Pigeon_B", "Animal_Fish_A", "Animal_Fish_AA", "Animal_Fish_AC", "Animal_Fish_B", "Animal_Fish_C", "Animal_Fish_D",
    "Animal_Fish_E", "Animal_Fish_F", "Animal_Fish_G", "Animal_Fish_H", "Animal_Fish_I", "Animal_Fish_J", "Animal_Fish_L",
    "Animal_Fish_M", "Animal_Fish_X", "Animal_Fish_Z",
    "Animal_Crow_Swarm", "Animal_Gull_Swarm", "Animal_Pigeon_Swarm", "Animal_Pigeon_B_Swarm",
    // (the insects: every one made one by one, research horses/H1-data H1_origin_per_actor.tsv, family insect)
    "Animal_Insect_A", "Animal_Insect_AA", "Animal_Insect_AB", "Animal_Insect_AG", "Animal_Insect_AH", "Animal_Insect_AI", "Animal_Insect_B",
    "Animal_Insect_C", "Animal_Insect_E", "Animal_Insect_F", "Animal_Insect_G", "Animal_Insect_H", "Animal_Insect_I", "Animal_Insect_K",
    "Animal_Insect_M", "Animal_Insect_N", "Animal_Insect_NA", "Animal_Insect_O", "Animal_Insect_P", "Animal_Insect_Q", "Animal_Insect_R",
    "Animal_Insect_S", "Animal_Insect_T", "Animal_Insect_X", "Animal_Insect_Z",
};
int coop_mount_kind(const char *nm) {
    if (!nm) return 0;
    if (is_horse(nm)) return KIND_HORSE;
    if (strncmp(nm, "Animal_", 7)) return 0;
    for (size_t i = 0; i < sizeof animals / sizeof *animals; i++)
        if (!strcmp(nm, animals[i])) return KIND_ANIMAL;
    for (size_t i = 0; i < sizeof small_animals / sizeof *small_animals; i++)
            if (!strcmp(nm, small_animals[i])) return KIND_SMALL;
    return 0;
}
static int kind_is_mount(int k) { return k == KIND_HORSE || k == KIND_ANIMAL; }
int coop_mount_msg_bytes(void);

// ---- The gait values (spec 7) -------------------------------------------------------------------------------------------
// The animation sequence's blackboard (ASBB) is [G+0x40], G the animation player (coop_enemy_copy.c anim_bb). Its
// floats are read by the getter by name vt+0x170 (the value in s0) and set by the setter by name vt+0xa8 (the value in
// s0), the calls coop_enemy_copy.c gear_of, gear_write and ak_write make on enemies in every run since 2026-11-20.
// RequestGear is an int and StickX the turn: the enemy sync's quadruped gear (coop_enemy_copy.c gear_of, gear_write,
// gear_family) states and writes both for horses and animals, with the Quadruped component's gear fields, so they
// are not here. Variation, a horse's, is a string set from its own HorseParam: the same actor name, the same value
// [inferred]. The floats each ASB has [read: research animals/scratch-E/asb_types.txt, the ASB blackboards by type, and
// asref_all.py, each actor's ASB]: a getter or setter asked for a key the table lacks was never tried, so each name gets
// only its own ASB's keys. Distance (wolves, bears) is the AI's distance to its target, which steers the clip; the
// sand seals' PlayerDistance is each game's own Link's and is left out.
// A horse's also its StickValue and StickY, which its ASB's blenders read, and its bools as one bitmask ("!bools"):
// the horse ASBs' bool selectors (node type 21) read Ridden, CanEatGrass, FullFamiliarity, LandPosHigh and IsSprain
// [read: research enemy/gaps/R50-data asb_bb.py on Horse_Link and GameRomHorse00L]. A copy held its own: a Bokoblin's
// horse's copy, Ridden false, dropped its owner's Move_Ridden at once and played nothing for 32 s while its owner
// carried the Bokoblin (build/survey-animals-r4-Animals_Horse). Read by the bool getter by name (vt+0x178) and set by
// the bool setter (vt+0xb0, w2 the value), as coop_enemy_copy.c ak_write does.
static const char *const gait_horse[] = {"DirectionAngle", "UserSpeed", "GroundNormal", "StickAngle", "GroundNormalSide", "ForwardBent", "PullAnmRate",
                                         "StickValue", "StickY", "!bools"};
static const char *const horse_bools[] = {"Ridden", "CanEatGrass", "FullFamiliarity", "LandPosHigh", "IsSprain"};
#define HORSE_BOOLS_N ((int)(sizeof horse_bools / sizeof *horse_bools))
static const char *const gait_predator[] = {"DirectionAngle", "GroundNormal", "Distance"};   // Wolf_A, Bear_A ASBs
static const char *const gait_fox[] = {"DirectionAngle", "GroundNormal", "GroundNormalSide"};
static const char *const gait_seal[] = {"DirectionAngle", "UserSpeed", "GroundNormal"};    // Sunazarashi (A, C, SP_A)
static const char *const gait_seal_b[] = {"DirectionAngle", "UserSpeed"};                   // Sunazarashi_B, SunazarashiSP_C
static const char *const gait_small[] = {"DirectionAngle"};                                 // Kokko_A, Squirrel_A, RupeeRabbit_A
static const char *const gait_plain[] = {"DirectionAngle", "GroundNormal"};                 // deer, doe, elk, boar, bull, cow, sheep, goats, cassowaries, dogs, Pao
#define GN(a) (*n = (int)(sizeof a / sizeof *a), a)
static const char *const *gait_names(int kind, const char *nm, int *n) {
    *n = 0;
    if (kind == KIND_HORSE) return GN(gait_horse);
    if (kind != KIND_ANIMAL || !nm) return NULL;
    if (!strncmp(nm, "Animal_Wolf_", 12) || !strncmp(nm, "Animal_Bear_", 12)) return GN(gait_predator);
    if (!strncmp(nm, "Animal_Fox_", 11)) return GN(gait_fox);
    if (!strcmp(nm, "Animal_Sunazarashi_B") || !strcmp(nm, "Animal_SunazarashiSP_C")) return GN(gait_seal_b);
    if (!strncmp(nm, "Animal_Sunazarashi", 18)) return GN(gait_seal);
    if (!strncmp(nm, "Animal_Kokko_", 13) || !strcmp(nm, "Animal_Squirrel_A") || !strcmp(nm, "Animal_RupeeRabbit_A")) return GN(gait_small);
    // (the plain list only for the ASBs it was read for; an animal not named here gets no gait: what the blackboard's getter
    // and setter by name do with a key its ASB lacks is not read, the lead's review of 2026-11-23)
    static const char *const plain[] = {"Animal_Deer_", "Animal_Doe_", "Animal_Elk_", "Animal_Boar_", "Animal_Bull_", "Animal_Cow_", "Animal_Sheep_",
                                        "Animal_Goat_", "Animal_WildGoat_", "Animal_Cassowary_", "Animal_SkyCassowary_", "Animal_Dog_", "Animal_Pao_"};
    for (size_t k = 0; k < sizeof plain / sizeof *plain; k++) if (!strncmp(nm, plain[k], strlen(plain[k]))) return GN(gait_plain);
    return NULL;
}
#undef GN
static uint64_t asbb_of(uint64_t actor) {
    uint64_t g = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(en_comps(actor) + 0x40) + 0x18) + 0x18);
    return g ? coop_rd_ptr(g + 0x40) : 0;
}
// A guest call with a float in s0 and the float result read from s0 (the vector registers are put back).
static uint64_t call_fv(Cpu *c, uint64_t fn, uint64_t a0, uint64_t a1, float s0_in, float *s0_out) {
    __uint128_t v0 = c->v[0];
    uint32_t bits;
    memcpy(&bits, &s0_in, 4);
    c->v[0] = bits;
    uint64_t r = coop_guest_call(c, fn, a0, a1, 0, 0);
    if (s0_out) { uint32_t o = (uint32_t)c->v[0]; memcpy(s0_out, &o, 4); }
    c->v[0] = v0;
    return r;
}
// An actor's gait floats as its ASBB holds them now (n of its names; 0: no ASBB). Phase 0 or the actor's own thread.
int coop_mount_gait_read(Cpu *c, uint64_t actor, const char *nm, float out[GAIT_N]) {
    int n = 0;
    const char *const *names = gait_names(coop_mount_kind(nm), nm, &n);
    uint64_t b = names ? asbb_of(actor) : 0, fn = b ? coop_rd_ptr(coop_rd_ptr(b) + 0x170) : 0, get_b = b ? coop_rd_ptr(coop_rd_ptr(b) + 0x178) : 0;
    if (!fn) return 0;
    for (int k = 0; k < n && k < GAIT_N; k++) {
        static __thread const char *p;
        out[k] = 0;
        if (names[k][0] == '!') {   // (the bools, as a bitmask)
            uint32_t mask = 0;
            for (int j = 0; get_b && j < HORSE_BOOLS_N; j++) {
                p = horse_bools[j];
                if ((uint8_t)coop_guest_call(c, get_b, b, (uint64_t)(uintptr_t)&p, 0, 0)) mask |= 1u << j;
            }
            out[k] = (float)mask;
            continue;
        }
        p = names[k];
        call_fv(c, fn, b, (uint64_t)(uintptr_t)&p, 0, &out[k]);
    }
    return n < GAIT_N ? n : GAIT_N;
}
// ---- Per entry and per cell ---------------------------------------------------------------------------------------------
typedef struct {
    uint64_t key; Enid id; uint32_t epoch;
    uint8_t rider, rseat, rtype, ngait;   // rider: who sits on this horse (0 no one, 1 + net id a player's Link, 0xff an enemy)
    float roff[3];                        // the rider's place in this actor's frame, or in its seat bone's when sbone is stated
    uint16_t sunit, sbone;                // the seat bone (model unit, bone) the rider's ModelBind holds; 0xffff not stated
    int16_t rq[4];                        // with sbone: the rider's turn in the seat bone's frame, x y z w over 32767
    float gait[GAIT_N];                   // the gait values, by the kind's list
    uint32_t tack[3];                     // what slots 0xf, 0x10, 0x11 hold (name hash), a horse's
    Enid ride; uint8_t ride_seat, ride_type, pad[2];   // what this actor rides (ride.a 0: nothing)
} MMount;
_Static_assert(sizeof(MMount) <= 160, "MOUNT is one small unreliable message");
int coop_mount_msg_bytes(void) { return (int)sizeof(MMount); }

// What the game that runs an entry last stated (a copy's), and what this game read of its own (an owned one's).
static MMount mt[EN_N];
static uint8_t mt_have[EN_N], mt_sent_ride[EN_N], mt_fresh[EN_N];   // (mt_fresh: an owner new to this game states its ride once, coop_mount_forget)
static _Atomic uint32_t n_forget_ride, n_fresh_sent;
static uint64_t mt_ns[EN_N];
// What a copy's pre-calc applies (phase 0 writes it under the sequence; pre-calc on the actor's thread).
typedef struct {
    _Atomic uint32_t seq;
    MMount m;
    uint64_t ride_actor;                  // this game's actor of what it rides (0 nothing or not here)
    uint8_t on;
    // pre-calc's own (the actor's thread)
    uint64_t seated_on;                   // the actor the copy rider was seated on by this file
    uint32_t ride_try_frame, tack_frame;
    uint8_t ride_tries, tack_tries[3];
} MCell;
static MCell mc[EN_MAP_N];

// ---- Names of tack (hash -> string, learned from this game's own reads; a copy's tack name must be known here) -------------
#define TN_N 64
static struct { uint32_t h; char s[40]; } tnames[TN_N];
static _Atomic int tn_n;
static uint32_t fnv(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}
static const char *tname_of(uint32_t h) {
    int n = atomic_load(&tn_n);
    for (int i = 0; i < n && i < TN_N; i++) if (tnames[i].h == h) return tnames[i].s;
    return NULL;
}
static void tname_add(uint32_t h, const char *s) {
    if (tname_of(h)) return;
    int i = atomic_load(&tn_n);
    if (i >= TN_N) return;
    tnames[i].h = h, snprintf(tnames[i].s, sizeof tnames[i].s, "%s", s);
    atomic_store(&tn_n, i + 1);
}
// Whether two tack names are one to the other player. A mane and its "_Reduction" are: the game swaps the two on a horse
// by itself, in each game apart, so the copy given the one its owner's horse wore was swapped back 0.01 to 0.04 s later,
// three times a second apart (build/pose58b, Animals_Horse_Mount, A's copy: the mane taken off and put on at 48.1, 49.1
// and 50.1). What makes the game choose is not read.
static int tack_same(uint32_t a, uint32_t b) {
    const char *x = a == b ? NULL : tname_of(a), *y = x ? tname_of(b) : NULL;
    if (!x || !y || strncmp(x, "Horse_Link_Mane", 15)) return a == b;
    size_t n = strlen(x), m = strlen(y);
    if (n > 10 && !strcmp(x + n - 10, "_Reduction")) n -= 10;
    if (m > 10 && !strcmp(y + m - 10, "_Reduction")) m -= 10;
    return n == m && !memcmp(x, y, n);
}
// Every tack name the game has, so a copy can be given what its owner's horse wears though this game's horses wear
// other tack: the saddles, reins and manes of the census (research H1).
static void tnames_seed(void) {
    static int done;
    if (done) return;
    done = 1;
    static const char *const t[] = {
        "GameRomHorseReins_00", "GameRomHorseReins_00L", "GameRomHorseReins_01", "GameRomHorseReins_02", "GameRomHorseReins_03",
        "GameRomHorseReins_04", "GameRomHorseReins_05", "GameRomHorseReins_06", "GameRomHorseSaddle_00", "GameRomHorseSaddle_00L",
        "GameRomHorseSaddle_00S", "GameRomHorseSaddle_00S_AncientAssistant", "GameRomHorseSaddle_01", "GameRomHorseSaddle_01S",
        "GameRomHorseSaddle_02", "GameRomHorseSaddle_03", "GameRomHorseSaddle_04", "GameRomHorseSaddle_05", "GameRomHorseSaddle_06",
        "GameRomHorseSaddle_07", "GameRomHorseSaddle_07_ExternalCoupler", "GameRomHorseSaddle_07_WithWagon", "Horse_Link_Mane",
        "Horse_Link_Mane_00L", "Horse_Link_Mane_01", "Horse_Link_Mane_01L", "Horse_Link_Mane_02", "Horse_Link_Mane_03", "Horse_Link_Mane_04",
        "Horse_Link_Mane_05", "Horse_Link_Mane_06", "Horse_Link_Mane_07", "Horse_Link_Mane_08", "Horse_Link_Mane_09"};
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) tname_add(fnv(t[i]), t[i]);
}

// ---- Reads of the game --------------------------------------------------------------------------------------------------
static uint64_t rider_of(uint64_t actor) { uint64_t k = en_comps(actor); return k ? coop_rd_ptr(k + 0x410) : 0; }
// What a rider component sits on: its riding word +0x38 is 1 and its mount link (+0x20: +8 the reference object,
// whose +0x40 is the actor and +0x48 its id; +0x10 the id the link holds) names a live actor (research R20).
static uint64_t mount_of_rider(uint64_t rider, uint32_t *seat, uint32_t *type) {
    int32_t on = 0;
    uint32_t id = 0, rid = 0;
    if (!rider || !coop_rd(rider + 0x38, &on, 4) || on != 1) return 0;
    uint64_t ref = coop_rd_ptr(rider + 0x28), a = ref ? coop_rd_ptr(ref + 0x40) : 0;
    if (!a || !coop_rd(rider + 0x30, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    if (seat) coop_rd(rider + 0x3c, seat, 4);
    if (type) coop_rd(rider + 0x44, type, 4);
    return a;
}
// What this game's Link sits on by its Rider (coop_players.c: a sand seal's sled), 0 nothing.
uint64_t coop_mount_link_on(void) {
    uint64_t link = coop_player_actor();
    return link ? mount_of_rider(rider_of(link), NULL, NULL) : 0;
}
// The enemy copy here whose Rider sits on actor a (coop_spawn_sync.c spawn_make: a Stal Bokoblin's copy makes and rides its
// own Stal horse here, which then takes its owner's horse's key), 0 none.
int coop_enemy_is_copy(uint64_t actor);   // coop_enemy.c
uint64_t coop_mount_copy_rider_of(uint64_t a) {
    extern uint64_t coop_world_enemies[512];
    extern int coop_world_n_enemies;
    for (int i = 0; a && i < coop_world_n_enemies && i < 512; i++) {
        uint64_t r = coop_world_enemies[i];
        if (r && r != a && mount_of_rider(rider_of(r), NULL, NULL) == a && coop_enemy_is_copy(r)) return r;
    }
    return 0;
}
static void to_frame(const float pose[7], const float p[3], float out[3]) {   // p in the frame of an actor at pose: R^T (p - pos)
    float r[9], d[3] = {p[0] - pose[0], p[1] - pose[1], p[2] - pose[2]};
    en_rot_of_quat(pose + 3, r);
    for (int i = 0; i < 3; i++) out[i] = r[0 * 3 + i] * d[0] + r[1 * 3 + i] * d[1] + r[2 * 3 + i] * d[2];
}
static void from_frame(const float pos[3], const float q[4], const float off[3], float out[3]) {
    float r[9];
    en_rot_of_quat(q, r);
    for (int i = 0; i < 3; i++) out[i] = pos[i] + r[i * 3 + 0] * off[0] + r[i * 3 + 1] * off[1] + r[i * 3 + 2] * off[2];
}

// ---- Phase 0: who sits on what (spec 4.6) -------------------------------------------------------------------------------
// This game's Link and every enemy this game runs, each with what it rides; read once a phase 0 under en_lock.
#define SEAT_N 32
static struct { uint64_t mount, rider_actor; uint8_t who; uint32_t seat, type; } seats[SEAT_N];   // who: 1 + net id, or 0xff
static int nseats;
static uint64_t my_mount;            // this Link's horse (0 none)
// One rider, one owner (the hand play of 2026-11-29, a Lynel both Links mounted in one frame: 808 changes of owner in
// 12.5 s, one a frame in each game). Every change of owner forgot who the old owner stated on the mount
// (coop_mount_forget), so the next frame nothing stood against the other game's "this game's actor sits on it", and the
// ride hook let a second Link sit. Now the mount's owner settles it, in one exchange:
// - the last rider stated outlives a change of owner by RIDER_KEEP_NS, until the new owner states its own (rk);
// - a game that lost the mount, or whose owner is new and has not stated a rider yet, waits for that statement before it
//   claims, and claims one entry at most every CLAIM_NS;
// - a Link that was seated while its game ran the mount (or whose game has run it 1 s since) is the rider: a claim that
//   crossed its seat is taken back, once a sitting. The other game then hears the rider stated, claims nothing more, and
//   puts its own Link off (coop_mount_scan). So the order of the claims at the owner decides, the same in every game,
//   with no clock compared; two claims at one epoch go to one game by en_apply_owner's rule, and the loser is put off.
#define RIDER_KEEP_NS (2 * SEC)
#define CLAIM_NS (2 * SEC)
static struct { Enid id; uint64_t ns; uint8_t who; } rk[EN_N];   // the rider last stated on an entry before its owner changed
static struct { int i; Enid id; uint64_t actor, ns; uint8_t est, back, used; int asks; uint64_t verb_ns, ask_ns; } sit = {.i = -1};   // this Link's sitting: est, it is the rider; back, a take-back owed; used, made
static uint64_t claim_ns[EN_N];
static uint64_t off_due_ns;          // since when this Link sits on a horse another game runs and states another rider on
static int off_ask;                  // phase 0 puts this Link off its horse (spec 4.6, two mounts at once)
static int16_t en_of_actor(uint64_t a) {
    EnCell *m = a ? en_cell_of(a) : NULL;
    return m ? atomic_load(&m->en) : (int16_t)-1;
}
void coop_mount_scan(void) {   // coop_enemy.c own_pass, under en_lock
    if (!ride_on()) return;
    uint64_t me = coop_ctr_me(), link = coop_player_actor(), now = en_now();
    nseats = 0, my_mount = 0;
    uint32_t seat = 0, type = 0;
    uint64_t lm = link ? mount_of_rider(rider_of(link), &seat, &type) : 0;
    if (lm) {
        my_mount = lm;
        seats[nseats].mount = lm, seats[nseats].rider_actor = link, seats[nseats].who = (uint8_t)(1 + coop_net_id()), seats[nseats].seat = seat, seats[nseats].type = type, nseats++;
    }
    // (and what that mount sits on itself: a sand seal's sled is towed as the seal's rider, and this Link sits on the sled
    // [read: Obj_Sunazarashi_Sled has a Rider and a seat]. No entry is the sled, so a seal that towed this Link was anyone's to
    // take, and went to the other game at each menu, as a horse does not. Stated as any other rider, not as this Link: the
    // Link is shown on the sled (coop_players.c ride_carry))
    uint64_t lm2 = lm ? mount_of_rider(rider_of(lm), &seat, &type) : 0;
    if (lm2 && lm2 != lm && nseats < SEAT_N)
        seats[nseats].mount = lm2, seats[nseats].rider_actor = lm, seats[nseats].who = 0xff, seats[nseats].seat = seat, seats[nseats].type = type, nseats++;
    for (int i = 0; i < EN_N && nseats < SEAT_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner != me || e->cell < 0 || e->life != EN_LIVE) continue;
        uint64_t mm = mount_of_rider(rider_of(e->actor), &seat, &type);
        if (mm) seats[nseats].mount = mm, seats[nseats].rider_actor = e->actor, seats[nseats].who = 0xff, seats[nseats].seat = seat, seats[nseats].type = type, nseats++;
    }
    int16_t hi = en_of_actor(lm);
    if (hi >= 0 && !en_tab[hi].used) hi = -1;
    if (hi != sit.i || lm != sit.actor || (hi >= 0 && !enid_eq(en_tab[hi].id, sit.id))) {   // (a sitting begins, or ends: hi -1)
        memset(&sit, 0, sizeof sit);
        sit.i = hi, sit.actor = lm, sit.ns = now;
        if (hi >= 0) sit.id = en_tab[hi].id, sit.est = en_tab[hi].owner == me;
    } else if (hi >= 0 && en_tab[hi].owner == me && now - en_tab[hi].owner_ns >= SEC) sit.est = 1;
    // This Link sits on a horse another game runs whose state names another rider: two mounts crossed and the other
    // game's claim won (spec 4.6). Half a second for the claims to settle, then this Link is put off.
    int lost = hi >= 0 && en_tab[hi].used && en_tab[hi].owner != me && mt_have[hi] && mt[hi].rider && mt[hi].rider != 1 + coop_net_id();
    if (!lost) off_due_ns = 0;
    else if (!off_due_ns) off_due_ns = now;
    else if (now - off_due_ns > SEC / 2) off_ask = 1, off_due_ns = now + 2 * SEC;   // (asked again 2.5 s later if still so)
}
// The rider's seat in its mount's seat bone (the Lynel's report, 2026-11-22; research animals/D-rider-attach): the
// game seats a rider by its ModelBind ([comps+0x18]: the seat bone's model unit +0x38 and bone +0x3a, its local matrix
// +0x40), writing the rider actor's matrix as that bone's world matrix times the local one (main+0x25cf88 and
// main+0x2af936c, every frame), so the rider follows the mount's drawn bone through every buck. Stated as the rider's
// matrix in the bone's frame, the other game puts the rider's stand-in on its own copy's bone (coop_mount_seat), with
// no lag of the mount's pose and whatever the bind type or the saddle offset.
// The rider on its mount's seat bone (coop_mount_seat, seat_rel). MOUNT carries the
// seat fields.
static void orthonorm(float m[12]) {   // (the rotation rows made orthonormal: a bone's final may carry scale)
    float *a = m, *b = m + 4, *c = m + 8, n;
    n = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); if (n < 1e-6f) return; for (int k = 0; k < 3; k++) a[k] /= n;
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; for (int k = 0; k < 3; k++) b[k] -= d * a[k];
    n = sqrtf(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]); if (n < 1e-6f) return; for (int k = 0; k < 3; k++) b[k] /= n;
    c[0] = a[1] * b[2] - a[2] * b[1], c[1] = a[2] * b[0] - a[0] * b[2], c[2] = a[0] * b[1] - a[1] * b[0];
}
static void mat_quat(const float R[9], float q[4]) {   // (rows)
    float t = R[0] + R[4] + R[8];
    if (t > 0) { float s = sqrtf(t + 1) * 2; q[3] = s / 4, q[0] = (R[7] - R[5]) / s, q[1] = (R[2] - R[6]) / s, q[2] = (R[3] - R[1]) / s; }
    else if (R[0] > R[4] && R[0] > R[8]) { float s = sqrtf(1 + R[0] - R[4] - R[8]) * 2; q[3] = (R[7] - R[5]) / s, q[0] = s / 4, q[1] = (R[1] + R[3]) / s, q[2] = (R[2] + R[6]) / s; }
    else if (R[4] > R[8]) { float s = sqrtf(1 + R[4] - R[0] - R[8]) * 2; q[3] = (R[2] - R[6]) / s, q[0] = (R[1] + R[3]) / s, q[1] = s / 4, q[2] = (R[5] + R[7]) / s; }
    else { float s = sqrtf(1 + R[8] - R[0] - R[4]) * 2; q[3] = (R[3] - R[1]) / s, q[0] = (R[2] + R[6]) / s, q[1] = (R[5] + R[7]) / s, q[2] = s / 4; }
}
static void quat_mat3(const float q[4], float R[9]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    R[0] = 1 - 2 * (y * y + z * z), R[1] = 2 * (x * y - z * w), R[2] = 2 * (x * z + y * w);
    R[3] = 2 * (x * y + z * w), R[4] = 1 - 2 * (x * x + z * z), R[5] = 2 * (y * z - x * w);
    R[6] = 2 * (x * z - y * w), R[7] = 2 * (y * z + x * w), R[8] = 1 - 2 * (x * x + y * y);
}
// The owner: this game's rider actor's matrix in its seat bone's frame. 0: no seat bone (the place in the mount's
// frame is stated instead).
static int seat_rel(uint64_t rider_actor, uint64_t mount, uint16_t *unit, uint16_t *bone, float rel_t[3], int16_t rq[4]) {
    int coop_enemy_bone_matrix(uint64_t a, int unit_ix, int bone, float out[12]);   // coop_enemy_pose.c
    uint64_t mb = coop_rd_ptr(en_comps(rider_actor) + 0x18);
    uint16_t u = 0xffff, b = 0xffff;
    float F[12], p[3], R[9];
    if (!mb || !coop_rd(mb + 0x38, &u, 2) || !coop_rd(mb + 0x3a, &b, 2) || u == 0xffff || b == 0xffff) return 0;
    if (!coop_enemy_bone_matrix(mount, u, b, F) || !coop_rd(rider_actor + COOP_ACTOR_POS, p, 12) || !coop_rd(rider_actor + COOP_ACTOR_ROT, R, 36)) return 0;
    orthonorm(F);
    float d[3] = {p[0] - F[3], p[1] - F[7], p[2] - F[11]}, Rr[9];
    for (int r = 0; r < 3; r++) rel_t[r] = F[0 * 4 + r] * d[0] + F[1 * 4 + r] * d[1] + F[2 * 4 + r] * d[2];   // F^T d
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) Rr[r * 3 + k] = F[0 * 4 + r] * R[0 * 3 + k] + F[1 * 4 + r] * R[1 * 3 + k] + F[2 * 4 + r] * R[2 * 3 + k];   // F^T R
    float q[4];
    mat_quat(Rr, q);
    for (int k = 0; k < 4; k++) if (!isfinite(q[k])) return 0;   // (a bone matrix that did not normalise: no seat bone, the place in the mount's frame instead)
    for (int k = 0; k < 4; k++) { float v = q[k] > 1 ? 1 : q[k] < -1 ? -1 : q[k]; rq[k] = (int16_t)lrintf(v * 32767.f); }
    if (!rq[0] && !rq[1] && !rq[2] && !rq[3]) return 0;   // (never a unit quaternion's; coop_mount_take refuses it, so not stated)
    *unit = u, *bone = b;
    return 1;
}
// Who of this game sits on that actor: 1 + net id this Link, 0xff an enemy this game runs, 0 no one.
static uint8_t sitter_of(uint64_t actor, float roff[3], const float pose[7]) {
    for (int k = 0; k < nseats; k++) {
        if (seats[k].mount != actor) continue;
        float p[3];
        if (roff && pose && coop_rd(seats[k].rider_actor + COOP_ACTOR_POS, p, 12)) to_frame(pose, p, roff);
        return seats[k].who;
    }
    return 0;
}
// An entry this game runs that one of this game's actors sits on: not offered to a nearer player (spec 4.6).
int coop_mount_keep(const En *e) {
    if (!ride_on() || e->cell < 0) return 0;
    return sitter_of(e->actor, NULL, NULL) != 0;
}
// A horse or an animal a player's Link sits on, as MOUNT states it: in the game that runs it, this game's own statement
// (coop_mount_owner); in a copy's game, its owner's (coop_mount_take). Its pose is then always streamed
// (coop_enemy_pose.c pose_stream_molduga): a copy draws its own sample of its owner's clip, and a ridden horse's copy held
// its body still through Move_Normal at gear 3 and Move_Ridden, bones 5 and 40 at one height to the millimetre for 16 s
// while its owner's rose and fell 0.2 to 0.3 m, so the other player's stand-in on its seat bone sat still on a horse
// that did not gallop: p95 0.37 m off its Link on the mount (build/survey-horse-mount, the hand-over row, 2026-11-25).
// The pose stream sends the owner's drawn pose, as the Molduga's.
int coop_mount_has_rider(int i);
int coop_mount_player_ridden(int i) {
    return coop_mount_has_rider(i);
}
// A horse or an animal with a player's Link on it, as MOUNT's rider states it in either game, whatever the pose
// settings: coop_enemy_physfx.c carries its own effects then (its rein, spurs, voices and footsteps).
int coop_mount_has_rider(int i) {
    if (i < 0 || i >= EN_N || !ride_on() || !mt_have[i]) return 0;
    uint8_t r = mt[i].rider;
    return r >= 1 && r != 0xff && kind_is_mount(en_tab[i].kind);
}
// A horse or an animal one of this game's enemies rides, as this game's MOUNT states it (rider 0xff): coop_animal.c
// states it at least every third frame, as the enemy sync states its rider.
int coop_mount_enemy_rider(int i) {
    if (i < 0 || i >= EN_N || !ride_on() || !mt_have[i]) return 0;
    return mt[i].rider == 0xff && kind_is_mount(en_tab[i].kind);
}
// An entry another game runs whose last state names a rider: not taken because its owner is paused (spec 4.6: the
// rider is in a menu, still sitting on it).
int coop_mount_ridden(const En *e) {
    int i = (int)(e - en_tab);
    return ride_on() && mt_have[i] && mt[i].rider != 0;
}
// An entry another game runs that one of this game's actors sits on: this game claims it (spec 4.6), unless its owner
// states a rider of its own (the ride hook refused that seat; one taken anyway is put off by coop_mount_scan).
int coop_mount_other_rider(const En *e);
int coop_mount_claim(const En *e) {
    if (!ride_on() || e->cell < 0) return 0;
    // (a Gloom hand this game's Link sits on is its owner's hold, the Link put there by that owner's word: gate D of
    // PLAN.md "The Gloom Hands", coop_enemy_swarm.c. Its owner keeps it)
    { int coop_swarm_held_on(void); if (coop_swarm_held_on() && !strncmp(e->name, "MiasmaTentacle", 14)) return 0; }
    int i = (int)(e - en_tab);
    uint8_t who = sitter_of(e->actor, NULL, NULL);
    if (!who) return 0;
    uint64_t now = en_now();
    if (who == 1 + coop_net_id() && sit.i == i && sit.back) {   // (this Link is the rider: the claim that crossed it taken back, once)
        sit.back = 0, sit.used = 1, claim_ns[i] = now;
        rt_log("coop: mount: %s %016llx: another game claimed it under this game's rider: taken back, once", e->name, (unsigned long long)e->id.a);
        return 1;
    }
    if (coop_mount_other_rider(e)) return 0;
    if (!mt_have[i] && now - e->owner_ns < SEC) return 0;   // (its owner is new: its first statement of the rider is waited for)
    if (claim_ns[i] && now - claim_ns[i] < CLAIM_NS) return 0;
    claim_ns[i] = now;
    return 1;
}
// Another player's Link sits on that entry, another game's: 1 + its net id, as its owner states it now or, until a new
// owner has stated its rider, as it was last stated (rk); 0 none known. No touch or platform rule takes such an entry
// (coop_enemy.c own_pass): the Lynel above changed owner 18 more times because this game's Link touched it.
int coop_mount_other_rider(const En *e) {
    int i = (int)(e - en_tab);
    if (!ride_on()) return 0;
    uint8_t me1 = (uint8_t)(1 + coop_net_id());
    if (mt_have[i]) return mt[i].rider && mt[i].rider != 0xff && mt[i].rider != me1 ? mt[i].rider : 0;
    if (!rk[i].ns || !enid_eq(rk[i].id, e->id) || en_now() - rk[i].ns >= RIDER_KEEP_NS || rk[i].who == me1) return 0;
    int ps = coop_sess_peer(rk[i].who - 1);   // (its game gone or in a load: its Link is off)
    return ps != COOP_SESS_LOADING && ps != COOP_SESS_GONE ? rk[i].who : 0;
}
// (coop_enemy.c en_apply_owner, before the owner is set and before coop_mount_forget)
void coop_mount_owner_changes(const En *e, uint64_t owner) {
    int i = (int)(e - en_tab);
    if (!ride_on()) return;
    if (mt_have[i]) {
        if (mt[i].rider && mt[i].rider != 0xff) rk[i].id = e->id, rk[i].who = mt[i].rider, rk[i].ns = en_now();
        else rk[i].ns = 0;
    }
    uint64_t me = coop_ctr_me();
    if (e->owner == me && owner != me && sit.i == i && enid_eq(sit.id, e->id) && sit.est && !sit.used) sit.back = 1;
}

// ---- A player's own horse (research: side-session notes horse-overrides-whistle.md, 2026-11-25) ---------------------------
// The owned-horse manager makes a player's horse by name with instance values from the save (main+0x981330,
// main+0x981ac8, main+0x1fbdb90, main+0x1fbeb60, main+0xd20394: Horse_OverwriteFamiliarity, Life_InitMaxLife,
// OverwriteColorType, OverwriteFootType, UidHash). The horse component's init (main+0xc2a2cc) takes the coat and the feet
// from those, and with none (-1, a horse made by name) draws them from the global random generator (coat 0..30 or
// 0..40, feet 0..2) [read]. So a copy made by name showed another coat and other feet. The live values: the horse
// component H = [comps+0x2d0] (its actor at H+0x18), coat s32 H+0x20, feet s32 H+0x24 [read: written by the init; H's
// place inferred from three readers]. The spawn sync sends them with the horse (coop_spawn_sync.c spawn_send) and makes
// the copy with them (spawn_make).
#define HORSE_COAT_MAX 40   // the coat the init draws: (r * 31) >> 32 or (r * 41) >> 32, 0..40 [read: main+0xc2a2cc]
#define HORSE_FEET_MAX 2    // the feet: (r * 3) >> 32, 0..2 [read: main+0xc2a2cc]
int coop_horse_look(uint64_t a, int *coat, int *feet) {
    uint64_t h = a ? coop_rd_ptr(en_comps(a) + 0x2d0) : 0;
    int32_t c = -1, f = -1;
    if (!h || coop_rd_ptr(h + 0x18) != a || !coop_rd(h + 0x20, &c, 4) || !coop_rd(h + 0x24, &f, 4)) return 0;
    if (c < 0 || c > HORSE_COAT_MAX || f < 0 || f > HORSE_FEET_MAX) return 0;   // (the init's own ranges: coop_spawn_sync.c horse_create)
    *coat = c, *feet = f;
    return 1;
}
// Its UidHash: the blackboard's u64 section (bb+0x5d0: count +0, values +8, a hash table +0x30 of {u32 hash, s32 index}
// of size +0x3c), key murmur3_32("UidHash") = 0xc1f63e8c [read: the section's place, the notes above; the hash computed
// as Horse_IsRide's 0x9f7690f3 is]. Not 0: a player's own horse, made in this game from its save; a copy made by name
// has none.
static uint64_t horse_uid(uint64_t a) {
    uint64_t t = a ? coop_rd_ptr(a + 0x228) : 0, c0 = t ? coop_rd_ptr(t) : 0, bb = c0 ? coop_rd_ptr(c0 + 0x10) : 0;
    uint64_t tab = bb ? coop_rd_ptr(bb + 0x5d0 + 0x30) : 0, vals = bb ? coop_rd_ptr(bb + 0x5d0 + 8) : 0;
    int32_t size = 0, count = 0;
    if (!tab || !vals || !coop_rd(bb + 0x5d0 + 0x3c, &size, 4) || !coop_rd(bb + 0x5d0, &count, 4) || size <= 0 || size > 4096) return 0;
    uint32_t at = 0xc1f63e8cu % (uint32_t)size;
    for (int i = 0; i < size; i++, at = (at + 1) % (uint32_t)size) {
        struct { uint32_t hash; int32_t index; } e;
        if (!coop_rd(tab + 8 * (uint64_t)at, &e, 8) || !e.hash) return 0;
        if (e.hash != 0xc1f63e8cu) continue;
        uint64_t v = 0;
        if (e.index < 0 || e.index >= count || !coop_rd(vals + 8 * (uint64_t)e.index, &v, 8)) return 0;
        return v == ~0ull ? 0 : v;
    }
    return 0;
}
int coop_mount_owned_horse(uint64_t a) { return horse_uid(a) != 0; }
// The owned-horse manager's current horse (mgr+0x68): a wild horse registered at a stable keeps its actor, which the
// register stores there, and gets no UidHash of the save's [read: the side notes horse-register-coat.md: the only
// writers of UidHash are create lists]; a put-away clears or replaces it. The manager is resident 21: G =
// [[main+0x395dc70]], the resident list [G+0x1e8] (count +0x50, the table +0x58), the manager [[list+0x58]+0xa8], as the
// whistle reaches it [read: main+0x241b9bc, main+0xaebdb4; the type check it makes after is the manager's own]. Its
// horse link at +0x68: +8 the reference, whose +0x40 is the actor and +0x48 its id, +0x10 the id the link holds, as a
// rider's mount link [inferred: the same link class; the link is set by main+0x14f334(mgr+0x68, actor, 0xc)]. Before
// (b0704a548) the last horse this game's Link rode counted, a wild or borrowed one too (the lead's review).
static uint64_t mgr_horse(void) {
    uint64_t g = coop_rd_ptr(coop_rd_ptr(MOD_MAIN_BASE + 0x395dc70)), list = g ? coop_rd_ptr(g + 0x1e8) : 0, tab = list ? coop_rd_ptr(list + 0x58) : 0;
    int32_t n = 0;
    if (!tab || !coop_rd(list + 0x50, &n, 4) || n <= 21) return 0;
    uint64_t mgr = coop_rd_ptr(tab + 0xa8), ref = mgr ? coop_rd_ptr(mgr + 0x68 + 8) : 0, a = ref ? coop_rd_ptr(ref + 0x40) : 0;
    uint32_t id = 0, rid = 0;
    if (!a || !coop_rd(mgr + 0x68 + 0x10, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    return a;
}
static int horse_own(const En *e) { return horse_uid(e->actor) != 0 || (e->actor && e->actor == mgr_horse()); }
// The whistle reaches only the whistler's own horse, as a message from the owned-horse manager to that horse, and only
// its own AI's node (SelectorHorseNotRidden, main+0xcc4004 and its calc main+0xcbd0c4) brings it to the player [read:
// main+0x241b870 -> main+0x241b9bc -> main+0x1fc04c0 (500 m) -> message 0x4e950000]. A copy's AI does not run, so a
// player's horse run by the other game did not come to its whistle. So a player's own horse is its game's: the game that
// runs it does not offer it by distance or blow (coop_enemy.c handover), and a game whose copy is its player's own horse
// (UidHash here) takes it back from another that runs it while no one rides it (own_pass, below) for at least 5 s, unless
// that game's horse is its own player's too (both games on one save: the MOUNT mark, pad[0] bit 0), where whoever runs it
// keeps it. Riding is as before: the rider's game claims it (coop_mount_claim), and its owner refuses no claim for this.
static _Atomic uint32_t n_own_back, n_own_kept;
int coop_mount_own_back(const En *e, uint64_t now) {
    if (!ride_on() || e->cell < 0 || e->kind != KIND_HORSE || !e->actor || now - e->owner_ns < 5000000000ull) return 0;
    int i = (int)(e - en_tab);
    // (from its owner's MOUNT of the last second only: an old one saying no rider would take it from under one; the lead's
    // review of 3fe411811)
    if (!mt_have[i] || now - mt_ns[i] > 1000000000ull || mt[i].rider || (mt[i].pad[0] & 1) || !horse_own(e)) return 0;
    uint32_t k = atomic_fetch_add(&n_own_back, 1) + 1;
    if (k <= 20 || !(k % 50)) rt_log("coop: mount: %s %016llx is this game's player's own horse, run by another game with no one on it: taken back (%u so far)", e->name, (unsigned long long)e->id.a, k);
    return 1;
}
int coop_mount_own_keep(const En *e) {   // (coop_enemy.c handover: not offered by distance or blow)
    if (!ride_on() || e->cell < 0 || e->kind != KIND_HORSE || !e->actor || !horse_own(e)) return 0;
    atomic_fetch_add(&n_own_kept, 1);
    return 1;
}

// ---- Phase 0: read and send, take and show (coop_enemy_copy.c en_copy_phase0) ---------------------------------------------
static uint64_t key_of_id(Enid id) {
    uint64_t en_state_key(Enid id);   // coop_enemy_copy.c
    return en_state_key(id);
}
static void tack_read(uint64_t actor, uint32_t t[3]) {
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
    for (int s = 0; s < 3; s++) {
        t[s] = 0;
        uint64_t ln = eu + 0x20 + (uint64_t)(TACK_SLOT0 + s) * 0x18, ref = eu ? coop_rd_ptr(ln + 8) : 0, held = ref ? coop_rd_ptr(ref + 0x40) : 0;
        uint32_t id = 0, gen = 0;
        if (!held || !coop_rd(ln + 0x10, &id, 4) || !coop_rd(held + 0x10, &gen, 4) || id != gen) continue;
        char nm[40] = "";
        coop_actor_name(held, nm, sizeof nm);
        if (!nm[0]) continue;
        t[s] = fnv(nm), tname_add(t[s], nm);
    }
}
// A Lynel this game's Link sits on is kept in its ridden state (the endless ride of 2026-11-29: the Link seated, the
// Lynel in verb 12, LandBattle, fighting for 95 s to the record's end). Lynel.brain.root's first child asks the rodeo
// verb, 26, with force, once, when a Player is found on its back (research enemy/gaps/R42 1.3 [read]); that one ask came
// in the first frames after a take-over, where the brain's hold turned it away, and no other came [seen: "a verb asked of
// a held brain: 26 (force 1) ... turned away", in both games]. So once the hold's strict frames are over, a seated
// Lynel in any other verb for half a second is asked it again, as that node asks it, at most once a second and five
// times a sitting. What ends the ride stays the game's: the throw, the rider's get-off, either one's death [read: R42
// 1.4]; the seat empty, nothing is asked.
#define LYNEL_RODEO_VERB 26
#define FN_VERB_ASK 0xad9844   // (the brain, the verb, 1 force): coop_enemy_copy.c FN_BRAIN_VERB
static void lynel_rodeo(Cpu *c, const En *e, uint8_t rider) {
    int i = (int)(e - en_tab);
    if (rider != 1 + coop_net_id() || sit.i != i || strncmp(e->name, "Enemy_Lynel", 11)) return;
    uint64_t now = en_now(), bsa = coop_rd_ptr(en_comps(e->actor) + 0x158);
    uint32_t v = 0;
    EnCell *m = &en_map[e->cell];
    int ok = e->life == EN_LIVE && bsa && coop_rd(bsa + 0x58, &v, 4) && v && v != LYNEL_RODEO_VERB && en_hp_of(e->actor) > 0 &&
             !m->grace_frame && coop_sess_frame_no() - atomic_load(&m->run_frame) < 4 && now - e->owner_ns >= SEC / 2 && now - sit.ns >= SEC / 2;
    if (!ok) { sit.verb_ns = 0; return; }
    if (!sit.verb_ns) sit.verb_ns = now;
    if (now - sit.verb_ns < SEC / 2 || sit.asks >= 5 || (sit.ask_ns && now - sit.ask_ns < SEC)) return;
    sit.asks++, sit.ask_ns = now;
    coop_guest_call(c, MOD_MAIN_BASE + FN_VERB_ASK, bsa, LYNEL_RODEO_VERB, 1, 0);
    uint32_t is = 0;
    coop_rd(bsa + 0x58, &is, 4);
    rt_log("coop: mount: %s %016llx: this game's Link sits on it and its brain is in verb %u: its rodeo verb asked again, now %u (%d of 5)", e->name, (unsigned long long)e->id.a, v, is, sit.asks);
}
// An entry this game runs: what MOUNT says of it, sent when its STATE is (due), and at once when a rider or what it
// rides changes. Called for every owned entry; an enemy that rides nothing and never did sends none.
void coop_mount_owner(Cpu *c, En *e, int due) {
    if (!ride_on()) return;
    tnames_seed();
    int i = (int)(e - en_tab), mount = kind_is_mount(e->kind), seated = mount || seatable_enemy(e->name);
    MMount m;
    memset(&m, 0, sizeof m);
    uint32_t seat = 0, type = 0;
    uint64_t rides = mount_of_rider(rider_of(e->actor), &seat, &type);
    if (!seated && !rides && !mt_sent_ride[i] && !mt_fresh[i]) return;   // (an enemy that rides nothing and has said so: nothing to send)
    m.key = key_of_id(e->id), m.id = e->id, m.epoch = e->epoch;
    int16_t ri = en_of_actor(rides);
    if (rides && ri >= 0 && en_tab[ri].used) m.ride = en_tab[ri].id, m.ride_seat = (uint8_t)seat, m.ride_type = (uint8_t)type;
    float pose[7];
    en_pose_of(e->actor, pose);
    m.sunit = m.sbone = 0xffff;
    if (seated) m.rider = sitter_of(e->actor, m.roff, pose);
    if (m.rider && e->cell >= 0) lynel_rodeo(c, e, m.rider);
    if (seated && m.rider == 1 + coop_net_id()) {   // (this Link: its matrix in its seat bone's frame, seat_rel)
        uint64_t link = coop_player_actor();
        if (link && !seat_rel(link, e->actor, &m.sunit, &m.sbone, m.roff, m.rq)) m.sunit = m.sbone = 0xffff, sitter_of(e->actor, m.roff, pose);
    }
    if (mount) {
        int n = 0;
        gait_names(e->kind, e->name, &n);
        if (due) n = coop_mount_gait_read(c, e->actor, e->name, m.gait);
        else if (mt_have[i]) memcpy(m.gait, mt[i].gait, sizeof m.gait);
        for (int k = 0; k < GAIT_N; k++) if (!isfinite(m.gait[k])) m.gait[k] = 0;
        m.ngait = (uint8_t)n;
        if (e->kind == KIND_HORSE) tack_read(e->actor, m.tack), m.pad[0] = horse_own(e) ? 1 : 0;   // (pad[0] bit 0: its player's own horse here)
    }
    int changed = !mt_have[i] || m.rider != mt[i].rider || !enid_eq(m.ride, mt[i].ride) || memcmp(m.tack, mt[i].tack, sizeof m.tack) || m.pad[0] != mt[i].pad[0];
    if (changed && (m.rider != mt[i].rider || !enid_eq(m.ride, mt[i].ride)))
        rt_log("coop: mount: %s %016llx (run here): rider %u -> %u at %.2f %.2f %.2f in its frame; rides %016llx seat %u type %u", e->name, (unsigned long long)e->id.a,
               mt_have[i] ? mt[i].rider : 0, m.rider, m.roff[0], m.roff[1], m.roff[2], (unsigned long long)m.ride.a, m.ride_seat, m.ride_type);
    mt[i] = m, mt_have[i] = 1;
    if (!due && !changed) return;
    // A horse or an animal no one rides and that rides nothing: its MOUNT, about 150 bytes sent whole (the state wire's
    // deltas are STATE's only), goes when a gait value moved over 0.02 since the last sent, or its tack, or every half
    // second (the copy takes one under 2 s old), not with every STATE: stated every frame within 40 m it was about
    // 8 KB/s an animal (build/survey-animals-w2, 2026-11-23, the lead's word). Ridden or riding, it goes with every STATE,
    // as the rider's place in it moves each frame.
    static MMount sent[EN_N];
    static uint64_t sent_at[EN_N];
    // (and at most every third frame: a running animal's DirectionAngle and GroundNormal move every frame, so its MOUNT
    // went with every STATE, about 9 KB/s of a fleeing deer's 22; the copy's gait floats at 20 a second)
    // (an animal's, not a horse's: at most every sixth frame. A horse's ASB takes its gait floats through calc entries
    // that smooth them on their way to the blend (the ASB's calc table at header +0x40, a smoothing rate per entry:
    // research animals/horse-asb-reader.md) [read]; an animal's ASB alike [inferred, not read]. The
    // gate's gait judges RequestGear and StickX, which travel in STATE. At every third frame the
    // MOUNTs of six fleeing deer were 15 KB/s of game B's 101 in the seventh deer run, build/survey-animals-r7-Animals_Deer)
    if (mount && !m.rider && !m.ride.a && !changed && sent_at[i]) {
        int moved = 0;
        for (int k = 0; k < GAIT_N && !moved; k++) moved = fabsf(m.gait[k] - sent[i].gait[k]) > 0.02f;
        uint64_t since = en_now() - sent_at[i], least = (e->kind == KIND_ANIMAL ? 6 : 3) * 16666667ull;
        if (!moved && since < SEC / 2) return;
        if (moved && since < least) return;
    }
    sent[i] = m, sent_at[i] = en_now();
    coop_ctr_send(0, ENM_MOUNT, 0, &m, sizeof m);
    if (mount) { void coop_an_mount_sent(uint32_t bytes); coop_an_mount_sent((uint32_t)sizeof m); }   // (the animals' budget: coop_animal.c)
    mt_sent_ride[i] = m.ride.a != 0;
    if (mt_fresh[i]) mt_fresh[i] = 0, atomic_fetch_add(&n_fresh_sent, 1);
}
// The MOUNTs a copy's owner stated, each with the owner's stamp of the STATE taken in the same pass (a ridden one goes
// with every STATE, coop_mount_owner), so the seat takes the rider's place in its seat bone at the instant the copy's pose
// shows (coop_mount_seat, seat_mount). The newest alone was taken: the rider's place ran the copy's delay (50 to 80 ms)
// ahead of the bone it was put on, and in a jump, B's Link shifting a metre forward on its horse, A's stand-in lagged
// it 0.2 m (build/survey-horse-mount5, 12 to 15 s after the mount) [read: coop_mount_take took coop_ctr_latest, the pose
// shows the owner's T, coop_enemy_copy.c pass 2; the jump's share of it not measured apart]. A MOUNT and the STATE taken
// beside it may be a frame apart when one came late.
#define MRING 8
// (each slot under its own sequence: odd while mring_put writes it. The seat reads it from the stand-in's update, under no
// lock, and copies it out: a slot read while it was written, or written over while read, is not used, the newest is)
static struct { _Atomic uint32_t seq; int64_t ns; MMount m; } mring[EN_N][MRING];
static _Atomic uint32_t mring_n[EN_N];   // (written: the next place is n % MRING; 0 again at a dismount, coop_mount_take)
static _Atomic uint32_t n_seat_t, n_seat_newest;
static _Atomic uint64_t seat_t_lag_ns;   // (the second's sum of how far the newest ran ahead of the one used)
static void mring_put(int i, const En *e, const MMount *m) {
    int64_t ns = e->snap_w ? e->st[(e->snap_w - 1) % EN_SNAP_N].s.ns : 0;
    uint32_t n = atomic_load_explicit(&mring_n[i], memory_order_relaxed);
    if (!ns || (n && mring[i][(n - 1) % MRING].ns >= ns)) return;   // (one a STATE: the same STATE again, nothing new)
    typeof(mring[0][0]) *s = &mring[i][n % MRING];
    uint32_t q = atomic_load_explicit(&s->seq, memory_order_relaxed);
    atomic_store_explicit(&s->seq, q + 1, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    s->ns = ns, s->m = *m;
    atomic_store_explicit(&s->seq, q + 2, memory_order_release);
    atomic_store_explicit(&mring_n[i], n + 1, memory_order_release);
}
// The MOUNT to seat a rider by, copied to out: the newest kept whose stamp is not past the copy's pose instant, else the
// newest taken (mt). The newest too when every kept one is past the instant (a stale instant: a cell used again, the
// owner's clock lost, so not the oldest kept), when the one found was being written, or when it names another rider,
// entry or seat bone than the newest (a re-seat since: the ring is put only when a new STATE came with it). The commit
// review of c20f3d518.
static void seat_mount(int i, MMount *out) {
    int64_t en_pose_T_of(int cell);
    *out = mt[i];
    uint32_t n = atomic_load_explicit(&mring_n[i], memory_order_acquire);
    int64_t T = en_tab[i].cell >= 0 ? en_pose_T_of(en_tab[i].cell) : 0;
    uint32_t lo = n > MRING ? n - MRING : 0, k = n;
    if (n && T) while (k > lo && mring[i][(k - 1) % MRING].ns > T) k--;
    if (!n || !T || k == lo) { atomic_fetch_add_explicit(&n_seat_newest, 1, memory_order_relaxed); return; }
    typeof(mring[0][0]) *s = &mring[i][(k - 1) % MRING];
    uint32_t q0 = atomic_load_explicit(&s->seq, memory_order_acquire);
    MMount m = s->m;
    int64_t ns = s->ns, top = mring[i][(n - 1) % MRING].ns;
    atomic_thread_fence(memory_order_acquire);
    uint32_t q1 = atomic_load_explicit(&s->seq, memory_order_relaxed);
    if ((q0 & 1) || q0 != q1 || ns > T || m.rider != out->rider || !enid_eq(m.id, out->id) || m.sunit != out->sunit || m.sbone != out->sbone) {
        atomic_fetch_add_explicit(&n_seat_newest, 1, memory_order_relaxed);
        return;
    }
    atomic_fetch_add_explicit(&n_seat_t, 1, memory_order_relaxed);
    if (top >= ns) atomic_fetch_add_explicit(&seat_t_lag_ns, (uint64_t)(top - ns), memory_order_relaxed);
    *out = m;
}
// A copy's seat bone against its actor, read at phase 0: every model phase of the frame before has ended, so the bone is
// the one drawn. The seat takes it times the actor's matrix now (coop_mount_seat). Read in the stand-in's own placement
// instead, as before, the bone was whatever stood there then: the stand-in has no bind the game orders it by, so its
// update came before or after its mount's model phase as the jobs fell, and before it the bones are not yet this frame's
// drawn ones (no slope fit; a horse's stopped slot; no streamed pose).
// - The Lynel ridden in the hand play of 2026-11-29 (play-20261129-lynel, game 2): on a slope the stand-in stood 0.047 m a
//   degree off its owner's Link on the mount, the place of a seat with no tilt, for most of the ride (p95 0.40 m), and
//   went there and back from one frame to the next in 270 of 5761 frames, up to 0.47 m; the copy's drawn bones agreed
//   with its owner's all the while (0.01 to 0.11 m in its fire breath on a 7 degree slope, the rider 0.30 to 0.38 m off).
// - A horse's (build/survey-horse-mount5): at the resting seat for the whole of the first five seconds, its streamed
//   poses put every frame, and for a frame or two at a time in 175 of its 1668 frames, up to 1.15 m.
// Taken so, the rider followed the mount's bounce a frame late, its run not at all. A streamed mount, which a ridden one is,
// has its bone computed from the poses it shows this frame instead (coop_enemy_pose.c en_pose_bone_at), whatever order the
// two updates come in; the noted one is for a mount with no fresh pose.
static struct { _Atomic uint32_t seq; uint32_t frame; uint16_t unit, bone; uint64_t actor; float rel[12]; } seat_bone[EN_N];   // (under its own sequence, odd while written)
// A bone against its actor as both stand now (1 read), and that bone's matrix from it and where the actor is now.
static int bone_rel(uint64_t actor, uint16_t unit, uint16_t bone, float rel[12]) {
    int coop_enemy_bone_matrix(uint64_t a, int unit_ix, int bone, float out[12]);
    float F[12], p[3], R[9];
    if (!coop_enemy_bone_matrix(actor, unit, bone, F) || !coop_rd(actor + COOP_ACTOR_POS, p, 12) || !coop_rd(actor + COOP_ACTOR_ROT, R, 36)) return 0;
    orthonorm(F);
    float d[3] = {F[3] - p[0], F[7] - p[1], F[11] - p[2]};
    for (int r = 0; r < 3; r++) {   // A^T F
        for (int k = 0; k < 3; k++) rel[r * 4 + k] = R[0 * 3 + r] * F[0 * 4 + k] + R[1 * 3 + r] * F[1 * 4 + k] + R[2 * 3 + r] * F[2 * 4 + k];
        rel[r * 4 + 3] = R[0 * 3 + r] * d[0] + R[1 * 3 + r] * d[1] + R[2 * 3 + r] * d[2];
    }
    for (int k = 0; k < 12; k++) if (!isfinite(rel[k])) return 0;
    return 1;
}
static int bone_from_rel(uint64_t actor, const float rel[12], float F[12]) {
    float p[3], R[9];
    if (!coop_rd(actor + COOP_ACTOR_POS, p, 12) || !coop_rd(actor + COOP_ACTOR_ROT, R, 36)) return 0;
    for (int r = 0; r < 3; r++) {   // A rel
        for (int k = 0; k < 4; k++) F[r * 4 + k] = R[r * 3 + 0] * rel[0 * 4 + k] + R[r * 3 + 1] * rel[1 * 4 + k] + R[r * 3 + 2] * rel[2 * 4 + k];
        F[r * 4 + 3] += p[r];
    }
    return 1;
}
static void seat_bone_note(const En *e) {
    int i = (int)(e - en_tab);
    float rel[12];
    if (e->cell < 0 || !mt_have[i] || !mt[i].rider || mt[i].rider == 0xff || mt[i].sbone == 0xffff || mt[i].sunit >= 16) return;
    if (!bone_rel(e->actor, mt[i].sunit, mt[i].sbone, rel)) return;
    typeof(seat_bone[0]) *s = &seat_bone[i];
    uint32_t q = atomic_load_explicit(&s->seq, memory_order_relaxed);
    atomic_store_explicit(&s->seq, q + 1, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    s->frame = coop_sess_frame_no(), s->unit = mt[i].sunit, s->bone = mt[i].sbone, s->actor = e->actor;
    memcpy(s->rel, rel, sizeof rel);
    atomic_store_explicit(&s->seq, q + 2, memory_order_release);
}
// (the stand-in's update, under no lock) the bone's matrix now; 0: none noted this frame or the one before
static _Atomic uint32_t n_seat_pose, n_seat_noted;   // (seats from this frame's pose; from the bone noted at phase 0)
static int seat_bone_now(int i, uint64_t actor, uint16_t unit, uint16_t bone, float F[12]) {
    {
        int en_pose_bone_at(int cell, uint64_t actor, int bone, float rel[12]);
        float now_rel[12];
        if (!unit && en_tab[i].cell >= 0 && en_pose_bone_at(en_tab[i].cell, actor, bone, now_rel)) {
            atomic_fetch_add_explicit(&n_seat_pose, 1, memory_order_relaxed);
            {   // (how far the bone as drawn a frame before was from it, the largest of a second: what the late frame cost)
                typeof(seat_bone[0]) *o = &seat_bone[i];
                static float worst;
                static uint32_t said_fr;
                uint32_t fr = coop_sess_frame_no();
                if (o->unit == unit && o->bone == bone && o->actor == actor) {
                    float d[3] = {o->rel[3] - now_rel[3], o->rel[7] - now_rel[7], o->rel[11] - now_rel[11]}, l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                    if (l > worst) worst = l;
                }
                if (fr - said_fr >= 60) {
                    if (said_fr) rt_log("coop: mount: seat: %s's seat bone from this frame's pose, the one drawn a frame before up to %.3f m from it in the last second (%u seats so far, %u from the bone noted)",
                                        en_tab[i].name, worst, atomic_load(&n_seat_pose), atomic_load(&n_seat_noted));
                    said_fr = fr, worst = 0;
                }
            }
            return bone_from_rel(actor, now_rel, F);
        }
        atomic_fetch_add_explicit(&n_seat_noted, 1, memory_order_relaxed);
    }
    typeof(seat_bone[0]) *s = &seat_bone[i];
    uint32_t q0 = atomic_load_explicit(&s->seq, memory_order_acquire), fr = s->frame;
    float rel[12];
    memcpy(rel, s->rel, sizeof rel);
    int same = s->unit == unit && s->bone == bone && s->actor == actor;
    atomic_thread_fence(memory_order_acquire);
    if ((q0 & 1) || q0 != atomic_load_explicit(&s->seq, memory_order_relaxed) || !same || coop_sess_frame_no() - fr > 1) return 0;
    return bone_from_rel(actor, rel, F);
}
// The same for a stand-in a Gloom Hand holds here (coop_mount_bind_matrix): its place was taken from the hand's seat bone
// as that stood in the stand-in's own update, before or after the hand's model phase as the jobs fell, the fault the
// Lynel's rider had [read; no record of a hold has been looked at for it]. Noted at phase 0 per player, taken times the
// hand's matrix when asked.
static struct { _Atomic uint32_t seq; uint32_t frame; uint16_t unit, bone; uint64_t rider, mount; float rel[12]; } held_bone[COOP_MAX_PLAYERS + 1];
static int bind_of(uint64_t rider_actor, uint64_t *mount, uint16_t *u, uint16_t *b, float L[12]) {
    uint64_t r = rider_of(rider_actor), mb = 0;
    *mount = r ? mount_of_rider(r, NULL, NULL) : 0, mb = *mount ? coop_rd_ptr(en_comps(rider_actor) + 0x18) : 0;
    return mb && coop_rd(mb + 0x38, u, 2) && coop_rd(mb + 0x3a, b, 2) && *u != 0xffff && *b != 0xffff && coop_rd(mb + 0x40, L, 48);
}
static void held_bone_note(void) {   // (phase 0)
    int coop_swarm_holds_standin(uint64_t actor);
    for (int p = 0; p <= COOP_MAX_PLAYERS; p++) {
        uint64_t a = p == coop_net_id() ? 0 : coop_player_standin(p), mount = 0;
        uint16_t u = 0xffff, b = 0xffff;
        float L[12], rel[12];
        if (!a || !coop_swarm_holds_standin(a) || !bind_of(a, &mount, &u, &b, L) || !bone_rel(mount, u, b, rel)) continue;
        typeof(held_bone[0]) *s = &held_bone[p];
        uint32_t q = atomic_load_explicit(&s->seq, memory_order_relaxed);
        atomic_store_explicit(&s->seq, q + 1, memory_order_relaxed);
        atomic_thread_fence(memory_order_release);
        s->frame = coop_sess_frame_no(), s->unit = u, s->bone = b, s->rider = a, s->mount = mount;
        memcpy(s->rel, rel, sizeof rel);
        atomic_store_explicit(&s->seq, q + 2, memory_order_release);
        static _Atomic int said;
        if (!atomic_exchange(&said, 1)) rt_log("coop: mount: a stand-in a Gloom Hand holds: its seat bone taken at phase 0");
    }
}
static int held_bone_now(uint64_t rider, uint64_t mount, uint16_t unit, uint16_t bone, float F[12]) {
    for (int p = 0; p <= COOP_MAX_PLAYERS; p++) {
        typeof(held_bone[0]) *s = &held_bone[p];
        uint32_t q0 = atomic_load_explicit(&s->seq, memory_order_acquire), fr = s->frame;
        float rel[12];
        memcpy(rel, s->rel, sizeof rel);
        int same = s->rider == rider && s->mount == mount && s->unit == unit && s->bone == bone;
        atomic_thread_fence(memory_order_acquire);
        if (!same || !q0 || (q0 & 1) || q0 != atomic_load_explicit(&s->seq, memory_order_relaxed) || coop_sess_frame_no() - fr > 1) continue;
        return bone_from_rel(mount, rel, F);
    }
    return 0;
}
// An entry another game runs: its latest MOUNT, and what pre-calc shows from it.
static void mount_take_in(En *e, int from);
void coop_mount_take(En *e, int from) {
    mount_take_in(e, from);
    seat_bone_note(e);
}
static void mount_take_in(En *e, int from) {
    if (!ride_on() || e->cell < 0) return;
    int i = (int)(e - en_tab);
    MMount m;
    uint64_t age = 0;
    int len = coop_ctr_latest(from, ENM_MOUNT, key_of_id(e->id), &m, sizeof m, &age);
    if (len != (int)sizeof m || !enid_eq(m.id, e->id) || m.epoch != e->epoch || age > 2 * SEC || m.ngait > GAIT_N) return;
    // (another game's numbers, checked here: README rule 7. Gait values finite and in range, the rider's place finite
    // and within 10 m, the seat and type of what it rides small: the ride call is given them.)
    for (int k = 0; k < GAIT_N; k++) if (!isfinite(m.gait[k]) || fabsf(m.gait[k]) > 1e5f) return;
    for (int k = 0; k < 3; k++) if (!isfinite(m.roff[k]) || fabsf(m.roff[k]) > 10.f) return;
    // (what it rides: its seat and type are the game's own, read from the owner's Rider component (+0x3c, +0x44), which
    // the ride call main+0x502e60 stores as it was given; the game checks the seat against the mount's seat count itself
    // (main+0x504adc) and refuses type 0, and neither indexes a table there [read]. So only nonsense is refused here: a
    // tighter bound (type 3, seat 7) would have dropped a real MOUNT the game allows, and left its rider unseated)
    if (m.ride.a && (m.ride_type > 15 || m.ride_seat > 31)) return;
    if (m.rider > COOP_MAX_PLAYERS + 1 && m.rider != 0xff) return;   // (1 + a player id, ids 1 to COOP_MAX_PLAYERS)
    // (the seat bone: both stated or neither; a model unit under 16, every mount's 0; its turn a quaternion over
    // 32767, so not all zero. The bone's own range is checked where it is used, coop_enemy_bone_matrix)
    if ((m.sunit == 0xffff) != (m.sbone == 0xffff) || (m.sunit != 0xffff && m.sunit >= 16)) return;
    if (m.sbone != 0xffff && !m.rq[0] && !m.rq[1] && !m.rq[2] && !m.rq[3]) return;
    if (!mt_have[i] || m.rider != mt[i].rider || !enid_eq(m.ride, mt[i].ride))
        rt_log("coop: mount: %s %016llx (copy): its owner states rider %u at %.2f %.2f %.2f; rides %016llx seat %u type %u", e->name, (unsigned long long)e->id.a,
               m.rider, m.roff[0], m.roff[1], m.roff[2], (unsigned long long)m.ride.a, m.ride_seat, m.ride_type);
    mt[i] = m, mt_have[i] = 1, mt_ns[i] = en_now();
    if (m.rider) mring_put(i, e, &m);
    else atomic_store_explicit(&mring_n[i], 0, memory_order_release);   // (dismounted: a ride's places are not a later ride's)
    MCell *x = &mc[e->cell];
    uint64_t ra = 0;
    if (m.ride.a)
        for (int k = 0; k < EN_N; k++)
            if (en_tab[k].used && enid_eq(en_tab[k].id, m.ride) && en_tab[k].cell >= 0) { ra = en_tab[k].actor; break; }
    uint32_t s0 = atomic_load_explicit(&x->seq, memory_order_relaxed);
    atomic_store_explicit(&x->seq, s0 + 1, memory_order_release);
    x->m = m, x->ride_actor = ra, x->on = 1;
    atomic_store_explicit(&x->seq, s0 + 2, memory_order_release);
}
// An entry freed or changing owner: nothing of an earlier owner is kept, the cell's shown ride included, and the new
// owner, if it is this game, states its ride once, riding or not: a copy shows an owner's ride only once that owner
// says, and an owner that rides nothing says nothing otherwise. Before, a change of owner kept the cell's ride (the
// cell was passed as -1), and a Stal Bokoblin taken back as a copy was seated on its horse by its first owner's
// statement of 40 s before, its horse 47 m from where its new owner stood; the new owner rode nothing and never said
// so, and the copy stayed on that horse to the end, its rock throws 119 m from its owner's (build/moves-b10-
// Bokoblin_Bone_D in the step2-refusals worktree, p1bb1ff65a1e3a63d, game A's "seated ... as its owner's rides" with
// no statement of that epoch). Counted: rides cleared at a change of owner, and the new owners' first statements.
// (Phase 0 or the net tick, under en_lock; the cell is written under its sequence, as coop_mount_take writes it.)
void coop_mount_forget(int i, int cell) {
    void coop_an_forget(int i);   // coop_animal.c
    if (i >= 0 && i < EN_N) mt_have[i] = 0, mt_sent_ride[i] = 0, mt_fresh[i] = 1, atomic_store(&mring_n[i], 0), coop_an_forget(i);
    if (cell >= 0 && cell < EN_MAP_N && mc[cell].on) {
        MCell *x = &mc[cell];
        if (x->m.ride.a) atomic_fetch_add(&n_forget_ride, 1);
        uint32_t s0 = atomic_load_explicit(&x->seq, memory_order_relaxed);
        atomic_store_explicit(&x->seq, s0 + 1, memory_order_release);
        x->on = 0, x->ride_actor = 0;
        atomic_store_explicit(&x->seq, s0 + 2, memory_order_release);
        static _Atomic int said;
        if (atomic_fetch_add(&said, 1) < 20)
            rt_log("coop: mount: cell %d's shown ride let go at a change of owner (%u rides cleared so far, %u new owners' first statements sent)", cell, atomic_load(&n_forget_ride), atomic_load(&n_fresh_sent));
    }
}

// This Link put off its horse when two mounts crossed (spec 4.6); from phase 0, which has a Cpu.
static void ride_test(Cpu *c);
void coop_mount_phase0(Cpu *c) {
    if (!ride_on()) return;
    ride_test(c);
    held_bone_note();
    if (!off_ask) return;
    off_ask = 0;
    uint64_t link = coop_player_actor(), r = link ? rider_of(link) : 0;
    if (!r) return;
    coop_guest_call(c, MOD_MAIN_BASE + FN_GET_OFF, r, 1, 1, 0);
    rt_log("coop: mount: this Link is put off its horse: another player's game runs it with that player on it");
}

// Test (TOTK_COOP_TEST_RIDE=<s>,<name prefix>[,<player>], e.g. 40,Enemy_Lynel,2): at that world time the game of that
// player (any game when it is left out) has its Link claim seat 0 of the nearest enemy of that name within 60 m by
// the game's own seat call main+0x502e60 (this Link's rider, a link to the enemy built as a copy rider's is, type 1,
// seat 0), as the Player's own claim makes it (research enemy/gaps/R42 1.2) [guess: that the claim needs the Link at
// no distance, and whether the Player then goes into its ride state by itself, as after its own claim, are not read].
// The ride hook judges it as any claim; the line says the answer and whether this Link then sits on it. Tried once a
// second, 5 times. The survey's places put the Links 8 m from the Lynel, so the player selector keeps the owner's game
// from claiming its own Lynel first when the place's settings reach both games.
static void ride_test(Cpu *c) {
    static double at = -2;
    static char pre[40];
    static int tries, who;
    static uint32_t last;
    if (at < -1) {
        const char *e = cfg_get("TOTK_COOP_TEST_RIDE"), *k = e ? strchr(e, ',') : NULL;
        at = e ? atof(e) : -1;
        snprintf(pre, sizeof pre, "%s", k ? k + 1 : "Enemy_Lynel");
        char *c2 = strchr(pre, ',');
        if (c2) who = atoi(c2 + 1), *c2 = 0;
    }
    if (who && coop_net_id() != who) return;
    int64_t frame_step_world_us(void);
    uint32_t fr = coop_sess_frame_no();
    if (at < 0 || tries >= 5 || frame_step_world_us() / 1e6 < at || fr - last < 60) return;
    last = fr;
    uint64_t link = coop_player_actor(), r = link ? rider_of(link) : 0, best = 0;
    float lp[3], bd = 60.f;
    if (!r || !coop_rd(link + COOP_ACTOR_POS, lp, 12)) return;
    if (mount_of_rider(r, NULL, NULL)) { tries = 5; return; }   // (it sits on something already)
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->cell < 0 || e->life != EN_LIVE || strncmp(e->name, pre, strlen(pre))) continue;
        float p[3];
        if (!coop_rd(e->actor + COOP_ACTOR_POS, p, 12)) continue;
        float d = sqrtf((p[0] - lp[0]) * (p[0] - lp[0]) + (p[1] - lp[1]) * (p[1] - lp[1]) + (p[2] - lp[2]) * (p[2] - lp[2]));
        if (d < bd) bd = d, best = e->actor;
    }
    tries++;
    if (!best) { rt_log("coop: mount: test: no %s within 60 m of this Link to ride (try %d)", pre, tries); return; }
    uint32_t id = 0;
    uint64_t ref = 0;
    coop_rd(best + 0x10, &id, 4);
    for (int o = 0; o < 0x400 && !ref; o += 8) {   // (the enemy's link reference, found as coop_mount_precalc_ride finds a horse's)
        uint64_t q = coop_rd_ptr(best + (uint64_t)o);
        uint32_t rid = 0;
        if (q > 0x10000 && q != best && coop_rd_ptr(q + 0x40) == best && coop_rd(q + 0x48, &rid, 4) && rid == id) ref = q;
    }
    if (!ref) { rt_log("coop: mount: test: %llx has no link reference found", (unsigned long long)best); return; }
    static __thread _Alignas(16) uint64_t lk[4];
    memset(lk, 0, sizeof lk);
    lk[0] = coop_rd_ptr(r + 0x20), lk[1] = ref, memcpy(&lk[2], &id, 4);
    EnCell *m = en_cell_of(best);
    int copy = m && atomic_load(&m->state) == EM_COPY;
    uint64_t ok = coop_guest_call(c, MOD_MAIN_BASE + FN_RIDE, r, (uint64_t)(uintptr_t)lk, 1, 0);
    char nm[48];
    rt_log("coop: mount: test: this Link claims seat 0 of %s %llx (%s here, %.1f m off): the seat claim answered %llu, this Link %s it",
           coop_actor_name(best, nm, sizeof nm), (unsigned long long)best, copy ? "a copy" : "run", bd, (unsigned long long)(ok & 1),
           mount_of_rider(r, NULL, NULL) == best ? "sits on" : "does not sit on");
}

// ---- Pre-calc of a copy -------------------------------------------------------------------------------------------------
static int show_read(MCell *x, MMount *m, uint64_t *ra) {
    for (int tries = 0; tries < 4; tries++) {
        uint32_t s0 = atomic_load_explicit(&x->seq, memory_order_acquire);
        if (s0 & 1) continue;
        int on = x->on;
        *m = x->m, *ra = x->ride_actor;
        if (atomic_load_explicit(&x->seq, memory_order_acquire) == s0) return on;
    }
    return 0;
}
static __thread int tl_ride_mine;   // inside this file's own ride call (the ride hook lets it through)
// Before the pose is put: a copy rider is seated on, or taken off, this game's copy of what its owner's rides (spec 6).
// 1: it sits on it, and its pose is not written (the seat places it from the horse).
int coop_mount_precalc_ride(Cpu *c, uint64_t actor, EnCell *cell) {
    if (!ride_on()) return 0;
    MCell *x = &mc[cell - en_map];
    MMount m;
    uint64_t want = 0;
    uint64_t r = rider_of(actor);
    uint32_t seat = 0, type = 0;
    uint64_t on = r ? mount_of_rider(r, &seat, &type) : 0;
    // (nothing stated yet, as after a change of owner: what it sits on is left as it is until its owner says)
    if (!show_read(x, &m, &want)) return x->seated_on && on == x->seated_on;
    uint32_t fr = coop_sess_frame_no();
    if (on && on != want) {   // its owner's rides nothing, or another horse: off first (the ride refuses a busy rider)
        if (fr - x->ride_try_frame >= 30) {
            x->ride_try_frame = fr;
            static __thread uint64_t zero;
            zero = 0;
            coop_guest_call(c, MOD_MAIN_BASE + FN_GET_OFF, r, 0, (uint64_t)(uintptr_t)&zero, 0);
            rt_log("coop: mount: the copy %llx gets off %llx: its owner's rides %s", (unsigned long long)actor, (unsigned long long)on, want ? "another" : "nothing");
        }
        x->seated_on = 0;
        return 0;
    }
    if (!on && want && r && x->ride_tries < 5 && fr - x->ride_try_frame >= 30) {
        x->ride_try_frame = fr;
        uint32_t id = 0;
        uint64_t brain_ref = 0;
        coop_rd(want + 0x10, &id, 4);
        // The mount's link reference: the object actor links point at ([ref+0x40] the actor, [ref+0x48] its id), found by
        // its content among the horse's first words, as coop_enemy_copy.c brain_ref_of finds it.
        for (int o = 0; o < 0x400 && !brain_ref; o += 8) {
            uint64_t p = coop_rd_ptr(want + (uint64_t)o);
            uint32_t rid = 0;
            if (p > 0x10000 && p != want && coop_rd_ptr(p + 0x40) == want && coop_rd(p + 0x48, &rid, 4) && rid == id) brain_ref = p;
        }
        if (brain_ref) {
            static __thread _Alignas(16) uint64_t link[4];
            memset(link, 0, sizeof link);
            link[0] = coop_rd_ptr(r + 0x20), link[1] = brain_ref, memcpy(&link[2], &id, 4);
            tl_ride_mine = 1;
            uint64_t ok = coop_guest_call(c, MOD_MAIN_BASE + FN_RIDE, r, (uint64_t)(uintptr_t)link, m.ride_type ? m.ride_type : 1, m.ride_seat);
            tl_ride_mine = 0;
            x->ride_tries++;
            on = mount_of_rider(r, NULL, NULL);
            rt_log("coop: mount: the copy %llx is seated on %llx (type %u, seat %u) as its owner's rides: the ride answered %llu, it %s", (unsigned long long)actor,
                   (unsigned long long)want, m.ride_type, m.ride_seat, (unsigned long long)(ok & 1), on == want ? "sits" : "does not sit");
        }
    }
    if (!want) x->ride_tries = 0;
    x->seated_on = on == want ? on : 0;
    return x->seated_on != 0;
}
// The tack call's create in flight for one kind (its second argument), as the game keeps it in the equipment user: bit kind of
// +0x43a4 with the state +0x43a8 + kind * 8 at 1 (asked) or 2 (made, not yet taken) [read: main+0xc4961c, which the tack call
// main+0xc48ac0 makes for each piece, and the equipment user's update main+0x619fa0; coop_enemy_copy.c eq_create_state].
static int tack_pending(uint64_t eu, int kind) {
    uint32_t bits = 0, st = 0;
    return coop_rd(eu + 0x43a4, &bits, 4) && (bits >> kind & 1) && coop_rd(eu + 0x43a8 + (uint64_t)kind * 8, &st, 4) && (st == 1 || st == 2);
}
// After the animation is asked: the gait values and the tack (spec 7.1, 4.5).
void coop_mount_precalc(Cpu *c, uint64_t actor, EnCell *cell) {
    MCell *x = &mc[cell - en_map];
    MMount m;
    uint64_t ra;
    if (!show_read(x, &m, &ra)) return;
    int16_t ei = atomic_load(&cell->en);
    int kind = ei >= 0 ? en_tab[ei].kind : 0;
    if (!kind_is_mount(kind)) return;
    uint64_t b = asbb_of(actor);
    int n = 0;
    char nm[48];
    const char *const *names = gait_names(kind, coop_actor_name(actor, nm, sizeof nm), &n);
    uint64_t set = b ? coop_rd_ptr(coop_rd_ptr(b) + 0xa8) : 0;   // (the float setter by name, the value in s0)
    uint64_t set_b = b ? coop_rd_ptr(coop_rd_ptr(b) + 0xb0) : 0;   // (the bool setter by name, w2 the value)
    for (int k = 0; set && names && k < n && k < GAIT_N && k < m.ngait; k++) {
        static __thread const char *p;
        if (names[k][0] == '!') {   // (its owner's bools: a bitmask under 2^HORSE_BOOLS_N, another game's number checked)
            float f = m.gait[k];
            if (!set_b || !(f >= 0) || f >= (float)(1u << HORSE_BOOLS_N) || f != (float)(uint32_t)f) continue;
            uint32_t mask = (uint32_t)f;
            for (int j = 0; j < HORSE_BOOLS_N; j++) p = horse_bools[j], coop_guest_call(c, set_b, b, (uint64_t)(uintptr_t)&p, (mask >> j) & 1, 0);
            continue;
        }
        p = names[k];
        call_fv(c, set, b, (uint64_t)(uintptr_t)&p, m.gait[k], NULL);
    }
    if (kind != KIND_HORSE) return;
    // The tack: a slot its owner's horse fills and the copy's does not is filled by the game's tack call, once in a
    // second, three tries a slot, three more each half minute. (A copy made by name wears nothing: research H2 section 4.)
    // Not again while a slot's create is in flight, for up to 10 s: a second one first gives the first's record back [read:
    // main+0xc4961c], so asked once a second a create that takes longer is never done, and three of them were all a horse
    // got. And a copy whose calc takes the reduced body (actor+0x3fc & 3: far, or its clip driven) is not given its
    // equipment user's update, which takes a made piece in hand, so that is made here, as an enemy's copy's is
    // (coop_enemy_copy.c): GameRomHorse01 3dd9fd9e of the play of 2026-11-30 (build/sessions/20261130-012910, game 2,
    // 467651 to 468270) was asked for its reins and its saddle three times each, a second apart, the call answering 1
    // each time, and had neither in its 17 s; a street vendor's horse its reins three times (build/star-wait, game B).
    uint32_t have[3];
    tack_read(actor, have);
    uint32_t fr = coop_sess_frame_no();
    uint64_t eu = coop_rd_ptr(en_comps(actor) + 0x230);
    int flying = 0;
    for (int s = 0; eu && s < 3; s++) flying |= tack_pending(eu, TACK_SLOT0 + s) << s;
    uint8_t body = 0;
    if (flying && coop_rd(actor + 0x3fc, &body, 1) && (body & 3)) {
        uint64_t sp0 = c->sp;
        c->sp = (sp0 - 0x100) & ~0xfull;
        coop_guest_call(c, MOD_MAIN_BASE + 0x619fa0, eu, 0, 0, 0);
        c->sp = sp0;
        static _Atomic uint32_t said;
        uint32_t k = atomic_fetch_add(&said, 1) + 1;
        if (k <= 4 || !(k % 2000)) rt_log("coop: mount: the copy %llx's tack (slots %x) is being made in the reduced body: its equipment's update made here (%u so far)", (unsigned long long)actor, flying, k);
    }
    if (fr - x->tack_frame >= 1800) memset(x->tack_tries, 0, sizeof x->tack_tries);
    for (int s = 0; eu && s < 3 && fr - x->tack_frame >= 60; s++) {
        const char *nm = m.tack[s] ? tname_of(m.tack[s]) : NULL;
        if (!nm || tack_same(have[s], m.tack[s]) || x->tack_tries[s] >= 3 || ((flying >> s & 1) && fr - x->tack_frame < 600)) continue;
        x->tack_frame = fr, x->tack_tries[s]++;
        static __thread _Alignas(16) uint8_t str[0x60];
        memset(str, 0, sizeof str);
        snprintf((char *)str + 0x10, 0x40, "%s", nm);
        uint64_t tp = (uint64_t)(uintptr_t)(str + 0x10);
        int32_t cap = 0x40;
        memcpy(str, &tp, 8), memcpy(str + 8, &cap, 4);
        uint64_t sp0 = c->sp;
        c->sp = (sp0 - 0x100) & ~0xfull;
        uint64_t r = coop_guest_call6(c, MOD_MAIN_BASE + FN_TACK, eu, (uint64_t)(TACK_SLOT0 + s), (uint64_t)(uintptr_t)str, (uint64_t)(uint32_t)-1, (uint64_t)0, (uint64_t)1);
        c->sp = sp0;
        rt_log("coop: mount: the copy %llx is given %s (slot %#x) as its owner's horse wears: the call answered %llu (try %u)", (unsigned long long)actor, nm, TACK_SLOT0 + s, (unsigned long long)(r & 1), x->tack_tries[s]);
        break;
    }
}

// ---- Where a remote rider's stand-in sits (coop_players.c ride_place) ------------------------------------------------------
// On this game's copy of the horse its owner's game states that player on, at the stated place in its frame, from the
// pose the copy is shown at this frame (spec 5.2). 0: that player rides no horse here.
// (an offset stated in the seat bone's frame, sbone set, is not one in the mount's: when this game does not place by the
// bone the last place made here is held; the lead's
// review of claude/merge-gloom)
static float place_last[COOP_MAX_PLAYERS + 1][3];
static uint8_t place_have[COOP_MAX_PLAYERS + 1];
int coop_mount_place(int net_id, float out[3]) {
    if (!ride_on() || net_id < 0 || net_id > COOP_MAX_PLAYERS) return 0;
    for (int i = 0; i < EN_N; i++) {
        if (!mt_have[i] || mt[i].rider != 1 + net_id || !en_tab[i].used || en_tab[i].cell < 0 || en_tab[i].owner == coop_ctr_me()) continue;
        EnCell *m = &en_map[en_tab[i].cell];
        float pos[3], q[4];
        int on = 0;
        for (int tries = 0; tries < 4; tries++) {
            uint32_t s0 = atomic_load_explicit(&m->seq, memory_order_acquire);
            if (s0 & 1) continue;
            on = m->show_on, memcpy(pos, m->show_pos, 12), memcpy(q, m->show_quat, 16);
            if (atomic_load_explicit(&m->seq, memory_order_acquire) == s0) break;
            on = 0;
        }
        if (!on) return 0;
        if (mt[i].sbone != 0xffff) {
            // (a place of this ride: kept from the last one, it put the stand-in wherever that ride had ended)
            float dx = place_last[net_id][0] - pos[0], dy = place_last[net_id][1] - pos[1], dz = place_last[net_id][2] - pos[2];
            if (!place_have[net_id] || dx * dx + dy * dy + dz * dz > 20.f * 20.f) return 0;
            memcpy(out, place_last[net_id], 12);
            return 1;
        }
        from_frame(pos, q, mt[i].roff, out);
        memcpy(place_last[net_id], out, 12), place_have[net_id] = 1;
        return 1;
    }
    return 0;
}

// Where the game's seat puts a rider actor this game has seated (its Rider rides X here): X's seat bone as drawn now
// ([[rider's comps]+0x18], the ModelBind: the bone's model unit +0x38 and bone +0x3a) times the bind's local matrix
// (+0x40, three rows of rotation and place), as main+0x25cf88 makes it and main+0x2af936c writes it into the rider
// actor each frame (research animals/D-rider-attach 1.2, 1.3). A stand-in's own update does not run (coop_check.c,
// links_of), so the game never places it so: held by a Gloom hand it stood where it was caught while the hand's hold
// pulled the hand 4 to 5 m down to it (build/gc-diag, 2026-11-22: the rider's place still to 0.02 m for 120 frames,
// the hand from its swarm's height to 4.05, 4.69, 5.16 m under it, both ground diffs 0; this game's Link held by a hand
// rose 1.3 m onto it, the hand at its swarm's height). The stand-in is put there by coop_players.c instead. 0: it rides
// nothing here, or no seat bone is bound.
// (test: TOTK_COOP_TEST_HELD_PLACE=0 leaves a held stand-in to the game's own seat placement, research R74 round 19: the
// mod's placement off while it sits on a hand, to tell whether the two placements together make its hand slide)
int coop_mount_held_place_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = cfg_get("TOTK_COOP_TEST_HELD_PLACE"); on = !(e && *e == '0'); if (!on) rt_log("coop: test: TOTK_COOP_TEST_HELD_PLACE=0: a held stand-in is left to the game's seat"); }
    return on;
}
int coop_mount_bind_matrix(uint64_t rider_actor, float out[12]) {
    int coop_enemy_bone_matrix(uint64_t a, int unit_ix, int bone, float out[12]);
    uint64_t mount = 0;
    uint16_t u = 0xffff, b = 0xffff;
    float F[12], L[12];
    if (!bind_of(rider_actor, &mount, &u, &b, L)) return 0;
    if (!held_bone_now(rider_actor, mount, u, b, F)) {
        if (!coop_enemy_bone_matrix(mount, u, b, F)) return 0;
        orthonorm(F);
    }
    for (int k = 0; k < 12; k++) if (!isfinite(L[k])) return 0;
    for (int r2 = 0; r2 < 3; r2++) {
        for (int k = 0; k < 3; k++) out[r2 * 4 + k] = F[r2 * 4 + 0] * L[0 * 4 + k] + F[r2 * 4 + 1] * L[1 * 4 + k] + F[r2 * 4 + 2] * L[2 * 4 + k];
        out[r2 * 4 + 3] = F[r2 * 4 + 0] * L[3] + F[r2 * 4 + 1] * L[7] + F[r2 * 4 + 2] * L[11] + F[r2 * 4 + 3];
    }
    return 1;
}
// The actor of this game's copy of the mount another game states that player on (the checker's riders, coop_check.c), 0 none.
uint64_t coop_mount_rides(int net_id) {
    if (!ride_on() || net_id < 0) return 0;
    for (int i = 0; i < EN_N; i++)
        if (mt_have[i] && mt[i].rider == 1 + net_id && en_tab[i].used && en_tab[i].cell >= 0 && en_tab[i].owner != coop_ctr_me()) return en_tab[i].actor;
    return 0;
}
// The whole matrix of a remote rider's stand-in seated on this game's copy of its mount: that copy's seat bone as drawn
// now times the rider's matrix in it, as its owner's game stated (seat_rel). 0: that player rides nothing here, or no
// seat bone was stated (coop_mount_place's place then).
// A seat over SEAT_FAR_M from the copy's place is not used: the last place made here is held (coop_mount_place) and it is
// counted. One frame at a mount put the stand-in 9 m off its horse (build/survey-horse-mount3, 66568.686), the seat bone's
// final read then [guess: between the streamed put and the push]. Counted once a second with the seat bone's height in the
// copy's frame (its least and most: a seat that moves with the gait, or one held still) and the frames whose copy showed
// its pose streamed (coop_mount_player_ridden: the stream on, its pose put on the copy's model), so a run tells a still
// seat on a streamed horse from one not streamed.
// Not for a mouth: a Like Like's stretches out to its catch, and a Frox's is as far from its root as its body is long. In
// the hand play of 2026-11-27 (build/sessions/20261127-151139/1, Enemy_LikeLike_Plane_RagdollShort 6f0a68cf) its seat stood
// 4.0 to 6.9 m from its root for over 700 frames, every one refused, so the swallowed Link's stand-in stayed where it was
// caught.
#define SEAT_FAR_M 4.0f
#define SEAT_FAR_MOUTH_M 15.0f   // (a margin: the most stated is 6.9; a Frox's was never in a record)
static float seat_far(const char *name) { return !strncmp(name, "Enemy_LikeLike", 14) || !strncmp(name, "Enemy_Mogurudo", 14) ? SEAT_FAR_MOUTH_M : SEAT_FAR_M; }
static _Atomic uint32_t n_seat_far;
int coop_mount_seat(int net_id, float out[12]) {
    int coop_enemy_bone_matrix(uint64_t a, int unit_ix, int bone, float out[12]);
    if (!ride_on() || net_id < 0) return 0;
    for (int i = 0; i < EN_N; i++) {
        if (!mt_have[i] || mt[i].rider != 1 + net_id || !en_tab[i].used || en_tab[i].cell < 0 || en_tab[i].owner == coop_ctr_me()) continue;
        MMount mmv;
        seat_mount(i, &mmv);   // (the rider's place in its seat bone at the copy's pose instant)
        const MMount *mm = &mmv;
        if (mm->sbone == 0xffff || mm->sunit == 0xffff || mm->sunit >= 16) return 0;
        for (int k = 0; k < 3; k++) if (!isfinite(mm->roff[k]) || fabsf(mm->roff[k]) > 10.f) return 0;   // (a seat offset is under a metre or two)
        float F[12], q[4], R[9];
        if (!seat_bone_now(i, en_tab[i].actor, mm->sunit, mm->sbone, F)) {
            if (!coop_enemy_bone_matrix(en_tab[i].actor, mm->sunit, mm->sbone, F)) return 0;
            orthonorm(F);
        }
        float n = 0;
        for (int k = 0; k < 4; k++) q[k] = mm->rq[k] / 32767.f, n += q[k] * q[k];
        if (n < 0.5f) return 0;
        n = 1.f / sqrtf(n);
        for (int k = 0; k < 4; k++) q[k] *= n;
        quat_mat3(q, R);
        for (int r = 0; r < 3; r++) {
            for (int k = 0; k < 3; k++) out[r * 4 + k] = F[r * 4 + 0] * R[0 * 3 + k] + F[r * 4 + 1] * R[1 * 3 + k] + F[r * 4 + 2] * R[2 * 3 + k];
            out[r * 4 + 3] = F[r * 4 + 0] * mm->roff[0] + F[r * 4 + 1] * mm->roff[1] + F[r * 4 + 2] * mm->roff[2] + F[r * 4 + 3];
        }
        {   // (the seat's place against the copy's own: SEAT_FAR_M, above; and the second's count line)
            float cp[3], cr[9], d[3], ly = 0;
            int got = coop_rd(en_tab[i].actor + COOP_ACTOR_POS, cp, 12) && coop_rd(en_tab[i].actor + COOP_ACTOR_ROT, cr, 36);
            if (got) {
                d[0] = out[3] - cp[0], d[1] = out[7] - cp[1], d[2] = out[11] - cp[2];
                ly = cr[1] * d[0] + cr[4] * d[1] + cr[7] * d[2];   // (R^T d's y: the height in the copy's frame)
                if (sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) > seat_far(en_tab[i].name)) {
                    uint32_t k = atomic_fetch_add(&n_seat_far, 1) + 1;
                    if (k <= 10 || !(k % 100)) rt_log("coop: mount: a seat %.1f m from %s's copy is not used: the last place held (%u so far)", sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), en_tab[i].name, k);
                    return 0;
                }
            }
            static float ylo = 1e9f, yhi = -1e9f;
            static uint32_t nfr, nstr, said_fr;
            if (got) { if (ly < ylo) ylo = ly; if (ly > yhi) yhi = ly; }
            nfr++, nstr += coop_mount_player_ridden(i) != 0;
            uint32_t fr = coop_sess_frame_no();
            if (fr - said_fr >= 60) {
                uint32_t st = atomic_exchange(&n_seat_t, 0), sn = atomic_exchange(&n_seat_newest, 0);
                uint64_t lag = atomic_exchange(&seat_t_lag_ns, 0);   // (reset each second, whatever was used)
                if (said_fr) rt_log("coop: mount: seat: player %d on %s: the seat bone's height in the copy's frame %.3f to %.3f m over %u frames, %u with its pose streamed; %u seats too far so far; the rider's place at the pose's instant %u times (the newest %.0f ms ahead on average), the newest taken %u",
                                    net_id, en_tab[i].name, ylo, yhi, nfr, nstr, atomic_load(&n_seat_far), st, st ? (double)lag / st / 1e6 : 0.0, sn);
                said_fr = fr, ylo = 1e9f, yhi = -1e9f, nfr = nstr = 0;
            }
        }
        if (net_id <= COOP_MAX_PLAYERS) place_last[net_id][0] = out[3], place_last[net_id][1] = out[7], place_last[net_id][2] = out[11], place_have[net_id] = 1;
        {   // (how often it acts: the play log's count, the batch rule of 2026-11-23)
            static _Atomic uint32_t seated;
            uint32_t k = atomic_fetch_add(&seated, 1);
            if (!k || !((k + 1) % 600))
                rt_log("coop: mount: the stand-in of player %d put on %s's seat bone (unit %u, bone %u): %u frames so far", net_id, en_tab[i].name, mm->sunit, mm->sbone, k + 1);
        }
        return 1;
    }
    return 0;
}

// The placement's own line, once a second (coop_players.c coop_puppet_place): what the stand-in of a player riding a
// copy here was put at, against where its actor stood when the placement came (the last placement after the physics
// step), both as heights in the copy's root frame, as the checker's "rd" reads the actor (coop_check.c rider_json). In
// the first 4 s after a mount A's stand-in stood at the seat's resting height, 1.86 m to the centimetre, while B's Link
// rose and fell 1.76 to 2.21 m and the seat this file made ranged as widely (build/survey-horse-mount5); whether the
// placement put the moving seat and something moved the actor back, or put a still one, is not read. put NULL: the
// placement found no seat (its object's place then).
void coop_mount_seat_placed(int net_id, const float put[12], uint64_t standin) {
    static PlatMutex lk = PLAT_MUTEX_INIT;
    static uint32_t said_fr, n_put, n_none, n_act;
    static float plo = 1e9f, phi = -1e9f, psum, alo = 1e9f, ahi = -1e9f, asum, dsum;
    uint64_t cp_a = coop_mount_rides(net_id);
    float cp[3], cr[9], sp[3];
    if (!cp_a || !coop_rd(cp_a + COOP_ACTOR_POS, cp, 12) || !coop_rd(cp_a + COOP_ACTOR_ROT, cr, 36)) return;   // (riding nothing here)
    int have_a = standin && coop_rd(standin + COOP_ACTOR_POS, sp, 12);
    float py = 0, ay = 0, dd = 0;
    if (put) { float d[3] = {put[3] - cp[0], put[7] - cp[1], put[11] - cp[2]}; py = cr[1] * d[0] + cr[4] * d[1] + cr[7] * d[2]; }
    if (have_a) { float d[3] = {sp[0] - cp[0], sp[1] - cp[1], sp[2] - cp[2]}; ay = cr[1] * d[0] + cr[4] * d[1] + cr[7] * d[2]; }
    if (put && have_a) dd = sqrtf((sp[0] - put[3]) * (sp[0] - put[3]) + (sp[1] - put[7]) * (sp[1] - put[7]) + (sp[2] - put[11]) * (sp[2] - put[11]));
    plat_mutex_lock(&lk);
    if (put) { n_put++, psum += py; if (py < plo) plo = py; if (py > phi) phi = py; } else n_none++;
    if (have_a) { n_act++, asum += ay, dsum += dd; if (ay < alo) alo = ay; if (ay > ahi) ahi = ay; }
    uint32_t fr = coop_sess_frame_no();
    if (fr - said_fr >= 60) {
        if (said_fr && (n_put || n_none))
            rt_log("coop: mount: placed: player %d: put on the seat %u times, its height in the copy's frame %.3f to %.3f m (mean %.3f), no seat %u; the actor as the placement found it %.3f to %.3f m (mean %.3f), %.3f m from that frame's seat on average",
                   net_id, n_put, n_put ? plo : 0.f, n_put ? phi : 0.f, n_put ? psum / n_put : 0.f, n_none, n_act ? alo : 0.f, n_act ? ahi : 0.f, n_act ? asum / n_act : 0.f, n_put && n_act ? dsum / n_act : 0.f);
        said_fr = fr, n_put = n_none = n_act = 0, plo = alo = 1e9f, phi = ahi = -1e9f, psum = asum = dsum = 0;
    }
    plat_mutex_unlock(&lk);
}

// ---- Hooks ------------------------------------------------------------------------------------------------------------
// The ride main+0x502e60 (x0 the rider component, x1 the mount link): refused, before any write, for a horse another game
// runs and states someone else on (spec 4.6). 1: refused.
int coop_mount_ride_hook(Cpu *c) {
    if (!ride_on() || tl_ride_mine) return 0;
    uint64_t h = c->x[1], ref = h > 0x10000 ? coop_rd_ptr(h + 8) : 0, a = ref ? coop_rd_ptr(ref + 0x40) : 0;
    EnCell *m = a ? en_cell_of(a) : NULL;
    int16_t i = m ? atomic_load(&m->en) : (int16_t)-1;
    if (i < 0 || !en_tab[i].used) return 0;
    uint64_t who = coop_rd_ptr(c->x[0] + 0x18);
    static _Atomic int said;
    // (follow mode: one pad presses A in both games, and the leader's Link is the one that rides. The follower's Link sits
    // on no mount while it follows; it stands by, coop_follow.c. An eater's mouth stays the game's)
    int coop_follow_shields(void);
    if (who && who == coop_player_actor() && coop_follow_shields() && (kind_is_mount(en_tab[i].kind) || seatable_enemy(en_tab[i].name)) && !eater_enemy(en_tab[i].name)) {
        if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: mount: a seat on %s %016llx is refused here: this game's Link follows the leader's", en_tab[i].name, (unsigned long long)en_tab[i].id.a);
        c->x[0] = 0;
        return 1;
    }
    if (en_tab[i].owner == coop_ctr_me()) return 0;
    int rider = mt_have[i] ? mt[i].rider : coop_mount_other_rider(&en_tab[i]);   // (a new owner's statement still to come: the last rider stated)
    if (!rider) return 0;
    if (rider == 1 + coop_net_id() && who == coop_player_actor()) return 0;   // (this Link again: its own seat as stated)
    if (atomic_fetch_add(&said, 1) < 20) rt_log("coop: mount: a seat on %s %016llx is refused here: its owner's game states rider %d on it", en_tab[i].name, (unsigned long long)en_tab[i].id.a, rider);
    c->x[0] = 0;
    return 1;
}
// A wild herd's create (main+0xd7ff68, x0 the node; its actor, the tag, at [[[x0+8]+8]+0x1f8]): made in one game only
// (spec 4.3). Not here while another player's game makes it, or another game's horse made at run time stands within
// 200 m of it; the node is told it made its herd (it returns 1), so it does not ask again in this load. Of the players
// within 400 m of the tag the one with the lowest number makes it that is at most HERD_M farther off than the nearest,
// so two games whose Links come by one travel name the same one though each has the other's place late. By the nearest
// alone each had itself nearer, its own Link there and the other's not yet: each made a herd, six horses in both games
// (the play of 2026-11-29 at 43368 s, its tag 192 m and 207 m from the travel's two ends).
#define HERD_M 40.f
int coop_mount_herd_hook(Cpu *c) {
    uint64_t tag = coop_rd_ptr(coop_rd_ptr(coop_rd_ptr(c->x[0] + 8) + 8) + 0x1f8), link = coop_player_actor();
    float tp[3], lp[3], pl[COOP_MAX_PLAYERS][3];
    if (!tag || !link || !coop_rd(tag + COOP_ACTOR_POS, tp, 12) || !coop_rd(link + COOP_ACTOR_POS, lp, 12)) return 0;
    float dm = sqrtf((tp[0] - lp[0]) * (tp[0] - lp[0]) + (tp[1] - lp[1]) * (tp[1] - lp[1]) + (tp[2] - lp[2]) * (tp[2] - lp[2]));
    int ids[COOP_MAX_PLAYERS], n = coop_player_positions_ids(pl, ids, COOP_MAX_PLAYERS);
    const char *why = NULL;
    float pd[COOP_MAX_PLAYERS], least = dm;
    for (int k = 0; k < n; k++) {
        pd[k] = sqrtf((tp[0] - pl[k][0]) * (tp[0] - pl[k][0]) + (tp[1] - pl[k][1]) * (tp[1] - pl[k][1]) + (tp[2] - pl[k][2]) * (tp[2] - pl[k][2]));
        if (pd[k] < 400.f && pd[k] < least) least = pd[k];
    }
    int self = coop_net_id(), by = least == dm || (dm < 400.f && dm <= least + HERD_M) ? self : 0;   // (by: whose game makes it)
    for (int k = 0; k < n; k++)
        if (pd[k] < 400.f && pd[k] <= least + HERD_M && (!by || ids[k] < by)) by = ids[k];
    if (by != self) why = "another player's game makes it";
    uint64_t me = coop_ctr_me();
    coop_lock_wait(&en_lock);
    for (int i = 0; i < EN_N && !why; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner == me || e->life != EN_LIVE || e->kind != KIND_HORSE || e->id.b != EN_RT) continue;
        float d = sqrtf((tp[0] - e->pose[0]) * (tp[0] - e->pose[0]) + (tp[1] - e->pose[1]) * (tp[1] - e->pose[1]) + (tp[2] - e->pose[2]) * (tp[2] - e->pose[2]));
        if (d < 200.f) why = "another game's wild horse stands within 200 m of it";
    }
    plat_mutex_unlock(&en_lock);
    if (!why) { rt_log("coop: mount: herd: a wild horse tag %.0f %.0f %.0f makes its herd here", tp[0], tp[1], tp[2]); return 0; }
    rt_log("coop: mount: herd: a wild horse tag %.0f %.0f %.0f makes no herd here: %s", tp[0], tp[1], tp[2], why);
    c->x[0] = 1;
    return 1;
}
