// Co-op notices: a line on screen when a player joins, leaves or fast travels, with the place's name ("The tester
// travelled to Lookout Landing Skyview Tower"). TOTK_COOP_NOTICES=0 turns all of it off.
//
// Shown with the port's overlay (ui/coop_notices.cpp, the way ui/coop_tags.cpp draws the name tags), not the game's
// own banners: the game's location banner (layout Pa_LocationName, opened by the sequence node
// SeqOneShotRequestOpenLocation) takes a location, not a text, and putting our text into one of its panes was not
// found; docs/coop/facts/engine.md, section 11.4, has what was looked at.
//
// Joins and leaves: coop_net.c learns them (a player's first STATE, a LEAVE from the relay) and keeps the list that
// coop_net_players reads; each overlay frame compares that list with the last frame's. A player's name comes with the
// relay's WELCOME, about once a second, so a join waits up to 3 s for it.
//
// Fast travel, on the traveller's side: the game's warp request was not found (the sequence's WarpMgr and its warp
// events, DmF_SY_WarpOut / DmF_SY_WarpIn in Game/WarpInfoTable, were looked at), so a travel is this Link standing more
// than 250 m from where it stood a tick before, alive (a death's respawn is not one), and, 1.5 s later, within 40 m of a
// travel point: a shrine, a Skyview Tower or a lightroot. Nowhere near one (a travel medallion, a save loaded): "is now
// near" the nearest named place within 600 m, or nothing. The places are the game's map locations,
// Banc/MainField/LocationArea/MainField.locationarea.byml (and MinusField's for the Depths): each has a position and a
// LocationName "Work/Location/<label>.game__location__Location.gyml", and <label> is its message label in the
// message archive Mals/<language>.Product.<n>.sarc.zs, LocationMsg/Location.msbt (City_BaseCamp: "Lookout Landing",
// CheckPoint000: "Stakijat Lightroot"); a shrine's label is Dungeon<nnn> and its name is label 0<nnn> of
// LocationMsg/Dungeon.msbt. Every shrine, tower and lightroot of 1.4.3 has its name there (checked with the files).
// The label goes to the others (a CoopTravelPacket in a HIT packet, kind "TR"), and each game names the place in its
// own language.
//
// Entering a shrine is a jump too: the elevator takes this Link to the shrine's inside, which has no travel point
// near it (the tester saw "A is now near Mabe Village Ruins" on entering one, 2026-11-07). A shrine's inside is a map
// of its own (Banc/SmallDungeon/Dungeon<nnn>_Static), and the game says whether one is loaded: main+0x4cb1a0, what the
// AI query QueryIsInSmallDungeon returns (in_small_dungeon below). This Link "has entered <shrine>" when that turns on
// (near = 2 in the packet; a game without this reads it as "is now near <shrine>"), the shrine being the one within
// SHRINE_ENTRY_M of where this Link stood just before. A jump that ends inside a shrine tells nothing more, and the jump
// back out, which lands at that shrine's own travel point, tells nothing. Where the jump left from does not decide it:
// it did until 2026-11-18, and the scripted step 4a travel back from Ukouh Shrine's travel point to the camp was told
// as "A has entered Ukouh Shrine" (build/step4a/fixed/B/totk.log).
#include <math.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <zstd.h>

#include "cfg.h"
#include "coop_game.h"
#include "coop_net.h"
#include "coop_notices.h"
#include "fs.h"
#include "host.h"
#include "layout.h"
#include "ov.h"
#include "platform/platform.h"
#include "ui_text.h"
#include "utf16.h"

int coop_life_of(uint64_t a);   // coop_world.c: -1 when it has no life component

int coop_notices_on(void) {
    const char *v = cfg_get("TOTK_COOP_NOTICES");
    return !(v && !strcmp(v, "0"));
}

// ---- the notices shown
#define NOTICES 8
static PlatMutex lock = PLAT_MUTEX_INIT;
static struct { char text[160]; uint64_t at_ns; uint32_t id; int who, name_at, name_len; } shown[NOTICES];   // lock; oldest first
static int nshown;   // lock
static uint32_t told;   // lock

// fmt: a catalog text (menu_text) with %s for the names; the first %s is the player's name (no catalog text reorders
// its arguments), `who` that player's id: the overlay draws the name in the player's colour (ui/coop_colour.h).
static void notice(int who, const char *fmt, ...) {
    char t[160];
    va_list ap;
    va_start(ap, fmt);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-nonliteral"
#pragma clang diagnostic ignored "-Wformat-security"
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    // where the name went: the length of the text before the first %s, and the name's own length
    va_start(ap, fmt);
    const char *first = strstr(fmt, "%s"), *name = first ? va_arg(ap, const char *) : NULL;
    char pre[160] = "";
    if (first && first - fmt < (ptrdiff_t)sizeof pre) {
        char pf[160];
        memcpy(pf, fmt, (size_t)(first - fmt)), pf[first - fmt] = 0;
        snprintf(pre, sizeof pre, pf);
    }
#pragma clang diagnostic pop
    va_end(ap);
    int at = (int)strlen(pre), len = name ? (int)strlen(name) : 0;
    if (at + len > (int)strlen(t)) len = 0;   // cut off by the text's size: nothing coloured
    rt_log("coop: notice: %s", t);
    plat_mutex_lock(&lock);
    if (nshown == NOTICES) memmove(shown, shown + 1, (NOTICES - 1) * sizeof shown[0]), nshown--;
    snprintf(shown[nshown].text, sizeof shown[nshown].text, "%s", t);
    shown[nshown].id = ++told;
    shown[nshown].who = who, shown[nshown].name_at = at, shown[nshown].name_len = len;
    shown[nshown++].at_ns = plat_now_ns();
    plat_mutex_unlock(&lock);
}

int coop_notices_get(CoopNotice *out, int max) {
    uint64_t now = plat_now_ns();
    int n = 0, live = 0;
    plat_mutex_lock(&lock);
    for (int i = 0; i < nshown; i++) live += (now - shown[i].at_ns) / 1e9 < COOP_NOTICE_SECONDS;
    int skip = live > max ? live - max : 0;   // more live than asked for: the newest max of them
    for (int i = 0; i < nshown && n < max; i++) {
        float age = (float)((now - shown[i].at_ns) / 1e9);
        if (age >= COOP_NOTICE_SECONDS || skip-- > 0) continue;
        snprintf(out[n].text, sizeof out[n].text, "%s", shown[i].text);
        out[n].id = shown[i].id;
        out[n].who = shown[i].who, out[n].name_at = shown[i].name_at, out[n].name_len = shown[i].name_len;
        out[n++].age_s = age;
    }
    plat_mutex_unlock(&lock);
    return n;
}

// ---- joins and leaves (render thread, each overlay frame)
static struct { int here; char name[17]; uint64_t since_ns; int told; } roster[COOP_MAX_PLAYERS + 1];   // by id

static const char *name_or(const char *name, int id, char *buf, size_t n) {
    if (name && name[0]) return name;
    snprintf(buf, n, "Player %d", id);
    return buf;
}

static void roster_tick(void) {
    static uint64_t joined_ns;   // when this game's own seat was given (the players already here are not "joining")
    static int was_on;
    int on = *coop_net_target() && coop_net_id();
    uint64_t now = plat_now_ns();
    if (!on) {   // not in a session (or left it, or it ended): forget the list without notices
        if (was_on) memset(roster, 0, sizeof roster);
        was_on = 0;
        return;
    }
    if (!was_on) joined_ns = now, was_on = 1;
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][17];
    int n = coop_net_players(ids, names, COOP_MAX_PLAYERS);
    int seen[COOP_MAX_PLAYERS + 1] = {0};
    char buf[24];
    for (int k = 0; k < n; k++) {
        int id = ids[k];
        if (id < 1 || id > COOP_MAX_PLAYERS) continue;
        seen[id] = 1;
        if (!roster[id].here) roster[id].here = 1, roster[id].since_ns = now, roster[id].told = 0;
        if (names[k][0]) memcpy(roster[id].name, names[k], 17);
        // told once its name is known, or after 3 s without one
        if (!roster[id].told && (roster[id].name[0] || now - roster[id].since_ns > 3000000000ull)) {
            roster[id].told = 1;
            const char *nm = name_or(roster[id].name, id, buf, sizeof buf);
            // in the first 5 s of this game's own seat the others were here before it
            if (roster[id].since_ns - joined_ns < 5000000000ull) notice(id, menu_text(UI_MENU_COOP_NOTICE_HERE), nm);
            else notice(id, menu_text(UI_MENU_COOP_NOTICE_JOINED), nm);
        }
    }
    for (int id = 1; id <= COOP_MAX_PLAYERS; id++)
        if (roster[id].here && !seen[id]) {
            if (roster[id].told) notice(id, menu_text(UI_MENU_COOP_NOTICE_LEFT), name_or(roster[id].name, id, buf, sizeof buf));
            memset(&roster[id], 0, sizeof roster[id]);
        }
}

int coop_notices_wanted(void) {
    if (!coop_notices_on()) return 0;
    roster_tick();
    CoopNotice one;
    return coop_notices_get(&one, 1) > 0;
}

// ---- the places (loaded once, on first use; read-only after)
typedef struct { float p[3]; char label[40]; char name[64]; uint8_t travel; } Place;
static Place *places;
static int nplaces;

static uint32_t u32_at(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

// SARC member `name` of p[0..n): its start and size; 0 when it is not there.
static int sarc_member(const uint8_t *p, size_t n, const char *name, size_t *at, size_t *size) {
    if (n < 0x14 || memcmp(p, "SARC", 4)) return 0;
    uint16_t head, count;
    memcpy(&head, p + 4, 2);
    uint32_t data = u32_at(p + 12);
    if ((size_t)head + 12 > n || memcmp(p + head, "SFAT", 4)) return 0;
    memcpy(&count, p + head + 6, 2);
    size_t nodes = (size_t)head + 12, names = nodes + (size_t)count * 16;
    if (names + 8 > n || memcmp(p + names, "SFNT", 4)) return 0;
    names += 8;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *e = p + nodes + i * 16;
        size_t off = names + (size_t)(u32_at(e + 4) & 0xffffff) * 4;
        size_t lo = (size_t)data + u32_at(e + 8), hi = (size_t)data + u32_at(e + 12);
        if (off >= n || hi > n || lo > hi) continue;
        size_t len = strnlen((const char *)p + off, n - off);
        if (len == strlen(name) && !memcmp(p + off, name, len)) {
            *at = lo, *size = hi - lo;
            return 1;
        }
    }
    return 0;
}

