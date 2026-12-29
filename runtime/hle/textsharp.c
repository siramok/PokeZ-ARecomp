// Sharp text above 1080p: the letters drawn at the window's resolution instead of the game's (prototype).
//
// Pokémon Z-A draws its text from two glyph caches (nn::font::TextureCache, compiled into the game), each a linear
// 2048x2048 R8 texture the CPU writes into: TextureCache::RegisterGlyph sets the size (24 to 116 px, for a 1920x1080
// screen), gets the glyph's coverage bitmap from nn::fontll::ScalableFontEngine (in the SDK module: its calls reach us
// by name) and copies it into a cell. At 4K every letter is that bitmap, stretched 2x.
// Here each glyph is rendered a second time at k times the size (AcquireGlyphmap, before the game's own request, so the
// engine is left as the game expects it) into an atlas of our own, k times the cache's, at the same cell; the renderer
// (runtime/nvn/vulkan/textures.c text_upload) gives the cache's texture an image of that size and copies the changed
// cells. The game's memory, metrics, cells and texture coordinates stay as they are: only the picture has more texels.
//   - The cell is known when the game gives the bitmap back (ReleasesGlyph): RegisterGlyph has linked the glyph's node
//     into its page by then. The cache itself is found through RegisterGlyph's stack frame: five pointers into it, at
//     fixed distances from each other (cache_of). Another caller or another game build: no match, nothing changes.
//   - Outlined fonts: two bitmaps, the letter with its outline and the outline alone, stored as first - second / 2. The
//     outline's width is in pixels whatever the letter's size: k times as wide in ours.
//   - A glyph the engine can't give at that size (its memory is the game's): the game's own bitmap, enlarged.
// LARECOMP_SHARP_TEXT=1: k from the window (1440p and 4K: 2; 1080p and less, a Steam Deck: 1, nothing happens),
// 2 to 4: that k. Not set / 0: off. LARECOMP_LOG_SHARP_TEXT=1: each glyph, and how well it fits the game's.
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../hle.h"

uint64_t loader_find_symbol(const char *name);
void guest_call(Cpu *c, uint64_t addr);  // (the SDK's own functions, called from the wrappers)
int renderer_text_scale(void);           // (textures.c: k for this window)
uint64_t SDL_GetTicksNS(void);

#define SFE "_ZN2nn6fontll18ScalableFontEngine"
#define CALL(sym)                                    \
    do {                                             \
        static uint64_t a_;                          \
        uint64_t lr_ = c->x[30];                     \
        if (!a_) a_ = loader_find_symbol(sym);       \
        if (!a_) FATAL("textsharp: no %s\n", sym);   \
        guest_call(c, a_);                           \
        c->x[30] = lr_;                              \
    } while (0)
#define U64(a) (*(volatile uint64_t *)(uintptr_t)(a))
#define U32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define U16(a) (*(volatile uint16_t *)(uintptr_t)(a))
#define U8(a) (*(volatile uint8_t *)(uintptr_t)(a))

// nn::font::TextureCache as on 2.0.2 (f_700261f990 RegisterGlyph)
enum { TC_ENGINE = 8, TC_W = 0x28, TC_H = 0x2c, TC_PAGES = 0x80, PAGE_SIZE_ = 0x18, PAGE_CLASS = 0x14, TC_NPAGES = 0x1880, TC_FACE = 0x1ba8,
       TC_OUTLINE = 0x1c00, TC_MEM = 0x1e98, TC_MEM_OFF = 0x1ea0 };  // (TC_OUTLINE: a u8 per font, its outline's width in pixels)
// a glyph's node (its page's list goes through +0x10)
enum { N_LINK = 0x10, N_CODE = 0x30, N_FACE = 0x34, N_SIZE = 0x36, N_X = 0x40, N_Y = 0x42, N_W = 0x44, N_H = 0x46 };

typedef struct { int x, y, w, h; uint8_t *px; } Bitmap;  // x: first column, y: first row (0: the one on the baseline, up)
typedef struct { uint64_t lo; uint32_t code; Bitmap hi; } Want;  // the game's bitmap (guest), ours
typedef struct {
    uint64_t cache, mem[2];  // (mem: the texture's memory - the memory pool's; or a buffer's, another build)
    int w, h, k;
    uint8_t *px;          // k*w x k*h, rows as in the game's memory (the last one is the cache's first)
    Want want[2];         // the glyph being made: the letter, its outline
    int nd;               // changed parts not taken by the renderer yet (more than fit: all of it)
    int d[256][4];
} Atlas;
static Atlas g_at[4];
static _Atomic int g_nat;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;  // px, nd, d
static _Thread_local struct { uint64_t engine; uint32_t m[4]; } t_scale;
static uint64_t st_ns, st_n, st_fail;

