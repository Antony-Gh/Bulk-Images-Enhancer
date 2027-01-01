#pragma once

#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"

#include <memory>
#include <string>

namespace nie::gpu {

class IGpuAccelerator {
public:
    virtual ~IGpuAccelerator() = default;
    virtual NieGpuBackend backend_type() const noexcept = 0;
    virtual std::string device_name() const = 0;
    virtual uint64_t vram_bytes() const noexcept = 0;
    virtual bool is_available() const noexcept = 0;
};

NieHardwareCaps detect_hardware_capabilities();
std::unique_ptr<IGpuAccelerator> create_vulkan_accelerator();
std::unique_ptr<IGpuAccelerator> create_cpu_accelerator();

} // namespace nie::gpu
