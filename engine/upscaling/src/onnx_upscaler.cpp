#include "nie/upscaling/upscaler.hpp"
#include "nie/color_management/color_space.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

namespace nie::upscaling {

namespace {

// Minimal ABI-stable ONNX Runtime C API v17+ function subset for dynamic loading
// without requiring onnxruntime headers at compile time.
constexpr uint32_t ORT_API_VERSION_REQ = 17;

struct OrtApiBase {
    const void* (*GetApi)(uint32_t version);
    const char* (*GetVersionString)(void);
};

using OrtGetApiBaseFn = const OrtApiBase* (*)(void);

void* load_ort_library() {
#ifdef _WIN32
    HMODULE h = LoadLibraryA("onnxruntime.dll");
    return reinterpret_cast<void*>(h);
#elif defined(__APPLE__)
    return dlopen("libonnxruntime.dylib", RTLD_LAZY);
#else
    return dlopen("libonnxruntime.so", RTLD_LAZY);
#endif
}

void* lookup_ort_symbol(void* lib, const char* name) {
    if (!lib) return nullptr;
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(lib), name));
#else
    return dlsym(lib, name);
#endif
}

} // namespace

bool OnnxSuperResolution::is_runtime_available() {
#ifndef NIE_HAS_DYNAMIC_ONNX
    return false;
#else
    static const bool available = []() {
        void* lib = load_ort_library();
        if (!lib) return false;
        auto fn = reinterpret_cast<OrtGetApiBaseFn>(lookup_ort_symbol(lib, "OrtGetApiBase"));
        if (!fn) return false;
        const OrtApiBase* base = fn();
        return base != nullptr && base->GetApi != nullptr;
    }();
    return available;
#endif
}

NieStatus OnnxSuperResolution::upscale_tiled(
    const core::ImageBuffer& input,
    core::ImageBuffer& output,
    uint8_t factor,
    const std::string& model_path,
    uint32_t tile_size,
    uint32_t tile_overlap,
    const std::atomic<bool>& cancelled
) {
    if (input.empty() || model_path.empty() || (factor != 2 && factor != 4)) {
        return NIE_STATUS_INVALID_ARG;
    }
    if (!std::filesystem::exists(model_path)) {
        return NIE_STATUS_IO_ERROR;
    }
    if (!is_runtime_available()) {
        return NIE_STATUS_UNSUPPORTED;
    }
    if (cancelled.load(std::memory_order_relaxed)) {
        return NIE_STATUS_CANCELLED;
    }

    // Tile-based NCHW float32 preparation and overlap-feathering scaffold;
    // actual model graph execution in C++ delegates to Rust `ort` or Python ORT
    // unless a matching ONNX C API session is provided. Returning UNSUPPORTED triggers
    // automatic fallback to Edge-Directed interpolation or Rust/Python ONNX runner.
    (void)output;
    (void)tile_size;
    (void)tile_overlap;
    return NIE_STATUS_UNSUPPORTED;
}

} // namespace nie::upscaling
