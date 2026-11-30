// Co-op: the mismatch checker's record (docs/coop/PLAN.md step 1; tools/coop/check.py reads it).
//
// Each game writes what it shows of the enemies near the Links, read from the game's own memory and never from the
// enemy sync's tables, to logs/check.jsonl:
// - Once a second, at the turn of a second of plat_now_ns (the performance counter, one clock for every game on this
//   PC; the sync audit's turn too), a line "s": every actor of the enemy sync's listed kinds (enemies, and horses and
//   animals when that sync is on) within 120 m of any Link shown here, synced or not, and every animal and horse the
//   sync does not take (role "u", PLAN.md "Animals: one world"): its name, place, rotation, life,
//   actor state, death word, ragdoll state, whether it is drawn, each animation slot's command and clock, and each
//   equipment slot's held thing and state, and whether what it holds is shown ("sh").
// - As they happen, "e" lines: attack-free events of the enemies, effects and sounds by key ("x", "s"), blows ("h"),
//   and draws and put-aways of what a slot holds ("d", "p").
// - Every frame, a line "f": place, rotation and the first animation slot's command and clock of those within 40 m,
//   for lag, stutter and the animation's phase. Since PLAN.md step 6.2 it is made once a game frame at actor phase 0
//   (coop_check_frame, from GameDataMgr::calc main+0xa72b00, after coop_sess_phase0's stamp), where the previous frame's
//   parallel actor update has ended, stamped with that frame's phase-0 time ("t") and number ("fr"). Before, it was
//   made at the input poll (coop_check_tick), about twice a game frame at varying points of it, each line stamped when
//   it read the places: about half its lines repeated the one before and the stutter measured the poll's phase.
// An actor is named by its placement hash ("p..."), else by the key the spawn sync gave one made at run time ("r...",
// the one thing taken from the sync: two games' run-time actors have nothing else in common), else by its address
// ("a...", this game's alone: an actor neither placed nor synced, which check.py lists as shown in one game only).
// "r" says what the enemy sync does with it here (o runs it for all, c a copy of another game's, l its own and not
// synced while this game runs it, r its own and not synced while nothing runs it here, h held, n new), so check.py
// knows which game is the owner; it judges nothing by it. An enemy that neither game runs (parked by the game's battle
// LOD manager, or both Links far) rests as "r" in both, and is no owner finding (research R30 2). The second's line
// carries "v":2 since that role came; check.py reads an older record's "l" as either.
// The per-frame line also carries each stand-in of another player's Link ("sl": its id, its weapon's attack byte,
// EquipmentUser +0x660, which coop_players.c sets from its owner's state, and its weapon's place), so a blow of that
// player missing in this game can be told apart: no attack on, or the weapon not where the enemy was (research R31 1.4).
// A Link line ("lk") each frame gives this game's Link and each stand-in of another player's: its place, its turn and
// three bones of its drawn pose, so check.py judges a stand-in's lag, place error, stutter and pose against its Link
// (research enemy R77 3: before, a stand-in was judged once a second by sync_audit, on place, gear and hands only).
// And a "pn" line when a Link or stand-in actor is new (made, or made again after a load or a travel), so check.py
// judges neither side's first moments of it.
// On with TOTK_COOP_DEBUG=1 (the pair scripts set it); TOTK_COOP_CHECK=0 turns it off, =1 on alone.
//
// TOTK_COOP_TEST_NUDGE=<t>,<s>,<m> (a test of the checker, PLAN.md step 1): from t world seconds, the first enemy copy
// this game shows is put m metres east (+x) of where its owner's state places it, for s seconds, through the copy's
// own shown place (coop_enemy_copy.c, en_copy_phase0), so the game draws it there. check.py must list that enemy and
// that time and no other.
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "coop_world_int.h"
#include "layout.h"
#include "host.h"
#include "platform/platform.h"

#define CHECK_FAR 120.f    // the once-a-second line: actors within this of a Link (horizontal)
#define CHECK_NEAR 40.f    // the per-frame line

static void put_str(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') fputc('\\', f), fputc(ch, f);
        else if (ch >= 0x20 && ch < 0x7f) fputc(ch, f);
    }
    fputc('"', f);
}

static int ident(const EnCell *m, uint64_t a, char *out, size_t n) {
    uint64_t h = en_hash_of(a);
    if (h) return snprintf(out, n, "p%016llx", (unsigned long long)h);
    if (m && m->rt && m->hash) return snprintf(out, n, "r%016llx", (unsigned long long)m->hash);
    return snprintf(out, n, "a%llx", (unsigned long long)a);
}
static char role(EnCell *m) {
    int coop_enemy_cell_runs(EnCell *m);   // coop_enemy.c
    if (!m) return 'u';   // (an animal or a horse the sync does not take: coop_check_wild)
    switch (atomic_load_explicit(&m->state, memory_order_relaxed)) {
    case EM_OWNED: return 'o';
    case EM_COPY: return 'c';
    case EM_OWN: return coop_enemy_cell_runs(m) ? 'l' : 'r';
    case EM_HELD: return 'h';
    default: return 'n';
    }
}

// The players' places: this game's Link, and the others' as they report them (coop_players.c coop_player_places), as
// the enemy sync measures them (coop_enemy_copy.c clip_links), not their stand-ins' actor fields, which stay put while
// a stand-in's own update does not run (about a second after its player's warp in build/gate-pick, 2026-11-21).
static int links_of(uint64_t me, float lp[][3]) {
    int coop_player_places(float (*pos)[3], float (*rot)[9], int *ids, uint64_t *actors, int max);   // coop_players.c
    uint64_t acts[COOP_MAX_PLAYERS];
    float rots[COOP_MAX_PLAYERS][9];
    int ids[COOP_MAX_PLAYERS], n = 0;
    if (coop_rd(me + COOP_ACTOR_POS, lp[n], 12)) n++;
    return n + coop_player_places(lp + n, rots, ids, acts, COOP_MAX_PLAYERS);
}
static float near_link(const float p[3], float lp[][3], int nl) {
    float best = 1e30f;
    for (int i = 0; i < nl; i++) {
        float dx = p[0] - lp[i][0], dz = p[2] - lp[i][2], d = sqrtf(dx * dx + dz * dz);
        if (d < best) best = d;
    }
    return best;
}

// What an enemy's body draws, as it stood at this frame's phase 0 (coop_check_frame), for the once-a-second line: that
// line is written in a Link's update, while other actors' calcs run, and an enemy's bones read then can be between its
// calc's own pose push and its model phase (a Molduga's copy and its owner both read 8 m apart, its sand offset, in up
// to 84 of 112 seconds while every phase-0 read agreed [seen: the Sandworm repros of 2026-11-21, a read in frame 6418
// before that frame's model phase, the put of 6417 undone]). Phase 0 stands between frames: what the last frame drew.
typedef struct { uint32_t frame; int n; float bn[3][3], b0[3]; } DrawnAt0;
static DrawnAt0 drawn0[EN_MAP_N];
static int drawn_of(EnCell *m, uint64_t a, float br[3][3], float b0[3]) {
    int coop_enemy_drawn(uint64_t a, float br[3][3], float b0off[3]);
    const DrawnAt0 *d = m ? &drawn0[(m - en_map) % EN_MAP_N] : NULL;
    if (d && coop_sess_frame_no() - d->frame <= 2 && d->n) { memcpy(br, d->bn, sizeof d->bn), memcpy(b0, d->b0, sizeof d->b0); return d->n; }
    return coop_enemy_drawn(a, br, b0);   // (not listed at phase 0 lately: read now)
}
// The gait (the "gq" field), read at phase 0 (coop_check_gait0) as the drawn bones are (drawn0): the reads are calls
// through the actor's animation blackboard, which the record's tick must not make while other actors' calcs run (an
// actor there may be in its teardown). Per cell, and per place of the wild table; a read over GAIT_OLD frames old is
// not given.
static _Atomic int ev_on;   // (the record is on: coop_check_tick)
typedef struct { uint64_t actor; uint32_t frame; int gear, req; float stx; } Gait0;
#define GAIT_OLD 40
static Gait0 gait_c[EN_MAP_N];
#define WILD_N 2048
static const Gait0 *gait_at(EnCell *m, uint64_t a) {
    const Gait0 *g = m ? &gait_c[(m - en_map) % EN_MAP_N] : NULL;
    return g && g->actor == a && coop_sess_frame_no() - g->frame <= GAIT_OLD ? g : NULL;
}
static void snap_actor(FILE *f, int first, EnCell *m, uint64_t a, const char *id, const float pose[7]) {
    char nm[48] = "";
    coop_actor_name(a, nm, sizeof nm);
    int32_t st = 0, rag = 0;
    uint32_t dw = 0, fl = 0;
    uint8_t hide = 0, hm = 0;
    coop_rd(a + COOP_ACTOR_STATE, &st, 4);
    uint64_t comps = en_comps(a), dc = comps ? coop_rd_ptr(comps + 0x1c8) : 0, rg = comps ? coop_rd_ptr(comps + 0x3e8) : 0,
             gmc = comps ? coop_rd_ptr(comps + 0x280) : 0;
    if (dc) coop_rd(dc + 0x20, &dw, 4);          // the death word (what the sync states as dstate)
    if (rg) coop_rd(rg + 0x20, &rag, 4);         // the ragdoll state
    if (gmc) coop_rd(gmc + 0x9d, &hide, 1);      // the model controller's "not drawn" mask
    if (gmc) coop_rd(gmc + 0x9b, &hm, 1);        // its hidden mask (SetVisible; a buried ambusher's 04: the tester's play of 2026-11-22, 18:09)
    {   // (an AI's hide is the drawn bit's, in its owner's game and its copy's alike: coop_enemy_copy.c "The AI's hide")
        int coop_enemy_ai_hidden(EnCell *m);
        if (m && coop_enemy_ai_hidden(m)) hide |= 1;
    }
    coop_rd(a + 0x444, &fl, 4);                  // bit 23: the actor's own drawn bit
    fprintf(f, "%s{\"id\":\"%s\",\"n\":", first ? "" : ",", id);
    put_str(f, nm);
    fprintf(f, ",\"r\":\"%c\",\"p\":[%.3f,%.3f,%.3f],\"q\":[%.4f,%.4f,%.4f,%.4f],\"hp\":%d,\"st\":%d,\"ds\":%u,\"rag\":%d,\"hide\":%u,\"vis\":%u,\"hm\":%u",
            role(m), pose[0], pose[1], pose[2], pose[3], pose[4], pose[5], pose[6],
            en_hp_of(a), st, dw, rag, hide, (fl >> 23) & 1, hm);
    {   // (its element generators on, bit k the k-th; -1 none: coop_enemy_copy.c chg_bits, check.py's element generators)
        int coop_enemy_chg_bits(uint64_t actor);
        fprintf(f, ",\"chg\":%d", coop_enemy_chg_bits(a));
        uint32_t coop_enemy_cnd_bits(uint64_t actor);   // (its Condition slots' touch bits: coop_enemy_copy.c cnd_bits; check.py's element touches)
        fprintf(f, ",\"cnd\":%u", coop_enemy_cnd_bits(a));
        uint32_t coop_enemy_cnd_armed(uint64_t actor);   // (its slots its Condition update armed: cnd_armed)
        fprintf(f, ",\"cna\":%u", coop_enemy_cnd_armed(a));
    }
    {   // (a quadruped's gait, PLAN.md "Animals: one world": its Quadruped component's current gear, and its animation
        // blackboard's RequestGear and StickX, which choose the clip inside a command, as phase 0 last read them:
        // coop_check_gait0)
        const Gait0 *g = gait_at(m, a);
        if (g) fprintf(f, ",\"gq\":[%d,%d,%.3f]", g->gear, g->req, g->stx);
    }
    char cmd[EN_SLOT_N][40];
    float clk[EN_SLOT_N];
    int ns = en_read_anim(a, cmd, clk);
    for (int i = 0; i < ns; i++) if (!isfinite(clk[i])) clk[i] = -1;
    fputs(",\"anim\":[", f);
    for (int i = 0; i < ns; i++) {
        fprintf(f, "%s[", i ? "," : "");
        put_str(f, cmd[i]);
        fprintf(f, ",%.3f]", clk[i]);
    }
    char held[EN_EQ_N][40];
    uint8_t eqs[EN_EQ_N];
    int8_t shown[EN_EQ_N];
    en_read_equip(a, held, eqs, shown);
    fputs("],\"eq\":[", f);
    for (int i = 0; i < EN_EQ_N; i++) {
        fprintf(f, "%s[", i ? "," : "");
        put_str(f, held[i]);
        fprintf(f, ",%u]", eqs[i]);
    }
    fputs("],\"sh\":[", f);   // (each slot's visible byte, B.34: 1 shown, 0 hidden, -1 nothing held; since 2026-11-18)
    for (int i = 0; i < EN_EQ_N; i++) fprintf(f, "%s%d", i ? "," : "", shown[i]);
    fputc(']', f);
    {   // (what its model shows of its part materials, a Talus's arms, a Stal body's head: coop_enemy_copy.c; since 2026-11-20)
        int coop_enemy_mat_shown(const EnCell *m);
        int mt = coop_enemy_mat_shown(m);
        int coop_enemy_tex_shown(const EnCell *m, float place[3], int num[3]);   // (the ground's texture a Talus's model shows; since 2026-11-30)
        float tp[3];
        int tn[3], nt = coop_enemy_tex_shown(m, tp, tn);
        for (int k = 0; k < nt; k++) fprintf(f, "%s[%d,%.1f]", k ? "," : ",\"tx\":[", tn[k], isfinite(tp[k]) ? tp[k] : -1.f);
        if (nt) fputc(']', f);   // (per material: the texture's number in this game's table, -1 none, and the value the model shows)
        int en_act_ground_read(uint64_t actor, uint32_t out[3]);   // coop_enemy_act.c
        uint32_t gr[3];
        if (en_act_ground_read(a, gr) && gr[2] == 0 && atomic_load_explicit(&m->state, memory_order_relaxed) == EM_OWNED) fprintf(f, ",\"grs\":[%u,%u]", gr[0], gr[1]);   // (run here with a static main body, a Pebblit asleep: its controller's move state and its contact, both 0 and 1 while its sleep graph can wake it: check.py sleeps_judged)
        if (mt >= 0) fprintf(f, ",\"mats\":%d", mt);   // (bit k shown, bit 8 + k found; "mat" before 2026-11-22, its found bits at 4 + k)
    }
    {   // (its material animations' ids, frames, rates (frames a second) and loop lengths (0 not known), the Mat slots'
        // source: coop_enemy_fx.c en_read_mat, ENM_MATPH; check.py mph_judged; since 2026-11-26)
        int en_read_mat(uint64_t actor, const EnCell *m, uint32_t id[4], float fr[4], float rate[4], float loop[4]);
        uint32_t mid[4];
        float mfr[4], mrt[4], mlp[4];
        int nm = en_read_mat(a, m, mid, mfr, mrt, mlp);
        if (nm > 0) {
            fputs(",\"mph\":[", f);
            for (int i = 0; i < nm; i++) fprintf(f, "%s[%u,%.2f,%.2f,%.2f]", i ? "," : "", mid[i], mfr[i], mrt[i], mlp[i]);
            fputc(']', f);
        }
    }
    {   // (its model enabled, the model controller's +0x9c that OneShotSetOnlyModelVisible writes, and the projectiles its
        // Shooter holds or has shot: name, record state, place, hidden mask; coop_enemy_shot.c; since 2026-11-22: the
        // Mucktorok's shark, a projectile held at its Root, PLAN.md "The tester's Mucktorok")
        uint8_t me = 0;
        if (gmc && coop_rd(gmc + 0x9c, &me, 1)) fprintf(f, ",\"me\":%u", me & 1);
        int coop_enemy_shots_held(uint64_t enemy, char names[][40], uint8_t st[], float pos[][3], uint8_t hid[], int max);
        char pn[8][40];
        uint8_t ps[8], ph[8];
        float pp[8][3];
        int np = coop_enemy_shots_held(a, pn, ps, pp, ph, 8);
        if (np) {
            fputs(",\"pj\":[", f);
            for (int k = 0; k < np; k++) {
                fprintf(f, "%s[", k ? "," : "");
                put_str(f, pn[k]);
                fprintf(f, ",%u,%.3f,%.3f,%.3f,%u]", ps[k], pp[k][0], pp[k][1], pp[k][2], ph[k]);
            }
            fputc(']', f);
        }
    }
    {   // (what its body draws: three bones from bone 0, and bone 0 from its model's place: coop_enemy_pose.c coop_enemy_drawn)
        int coop_enemy_phase_diag(uint64_t a, uint32_t out[4], float put5[3], float r3[3]);
        float br[3][3], bo[3], p5[3], r3[3];
        uint32_t pd[4];
        int nb = drawn_of(m, a, br, bo);
        // (and its view class, the LOD component's byte +0xad as the pose probe reads it: 3 drawn in a camera, 1 outside
        // them. A copy this game does not draw is not posed: a Keese's and a Fire Chuchu's copies held bone 0 still for
        // 3 and 7 s while their actors followed their owners within 0.2 m, check.py's drawn-pose 1.0 to 1.4 m, the survey's
        // gate batch 1)
        uint64_t lodc = coop_rd_ptr(en_comps(a) + 0xb0);
        uint8_t vw = 0;
        if (lodc) coop_rd(lodc + 0xad, &vw, 1);
        fprintf(f, ",\"vw\":%u,\"b0\":[%.3f,%.3f,%.3f],\"bn\":[", vw, bo[0], bo[1], bo[2]);
        for (int k = 0; k < nb; k++) fprintf(f, "%s[%.3f,%.3f,%.3f]", k ? "," : "", br[k][0], br[k][1], br[k][2]);
        fputc(']', f);
        if (coop_enemy_phase_diag(a, pd, p5, r3))   // (test: this frame's model-phase entries, all and put over, the last put's frame and bone 5 then, Skl_Root's local translation now)
            fprintf(f, ",\"pd\":[%u,%u,%u,%u,%u],\"p5\":[%.3f,%.3f,%.3f],\"r3\":[%.3f,%.3f,%.3f]", coop_sess_frame_no(), pd[0], pd[1], pd[2], pd[3], p5[0], p5[1], p5[2], r3[0], r3[1], r3[2]);
    }
    fputc('}', f);
}

