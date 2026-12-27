// probe_gpu — see probe_gpu.h. The set-up follows Aurore's Switch video context
// (platforms/switch/src/switch_video.cpp): two RGBA8 framebuffers at the
// screen's size, the same queue flags and the same memory pools, so the memory
// left while it is up is what an app has left.
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_gpu.h"

#include <string.h>

#include <switch.h>
#ifdef __SWITCH2__
#include <drako3d.h>
#else
#include <deko3d.h>
#endif

#define FRAMEBUFFERS  2
#define IMAGES_POOL   (4u * 1024 * 1024)   // Aurore's pools
#define CODE_POOL     (128u * 1024)
#define DATA_POOL     (1u * 1024 * 1024)
#define UNIFORM_OFF   0u
#define CMD_OFF       0x1000u
#define CMD_SIZE      0x10000u
#define QUADS         240
#define DRAW_NS       (8ULL * 1000000000ULL)
#define FENCE_NS      (2LL * 1000000000LL)

extern const uint8_t probe_vsh[], probe_vsh_end[], probe_fsh[], probe_fsh_end[];

typedef struct {
    DkDevice    device;
    DkQueue     queue;
    DkMemBlock  framebuffers, depth, images, code, data;
    DkImage     fb[FRAMEBUFFERS], depth_image;
    DkSwapchain swapchain;
    DkCmdBuf    cmdbuf;
    DkShader    vsh, fsh;
} Gpu;

static ProbeLog *s_gpu_log;

// deko3d ends the program after an error: the line is on the card before it does.
static void on_debug(void *user, const char *context, DkResult result, const char *message)
{
    (void)user;
    probe_logl(s_gpu_log, result == DkResult_Success ? ProbeLevel_Debug : ProbeLevel_Error, "T26 graphics library: %s result=%d %s",
               context ? context : "?", (int)result, message ? message : "");
}

static uint32_t align_up(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }

static DkMemBlock block(DkDevice device, uint32_t size, uint32_t flags)
{
    DkMemBlockMaker maker;
    dkMemBlockMakerDefaults(&maker, device, align_up(size, DK_MEMBLOCK_ALIGNMENT));
    maker.flags = flags;
    return dkMemBlockCreate(&maker);
}

static bool open_device(Gpu *g)
{
    DkDeviceMaker dm;
    dkDeviceMakerDefaults(&dm);
    dm.cbDebug = on_debug;
    g->device  = dkDeviceCreate(&dm);
    if (!g->device) return false;
    DkQueueMaker qm;
    dkQueueMakerDefaults(&qm, g->device);
    qm.flags = DkQueueFlags_Graphics | DkQueueFlags_HighPrio | DkQueueFlags_DisableZcull;
    g->queue = dkQueueCreate(&qm);
    return g->queue != NULL;
}

