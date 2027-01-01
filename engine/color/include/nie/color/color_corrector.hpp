#pragma once

#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"

#include <atomic>

namespace nie::color {

/**
 * @brief Color-managed white balance, cast neutralization, skin-protected vibrance, and natural contrast/gamma.
 */
class ColorCorrector {
public:
    static NieStatus apply(
        const core::ImageBuffer& input,
        core::ImageBuffer& output,
        const NieEnhanceParams& params,
        const NieAnalysisReport& analysis,
        const std::atomic<bool>& cancelled
    );
};

} // namespace nie::color