// ---- Animals and horses the sync does not take (PLAN.md "Animals: one world") ---------------------------------------------
// The record lists them, as role "u", so it shows what the sync leaves out: an animal in one game only, or placed in both and standing apart. coop_enemy.c map_touch hands each actor whose
// name it turns away to coop_check_wild once (its cache of names not taken keeps it from asking again), and the tick
// lists those still there (the same generation at +0x10) within 120 m of a Link.
static struct { _Atomic uint64_t actor; _Atomic uint32_t gen; } wild[WILD_N];   // (WILD_N: above)
static _Atomic uint32_t wild_full;
int coop_check_wild_name(const char *nm) {
    if (!nm) return 0;
    if (!strncmp(nm, "Animal_", 7)) return 1;
    return !strncmp(nm, "GameRomHorse", 12) && strncmp(nm + 12, "Saddle", 6) && strncmp(nm + 12, "Reins", 5);
}
void coop_check_wild(uint64_t actor, uint32_t gen) {
    uint32_t h = (uint32_t)((actor >> 4) * 0x9e3779b1u) & (WILD_N - 1);
    for (int k = 0; k < 32; k++, h = (h + 1) & (WILD_N - 1)) {
        uint64_t a = atomic_load_explicit(&wild[h].actor, memory_order_relaxed);
        uint32_t g = 0;
        // (a free place, this actor's own, or one whose actor is gone or another now)
        if (a && a != actor && coop_rd(a + 0x10, &g, 4) && g == atomic_load_explicit(&wild[h].gen, memory_order_relaxed)) continue;
        if (!atomic_compare_exchange_strong(&wild[h].actor, &a, actor)) continue;
        atomic_store_explicit(&wild[h].gen, gen, memory_order_relaxed);
        return;
    }
    atomic_fetch_add(&wild_full, 1);
}

// The gait's reads, at phase 0 (coop_spawn.c, beside coop_check_frame), every 15th frame, of every listed actor with a
// Quadruped component: the cells' alone, not the animals the sync does not take (coop_enemy_copy.c coop_enemy_gait asks
// the game's own getters). Phase 0 stands between
// frames, outside the parallel actor update.
// And every frame, a line "g" of each synced quadruped's gait (horses, animals, Lynels, Hinoxes) within CHECK_NEAR of a Link, stamped as the
// frame line is: {"k":"g","t":..,"fr":..,"gt":{id:[RequestGear,StickX],..}}. check.py compares a copy's with its
// owner's at the copy's lag, as the plan's gait test asks; the once-a-second "gq" is each game's own moment, and a
// StickX that turns fast read unequal there in 9 % of a wolf fight's seconds (build/survey-animals, 2026-11-23).
static void fq_put(const char *line, int n);
static _Atomic uint64_t rec_me;
static void gait_frame(Cpu *c) {
    int coop_enemy_gait(Cpu *c, uint64_t actor, int *gear, int *req, float *stx);
    uint64_t me = atomic_load_explicit(&rec_me, memory_order_relaxed);
    if (!me) return;
    float lp[COOP_MAX_PLAYERS + 1][3];
    int nl = links_of(me, lp);
    static char gl[16 * 1024];
    int go = snprintf(gl, sizeof gl, "{\"k\":\"g\",\"t\":%.6f,\"fr\":%u,\"gt\":{", coop_sess_frame_pc_ns() / 1e9, coop_sess_frame_no()), gn = 0;
    for (int i = 0; i < EN_MAP_N && go < (int)sizeof gl - 96; i++) {
        EnCell *m = &en_map[i];
        uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
        uint32_t gen = atomic_load_explicit(&m->gen, memory_order_relaxed), g = 0;
        if (a <= 1 || !coop_rd(a + 0x10, &g, 4) || g != gen) continue;   // (any quadruped: coop_enemy_gait answers 0 for one with no Quadruped component; a Lynel too, whose copy is given its event as well)
        float pose[7];
        en_pose_of(a, pose);
        if (!isfinite(pose[0]) || near_link(pose, lp, nl) > CHECK_NEAR) continue;
        int gear = 0, req = 0;
        float stx = 0;
        if (!coop_enemy_gait(c, a, &gear, &req, &stx)) continue;
        char id[24];
        ident(m, a, id, sizeof id);
        go += snprintf(gl + go, sizeof gl - go, "%s\"%s\":[%d,%.3f]", gn++ ? "," : "", id, req, stx);
    }
    if (!gn) return;
    go += snprintf(gl + go, sizeof gl - go, "}}\n");
    if (go < (int)sizeof gl) fq_put(gl, go);
}
void coop_check_gait0(Cpu *c) {
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed)) return;
    gait_frame(c);
    if (coop_sess_frame_no() % 15) return;
    int coop_enemy_gait(Cpu *c, uint64_t actor, int *gear, int *req, float *stx);
    uint32_t fr = coop_sess_frame_no();
    for (int i = 0; i < EN_MAP_N; i++) {
        uint64_t a = atomic_load_explicit(&en_map[i].actor, memory_order_relaxed);
        uint32_t gen = atomic_load_explicit(&en_map[i].gen, memory_order_relaxed), g = 0;
        if (a <= 1 || !coop_rd(a + 0x10, &g, 4) || g != gen) continue;
        Gait0 *o = &gait_c[i];
        if (coop_enemy_gait(c, a, &o->gear, &o->req, &o->stx)) o->actor = a, o->frame = fr;
    }
}

// ---- What the enemies do, seen where the game does it (any thread): attacks armed, effects and sounds by key, blows
// between an enemy and a Link. The hooks look an actor up in a table the tick makes of the listed actors near the
// Links (its SensorHit component [comps+0x428], its effect and sound users [[comps+0x68]+0x70] and +0x78), so they
// cost a short scan, and nothing at all before the record is on. The table holds the first USERS_N of those within
// 120 m of a Link, in the map's order; one left out is counted ("over" in the second's line) and fails the check.
static _Atomic int ev_on;   // (declared above too, for coop_check_gait0)
int coop_check_recording(void) { return atomic_load_explicit(&ev_on, memory_order_relaxed); }   // (coop_enemy_carry.c: its record with the setting off)
#define USERS_N 256
static struct { _Atomic uint64_t actor, eu, su; } users[2][USERS_N];
static _Atomic int users_cur, users_n[2];
static uint64_t user_actor(uint64_t p, int what) {   // what: 1 the effect user, 2 the sound user
    int b = atomic_load_explicit(&users_cur, memory_order_acquire), n = atomic_load_explicit(&users_n[b], memory_order_relaxed);
    for (int i = 0; p && i < n; i++) {
        uint64_t v = atomic_load_explicit(what == 1 ? &users[b][i].eu : &users[b][i].su, memory_order_relaxed);
        if (v == p) return atomic_load_explicit(&users[b][i].actor, memory_order_relaxed);
    }
    return 0;
}
// Attacks armed (main+0x1bf20cc, made again every frame while an attack is on, by the clip's event or an AI node, or
// by the enemy sync's replay on a copy): the attack types armed, per actor, with the frame.
// The actor is the component's +0x18 (as coop_enemy_arm.c en_arm_hook reads it). Per actor (open addressing, 8 probes):
// the frame and the mask in one word, so a call in a new frame starts the mask afresh without losing another thread's
// bit of that frame.
#define ARMS_N 1024
static struct { _Atomic uint64_t actor, fm; } arms[ARMS_N];   // fm: frame << 32 | mask
static _Atomic uint32_t arms_full;
void coop_check_arm(Cpu *c) {
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed)) return;
    uint64_t a = c->x[0] > 0x10000 ? coop_rd_ptr(c->x[0] + 0x18) : 0;
    uint32_t type = 0;
    if (a <= 0x10000 || !en_cell_of(a) || !coop_rd(c->x[1] + 4, &type, 4)) return;
    uint32_t fr = coop_sess_frame_no(), h = (uint32_t)((a >> 4) * 2654435761u);
    for (int p = 0; p < 8; p++) {
        uint32_t k = (h + (uint32_t)p) % ARMS_N;
        uint64_t was = atomic_load_explicit(&arms[k].actor, memory_order_relaxed);
        if (was != a) {
            // (a slot whose actor has not armed for a second is free again)
            uint64_t fm = atomic_load_explicit(&arms[k].fm, memory_order_relaxed);
            if (was && fr - (uint32_t)(fm >> 32) < 60) continue;
            if (!atomic_compare_exchange_strong(&arms[k].actor, &was, a)) continue;
        }
        uint64_t old = atomic_load_explicit(&arms[k].fm, memory_order_relaxed), nv;
        do {
            uint32_t m = (uint32_t)(old >> 32) == fr ? (uint32_t)old : 0;
            nv = (uint64_t)fr << 32 | m | 1u << (type & 31);
        } while (!atomic_compare_exchange_weak(&arms[k].fm, &old, nv));
        return;
    }
    atomic_fetch_add(&arms_full, 1);
}
static uint32_t arm_mask(uint64_t a) {   // armed in this frame or the one before
    uint32_t h = (uint32_t)((a >> 4) * 2654435761u), fr = coop_sess_frame_no();
    for (int p = 0; p < 8; p++) {
        uint32_t k = (h + (uint32_t)p) % ARMS_N;
        if (atomic_load_explicit(&arms[k].actor, memory_order_relaxed) != a) continue;
        uint64_t fm = atomic_load_explicit(&arms[k].fm, memory_order_relaxed);
        return fr - (uint32_t)(fm >> 32) <= 1 ? (uint32_t)fm : 0;
    }
    return 0;
}
// Events (effects, sounds, blows): a ring the hooks fill and the tick writes out as "e" lines.
#define EV_N 1024
typedef struct { _Atomic int ready; char kind; uint8_t cls, shot, b92, ty; uint32_t aid; uint64_t ns; char a[24], b[24], key[40]; int32_t idx; uint16_t no; float v[9]; } Ev;   // idx, no, v: a shot sample's record index, its shot's number (0 not stated), and its projectile's place, aim point and body velocity ("j")   // ty: a blow's kind (entry +0x90; 10 fire, 11 ice, 12 electric touches)
static Ev evs[EV_N];
static _Atomic uint32_t ev_w, ev_lost;
static Ev *ev_take(void) {
    Ev *e = &evs[atomic_fetch_add(&ev_w, 1) % EV_N];
    if (atomic_load_explicit(&e->ready, memory_order_acquire)) { atomic_fetch_add(&ev_lost, 1); return NULL; }
    e->ns = plat_now_ns();
    return e;
}
static int link_ident(uint64_t a, char *out, size_t n) {   // "L<player id>": this game's Link or another's stand-in
    extern uint64_t coop_world_me;
    if (!a) return 0;
    if (a == coop_world_me) return snprintf(out, n, "L%d", coop_net_id());
    uint64_t co[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS], k = coop_player_actors(co, ids, COOP_MAX_PLAYERS);
    for (int i = 0; i < k; i++) if (co[i] == a) return snprintf(out, n, "L%d", ids[i]);
    return 0;
}
static int any_ident(uint64_t a, char *out, size_t n) {   // a Link, or an actor of the listed kinds
    if (link_ident(a, out, n)) return 1;
    EnCell *m = a ? en_cell_of(a) : NULL;
    if (!m) return 0;
    ident(m, a, out, n);
    return 1;
}
// A shot's sample ("j"): an enemy's shot of its Shooter record (name hash, index) d frames after its shoot, in the game
// that runs the enemy or on its copy: its projectile's place and its aim point (the shootable's +0x100), so check.py
// lays a copy's shot beside its owner's (coop_enemy_shot.c, "A held shot's aim"; PLAN.md "A held beam aimed as its
// owner's"), and its main body's velocity (nan none read), by which tools/coop/shot_replay.py tells a copy's shot that
// flew from one that stayed where it was.
void coop_check_shot(uint64_t enemy, uint32_t key, int32_t idx, int copy, unsigned no, int d, const float p[3], const float aim[3], const float vel[3]) {
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed)) return;
    char id[24];
    if (!enemy || !isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2]) || !any_ident(enemy, id, sizeof id)) return;
    Ev *e = ev_take();
    if (!e) return;
    e->kind = 'j', e->cls = (uint8_t)(d > 255 ? 255 : d), e->shot = (uint8_t)(copy != 0), e->aid = key, e->idx = idx, e->no = (uint16_t)no, e->b[0] = 0, e->key[0] = 0;
    memcpy(e->a, id, sizeof id);
    memcpy(e->v, p, 12), memcpy(e->v + 3, aim, 12), memcpy(e->v + 6, vel, 12);
    atomic_store_explicit(&e->ready, 1, memory_order_release);
}
// What the fruit on an enemy's arrow showed ("ac", coop_enemy_shot.c charge_rec, at phase 0): woken ("fruit"), its sparks
// begun as the bow is drawn ("on"), the draw's end ("full"), the sparks over ("off"), with the arrow's record, whether the
// enemy is a copy here ("c") and how far its bow is drawn, as its equipment user has it. check.py charges_judged lays one
// game's beside the other's: the effects' own rows ("e") name no maker for a fruit's, so they cannot.
void coop_check_charge(uint64_t enemy, uint64_t fruit, uint32_t key, int32_t idx, int copy, const char *ev, float rate) {
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed)) return;
    char id[24], ln[224], nm[40] = "";
    if (!enemy || !any_ident(enemy, id, sizeof id)) return;
    coop_actor_name(fruit, nm, sizeof nm);
    int o = snprintf(ln, sizeof ln, "{\"k\":\"ac\",\"t\":%.6f,\"a\":\"%s\",\"n\":\"%s\",\"rec\":\"%08x/%d\",\"c\":%d,\"ev\":\"%s\",\"r\":%.2f}\n", plat_now_ns() / 1e9, id, nm, key, (int)idx, copy != 0, ev, isfinite(rate) && rate < 1e4f ? rate : 0.f);
    if (o > 0 && o < (int)sizeof ln) fq_put(ln, o);
}
// A shot's use (the uses' census, docs/coop/census.md): every Shooter's shoot (main+0x1bfbc44, x0 the Shooter S, x1 the
// shot record), whoever's: an enemy's own in the game that runs it, a copy's replay of its owner's (the same call), and
// a thing's own Shooter (a beam's shooting its impact). Its projectile is the record's link, [[record+0x28]+0x40] as
// coop_enemy_shot.c jw_add reads it, there since the prepare. A "u" event: its name and place, and its shooter (the
// enemy, by its identity, or the shooter actor's name). The 3-frame state look missed most of them: a pool actor woken
// and put back within it (survey-builder's build/moves-gleeok4: 3 of a rain's 16 burst beams, no impact).
void coop_check_shot_use(uint64_t S, uint64_t r) {
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed) || S < 0x10000 || r < 0x10000) return;
    uint64_t shooter = coop_rd_ptr(S + 0x18), ref = coop_rd_ptr(r + 0x28), proj = ref ? coop_rd_ptr(ref + 0x40) : 0;
    if (proj < 0x10000) return;
    {   // (once a shoot: the owner's goes through this hook again when coop_enemy_shot.c en_shot_hook runs the call inside it)
        static __thread uint64_t last_r;
        static __thread uint32_t last_fr;
        uint32_t fr = coop_sess_frame_no();
        if (r == last_r && fr == last_fr) return;
        last_r = r, last_fr = fr;
    }
    float p[3];
    char pn[40] = "";
    if (!coop_rd(proj + COOP_ACTOR_POS, p, 12) || !isfinite(p[0]) || !coop_actor_name(proj, pn, sizeof pn) || !pn[0]) return;
    char id[24] = "-", sn[24] = "";
    if (shooter > 0x10000 && !any_ident(shooter, id, sizeof id)) {
        uint64_t coop_enemy_holder(uint64_t actor);   // coop_enemy_copy.c
        uint64_t coop_enemy_fruit_maker(uint64_t a);   // coop_enemy_shot.c: an arrow's fruit's enemy
        uint64_t h = coop_enemy_holder(shooter);
        if (!h || !any_ident(h, id, sizeof id)) {
            h = coop_enemy_fruit_maker(shooter);   // (an arrow's fruit shooting its own field: the enemy whose arrow it rode)
            if (!h || !any_ident(h, id, sizeof id)) snprintf(id, sizeof id, "-");
        }
    }
    if (shooter > 0x10000) coop_actor_name(shooter, sn, sizeof sn);
    Ev *e = ev_take();
    if (!e) return;
    e->kind = 'u', e->cls = 0, e->shot = 0, e->aid = 0, e->idx = 0;
    memcpy(e->a, id, sizeof id), memcpy(e->b, sn, sizeof sn);
    for (char *q = e->b; *q; q++) if (*q < 0x20 || *q == '"' || *q == '\\' || *q >= 0x7f) { *q = 0; break; }
    memset(e->key, 0, sizeof e->key);
    memcpy(e->key, pn, sizeof e->key - 1);
    memcpy(e->v, p, 12);
    atomic_store_explicit(&e->ready, 1, memory_order_release);
}
// An effect (main+0xa98cf8) or a sound (main+0xa98d00) started by key on a user (x0), the key's string at x1: by an
// AI node, the enemy sync's replay of one, or anything else that emits by key.
__thread int coop_check_quiet;   // (set by coop_enemy_physfx.c around its make of an owner's carried emit: no "x" or "s")
void coop_check_emit(Cpu *c, int sound) {
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed) || coop_check_quiet) return;
    uint64_t a = user_actor(c->x[0], sound ? 2 : 1);
    char id[24];
    if (!a || !any_ident(a, id, sizeof id)) return;
    Ev *e = ev_take();
    if (!e) return;
    e->kind = sound ? 's' : 'x', e->cls = 0, e->shot = 0, e->aid = 0, e->b[0] = 0;
    memcpy(e->a, id, sizeof id);
    memset(e->key, 0, sizeof e->key);
    if (c->x[1]) coop_rd(c->x[1], e->key, sizeof e->key - 1);
    for (char *q = e->key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    atomic_store_explicit(&e->ready, 1, memory_order_release);
}
// Every effect or sound made on a user (main+0x340b94, the one place an XLink event is set up: x0 the user, x1 the
// call table entry's pointer, whose first word is the key's string; event setup main+0x340f00 has no other caller),
// "y" an effect, "t" a sound: by any path, an AI node's emit by key, the user's own triggers (an AS command's, a
// property's), a component's (footsteps), or the enemy sync's replay. The copy's game made none of a Molduga's dust, a
// Chuchu's ice or an Ice Lizalfos's horn trail (the tester's plays, 2026-11-22), which no node starts and so the "x"
// record never saw; this one judges what is drawn.
// A held effect's or a trail's make (loop_key) carries its event's generation ("ev"), which its end's "q" line carries
// too, so check.py pairs each end with its own make. Paired by key alone, a copy's end of its owner's last spell, told
// at the owner's end and made about 0.54 s after it, fell after the owner's restart 12 ms after that end and read as the
// new spell's end: "ended 2 s or more before its owner's" in beh-live-one-hand, -two-hand and -bow (moblin-builder,
// 2026-11-26). The generation is the system's serial that the event setup main+0x340f00 stores at the event's +0x20,
// and the handle's +4 holds it [read]. It is known only once the emit has run, so for these keys this hook runs the emit
// itself and reads it then: from the handle out (x2) when the caller asked for one, else from the user's newest event
// (the emit puts a made one at the head of the user's list, +0x28, links at +0x3c into the event, and counts it at +0x38
// [read: main+0x340b94]). 0 (not written) when the emit made none. 1: the emit was run here.
static int loop_key(const char *key) {
    size_t n = strlen(key);
    return strstr(key, "Track") || (n >= 4 && !strcmp(key + n - 4, "Loop"));
}
__thread int coop_check_emit_redo;   // (set as this hook runs the emit: coop_spawn.c's entry of it takes it and runs no hook,
                                     // so the hooks before this one, which returned 0, run once per emit, not again inside it)
