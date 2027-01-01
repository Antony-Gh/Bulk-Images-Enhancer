#include "nie/gpu/accelerator.hpp"

#ifdef NIE_HAS_OPENMP
#include <omp.h>
#endif
#include <thread>

namespace nie::gpu {

class CpuOpenMpAccelerator final : public IGpuAccelerator {
public:
    NieGpuBackend backend_type() const noexcept override { return NIE_GPU_CPU_ONLY; }
    std::string device_name() const override { return "CPU (OpenMP Tiled)"; }
    uint64_t vram_bytes() const noexcept override { return 0; }
    bool is_available() const noexcept override { return true; }
};

std::unique_ptr<IGpuAccelerator> create_cpu_accelerator() {
    return std::make_unique<CpuOpenMpAccelerator>();
}

} // namespace nie::gpu