// The RomFS file `rel` decompressed with the dictionary of Pack/ZsDic.pack.zs its frame names (malloc'd), or NULL.
static uint8_t *dicts;   // Pack/ZsDic.pack.zs decompressed (a SARC of the dictionaries)
static size_t dicts_n;
static uint8_t *read_zs(const char *rel, size_t *out_n) {
    size_t n;
    uint8_t *in = romfs_read_whole(rel, &n, "co-op notices name no places");
    if (!in) return NULL;
    unsigned long long rn = ZSTD_getFrameContentSize(in, n);
    unsigned id = ZSTD_getDictID_fromFrame(in, n);
    uint8_t *raw = rn != ZSTD_CONTENTSIZE_UNKNOWN && rn != ZSTD_CONTENTSIZE_ERROR && rn < (64u << 20) ? malloc((size_t)rn) : NULL;
    ZSTD_DDict *dd = NULL;
    static const char *const names[] = {"zs.zsdic", "bcett.byml.zsdic", "pack.zsdic"};
    for (size_t k = 0; raw && id && !dd && k < sizeof names / sizeof *names; k++) {
        size_t at, sz;
        if (sarc_member(dicts, dicts_n, names[k], &at, &sz) && ZSTD_getDictID_fromDict(dicts + at, sz) == id)
            dd = ZSTD_createDDict(dicts + at, sz);
    }
    ZSTD_DCtx *dc = raw ? ZSTD_createDCtx() : NULL;
    size_t got = !dc ? 0 : dd ? ZSTD_decompress_usingDDict(dc, raw, (size_t)rn, in, n, dd) : ZSTD_decompressDCtx(dc, raw, (size_t)rn, in, n);
    ZSTD_freeDCtx(dc);
    ZSTD_freeDDict(dd);
    free(in);
    if (!raw || ZSTD_isError(got) || got != rn) {
        rt_log("coop: notices: cannot decompress %s; no place names", rel);
        free(raw);
        return NULL;
    }
    *out_n = (size_t)rn;
    return raw;
}

// ---- BYML (version 7, little endian): just what the location areas need
typedef struct { const uint8_t *d; size_t n; uint32_t keys, strs; } Byml;
enum { BY_STR = 0xa0, BY_ARR = 0xc0, BY_DICT = 0xc1, BY_TAB = 0xc2, BY_FLOAT = 0xd2 };

static const char *by_str(const Byml *b, uint32_t tab, uint32_t i) {
    if (!tab || (size_t)tab + 4 > b->n || b->d[tab] != BY_TAB || i >= u32_at(b->d + tab) >> 8) return NULL;
    if ((size_t)tab + 8 + 4 * (size_t)i > b->n) return NULL;
    size_t o = (size_t)tab + u32_at(b->d + tab + 4 + 4 * i);
    return o < b->n && memchr(b->d + o, 0, b->n - o) ? (const char *)b->d + o : NULL;
}

static uint32_t by_count(const Byml *b, uint32_t off, int type) {
    return (size_t)off + 4 <= b->n && b->d[off] == type ? u32_at(b->d + off) >> 8 : 0;
}

static int by_dict(const Byml *b, uint32_t off, uint32_t i, const char **key, int *t, uint32_t *v) {
    size_t e = (size_t)off + 4 + 8 * (size_t)i;
    if (e + 8 > b->n) return 0;
    *key = by_str(b, b->keys, u32_at(b->d + e) & 0xffffff), *t = b->d[e + 3], *v = u32_at(b->d + e + 4);
    return *key != NULL;
}

static int by_get(const Byml *b, uint32_t off, const char *key, int *t, uint32_t *v) {
    uint32_t n = by_count(b, off, BY_DICT);
    const char *k;
    for (uint32_t i = 0; i < n; i++)
        if (by_dict(b, off, i, &k, t, v) && !strcmp(k, key)) return 1;
    return 0;
}

static int by_arr(const Byml *b, uint32_t off, uint32_t i, int *t, uint32_t *v) {
    uint32_t n = by_count(b, off, BY_ARR);
    size_t vals = (size_t)off + 4 + ((n + 3) & ~3u);
    if (i >= n || vals + 4 * (size_t)n > b->n) return 0;
    *t = b->d[off + 4 + i], *v = u32_at(b->d + vals + 4 * (size_t)i);
    return 1;
}

static int travel_kind(const char *category) {
    return !strcmp(category, "Shrine") || !strcmp(category, "Tower") || !strcmp(category, "CheckPoint");
}

// Shops share their town's place; a District is a whole region (its point says little).
static int named_kind(const char *category) { return strncmp(category, "Shop", 4) && strcmp(category, "District"); }

static void add_area(const char *rel) {
    size_t n;
    uint8_t *d = read_zs(rel, &n);
    if (!d) return;
    Byml b = {d, n, 0, 0};
    if (n < 16 || memcmp(d, "YB", 2)) {
        rt_log("coop: notices: %s is not a BYML file", rel);
        free(d);
        return;
    }
    b.keys = u32_at(d + 4), b.strs = u32_at(d + 8);
    uint32_t root = u32_at(d + 12), ncat = by_count(&b, root, BY_DICT);
    int before = nplaces;
    for (uint32_t c = 0; c < ncat; c++) {
        const char *cat;
        int t;
        uint32_t list;
        if (!by_dict(&b, root, c, &cat, &t, &list) || t != BY_ARR || !named_kind(cat)) continue;
        uint32_t ne = by_count(&b, list, BY_ARR);
        for (uint32_t e = 0; e < ne; e++) {
            int et, lt, tt;
            uint32_t ent, lv, trans;
            if (!by_arr(&b, list, e, &et, &ent) || et != BY_DICT || !by_get(&b, ent, "LocationName", &lt, &lv) || lt != BY_STR ||
                !by_get(&b, ent, "Trans", &tt, &trans) || tt != BY_ARR)
                continue;
            const char *ln = by_str(&b, b.strs, lv), *base = ln ? strrchr(ln, '/') : NULL;
            base = base ? base + 1 : ln;
            size_t len = base ? strcspn(base, ".") : 0;
            if (!len || len >= sizeof places[0].label) continue;
            uint32_t np = by_count(&b, trans, BY_ARR);
            for (uint32_t k = 0; k < np; k++) {   // one place for each point it is marked at
                int pt, ft;
                uint32_t pv, fv;
                float p[3];
                int ok = by_arr(&b, trans, k, &pt, &pv) && pt == BY_ARR && by_count(&b, pv, BY_ARR) == 3;
                for (uint32_t j = 0; ok && j < 3; j++)
                    if ((ok = by_arr(&b, pv, j, &ft, &fv) && ft == BY_FLOAT)) memcpy(&p[j], &fv, 4);
                if (!ok) continue;
                Place *np2 = realloc(places, (size_t)(nplaces + 1) * sizeof *places);
                if (!np2) break;
                places = np2;
                Place *pl = &places[nplaces++];
                memset(pl, 0, sizeof *pl);
                memcpy(pl->p, p, 12), memcpy(pl->label, base, len), pl->travel = (uint8_t)travel_kind(cat);
            }
        }
    }
    rt_log("coop: notices: %d places from %s", nplaces - before, rel);
    free(d);
}

// ---- MSBT: label -> text
typedef struct { const uint8_t *lbl, *txt; size_t lbl_n, txt_n; } Msbt;

static int msbt_open(const uint8_t *m, size_t n, Msbt *o) {
    memset(o, 0, sizeof *o);
    if (n < 0x20 || memcmp(m, "MsgStdBn", 8)) return 0;
    uint16_t nsec;
    memcpy(&nsec, m + 0xe, 2);
    size_t off = 0x20;
    for (int s = 0; s < nsec && off + 0x10 <= n; s++) {
        uint32_t size = u32_at(m + off + 4);
        size_t b = off + 0x10;
        if (b + size > n) return 0;
        if (!memcmp(m + off, "LBL1", 4)) o->lbl = m + b, o->lbl_n = size;
        if (!memcmp(m + off, "TXT2", 4)) o->txt = m + b, o->txt_n = size;
        off = b + ((size + 15) & ~(size_t)15);
    }
    return o->lbl && o->txt;
}

// The text of `label` as UTF-8 without the message's tags (a Japanese name's ruby, colours); 0 when it is not there.
static int msbt_text(const Msbt *m, const char *label, char *out, size_t cap) {
    if (m->lbl_n < 4) return 0;
    uint32_t groups = u32_at(m->lbl), want = (uint32_t)strlen(label);
    for (uint32_t g = 0; g < groups && 4 + 8 * (size_t)g + 8 <= m->lbl_n; g++) {
        uint32_t cnt = u32_at(m->lbl + 4 + 8 * g), p = u32_at(m->lbl + 8 + 8 * g);
        for (uint32_t k = 0; k < cnt && p < m->lbl_n; k++) {
            uint32_t len = m->lbl[p];
            if (p + 1 + len + 4 > m->lbl_n) return 0;
            if (len == want && !memcmp(m->lbl + p + 1, label, len)) {
                uint32_t idx = u32_at(m->lbl + p + 1 + len), ntxt = m->txt_n >= 4 ? u32_at(m->txt) : 0;
                if (idx >= ntxt || 4 + 4 * (size_t)ntxt > m->txt_n) return 0;
                size_t a = u32_at(m->txt + 4 + 4 * idx), z = idx + 1 < ntxt ? u32_at(m->txt + 8 + 4 * idx) : m->txt_n;
                if (a > z || z > m->txt_n) return 0;
                uint16_t u[128];
                size_t nu = 0;
                for (size_t i = a; i + 2 <= z && nu + 1 < sizeof u / sizeof *u;) {
                    uint16_t ch;
                    memcpy(&ch, m->txt + i, 2);
                    if (!ch) break;
                    if (ch == 0x0e) {   // a tag: group, type, parameter size, parameters
                        uint16_t grp = 0, type = 0, ps = 0, fl = 0;
                        if (i + 8 <= z) memcpy(&grp, m->txt + i + 2, 2), memcpy(&type, m->txt + i + 4, 2), memcpy(&ps, m->txt + i + 6, 2);
                        // group 0xc9 type 10: the name's grammatical forms (Russian, German, ...), each a byte count
                        // and its UTF-16 text; the first is the name as a subject. The whole name can be this tag.
                        if (grp == 0xc9 && type == 10 && ps >= 2 && i + 10 <= z) {
                            memcpy(&fl, m->txt + i + 8, 2);
                            for (size_t j = 0; j + 2 <= fl && j + 2 <= (size_t)ps - 2 && i + 10 + j + 2 <= z && nu + 1 < sizeof u / sizeof *u; j += 2)
                                memcpy(&u[nu++], m->txt + i + 10 + j, 2);
                        }
                        i += 8 + ps;
                        continue;
                    }
                    if (ch == 0x0f) {   // a closing tag: group, type
                        i += 6;
                        continue;
                    }
                    u[nu++] = ch, i += 2;
                }
                u[nu] = 0;
                return utf16_to_utf8(u, nu, out, cap) > 0;
            }
            p += 1 + len + 4;
        }
    }
    return 0;
}