int coop_check_emit_made(Cpu *c) {
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed) || c->x[0] < 0x10000 || c->x[1] < 0x10000) return 0;
    int what = 1;
    uint64_t user = c->x[0], a = user_actor(user, 1);
    if (!a) a = user_actor(user, 2), what = 2;
    char id[24];
    if (!a || !any_ident(a, id, sizeof id)) return 0;
    uint64_t entry = coop_rd_ptr(c->x[1]), kp = entry > 0x10000 ? coop_rd_ptr(entry) : 0;
    if (kp < 0x10000) return 0;
    char key[sizeof ((Ev *)0)->key];
    memset(key, 0, sizeof key);
    coop_rd(kp, key, sizeof key - 1);
    for (char *q = key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    // (where it was called from, which places its source: "from" the emit's return, x30 at its entry; "from2" the
    // return saved in its caller's frame record, [x29 + 8], which names the caller of a wrapper such as searchAndEmit
    // main+0x340980. The foot component's FootStep and Footprint come from main+0x3291a0 and main+0x33fda4; PLAN.md,
    // the Ice Lizalfos's ice trail. Read before the emit runs below, which changes the registers.)
    uint64_t lr = c->x[30], lr2 = c->x[29] > 0x10000 ? coop_rd_ptr(c->x[29] + 8) : 0;
    uint32_t gen = 0;
    int ran = 0;
    if (loop_key(key)) {
        uint64_t hp = c->x[2];
        int32_t n0 = 0, n1 = 0;
        coop_rd(user + 0x38, &n0, 4);
        coop_check_emit_redo = 1, c->pc = MOD_MAIN_BASE + 0x340b94;
        rt_dispatch(c);
        coop_check_emit_redo = 0, ran = 1;
        uint8_t h[8];
        int16_t ix = -1;
        if (hp > 0x10000 && coop_rd(hp, h, 8) && (memcpy(&ix, h + 2, 2), ix >= 0)) memcpy(&gen, h + 4, 4);
        else if (coop_rd(user + 0x38, &n1, 4) && n1 > n0) {
            int32_t off = 0;
            uint64_t head = coop_rd_ptr(user + 0x28);
            if (head > 0x10000 && coop_rd(user + 0x3c, &off, 4) && coop_rd_ptr(head - (int64_t)off + 0x28) == user) coop_rd(head - (int64_t)off + 0x20, &gen, 4);
        }
    }
    Ev *e = ev_take();
    if (!e) return ran;
    e->kind = what == 2 ? 't' : 'y', e->cls = 0, e->shot = 0, e->aid = 0, e->b[0] = 0, e->idx = (int32_t)gen;
    e->aid = lr >= MOD_MAIN_BASE && lr - MOD_MAIN_BASE < 0x10000000ull ? (uint32_t)(lr - MOD_MAIN_BASE) : 0;
    snprintf(e->b, sizeof e->b, "%#x", lr2 >= MOD_MAIN_BASE && lr2 - MOD_MAIN_BASE < 0x10000000ull ? (unsigned)(lr2 - MOD_MAIN_BASE) : 0u);
    memcpy(e->a, id, sizeof id);
    memcpy(e->key, key, sizeof key);
    atomic_store_explicit(&e->ready, 1, memory_order_release);
    return ran;
}
// An XLink event's end, of a held effect or a trail only (its key ends in Loop or holds Track): a "q" event, "of" "y"
// the effect system's or "t" the sound system's (they may share a key on one actor), "from" where the free returns to.
// main+0x3aab38 frees an event, hot (the system's calc ends one, kills, a failed emit); at its entry x0 is the event,
// whose user is [ev+0x28] and key entry [ev+0x30], as the emit main+0x340b94 stores them (stp x19,x25,[x23,#0x28]), so
// the key's string is [[ev+0x30]] as coop_check_emit_made reads it. check.py's held-effects rule judges a copy left on
// past its owner's end, or ended while its owner's still runs. Not written: the free of an event its emit failed to
// set up (the emit's own call, returning to main+0x340e70), which never played.
static _Atomic uint32_t q_noact;   // (ends of a held effect whose user the table has no actor for: the second's "q_noact")
void coop_check_emit_end(Cpu *c) {
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed) || c->x[0] < 0x10000) return;
    uint64_t lr = c->x[30];
    if (lr == MOD_MAIN_BASE + 0x340e70) return;
    uint64_t user = coop_rd_ptr(c->x[0] + 0x28), entry = coop_rd_ptr(c->x[0] + 0x30), kp = entry > 0x10000 ? coop_rd_ptr(entry) : 0;
    if (user < 0x10000 || kp < 0x10000) return;
    char key[sizeof ((Ev *)0)->key];
    memset(key, 0, sizeof key);
    coop_rd(kp, key, sizeof key - 1);
    for (char *q = key; *q; q++) if (*q < 0x20 || *q >= 0x7f) { *q = 0; break; }
    // (the key before anything else: this free is hot and an event taken for nothing could push one out, which fails the check)
    if (!loop_key(key)) return;
    uint32_t gen = 0;   // (the event's generation, its make's "ev": coop_check_emit_made)
    coop_rd(c->x[0] + 0x20, &gen, 4);
    int what = 1;
    uint64_t a = user_actor(user, 1);
    if (!a) a = user_actor(user, 2), what = 2;
    char id[24];
    if (!a || !any_ident(a, id, sizeof id)) { atomic_fetch_add_explicit(&q_noact, 1, memory_order_relaxed); return; }
    Ev *e = ev_take();
    if (!e) return;
    e->kind = 'q', e->cls = 0, e->shot = 0, e->idx = (int32_t)gen;
    e->aid = lr >= MOD_MAIN_BASE && lr - MOD_MAIN_BASE < 0x10000000ull ? (uint32_t)(lr - MOD_MAIN_BASE) : 0;
    snprintf(e->b, sizeof e->b, "%s", what == 2 ? "t" : "y");
    memcpy(e->a, id, sizeof id);
    memcpy(e->key, key, sizeof key);
    atomic_store_explicit(&e->ready, 1, memory_order_release);
}
// A blow's "Hit" reaction request on an enemy of the sync (coop_enemy_hitfx.c): an "r" event, its key "G" posted by
// this game's own blow or "S" posted for the other game's, then 0 a Link struck the enemy or 1 the enemy struck a
// Link, then the request's properties' hash (check.py "Hit reactions").
void coop_check_reaction(uint64_t actor, const char *key) {
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed)) return;
    char id[24];
    if (!actor || !any_ident(actor, id, sizeof id)) return;
    Ev *e = ev_take();
    if (!e) return;
    e->kind = 'r', e->cls = 0, e->shot = 0, e->aid = 0, e->b[0] = 0;
    memcpy(e->a, id, sizeof id);
    memset(e->key, 0, sizeof e->key);
    snprintf(e->key, sizeof e->key, "%s", key);
    atomic_store_explicit(&e->ready, 1, memory_order_release);
}
// A draw or put-away of what an equipment slot holds (main+0x4f59ec(equipment user, slot, mode), modes 1 draw and 2 put
// away; mode 0 is a drop), of an actor of the listed kinds: by its AI (OneShotEquipmentUserRequestChangeState, the
// equipment user's calc), by a copy's action (under coop_enemy_act.c's mark), or by the enemy sync's replay
// (coop_enemy_copy.c, coop_check_by_sync set). Recorded as an event, "d" or "p" with the slot as its key and who made
// it ("src": act, sync, or empty), since the slot's state byte the call writes holds only for a moment and the
// second's line seldom sees it (PLAN.md step 5 item 8). "from" is where the call returns to (main+ offset, 0 outside
// main): main+0x25260ac is OneShotEquipmentUserRequestChangeState's call (the lifted node), the AI's own draw or
// put-away; other code calls it too, as a part of something else (PLAN.md step 6.1's cliff run: a lookout's drop of its
// horn in its owner's game came with a put-away of that slot, which its copy, whose drop is the sync's, never makes).
__thread int coop_check_by_sync;
void coop_check_equip(Cpu *c) {
    extern __thread uint64_t tl_act_actor;   // coop_enemy_act.c
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed) || (c->x[2] & 0xffffffffu) - 1 > 1) return;
    uint64_t a = c->x[0] > 0x10000 ? coop_rd_ptr(c->x[0] + 0x18) : 0;
    char id[24];
    if (a <= 0x10000 || !en_cell_of(a) || !any_ident(a, id, sizeof id)) return;
    Ev *e = ev_take();
    if (!e) return;
    e->kind = (c->x[2] & 3) == 1 ? 'd' : 'p', e->cls = 0, e->shot = 0;
    uint64_t lr = c->x[30];   // (the hook runs at the function's entry: x30 is its caller's return)
    e->aid = lr >= MOD_MAIN_BASE && lr - MOD_MAIN_BASE < 0x10000000ull ? (uint32_t)(lr - MOD_MAIN_BASE) : 0;
    memcpy(e->a, id, sizeof id);
    snprintf(e->key, sizeof e->key, "%u", (unsigned)(c->x[1] & 0xffffffffu));
    snprintf(e->b, sizeof e->b, "%s", tl_act_actor == a ? "act" : coop_check_by_sync ? "sync" : "");
    atomic_store_explicit(&e->ready, 1, memory_order_release);
}
// A blow between an enemy and a Link, from the contacts a body's hit update (main+0x300a30) is about to build hits from,
// before coop_contact.c takes any out: in the game that runs the enemy its blow lands on the other player's stand-in,
// in that player's game on their Link; both are kept. The entry's class byte +0x0b (0 hit, 1 guarded, 3 guarded at the
// right moment, 4 avoided) and its attack id +0x38. "shot" says a blow was struck by a shot (an arrow, a thrown thing,
// a Link's Earthwake grave): the striking object ([entry+0x68]+0x40, as coop_contact.c enemy_blow_log reads it) is
// neither a body nor in the striker's hand (its equipment slots, or fused to what is in one: the same table on a Link
// as on an enemy). A shot needs no armed attack, so the checker does not hold an enemy's against its owner's arming
// (the first camp play's one FAIL was a Guard Junior's arrow, PLAN.md step 4); and a Link's shot has no stand-in
// sword contact in the other game to match (in the second camp play player 1's arrows were listed as blows its
// stand-in missed).
void coop_check_hits(uint64_t dc) {
    int coop_enemy_in_hand(uint64_t actor, uint64_t enemy);   // coop_enemy_copy.c
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed)) return;
    uint64_t v = coop_rd_ptr(dc + 0x198), o = coop_rd_ptr(dc + 0x1910), l = o ? coop_rd_ptr(o + 0x50) : 0, base;
    int32_t cnt = 0, cap = 0;
    if (!l || !coop_rd(l + 0x18, &cnt, 4) || cnt <= 0 || !coop_rd(l + 8, &cap, 4) || cap <= 0) return;
    if (cnt > cap) cnt = cap;
    if (cnt > 64 || !(base = coop_rd_ptr(l + 0x10))) return;
    char vid[24], bid[24];
    int vlink = link_ident(v, vid, sizeof vid);
    if (!vlink && !any_ident(v, vid, sizeof vid)) return;
    for (int k = 0; k < cnt; k++) {
        uint64_t en_contact_attacker(uint64_t entry);   // coop_enemy_hitfx.c
        uint64_t en = base + (uint64_t)k * 0x1c0, by = en_contact_attacker(en);
        uint64_t r1 = coop_rd_ptr(en + 0x68), w = r1 ? coop_rd_ptr(r1 + 0x40) : 0;
        char wid[24];
        int w_body = w && any_ident(w, wid, sizeof wid);   // (a Link, or an enemy of the record: a body, not a thing)
        // (The striking object, when it is itself an enemy of the record and not the named attacker, is the striker: a
        // body blow. Step 3's sixth gate run logged blows on a Link whose contact named a Junior as the attacker while
        // the striking object was the Dark Bokoblin's own body, 1.6 m off, the Junior 3.4 m and unarmed: research R34 3.)
        // (the named attacker, when the body took its place: "nam". With byte +0x92 at 0, the thrown things' value, the
        // body was thrown by it: in PLAN.md step 6.1's plateau run a Moblin's thrown Bokoblin struck a Link 2.3 s after
        // landing, its contact naming the Moblin; every armed body blow in the records reads 3 there)
        char nid[24];
        nid[0] = 0;
        if (w && w != by && w != v && w_body && !link_ident(w, wid, sizeof wid)) {
            if (!any_ident(by, nid, sizeof nid)) nid[0] = 0;
            by = w;
        }
        int blink = link_ident(by, bid, sizeof bid);
        if (!blink && !any_ident(by, bid, sizeof bid)) continue;
        if (vlink == blink) continue;   // (a Link and a Link, or an enemy and an enemy: not this check's)
        Ev *e = ev_take();
        if (!e) return;
        e->kind = 'h', e->key[0] = 0, e->cls = 0, e->aid = 0, e->b92 = 0xff, e->ty = 0xff;
        memcpy(e->key, nid, sizeof nid);
        coop_rd(en + 0x92, &e->b92, 1), coop_rd(en + 0x90, &e->ty, 1);
        // (a blow whose striking object is a thing, not a body, and not in the striker's hand)
        e->shot = w && !w_body && !coop_enemy_in_hand(w, by);
        memcpy(e->a, vid, sizeof vid), memcpy(e->b, bid, sizeof bid);
        coop_rd(en + 0x0b, &e->cls, 1), coop_rd(en + 0x38, &e->aid, 4);
        atomic_store_explicit(&e->ready, 1, memory_order_release);
    }
}
static void ev_flush(FILE *f) {
    static uint32_t r;
    uint32_t w = atomic_load(&ev_w);
    if (w - r > EV_N) r = w - EV_N;
    for (; r != w; r++) {
        Ev *e = &evs[r % EV_N];
        if (!atomic_load_explicit(&e->ready, memory_order_acquire)) {
            if (w - r < EV_N / 2) break;   // (still being filled: next tick)
            continue;                      // (a hole: its event was lost, ev_lost counts it; not waited on for good)
        }
        fprintf(f, "{\"k\":\"e\",\"t\":%.6f,\"w\":\"%c\",\"a\":\"%s\"", e->ns / 1e9, e->kind, e->a);
        if (e->kind == 'h') fprintf(f, ",\"by\":\"%s\",\"cls\":%u,\"aid\":%u,\"shot\":%u,\"nam\":\"%s\",\"b92\":%u,\"ty\":%u}\n", e->b, e->cls, e->aid, e->shot, e->key, e->b92, e->ty);
        else if (e->kind == 'd' || e->kind == 'p') fputs(",\"key\":", f), put_str(f, e->key), fprintf(f, ",\"src\":\"%s\",\"from\":\"%#x\"}\n", e->b, e->aid);
        else if (e->kind == 'y' || e->kind == 't' || e->kind == 'q') {   // ("ev": a held one's event generation, 0 not written)
            fputs(",\"key\":", f), put_str(f, e->key);
            if (e->kind == 'q') fprintf(f, ",\"of\":\"%s\",\"from\":\"%#x\"", e->b, e->aid);
            else fprintf(f, ",\"from\":\"%#x\",\"from2\":\"%s\"", e->aid, e->b);
            if (e->idx) fprintf(f, ",\"ev\":%u", (uint32_t)e->idx);
            fputs("}\n", f);
        }
        else if (e->kind == 'u') fputs(",\"key\":", f), put_str(f, e->key), fprintf(f, ",\"byn\":\"%s\",\"p\":[%.2f,%.2f,%.2f]}\n", e->b, e->v[0], e->v[1], e->v[2]);
        else if (e->kind == 'j') {
            fprintf(f, ",\"rec\":\"%08x/%d\",\"c\":%u,\"fr\":%u,\"p\":[%.3f,%.3f,%.3f]", e->aid, (int)e->idx, e->shot, e->cls, e->v[0], e->v[1], e->v[2]);
            if (e->no) fprintf(f, ",\"no\":%u", (unsigned)e->no);   // (its shot's number, as its stated or made line gives it: shot_replay.py ties the sample to that shot)
            // (an aim point not set is nan in its x, the rest 0: pose-pack's build/phx-b2, a Chuchu_Ice's shot wrote
            // "aim":[nan,0.000,0.000], which no JSON reader takes. Left out then: check.py judges that sample by its place)
            if (isfinite(e->v[3]) && isfinite(e->v[4]) && isfinite(e->v[5])) fprintf(f, ",\"aim\":[%.3f,%.3f,%.3f]", e->v[3], e->v[4], e->v[5]);
            if (isfinite(e->v[6]) && isfinite(e->v[7]) && isfinite(e->v[8])) fprintf(f, ",\"vel\":[%.2f,%.2f,%.2f]", e->v[6], e->v[7], e->v[8]);
            fputs("}\n", f);
        }
        else fputs(",\"key\":", f), put_str(f, e->key), fputs("}\n", f);
        atomic_store_explicit(&e->ready, 0, memory_order_release);
    }
    static uint32_t lost_said;
    uint32_t lost = atomic_load(&ev_lost);
    if (lost != lost_said) fprintf(f, "{\"k\":\"lost\",\"n\":%u}\n", lost), lost_said = lost;
}

