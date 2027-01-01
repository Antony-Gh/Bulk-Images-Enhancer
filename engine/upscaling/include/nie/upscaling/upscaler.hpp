#pragma once

#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"

#include <atomic>
#include <string>

namespace nie::upscaling {

/**
 * @brief Faithful conventional/edge-directed upscaling and optional tiled ONNX Runtime super-resolution.
 */
class Upscaler {
public:
    static NieStatus apply(
        const core::ImageBuffer& input,
        core::ImageBuffer& output,
        uint8_t factor,
        NieUpscaleMethod method,
        bool allow_generative,
        const std::string& onnx_model_path,
        uint32_t tile_size,
        uint32_t tile_overlap,
        const std::atomic<bool>& cancelled
    );
};

class OnnxSuperResolution {
public:
    static bool is_runtime_available();
    static NieStatus upscale_tiled(
        const core::ImageBuffer& input,
        core::ImageBuffer& output,
        uint8_t factor,
        const std::string& model_path,
        uint32_t tile_size,
        uint32_t tile_overlap,
        const std::atomic<bool>& cancelled
    );
};

} // namespace nie::upscaling
