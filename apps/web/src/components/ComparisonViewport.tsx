import React, { useEffect, useRef, useState } from 'react';
import {
  Columns2,
  Eye,
  ImagePlus,
  MoveHorizontal,
  Sparkles,
  Square,
  Upload,
  X,
} from 'lucide-react';
import { ComparisonMode } from '../types/enhancer';

interface ComparisonViewportProps {
  originalImage: ImageData | null;
  enhancedImage: ImageData | null;
  comparisonMode: ComparisonMode;
  onComparisonModeChange: (mode: ComparisonMode) => void;
  onFileSelected: (file: File) => void;
  onLoadSample: () => void;
  isProcessing: boolean;
  progress: number;
  progressStage: string;
  onCancelProcessing: () => void;
}

export const ComparisonViewport: React.FC<ComparisonViewportProps> = ({
  originalImage,
  enhancedImage,
  comparisonMode,
  onComparisonModeChange,
  onFileSelected,
  onLoadSample,
  isProcessing,
  progress,
  progressStage,
  onCancelProcessing,
}) => {
  const stageRef = useRef<HTMLDivElement>(null);
  const fileInputRef = useRef<HTMLInputElement>(null);
  const origCanvasRef = useRef<HTMLCanvasElement>(null);
  const enhCanvasRef = useRef<HTMLCanvasElement>(null);
  const sbsOrigRef = useRef<HTMLCanvasElement>(null);
  const sbsEnhRef = useRef<HTMLCanvasElement>(null);

  const [dragOver, setDragOver] = useState(false);
  const [splitPos, setSplitPos] = useState(50);
  const [draggingSplit, setDraggingSplit] = useState(false);
  const [zoom, setZoom] = useState<number>(1);
  const [pan, setPan] = useState({ x: 0, y: 0 });
  const [panning, setPanning] = useState(false);
  const panStartRef = useRef({ x: 0, y: 0, px: 0, py: 0 });
  const [holdingOriginal, setHoldingOriginal] = useState(false);

  // Paint ImageData onto canvases whenever source or enhanced updates
  useEffect(() => {
    const paint = (canvas: HTMLCanvasElement | null, data: ImageData | null) => {
      if (!canvas || !data) return;
      if (canvas.width !== data.width || canvas.height !== data.height) {
        canvas.width = data.width;
        canvas.height = data.height;
      }
      const ctx = canvas.getContext('2d');
      ctx?.putImageData(data, 0, 0);
    };
    paint(origCanvasRef.current, originalImage);
    paint(enhCanvasRef.current, enhancedImage ?? originalImage);
    paint(sbsOrigRef.current, originalImage);
    paint(sbsEnhRef.current, enhancedImage ?? originalImage);
  }, [originalImage, enhancedImage, comparisonMode]);

  // Fit-to-screen calculation
  const fitToScreen = () => {
    const stage = stageRef.current;
    const img = enhancedImage ?? originalImage;
    if (!stage || !img) {
      setZoom(1);
      setPan({ x: 0, y: 0 });
      return;
    }
    const rect = stage.getBoundingClientRect();
    const scaleX = (rect.width - 48) / img.width;
    const scaleY = (rect.height - 48) / img.height;
    const factor = comparisonMode === 'side_by_side' ? 0.5 : 1;
    setZoom(Math.max(0.1, Math.min(4, Math.min(scaleX * factor, scaleY))));
    setPan({ x: 0, y: 0 });
  };

  useEffect(() => {
    if (originalImage) {
      fitToScreen();
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [originalImage?.width, originalImage?.height, comparisonMode]);

  // Spacebar toggles original quickly
  useEffect(() => {
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.code === 'Space' && !(e.target instanceof HTMLInputElement || e.target instanceof HTMLSelectElement)) {
        e.preventDefault();
        setHoldingOriginal(true);
      }
    };
    const onKeyUp = (e: KeyboardEvent) => {
      if (e.code === 'Space') setHoldingOriginal(false);
    };
    window.addEventListener('keydown', onKeyDown);
    window.addEventListener('keyup', onKeyUp);
    return () => {
      window.removeEventListener('keydown', onKeyDown);
      window.removeEventListener('keyup', onKeyUp);
    };
  }, []);

  const handleDrop = (e: React.DragEvent) => {
    e.preventDefault();
    setDragOver(false);
    const file = e.dataTransfer.files?.[0];
    if (file && file.type.startsWith('image/')) {
      onFileSelected(file);
    }
  };

  const handleWheel = (e: React.WheelEvent) => {
    if (!originalImage) return;
    e.preventDefault();
    const delta = e.deltaY < 0 ? 1.12 : 0.89;
    setZoom((z) => Math.max(0.1, Math.min(8, z * delta)));
  };

  const handlePointerMove = (e: React.PointerEvent) => {
    if (draggingSplit) {
      const container = (e.currentTarget as HTMLElement).querySelector('.split-container');
      if (container) {
        const rect = container.getBoundingClientRect();
        const pct = ((e.clientX - rect.left) / rect.width) * 100;
        setSplitPos(Math.max(0, Math.min(100, pct)));
      }
      return;
    }
    if (panning) {
      setPan({
        x: panStartRef.current.px + (e.clientX - panStartRef.current.x),
        y: panStartRef.current.py + (e.clientY - panStartRef.current.y),
      });
    }
  };

  const handlePointerUp = () => {
    setDraggingSplit(false);
    setPanning(false);
  };

  const activeW = enhancedImage?.width ?? originalImage?.width ?? 0;
  const activeH = enhancedImage?.height ?? originalImage?.height ?? 0;
  const showingOriginal = holdingOriginal || comparisonMode === 'toggle_original';

  return (
    <div className="workspace-column">
      <div className="viewport-toolbar">
        <div className="toolbar-group">
          <input
            ref={fileInputRef}
            type="file"
            accept="image/*"
            style={{ display: 'none' }}
            onChange={(e) => {
              const f = e.target.files?.[0];
              if (f) onFileSelected(f);
              e.target.value = '';
            }}
          />
          <button className="btn btn-sm" onClick={() => fileInputRef.current?.click()}>
            <Upload size={13} /> Open Image
          </button>
          <button className="btn btn-sm btn-emerald" onClick={onLoadSample}>
            <Sparkles size={13} /> Load Sample Photo
          </button>
        </div>

        <div className="segmented" role="group" aria-label="Comparison Mode">
          <button
            className={`seg-btn ${comparisonMode === 'split' ? 'active' : ''}`}
            onClick={() => onComparisonModeChange('split')}
            title="Before/After Split Slider"
          >
            <MoveHorizontal size={13} /> Split
          </button>
          <button
            className={`seg-btn ${comparisonMode === 'side_by_side' ? 'active' : ''}`}
            onClick={() => onComparisonModeChange('side_by_side')}
            title="Side-by-Side Synced"
          >
            <Columns2 size={13} /> Side-by-Side
          </button>
          <button
            className={`seg-btn ${comparisonMode === 'toggle_original' ? 'active' : ''}`}
            onClick={() => onComparisonModeChange('toggle_original')}
            title="View Original (or hold Space)"
          >
            <Eye size={13} /> Original
          </button>
          <button
            className={`seg-btn ${comparisonMode === 'enhanced_only' ? 'active' : ''}`}
            onClick={() => onComparisonModeChange('enhanced_only')}
            title="View Enhanced Only"
          >
            <Square size={12} /> Enhanced
          </button>
        </div>

        <div className="toolbar-group">
          <button className="btn btn-sm btn-ghost" onClick={fitToScreen} disabled={!originalImage}>
            Fit
          </button>
          <button className="btn btn-sm btn-ghost mono" onClick={() => setZoom(0.5)} disabled={!originalImage}>
            50%
          </button>
          <button
            className={`btn btn-sm btn-ghost mono ${Math.abs(zoom - 1) < 0.02 ? 'btn-active' : ''}`}
            onClick={() => { setZoom(1); setPan({ x: 0, y: 0 }); }}
            disabled={!originalImage}
          >
            100%
          </button>
          <button className="btn btn-sm btn-ghost mono" onClick={() => setZoom(2)} disabled={!originalImage}>
            200%
          </button>
          <button className="btn btn-sm btn-ghost mono" onClick={() => setZoom(4)} disabled={!originalImage}>
            400%
          </button>
          <span className="mono" style={{ fontSize: 11, color: 'var(--text-muted)', minWidth: 42, textAlign: 'right' }}>
            {Math.round(zoom * 100)}%
          </span>
        </div>
      </div>

      <div
        ref={stageRef}
        className={`viewport-stage ${dragOver ? 'drag-over' : ''}`}
        onDragOver={(e) => { e.preventDefault(); setDragOver(true); }}
        onDragLeave={() => setDragOver(false)}
        onDrop={handleDrop}
        onWheel={handleWheel}
        onPointerMove={handlePointerMove}
        onPointerUp={handlePointerUp}
        onPointerLeave={handlePointerUp}
      >
        {!originalImage ? (
          <div className="empty-state">
            <div className="empty-icon">
              <ImagePlus size={22} />
            </div>
            <h2>Non-Destructive Photo Workspace</h2>
            <p>
              Drag and drop a photograph here, browse locally, or load the built-in calibration sample.
              All browser processing runs locally via WebGPU &amp; WebAssembly — nothing is uploaded.
            </p>
            <div className="empty-actions">
              <button className="btn btn-primary" onClick={() => fileInputRef.current?.click()}>
                <Upload size={14} /> Browse Image
              </button>
              <button className="btn btn-emerald" onClick={onLoadSample}>
                <Sparkles size={14} /> Load Sample Photo
              </button>
            </div>
          </div>
        ) : comparisonMode === 'side_by_side' ? (
          <div
            className="side-by-side-grid"
            onPointerDown={(e) => {
              setPanning(true);
              panStartRef.current = { x: e.clientX, y: e.clientY, px: pan.x, py: pan.y };
            }}
          >
            <div className="sbs-pane">
              <span className="corner-badge left">Original</span>
              <div
                className={`split-container ${zoom >= 2 ? 'pixelated' : ''}`}
                style={{
                  transform: `translate(${pan.x}px, ${pan.y}px) scale(${zoom})`,
                }}
              >
                <canvas ref={sbsOrigRef} style={{ width: activeW, height: activeH }} />
              </div>
            </div>
            <div className="sbs-pane">
              <span className="corner-badge right">Enhanced</span>
              <div
                className={`split-container ${zoom >= 2 ? 'pixelated' : ''}`}
                style={{
                  transform: `translate(${pan.x}px, ${pan.y}px) scale(${zoom})`,
                }}
              >
                <canvas ref={sbsEnhRef} style={{ width: activeW, height: activeH }} />
              </div>
            </div>
          </div>
        ) : (
          <div
            className={`canvas-frame ${panning ? 'panning' : ''}`}
            onPointerDown={(e) => {
              if ((e.target as HTMLElement).closest('.split-divider')) return;
              setPanning(true);
              panStartRef.current = { x: e.clientX, y: e.clientY, px: pan.x, py: pan.y };
            }}
          >
            <div
              className={`split-container ${zoom >= 2 ? 'pixelated' : ''}`}
              style={{
                width: activeW,
                height: activeH,
                transform: `translate(${pan.x}px, ${pan.y}px) scale(${zoom})`,
              }}
            >
              <canvas ref={enhCanvasRef} style={{ width: activeW, height: activeH }} />
              <canvas
                ref={origCanvasRef}
                className="split-original-layer"
                style={{
                  width: activeW,
                  height: activeH,
                  clipPath:
                    comparisonMode === 'split' && !showingOriginal
                      ? `inset(0 ${100 - splitPos}% 0 0)`
                      : showingOriginal
                        ? 'inset(0 0 0 0)'
                        : 'inset(0 100% 0 0)',
                }}
              />
              {comparisonMode === 'split' && !showingOriginal && (
                <div
                  className="split-divider"
                  style={{ left: `${splitPos}%` }}
                  onPointerDown={(e) => {
                    e.stopPropagation();
                    setDraggingSplit(true);
                  }}
                >
                  <div className="split-handle">
                    <MoveHorizontal size={14} />
                  </div>
                </div>
              )}
            </div>

            {comparisonMode === 'split' && !showingOriginal && (
              <>
                <span className="corner-badge left">Original</span>
                <span className="corner-badge right">Enhanced</span>
              </>
            )}
            {showingOriginal && <span className="corner-badge left">Original (Source)</span>}
            {comparisonMode === 'enhanced_only' && !holdingOriginal && (
              <span className="corner-badge right">Enhanced</span>
            )}
          </div>
        )}

        {isProcessing && (
          <div className="progress-overlay" role="status">
            <span className="progress-label">{progressStage.replace(/_/g, ' ')}</span>
            <div className="progress-track">
              <div className="progress-fill" style={{ width: `${Math.round(progress * 100)}%` }} />
            </div>
            <span className="progress-label">{Math.round(progress * 100)}%</span>
            <button className="btn btn-sm btn-ghost" onClick={onCancelProcessing} title="Cancel">
              <X size={13} />
            </button>
          </div>
        )}
      </div>
    </div>
  );
};
