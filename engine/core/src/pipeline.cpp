#include "nie/core/pipeline.hpp"
#include "nie/analysis/image_analyzer.hpp"
#include "nie/color/color_corrector.hpp"
#include "nie/deblurring/deblurrer.hpp"
#include "nie/denoising/denoiser.hpp"
#include "nie/exposure/exposure_corrector.hpp"
#include "nie/sharpening/sharpener.hpp"
#include "nie/upscaling/upscaler.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

namespace nie::core {

namespace {

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

NieStatus run_stages_on_buffer(
    const ImageBuffer& input,
    const NieEnhanceParams& params,
    const NieAnalysisReport& analysis,
    ImageBuffer& output,
    PipelineContext& ctx
) {
    ImageBuffer cur = input.clone();
    ImageBuffer next;

    // 1. Denoising
    {
        auto t0 = Clock::now();
        ctx.report_progress(0.15f, "denoising");
        const NieStatus st = denoising::Denoiser::apply(
            cur, next,
            params.luma_denoise,
            params.chroma_denoise,
            params.texture_preservation,
            params.use_nlm_denoising != 0,
            analysis.luma_noise_sigma,
            analysis.chroma_noise_sigma,
            ctx.cancelled
        );
        if (st != NIE_STATUS_OK) return st;
        ctx.timings.push_back({"denoising", ms_since(t0), (params.luma_denoise > 1e-3f || params.chroma_denoise > 1e-3f)});
        cur = std::move(next);
    }

    if (ctx.is_cancelled()) return NIE_STATUS_CANCELLED;

    // 2. Exposure & Dynamic Range
    {
        auto t0 = Clock::now();
        ctx.report_progress(0.35f, "exposure");
        const NieStatus st = exposure::ExposureCorrector::apply(
            cur, next,
            params.exposure_ev,
            params.shadow_recovery,
            params.highlight_recovery,
            params.local_tone_mapping,
            analysis.luma_noise_sigma,
            ctx.cancelled
        );
        if (st != NIE_STATUS_OK) return st;
        ctx.timings.push_back({"exposure", ms_since(t0), true});
        cur = std::move(next);
    }

    if (ctx.is_cancelled()) return NIE_STATUS_CANCELLED;

    // 3. Color & Contrast
    {
        auto t0 = Clock::now();
        ctx.report_progress(0.55f, "color_and_contrast");
        const NieStatus st = color::ColorCorrector::apply(cur, next, params, analysis, ctx.cancelled);
        if (st != NIE_STATUS_OK) return st;
        ctx.timings.push_back({"color_and_contrast", ms_since(t0), true});
        cur = std::move(next);
    }

    if (ctx.is_cancelled()) return NIE_STATUS_CANCELLED;

    // 4. Optional Conservative Deblurring
    {
        auto t0 = Clock::now();
        ctx.report_progress(0.70f, "deblurring");
        const NieStatus st = deblurring::Deblurrer::apply(
            cur, next, analysis, params.deblur_strength, ctx.cancelled
        );
        if (st != NIE_STATUS_OK) return st;
        ctx.timings.push_back({"deblurring", ms_since(t0), params.deblur_strength > 1e-3f});
        cur = std::move(next);
    }

    if (ctx.is_cancelled()) return NIE_STATUS_CANCELLED;

    // 5. Detail Preservation & Conservative Sharpening
    {
        auto t0 = Clock::now();
        ctx.report_progress(0.82f, "sharpening");
        const NieStatus st = sharpening::Sharpener::apply(
            cur, next,
            params.sharpening,
            params.halo_suppression,
            analysis.luma_noise_sigma * (1.0f - 0.6f * params.luma_denoise),
            ctx.cancelled
        );
        if (st != NIE_STATUS_OK) return st;
        ctx.timings.push_back({"sharpening", ms_since(t0), params.sharpening > 1e-3f});
        cur = std::move(next);
    }

    if (ctx.is_cancelled()) return NIE_STATUS_CANCELLED;

    // 6. Optional Upscaling (applied inside caller if tiled or directly here)
    output = std::move(cur);
    return NIE_STATUS_OK;
}

} // namespace

NieStatus EnhancementPipeline::run(
    const ImageBuffer& input,
    const NieEnhanceParams& params,
    ImageBuffer& output,
    PipelineContext& ctx
) {
    if (input.empty()) return NIE_STATUS_INVALID_ARG;
    if (ctx.is_cancelled()) return NIE_STATUS_CANCELLED;

    ctx.timings.clear();
    ctx.report_progress(0.05f, "analysis");
    auto t0 = Clock::now();
    const NieAnalysisReport analysis = analysis::ImageAnalyzer::analyze(input);
    ctx.timings.push_back({"analysis", ms_since(t0), true});

    if (ctx.is_cancelled()) return NIE_STATUS_CANCELLED;

    // Determine if tiled processing is needed (large images > 2048px or explicit tile_size)
    const uint32_t w = input.width();
    const uint32_t h = input.height();
    const uint32_t tile = (params.tile_size > 0) ? std::max<uint32_t>(128, params.tile_size) : 2048u;
    const uint32_t overlap = std::min<uint32_t>(tile / 4, params.tile_overlap > 0 ? params.tile_overlap : 32u);

    ImageBuffer base_enhanced;
    if (w <= tile && h <= tile) {
        const NieStatus st = run_stages_on_buffer(input, params, analysis, base_enhanced, ctx);
        if (st != NIE_STATUS_OK) return st;
    } else {
        // Memory-aware tiled processing with linear feather weights across overlaps
        base_enhanced = ImageBuffer(w, h, input.metadata.source_bit_depth, input.metadata.has_alpha);
        base_enhanced.metadata = input.metadata;
        std::vector<float> weight_acc(static_cast<size_t>(w) * h, 0.0f);

        const uint32_t step = (tile > overlap) ? (tile - overlap) : tile;
        for (uint32_t ty = 0; ty < h; ty += step) {
            for (uint32_t tx = 0; tx < w; tx += step) {
                if (ctx.is_cancelled()) return NIE_STATUS_CANCELLED;
                const uint32_t tw = std::min(tile, w - tx);
                const uint32_t th = std::min(tile, h - ty);
                ImageBuffer tile_in = input.crop(tx, ty, tw, th);
                ImageBuffer tile_out;
                PipelineContext tile_ctx;
                tile_ctx.cancelled.store(ctx.cancelled.load(std::memory_order_relaxed));
                const NieStatus st = run_stages_on_buffer(tile_in, params, analysis, tile_out, tile_ctx);
                if (st != NIE_STATUS_OK) return st;

                for (uint32_t ly = 0; ly < th; ++ly) {
                    const float wy = (th <= 1 || overlap == 0) ? 1.0f :
                        std::min({
                            ty > 0 ? static_cast<float>(ly + 1) / static_cast<float>(overlap) : 1.0f,
                            (ty + th < h) ? static_cast<float>(th - ly) / static_cast<float>(overlap) : 1.0f,
                            1.0f
                        });
                    for (uint32_t lx = 0; lx < tw; ++lx) {
                        const float wx = (tw <= 1 || overlap == 0) ? 1.0f :
                            std::min({
                                tx > 0 ? static_cast<float>(lx + 1) / static_cast<float>(overlap) : 1.0f,
                                (tx + tw < w) ? static_cast<float>(tw - lx) / static_cast<float>(overlap) : 1.0f,
                                1.0f
                            });
                        const float wt = std::max(1e-3f, wx * wy);
                        const float* tp = tile_out.pixel_ptr(lx, ly);
                        float* dp = base_enhanced.pixel_ptr(tx + lx, ty + ly);
                        for (int c = 0; c < 4; ++c) dp[c] += tp[c] * wt;
                        weight_acc[static_cast<size_t>(ty + ly) * w + (tx + lx)] += wt;
                    }
                }
            }
        }
        const size_t n = base_enhanced.pixel_count();
        float* dp = base_enhanced.data();
        for (size_t i = 0; i < n; ++i) {
            const float inv = (weight_acc[i] > 1e-6f) ? (1.0f / weight_acc[i]) : 1.0f;
            dp[i * 4 + 0] *= inv;
            dp[i * 4 + 1] *= inv;
            dp[i * 4 + 2] *= inv;
            dp[i * 4 + 3] *= inv;
        }
    }

    if (ctx.is_cancelled()) return NIE_STATUS_CANCELLED;

    // 6. Optional Upscaling
    if (params.upscale_factor > 1 && params.upscale_method != NIE_UPSCALE_NONE) {
        auto t_up = Clock::now();
        ctx.report_progress(0.92f, "upscaling");
        const NieStatus st = upscaling::Upscaler::apply(
            base_enhanced,
            output,
            params.upscale_factor,
            params.upscale_method,
            params.allow_generative_upscale != 0,
            params.onnx_model_path ? std::string(params.onnx_model_path) : std::string(),
            params.tile_size,
            params.tile_overlap,
            ctx.cancelled
        );
        ctx.timings.push_back({"upscaling", ms_since(t_up), true});
        if (st != NIE_STATUS_OK) return st;
    } else {
        output = std::move(base_enhanced);
    }

    ctx.report_progress(1.0f, "complete");
    return NIE_STATUS_OK;
}

} // namespace nie::core
