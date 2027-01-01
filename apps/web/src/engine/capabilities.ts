import { BrowserCapabilities } from '../types/enhancer';

export async function detectBrowserCapabilities(apiBaseUrl?: string): Promise<BrowserCapabilities> {
  const isTauri = typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window;
  const hasWasm = typeof WebAssembly === 'object';
  const hasWebWorkers = typeof Worker !== 'undefined';
  const hasWebCodecs = typeof globalThis !== 'undefined' && 'ImageDecoder' in globalThis;

  let hasWebGpu = false;
  let gpuAdapterName = 'CPU / WebAssembly';
  const navAny = navigator as Navigator & { gpu?: { requestAdapter: () => Promise<{ info?: { description?: string; device?: string } } | null> } };
  if (navAny.gpu) {
    try {
      const adapter = await navAny.gpu.requestAdapter();
      if (adapter) {
        hasWebGpu = true;
        gpuAdapterName = adapter.info?.description || adapter.info?.device || 'WebGPU Compute Adapter';
      }
    } catch {
      hasWebGpu = false;
    }
  }

  let backendConnected = false;
  if (apiBaseUrl) {
    try {
      const res = await fetch(`${apiBaseUrl}/api/health`, { signal: AbortSignal.timeout(800) });
      backendConnected = res.ok;
    } catch {
      backendConnected = false;
    }
  }

  return {
    hasWasm,
    hasWebGpu,
    hasWebWorkers,
    hasWebCodecs,
    isTauri,
    backendConnected,
    gpuAdapterName,
  };
}
