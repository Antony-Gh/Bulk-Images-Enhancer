#include "nie/analysis/image_analyzer.hpp"
#include "nie/color_management/color_space.hpp"
#include "nie/core/image_buffer.hpp"
#include "nie/core/metrics.hpp"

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

nie::core::ImageBuffer make_clean_gradient_and_edges(uint32_t w, uint32_t h) {
    nie::core::ImageBuffer img(w, h, 8, false);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            float* p = img.pixel_ptr(x, y);
            const float fx = static_cast<float>(x) / static_cast<float>(w);
            const float fy = static_cast<float>(y) / static_cast<float>(h);
            const bool checker = ((x / 16) + (y / 16)) % 2 == 0;
            const float base = 0.15f + 0.55f * (0.6f * fx + 0.4f * fy);
            const float edge = checker ? 0.12f : -0.08f;
            p[0] = nie::color_management::srgb_to_linear(std::clamp(base + edge, 0.0f, 1.0f));
            p[1] = nie::color_management::srgb_to_linear(std::clamp(base + edge * 0.9f, 0.0f, 1.0f));
            p[2] = nie::color_management::srgb_to_linear(std::clamp(base + edge * 0.8f, 0.0f, 1.0f));
            p[3] = 1.0f;
        }
    }
    return img;
}

} // namespace

int run_color_analysis_tests() {
    int failures = 0;

    // 1. sRGB <-> Linear <-> Lab <-> OKLab roundtrip accuracy
    for (float r : {0.0f, 0.05f, 0.25f, 0.5f, 0.85f, 1.0f}) {
        const float sr = nie::color_management::linear_to_srgb(r);
        const float lr = nie::color_management::srgb_to_linear(sr);
        if (!check(std::abs(lr - r) < 1e-4f, "sRGB roundtrip error too high")) ++failures;
    }

    const auto lab = nie::color_management::linear_rgb_to_lab(0.35f, 0.22f, 0.15f);
    const auto rgb = nie::color_management::lab_to_linear_rgb(lab);
    if (!check(std::abs(rgb.x - 0.35f) < 1e-3f && std::abs(rgb.y - 0.22f) < 1e-3f && std::abs(rgb.z - 0.15f) < 1e-3f,
               "Lab roundtrip accuracy")) {
        ++failures;
    }

    const auto ok = nie::color_management::linear_rgb_to_oklab(0.4f, 0.3f, 0.2f);
    const auto ok_rgb = nie::color_management::oklab_to_linear_rgb(ok);
    if (!check(std::abs(ok_rgb.x - 0.4f) < 1e-3f && std::abs(ok_rgb.y - 0.3f) < 1e-3f, "OKLab roundtrip")) {
        ++failures;
    }

    // 2. CIEDE2000 sanity: identical = 0, skin tone protection active
    const double de0 = nie::color_management::ciede2000(lab, lab);
    if (!check(de0 < 1e-6, "CIEDE2000 identical must be zero")) ++failures;

    const float skin_w = nie::color_management::skin_tone_weight(0.55f, 0.30f, 0.20f);
    const float blue_w = nie::color_management::skin_tone_weight(0.05f, 0.15f, 0.70f);
    if (!check(skin_w > 0.2f && blue_w < 0.05f, "Skin tone detector separates skin from blue")) ++failures;

    // 3. Clean image analysis -> already_clean == 1 and Natural recommendation is identity
    auto clean = make_clean_gradient_and_edges(128, 128);
    const auto clean_rep = nie::analysis::ImageAnalyzer::analyze(clean);
    if (!check(clean_rep.already_clean == 1, "Clean synthetic image should be marked already_clean")) ++failures;
    const auto nat_rec = nie::analysis::ImageAnalyzer::recommend_params(clean_rep, NIE_PROFILE_NATURAL);
    if (!check(nat_rec.luma_denoise == 0.0f && nat_rec.sharpening == 0.0f,
               "Natural mode on clean image should recommend zero denoise and zero sharpening")) {
        ++failures;
    }

    // 4. Noisy image analysis -> detects elevated noise sigma
    auto noisy = clean.clone();
    std::mt19937 rng(42);
    std::normal_distribution<float> dist(0.0f, 0.045f);
    for (size_t i = 0; i < noisy.pixel_count(); ++i) {
        float* p = noisy.data() + i * 4;
        for (int c = 0; c < 3; ++c) {
            const float s = nie::color_management::linear_to_srgb(p[c]) + dist(rng);
            p[c] = nie::color_management::srgb_to_linear(std::clamp(s, 0.0f, 1.0f));
        }
    }
    const auto noisy_rep = nie::analysis::ImageAnalyzer::analyze(noisy);
    if (!check(noisy_rep.already_clean == 0 && noisy_rep.luma_noise_sigma > 0.025f,
               "Noisy image must be detected with elevated luma_noise_sigma")) {
        ++failures;
    }

    std::cout << "Color & Analysis tests finished (" << failures << " failures)\n";
    return failures;
}
