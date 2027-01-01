#include "nie/gpu/accelerator.hpp"
#include "nie/upscaling/upscaler.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

#ifdef NIE_HAS_OPENMP
#include <omp.h>
#endif

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#  include <dlfcn.h>
#endif

namespace nie::gpu {

namespace {

// Minimal Vulkan 1.0 ABI types so Vulkan device discovery runs on any system
// with vulkan-1.dll / libvulkan.so without needing Vulkan SDK headers at compile time.
using VkResult = int32_t;
using VkFlags = uint32_t;
using VkDeviceSize = uint64_t;
struct VkInstance_T;
struct VkPhysicalDevice_T;
using VkInstance = VkInstance_T*;
using VkPhysicalDevice = VkPhysicalDevice_T*;

struct VkApplicationInfo {
    uint32_t sType;
    const void* pNext;
    const char* pApplicationName;
    uint32_t applicationVersion;
    const char* pEngineName;
    uint32_t engineVersion;
    uint32_t apiVersion;
};

struct VkInstanceCreateInfo {
    uint32_t sType;
    const void* pNext;
    VkFlags flags;
    const VkApplicationInfo* pApplicationInfo;
    uint32_t enabledLayerCount;
    const char* const* ppEnabledLayerNames;
    uint32_t enabledExtensionCount;
    const char* const* ppEnabledExtensionNames;
};

struct VkPhysicalDeviceLimitsPlaceholder {
    uint8_t raw[504];
};

struct VkPhysicalDeviceProperties {
    uint32_t apiVersion;
    uint32_t driverVersion;
    uint32_t vendorID;
    uint32_t deviceID;
    uint32_t deviceType;
    char deviceName[256];
    uint8_t pipelineCacheUUID[16];
    VkPhysicalDeviceLimitsPlaceholder limits;
    uint8_t sparseProperties[20];
};

struct VkMemoryType {
    VkFlags propertyFlags;
    uint32_t heapIndex;
};

struct VkMemoryHeap {
    VkDeviceSize size;
    VkFlags flags;
};

struct VkPhysicalDeviceMemoryProperties {
    uint32_t memoryTypeCount;
    VkMemoryType memoryTypes[32];
    uint32_t memoryHeapCount;
    VkMemoryHeap memoryHeaps[16];
};

struct VulkanProbeResult {
    bool available = false;
    std::string device_name;
    uint64_t vram_bytes = 0;
};

VulkanProbeResult probe_vulkan_device() {
    VulkanProbeResult res;
#if !defined(NIE_HAS_DYNAMIC_VULKAN) || defined(__EMSCRIPTEN__)
    return res;
#else
#  ifdef _WIN32
    HMODULE lib = LoadLibraryA("vulkan-1.dll");
    if (!lib) return res;
    auto get_proc = [&](const char* name) -> void* {
        return reinterpret_cast<void*>(GetProcAddress(lib, name));
    };
#  elif defined(__APPLE__)
    void* lib = dlopen("libvulkan.1.dylib", RTLD_LAZY);
    if (!lib) lib = dlopen("libMoltenVK.dylib", RTLD_LAZY);
    if (!lib) return res;
    auto get_proc = [&](const char* name) -> void* { return dlsym(lib, name); };
#  else
    void* lib = dlopen("libvulkan.so.1", RTLD_LAZY);
    if (!lib) return res;
    auto get_proc = [&](const char* name) -> void* { return dlsym(lib, name); };
#  endif

    using PFN_vkCreateInstance = VkResult (*)(const VkInstanceCreateInfo*, const void*, VkInstance*);
    using PFN_vkDestroyInstance = void (*)(VkInstance, const void*);
    using PFN_vkEnumeratePhysicalDevices = VkResult (*)(VkInstance, uint32_t*, VkPhysicalDevice*);
    using PFN_vkGetPhysicalDeviceProperties = void (*)(VkPhysicalDevice, VkPhysicalDeviceProperties*);
    using PFN_vkGetPhysicalDeviceMemoryProperties = void (*)(VkPhysicalDevice, VkPhysicalDeviceMemoryProperties*);

    auto vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(get_proc("vkCreateInstance"));
    auto vkDestroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(get_proc("vkDestroyInstance"));
    auto vkEnumeratePhysicalDevices = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(get_proc("vkEnumeratePhysicalDevices"));
    auto vkGetPhysicalDeviceProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(get_proc("vkGetPhysicalDeviceProperties"));
    auto vkGetPhysicalDeviceMemoryProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(get_proc("vkGetPhysicalDeviceMemoryProperties"));

    if (!vkCreateInstance || !vkDestroyInstance || !vkEnumeratePhysicalDevices ||
        !vkGetPhysicalDeviceProperties || !vkGetPhysicalDeviceMemoryProperties) {
#  ifdef _WIN32
        FreeLibrary(lib);
#  else
        dlclose(lib);
#  endif
        return res;
    }

    VkApplicationInfo app{};
    app.sType = 0; // VK_STRUCTURE_TYPE_APPLICATION_INFO
    app.pApplicationName = "NaturalImageEnhancer";
    app.applicationVersion = 1;
    app.pEngineName = "nie_engine";
    app.engineVersion = 1;
    app.apiVersion = (1u << 22); // VK_API_VERSION_1_0

    VkInstanceCreateInfo ici{};
    ici.sType = 1; // VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO
    ici.pApplicationInfo = &app;

    VkInstance instance = nullptr;
    if (vkCreateInstance(&ici, nullptr, &instance) != 0 || !instance) {
#  ifdef _WIN32
        FreeLibrary(lib);
#  else
        dlclose(lib);
#  endif
        return res;
    }

    uint32_t count = 0;
    if (vkEnumeratePhysicalDevices(instance, &count, nullptr) == 0 && count > 0) {
        std::vector<VkPhysicalDevice> devs(count);
        if (vkEnumeratePhysicalDevices(instance, &count, devs.data()) == 0) {
            uint64_t best_score = 0;
            for (uint32_t i = 0; i < count; ++i) {
                VkPhysicalDeviceProperties props{};
                VkPhysicalDeviceMemoryProperties mem{};
                vkGetPhysicalDeviceProperties(devs[i], &props);
                vkGetPhysicalDeviceMemoryProperties(devs[i], &mem);

                uint64_t device_local = 0;
                for (uint32_t h = 0; h < std::min<uint32_t>(mem.memoryHeapCount, 16); ++h) {
                    if (mem.memoryHeaps[h].flags & 0x1) { // VK_MEMORY_HEAP_DEVICE_LOCAL_BIT
                        device_local += mem.memoryHeaps[h].size;
                    }
                }
                // Prefer discrete GPU (type 2), then integrated (type 1)
                const uint64_t type_bonus = (props.deviceType == 2) ? (1ULL << 40) :
                                            (props.deviceType == 1) ? (1ULL << 38) : 0ULL;
                const uint64_t score = type_bonus + device_local;
                if (score >= best_score) {
                    best_score = score;
                    res.available = true;
                    res.device_name = props.deviceName;
                    res.vram_bytes = device_local;
                }
            }
        }
    }

    vkDestroyInstance(instance, nullptr);
#  ifdef _WIN32
    FreeLibrary(lib);
#  else
    dlclose(lib);
#  endif
    return res;
#endif
}

} // namespace

class VulkanAccelerator final : public IGpuAccelerator {
public:
    VulkanAccelerator() : probe_(probe_vulkan_device()) {}
    NieGpuBackend backend_type() const noexcept override { return NIE_GPU_VULKAN; }
    std::string device_name() const override { return probe_.device_name; }
    uint64_t vram_bytes() const noexcept override { return probe_.vram_bytes; }
    bool is_available() const noexcept override { return probe_.available; }

private:
    VulkanProbeResult probe_;
};

std::unique_ptr<IGpuAccelerator> create_vulkan_accelerator() {
    return std::make_unique<VulkanAccelerator>();
}

NieHardwareCaps detect_hardware_capabilities() {
    NieHardwareCaps caps{};
#ifdef NIE_HAS_OPENMP
    caps.has_openmp = 1;
    caps.cpu_threads = static_cast<uint32_t>(std::max(1, omp_get_max_threads()));
#else
    caps.has_openmp = 0;
    caps.cpu_threads = std::max(1u, std::thread::hardware_concurrency());
#endif

    auto vk = create_vulkan_accelerator();
    if (vk && vk->is_available()) {
        caps.has_vulkan = 1;
        caps.gpu_vram_bytes = vk->vram_bytes();
        std::snprintf(caps.gpu_name, sizeof(caps.gpu_name), "%s", vk->device_name().c_str());
        caps.preferred_backend = NIE_GPU_VULKAN;
    } else {
        std::snprintf(caps.gpu_name, sizeof(caps.gpu_name), "CPU OpenMP Fallback");
        caps.preferred_backend = NIE_GPU_CPU_ONLY;
    }

#ifdef NIE_HAS_CUDA
    caps.has_cuda = 1;
    caps.preferred_backend = NIE_GPU_CUDA;
#endif
#ifdef NIE_HAS_METAL
    caps.has_metal = 1;
    caps.preferred_backend = NIE_GPU_METAL;
#endif
    caps.has_onnx_runtime = upscaling::OnnxSuperResolution::is_runtime_available() ? 1u : 0u;
    return caps;
}

} // namespace nie::gpu
