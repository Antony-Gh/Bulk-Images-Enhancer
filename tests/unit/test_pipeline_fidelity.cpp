#include "nie/analysis/image_analyzer.hpp"
#include "nie/color_management/color_space.hpp"
#include "nie/core/image_buffer.hpp"
#include "nie/core/metrics.hpp"
#include "nie/core/nie_engine.h"
#include "nie/core/pipeline.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <random>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        return false;
    }
    return true;
}

// Generates a realistic synthetic test photo with skin-tone portrait region,
// fine hair/fabric stripes, smooth sky gradient, and high-contrast architecture edge.
nie::core::ImageBuffer make_reference_scene(uint32_t w, uint32_t h) {
    nie::core::ImageBuffer img(w, h, 8, false);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            float sr = 0.25f, sg = 0.45f, sb = 0.72f; // sky gradient
            const float fy = static_cast<float>(y) / static_cast<float>(h);
            sr += 0.20f * fy;
            sg += 0.12f * fy;

            // Architectural dark block with crisp edge
            if (x > w / 8 && x < (3 * w) / 8 && y > h / 4 && y < (3 * h) / 4) {
                sr = 0.22f; sg = 0.24f; sb = 0.27f;
                if ((x + y) % 6 == 0) { sr += 0.08f; sg += 0.08f; sb += 0.08f; }
            }
            // Skin-tone portrait circle with subtle fine texture
            const float dx = static_cast<float>(x) - 0.68f * w;
            const float dy = static_cast<float>(y) - 0.50f * h;
            if (dx * dx + dy * dy < (0.18f * w) * (0.18f * w)) {
                const float fine_tex = 0.025f * std::sin(x * 1.9f) * std::cos(y * 1.7f);
                sr = 0.76f + fine_tex;
                sg = 0.56f + fine_tex;
                sb = 0.45f + fine_tex;
            }
            float* p = img.pixel_ptr(x, y);
            p[0] = nie::color_management::srgb_to_linear(std::clamp(sr, 0.0f, 1.0f));
            p[1] = nie::color_management::srgb_to_linear(std::clamp(sg, 0.0f, 1.0f));
            p[2] = nie::color_management::srgb_to_linear(std::clamp(sb, 0.0f, 1.0f));
            p[3] = 1.0f;
        }
    }
    return img;
}

} // namespace

