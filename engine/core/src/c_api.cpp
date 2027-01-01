#include "nie/core/nie_engine.h"
#include "nie/analysis/image_analyzer.hpp"
#include "nie/color_management/color_space.hpp"
#include "nie/core/image_buffer.hpp"
#include "nie/core/metrics.hpp"
#include "nie/core/pipeline.hpp"
#include "nie/gpu/accelerator.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

struct NieEngine {
    std::atomic<bool> cancel_flag{false};
    std::string last_error;
};

namespace {

nie::core::ImageBuffer view_to_buffer(const NieImageView* view) {
    nie::core::ImageBuffer buf(view->width, view->height, view->source_bit_depth ? view->source_bit_depth : 8, view->has_alpha != 0);
    const uint32_t stride = view->stride_floats ? view->stride_floats : (view->width * 4);
    for (uint32_t y = 0; y < view->height; ++y) {
        const float* src = view->rgba32f + static_cast<size_t>(y) * stride;
        float* dst = buf.pixel_ptr(0, y);
        std::copy(src, src + static_cast<size_t>(view->width) * 4, dst);
    }
    return buf;
}

void skip_ppm_ws(std::istream& is) {
    while (true) {
        int ch = is.peek();
        if (ch == EOF) break;
        if (std::isspace(ch)) {
            is.get();
        } else if (ch == '#') {
            std::string dummy;
            std::getline(is, dummy);
        } else {
            break;
        }
    }
}

} // namespace