static int verbose(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("LARECOMP_LOG_SHARP_TEXT"); v = e && atoi(e); }
    return v;
}

// The cache whose RegisterGlyph called (c->sp: its frame), 0 = somebody else
static uint64_t cache_of(Cpu *c) {
    uint64_t sp = c->sp, a = U64(sp + 8) - 0x1c50;
    if (U64(sp + 0x10) != a + 0x60 || U64(sp + 0x18) != a + 0x94 || U64(sp + 0x20) != a + 0x50 || U64(sp + 0x28) != a + 0x70) return 0;
    return U64(a + TC_ENGINE) == c->x[0] ? a : 0;
}

static Atlas *atlas_of(uint64_t cache) {
    for (int i = 0; i < g_nat; i++) if (g_at[i].cache == cache) return &g_at[i];
    int k = renderer_text_scale(), w = (int)U32(cache + TC_W), h = (int)U32(cache + TC_H);
    if (k < 2 || g_nat == 4 || w < 256 || h < 256 || w * k > 8192 || h * k > 8192) return NULL;
    uint8_t *px = calloc((size_t)w * k, (size_t)h * k);
    if (!px) return NULL;
    Atlas *a = &g_at[g_nat];
    uint64_t obj = U64(U64(cache + TC_MEM)), off = U64(cache + TC_MEM_OFF);  // (an NVNmemoryPool: our NvnPool, storage first)
    *a = (Atlas){.cache = cache, .mem = {U64(U64(obj)) + off, U64(obj) + off}, .w = w, .h = h, .k = k, .px = px};
    g_nat++;
    LOG("[text] glyph cache %llx (%dx%d): letters at %dx\n", (unsigned long long)cache, w, h, k);
    return a;
}

static Bitmap bitmap_of(uint64_t g) {  // (the engine's FS_GLYPHMAP: 8 bits per pixel, rows from the top)
    return (Bitmap){(int16_t)U16(g + 0xc), (int16_t)U16(g + 0xe), (int16_t)U16(g + 0x1c), (int16_t)U16(g + 0x1e), (uint8_t *)(uintptr_t)(g + 0x28)};
}

HLE_FUNC(SFE "8SetScaleEiiii", textsharp_scale) {
    t_scale.engine = c->x[0];
    for (int i = 0; i < 4; i++) t_scale.m[i] = (uint32_t)c->x[1 + i];
    CALL(SFE "8SetScaleEiiii");
}

HLE_FUNC(SFE "15AcquireGlyphmapEjt", textsharp_acquire) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("LARECOMP_SHARP_TEXT"); on = e && atoi(e) > 0; }
    uint64_t cache = on && (uint16_t)c->x[2] == 8 && t_scale.engine == c->x[0] ? cache_of(c) : 0;
    Atlas *a = cache ? atlas_of(cache) : NULL;
    if (!a) { CALL(SFE "15AcquireGlyphmapEjt"); return; }
    uint64_t engine = c->x[0], code = c->x[1], flags = c->x[2], t0 = SDL_GetTicksNS();
    Want *w = &a->want[a->want[0].lo != 0];
    free(w->hi.px);
    memset(w, 0, sizeof *w);
    for (int i = 0; i < 4; i++) c->x[1 + i] = t_scale.m[i] * (uint32_t)a->k;
    CALL(SFE "8SetScaleEiiii");
    uint32_t ow = U8(U64(cache + TC_OUTLINE) + U32(cache + TC_FACE));
    if (ow) {
        c->x[0] = engine, c->x[1] = ow * (uint32_t)a->k;
        CALL(SFE "15SetOutlineWidthEt");
    }
    c->x[0] = engine, c->x[1] = code, c->x[2] = flags;
    CALL(SFE "15AcquireGlyphmapEjt");
    uint64_t hg = c->x[0];
    if (hg) {
        w->hi = bitmap_of(hg);
        size_t n = w->hi.w > 0 && w->hi.h > 0 ? (size_t)w->hi.w * (size_t)w->hi.h : 0;
        uint8_t *px = malloc(n + 1);
        if (px) memcpy(px, w->hi.px, n);
        w->hi.px = px;
        c->x[0] = engine, c->x[1] = hg;
        CALL(SFE "13ReleasesGlyphEPv");
    } else st_fail++;
    if (ow) {
        c->x[0] = engine, c->x[1] = ow;
        CALL(SFE "15SetOutlineWidthEt");
    }
    c->x[0] = engine;
    for (int i = 0; i < 4; i++) c->x[1 + i] = t_scale.m[i];
    CALL(SFE "8SetScaleEiiii");
    st_ns += SDL_GetTicksNS() - t0;
    c->x[0] = engine, c->x[1] = code, c->x[2] = flags;
    CALL(SFE "15AcquireGlyphmapEjt");  // (the game's own, as ever)
    w->lo = c->x[0], w->code = (uint32_t)code;
}

