import React from 'react';
import { AnalysisReport, BrowserCapabilities, FidelityMetrics } from '../types/enhancer';

interface TelemetryPanelProps {
  analysis: AnalysisReport | null;
  fidelity: FidelityMetrics | null;
  capabilities: BrowserCapabilities;
  activeBackend: string;
}

export const TelemetryPanel: React.FC<TelemetryPanelProps> = ({
  analysis,
  fidelity,
  capabilities,
  activeBackend,
}) => {
  const bins = analysis?.histogram_luma ?? new Array<number>(64).fill(0);
  const w = 192;
  const h = 40;
  const barW = w / bins.length;

  return (
    <footer className="telemetry-panel">
      <div className="histogram-box">
        <div className="histogram-header">
          <span>Luminance Histogram</span>
          <span className="mono">{analysis ? `${analysis.width}x${analysis.height}` : '—'}</span>
        </div>
        <svg className="histogram-svg" viewBox={`0 0 ${w} ${h}`} preserveAspectRatio="none">
          {bins.map((val, idx) => {
            const bh = Math.max(0, Math.min(h, val * (h - 2)));
            return (
              <rect
                key={idx}
                x={idx * barW}
                y={h - bh}
                width={Math.max(1, barW - 0.5)}
                height={bh}
                fill={idx < 4 ? '#38bdf8' : idx > 59 ? '#fbbf24' : '#9ca3af'}
                opacity={0.85}
              />
            );
          })}
        </svg>
      </div>

      <div className="telemetry-metrics">
        <div className="metric-cell">
          <span className="metric-label">Noise σ</span>
          <span className={`metric-value ${analysis && analysis.luma_noise_sigma > 0.025 ? 'warn' : ''}`}>
            {analysis ? analysis.luma_noise_sigma.toFixed(4) : '—'}
          </span>
        </div>
        <div className="metric-cell">
          <span className="metric-label">EV Offset</span>
          <span className="metric-value">
            {analysis ? `${analysis.estimated_ev_offset >= 0 ? '+' : ''}${analysis.estimated_ev_offset.toFixed(2)}` : '—'}
          </span>
        </div>
        <div className="metric-cell">
          <span className="metric-label">Clip S / H</span>
          <span className="metric-value">
            {analysis
              ? `${(analysis.shadow_clipping_ratio * 100).toFixed(1)}% / ${(analysis.highlight_clipping_ratio * 100).toFixed(1)}%`
              : '—'}
          </span>
        </div>
        <div className="metric-cell">
          <span className="metric-label">PSNR</span>
          <span className="metric-value good">{fidelity ? `${fidelity.psnr_db.toFixed(1)} dB` : '—'}</span>
        </div>
        <div className="metric-cell">
          <span className="metric-label">SSIM</span>
          <span className={`metric-value ${fidelity && fidelity.ssim >= 0.95 ? 'good' : ''}`}>
            {fidelity ? fidelity.ssim.toFixed(4) : '—'}
          </span>
        </div>
        <div className="metric-cell">
          <span className="metric-label">Edge Pres.</span>
          <span className="metric-value">{fidelity ? fidelity.edge_preservation.toFixed(3) : '—'}</span>
        </div>
        <div className="advisory-line">
          {analysis ? analysis.advisory : 'Load an image to run local non-destructive analysis.'}
        </div>
      </div>

      <div className="caps-badges">
        <span className={`cap-chip ${capabilities.hasWebGpu ? 'active' : ''}`}>
          {capabilities.hasWebGpu ? 'WebGPU Ready' : 'WebGPU N/A'}
        </span>
        <span className={`cap-chip ${capabilities.hasWasm ? 'active' : ''}`}>
          {activeBackend || (capabilities.hasWasm ? 'WASM Ready' : 'CPU Fallback')}
        </span>
      </div>
    </footer>
  );
};
