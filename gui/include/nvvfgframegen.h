// pcsplay: NVIDIA Video Frame Generation (VFG) for the stream, like Veyra's NVIDIA path.
//
// VFG is NVIDIA's AI frame interpolation for *video* (Video Effects SDK 1.3, "VideoFrameGeneration"):
// it takes the previous and current frame and returns frames at t = i/M (M = 2..8).
// Officially RTX 40/50 (Ada/Blackwell). Runtime: NVIDIA's DLLs from the nvidia-vfx package,
// loaded at run time from <pcsplay>/nvidia-vfx (NVIDIA licence, not part of this repository).
//
// Data path, all on the GPU (no CPU waits per frame):
//   libplacebo draws the real frame into `color` -> Vulkan copies it into a buffer shared with CUDA
//   -> CUDA waits on a shared timeline semaphore, runs VFG M-1 times, copies each result into
//   shared buffers -> Vulkan copies those into textures -> pcsplay presents them paced at 1/M frame.
#pragma once

#include <QString>

#include <libplacebo/renderer.h>
#include <libplacebo/vulkan.h>

class NvVfgFrameGen
{
public:
    static constexpr int kMaxMultiplier = 4;

    // True when the NVIDIA runtime is installed next to pcsplay and CUDA is available.
    static bool runtimeAvailable(QString *why = nullptr);

    NvVfgFrameGen(pl_vulkan vk, PFN_vkGetInstanceProcAddr get_instance_proc, VkInstance instance,
                  PFN_vkGetDeviceProcAddr get_device_proc, pl_log log);
    ~NvVfgFrameGen();
    NvVfgFrameGen(const NvVfgFrameGen &) = delete;
    NvVfgFrameGen &operator=(const NvVfgFrameGen &) = delete;

    // multiplier: 2..4. Generates multiplier-1 frames between the previous real frame and this one.
    bool push(pl_renderer renderer, const pl_frame &src, const pl_frame &target,
              const pl_render_params &params, int multiplier);
    int generatedCount() const { return generated; }
    // index 1..generatedCount() (frame at t = index / multiplier)
    bool presentGenerated(pl_renderer renderer, int index, const pl_frame &target);
    bool presentReal(pl_renderer renderer, const pl_frame &target);
    void reset();
    // GPU time of the last finished VFG batch (CUDA events), or -1 if unknown.
    double lastWorkMs() const { return work_ms; }
    QString lastError() const { return error; }

private:
    struct SharedBuf {
        VkBuffer buf = VK_NULL_HANDLE;
        VkDeviceMemory mem = VK_NULL_HANDLE;
        void *ext = nullptr;               // CUexternalMemory
        unsigned long long dptr = 0;       // CUdeviceptr
    };
    bool ensure(int w, int h);
    void destroyAll();
    bool makeShared(SharedBuf &sb);
    void freeShared(SharedBuf &sb);
    bool presentTex(pl_renderer renderer, pl_tex tex, const pl_frame &target);
    bool submit(VkCommandBuffer cb, uint64_t wait_value, uint64_t signal_value);
    VkCommandBuffer nextCmd();
    bool cudaPush();
    void cudaPop();

    pl_vulkan vk;
    pl_gpu gpu;
    pl_log log;
    PFN_vkGetDeviceProcAddr gdpa;
    PFN_vkGetPhysicalDeviceMemoryProperties vkGetPhysicalDeviceMemoryProperties_ = nullptr;
    PFN_vkGetPhysicalDeviceProperties2 vkGetPhysicalDeviceProperties2_ = nullptr;

    PFN_vkCreateCommandPool vkCreateCommandPool_ = nullptr;
    PFN_vkDestroyCommandPool vkDestroyCommandPool_ = nullptr;
    PFN_vkAllocateCommandBuffers vkAllocateCommandBuffers_ = nullptr;
    PFN_vkResetCommandBuffer vkResetCommandBuffer_ = nullptr;
    PFN_vkBeginCommandBuffer vkBeginCommandBuffer_ = nullptr;
    PFN_vkEndCommandBuffer vkEndCommandBuffer_ = nullptr;
    PFN_vkQueueSubmit vkQueueSubmit_ = nullptr;
    PFN_vkGetDeviceQueue vkGetDeviceQueue_ = nullptr;
    PFN_vkWaitSemaphores vkWaitSemaphores_ = nullptr;
    PFN_vkCreateBuffer vkCreateBuffer_ = nullptr;
    PFN_vkDestroyBuffer vkDestroyBuffer_ = nullptr;
    PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements_ = nullptr;
    PFN_vkAllocateMemory vkAllocateMemory_ = nullptr;
    PFN_vkFreeMemory vkFreeMemory_ = nullptr;
    PFN_vkBindBufferMemory vkBindBufferMemory_ = nullptr;
    PFN_vkCmdCopyImageToBuffer vkCmdCopyImageToBuffer_ = nullptr;
    PFN_vkCmdCopyBufferToImage vkCmdCopyBufferToImage_ = nullptr;
    PFN_vkCmdPipelineBarrier vkCmdPipelineBarrier_ = nullptr;
    void *vkGetMemoryWin32HandleKHR_ = nullptr;   // PFN_vkGetMemoryWin32HandleKHR

    static constexpr int kSlots = 6;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd[kSlots] = {};
    uint64_t slot_done[kSlots] = {};
    int slot = 0;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queue_family = 0;
    VkSemaphore sem = VK_NULL_HANDLE;      // timeline, shared with CUDA
    uint64_t sem_value = 0;
    uint64_t cuda_done_value = 0;

    // CUDA side
    void *cu_ctx = nullptr;                // CUcontext (primary)
    int cu_device = -1;
    void *cu_stream = nullptr;             // CUstream
    void *cu_sem = nullptr;                // CUexternalSemaphore
    void *ev_start = nullptr, *ev_end = nullptr;   // CUevent
    bool ev_pending = false;
    unsigned long long prev_dptr = 0;      // CUDA-only previous frame
    unsigned long long out_dptr = 0;       // CUDA-only VFG output
    void *effect = nullptr;                // NvVFX_Handle
    unsigned char img_prev[64] = {}, img_cur[64] = {}, img_out[64] = {};   // NvCVImage storage (40 bytes on x64)

    int width = 0, height = 0;
    size_t pitch = 0, buf_size = 0;
    pl_fmt fmt_rgba = nullptr;
    pl_tex color = nullptr;
    pl_tex gen_tex[kMaxMultiplier - 1] = {};
    SharedBuf cur_buf;
    SharedBuf gen_buf[kMaxMultiplier - 1];
    int multiplier_loaded = 0;
    bool have_prev = false;
    bool shot_change = true;
    int generated = 0;
    bool color_valid = false;
    double work_ms = -1.0;
    bool broken = false;
    QString error;
};
