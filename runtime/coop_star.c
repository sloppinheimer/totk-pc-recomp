// Co-op: a shooting star that has landed, and its Star Fragment, for every player (docs/coop/sky-drops.md "Shooting stars").
// The star itself (one game rolls it, the others hold theirs, its copy) is coop_enemy_fx.c "The shooting stars".
//
// What the game does [read: Ghidra and the code of 1.4.3, 2026-11-30]:
// - The star object O = [world+0x230] (the roll's x0, main+0x62a574) has the stage of its star at +9 (1 flying; 2, 3, 4
//   given up: too near a wall, forbidden ground, off the map; 5 not seen; 6 landed; 7 waiting; 8 reached; 9 its time is
//   over) and this game's Link's place at +0x20 (x) and +0x28 (z), which the roll writes each frame.
// - ExecuteShootingStar (main+0x2454f04) keeps the landing in game data (main+0x21c2cf0) only when the star stood in the
//   camera's view for over 0.2 of its flight; else stage 5, and it goes with no drop.
// - ExecuteShootingStarBrightTower (main+0x245582c, update main+0x2455a08) then shows the tower of light and waits. Link
//   within 25 m of it (x and z): the landing is cleared (main+0x21c288c), and the star dies, whose drop is the fragment. Its
//   time over, or the kept landing another: it goes, with no drop.
// So the fragment is made when the Link of the game that runs the star comes to it, and by nobody else: the other player,
// coming alone, stood at a star that did nothing. And what that Link left lying went with its area.
//
// What this does. One record a star, known to every game (ENM_STARFRAG), with who holds it:
// - WAITS: landed, its holder's game runs it. The others show the tower on their copy (the node that emits it runs in
//   the holder's game alone). Another player's Link within 25 m of it and the holder's own not: the holder ends its star
//   as the game does, but for the drop: the landing cleared, the actor deleted, the record DUE.
// - DUE: a fragment nobody has. The game whose Link has stood within NEAR_M of it for SETTLE_NS makes it there as a drop
//   of its own (the lowest player number, when two are near), and holds it.
// - LIES: its holder's game has the fragment as its made object; the others have the mirror's copies. Taken over by
//   another game (its owner left or travelled off: coop_players.c; lifted there): that game holds it from then on. Gone
//   with no pick-up and taken over by nobody: DUE again, so it is there for whoever comes, all the session. Picked up or
//   broken is told by the fragment's own delete (coop_star_deleted), whatever the object mirror knows of it.
// - GONE: picked up, fused, broken, or the star's time was over. No game makes it again.
// A change is told with a number one higher than the last (rev); the higher counts, of two alike the further state, then
// the lower holder. A game whose own fragment a change leaves without its holding deletes it: one at a time.
// A holder that is no longer here for LEFT_NS, and whose fragment nobody took over, leaves it DUE.
// A record is named by its maker's world (a number a process draws, coop_players.c) and a count, so a rejoin's player
// number means nothing here. What is received is checked: sender, size, state, holder, a finite place, NEW_MAX new ones a
// sender; a record only says where this game makes one Star Fragment, at most MAKES_MAX times.
// A waiting star whose actor is gone (its holder travelled or loaded) waits on while the game still keeps its landing
// (main+0xc193fc), since the game makes it again from that; whoever comes to it then gets the fragment.
// Another session: what another game held is forgotten (the players met there tell theirs); this game's own stays its own.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "coop_ctr.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"
#include "layout.h"
#include "platform/platform.h"