// The Mals language file of a Switch language code (ov_language).
static const char *mals_code(const char *lang) {
    static const struct { const char *sw, *mals; } map[] = {
        {"en-US", "USen"}, {"en-GB", "EUen"}, {"ja", "JPja"}, {"fr", "EUfr"}, {"fr-CA", "USfr"}, {"de", "EUde"},
        {"it", "EUit"}, {"es", "EUes"}, {"es-419", "USes"}, {"pt-BR", "USpt"}, {"nl", "EUnl"}, {"ru", "EUru"},
        {"zh-CN", "CNzh"}, {"zh-Hans", "CNzh"}, {"zh-TW", "TWzh"}, {"zh-Hant", "TWzh"}, {"ko", "KRko"},
    };
    for (size_t i = 0; i < sizeof map / sizeof *map; i++)
        if (lang && !strcmp(lang, map[i].sw)) return map[i].mals;
    return "USen";
}

static void name_places(void) {
    const char *code = mals_code(ov_language());
    char prefix[32], mals[256] = "";
    snprintf(prefix, sizeof prefix, "Mals/%s.Product.", code);
    for (uint64_t i = 0, n = romfs_file_count(); i < n; i++) {   // the newest Product.<n> of that language
        const char *p = romfs_entry(i, NULL, NULL);
        size_t pl = p ? strlen(p) : 0;
        if (p && !strncmp(p, prefix, strlen(prefix)) && pl > 8 && !strcmp(p + pl - 8, ".sarc.zs") &&
            (!mals[0] || atoi(p + strlen(prefix)) > atoi(mals + strlen(prefix))))
            snprintf(mals, sizeof mals, "%s", p);
    }
    size_t n, la, ls, da, ds;
    uint8_t *sarc = mals[0] ? read_zs(mals, &n) : NULL;
    Msbt loc, dun;
    if (!sarc || !sarc_member(sarc, n, "LocationMsg/Location.msbt", &la, &ls) || !msbt_open(sarc + la, ls, &loc)) {
        rt_log("coop: notices: no LocationMsg/Location.msbt in %s; places go by their labels", mals[0] ? mals : prefix);
        free(sarc);
        return;
    }
    int have_dun = sarc_member(sarc, n, "LocationMsg/Dungeon.msbt", &da, &ds) && msbt_open(sarc + da, ds, &dun);
    int named = 0;
    for (int i = 0; i < nplaces; i++) {
        Place *p = &places[i];
        unsigned num;
        char lab[8];
        int shrine = sscanf(p->label, "Dungeon%3u", &num) == 1 && strlen(p->label) == 10;
        if (shrine && have_dun) snprintf(lab, sizeof lab, "%04u", num);
        if ((shrine && have_dun && msbt_text(&dun, lab, p->name, sizeof p->name)) || msbt_text(&loc, p->label, p->name, sizeof p->name))
            named++;
    }
    rt_log("coop: notices: %d of %d places named from %s", named, nplaces, mals);
    free(sarc);
}

static void load_places(void *arg) {
    (void)arg;
    size_t n;
    uint8_t *z = romfs_read_whole("Pack/ZsDic.pack.zs", &n, "co-op notices name no places");
    unsigned long long dn = z ? ZSTD_getFrameContentSize(z, n) : 0;
    if (z && dn != ZSTD_CONTENTSIZE_UNKNOWN && dn != ZSTD_CONTENTSIZE_ERROR && dn < (64u << 20) && (dicts = malloc((size_t)dn)) &&
        ZSTD_decompress(dicts, (size_t)dn, z, n) == dn)
        dicts_n = (size_t)dn;
    free(z);
    if (!dicts_n) {
        rt_log("coop: notices: no Pack/ZsDic.pack.zs; no place names");
        return;
    }
    add_area("Banc/MainField/LocationArea/MainField.locationarea.byml.zs");
    add_area("Banc/MinusField/LocationArea/MinusField.locationarea.byml.zs");
    name_places();
    free(dicts), dicts = NULL, dicts_n = 0;
}

// The enemy sync (coop_enemy.c): that player's game runs another enemy sync than this one, so no enemy is shared.
void coop_notice_enemy_sync(int id) {
    char buf[32];
    if (!coop_notices_on() || id < 1 || id > COOP_MAX_PLAYERS) return;
    notice(id, menu_text(UI_MENU_COOP_NOTICE_ENEMY_SYNC), name_or(roster[id].name, id, buf, sizeof buf));
}

static void places_up(void) {
    static PlatOnce once = PLAT_ONCE_INIT;
    plat_once(&once, load_places, NULL);
}

void coop_notices_glyphs(const char *lang, void (*visit)(void *ctx, const char *text), void *ctx) {
    if (!coop_notices_on() || !lang || strcmp(lang, ui_text_lang(ov_language()))) return;
    places_up();
    for (int i = 0; i < nplaces; i++)
        if (places[i].name[0]) visit(ctx, places[i].name);
}

static float dist2(const float a[3], const float b[3]) {
    return (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
}

// The nearest place of the kind asked for within r m of p, or NULL.
static const Place *nearest(const float p[3], int travel_only, float r) {
    const Place *best = NULL;
    float bd = r * r;
    for (int i = 0; i < nplaces; i++) {
        if (travel_only && !places[i].travel) continue;
        float d = dist2(p, places[i].p);
        if (d < bd) bd = d, best = &places[i];
    }
    return best;
}

static const char *place_name(const char *label) {
    for (int i = 0; i < nplaces; i++)
        if (!strcmp(places[i].label, label)) return places[i].name[0] ? places[i].name : places[i].label;
    return NULL;
}

// ---- fast travel: this game's Link (game thread)
#define TRAVEL_JUMP_M 250.0f
#define TRAVEL_POINT_M 40.0f
#define TRAVEL_NEAR_M 600.0f
#define TRAVEL_SETTLE_US 1500000
#define SHRINE_ENTRY_M 60.0f

static int is_shrine(const Place *pl) { return pl && !strncmp(pl->label, "Dungeon", 7) && strlen(pl->label) == 10; }

// The nearest shrine within r m of p, or NULL.
static const Place *nearest_shrine(const float p[3], float r) {
    const Place *best = NULL;
    float bd = r * r;
    for (int i = 0; i < nplaces; i++) {
        if (!is_shrine(&places[i])) continue;
        float d = dist2(p, places[i].p);
        if (d < bd) bd = d, best = &places[i];
    }
    return best;
}

static struct { CoopTravelPacket p; int left; int64_t next_us; } out;   // the last travel, sent three times

// A test put that the game undid: this Link is put again while it stands more than 20 m from where it was put, at
// most once a second, and the put is given up 10 s (real time) after it was made. In the third step 4a run the frame
// after the travel's put had this Link back at the camp (a fall of 1450 m in a frame, coop_ent log), with a Bokoblin
// 3 m off in its attack clip; why is not read. The -Broken run's put held. It counts as held once the Link has stood
// within 20 m of it for 30 ticks in which the world clock moved. (A put that holds is left to the game: a Link that
// lands, walks or falls from there is not put back.)
// It waits for the place rather than counting puts: while the game loads the far place this Link reads where it was
// on its way (-28.8 283.8 480.0 in the fifth step 4a run, -52.5 271.4 526.5 in the one on 2db7642d), the world clock
// standing or moving, and both runs had it at the far place a second or two later. A count of 30 puts ran out in that
// load both times, the second time in ticks the clock moved.
static struct { _Alignas(16) float m[12]; uint64_t made_ns, put_ns; int64_t last; int puts, held, near, on; const char *what; } travel_hold;

static void travel_put(Cpu *c, uint64_t me, const float m[12], int64_t now, const char *what) {
    memcpy(travel_hold.m, m, sizeof travel_hold.m);
    travel_hold.made_ns = travel_hold.put_ns = plat_now_ns(), travel_hold.last = now;
    travel_hold.puts = 0, travel_hold.held = 0, travel_hold.near = 0, travel_hold.on = 1, travel_hold.what = what;
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)travel_hold.m, 0, 0);
}

static void travel_keep(Cpu *c, uint64_t me, int64_t now) {
    if (!travel_hold.on || travel_hold.held) return;
    uint64_t ns = plat_now_ns();
    float p[3];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12)) return;
    float dx = p[0] - travel_hold.m[3], dy = p[1] - travel_hold.m[7], dz = p[2] - travel_hold.m[11];
    int there = dx * dx + dy * dy + dz * dz <= 20.0f * 20.0f;
    if (there) {
        if (now == travel_hold.last) return;   // (the world stood still this tick: a load; only ticks it moved count)
        travel_hold.last = now;
        if (++travel_hold.near < 30) return;   // (there for half a second: the game's undo came a frame after the put)
        rt_log("coop: test: %s: this Link is there, %.1f s after the put (%d more puts)", travel_hold.what, (ns - travel_hold.made_ns) / 1e9, travel_hold.puts);
        travel_hold.held = 1;
        return;
    }
    travel_hold.near = 0;
    if (ns - travel_hold.made_ns > 10000000000ull) {
        rt_log("coop: test: %s: this Link is still at %.1f %.1f %.1f 10 s after the put (%d more puts): given up", travel_hold.what, p[0], p[1], p[2], travel_hold.puts);
        travel_hold.on = 0;
        return;
    }
    if (ns - travel_hold.put_ns < 1000000000ull) return;   // (a second for the last put, and the load it starts)
    if (!travel_hold.puts++) rt_log("coop: test: %s: the game had this Link at %.1f %.1f %.1f a second after the put: put again", travel_hold.what, p[0], p[1], p[2]);
    travel_hold.put_ns = ns;
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)travel_hold.m, 0, 0);
}