// The frame lines, made at phase 0 (coop_check_frame) and written by the poll's tick (coop_check_tick), which owns the
// file: phase 0 runs on the game's frame thread, the poll on its own; a lock-free hand-over of whole lines.
static char fq[512 * 1024];
static _Atomic int fq_lock;
static int fq_n;
static _Atomic uint32_t fq_lost;
static _Atomic uint64_t rec_me;   // the Player actor the last tick saw (0: out of the world)

static void fq_put(const char *line, int n) {
    while (atomic_exchange_explicit(&fq_lock, 1, memory_order_acquire)) {}
    if (fq_n + n < (int)sizeof fq) memcpy(fq + fq_n, line, (size_t)n), fq_n += n;
    else atomic_fetch_add(&fq_lost, 1);
    atomic_store_explicit(&fq_lock, 0, memory_order_release);
}
static void fq_flush(FILE *f) {   // (copied out under the lock, written after it: phase 0 never waits on the disk)
    static char out[sizeof fq];
    while (atomic_exchange_explicit(&fq_lock, 1, memory_order_acquire)) {}
    int n = fq_n;
    if (n) memcpy(out, fq, (size_t)n), fq_n = 0;
    atomic_store_explicit(&fq_lock, 0, memory_order_release);
    if (n) fwrite(out, 1, (size_t)n, f);
}

// The stand-ins (the frame line's "sl"): each one's id, its weapon's attack byte and the weapon's place (none: no
// weapon). Writes ',"sl":[...]' into out, nothing when there is none; returns the length.
static int stand_ins_json(char *out, int cap) {
    char sb[COOP_MAX_PLAYERS * 96];
    int so = 0, nsl = 0;
    uint64_t coop_eq_weapon(uint64_t actor);   // coop_players.c: a live weapon-kind item, not row 0's leftover
    uint64_t acts[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS], k = coop_player_actors(acts, ids, COOP_MAX_PLAYERS);
    for (int i = 0; i < k && so < (int)sizeof sb - 96; i++) {
        uint64_t eq = coop_rd_ptr(en_comps(acts[i]) + 0x230), w = coop_eq_weapon(acts[i]);
        uint8_t att = 0;
        float wp[3];
        if (eq) coop_rd(eq + 0x660, &att, 1);
        // (a weapon place outside the world is not written: %.3f of a huge finite float is hundreds of characters)
        int nw = w && coop_rd(w + COOP_ACTOR_POS, wp, 12) && fabsf(wp[0]) < 1e6f && fabsf(wp[1]) < 1e6f && fabsf(wp[2]) < 1e6f;
        int r = nw ? snprintf(sb + so, sizeof sb - so, "%s[\"L%d\",%u,%.3f,%.3f,%.3f]", nsl ? "," : "", ids[i], att, wp[0], wp[1], wp[2])
                   : snprintf(sb + so, sizeof sb - so, "%s[\"L%d\",%u]", nsl ? "," : "", ids[i], att);
        if (r < 0 || r >= (int)sizeof sb - so) { sb[so] = 0; break; }   // (no room: the entry left out whole)
        so += r, nsl++;
    }
    if (!nsl) return 0;
    int n = snprintf(out, (size_t)cap, ",\"sl\":[%s]", sb);
    return n > 0 && n < cap ? n : 0;
}

// The riders (the frame line's "rd", PLAN.md "Animals: one world" item 9, the Lynel's report): this game's Link and each
// stand-in that sits on, or is placed on, a mount the sync lists, as [who, the mount's id, its place in the mount's root
// frame x y z]: who "me" for this Link, "L<id>" for a stand-in. Its mount: what its Rider rides (riding word +0x38 1, the
// link +0x28/+0x30) or, for a stand-in, the mount its owner's game states it on (coop_mount.c coop_mount_rides).
static uint64_t rider_mount(uint64_t actor) {
    uint64_t k = en_comps(actor), r = k ? coop_rd_ptr(k + 0x410) : 0, ref = r ? coop_rd_ptr(r + 0x28) : 0, a = ref ? coop_rd_ptr(ref + 0x40) : 0;
    int32_t on = 0;
    uint32_t id = 0, rid = 0;
    if (!r || !coop_rd(r + 0x38, &on, 4) || on != 1 || !a || !coop_rd(r + 0x30, &id, 4) || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    return a;
}
static int rider_json(char *out, int cap, const char *who, uint64_t actor, uint64_t mount) {
    EnCell *m = mount ? en_cell_of(mount) : NULL;
    float pose[7], p[3];
    if (!m || !coop_rd(actor + COOP_ACTOR_POS, p, 12)) return 0;
    en_pose_of(mount, pose);
    float x = pose[3], y = pose[4], z = pose[5], w = pose[6], d[3] = {p[0] - pose[0], p[1] - pose[1], p[2] - pose[2]};
    // (R^T d, R the mount's turn as its quaternion)
    float R[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                  2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)};
    float l[3];
    for (int r = 0; r < 3; r++) l[r] = R[0 * 3 + r] * d[0] + R[1 * 3 + r] * d[1] + R[2 * 3 + r] * d[2];
    for (int k = 0; k < 3; k++) if (!isfinite(l[k]) || fabsf(l[k]) > 1e4f) return 0;
    char id[24];
    ident(m, mount, id, sizeof id);
    int n = snprintf(out, (size_t)cap, "[\"%s\",\"%s\",%.3f,%.3f,%.3f]", who, id, l[0], l[1], l[2]);
    return n > 0 && n < cap ? n : 0;
}
static int riders_json(char *out, int cap) {
    char rb[COOP_MAX_PLAYERS * 96 + 96];
    int ro = 0, nr = 0;
    uint64_t link = coop_player_actor(), lm = link ? rider_mount(link) : 0;
    if (lm) { int r = rider_json(rb, (int)sizeof rb, "me", link, lm); if (r) ro += r, nr++; }
    uint64_t acts[COOP_MAX_PLAYERS];
    int ids[COOP_MAX_PLAYERS], k = coop_player_actors(acts, ids, COOP_MAX_PLAYERS);
    uint64_t coop_mount_rides(int net_id);   // coop_mount.c: the actor of this game's copy of the mount its owner states that player on
    for (int i = 0; i < k && ro < (int)sizeof rb - 96; i++) {
        uint64_t mm = coop_mount_rides(ids[i]);
        if (!mm) mm = rider_mount(acts[i]);
        if (!mm) continue;
        char who[12];
        snprintf(who, sizeof who, "L%d", ids[i]);
        if (nr && ro < (int)sizeof rb - 1) rb[ro++] = ',';
        int r = rider_json(rb + ro, (int)sizeof rb - ro, who, acts[i], mm);
        if (r) ro += r, nr++; else if (nr) ro--;
    }
    if (!nr) return 0;
    rb[ro] = 0;
    int n = snprintf(out, (size_t)cap, ",\"rd\":[%s]", rb);
    return n > 0 && n < cap ? n : 0;
}

