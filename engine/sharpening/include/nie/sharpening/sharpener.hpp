#pragma once

#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"

#include <atomic>

namespace nie::sharpening {

/**
 * @brief Conservative structure-tensor masked and halo-clamped sharpening.
 * Distinguishes true structural edges from smooth bokeh and sensor noise.
 */
class Sharpener {
public:
    static NieStatus apply(
        const core::ImageBuffer& input,
        core::ImageBuffer& output,
        float strength,
        float halo_suppression,
        float noise_sigma,
        const std::atomic<bool>& cancelled
    );
};

} // namespace nie::sharpening