// (set while a TOTK_COOP_TEST_TRAVEL has put this Link away and its TRAVEL_BACK has not yet put it back: strike_test
// makes no put then, so a Link sent beyond an enemy's keep range stays there, build/beh-e1b3)
static int travel_away;
static void travel_test(Cpu *c, uint64_t me, int64_t now) {
    // TOTK_COOP_TEST_TRAVEL=<s>[,x,y,z]: at that world time this Link is put at x y z, as a fast travel would put it,
    // and it is told as one. The default is 5 m from Ukouh Shrine's marker (274.9 1579.3 912.7) on the Great Sky
    // Island, 640 m from where the 100% save ("In-isa Shrine") starts.
    // TOTK_COOP_TEST_TRAVEL_BACK=<s>: at that world time it is put back where it stood before that travel, facing as it
    // faced (a host far away and back, tools/coop/step4a_run.ps1).
    static int done, back_done;
    static _Alignas(16) float from_m[12];
    travel_keep(c, me, now);
    const char *v = cfg_get("TOTK_COOP_TEST_TRAVEL");
    if (!done && v && now >= (int64_t)(atof(v) * 1e6)) {
        done = 1;
        float p[3], r[9];
        int have_from = coop_rd(me + COOP_ACTOR_POS, p, 12) && coop_rd(me + COOP_ACTOR_ROT, r, 36);
        for (int row = 0; row < 3 && have_from; row++) {
            for (int j = 0; j < 3; j++) from_m[row * 4 + j] = r[row * 3 + j];
            from_m[row * 4 + 3] = p[row];
        }
        if (!have_from) back_done = 1;   // (nowhere known to come back to)
        travel_away = !back_done && cfg_get("TOTK_COOP_TEST_TRAVEL_BACK") != NULL;
        _Alignas(16) float m[12] = {1, 0, 0, 279.0f, 0, 1, 0, 1582.0f, 0, 0, 1, 915.0f};
        const char *xyz = strchr(v, ',');
        if (xyz) sscanf(xyz + 1, "%f,%f,%f", &m[3], &m[7], &m[11]);
        travel_put(c, me, m, now, "travel");
        rt_log("coop: test: travel: this Link put at %.1f %.1f %.1f", m[3], m[7], m[11]);
        return;
    }
    const char *b = done && !back_done ? cfg_get("TOTK_COOP_TEST_TRAVEL_BACK") : NULL;
    if (b && now >= (int64_t)(atof(b) * 1e6)) {
        back_done = 1, travel_away = 0;
        travel_put(c, me, from_m, now, "travel back");
        rt_log("coop: test: travel back: this Link put back at %.1f %.1f %.1f", from_m[3], from_m[7], from_m[11]);
        return;
    }
    // TOTK_COOP_TEST_PUT=<s>,x,y,z: at that world time this Link is put at x y z, held there as a travel's put is
    // (travel_keep), and not told as a travel (a put under TRAVEL_JUMP_M is none). For a place an enemy must see this
    // Link from: tools/coop/step4a_run.ps1 puts both Links before a camp lookout, so that it sounds its horn (PLAN.md
    // step 5 item 9). Once, after any travel above.
    static int put_done;
    const char *pv = put_done ? NULL : cfg_get("TOTK_COOP_TEST_PUT");
    _Alignas(16) float pm[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    if (!pv || now < (int64_t)(atof(pv) * 1e6)) return;
    put_done = 1;
    const char *pxyz = strchr(pv, ',');
    if (!pxyz || sscanf(pxyz + 1, "%f,%f,%f", &pm[3], &pm[7], &pm[11]) != 3) {
        rt_log("coop: test: put: TOTK_COOP_TEST_PUT=%s has no x,y,z: not put", pv);
        return;
    }
    travel_put(c, me, pm, now, "put");
    rt_log("coop: test: put: this Link put at %.1f %.1f %.1f", pm[3], pm[7], pm[11]);
}

// TOTK_COOP_TEST_STRIKE=<from s>,<to s>,<period ms>,<reach m>,<prefixes>: from world second <from> to <to>, every
// <period>, this Link is put <reach> m from the nearest live enemy whose name begins with one of the '|'-separated
// prefixes (within 25 m, horizontally), on the line from it to this Link, facing it (the input script's swings then
// land). The enemy survey's swings had struck nothing in any family: every record of its ninth run said "Link on an
// enemy, in its player's own game: none", the put leaving each Link facing +z and the enemies wherever they stood
// (tools/coop/survey.ps1 sets this 0.2 s before each scripted swing). An enemy more than 2.5 m above this Link (a
// flier, or one on a ledge) is passed over for the nearest one that is not: in the eleventh survey B's Link at the
// Golem_Little place slid down the slope after its put, and every put was refused, the nearest Pebblit 3.6 m above it,
// while a copy 1.1 m below it stood 21 m off. Put once each time, not held (a blow that throws this Link is left to
// the game). With ",<up m>" after the prefixes, this Link is put that much above the enemy's origin instead of at its
// height, <reach> m off horizontally: a Talus's ore is on its back (the survey's weak-point case, survey.ps1
// -Specials), which a swing from the ground never reached in 46 swings of the eleventh survey. With ",<up m>,<radius m>"
// (up 0 for none) the search reaches that far instead of 25 m: a Frox that comes up under a Link throws it 40 m and more
// (the first Frox run, build/survey-depths1: B's Link thrown 43 m at its 23 s, and none of its 24 strike puts found one).
// A strike put is confirmed: this Link must stand within STRIKE_TAKEN_XZ across and STRIKE_TAKEN_DY in height of the
// put's place at some tick within a second of it, or "put not taken" is logged and the put is made once more when this
// Link has stood still half a second (its ragdoll over: no ragdoll state of the player is read here, its stillness
// stands for it), 5 s at most. night-moves/Treant: the put at 70.0 s was logged as made while B's Link rolled down the
// slope in a ragdoll after a blow, and the Link never went there; a test must not take a put that did not happen
// (the lead, 2026-11-26). A later put replaces one still waiting.
#define STRIKE_TAKEN_XZ 2.0f
#define STRIKE_TAKEN_DY 3.0f
static struct { _Alignas(16) float m[12]; uint64_t put_ns, still_ns; float last[3]; int on, retried, waiting, said; } strike_put;

static void strike_put_made(const float m[12]) {
    memcpy(strike_put.m, m, sizeof strike_put.m);
    strike_put.put_ns = plat_now_ns(), strike_put.on = 1, strike_put.retried = 0, strike_put.waiting = 0;
}

static void strike_confirm(Cpu *c, uint64_t me) {
    if (!strike_put.on) return;
    float p[3];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12)) return;
    uint64_t ns = plat_now_ns();
    float dx = p[0] - strike_put.m[3], dz = p[2] - strike_put.m[11], dy = p[1] - strike_put.m[7];
    if (!strike_put.waiting) {
        if (dx * dx + dz * dz <= STRIKE_TAKEN_XZ * STRIKE_TAKEN_XZ && fabsf(dy) <= STRIKE_TAKEN_DY) {
            if (strike_put.retried && strike_put.said++ < 40) rt_log("coop: test: strike: the put made again was taken: this Link at %.1f %.1f %.1f", p[0], p[1], p[2]);
            strike_put.on = 0;
            return;
        }
        if (ns - strike_put.put_ns < 1000000000ull) return;
        if (strike_put.said++ < 40)
            rt_log("coop: test: strike: put not taken: this Link at %.1f %.1f %.1f a second after its put to %.1f %.1f %.1f (%.1f m across)%s",
                   p[0], p[1], p[2], strike_put.m[3], strike_put.m[7], strike_put.m[11], sqrtf(dx * dx + dz * dz),
                   strike_put.retried ? "; made again once already: given up" : "; made again once this Link stands still");
        if (strike_put.retried) { strike_put.on = 0; return; }
        strike_put.waiting = 1, strike_put.still_ns = ns, memcpy(strike_put.last, p, 12);
        return;
    }
    float mx = p[0] - strike_put.last[0], my = p[1] - strike_put.last[1], mz = p[2] - strike_put.last[2];
    if (mx * mx + my * my + mz * mz > 0.1f * 0.1f) strike_put.still_ns = ns, memcpy(strike_put.last, p, 12);
    if (ns - strike_put.put_ns > 6000000000ull) {
        if (strike_put.said++ < 40) rt_log("coop: test: strike: put not taken, and this Link did not stand still within 5 s: not made again");
        strike_put.on = 0;
        return;
    }
    if (ns - strike_put.still_ns < 500000000ull) return;
    strike_put.waiting = 0, strike_put.retried = 1, strike_put.put_ns = ns;
    // (its line names "this Link put", so tools/coop/run_pair.ps1's guard judges its landing and fall as a put's)
    if (strike_put.said++ < 40) rt_log("coop: test: strike: this Link put again to %.1f %.1f %.1f (the last put not taken), standing still at %.1f %.1f %.1f",
                                       strike_put.m[3], strike_put.m[7], strike_put.m[11], p[0], p[1], p[2]);
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)strike_put.m, 0, 0);
}

