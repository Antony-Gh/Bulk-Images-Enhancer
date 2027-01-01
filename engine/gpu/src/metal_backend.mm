// Optional Apple Metal acceleration backend (compiled only on Apple platforms when NIE_ENABLE_METAL=ON)
#include "nie/gpu/accelerator.hpp"

#if defined(__APPLE__) && defined(NIE_HAS_METAL)
#import <Metal/Metal.h>

namespace nie::gpu {

class MetalAccelerator final : public IGpuAccelerator {
public:
    MetalAccelerator() {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (dev != nil) {
            available_ = true;
            name_ = [[dev name] UTF8String];
            vram_ = [dev recommendedMaxWorkingSetSize];
        }
    }
    NieGpuBackend backend_type() const noexcept override { return NIE_GPU_METAL; }
    std::string device_name() const override { return name_; }
    uint64_t vram_bytes() const noexcept override { return vram_; }
    bool is_available() const noexcept override { return available_; }

private:
    bool available_ = false;
    std::string name_;
    uint64_t vram_ = 0;
};

} // namespace nie::gpu
#endif
