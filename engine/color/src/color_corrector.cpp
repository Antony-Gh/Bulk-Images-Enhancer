#include "nie/color/color_corrector.hpp"
#include "nie/color_management/color_space.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace nie::color {

NieStatus ColorCorrector::apply(
    const core::ImageBuffer& input,
    core::ImageBuffer& output,
    const NieEnhanceParams& params,
    const NieAnalysisReport& analysis,
    const std::atomic<bool>& cancelled
) {
    if (input.empty()) return NIE_STATUS_INVALID_ARG;
    output = input.clone();

    const float temp = std::clamp(params.temperature_shift, -1.0f, 1.0f);
    const float tint = std::clamp(params.tint_shift, -1.0f, 1.0f);
    const float sat = std::clamp(params.saturation, -0.5f, 0.5f);
    const float vib = std::clamp(params.vibrance, -0.5f, 0.5f);
    const float cast_rem = std::clamp(params.color_cast_removal, 0.0f, 1.0f);
    const float gamma = std::clamp(params.gamma, 0.5f, 2.0f);
    const float g_contrast = std::clamp(params.global_contrast, -0.5f, 0.5f);
    const float l_contrast = std::clamp(params.local_contrast, 0.0f, 0.5f);

    const bool has_work = std::abs(temp) > 1e-4f || std::abs(tint) > 1e-4f ||
                          std::abs(sat) > 1e-4f || std::abs(vib) > 1e-4f ||
                          cast_rem > 1e-4f || std::abs(gamma - 1.0f) > 1e-4f ||
                          std::abs(g_contrast) > 1e-4f || l_contrast > 1e-4f;
    if (!has_work) return NIE_STATUS_OK;

    const uint32_t w = input.width();
    const uint32_t h = input.height();
    const size_t n = input.pixel_count();
    const float* src = input.data();
    float* dst = output.data();

    // Auto color-cast offset in Lab (capped conservatively to avoid killing warm sunsets or golden hour!)
    const float auto_da = -std::clamp(analysis.color_cast_a, -12.0f, 12.0f) * 0.45f * cast_rem;
    const float auto_db = -std::clamp(analysis.color_cast_b, -12.0f, 12.0f) * 0.45f * cast_rem;
    const auto wb_mat = color_management::bradford_adaptation_matrix(temp, tint);

    std::vector<float> srgb_luma;
    if (l_contrast > 1e-4f) {
        srgb_luma.resize(n);
    }

    #pragma omp parallel for schedule(static) if(n > 65536)
    for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
        const size_t idx = static_cast<size_t>(i) * 4;
        float r = std::max(0.0f, src[idx + 0]);
        float g = std::max(0.0f, src[idx + 1]);
        float b = std::max(0.0f, src[idx + 2]);

        // 1. White balance matrix
        if (std::abs(temp) > 1e-4f || std::abs(tint) > 1e-4f) {
            const float nr = wb_mat[0] * r + wb_mat[1] * g + wb_mat[2] * b;
            const float ng = wb_mat[3] * r + wb_mat[4] * g + wb_mat[5] * b;
            const float nb = wb_mat[6] * r + wb_mat[7] * g + wb_mat[8] * b;
            r = std::clamp(nr, 0.0f, 1.0f);
            g = std::clamp(ng, 0.0f, 1.0f);
            b = std::clamp(nb, 0.0f, 1.0f);
        }

        // 2. Color cast removal & skin-safe vibrance / saturation in CIE Lab
        if (cast_rem > 1e-4f || std::abs(sat) > 1e-4f || std::abs(vib) > 1e-4f) {
            const float skin_w = color_management::skin_tone_weight(r, g, b);
            auto lab = color_management::linear_rgb_to_lab(r, g, b);

            // Only apply neutral cast shift proportionally weaker on vivid colors & skin tones
            const float chroma = std::hypot(lab.y, lab.z);
            const float neutral_w = std::clamp(1.0f - chroma / 55.0f, 0.15f, 1.0f) * (1.0f - 0.5f * skin_w);
            lab.y += auto_da * neutral_w;
            lab.z += auto_db * neutral_w;

            // Vibrance boosts low-chroma pixels while protecting skin tones & already-saturated colors
            const float chroma_norm = std::clamp(chroma / 75.0f, 0.0f, 1.0f);
            const float vib_scale = 1.0f + vib * (1.0f - chroma_norm) * (1.0f - 0.80f * skin_w);
            const float sat_scale = 1.0f + sat * (1.0f - 0.35f * skin_w);
            const float total_c_scale = std::clamp(vib_scale * sat_scale, 0.3f, 1.6f);

            lab.y *= total_c_scale;
            lab.z *= total_c_scale;

            const auto rgb = color_management::lab_to_linear_rgb(lab);
            r = std::clamp(rgb.x, 0.0f, 1.0f);
            g = std::clamp(rgb.y, 0.0f, 1.0f);
            b = std::clamp(rgb.z, 0.0f, 1.0f);
        }

        // 3. Perceptual S-curve global contrast & gamma in sRGB domain (preserving hue)
        if (std::abs(g_contrast) > 1e-4f || std::abs(gamma - 1.0f) > 1e-4f) {
            float sr = color_management::linear_to_srgb(r);
            float sg = color_management::linear_to_srgb(g);
            float sb = color_management::linear_to_srgb(b);
            const float sy = 0.2126f * sr + 0.7152f * sg + 0.0722f * sb;
            float new_sy = std::pow(std::clamp(sy, 0.0f, 1.0f), 1.0f / gamma);
            if (std::abs(g_contrast) > 1e-4f) {
                // Smooth symmetric S-curve anchored at 0.5 with toe/shoulder protection
                const float s_term = new_sy - 0.5f;
                const float scurve = new_sy + g_contrast * 0.45f * (new_sy * (1.0f - new_sy)) * (2.0f * s_term);
                new_sy = std::clamp(scurve, 0.0f, 1.0f);
            }
            const float scale = (sy > 1e-4f) ? (new_sy / sy) : 1.0f;
            r = color_management::srgb_to_linear(std::clamp(sr * scale, 0.0f, 1.0f));
            g = color_management::srgb_to_linear(std::clamp(sg * scale, 0.0f, 1.0f));
            b = color_management::srgb_to_linear(std::clamp(sb * scale, 0.0f, 1.0f));
        }

        dst[idx + 0] = r;
        dst[idx + 1] = g;
        dst[idx + 2] = b;
        dst[idx + 3] = src[idx + 3];

        if (!srgb_luma.empty()) {
            const float sr = color_management::linear_to_srgb(r);
            const float sg = color_management::linear_to_srgb(g);
            const float sb = color_management::linear_to_srgb(b);
            srgb_luma[static_cast<size_t>(i)] = 0.2126f * sr + 0.7152f * sg + 0.0722f * sb;
        }
    }

    if (cancelled.load(std::memory_order_relaxed)) return NIE_STATUS_CANCELLED;

    // 4. Halo-guarded local contrast (mid-frequency detail lift clamped against overshoot)
    if (l_contrast > 1e-4f && w >= 16 && h >= 16) {
        const int r_box = std::clamp(static_cast<int>(std::min(w, h) / 32), 3, 16);
        std::vector<float> tmp(n, 0.0f), blur(n, 0.0f);
        const int iw = static_cast<int>(w);
        const int ih = static_cast<int>(h);
        for (int y = 0; y < ih; ++y) {
            std::vector<double> pref(iw + 1, 0.0);
            for (int x = 0; x < iw; ++x) pref[x + 1] = pref[x] + srgb_luma[static_cast<size_t>(y) * w + x];
            for (int x = 0; x < iw; ++x) {
                int x0 = std::max(0, x - r_box), x1 = std::min(iw - 1, x + r_box);
                tmp[static_cast<size_t>(y) * w + x] = static_cast<float>((pref[x1 + 1] - pref[x0]) / (x1 - x0 + 1));
            }
        }
        for (int x = 0; x < iw; ++x) {
            std::vector<double> pref(ih + 1, 0.0);
            for (int y = 0; y < ih; ++y) pref[y + 1] = pref[y] + tmp[static_cast<size_t>(y) * w + x];
            for (int y = 0; y < ih; ++y) {
                int y0 = std::max(0, y - r_box), y1 = std::min(ih - 1, y + r_box);
                blur[static_cast<size_t>(y) * w + x] = static_cast<float>((pref[y1 + 1] - pref[y0]) / (y1 - y0 + 1));
            }
        }

        #pragma omp parallel for schedule(static) if(n > 65536)
        for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
            const float y0 = srgb_luma[static_cast<size_t>(i)];
            const float diff = y0 - blur[static_cast<size_t>(i)];
            // Clamp detail boost on steep edges to prevent halo rings
            const float halo_guard = 1.0f / (1.0f + 18.0f * diff * diff);
            const float delta = std::clamp(diff * l_contrast * 0.85f * halo_guard, -0.08f, 0.08f);
            const float new_y = std::clamp(y0 + delta, 0.0f, 1.0f);
            const float scale = (y0 > 1e-4f) ? (new_y / y0) : 1.0f;
            const size_t idx = static_cast<size_t>(i) * 4;
            dst[idx + 0] = std::clamp(dst[idx + 0] * scale, 0.0f, 1.0f);
            dst[idx + 1] = std::clamp(dst[idx + 1] * scale, 0.0f, 1.0f);
            dst[idx + 2] = std::clamp(dst[idx + 2] * scale, 0.0f, 1.0f);
        }
    }

    return NIE_STATUS_OK;
}

} // namespace nie::color