static void strike_test(Cpu *c, uint64_t me, int64_t now) {
    static int parsed, said;
    strike_confirm(c, me);
    static double from_s, to_s, period_ms, reach, up, radius = 25;
    static double reaches[8];   // (<reach> as "2/6/15/30": the puts go through the list in turn, the behaviour tour's
    static int nreach, ri;      // distances for the enemy's own pick, survey.ps1 -Behaviours; one number: always it)
    static int side;   // (",<up>,<radius>,1": put beside the enemy, along its right axis, not on the line to it)
    static char prefixes[256];
    static int64_t next_us;
    if (!parsed) {
        parsed = 1;
        const char *v = cfg_get("TOTK_COOP_TEST_STRIKE");
        int n = 0;
        char rl[64] = "";
        if (v && sscanf(v, "%lf,%lf,%lf,%63[^,],%n", &from_s, &to_s, &period_ms, rl, &n) >= 4 && n > 0)
            for (char *t = rl; *t && nreach < 8; t = strchr(t, '/') ? strchr(t, '/') + 1 : t + strlen(t)) if (atof(t) > 0) reaches[nreach++] = atof(t);
        reach = nreach ? reaches[0] : 0;
        if (!v || !nreach || n <= 0 || period_ms < 100 || reach <= 0) {
            if (v) rt_log("coop: test: strike: TOTK_COOP_TEST_STRIKE=%s is not <from>,<to>,<period ms>,<reach>,<prefixes>: off", v);
            from_s = -1;
            return;
        }
        snprintf(prefixes, sizeof prefixes, "%s", v + n);
        char *cm = strchr(prefixes, ',');   // (",<up m>": put above the enemy, its back; ",<up m>,<radius m>": searched that far)
        if (cm) {
            up = atof(cm + 1), *cm = 0;
            const char *rm = strchr(cm + 1, ',');
            if (rm && atof(rm + 1) > 0) radius = atof(rm + 1);
            const char *sm = rm ? strchr(rm + 1, ',') : NULL;
            side = sm && atoi(sm + 1) == 1;
        }
        next_us = (int64_t)(from_s * 1e6);
    }
    // TOTK_COOP_TEST_STRIKE_PC=1: the puts fall on the PC session clock, which every game on this PC shares, at each
    // multiple of the period, the reach picked by that multiple (a list read in turn from there), so two games' puts
    // land in the same frame. On each game's own world clock they came about 6 s apart, the two games' worlds started
    // that far apart, and the swap setup's near and far puts never made the margin it asks for
    // (build/beh-night-bokoblin-swap-nearer). The world seconds <from> and <to> still bound them
    static int pc_read, pc_mode;
    static int64_t pc_slot = -1;
    if (!pc_read) { pc_read = 1; const char *pv = cfg_get("TOTK_COOP_TEST_STRIKE_PC"); pc_mode = pv && *pv == '1'; }
    if (from_s < 0 || now > (int64_t)(to_s * 1e6) || (pc_mode ? now < (int64_t)(from_s * 1e6) : now < next_us)) return;
    if (pc_mode) {
        uint64_t coop_sess_frame_pc_ns(void);
        int64_t sl = (int64_t)(coop_sess_frame_pc_ns() / 1000000ull / (uint64_t)period_ms);
        if (sl == pc_slot) return;
        int first = pc_slot < 0;
        pc_slot = sl;
        if (first) return;   // (the first slot seen is joined at its next edge, the one the other game puts at too)
        ri = (int)(sl % nreach);
    }
    if (travel_away) {   // (a test travel has this Link away until its travel back: no put brings it back early)
        while (next_us <= now) next_us += (int64_t)(period_ms * 1e3);
        if (said++ < 40) rt_log("coop: test: strike: this Link is away on a test travel: no put at %.1f s", now / 1e6);
        return;
    }
    {   // (a list of reaches, the behaviour tour: each held while an own-pick record of the toured enemy begun after the
        // put still runs, 8 s at most, so a put does not cut off the attack its reach brought on; the lead, 2026-11-25)
        static int64_t put_us;
        static uint64_t put_ns;
        uint64_t coop_beh_record_since(void);
        uint64_t en_now(void);
        uint64_t rs = nreach > 1 && !pc_mode ? coop_beh_record_since() : 0;   // (not on the shared clock: a held put would land apart)
        if (rs && put_ns && rs > put_ns && now - put_us < 8000000) return;
        put_us = now, put_ns = en_now();
    }
    while (next_us <= now) next_us += (int64_t)(period_ms * 1e3);
    reach = reaches[ri++ % nreach];
    uint64_t coop_enemy_nearest_named(const float p[3], const char *prefixes, float max_m, float max_up, float out[3], float *above);   // coop_enemy_copy.c
    float p[3], q[3], above = 0;
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12)) return;
    // TOTK_COOP_TEST_STAND=<x>,<y>,<z>: each put lands this Link on that recorded floor (0.3 m over it), facing the
    // enemy, not <reach> from it: the behaviour tour's height cells, a stand 8 m over or under the enemy's spawn
    // (research enemy R76 point 1). The enemy is found at any height then, and the reach and the higher-of-the-two rule
    // are not used: the stand is a floor a Link stood on (tools/coop/tour_precheck.py floors), not a guess.
    // TOTK_COOP_TEST_STAND_AFTER=<n>: the first n puts use the reaches, level with the enemy, and only the later ones the
    // stand. A Lizalfos lies hidden (Mimic) until a Link comes near: with every put on the +7 m stand it never left
    // Wait, BeLazy and Mimic in build/beh-h1-one-hand-high and picked nothing; a level put first makes it fight
    static int stand_read, have_stand, stand_after, nput;
    static float stand[3];
    if (!stand_read) {
        stand_read = 1;
        const char *sv = cfg_get("TOTK_COOP_TEST_STAND");
        have_stand = sv && sscanf(sv, "%f,%f,%f", &stand[0], &stand[1], &stand[2]) == 3;
        const char *sa = cfg_get("TOTK_COOP_TEST_STAND_AFTER");
        stand_after = sa ? atoi(sa) : 0;
        if (sv) rt_log("coop: test: strike: TOTK_COOP_TEST_STAND=%s: %s (the first %d puts level)", sv, have_stand ? "each put on that stand" : "not <x>,<y>,<z>: the reaches used", stand_after);
    }
    int on_stand = have_stand && nput >= stand_after;   // (counted at each put made, below)
    // TOTK_COOP_TEST_STRIKE_ANY_H=1: the enemy is taken at any height, the put still 2.5 m over the higher of the two.
    // The behaviour tour's: at the Moblin camp A's Link, put below the Moblin on its slope, was refused twice ("stands
    // 3.3 m above it, none lower"), the Moblin walked past the search, and A was never put again: its Link 72 m off at
    // the median, build/beh-p4b2-unarmed-bokoblin, so the copy game's Link stood past net's 60 m reach rule
    static int anyh_read, anyh;
    if (!anyh_read) { anyh_read = 1; const char *hv = cfg_get("TOTK_COOP_TEST_STRIKE_ANY_H"); anyh = hv && *hv == '1'; }
    uint64_t en = coop_enemy_nearest_named(p, prefixes, (float)radius, up > 0 || on_stand || anyh ? 1e9f : 2.5f, q, &above);   // (put on its back or on a stand: any height)
    char nm[48];
    if (!en) {
        if (said++ < 40) {
            if (above > 0) rt_log("coop: test: strike: the nearest live %s within %.0f m of this Link stands %.1f m above it, none lower: not reached at %.1f s", prefixes, radius, above, now / 1e6);
            else rt_log("coop: test: strike: no live %s within %.0f m of this Link at %.1f s", prefixes, radius, now / 1e6);
        }
        return;
    }
    if (above > 0 && said < 40) rt_log("coop: test: strike: a nearer one stands %.1f m above this Link: the nearest lower taken", above);
    {   // (a flier is never struck by a put: the put lands this Link at the flier's height, and no ground under that spot
        // is known here, no ray being read. A put 1.8 m from a Keese swarm 8.5 m off left A's Link to fall 17.4 m within
        // 1 s in build/survey-mf3. The fliers: the families whose DefaultMoveState is Free, research enemy/gaps/G4
        // (Keese, Aerocuda "Toby", Wizzrobe), and the swarms, which have no character controller of their own)
        static const char *const fly[] = {"Enemy_Keese", "Enemy_Toby", "Enemy_Wizzrobe", "Enemy_Bee"};
        coop_actor_name(en, nm, sizeof nm);
        int flier = strstr(nm, "_Swarm") != NULL;
        for (size_t i = 0; !flier && i < sizeof fly / sizeof fly[0]; i++) flier = !strncmp(nm, fly[i], strlen(fly[i]));
        if (flier) {
            static int said_fly;
            if (said_fly++ < 20) rt_log("coop: test: strike: the nearest, %s %llx, flies: no put, a put by it could leave this Link in the air (at %.1f s)", nm, (unsigned long long)en, now / 1e6);
            return;
        }
    }
    float dx = p[0] - q[0], dz = p[2] - q[2], d = sqrtf(dx * dx + dz * dz);
    // TOTK_COOP_TEST_STRIKE_FAR=<m>: put only when this Link stands farther than that (horizontally) from the enemy,
    // to bring it back, never while it is near. The move tour put each Link every 4 s whatever its distance, which
    // moved the enemy's target under its attacks and showed the tester both Links teleported constantly (2026-11-26)
    {
        static int far_read;
        static double far_m;
        if (!far_read) { far_read = 1; const char *fv = cfg_get("TOTK_COOP_TEST_STRIKE_FAR"); far_m = fv ? atof(fv) : 0; }
        if (far_m > 0 && d <= (float)far_m) return;
    }
    if (d < 0.01f) dx = 0, dz = 1, d = 1;
    dx /= d, dz /= d;
    // (beside it: a Frox's head reaches its pressing attack's ground along its front, and a put on the line to it landed
    // A's Link under the head, which drove it 3 m into the floor at 111 m/s, build/survey-frox2. Its right axis, the
    // side the Link is on)
    float er[9];
    if (side && coop_rd(en + COOP_ACTOR_ROT, er, 36)) {
        float rx = er[0], rz = er[6], rl = sqrtf(rx * rx + rz * rz);
        if (rl > 0.01f) {
            rx /= rl, rz /= rl;
            if (rx * dx + rz * dz < 0) rx = -rx, rz = -rz;
            dx = rx, dz = rz;
        }
    }   // (from the enemy toward this Link; this Link faces back along it: its forward is the matrix's third column)
    float fx = -dx, fz = -dz;
    // (this Link is never put lower than it stands: an enemy's origin below it is under the ground, below a ledge or
    // lower on a slope, and a put at that height lands this Link inside the ground beside it, through which it falls.
    // A Frox burrows: put at its origin 8 m under the Depths' floor, A's Link fell 1892 m through the world in the first
    // Frox run, build/survey-depths1; put 8 m from it at its height, on ground about 2 m higher, B's Link sank from its
    // put at 74.6 s and fell 2116 m, build/survey-cand1. Put 0.3 m over the higher of the two, A's Link still fell 2498 m
    // from its put at 69.0 s in build/survey-v34-frox, starting at 11.9 m/s down at once: the ground 8 m off stands
    // higher than both, it was taken then. So it is put 2.5 m over that and lands on the ground there. That was not
    // the cause: put so in build/survey-frox2, A's Link was driven down at 111 then 195 m/s to 3 m under the floor at
    // 68.2 s, the second the Frox was handed over, and fell 2498 m; PLAN.md "The Frox and a Link through the floor")
    float y = up > 0 ? q[1] + (float)up : (q[1] > p[1] ? q[1] : p[1]) + 2.5f;
    _Alignas(16) float m[12] = {fz, 0, fx, q[0] + dx * (float)reach, 0, 1, 0, y, -fx, 0, fz, q[2] + dz * (float)reach};
    // TOTK_COOP_TEST_STRIKE_FLOORS=<file>: the floors Links stood still on near the place, "x y z" a line (survey.ps1
    // writes them from tools/coop/tour_precheck.py's floors). Each put lands 0.3 m over one of them: the one at its reach
    // from the enemy (within STRIKE_FLOOR_BAND m) and from STRIKE_FLOOR_DROP under the put's height to 0.5 m over it,
    // nearest the put's spot; at no such floor the list's next reaches are tried, and at none the put is not made. With
    // TOTK_COOP_TEST_STRIKE_ANY_H the put stood 2.5 m over the higher of this Link and the enemy, at whatever was there:
    // past a ledge's edge in the air toward an enemy on it, or inside a big enemy's body at a short reach, the lead's
    // review of 2026-11-26 (no ray is read here: the recorded floors are the ground known)
    {
        enum { FLOORS_N = 8192 };
        static float (*fl)[3];
        static int nfl = -1, fl_set;
        static char fl_path[260];
        if (nfl < 0) {
            nfl = 0;
            const char *fp = cfg_get("TOTK_COOP_TEST_STRIKE_FLOORS");
            fl_set = fp && *fp;
            snprintf(fl_path, sizeof fl_path, "%s", fl_set ? fp : "");
            FILE *ff = fl_set ? fopen(fp, "r") : NULL;
            int all = 0;
            float tmp[3];
            if (ff && (fl = calloc(FLOORS_N, sizeof *fl)))
                while (fscanf(ff, "%f %f %f", &tmp[0], &tmp[1], &tmp[2]) == 3) {
                    if (nfl < FLOORS_N) memcpy(fl[nfl++], tmp, sizeof tmp);
                    all++;
                }
            if (ff) fclose(ff);
            if (fl_set) {
                if (all > nfl) rt_log("coop: test: strike: %d recorded floors read from %s, cut at %d of %d", nfl, fp, FLOORS_N, all);
                else rt_log("coop: test: strike: %d recorded floors read from %s%s", nfl, fp, ff ? ": each put lands on one" : " (not opened)");
            }
        }
        // (the floors asked for and none read: no put at all, never the in-air one, the lead's review of b0f80cf7f)
        if (fl_set && nfl == 0 && up <= 0 && !on_stand) {
            if (said++ < 40) rt_log("coop: test: strike: no recorded floors in %s: no put at %.1f s", fl_path, now / 1e6);
            return;
        }
        if (nfl > 0 && up <= 0 && !on_stand) {
            // (BODY: no floor this near the enemy's live place, whatever the reach. A Pebblit, a Talus or a Hinox stood where
            // old runs' Links stood still 0 to 3 m from where it stands now, and a reach of 1.2 or 4 m took those floors, the
            // lead's review. Its body's radius is not read here: 3.5 m is a guess at those bodies' size, not a read value)
            const float BAND = 2.0f, DROP = 3.5f, BODY = 3.5f;
            int best = -1;
            float bd = 1e30f, br = (float)reach;
            for (int tr = 0; tr < nreach + 1 && best < 0; tr++) {   // (this reach, then the list's others in turn)
                float rr = tr == 0 ? (float)reach : (float)reaches[(ri + tr - 1) % nreach];
                if (tr > 0 && rr == (float)reach) continue;
                float tx = q[0] + dx * rr, tz = q[2] + dz * rr;
                for (int k = 0; k < nfl; k++) {
                    float hr = sqrtf((fl[k][0] - q[0]) * (fl[k][0] - q[0]) + (fl[k][2] - q[2]) * (fl[k][2] - q[2]));
                    if (fabsf(hr - rr) > BAND || hr < BODY || fl[k][1] < y - DROP || fl[k][1] > y + 0.5f) continue;
                    float dt = (fl[k][0] - tx) * (fl[k][0] - tx) + (fl[k][2] - tz) * (fl[k][2] - tz);
                    if (dt < bd) bd = dt, best = k, br = rr;
                }
            }
            if (best < 0) {
                if (said++ < 40) rt_log("coop: test: strike: no recorded floor at any reach from %s %llx within %.1f m under the put's height: no put at %.1f s",
                                        coop_actor_name(en, nm, sizeof nm), (unsigned long long)en, DROP, now / 1e6);
                return;
            }
            float ux = fl[best][0] - q[0], uz = fl[best][2] - q[2], ul = sqrtf(ux * ux + uz * uz);
            if (ul < 0.01f) ux = dx, uz = dz, ul = 1;
            ux /= ul, uz /= ul;   // (facing the enemy from the floor)
            float sm[12] = {-uz, 0, -ux, fl[best][0], 0, 1, 0, fl[best][1] + 0.3f, ux, 0, -uz, fl[best][2]};
            memcpy(m, sm, sizeof sm);
            reach = br;
        }
    }
    nput++;
    if (on_stand) {   // (on the stand, facing the enemy from there)
        float sx = stand[0] - q[0], sz = stand[2] - q[2], sl = sqrtf(sx * sx + sz * sz);
        if (sl < 0.01f) sx = 0, sz = 1, sl = 1;
        fx = -sx / sl, fz = -sz / sl;
        float sm[12] = {fz, 0, fx, stand[0], 0, 1, 0, stand[1] + 0.3f, -fx, 0, fz, stand[2]};
        memcpy(m, sm, sizeof sm);
        reach = sl;
    }
    // TOTK_COOP_TEST_STRIKE_LEASH=<m>: a put more than that far (horizontally) from where this Link stood at the strike's
    // first poll is refused. A swarm's members fly over a ledge's edge: at the Aerocuda ledge each Link was put 1.8 m
    // from one past the edge and fell 24 m, both runs of the swarm-deaths case void (build/survey-swarm, -swarm2).
    {
        static int leash_read, have_home;
        static double leash;
        static float home[3];
        if (!leash_read) { leash_read = 1; const char *lv = cfg_get("TOTK_COOP_TEST_STRIKE_LEASH"); leash = lv ? atof(lv) : 0; }
        if (leash > 0) {
            if (!have_home) have_home = 1, memcpy(home, p, 12);
            float hx = m[3] - home[0], hz = m[11] - home[2];
            if (hx * hx + hz * hz > (float)(leash * leash)) {
                if (said++ < 40) rt_log("coop: test: strike: %s %llx is %.1f m from this Link's place, past its leash of %.0f m: not put at %.1f s", coop_actor_name(en, nm, sizeof nm), (unsigned long long)en, sqrtf(hx * hx + hz * hz), leash, now / 1e6);
                return;
            }
        }
    }
    coop_guest_call(c, MOD_MAIN_BASE + COOP_FORCE_MATRIX, me, (uint64_t)(uintptr_t)m, 0, 0);
    strike_put_made(m);   // (confirmed by strike_confirm within a second, or made again once)
    if (said++ < 40) rt_log("coop: test: strike: this Link put %.1f m from %s %llx (it was %.1f m off)%s, facing it, at %.1f s", reach, coop_actor_name(en, nm, sizeof nm), (unsigned long long)en, d,
                            on_stand ? ", on its stand" : up > 0 ? ", on its back" : "", now / 1e6);
}
// TOTK_COOP_TEST_AIM=<from s>,<to s>,<prefixes>[,<radius m>[,<up m>]]: from world second <from> to <to>, this Link's
// right stick turns the camera toward the nearest live enemy whose name begins with one of the prefixes ("|" between
// them; within <radius> m, 60 by default, at any height; aimed <up> m above its origin, 0 by default), so the input
// script's bow shots (ZR held, let go) fly at it. A flier or an enemy on high is fought with arrows, as the tester
// fought the King Gleeok (blows 23 to 26, arrows and BombFruit arrows); a sword's strike never reaches it (the strike
// test: "stands 8.4 m above it, none lower: not reached", build/gleeok-on2). Each poll projects the target with the
// frame's view-projection (vk_tags.c vk_tags_viewproj) and sets the stick from where it stands on the screen: right
// of and above the middle, the stick right and up, more the farther off; behind the camera, a full turn right.
static _Atomic int aim_on;
static _Atomic int32_t aim_rx, aim_ry;
static void aim_test(uint64_t me, int64_t now) {
    static int parsed, said;
    static double from_s = -1, to_s, radius = 60, up;
    static char prefixes[256];
    if (!parsed) {
        parsed = 1;
        const char *v = cfg_get("TOTK_COOP_TEST_AIM");
        int n = 0;
        if (!v || sscanf(v, "%lf,%lf,%n", &from_s, &to_s, &n) < 2 || n <= 0) {
            if (v) rt_log("coop: test: aim: TOTK_COOP_TEST_AIM=%s is not <from>,<to>,<prefixes>[,<radius>[,<up>]]: off", v);
            from_s = -1;
            return;
        }
        snprintf(prefixes, sizeof prefixes, "%s", v + n);
        char *cm = strchr(prefixes, ',');
        if (cm) {
            *cm = 0, radius = atof(cm + 1) > 0 ? atof(cm + 1) : 60;
            const char *um = strchr(cm + 1, ',');
            if (um) up = atof(um + 1);
        }
    }
    if (from_s < 0 || now < (int64_t)(from_s * 1e6) || now > (int64_t)(to_s * 1e6)) { atomic_store(&aim_on, 0); return; }
    uint64_t coop_enemy_nearest_named(const float p[3], const char *prefixes, float max_m, float max_up, float out[3], float *above);   // coop_enemy_copy.c
    int vk_tags_viewproj(float out[16]);   // vk_tags.c
    float p[3], q[3], above = 0, vp[16];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12) || !coop_enemy_nearest_named(p, prefixes, (float)radius, 1e9f, q, &above) || !vk_tags_viewproj(vp)) {
        atomic_store(&aim_on, 0);
        return;
    }
    q[1] += (float)up;
    double cx = vp[0] * q[0] + vp[1] * q[1] + vp[2] * q[2] + vp[3], cy = vp[4] * q[0] + vp[5] * q[1] + vp[6] * q[2] + vp[7],
           cw = vp[12] * q[0] + vp[13] * q[1] + vp[14] * q[2] + vp[15];
    double nx = 2, ny = 0;
    if (cw > 0.05) nx = cx / cw, ny = cy / cw;
    int32_t rx = (int32_t)(nx * 45000), ry = (int32_t)(ny * 45000);
    if (rx > 32767) rx = 32767;
    if (rx < -32767) rx = -32767;
    if (ry > 32767) ry = 32767;
    if (ry < -32767) ry = -32767;
    atomic_store(&aim_rx, rx), atomic_store(&aim_ry, ry), atomic_store(&aim_on, 1);
    static int64_t said_us;
    if (now - said_us > 2000000 && said++ < 120) {
        said_us = now;
        float d = sqrtf((q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]) + (q[2] - p[2]) * (q[2] - p[2]));
        rt_log("coop: test: aim: the target %.1f m off, on the screen at %.2f %.2f%s; the stick %d %d at %.1f s", d, nx, ny, cw > 0.05 ? "" : " (behind)", rx, ry, now / 1e6);
    }
}
// (ov_input.c, the npad state: the aim test's stick in place of the right stick while it aims)
void coop_test_aim_stick(int32_t *rx, int32_t *ry) {
    if (!atomic_load_explicit(&aim_on, memory_order_relaxed)) return;
    *rx = atomic_load_explicit(&aim_rx, memory_order_relaxed), *ry = atomic_load_explicit(&aim_ry, memory_order_relaxed);
}

