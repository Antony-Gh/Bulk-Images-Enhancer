#include "nie/color_management/color_space.hpp"

#include <algorithm>
#include <cmath>

namespace nie::color_management {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr float kD65X = 0.95047f;
constexpr float kD65Y = 1.00000f;
constexpr float kD65Z = 1.08883f;

inline float lab_f(float t) noexcept {
    constexpr float eps = 216.0f / 24389.0f;
    constexpr float kappa = 24389.0f / 27.0f;
    return (t > eps) ? std::cbrt(t) : (kappa * t + 16.0f) / 116.0f;
}

inline float lab_inv_f(float f) noexcept {
    constexpr float eps = 216.0f / 24389.0f;
    constexpr float kappa = 24389.0f / 27.0f;
    const float f3 = f * f * f;
    return (f3 > eps) ? f3 : (116.0f * f - 16.0f) / kappa;
}
} // namespace

float srgb_to_linear(float c) noexcept {
    const float ac = std::max(0.0f, c);
    if (ac <= 0.04045f) {
        return ac / 12.92f;
    }
    return std::pow((ac + 0.055f) / 1.055f, 2.4f);
}

float linear_to_srgb(float c) noexcept {
    const float ac = std::clamp(c, 0.0f, 1.0f);
    if (ac <= 0.0031308f) {
        return ac * 12.92f;
    }
    return 1.055f * std::pow(ac, 1.0f / 2.4f) - 0.055f;
}

Vec3 linear_rgb_to_xyz(float r, float g, float b) noexcept {
    return {
        0.4124564f * r + 0.3575761f * g + 0.1804375f * b,
        0.2126729f * r + 0.7151522f * g + 0.0721750f * b,
        0.0193339f * r + 0.1191920f * g + 0.9503041f * b
    };
}

Vec3 xyz_to_linear_rgb(float x, float y, float z) noexcept {
    return {
         3.2404542f * x - 1.5371385f * y - 0.4985314f * z,
        -0.9692660f * x + 1.8760108f * y + 0.0415560f * z,
         0.0556434f * x - 0.2040259f * y + 1.0572252f * z
    };
}

Vec3 xyz_to_lab(Vec3 xyz) noexcept {
    const float fx = lab_f(std::max(0.0f, xyz.x / kD65X));
    const float fy = lab_f(std::max(0.0f, xyz.y / kD65Y));
    const float fz = lab_f(std::max(0.0f, xyz.z / kD65Z));
    return {
        116.0f * fy - 16.0f,
        500.0f * (fx - fy),
        200.0f * (fy - fz)
    };
}

Vec3 lab_to_xyz(Vec3 lab) noexcept {
    const float fy = (lab.x + 16.0f) / 116.0f;
    const float fx = lab.y / 500.0f + fy;
    const float fz = fy - lab.z / 200.0f;
    return {
        kD65X * lab_inv_f(fx),
        kD65Y * lab_inv_f(fy),
        kD65Z * lab_inv_f(fz)
    };
}

Vec3 linear_rgb_to_lab(float r, float g, float b) noexcept {
    return xyz_to_lab(linear_rgb_to_xyz(r, g, b));
}

Vec3 lab_to_linear_rgb(Vec3 lab) noexcept {
    const Vec3 xyz = lab_to_xyz(lab);
    return xyz_to_linear_rgb(xyz.x, xyz.y, xyz.z);
}

Vec3 linear_rgb_to_oklab(float r, float g, float b) noexcept {
    const float l = std::cbrt(std::max(0.0f, 0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b));
    const float m = std::cbrt(std::max(0.0f, 0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b));
    const float s = std::cbrt(std::max(0.0f, 0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b));
    return {
        0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
        1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
        0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s
    };
}

Vec3 oklab_to_linear_rgb(Vec3 ok) noexcept {
    const float l_ = ok.x + 0.3963377774f * ok.y + 0.2158037573f * ok.z;
    const float m_ = ok.x - 0.1055613458f * ok.y - 0.0638541728f * ok.z;
    const float s_ = ok.x - 0.0894841775f * ok.y - 1.2914855480f * ok.z;
    const float l = l_ * l_ * l_;
    const float m = m_ * m_ * m_;
    const float s = s_ * s_ * s_;
    return {
         4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s,
        -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s,
        -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s
    };
}

Vec3 linear_rgb_to_ycbcr(float r, float g, float b) noexcept {
    const float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    const float cb = (b - y) / 1.8556f;
    const float cr = (r - y) / 1.5748f;
    return {y, cb, cr};
}

Vec3 ycbcr_to_linear_rgb(Vec3 ycbcr) noexcept {
    const float y = ycbcr.x;
    const float cb = ycbcr.y;
    const float cr = ycbcr.z;
    const float r = y + 1.5748f * cr;
    const float b = y + 1.8556f * cb;
    const float g = (y - 0.2126f * r - 0.0722f * b) / 0.7152f;
    return {r, g, b};
}

