#pragma once

#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"
#include "nie/analysis/image_analyzer.hpp"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace nie::core {

struct StageTiming {
    std::string stage;
    double elapsed_ms = 0.0;
    bool executed = false;
};

struct PipelineContext {
    std::atomic<bool> cancelled{false};
    std::function<void(float, const char*)> progress_cb;
    std::vector<StageTiming> timings;
    std::string active_backend = "CPU-OpenMP";

    bool is_cancelled() const noexcept {
        return cancelled.load(std::memory_order_relaxed);
    }

    void report_progress(float p, const char* stage) {
        if (progress_cb) {
            progress_cb(std::clamp(p, 0.0f, 1.0f), stage);
        }
    }
};

class EnhancementPipeline {
public:
    static NieStatus run(
        const ImageBuffer& input,
        const NieEnhanceParams& params,
        ImageBuffer& output,
        PipelineContext& ctx
    );
};

} // namespace nie::core
