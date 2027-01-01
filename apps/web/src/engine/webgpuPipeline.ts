import { EnhanceParams } from '../types/enhancer';

/**
 * WebGPU WGSL Compute Shader for fast linear-light exposure, shadow/highlight recovery,
 * white balance, skin-safe vibrance, and S-curve contrast directly in the browser.
 * Used when navigator.gpu is available and denoising/upscaling passes are delegated or off.
 */
const ENHANCE_WGSL = /* wgsl */ `
struct Uniforms {
  width: u32,
  height: u32,
  exposure_ev: f32,
  shadow_recovery: f32,
  highlight_recovery: f32,
  temperature_shift: f32,
  tint_shift: f32,
  saturation: f32,
  vibrance: f32,
  global_contrast: f32,
};

@group(0) @binding(0) var<uniform> u: Uniforms;
@group(0) @binding(1) var<storage, read> src_rgba: array<u32>;
@group(0) @binding(2) var<storage, read_write> dst_rgba: array<u32>;

fn srgb_to_lin(c: f32) -> f32 {
  let ac = max(0.0, c);
  if (ac <= 0.04045) { return ac / 12.92; }
  return pow((ac + 0.055) / 1.055, 2.4);
}

fn lin_to_srgb(c: f32) -> f32 {
  let ac = clamp(c, 0.0, 1.0);
  if (ac <= 0.0031308) { return ac * 12.92; }
  return 1.055 * pow(ac, 1.0 / 2.4) - 0.055;
}

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) gid: vec3<u32>) {
  let idx = gid.x;
  let total = u.width * u.height;
  if (idx >= total) { return; }

  let packed = src_rgba[idx];
  let ur = f32(packed & 0xFFu) / 255.0;
  let ug = f32((packed >> 8u) & 0xFFu) / 255.0;
  let ub = f32((packed >> 16u) & 0xFFu) / 255.0;
  let ua = (packed >> 24u) & 0xFFu;

  var r = srgb_to_lin(ur);
  var g = srgb_to_lin(ug);
  var b = srgb_to_lin(ub);

  let ev_gain = pow(2.0, clamp(u.exposure_ev, -2.0, 2.0));
  let t = clamp(u.temperature_shift, -1.0, 1.0) * 0.22;
  let gs = clamp(u.tint_shift, -1.0, 1.0) * 0.16;
  let rg = exp(t + 0.5 * gs);
  let gg = exp(-0.7 * gs);
  let bg = exp(-t + 0.5 * gs);
  let norm = 3.0 / (rg + gg + bg);

  r = r * ev_gain * rg * norm;
  g = g * ev_gain * gg * norm;
  b = b * ev_gain * bg * norm;

  var y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
  if (u.shadow_recovery > 0.005 && y > 1e-6 && y < 0.35) {
    let ws = pow(1.0 - y / 0.35, 2.0);
    let lift = 1.0 + clamp(u.shadow_recovery, 0.0, 1.0) * 1.1 * ws;
    r *= lift; g *= lift; b *= lift; y *= lift;
  }
  if (u.highlight_recovery > 0.005 && y > 0.65) {
    let wh = clamp((y - 0.65) / 0.35, 0.0, 1.0);
    let comp = 1.0 - clamp(u.highlight_recovery, 0.0, 1.0) * 0.22 * wh * wh;
    r *= comp; g *= comp; b *= comp;
  }

  r = clamp(r, 0.0, 1.0);
  g = clamp(g, 0.0, 1.0);
  b = clamp(b, 0.0, 1.0);

  if (abs(u.saturation) > 0.005 || abs(u.vibrance) > 0.005) {
    let max_c = max(r, max(g, b));
    let min_c = min(r, min(g, b));
    let chroma = max_c - min_c;
    let lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    let is_skin = select(0.0, 0.65, r > g && g > b && (r - b) > 0.05 && lum > 0.04 && lum < 0.85);
    let c_scale = clamp((1.0 + u.vibrance * (1.0 - chroma) * (1.0 - 0.75 * is_skin)) * (1.0 + u.saturation * (1.0 - 0.35 * is_skin)), 0.3, 1.6);
    r = clamp(lum + (r - lum) * c_scale, 0.0, 1.0);
    g = clamp(lum + (g - lum) * c_scale, 0.0, 1.0);
    b = clamp(lum + (b - lum) * c_scale, 0.0, 1.0);
  }

  var sr = lin_to_srgb(r);
  var sg = lin_to_srgb(g);
  var sb = lin_to_srgb(b);

  if (abs(u.global_contrast) > 0.005) {
    let sy = 0.2126 * sr + 0.7152 * sg + 0.0722 * sb;
    let scurve = clamp(sy + u.global_contrast * 0.45 * (sy * (1.0 - sy)) * (2.0 * (sy - 0.5)), 0.0, 1.0);
    let sc = select(1.0, scurve / sy, sy > 1e-4);
    sr = clamp(sr * sc, 0.0, 1.0);
    sg = clamp(sg * sc, 0.0, 1.0);
    sb = clamp(sb * sc, 0.0, 1.0);
  }

  let or8 = u32(round(sr * 255.0)) & 0xFFu;
  let og8 = u32(round(sg * 255.0)) & 0xFFu;
  let ob8 = u32(round(sb * 255.0)) & 0xFFu;
  dst_rgba[idx] = or8 | (og8 << 8u) | (ob8 << 16u) | (ua << 24u);
}
`;