// The glyph's node in the cache's pages (the newest of a page first); 0: it got no cell (the cache is full)
static uint64_t node_of(const Atlas *a, uint32_t code, uint32_t face, uint32_t size, uint32_t *cell_h) {
    uint32_t np = U32(a->cache + TC_NPAGES);
    for (uint32_t p = 0; p < np && p < 256; p++) {
        uint64_t head = a->cache + TC_PAGES + (uint64_t)p * PAGE_SIZE_;
        uint64_t q = U64(head);
        for (int i = 0; q != head && i < 4096; i++, q = U64(q)) {
            uint64_t n = q - N_LINK;
            if (U32(n + N_CODE) != code || U16(n + N_FACE) != face || U16(n + N_SIZE) != size) continue;
            *cell_h = 1u << U8(head + PAGE_CLASS);  // (the game's default class sizes: 16 to 1024)
            return n;
        }
    }
    return 0;
}

static int at(const Bitmap *b, int x, int y) { return b->px && x >= 0 && y >= 0 && x < b->w && y < b->h ? b->px[y * b->w + x] : 0; }

// How far the enlarged glyph is from the game's, moved by (dx, dy) of its pixels (LARECOMP_LOG_SHARP_TEXT)
static int misfit(const Bitmap *lo, const Bitmap *hi, int k, int dx, int dy) {
    long sum = 0;
    for (int y = 0; y < lo->h; y++)
        for (int x = 0; x < lo->w; x++) {
            int s = 0;
            for (int j = 0; j < k * k; j++) s += at(hi, k * (lo->x + x) + j % k - hi->x + dx, hi->y + 1 - k * (lo->y + 1) + k * y + j / k + dy);
            sum += abs(s / (k * k) - at(lo, x, y));
        }
    return lo->w * lo->h ? (int)(sum * 100 / (lo->w * lo->h)) : 0;
}

static void place(Atlas *a, uint32_t code, uint64_t n, int cell_h) {
    const int k = a->k, W = a->w * k, H = a->h * k;
    Bitmap lo = bitmap_of(a->want[0].lo), lo2 = a->want[1].lo ? bitmap_of(a->want[1].lo) : (Bitmap){0};
    const Bitmap *hi = &a->want[0].hi, *hi2 = &a->want[1].hi;
    int nx = U16(n + N_X), ny = U16(n + N_Y), top = (int)U16(n + N_H) - lo.h;  // (top: rows above the bitmap in the cell)
    int cx = nx * k, cy = ny * k, cw = (lo.w + 2) * k, ch = cell_h * k;
    if (cx + cw > W) cw = W - cx;
    if (cy + ch > H) ch = H - cy;
    if (cw <= 0 || ch <= 0) return;
    // (the letter's origin and its baseline, in our pixels)
    int ox = (nx + 1 - lo.x) * k, oy = (ny + top + lo.y + 1) * k;
    if (verbose() && hi->px) {
        LOG("[text] %x %dx%d at %d,%d -> %dx%d at %d,%d%s:", code, lo.w, lo.h, lo.x, lo.y, hi->w, hi->h, hi->x, hi->y, lo2.w ? " (outline)" : "");
        for (int d = 0; d < 9; d++) LOG(" %d", misfit(&lo, hi, k, d % 3 - 1, d / 3 - 1));
        LOG("\n");
    }
    pthread_mutex_lock(&g_lock);
    for (int y = 0; y < ch; y++) {
        uint8_t *row = a->px + (size_t)(H - 1 - (cy + y)) * (size_t)W + cx;
        for (int x = 0; x < cw; x++) {
            int v;
            if (hi->px) {
                int gx = cx + x - ox, gy = cy + y - oy;
                v = at(hi, gx - hi->x, gy + hi->y + 1);
                if (lo2.w) v -= at(hi2, gx - hi2->x, gy + hi2->y + 1) >> 1;
            } else {
                v = at(&lo, x / k - 1, y / k - top);
                if (lo2.w) v -= at(&lo2, x / k - 1, y / k - top) >> 1;
            }
            row[x] = (uint8_t)(v < 0 ? 0 : v);
        }
    }
    if (a->nd < 256) {
        int *d = a->d[a->nd];
        d[0] = cx, d[1] = H - cy - ch, d[2] = cw, d[3] = ch;
    }
    a->nd++;
    pthread_mutex_unlock(&g_lock);
}