#define STAR_N 64
#define NEW_MAX 64
#define MAKES_MAX 5
#define REACH_M 25.0f       // (the game's own: 625.0 squared at main+0x2d02188)
#define NEAR_M 100.0f       // (as far as a drop at rest is sent)
#define HERE_M 8.0f
#define SETTLE_NS 1500000000ull
#define LOST_NS 3000000000ull
#define LEFT_NS 6000000000ull
#define MAKE_WAIT_NS 10000000000ull
#define STAR_NAME "FldObj_ShootingStar"
#define FRAG_NAME "Item_Ore_J"
#define CLEAR_LANDING 0x21c288c
#define KEPT_LANDING 0xc193fc   // (O, its place, its direction: 1 with a landing kept in game data)
#define EMIT_BY_KEY 0x6d24a4   // (XLink component [comps+0x68], &key, two handles, 2: effect and sound)
enum { S_NONE, S_WAITS, S_DUE, S_LIES, S_GONE };
static const char *const state_name[] = {"-", "waits", "due", "lies", "gone"};
typedef struct { uint64_t w; uint32_t n, rev; uint8_t state, holder, pad[2]; float pos[3]; } MStar;
typedef struct {
    MStar m;                    // what every game knows
    uint64_t actor;             // this game's own: the waiting star, or the fragment it holds (own_at for the fragment)
    uint32_t gen, num;          // its id, and its number as this game's made object
    uint64_t gone_ns, near_ns, left_ns, due_ns;
    uint64_t tower;             // (a copy's) the star this game shows the tower on
    uint32_t tower_gen;
    int makes;
} Star;
static Star star[STAR_N];
static int tick_id;   // this player's number, read once a tick: the net thread can end the session in the middle of one, and no record is told as player 0's
static PlatMutex slk = PLAT_MUTEX_INIT;   // star: phase 0's tick, and what the players' tick tells (coop_star_dropped, coop_star_taken_over)
static MStar inbox[STAR_N * 2];
static uint8_t inbox_from[STAR_N * 2];
static int inbox_n;
static PlatMutex lk = PLAT_MUTEX_INIT;   // inbox, and snap (the burst's, sent from another thread)
static MStar snap[STAR_N];
static int snap_n;
static uint32_t from_n[COOP_MAX_PLAYERS + 1];
static _Atomic uint64_t star_obj;        // (the roll's x0)
static _Atomic uint32_t n_wait, n_ended, n_tower, n_due, n_made, n_lies, n_gone, n_heard, n_refused, n_deleted, n_notseen;

int coop_star_on(void);                                                    // coop_enemy_fx.c
uint64_t coop_made_named(const char *nm);                                  // coop_players.c: this game's made object of that name
uint64_t coop_mirror_named(const char *nm, const float p[3], float m);     // coop_players.c: another game's, its copy here
int coop_drop_taken(uint32_t n);                                           // coop_players.c: this game's drop n was picked up or broken
int coop_away_has(uint32_t id);                                            // coop_players.c: unloaded here, not yet another's
uint64_t coop_left_world(void);                                            // coop_players.c
uint32_t coop_net_session(void);                                           // coop_net.c: another number, another session
int coop_obj_ident(uint64_t a, int *owner, uint32_t *id);                  // coop_players.c
int coop_fuse_mine(uint64_t a);
void coop_deleted_here(uint64_t a);
void coop_enemy_loot_note_drop(const char *nm, uint64_t dropper, const float at[3]);
uint16_t coop_map_here(void);