// Once a frame, at actor phase 0: the "f" line (above). The places, the clips and the attack bits are the previous
// frame's, its update having ended; the attack bits are found by arm_mask, which takes "this frame or the one before".
// An actor's Liftable state as EnState.lift states it (coop_enemy_copy.c en_copy_phase0): 0 with no Liftable, else
// 0x80 | its state (2 to 4 bound, 6 thrown), read in the actor's own game, owner or copy. The frame line carries it, so
// the checker can tell a body that was thrown (PLAN.md step 6.2, the Zombie_Boss run of survey 5: an electric Chuchu's own
// body blows, its contact naming another enemy as the attacker, were taken for a throw).
static unsigned liftable_of(uint64_t a) {
    uint64_t lb = coop_rd_ptr(coop_rd_ptr(a + 0x228) + 0x300);
    uint8_t on = 0;
    int32_t ls = 0;
    if (!lb) return 0;
    if (coop_rd(lb + 0x30, &on, 1) && (on & 1)) coop_rd(lb + 0x34, &ls, 4);
    return 0x80u | (ls >= 0 && ls < 16 ? (unsigned)ls : 0x7fu);
}
// ---- The census: every actor made within CENSUS_M of a Link, and its going (check.py's census, docs/coop/census.md).
// The King Gleeok's rain attack made ice pillars in one game and none in the other in the tester's play of 2026-11-23,
// and no check saw it: each compared what both games had of the enemies, not what each game made. So each game writes
// one "mk" line per actor the game marks created (main+0x54cb00, coop_ent_id.c coop_ent_created_hook) within
// CENSUS_M of this game's Link or a stand-in: its name, place, its own number (the actor's address, to pair its "rm"),
// and what made it (its parent by the relation's walk, coop_enemy_rel.c; the spawn sync, made here by name for another
// game; else the nearest enemy of the sync within 30 m, "near"), and one "rm" line when a noted actor goes (state 7 or
// on, or another actor in its place). The hook only posts the actor to a ring (any thread); the line is made at the
// check's frame CENSUS_WAIT frames later, when the relation has keyed a child and the actor stands where it was put.
// Nothing per frame but that ring's new entries and, once in CENSUS_GONE_EVERY frames, a look at the noted actors.
// TOTK_COOP_CENSUS=0: none.
#define CENSUS_N 4096
#define CENSUS_M 150.f
#define CENSUS_SKY_M 260.f
#define CENSUS_STAR_M 1500.f   // (a shooting star and its Star Fragment: made hundreds of metres off, build/star-sync2 277 m, and landed about 950 m off, star-sync3)
#define CENSUS_WAIT 10
#define CENSUS_TRACK 2048
#define CENSUS_GONE_EVERY 30
static struct { _Atomic uint64_t actor; uint64_t ns; uint32_t frame; float p0[3]; uint8_t far; } cen[CENSUS_N];   // (p0: its place as the game marked it created; far: noted within CENSUS_STAR_M, coop_census_created_far)
static _Atomic uint32_t cen_w, cen_lost;
static uint32_t cen_again;   // (marks of an actor already noted: census_frame, the check's thread alone)
static uint32_t cen_reused;  // ("rm" lines of an actor whose address was made again before the gone look saw it go)
static struct { uint64_t actor; uint32_t gen, rk; char name[40], by[32], byn[40]; int8_t st; } cen_track[CENSUS_TRACK];   // (rk: its relation key, 0 not known yet)   // (st: its state at the last look, the uses' census)
#define CENSUS_USE_EVERY 3   // frames between two looks at the noted actors' states (the uses' census)
static void put_name(char *b, int *o, int n, const char *s);   // (below)
int coop_census_on(void) {
    static int on = -1;
    if (on < 0) { const char *v = cfg_get("TOTK_COOP_CENSUS"); on = !(v && *v == '0'); }
    return on && atomic_load_explicit(&ev_on, memory_order_relaxed);
}
// A lightning strike made in this game (coop_elem.c, at the strike main+0x21c43b4): an "ls" line with its place, "own" 1
// for one of this game's own (its storm's, an arrow's, a node's) and 0 for another game's shown here, and "st" 1 when it
// came from the storm's two callers. check.py strikes_judged pairs the two games' strikes by place and time, so a storm
// strike is in both games once and no game shows one of its own beside the roller's (docs/coop/world-spawners.md "Storm
// lightning strikes twice"). The strike's LightningStrike actor, which main+0x21c43b4 takes from the thunder manager's
// pool, gets its "mk" line too: in build/storm-sync2 and storm-ctl1 each game had one LightningStrike "mk" per "ls" line
// (6 and 6, 13 and 13), and storm-sync1's one more in game B was the object mirror's copy; check.py judges the blasts
// from those "mk" lines only where their count reaches the "ls" lines' (strike_makes_judged). Any thread.
void coop_census_strike(const float p[3], int own, int storm) {
    if (!coop_census_on() || !p || !isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2])) return;
    char ln[160];
    int o = snprintf(ln, sizeof ln, "{\"k\":\"ls\",\"t\":%.6f,\"p\":[%.2f,%.2f,%.2f],\"own\":%d,\"st\":%d}\n", plat_now_ns() / 1e9, p[0], p[1], p[2], own ? 1 : 0, storm ? 1 : 0);
    if (o > 0 && o < (int)sizeof ln) fq_put(ln, o);
}
// A placed thing that went or was taken away here, and what became of it (coop_players.c "A thing taken away here on
// another game's word"): a "pg" line with its placement hash (the same in every game), why, the state ("asked", "asked
// again", "gone", "stands", "again", "unloaded"), its record's flags and the actor on the record. tools/coop/once_check.py.
void coop_census_placed(const char *name, uint64_t hash, const float p[3], const char *why, const char *state, int answer, uint32_t rec, uint64_t occ, float after) {
    if (!coop_census_on()) return;
    char ln[320];
    int o = snprintf(ln, sizeof ln, "{\"k\":\"pg\",\"t\":%.6f,\"n\":", plat_now_ns() / 1e9);
    put_name(ln, &o, (int)sizeof ln, name);
    o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"h\":\"%016llx\",\"p\":[%.2f,%.2f,%.2f],\"why\":\"%s\",\"s\":\"%s\",\"r\":%d,\"rec\":\"%08x\",\"on\":\"%llx\",\"dt\":%.2f}\n",
                  (unsigned long long)hash, p[0], p[1], p[2], why, state, answer, rec, (unsigned long long)occ, after);
    if (o > 0 && o < (int)sizeof ln) fq_put(ln, o);
}
static void census_post(uint64_t actor, int far);
void coop_census_created(uint64_t actor) { census_post(actor, 0); }   // (coop_ent_id.c, after the game marked it created; any thread)
// A shooting star or its Star Fragment this game made, given by the object mirror's take (coop_enemy_loot.c
// coop_enemy_loot_made): noted within CENSUS_STAR_M, as only this one is told apart from an ordinary Item_Ore_J
// (docs/coop/sky-drops.md).
void coop_census_created_far(uint64_t actor) { census_post(actor, 1); }
static void census_post(uint64_t actor, int far) {
    if (!actor) return;
    uint32_t i = atomic_fetch_add(&cen_w, 1) % CENSUS_N;
    if (atomic_load_explicit(&cen[i].actor, memory_order_acquire)) { atomic_fetch_add(&cen_lost, 1); return; }   // (the drain is behind)
    cen[i].ns = plat_now_ns(), cen[i].frame = coop_sess_frame_no(), cen[i].far = (uint8_t)far;
    // (its place now, before it moves: a thrown rock has flown by the line's frame, and the two games' rocks are 50 to
    // 100 ms apart in flight, the lead's read of survey-builder's build/moves-bokoblin1)
    if (!coop_rd(actor + COOP_ACTOR_POS, cen[i].p0, 12)) cen[i].p0[0] = cen[i].p0[1] = cen[i].p0[2] = NAN;
    atomic_store_explicit(&cen[i].actor, actor, memory_order_release);
}
// A make's maker known only to the co-op code (docs/coop/census.md, "Makers the co-op code names"): the object mirror's
// copy of another game's object, the equipment sync's create in a copy enemy's slot, a stand-in's gear. A copy is shown
// as its original is, so the census pairs nothing for it, and it stood unpaired in its game while it lived: B's iron
// boxes and Weapon_Bow_003, gone in under a second, too short for the audit's once-a-second list of the mirror's
// copies; B's Weapon_Lsword_113 copy, 6 m from where it was made by its first listing (inet-150, inet-150g, inet-lan,
// the census's single rows, read 2026-11-25). The co-op code posts the actor here when it has it (any thread), and
// census_frame writes an "mkby" line for it, before or after its "mk" line: check.py merges them by address and name.
#define CEN_MB_N 512
static struct { _Atomic uint64_t actor; uint8_t tag; } cen_mb[CEN_MB_N];
static _Atomic uint32_t cen_mb_w, cen_mb_lost;
static uint32_t cen_mb_r;
static const char *const cen_mb_tag[] = {"", "mirror", "equip", "standin"};
void coop_census_maker(uint64_t actor, int tag) {   // tag: 1 the object mirror, 2 the equipment sync, 3 a stand-in's gear
    if (!actor || tag < 1 || tag > 3 || !coop_census_on()) return;
    uint32_t i = atomic_fetch_add(&cen_mb_w, 1) % CEN_MB_N;
    if (atomic_load_explicit(&cen_mb[i].actor, memory_order_acquire)) { atomic_fetch_add(&cen_mb_lost, 1); return; }
    cen_mb[i].tag = (uint8_t)tag;
    atomic_store_explicit(&cen_mb[i].actor, actor, memory_order_release);
}
static void put_name(char *b, int *o, int n, const char *s) {   // (a name as a JSON string: printable, no quote or backslash)
    *o += snprintf(b + *o, (size_t)(n - *o), "\"");
    for (; *s && *o < n - 2; s++) if ((unsigned char)*s >= 0x20 && *s != '"' && *s != '\\') b[(*o)++] = *s;
    *o += snprintf(b + *o, (size_t)(n - *o), "\"");
}
// A sky drop's fall (docs/coop/sky-drops.md): each noted Obj_SkyFallenBox* and FldObj_ShootingStar gets an "sk" line every SKY_EVERY frames while
// it moves (0.05 m or more since its last line), and one when it comes to rest, with its place and its +0x10 ("g"), so
// check.py can pair the two games' blocks by where and when each landed. A rest counts only once the block has fallen
// SKY_FALL_M below its first line: one still for a moment after its make, up in the sky, is not a landing (the lead's
// review of 557ecb0cc). At most SKY_N blocks at once; the rest are counted.
#define SKY_N 16
#define SKY_EVERY 6
#define SKY_FALL_M 20.0f
static struct { uint64_t actor; uint32_t gen; float last[3], y0; uint8_t rest; char name[40]; } sky_t[SKY_N];   // (y0: its height at its first line)
static uint32_t sky_full;
// Test hook TOTK_COOP_TEST_STAR_GO=1 (tools/coop/sky_test.ps1 -Kind star, game B only): this game's Link is sent to
// where a shooting star ended (it rested or went, after its fall), through its own TOTK_COOP_TRAVEL_FILE, once: a player
// walks to the fragment the same way (docs/coop/sky-drops.md). A number over 1: that many seconds after it ended (sky_test.ps1
// -Wait: does it still stand there, left alone?); till then this is asked again each look (p NULL).
static void star_go(const float at[3]) {
    static int went;
    static float p[3];
    static uint64_t ended;
    const char *go = cfg_get("TOTK_COOP_TEST_STAR_GO"), *tf = cfg_get("TOTK_COOP_TRAVEL_FILE");
    if (went || !go || atof(go) < 1 || !tf || !*tf) return;
    if (at) memcpy(p, at, 12), ended = plat_now_ns() | 1;   // (of two stars, the later's)
    if (!ended || (atof(go) > 1 && (double)(plat_now_ns() - ended) / 1e9 < atof(go))) return;
    FILE *f = fopen(tf, "w");
    if (!f) return;
    fprintf(f, "1 starland %.1f,%.1f,%.1f\n", p[0], p[1] + 0.3f, p[2]);   // (where the star lies, on the ground: 3 m beside and above it a Link fell or slid, build/star-sync4 and -sync6)
    fclose(f);
    went = 1;
    rt_log("coop: star: test: this Link sent to where the star ended, %.1f %.1f %.1f", p[0], p[1], p[2]);
}
static void sky_track(uint32_t fr) {
    static uint32_t at;
    if (fr - at < SKY_EVERY) return;
    at = fr;
    star_go(NULL);
    for (int k = 0; k < CENSUS_TRACK; k++) {   // (new blocks among the noted actors)
        uint64_t a = cen_track[k].actor;
        if (a <= 1 || (strncmp(cen_track[k].name, "Obj_SkyFallenBox", 16) && strcmp(cen_track[k].name, "FldObj_ShootingStar"))) continue;
        int have = 0, free = -1;
        for (int i = 0; i < SKY_N; i++) {
            if (sky_t[i].actor == a && sky_t[i].gen == cen_track[k].gen) have = 1;
            else if (free < 0 && !sky_t[i].actor) free = i;
        }
        if (have) continue;
        if (free < 0) { sky_full++; continue; }
        sky_t[free].actor = a, sky_t[free].gen = cen_track[k].gen, sky_t[free].rest = 0;
        sky_t[free].last[0] = sky_t[free].last[1] = sky_t[free].last[2] = sky_t[free].y0 = NAN;
        snprintf(sky_t[free].name, sizeof sky_t[free].name, "%s", cen_track[k].name);
    }
    char ln[256];
    for (int i = 0; i < SKY_N; i++) {
        uint64_t a = sky_t[i].actor;
        int32_t st = 0;
        uint32_t g = 0;
        float p[3];
        if (!a) continue;
        if (!coop_rd(a + COOP_ACTOR_STATE, &st, 4) || !coop_rd(a + 0x10, &g, 4) || g != sky_t[i].gen || st < 2 || st > 6 ||
            !coop_rd(a + COOP_ACTOR_POS, p, 12) || !isfinite(p[0])) {
            // (a shooting star dies at its landing, docs/coop/sky-drops.md "Shooting stars": its last place, once it has
            // fallen, is its landing, written as a rest with "gone")
            if (!sky_t[i].rest && !strcmp(sky_t[i].name, "FldObj_ShootingStar") && isfinite(sky_t[i].last[1]) && isfinite(sky_t[i].y0) &&
                sky_t[i].last[1] <= sky_t[i].y0 - SKY_FALL_M) {
                int o = snprintf(ln, sizeof ln, "{\"k\":\"sk\",\"t\":%.6f,\"n\":", plat_now_ns() / 1e9);
                put_name(ln, &o, (int)sizeof ln, sky_t[i].name);
                o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"id\":\"%llx\",\"g\":%u,\"p\":[%.2f,%.2f,%.2f],\"rest\":1,\"gone\":1}\n", (unsigned long long)a,
                              sky_t[i].gen, sky_t[i].last[0], sky_t[i].last[1], sky_t[i].last[2]);
                if (o < (int)sizeof ln) fq_put(ln, o);
            }
            sky_t[i].actor = 0;
            continue;
        }
        float dx = p[0] - sky_t[i].last[0], dy = p[1] - sky_t[i].last[1], dz = p[2] - sky_t[i].last[2];
        int moved = !isfinite(sky_t[i].last[0]) || dx * dx + dy * dy + dz * dz >= 0.05f * 0.05f;
        if (!isfinite(sky_t[i].y0)) sky_t[i].y0 = p[1];
        int fell = p[1] <= sky_t[i].y0 - SKY_FALL_M;
        if (!moved && (sky_t[i].rest || !fell)) continue;   // (still before its fall: no line, and no rest)
        int o = snprintf(ln, sizeof ln, "{\"k\":\"sk\",\"t\":%.6f,\"n\":", plat_now_ns() / 1e9);
        put_name(ln, &o, (int)sizeof ln, sky_t[i].name);
        o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"id\":\"%llx\",\"g\":%u,\"p\":[%.2f,%.2f,%.2f],\"rest\":%d,\"st\":%d}\n", (unsigned long long)a, g, p[0], p[1], p[2], !moved, (int)st);
        if (o < (int)sizeof ln) fq_put(ln, o);
        if (!moved && !sky_t[i].rest && fell && !strcmp(sky_t[i].name, "FldObj_ShootingStar")) star_go(p);
        sky_t[i].rest = (uint8_t)!moved;
        memcpy(sky_t[i].last, p, 12);
    }
}
static void census_frame(uint64_t me, float lp[][3], int nl) {
    static uint32_t r;
    uint32_t fr = coop_sess_frame_no(), w = atomic_load(&cen_w);
    char ln[512];
    // (the enemies of the sync here, listed once for this frame's lines: a load hands over hundreds of actors at once)
    static uint64_t ea_l[256], eh_l[256];
    static float ep_l[256][3];
    static int ek_l[256];
    int ne = -1;
    {   // (the makers the co-op code names, coop_census_maker; first a line saying this record has them, and whether the
        // birds, fish and insects are synced here, which decides whether one of them made in one game alone is a miss)
        static int said_on;
        if (!said_on) {
            said_on = 1;
            int o = snprintf(ln, sizeof ln, "{\"k\":\"mkby\",\"t\":%.6f,\"id\":\"0\",\"by\":\"on\",\"an\":%d}\n", plat_now_ns() / 1e9, 1);
            if (o < (int)sizeof ln) fq_put(ln, o);
        }
        uint32_t mw = atomic_load(&cen_mb_w);
        for (int guard = 0; cen_mb_r != mw && guard < 256; guard++) {
            uint32_t i = cen_mb_r % CEN_MB_N;
            uint64_t a = atomic_load_explicit(&cen_mb[i].actor, memory_order_acquire);
            if (!a) { if (mw - cen_mb_r < CEN_MB_N / 2) break; cen_mb_r++; continue; }   // (being filled: next frame)
            int tag = cen_mb[i].tag;
            atomic_store_explicit(&cen_mb[i].actor, 0, memory_order_release), cen_mb_r++;
            char nm[40] = "";
            if (!coop_actor_name(a, nm, sizeof nm) || !nm[0]) continue;
            int o = snprintf(ln, sizeof ln, "{\"k\":\"mkby\",\"t\":%.6f,\"id\":\"%llx\",\"n\":", plat_now_ns() / 1e9, (unsigned long long)a);
            put_name(ln, &o, (int)sizeof ln, nm);
            o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"by\":\"%s\"}\n", cen_mb_tag[tag]);
            if (o < (int)sizeof ln) fq_put(ln, o);
        }
    }
    for (int guard = 0; r != w && guard < 512; guard++) {
        uint32_t i = r % CENSUS_N;
        uint64_t a = atomic_load_explicit(&cen[i].actor, memory_order_acquire);
        if (!a) { if (w - r < CENSUS_N / 2) break; r++; continue; }   // (being filled: next frame; a hole far behind is skipped)
        if (fr - cen[i].frame < CENSUS_WAIT) break;
        uint64_t ns = cen[i].ns;
        float p0[3] = {cen[i].p0[0], cen[i].p0[1], cen[i].p0[2]};
        int far = cen[i].far;
        atomic_store_explicit(&cen[i].actor, 0, memory_order_release), r++;
        char nm[40] = "";
        float p[3];
        int32_t st = 0;
        if (!coop_actor_name(a, nm, sizeof nm) || !nm[0] || !coop_rd(a + COOP_ACTOR_POS, p, 12) || !isfinite(p[0])) continue;
        // (a sky drop's block, coop_enemy_fx.c "The sky drops", is made 120 to 180 m (xz) from its Link and 600 m up: within
        // CENSUS_SKY_M, so the tester's block in build/sessions/20261128-025952 was in neither game's census)
        // (a shooting star, which only a star makes, by its name; a Star Fragment only when the mirror's take gave it, so
        // an ordinary Item_Ore_J lying 150 to 1500 m off is not noted: the lead's review of d0b018f00)
        int sky = !strncmp(nm, "Obj_SkyFallenBox", 16), star = !strcmp(nm, "FldObj_ShootingStar") || far;
        if (near_link(p, lp, nl) > (star ? CENSUS_STAR_M : sky ? CENSUS_SKY_M : CENSUS_M)) continue;
        { int coop_sage_is_copy(uint64_t actor); if (coop_sage_is_copy(a)) continue; }   // (a Sage copy: its player's Sage, shown here; not this game's make)
        {   // (one line per actor until its "rm": the game marks one created more than once, at state 3 and again at 4, and
            // 141 of game A's 196 actors had two or more lines in build/survey-census2)
            uint32_t g0 = 0;
            coop_rd(a + 0x10, &g0, 4);
            int seen = 0;
            for (int k = 0; k < CENSUS_TRACK; k++) {
                uint32_t h = (uint32_t)((a >> 4) + (uint64_t)k) % CENSUS_TRACK;
                if (!cen_track[h].actor) break;   // (the end of its probe: never noted)
                if (cen_track[h].actor != a) continue;
                if (cen_track[h].gen == g0) { seen = 1; break; }
                // (another actor noted at this address, gone before the gone look below saw it: its "rm" first, so the
                // record has the old one's end before the new one's start. Its line came after the new one's "mk", and
                // check.py, one actor per address until its rm, left the new one out: 5 of game B's 14 guards' FireFruit
                // in pose-pack's build/phx-b2)
                int o = snprintf(ln, sizeof ln, "{\"k\":\"rm\",\"t\":%.6f,\"n\":", plat_now_ns() / 1e9);
                put_name(ln, &o, (int)sizeof ln, cen_track[h].name);
                o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"id\":\"%llx\",\"p\":[0.00,0.00,0.00],\"reused\":1}\n", (unsigned long long)a);
                if (o < (int)sizeof ln) fq_put(ln, o);
                cen_track[h].actor = 1, cen_reused++;
            }
            if (seen) { cen_again++; continue; }   // (counted in the "mkagain" line)
        }
        coop_rd(a + COOP_ACTOR_STATE, &st, 4);
        if (ne < 0)
            for (int k = ne = 0; k < EN_MAP_N && ne < 256; k++) {
                uint64_t ea = atomic_load_explicit(&en_map[k].actor, memory_order_relaxed);
                if (ea > 1 && coop_rd(ea + COOP_ACTOR_POS, ep_l[ne], 12)) ea_l[ne] = ea, eh_l[ne] = en_map[k].hash, ek_l[ne] = k, ne++;
            }
        // (what made it: its parent by the relation; one the spawn sync made here for another game; else the nearest enemy)
        int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb);   // coop_enemy_rel.c
        int coop_spawn_made_for_other(uint64_t actor);                           // coop_spawn_sync.c
        uint64_t pa = 0;
        uint32_t pb = 0;
        char by[32] = "", byn[40] = "";
        float near_m = -1.f;
        int near_armed = 0;
        if (coop_enemy_rel_parent(a, &pa, &pb)) {
            snprintf(by, sizeof by, "rel:%016llx", (unsigned long long)pa);
            for (int k = 0; k < ne; k++) if (eh_l[k] == pa) { coop_actor_name(ea_l[k], byn, sizeof byn); break; }
        } else if (coop_spawn_made_for_other(a)) snprintf(by, sizeof by, "spawn");
        else {
            float bd = 30.f * 30.f;
            for (int k = 0; k < ne; k++) {
                EnCell *m = &en_map[ek_l[k]];
                uint64_t ea = ea_l[k];
                const float *q = ep_l[k];
                if (ea == a) continue;
                float d = (q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]) + (q[2] - p[2]) * (q[2] - p[2]);
                if (d >= bd) continue;
                char id[24];
                if (!ident(m, ea, id, sizeof id)) continue;
                bd = d, snprintf(by, sizeof by, "near:%s", id), coop_actor_name(ea, byn, sizeof byn);
                near_m = sqrtf(d), near_armed = arm_mask(ea) != 0;   // (armed in this frame or the one before: an attack on)
            }
        }
        int o = snprintf(ln, sizeof ln, "{\"k\":\"mk\",\"t\":%.6f,\"n\":", ns / 1e9);
        put_name(ln, &o, (int)sizeof ln, nm);
        o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"p\":[%.2f,%.2f,%.2f],\"id\":\"%llx\",\"st\":%d,\"by\":\"%s\",\"byn\":", p[0], p[1], p[2], (unsigned long long)a, (int)st, by);
        put_name(ln, &o, (int)sizeof ln, byn);
        if (isfinite(p0[0])) o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"p0\":[%.2f,%.2f,%.2f]", p0[0], p0[1], p0[2]);
        if (near_m >= 0) o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"nm\":%.1f,\"arm\":%d", near_m, near_armed);
        uint32_t coop_enemy_rel_key(uint64_t child);   // coop_enemy_rel.c: a holder, reserve or Shooter child's relation key
        uint32_t rk = coop_enemy_rel_key(a);
        if (rk) o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"rk\":\"%08x\"", rk);
        o += snprintf(ln + o, sizeof ln - (size_t)o, "}\n");
        if (o < (int)sizeof ln) fq_put(ln, o);
        for (int k = 0; k < CENSUS_TRACK; k++) {   // (noted, for its "rm": a free entry, or one whose actor went unseen)
            uint32_t h = (uint32_t)((a >> 4) + (uint64_t)k) % CENSUS_TRACK;
            if (cen_track[h].actor > 1) continue;   // (0 free, 1 one gone: both taken)
            uint32_t g = 0;
            coop_rd(a + 0x10, &g, 4);
            cen_track[h].actor = a, cen_track[h].gen = g, snprintf(cen_track[h].name, sizeof cen_track[h].name, "%s", nm);
            snprintf(cen_track[h].by, sizeof cen_track[h].by, "%s", by), snprintf(cen_track[h].byn, sizeof cen_track[h].byn, "%s", byn);
            cen_track[h].st = (int8_t)st, cen_track[h].rk = rk;
            break;
        }
    }
    // The uses' census: a pooled actor (a Shooter's shots and impacts, made once at the load in both games: the King
    // Gleeok's Drake_Burst_Beam_Small_Ice 33 in A and 32 in B in survey-builder's build/moves-gleeok1, none made by a
    // rain) is used by waking it, its state going from 6 (asleep) to awake, and put back to sleep after. So each noted
    // actor's state is looked at every CENSUS_USE_EVERY frames: a "wk" line when it wakes (its place then, a shot's start
    // or an impact's place) and an "sl" line when it goes back to sleep (its place then: where a shot ended), with the
    // maker noted at its make (its Shooter's enemy by the relation). docs/coop/census.md.
    static uint32_t use_at;
    if (fr - use_at >= CENSUS_USE_EVERY) {
        use_at = fr;
        for (int k = 0; k < CENSUS_TRACK; k++) {
            uint64_t a = cen_track[k].actor;
            int32_t st = 0;
            uint32_t g = 0;
            if (a <= 1 || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || !coop_rd(a + 0x10, &g, 4) || g != cen_track[k].gen || st < 2 || st > 6) continue;
            if (!cen_track[k].rk) {   // (its relation known after its "mk" line: said once, so check.py pairs it by the key; the Talus's ore
                // in survey-builder's moves-four1 was A's before its attach, its key a moment later, and did not pair)
                uint32_t coop_enemy_rel_key(uint64_t child);
                int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb);
                uint32_t rk = coop_enemy_rel_key(a);
                uint64_t pa = 0;
                uint32_t pb = 0;
                if (rk) {
                    cen_track[k].rk = rk;
                    if (coop_enemy_rel_parent(a, &pa, &pb)) snprintf(cen_track[k].by, sizeof cen_track[k].by, "rel:%016llx", (unsigned long long)pa);
                    int o = snprintf(ln, sizeof ln, "{\"k\":\"mkrel\",\"t\":%.6f,\"id\":\"%llx\",\"rk\":\"%08x\",\"by\":\"%s\"}\n", plat_now_ns() / 1e9, (unsigned long long)a, rk, cen_track[k].by);
                    if (o < (int)sizeof ln) fq_put(ln, o);
                }
            }
            int was = cen_track[k].st;
            cen_track[k].st = (int8_t)st;
            int wake = was == 6 && st != 6, sleep = was != 6 && st == 6 && was >= 2;
            if (!wake && !sleep) continue;
            float p[3] = {0, 0, 0};
            coop_rd(a + COOP_ACTOR_POS, p, 12);
            if (!isfinite(p[0])) continue;
            if (strncmp(cen_track[k].by, "rel:", 4)) {   // (its shooter by the relation, known now if not at its make: a pool
                // made at the load is walked by its Shooter's enemy later, survey-uses1's bullets "near" at their make)
                int coop_enemy_rel_parent(uint64_t child, uint64_t *pa, uint32_t *pb);   // coop_enemy_rel.c
                uint64_t pa = 0;
                uint32_t pb = 0;
                if (coop_enemy_rel_parent(a, &pa, &pb)) {
                    snprintf(cen_track[k].by, sizeof cen_track[k].by, "rel:%016llx", (unsigned long long)pa);
                    for (int q = 0; q < EN_MAP_N; q++) {
                        uint64_t ea = atomic_load_explicit(&en_map[q].actor, memory_order_relaxed);
                        if (ea > 1 && en_map[q].hash == pa) { coop_actor_name(ea, cen_track[k].byn, sizeof cen_track[k].byn); break; }
                    }
                }
            }
            int o = snprintf(ln, sizeof ln, "{\"k\":\"%s\",\"t\":%.6f,\"n\":", wake ? "wk" : "sl", plat_now_ns() / 1e9);
            put_name(ln, &o, (int)sizeof ln, cen_track[k].name);
            o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"p\":[%.2f,%.2f,%.2f],\"id\":\"%llx\",\"by\":\"%s\",\"byn\":", p[0], p[1], p[2], (unsigned long long)a, cen_track[k].by);
            put_name(ln, &o, (int)sizeof ln, cen_track[k].byn);
            o += snprintf(ln + o, sizeof ln - (size_t)o, "}\n");
            if (o < (int)sizeof ln) fq_put(ln, o);
        }
    }
    sky_track(fr);
    static uint32_t gone_at;
    if (fr - gone_at < CENSUS_GONE_EVERY) return;
    gone_at = fr;
    for (int k = 0; k < CENSUS_TRACK; k++) {
        uint64_t a = cen_track[k].actor;
        if (a <= 1) continue;
        int32_t st = 0;
        uint32_t g = 0;
        float p[3] = {0, 0, 0};
        int read = coop_rd(a + COOP_ACTOR_STATE, &st, 4) && coop_rd(a + 0x10, &g, 4);
        if (read && g == cen_track[k].gen && st >= 2 && st <= 6) continue;
        if (read && g == cen_track[k].gen) coop_rd(a + COOP_ACTOR_POS, p, 12);
        int o = snprintf(ln, sizeof ln, "{\"k\":\"rm\",\"t\":%.6f,\"n\":", plat_now_ns() / 1e9);
        put_name(ln, &o, (int)sizeof ln, cen_track[k].name);
        o += snprintf(ln + o, sizeof ln - (size_t)o, ",\"id\":\"%llx\",\"p\":[%.2f,%.2f,%.2f]}\n", (unsigned long long)a, p[0], p[1], p[2]);
        if (o < (int)sizeof ln) fq_put(ln, o);
        cen_track[k].actor = 1;   // (gone: kept as 1, not 0, so the probe past it still finds the actors noted after it)
    }
    static uint32_t lost_said;
    uint32_t lost = atomic_load(&cen_lost);
    if (lost != lost_said) {
        int o = snprintf(ln, sizeof ln, "{\"k\":\"mklost\",\"n\":%u}\n", lost);
        fq_put(ln, o), lost_said = lost;
    }
    static uint32_t again_said;
    if (cen_again != again_said) {   // (how many marks were of an actor already noted: no "mk" line for them)
        int o = snprintf(ln, sizeof ln, "{\"k\":\"mkagain\",\"n\":%u}\n", cen_again);
        fq_put(ln, o), again_said = cen_again;
    }
    static uint32_t reused_said;
    if (cen_reused != reused_said) {   // (the count of those "rm" lines, "reused" in each)
        int o = snprintf(ln, sizeof ln, "{\"k\":\"mkreused\",\"n\":%u}\n", cen_reused);
        fq_put(ln, o), reused_said = cen_reused;
    }
    (void)me;
}
// ---- The players' census (docs/coop/census.md): what each Link plays, against its stand-in in the other game. A stand-in
// runs no AS: it plays its owner's clips by index into its animation graph (coop_standin_anim.c coop_anim_apply), so
// what both games have is the clip each animation slot plays. A "pa" line when a slot of this game's Link or of a
// stand-in starts another clip (its index and weight, and this Link's AS command then), a "pc" line when this Link's
// AS command changes (slot 0's name, [[AS+0x20]]+0x10 as main+0x2ad40c reads it). Nothing else per frame.
#define PL_N (COOP_MAX_PLAYERS + 1)
#define PL_SLOTS 7
static void link_cmd(uint64_t a, char out[40]) {   // (slot 0's command name, "" none)
    uint64_t comps = coop_rd_ptr(a + 0x228), ac = comps ? coop_rd_ptr(comps + 0x40) : 0, a1 = ac ? coop_rd_ptr(ac + 0x18) : 0,
             AS = a1 ? coop_rd_ptr(a1 + 0x18) : 0, s0 = AS ? coop_rd_ptr(coop_rd_ptr(AS + 0x20)) : 0, np = s0 ? coop_rd_ptr(s0 + 0x10) : 0;
    out[0] = 0;
    if (np && coop_rd(np, out, 39)) out[39] = 0;
    for (int i = 0; out[i]; i++) if ((unsigned char)out[i] < 0x20 || out[i] == '"' || out[i] == '\\' || (unsigned char)out[i] > 0x7e) { out[i] = 0; break; }
}
static void players_frame(uint64_t me) {
    int coop_anim_slots(uint64_t actor, uint16_t *idx, float *w, int max);   // coop_standin_anim.c
    static struct { uint64_t actor; uint16_t idx[PL_SLOTS]; float w[PL_SLOTS]; char cmd[40]; } pl[PL_N];
    uint64_t co[PL_N];
    int ids[PL_N], k = coop_player_actors(co, ids, COOP_MAX_PLAYERS);
    co[k] = me, ids[k] = coop_net_id(), k++;
    char ln[256], cmd[40] = "";
    link_cmd(me, cmd);
    double t = plat_now_ns() / 1e9;
    for (int i = 0; i < k; i++) {
        int id = ids[i];
        if (id < 0 || id >= PL_N || !co[i]) continue;
        if (pl[id].actor != co[i]) {   // (a new actor, made or made again after a load or a travel: a "pn" line, so
            // check.py judges neither side's first moments of it, what a new actor shows first; check.py pl_spans)
            memset(&pl[id], 0, sizeof pl[id]), pl[id].actor = co[i];
            int o = snprintf(ln, sizeof ln, "{\"k\":\"pn\",\"t\":%.6f,\"a\":\"L%d\",\"own\":%d}\n", t, id, co[i] == me);
            if (o < (int)sizeof ln) fq_put(ln, o);
        }
        uint16_t idx[PL_SLOTS];
        float w[PL_SLOTS];
        int n = coop_anim_slots(co[i], idx, w, PL_SLOTS);
        // A clip already shown in some slot at the last frame is not started again when it moves to another slot: a
        // Link's AS moves a playing clip between its blend slots from frame to frame (SlippingDownLand's clip 456 went
        // from slot 3 to slot 2 and back four times in 70 ms, with a let-go between), and its stand-in, which takes its
        // owner's slots at the pose rate, saw fewer of the moves: build/phx-b1, 221 such "starts" on the Link against
        // 213 on its stand-in, the same clip shown on both throughout.
        uint16_t shown[PL_SLOTS];
        int ns = 0;
        for (int j = 0; j < PL_SLOTS; j++) if (pl[id].w[j] >= 0.05f && pl[id].idx[j] != 65535) shown[ns++] = pl[id].idx[j];
        for (int j = 0; j < n; j++) {
            // A start: another clip in the slot, or the same clip weighted again. A stand-in keeps the clip of a slot its
            // owner let go of and plays it at weight 0 (coop_anim_apply), so its owner's next start of that clip there
            // is the same clip weighted again: the Link's sword-charge hold (clip 451) restarts in slot 2 after a let-go
            // every 0.8 s, and none of its 12 restarts had a "pa" line on the stand-in in build/survey-players1.
            int rise = idx[j] == pl[id].idx[j] && !(pl[id].w[j] >= 0.05f) && w[j] >= 0.05f;
            // A "ph" line when a slot of this game's own Link stops showing its clip: another clip there (one moved in
            // from another slot too, which logs no start), or its weight under 0.05. check.py measures how long each
            // start held from it. Without it a start's hold ran to that slot's next start: the Link's LockOnTurn 937,
            // shown one frame in slots 0 and 1 between LockOnWait clips before slot 1 took back its 421 from slot 2,
            // held 0.5 s by that count, and the stand-in, which takes its owner's slots a frame apart, stepped over it
            // (build/beh-night-horablin-two-hand, "started by the Link, its stand-in 0" in 9 records of 2026-11-26).
            if (co[i] == me && pl[id].w[j] >= 0.05f && pl[id].idx[j] != 65535 && (idx[j] != pl[id].idx[j] || !(w[j] >= 0.05f))) {
                int o = snprintf(ln, sizeof ln, "{\"k\":\"ph\",\"t\":%.6f,\"a\":\"L%d\",\"sl\":%d,\"clip\":%u}\n", t, id, j, (unsigned)pl[id].idx[j]);
                if (o < (int)sizeof ln) fq_put(ln, o);
            }
            pl[id].w[j] = w[j] == w[j] ? w[j] : 0;
            if (idx[j] == pl[id].idx[j] && !rise) continue;
            pl[id].idx[j] = idx[j];
            int moved = 0;
            for (int s = 0; s < ns && !moved; s++) moved = shown[s] == idx[j];
            if (!(w[j] >= 0.05f)) {   // (a slot set with no weight shows nothing)
                // A stand-in's start under that weight: a "pf" line, which check.py pairs only with a start its Link
                // made under 0.1. A Link's blend partner starts that faint and its weight moves each frame, and the
                // stand-in takes its slots a frame apart from the census's reading of the Link: SlippingDownLand's
                // clip 1136 started at 0.05 on the Link, and its stand-in, fed every frame, logged no start in one of
                // five (build/beh-live-spear, 2026-11-26).
                if (co[i] != me && !moved && w[j] > 0.001f && idx[j] != 65535) {
                    int o = snprintf(ln, sizeof ln, "{\"k\":\"pf\",\"t\":%.6f,\"a\":\"L%d\",\"own\":0,\"sl\":%d,\"clip\":%u,\"w\":%.3f}\n", t, id, j,
                                     (unsigned)idx[j], w[j]);
                    if (o < (int)sizeof ln) fq_put(ln, o);
                }
                continue;
            }
            if (moved) continue;   // (shown already: moved between slots, above)
            int o = snprintf(ln, sizeof ln, "{\"k\":\"pa\",\"t\":%.6f,\"a\":\"L%d\",\"own\":%d,\"sl\":%d,\"clip\":%u,\"w\":%.2f,\"cmd\":\"%s\"}\n", t, id,
                             co[i] == me, j, (unsigned)idx[j], w[j], co[i] == me ? cmd : "");
            if (o < (int)sizeof ln) fq_put(ln, o);
        }
        if (co[i] == me && strcmp(cmd, pl[id].cmd)) {
            memcpy(pl[id].cmd, cmd, sizeof cmd);
            int o = snprintf(ln, sizeof ln, "{\"k\":\"pc\",\"t\":%.6f,\"a\":\"L%d\",\"cmd\":\"%s\"}\n", t, id, cmd);
            if (o < (int)sizeof ln) fq_put(ln, o);
        }
    }
}
// The Link line: {"k":"lk","t","fr","ps","lk":[[who, x, y, z, qx, qy, qz, qw, the skeleton's bone count (0: none read),
// then nine floats when read: bones n/4, n/2 and 3n/4 from bone 0 in the actor's root frame]]}, who "L<player id>". The
// actor's own place and turn, what this game draws: not the place its player reports (coop_player_places), which is the
// state the wire carried. Written every frame the record runs, an enemy near or not, so a record that has the Link
// line has it throughout (check.py: one with none is older and is not judged on it).
static void links_line(uint64_t me) {
    int coop_actor_bones3(uint64_t a, float out[9], int *nb);   // coop_enemy_pose.c
    int coop_runs_for_ms(void);   // coop_players.c
    uint64_t acts[COOP_MAX_PLAYERS + 1];
    int ids[COOP_MAX_PLAYERS + 1];
    acts[0] = me, ids[0] = coop_net_id();
    int k = 1 + coop_player_actors(acts + 1, ids + 1, COOP_MAX_PLAYERS);
    char ln[2048];
    int o = snprintf(ln, sizeof ln, "{\"k\":\"lk\",\"t\":%.6f,\"fr\":%u,\"ps\":%d,\"lk\":[", coop_sess_frame_pc_ns() / 1e9,
                     coop_sess_frame_no(), coop_runs_for_ms() < 0);
    for (int i = 0, w = 0; i < k && o < (int)sizeof ln - 400; i++) {
        float pose[7], b[9];
        int nb = 0;
        en_pose_of(acts[i], pose);
        int ok = 1;
        for (int j = 0; j < 7; j++) ok &= isfinite(pose[j]) && fabsf(pose[j]) < 1e6f;
        if (!ok) continue;
        int got = coop_actor_bones3(acts[i], b, &nb);
        {   // (each player's bone count as read, once: whether the skeleton path reaches a Link and a stand-in)
            // (the first count read, or none after 600 tries: a model loads after its actor)
            static int tries[COOP_MAX_PLAYERS + 1][2];
            int sl = ids[i] >= 0 && ids[i] <= COOP_MAX_PLAYERS ? ids[i] : 0, *tr = &tries[sl][i == 0];
            if (*tr >= 0 && (got || ++*tr >= 600))
                *tr = -1, rt_log("coop: check: player %d's %s: skeleton of %d bones read for the Link line", ids[i], i == 0 ? "Link" : "stand-in", got ? nb : 0);
        }
        o += snprintf(ln + o, sizeof ln - o, "%s[\"L%d\",%.3f,%.3f,%.3f,%.4f,%.4f,%.4f,%.4f,%d", w++ ? "," : "", ids[i],
                      pose[0], pose[1], pose[2], pose[3], pose[4], pose[5], pose[6], got ? nb : 0);
        for (int j = 0; got && j < 9; j++) o += snprintf(ln + o, sizeof ln - o, ",%.3f", b[j]);
        o += snprintf(ln + o, sizeof ln - o, "]");
    }
    o += snprintf(ln + o, sizeof ln - o, "]}\n");
    if (o < (int)sizeof ln) fq_put(ln, o);
}
void coop_check_frame(Cpu *flock_cpu) {   // (flock_cpu: the guest calls of the flock record, coop_enemy_flock.c)
    uint64_t me = atomic_load_explicit(&rec_me, memory_order_relaxed);
    if (!atomic_load_explicit(&ev_on, memory_order_relaxed) || !me) return;
    static char fl[64 * 1024];
    float lp[COOP_MAX_PLAYERS + 1][3];
    int nl = links_of(me, lp);
    if (coop_census_on()) census_frame(me, lp, nl);   // (the actors made near a Link: "The census", above)
    if (coop_census_on()) players_frame(me);   // (each Link's clips and commands: "The players' census", above)
    links_line(me);   // (this Link and each stand-in, place, turn and pose: "The Link line", above)
    // (and "ps", 1 while this game's world stands by its own state: its clock and its Link both still, coop_players.c
    // coop_runs_for_ms below 0; check.py game_pauses takes its pauses from this, not from what its copies did)
    int coop_runs_for_ms(void);   // coop_players.c
    int fo = snprintf(fl, sizeof fl, "{\"k\":\"f\",\"t\":%.6f,\"fr\":%u,\"ps\":%d,\"a\":[", coop_sess_frame_pc_ns() / 1e9, coop_sess_frame_no(),
                      coop_runs_for_ms() < 0), fn = 0;
    // (the frame's extras, a list of their own, "x", beside the rows, which other readers take by position: per enemy
    // the values its owner states for its kind's unit (coop_enemy_bb_peek, empty when none), and
    // with TOTK_COOP_EN_TEST_POSE=1 its character controller's move state (0x80 | index, 0 unread) and velocity's y
    // (coop_enemy_act.c en_act_cct_read), so a take-over's first frames show what moves the body; and a streamed copy's
    // owner instant shown, -1 none (coop_enemy_pose.c coop_enemy_pose_shown_at); check.py bb_judged)
    static int xtest = -1;
    if (xtest < 0) xtest = cfg_get("TOTK_COOP_EN_TEST_POSE") != NULL;
    static char xb[8 * 1024];
    int xo = 0, xn = 0;
    for (int i = 0; i < EN_MAP_N && fo < (int)sizeof fl - 256; i++) {
        EnCell *m = &en_map[i];
        uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
        uint32_t gen = atomic_load_explicit(&m->gen, memory_order_relaxed), g = 0;
        if (a <= 1 || !coop_rd(a + 0x10, &g, 4) || g != gen) continue;
        float pose[7];
        en_pose_of(a, pose);
        for (int k = 0; k < 7; k++) if (!isfinite(pose[k])) pose[k] = 0;
        if (near_link(pose, lp, nl) > CHECK_NEAR) continue;
        {   // (its drawn bones now, for the once-a-second line: drawn_of)
            int coop_enemy_drawn(uint64_t a, float br[3][3], float b0off[3]);
            DrawnAt0 *d = &drawn0[i % EN_MAP_N];
            d->n = coop_enemy_drawn(a, d->bn, d->b0), d->frame = coop_sess_frame_no();
        }
        char id[24];
        ident(m, a, id, sizeof id);
        char cmd[EN_SLOT_N][40];
        float clk[EN_SLOT_N];
        int ns = en_read_anim(a, cmd, clk);
        if (ns && !isfinite(clk[0])) clk[0] = -1;
        uint32_t h = 2166136261u;
        for (const char *t = cmd[0]; ns && *t; t++) h = (h ^ (uint8_t)*t) * 16777619u;
        fo += snprintf(fl + fo, sizeof fl - fo, "%s[\"%s\",%.3f,%.3f,%.3f,%.4f,%.4f,%.4f,%.4f,\"%08x\",%.3f,%u,%u", fn++ ? "," : "", id,
                       pose[0], pose[1], pose[2], pose[3], pose[4], pose[5], pose[6], ns && cmd[0][0] ? h : 0u, ns ? clk[0] : 0.f, arm_mask(a), liftable_of(a));
        {   // (the drawn pose, TOTK_COOP_EN_TEST_POSE=1: three bones from bone 0 in the root frame, the 13th element: coop_enemy_pose.c)
            int coop_enemy_pose_probe(uint64_t a, float out[24]);
            float bp[24];
            bp[19] = bp[20] = bp[21] = bp[22] = bp[23] = -1;
            // (then a streamed pose's put: T from its older stamp and the span in ms, the blend, frames since; and its
            // shapes' bone targets read after the put: how many, the largest gap from the drawn bone in m; -1 none; and
            // bone 0 against its own model in the root frame; the ease's share; then the owner's moment the copy's root
            // shows and the drawn pose's moment, in ms before this line's time; and of an enemy this game runs, its bones'
            // largest gap from where they stood after its own model phase, the stream's sample, and the frames since it)
            if (coop_enemy_pose_probe(a, bp) == 3)
                fo += snprintf(fl + fo, sizeof fl - fo, ",[%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%.1f,%.1f,%.2f,%d,%d,%.4f,%.3f,%.3f,%.3f,%.3f,%.2f,%.2f,%.3f,%d]", bp[0], bp[1], bp[2], bp[3], bp[4], bp[5], bp[6], bp[7], bp[8], (int)bp[9], bp[10], bp[11], bp[12], (int)bp[13], (int)bp[14], bp[15], bp[16], bp[17], bp[18], bp[19], bp[20], bp[21], bp[22], (int)bp[23]);
        }
        fo += snprintf(fl + fo, sizeof fl - fo, "]");
        {   // (the extras: see xb above)
            int coop_enemy_bb_peek(uint64_t actor, float out[9]);   // coop_enemy_copy.c
            int en_act_cct_read(uint64_t actor, uint8_t *idx, float vel[3]);   // coop_enemy_act.c
            float bv[9], cv[3] = {0, 0, 0};
            int nv = coop_enemy_bb_peek(a, bv);
            uint8_t ci = 0;
            if (xtest && !en_act_cct_read(a, &ci, cv)) ci = 0;
            if ((nv || xtest) && xo < (int)sizeof xb - 256) {
                xo += snprintf(xb + xo, sizeof xb - xo, "%s[\"%s\",[", xn++ ? "," : "", id);
                for (int k = 0; k < nv; k++) xo += snprintf(xb + xo, sizeof xb - xo, "%s%.3f", k ? "," : "", bv[k]);
                double coop_enemy_pose_shown_at(uint64_t a);   // coop_enemy_pose.c
                xo += snprintf(xb + xo, sizeof xb - xo, "],[%u,%.3f],%.6f]", ci, isfinite(cv[1]) ? cv[1] : 0.f, xtest ? coop_enemy_pose_shown_at(a) : -1.0);
            }
        }
    }
    if (!fn || fo >= (int)sizeof fl - 4) return;
    fo += snprintf(fl + fo, sizeof fl - fo, "]");
    {   // (each copy's clip decision, "ct": {id: [AS_update count since the record began mod 2^16, slot 0's rate, the
        // catch-up's path (coop_enemy_copy.c CT_*: 1 in the band, 2 written, 3 cut ahead, 4 bent behind, 5 held, 6
        // played, 7 no clip context), its error, the frames since that catch-up ran (1: in the frame before; more: none
        // since, the path is older), G+0x126 (bits 1 and 2: AS_update returns at once)]}: which of them held or jumped a copy's clip in a frame its owner's
        // moved, the copy-side class of PLAN.md's cause C repro)
        int coop_enemy_clip_trace(uint64_t a, uint32_t *d8, float *rate, uint8_t *g126);
        uint32_t fr_now = coop_sess_frame_no();
        int ct = 0;
        for (int i = 0; i < EN_MAP_N && fo < (int)sizeof fl - 512; i++) {
            EnCell *m = &en_map[i];
            uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
            uint32_t gen = atomic_load_explicit(&m->gen, memory_order_relaxed), g = 0, d8 = 0;
            float rate = -1;
            uint8_t g126 = 0;
            if (a <= 1 || atomic_load_explicit(&m->state, memory_order_relaxed) != EM_COPY || !coop_rd(a + 0x10, &g, 4) || g != gen) continue;
            if (!coop_enemy_clip_trace(a, &d8, &rate, &g126)) continue;
            char id[24];
            ident(m, a, id, sizeof id);
            fo += snprintf(fl + fo, sizeof fl - fo, "%s\"%s\":[%u,%.3f,%u,%.3f,%u,%u]", ct++ ? "," : ",\"ct\":{", id, d8 & 0xffff,
                           isfinite(rate) ? rate : -1.f, m->ct_path, isfinite(m->ct_e) ? m->ct_e : 0.f, fr_now - m->ct_frame, g126);
        }
        if (ct) fo += snprintf(fl + fo, sizeof fl - fo, "}");
    }
    {   // (each enemy's brain's choice, "tg": {id: [its battle target, its noticed one]}, each a player's net id as "L<id>"
        // names it, -1 no one, -2 some other actor; only an enemy that names anyone, run here or a copy: the behaviour
        // matrix's nearer row, coop_enemy_copy.c coop_enemy_target_players)
        int coop_enemy_target_players(uint64_t actor, int *tgt, int *ntc);
        int tg = 0;
        for (int i = 0; i < EN_MAP_N && fo < (int)sizeof fl - 512; i++) {
            EnCell *m = &en_map[i];
            uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
            uint32_t gen = atomic_load_explicit(&m->gen, memory_order_relaxed), g = 0;
            int t0 = -1, n0 = -1;
            float pose[7];
            if (a <= 1 || !coop_rd(a + 0x10, &g, 4) || g != gen || !coop_enemy_target_players(a, &t0, &n0)) continue;
            en_pose_of(a, pose);
            if (near_link(pose, lp, nl) > CHECK_NEAR) continue;
            char id[24];
            ident(m, a, id, sizeof id);
            fo += snprintf(fl + fo, sizeof fl - fo, "%s\"%s\":[%d,%d]", tg++ ? "," : ",\"tg\":{", id, t0, n0);
        }
        if (tg) fo += snprintf(fl + fo, sizeof fl - fo, "}");
    }
    {   // (each swarm's first four members, "fk": {id: [1 run here or 0 a copy, its member count, then the four members'
        // places in its root's frame, x y z each, after the hash of their animation command (0 none)]}: check.py's flock test, PLAN.md "A copy's flock")
        int coop_enemy_flock_probe(Cpu *c, uint64_t actor, float out[12], uint32_t *cmd_hash);   // coop_enemy_flock.c
        int fk = 0;
        for (int i = 0; i < EN_MAP_N && fo < (int)sizeof fl - 1024; i++) {
            EnCell *m = &en_map[i];
            uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
            uint32_t gen = atomic_load_explicit(&m->gen, memory_order_relaxed), g = 0;
            float mp[12];
            uint32_t mh = 0;
            int st = atomic_load_explicit(&m->state, memory_order_relaxed), nm;
            if (a <= 1 || !coop_rd(a + 0x10, &g, 4) || g != gen || (nm = coop_enemy_flock_probe(flock_cpu, a, mp, &mh)) <= 0) continue;
            float pose[7];
            en_pose_of(a, pose);
            if (near_link(pose, lp, nl) > CHECK_NEAR) continue;
            char id[24];
            ident(m, a, id, sizeof id);
            fo += snprintf(fl + fo, sizeof fl - fo, "%s\"%s\":[%d,%d,%u", fk++ ? "," : ",\"fk\":{", id, st == EM_COPY ? 0 : 1, nm, mh);
            for (int k = 0; k < 12; k++) fo += snprintf(fl + fo, sizeof fl - fo, ",%.3f", isfinite(mp[k]) ? mp[k] : 0.f);
            fo += snprintf(fl + fo, sizeof fl - fo, "]");
        }
        if (fk) fo += snprintf(fl + fo, sizeof fl - fo, "}");
    }
    {   // (what each enemy drives, "fv": {id: [1 run here or 0 a copy, its part count, 0, then its first four parts'
        // places less the enemy's, x y z each]}: check.py's carry test, PLAN.md "What an enemy carries or drives")
        int coop_enemy_carry_probe(uint64_t enemy, int cell, float out[12]);   // coop_enemy_carry.c
        int fv = 0;
        for (int i = 0; i < EN_MAP_N && fo < (int)sizeof fl - 1024; i++) {
            EnCell *m = &en_map[i];
            uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
            uint32_t gen = atomic_load_explicit(&m->gen, memory_order_relaxed), g = 0;
            float vp[12];
            int st = atomic_load_explicit(&m->state, memory_order_relaxed), nv;
            if (a <= 1 || !coop_rd(a + 0x10, &g, 4) || g != gen || (nv = coop_enemy_carry_probe(a, i, vp)) <= 0) continue;
            char id[24];
            ident(m, a, id, sizeof id);
            fo += snprintf(fl + fo, sizeof fl - fo, "%s\"%s\":[%d,%d,0", fv++ ? "," : ",\"fv\":{", id, st == EM_COPY ? 0 : 1, nv);
            for (int k = 0; k < 12; k++) fo += snprintf(fl + fo, sizeof fl - fo, ",%.3f", isfinite(vp[k]) ? vp[k] : 0.f);
            fo += snprintf(fl + fo, sizeof fl - fo, "]");
        }
        if (fv) fo += snprintf(fl + fo, sizeof fl - fo, "}");
    }
    if (xn && fo + xo + 16 < (int)sizeof fl) fo += snprintf(fl + fo, sizeof fl - fo, ",\"x\":[%.*s]", xo, xb);
    fo += stand_ins_json(fl + fo, (int)sizeof fl - fo);
    fo += riders_json(fl + fo, (int)sizeof fl - fo);
    fo += snprintf(fl + fo, sizeof fl - fo, "}\n");
    if (fo < (int)sizeof fl) fq_put(fl, fo);
}

