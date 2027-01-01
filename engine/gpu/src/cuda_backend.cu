// Optional NVIDIA CUDA acceleration backend (compiled only when NIE_ENABLE_CUDA=ON)
#include "nie/gpu/accelerator.hpp"

#ifdef NIE_HAS_CUDA
#include <cuda_runtime.h>

namespace nie::gpu {

class CudaAccelerator final : public IGpuAccelerator {
public:
    CudaAccelerator() {
        int count = 0;
        if (cudaGetDeviceCount(&count) == cudaSuccess && count > 0) {
            cudaDeviceProp prop{};
            if (cudaGetDeviceProperties(&prop, 0) == cudaSuccess) {
                available_ = true;
                name_ = prop.name;
                vram_ = prop.totalGlobalMem;
            }
        }
    }
    NieGpuBackend backend_type() const noexcept override { return NIE_GPU_CUDA; }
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
