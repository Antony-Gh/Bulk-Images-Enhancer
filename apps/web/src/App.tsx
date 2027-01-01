import React, { useCallback, useEffect, useRef, useState } from 'react';
import { Aperture, Download, ShieldCheck } from 'lucide-react';
import {
  AnalysisReport,
  BrowserCapabilities,
  ComparisonMode,
  EnhanceParams,
  FidelityMetrics,
  Profile,
  defaultParams,
} from './types/enhancer';
import { detectBrowserCapabilities } from './engine/capabilities';
import {
  analyzeImageRgba8,
  computeQuickFidelity,
  recommendFromAnalysis,
} from './engine/localAnalyzer';
import { tryRunWebGpuTonePass } from './engine/webgpuPipeline';
import { ComparisonViewport } from './components/ComparisonViewport';
import { EnhancementSidebar } from './components/EnhancementSidebar';
import { TelemetryPanel } from './components/TelemetryPanel';
import { ExportModal } from './components/ExportModal';

function generateSamplePhoto(width = 800, height = 520): ImageData {
  const data = new Uint8ClampedArray(width * height * 4);
  // Deterministic PRNG for realistic light sensor noise
  let seed = 1337;
  const rand = () => {
    seed = (seed * 1664525 + 1013904223) >>> 0;
    return seed / 4294967296 - 0.5;
  };

  for (let y = 0; y < height; y++) {
    const fy = y / height;
    for (let x = 0; x < width; x++) {
      const fx = x / width;
      // Sky gradient (slightly cool & underexposed so Balanced shows natural lift)
      let r = 0.19 + 0.24 * fy;
      let g = 0.34 + 0.26 * fy;
      let b = 0.58 + 0.14 * fy;

      // Subtle cloud wisps
      const cloud = Math.sin(fx * 9.0 + Math.cos(fy * 6.0)) * Math.cos(fx * 4.5 - fy * 5.0);
      if (fy < 0.52 && cloud > 0.25) {
        const cw = (cloud - 0.25) * 0.48;
        r += cw;
        g += cw * 0.96;
        b += cw * 0.92;
      }

      // Distant mountain ridge
      const ridgeY = 0.50 + 0.08 * Math.sin(fx * 7.2) + 0.04 * Math.cos(fx * 19.0);
      if (fy > ridgeY) {
        r = 0.18 + 0.08 * (fy - ridgeY);
        g = 0.24 + 0.11 * (fy - ridgeY);
        b = 0.29 + 0.09 * (fy - ridgeY);
      }

      // Architectural sunlit block with crisp window mullions (left)
      if (x > 64 && x < 290 && y > 170 && y < 445) {
        const isFrame = (x - 64) % 44 < 5 || (y - 170) % 52 < 5;
        r = isFrame ? 0.62 : 0.26;
        g = isFrame ? 0.59 : 0.28;
        b = isFrame ? 0.54 : 0.31;
      }

      // Foliage / fine texture hillside (bottom)
      if (fy > 0.72) {
        const leaf = 0.05 * Math.sin(x * 0.85) * Math.cos(y * 0.9) + 0.03 * Math.sin((x + y) * 1.4);
        r = 0.17 + leaf * 0.7;
        g = 0.31 + leaf * 1.2;
        b = 0.16 + leaf * 0.5;
      }

      // Portrait skin-tone reference disc with subtle micro-texture (right)
      const dx = x - 560;
      const dy = y - 265;
      const dist = Math.hypot(dx, dy);
      if (dist < 108) {
        const shade = Math.max(0, 1 - dist / 145);
        const micro = 0.015 * Math.sin(x * 1.7) * Math.cos(y * 1.6);
        r = 0.56 + 0.22 * shade + micro;
        g = 0.38 + 0.17 * shade + micro;
        b = 0.29 + 0.13 * shade + micro;
      }

      // Add mild sensor luminance + chroma noise to demonstrate conservative denoising
      const nl = rand() * 0.055;
      const nc = rand() * 0.03;
      const idx = (y * width + x) * 4;
      data[idx] = Math.max(0, Math.min(255, Math.round((r + nl + nc * 0.4) * 255)));
      data[idx + 1] = Math.max(0, Math.min(255, Math.round((g + nl) * 255)));
      data[idx + 2] = Math.max(0, Math.min(255, Math.round((b + nl - nc * 0.4) * 255)));
      data[idx + 3] = 255;
    }
  }
  return new ImageData(data, width, height);
}