static void places_thread(void *arg) { (void)arg, places_up(); }

// Whether this game has a shrine's inside loaded: 1 yes, 0 no, -1 not known now. main+0x4cb1a0 is what the AI query
// QueryIsInSmallDungeon answers: one vtable (main+0x388c0e8 its name getter main+0x26818b8, main+0x388c170 its
// execute main+0x2681850) and the execute writes main+0x4cb1a0's bool to the node's output. It reads the scene
// ([main+0x3add238] +0x1e8), takes scene component 6 ([scene+0x58] +0x30) as its type, and says 1 when that object's
// +0xecf8 and the +0xecf8 object's +0x150 are both set. QueryBancGetCurrentSmallDungeonName (main+0x25e1620) asks the
// same before it gives a name. It also says 0 with no scene or component 6, which a load may have, so those are
// "not known" here and the last answer stands; and 0 when called off the thread at [main+0x3add238]+0x428 while that
// object's +0x468 bit 5 is set.
#define IN_SMALL_DUNGEON 0x4cb1a0
// The name of the stage this game has loaded, as QueryBancGetCurrentNormalizedBancName gives it (its execute
// main+0x25e1474 calls main+0x1995210 on its {buffer, capacity} pair at +0x20): from the scene chain [[main+0x395ff38]
// +0x28]+0x150, walked down to the innermost stage, its name at +0x158, or else the loaded path with its folders and
// extension taken off (main+0x511d40). Returns 1 with a name, 0 none. Only the buffer and its capacity are used: the
// buffer pointer at +0 and the capacity, an int, at +8 [read: main+0x1995210 copies to *param_1 and clamps to
// (int)param_1[1]; main+0x511d40 the same; the query's execute keeps the pair at +0x20, reading its int at +0x28].
#define BANC_NAME_GET 0x1995210
#define TEMPLE_MAP 0xff00   // + 1..6 a temple's own stage (Fire, Water, Wind, Thunder, Soul, HyruleCastle); above any shrine's 1 + n
static int banc_name(Cpu *c, char *out, int cap) {
    static char buf[96];
    struct { char *p; int32_t cap, pad; } str = {buf, (int32_t)sizeof buf, 0};
    buf[0] = 0;
    uint64_t g = coop_rd_ptr(MOD_MAIN_BASE + 0x395ff38), gg = g ? coop_rd_ptr(g) : 0;
    if (!gg || !coop_rd_ptr(gg + 0x28)) return 0;
    int ok = (int)(coop_guest_call(c, MOD_MAIN_BASE + BANC_NAME_GET, (uint64_t)(uintptr_t)&str, 0, 0, 0) & 1);
    buf[sizeof buf - 1] = 0;
    snprintf(out, (size_t)cap, "%s", ok ? buf : "");
    return ok && buf[0];
}
static uint16_t temple_map(const char *banc) {   // TEMPLE_MAP + n for a LargeDungeon stage, else 0
    static const char *const names[] = {"Fire", "Water", "Wind", "Thunder", "Soul", "HyruleCastle"};
    if (strncmp(banc, "LargeDungeon", 12)) return 0;
    for (int i = 0; i < 6; i++) if (!strcmp(banc + 12, names[i])) return (uint16_t)(TEMPLE_MAP + 1 + i);
    return 0xfeff;
}
// The map this Link is in, sent with its place (NetState.map) and its heartbeat (flags bits 16 to 31): 0 the world,
// 1 + n inside shrine Dungeon<n>, 0xffff inside a shrine whose number is not known (a save loaded inside one; two
// players both in one not known are taken as in one map, coop_players.c "Another map"). A
// shrine's inside is a map of its own, in a frame of its own: its StartPos stands at about (0, 0..6, 30..84) in every
// Dungeon<nnn> map (Banc/SmallDungeon), near the world's origin. A place in another map than this game's means nothing
// here: before this, a Link in a shrine was shown, and counted by every rule that measures how far a player is (the
// enemies' hand-over, coop_far.c, the one roll, the object mirror, the census), near the world's origin in the other
// game. The surface, the sky and the Depths are one map: their placements share the world's coordinates.
// A temple is placed twice [read: the 1.4.3 Banc files]: in the world (Banc/MainField/LargeDungeon: Wind, Water,
// Thunder; Banc/MinusField/LargeDungeon: Fire), in the world's coordinates, which is where a player walks in; and as
// stages of their own (Banc/LargeDungeon/LargeDungeon<Fire|Water|Wind|Thunder|Soul|HyruleCastle>), in a local frame
// within about 300 m of the origin, which StartPos entries name (the bosses' StartPos_LargeDungeonFire_Boss, the
// castle's StartPos_CDungeon073, StartPos_HyruleCastleIncident). main+0x4cb1a0 answers for shrines only, so a temple's
// stage is told by the stage's own name: TEMPLE_MAP + its number (temple_map below), 0xfeff one of another name.
static _Atomic uint16_t my_map;
static _Atomic uint32_t n_temple_in, n_temple_lost;   // (entries into a temple's own stage; left for a name not read)
#define TEMPLE_LOST_US 2000000
static _Atomic uint32_t n_map_changes;
uint16_t coop_map_here(void) { return atomic_load_explicit(&my_map, memory_order_relaxed); }
static int in_small_dungeon(Cpu *c) {
    uint64_t module = coop_rd_ptr(MOD_MAIN_BASE + COOP_SCENE_SLOT), scene = module ? coop_rd_ptr(module + 0x1e8) : 0;
    int32_t ncomp = 0;
    uint64_t list = scene && coop_rd(scene + 0x50, &ncomp, 4) && ncomp > 6 ? coop_rd_ptr(scene + 0x58) : 0;
    if (!list || !coop_rd_ptr(list + 0x30)) return -1;
    return (int)(coop_guest_call(c, MOD_MAIN_BASE + IN_SMALL_DUNGEON, 0, 0, 0, 0) & 1);
}