export async function tryRunWebGpuTonePass(
  rgba: Uint8ClampedArray,
  width: number,
  height: number,
  params: EnhanceParams
): Promise<Uint8ClampedArray | null> {
  // Only use WebGPU fast pass when heavy spatial filters (denoise/sharpen/upscale) aren't needed
  if (
    params.luma_denoise > 0.01 ||
    params.chroma_denoise > 0.01 ||
    params.sharpening > 0.01 ||
    params.upscale_factor > 1
  ) {
    return null;
  }

  const navAny = navigator as Navigator & { gpu?: GPU };
  if (!navAny.gpu) return null;

  try {
    const adapter = await navAny.gpu.requestAdapter();
    if (!adapter) return null;
    const device = await adapter.requestDevice();

    const pixelCount = width * height;
    const byteSize = pixelCount * 4;

    const srcBuf = device.createBuffer({
      size: byteSize,
      usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST,
    });
    device.queue.writeBuffer(srcBuf, 0, rgba.buffer, rgba.byteOffset, byteSize);

    const dstBuf = device.createBuffer({
      size: byteSize,
      usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_SRC,
    });
    const readBuf = device.createBuffer({
      size: byteSize,
      usage: GPUBufferUsage.MAP_READ | GPUBufferUsage.COPY_DST,
    });

    const uniData = new ArrayBuffer(48);
    const u32View = new Uint32Array(uniData);
    const f32View = new Float32Array(uniData);
    u32View[0] = width;
    u32View[1] = height;
    f32View[2] = params.exposure_ev;
    f32View[3] = params.shadow_recovery;
    f32View[4] = params.highlight_recovery;
    f32View[5] = params.temperature_shift;
    f32View[6] = params.tint_shift;
    f32View[7] = params.saturation;
    f32View[8] = params.vibrance;
    f32View[9] = params.global_contrast;

    const uniBuf = device.createBuffer({
      size: 48,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    });
    device.queue.writeBuffer(uniBuf, 0, uniData);

    const module = device.createShaderModule({ code: ENHANCE_WGSL });
    const pipeline = device.createComputePipeline({
      layout: 'auto',
      compute: { module, entryPoint: 'main' },
    });

    const bindGroup = device.createBindGroup({
      layout: pipeline.getBindGroupLayout(0),
      entries: [
        { binding: 0, resource: { buffer: uniBuf } },
        { binding: 1, resource: { buffer: srcBuf } },
        { binding: 2, resource: { buffer: dstBuf } },
      ],
    });

    const encoder = device.createCommandEncoder();
    const pass = encoder.beginComputePass();
    pass.setPipeline(pipeline);
    pass.setBindGroup(0, bindGroup);
    pass.dispatchWorkgroups(Math.ceil(pixelCount / 64));
    pass.end();
    encoder.copyBufferToBuffer(dstBuf, 0, readBuf, 0, byteSize);
    device.queue.submit([encoder.finish()]);

    await readBuf.mapAsync(GPUMapMode.READ);
    const out = new Uint8ClampedArray(readBuf.getMappedRange().slice(0));
    readBuf.unmap();
    srcBuf.destroy();
    dstBuf.destroy();
    readBuf.destroy();
    uniBuf.destroy();
    return out;
  } catch {
    return null;
  }
}
