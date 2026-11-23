// Co-op animals: how often the game that runs a horse or an animal states it (docs/coop/PLAN.md "Animals: one world",
// the design's item 6 and the lead's rule of 2026-11-23; docs/coop/enemy-sync.md "Horses and land animals").
//
// A horse or an animal is an entry of the enemy sync (coop_mount.c), whose STATE goes every frame while a Link is
// within 40 m or the enemy moved (coop_enemy_copy.c en_copy_phase0). A STATE is about 220 bytes (the median of the
// "en: sent" lines, build/gate-c2 and rider3) and an animal's MOUNT goes with it, so 99 placed animals within 40 m of
// a Link (the densest place, research horses/H1) would be over 2 MB/s. So an animal's STATE goes by its distance to
// the nearest Link of another game, the one that sees its copy:
//   within 20 m every frame, within 50 m every third frame, within 120 m every twelfth, else once a second;
// one standing still beyond 20 m once a second; and for the 3 frames after a change, as an enemy's (send_burst).
// All the animals' sends share one budget, TOTK_COOP_AN_KBS (80 KB/s by default). Once a frame the owned animals are
// put in order: first the kept ones, which never drop (within 20 m, aiming at a Link: its brain's target names a
// player, or in a battle verb: EnemyDiscovered 6, Hunt 10, LandBattle 12, GiveOrders 22, research animals/C's enum;
// or ridden), then the rest nearest first. Each one's cost at its tier (the bytes it sent per send lately and its
// MOUNT, times its sends a second) is added up; one past the budget drops tiers until it fits, down to once a second.
// So the budget cuts the farthest first, and the kept ones stay at their tier even past it. The enemies' sends are not
// charged to it. With TOTK_COOP_DEBUG=1 each game logs, once a second, its animals' bytes and every animal's tier
// (check.py reads both).
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "coop_enemy.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_sess.h"
#include "host.h"

#define SEC 1000000000ull
int coop_mounts_on(void);                     // coop_mount.c
int coop_mount_msg_bytes(void);               // coop_mount.c: one MOUNT's size

static const uint8_t period[4] = {1, 3, 12, 0};       // frames between sends by tier (0: once a second)
static const float tier_m[3] = {20.f, 50.f, 120.f};   // a tier's outer distance
static uint8_t tier[EN_N], base_t[EN_N], kept[EN_N];
static float dist_m[EN_N];
static float est[EN_N];                               // the entry's bytes per STATE lately (0: none sent yet)
static uint32_t sec_states, sec_bytes, sec_down;
// Per entry over the last second: its worst (highest) tier, its base tier then, whether it was kept, and its nearest.
static uint8_t s_tier[EN_N], s_base[EN_N], s_kept[EN_N], s_seen[EN_N];
static float s_dist[EN_N];

static unsigned budget_bps(void) {
    static unsigned b;
    if (!b) {
        const char *e = cfg_get("TOTK_COOP_AN_KBS");
        int kb = e ? atoi(e) : 80;
        b = (unsigned)(kb > 0 && kb < 100000 ? kb : 80) * 1024u;
    }
    return b;
}
int coop_an_entry(const En *e) { return coop_mounts_on() && e && en_kind_animal(e->kind); }

// Kept at its tier whatever the budget: aiming at a Link, in a battle verb, or ridden.
static int keep_of(const En *e) {
    int coop_mount_keep(const En *e);   // coop_mount.c: this game's actor sits on it
    uint8_t v = e->cur.verb;
    return e->cur.tgt != 0 || v == 6 || v == 10 || v == 12 || v == 22 || coop_mount_keep(e);
}

