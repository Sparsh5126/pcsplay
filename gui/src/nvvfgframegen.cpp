// pcsplay: NVIDIA Video Frame Generation (see nvvfgframegen.h)
//
// The CUDA driver API and the NVIDIA Video Effects C API are declared here by hand (dynamic loading,
// no NVIDIA SDK headers needed). Names and layouts follow NVIDIA's public CUDA documentation and the
// Video Effects API as used by NVIDIA's MIT-licensed samples and OBS Studio's nv-filters plugin.
#include "nvvfgframegen.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLoggingCategory>

#include <algorithm>
#include <cstring>

#ifdef Q_OS_WINDOWS
#include <windows.h>
#include <vulkan/vulkan_win32.h>
#endif

Q_LOGGING_CATEGORY(pcsVfg, "pcsplay.nvidia-vfg")

namespace {

// ---------------- CUDA driver API (subset)
typedef int CUresult;
typedef int CUdevice;
typedef void *CUcontext;
typedef void *CUstream;
typedef void *CUevent;
typedef unsigned long long CUdeviceptr;
typedef void *CUexternalMemory;
typedef void *CUexternalSemaphore;

struct CudaExtMemHandleDesc {          // CUDA_EXTERNAL_MEMORY_HANDLE_DESC
    int type;                          // CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32 = 2
    union {
        int fd;
        struct { void *handle; const void *name; } win32;
        const void *nvSciBufObject;
    } handle;
    unsigned long long size;
    unsigned int flags;                // CUDA_EXTERNAL_MEMORY_DEDICATED = 1
    unsigned int reserved[16];
};
struct CudaExtMemBufferDesc {          // CUDA_EXTERNAL_MEMORY_BUFFER_DESC
    unsigned long long offset;
    unsigned long long size;
    unsigned int flags;
    unsigned int reserved[16];
};
struct CudaExtSemHandleDesc {          // CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC
    int type;                          // CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_TIMELINE_SEMAPHORE_WIN32 = 10
    union {
        int fd;
        struct { void *handle; const void *name; } win32;
        const void *nvSciSyncObj;
    } handle;
    unsigned int flags;
    unsigned int reserved[16];
};
struct CudaExtSemSignalParams {        // CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS
    struct {
        struct { unsigned long long value; } fence;
        union { void *fence; unsigned long long reserved; } nvSciSync;
        struct { unsigned long long key; } keyedMutex;
        unsigned int reserved[12];
    } params;
    unsigned int flags;
    unsigned int reserved[16];
};
struct CudaExtSemWaitParams {          // CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS
    struct {
        struct { unsigned long long value; } fence;
        union { void *fence; unsigned long long reserved; } nvSciSync;
        struct { unsigned long long key; unsigned int timeoutMs; } keyedMutex;
        unsigned int reserved[10];
    } params;
    unsigned int flags;
    unsigned int reserved[16];
};

// ---------------- NVIDIA Video Effects / NvCVImage (subset)
typedef int NvCV_Status;               // 0 = NVCV_SUCCESS
struct NvCVImage {
    unsigned int width;
    unsigned int height;
    signed int pitch;
    int pixelFormat;                   // NVCV_RGBA = 6
    int componentType;                 // NVCV_U8 = 1
    unsigned char pixelBytes;
    unsigned char componentBytes;
    unsigned char numComponents;
    unsigned char planar;              // NVCV_CHUNKY = 0
    unsigned char gpuMem;              // NVCV_GPU = 1
    unsigned char colorspace;
    unsigned char reserved[2];
    void *pixels;
    void *deletePtr;
    void (*deleteProc)(void *p);
    unsigned long long bufferBytes;
};
static_assert(sizeof(NvCVImage) <= 64, "NvCVImage storage too small");
constexpr int NVCV_RGBA = 6, NVCV_U8 = 1, NVCV_CHUNKY = 0, NVCV_GPU = 1;

struct Api
{
    bool tried = false, ok = false;
    QString error;
#ifdef Q_OS_WINDOWS
    HMODULE cuda = nullptr, vfx = nullptr, cvimage = nullptr;
#endif
    CUresult (*cuInit)(unsigned) = nullptr;
    CUresult (*cuDeviceGetCount)(int *) = nullptr;
    CUresult (*cuDeviceGet)(CUdevice *, int) = nullptr;
    CUresult (*cuDeviceGetLuid)(char *, unsigned *, CUdevice) = nullptr;
    CUresult (*cuDevicePrimaryCtxRetain)(CUcontext *, CUdevice) = nullptr;
    CUresult (*cuDevicePrimaryCtxRelease)(CUdevice) = nullptr;
    CUresult (*cuCtxPushCurrent)(CUcontext) = nullptr;
    CUresult (*cuCtxPopCurrent)(CUcontext *) = nullptr;
    CUresult (*cuStreamCreate)(CUstream *, unsigned) = nullptr;
    CUresult (*cuStreamDestroy)(CUstream) = nullptr;
    CUresult (*cuStreamSynchronize)(CUstream) = nullptr;
    CUresult (*cuMemAlloc)(CUdeviceptr *, size_t) = nullptr;
    CUresult (*cuMemFree)(CUdeviceptr) = nullptr;
    CUresult (*cuMemcpyDtoDAsync)(CUdeviceptr, CUdeviceptr, size_t, CUstream) = nullptr;
    CUresult (*cuImportExternalMemory)(CUexternalMemory *, const CudaExtMemHandleDesc *) = nullptr;
    CUresult (*cuExternalMemoryGetMappedBuffer)(CUdeviceptr *, CUexternalMemory, const CudaExtMemBufferDesc *) = nullptr;
    CUresult (*cuDestroyExternalMemory)(CUexternalMemory) = nullptr;
    CUresult (*cuImportExternalSemaphore)(CUexternalSemaphore *, const CudaExtSemHandleDesc *) = nullptr;
    CUresult (*cuDestroyExternalSemaphore)(CUexternalSemaphore) = nullptr;
    CUresult (*cuSignalExternalSemaphoresAsync)(const CUexternalSemaphore *, const CudaExtSemSignalParams *, unsigned, CUstream) = nullptr;
    CUresult (*cuWaitExternalSemaphoresAsync)(const CUexternalSemaphore *, const CudaExtSemWaitParams *, unsigned, CUstream) = nullptr;
    CUresult (*cuEventCreate)(CUevent *, unsigned) = nullptr;
    CUresult (*cuEventDestroy)(CUevent) = nullptr;
    CUresult (*cuEventRecord)(CUevent, CUstream) = nullptr;
    CUresult (*cuEventQuery)(CUevent) = nullptr;
    CUresult (*cuEventElapsedTime)(float *, CUevent, CUevent) = nullptr;