// The Gloom Hands' swarm, once a second (research enemy/gaps/R74-gloom-hands.md, rounds 1 to 3; PLAN.md "The Gloom
// Hands"): for each live MiasmaSwarm, its role in the enemy sync (o this game runs it, c a copy, - not synced),
// its body (kernel +0x134, 0 "Ganondorf" the Phantom Ganon, 1 "Swarm"; kernel
// [comps+0x340], set by main+0x1bb9974), its BSA form key (a name, at [BSA+0x2628], BSA [comps+0x158]), its kernel's
// state (+0x250: 6 keeps the hands asleep, its leave wakes them, main+0x1bb4d70), and its hands as its own ActorHolder
// holds them under "MiasmaTentacle" ([comps+0xc8]; asleep ones too, which the live-actor list leaves out): how many,
// how many asleep (bit 0 of the hand's sleep mask, actor+0x28: main+0x55251c sets it, main+0x9d5414 clears it), and how
// many of them the kernel's slots name (u32 count at kernel+0x748, the slots behind the pointer at kernel+0x750, 0x58
// each, +0x18 the hand; filled at the kernel's start, main+0x1bbc8a4). Stage 1's second question: does a copy's game
// have its hands asleep, or none at all.
static uint64_t sw_link_actor(uint64_t link) {   // (an actor link's actor, live: coop_enemy_rel.c link_actor)
    uint64_t ref = link ? coop_rd_ptr(link + 8) : 0;
    uint32_t id = ~0u, rid = 0;
    if (!ref || !coop_rd(link + 0x10, &id, 4) || id == ~0u || !coop_rd(ref + 0x48, &rid, 4) || rid != id) return 0;
    return coop_rd_ptr(ref + 0x40);
}
static int sw_holder_hands(uint64_t comps, uint64_t *out, int max) {   // (the holder's "MiasmaTentacle" entries' actors)
    uint64_t H = comps ? coop_rd_ptr(comps + 0xc8) : 0, root = H ? coop_rd_ptr(H + 0x28) : 0, stack[64];
    int sp = 0, visited = 0, n = 0;
    if (root) stack[sp++] = root;
    while (sp && visited++ < 64) {
        uint64_t nd = stack[--sp], l = coop_rd_ptr(nd), r = coop_rd_ptr(nd + 8);
        if (l && sp < 64) stack[sp++] = l;
        if (r && sp < 64) stack[sp++] = r;
        uint64_t kp = coop_rd_ptr(nd + 0x18), arr = coop_rd_ptr(nd + 0x30);
        uint32_t cnt = 0;
        char kn[32] = "";
        if (!kp || !coop_rd(kp, kn, sizeof kn - 1) || strcmp(kn, "MiasmaTentacle") || !arr || !coop_rd(nd + 0x28, &cnt, 4) || cnt > 16) continue;
        for (uint32_t i = 0; i < cnt && n < max; i++) {
            uint64_t e = coop_rd_ptr(arr + 8ull * i), c = e ? sw_link_actor(e + 0x28) : 0;
            if (c) out[n++] = c;
        }
    }
    return n;
}
// (this game's Link on a hand, every frame: its Rider component R = [comps+0x410], R+0x38 1 while seated, R+0x20 the
// ridden actor's link, a MiasmaTentacle for a hand; and its gloom, the life component's break life u32 [[L+0x1848]+8],
// L = [comps+0x2f8], quarter hearts: research R74 round 4. Counted per second for the swarm line: frames seated, the
// longest run of them, and the gloom at the line)
static uint32_t sw_seat_frames, sw_seat_run, sw_seat_long;
static int sw_seated(uint64_t me) {
    uint64_t R = me ? coop_rd_ptr(coop_rd_ptr(me + 0x228) + 0x410) : 0;
    int32_t on = 0;
    if (!R || !coop_rd(R + 0x38, &on, 4) || on != 1) return 0;
    uint64_t ref = coop_rd_ptr(R + 0x28), a = 0;
    uint32_t id = ~0u, rid = 0;
    if (ref && coop_rd(R + 0x30, &id, 4) && id != ~0u && coop_rd(ref + 0x48, &rid, 4) && rid == id) a = coop_rd_ptr(ref + 0x40);
    char nm[48];
    return a && !strncmp(coop_actor_name(a, nm, sizeof nm), "MiasmaTentacle", 14);
}
static void sw_seat_tick(uint64_t me) {
    if (sw_seated(me)) { sw_seat_frames++; if (++sw_seat_run > sw_seat_long) sw_seat_long = sw_seat_run; }
    else sw_seat_run = 0;
}
static int32_t sw_gloom(uint64_t me) {
    uint64_t L = me ? coop_rd_ptr(coop_rd_ptr(me + 0x228) + 0x2f8) : 0, v = L ? coop_rd_ptr(L + 0x1848) : 0;
    uint32_t g = 0;
    return v && coop_rd(v + 8, &g, 4) ? (int32_t)g : -1;
}
int coop_swarm_hands(uint64_t comps, uint64_t *out, int max) { return sw_holder_hands(comps, out, max); }   // (coop_enemy_copy.c's kill test)
typedef struct { uint64_t a[8]; int n; } SwList;
static void sw_fn(uint64_t a, void *arg) {
    SwList *l = arg;
    char nm[48];
    if (l->n < 8 && !strncmp(coop_actor_name(a, nm, sizeof nm), "MiasmaSwarm", 11)) l->a[l->n++] = a;
}
void coop_actors_live(void (*fn)(uint64_t actor, void *arg), void *arg);   // coop_world.c
static void swarm_line(void) {
    SwList l = {0};
    coop_actors_live(sw_fn, &l);
    for (int i = 0; i < l.n; i++) {
        uint64_t a = l.a[i], comps = coop_rd_ptr(a + 0x228), k = comps ? coop_rd_ptr(comps + 0x340) : 0, bsa = comps ? coop_rd_ptr(comps + 0x158) : 0;
        EnCell *m = en_cell_of(a);
        int st = m ? atomic_load_explicit(&m->state, memory_order_relaxed) : EM_FREE;
        int32_t body = -1, act = -1;
        char form[24] = "-";
        if (k) coop_rd(k + 0x134, &body, 4), coop_rd(k + 0x250, &act, 4);
        uint64_t fp = bsa ? coop_rd_ptr(bsa + 0x2628) : 0;
        if (fp && !coop_rd(fp, form, sizeof form - 1)) snprintf(form, sizeof form, "?");
        for (int c = 0; form[c]; c++) if ((unsigned char)form[c] < 0x20 || (unsigned char)form[c] > 0x7e) { form[c] = 0; break; }
        uint64_t hands[16];
        int nh = sw_holder_hands(comps, hands, 16), asleep = 0, alive = 0, slotted = 0;
        char lives[16 * 6] = "";
        int lo = 0;
        for (int j = 0; j < nh && lo < (int)sizeof lives - 8; j++) {   // (each hand's life, its life component's value: en_hp_of's chain)
            int32_t hl = en_hp_of(hands[j]);
            lo += snprintf(lives + lo, sizeof lives - (size_t)lo, "%s%d", j ? "," : "", hl);
        }
        char offs[16 * 24] = "";   // (each hand's place against its swarm's, x y z m, by holder index: the two games' hands compared)
        int oo = 0;
        float spos[3] = {0};
        coop_rd(a + COOP_ACTOR_POS, spos, 12);
        for (int j = 0; j < nh && oo < (int)sizeof offs - 24; j++) {
            float hp2[3] = {0};
            coop_rd(hands[j] + COOP_ACTOR_POS, hp2, 12);
            oo += snprintf(offs + oo, sizeof offs - (size_t)oo, "%s%.1f/%.1f/%.1f", j ? "," : "", hp2[0] - spos[0], hp2[1] - spos[1], hp2[2] - spos[2]);
        }
        extern uint64_t coop_world_me;
        float lp[3] = {0}, dmin = -1;
        int have_l = coop_world_me && coop_rd(coop_world_me + COOP_ACTOR_POS, lp, 12);
        uint32_t ns = 0;
        uint64_t slots = k ? coop_rd_ptr(k + 0x750) : 0;
        if (k) coop_rd(k + 0x748, &ns, 4);
        if (ns > 16) ns = 0;
        for (int j = 0; j < nh; j++) {
            int32_t ast = 0;
            uint32_t mask = 0;
            if (coop_rd(hands[j] + COOP_ACTOR_STATE, &ast, 4) && ast >= 2 && ast <= 6) alive++;
            if (coop_rd(hands[j] + 0x28, &mask, 4) && (mask & 1)) asleep++;
            float hp[3];
            if (have_l && coop_rd(hands[j] + COOP_ACTOR_POS, hp, 12)) {
                float d = sqrtf((hp[0] - lp[0]) * (hp[0] - lp[0]) + (hp[1] - lp[1]) * (hp[1] - lp[1]) + (hp[2] - lp[2]) * (hp[2] - lp[2]));
                if (dmin < 0 || d < dmin) dmin = d;
            }
            for (uint32_t q = 0; slots && q < ns; q++)
                if (coop_rd_ptr(slots + (uint64_t)q * 0x58 + 0x18) == hands[j]) { slotted++; break; }
        }
        char id[24] = "-";
        if (m) ident(m, a, id, sizeof id);
        rt_log("coop: swarm: %s %llx %c: body %d, form %s, action state %d; hands %d (alive %d, asleep %d), kernel slots %u, %d of the hands in them; this Link %.1f m from the nearest, seated on one %u frames of the last second (the longest %u), gloom %d; hand lives %s; hand offsets %s",
               id, (unsigned long long)a, st == EM_OWNED ? 'o' : st == EM_COPY ? 'c' : st == EM_FREE ? '-' : 'n', body, form, act, nh, alive, asleep, ns, slotted, dmin, sw_seat_frames, sw_seat_long, sw_gloom(coop_world_me), lives[0] ? lives : "-", offs[0] ? offs : "-");
    }
}

