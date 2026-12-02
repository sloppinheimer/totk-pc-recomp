// A host test of runtime/coop_enemy.c moon_ask and en_moon_local (tests/coop_units_check.py): a game told of another's blood moon
// puts its own on, once, and its own start then states nothing; one whose own has just begun does not begin it again.
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define SEC 1000000000ull
#define MOD_MAIN_BASE 0x7000000000ull
#define ENM_MOON 83
typedef struct { uint32_t life_no, count; } MSyncEnd;
typedef int PlatMutex;
static PlatMutex en_lock;
static _Atomic int en_active = 1;
static uint32_t life_no = 1;
static uint64_t now_ns = 1000 * SEC, moon_ns;
static int sent;
static uint8_t world[0x100], day[0x100], clock_[0x100];
static uint64_t ptr;
static uint64_t en_now(void) { return now_ns; }
uint64_t coop_rd_ptr(uint64_t a) {
    uint64_t v = 0;
    if (a == MOD_MAIN_BASE + 0x395dc20) return (uint64_t)(uintptr_t)&ptr;
    if (a > 0x10000) memcpy(&v, (void *)(uintptr_t)a, 8);
    return v;
}
int coop_rd(uint64_t a, void *o, int n) { memcpy(o, (void *)(uintptr_t)a, (size_t)n); return 1; }
static void coop_lock_wait(PlatMutex *m) { (void)m; }
static void plat_mutex_unlock(PlatMutex *m) { (void)m; }
static void moon_apply(uint32_t no, const char *why) { (void)why; life_no = no, moon_ns = en_now(); }
static void en_send_all(int t, const void *d, int n) { (void)t, (void)d, (void)n; sent++; }
void rt_log(const char *f, ...) { (void)f; }
static uint64_t moon_own_ns, moon_ask_ns, moon_want_ns;
#ifdef OLD
static void moon_watch(void) {}
#endif
static int moon_asked;
#ifdef OLD
static int moon_ask(uint64_t now) { (void)now; return 0; }
#endif
#include SRC
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static uint32_t bits(void) { uint32_t f; memcpy(&f, day + 8, 4); return f; }
int main(void) {
    uint64_t d = (uint64_t)(uintptr_t)day, c = (uint64_t)(uintptr_t)clock_;
    ptr = (uint64_t)(uintptr_t)world;
    memcpy(world + 0x98, &d, 8), memcpy(world + 0xd0, &c, 8), memcpy(clock_ + 0x10, &d, 8);
    moon_apply(2, ""), moon_ask(en_now());
    want(!bits(), "told of another's moon: nothing is written from the message pass");
    moon_watch();
    want(bits() == (1u << 9 | 1u << 11) && moon_asked, "... its own is put on at phase 0");
    now_ns += 900 * SEC;
    en_moon_local();
    want(!sent && life_no == 2, "it begins a quarter of an hour later (a shrine): nothing new is stated");
    memset(day + 8, 0, 4), now_ns += 100 * SEC;
    want(!moon_ask(en_now()) && !bits(), "told of one just after its own began: not once more");
    now_ns += 8000 * SEC;
    en_moon_local();
    want(sent == 1 && life_no == 3, "its own next one is stated");
    now_ns += 8000 * SEC;
    uint64_t z = 1;
    memcpy(clock_ + 0x10, &z, 8);
    want(!moon_ask(en_now()) && !bits(), "a days' record that is not the clock's: nothing written");
    memcpy(clock_ + 0x10, &d, 8);
    now_ns += 8000 * SEC;
    want(moon_ask(en_now()), "hours later another is told of: put on");
    moon_watch();
    moon_watch();
    en_moon_local();
    want(sent == 1, "it starts: nothing stated");
    memset(day + 8, 0, 4), now_ns += 1000 * SEC;
    want(!moon_ask(en_now()) && !bits(), "another within the hour (a game short of memory): not put on");
    now_ns += 8000 * SEC;
    want(moon_ask(en_now()), "a third, hours later");
    moon_watch();
    memset(day + 8, 0, 4);   // (a save loaded)
    moon_watch();
    now_ns += 8000 * SEC;
    en_moon_local();
    want(sent == 2, "a save loaded took it back: this game's next moon is stated");
    uint32_t w60 = 1u << 20;
    now_ns += 8000 * SEC, memset(day + 8, 0, 4), memcpy(world + 0x60, &w60, 4);
    want(!moon_ask(en_now()) && (moon_watch(), !bits()), "told of another while its own plays (start to done): not put on");
    w60 = 0, memcpy(world + 0x60, &w60, 4);
    uint32_t b13 = 1u << 13;
    now_ns += 8000 * SEC, memcpy(day + 8, &b13, 4);
    want(!moon_ask(en_now()) && (moon_watch(), bits() == b13), "the game keeps its own from coming: not put on");
    uint32_t b9 = 1u << 9 | 1u << 11;
    now_ns += 8000 * SEC, memcpy(day + 8, &b9, 4);
    want(moon_ask(en_now()) && moon_asked && !moon_want_ns, "its own is coming already: that is the one, nothing written");
    now_ns += 600 * SEC, en_moon_local();
    want(sent == 2, "... and its start states nothing");
    now_ns += 8000 * SEC, memset(day + 8, 0, 4);
    want(moon_ask(en_now()), "another, hours later");
    memcpy(day + 8, &b13, 4), moon_watch();
    want(!moon_want_ns && !moon_asked && bits() == b13, "the game keeps it from coming before phase 0 ran: given up");
    now_ns += 8000 * SEC, memset(day + 8, 0, 4), ptr = 0;
    want(moon_ask(en_now()) == 0, "no days' record: not asked");
    ptr = (uint64_t)(uintptr_t)world;
    want(moon_ask(en_now()), "and asked once it reads");
    ptr = 0, moon_watch(), now_ns += 11 * SEC, moon_watch(), ptr = (uint64_t)(uintptr_t)world, moon_watch();
    want(!moon_want_ns && !bits(), "phase 0 found no record for 10 s: given up, nothing written later");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