    NvCV_Status (*NvVFX_CreateEffect)(const char *, void **) = nullptr;
    NvCV_Status (*NvVFX_DestroyEffect)(void *) = nullptr;
    NvCV_Status (*NvVFX_SetU32)(void *, const char *, unsigned) = nullptr;
    NvCV_Status (*NvVFX_SetImage)(void *, const char *, NvCVImage *) = nullptr;
    NvCV_Status (*NvVFX_SetCudaStream)(void *, const char *, CUstream) = nullptr;
    NvCV_Status (*NvVFX_Load)(void *) = nullptr;
    NvCV_Status (*NvVFX_Run)(void *, int) = nullptr;
    NvCV_Status (*NvCVImage_Init)(NvCVImage *, unsigned, unsigned, int, void *, int, int, unsigned, unsigned) = nullptr;
    const char *(*NvCV_GetErrorStringFromCode)(NvCV_Status) = nullptr;
};

QString vfxDir()
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("nvidia-vfx"));
}

template <typename T>
bool resolve(T &fn, void *module, const char *name)
{
#ifdef Q_OS_WINDOWS
    fn = reinterpret_cast<T>(GetProcAddress(static_cast<HMODULE>(module), name));
#endif
    return fn != nullptr;
}

Api &api()
{
    static Api a;
    if (a.tried)
        return a;
    a.tried = true;
#ifdef Q_OS_WINDOWS
    a.cuda = LoadLibraryW(L"nvcuda.dll");
    if (!a.cuda) {
        a.error = QCoreApplication::translate("NvVfgFrameGen", "No NVIDIA CUDA driver found");
        return a;
    }
    bool ok = true;
#define CU(fn, name) ok = resolve(a.fn, a.cuda, name) && ok;
    CU(cuInit, "cuInit") CU(cuDeviceGetCount, "cuDeviceGetCount") CU(cuDeviceGet, "cuDeviceGet")
    CU(cuDeviceGetLuid, "cuDeviceGetLuid") CU(cuDevicePrimaryCtxRetain, "cuDevicePrimaryCtxRetain")
    CU(cuDevicePrimaryCtxRelease, "cuDevicePrimaryCtxRelease_v2") CU(cuCtxPushCurrent, "cuCtxPushCurrent_v2")
    CU(cuCtxPopCurrent, "cuCtxPopCurrent_v2") CU(cuStreamCreate, "cuStreamCreate") CU(cuStreamDestroy, "cuStreamDestroy_v2")
    CU(cuStreamSynchronize, "cuStreamSynchronize") CU(cuMemAlloc, "cuMemAlloc_v2") CU(cuMemFree, "cuMemFree_v2")
    CU(cuMemcpyDtoDAsync, "cuMemcpyDtoDAsync_v2") CU(cuImportExternalMemory, "cuImportExternalMemory")
    CU(cuExternalMemoryGetMappedBuffer, "cuExternalMemoryGetMappedBuffer") CU(cuDestroyExternalMemory, "cuDestroyExternalMemory")
    CU(cuImportExternalSemaphore, "cuImportExternalSemaphore") CU(cuDestroyExternalSemaphore, "cuDestroyExternalSemaphore")
    CU(cuSignalExternalSemaphoresAsync, "cuSignalExternalSemaphoresAsync") CU(cuWaitExternalSemaphoresAsync, "cuWaitExternalSemaphoresAsync")
    CU(cuEventCreate, "cuEventCreate") CU(cuEventDestroy, "cuEventDestroy_v2") CU(cuEventRecord, "cuEventRecord")
    CU(cuEventQuery, "cuEventQuery") CU(cuEventElapsedTime, "cuEventElapsedTime")
#undef CU
    if (!ok || a.cuInit(0) != 0) {
        a.error = QCoreApplication::translate("NvVfgFrameGen", "The NVIDIA CUDA driver is too old or not working");
        return a;
    }

    const QDir dir(vfxDir());
    if (!QFile::exists(dir.filePath(QStringLiteral("NVVideoEffects.dll")))
        || !QFile::exists(dir.filePath(QStringLiteral("nvVFXVideoFrameGeneration.dll")))) {
        a.error = QCoreApplication::translate("NvVfgFrameGen", "Not installed. For RTX 40/50 cards: download the pcsplay NVIDIA add-on and extract it into the pcsplay folder, so it has an nvidia-vfx folder");
        return a;
    }
    // Same order NVIDIA's own loader uses: CUDA runtime -> NPP -> core -> features.
    const std::wstring wdir = QDir::toNativeSeparators(dir.absolutePath()).toStdWString();
    AddDllDirectory(wdir.c_str());
    const QString path = qEnvironmentVariable("PATH");
    if (!path.contains(QDir::toNativeSeparators(dir.absolutePath()), Qt::CaseInsensitive))
        qputenv("PATH", (QDir::toNativeSeparators(dir.absolutePath()) + QLatin1Char(';') + path).toLocal8Bit());
    QStringList order;
    const QStringList all = dir.entryList({ QStringLiteral("*.dll") }, QDir::Files, QDir::Name);
    for (const QString &f : all) if (f.startsWith(QLatin1String("cudart"), Qt::CaseInsensitive)) order << f;
    for (const QString &f : all) if (f.startsWith(QLatin1String("npp"), Qt::CaseInsensitive)) order << f;
    for (const char *core : { "NVCVImage.dll", "nvngxruntime.dll", "NVVideoEffects.dll" })
        if (all.contains(QLatin1String(core))) order << QLatin1String(core);
    for (const QString &f : all) if (!order.contains(f)) order << f;
    for (const QString &f : order) {
        HMODULE m = LoadLibraryExW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(dir.filePath(f)).utf16()),
                                   nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!m)
            qCWarning(pcsVfg) << "Could not preload" << f << GetLastError();
        if (f == QLatin1String("NVVideoEffects.dll")) a.vfx = m;
        if (f == QLatin1String("NVCVImage.dll")) a.cvimage = m;
    }
    if (!a.vfx || !a.cvimage) {
        a.error = QCoreApplication::translate("NvVfgFrameGen", "Could not load NVIDIA Video Effects");
        return a;
    }
    ok = resolve(a.NvVFX_CreateEffect, a.vfx, "NvVFX_CreateEffect");
    ok = resolve(a.NvVFX_DestroyEffect, a.vfx, "NvVFX_DestroyEffect") && ok;
    ok = resolve(a.NvVFX_SetU32, a.vfx, "NvVFX_SetU32") && ok;
    ok = resolve(a.NvVFX_SetImage, a.vfx, "NvVFX_SetImage") && ok;
    ok = resolve(a.NvVFX_SetCudaStream, a.vfx, "NvVFX_SetCudaStream") && ok;
    ok = resolve(a.NvVFX_Load, a.vfx, "NvVFX_Load") && ok;
    ok = resolve(a.NvVFX_Run, a.vfx, "NvVFX_Run") && ok;
    ok = resolve(a.NvCVImage_Init, a.cvimage, "NvCVImage_Init") && ok;
    resolve(a.NvCV_GetErrorStringFromCode, a.cvimage, "NvCV_GetErrorStringFromCode");
    if (!ok) {
        a.error = QCoreApplication::translate("NvVfgFrameGen", "NVIDIA Video Effects doesn't export the expected functions");
        return a;
    }
    a.ok = true;
