#include "nie/exposure/exposure_corrector.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace nie::exposure {

namespace {

// Fast O(N) box filter via prefix sums for guided filter base-layer extraction
std::vector<float> box_filter(const std::vector<float>& src, uint32_t w, uint32_t h, int r) {
    std::vector<float> tmp(static_cast<size_t>(w) * h, 0.0f);
    std::vector<float> dst(static_cast<size_t>(w) * h, 0.0f);
    const int rw = static_cast<int>(w);
    const int rh = static_cast<int>(h);

    // Horizontal pass
    #pragma omp parallel for schedule(static) if(h > 64)
    for (int y = 0; y < rh; ++y) {
        std::vector<double> prefix(rw + 1, 0.0);
        const float* row = &src[static_cast<size_t>(y) * w];
        for (int x = 0; x < rw; ++x) prefix[x + 1] = prefix[x] + row[x];
        for (int x = 0; x < rw; ++x) {
            const int x0 = std::max(0, x - r);
            const int x1 = std::min(rw - 1, x + r);
            tmp[static_cast<size_t>(y) * w + x] = static_cast<float>((prefix[x1 + 1] - prefix[x0]) / (x1 - x0 + 1));
        }
    }

    // Vertical pass
    #pragma omp parallel for schedule(static) if(w > 64)
    for (int x = 0; x < rw; ++x) {
        std::vector<double> prefix(rh + 1, 0.0);
        for (int y = 0; y < rh; ++y) prefix[y + 1] = prefix[y] + tmp[static_cast<size_t>(y) * w + x];
        for (int y = 0; y < rh; ++y) {
            const int y0 = std::max(0, y - r);
            const int y1 = std::min(rh - 1, y + r);
            dst[static_cast<size_t>(y) * w + x] = static_cast<float>((prefix[y1 + 1] - prefix[y0]) / (y1 - y0 + 1));
        }
    }
    return dst;
}

// Edge-preserving Guided Filter (He et al.) on log-luminance -> prevents halos in local tone mapping
std::vector<float> guided_filter_self(const std::vector<float>& I, uint32_t w, uint32_t h, int r, float eps) {
    const size_t n = I.size();
    std::vector<float> II(n);
    for (size_t i = 0; i < n; ++i) II[i] = I[i] * I[i];

    auto mean_I = box_filter(I, w, h, r);
    auto mean_II = box_filter(II, w, h, r);

    std::vector<float> a(n), b(n);
    for (size_t i = 0; i < n; ++i) {
        const float var_I = std::max(0.0f, mean_II[i] - mean_I[i] * mean_I[i]);
        a[i] = var_I / (var_I + eps);
        b[i] = mean_I[i] - a[i] * mean_I[i];
    }

    auto mean_a = box_filter(a, w, h, r);
    auto mean_b = box_filter(b, w, h, r);

    std::vector<float> q(n);
    for (size_t i = 0; i < n; ++i) {
        q[i] = mean_a[i] * I[i] + mean_b[i];
    }
    return q;
}

} // namespace

