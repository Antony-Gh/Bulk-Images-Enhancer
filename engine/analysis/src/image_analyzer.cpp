#include "nie/analysis/image_analyzer.hpp"
#include "nie/color_management/color_space.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace nie::analysis {

namespace {

float median_of(std::vector<float>& v) {
    if (v.empty()) return 0.0f;
    const size_t mid = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + mid, v.end());
    return v[mid];
}

} // namespace

NieAnalysisReport ImageAnalyzer::analyze(const core::ImageBuffer& img) {
    NieAnalysisReport r{};
    if (img.empty()) {
        std::snprintf(r.advisory, sizeof(r.advisory), "Empty image buffer.");
        return r;
    }

    const uint32_t w = img.width();
    const uint32_t h = img.height();
    const size_t n = img.pixel_count();
    const float* p = img.data();

    r.width = w;
    r.height = h;
    r.source_bit_depth = img.metadata.source_bit_depth;
    r.has_alpha = img.metadata.has_alpha ? 1 : 0;

    // 1. Luminance distribution, clipping, color cast
    std::vector<float> luma_srgb(n);
    std::vector<float> cb_plane(n);
    std::vector<float> cr_plane(n);
    double sum_y = 0.0;
    double sum_a = 0.0, sum_b = 0.0;
    size_t shadow_clipped = 0;
    size_t highlight_clipped = 0;
    size_t partial_highlight = 0;

    for (size_t i = 0; i < n; ++i) {
        const float lr = p[i * 4 + 0];
        const float lg = p[i * 4 + 1];
        const float lb = p[i * 4 + 2];

        const float sr = color_management::linear_to_srgb(lr);
        const float sg = color_management::linear_to_srgb(lg);
        const float sb = color_management::linear_to_srgb(lb);

        const float y = 0.2126f * sr + 0.7152f * sg + 0.0722f * sb;
        luma_srgb[i] = y;
        sum_y += y;

        const auto ycbcr = color_management::linear_rgb_to_ycbcr(
            std::clamp(lr, 0.0f, 1.0f),
            std::clamp(lg, 0.0f, 1.0f),
            std::clamp(lb, 0.0f, 1.0f)
        );
        cb_plane[i] = ycbcr.y;
        cr_plane[i] = ycbcr.z;

        if (sr <= 0.008f && sg <= 0.008f && sb <= 0.008f) {
            ++shadow_clipped;
        }
        const int clipped_channels = (sr >= 0.992f ? 1 : 0) + (sg >= 0.992f ? 1 : 0) + (sb >= 0.992f ? 1 : 0);
        if (clipped_channels == 3) {
            ++highlight_clipped;
        } else if (clipped_channels >= 1) {
            ++partial_highlight;
        }

        if (i % 4 == 0) {
            const auto lab = color_management::linear_rgb_to_lab(
                std::clamp(lr, 0.0f, 1.0f),
                std::clamp(lg, 0.0f, 1.0f),
                std::clamp(lb, 0.0f, 1.0f)
            );
            sum_a += lab.y;
            sum_b += lab.z;
        }
    }

    r.mean_luminance = static_cast<float>(sum_y / static_cast<double>(n));
    r.shadow_clipping_ratio = static_cast<float>(shadow_clipped) / static_cast<float>(n);
    r.highlight_clipping_ratio = static_cast<float>(highlight_clipped) / static_cast<float>(n);
    r.recoverable_highlight_ratio = static_cast<float>(partial_highlight) / static_cast<float>(n);
    const size_t color_samples = std::max<size_t>(1, (n + 3) / 4);
    r.color_cast_a = static_cast<float>(sum_a / static_cast<double>(color_samples));
    r.color_cast_b = static_cast<float>(sum_b / static_cast<double>(color_samples));
    // Approximate CCT around D65 (6500K) from Lab b* shift, tint from a*
    r.estimated_cct_kelvin = std::clamp(6500.0f - r.color_cast_b * 85.0f, 2500.0f, 12000.0f);
    r.estimated_tint = std::clamp(r.color_cast_a / 40.0f, -1.0f, 1.0f);

    // Dynamic range (stops between 1st and 99th percentile in linear luminance)
    std::vector<float> sorted_y = luma_srgb;
    const size_t p01_idx = static_cast<size_t>(0.01 * (n - 1));
    const size_t p50_idx = static_cast<size_t>(0.50 * (n - 1));
    const size_t p99_idx = static_cast<size_t>(0.99 * (n - 1));
    std::nth_element(sorted_y.begin(), sorted_y.begin() + p01_idx, sorted_y.end());
    const float y01_srgb = sorted_y[p01_idx];
    const float y01 = std::max(1e-4f, color_management::srgb_to_linear(y01_srgb));
    std::nth_element(sorted_y.begin(), sorted_y.begin() + p50_idx, sorted_y.end());
    const float y50_srgb = sorted_y[p50_idx];
    std::nth_element(sorted_y.begin(), sorted_y.begin() + p99_idx, sorted_y.end());
    const float y99_srgb = sorted_y[p99_idx];
    const float y99 = std::max(y01 + 1e-4f, color_management::srgb_to_linear(y99_srgb));
    r.dynamic_range_stops = std::log2(y99 / y01);

    // Exposure error estimator respecting intentionally low-key (portraits/night) and high-key (docs/product) scenes.
    // Only report an EV offset when the full tonal range is compressed away from black or white.
    if (y99_srgb < 0.65f && y50_srgb < 0.32f) {
        r.estimated_ev_offset = std::clamp(std::log2(0.75f / std::max(0.08f, y99_srgb)), 0.0f, 1.5f);
    } else if (y01_srgb > 0.25f && r.highlight_clipping_ratio > 0.08f) {
        r.estimated_ev_offset = std::clamp(-std::log2(std::max(0.25f, y01_srgb) / 0.12f), -1.5f, 0.0f);
    } else {
        r.estimated_ev_offset = 0.0f;
    }

    // 2. Noise estimation via 2D Haar HH1 wavelet MAD + luma/chroma decorrelation
    // Separates true uncorrelated sensor noise from structured foliage/fabric texture.
    if (w >= 4 && h >= 4) {
        std::vector<float> hh_luma;
        std::vector<float> hh_chroma;
        hh_luma.reserve((w / 2) * (h / 2));
        hh_chroma.reserve((w / 2) * (h / 2));
        double sum_yy = 0.0, sum_bb = 0.0, sum_rr = 0.0, sum_yb = 0.0, sum_yr = 0.0;
        for (uint32_t y = 0; y + 1 < h; y += 2) {
            for (uint32_t x = 0; x + 1 < w; x += 2) {
                const size_t i00 = static_cast<size_t>(y) * w + x;
                const size_t i10 = i00 + 1;
                const size_t i01 = i00 + w;
                const size_t i11 = i01 + 1;
                const float d_y = 0.5f * ((luma_srgb[i00] - luma_srgb[i10]) - (luma_srgb[i01] - luma_srgb[i11]));
                const float d_cb = 0.5f * ((cb_plane[i00] - cb_plane[i10]) - (cb_plane[i01] - cb_plane[i11]));
                const float d_cr = 0.5f * ((cr_plane[i00] - cr_plane[i10]) - (cr_plane[i01] - cr_plane[i11]));
                hh_luma.push_back(std::abs(d_y));
                hh_chroma.push_back(0.5f * (std::abs(d_cb) + std::abs(d_cr)));
                sum_yy += static_cast<double>(d_y) * d_y;
                sum_bb += static_cast<double>(d_cb) * d_cb;
                sum_rr += static_cast<double>(d_cr) * d_cr;
                sum_yb += static_cast<double>(d_y) * d_cb;
                sum_yr += static_cast<double>(d_y) * d_cr;
            }
        }
        const float sigma_luma_med = median_of(hh_luma) / 0.6745f;
        const size_t p25_idx = hh_luma.size() / 4;
        std::nth_element(hh_luma.begin(), hh_luma.begin() + p25_idx, hh_luma.end());
        const float sigma_luma_p25 = hh_luma[p25_idx] / 0.3186f;
        r.luma_noise_sigma = std::min(sigma_luma_med, sigma_luma_p25);

        const double corr_yb = (sum_yy > 1e-10 && sum_bb > 1e-10) ? std::abs(sum_yb / std::sqrt(sum_yy * sum_bb)) : 0.0;
        const double corr_yr = (sum_yy > 1e-10 && sum_rr > 1e-10) ? std::abs(sum_yr / std::sqrt(sum_yy * sum_rr)) : 0.0;
        const float max_corr = static_cast<float>(std::max(corr_yb, corr_yr));
        // If high-frequency chroma tracks luminance strongly, it is colored texture (e.g. leaves), not sensor chroma noise
        const float decorr_weight = (max_corr > 0.70f) ? 0.0f : std::clamp(1.0f - max_corr * 0.8f, 0.25f, 1.0f);
        r.chroma_noise_sigma = (median_of(hh_chroma) / 0.6745f) * decorr_weight;
    }

    // 3. Edges, texture, sharpness, directional blur anisotropy, JPEG blockiness
    if (w >= 16 && h >= 16) {
        double grad_x_energy = 0.0, grad_y_energy = 0.0;
        double grad_d1_energy = 0.0, grad_d2_energy = 0.0;
        double lap_var = 0.0;
        double texture_sum = 0.0;
        size_t edge_pixels = 0;
        size_t interior_count = 0;

        for (uint32_t y = 1; y + 1 < h; ++y) {
            for (uint32_t x = 1; x + 1 < w; ++x) {
                const size_t c = static_cast<size_t>(y) * w + x;
                const float gx = 0.5f * (luma_srgb[c + 1] - luma_srgb[c - 1]);
                const float gy = 0.5f * (luma_srgb[c + w] - luma_srgb[c - w]);
                const float gd1 = 0.5f * (luma_srgb[c + w + 1] - luma_srgb[c - w - 1]);
                const float gd2 = 0.5f * (luma_srgb[c + w - 1] - luma_srgb[c - w + 1]);
                const float g = std::hypot(gx, gy);
                if (g > 0.05f) ++edge_pixels;

                grad_x_energy += gx * gx;
                grad_y_energy += gy * gy;
                grad_d1_energy += gd1 * gd1;
                grad_d2_energy += gd2 * gd2;

                const float lap = -4.0f * luma_srgb[c]
                    + luma_srgb[c - 1] + luma_srgb[c + 1]
                    + luma_srgb[c - w] + luma_srgb[c + w];
                lap_var += lap * lap;
                texture_sum += std::abs(lap);
                ++interior_count;
            }
        }

        const double inv_n = 1.0 / static_cast<double>(std::max<size_t>(1, interior_count));
        r.edge_density = static_cast<float>(static_cast<double>(edge_pixels) * inv_n);
        r.texture_energy = static_cast<float>(texture_sum * inv_n);
        r.laplacian_sharpness = static_cast<float>(std::sqrt(lap_var * inv_n));

        // Motion anisotropy: structure tensor asymmetry across X/Y and diagonals
        const double jxx = grad_x_energy * inv_n;
        const double jyy = grad_y_energy * inv_n;
        const double jxy = 0.5 * (grad_d1_energy - grad_d2_energy) * inv_n;
        const double trace = jxx + jyy;
        const double det_term = std::hypot(jxx - jyy, 2.0 * jxy);
        r.motion_blur_anisotropy = (trace > 1e-8) ? static_cast<float>(det_term / trace) : 0.0f;
        r.motion_blur_angle_deg = static_cast<float>(0.5 * std::atan2(2.0 * jxy, jxx - jyy) * 57.2957795);

        // 8x8 JPEG block boundary discontinuity ratio (ignoring strong structural edges > 0.12)
        double block_odd8 = 0.0, inner_diff = 0.0;
        size_t b_cnt = 0, in_cnt = 0;
        for (uint32_t y = 0; y < h; ++y) {
            for (uint32_t x = 1; x < w; ++x) {
                const float d = std::abs(luma_srgb[static_cast<size_t>(y) * w + x] - luma_srgb[static_cast<size_t>(y) * w + x - 1]);
                if (d > 0.12f) continue; // skip real object edges / checkerboards
                if (x % 8 == 0 && (x % 16 != 0)) {
                    block_odd8 += d;
                    ++b_cnt;
                } else if (x % 8 != 0) {
                    inner_diff += d;
                    ++in_cnt;
                }
            }
        }
        const double b_mean = b_cnt > 0 ? block_odd8 / b_cnt : 0.0;
        const double i_mean = in_cnt > 0 ? inner_diff / in_cnt : 1e-6;
        r.jpeg_blockiness = (b_mean > 0.004 && i_mean > 1e-5)
            ? static_cast<float>(std::max(0.0, (b_mean / i_mean) - 1.0))
            : 0.0f;
    }

    // 4. Classify dominant blur / degradation conservatively
    if (r.jpeg_blockiness > 0.35f) {
        r.dominant_blur = NIE_BLUR_COMPRESSION;
        r.blur_confidence = std::clamp((r.jpeg_blockiness - 0.35f) * 1.5f, 0.0f, 1.0f);
    } else if (r.laplacian_sharpness < 0.018f && r.edge_density > 0.02f) {
        if (r.motion_blur_anisotropy > 0.55f) {
            r.dominant_blur = NIE_BLUR_MOTION;
            r.blur_confidence = std::clamp(r.motion_blur_anisotropy, 0.0f, 1.0f);
        } else {
            r.dominant_blur = NIE_BLUR_DEFOCUS;
            r.blur_confidence = std::clamp((0.025f - r.laplacian_sharpness) * 40.0f, 0.0f, 1.0f);
        }
    } else if (r.laplacian_sharpness < 0.038f && r.edge_density > 0.03f) {
        r.dominant_blur = NIE_BLUR_OPTICAL_SOFTNESS;
        r.blur_confidence = std::clamp((0.038f - r.laplacian_sharpness) * 20.0f, 0.0f, 0.7f);
    } else {
        r.dominant_blur = NIE_BLUR_NONE;
        r.blur_confidence = 0.0f;
    }

    const bool low_noise = r.luma_noise_sigma < 0.012f && r.chroma_noise_sigma < 0.008f;
    const bool good_exposure = std::abs(r.estimated_ev_offset) < 0.25f && r.shadow_clipping_ratio < 0.05f && r.highlight_clipping_ratio < 0.03f;
    const bool neutral_wb = std::abs(r.color_cast_a) < 5.0f && std::abs(r.color_cast_b) < 7.0f;
    const bool sharp_enough = r.dominant_blur == NIE_BLUR_NONE;
    r.already_clean = (low_noise && good_exposure && neutral_wb && sharp_enough) ? 1 : 0;

    if (r.already_clean) {
        std::snprintf(r.advisory, sizeof(r.advisory),
            "Image is clean, well-exposed, and sharp. Natural mode preserves original pixels.");
    } else if (r.dominant_blur == NIE_BLUR_MOTION && r.blur_confidence > 0.75f) {
        std::snprintf(r.advisory, sizeof(r.advisory),
            "Strong directional motion blur detected (%.0f deg); full detail recovery is physically limited.",
            r.motion_blur_angle_deg);
    } else if (r.highlight_clipping_ratio > 0.05f && r.recoverable_highlight_ratio < 0.02f) {
        std::snprintf(r.advisory, sizeof(r.advisory),
            "Hard 3-channel highlight clipping detected (%.1f%%); clipped regions cannot be reconstructed.",
            r.highlight_clipping_ratio * 100.0f);
    } else {
        std::snprintf(r.advisory, sizeof(r.advisory),
            "Analysis complete: luma noise=%.4f, chroma noise=%.4f, EV offset=%+.2f.",
            r.luma_noise_sigma, r.chroma_noise_sigma, r.estimated_ev_offset);
    }

    return r;
}

