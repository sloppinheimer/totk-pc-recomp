// A host test of parts of runtime/coop_players.c, taken out of it by name (tests/coop_units_check.py), the rest stubbed. It
// checks that
//  1. a player whose world is known cannot state a gone player's (left_msg), and one who comes may state their own;
//  2. a delete on another game's word keeps a child's death from being recorded (gone_children): bit 1 of its controller's
//     +0x2c, and nothing else of it changed. A delete that was refused takes it back, and a child that lives on two seconds
//     after one that was taken has it taken back too; one that died, or another actor at its address, is left.
//  3. of two trunks of one tree one goes, by each order of the two words: a lower player's cut, or an enemy's pull whoever's game
//     it is in; never one that is held, taken over, or cut on (trunk_note, trunk_tick).
//  4. a tree that grew back here is not felled by a catch-up whose sender's log has it as gone yet (glog_add_locked); a word told
//     now is taken.
// (That an OBJS packet of a kind not known is no listing is checked by coop_units_check.py in the text: objs_receive takes
// the whole file.)
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "coop_math.h"

typedef struct { int x; } Cpu;
#define COOP_MAX_PLAYERS 8   // (as coop_net.h)
#define SRC_NET 1
#define FREE 0
#define LET_GO 5
#define LEFT_N 8
#define DROP_GONE_N 8
typedef struct { uint32_t id; char name[47]; uint8_t flags; float pos[3], q[4]; char att[48]; int32_t life, att_life, ex; } CoopObj;
typedef struct { int state, source, net_id; } Slot;
enum { LEFT_HELLO = 1, LEFT_CLAIM, LEFT_GONE, LEFT_AWAY };
static Slot slots[COOP_MAX_PLAYERS];
typedef struct { uint64_t world; } ObjPeer;   // (as coop_players.c: its game's world, by slot)
static ObjPeer obj_peer[COOP_MAX_PLAYERS];
#define PEER(sp) (&obj_peer[(sp) - slots])
static inline int slot_net_id(const Slot *s) { return s->net_id; }   // (as coop_players.c)
static inline int slot_state(const Slot *s) { return s->state; }
static inline int slot_source(const Slot *s) { return s->source; }
static inline Slot *slot_at(int i) { return &slots[i]; }
static inline int slot_index(const Slot *s) { return (int)(s - slots); }
static struct { int st; uint64_t w; uint32_t n; } left_[LEFT_N];
static uint64_t t_ns = 5000000000ull;
static int gone_calls;
uint64_t plat_now_ns(void) { return t_ns; }
void rt_log(const char *f, ...) { (void)f; }
int coop_net_id(void) { return 1; }
static inline int coop_net_valid_id(int id) { return id >= 1 && id <= COOP_MAX_PLAYERS; }   // (as coop_net.h)
static inline int coop_net_from_other(int from) { return coop_net_valid_id(from) && from != coop_net_id(); }   // (as coop_net.h)
static uint64_t coop_left_world(void) { return 1000; }
static Slot *slot_for(int src, int id) { (void)src; for (int i = 0; i < COOP_MAX_PLAYERS; i++) if (slots[i].net_id == id) return &slots[i]; return NULL; }
static void away_claimed(int a, uint32_t b, uint32_t d) { (void)a, (void)b, (void)d; }
static void left_claimed(Cpu *c, Slot *s, uint64_t w, uint32_t n, uint32_t m) { (void)c, (void)s, (void)w, (void)n, (void)m; }
static void left_gone(Cpu *c, Slot *s, uint32_t n) { (void)c, (void)s, (void)n; gone_calls++; }
static void away_take(Cpu *c, Slot *s, uint32_t n) { (void)c, (void)s, (void)n; }
int coop_rd(uint64_t a, void *out, size_t n) { if (a < 0x10000) return 0; memcpy(out, (void *)(uintptr_t)a, n); return 1; }
uint64_t coop_rd_ptr(uint64_t a) { uint64_t v = 0; coop_rd(a, &v, 8); return v; }
static uint64_t coop_actor_comps(uint64_t a) { return a ? coop_rd_ptr(a + 0x228) : 0; }   // (as coop_game.h)
void mem_guest_write(uint64_t a, const void *p, size_t n) { memcpy((void *)(uintptr_t)a, p, n); }
const char *coop_actor_name(uint64_t a, char *b, size_t n) { (void)a; snprintf(b, n, "child"); return b; }
#define COOP_ACTOR_STATE 0x24
static int prop_tick, held_here, taken_by, del_n;
static int obj_tick(void) { return prop_tick; }   // (as coop_objects.c)
static uint64_t del_a;
int coop_held_here(uint64_t a) { (void)a; return held_here; }
static int fuse_busy(uint64_t a) { (void)a; return 0; }
static int in_my_gear(uint64_t a) { (void)a; return 0; }
uint64_t coop_enemy_hand_holder(uint64_t a) { (void)a; return 0; }
int coop_obj_ident(uint64_t a, int *owner, uint32_t *id) { (void)a; *id = 5, *owner = taken_by; return taken_by != 0; }
void coop_deleted_here(uint64_t a) { (void)a; }
static int coop_players_gone_delete(Cpu *c, uint64_t a, const char *why) { (void)c, (void)why; del_n++, del_a = a; return 1; }
static uint32_t coop_actor_id(uint64_t a) { uint32_t g = 0; return a && coop_rd(a + 0x10, &g, 4) ? g : 0; }
static int coop_actor_live(uint64_t a) { int32_t st = 0; return a && coop_rd(a + 0x24, &st, 4) && st >= 2 && st <= 6; }
#define COOP_OBJ_KEYED 0x80000000u
#define COOP_OBJ_CUT 64
#define COOP_OBJ_FUSED 4   // (as coop_state.h)
#define GLOG_N 8
#define GLOG_PER_SENDER 600   // (as coop_destroys.c)
#define GLOG_BACK_NS 30000000000ull   // (as coop_destroys.c)
#ifdef OLD
typedef struct { CoopObj o, pc[2]; uint8_t used, npc, here; uint32_t life, seq; uint64_t done_ns; } GLog;
#else
typedef struct { CoopObj o, pc[2]; uint8_t used, npc, here, back; uint32_t life, seq; uint64_t done_ns; } GLog;
#endif
static uint32_t glog_seq, glog_from_n[COOP_MAX_PLAYERS + 1], glog_from_life, n_gl_refused, n_gl_capped, n_gl_old;
#define atomic_fetch_add(p, n) (*(p) += (n))
static uint32_t en_life_no(void) { return 3; }
static int obj_finite(const CoopObj *o) { (void)o; return 1; }
static int glog_name_ok(const CoopObj *o) { (void)o; return 1; }
int coop_korok_piece(const char *n, const float p[3]) { (void)n, (void)p; return 0; }
#include SRC

