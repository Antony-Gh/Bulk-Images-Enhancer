# User Guide — Natural Image Enhancer

## 1. Getting Started

1. **Open an Image** — Drag and drop a photograph onto the workspace, click **Open Image**, or click **Load Sample Photo** to explore with the built-in 800×520 calibration scene.
2. **Automatic Pre-Analysis** — As soon as an image loads, Natural Image Enhancer measures noise levels (luminance & chrominance), dynamic range, shadow/highlight clipping, and exposure distribution.
3. **Review the Advisory & Histogram** — Clean, well-exposed photographs are flagged and left virtually unchanged in **Natural Mode**.

## 2. Processing Profiles

- **Natural (Default)**: Minimal intervention. Conservative noise reduction only when measurable uncorrelated noise exists. Preserves original exposure intent (low-key portraits, night scenes, white documents, high-key product shots), natural colors, and zero artificial sharpening.
- **Balanced**: Moderate noise reduction (NLM enabled), gentle exposure/shadow/highlight recovery, subtle white-balance cast removal, halo-guarded local tone mapping, and skin-tone-protected vibrance.
- **Advanced**: Unlocks every individual slider with safe defaults. Clicking any slider automatically switches to Advanced mode. Use **Auto-Analyze** to re-seed from the image's analysis report or **Reset** to return to Natural defaults.

## 3. Comparing Against the Original

All comparison views reference the unmodified source image — never an intermediate render:

- **Split Slider**: Drag the vertical handle left/right to compare Original vs Enhanced pixel-for-pixel.
- **Side-by-Side**: Synchronized zoom and pan across two dedicated panes.
- **Original (Hold `Space`)**: Instant toggle to inspect the untouched source photograph.
- **Enhanced**: Full unobstructed preview of the processed image.
- **Zoom & Pan**: Use `Fit`, `50%`, `100%` (1:1 actual pixel inspection), `200%`, `400%`, or scroll wheel to zoom; drag anywhere on the canvas to pan. At ≥200% zoom, nearest-neighbor rendering shows exact pixel structure.

## 4. Telemetry & Privacy Indicators

- **Luminance Histogram**: 64-bin distribution highlighting shadow clipping (cyan) and highlight clipping (amber).
- **Live Fidelity Readout**: Displays PSNR (dB), SSIM, and Edge Preservation vs the original source.
- **Privacy Pill**:
  - Green (`100% Local Processing (No Upload)`): Images remain strictly in browser memory via WebGPU Compute / WebAssembly (`nie_wasm.wasm`).
  - Amber (`Local + Rust API Ready`): Indicates the optional local Rust backend (`127.0.0.1:8787`) is reachable for multi-format TIFF/16-bit/ICC export.

## 5. Non-Destructive Exporting

Click **Export** to save a copy (`<original_name>_enhanced.<ext>`):
- **PNG**: Lossless, preserves transparency.
- **JPEG**: Adjustable quality (50–100%).
- **WebP**: Modern compact web format.
- The original source file is **never overwritten** unless explicitly confirmed in the native API/desktop layer.
