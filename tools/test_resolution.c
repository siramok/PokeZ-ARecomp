// runtime/settings.c's Resolution and Render scale with runtime/nvn/output_scale.c, for tools/test_resolution.py. No game
// files or player settings are used.
//   table     reads cases, a line each: <display w> <h> <aspect> <resolution> <output_resolution> <share %> <upscaling>
//             <handheld> <integrated>, and writes the finished picture's size and the 3D world's
//   run       reads the settings file (LARECOMP_SETTINGS), then commands: display <w> <h> [<w>x<h>...], aspect <ASPECT_*>,
//             res <w> <h>, scale <percent>, sizes, draw, deck, recommend, save
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvn/output_scale.h"
#include "settings.h"

bool bind_settings_load(const char *key, const char *val) { (void)key; (void)val; return false; }
void bind_settings_save(FILE *file) { (void)file; }
int SDL_GetNumLogicalCPUCores(void) { return 16; }
int SDL_GetSystemRAM(void) { return 32768; }
const char *rt_settings_path(void) { const char *e = getenv("LARECOMP_SETTINGS"); return e && *e ? e : "larecomp.ini"; }
bool g_za_frame_hook = true;
uint8_t g_main_build_id[8];
int g_present_crop[4] = {0, 0, 1920, 1080};
static bool s_handheld;
bool am_handheld(void) { return s_handheld; }
void pace_hitch(const char *why) { (void)why; }
void pace_settings_changed(const char *what) { (void)what; }
volatile uint32_t g_display_mhz;
bool devtools_view(double dw, double dh, double *x, double *y, double *w, double *h) {
    (void)dw; (void)dh; (void)x; (void)y; (void)w; (void)h;
    return false;
}
static int s_share = 100;
bool vk_taa_upscaling(void) { return s_share < 100; }

static int mode_of(const char *v) {
    return !strcmp(v, "1.5x") ? RES_X15 : !strcmp(v, "dynamic") ? RES_DYNAMIC : !strcmp(v, "75%") ? RES_Q75 :
           !strcmp(v, "50%") ? RES_Q50 : !strcmp(v, "25%") ? RES_Q25 : v[0] >= '1' && v[0] <= '4' ? v[0] - '0' : RES_MATCH;
}

static void drawn(int w, int h) {
    OutScale o;
    output_scale(w, h, g_settings.aspect == ASPECT_AUTO ? w >= h : g_settings.aspect != ASPECT_ORIGINAL, 1, -1, -1, &o);  // (widescreen.c)
    double ow, oh;
    output_scale_size(&ow, &oh);
    printf("%.0f %.0f %.0f %.0f\n", ow, oh, ow * s_share / 100, oh * s_share / 100);
}

static void run(void) {
    settings_load();
    char line[4096], cmd[16];
    int dw = 0, dh = 0;
    while (fgets(line, sizeof line, stdin)) {
        int a = 0, b = 0, at = 0;
        if (sscanf(line, "%15s%n", cmd, &at) != 1) continue;
        const char *rest = line + at;
        sscanf(rest, "%d %d%n", &a, &b, &at);
        if (!strcmp(cmd, "display")) {
            int modes[MAX_DISPLAY_MODES][2], n = 0, used;
            for (rest += at, dw = a, dh = b; n < MAX_DISPLAY_MODES && sscanf(rest, " %dx%d%n", &modes[n][0], &modes[n][1], &used) == 2; n++)
                rest += used;
            settings_display(dw, dh, (const int (*)[2])modes, n);
        } else if (!strcmp(cmd, "aspect")) g_settings.aspect = a;
        else if (!strcmp(cmd, "res")) g_settings.res_w = a, g_settings.res_h = b;
        else if (!strcmp(cmd, "scale")) settings_render_set(a);
        else if (!strcmp(cmd, "sizes")) {
            int w, h, list[64][2];
            assert(settings_native(&w, &h));
            printf("%dx%d", w, h);
            const int n = settings_res_sizes(w, h, list, 64);
            for (int i = 0; i < n; i++) printf(" %dx%d", list[i][0], list[i][1]);
            printf("\n");
        } else if (!strcmp(cmd, "draw")) drawn(dw, dh);
        else if (!strcmp(cmd, "save")) settings_save();
        else if (!strcmp(cmd, "recommend")) {
            const VideoPc pc = {.vendor = 0x10de, .gpu = "NVIDIA GeForce GTX 1660", .vram = 6ull << 30, .w = dw, .h = dh, .hz = 60};
            settings_video_pick(&pc, &g_video_rec);
            settings_video_apply_recommended();
            assert(settings_video_matches_recommended(true));
        } else if (!strcmp(cmd, "deck")) {
            settings_deck_enter();
            assert(settings_deck_matches() && !g_settings.res_w);
            settings_deck_leave();
        } else assert(!"command");
    }
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "run")) { run(); return 0; }
    assert(argc == 2 && !strcmp(argv[1], "table"));
    char line[256], res[16], out[16];
    while (fgets(line, sizeof line, stdin)) {
        int dw, dh, aspect, share, up, hand, igpu;
        assert(sscanf(line, "%d %d %d %15s %15s %d %d %d %d", &dw, &dh, &aspect, res, out, &share, &up, &hand, &igpu) == 9);
        g_settings.aspect = aspect, g_settings.res_mode = mode_of(res), g_settings.out_mode = mode_of(out);
        s_share = up ? share : 100, s_handheld = hand, g_gpu_integrated = igpu, g_present_crop[3] = hand ? 720 : 1080;
        g_settings.res_w = g_settings.res_h = 0;
        settings_display(dw, dh, NULL, 0);
        drawn(dw, dh);
    }
    return 0;
}