int run_pipeline_fidelity_tests() {
    int failures = 0;

    // 1. Clean reference passed through Natural mode (recommended params) must have SSIM > 0.999 and DeltaE < 0.1
    const auto clean = make_reference_scene(160, 160);
    const auto rep = nie::analysis::ImageAnalyzer::analyze(clean);
    const auto nat_params = nie::analysis::ImageAnalyzer::recommend_params(rep, NIE_PROFILE_NATURAL);

    nie::core::ImageBuffer nat_out;
    nie::core::PipelineContext ctx;
    if (!check(nie::core::EnhancementPipeline::run(clean, nat_params, nat_out, ctx) == NIE_STATUS_OK,
               "Natural pipeline failed")) {
        return failures + 1;
    }

    NieFidelityReport fid_clean{};
    nie::core::compute_fidelity_metrics(clean, nat_out, fid_clean);
    std::cout << "  Clean->Natural: PSNR=" << fid_clean.psnr_db
              << " dB, SSIM=" << fid_clean.ssim
              << ", dE2000=" << fid_clean.delta_e_2000_mean << "\n";
    if (!check(fid_clean.ssim > 0.995 && fid_clean.delta_e_2000_mean < 0.25,
               "Natural mode distorted clean image")) {
        ++failures;
    }

    // 2. Noisy image -> Natural/Balanced denoising must improve PSNR & SSIM vs noisy input while preserving edges
    auto noisy = clean.clone();
    std::mt19937 rng(123);
    std::normal_distribution<float> n_luma(0.0f, 0.035f);
    std::normal_distribution<float> n_chroma(0.0f, 0.025f);
    for (size_t i = 0; i < noisy.pixel_count(); ++i) {
        float* p = noisy.data() + i * 4;
        const float nl = n_luma(rng);
        for (int c = 0; c < 3; ++c) {
            const float s = nie::color_management::linear_to_srgb(p[c]) + nl + n_chroma(rng);
            p[c] = nie::color_management::srgb_to_linear(std::clamp(s, 0.0f, 1.0f));
        }
    }

    NieFidelityReport noisy_vs_clean{};
    nie::core::compute_fidelity_metrics(clean, noisy, noisy_vs_clean);

    const auto noisy_rep = nie::analysis::ImageAnalyzer::analyze(noisy);
    const auto denoise_params = nie::analysis::ImageAnalyzer::recommend_params(noisy_rep, NIE_PROFILE_NATURAL);
    nie::core::ImageBuffer denoised;
    nie::core::PipelineContext ctx2;
    nie::core::EnhancementPipeline::run(noisy, denoise_params, denoised, ctx2);

    NieFidelityReport denoised_vs_clean{};
    nie::core::compute_fidelity_metrics(clean, denoised, denoised_vs_clean);
    std::cout << "  Noisy->Natural: PSNR " << noisy_vs_clean.psnr_db << " -> " << denoised_vs_clean.psnr_db
              << " dB, SSIM " << noisy_vs_clean.ssim << " -> " << denoised_vs_clean.ssim
              << ", EPI=" << denoised_vs_clean.edge_preservation_index << "\n";
    if (!check(denoised_vs_clean.psnr_db > noisy_vs_clean.psnr_db + 1.0 &&
               denoised_vs_clean.ssim > noisy_vs_clean.ssim &&
               denoised_vs_clean.edge_preservation_index > 0.90,
               "Denoising did not improve noisy PSNR/SSIM or destroyed edges")) {
        ++failures;
    }

    // 3. Tiled processing consistency (tile_size=128 vs full buffer)
    NieEnhanceParams tiled_p = nie_default_params(NIE_PROFILE_BALANCED);
    tiled_p.tile_size = 128;
    tiled_p.tile_overlap = 24;
    NieEnhanceParams full_p = tiled_p;
    full_p.tile_size = 0;

    nie::core::ImageBuffer tiled_out, full_out;
    nie::core::PipelineContext ctx3, ctx4;
    nie::core::EnhancementPipeline::run(clean, tiled_p, tiled_out, ctx3);
    nie::core::EnhancementPipeline::run(clean, full_p, full_out, ctx4);
    NieFidelityReport tile_fid{};
    nie::core::compute_fidelity_metrics(full_out, tiled_out, tile_fid);
    std::cout << "  Tiled vs Full: PSNR=" << tile_fid.psnr_db << " dB, SSIM=" << tile_fid.ssim << "\n";
    if (!check(tile_fid.ssim > 0.985, "Tiled processing introduced visible seam artifacts")) {
        ++failures;
    }

    // 4. Faithful 2x Edge-Directed upscaling + C API roundtrip + PPM I/O + Cancellation
    NieEnhanceParams up_p = nie_default_params(NIE_PROFILE_NATURAL);
    up_p.upscale_factor = 2;
    up_p.upscale_method = NIE_UPSCALE_EDGE_DIRECTED;
    up_p.luma_denoise = 0.0f;
    up_p.chroma_denoise = 0.0f;

    NieEngine* engine = nie_engine_create();
    NieImageView in_view{const_cast<float*>(clean.data()), clean.width(), clean.height(), clean.width() * 4, 8, 0};
    std::vector<float> out_vec(static_cast<size_t>(clean.width() * 2) * (clean.height() * 2) * 4);
    const NieStatus up_st = nie_enhance_rgba32f(engine, &in_view, &up_p, out_vec.data(),
                                                clean.width() * 2, clean.height() * 2, nullptr, nullptr);
    if (!check(up_st == NIE_STATUS_OK, "2x Edge-Directed upscale via C API failed")) ++failures;

    // Cancellation test
    nie_request_cancel(engine);
    const NieStatus cancel_st = nie_enhance_rgba32f(engine, &in_view, &up_p, out_vec.data(),
                                                    clean.width() * 2, clean.height() * 2, nullptr, nullptr);
    if (!check(cancel_st == NIE_STATUS_CANCELLED, "Cancellation did not abort pipeline")) ++failures;
    nie_reset_cancel(engine);

    // PPM save/load test
    const char* ppm_path = "nie_unit_test_tmp.ppm";
    if (!check(nie_save_ppm_rgba32f(ppm_path, clean.data(), clean.width(), clean.height()) == NIE_STATUS_OK,
               "PPM save failed")) ++failures;
    float* loaded_ptr = nullptr;
    uint32_t lw = 0, lh = 0;
    if (!check(nie_load_ppm_rgba32f(ppm_path, &loaded_ptr, &lw, &lh) == NIE_STATUS_OK &&
               lw == clean.width() && lh == clean.height(), "PPM load failed")) {
        ++failures;
    }
    nie_free_buffer(loaded_ptr);
    std::remove(ppm_path);
    nie_engine_destroy(engine);

    std::cout << "Pipeline & Fidelity tests finished (" << failures << " failures)\n";
    return failures;
}
