#pragma once

#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"

#include <atomic>

namespace nie::denoising {

/**
 * @brief Conservative, texture-preserving luminance & chrominance denoiser.
 *
 * Combines:
 *  1. Texture-mask computation (structure tensor + local variance) to shield hair, skin, fabric, and foliage.
 *  2. Separable/tiled Edge-Aware Joint Bilateral or Non-Local Means (NLM) denoising.
 *  3. 2D Haar Wavelet BayesShrink for independent chrominance & fine luminance noise suppression.
 */
class Denoiser {
public:
    static NieStatus apply(
        const core::ImageBuffer& input,
        core::ImageBuffer& output,
        float luma_strength,
        float chroma_strength,
        float texture_preservation,
        bool use_nlm,
        float estimated_luma_sigma,
        float estimated_chroma_sigma,
        const std::atomic<bool>& cancelled
    );
};

} // namespace nie::denoising
