#pragma once

#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"

namespace nie::analysis {

class ImageAnalyzer {
public:
    /**
     * @brief Performs comprehensive non-destructive pre-processing analysis.
     * Evaluates dynamic range, noise floor (luma & chroma), exposure/clipping,
     * color cast, edge/texture distribution, and blur characteristics.
     */
    static NieAnalysisReport analyze(const core::ImageBuffer& img);

    /**
     * @brief Derives conservative, image-adaptive parameters for the selected profile.
     * If the image is already clean and well-exposed, Natural mode returns near-identity parameters.
     */
    static NieEnhanceParams recommend_params(const NieAnalysisReport& report, NieProfile profile);
};

} // namespace nie::analysis
