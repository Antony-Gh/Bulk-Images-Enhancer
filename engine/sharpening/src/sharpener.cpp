#include "nie/sharpening/sharpener.hpp"
#include "nie/color_management/color_space.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace nie::sharpening {

NieStatus Sharpener::apply(
    const core::ImageBuffer& input,
    core::ImageBuffer& output,
    float strength,
    float halo_suppression,
    float noise_sigma,
    const std::atomic<bool>& cancelled
) {
    if (input.empty()) return NIE_STATUS_INVALID_ARG;
    output = input.clone();

    strength = std::clamp(strength, 0.0f, 1.0f);
    halo_suppression = std::clamp(halo_suppression, 0.0f, 1.0f);
    if (strength <= 0.001f || input.width() < 5 || input.height() < 5) {
        return NIE_STATUS_OK;
    }

    const uint32_t w = input.width();
    const uint32_t h = input.height();
    const size_t n = input.pixel_count();
    const float* src = input.data();
    float* dst = output.data();

    // Operate on perceptual sRGB luminance so sharpening matches human contrast sensitivity
    std::vector<float> luma(n);
    #pragma omp parallel for schedule(static) if(n > 65536)
    for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
        const size_t idx = static_cast<size_t>(i) * 4;
        const float sr = color_management::linear_to_srgb(src[idx + 0]);
        const float sg = color_management::linear_to_srgb(src[idx + 1]);
        const float sb = color_management::linear_to_srgb(src[idx + 2]);
        luma[static_cast<size_t>(i)] = 0.2126f * sr + 0.7152f * sg + 0.0722f * sb;
    }

    if (cancelled.load(std::memory_order_relaxed)) return NIE_STATUS_CANCELLED;

    // 5-tap separable Gaussian blur (sigma ~ 1.0)
    constexpr float k[5] = {0.06136f, 0.24477f, 0.38774f, 0.24477f, 0.06136f};
    std::vector<float> tmp(n), blur(n);

    #pragma omp parallel for schedule(static) if(h > 64)
    for (int32_t y = 0; y < static_cast<int32_t>(h); ++y) {
        for (int32_t x = 0; x < static_cast<int32_t>(w); ++x) {
            float s = 0.0f;
            for (int d = -2; d <= 2; ++d) {
                const int nx = std::clamp(x + d, 0, static_cast<int>(w) - 1);
                s += k[d + 2] * luma[static_cast<size_t>(y) * w + nx];
            }
            tmp[static_cast<size_t>(y) * w + x] = s;
        }
    }

    #pragma omp parallel for schedule(static) if(h > 64)
    for (int32_t y = 0; y < static_cast<int32_t>(h); ++y) {
        for (int32_t x = 0; x < static_cast<int32_t>(w); ++x) {
            float s = 0.0f;
            for (int d = -2; d <= 2; ++d) {
                const int ny = std::clamp(y + d, 0, static_cast<int>(h) - 1);
                s += k[d + 2] * tmp[static_cast<size_t>(ny) * w + x];
            }
            blur[static_cast<size_t>(y) * w + x] = s;
        }
    }

    if (cancelled.load(std::memory_order_relaxed)) return NIE_STATUS_CANCELLED;

    // Conservative noise gate + neighborhood min/max overshoot clamping (prevents halo artifacts)
    const float noise_gate = std::max(0.010f, noise_sigma * 2.2f);
    const float max_gain = strength * 0.85f; // Conservative ceiling

    #pragma omp parallel for schedule(static) if(h > 64)
    for (int32_t y = 1; y < static_cast<int32_t>(h) - 1; ++y) {
        for (int32_t x = 1; x < static_cast<int32_t>(w) - 1; ++x) {
            const size_t c = static_cast<size_t>(y) * w + x;
            const float center = luma[c];
            const float detail = center - blur[c];

            // Coring: ignore tiny fluctuations below noise floor
            const float abs_d = std::abs(detail);
            if (abs_d <= noise_gate * 0.5f) continue;

            // Smooth noise gate ramp + highlight/shadow protection
            const float gate_w = std::clamp((abs_d - noise_gate * 0.5f) / noise_gate, 0.0f, 1.0f);
            const float mid_w = 1.0f - std::pow(2.0f * center - 1.0f, 4.0f);

            // Local 3x3 bounds for overshoot-free halo suppression
            float local_min = center, local_max = center;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const float v = luma[static_cast<size_t>(y + dy) * w + (x + dx)];
                    local_min = std::min(local_min, v);
                    local_max = std::max(local_max, v);
                }
            }

            float sharpened = center + detail * max_gain * gate_w * std::max(0.2f, mid_w);
            const float margin = (1.0f - halo_suppression) * 0.08f;
            sharpened = std::clamp(sharpened, local_min - margin, local_max + margin);
            sharpened = std::clamp(sharpened, 0.0f, 1.0f);

            const float scale = (center > 1e-4f) ? (sharpened / center) : 1.0f;
            const size_t idx = c * 4;
            const float sr = std::clamp(color_management::linear_to_srgb(src[idx + 0]) * scale, 0.0f, 1.0f);
            const float sg = std::clamp(color_management::linear_to_srgb(src[idx + 1]) * scale, 0.0f, 1.0f);
            const float sb = std::clamp(color_management::linear_to_srgb(src[idx + 2]) * scale, 0.0f, 1.0f);
            dst[idx + 0] = color_management::srgb_to_linear(sr);
            dst[idx + 1] = color_management::srgb_to_linear(sg);
            dst[idx + 2] = color_management::srgb_to_linear(sb);
        }
    }

    return NIE_STATUS_OK;
}

} // namespace nie::sharpening
