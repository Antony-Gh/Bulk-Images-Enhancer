#include "nie/core/metrics.hpp"
#include "nie/color_management/color_space.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace nie::core {

namespace {

std::vector<float> extract_srgb_luma(const ImageBuffer& img) {
    const size_t n = img.pixel_count();
    std::vector<float> lum(n);
    const float* p = img.data();
    for (size_t i = 0; i < n; ++i) {
        const float r = color_management::linear_to_srgb(p[i * 4 + 0]);
        const float g = color_management::linear_to_srgb(p[i * 4 + 1]);
        const float b = color_management::linear_to_srgb(p[i * 4 + 2]);
        lum[i] = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    }
    return lum;
}

double compute_ssim_plane(const std::vector<float>& a, const std::vector<float>& b, uint32_t w, uint32_t h) {
    if (w < 8 || h < 8) return 1.0;
    constexpr double C1 = 0.01 * 0.01;
    constexpr double C2 = 0.03 * 0.03;
    const int win = 8;
    const int step = std::max(1, static_cast<int>(std::min(w, h) / 64));
    double ssim_sum = 0.0;
    size_t count = 0;

    for (uint32_t y = 0; y + win <= h; y += step) {
        for (uint32_t x = 0; x + win <= w; x += step) {
            double ma = 0.0, mb = 0.0;
            for (int dy = 0; dy < win; ++dy) {
                for (int dx = 0; dx < win; ++dx) {
                    const size_t idx = static_cast<size_t>(y + dy) * w + (x + dx);
                    ma += a[idx];
                    mb += b[idx];
                }
            }
            const double N = win * win;
            ma /= N;
            mb /= N;
            double va = 0.0, vb = 0.0, cov = 0.0;
            for (int dy = 0; dy < win; ++dy) {
                for (int dx = 0; dx < win; ++dx) {
                    const size_t idx = static_cast<size_t>(y + dy) * w + (x + dx);
                    const double da = a[idx] - ma;
                    const double db = b[idx] - mb;
                    va += da * da;
                    vb += db * db;
                    cov += da * db;
                }
            }
            va /= (N - 1.0);
            vb /= (N - 1.0);
            cov /= (N - 1.0);
            const double num = (2.0 * ma * mb + C1) * (2.0 * cov + C2);
            const double den = (ma * ma + mb * mb + C1) * (va + vb + C2);
            ssim_sum += (den > 0.0) ? (num / den) : 1.0;
            ++count;
        }
    }
    return count > 0 ? ssim_sum / static_cast<double>(count) : 1.0;
}

std::vector<float> downsample_2x(const std::vector<float>& src, uint32_t w, uint32_t h, uint32_t& ow, uint32_t& oh) {
    ow = w / 2;
    oh = h / 2;
    std::vector<float> dst(static_cast<size_t>(ow) * oh);
    for (uint32_t y = 0; y < oh; ++y) {
        for (uint32_t x = 0; x < ow; ++x) {
            const size_t i00 = static_cast<size_t>(2 * y) * w + (2 * x);
            const size_t i10 = i00 + 1;
            const size_t i01 = i00 + w;
            const size_t i11 = i01 + 1;
            dst[static_cast<size_t>(y) * ow + x] = 0.25f * (src[i00] + src[i10] + src[i01] + src[i11]);
        }
    }
    return dst;
}

double gradient_magnitude_sum(const std::vector<float>& plane, uint32_t w, uint32_t h, std::vector<float>& grad_out) {
    grad_out.assign(static_cast<size_t>(w) * h, 0.0f);
    double sum = 0.0;
    for (uint32_t y = 1; y + 1 < h; ++y) {
        for (uint32_t x = 1; x + 1 < w; ++x) {
            const float gx = -plane[(y - 1) * w + (x - 1)] + plane[(y - 1) * w + (x + 1)]
                             - 2.0f * plane[y * w + (x - 1)] + 2.0f * plane[y * w + (x + 1)]
                             - plane[(y + 1) * w + (x - 1)] + plane[(y + 1) * w + (x + 1)];
            const float gy = -plane[(y - 1) * w + (x - 1)] - 2.0f * plane[(y - 1) * w + x] - plane[(y - 1) * w + (x + 1)]
                             + plane[(y + 1) * w + (x - 1)] + 2.0f * plane[(y + 1) * w + x] + plane[(y + 1) * w + (x + 1)];
            const float g = std::hypot(gx, gy) * 0.125f;
            grad_out[static_cast<size_t>(y) * w + x] = g;
            sum += g;
        }
    }
    return sum;
}

} // namespace