extern "C" {

const char* nie_version(void) {
    return "1.0.0";
}

NieEngine* nie_engine_create(void) {
    return new (std::nothrow) NieEngine();
}

void nie_engine_destroy(NieEngine* engine) {
    delete engine;
}

const char* nie_last_error(const NieEngine* engine) {
    return engine ? engine->last_error.c_str() : "null engine";
}

NieStatus nie_detect_hardware(NieEngine* engine, NieHardwareCaps* out_caps) {
    if (!out_caps) {
        if (engine) engine->last_error = "out_caps is null";
        return NIE_STATUS_INVALID_ARG;
    }
    *out_caps = nie::gpu::detect_hardware_capabilities();
    return NIE_STATUS_OK;
}

NieEnhanceParams nie_default_params(NieProfile profile) {
    NieEnhanceParams p{};
    p.profile = profile;
    p.texture_preservation = 0.85f;
    p.gamma = 1.0f;
    p.halo_suppression = 0.85f;
    p.upscale_factor = 1;
    p.upscale_method = NIE_UPSCALE_NONE;
    p.allow_ai_denoise = 0;
    p.allow_generative_upscale = 0;
    p.tile_size = 0;
    p.tile_overlap = 32;
    p.onnx_model_path = nullptr;

    if (profile == NIE_PROFILE_NATURAL) {
        p.luma_denoise = 0.12f;
        p.chroma_denoise = 0.20f;
        p.texture_preservation = 0.92f;
        p.use_nlm_denoising = 0;
        p.sharpening = 0.0f;
        p.deblur_strength = 0.0f;
    } else if (profile == NIE_PROFILE_BALANCED) {
        p.luma_denoise = 0.22f;
        p.chroma_denoise = 0.35f;
        p.texture_preservation = 0.85f;
        p.use_nlm_denoising = 1;
        p.shadow_recovery = 0.15f;
        p.highlight_recovery = 0.25f;
        p.local_tone_mapping = 0.15f;
        p.color_cast_removal = 0.30f;
        p.vibrance = 0.08f;
        p.global_contrast = 0.06f;
        p.local_contrast = 0.06f;
        p.sharpening = 0.0f;
    } else {
        p.luma_denoise = 0.20f;
        p.chroma_denoise = 0.30f;
        p.texture_preservation = 0.85f;
        p.use_nlm_denoising = 1;
    }
    return p;
}

NieStatus nie_analyze_rgba32f(
    NieEngine* engine,
    const NieImageView* input,
    NieAnalysisReport* out_report
) {
    if (!input || !input->rgba32f || input->width == 0 || input->height == 0 || !out_report) {
        if (engine) engine->last_error = "Invalid input view or output report pointer";
        return NIE_STATUS_INVALID_ARG;
    }
    const auto buf = view_to_buffer(input);
    *out_report = nie::analysis::ImageAnalyzer::analyze(buf);
    return NIE_STATUS_OK;
}

NieStatus nie_recommend_params(
    const NieAnalysisReport* report,
    NieProfile profile,
    NieEnhanceParams* out_params
) {
    if (!report || !out_params) return NIE_STATUS_INVALID_ARG;
    *out_params = nie::analysis::ImageAnalyzer::recommend_params(*report, profile);
    return NIE_STATUS_OK;
}

NieStatus nie_enhance_rgba32f(
    NieEngine* engine,
    const NieImageView* input,
    const NieEnhanceParams* params,
    float* out_rgba32f,
    uint32_t out_width,
    uint32_t out_height,
    NieProgressCallback progress_cb,
    void* user_data
) {
    if (!input || !input->rgba32f || input->width == 0 || input->height == 0 ||
        !params || !out_rgba32f || out_width == 0 || out_height == 0) {
        if (engine) engine->last_error = "Invalid argument to nie_enhance_rgba32f";
        return NIE_STATUS_INVALID_ARG;
    }

    const uint8_t factor = (params->upscale_factor > 1 && params->upscale_method != NIE_UPSCALE_NONE)
        ? params->upscale_factor : 1;
    if (out_width != input->width * factor || out_height != input->height * factor) {
        if (engine) engine->last_error = "Output buffer dimensions do not match input * upscale_factor";
        return NIE_STATUS_INVALID_ARG;
    }

    const auto in_buf = view_to_buffer(input);
    nie::core::ImageBuffer out_buf;
    nie::core::PipelineContext ctx;
    if (engine) {
        ctx.cancelled.store(engine->cancel_flag.load(std::memory_order_relaxed));
    }
    if (progress_cb) {
        ctx.progress_cb = [progress_cb, user_data, engine, &ctx](float p, const char* stage) {
            const int cont = progress_cb(p, stage, user_data);
            if (cont == 0 || (engine && engine->cancel_flag.load(std::memory_order_relaxed))) {
                ctx.cancelled.store(true);
            }
        };
    }

    const NieStatus st = nie::core::EnhancementPipeline::run(in_buf, *params, out_buf, ctx);
    if (st != NIE_STATUS_OK) {
        if (engine) engine->last_error = (st == NIE_STATUS_CANCELLED) ? "Processing cancelled" : "Pipeline failed";
        return st;
    }

    const size_t total_floats = static_cast<size_t>(out_width) * out_height * 4;
    std::copy(out_buf.data(), out_buf.data() + total_floats, out_rgba32f);
    return NIE_STATUS_OK;
}

void nie_request_cancel(NieEngine* engine) {
    if (engine) engine->cancel_flag.store(true, std::memory_order_relaxed);
}

void nie_reset_cancel(NieEngine* engine) {
    if (engine) engine->cancel_flag.store(false, std::memory_order_relaxed);
}

NieStatus nie_compute_fidelity(
    const NieImageView* reference_img,
    const NieImageView* candidate_img,
    NieFidelityReport* out_report
) {
    if (!reference_img || !candidate_img || !out_report ||
        !reference_img->rgba32f || !candidate_img->rgba32f) {
        return NIE_STATUS_INVALID_ARG;
    }
    const auto ref_buf = view_to_buffer(reference_img);
    const auto cand_buf = view_to_buffer(candidate_img);
    return nie::core::compute_fidelity_metrics(ref_buf, cand_buf, *out_report);
}

NieStatus nie_load_ppm_rgba32f(
    const char* path,
    float** out_rgba32f,
    uint32_t* out_width,
    uint32_t* out_height
) {
    if (!path || !out_rgba32f || !out_width || !out_height) return NIE_STATUS_INVALID_ARG;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return NIE_STATUS_IO_ERROR;

    std::string magic;
    ifs >> magic;
    if (magic != "P6") return NIE_STATUS_UNSUPPORTED;
    skip_ppm_ws(ifs);
    uint32_t w = 0, h = 0, maxval = 0;
    ifs >> w;
    skip_ppm_ws(ifs);
    ifs >> h;
    skip_ppm_ws(ifs);
    ifs >> maxval;
    if (!ifs || w == 0 || h == 0 || maxval == 0 || maxval > 255) return NIE_STATUS_UNSUPPORTED;
    ifs.get(); // single whitespace byte before binary payload

    const size_t rgb_bytes = static_cast<size_t>(w) * h * 3;
    std::vector<uint8_t> raw(rgb_bytes);
    ifs.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(rgb_bytes));
    if (!ifs) return NIE_STATUS_IO_ERROR;

    float* buf = static_cast<float*>(std::malloc(static_cast<size_t>(w) * h * 4 * sizeof(float)));
    if (!buf) return NIE_STATUS_OUT_OF_MEMORY;

    const float inv = 1.0f / static_cast<float>(maxval);
    for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
        buf[i * 4 + 0] = nie::color_management::srgb_to_linear(raw[i * 3 + 0] * inv);
        buf[i * 4 + 1] = nie::color_management::srgb_to_linear(raw[i * 3 + 1] * inv);
        buf[i * 4 + 2] = nie::color_management::srgb_to_linear(raw[i * 3 + 2] * inv);
        buf[i * 4 + 3] = 1.0f;
    }

    *out_rgba32f = buf;
    *out_width = w;
    *out_height = h;
    return NIE_STATUS_OK;
}

NieStatus nie_save_ppm_rgba32f(
    const char* path,
    const float* rgba32f,
    uint32_t width,
    uint32_t height
) {
    if (!path || !rgba32f || width == 0 || height == 0) return NIE_STATUS_INVALID_ARG;
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) return NIE_STATUS_IO_ERROR;

    ofs << "P6\n" << width << " " << height << "\n255\n";
    const size_t n = static_cast<size_t>(width) * height;
    std::vector<uint8_t> raw(n * 3);
    for (size_t i = 0; i < n; ++i) {
        raw[i * 3 + 0] = static_cast<uint8_t>(std::clamp(nie::color_management::linear_to_srgb(rgba32f[i * 4 + 0]) * 255.0f + 0.5f, 0.0f, 255.0f));
        raw[i * 3 + 1] = static_cast<uint8_t>(std::clamp(nie::color_management::linear_to_srgb(rgba32f[i * 4 + 1]) * 255.0f + 0.5f, 0.0f, 255.0f));
        raw[i * 3 + 2] = static_cast<uint8_t>(std::clamp(nie::color_management::linear_to_srgb(rgba32f[i * 4 + 2]) * 255.0f + 0.5f, 0.0f, 255.0f));
    }
    ofs.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
    return ofs ? NIE_STATUS_OK : NIE_STATUS_IO_ERROR;
}

void nie_free_buffer(void* ptr) {
    std::free(ptr);
}

} // extern "C"
