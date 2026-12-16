// pcsplay: AMD FSR 3.1 frame generation (see fsrframegen.h)
#include "fsrframegen.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLoggingCategory>

#include <algorithm>
#include <vector>

#ifdef Q_OS_WINDOWS
#include <windows.h>
#endif

#include "ffx_api.h"
#include "ffx_api_types.h"
#include "vk/ffx_api_vk.h"
#include "ffx_framegeneration.h"

Q_LOGGING_CATEGORY(pcsFsr, "pcsplay.fsr")

namespace {

struct FfxRuntime
{
    bool tried = false;
    bool ok = false;
    QString error;
#ifdef Q_OS_WINDOWS
    HMODULE module = nullptr;
#endif
    PfnFfxCreateContext create = nullptr;
    PfnFfxDestroyContext destroy = nullptr;
    PfnFfxConfigure configure = nullptr;
    PfnFfxQuery query = nullptr;
    PfnFfxDispatch dispatch = nullptr;
};

FfxRuntime &runtime()
{
    static FfxRuntime rt;
    if (rt.tried)
        return rt;
    rt.tried = true;
#ifdef Q_OS_WINDOWS
    const QDir dir(QCoreApplication::applicationDirPath());
    const QString loader = dir.filePath(QStringLiteral("amd_fidelityfx_loader_vk.dll"));
    if (!QFile::exists(loader) || !QFile::exists(dir.filePath(QStringLiteral("amd_fidelityfx_framegeneration_vk.dll")))) {
        rt.error = QCoreApplication::translate("FsrFrameGen", "AMD FSR runtime files are missing next to pcsplay.exe");
        return rt;
    }
    // LOAD_WITH_ALTERED_SEARCH_PATH: the loader finds amd_fidelityfx_framegeneration_vk.dll in its own folder.
    rt.module = LoadLibraryExW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(loader).utf16()),
                               nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!rt.module) {
        rt.error = QCoreApplication::translate("FsrFrameGen", "Could not load the AMD FSR runtime (error %1)").arg(GetLastError());
        return rt;
    }
    rt.create = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(rt.module, "ffxCreateContext"));
    rt.destroy = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(rt.module, "ffxDestroyContext"));
    rt.configure = reinterpret_cast<PfnFfxConfigure>(GetProcAddress(rt.module, "ffxConfigure"));
    rt.query = reinterpret_cast<PfnFfxQuery>(GetProcAddress(rt.module, "ffxQuery"));
    rt.dispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(rt.module, "ffxDispatch"));
    rt.ok = rt.create && rt.destroy && rt.configure && rt.dispatch;
    if (!rt.ok)
        rt.error = QCoreApplication::translate("FsrFrameGen", "The AMD FSR runtime doesn't export the expected functions");
#else
    rt.error = QCoreApplication::translate("FsrFrameGen", "AMD FSR frame generation is only set up for Windows");
#endif
    return rt;
}

void ffxMessage(uint32_t type, const wchar_t *message)
{
    const QString m = QString::fromWCharArray(message);
    if (type == FFX_API_MESSAGE_TYPE_ERROR)
        qCWarning(pcsFsr) << "FSR error:" << m;
    else
        qCInfo(pcsFsr) << "FSR:" << m;
}

FfxApiResource ffxImage(VkImage image, uint32_t format, int w, int h, uint32_t usage, uint32_t state)
{
    FfxApiResource r = {};
    r.resource = reinterpret_cast<void *>(image);
    r.state = state;
    r.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
    r.description.format = format;
    r.description.width = uint32_t(w);
    r.description.height = uint32_t(h);
    r.description.depth = 1;
    r.description.mipCount = 1;
    r.description.flags = FFX_API_RESOURCE_FLAGS_NONE;
    r.description.usage = usage;
    return r;
}

