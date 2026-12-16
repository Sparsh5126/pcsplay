// pcsplay: AMD FSR 3.1 frame generation for the stream (Vulkan renderer only).
//
// Uses AMD's FidelityFX API (headers: third-party/fidelityfx, MIT) with the signed runtime DLLs
// amd_fidelityfx_loader_vk.dll + amd_fidelityfx_framegeneration_vk.dll, loaded at runtime from
// the program folder. Without them this option reports itself unavailable.
//
// FSR frame generation is made for games, which also hand over depth and motion vectors.
// A video stream has neither, so (like Veyra's FSR path) we give FSR a flat depth and zero
// motion vectors and let its own optical flow find the motion between real frames.
// It runs in FSR's "no swapchain" mode: FSR only computes the in-between picture into our
// texture, and pcsplay presents it with the same pacing as the built-in frame generation:
//   new real frame N -> show FSR's frame between N-1 and N now -> show N half a frame later.
#pragma once

#include <QString>

#include <libplacebo/renderer.h>
#include <libplacebo/vulkan.h>

class FsrFrameGen
{
public:
    // True when the AMD runtime DLLs are next to the exe and export the FidelityFX API.
    static bool runtimeAvailable(QString *why = nullptr);

    FsrFrameGen(pl_vulkan vk, PFN_vkGetDeviceProcAddr get_device_proc, pl_log log);
    ~FsrFrameGen();
    FsrFrameGen(const FsrFrameGen &) = delete;
    FsrFrameGen &operator=(const FsrFrameGen &) = delete;

    // Draw the newest real frame (like the screen would) and let FSR build the frame between
    // the previous real frame and this one. frame_ms: stream frame interval.
    bool push(pl_renderer renderer, const pl_frame &src, const pl_frame &target,
              const pl_render_params &params, double frame_ms);
    // An in-between frame for the latest push is ready (needs one earlier frame since reset).
    bool hasGenerated() const { return generated_ok; }
    // generated=false -> the latest real frame.
    bool present(pl_renderer renderer, bool generated, const pl_frame &target);
    void reset();
    QString lastError() const { return error; }

private:
    bool ensure(int w, int h, bool hdr);
    bool createContext();
    void destroyContext();
    void destroyTextures();
    void waitIdle();
    pl_tex makeTex(int w, int h, pl_fmt fmt, bool storable, const void *initial);

    pl_vulkan vk;
    pl_gpu gpu;
    pl_log log;
    PFN_vkGetDeviceProcAddr gdpa;

    // Vulkan entry points we use directly
    PFN_vkCreateCommandPool vkCreateCommandPool_ = nullptr;
    PFN_vkDestroyCommandPool vkDestroyCommandPool_ = nullptr;
    PFN_vkAllocateCommandBuffers vkAllocateCommandBuffers_ = nullptr;
    PFN_vkResetCommandBuffer vkResetCommandBuffer_ = nullptr;
    PFN_vkBeginCommandBuffer vkBeginCommandBuffer_ = nullptr;
    PFN_vkEndCommandBuffer vkEndCommandBuffer_ = nullptr;
    PFN_vkQueueSubmit vkQueueSubmit_ = nullptr;
    PFN_vkGetDeviceQueue vkGetDeviceQueue_ = nullptr;
    PFN_vkWaitSemaphores vkWaitSemaphores_ = nullptr;

    static constexpr int kSlots = 3;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd[kSlots] = {};
    uint64_t slot_done[kSlots] = {};
    int slot = 0;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queue_family = 0;
    VkSemaphore sem = VK_NULL_HANDLE;   // timeline
    uint64_t sem_value = 0;

    void *ctx = nullptr;                // ffxContext
    int width = 0, height = 0;
    bool hdr = false;
    uint32_t ffx_format = 0;
    pl_fmt fmt_color = nullptr;
    pl_tex color = nullptr;             // latest real frame, display size (FSR presentColor)
    pl_tex output = nullptr;            // FSR's in-between frame
    pl_tex depth = nullptr;             // flat depth (kept held by us)
    pl_tex motion = nullptr;            // zero motion vectors (kept held by us)
    bool aux_held = false;
    uint64_t frame_id = 0;
    int frames_since_reset = 0;
    bool generated_ok = false;
    bool color_valid = false;
    bool broken = false;
    QString error;
};