#else
    a.error = QStringLiteral("NVIDIA Video Frame Generation is only set up for Windows");
#endif
    return a;
}

QString nvErr(NvCV_Status s)
{
    Api &a = api();
    const char *m = a.NvCV_GetErrorStringFromCode ? a.NvCV_GetErrorStringFromCode(s) : nullptr;
    return m ? QStringLiteral("%1 (%2)").arg(QString::fromUtf8(m)).arg(s) : QString::number(s);
}

size_t alignUp(size_t v, size_t a) { return (v + a - 1) / a * a; }

} // namespace

bool NvVfgFrameGen::runtimeAvailable(QString *why)
{
    Api &a = api();
    if (why)
        *why = a.error;
    return a.ok;
}

NvVfgFrameGen::NvVfgFrameGen(pl_vulkan vk_, PFN_vkGetInstanceProcAddr gipa, VkInstance instance,
                             PFN_vkGetDeviceProcAddr get_device_proc, pl_log log_)
    : vk(vk_), gpu(vk_ ? vk_->gpu : nullptr), log(log_), gdpa(get_device_proc)
{
    if (!vk || !gdpa || !gipa || !runtimeAvailable(&error)) {
        if (error.isEmpty())
            error = QStringLiteral("Vulkan device unavailable");
        broken = true;
        return;
    }
    vkGetPhysicalDeviceMemoryProperties_ = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(gipa(instance, "vkGetPhysicalDeviceMemoryProperties"));
    vkGetPhysicalDeviceProperties2_ = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(gipa(instance, "vkGetPhysicalDeviceProperties2"));
    const VkDevice dev = vk->device;
#define LOAD(name) name##_ = reinterpret_cast<PFN_##name>(gdpa(dev, #name)); if (!name##_) { error = QStringLiteral("Missing Vulkan function " #name); broken = true; return; }
    LOAD(vkCreateCommandPool) LOAD(vkDestroyCommandPool) LOAD(vkAllocateCommandBuffers) LOAD(vkResetCommandBuffer)
    LOAD(vkBeginCommandBuffer) LOAD(vkEndCommandBuffer) LOAD(vkQueueSubmit) LOAD(vkGetDeviceQueue) LOAD(vkWaitSemaphores)
    LOAD(vkCreateBuffer) LOAD(vkDestroyBuffer) LOAD(vkGetBufferMemoryRequirements) LOAD(vkAllocateMemory) LOAD(vkFreeMemory)
    LOAD(vkBindBufferMemory) LOAD(vkCmdCopyImageToBuffer) LOAD(vkCmdCopyBufferToImage) LOAD(vkCmdPipelineBarrier)
#undef LOAD
    vkGetMemoryWin32HandleKHR_ = reinterpret_cast<void *>(gdpa(dev, "vkGetMemoryWin32HandleKHR"));
    if (!vkGetMemoryWin32HandleKHR_ || !vkGetPhysicalDeviceMemoryProperties_ || !vkGetPhysicalDeviceProperties2_) {
        error = QStringLiteral("The Vulkan device can't share memory with CUDA");
        broken = true;
        return;
    }

    // Find the CUDA device that is the same GPU as the Vulkan device (by LUID).
    VkPhysicalDeviceIDProperties idp = {};
    idp.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
    VkPhysicalDeviceProperties2 p2 = {};
    p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    p2.pNext = &idp;
    vkGetPhysicalDeviceProperties2_(vk->phys_device, &p2);
    if (p2.properties.vendorID != 0x10de) {
        error = QStringLiteral("pcsplay is rendering on a non-NVIDIA GPU (%1)").arg(QString::fromUtf8(p2.properties.deviceName));
        broken = true;
        return;
    }
    Api &a = api();
    int count = 0;
    a.cuDeviceGetCount(&count);
    for (int i = 0; i < count && cu_device < 0; i++) {
        CUdevice d = 0;
        char luid[8] = {};
        unsigned mask = 0;
        if (a.cuDeviceGet(&d, i) == 0 && a.cuDeviceGetLuid(luid, &mask, d) == 0
            && (!idp.deviceLUIDValid || memcmp(luid, idp.deviceLUID, 8) == 0))
            cu_device = d;
    }
    if (cu_device < 0) {
        error = QStringLiteral("No CUDA device matches the rendering GPU");
        broken = true;
        return;
    }
    if (cu_device != 0)
        qCWarning(pcsVfg) << "Rendering GPU is CUDA device" << cu_device << "- NVIDIA Video Effects normally uses device 0";
    if (a.cuDevicePrimaryCtxRetain(&cu_ctx, cu_device) != 0) {
        error = QStringLiteral("Could not start CUDA");
        broken = true;
        return;
    }

    queue_family = uint32_t(vk->queue_graphics.index);
    vkGetDeviceQueue_(dev, queue_family, 0, &queue);
    VkCommandPoolCreateInfo pci = {};
    pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = queue_family;
    VkCommandBufferAllocateInfo ai = {};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = kSlots;
    if (vkCreateCommandPool_(dev, &pci, nullptr, &pool) != VK_SUCCESS
        || (ai.commandPool = pool, vkAllocateCommandBuffers_(dev, &ai, cmd) != VK_SUCCESS)) {
        error = QStringLiteral("Could not create Vulkan command buffers");
        broken = true;
        return;
    }

    // Timeline semaphore shared with CUDA
    union pl_handle h = {};
    struct pl_vulkan_sem_params sp = {};
    sp.type = VK_SEMAPHORE_TYPE_TIMELINE;
    sp.initial_value = 0;
    sp.export_handle = PL_HANDLE_WIN32;
    sp.out_handle = &h;
    sem = pl_vulkan_sem_create(gpu, &sp);
    if (!sem || !h.handle) {
        error = QStringLiteral("Could not create a shareable semaphore");
        broken = true;
        return;
    }
    if (!cudaPush()) {
        broken = true;
        return;
    }
    CudaExtSemHandleDesc sd = {};
    sd.type = 10;   // CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_TIMELINE_SEMAPHORE_WIN32
    sd.handle.win32.handle = h.handle;
    const CUresult sr = a.cuImportExternalSemaphore(&cu_sem, &sd);
#ifdef Q_OS_WINDOWS
    CloseHandle(h.handle);
#endif
    bool ok = sr == 0;
    ok = ok && a.cuStreamCreate(&cu_stream, 1 /* CU_STREAM_NON_BLOCKING */) == 0;
    ok = ok && a.cuEventCreate(&ev_start, 0) == 0 && a.cuEventCreate(&ev_end, 0) == 0;
    cudaPop();
    if (!ok) {
        error = QStringLiteral("Could not connect CUDA to the Vulkan renderer (%1)").arg(sr);
        broken = true;
    }
}