double ciede2000(Vec3 lab1, Vec3 lab2) noexcept {
    const double L1 = lab1.x, a1 = lab1.y, b1 = lab1.z;
    const double L2 = lab2.x, a2 = lab2.y, b2 = lab2.z;

    const double C1 = std::hypot(a1, b1);
    const double C2 = std::hypot(a2, b2);
    const double C_bar = 0.5 * (C1 + C2);
    const double C_bar7 = std::pow(C_bar, 7.0);
    const double pow25_7 = 6103515625.0; // 25^7
    const double G = 0.5 * (1.0 - std::sqrt(C_bar7 / (C_bar7 + pow25_7)));

    const double a1p = (1.0 + G) * a1;
    const double a2p = (1.0 + G) * a2;
    const double C1p = std::hypot(a1p, b1);
    const double C2p = std::hypot(a2p, b2);

    auto hue_deg = [](double ap, double b) -> double {
        if (ap == 0.0 && b == 0.0) return 0.0;
        double h = std::atan2(b, ap) * 180.0 / kPi;
        return h < 0.0 ? h + 360.0 : h;
    };
    const double h1p = hue_deg(a1p, b1);
    const double h2p = hue_deg(a2p, b2);

    const double dLp = L2 - L1;
    const double dCp = C2p - C1p;
    double dhp = 0.0;
    if (C1p * C2p != 0.0) {
        double diff = h2p - h1p;
        if (std::abs(diff) <= 180.0) dhp = diff;
        else if (diff > 180.0) dhp = diff - 360.0;
        else dhp = diff + 360.0;
    }
    const double dHp = 2.0 * std::sqrt(C1p * C2p) * std::sin((dhp * kPi / 180.0) * 0.5);

    const double L_bar_p = 0.5 * (L1 + L2);
    const double C_bar_p = 0.5 * (C1p + C2p);
    double h_bar_p = h1p + h2p;
    if (C1p * C2p != 0.0) {
        if (std::abs(h1p - h2p) <= 180.0) h_bar_p = 0.5 * (h1p + h2p);
        else if ((h1p + h2p) < 360.0) h_bar_p = 0.5 * (h1p + h2p + 360.0);
        else h_bar_p = 0.5 * (h1p + h2p - 360.0);
    }

    const double T = 1.0
        - 0.17 * std::cos((h_bar_p - 30.0) * kPi / 180.0)
        + 0.24 * std::cos((2.0 * h_bar_p) * kPi / 180.0)
        + 0.32 * std::cos((3.0 * h_bar_p + 6.0) * kPi / 180.0)
        - 0.20 * std::cos((4.0 * h_bar_p - 63.0) * kPi / 180.0);

    const double d_theta = 30.0 * std::exp(-std::pow((h_bar_p - 275.0) / 25.0, 2.0));
    const double C_bar_p7 = std::pow(C_bar_p, 7.0);
    const double R_C = 2.0 * std::sqrt(C_bar_p7 / (C_bar_p7 + pow25_7));
    const double L_m_50_2 = std::pow(L_bar_p - 50.0, 2.0);
    const double S_L = 1.0 + (0.015 * L_m_50_2) / std::sqrt(20.0 + L_m_50_2);
    const double S_C = 1.0 + 0.045 * C_bar_p;
    const double S_H = 1.0 + 0.015 * C_bar_p * T;
    const double R_T = -std::sin(2.0 * d_theta * kPi / 180.0) * R_C;

    return std::sqrt(
        std::pow(dLp / S_L, 2.0) +
        std::pow(dCp / S_C, 2.0) +
        std::pow(dHp / S_H, 2.0) +
        R_T * (dCp / S_C) * (dHp / S_H)
    );
}

std::array<float, 9> bradford_adaptation_matrix(float temperature_shift, float tint_shift) noexcept {
    // Map normalized [-1..+1] temperature & tint shifts to subtle white-point cone gains
    // while keeping neutral (0, 0) as exact identity.
    if (std::abs(temperature_shift) < 1e-5f && std::abs(tint_shift) < 1e-5f) {
        return {1, 0, 0, 0, 1, 0, 0, 0, 1};
    }
    const float t = std::clamp(temperature_shift, -1.0f, 1.0f) * 0.22f;
    const float g = std::clamp(tint_shift, -1.0f, 1.0f) * 0.16f;
    const float r_gain = std::exp(t + 0.5f * g);
    const float g_gain = std::exp(-0.7f * g);
    const float b_gain = std::exp(-t + 0.5f * g);
    const float norm = 3.0f / (r_gain + g_gain + b_gain);
    return {
        r_gain * norm, 0.0f, 0.0f,
        0.0f, g_gain * norm, 0.0f,
        0.0f, 0.0f, b_gain * norm
    };
}

float skin_tone_weight(float r, float g, float b) noexcept {
    // Smooth skin-tone detector in CIE Lab (hue ~ 25..70 deg, moderate chroma)
    const Vec3 lab = linear_rgb_to_lab(std::clamp(r, 0.0f, 1.0f), std::clamp(g, 0.0f, 1.0f), std::clamp(b, 0.0f, 1.0f));
    const float C = std::hypot(lab.y, lab.z);
    if (lab.x < 12.0f || lab.x > 92.0f || C < 6.0f || C > 58.0f) {
        return 0.0f;
    }
    const float hue = std::atan2(lab.z, lab.y) * 57.2957795f; // degrees
    // Skin hues cluster tightly around 35-62 deg in Lab (a*>0, b*>0)
    const float hue_dist = std::abs(hue - 48.0f);
    if (hue_dist > 26.0f) return 0.0f;
    const float w_h = 1.0f - (hue_dist / 26.0f);
    const float w_c = std::clamp((C - 6.0f) / 10.0f, 0.0f, 1.0f) * std::clamp((58.0f - C) / 18.0f, 0.0f, 1.0f);
    return w_h * w_h * w_c;
}

} // namespace nie::color_management