void coop_star_object(uint64_t o) { atomic_store_explicit(&star_obj, o, memory_order_relaxed); }   // (the roll's hook)
static uint32_t id_of(uint64_t a) { uint32_t g = 0; return a && coop_rd(a + 0x10, &g, 4) ? g : 0; }
static float d2_of(const float a[3], const float b[3]) { float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2]; return x * x + y * y + z * z; }
static float xz2(const float a[3], const float b[3]) { float x = a[0] - b[0], z = a[2] - b[2]; return x * x + z * z; }
static int alive(uint64_t a, uint32_t gen, const char *nm) {
    int32_t st = 0;
    char n[48];
    return a && id_of(a) == gen && coop_rd(a + COOP_ACTOR_STATE, &st, 4) && st >= 2 && st <= 6 && !strcmp(coop_actor_name(a, n, sizeof n), nm);
}
// This game's own fragments, for the delete request's hook (any thread): reason 0, not this code's, is a pick-up's or a
// break's. A fragment this game took over, or made and not numbered yet, is in no list of drops (coop_drop_taken).
static struct { _Atomic uint64_t a; _Atomic uint32_t id; _Atomic uint8_t went; } own_at[STAR_N];
static void own_put(Star *s, uint64_t a) {
    int i = (int)(s - star);
    s->actor = a, s->gen = id_of(a);
    atomic_store(&own_at[i].went, 0), atomic_store(&own_at[i].id, s->gen), atomic_store(&own_at[i].a, a);
}
static int own_went(const Star *s) { return atomic_load(&own_at[s - star].went); }
void coop_star_deleted(uint64_t a, uint32_t reason, int ours) {   // (coop_players.c coop_players_drop_deleted)
    for (int i = 0; a && i < STAR_N; i++) {
        if (atomic_load_explicit(&own_at[i].a, memory_order_relaxed) != a || atomic_load(&own_at[i].id) != id_of(a)) continue;
        // (said with its reason, and its death's kind below: the record of a play has no other word on whether one that is gone
        // with a Link at it was picked up or lost)
        rt_log("coop: star: this game's own fragment %llx: its delete is asked, reason %u, %s", (unsigned long long)a, reason, ours ? "by the co-op code" : "by the game");
        if (!reason && !ours) atomic_store(&own_at[i].went, 1);
    }
}
void coop_star_death(uint64_t a, uint32_t kind) {   // (coop_players.c coop_players_death_seen, any thread)
    for (int i = 0; a && i < STAR_N; i++)
        if (atomic_load_explicit(&own_at[i].a, memory_order_relaxed) == a && atomic_load(&own_at[i].id) == id_of(a))
            rt_log("coop: star: this game's own fragment %llx: its death is asked, kind %u (7 picked up)", (unsigned long long)a, kind);
}
static Star *find(uint64_t w, uint32_t n) {
    for (int i = 0; i < STAR_N; i++) if (star[i].m.state && star[i].m.w == w && star[i].m.n == n) return &star[i];
    return NULL;
}
static Star *fresh(uint64_t w, uint32_t n) {   // (a gone one gives way when the table is full)
    Star *s = NULL;
    for (int i = 0; i < STAR_N && !s; i++) if (!star[i].m.state) s = &star[i];
    for (int i = 0; i < STAR_N && !s; i++) if (star[i].m.state == S_GONE) s = &star[i];
    if (!s) return NULL;
    memset(s, 0, sizeof *s);
    s->m.w = w, s->m.n = n;
    return s;
}
static Star *near_one(const float p[3], float m, int state) {
    Star *b = NULL;
    float bd = m * m;
    for (int i = 0; i < STAR_N; i++)
        if (star[i].m.state == state && d2_of(star[i].m.pos, p) <= bd) b = &star[i], bd = d2_of(b->m.pos, p);
    return b;
}
static void tell(Star *s, int state, int holder, const char *why) {
    s->m.state = (uint8_t)state, s->m.holder = (uint8_t)holder, s->m.rev++;
    s->gone_ns = s->near_ns = s->left_ns = 0;
    s->due_ns = plat_now_ns();
    en_send_all(ENM_STARFRAG, &s->m, sizeof s->m);
    atomic_fetch_add(state == S_WAITS ? &n_wait : state == S_DUE ? &n_due : state == S_LIES ? &n_lies : &n_gone, 1);
    rt_log("coop: star: record %08x.%u %s at %.1f %.1f %.1f, player %d holds it: %s", (uint32_t)s->m.w, s->m.n, state_name[state], s->m.pos[0], s->m.pos[1], s->m.pos[2], holder, why);
}
// Another game's word (the net thread): kept for the tick. 1: it was one.
int coop_star_msg(const CoopCtrMsg *m) {
    if (m->type != ENM_STARFRAG) return 0;
    MStar q;
    int ok = m->len == (int)sizeof q && m->from_id >= 1 && m->from_id <= COOP_MAX_PLAYERS && m->from_id != coop_net_id();
    if (ok) memcpy(&q, m->d, sizeof q), ok = q.w && q.state >= S_WAITS && q.state <= S_GONE && q.holder >= 1 && q.holder <= COOP_MAX_PLAYERS;
    for (int k = 0; k < 3 && ok; k++) ok = isfinite(q.pos[k]) && fabsf(q.pos[k]) < 20000.0f;
    if (!ok) { atomic_fetch_add(&n_refused, 1); return 1; }
    plat_mutex_lock(&lk);
    if (inbox_n < STAR_N * 2) inbox[inbox_n] = q, inbox_from[inbox_n++] = (uint8_t)m->from_id;
    else atomic_fetch_add(&n_refused, 1);
    plat_mutex_unlock(&lk);
    return 1;
}
void coop_star_burst(int id) {   // (the enemy sync's burst: every record, the gone ones too)
    MStar s[STAR_N];
    plat_mutex_lock(&lk);
    int n = snap_n;
    memcpy(s, snap, sizeof s);
    plat_mutex_unlock(&lk);
    for (int i = 0; i < n; i++) en_send(id, ENM_STARFRAG, &s[i], sizeof s[i]);
    if (n) rt_log("coop: star: %d records told to player %d, who came", n, id);
}
// (coop_enemy_loot.c) the drop of this game's star is this game's made object n now
void coop_star_dropped(uint64_t a, uint32_t n) {
    int me_id = coop_net_id();
    float p[3];
    if (!coop_star_on() || me_id < 1 || !coop_rd(a + COOP_ACTOR_POS, p, 12) || !isfinite(p[0])) return;
    static uint32_t count = 1u << 16;   // (apart from the waiting stars' counts below)
    plat_mutex_lock(&slk);
    Star *s = near_one(p, 60.0f, S_WAITS);
    if (s && s->m.holder != me_id) s = NULL;
    if (s || (s = fresh(coop_left_world(), count++))) {
        memcpy(s->m.pos, p, 12);
        own_put(s, a), s->num = n;
        tell(s, S_LIES, me_id, "this game's star was reached, its fragment lies here");
    }
    plat_mutex_unlock(&slk);
}
// (coop_players.c) a copy of a Star Fragment became this game's own object
void coop_star_taken_over(uint64_t a) {
    int me_id = coop_net_id();
    float p[3];
    char nm[48];
    if (me_id < 1 || strcmp(coop_actor_name(a, nm, sizeof nm), FRAG_NAME) || !coop_rd(a + COOP_ACTOR_POS, p, 12)) return;
    plat_mutex_lock(&slk);
    Star *s = near_one(p, HERE_M, S_LIES);
    if (s) {
        own_put(s, a), s->num = 0;
        memcpy(s->m.pos, p, 12);
        tell(s, S_LIES, me_id, "taken over with its game's object");
    }
    plat_mutex_unlock(&slk);
}
static void mine_gone(Cpu *c, Star *s) {   // (its holder is another now) this game's own of it goes
    int own = 0;
    uint32_t id = 0;
    if (alive(s->actor, s->gen, FRAG_NAME) && coop_obj_ident(s->actor, &own, &id) && own == tick_id && !coop_fuse_mine(s->actor)) {
        coop_deleted_here(s->actor);
        coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, s->actor, COOP_DELETE_REASON, 0, 0);
        atomic_fetch_add(&n_deleted, 1);
        rt_log("coop: star: record %08x.%u is player %d's: this game's own fragment of it is deleted", (uint32_t)s->m.w, s->m.n, s->m.holder);
    }
    s->actor = 0;
}
static void take_in(Cpu *c) {
    static MStar q[STAR_N * 2];
    static uint8_t from[STAR_N * 2];
    plat_mutex_lock(&lk);
    int n = inbox_n;
    memcpy(q, inbox, sizeof q), memcpy(from, inbox_from, sizeof from), inbox_n = 0;
    plat_mutex_unlock(&lk);
    for (int i = 0; i < n; i++) {
        Star *s = find(q[i].w, q[i].n);
        if (!s) {
            if (q[i].w == coop_left_world() || from_n[from[i]] >= NEW_MAX || !(s = fresh(q[i].w, q[i].n))) { atomic_fetch_add(&n_refused, 1); continue; }
            from_n[from[i]]++;
        } else if (q[i].rev < s->m.rev || (q[i].rev == s->m.rev && (q[i].state < s->m.state || (q[i].state == s->m.state && q[i].holder >= s->m.holder)))) continue;
        s->m = q[i];
        s->gone_ns = s->near_ns = s->left_ns = 0, s->due_ns = plat_now_ns();
        atomic_fetch_add(&n_heard, 1);
        if (s->actor && (s->m.holder != tick_id || s->m.state == S_GONE || s->m.state == S_DUE)) mine_gone(c, s);
        rt_log("coop: star: player %d: record %08x.%u %s at %.1f %.1f %.1f, player %d holds it", from[i], (uint32_t)s->m.w, s->m.n, state_name[s->m.state], s->m.pos[0], s->m.pos[1], s->m.pos[2], s->m.holder);
    }
}
typedef struct { int n, id[COOP_MAX_PLAYERS]; float pos[COOP_MAX_PLAYERS][3]; } Others;
static void others(Others *o) {   // the other players in this map, by their own states
    static NetState st;
    o->n = 0;
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++) {
        uint64_t age = 0;
        if (id == tick_id || !coop_net_remote(id, &st, &age) || age > 3000000000ull || st.map != coop_map_here()) continue;
        o->id[o->n] = id, memcpy(o->pos[o->n++], st.pos, 12);
    }
}
static int here(int id) {
    static NetState st;
    uint64_t age = 0;
    return id == tick_id || coop_net_remote(id, &st, &age);
}
// This game's own star: its stage said, its wait told, and its end when another player reaches it.
static void own_star(Cpu *c, const float me[3], const Others *o) {
    static uint32_t count = 1;
    static int was = -1;
    uint64_t O = atomic_load_explicit(&star_obj, memory_order_relaxed), a = coop_made_named(STAR_NAME);
    uint8_t st = 0;
    if (!O || !coop_rd(O + 9, &st, 1)) return;
    if (st != was && (a || was > 0)) {
        static const char *const what[] = {"none", "flies", "given up: near a wall", "given up: forbidden ground", "given up: off the map", "not seen enough: no fragment",
                                           "has landed", "waits", "reached", "its time is over"};
        rt_log("coop: star: this game's star: %s", st < 10 ? what[st] : "an unknown stage");
        if (st == 5) atomic_fetch_add(&n_notseen, 1);
        was = st;
    }
    float p[3];
    Star *s = NULL;
    for (int i = 0; i < STAR_N && !s; i++) if (star[i].m.state == S_WAITS && star[i].m.holder == tick_id) s = &star[i];
    if (st == 7 && a && coop_rd(a + COOP_ACTOR_POS, p, 12) && isfinite(p[0])) {
        if (!s) {
            if (!(s = fresh(coop_left_world(), count++))) return;
            s->actor = a, s->gen = id_of(a);
            memcpy(s->m.pos, p, 12);
            tell(s, S_WAITS, tick_id, "landed, the tower stands");
        }
        s->actor = a, s->gen = id_of(a), s->gone_ns = 0;
        if (xz2(me, p) <= REACH_M * REACH_M) return;   // (the game's own end is this Link's)
        for (int k = 0; k < o->n; k++) {
            if (xz2(o->pos[k], p) > REACH_M * REACH_M || fabsf(o->pos[k][1] - p[1]) > 50.0f) continue;
            coop_guest_call(c, MOD_MAIN_BASE + CLEAR_LANDING, O, 0, 0, 0);
            coop_deleted_here(a);
            coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0);
            s->actor = 0;
            memcpy(s->m.pos, p, 12);
            atomic_fetch_add(&n_ended, 1);
            tell(s, S_DUE, o->id[k], "another player reached this game's star: its fragment is theirs to make");
            return;
        }
        return;
    }
    if (!s) return;
    if (st != 5 && st != 9) {   // (its actor is gone and its landing still kept: the game makes it again from it)
        static _Alignas(16) float kp[4], kd[4];
        kp[0] = NAN;
        if ((coop_guest_call(c, MOD_MAIN_BASE + KEPT_LANDING, O, (uint64_t)(uintptr_t)kp, (uint64_t)(uintptr_t)kd, 0) & 1) && isfinite(kp[0]) && xz2(kp, s->m.pos) < 25.0f) {
            s->gone_ns = 0;
            if (xz2(me, s->m.pos) <= REACH_M * REACH_M) return;
            for (int k = 0; k < o->n; k++) {
                if (xz2(o->pos[k], s->m.pos) > REACH_M * REACH_M || fabsf(o->pos[k][1] - s->m.pos[1]) > 50.0f) continue;
                coop_guest_call(c, MOD_MAIN_BASE + CLEAR_LANDING, O, 0, 0, 0);
                s->actor = 0;
                atomic_fetch_add(&n_ended, 1);
                tell(s, S_DUE, o->id[k], "another player reached this game's star, not loaded here: its fragment is theirs to make");
                return;
            }
            return;
        }
    }
    if (!s->gone_ns) s->gone_ns = plat_now_ns();
    else if (plat_now_ns() - s->gone_ns > LOST_NS) tell(s, S_GONE, tick_id, "this game's star ended with no fragment");   // (reached: coop_star_dropped came first)
}
static void show_tower(Cpu *c, Star *s) {   // (another game's waiting star: the tower on its copy, once an actor)
    static const char key[] = "BrightTower";
    static struct { const char *p; uint8_t handles[0x20]; } arg;
    uint64_t a = coop_mirror_named(STAR_NAME, s->m.pos, 10.0f);
    if (!a || (s->tower == a && s->tower_gen == id_of(a))) return;
    uint64_t comps = coop_rd_ptr(a + 0x228), xl = comps ? coop_rd_ptr(comps + 0x68) : 0;
    s->tower = a, s->tower_gen = id_of(a);
    if (!xl) return;
    memset(arg.handles, 0xff, sizeof arg.handles);
    arg.p = key;
    coop_guest_call(c, MOD_MAIN_BASE + EMIT_BY_KEY, xl, (uint64_t)(uintptr_t)&arg.p, (uint64_t)(uintptr_t)arg.handles, 2);
    atomic_fetch_add(&n_tower, 1);
    rt_log("coop: star: the tower of light asked for on the copy %llx of player %d's star", (unsigned long long)a, s->m.holder);
}
static void fragment(Cpu *c, Star *s) {   // (S_LIES, this game's own)
    int own = 0;
    uint32_t id = 0;
    float p[3];
    if (alive(s->actor, s->gen, FRAG_NAME)) {
        s->gone_ns = 0;
        if (coop_fuse_mine(s->actor)) { s->actor = 0, tell(s, S_GONE, tick_id, "fused here"); return; }
        if (coop_obj_ident(s->actor, &own, &id) && own == tick_id && !(id & COOP_OBJ_KEYED)) s->num = id;
        if (coop_rd(s->actor + COOP_ACTOR_POS, p, 12) && isfinite(p[0]) && d2_of(p, s->m.pos) > 4.0f) {
            memcpy(s->m.pos, p, 12);
            s->m.rev++;
            en_send_all(ENM_STARFRAG, &s->m, sizeof s->m);
        }
        return;
    }
    if (own_went(s) || (s->num && coop_drop_taken(s->num))) { s->actor = 0, tell(s, S_GONE, tick_id, "picked up or broken"); return; }
    if (s->num && coop_away_has(s->num)) { s->gone_ns = 0; return; }   // (unloaded: another player beside it is being asked)
    if (!s->gone_ns) s->gone_ns = plat_now_ns();
    else if (plat_now_ns() - s->gone_ns > LOST_NS) s->actor = 0, tell(s, S_DUE, tick_id, "unloaded here, taken over by nobody");
}
static void star_tick(Cpu *c) {
    static _Alignas(16) uint8_t handle[0x40], link[0x40];
    static Star *making;
    static uint64_t make_ns, making_w;
    static uint32_t making_n, tick;
    int id = coop_net_id();
    if (!coop_star_on() || !coop_net_on() || id < 1) return;
    tick_id = id;
    uint64_t me_a = coop_player_actor(), now = plat_now_ns();
    float me[3];
    if (!me_a || coop_sess_loading() || !coop_rd(me_a + COOP_ACTOR_POS, me, 12) || !isfinite(me[0])) return;
    if (making) {
        int st = coop_handle_status(handle), mine = making->m.state == S_DUE && making->m.w == making_w && making->m.n == making_n;
        if (st == 3) {
            uint64_t ref = 0, a = coop_claim(c, handle, link, &ref);
            if (a && !mine) coop_deleted_here(a), coop_guest_call(c, MOD_MAIN_BASE + COOP_REQUEST_DELETE, a, COOP_DELETE_REASON, 0, 0);   // (another game's word came first)
            else if (a) {
                own_put(making, a), making->num = 0;
                atomic_fetch_add(&n_made, 1);
                tell(making, S_LIES, id, "made here: this Link came to it and nobody had it");
            }
            making = NULL;
        } else if (st == 4 || now - make_ns > MAKE_WAIT_NS) {
            coop_handle_release(c, handle);
            rt_log("coop: star: the make of record %08x.%u failed (status %d)", (uint32_t)making_w, making_n, st);
            making = NULL;
        }
    }
    if (++tick % 6) return;   // (ten times a second)
    {
        static uint32_t in_sess;
        static int was_id;
        uint32_t sess = coop_net_session();
        if (in_sess != sess) {
            int gone = 0;
            for (int i = 0; i < STAR_N && in_sess; i++) {
                if (!star[i].m.state) continue;
                if (star[i].m.holder == was_id && star[i].m.state != S_GONE && star[i].m.w) star[i].m.holder = (uint8_t)id, star[i].m.rev++, en_send_all(ENM_STARFRAG, &star[i].m, sizeof star[i].m);
                else memset(&star[i], 0, sizeof star[i]), atomic_store(&own_at[i].a, 0), gone++;
            }
            if (gone) rt_log("coop: star: another session: %d records of the one before are forgotten", gone);
            memset(from_n, 0, sizeof from_n);
            in_sess = sess, was_id = id;
        }
    }
    take_in(c);
    Others o;
    others(&o);
    own_star(c, me, &o);
    for (int i = 0; i < STAR_N; i++) {
        Star *s = &star[i];
        if (!s->m.state || s->m.state == S_GONE) continue;
        int mine = s->m.holder == id;
        if (s->m.state != S_DUE && !mine && !here(s->m.holder)) {
            if (!s->left_ns) s->left_ns = now;
            else if (now - s->left_ns > LEFT_NS) tell(s, S_DUE, id, "its holder has left, and nobody took it over");
            continue;
        }
        s->left_ns = 0;
        if (s->m.state == S_WAITS && !mine) show_tower(c, s);
        if (s->m.state == S_LIES && mine && s->actor) fragment(c, s);
        if (s->m.state == S_LIES && mine && !s->actor) tell(s, S_DUE, id, "this game has none of it");
        if (s->m.state != S_DUE || making || s->makes >= MAKES_MAX) continue;
        int near = d2_of(me, s->m.pos) <= NEAR_M * NEAR_M, lower = 0;
        for (int k = 0; k < o.n && !lower; k++) lower = o.id[k] < id && d2_of(o.pos[k], s->m.pos) <= NEAR_M * NEAR_M;
        s->near_ns = near && !lower ? (s->near_ns ? s->near_ns : now) : 0;
        if (!s->near_ns || now - s->near_ns < SETTLE_NS || now - s->due_ns < SETTLE_NS) continue;
        static const float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        float at[3] = {s->m.pos[0], s->m.pos[1] + 0.3f, s->m.pos[2]};
        memset(handle, 0, sizeof handle), memset(link, 0, sizeof link);
        s->makes++;
        coop_enemy_loot_note_drop(FRAG_NAME, 0, at);   // (so the object mirror takes it as this game's drop and sends it)
        if (coop_request_create(c, FRAG_NAME, at, rot, handle)) making = s, making_w = s->m.w, making_n = s->m.n, make_ns = now;
        else s->near_ns = now, rt_log("coop: star: the make of record %08x.%u was refused", (uint32_t)s->m.w, s->m.n);
    }
    plat_mutex_lock(&lk);
    snap_n = 0;
    for (int i = 0; i < STAR_N; i++) if (star[i].m.state) snap[snap_n++] = star[i].m;
    plat_mutex_unlock(&lk);
    static uint64_t said_ns;
    if (now - said_ns > 30000000000ull && snap_n) {
        said_ns = now;
        rt_log("coop: star: %d records; waits %u (ended for another player %u), towers on copies %u, due %u, made here %u, lie %u, gone %u, not seen enough %u; heard %u, refused %u, own deleted %u",
               snap_n, atomic_load(&n_wait), atomic_load(&n_ended), atomic_load(&n_tower), atomic_load(&n_due), atomic_load(&n_made), atomic_load(&n_lies), atomic_load(&n_gone),
               atomic_load(&n_notseen), atomic_load(&n_heard), atomic_load(&n_refused), atomic_load(&n_deleted));
    }
}
void coop_star_tick(Cpu *c) {   // (phase 0, coop_enemy_loot.c en_loot_phase0)
    plat_mutex_lock(&slk);
    star_tick(c);
    plat_mutex_unlock(&slk);
}
