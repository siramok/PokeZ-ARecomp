// AMD Anti-Lag 2 through VK_AMD_anti_lag: see vk_antilag.h.
//
// What it does. As Reflex (reflex.c): the driver waits before the game reads the controller, so that the frame doesn't
// wait behind others for the GPU. The call with stage INPUT is where it may sleep; the call with stage PRESENT and the
// same frame index ties the present to it. The frame rate cap stays ours (maxFPS 0): its wait follows our own schedule.
// The extension has no mark for made frames: inactive while frame generation makes them.
//
//   LARECOMP_ANTI_LAG=0  VK_AMD_anti_lag isn't enabled at all; =1: on whatever the setting says
#include "vk_antilag.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#include "../../platform.h"
#include "../../settings.h"
#include "../rqueue.h"
#include "vk.h"
#include "vk_framegen.h"

extern __thread uint64_t g_blocked_ns;  // (kernel.c: this thread's idle time)

static bool ready;
static _Atomic bool quit;

#ifdef VK_AMD_anti_lag
static PFN_vkAntiLagUpdateAMD update;
static _Atomic bool told;          // (the driver was last told: on)
static _Atomic uint64_t given[16]; // the ids given an INPUT call, by id % 16 (others get no PRESENT)
static _Atomic int due;            // INPUT calls since the last present: with the window minimised or hidden none comes, then no
                                   // more of them (as for Reflex's sleep_due: up to two frames are on their way at any time)
#endif

// Linux: Mesa's driver doesn't have the extension itself, a layer that comes with Mesa adds it, and that one is only
// loaded with this variable set: at the start, for who turned Anti-Lag on in F1 (settings_load)
static bool layer(void) {
#ifdef __linux__
    return ENV("ENABLE_LAYER_MESA_ANTI_LAG") != NULL;
#else
    return true;
#endif
}

void vk_alag_device(bool enabled) {
    ready = false;
#ifdef VK_AMD_anti_lag
    atomic_store(&told, false);
    if (enabled) update = (PFN_vkAntiLagUpdateAMD)vkGetDeviceProcAddr(g_vk.dev, "vkAntiLagUpdateAMD");
    ready = enabled && update;
#else
    (void)enabled;
#endif
    if (ready) LOG("[antilag] available: VK_AMD_anti_lag\n");
    else LOG("[antilag] not available: %s\n", vk_alag_state() == ALAG_DX12 ? "running on DirectX 12" :
             vk_alag_state() == ALAG_NOT_AMD ? "not an AMD GPU" :
             ENV("LARECOMP_ANTI_LAG") && !atoi(ENV("LARECOMP_ANTI_LAG")) ? "LARECOMP_ANTI_LAG=0" :
#ifdef VK_AMD_anti_lag
             layer() ? "no VK_AMD_anti_lag in this driver" : "no VK_AMD_anti_lag in this driver (Mesa's layer for it: from the next start on, once F1 > AMD Anti-Lag 2 is on)");
#else
             "not in this build's headers");
#endif
}

int vk_alag_state(void) {
    return ready ? ALAG_READY : g_vk.dozen ? ALAG_DX12 : g_vk.props.vendorID != 0x1002 ? ALAG_NOT_AMD : layer() ? ALAG_OLD_DRIVER : ALAG_RESTART;
}

// TEST: LARECOMP_ANTI_LAG_PART=cap: only the frame rate cap moves before the controller read, the driver isn't called (any
// card); =driver: only the driver's calls, the cap stays in the present
int vk_alag_part(void) {
    static int p = -1;
    if (p < 0) { const char *e = getenv("LARECOMP_ANTI_LAG_PART"); p = !e ? 0 : !strcmp(e, "cap") ? 1 : !strcmp(e, "driver") ? 2 : 0; }
    return p;
}
bool vk_alag_on(void) {
    const char *e = ENV("LARECOMP_ANTI_LAG");
    return (ready || vk_alag_part() == 1) && !atomic_load(&quit) && (e ? atoi(e) != 0 : g_settings.anti_lag != 0) && vk_fg_n() <= 1;
}

#ifdef VK_AMD_anti_lag
static void alag_call(VkAntiLagModeAMD mode, VkAntiLagStageAMD stage, uint64_t id) {  // (id 0: only the mode)
    VkAntiLagPresentationInfoAMD pi = {.sType = VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD, .stage = stage, .frameIndex = id};
    VkAntiLagDataAMD d = {.sType = VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD, .mode = mode, .maxFPS = 0,
                          .pPresentationInfo = id ? &pi : NULL};
    if (vk_alag_part() != 1) update(g_vk.dev, &d);
}
#endif