// The shrine's own name, as QueryBancGetCurrentSmallDungeonName has it (main+0x25e1620 asks main+0x657390, which copies scene
// component 6's string, characters at +0x20, its room at +0x28, when that is not empty) [read; no run has stood in a shrine].
// 1 + n of the last "Dungeon<nnn>" in it, 0 none. Without it a shrine is known by the place this Link went in at alone, so one a
// save was loaded in, or that was entered from a far place, was the "not known" one (0xffff) to the others in it.
static uint16_t shrine_own(void) {
    uint64_t module = coop_rd_ptr(MOD_MAIN_BASE + COOP_SCENE_SLOT), scene = module ? coop_rd_ptr(module + 0x1e8) : 0;
    uint64_t list = scene ? coop_rd_ptr(scene + 0x58) : 0, t = list ? coop_rd_ptr(list + 0x30) : 0, s = t ? coop_rd_ptr(t + 0x20) : 0;
    int32_t cap = 0;
    char nm[128] = "";
    uint16_t m = 0;
    static int said;
    int ok = s && coop_rd(t + 0x28, &cap, 4) && cap >= 8 && cap <= 0x1000;
    if (!ok && !said++) rt_log("coop: map: the shrine's own name is NOT read (%s): a shrine is known by the place this Link went in at alone", !t ? "no scene component 6" : !s ? "no string" : "its room is no size");
    if (!ok) return 0;
    for (int i = 0; i < (int)sizeof nm - 1 && i < cap && coop_rd(s + (uint64_t)i, &nm[i], 1) && nm[i]; i++) nm[i + 1] = 0;
    for (const char *q = nm; (q = strstr(q, "Dungeon")); q += 7)
        if (q[7] >= '0' && q[7] <= '9' && q[8] >= '0' && q[8] <= '9' && q[9] >= '0' && q[9] <= '9') m = (uint16_t)(1 + (q[7] - '0') * 100 + (q[8] - '0') * 10 + q[9] - '0');
    static char was[128] = "-";
    if (strcmp(was, nm)) snprintf(was, sizeof was, "%s", nm), rt_log("coop: map: the shrine's own name is \"%s\": map %u", nm, (unsigned)m);
    return m;
}

// A new answer of in_small_dungeon counts once it has stood this long on the world clock (which stands in a load), so a
// reading of 0 in the middle of a load or a thread's turn does not tell the shrine twice.
#define IN_SHRINE_STAND_US 500000
// A jump from within SHRINE_ENTRY_M of a shrine that lands on no travel point, while no shrine is loaded, waits this
// much longer before it is told as "is now near": the shrine's inside may not count yet (which comes first, the jump or
// the answer, is not read).
#define SHRINE_WAIT_US 3000000

static void travel_send(int64_t now, const float p[3], const char *label, uint8_t near) {
    static uint32_t seq;
    if (!coop_notices_on()) return;
    memset(&out.p, 0, sizeof out.p);
    out.p.kind = COOP_TRAVEL_KIND, out.p.seq = ++seq, out.p.near = near;
    memcpy(out.p.pos, p, 12);
    snprintf(out.p.label, sizeof out.p.label, "%s", label);
    out.left = 3, out.next_us = now;
}

// TOTK_COOP_TRAVEL_FILE=<path>: this Link put at a place asked for from outside while the game runs, for a hand play's
// "next family" (tools/coop/play_next.ps1; play_two.ps1 gives each game its own file). The file holds one line,
// "<number> <label> <x>,<y>,<z>"; four times a second it is read, and a number greater than the last one acted on puts
// this Link there as the test travel does (travel_put, held by travel_keep) and logs the line a session record splits
// by. Only while the world runs: not in a load (coop_sess_loading), not while phase 0 stands (a menu), once the world
// clock has run half a second since the last of those, and not while an earlier put is still held; until then the
// request waits, and says why every 5 s. (A load matters: the weather pin crashed the game when it acted in one,
// PLAN.md.) The world clock moves at the game's presents (frame_rate.c world_clock), not at this Link's ticks, so two
// ticks may read one value: the first version counted 30 ticks running and started again at any repeat, and in the
// tester's play (build/sessions/20261122-203932) neither game acted on a request in 15 s of a running world.
static void travel_file(Cpu *c, uint64_t me, int64_t now) {
    static const char *path;
    static int read;
    static unsigned seen, tick;
    static int64_t ran_from = -1;
    static uint64_t said_ns;
    if (!read) path = cfg_get("TOTK_COOP_TRAVEL_FILE"), read = 1;
    if (!path || !*path) return;
    int coop_sess_loading(void), coop_sess_paused(void);   // coop_sess.c
    int stood = coop_sess_loading() || coop_sess_paused();
    if (stood || ran_from < 0 || now < ran_from) ran_from = now;   // (the world's time since it last stood)
    if (++tick % 15) return;
    FILE *f = fopen(path, "r");
    if (!f) return;
    unsigned seq = 0;
    char label[64] = "";
    _Alignas(16) float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    int got = fscanf(f, "%u %63s %f,%f,%f", &seq, label, &m[3], &m[7], &m[11]);
    fclose(f);
    if (got != 5 || seq <= seen) return;
    int held = travel_hold.on && !travel_hold.held;
    if (stood || now - ran_from < 500000 || held) {   // (waits: said every 5 s)
        uint64_t ns = plat_now_ns();
        if (ns - said_ns > 5000000000ull) {
            said_ns = ns;
            rt_log("coop: travel file: request %u: %s waits: %s", seq, label, stood ? "this game is in a load or a menu" : held ? "an earlier put is still being held" : "its world has run under half a second");
        }
        return;
    }
    seen = seq;
    if (!isfinite(m[3]) || !isfinite(m[7]) || !isfinite(m[11])) { rt_log("coop: travel file: request %u: %s: no place read: not put", seq, label); return; }
    static char what[96];
    snprintf(what, sizeof what, "travel file %u (%s)", seq, label);
    travel_put(c, me, m, now, what);
    rt_log("coop: travel file: request %u: %s: this Link put at %.1f %.1f %.1f (world %.2f s)", seq, label, m[3], m[7], m[11], now / 1e6);
}

