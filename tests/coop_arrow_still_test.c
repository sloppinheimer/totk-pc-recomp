// A host test of runtime/coop_objects.c arrow_report_moved (tests/coop_units_check.py), taken out of it by name: an arrow's
// copy is taken to stand still only by its owner's reports, so a pause in the reports of a flying arrow does not stop its
// trail, a report at the same place a second on does, and slow reports tick by tick stop it as before; a report farther
// than a tick of flight but late counts to neither.
#include <stdio.h>
#ifndef OLD
#include SRC
#else
#define ARROW_FLY_M 0.3f
#define ARROW_STILL 6
static int arrow_report_moved(float d2, int dt, int *still) { (void)dt; int m = d2 > ARROW_FLY_M * ARROW_FLY_M; *still = m ? 0 : *still + 1; return m; }
#endif
static int bad;
static void want(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
// (reports of an arrow: n of them, dt ticks apart, each step metres on from the one before; 1 when it was taken to stand)
static int stood(int *still, int n, int dt, float step) {
    for (int i = 0; i < n; i++) arrow_report_moved(step * step, dt, still);
    return *still >= ARROW_STILL;
}
int main(void) {
    int still = 0;
    want(!stood(&still, 10, 1, 1.5f), "flying, a report each tick 1.5 m on: not still");
    want(!stood(&still, 1, 10, 15.0f), "ten ticks with no report, then one 15 m on: still flying");
    want(!stood(&still, 1, 40, 60.0f), "a pause of 40 ticks, then one 60 m on: still flying");
    want(stood(&still, 1, 30, 0.0f), "stuck: the next report, a second on, at the same place: stands");
    still = 0;
    want(!stood(&still, 5, 1, 0.05f) && stood(&still, 1, 1, 0.05f), "sliding 5 cm a tick, a report each: stands at the sixth, as before");
    still = 0;
    want(!stood(&still, 1, 10, 1.5f) && still == 0, "a report of one tick's flight, 1.5 m, held up ten ticks here: not counted still");
    want(!stood(&still, 1, 30, 5.0f) && still == 0, "5 m in a second (slower than a flight, farther than a tick of one): not counted either way");
    want(stood(&still, 1, 30, 0.1f) && still == 30, "then 10 cm in the next second: still, its 30 ticks counted");
    want(arrow_report_moved(4.0f, 1, &still) && still == 0, "stopped, then a report 2 m on in one tick: flies again, the count cleared");
    want(arrow_report_moved(1.0f, 0, &still), "two reports in one tick (taken as one tick apart): 1 m flew");
    printf(bad ? "FAIL\n" : "pass\n");
    return bad;
}