static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static void tell(int from, int what, uint64_t w, uint32_t n) {
    CoopObj o;
    Cpu c;
    memset(&o, 0, sizeof o);
    o.id = 1, o.flags = (uint8_t)what;
    memcpy(&o.pos[0], &n, 4), memcpy(&o.q[0], &w, 8);
    left_msg(&c, &o, from);
}
int main(void) {
    slots[0] = (Slot){1, SRC_NET, 2}, slots[1] = (Slot){1, SRC_NET, 3};
    tell(2, LEFT_HELLO, 22, 0), tell(3, LEFT_HELLO, 33, 0);
    want(obj_peer[0].world == 22 && obj_peer[1].world == 33, "each states their own world");
    slots[0].state = FREE, slots[0].net_id = 0, left_[0].st = 2, left_[0].w = 22, left_[0].n = 7;   // (player 2 left: a drop of theirs is kept)
    tell(3, LEFT_HELLO, 22, 0);
    tell(3, LEFT_GONE, 22, 7);
    want(obj_peer[1].world == 33 && gone_calls == 0, "a player here cannot state a gone player's, nor end what is kept of theirs");
    slots[0] = (Slot){1, SRC_NET, 2}, obj_peer[0].world = 0;
    tell(2, LEFT_HELLO, 22, 0), tell(2, LEFT_GONE, 22, 7);
    want(obj_peer[0].world == 22 && gone_calls == 1, "the one who comes back states theirs, and it counts");
#ifndef NO_gone_children
    static uint8_t actor[0x400], comps[0x400], comp[0x40], list[0x60], hold[0x60], ch[0x400], chcomps[0x400], dc[0x40];
#define P(x) ((uint64_t)(uintptr_t)(x))
    uint64_t v;
    int32_t n = 1;
    uint32_t id = 9;
    uint16_t w = 0x10, w2 = 0;
#define PUT(m, off, val) (v = (val), memcpy((m) + (off), &v, 8))
    PUT(actor, 0x228, P(comps)), PUT(comps, 0x118, P(comp)), PUT(comp, 0x38, P(list)), memcpy(comp + 0x30, &n, 4);
    PUT(list, 8, P(hold)), memcpy(list + 0x10, &id, 4), PUT(hold, 0x40, P(ch)), memcpy(hold + 0x48, &id, 4);
    PUT(ch, 0x228, P(chcomps)), PUT(chcomps, 0x1c8, P(dc)), memcpy(dc + 0x2c, &w, 2);
    gone_children(P(actor), "BeeHome");
    memcpy(&w2, dc + 0x2c, 2);
    want(w2 == 0x12, "a child's death is not recorded");
    uint32_t other = 10;
    memcpy(hold + 0x48, &other, 4), memcpy(dc + 0x2c, &w, 2);
    gone_children(P(actor), "BeeHome");
    memcpy(&w2, dc + 0x2c, 2);
    want(w2 == 0x10, "what is no child of it any more is left");
#ifndef NO_gone_kids_answer
    static int32_t st = 4;
    static uint32_t no = 77;
#define AGAIN(s_, n_) (st = (s_), no = (n_), w = 0x10, memcpy(dc + 0x2c, &w, 2), memcpy(hold + 0x48, &id, 4), memcpy(ch + 0x24, &st, 4), memcpy(ch + 0x10, &no, 4), gone_children(P(actor), "BeeHome"))
#define BIT() (memcpy(&w2, dc + 0x2c, 2), w2)
    AGAIN(4, 77), gone_kids_answer(0, 100);
    want(BIT() == 0x10, "a refused delete: its kill is recorded as before");
    AGAIN(4, 77), gone_kids_answer(1, 100), gone_kids_tick(160);
    want(BIT() == 0x12, "a delete that was taken: not recorded a second on");
    gone_kids_tick(220);
    want(BIT() == 0x10, "it lives two seconds after: recorded again");
    AGAIN(4, 77), gone_kids_answer(1, 100), st = 11, memcpy(ch + 0x24, &st, 4), gone_kids_tick(220);
    want(BIT() == 0x12, "it died with it: left");
    AGAIN(4, 77), gone_kids_answer(1, 100), no = 78, memcpy(ch + 0x10, &no, 4), gone_kids_tick(220);
    want(BIT() == 0x12, "another actor at its address: left");
    w = 0x12, st = 4, memcpy(dc + 0x2c, &w, 2), memcpy(ch + 0x24, &st, 4), gone_children(P(actor), "BeeHome"), gone_kids_answer(0, 300);
    want(BIT() == 0x12, "one whose kill was recorded already keeps it");
#else
    want(0, "the bit is taken back (no such function)");
#endif
#else
    want(0, "a child's death is not recorded (no such function)");
#endif
    {
        CoopObj o;
        memset(&o, 0, sizeof o);
        o.id = COOP_OBJ_KEYED | 9, o.flags = COOP_OBJ_CUT, snprintf(o.name, sizeof o.name, "Obj_TreeConifer_A_L_01");
        glog_add_locked(&o, 1, 0, 1);
#ifdef OLD
        glog[0].used = 0;   // (grown back: the entry was dropped)
#else
        glog[0].back = 1;
#endif
        glog_add_locked(&o, 0, 2, 0);
        int again = 0;
        for (int i = 0; i < GLOG_N; i++) {
            int b = 0;
#ifndef OLD
            b = glog[i].back;
#endif
            again |= glog[i].used && !glog[i].here && !b;
        }
        want(!again, "a tree that grew back here: a catch-up that has it as gone does not fell it");
        glog_add_locked(&o, 0, 2, 1);
        want(glog[0].used && !glog[0].here, "told now that it was cut: taken");
    }
#if !defined NO_trunk_tick && !defined OLD
    static uint8_t trunk[0x400];
    Cpu c;
    int32_t s4 = 4;
    uint32_t tno = 55;
#define CUT() (memcpy(trunk + 0x24, &s4, 4), memcpy(trunk + 0x10, &tno, 4), my_trunks[0].a = P(trunk), my_trunks[0].no = tno, my_trunks[0].key = 0x77, my_trunks[0].tick = prop_tick)
#define TICKS(n_) (prop_tick += (n_), trunk_tick(&c))
#define NEW() (memset(my_trunks, 0, sizeof my_trunks), memset(cut_in, 0, sizeof cut_in), prop_tick += 1000, del_n = 0, held_here = 0, taken_by = 0)
    // (this game is player 1: the other's number is never the lower one)
    NEW(), CUT(), TICKS(20), trunk_note(0x77, 2, 0), TICKS(1);
    want(del_n == 0, "cut here, then told of a higher player's cut: this game's trunk stays");
    NEW(), CUT(), TICKS(20), trunk_note(0x77, 2, 1), TICKS(1);
    want(del_n == 1 && del_a == P(trunk), "cut here, then told of an enemy's pull: this game's trunk goes");
    NEW(), trunk_note(0x77, 2, 1), TICKS(1), CUT(), TICKS(1);
    want(del_n == 1, "told of the pull, then the cut here: it goes");
    NEW(), trunk_note(0x77, 0, 0), TICKS(1), CUT(), TICKS(1);
    want(del_n == 1, "told of a lower player's cut, then the cut here: it goes");
    TICKS(1), TICKS(100);
    want(del_n == 1, "once");
    NEW(), CUT(), held_here = 1, trunk_note(0x77, 2, 1), TICKS(1), held_here = 0, TICKS(1);
    want(del_n == 0, "one that is held stays, let go or not");
    NEW(), CUT(), taken_by = 3, trunk_note(0x77, 2, 1), TICKS(1);
    want(del_n == 0, "one another player has taken over stays");
    NEW(), CUT(), tno = 56, memcpy(trunk + 0x10, &tno, 4), trunk_note(0x77, 2, 1), TICKS(1);
    want(del_n == 0, "one cut on, another actor at its address: nothing");
    NEW(), CUT(), trunk_note(0x78, 2, 1), TICKS(1);
    want(del_n == 0, "another tree's: stays");
    NEW(), trunk_note(0x77, 2, 1), TICKS(301), CUT(), TICKS(1);
    want(del_n == 0, "six seconds apart: two cuts of a tree that came back");
#else
    want(0, "of two trunks of one tree one goes (no such function)");
#endif
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