void coop_notices_tick(Cpu *c, uint64_t me) {
    // (with the notices off too: the map this Link is in is read here, and shrines and temples are kept apart by it)
    static int started;   // the places load on a thread of their own (about 2 MB read and unpacked), not in a game tick
    if (!started) started = 1, plat_thread_spawn(places_thread, NULL, "coop-places", 0);
    int64_t now = frame_step_world_us();
    travel_test(c, me, now);
    travel_file(c, me, now);
    strike_test(c, me, now);
    aim_test(me, now);
    if (out.left && now >= out.next_us && coop_net_id()) {
        out.left--, out.next_us = now + 400000;
        coop_net_hit_send(&out.p, sizeof out.p);
    }
    static float last_p[3], from_p[3], before_p[3];   // before_p: this Link's place the last tick no shrine was loaded
    static int have, waited, in = -1, cand = -1;      // in: a shrine's inside loaded (counted), -1 not known yet
    uint32_t coop_sess_saves_loaded(void);   // coop_sess.c
    static uint32_t saves;
    static int64_t settle_us = -1, dead_us = -1, cand_us, jump_us, left_us = -1;   // left_us: when it left a shrine
    static char before_load[sizeof out.p.label];   // (inside, as a save was loaded)
    static char inside[sizeof out.p.label];   // the shrine this Link is in or just left, "*" one not known, "" none
    static uint16_t shrine_m, temple_m, temple_cand;   // (the shrine's map number, the temple stage's, and a new one standing)
    static int64_t temple_us = -1, temple_cand_us, temple_ok_us;
    static char banc[96];
    if (saves != coop_sess_saves_loaded()) {   // a save loaded: no jump of it is a travel, and the map too, until the game answers again (a save loaded in the world from a shrine's
        // sent the old shrine for the seconds until then; the lead's review of 4314878ce. Until 2026-11-30 asked of the world's clock
        // going back, which it never does, so this never ran: frame_rate.c)
        saves = coop_sess_saves_loaded();
        snprintf(before_load, sizeof before_load, "%s", inside);
        have = 0, settle_us = -1, dead_us = -1, in = -1, cand = -1, inside[0] = 0, left_us = -1;
        shrine_m = temple_m = temple_cand = 0, temple_us = -1, temple_ok_us = 0, banc[0] = 0;
        if (atomic_exchange(&my_map, 0)) atomic_fetch_add(&n_map_changes, 1), rt_log("coop: map: a save loaded: the world until the game says where this Link is");
    }
    float p[3];
    if (!coop_rd(me + COOP_ACTOR_POS, p, 12)) return;
    if (coop_life_of(me) == 0) dead_us = now;
    // In a temple's own stage or not, by the stage's name, once a second; a new answer counts once it has stood
    // IN_SHRINE_STAND_US, as a shrine's does. Each new name is logged, so a play's log says what the game calls its stages.
    // Not while this game loads or tears a scene down (coop_sess_loading, the heartbeat's own test): the getter walks
    // the scene chain. A name not read for TEMPLE_LOST_US leaves a temple's stage: the shrine's or the world's answer
    // again (counted), not the last temple kept for as long as nothing reads.
    int coop_sess_loading(void);
    if (!coop_sess_loading() && (temple_us < 0 || now - temple_us >= 1000000)) {
        temple_us = now;
        char nm[96];
        int named = banc_name(c, nm, sizeof nm);
        if (named) temple_ok_us = now;
        else if (temple_m && now - temple_ok_us >= TEMPLE_LOST_US) {
            uint32_t n = atomic_fetch_add(&n_temple_lost, 1) + 1;
            temple_m = temple_cand = 0;
            uint16_t was_m = atomic_exchange(&my_map, shrine_m);
            if (was_m != shrine_m) atomic_fetch_add(&n_map_changes, 1);
            rt_log("coop: map: the stage's name not read for 2 s: this Link taken as in %s again (map %u; %u such)", shrine_m ? "its shrine" : "the world", (unsigned)shrine_m, n);
        }
        if (named) {
            if (strcmp(nm, banc)) rt_log("coop: map: the stage loaded is %s (was %s)", nm, banc[0] ? banc : "none read"), snprintf(banc, sizeof banc, "%s", nm);
            uint16_t t = temple_map(nm);
            if (t != temple_cand) temple_cand = t, temple_cand_us = now;
            if (temple_cand != temple_m && now - temple_cand_us >= IN_SHRINE_STAND_US) {
                temple_m = temple_cand;
                if (temple_m) atomic_fetch_add(&n_temple_in, 1);
                uint16_t m = temple_m ? temple_m : shrine_m, was_m = atomic_exchange(&my_map, m);
                if (was_m != m) {
                    atomic_fetch_add(&n_map_changes, 1);
                    rt_log("coop: map: this Link is now in %s (map %u; %u changes, %u temple stages entered): the others count it absent while in another map than theirs",
                           temple_m ? banc : shrine_m ? (inside[0] ? inside : "a shrine") : "the world", (unsigned)m, atomic_load(&n_map_changes), atomic_load(&n_temple_in));
                }
            }
        }
    }
    // In a shrine or not, as the game says (in_small_dungeon).
    int d = in_small_dungeon(c);
    if (d >= 0 && d != cand) cand = d, cand_us = now;
    if (d == 0) memcpy(before_p, p, 12);
    if (cand >= 0 && cand != in && now - cand_us >= IN_SHRINE_STAND_US) {
        int was = in;
        in = cand;
        if (was < 0) {   // the first answer since the save loaded: where this Link is, not a change
            // (in one, with its own name not read: the one it was in before the load, as it was told until 2026-11-30, when no load was seen)
            snprintf(inside, sizeof inside, "%s", !in ? "" : !shrine_own() && before_load[0] ? before_load : "*");
            before_load[0] = 0;
            // (main+0x4cb1a0 says 0 off the scene's own thread while this bit is set: the first thing to look at if
            // a shrine entry is never seen)
            uint8_t flags = 0;
            uint64_t module = coop_rd_ptr(MOD_MAIN_BASE + COOP_SCENE_SLOT);
            if (module) coop_rd(module + 0x468, &flags, 1);
            rt_log("coop: notices: this Link is %s a shrine ([main+0x3add238]+0x468 bit 5: %d)", in ? "in" : "not in", flags >> 5 & 1);
        } else if (in) {
            // the shrine it stood at before the elevator: before the jump in, if that jump is still settling
            places_up();
            const float *q = settle_us >= 0 ? from_p : before_p;
            const Place *s = nearest_shrine(q, SHRINE_ENTRY_M);
            rt_log("coop: notices: this Link entered a shrine (the game has one loaded) at %.1f %.1f %.1f from %.1f %.1f %.1f: %s",
                   p[0], p[1], p[2], q[0], q[1], q[2], s ? s->label : "no shrine near, not told");
            snprintf(inside, sizeof inside, "%s", s ? s->label : "*");
            settle_us = -1;   // the jump in, if any, is this entry and not a travel
            if (s) travel_send(now, p, s->label, 2);
        } else {
            left_us = now;
            rt_log("coop: notices: this Link left the shrine %s (the game has none loaded)", inside[0] ? inside : "?");
        }
        {   // (the map this Link is in, for the others: coop_map_here; a temple's stage first, below)
            unsigned num = 0;
            uint16_t own = in ? shrine_own() : 0, m = !in ? 0 : own ? own : sscanf(inside, "Dungeon%3u", &num) == 1 && num < 0xfffe ? (uint16_t)(num + 1) : 0xffff;
            shrine_m = m;
            if (temple_m) m = temple_m;
            uint16_t was_m = atomic_exchange(&my_map, m);
            if (was_m != m) {
                atomic_fetch_add(&n_map_changes, 1);
                rt_log("coop: map: this Link is now in %s (map %u; %u changes): the others count it absent while in another map than theirs",
                       !m ? "the world" : m == 0xffff ? "a shrine not known (taken as one with another player's not known)" : inside, (unsigned)m, atomic_load(&n_map_changes));
            }
        }
    }
    if (settle_us >= 0) {
        if (now < settle_us) return;
        settle_us = -1;
        memcpy(last_p, p, 12);
        places_up();
        const Place *at = nearest(p, 1, TRAVEL_POINT_M), *nr = at ? NULL : nearest(p, 0, TRAVEL_NEAR_M);
        const Place *shrine_by = at ? NULL : nearest_shrine(from_p, SHRINE_ENTRY_M);
        // perhaps an elevator ride down whose shrine does not count yet, or a travel out whose "none loaded" does not
        if (((in != 1 && (shrine_by || cand == 1)) || (in == 1 && cand == 0)) && !waited) {
            waited = 1, settle_us = now + SHRINE_WAIT_US;
            return;
        }
        waited = 0;
        // out of the shrine it was in: the elevator up lands at that shrine's own travel point, the jump and the game's
        // "none loaded" a few seconds apart at most (either may come first)
        int64_t apart = left_us >= 0 ? jump_us - left_us : INT64_MAX;
        int left_now = apart > -SHRINE_WAIT_US && apart < SHRINE_WAIT_US;
        int back_out = in != 1 && at && inside[0] && left_now && (!strcmp(inside, "*") ? is_shrine(at) : !strcmp(at->label, inside));
        rt_log("coop: notices: this Link moved %.0f m in a tick to %.1f %.1f %.1f (in a shrine: %d): %s %s", sqrtf(dist2(p, from_p)),
               p[0], p[1], p[2], in, in == 1 ? "inside the shrine" : back_out ? "out of the shrine" : at ? "travel point" : nr ? "near" : "no place",
               in == 1 ? inside : at ? at->label : nr ? nr->label : "");
        if (in != 1) inside[0] = 0, left_us = -1;
        if (in == 1 || back_out || (!at && !nr)) return;
        travel_send(now, p, at ? at->label : nr->label, at ? 0 : 1);
        return;
    }
    if (have && dist2(p, last_p) > TRAVEL_JUMP_M * TRAVEL_JUMP_M) {
        // a respawn after a death is not a travel: life read 0 in the 20 s before the jump
        if (dead_us >= 0 && now - dead_us < 20000000) rt_log("coop: notices: this Link moved %.0f m after its death: not a travel", sqrtf(dist2(p, last_p)));
        else settle_us = now + TRAVEL_SETTLE_US, jump_us = now, waited = 0, memcpy(from_p, last_p, 12);
    }
    memcpy(last_p, p, 12), have = 1;
}

// ---- fast travel: another player's (game thread, coop_world.c peer_tick)
void coop_notice_travel_take(const CoopTravelPacket *p, int len, int from) {
    if (len != (int)sizeof *p || p->kind != COOP_TRAVEL_KIND || from < 1 || from > COOP_MAX_PLAYERS || !coop_notices_on()) return;
    // The second and third copies come within a second of the first. Only then is the same seq a copy: a player who
    // left and came back (or a new one with that id) counts from 1 again.
    static uint32_t told[COOP_MAX_PLAYERS + 1];
    static uint64_t told_ns[COOP_MAX_PLAYERS + 1];
    uint64_t now = plat_now_ns();
    if (p->seq == told[from] && now - told_ns[from] < 5000000000ull) return;
    told[from] = p->seq, told_ns[from] = now;
    char label[sizeof p->label + 1];
    memcpy(label, p->label, sizeof p->label), label[sizeof p->label] = 0;
    places_up();
    const char *where = label[0] ? place_name(label) : NULL;
    int ids[COOP_MAX_PLAYERS];
    char names[COOP_MAX_PLAYERS][17], buf[24];
    const char *who = NULL;
    int n = coop_net_players(ids, names, COOP_MAX_PLAYERS);
    for (int k = 0; k < n; k++)
        if (ids[k] == from) who = names[k];
    who = name_or(who, from, buf, sizeof buf);
    if (!where) notice(from, menu_text(UI_MENU_COOP_NOTICE_TRAVELLED_SOMEWHERE), who);
    else notice(from, menu_text(p->near == 2 ? UI_MENU_COOP_NOTICE_ENTERED : p->near ? UI_MENU_COOP_NOTICE_NEAR
                                                                          : UI_MENU_COOP_NOTICE_TRAVELLED), who, where);
}