NvVfgFrameGen::~NvVfgFrameGen()
{
    destroyAll();
    Api &a = api();
    if (cu_ctx && cudaPush()) {
        if (cu_stream) a.cuStreamDestroy(cu_stream);
        if (ev_start) a.cuEventDestroy(ev_start);
        if (ev_end) a.cuEventDestroy(ev_end);
        if (cu_sem) a.cuDestroyExternalSemaphore(cu_sem);
        cudaPop();
    }
    if (cu_ctx)
        a.cuDevicePrimaryCtxRelease(cu_device);
    if (pool)
        vkDestroyCommandPool_(vk->device, pool, nullptr);
    if (sem)
        pl_vulkan_sem_destroy(gpu, &sem);
}

bool NvVfgFrameGen::cudaPush()
{
    if (!cu_ctx || api().cuCtxPushCurrent(cu_ctx) != 0) {
        error = QStringLiteral("CUDA context unavailable");
        return false;
    }
    return true;
}

void NvVfgFrameGen::cudaPop()
{
    CUcontext c = nullptr;
    api().cuCtxPopCurrent(&c);
}

bool NvVfgFrameGen::makeShared(SharedBuf &sb)
{
    const VkDevice dev = vk->device;
    VkExternalMemoryBufferCreateInfo ext = {};
    ext.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO;
    ext.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
    VkBufferCreateInfo bci = {};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.pNext = &ext;
    bci.size = buf_size;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer_(dev, &bci, nullptr, &sb.buf) != VK_SUCCESS)
        return false;
    VkMemoryRequirements req = {};
    vkGetBufferMemoryRequirements_(dev, sb.buf, &req);
    VkPhysicalDeviceMemoryProperties mp = {};
    vkGetPhysicalDeviceMemoryProperties_(vk->phys_device, &mp);
    uint32_t type = UINT32_MAX;
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
            type = i;
            break;
        }
    if (type == UINT32_MAX)
        return false;
    VkMemoryDedicatedAllocateInfo ded = {};
    ded.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    ded.buffer = sb.buf;
    VkExportMemoryAllocateInfo exp = {};
    exp.sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO;
    exp.pNext = &ded;
    exp.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
    VkMemoryAllocateInfo mai = {};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.pNext = &exp;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = type;
    if (vkAllocateMemory_(dev, &mai, nullptr, &sb.mem) != VK_SUCCESS)
        return false;
    if (vkBindBufferMemory_(dev, sb.buf, sb.mem, 0) != VK_SUCCESS)
        return false;
