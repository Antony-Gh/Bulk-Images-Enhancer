import React, { useState } from 'react';
import { ChevronDown, ChevronRight, RotateCcw, ScanSearch, AlertTriangle } from 'lucide-react';
import { EnhanceParams, Profile, UpscaleMethod } from '../types/enhancer';

interface EnhancementSidebarProps {
  params: EnhanceParams;
  onChange: (next: EnhanceParams) => void;
  onProfileSelect: (profile: Profile) => void;
  onAutoAnalyze: () => void;
  onReset: () => void;
  hasImage: boolean;
}

interface SliderRowProps {
  label: string;
  value: number;
  min: number;
  max: number;
  step: number;
  suffix?: string;
  precision?: number;
  onChange: (val: number) => void;
}

const SliderRow: React.FC<SliderRowProps> = ({
  label,
  value,
  min,
  max,
  step,
  suffix = '',
  precision = 2,
  onChange,
}) => (
  <div className="slider-row">
    <div className="slider-label-row">
      <span>{label}</span>
      <span className="slider-val">
        {value > 0 && min < 0 ? '+' : ''}
        {value.toFixed(precision)}
        {suffix}
      </span>
    </div>
    <input
      type="range"
      className="studio-slider"
      min={min}
      max={max}
      step={step}
      value={value}
      onChange={(e) => onChange(parseFloat(e.target.value))}
    />
  </div>
);