typedef struct { int16_t i; uint8_t keep; float d; } Rank;
static int by_rank(const void *a, const void *b) {
    const Rank *x = a, *y = b;
    if (x->keep != y->keep) return x->keep ? -1 : 1;
    return x->d < y->d ? -1 : x->d > y->d;
}
static double cost_of(int i, int t, double mb) {
    double per = (est[i] > 0 ? est[i] : 220.f) + mb;
    return per * (period[t] ? 60.0 / period[t] : 1.0);
}
// Once a frame, before the owner's pass (en_copy_phase0, under en_lock): each owned animal's tier.
void coop_an_plan(void) {
    if (!coop_mounts_on()) return;
    float lp[COOP_MAX_PLAYERS][3];
    int nl = coop_player_positions(lp, COOP_MAX_PLAYERS);   // (the other games' Links only)
    uint64_t me = coop_ctr_me();
    static Rank r[EN_N];
    int n = 0;
    for (int i = 0; i < EN_N; i++) {
        En *e = &en_tab[i];
        if (!e->used || e->owner != me || e->cell < 0 || !en_kind_animal(e->kind)) continue;
        float best = 1e30f;
        for (int k = 0; k < nl; k++) {
            float dx = lp[k][0] - e->pose[0], dy = lp[k][1] - e->pose[1], dz = lp[k][2] - e->pose[2], q = dx * dx + dy * dy + dz * dz;
            if (q < best) best = q;
        }
        float d = sqrtf(best);
        int t = 3;
        for (int j = 0; j < 3; j++) if (d < tier_m[j]) { t = j; break; }
        int keep = t == 0 || keep_of(e);
        r[n].i = (int16_t)i, r[n].keep = (uint8_t)keep, r[n].d = d, n++;
        base_t[i] = (uint8_t)t, kept[i] = (uint8_t)keep, dist_m[i] = d;
    }
    qsort(r, (size_t)n, sizeof *r, by_rank);
    double used = 0, budget = budget_bps(), mb = coop_mount_msg_bytes();
    for (int k = 0; k < n; k++) {
        int i = r[k].i, t = base_t[i];
        double cost = cost_of(i, t, mb);
        if (!r[k].keep)
            while (used + cost > budget && t < 3) t++, cost = cost_of(i, t, mb);
        used += cost, tier[i] = (uint8_t)t;
        if (t != base_t[i]) sec_down++;
        if (!s_seen[i] || t > s_tier[i]) s_tier[i] = (uint8_t)t, s_base[i] = base_t[i], s_dist[i] = dist_m[i];
        s_kept[i] |= kept[i], s_seen[i] = 1;
    }
}
// Whether an owned animal's STATE goes this frame (in place of the enemies' rule). d2: how far it moved since its last
// read (squared): one standing beyond 20 m goes once a second.
int coop_an_due(const En *e, uint32_t frame, uint64_t now, float d2) {
    int i = (int)(e - en_tab);
    if (e->send_burst || !e->sent_ns || now - e->sent_ns >= SEC) return 1;
    uint8_t t = tier[i] & 3, p = period[t];
    if (t && d2 <= 1e-6f) return 0;
    return p && !((frame + (uint32_t)i) % p);
}
// What one send of an animal's STATE cost (its MOUNT is counted by coop_mount.c).
void coop_an_sent(const En *e, uint32_t bytes) {
    int i = (int)(e - en_tab);
    est[i] = est[i] > 0 ? 0.9f * est[i] + 0.1f * (float)bytes : (float)bytes;
    sec_states++, sec_bytes += bytes;
}
void coop_an_mount_sent(uint32_t bytes) { sec_bytes += bytes; }
void coop_an_forget(int i) { if (i >= 0 && i < EN_N) est[i] = 0, tier[i] = 0, s_seen[i] = 0; }
// Once a second, the record (with TOTK_COOP_DEBUG=1): the animals' bytes against the budget, and each animal's worst
// tier in the second with its base tier, its distance then and "k" when kept (check.py: a kept or near one never
// dropped). The tiers go 40 to a line, by the entry's state key.
void coop_an_second(void) {
    if (coop_mounts_on() && coop_debug()) {
        uint64_t en_state_key(Enid id);   // coop_enemy_copy.c
        int n = 0;
        for (int i = 0; i < EN_N; i++) n += s_seen[i];
        if (n || sec_states)
            rt_log("coop: an: sent: %u states, %u bytes with their MOUNTs in the last second (to each peer); budget %u; %d animals run here, %u frames of one dropped a tier",
                   sec_states, sec_bytes, budget_bps(), n, sec_down);
        char line[1400];
        int lo = 0, in_line = 0;
        for (int i = 0; i <= EN_N; i++) {
            if (i < EN_N && s_seen[i] && en_tab[i].used) {
                lo += snprintf(line + lo, sizeof line - lo, " %016llx:%u/%u%s@%.0f", (unsigned long long)en_state_key(en_tab[i].id), s_tier[i], s_base[i],
                               s_kept[i] ? "k" : "", s_dist[i] < 1e6f ? s_dist[i] : 1e6f);
                in_line++;
            }
            if (in_line && (in_line == 40 || i == EN_N)) rt_log("coop: an: tiers (worst/base, k kept, @ metres to another Link):%s", line), lo = 0, in_line = 0;
        }
    }
    memset(s_seen, 0, sizeof s_seen), memset(s_kept, 0, sizeof s_kept);
    sec_states = sec_bytes = sec_down = 0;
}
