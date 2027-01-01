#include "nie/core/image_buffer.hpp"
#include "nie/color_management/color_space.hpp"

#include <algorithm>
#include <cmath>

namespace nie::core {

ImageBuffer::ImageBuffer(uint32_t width, uint32_t height, uint8_t bit_depth, bool has_alpha)
    : width_(width), height_(height), data_(static_cast<size_t>(width) * height * 4, 0.0f) {
    metadata.source_bit_depth = bit_depth;
    metadata.has_alpha = has_alpha;
}

ImageBuffer ImageBuffer::clone() const {
    ImageBuffer copy;
    copy.width_ = width_;
    copy.height_ = height_;
    copy.data_ = data_;
    copy.metadata = metadata;
    return copy;
}

ImageBuffer ImageBuffer::crop(uint32_t x, uint32_t y, uint32_t w, uint32_t h) const {
    if (x >= width_ || y >= height_ || w == 0 || h == 0) {
        return {};
    }
    const uint32_t cw = std::min(w, width_ - x);
    const uint32_t ch = std::min(h, height_ - y);
    ImageBuffer out(cw, ch, metadata.source_bit_depth, metadata.has_alpha);
    out.metadata = metadata;
    for (uint32_t row = 0; row < ch; ++row) {
        const float* src_row = pixel_ptr(x, y + row);
        float* dst_row = out.pixel_ptr(0, row);
        std::copy(src_row, src_row + static_cast<size_t>(cw) * 4, dst_row);
    }
    return out;
}

ImageBuffer from_srgb_u8(const uint8_t* rgba, uint32_t width, uint32_t height, bool has_alpha) {
    ImageBuffer buf(width, height, 8, has_alpha);
    const size_t n = buf.pixel_count();
    float* dst = buf.data();
    #pragma omp parallel for schedule(static) if(n > 65536)
    for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
        const size_t idx = static_cast<size_t>(i) * 4;
        dst[idx + 0] = color_management::srgb_to_linear(rgba[idx + 0] / 255.0f);
        dst[idx + 1] = color_management::srgb_to_linear(rgba[idx + 1] / 255.0f);
        dst[idx + 2] = color_management::srgb_to_linear(rgba[idx + 2] / 255.0f);
        dst[idx + 3] = has_alpha ? (rgba[idx + 3] / 255.0f) : 1.0f;
    }
    return buf;
}

std::vector<uint8_t> to_srgb_u8(const ImageBuffer& img) {
    const size_t n = img.pixel_count();
    std::vector<uint8_t> out(n * 4, 255);
    const float* src = img.data();
    const bool has_alpha = img.metadata.has_alpha;
    #pragma omp parallel for schedule(static) if(n > 65536)
    for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
        const size_t idx = static_cast<size_t>(i) * 4;
        out[idx + 0] = static_cast<uint8_t>(std::lround(color_management::linear_to_srgb(src[idx + 0]) * 255.0f));
        out[idx + 1] = static_cast<uint8_t>(std::lround(color_management::linear_to_srgb(src[idx + 1]) * 255.0f));
        out[idx + 2] = static_cast<uint8_t>(std::lround(color_management::linear_to_srgb(src[idx + 2]) * 255.0f));
        out[idx + 3] = has_alpha ? static_cast<uint8_t>(std::lround(std::clamp(src[idx + 3], 0.0f, 1.0f) * 255.0f)) : 255;
    }
    return out;
}

std::vector<float> extract_luminance(const ImageBuffer& img) {
    const size_t n = img.pixel_count();
    std::vector<float> y(n, 0.0f);
    const float* src = img.data();
    #pragma omp parallel for schedule(static) if(n > 65536)
    for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
        const size_t idx = static_cast<size_t>(i) * 4;
        y[static_cast<size_t>(i)] = 0.2126f * src[idx + 0] + 0.7152f * src[idx + 1] + 0.0722f * src[idx + 2];
    }
    return y;
}

} // namespace nie::core