NieEnhanceParams ImageAnalyzer::recommend_params(const NieAnalysisReport& report, NieProfile profile) {
    NieEnhanceParams p = nie_default_params(profile);
    if (report.already_clean && profile == NIE_PROFILE_NATURAL) {
        // Leave clean photographs virtually untouched in Natural mode
        p.luma_denoise = 0.0f;
        p.chroma_denoise = 0.0f;
        p.exposure_ev = 0.0f;
        p.shadow_recovery = 0.0f;
        p.highlight_recovery = 0.0f;
        p.color_cast_removal = 0.0f;
        p.sharpening = 0.0f;
        p.deblur_strength = 0.0f;
        return p;
    }

    if (profile == NIE_PROFILE_NATURAL) {
        // Conservative noise reduction only when measurable noise exists above clean floor;
        // preserve original exposure intent and avoid unsolicited shadow/highlight shifts.
        p.exposure_ev = 0.0f;
        p.shadow_recovery = 0.0f;
        p.highlight_recovery = 0.0f;
        if (report.luma_noise_sigma > 0.015f) {
            p.luma_denoise = std::clamp((report.luma_noise_sigma - 0.012f) * 12.0f, 0.10f, 0.55f);
            p.use_nlm_denoising = (report.luma_noise_sigma > 0.022f) ? 1 : 0;
        } else {
            p.luma_denoise = 0.0f;
        }
        if (report.chroma_noise_sigma > 0.009f) {
            p.chroma_denoise = std::clamp((report.chroma_noise_sigma - 0.006f) * 16.0f, 0.12f, 0.65f);
        } else {
            p.chroma_denoise = 0.0f;
        }
        if (report.recoverable_highlight_ratio > 0.02f) {
            p.highlight_recovery = 0.30f;
        }
        p.sharpening = 0.0f; // Never inject sharpening automatically in Natural mode
        p.deblur_strength = 0.0f;
    } else if (profile == NIE_PROFILE_BALANCED) {
        if (report.luma_noise_sigma > 0.010f) {
            p.luma_denoise = std::clamp((report.luma_noise_sigma - 0.008f) * 10.0f, 0.10f, 0.50f);
        }
        if (report.chroma_noise_sigma > 0.006f) {
            p.chroma_denoise = std::clamp((report.chroma_noise_sigma - 0.004f) * 16.0f, 0.15f, 0.65f);
        }
        p.exposure_ev = std::clamp(report.estimated_ev_offset * 0.65f, -1.0f, 1.0f);
        p.shadow_recovery = report.shadow_clipping_ratio > 0.03f ? 0.35f : 0.12f;
        p.highlight_recovery = report.recoverable_highlight_ratio > 0.01f ? 0.50f : 0.20f;
        p.local_tone_mapping = 0.15f;
        p.color_cast_removal = (std::abs(report.color_cast_a) > 6.0f || std::abs(report.color_cast_b) > 8.0f) ? 0.45f : 0.15f;
        p.global_contrast = report.dynamic_range_stops < 6.0f ? 0.12f : 0.05f;
        p.vibrance = 0.08f;
        // Conservative sharpening ONLY if optical softness detected and low noise
        if (report.dominant_blur == NIE_BLUR_OPTICAL_SOFTNESS && report.luma_noise_sigma < 0.025f) {
            p.sharpening = 0.18f;
        } else {
            p.sharpening = 0.0f;
        }
        if ((report.dominant_blur == NIE_BLUR_DEFOCUS || report.dominant_blur == NIE_BLUR_OPTICAL_SOFTNESS)
            && report.blur_confidence > 0.45f && report.luma_noise_sigma < 0.02f) {
            p.deblur_strength = 0.22f;
        }
    }
    return p;
}

} // namespace nie::analysis
