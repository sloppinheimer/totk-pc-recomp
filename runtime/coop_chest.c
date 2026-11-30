// Co-op: a chest an enemy dropped (a boss's death chests: the Molduga's TBox_Field_Iron_Sandworm), in every game, opened
// once (docs/coop/PLAN.md "A boss's death chests in both games, opened once").
//
// The game makes such a chest as one of its dropper's drops, with an instance-parameter list naming its drop table
// (Drop__DropTable; main+0x1c78060). The chest decides its content once, as its AI starts (TreasureBox.module's local
// module): from that table when it is set, else its Drop__DropActor, else its DefaultDropActorName. Opening it plays
// the event DmF_SY_Treasurebox, whose trigger EventTriggerTreasureBoxOpened sets the actor blackboard's IsOpened; while
// that is set the chest shows opened and offers no prompt. [read: the actor packs and the AI graphs; Ghidra]
//
// - The owner (the game whose enemy dropped it; the object mirror sends it as a made drop, coop_players.c) reads the
//   chest's two instance strings from its blackboard and sends them with its opened state in a chest record: an OBJS
//   packet of kind 4, a CoopObj per chest (name: the table, a 0, the drop actor; flags bit 0 opened, bits 4..7 the
//   player who opened it; pos[0]'s bits the owner's number), once a second and at once when it changes.
// - The other games make their copy only once that record is in (coop_chest_known), with the same instance list
//   (coop_chest_create), so the copy's content comes from the same table. Its own roll: the owner's roll lives in the
//   graph's own blackboard, not read here.
// - The game whose player opens a chest (its IsOpened set by its own event, not by this file) is that chest's opener.
//   A copy's opener tells the owner (a record with flags bit 1, a claim, again each half second until the owner's
//   record says opened). The owner takes the first opener, sets its own chest opened, and its record sets every copy
//   opened. A later opener is logged as "opened twice": the press race (IsOpened is set inside the event, after the
//   press), left open in PLAN.md.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "coop_game.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"

#define CHEST_N 32
#define KIND_CHEST 4           // the OBJS packet's header word 1 (coop_players.c objs_receive)
#define F_OPENED 1             // record: the chest is opened (its opener in bits 4..7)
#define F_CLAIM 2              // claim: this player's game opened its copy of the owner's chest
#define IS_OPENED 0xbf903519u  // murmur3 of "IsOpened", the actor blackboard's bool (TreasureBox BlackboardParamTable)
#define BB_BOOLS 0x198
#define BB_SET_BOOL 0xb37cc0   // the game's bool setter (bb, index, &value)

typedef struct {
    int owner;          // the owner's player number (this game's own: coop_net_id())
    uint32_t id;        // the owner's object number for it (CoopObj.id)
    uint64_t actor;     // this game's chest (the owner's own, or the copy), 0 none yet
    uint32_t gen;       // its +0x10: another value there is another chest in its memory
    char name[48];      // its actor name
    char table[32], drop[48];   // its instance strings, as the owner's chest has them
    uint8_t opened, by; // opened, and by which player
    uint8_t wrote;      // (a copy, or the owner's on a claim) IsOpened set here by this file, not by its own event
    uint8_t claim;      // (a copy) this game's player opened it; claimed until the owner's record says opened
    uint32_t sent, last;   // frames: the last record or claim sent; the last record heard (a copy)
} Chest;
static Chest chests[CHEST_N];

int coop_chest_name(const char *nm) { return nm && !strncmp(nm, "TBox_", 5); }

