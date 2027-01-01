#include "nie/core/nie_engine.h"
#include <iostream>

int run_color_analysis_tests();
int run_pipeline_fidelity_tests();

int main() {
    std::cout << "Natural Image Enhancer Engine v" << nie_version() << " Unit & Fidelity Tests\n";

    NieEngine* engine = nie_engine_create();
    NieHardwareCaps caps{};
    if (nie_detect_hardware(engine, &caps) != NIE_STATUS_OK) {
        std::cerr << "FAIL: hardware detection failed\n";
        nie_engine_destroy(engine);
        return 1;
    }
    std::cout << "Hardware: threads=" << caps.cpu_threads
              << " openmp=" << caps.has_openmp
              << " vulkan=" << caps.has_vulkan
              << " gpu=\"" << caps.gpu_name << "\""
              << " vram=" << (caps.gpu_vram_bytes / (1024 * 1024)) << "MB"
              << " onnx=" << caps.has_onnx_runtime << "\n";
    nie_engine_destroy(engine);

    int failures = 0;
    failures += run_color_analysis_tests();
    failures += run_pipeline_fidelity_tests();

    if (failures == 0) {
        std::cout << "ALL C++ TESTS PASSED\n";
        return 0;
    }
    std::cerr << failures << " TEST(S) FAILED\n";
    return 1;
}
