cmake_minimum_required(VERSION 3.20)
project(NaturalImageEnhancer VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(NIE_BUILD_SHARED "Build nie_engine as a shared library" OFF)
option(NIE_BUILD_TESTS "Build C++ unit and quality tests" ON)
option(NIE_BUILD_BENCHMARKS "Build C++ performance benchmarks" ON)
option(NIE_ENABLE_OPENMP "Enable OpenMP CPU multithreading" ON)
option(NIE_ENABLE_VULKAN "Enable dynamic Vulkan GPU device discovery/backend" ON)
option(NIE_ENABLE_OPENCV "Enable optional OpenCV integration" OFF)
option(NIE_ENABLE_LIBVIPS "Enable optional libvips integration" OFF)
option(NIE_ENABLE_OIIO "Enable optional OpenImageIO integration" OFF)
option(NIE_ENABLE_ONNXRUNTIME "Enable dynamic ONNX Runtime C API bridge" ON)
option(NIE_ENABLE_CUDA "Enable optional NVIDIA CUDA backend" OFF)
option(NIE_ENABLE_METAL "Enable optional Apple Metal backend" OFF)

if(MSVC)
    add_compile_options(/W4 /O2 /fp:fast)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -O3)
endif()

if(NIE_ENABLE_OPENMP AND NOT EMSCRIPTEN)
    find_package(OpenMP)
endif()

set(NIE_ENGINE_SOURCES
    engine/core/src/image_buffer.cpp
    engine/core/src/pipeline.cpp
    engine/core/src/metrics.cpp
    engine/core/src/c_api.cpp
    engine/color-management/src/color_space.cpp
    engine/analysis/src/image_analyzer.cpp
    engine/denoising/src/denoiser.cpp
    engine/exposure/src/exposure_corrector.cpp
    engine/color/src/color_corrector.cpp
    engine/sharpening/src/sharpener.cpp
    engine/deblurring/src/deblurrer.cpp
    engine/upscaling/src/upscaler.cpp
    engine/upscaling/src/onnx_upscaler.cpp
    engine/gpu/src/cpu_openmp_backend.cpp
    engine/gpu/src/vulkan_backend.cpp
)

if(NIE_ENABLE_CUDA)
    enable_language(CUDA)
    list(APPEND NIE_ENGINE_SOURCES engine/gpu/src/cuda_backend.cu)
endif()

if(NIE_ENABLE_METAL AND APPLE)
    enable_language(OBJCXX)
    list(APPEND NIE_ENGINE_SOURCES engine/gpu/src/metal_backend.mm)
endif()

if(NIE_BUILD_SHARED)
    add_library(nie_engine SHARED ${NIE_ENGINE_SOURCES})
    target_compile_definitions(nie_engine PRIVATE NIE_BUILD_DLL=1 PUBLIC NIE_SHARED=1)
else()
    add_library(nie_engine STATIC ${NIE_ENGINE_SOURCES})
endif()

target_include_directories(nie_engine
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/color-management/include
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/analysis/include
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/denoising/include
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/exposure/include
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/color/include
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/sharpening/include
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/deblurring/include
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/upscaling/include
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/gpu/include
)

if(OpenMP_CXX_FOUND)
    target_link_libraries(nie_engine PUBLIC OpenMP::OpenMP_CXX)
    target_compile_definitions(nie_engine PUBLIC NIE_HAS_OPENMP=1)
endif()

if(NIE_ENABLE_VULKAN AND NOT EMSCRIPTEN)
    target_compile_definitions(nie_engine PUBLIC NIE_HAS_DYNAMIC_VULKAN=1)
endif()

if(NIE_ENABLE_ONNXRUNTIME AND NOT EMSCRIPTEN)
    target_compile_definitions(nie_engine PUBLIC NIE_HAS_DYNAMIC_ONNX=1)
endif()

if(NIE_ENABLE_OPENCV)
    find_package(OpenCV REQUIRED)
    target_link_libraries(nie_engine PUBLIC ${OpenCV_LIBS})
    target_compile_definitions(nie_engine PUBLIC NIE_HAS_OPENCV=1)
endif()

if(NIE_ENABLE_LIBVIPS)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(VIPS REQUIRED vips-cpp)
    target_include_directories(nie_engine PUBLIC ${VIPS_INCLUDE_DIRS})
    target_link_libraries(nie_engine PUBLIC ${VIPS_LIBRARIES})
    target_compile_definitions(nie_engine PUBLIC NIE_HAS_LIBVIPS=1)
endif()

if(NIE_ENABLE_OIIO)
    find_package(OpenImageIO REQUIRED)
    target_link_libraries(nie_engine PUBLIC OpenImageIO::OpenImageIO)
    target_compile_definitions(nie_engine PUBLIC NIE_HAS_OIIO=1)
endif()

if(UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
    target_link_libraries(nie_engine PUBLIC dl pthread)
endif()

if(NIE_BUILD_TESTS)
    enable_testing()
    add_executable(nie_unit_tests
        tests/unit/test_main.cpp
        tests/unit/test_color_analysis.cpp
        tests/unit/test_pipeline_fidelity.cpp
    )
    target_link_libraries(nie_unit_tests PRIVATE nie_engine)
    add_test(NAME nie_unit_tests COMMAND nie_unit_tests)

    add_executable(nie_quality_suite
        tests/quality/quality_suite.cpp
    )
    target_link_libraries(nie_quality_suite PRIVATE nie_engine)
    add_test(NAME nie_quality_suite COMMAND nie_quality_suite)
endif()

if(NIE_BUILD_BENCHMARKS AND NOT EMSCRIPTEN)
    add_executable(nie_benchmarks benchmarks/cpp_bench.cpp)
    target_link_libraries(nie_benchmarks PRIVATE nie_engine)
endif()