void coop_check_tick(Cpu *c, uint64_t me) {
    (void)c;
    static int on = -1;
    static FILE *f;
    static uint64_t last_s;
    if (on < 0) {
        const char *e = cfg_get("TOTK_COOP_CHECK");
        on = e ? strcmp(e, "0") != 0 : coop_debug();
        if (on && !(f = fopen("logs/check.jsonl", "w"))) on = 0;
        if (on) rt_log("coop: check: recording to logs/check.jsonl");
        atomic_store(&ev_on, on);
    }
    if (!on) return;
    atomic_store_explicit(&rec_me, me, memory_order_relaxed);   // (phase 0's frame lines need the Player: coop_check_frame)
    fq_flush(f);   // (the frame lines phase 0 made since the last tick: older than what follows)
    {   // (frame lines a full queue lost, as a line of their own: check.py reads only the kinds it knows)
        static uint32_t said;
        uint32_t lost = atomic_load_explicit(&fq_lost, memory_order_relaxed);
        if (lost != said) fprintf(f, "{\"k\":\"flost\",\"n\":%u}\n", lost), said = lost;
    }
    ev_flush(f);
    if (!me) {   // (out of the world: no table, so no stale address names an event)
        atomic_store(&users_n[0], 0), atomic_store(&users_n[1], 0);
        return;
    }
    int ub = 1 - atomic_load(&users_cur), un = 0, over = 0;   // the users' table made again in the half the hooks do not read
    float lp[COOP_MAX_PLAYERS + 1][3];
    int nl = links_of(me, lp);
    uint64_t now = plat_now_ns(), sec = now / 1000000000ull;
    int snap = sec != last_s;
    sw_seat_tick(me);   // (this Link on a Gloom hand: counted every frame, said in the swarm line)
    if (snap) {
        last_s = sec;
        swarm_line();   // (the Gloom Hands' swarm: once a second, a log line)
        sw_seat_frames = 0, sw_seat_long = sw_seat_run;
        fprintf(f, "{\"k\":\"s\",\"v\":2,\"t\":%.6f,\"me\":%d,\"world\":%.2f,\"links\":[", now / 1e9, coop_net_id(), frame_step_world_us() / 1e6);
        for (int i = 0; i < nl; i++) fprintf(f, "%s[%.3f,%.3f,%.3f]", i ? "," : "", lp[i][0], lp[i][1], lp[i][2]);
        fputs("],\"a\":[", f);
    }
    int sn = 0;
    for (int i = 0; i < EN_MAP_N; i++) {
        EnCell *m = &en_map[i];
        uint64_t a = atomic_load_explicit(&m->actor, memory_order_relaxed);
        uint32_t gen = atomic_load_explicit(&m->gen, memory_order_relaxed), g = 0;
        if (a <= 1 || !coop_rd(a + 0x10, &g, 4) || g != gen) continue;   // (the cell's actor is gone or another now)
        float pose[7];
        en_pose_of(a, pose);
        for (int k = 0; k < 7; k++) if (!isfinite(pose[k])) pose[k] = 0;   // (nan or inf is no JSON: the line would be lost)
        float d = near_link(pose, lp, nl);
        if (d > CHECK_FAR) continue;
        if (un < USERS_N) {
            uint64_t comps = en_comps(a), xl = comps ? coop_rd_ptr(comps + 0x68) : 0;
            atomic_store_explicit(&users[ub][un].actor, a, memory_order_relaxed);
            atomic_store_explicit(&users[ub][un].eu, xl ? coop_rd_ptr(xl + 0x70) : 0, memory_order_relaxed);
            atomic_store_explicit(&users[ub][un].su, xl ? coop_rd_ptr(xl + 0x78) : 0, memory_order_relaxed);
            un++;
        } else over++;
        char id[24];
        ident(m, a, id, sizeof id);
        if (snap) snap_actor(f, !sn++, m, a, id, pose);
    }
    if (snap) {   // An enemy's parts that are not enemies of the sync (a Talus's ore, a Gleeok's head marks, holder and Shooter
        // children the enemy sync does not list): each relation child within CHECK_FAR of a Link, by its relation key (the
        // same in every game), its parent's role here, its state and place, once a second. check.py's part-sits test
        // compares the copy's place with its owner's (the lead, 2026-11-24: the Talus ore, an eye, horns, a bone).
        int coop_enemy_rel_list(uint64_t *child, uint32_t *key, uint64_t *parent, int max);   // coop_enemy_rel.c
        static uint64_t rc[128], rp[128];
        static uint32_t rk[128];
        int nr = coop_enemy_rel_list(rc, rk, rp, 128);
        for (int i = 0; i < nr; i++) {
            if (en_cell_of(rc[i])) continue;   // (an enemy of the sync already: listed above)
            EnCell *pm = rp[i] ? en_cell_of(rp[i]) : NULL;
            int ps = pm ? atomic_load_explicit(&pm->state, memory_order_relaxed) : -1;
            if (ps != EM_OWNED && ps != EM_COPY) continue;
            float pose[7] = {0};
            int32_t st = 0;
            char nm[48];
            if (!coop_rd(rc[i] + COOP_ACTOR_STATE, &st, 4) || !coop_rd(rc[i] + COOP_ACTOR_POS, pose, 12)) continue;
            for (int k = 0; k < 3; k++) if (!isfinite(pose[k])) pose[k] = 0;
            if (near_link(pose, lp, nl) > CHECK_FAR) continue;
            coop_actor_name(rc[i], nm, sizeof nm);
            fprintf(f, "%s{\"id\":\"k%08x\",\"n\":\"%s\",\"r\":\"%c\",\"st\":%d,\"p\":[%.3f,%.3f,%.3f],\"part\":1}", sn++ ? "," : "", rk[i], nm,
                    ps == EM_OWNED ? 'o' : 'c', (int)st, pose[0], pose[1], pose[2]);
        }
    }
    if (snap) {   // (the animals and horses the sync does not take, role "u": coop_check_wild)
        static uint64_t listed[WILD_N];   // (one actor a table holds twice, after its name cache let it come again, is listed once)
        int nlisted = 0;
        for (int i = 0; i < WILD_N; i++) {
            uint64_t a = atomic_load_explicit(&wild[i].actor, memory_order_relaxed);
            uint32_t g = 0;
            int32_t st = 0;
            if (!a) continue;
            if (!coop_rd(a + 0x10, &g, 4) || g != atomic_load_explicit(&wild[i].gen, memory_order_relaxed) || !coop_rd(a + COOP_ACTOR_STATE, &st, 4) || st < 2 || st > 6) continue;
            float pose[7];
            en_pose_of(a, pose);
            for (int k = 0; k < 7; k++) if (!isfinite(pose[k])) pose[k] = 0;
            if (near_link(pose, lp, nl) > CHECK_FAR) continue;
            int twice = 0;
            for (int k = 0; k < nlisted && !twice; k++) twice = listed[k] == a;
            if (twice) continue;
            listed[nlisted++] = a;
            char id[24];
            ident(NULL, a, id, sizeof id);
            snap_actor(f, !sn++, NULL, a, id, pose);
        }
    }
    {   // (this game's Link and each stand-in too, "L<player id>" in the events: the players' census, docs/coop/census.md.
        // A stand-in's users are its own XLink's, [comps+0x68] as an enemy's; one it has none of is said in its line)
        uint64_t co[COOP_MAX_PLAYERS + 1];
        int ids[COOP_MAX_PLAYERS + 1], k = coop_player_actors(co, ids, COOP_MAX_PLAYERS);
        co[k] = me, ids[k] = coop_net_id(), k++;
        for (int i = 0; i < k && un < USERS_N; i++) {
            uint64_t comps = co[i] ? coop_rd_ptr(co[i] + 0x228) : 0, xl = comps ? coop_rd_ptr(comps + 0x68) : 0;
            if (!xl) continue;
            atomic_store_explicit(&users[ub][un].actor, co[i], memory_order_relaxed);
            atomic_store_explicit(&users[ub][un].eu, coop_rd_ptr(xl + 0x70), memory_order_relaxed);
            atomic_store_explicit(&users[ub][un].su, coop_rd_ptr(xl + 0x78), memory_order_relaxed);
            un++;
        }
    }
    atomic_store_explicit(&users_n[ub], un, memory_order_relaxed);
    atomic_store_explicit(&users_cur, ub, memory_order_release);
    if (snap) fprintf(f, "],\"over\":%d,\"arms_full\":%u,\"wild_full\":%u,\"q_noact\":%u}\n", over, atomic_load(&arms_full), atomic_load(&wild_full), atomic_load(&q_noact));   // (actors the hooks' tables left out)
    if (snap) fflush(f);
}

