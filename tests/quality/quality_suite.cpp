#include "nie/analysis/image_analyzer.hpp"
#include "nie/color_management/color_space.hpp"
#include "nie/core/image_buffer.hpp"
#include "nie/core/metrics.hpp"
#include "nie/core/nie_engine.h"
#include "nie/core/pipeline.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace {

using nie::color_management::linear_to_srgb;
using nie::color_management::srgb_to_linear;
using nie::core::ImageBuffer;

inline void set_srgb(ImageBuffer& img, uint32_t x, uint32_t y, float r, float g, float b) {
    float* p = img.pixel_ptr(x, y);
    p[0] = srgb_to_linear(std::clamp(r, 0.0f, 1.0f));
    p[1] = srgb_to_linear(std::clamp(g, 0.0f, 1.0f));
    p[2] = srgb_to_linear(std::clamp(b, 0.0f, 1.0f));
    p[3] = 1.0f;
}

ImageBuffer add_gaussian_noise(const ImageBuffer& src, float luma_sigma, float chroma_sigma, uint32_t seed) {
    ImageBuffer out = src.clone();
    std::mt19937 rng(seed);
    std::normal_distribution<float> nl(0.0f, luma_sigma);
    std::normal_distribution<float> nc(0.0f, chroma_sigma);
    for (size_t i = 0; i < out.pixel_count(); ++i) {
        float* p = out.data() + i * 4;
        const float y_n = nl(rng);
        for (int c = 0; c < 3; ++c) {
            const float s = linear_to_srgb(p[c]) + y_n + nc(rng);
            p[c] = srgb_to_linear(std::clamp(s, 0.0f, 1.0f));
        }
    }
    return out;
}

ImageBuffer make_portrait(uint32_t w, uint32_t h) {
    ImageBuffer img(w, h, 8, false);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            float r = 0.20f, g = 0.22f, b = 0.26f;
            const float dx = static_cast<float>(x) - w * 0.5f;
            const float dy = static_cast<float>(y) - h * 0.48f;
            const float d = std::hypot(dx / (w * 0.22f), dy / (h * 0.30f));
            if (d < 1.0f) {
                const float shade = 1.0f - 0.22f * d;
                const float pores = 0.015f * std::sin(x * 1.9f) * std::cos(y * 1.7f);
                r = 0.78f * shade + pores;
                g = 0.58f * shade + pores;
                b = 0.46f * shade + pores;
            }
            set_srgb(img, x, y, r, g, b);
        }
    }
    return img;
}

ImageBuffer make_landscape(uint32_t w, uint32_t h) {
    ImageBuffer img(w, h, 8, false);
    for (uint32_t y = 0; y < h; ++y) {
        const float fy = static_cast<float>(y) / h;
        for (uint32_t x = 0; x < w; ++x) {
            const float fx = static_cast<float>(x) / w;
            float r = 0.24f + 0.32f * fy, g = 0.45f + 0.28f * fy, b = 0.76f + 0.08f * fy;
            const float ridge = 0.52f + 0.10f * std::sin(fx * 6.5f);
            if (fy > ridge) {
                r = 0.22f + 0.05f * std::sin(fx * 35.0f);
                g = 0.36f + 0.08f * std::cos(fy * 40.0f);
                b = 0.20f;
            }
            set_srgb(img, x, y, r, g, b);
        }
    }
    return img;
}

ImageBuffer make_architecture(uint32_t w, uint32_t h) {
    ImageBuffer img(w, h, 8, false);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            const bool frame = (x % 24 < 3) || (y % 32 < 3);
            const float base = frame ? 0.72f : 0.30f;
            set_srgb(img, x, y, base, base * 0.98f, base * 0.95f);
        }
    }
    return img;
}

ImageBuffer make_text_document(uint32_t w, uint32_t h) {
    ImageBuffer img(w, h, 8, false);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            const bool margin = (x < 12 || x >= w - 12 || y < 12 || y >= h - 12);
            const bool line = !margin && ((y % 18 >= 4 && y % 18 <= 8) && (x % 11 < 7));
            const float v = line ? 0.10f : 0.92f;
            set_srgb(img, x, y, v, v, v);
        }
    }
    return img;
}

ImageBuffer make_night(uint32_t w, uint32_t h) {
    ImageBuffer img(w, h, 8, false);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            float r = 0.04f, g = 0.05f, b = 0.09f;
            const float d1 = std::hypot(static_cast<float>(x) - w * 0.3f, static_cast<float>(y) - h * 0.4f);
            if (d1 < 18.0f) {
                const float glow = std::pow(1.0f - d1 / 18.0f, 2.0f);
                r += 0.92f * glow; g += 0.72f * glow; b += 0.38f * glow;
            }
            set_srgb(img, x, y, r, g, b);
        }
    }
    return img;
}

