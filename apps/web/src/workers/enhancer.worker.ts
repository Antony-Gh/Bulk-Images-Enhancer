import { EnhanceParams } from '../types/enhancer';

interface WasmExports extends WebAssembly.Exports {
  memory: WebAssembly.Memory;
  wasm_alloc: (bytes: number) => number;
  wasm_free: (ptr: number, bytes: number) => void;
  nie_wasm_enhance_rgba8: (
    inPtr: number,
    outPtr: number,
    width: number,
    height: number,
    lumaDenoise: number,
    chromaDenoise: number,
    texturePreservation: number,
    exposureEv: number,
    shadowRecovery: number,
    highlightRecovery: number,
    temperatureShift: number,
    tintShift: number,
    saturation: number,
    vibrance: number,
    globalContrast: number,
    sharpening: number,
    haloSuppression: number
  ) => number;
}

let wasmPromise: Promise<WasmExports | null> | null = null;

async function getWasm(): Promise<WasmExports | null> {
  if (!wasmPromise) {
    wasmPromise = (async () => {
      try {
        const resp = await fetch('/wasm/nie_wasm.wasm');
        if (!resp.ok) return null;
        const buf = await resp.arrayBuffer();
        const { instance } = await WebAssembly.instantiate(buf, {});
        return instance.exports as WasmExports;
      } catch {
        return null;
      }
    })();
  }
  return wasmPromise;
}

function lanczos3Upscale(
  src: Uint8ClampedArray,
  w: number,
  h: number,
  factor: number
): { data: Uint8ClampedArray; width: number; height: number } {
  const ow = w * factor;
  const oh = h * factor;
  const out = new Uint8ClampedArray(ow * oh * 4);
  const sinc = (x: number) => (Math.abs(x) < 1e-5 ? 1 : Math.sin(Math.PI * x) / (Math.PI * x));
  const lanczos = (x: number) => (Math.abs(x) >= 3 ? 0 : sinc(x) * sinc(x / 3));

  const temp = new Float32Array(ow * h * 4);
  for (let y = 0; y < h; y++) {
    for (let ox = 0; ox < ow; ox++) {
      const cx = (ox + 0.5) / factor - 0.5;
      const ix0 = Math.floor(cx);
      let r = 0, g = 0, b = 0, a = 0, ws = 0;
      for (let d = -2; d <= 3; d++) {
        const sx = Math.max(0, Math.min(w - 1, ix0 + d));
        const wt = lanczos(cx - (ix0 + d));
        const idx = (y * w + sx) * 4;
        r += src[idx] * wt;
        g += src[idx + 1] * wt;
        b += src[idx + 2] * wt;
        a += src[idx + 3] * wt;
        ws += wt;
      }
      const inv = ws > 1e-5 ? 1 / ws : 1;
      const oi = (y * ow + ox) * 4;
      temp[oi] = r * inv;
      temp[oi + 1] = g * inv;
      temp[oi + 2] = b * inv;
      temp[oi + 3] = a * inv;
    }
  }

  for (let oy = 0; oy < oh; oy++) {
    const cy = (oy + 0.5) / factor - 0.5;
    const iy0 = Math.floor(cy);
    for (let ox = 0; ox < ow; ox++) {
      let r = 0, g = 0, b = 0, a = 0, ws = 0;
      for (let d = -2; d <= 3; d++) {
        const sy = Math.max(0, Math.min(h - 1, iy0 + d));
        const wt = lanczos(cy - (iy0 + d));
        const idx = (sy * ow + ox) * 4;
        r += temp[idx] * wt;
        g += temp[idx + 1] * wt;
        b += temp[idx + 2] * wt;
        a += temp[idx + 3] * wt;
        ws += wt;
      }
      const inv = ws > 1e-5 ? 1 / ws : 1;
      const oi = (oy * ow + ox) * 4;
      out[oi] = Math.max(0, Math.min(255, Math.round(r * inv)));
      out[oi + 1] = Math.max(0, Math.min(255, Math.round(g * inv)));
      out[oi + 2] = Math.max(0, Math.min(255, Math.round(b * inv)));
      out[oi + 3] = Math.max(0, Math.min(255, Math.round(a * inv)));
    }
  }
  return { data: out, width: ow, height: oh };
}

self.onmessage = async (ev: MessageEvent<{ jobId: number; rgba: ArrayBuffer; width: number; height: number; params: EnhanceParams }>) => {
  const { jobId, rgba, width, height, params } = ev.data;
  const inputBytes = new Uint8ClampedArray(rgba);

  self.postMessage({ type: 'progress', jobId, progress: 0.15, stage: 'initializing_wasm' });
  const wasm = await getWasm();
  let result = new Uint8ClampedArray(inputBytes);

  if (wasm) {
    self.postMessage({ type: 'progress', jobId, progress: 0.45, stage: 'wasm_enhancement' });
    const byteLen = inputBytes.length;
    const inPtr = wasm.wasm_alloc(byteLen);
    const outPtr = wasm.wasm_alloc(byteLen);
    try {
      new Uint8Array(wasm.memory.buffer, inPtr, byteLen).set(inputBytes);
      wasm.nie_wasm_enhance_rgba8(
        inPtr,
        outPtr,
        width,
        height,
        params.luma_denoise,
        params.chroma_denoise,
        params.texture_preservation,
        params.exposure_ev,
        params.shadow_recovery,
        params.highlight_recovery,
        params.temperature_shift,
        params.tint_shift,
        params.saturation,
        params.vibrance,
        params.global_contrast,
        params.sharpening,
        params.halo_suppression
      );
      result = new Uint8ClampedArray(new Uint8Array(wasm.memory.buffer, outPtr, byteLen));
    } finally {
      wasm.wasm_free(inPtr, byteLen);
      wasm.wasm_free(outPtr, byteLen);
    }
  }

  let outW = width;
  let outH = height;
  if (params.upscale_factor > 1 && params.upscale_method !== 'none') {
    self.postMessage({ type: 'progress', jobId, progress: 0.80, stage: 'faithful_upscaling' });
    const up = lanczos3Upscale(result, width, height, params.upscale_factor);
    result = up.data;
    outW = up.width;
    outH = up.height;
  }

  const workerCtx = self as unknown as { postMessage: (msg: unknown, transfer?: Transferable[]) => void };
  workerCtx.postMessage(
    {
      type: 'done',
      jobId,
      rgba: result.buffer,
      width: outW,
      height: outH,
      backend: wasm ? 'WebAssembly (nie_wasm.wasm)' : 'Worker Fallback',
    },
    [result.buffer]
  );
};
