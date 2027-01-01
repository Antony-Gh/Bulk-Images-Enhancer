cmake_minimum_required(VERSION 3.20)
project(nie_engine_jni LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(NIE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../..")

add_library(nie_engine_jni SHARED
    jni_bridge.cpp
    ${NIE_ROOT}/engine/core/src/image_buffer.cpp
    ${NIE_ROOT}/engine/core/src/pipeline.cpp
    ${NIE_ROOT}/engine/core/src/metrics.cpp
    ${NIE_ROOT}/engine/core/src/c_api.cpp
    ${NIE_ROOT}/engine/color-management/src/color_space.cpp
    ${NIE_ROOT}/engine/analysis/src/image_analyzer.cpp
    ${NIE_ROOT}/engine/denoising/src/denoiser.cpp
    ${NIE_ROOT}/engine/exposure/src/exposure_corrector.cpp
    ${NIE_ROOT}/engine/color/src/color_corrector.cpp
    ${NIE_ROOT}/engine/sharpening/src/sharpener.cpp
    ${NIE_ROOT}/engine/deblurring/src/deblurrer.cpp
    ${NIE_ROOT}/engine/upscaling/src/upscaler.cpp
    ${NIE_ROOT}/engine/upscaling/src/onnx_upscaler.cpp
    ${NIE_ROOT}/engine/gpu/src/cpu_openmp_backend.cpp
    ${NIE_ROOT}/engine/gpu/src/vulkan_backend.cpp
)

target_include_directories(nie_engine_jni PRIVATE
    ${NIE_ROOT}/engine/core/include
    ${NIE_ROOT}/engine/color-management/include
    ${NIE_ROOT}/engine/analysis/include
    ${NIE_ROOT}/engine/denoising/include
    ${NIE_ROOT}/engine/exposure/include
    ${NIE_ROOT}/engine/color/include
    ${NIE_ROOT}/engine/sharpening/include
    ${NIE_ROOT}/engine/deblurring/include
    ${NIE_ROOT}/engine/upscaling/include
    ${NIE_ROOT}/engine/gpu/include
)

target_compile_options(nie_engine_jni PRIVATE -O3 -Wall -Wextra)

if(ANDROID)
    find_library(log-lib log)
    target_link_libraries(nie_engine_jni PRIVATE ${log-lib} dl)
endif()