// TOTK_COOP_TEST_NUDGE (see the top): called by en_copy_phase0 for each copy it places, with where its owner's state
// puts it; moves it while the test holds that copy.
void coop_check_nudge(uint64_t actor, uint64_t key, float pos[3]) {
    static int on = -1;
    static double t0, len, metres;
    static uint64_t who;
    static int state;   // 0 waiting, 1 holding, 2 done
    if (on < 0) {
        const char *e = cfg_get("TOTK_COOP_TEST_NUDGE");
        on = e && sscanf(e, "%lf,%lf,%lf", &t0, &len, &metres) == 3;
    }
    if (!on || state == 2 || !actor) return;
    double now = frame_step_world_us() / 1e6;
    if (state == 0 && now >= t0) {
        who = key, state = 1;
        char nm[48] = "";
        coop_actor_name(actor, nm, sizeof nm);
        rt_log("coop: check: test: nudge: %s %016llx put %.1f m east from %.1f s for %.1f s", nm, (unsigned long long)key, metres, now, len);
    }
    if (state != 1 || key != who) return;
    if (now >= t0 + len) {
        state = 2;
        rt_log("coop: check: test: nudge: %016llx let go at %.1f s", (unsigned long long)key, now);
        return;
    }
    pos[0] += (float)metres;
}
