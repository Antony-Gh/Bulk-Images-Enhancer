cmake_minimum_required(VERSION 3.20)
project(nie_wasm_cpp LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Configure with: emcmake cmake -S bindings/wasm/cpp -B build_wasm
add_executable(nie_engine_wasm
    wasm_bridge.cpp
    ../../../engine/core/src/image_buffer.cpp
    ../../../engine/core/src/pipeline.cpp
    ../../../engine/core/src/metrics.cpp
    ../../../engine/core/src/c_api.cpp
    ../../../engine/color-management/src/color_space.cpp
    ../../../engine/analysis/src/image_analyzer.cpp
    ../../../engine/denoising/src/denoiser.cpp
    ../../../engine/exposure/src/exposure_corrector.cpp
    ../../../engine/color/src/color_corrector.cpp
    ../../../engine/sharpening/src/sharpener.cpp
    ../../../engine/deblurring/src/deblurrer.cpp
    ../../../engine/upscaling/src/upscaler.cpp
    ../../../engine/upscaling/src/onnx_upscaler.cpp
    ../../../engine/gpu/src/cpu_openmp_backend.cpp
    ../../../engine/gpu/src/vulkan_backend.cpp
)

target_include_directories(nie_engine_wasm PRIVATE
    ../../../engine/core/include
    ../../../engine/color-management/include
    ../../../engine/analysis/include
    ../../../engine/denoising/include
    ../../../engine/exposure/include
    ../../../engine/color/include
    ../../../engine/sharpening/include
    ../../../engine/deblurring/include
    ../../../engine/upscaling/include
    ../../../engine/gpu/include
)

if(EMSCRIPTEN)
    target_link_options(nie_engine_wasm PRIVATE
        "-sMODULARIZE=1"
        "-sEXPORT_ES6=1"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sEXPORTED_FUNCTIONS=['_malloc','_free','_nie_wasm_process_rgba8']"
        "-sEXPORTED_RUNTIME_METHODS=['ccall','cwrap','HEAPU8','HEAPF32']"
    )
endif()