void vk_alag_frame_start(uint64_t id) {
#ifdef VK_AMD_anti_lag
    if (!vk_alag_on()) {
        if (!atomic_load(&quit) && atomic_exchange(&told, false)) {
            alag_call(VK_ANTI_LAG_MODE_OFF_AMD, VK_ANTI_LAG_STAGE_INPUT_AMD, 0);
            LOG("[antilag] off\n");
        }
        return;
    }
    if (!id || atomic_load(&due) >= 3) return;
    atomic_fetch_add(&due, 1);
    if (!atomic_exchange(&told, true)) LOG("[antilag] on: the driver's wait and the frame rate cap come before the game reads the controller\n");
    uint64_t t0 = plat_now_ns();
    rq_watch("Anti-Lag's wait", id);
    alag_call(VK_ANTI_LAG_MODE_ON_AMD, VK_ANTI_LAG_STAGE_INPUT_AMD, id);
    rq_watch(NULL, 0);
    g_blocked_ns += plat_now_ns() - t0;
    atomic_store(&given[id % 16], id);
#else
    (void)id;
#endif
}

// An id is marked once: a repeated present (backend_represent), or one of a frame that began before it was on, gets none
void vk_alag_present(uint64_t id) {
#ifdef VK_AMD_anti_lag
    static uint64_t last;
    atomic_store(&due, 0);
    if (!vk_alag_on() || id <= last || atomic_load(&given[id % 16]) != id) return;
    last = id;
    alag_call(VK_ANTI_LAG_MODE_ON_AMD, VK_ANTI_LAG_STAGE_PRESENT_AMD, id);
    atomic_store(&told, true);  // (switched off meanwhile, on the game's thread: the next tick tells it once more)
#else
    (void)id;
#endif
}

void vk_alag_quit(void) { atomic_store(&quit, true); }

// ---- TEST: LARECOMP_DELAY_REPORT=<s>: every <s> seconds, the time from the controller being read to the GPU being done with
// that frame (its present's submission), on any card. Without the controller's own delay and the display's.
#include <pthread.h>
#include "record.h"
#include "vk_reflex.h"
float vk_delay_every(void) {
    static float s = -1;
    if (s < 0) s = getenv("LARECOMP_DELAY_REPORT") ? (float)atof(getenv("LARECOMP_DELAY_REPORT")) : 0;
    return s;
}
static struct { uint64_t in, at, seq; } dq[64];
static _Atomic uint64_t dq_w, dq_r;
static int dcmp(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return (x > y) - (x < y); }
static void *delay_run(void *arg) {
    (void)arg;
    static float v[16384];
    int n = 0;
    double sum = 0, cpu = 0;
    uint64_t from = plat_now_ns();
    for (;;) {
        uint64_t r = atomic_load(&dq_r);
        if (r == atomic_load(&dq_w)) { plat_sleep_until_ns(plat_now_ns() + 200000); continue; }
        VkSemaphoreWaitInfo wi = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1, .pSemaphores = &g_vk.timeline, .pValues = &dq[r % 64].seq};
        if (vkWaitSemaphores(g_vk.dev, &wi, 1000000000ull) == VK_SUCCESS && n < 16384) {
            uint64_t t = plat_now_ns();
            v[n] = (float)((t - dq[r % 64].in) / 1e6), sum += v[n++], cpu += (dq[r % 64].at - dq[r % 64].in) / 1e6;
        }
        atomic_store(&dq_r, r + 1);
        uint64_t now = plat_now_ns();
        if (now - from < (uint64_t)(vk_delay_every() * 1e9) || !n) continue;
        qsort(v, (size_t)n, sizeof *v, dcmp);
        LOG("[delay] anti-lag %s%s: %d frames (%.1f a second), controller to picture %.2f ms (half under %.2f, 99 %% under %.2f), %.2f of it to the present\n",
            vk_alag_on() ? "on" : "off", !vk_alag_on() ? "" : vk_alag_part() == 1 ? " (cap only)" : vk_alag_part() == 2 ? " (driver only)" : "", n, n / ((now - from) / 1e9), sum / n, v[n / 2], v[n * 99 / 100], cpu / n);
        n = 0, sum = cpu = 0, from = now;
    }
    return NULL;
}
void vk_delay_present(uint64_t id) {
    static uint64_t last;
    if (vk_delay_every() <= 0 || !id || id == last) return;
    last = id;
    uint64_t in = vk_rfx_input_at(id), w = atomic_load(&dq_w);
    if (!in || w - atomic_load(&dq_r) >= 60) return;
    static bool made;
    if (!made) { pthread_t th; made = true; if (!pthread_create(&th, NULL, delay_run, NULL)) pthread_detach(th); }
    dq[w % 64].in = in, dq[w % 64].at = plat_now_ns(), dq[w % 64].seq = rec_submitted();
    atomic_store(&dq_w, w + 1);
}
