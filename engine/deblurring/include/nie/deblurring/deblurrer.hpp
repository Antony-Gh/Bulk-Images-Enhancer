#pragma once

#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"

#include <atomic>

namespace nie::deblurring {

/**
 * @brief Conservative regularized Richardson-Lucy deconvolution for mild optical/defocus/motion blur.
 * Only activates when analysis provides sufficient evidence of recoverable blur and adequate SNR.
 */
class Deblurrer {
public:
    static NieStatus apply(
        const core::ImageBuffer& input,
        core::ImageBuffer& output,
        const NieAnalysisReport& analysis,
        float strength,
        const std::atomic<bool>& cancelled
    );
};

} // namespace nie::deblurring