#ifdef Q_OS_WINDOWS
    VkMemoryGetWin32HandleInfoKHR hi = {};
    hi.sType = VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR;
    hi.memory = sb.mem;
    hi.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
    HANDLE handle = nullptr;
    if (reinterpret_cast<PFN_vkGetMemoryWin32HandleKHR>(vkGetMemoryWin32HandleKHR_)(dev, &hi, &handle) != VK_SUCCESS || !handle)
        return false;
    CudaExtMemHandleDesc md = {};
    md.type = 2;   // CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32
    md.handle.win32.handle = handle;
    md.size = req.size;
    md.flags = 1;  // CUDA_EXTERNAL_MEMORY_DEDICATED
    Api &a = api();
    const CUresult r = a.cuImportExternalMemory(&sb.ext, &md);
    CloseHandle(handle);
    if (r != 0)
        return false;
    CudaExtMemBufferDesc bd = {};
    bd.offset = 0;
    bd.size = buf_size;
    return a.cuExternalMemoryGetMappedBuffer(&sb.dptr, sb.ext, &bd) == 0;
#else
    return false;
#endif
}

void NvVfgFrameGen::freeShared(SharedBuf &sb)
{
    Api &a = api();
    if (sb.dptr) a.cuMemFree(sb.dptr);
    if (sb.ext) a.cuDestroyExternalMemory(sb.ext);
    if (sb.buf) vkDestroyBuffer_(vk->device, sb.buf, nullptr);
    if (sb.mem) vkFreeMemory_(vk->device, sb.mem, nullptr);
    sb = SharedBuf();
}