NieStatus ExposureCorrector::apply(
    const core::ImageBuffer& input,
    core::ImageBuffer& output,
    float exposure_ev,
    float shadow_recovery,
    float highlight_recovery,
    float local_tone_mapping,
    float noise_floor_sigma,
    const std::atomic<bool>& cancelled
) {
    if (input.empty()) return NIE_STATUS_INVALID_ARG;
    output = input.clone();

    exposure_ev = std::clamp(exposure_ev, -2.0f, 2.0f);
    shadow_recovery = std::clamp(shadow_recovery, 0.0f, 1.0f);
    highlight_recovery = std::clamp(highlight_recovery, 0.0f, 1.0f);
    local_tone_mapping = std::clamp(local_tone_mapping, 0.0f, 1.0f);

    if (std::abs(exposure_ev) < 1e-4f && shadow_recovery < 1e-4f &&
        highlight_recovery < 1e-4f && local_tone_mapping < 1e-4f) {
        return NIE_STATUS_OK;
    }

    const uint32_t w = input.width();
    const uint32_t h = input.height();
    const size_t n = input.pixel_count();
    const float* src = input.data();
    float* dst = output.data();

    const float ev_gain = std::pow(2.0f, exposure_ev);
    // Dampen shadow lift when noise floor is high so dark noise isn't amplified
    const float noise_damp = 1.0f / (1.0f + std::max(0.0f, noise_floor_sigma - 0.01f) * 25.0f);
    const float eff_shadow = shadow_recovery * noise_damp;

    std::vector<float> log_lum(n, 0.0f);
    #pragma omp parallel for schedule(static) if(n > 65536)
    for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
        const size_t idx = static_cast<size_t>(i) * 4;
        float r = std::max(0.0f, src[idx + 0]);
        float g = std::max(0.0f, src[idx + 1]);
        float b = std::max(0.0f, src[idx + 2]);

        // Highlight recovery: only reconstruct partially clipped highlights where >=1 channel is valid
        if (highlight_recovery > 0.001f) {
            const float max_c = std::max({r, g, b});
            const float min_c = std::min({r, g, b});
            if (max_c > 0.90f && min_c < 0.95f) {
                const float shoulder = 0.90f + 0.10f * std::tanh((max_c - 0.90f) / 0.25f);
                const float scale = (max_c > 1e-5f) ? (shoulder / max_c) : 1.0f;
                const float blend = highlight_recovery * std::clamp((max_c - 0.85f) / 0.15f, 0.0f, 1.0f);
                r = r * (1.0f - blend) + r * scale * blend;
                g = g * (1.0f - blend) + g * scale * blend;
                b = b * (1.0f - blend) + b * scale * blend;
            }
        }

        // Apply global exposure gain with smooth filmic highlight shoulder roll-off
        r *= ev_gain;
        g *= ev_gain;
        b *= ev_gain;

        auto rolloff = [](float x) -> float {
            if (x <= 0.82f) return x;
            const float excess = x - 0.82f;
            return 0.82f + 0.18f * (excess / (0.18f + excess));
        };
        if (ev_gain > 1.01f) {
            r = rolloff(r);
            g = rolloff(g);
            b = rolloff(b);
        }

        float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;

        // Shadow lift on luminance preserving chromatic ratios
        if (eff_shadow > 0.001f && y > 1e-6f && y < 0.35f) {
            const float w_s = std::pow(1.0f - (y / 0.35f), 2.0f);
            const float lift = 1.0f + eff_shadow * 1.15f * w_s;
            r *= lift;
            g *= lift;
            b *= lift;
            y *= lift;
        }

        // Highlight compression for bright unclipped regions
        if (highlight_recovery > 0.001f && y > 0.65f) {
            const float w_h = std::clamp((y - 0.65f) / 0.35f, 0.0f, 1.0f);
            const float comp = 1.0f - highlight_recovery * 0.22f * w_h * w_h;
            r *= comp;
            g *= comp;
            b *= comp;
            y *= comp;
        }

        dst[idx + 0] = std::clamp(r, 0.0f, 1.0f);
        dst[idx + 1] = std::clamp(g, 0.0f, 1.0f);
        dst[idx + 2] = std::clamp(b, 0.0f, 1.0f);
        dst[idx + 3] = src[idx + 3];
        log_lum[static_cast<size_t>(i)] = std::log2(std::max(1e-4f, y));
    }

    if (cancelled.load(std::memory_order_relaxed)) return NIE_STATUS_CANCELLED;

    // Halo-free Guided-Filter Local Tone Mapping
    if (local_tone_mapping > 0.001f && w >= 16 && h >= 16) {
        const int radius = std::clamp(static_cast<int>(std::min(w, h) / 24), 4, 24);
        const auto base_log = guided_filter_self(log_lum, w, h, radius, 0.08f);

        #pragma omp parallel for schedule(static) if(n > 65536)
        for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
            const size_t idx = static_cast<size_t>(i) * 4;
            const float detail = log_lum[static_cast<size_t>(i)] - base_log[static_cast<size_t>(i)];
            // Compress base dynamic range slightly while preserving detail layer cleanly
            const float compressed_base = base_log[static_cast<size_t>(i)] * (1.0f - 0.28f * local_tone_mapping)
                                        - 0.25f * local_tone_mapping;
            const float new_log = compressed_base + detail * (1.0f + 0.10f * local_tone_mapping);
            const float old_y = std::exp2(log_lum[static_cast<size_t>(i)]);
            const float new_y = std::exp2(new_log);
            const float ratio = std::clamp(new_y / std::max(1e-4f, old_y), 0.5f, 1.8f);
            const float blend = local_tone_mapping;
            const float scale = 1.0f * (1.0f - blend) + ratio * blend;
            dst[idx + 0] = std::clamp(dst[idx + 0] * scale, 0.0f, 1.0f);
            dst[idx + 1] = std::clamp(dst[idx + 1] * scale, 0.0f, 1.0f);
            dst[idx + 2] = std::clamp(dst[idx + 2] * scale, 0.0f, 1.0f);
        }
    }

    return NIE_STATUS_OK;
}

} // namespace nie::exposure