static Chest *find(int owner, uint32_t id) {
    for (int i = 0; i < CHEST_N; i++) if (chests[i].owner == owner && chests[i].id == id && chests[i].id) return &chests[i];
    return NULL;
}
static Chest *slot_for(int owner, uint32_t id) {
    Chest *e = find(owner, id);
    if (e) return e;
    uint32_t now = coop_sess_frame_no();
    int f = -1;
    for (int i = 0; i < CHEST_N && f < 0; i++) if (!chests[i].id) f = i;
    for (int i = 0; i < CHEST_N && f < 0; i++) if (!chests[i].actor && now - chests[i].last > 60 * 600) f = i;   // (a copy unheard for 10 minutes)
    if (f < 0) return NULL;
    memset(&chests[f], 0, sizeof chests[f]);
    chests[f].owner = owner, chests[f].id = id;
    return &chests[f];
}

// An actor's blackboard ([[[actor+0x228]+0]+0x10], as coop_ctn.c actor_bb).
static uint64_t chest_bb(uint64_t a) {
    uint64_t t = a ? coop_rd_ptr(a + 0x228) : 0, c0 = t ? coop_rd_ptr(t) : 0;
    return c0 ? coop_rd_ptr(c0 + 0x10) : 0;
}
// One of its instance strings, as the drop-table node reads Drop__DropTable (main+0x2624df0, by main+0x9f7a78 and
// main+0xd34164): the blackboard's string names at [bb+8] (count [bb+0]), their values at [bb+0x18] (count [bb+0x10]),
// a char pointer each. "" when not there.
static void bb_string(uint64_t a, const char *key, char *out, int n) {
    out[0] = 0;
    uint64_t bb = chest_bb(a), names = bb ? coop_rd_ptr(bb + 8) : 0, vals = bb ? coop_rd_ptr(bb + 0x18) : 0;
    int32_t cnt = 0, vcnt = 0;
    if (!names || !vals || !coop_rd(bb, &cnt, 4) || !coop_rd(bb + 0x10, &vcnt, 4) || cnt <= 0 || cnt > 256) return;
    for (int i = 0; i < cnt && i < vcnt; i++) {
        char nm[64] = "";
        uint64_t np = coop_rd_ptr(names + 8ull * (uint64_t)i);
        if (!np || !coop_rd(np, nm, sizeof nm - 1) || strcmp(nm, key)) continue;
        uint64_t vp = coop_rd_ptr(vals + 8ull * (uint64_t)i);
        if (vp && coop_rd(vp, out, (size_t)n - 1)) out[n - 1] = 0;
        else out[0] = 0;
        return;
    }
}
// The bool IsOpened: its index in the blackboard's bools (+0x198: count +0, values +8, a hash table +0x30 of
// {u32 hash, s32 index} of size +0x3c, looked up from hash % size on), -1 when the chest has none.
static int opened_index(uint64_t bb) {
    uint64_t tab = bb ? coop_rd_ptr(bb + BB_BOOLS + 0x30) : 0;
    int32_t size = 0, count = 0;
    if (!tab || !coop_rd(bb + BB_BOOLS + 0x3c, &size, 4) || !coop_rd(bb + BB_BOOLS, &count, 4) || size <= 0 || size > 4096) return -1;
    uint32_t at = IS_OPENED % (uint32_t)size;
    for (int i = 0; i < size; i++, at = (at + 1) % (uint32_t)size) {
        struct { uint32_t hash; int32_t index; } e;
        if (!coop_rd(tab + 8 * (uint64_t)at, &e, 8) || !e.hash) return -1;
        if (e.hash == IS_OPENED) return e.index >= 0 && e.index < count ? e.index : -1;
    }
    return -1;
}
static int is_opened(uint64_t a) {   // 1 opened, 0 not, -1 not readable
    uint64_t bb = chest_bb(a);
    int ix = opened_index(bb);
    uint64_t vals = ix >= 0 ? coop_rd_ptr(bb + BB_BOOLS + 8) : 0;
    uint8_t b = 0;
    if (!vals || !coop_rd(vals + (uint64_t)ix, &b, 1)) return -1;
    return b != 0;
}
static void set_opened(Cpu *c, uint64_t a) {
    uint64_t bb = chest_bb(a);
    int ix = opened_index(bb);
    static uint8_t one = 1;
    if (ix >= 0) coop_guest_call(c, MOD_MAIN_BASE + BB_SET_BOOL, bb, (uint64_t)ix, (uint64_t)(uintptr_t)&one, 0);
}
static uint32_t gen_of(uint64_t a) { uint32_t g = 0; return a && coop_rd(a + 0x10, &g, 4) ? g : 0; }
// Still that chest: the same name and id, not going away.
static int alive(const Chest *e) {
    char nm[48];
    int32_t st = 0;
    return e->actor && e->gen && gen_of(e->actor) == e->gen && coop_actor_name(e->actor, nm, sizeof nm) && !strcmp(nm, e->name) &&
           coop_rd(e->actor + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6;
}

static void send_one(const Chest *e, uint8_t flags) {
    CoopObj o;
    memset(&o, 0, sizeof o);
    o.id = e->id;
    size_t lt = strlen(e->table), room = sizeof o.name - 1;
    if (lt > room) lt = room;
    memcpy(o.name, e->table, lt);
    if (lt + 1 < room) snprintf(o.name + lt + 1, room - lt - 1, "%s", e->drop);
    o.flags = flags;
    uint32_t owner = (uint32_t)e->owner;
    memcpy(&o.pos[0], &owner, 4);
    uint8_t pk[4 + sizeof o];
    uint16_t h[2] = {1, KIND_CHEST};
    memcpy(pk, h, 4), memcpy(pk + 4, &o, sizeof o);
    coop_net_objs_send(pk, (int)sizeof pk);
}
static uint8_t record_flags(const Chest *e) { return (uint8_t)((e->opened ? F_OPENED : 0) | (e->by << 4)); }

// (the owner) a chest of this game's, made as an enemy's drop and sent under number id (coop_players.c)
void coop_chest_own(uint64_t a, uint32_t id) {
    int me = coop_net_id();
    Chest *e = me ? slot_for(me, id) : NULL;
    if (!e) return;
    e->actor = a, e->gen = gen_of(a);
    coop_actor_name(a, e->name, sizeof e->name);
    bb_string(a, "Drop__DropTable", e->table, sizeof e->table);
    bb_string(a, "Drop__DropActor", e->drop, sizeof e->drop);
    int op = is_opened(a);
    rt_log("coop: chest: %s (number %u) is this game's, dropped by an enemy: sent with its table \"%s\", drop actor \"%s\"; opened %d",
           e->name, id, e->table, e->drop, op);
    e->sent = coop_sess_frame_no() - 60;   // (its record at the next tick)
}

// A chest's record goes to another owner and number: its owner left and this game took it over, or it is a copy of
// another's again (coop_players.c "What a leaving player's enemies dropped"). What it holds and whether it is opened stay:
// its content is the one this game's chest decided as its AI started, from the same table (the owner's own roll is in
// its graph and is not read; the same thing where a Drop__DropActor names it). owner 0: this game's, in no session now.
void coop_chest_move(int owner, uint32_t id, int to_owner, uint32_t to_id) {
    Chest *e = find(owner, id), *o = find(to_owner, to_id);
    if (!e) return;
    int me = coop_net_id(), claim = e->claim;
    if (o && o != e) memset(o, 0, sizeof *o);
    e->owner = to_owner, e->id = to_id, e->wrote = e->opened;
    e->last = to_owner && to_owner != me ? coop_sess_frame_no() : 0, e->sent = coop_sess_frame_no() - 60;
    if (to_owner == me || !to_owner) {   // (this game's now: what its player opened is opened, by whom was first)
        if (!e->opened && (claim || is_opened(e->actor) == 1)) e->opened = 1, e->by = (uint8_t)me;
        e->claim = 0;
    } else if (e->opened && e->by == me) e->claim = 1;   // (told to its owner, if it does not know)
    rt_log("coop: chest: %s (player %d's number %u) is player %d's now (number %u), opened %d by player %d", e->name, owner, id, to_owner, to_id, e->opened, e->by);
}
// (another game) whether its record for (owner, id) is in: the mirror makes no copy of a chest before it
int coop_chest_known(int owner, uint32_t id) {
    const Chest *e = find(owner, id);
    return e && e->last;
}

// (another game) its copy, made with the owner's instance list. The list as the drop builds it on its stack
// (main+0x1c78060) and main+0x59ec50 reads it: capacity at +0 (32), the entries at [+8], the count at +0x10; a 200-byte
// entry: type at +0 (1 a string), the name's pointer at +8 and capacity at +0x10, the name at +0x14, a string value's
// pointer at +0x98.
typedef struct {
    uint32_t type, pad0;
    uint64_t name_p;
    int32_t cap;
    char name[0x80];
    uint8_t pad1[0x98 - 0x14 - 0x80];
    uint64_t value;
    uint8_t rest[200 - 0xa0];
} Param;
_Static_assert(sizeof(Param) == 200, "an instance parameter is 200 bytes");
typedef struct { uint32_t cap, pad0; uint64_t entries; uint32_t count, pad1; Param e[32]; } Params;
static void param_add(Params *l, const char *key, const char *val) {
    Param *p = &l->e[l->count++];
    memset(p, 0, sizeof *p);
    p->type = 1, p->cap = (int32_t)sizeof p->name, p->name_p = (uint64_t)(uintptr_t)p->name;
    snprintf(p->name, sizeof p->name, "%s", key);
    p->value = (uint64_t)(uintptr_t)val;
}
int coop_chest_create(Cpu *c, int owner, uint32_t id, const char *name, const float pos[3], const float rot[9], uint8_t *handle) {
    Chest *e = find(owner, id);
    if (!e || !e->last) return 0;
    static _Alignas(16) Params l;
    memset(&l, 0, offsetof(Params, e));
    l.cap = 32, l.entries = (uint64_t)(uintptr_t)l.e;
    if (e->table[0]) param_add(&l, "Drop__DropTable", e->table);
    if (e->drop[0]) param_add(&l, "Drop__DropActor", e->drop);
    snprintf(e->name, sizeof e->name, "%s", name);
    e->actor = 0, e->wrote = 0;   // (a claim still unanswered is kept: this game's player opened it)
    return coop_request_create_params(c, name, pos, rot, handle, l.count ? (uint64_t)(uintptr_t)&l : 0);
}
// (another game) its copy is in the world
void coop_chest_copy_made(int owner, uint32_t id, uint64_t a) {
    Chest *e = find(owner, id);
    if (!e) return;
    e->actor = a, e->gen = gen_of(a);
    char t[32], d[48];
    bb_string(a, "Drop__DropTable", t, sizeof t);
    bb_string(a, "Drop__DropActor", d, sizeof d);
    rt_log("coop: chest: the copy of player %d's %s (number %u) made: its table \"%s\" (the owner's \"%s\"), drop actor \"%s\" (the owner's \"%s\"); the owner's says opened %d",
           owner, e->name, id, t, e->table, d, e->drop, e->opened);
}

// A record or a claim from player from (coop_players.c objs_receive, kind 4)
void coop_chest_receive(Cpu *c, const CoopObj *o, int from) {
    int me = coop_net_id();
    uint32_t owner = 0;
    memcpy(&owner, &o->pos[0], 4);
    if (from < 1 || from > COOP_MAX_PLAYERS || !me || !o->id) return;
    if (o->flags & F_CLAIM) {   // (to the owner) player from opened its copy of this game's chest
        if ((int)owner != me) return;
        Chest *e = find(me, o->id);
        if (!e) return;
        if (!e->opened) {
            e->opened = 1, e->by = (uint8_t)from, e->wrote = 1, e->sent = coop_sess_frame_no() - 60;
            if (alive(e)) set_opened(c, e->actor);
            rt_log("coop: chest: player %d opened its copy of this game's %s (number %u) first: this game's set opened", from, e->name, o->id);
        } else if (e->by != from) {
            static int said;
            if (said++ < 20) rt_log("coop: chest: player %d opened its copy of this game's %s (number %u) after player %d did: opened twice (each was given its content)", from, e->name, o->id, e->by);
        }
        return;
    }
    if ((int)owner != from) return;   // (a record comes from its owner only)
    Chest *e = slot_for(from, o->id);
    if (!e) return;
    char nm[sizeof o->name];
    memcpy(nm, o->name, sizeof nm), nm[sizeof nm - 1] = 0;
    snprintf(e->table, sizeof e->table, "%s", nm);
    size_t lt = strlen(nm);
    e->drop[0] = 0;
    if (lt + 1 < sizeof nm) snprintf(e->drop, sizeof e->drop, "%s", nm + lt + 1);
    int was = e->opened;
    e->opened = (o->flags & F_OPENED) != 0, e->by = (uint8_t)(o->flags >> 4);
    if (!e->last) rt_log("coop: chest: player %d's chest record (number %u): table \"%s\", drop actor \"%s\", opened %d", from, o->id, e->table, e->drop, e->opened);
    e->last = coop_sess_frame_no();
    if (e->opened && !was) {
        if (e->claim && e->by != me) rt_log("coop: chest: player %d's chest (number %u) was opened by player %d before this game's claim: opened twice (each was given its content)", from, o->id, e->by);
        else rt_log("coop: chest: player %d's chest (number %u) is opened (by player %d)", from, o->id, e->by);
    }
}

// Each frame (coop_players.c, the mirror's tick): the owner's chests watched and stated, the copies set and watched.
void coop_chest_tick(Cpu *c) {
    int me = coop_net_id();
    uint32_t now = coop_sess_frame_no();
    if (!me) return;
    for (int i = 0; i < CHEST_N; i++) {
        Chest *e = &chests[i];
        if (!e->id) continue;
        if (!e->owner) e->owner = me;   // (taken over between two sessions)
        int live = alive(e);
        if (e->owner == me) {
            int coop_away_has(uint32_t id);   // (coop_players.c: unloaded here, its taker not known yet: its record goes on)
            if (!live && coop_away_has(e->id)) {
                if (now - e->sent >= 60) e->sent = now, send_one(e, record_flags(e));
                continue;
            }
            if (!live) {   // (gone here: the mirror says it gone to the others)
                rt_log("coop: chest: this game's %s (number %u) is gone (opened %d, by player %d)", e->name, e->id, e->opened, e->by);
                memset(e, 0, sizeof *e);
                continue;
            }
            int op = is_opened(e->actor);
            if (op == 1 && !e->opened) {
                e->opened = 1, e->by = (uint8_t)me, e->sent = now - 60;
                rt_log("coop: chest: this game's player opened this game's %s (number %u)", e->name, e->id);
            } else if (op == 0 && e->opened) set_opened(c, e->actor);   // (opened elsewhere: kept so)
            if (now - e->sent >= 60) e->sent = now, send_one(e, record_flags(e));
            continue;
        }
        if (!live) { e->actor = 0; continue; }   // (no copy here now; made again with the record when the mirror asks)
        int op = is_opened(e->actor);
        if (e->opened && op == 0) {
            set_opened(c, e->actor), e->wrote = 1;
            rt_log("coop: chest: the copy of player %d's %s (number %u) set opened, as its owner's (opened by player %d)", e->owner, e->name, e->id, e->by);
        } else if (op == 1 && !e->opened && !e->wrote && !e->claim) {
            e->claim = 1, e->sent = now - 30;
            rt_log("coop: chest: this game's player opened the copy of player %d's %s (number %u): told to its owner", e->owner, e->name, e->id);
        }
        if (e->claim && !(e->opened && e->by == me) && now - e->sent >= 30) {
            e->sent = now;
            if (!e->opened) send_one(e, F_CLAIM);
        }
    }
}