NieStatus compute_fidelity_metrics(
    const ImageBuffer& reference,
    const ImageBuffer& candidate,
    NieFidelityReport& report
) {
    if (reference.empty() || candidate.empty() ||
        reference.width() != candidate.width() || reference.height() != candidate.height()) {
        return NIE_STATUS_INVALID_ARG;
    }

    const uint32_t w = reference.width();
    const uint32_t h = reference.height();
    const size_t n = reference.pixel_count();
    const float* ref_p = reference.data();
    const float* cand_p = candidate.data();

    double mse = 0.0;
    std::vector<double> delta_es;
    delta_es.reserve(std::min<size_t>(n, 16384));
    const size_t stride_sample = std::max<size_t>(1, n / 16384);

    for (size_t i = 0; i < n; ++i) {
        for (int c = 0; c < 3; ++c) {
            const double sr = color_management::linear_to_srgb(ref_p[i * 4 + c]);
            const double sc = color_management::linear_to_srgb(cand_p[i * 4 + c]);
            const double d = sr - sc;
            mse += d * d;
        }
        if (i % stride_sample == 0) {
            const auto lab1 = color_management::linear_rgb_to_lab(ref_p[i * 4 + 0], ref_p[i * 4 + 1], ref_p[i * 4 + 2]);
            const auto lab2 = color_management::linear_rgb_to_lab(cand_p[i * 4 + 0], cand_p[i * 4 + 1], cand_p[i * 4 + 2]);
            delta_es.push_back(color_management::ciede2000(lab1, lab2));
        }
    }

    mse /= static_cast<double>(n * 3);
    report.psnr_db = (mse <= 1e-12) ? 100.0 : (10.0 * std::log10(1.0 / mse));

    double de_sum = 0.0;
    for (double d : delta_es) de_sum += d;
    report.delta_e_2000_mean = delta_es.empty() ? 0.0 : de_sum / static_cast<double>(delta_es.size());
    std::sort(delta_es.begin(), delta_es.end());
    report.delta_e_2000_p95 = delta_es.empty() ? 0.0 : delta_es[static_cast<size_t>(0.95 * (delta_es.size() - 1))];

    const auto lum_ref = extract_srgb_luma(reference);
    const auto lum_cand = extract_srgb_luma(candidate);
    report.ssim = compute_ssim_plane(lum_ref, lum_cand, w, h);

    // 3-scale MS-SSIM approximation using standard weights
    double ms_ssim = report.ssim;
    if (w >= 32 && h >= 32) {
        uint32_t w1 = 0, h1 = 0, w2 = 0, h2 = 0;
        auto r1 = downsample_2x(lum_ref, w, h, w1, h1);
        auto c1 = downsample_2x(lum_cand, w, h, w1, h1);
        const double s1 = compute_ssim_plane(r1, c1, w1, h1);
        auto r2 = downsample_2x(r1, w1, h1, w2, h2);
        auto c2 = downsample_2x(c1, w1, h1, w2, h2);
        const double s2 = compute_ssim_plane(r2, c2, w2, h2);
        ms_ssim = 0.50 * report.ssim + 0.30 * s1 + 0.20 * s2;
    }
    report.ms_ssim = ms_ssim;

    // Edge Preservation Index (evaluated on structural edge regions of reference)
    // and Flat-Patch Noise Reduction Ratio (evaluated on smooth regions)
    std::vector<float> grad_ref, grad_cand;
    const double g_sum_ref = gradient_magnitude_sum(lum_ref, w, h, grad_ref);
    const double g_sum_cand = gradient_magnitude_sum(lum_cand, w, h, grad_cand);

    double num = 0.0, den1 = 0.0, den2 = 0.0;
    double tex_ref_sum = 0.0, tex_cand_sum = 0.0;
    double flat_var_ref = 0.0, flat_var_cand = 0.0;
    size_t edge_count = 0, flat_count = 0;
    for (size_t i = 0; i < grad_ref.size(); ++i) {
        if (grad_ref[i] >= 0.025f) {
            num += static_cast<double>(grad_ref[i]) * grad_cand[i];
            den1 += static_cast<double>(grad_ref[i]) * grad_ref[i];
            den2 += static_cast<double>(grad_cand[i]) * grad_cand[i];
            tex_ref_sum += grad_ref[i];
            tex_cand_sum += grad_cand[i];
            ++edge_count;
        } else {
            flat_var_ref += static_cast<double>(grad_ref[i]) * grad_ref[i];
            flat_var_cand += static_cast<double>(grad_cand[i]) * grad_cand[i];
            ++flat_count;
        }
    }
    const double epi_den = std::sqrt(den1 * den2);
    report.edge_preservation_index = (edge_count > 0 && epi_den > 1e-12) ? (num / epi_den) : 1.0;
    report.texture_preservation_ratio = (tex_ref_sum > 1e-9)
        ? (tex_cand_sum / tex_ref_sum)
        : ((g_sum_ref > 1e-9) ? (g_sum_cand / g_sum_ref) : 1.0);
    report.noise_reduction_ratio = (flat_count > 0 && flat_var_ref > 1e-12)
        ? std::max(0.0, 1.0 - std::sqrt(flat_var_cand / flat_var_ref))
        : 0.0;

    // Multi-scale structural-perceptual distance (0 = identical, higher = more distortion)
    report.perceptual_distance = std::max(0.0, (1.0 - report.ms_ssim) * 0.6 + (report.delta_e_2000_mean / 100.0) * 0.4);
    return NIE_STATUS_OK;
}

} // namespace nie::core