HLE_FUNC(SFE "13ReleasesGlyphEPv", textsharp_release) {
    Atlas *a = NULL;
    for (int i = 0; i < g_nat; i++)
        if (g_at[i].want[0].lo && g_at[i].want[0].lo == c->x[1] && U64(g_at[i].cache + TC_ENGINE) == c->x[0]) a = &g_at[i];
    if (a) {
        uint64_t t0 = SDL_GetTicksNS();
        // (the size as RegisterGlyph set it: the node's, in 16.16)
        uint32_t code = a->want[0].code, cell_h = 0;
        uint64_t n = node_of(a, code, U32(a->cache + TC_FACE), t_scale.m[0] >> 16, &cell_h);
        if (n) place(a, code, n, (int)cell_h);
        for (int i = 0; i < 2; i++) free(a->want[i].hi.px);
        memset(a->want, 0, sizeof a->want);
        st_ns += SDL_GetTicksNS() - t0;
        {   // (what a frame's new letters cost: said when it is more than 2 ms)
            extern uint64_t renderer_present_count(void);
            static uint64_t frame, ns0, n0;
            uint64_t f = renderer_present_count();
            if (f != frame) {
                if (verbose() && st_ns - ns0 > 2000000)
                    LOG("[text] frame %llu: %llu new letters, %.1f ms\n", (unsigned long long)frame, (unsigned long long)(st_n - n0), (double)(st_ns - ns0) / 1e6);
                frame = f, ns0 = st_ns, n0 = st_n;
            }
        }
        if (!(++st_n % 100)) LOG("[text] %llu glyphs, %.1f us each on top of the game's, %llu failed\n", (unsigned long long)st_n, (double)st_ns / 1e3 / (double)st_n, (unsigned long long)st_fail);
    }
    CALL(SFE "13ReleasesGlyphEPv");
}

// ---- the renderer's side (runtime/nvn/vulkan/textures.c text_upload, render thread)
static Atlas *atlas_at(uint64_t addr, uint32_t w, uint32_t h) {
    for (int i = 0; i < g_nat; i++)
        if ((g_at[i].mem[0] == addr || g_at[i].mem[1] == addr) && (uint32_t)g_at[i].w == w && (uint32_t)g_at[i].h == h) return &g_at[i];
    return NULL;
}
int textsharp_scale_at(uint64_t addr, uint32_t w, uint32_t h) {  // k of a glyph cache's texture, 0: not one
    Atlas *a = g_nat ? atlas_at(addr, w, h) : NULL;
    return a ? a->k : 0;
}
// The changed parts of its atlas since the last time (all: the whole of it), each given to put(x, y, w, h, first texel,
// texels per row)
void textsharp_take(uint64_t addr, uint32_t w, uint32_t h, bool all, void (*put)(void *, int, int, int, int, const uint8_t *, int), void *ctx) {
    Atlas *a = atlas_at(addr, w, h);
    if (!a || (!all && !a->nd)) return;
    pthread_mutex_lock(&g_lock);
    int W = a->w * a->k;
    if (all || a->nd > 256) put(ctx, 0, 0, W, a->h * a->k, a->px, W);
    else for (int i = 0; i < a->nd; i++) put(ctx, a->d[i][0], a->d[i][1], a->d[i][2], a->d[i][3], a->px + (size_t)a->d[i][1] * (size_t)W + a->d[i][0], W);
    a->nd = 0;
    pthread_mutex_unlock(&g_lock);
}

RT_ON_RESET(textsharp_reset) {  // (the caches were in guest memory: gone with the game)
    for (int i = 0; i < g_nat; i++) {
        free(g_at[i].px);
        for (int j = 0; j < 2; j++) free(g_at[i].want[j].hi.px);
    }
    memset(g_at, 0, sizeof g_at);
    g_nat = 0;
}
