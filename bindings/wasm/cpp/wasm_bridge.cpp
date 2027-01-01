#include "nie/analysis/image_analyzer.hpp"
#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"
#include "nie/core/pipeline.hpp"

#include <cstdint>
#include <cstring>

extern "C" {

int nie_wasm_process_rgba8(
    const uint8_t* in_rgba,
    uint32_t width,
    uint32_t height,
    int profile_id,
    float luma_denoise,
    float chroma_denoise,
    float exposure_ev,
    float shadow_recovery,
    float highlight_recovery,
    float temperature_shift,
    float tint_shift,
    float vibrance,
    float global_contrast,
    float sharpening,
    uint8_t* out_rgba
) {
    if (!in_rgba || !out_rgba || width == 0 || height == 0) return NIE_STATUS_INVALID_ARG;

    auto buf = nie::core::from_srgb_u8(in_rgba, width, height, true);
    const auto rep = nie::analysis::ImageAnalyzer::analyze(buf);
    NieEnhanceParams p = nie::analysis::ImageAnalyzer::recommend_params(
        rep, static_cast<NieProfile>(profile_id)
    );
    if (profile_id == NIE_PROFILE_ADVANCED) {
        p.luma_denoise = luma_denoise;
        p.chroma_denoise = chroma_denoise;
        p.exposure_ev = exposure_ev;
        p.shadow_recovery = shadow_recovery;
        p.highlight_recovery = highlight_recovery;
        p.temperature_shift = temperature_shift;
        p.tint_shift = tint_shift;
        p.vibrance = vibrance;
        p.global_contrast = global_contrast;
        p.sharpening = sharpening;
    }

    nie::core::ImageBuffer out_buf;
    nie::core::PipelineContext ctx;
    const NieStatus st = nie::core::EnhancementPipeline::run(buf, p, out_buf, ctx);
    if (st != NIE_STATUS_OK) return st;

    const auto bytes = nie::core::to_srgb_u8(out_buf);
    std::memcpy(out_rgba, bytes.data(), bytes.size());
    return NIE_STATUS_OK;
}

} // extern "C"
