// The record of what the GPU's commands wrote and read (runtime/nvn/vulkan/barrier_rules.h) against a plain list of every
// use since the start: never a barrier too few, and none too many as long as no two images share an entry.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "nvn/vulkan/barrier_rules.h"

enum { NIMG = 6, THINGS = NIMG + 1, MAXU = 4096 };  // (the last thing: the buffers)
typedef struct { int thing; bool write; int stretch; bool covered; } Use;
static Use used[MAXU];
static int nused, stretch, barriers, kept, dropped;
static Bar b;
static uint32_t seed;
static uint32_t rnd(uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; }

static BarItem *item(int t) { return t == NIMG ? &b.buf : bar_image(&b, 0x10000ull + (uint64_t)t * 0x40); }
// the truth: does a use of t (-1: of everything) meet an uncovered one of an earlier stretch?
static bool truth(int t, bool write) {
    for (int i = 0; i < nused; i++) {
        const Use *u = &used[i];
        if (u->covered || u->stretch == stretch) continue;
        if (t >= 0 && u->thing >= 0 && u->thing != t) continue;
        if (write || u->write) return true;
    }
    return false;
}
static void add(int t, bool write) { assert(nused < MAXU); used[nused++] = (Use){t, write, stretch, false}; }
static void cover(int n) { for (int i = 0; i < n; i++) used[i].covered = true; barriers++; }

// one command outside a pass: its barrier is recorded right before it
static void command(const int *t, const bool *w, int n) {
    bool need = false, want = false;
    for (int i = 0; i < n; i++) {
        need |= w[i] ? bar_write_needs(&b, item(t[i])) : bar_read_needs(&b, item(t[i]));
        want |= truth(t[i], w[i]);
    }
    assert(need == want);
    if (need) bar_recorded(&b), cover(nused);
    for (int i = 0; i < n; i++) w[i] ? bar_did_write(&b, item(t[i])) : bar_did_read(&b, item(t[i])), add(t[i], w[i]);
}
static void unknown(void) {
    // (it may write everything: anything earlier that isn't covered)
    bool want = false;
    for (int i = 0; i < nused; i++) want |= !used[i].covered && used[i].stretch != stretch;
    assert(!want || bar_open(&b));
    if (bar_open(&b)) bar_recorded(&b), cover(nused);
    bar_did_write(&b, &b.any), bar_did_read(&b, &b.any), add(-1, true);
}
// a pass: the barrier before it is kept or dropped once its draws are known
static void pass(void) {
    int tgt = (int)rnd(NIMG), before = nused;
    bool held = false, need = bar_write_needs(&b, item(tgt)) || bar_read_needs(&b, &b.buf);
    assert(need == (truth(tgt, true) || truth(NIMG, false)));
    if (need) bar_recorded(&b), cover(nused);
    else held = bar_open(&b);
    bar_did_write(&b, item(tgt)), add(tgt, true);
    bar_did_read(&b, &b.buf), add(NIMG, false);
    for (int d = (int)rnd(4); d > 0; d--) {
        int t = (int)rnd(NIMG);
        if (held) {
            bool n = bar_read_needs(&b, item(t));
            assert(n == truth(t, false));
            // (it lies before the pass: covers what came before the pass, and by the record only the stretches before)
            if (n) {
                bar_recorded_before(&b), held = false, kept++;
                for (int i = 0; i < before; i++) if (used[i].stretch != stretch) used[i].covered = true;
                barriers++;
            }
        } else assert(!truth(t, false));  // (nothing uncovered is left to meet)
        bar_did_read(&b, item(t)), add(t, false);
    }
    if (held) dropped++;
}

int main(void) {
    int asked = 0;
    for (int run = 0; run < 20000; run++) {
        seed = (uint32_t)run * 7919u + 1;
        bar_reset(&b);
        nused = stretch = 0;
        for (int i = 0; i < NIMG; i++) for (int j = 0; j < i; j++) assert(item(i) != item(j));
        // (before the first barrier everything counts as used)
        assert(bar_read_needs(&b, item(0)) && bar_open(&b));
        bar_recorded(&b);
        for (int k = 0; k < 60; k++) {
            uint32_t what = rnd(10);
            if (what < 4) {
                bool any = nused && used[nused - 1].stretch == stretch, open = false;
                if (any) stretch++;
                for (int i = 0; i < nused; i++) open |= !used[i].covered;
                assert(bar_ask(&b) == open), asked++;
            } else if (what < 7) pass();
            else if (what < 9) command((int[]){(int)rnd(THINGS), (int)rnd(THINGS)}, (bool[]){false, true}, 2);
            else unknown();
        }
    }
    // the numbers start again: everything counts as used once more
    bar_reset(&b), bar_recorded(&b);
    b.at = b.covered = BAR_LAST - 1;
    bar_did_write(&b, item(1));
    assert(bar_ask(&b) && b.at == 1 && bar_read_needs(&b, item(2)) && bar_write_needs(&b, &b.buf));
    bar_recorded(&b);
    assert(!bar_open(&b) && !bar_read_needs(&b, item(1)));
    // two images on one entry: one's write counts for the other
    uint64_t twin = 1;
    while (bar_image(&b, twin) != item(3)) twin++;
    bar_did_write(&b, item(3)), bar_ask(&b);
    assert(bar_read_needs(&b, bar_image(&b, twin)));
    printf("barrier rules: %d places asked, %d barriers, %d kept and %d dropped after the pass's draws: all as the full list says\n",
           asked, barriers, kept, dropped);
    return 0;
}