pl_frame rgbFrame(pl_tex tex, pl_fmt fmt)
{
    pl_frame f = {};
    f.num_planes = 1;
    f.planes[0].texture = tex;
    f.planes[0].components = 4;
    f.planes[0].component_mapping[0] = PL_CHANNEL_R;
    f.planes[0].component_mapping[1] = PL_CHANNEL_G;
    f.planes[0].component_mapping[2] = PL_CHANNEL_B;
    f.planes[0].component_mapping[3] = PL_CHANNEL_A;
    f.repr = pl_color_repr_rgb;
    f.repr.bits.sample_depth = fmt->component_depth[0];
    f.repr.bits.color_depth = fmt->component_depth[0];
    return f;
}

} // namespace

bool FsrFrameGen::runtimeAvailable(QString *why)
{
    FfxRuntime &rt = runtime();
    if (why)
        *why = rt.error;
    return rt.ok;
}

FsrFrameGen::FsrFrameGen(pl_vulkan vk_, PFN_vkGetDeviceProcAddr get_device_proc, pl_log log_)
    : vk(vk_), gpu(vk_ ? vk_->gpu : nullptr), log(log_), gdpa(get_device_proc)
{
    if (!vk || !gdpa || !runtimeAvailable(&error)) {
        if (error.isEmpty())
            error = QStringLiteral("Vulkan device unavailable");
        broken = true;
        return;
    }
    const VkDevice dev = vk->device;
#define LOAD(name) name##_ = reinterpret_cast<PFN_##name>(gdpa(dev, #name)); if (!name##_) { error = QStringLiteral("Missing Vulkan function " #name); broken = true; return; }
    LOAD(vkCreateCommandPool)
    LOAD(vkDestroyCommandPool)
    LOAD(vkAllocateCommandBuffers)
    LOAD(vkResetCommandBuffer)
    LOAD(vkBeginCommandBuffer)
    LOAD(vkEndCommandBuffer)
    LOAD(vkQueueSubmit)
    LOAD(vkGetDeviceQueue)
    LOAD(vkWaitSemaphores)
#undef LOAD

    queue_family = uint32_t(vk->queue_graphics.index);
    vkGetDeviceQueue_(dev, queue_family, 0, &queue);

    VkCommandPoolCreateInfo pci = {};
    pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = queue_family;
    if (vkCreateCommandPool_(dev, &pci, nullptr, &pool) != VK_SUCCESS) {
        error = QStringLiteral("Could not create a Vulkan command pool");
        broken = true;
        return;
    }
    VkCommandBufferAllocateInfo ai = {};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = kSlots;
    if (vkAllocateCommandBuffers_(dev, &ai, cmd) != VK_SUCCESS) {
        error = QStringLiteral("Could not allocate Vulkan command buffers");
        broken = true;
        return;
    }
    struct pl_vulkan_sem_params sp = {};
    sp.type = VK_SEMAPHORE_TYPE_TIMELINE;
    sp.initial_value = 0;
    sem = pl_vulkan_sem_create(gpu, &sp);
    if (!sem) {
        error = QStringLiteral("Could not create a timeline semaphore");
        broken = true;
    }
}

FsrFrameGen::~FsrFrameGen()
{
    waitIdle();
    destroyContext();
    destroyTextures();
    if (pool && vkDestroyCommandPool_)
        vkDestroyCommandPool_(vk->device, pool, nullptr);
    if (sem)
        pl_vulkan_sem_destroy(gpu, &sem);
}