const DEFAULT_CAPS: BrowserCapabilities = {
  hasWasm: typeof WebAssembly === 'object',
  hasWebGpu: false,
  hasWebWorkers: typeof Worker !== 'undefined',
  hasWebCodecs: typeof globalThis !== 'undefined' && 'ImageDecoder' in globalThis,
  isTauri: false,
  backendConnected: false,
  gpuAdapterName: 'Detecting...',
};

export const App: React.FC = () => {
  const [capabilities, setCapabilities] = useState<BrowserCapabilities>(DEFAULT_CAPS);
  const [imageName, setImageName] = useState<string>('calibration_sample.png');
  const [originalImage, setOriginalImage] = useState<ImageData | null>(null);
  const [enhancedImage, setEnhancedImage] = useState<ImageData | null>(null);
  const [analysis, setAnalysis] = useState<AnalysisReport | null>(null);
  const [fidelity, setFidelity] = useState<FidelityMetrics | null>(null);
  const [params, setParams] = useState<EnhanceParams>(() => defaultParams('natural'));
  const [comparisonMode, setComparisonMode] = useState<ComparisonMode>('split');
  const [isProcessing, setIsProcessing] = useState(false);
  const [progress, setProgress] = useState(0);
  const [progressStage, setProgressStage] = useState('idle');
  const [activeBackend, setActiveBackend] = useState('');
  const [showExport, setShowExport] = useState(false);

  const workerRef = useRef<Worker | null>(null);
  const jobIdRef = useRef(0);
  const debounceRef = useRef<number | null>(null);

  useEffect(() => {
    detectBrowserCapabilities('http://127.0.0.1:8787').then(setCapabilities);
  }, []);

  // Create Web Worker once
  useEffect(() => {
    if (typeof Worker === 'undefined') return;
    const worker = new Worker(new URL('./workers/enhancer.worker.ts', import.meta.url), {
      type: 'module',
    });
    workerRef.current = worker;

    worker.onmessage = (ev: MessageEvent) => {
      const msg = ev.data;
      if (msg.jobId !== jobIdRef.current) return;
      if (msg.type === 'progress') {
        setProgress(msg.progress);
        setProgressStage(msg.stage);
      } else if (msg.type === 'done') {
        const out = new ImageData(new Uint8ClampedArray(msg.rgba), msg.width, msg.height);
        setEnhancedImage(out);
        setActiveBackend(msg.backend);
        setIsProcessing(false);
        setProgress(1);
        setProgressStage('complete');
      }
    };

    return () => {
      worker.terminate();
      workerRef.current = null;
    };
  }, []);

  // Compute live fidelity whenever original or enhanced changes (when same dimensions)
  useEffect(() => {
    if (!originalImage || !enhancedImage) {
      setFidelity(null);
      return;
    }
    if (originalImage.width === enhancedImage.width && originalImage.height === enhancedImage.height) {
      setFidelity(
        computeQuickFidelity(originalImage.data, enhancedImage.data, originalImage.width, originalImage.height)
      );
    } else {
      setFidelity(null);
    }
  }, [originalImage, enhancedImage]);

  const runEnhancement = useCallback(
    async (src: ImageData, nextParams: EnhanceParams) => {
      const currentJob = ++jobIdRef.current;
      setIsProcessing(true);
      setProgress(0.05);
      setProgressStage('preparing');

      // Fast local WebGPU pass for pure tone/color adjustments
      const gpuOut = await tryRunWebGpuTonePass(src.data, src.width, src.height, nextParams);
      if (currentJob !== jobIdRef.current) return;
      if (gpuOut) {
        setEnhancedImage(new ImageData(new Uint8ClampedArray(gpuOut), src.width, src.height));
        setActiveBackend('WebGPU Compute');
        setIsProcessing(false);
        setProgress(1);
        setProgressStage('complete');
        return;
      }

      if (workerRef.current) {
        const copy = new Uint8ClampedArray(src.data);
        workerRef.current.postMessage(
          {
            jobId: currentJob,
            rgba: copy.buffer,
            width: src.width,
            height: src.height,
            params: nextParams,
          },
          [copy.buffer]
        );
      } else {
        setEnhancedImage(src);
        setIsProcessing(false);
      }
    },
    []
  );

  // Debounced non-destructive re-render when params or source image change
  useEffect(() => {
    if (!originalImage) return;
    if (debounceRef.current) window.clearTimeout(debounceRef.current);
    debounceRef.current = window.setTimeout(() => {
      void runEnhancement(originalImage, params);
    }, 60);
    return () => {
      if (debounceRef.current) window.clearTimeout(debounceRef.current);
    };
  }, [originalImage, params, runEnhancement]);

  const loadImageData = useCallback((imgData: ImageData, name: string) => {
    setImageName(name);
    setOriginalImage(imgData);
    setEnhancedImage(imgData);
    const rep = analyzeImageRgba8(imgData.data, imgData.width, imgData.height);
    setAnalysis(rep);
    setParams(recommendFromAnalysis(rep, 'natural'));
  }, []);

  const handleFileSelected = useCallback(
    async (file: File) => {
      const bitmap = await createImageBitmap(file);
      const canvas = document.createElement('canvas');
      canvas.width = bitmap.width;
      canvas.height = bitmap.height;
      const ctx = canvas.getContext('2d');
      if (!ctx) return;
      ctx.drawImage(bitmap, 0, 0);
      const data = ctx.getImageData(0, 0, bitmap.width, bitmap.height);
      bitmap.close();
      loadImageData(data, file.name);
    },
    [loadImageData]
  );

  const handleLoadSample = useCallback(() => {
    loadImageData(generateSamplePhoto(800, 520), 'calibration_sample.png');
  }, [loadImageData]);

  const handleProfileSelect = useCallback(
    (profile: Profile) => {
      if (analysis) {
        setParams(recommendFromAnalysis(analysis, profile));
      } else {
        setParams(defaultParams(profile));
      }
    },
    [analysis]
  );

  const handleAutoAnalyze = useCallback(() => {
    if (!originalImage) return;
    const rep = analyzeImageRgba8(originalImage.data, originalImage.width, originalImage.height);
    setAnalysis(rep);
    setParams(recommendFromAnalysis(rep, params.profile === 'advanced' ? 'balanced' : params.profile));
  }, [originalImage, params.profile]);

  const handleReset = useCallback(() => {
    setParams(defaultParams('natural'));
  }, []);

  const handleCancel = useCallback(() => {
    jobIdRef.current++;
    setIsProcessing(false);
    setProgressStage('cancelled');
  }, []);

  return (
    <div className="studio-shell">
      <header className="studio-header">
        <div className="brand-group">
          <div className="brand-mark">
            <Aperture size={16} />
          </div>
          <div>
            <div className="brand-title">Natural Image Enhancer</div>
            <div className="brand-subtitle">Fidelity-First Photography &amp; Restoration Studio</div>
          </div>
        </div>

        <div className="header-actions">
          <span
            className={`privacy-pill ${capabilities.backendConnected ? 'server' : ''}`}
            title={
              capabilities.backendConnected
                ? 'Optional local Rust API detected on 127.0.0.1:8787'
                : 'Images stay in browser memory via WebGPU/WASM'
            }
          >
            <ShieldCheck size={13} />
            {capabilities.isTauri
              ? 'Native Local Engine'
              : capabilities.backendConnected
                ? 'Local + Rust API Ready'
                : '100% Local Processing (No Upload)'}
          </span>
          <button
            className="btn btn-primary btn-sm"
            disabled={!enhancedImage}
            onClick={() => setShowExport(true)}
          >
            <Download size={13} /> Export
          </button>
        </div>
      </header>

      <main className="studio-body">
        <div className="workspace-column">
          <ComparisonViewport
            originalImage={originalImage}
            enhancedImage={enhancedImage}
            comparisonMode={comparisonMode}
            onComparisonModeChange={setComparisonMode}
            onFileSelected={handleFileSelected}
            onLoadSample={handleLoadSample}
            isProcessing={isProcessing}
            progress={progress}
            progressStage={progressStage}
            onCancelProcessing={handleCancel}
          />
          <TelemetryPanel
            analysis={analysis}
            fidelity={fidelity}
            capabilities={capabilities}
            activeBackend={activeBackend}
          />
        </div>

        <EnhancementSidebar
          params={params}
          onChange={setParams}
          onProfileSelect={handleProfileSelect}
          onAutoAnalyze={handleAutoAnalyze}
          onReset={handleReset}
          hasImage={originalImage !== null}
        />
      </main>

      {showExport && enhancedImage && (
        <ExportModal
          imageName={imageName}
          enhancedImage={enhancedImage}
          onClose={() => setShowExport(false)}
        />
      )}
    </div>
  );
};

export default App;
