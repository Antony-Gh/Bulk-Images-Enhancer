#pragma once

#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"

namespace nie::core {

/**
 * @brief Computes reference-based and perceptual image fidelity metrics.
 * Both buffers must share the same dimensions and linear-light RGBA32F representation.
 */
NieStatus compute_fidelity_metrics(
    const ImageBuffer& reference,
    const ImageBuffer& candidate,
    NieFidelityReport& report
);

} // namespace nie::core