ImageBuffer make_low_light(uint32_t w, uint32_t h) {
    ImageBuffer img = make_landscape(w, h);
    for (size_t i = 0; i < img.pixel_count(); ++i) {
        float* p = img.data() + i * 4;
        p[0] *= 0.20f; p[1] *= 0.20f; p[2] *= 0.20f;
    }
    return img;
}

ImageBuffer make_foliage(uint32_t w, uint32_t h) {
    ImageBuffer img(w, h, 8, false);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            const float leaf = 0.14f * std::sin(x * 0.75f) * std::cos(y * 0.85f)
                             + 0.08f * std::sin((x + y) * 1.2f);
            set_srgb(img, x, y, 0.22f + leaf * 0.5f, 0.44f + leaf, 0.18f + leaf * 0.4f);
        }
    }
    return img;
}

ImageBuffer make_product(uint32_t w, uint32_t h) {
    ImageBuffer img(w, h, 8, false);
    for (uint32_t y = 0; y < h; ++y) {
        const float fy = static_cast<float>(y) / h;
        for (uint32_t x = 0; x < w; ++x) {
            float r = 0.82f - 0.10f * fy, g = 0.82f - 0.10f * fy, b = 0.84f - 0.10f * fy;
            if (x > w / 3 && x < (2 * w) / 3 && y > h / 4 && y < (3 * h) / 4) {
                const float sheen = 0.18f * std::exp(-std::pow((static_cast<float>(x) - w * 0.45f) / 14.0f, 2.0f));
                r = 0.28f + sheen; g = 0.30f + sheen; b = 0.35f + sheen;
            }
            set_srgb(img, x, y, r, g, b);
        }
    }
    return img;
}

ImageBuffer make_fine_textures(uint32_t w, uint32_t h) {
    ImageBuffer img(w, h, 8, false);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            const float weave = 0.12f * std::sin(x * 1.5f) + 0.12f * std::cos(y * 1.5f);
            set_srgb(img, x, y, 0.48f + weave, 0.44f + weave * 0.9f, 0.40f + weave * 0.8f);
        }
    }
    return img;
}

ImageBuffer make_jpeg_compressed_sim(const ImageBuffer& ref) {
    // Simulated 8x8 DCT block quantization + mild chroma subsampling artifact
    ImageBuffer out = ref.clone();
    const uint32_t w = ref.width(), h = ref.height();
    for (uint32_t by = 0; by + 7 < h; by += 8) {
        for (uint32_t bx = 0; bx + 7 < w; bx += 8) {
            float sr = 0, sg = 0, sb = 0;
            for (uint32_t dy = 0; dy < 8; ++dy) {
                for (uint32_t dx = 0; dx < 8; ++dx) {
                    const float* p = ref.pixel_ptr(bx + dx, by + dy);
                    sr += linear_to_srgb(p[0]);
                    sg += linear_to_srgb(p[1]);
                    sb += linear_to_srgb(p[2]);
                }
            }
            sr /= 64.0f; sg /= 64.0f; sb /= 64.0f;
            for (uint32_t dy = 0; dy < 8; ++dy) {
                for (uint32_t dx = 0; dx < 8; ++dx) {
                    const float* p = ref.pixel_ptr(bx + dx, by + dy);
                    const float r = 0.72f * linear_to_srgb(p[0]) + 0.28f * sr;
                    const float g = 0.72f * linear_to_srgb(p[1]) + 0.28f * sg;
                    const float b = 0.72f * linear_to_srgb(p[2]) + 0.28f * sb;
                    set_srgb(out, bx + dx, by + dy, r, g, b);
                }
            }
        }
    }
    return out;
}

struct CategoryCase {
    std::string name;
    ImageBuffer reference;
    ImageBuffer input;
    bool expect_clean_passthrough;
    bool check_denoise_gain;
};

} // namespace

