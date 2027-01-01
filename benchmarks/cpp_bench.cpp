#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"
#include "nie/core/pipeline.hpp"

#include <chrono>
#include <iostream>

int main() {
    constexpr uint32_t W = 1920;
    constexpr uint32_t H = 1080;
    nie::core::ImageBuffer img(W, H, 8, false);
    float* p = img.data();
    for (uint32_t y = 0; y < H; ++y) {
        for (uint32_t x = 0; x < W; ++x) {
            const size_t i = (static_cast<size_t>(y) * W + x) * 4;
            p[i + 0] = 0.2f + 0.5f * static_cast<float>(x) / W;
            p[i + 1] = 0.3f + 0.4f * static_cast<float>(y) / H;
            p[i + 2] = 0.4f;
            p[i + 3] = 1.0f;
        }
    }

    NieEngine* engine = nie_engine_create();
    NieHardwareCaps caps{};
    nie_detect_hardware(engine, &caps);
    std::cout << "Benchmark 1080p (" << W << "x" << H << ") | Threads=" << caps.cpu_threads
              << " | Backend=" << caps.gpu_name << "\n";

    for (NieProfile prof : {NIE_PROFILE_NATURAL, NIE_PROFILE_BALANCED}) {
        NieEnhanceParams params = nie_default_params(prof);
        nie::core::ImageBuffer out;
        nie::core::PipelineContext ctx;
        const auto t0 = std::chrono::steady_clock::now();
        const NieStatus st = nie::core::EnhancementPipeline::run(img, params, out, ctx);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::cout << "  Profile=" << (prof == NIE_PROFILE_NATURAL ? "Natural" : "Balanced")
                  << " status=" << st << " total_ms=" << ms << "\n";
        for (const auto& t : ctx.timings) {
            std::cout << "    - " << t.stage << ": " << t.elapsed_ms << " ms (executed=" << t.executed << ")\n";
        }
    }

    nie_engine_destroy(engine);
    return 0;
}