void FsrFrameGen::waitIdle()
{
    if (!sem || sem_value == 0 || !vkWaitSemaphores_)
        return;
    VkSemaphoreWaitInfo wi = {};
    wi.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
    wi.semaphoreCount = 1;
    wi.pSemaphores = &sem;
    wi.pValues = &sem_value;
    vkWaitSemaphores_(vk->device, &wi, 2'000'000'000ull);
}

pl_tex FsrFrameGen::makeTex(int w, int h, pl_fmt fmt, bool storable, const void *initial)
{
    pl_tex_params p = {};
    p.w = std::max(1, w);
    p.h = std::max(1, h);
    p.format = fmt;
    p.sampleable = true;
    p.renderable = !initial && (fmt->caps & PL_FMT_CAP_RENDERABLE);
    p.storable = storable;
    p.initial_data = initial;
    p.debug_tag = PL_DEBUG_TAG;
    return pl_tex_create(gpu, &p);
}

void FsrFrameGen::destroyTextures()
{
    if (aux_held) {
        // Hand the textures we kept back to libplacebo so they can be destroyed normally.
        struct pl_vulkan_release_params rp = {};
        rp.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        rp.qf = VK_QUEUE_FAMILY_IGNORED;
        rp.tex = depth;
        pl_vulkan_release_ex(gpu, &rp);
        rp.tex = motion;
        pl_vulkan_release_ex(gpu, &rp);
        aux_held = false;
    }
    pl_tex_destroy(gpu, &color);
    pl_tex_destroy(gpu, &output);
    pl_tex_destroy(gpu, &depth);
    pl_tex_destroy(gpu, &motion);
    color_valid = false;
}

void FsrFrameGen::destroyContext()
{
    if (ctx) {
        runtime().destroy(reinterpret_cast<ffxContext *>(&ctx), nullptr);
        ctx = nullptr;
    }
}

bool FsrFrameGen::createContext()
{
    FfxRuntime &rt = runtime();

    ffxCreateContextDescFrameGenerationVersion version = {};
    version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;
    version.version = FFX_FRAMEGENERATION_VERSION;

    ffxCreateBackendVKDesc backend = {};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
    backend.deviceContext.vkDevice = vk->device;
    backend.deviceContext.vkPhysicalDevice = vk->phys_device;
    backend.deviceContext.vkDeviceProcAddr = gdpa;
    backend.header.pNext = &version.header;

    ffxCreateContextDescFrameGeneration create = {};
    create.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
    create.header.pNext = &backend.header;
    create.flags = FFX_FRAMEGENERATION_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS
                 | (hdr ? FFX_FRAMEGENERATION_ENABLE_HIGH_DYNAMIC_RANGE : 0);
    create.displaySize = { uint32_t(width), uint32_t(height) };
    create.maxRenderSize = { uint32_t(width), uint32_t(height) };
    create.backBufferFormat = ffx_format;

    ffxReturnCode_t r = rt.create(reinterpret_cast<ffxContext *>(&ctx), &create.header, nullptr);
    if (r != FFX_API_RETURN_OK) {
        // Older runtimes may not know the version descriptor.
        backend.header.pNext = nullptr;
        ctx = nullptr;
        r = rt.create(reinterpret_cast<ffxContext *>(&ctx), &create.header, nullptr);
    }
    if (r != FFX_API_RETURN_OK) {
        ctx = nullptr;
        error = QStringLiteral("AMD FSR could not start on this GPU (code %1)").arg(r);
        return false;
    }

    ffxConfigureDescGlobalDebug debug = {};
    debug.header.type = FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG;
    debug.effectId = FFX_API_EFFECT_ID_FRAMEGENERATION;
    debug.fpMessage = &ffxMessage;
    debug.debugLevel = FFX_API_CONFIGURE_GLOBALDEBUG_LEVEL_WARNINGS;
    rt.configure(reinterpret_cast<ffxContext *>(&ctx), &debug.header);

    ffxQueryGetProviderVersion pv = {};
    pv.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
    if (rt.query && rt.query(reinterpret_cast<ffxContext *>(&ctx), &pv.header) == FFX_API_RETURN_OK && pv.versionName)
        qCInfo(pcsFsr) << "AMD FSR frame generation started:" << pv.versionName << width << "x" << height << (hdr ? "HDR" : "SDR");
    return true;
}

bool FsrFrameGen::ensure(int w, int h, bool want_hdr)
{
    if (broken)
        return false;
    if (w == width && h == height && want_hdr == hdr && ctx && color)
        return true;

    waitIdle();
    destroyContext();
    destroyTextures();
    width = w;
    height = h;
    hdr = want_hdr;
    frames_since_reset = 0;

    const enum pl_fmt_caps caps = pl_fmt_caps(PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_SAMPLEABLE | PL_FMT_CAP_STORABLE);
    fmt_color = hdr ? pl_find_fmt(gpu, PL_FMT_FLOAT, 4, 16, 16, caps) : pl_find_fmt(gpu, PL_FMT_UNORM, 4, 8, 8, caps);
    pl_fmt fmt_depth = pl_find_fmt(gpu, PL_FMT_FLOAT, 1, 32, 32, PL_FMT_CAP_SAMPLEABLE);
    pl_fmt fmt_mv = pl_find_fmt(gpu, PL_FMT_FLOAT, 2, 16, 16, PL_FMT_CAP_SAMPLEABLE);
    if (!fmt_color || !fmt_depth || !fmt_mv) {
        error = QStringLiteral("The GPU lacks a texture format FSR needs");
        broken = true;
        return false;
    }

    color = makeTex(w, h, fmt_color, true, nullptr);
    output = makeTex(w, h, fmt_color, true, nullptr);
    std::vector<uint8_t> zeros(size_t(w) * size_t(h) * 4, 0);   // 4 bytes/texel covers R32F and RG16F
    depth = makeTex(w, h, fmt_depth, false, zeros.data());
    motion = makeTex(w, h, fmt_mv, false, zeros.data());
    if (!color || !output || !depth || !motion) {
        error = QStringLiteral("Could not create FSR textures");
        destroyTextures();
        return false;
    }
    VkFormat vk_fmt = VK_FORMAT_UNDEFINED;
    pl_vulkan_unwrap(gpu, color, &vk_fmt, nullptr);
    ffx_format = ffxApiGetSurfaceFormatVK(vk_fmt);
    if (ffx_format == FFX_API_SURFACE_FORMAT_UNKNOWN) {
        error = QStringLiteral("Unsupported texture format for FSR");
        destroyTextures();
        broken = true;
        return false;
    }

    // Depth and motion vectors never change: take them from libplacebo once and keep them.
    struct pl_vulkan_hold_params hp = {};
    hp.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    hp.qf = VK_QUEUE_FAMILY_IGNORED;
    hp.semaphore.sem = sem;
    hp.tex = depth;
    hp.semaphore.value = ++sem_value;
    bool ok = pl_vulkan_hold_ex(gpu, &hp);
    hp.tex = motion;
    hp.semaphore.value = ++sem_value;
    ok = pl_vulkan_hold_ex(gpu, &hp) && ok;
    aux_held = ok;
    if (!ok) {
        error = QStringLiteral("Could not hand textures to FSR");
        destroyTextures();
        return false;
    }

    if (!createContext()) {
        broken = true;
        destroyTextures();
        return false;
    }
    return true;
}

void FsrFrameGen::reset()
{
    frames_since_reset = 0;
    generated_ok = false;
}

bool FsrFrameGen::push(pl_renderer renderer, const pl_frame &src, const pl_frame &target,
                       const pl_render_params &params, double frame_ms)
{
    generated_ok = false;
    const pl_tex tt = target.num_planes > 0 ? target.planes[0].texture : nullptr;
    const bool want_hdr = target.color.transfer == PL_COLOR_TRC_PQ;
    if (!renderer || !tt || !ensure(tt->params.w, tt->params.h, want_hdr))
        return false;
    FfxRuntime &rt = runtime();

    // 1. Draw the real frame into the display-sized color texture, exactly like the screen.
    pl_frame t = target;
    t.num_planes = 1;
    t.planes[0] = rgbFrame(color, fmt_color).planes[0];
    t.repr = pl_color_repr_rgb;
    t.repr.alpha = PL_ALPHA_INDEPENDENT;
    t.repr.bits.sample_depth = fmt_color->component_depth[0];
    t.repr.bits.color_depth = fmt_color->component_depth[0];
    t.overlays = nullptr;
    t.num_overlays = 0;
    pl_render_params p = params;
    p.background_transparency = 0.0f;
    color_valid = false;
    if (!pl_render_image(renderer, &src, &t, &p))
        return false;
    color_valid = true;

    // 2. Take color + output from libplacebo (it signals `sem` once its work on them is done).
    struct pl_vulkan_hold_params hp = {};
    hp.qf = VK_QUEUE_FAMILY_IGNORED;
    hp.semaphore.sem = sem;
    hp.tex = color;
    hp.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    hp.semaphore.value = ++sem_value;
    if (!pl_vulkan_hold_ex(gpu, &hp))
        return false;
    hp.tex = output;
    hp.layout = VK_IMAGE_LAYOUT_GENERAL;
    hp.semaphore.value = ++sem_value;
    if (!pl_vulkan_hold_ex(gpu, &hp)) {
        struct pl_vulkan_release_params rp = {};
        rp.tex = color;
        rp.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        rp.qf = VK_QUEUE_FAMILY_IGNORED;
        pl_vulkan_release_ex(gpu, &rp);
        return false;
    }
    const uint64_t ready_value = sem_value;

    // 3. Record FSR's work into our own command buffer.
    slot = (slot + 1) % kSlots;
    if (slot_done[slot]) {
        VkSemaphoreWaitInfo wi = {};
        wi.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
        wi.semaphoreCount = 1;
        wi.pSemaphores = &sem;
        wi.pValues = &slot_done[slot];
        vkWaitSemaphores_(vk->device, &wi, 1'000'000'000ull);
    }
    VkCommandBuffer cb = cmd[slot];
    vkResetCommandBuffer_(cb, 0);
    VkCommandBufferBeginInfo bi = {};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer_(cb, &bi);

    const bool reset_now = frames_since_reset == 0;
    const FfxApiRect2D rect = { 0, 0, width, height };
    bool ok = true;

    ffxConfigureDescFrameGeneration cfg = {};
    cfg.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    cfg.swapChain = nullptr;
    cfg.frameGenerationEnabled = true;
    cfg.allowAsyncWorkloads = false;
    cfg.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    cfg.onlyPresentGenerated = false;
    cfg.generationRect = rect;
    cfg.frameID = frame_id;
    ffxReturnCode_t r = rt.configure(reinterpret_cast<ffxContext *>(&ctx), &cfg.header);
    if (r != FFX_API_RETURN_OK) {
        error = QStringLiteral("FSR configure failed (code %1)").arg(r);
        ok = false;
    }

    if (ok) {
        ffxDispatchDescFrameGenerationPrepareV2 prep = {};
        prep.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;
        prep.frameID = frame_id;
        prep.flags = 0;
        prep.commandList = cb;
        prep.renderSize = { uint32_t(width), uint32_t(height) };
        prep.jitterOffset = { 0.0f, 0.0f };
        prep.motionVectorScale = { 1.0f, 1.0f };   // zero vectors, scale irrelevant
        prep.frameTimeDelta = float(frame_ms);
        prep.reset = reset_now;
        prep.cameraNear = 0.1f;
        prep.cameraFar = 1000.0f;
        prep.cameraFovAngleVertical = 1.0f;
        prep.viewSpaceToMetersFactor = 1.0f;
        prep.depth = ffxImage(pl_vulkan_unwrap(gpu, depth, nullptr, nullptr), FFX_API_SURFACE_FORMAT_R32_FLOAT,
                              width, height, FFX_API_RESOURCE_USAGE_READ_ONLY, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        prep.motionVectors = ffxImage(pl_vulkan_unwrap(gpu, motion, nullptr, nullptr), FFX_API_SURFACE_FORMAT_R16G16_FLOAT,
                                      width, height, FFX_API_RESOURCE_USAGE_READ_ONLY, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        prep.cameraUp[1] = 1.0f;
        prep.cameraRight[0] = 1.0f;
        prep.cameraForward[2] = 1.0f;
        r = rt.dispatch(reinterpret_cast<ffxContext *>(&ctx), &prep.header);
        if (r != FFX_API_RETURN_OK) {
            error = QStringLiteral("FSR prepare failed (code %1)").arg(r);
            ok = false;
        }
    }
    if (ok) {
        ffxDispatchDescFrameGeneration fg = {};
        fg.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
        fg.commandList = cb;
        fg.presentColor = ffxImage(pl_vulkan_unwrap(gpu, color, nullptr, nullptr), ffx_format, width, height,
                                   FFX_API_RESOURCE_USAGE_READ_ONLY, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        fg.outputs[0] = ffxImage(pl_vulkan_unwrap(gpu, output, nullptr, nullptr), ffx_format, width, height,
                                 FFX_API_RESOURCE_USAGE_UAV, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        fg.numGeneratedFrames = 1;
        fg.reset = reset_now;
        fg.backbufferTransferFunction = hdr ? FFX_API_BACKBUFFER_TRANSFER_FUNCTION_PQ : FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
        fg.minMaxLuminance[0] = 0.0f;
        fg.minMaxLuminance[1] = hdr ? 1000.0f : 100.0f;
        fg.generationRect = rect;
        fg.frameID = frame_id;
        r = rt.dispatch(reinterpret_cast<ffxContext *>(&ctx), &fg.header);
        if (r != FFX_API_RETURN_OK) {
            error = QStringLiteral("FSR frame generation failed (code %1)").arg(r);
            ok = false;
        }
    }
    vkEndCommandBuffer_(cb);

    // 4. Submit after libplacebo's work, then give both textures back once FSR is done.
    const uint64_t done_value = ++sem_value;
    VkTimelineSemaphoreSubmitInfo ts = {};
    ts.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
    ts.waitSemaphoreValueCount = 1;
    ts.pWaitSemaphoreValues = &ready_value;
    ts.signalSemaphoreValueCount = 1;
    ts.pSignalSemaphoreValues = &done_value;
    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo si = {};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.pNext = &ts;
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &sem;
    si.pWaitDstStageMask = &wait_stage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &sem;
    vk->lock_queue(vk, queue_family, 0);
    const VkResult sr = vkQueueSubmit_(queue, 1, &si, VK_NULL_HANDLE);
    vk->unlock_queue(vk, queue_family, 0);
    slot_done[slot] = done_value;
    if (sr != VK_SUCCESS) {
        error = QStringLiteral("Vulkan submit failed (%1)").arg(int(sr));
        broken = true;
        ok = false;
        // Nothing will signal done_value; let libplacebo continue without waiting on it.
        slot_done[slot] = 0;
        sem_value = ready_value;
    }

    struct pl_vulkan_release_params rp = {};
    rp.qf = VK_QUEUE_FAMILY_IGNORED;
    if (sr == VK_SUCCESS) {
        rp.semaphore.sem = sem;
        rp.semaphore.value = done_value;
    }
    rp.tex = color;
    rp.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    pl_vulkan_release_ex(gpu, &rp);
    rp.tex = output;
    rp.layout = VK_IMAGE_LAYOUT_GENERAL;
    pl_vulkan_release_ex(gpu, &rp);

    if (!ok) {
        qCWarning(pcsFsr) << error;
        frames_since_reset = 0;
        return true;   // the real frame in `color` is still fine to show
    }
    generated_ok = frames_since_reset >= 1;
    frames_since_reset++;
    frame_id++;
    return true;
}

bool FsrFrameGen::present(pl_renderer renderer, bool generated, const pl_frame &target)
{
    const pl_tex src_tex = generated ? output : color;
    const pl_tex tt = target.num_planes > 0 ? target.planes[0].texture : nullptr;
    if (!renderer || !src_tex || !color_valid || (generated && !generated_ok) || !tt
        || tt->params.w != width || tt->params.h != height)
        return false;
    pl_frame s = rgbFrame(src_tex, fmt_color);
    s.repr.alpha = PL_ALPHA_NONE;
    s.color = target.color;   // already in the display's color space
    s.crop = { 0.0f, 0.0f, float(width), float(height) };
    pl_frame t = target;
    t.crop = { 0.0f, 0.0f, float(width), float(height) };
    pl_render_params p = pl_render_fast_params;
    p.dither_params = &pl_dither_default_params;
    p.background_transparency = 0.0f;
    return pl_render_image(renderer, &s, &t, &p);
}
