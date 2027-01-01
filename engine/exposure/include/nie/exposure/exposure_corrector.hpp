#pragma once

#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"

#include <atomic>

namespace nie::exposure {

/**
 * @brief Natural exposure, highlight chromaticity recovery, shadow lift, and halo-free local tone mapping.
 */
class ExposureCorrector {
public:
    static NieStatus apply(
        const core::ImageBuffer& input,
        core::ImageBuffer& output,
        float exposure_ev,
        float shadow_recovery,
        float highlight_recovery,
        float local_tone_mapping,
        float noise_floor_sigma,
        const std::atomic<bool>& cancelled
    );
};

} // namespace nie::exposure