static bool open_memory(Gpu *g, unsigned width, unsigned height)
{
    DkImageLayoutMaker lm;
    dkImageLayoutMakerDefaults(&lm, g->device);
    lm.flags         = DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_Usage2DEngine;
    lm.format        = DkImageFormat_RGBA8_Unorm;
    lm.dimensions[0] = width;
    lm.dimensions[1] = height;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &lm);
    const uint32_t one = align_up((uint32_t)dkImageLayoutGetSize(&layout), dkImageLayoutGetAlignment(&layout));
    g->framebuffers = block(g->device, one * FRAMEBUFFERS, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    if (!g->framebuffers) return false;
    for (unsigned i = 0; i < FRAMEBUFFERS; i++) dkImageInitialize(&g->fb[i], &layout, g->framebuffers, one * i);

    // The depth buffer and the pools Aurore reserves, so that they are counted.
    lm.flags  = DkImageFlags_UsageRender | DkImageFlags_Usage2DEngine;
    lm.format = DkImageFormat_S8;
    dkImageLayoutInitialize(&layout, &lm);
    g->depth = block(g->device, (uint32_t)dkImageLayoutGetSize(&layout), DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    if (!g->depth) return false;
    dkImageInitialize(&g->depth_image, &layout, g->depth, 0);
    g->images = block(g->device, IMAGES_POOL, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    g->code   = block(g->device, CODE_POOL, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code);
    g->data   = block(g->device, DATA_POOL, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    if (!g->images || !g->code || !g->data) return false;

    DkCmdBufMaker cm;
    dkCmdBufMakerDefaults(&cm, g->device);
    g->cmdbuf = dkCmdBufCreate(&cm);
    return g->cmdbuf != NULL;
}

static bool open_swapchain(Gpu *g)
{
    const DkImage *images[FRAMEBUFFERS] = {&g->fb[0], &g->fb[1]};
    DkSwapchainMaker sm;
    dkSwapchainMakerDefaults(&sm, g->device, nwindowGetDefault(), images, FRAMEBUFFERS);
    g->swapchain = dkSwapchainCreate(&sm);
    return g->swapchain != NULL;
}

static bool load_shader(Gpu *g, DkShader *shader, uint32_t offset, const uint8_t *from, const uint8_t *to)
{
    const size_t size = (size_t)(to - from);
    if (offset + size + DK_SHADER_CODE_UNUSABLE_SIZE > CODE_POOL) return false;
    memcpy((uint8_t *)dkMemBlockGetCpuAddr(g->code) + offset, from, size);
    DkShaderMaker maker;
    dkShaderMakerDefaults(&maker, g->code, offset);
    dkShaderInitialize(shader, &maker);
    return dkShaderIsValid(shader);
}

static bool open_shaders(Gpu *g)
{
    const uint32_t second = align_up((uint32_t)(probe_vsh_end - probe_vsh), DK_SHADER_CODE_ALIGNMENT);
    return load_shader(g, &g->vsh, 0, probe_vsh, probe_vsh_end) && load_shader(g, &g->fsh, second, probe_fsh, probe_fsh_end);
}

// One frame; false when the GPU did not finish it in time.
static bool frame(Gpu *g, unsigned width, unsigned height, float seconds)
{
    const int slot = dkQueueAcquireImage(g->queue, g->swapchain);

    const float uniform[4] = {seconds, 0.0f, 0.0f, 0.0f};
    memcpy((uint8_t *)dkMemBlockGetCpuAddr(g->data) + UNIFORM_OFF, uniform, sizeof(uniform));

    dkCmdBufClear(g->cmdbuf);
    dkCmdBufAddMemory(g->cmdbuf, g->data, CMD_OFF, CMD_SIZE);
    DkImageView view;
    dkImageViewDefaults(&view, &g->fb[slot]);
    const DkImageView *targets[1] = {&view};
    dkCmdBufBindRenderTargets(g->cmdbuf, targets, 1, NULL);
    const DkViewport viewport = {0.0f, 0.0f, (float)width, (float)height, 0.0f, 1.0f};
    const DkScissor scissor = {0, 0, width, height};
    dkCmdBufSetViewports(g->cmdbuf, 0, &viewport, 1);
    dkCmdBufSetScissors(g->cmdbuf, 0, &scissor, 1);
    dkCmdBufClearColorFloat(g->cmdbuf, 0, DkColorMask_RGBA, 0.03f, 0.06f, 0.13f, 1.0f);

    const DkShader *shaders[2] = {&g->vsh, &g->fsh};
    dkCmdBufBindShaders(g->cmdbuf, DkStageFlag_GraphicsMask, shaders, 2);
    DkRasterizerState raster;
    dkRasterizerStateDefaults(&raster);
    raster.cullMode = DkFace_None;
    DkColorState color;
    dkColorStateDefaults(&color);
    dkColorStateSetBlendEnable(&color, 0, true);
    DkColorWriteState write;
    dkColorWriteStateDefaults(&write);
    DkBlendState blend;
    dkBlendStateDefaults(&blend);
    dkCmdBufBindRasterizerState(g->cmdbuf, &raster);
    dkCmdBufBindColorState(g->cmdbuf, &color);
    dkCmdBufBindColorWriteState(g->cmdbuf, &write);
    dkCmdBufBindBlendStates(g->cmdbuf, 0, &blend, 1);
    dkCmdBufBindUniformBuffer(g->cmdbuf, DkStage_Vertex, 0, dkMemBlockGetGpuAddr(g->data) + UNIFORM_OFF, DK_UNIFORM_BUF_ALIGNMENT);
    dkCmdBufDraw(g->cmdbuf, DkPrimitive_Triangles, 6, QUADS, 0, 0);

    DkFence fence;
    dkQueueSubmitCommands(g->queue, dkCmdBufFinishList(g->cmdbuf));
    dkQueueSignalFence(g->queue, &fence, false);
    dkQueuePresentImage(g->queue, g->swapchain, slot);
    dkQueueFlush(g->queue);
    return dkFenceWait(&fence, FENCE_NS) == DkResult_Success && !dkQueueIsInErrorState(g->queue);
}

static void give_back(Gpu *g)
{
    if (g->queue) dkQueueWaitIdle(g->queue);
    if (g->swapchain) dkSwapchainDestroy(g->swapchain);
    if (g->cmdbuf) dkCmdBufDestroy(g->cmdbuf);
    if (g->data) dkMemBlockDestroy(g->data);
    if (g->code) dkMemBlockDestroy(g->code);
    if (g->images) dkMemBlockDestroy(g->images);
    if (g->depth) dkMemBlockDestroy(g->depth);
    if (g->framebuffers) dkMemBlockDestroy(g->framebuffers);
    if (g->queue) dkQueueDestroy(g->queue);
    if (g->device) dkDeviceDestroy(g->device);
}

void probe_gpu_run(const ProbeGpuHost *host, ProbeGpuResult *out)
{
    static Gpu g;
    memset(&g, 0, sizeof(g));
    memset(out, 0, sizeof(*out));
    s_gpu_log = host->log;
    const bool handheld = appletGetOperationMode() == AppletOperationMode_Handheld;
    out->width  = handheld ? 1280 : 1920;
    out->height = handheld ? 720 : 1080;

    host->step("device");
    probe_log(host->log, "T26 device and queue");
    if (!open_device(&g)) out->failed = "device";
    if (!out->failed) {
        host->step("memory");
        probe_log(host->log, "T26 %ux%u framebuffers and memory pools", out->width, out->height);
        if (!open_memory(&g, out->width, out->height)) out->failed = "memory";
    }
    if (!out->failed) {
        host->step("swapchain");
        probe_log(host->log, "T26 swapchain on the window");
        if (!open_swapchain(&g)) out->failed = "swapchain";
    }
    if (!out->failed) {
        host->step("shaders");
        probe_log(host->log, "T26 shaders: vertex %u bytes, fragment %u bytes", (unsigned)(probe_vsh_end - probe_vsh),
                  (unsigned)(probe_fsh_end - probe_fsh));
        if (!open_shaders(&g)) out->failed = "shaders";
    }
    if (!out->failed) {
        host->step("frames");
        probe_log(host->log, "T26 drawing %d translucent squares for %u s (B stops)", QUADS, (unsigned)(DRAW_NS / 1000000000ULL));
        const u64 start = armTicksToNs(armGetSystemTick());
        u64 last = start;
        bool measured = false;
        for (unsigned n = 0; last - start < DRAW_NS && host->keep_going(); n++) {
            if (!frame(&g, out->width, out->height, (float)((last - start) / 1000000ULL) / 1000.0f)) {
                out->failed = "frames";
                out->stuck  = true;
                probe_logl(host->log, ProbeLevel_Error, "T26 the GPU did not finish frame %u: nothing is given back", n);
                break;
            }
            const u64 now = armTicksToNs(armGetSystemTick());
            if (n) probe_frames_add(&out->frames, now - last);   // the first one waits for nothing
            last = now;
            if (!measured && n >= 2) {
                host->drawing();
                measured = true;
                last = armTicksToNs(armGetSystemTick());   // the measure is not a frame's time
            }
        }
    }
    if (out->stuck) return;
    host->step("close");
    probe_log(host->log, "T26 giving the display back");
    give_back(&g);
    host->step(NULL);
}