int main() {
    constexpr uint32_t W = 160;
    constexpr uint32_t H = 160;

    std::vector<CategoryCase> cases;
    {
        auto p = make_portrait(W, H);
        cases.push_back({"01_Portrait_Clean", p, p, true, false});
    }
    {
        auto l = make_landscape(W, H);
        cases.push_back({"02_Landscape_Clean", l, l, true, false});
    }
    {
        auto a = make_architecture(W, H);
        cases.push_back({"03_Architecture_Clean", a, a, true, false});
    }
    {
        auto t = make_text_document(W, H);
        cases.push_back({"04_Text_Document", t, t, true, false});
    }
    {
        auto n = make_night(W, H);
        cases.push_back({"05_Night_Noisy", n, add_gaussian_noise(n, 0.032f, 0.022f, 101), false, true});
    }
    {
        auto ll = make_low_light(W, H);
        cases.push_back({"06_LowLight_Noisy", ll, add_gaussian_noise(ll, 0.030f, 0.020f, 202), false, true});
    }
    {
        auto f = make_foliage(W, H);
        cases.push_back({"07_Nature_Foliage", f, f, true, false});
    }
    {
        auto pr = make_product(W, H);
        cases.push_back({"08_Product_Clean", pr, pr, true, false});
    }
    {
        auto ft = make_fine_textures(W, H);
        cases.push_back({"09_Fine_Textures", ft, ft, true, false});
    }
    {
        auto a = make_architecture(W, H);
        cases.push_back({"10_JPEG_Compressed", a, make_jpeg_compressed_sim(a), false, false});
    }

    std::cout << "Natural Image Enhancer — 11-Category Quality & Regression Suite\n";
    std::cout << std::left << std::setw(24) << "Category"
              << std::setw(10) << "PSNR(dB)"
              << std::setw(9) << "SSIM"
              << std::setw(9) << "MS-SSIM"
              << std::setw(9) << "dE2000"
              << std::setw(8) << "EPI"
              << std::setw(9) << "TexRat"
              << std::setw(8) << "NoiseR"
              << "Status\n";
    std::cout << std::string(96, '-') << "\n";

    int failures = 0;

    for (const auto& c : cases) {
        const auto rep = nie::analysis::ImageAnalyzer::analyze(c.input);
        const auto nat = nie::analysis::ImageAnalyzer::recommend_params(rep, NIE_PROFILE_NATURAL);
        ImageBuffer out;
        nie::core::PipelineContext ctx;
        const NieStatus st = nie::core::EnhancementPipeline::run(c.input, nat, out, ctx);
        if (st != NIE_STATUS_OK) {
            std::cerr << "FAIL: pipeline error on " << c.name << "\n";
            ++failures;
            continue;
        }

        NieFidelityReport fid{};
        nie::core::compute_fidelity_metrics(c.reference, out, fid);
        bool ok = true;

        if (c.expect_clean_passthrough) {
            if (fid.ssim < 0.99 || fid.delta_e_2000_mean > 0.5) ok = false;
        }
        if (c.check_denoise_gain) {
            NieFidelityReport raw_fid{};
            nie::core::compute_fidelity_metrics(c.reference, c.input, raw_fid);
            if (fid.ssim <= raw_fid.ssim || fid.psnr_db <= raw_fid.psnr_db) ok = false;
        }
        if (!ok) ++failures;

        std::cout << std::left << std::setw(24) << c.name
                  << std::fixed << std::setprecision(2) << std::setw(10) << fid.psnr_db
                  << std::setprecision(4) << std::setw(9) << fid.ssim
                  << std::setw(9) << fid.ms_ssim
                  << std::setprecision(3) << std::setw(9) << fid.delta_e_2000_mean
                  << std::setw(8) << fid.edge_preservation_index
                  << std::setw(9) << fid.texture_preservation_ratio
                  << std::setw(8) << fid.noise_reduction_ratio
                  << (ok ? "PASS" : "FAIL") << "\n";
    }

    // Category 11: High-Resolution 1024x1024 Tiled vs Untiled seam consistency
    {
        auto hires = make_landscape(1024, 1024);
        NieEnhanceParams tiled_p = nie_default_params(NIE_PROFILE_BALANCED);
        tiled_p.tile_size = 256;
        tiled_p.tile_overlap = 32;
        NieEnhanceParams full_p = tiled_p;
        full_p.tile_size = 2048;

        ImageBuffer tiled_out, full_out;
        nie::core::PipelineContext c1, c2;
        nie::core::EnhancementPipeline::run(hires, tiled_p, tiled_out, c1);
        nie::core::EnhancementPipeline::run(hires, full_p, full_out, c2);

        NieFidelityReport fid{};
        nie::core::compute_fidelity_metrics(full_out, tiled_out, fid);
        const bool ok = fid.ssim >= 0.985;
        if (!ok) ++failures;

        std::cout << std::left << std::setw(24) << "11_HiRes_1024_Tiled"
                  << std::fixed << std::setprecision(2) << std::setw(10) << fid.psnr_db
                  << std::setprecision(4) << std::setw(9) << fid.ssim
                  << std::setw(9) << fid.ms_ssim
                  << std::setprecision(3) << std::setw(9) << fid.delta_e_2000_mean
                  << std::setw(8) << fid.edge_preservation_index
                  << std::setw(9) << fid.texture_preservation_ratio
                  << std::setw(8) << fid.noise_reduction_ratio
                  << (ok ? "PASS" : "FAIL") << "\n";
    }

    std::cout << std::string(96, '-') << "\n";
    if (failures == 0) {
        std::cout << "QUALITY_SUITE_PASSED (11/11 categories verified)\n";
        return 0;
    }
    std::cerr << "QUALITY_SUITE_FAILED (" << failures << " failures)\n";
    return 1;
}