export const EnhancementSidebar: React.FC<EnhancementSidebarProps> = ({
  params,
  onChange,
  onProfileSelect,
  onAutoAnalyze,
  onReset,
  hasImage,
}) => {
  const [open, setOpen] = useState({
    denoise: true,
    lighting: true,
    color: true,
    detail: true,
    upscale: false,
  });

  const update = <K extends keyof EnhanceParams>(key: K, value: EnhanceParams[K]) => {
    onChange({
      ...params,
      profile: 'advanced',
      [key]: value,
    });
  };

  const toggleSection = (key: keyof typeof open) => {
    setOpen((prev) => ({ ...prev, [key]: !prev[key] }));
  };

  return (
    <aside className="enhancement-sidebar">
      <div className="sidebar-top">
        <div className="profile-grid" role="group" aria-label="Enhancement Profiles">
          {(['natural', 'balanced', 'advanced'] as Profile[]).map((p) => (
            <button
              key={p}
              className={`profile-btn ${params.profile === p ? 'active' : ''}`}
              onClick={() => onProfileSelect(p)}
            >
              {p.charAt(0).toUpperCase() + p.slice(1)}
            </button>
          ))}
        </div>
        <div className="sidebar-quick-actions">
          <button className="btn btn-sm" onClick={onAutoAnalyze} disabled={!hasImage}>
            <ScanSearch size={13} /> Auto-Analyze
          </button>
          <button className="btn btn-sm" onClick={onReset} disabled={!hasImage}>
            <RotateCcw size={13} /> Reset
          </button>
        </div>
      </div>

      <div className="sidebar-scroll">
        {/* Noise Reduction */}
        <div className="control-section">
          <button className="section-toggle" onClick={() => toggleSection('denoise')}>
            <span>Noise Reduction</span>
            {open.denoise ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
          </button>
          {open.denoise && (
            <div className="section-body">
              <SliderRow
                label="Luminance Denoise"
                value={params.luma_denoise}
                min={0}
                max={1}
                step={0.01}
                onChange={(v) => update('luma_denoise', v)}
              />
              <SliderRow
                label="Chrominance Denoise"
                value={params.chroma_denoise}
                min={0}
                max={1}
                step={0.01}
                onChange={(v) => update('chroma_denoise', v)}
              />
              <SliderRow
                label="Texture Preservation"
                value={params.texture_preservation}
                min={0}
                max={1}
                step={0.01}
                onChange={(v) => update('texture_preservation', v)}
              />
              <label className="toggle-row">
                <span>Non-Local Means (NLM)</span>
                <input
                  type="checkbox"
                  checked={params.use_nlm_denoising}
                  onChange={(e) => update('use_nlm_denoising', e.target.checked)}
                />
              </label>
            </div>
          )}
        </div>

        {/* Lighting & Exposure */}
        <div className="control-section">
          <button className="section-toggle" onClick={() => toggleSection('lighting')}>
            <span>Lighting &amp; Exposure</span>
            {open.lighting ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
          </button>
          {open.lighting && (
            <div className="section-body">
              <SliderRow
                label="Exposure"
                value={params.exposure_ev}
                min={-2}
                max={2}
                step={0.05}
                suffix=" EV"
                onChange={(v) => update('exposure_ev', v)}
              />
              <SliderRow
                label="Shadow Recovery"
                value={params.shadow_recovery}
                min={0}
                max={1}
                step={0.02}
                onChange={(v) => update('shadow_recovery', v)}
              />
              <SliderRow
                label="Highlight Recovery"
                value={params.highlight_recovery}
                min={0}
                max={1}
                step={0.02}
                onChange={(v) => update('highlight_recovery', v)}
              />
              <SliderRow
                label="Local Tone Mapping"
                value={params.local_tone_mapping}
                min={0}
                max={1}
                step={0.02}
                onChange={(v) => update('local_tone_mapping', v)}
              />
            </div>
          )}
        </div>

        {/* Color */}
        <div className="control-section">
          <button className="section-toggle" onClick={() => toggleSection('color')}>
            <span>Color</span>
            {open.color ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
          </button>
          {open.color && (
            <div className="section-body">
              <SliderRow
                label="Temperature"
                value={params.temperature_shift}
                min={-1}
                max={1}
                step={0.02}
                onChange={(v) => update('temperature_shift', v)}
              />
              <SliderRow
                label="Tint"
                value={params.tint_shift}
                min={-1}
                max={1}
                step={0.02}
                onChange={(v) => update('tint_shift', v)}
              />
              <SliderRow
                label="Vibrance (Skin-Safe)"
                value={params.vibrance}
                min={-0.5}
                max={0.5}
                step={0.01}
                onChange={(v) => update('vibrance', v)}
              />
              <SliderRow
                label="Saturation"
                value={params.saturation}
                min={-0.5}
                max={0.5}
                step={0.01}
                onChange={(v) => update('saturation', v)}
              />
              <SliderRow
                label="Color Cast Removal"
                value={params.color_cast_removal}
                min={0}
                max={1}
                step={0.02}
                onChange={(v) => update('color_cast_removal', v)}
              />
              <SliderRow
                label="Gamma"
                value={params.gamma}
                min={0.5}
                max={2.0}
                step={0.02}
                onChange={(v) => update('gamma', v)}
              />
            </div>
          )}
        </div>

        {/* Detail & Contrast */}
        <div className="control-section">
          <button className="section-toggle" onClick={() => toggleSection('detail')}>
            <span>Detail &amp; Contrast</span>
            {open.detail ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
          </button>
          {open.detail && (
            <div className="section-body">
              <SliderRow
                label="Global Contrast"
                value={params.global_contrast}
                min={-0.5}
                max={0.5}
                step={0.01}
                onChange={(v) => update('global_contrast', v)}
              />
              <SliderRow
                label="Local Contrast"
                value={params.local_contrast}
                min={0}
                max={0.5}
                step={0.01}
                onChange={(v) => update('local_contrast', v)}
              />
              <SliderRow
                label="Sharpening (Default 0)"
                value={params.sharpening}
                min={0}
                max={1}
                step={0.01}
                onChange={(v) => update('sharpening', v)}
              />
              <SliderRow
                label="Halo Suppression"
                value={params.halo_suppression}
                min={0}
                max={1}
                step={0.01}
                onChange={(v) => update('halo_suppression', v)}
              />
              <SliderRow
                label="Deblur Strength"
                value={params.deblur_strength}
                min={0}
                max={1}
                step={0.02}
                onChange={(v) => update('deblur_strength', v)}
              />
            </div>
          )}
        </div>

        {/* Restoration & Upscaling */}
        <div className="control-section">
          <button className="section-toggle" onClick={() => toggleSection('upscale')}>
            <span>Restoration &amp; Upscaling</span>
            {open.upscale ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
          </button>
          {open.upscale && (
            <div className="section-body">
              <div className="slider-row">
                <span className="slider-label-row">Scale Factor</span>
                <div className="profile-grid">
                  {([1, 2, 4] as const).map((f) => (
                    <button
                      key={f}
                      className={`profile-btn ${params.upscale_factor === f ? 'active' : ''}`}
                      onClick={() =>
                        onChange({
                          ...params,
                          profile: 'advanced',
                          upscale_factor: f,
                          upscale_method: f === 1 ? 'none' : params.upscale_method === 'none' ? 'lanczos3' : params.upscale_method,
                        })
                      }
                    >
                      {f}x
                    </button>
                  ))}
                </div>
              </div>

              <div className="slider-row">
                <span className="slider-label-row">Method</span>
                <select
                  className="studio-select"
                  value={params.upscale_method}
                  onChange={(e) => {
                    const m = e.target.value as UpscaleMethod;
                    update('upscale_method', m);
                  }}
                >
                  <option value="none">Disabled (1:1 Original Size)</option>
                  <option value="lanczos3">Lanczos-3 (Faithful Local)</option>
                  <option value="edge_directed">Edge-Directed (Faithful)</option>
                  <option value="onnx_faithful">ONNX SwinIR/HAT (Faithful)</option>
                  <option value="onnx_generative" disabled={!params.allow_generative_upscale}>
                    ONNX Real-ESRGAN (Generative Opt-in)
                  </option>
                </select>
              </div>

              <label className="toggle-row">
                <span>Allow Generative Upscaling</span>
                <input
                  type="checkbox"
                  checked={params.allow_generative_upscale}
                  onChange={(e) => {
                    const allowed = e.target.checked;
                    onChange({
                      ...params,
                      profile: 'advanced',
                      allow_generative_upscale: allowed,
                      upscale_method: !allowed && params.upscale_method === 'onnx_generative' ? 'lanczos3' : params.upscale_method,
                    });
                  }}
                />
              </label>

              {params.allow_generative_upscale && (
                <div className="warning-box">
                  <AlertTriangle size={12} style={{ verticalAlign: 'middle', marginRight: 5 }} />
                  Generative models may invent fine textures or facial details not present in the source image.
                </div>
              )}
            </div>
          )}
        </div>
      </div>
    </aside>
  );
};