void NvVfgFrameGen::destroyAll()
{
    Api &a = api();
    if (cu_ctx && cudaPush()) {
        if (cu_stream) a.cuStreamSynchronize(cu_stream);
        if (effect) a.NvVFX_DestroyEffect(effect);
        effect = nullptr;
        freeShared(cur_buf);
        for (SharedBuf &b : gen_buf) freeShared(b);
        if (prev_dptr) a.cuMemFree(prev_dptr);
        if (out_dptr) a.cuMemFree(out_dptr);
        prev_dptr = out_dptr = 0;
        cudaPop();
    }
    if (sem && sem_value && vkWaitSemaphores_) {
        VkSemaphoreWaitInfo wi = {};
        wi.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
        wi.semaphoreCount = 1;
        wi.pSemaphores = &sem;
        wi.pValues = &sem_value;
        vkWaitSemaphores_(vk->device, &wi, 2'000'000'000ull);
    }
    if (gpu) {
        pl_tex_destroy(gpu, &color);
        for (pl_tex &t : gen_tex) pl_tex_destroy(gpu, &t);
    }
    width = height = 0;
    multiplier_loaded = 0;
    have_prev = false;
    color_valid = false;
    generated = 0;
}

bool NvVfgFrameGen::ensure(int w, int h)
{
    if (broken)
        return false;
    if (w == width && h == height && effect)
        return true;
    destroyAll();
    width = w;
    height = h;
    pitch = alignUp(size_t(w) * 4, 256);
    buf_size = pitch * size_t(h);

    fmt_rgba = pl_find_fmt(gpu, PL_FMT_UNORM, 4, 8, 8, pl_fmt_caps(PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_SAMPLEABLE | PL_FMT_CAP_BLITTABLE));
    if (!fmt_rgba) {
        error = QStringLiteral("No RGBA8 texture format");
        broken = true;
        return false;
    }
    pl_tex_params tp = {};
    tp.w = w;
    tp.h = h;
    tp.format = fmt_rgba;
    tp.sampleable = true;
    tp.renderable = true;
    tp.blit_src = true;
    tp.host_readable = true;   // TRANSFER_SRC usage for the copy into the CUDA buffer
    tp.debug_tag = PL_DEBUG_TAG;
    color = pl_tex_create(gpu, &tp);
    for (pl_tex &t : gen_tex) {
        pl_tex_params gp = {};
        gp.w = w;
        gp.h = h;
        gp.format = fmt_rgba;
        gp.sampleable = true;
        gp.host_writable = true;   // TRANSFER_DST usage
        gp.blit_dst = true;
        gp.debug_tag = PL_DEBUG_TAG;
        t = pl_tex_create(gpu, &gp);
    }
    bool ok = color != nullptr;
    for (pl_tex t : gen_tex) ok = ok && t;
    if (!ok) {
        error = QStringLiteral("Could not create textures");
        destroyAll();
        return false;
    }

    Api &a = api();
    if (!cudaPush()) {
        destroyAll();
        return false;
    }
    ok = makeShared(cur_buf);
    for (SharedBuf &b : gen_buf) ok = ok && makeShared(b);
    ok = ok && a.cuMemAlloc(&prev_dptr, buf_size) == 0 && a.cuMemAlloc(&out_dptr, buf_size) == 0;
    if (!ok) {
        cudaPop();
        error = QStringLiteral("Could not share memory between Vulkan and CUDA");
        destroyAll();
        broken = true;
        return false;
    }
    auto *ip = reinterpret_cast<NvCVImage *>(img_prev);
    auto *ic = reinterpret_cast<NvCVImage *>(img_cur);
    auto *io = reinterpret_cast<NvCVImage *>(img_out);
    a.NvCVImage_Init(ip, unsigned(w), unsigned(h), int(pitch), reinterpret_cast<void *>(prev_dptr), NVCV_RGBA, NVCV_U8, NVCV_CHUNKY, NVCV_GPU);
    a.NvCVImage_Init(ic, unsigned(w), unsigned(h), int(pitch), reinterpret_cast<void *>(cur_buf.dptr), NVCV_RGBA, NVCV_U8, NVCV_CHUNKY, NVCV_GPU);
    a.NvCVImage_Init(io, unsigned(w), unsigned(h), int(pitch), reinterpret_cast<void *>(out_dptr), NVCV_RGBA, NVCV_U8, NVCV_CHUNKY, NVCV_GPU);

    NvCV_Status s = a.NvVFX_CreateEffect("VideoFrameGeneration", &effect);
    if (s == 0) s = a.NvVFX_SetCudaStream(effect, "CudaStream", cu_stream);
    if (s == 0) s = a.NvVFX_SetU32(effect, "InputWidth", unsigned(w));
    if (s == 0) s = a.NvVFX_SetU32(effect, "InputHeight", unsigned(h));
    if (s == 0) s = a.NvVFX_SetU32(effect, "Mode", 1);   // Medium
    if (s == 0) s = a.NvVFX_SetU32(effect, "AutomaticShotChangeDetectionEnabled", 1);
    if (s == 0) s = a.NvVFX_SetImage(effect, "SrcImage0", ip);
    if (s == 0) s = a.NvVFX_SetImage(effect, "SrcImage1", ic);
    if (s == 0) s = a.NvVFX_Load(effect);
    if (s == 0) s = a.NvVFX_SetImage(effect, "DstImage0", io);
    cudaPop();
    if (s != 0) {
        error = QStringLiteral("NVIDIA Video Frame Generation couldn't start: %1").arg(nvErr(s));
        destroyAll();
        broken = true;
        return false;
    }
    qCInfo(pcsVfg) << "NVIDIA Video Frame Generation ready" << w << "x" << h;
    have_prev = false;
    shot_change = true;
    return true;
}

void NvVfgFrameGen::reset()
{
    have_prev = false;
    shot_change = true;
    generated = 0;
}

VkCommandBuffer NvVfgFrameGen::nextCmd()
{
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
    return cb;
}

bool NvVfgFrameGen::submit(VkCommandBuffer cb, uint64_t wait_value, uint64_t signal_value)
{
    vkEndCommandBuffer_(cb);
    VkTimelineSemaphoreSubmitInfo ts = {};
    ts.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
    ts.waitSemaphoreValueCount = 1;
    ts.pWaitSemaphoreValues = &wait_value;
    ts.signalSemaphoreValueCount = 1;
    ts.pSignalSemaphoreValues = &signal_value;
    const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo si = {};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.pNext = &ts;
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &sem;
    si.pWaitDstStageMask = &stage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &sem;
    vk->lock_queue(vk, queue_family, 0);
    const VkResult r = vkQueueSubmit_(queue, 1, &si, VK_NULL_HANDLE);
    vk->unlock_queue(vk, queue_family, 0);
    slot_done[slot] = r == VK_SUCCESS ? signal_value : 0;
    if (r != VK_SUCCESS) {
        error = QStringLiteral("Vulkan submit failed (%1)").arg(int(r));
        broken = true;
    }
    return r == VK_SUCCESS;
}

bool NvVfgFrameGen::push(pl_renderer renderer, const pl_frame &src, const pl_frame &target,
                         const pl_render_params &params, int multiplier)
{
    generated = 0;
    multiplier = std::clamp(multiplier, 2, kMaxMultiplier);
    const pl_tex tt = target.num_planes > 0 ? target.planes[0].texture : nullptr;
    if (!renderer || !tt || !ensure(tt->params.w, tt->params.h))
        return false;
    Api &a = api();

    // GPU time of the previous batch (finished by now in normal operation)
    if (ev_pending && a.cuEventQuery(ev_end) == 0) {
        float ms = 0.0f;
        if (a.cuEventElapsedTime(&ms, ev_start, ev_end) == 0)
            work_ms = work_ms < 0 ? ms : work_ms * 0.9 + ms * 0.1;
        ev_pending = false;
    }

    // 1. Real frame -> color (like the screen)
    pl_frame t = target;
    t.num_planes = 1;
    t.planes[0] = {};
    t.planes[0].texture = color;
    t.planes[0].components = 4;
    t.planes[0].component_mapping[0] = PL_CHANNEL_R;
    t.planes[0].component_mapping[1] = PL_CHANNEL_G;
    t.planes[0].component_mapping[2] = PL_CHANNEL_B;
    t.planes[0].component_mapping[3] = PL_CHANNEL_A;
    t.repr = pl_color_repr_rgb;
    t.repr.alpha = PL_ALPHA_INDEPENDENT;
    t.repr.bits.sample_depth = 8;
    t.repr.bits.color_depth = 8;
    t.overlays = nullptr;
    t.num_overlays = 0;
    pl_render_params p = params;
    p.background_transparency = 0.0f;
    color_valid = false;
    if (!pl_render_image(renderer, &src, &t, &p))
        return false;
    color_valid = true;

    const int gens = multiplier - 1;
    // 2. Take color (+ the textures we will write) from libplacebo
    struct pl_vulkan_hold_params hp = {};
    hp.qf = VK_QUEUE_FAMILY_IGNORED;
    hp.semaphore.sem = sem;
    hp.tex = color;
    hp.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    hp.semaphore.value = ++sem_value;
    if (!pl_vulkan_hold_ex(gpu, &hp))
        return false;
    const bool generate = have_prev;
    int held_gen = 0;
    if (generate) {
        for (; held_gen < gens; held_gen++) {
            hp.tex = gen_tex[held_gen];
            hp.layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            hp.semaphore.value = ++sem_value;
            if (!pl_vulkan_hold_ex(gpu, &hp))
                break;
        }
    }
    const uint64_t held_value = sem_value;

    // 3. Vulkan: color -> shared CUDA buffer
    VkBufferImageCopy region = {};
    region.bufferRowLength = uint32_t(pitch / 4);
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent = { uint32_t(width), uint32_t(height), 1 };
    VkCommandBuffer cb = nextCmd();
    vkCmdCopyImageToBuffer_(cb, pl_vulkan_unwrap(gpu, color, nullptr, nullptr), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                            cur_buf.buf, 1, &region);
    const uint64_t copied_value = ++sem_value;
    // also wait for CUDA's previous batch (it reads cur_buf)
    bool ok = submit(cb, std::max(held_value, cuda_done_value), copied_value);
    const bool copy_submitted = ok;
    if (!copy_submitted)
        sem_value = held_value;   // copied_value will never be signalled

    // 4. CUDA: wait for the copy, run VFG, copy results to the shared output buffers, signal
    uint64_t cuda_value = copied_value;
    if (ok && cudaPush()) {
        CudaExtSemWaitParams wp = {};
        wp.params.fence.value = copied_value;
        CUresult r = a.cuWaitExternalSemaphoresAsync(&cu_sem, &wp, 1, cu_stream);
        if (generate && r == 0) {
            a.cuEventRecord(ev_start, cu_stream);
            NvCV_Status s = a.NvVFX_SetU32(effect, "ShotChange", shot_change ? 1 : 0);
            if (s == 0 && multiplier_loaded != multiplier) {
                s = a.NvVFX_SetU32(effect, "FrameMultiplier", unsigned(multiplier));
                multiplier_loaded = s == 0 ? multiplier : 0;
            }
            for (int i = 1; s == 0 && i <= held_gen; i++) {
                s = a.NvVFX_SetU32(effect, "FrameIndex", unsigned(i));
                if (s == 0) s = a.NvVFX_Run(effect, 1);
                if (s == 0 && a.cuMemcpyDtoDAsync(gen_buf[i - 1].dptr, out_dptr, buf_size, cu_stream) != 0)
                    s = -1;
            }
            a.cuEventRecord(ev_end, cu_stream);
            ev_pending = true;
            if (s != 0) {
                error = QStringLiteral("NVIDIA Video Frame Generation failed: %1").arg(nvErr(s));
                qCWarning(pcsVfg) << error;
                ok = false;
            }
            shot_change = false;
        }
        // this frame becomes the previous one
        if (r == 0)
            r = a.cuMemcpyDtoDAsync(prev_dptr, cur_buf.dptr, buf_size, cu_stream);
        CudaExtSemSignalParams sp = {};
        cuda_value = ++sem_value;
        sp.params.fence.value = cuda_value;
        if (a.cuSignalExternalSemaphoresAsync(&cu_sem, &sp, 1, cu_stream) != 0) {
            // Nothing will signal cuda_value; wait for CUDA ourselves and signal nothing.
            a.cuStreamSynchronize(cu_stream);
            --sem_value;
            cuda_value = copied_value;
            broken = true;
            ok = false;
        }
        cuda_done_value = cuda_value;
        cudaPop();
        if (r != 0)
            ok = false;
    } else {
        ok = false;
    }

    // 5. Vulkan: shared output buffers -> generated textures
    uint64_t gen_value = copy_submitted ? cuda_value : held_value;
    if (copy_submitted && generate && held_gen > 0) {
        VkCommandBuffer cb2 = nextCmd();
        if (ok) {
            for (int i = 0; i < held_gen; i++)
                vkCmdCopyBufferToImage_(cb2, gen_buf[i].buf, pl_vulkan_unwrap(gpu, gen_tex[i], nullptr, nullptr),
                                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        }
        gen_value = ++sem_value;
        if (!submit(cb2, cuda_value, gen_value)) {
            --sem_value;
            gen_value = cuda_value;
            ok = false;
        }
    }

    // 6. Hand the textures back to libplacebo
    struct pl_vulkan_release_params rp = {};
    rp.qf = VK_QUEUE_FAMILY_IGNORED;
    rp.semaphore.sem = sem;
    rp.tex = color;
    rp.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    rp.semaphore.value = copy_submitted ? copied_value : held_value;
    pl_vulkan_release_ex(gpu, &rp);
    for (int i = 0; i < held_gen; i++) {
        rp.tex = gen_tex[i];
        rp.layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        rp.semaphore.value = gen_value;
        pl_vulkan_release_ex(gpu, &rp);
    }

    have_prev = true;
    generated = (ok && generate) ? held_gen : 0;
    return true;
}

bool NvVfgFrameGen::presentTex(pl_renderer renderer, pl_tex tex, const pl_frame &target)
{
    const pl_tex tt = target.num_planes > 0 ? target.planes[0].texture : nullptr;
    if (!renderer || !tex || !color_valid || !tt || tt->params.w != width || tt->params.h != height)
        return false;
    pl_frame s = {};
    s.num_planes = 1;
    s.planes[0].texture = tex;
    s.planes[0].components = 4;
    s.planes[0].component_mapping[0] = PL_CHANNEL_R;
    s.planes[0].component_mapping[1] = PL_CHANNEL_G;
    s.planes[0].component_mapping[2] = PL_CHANNEL_B;
    s.planes[0].component_mapping[3] = PL_CHANNEL_A;
    s.repr = pl_color_repr_rgb;
    s.repr.alpha = PL_ALPHA_NONE;
    s.repr.bits.sample_depth = 8;
    s.repr.bits.color_depth = 8;
    s.color = target.color;
    s.crop = { 0.0f, 0.0f, float(width), float(height) };
    pl_frame t = target;
    t.crop = { 0.0f, 0.0f, float(width), float(height) };
    pl_render_params p = pl_render_fast_params;
    p.dither_params = &pl_dither_default_params;
    p.background_transparency = 0.0f;
    return pl_render_image(renderer, &s, &t, &p);
}

bool NvVfgFrameGen::presentGenerated(pl_renderer renderer, int index, const pl_frame &target)
{
    if (index < 1 || index > generated)
        return false;
    return presentTex(renderer, gen_tex[index - 1], target);
}

bool NvVfgFrameGen::presentReal(pl_renderer renderer, const pl_frame &target)
{
    return presentTex(renderer, color, target);
}
