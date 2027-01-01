import React, { useState } from 'react';
import { Download, X } from 'lucide-react';

interface ExportModalProps {
  imageName: string;
  enhancedImage: ImageData;
  onClose: () => void;
}

type ExportFmt = 'png' | 'jpeg' | 'webp';

export const ExportModal: React.FC<ExportModalProps> = ({ imageName, enhancedImage, onClose }) => {
  const [format, setFormat] = useState<ExportFmt>('png');
  const [quality, setQuality] = useState(92);
  const [preserveMetadata, setPreserveMetadata] = useState(true);
  const [exporting, setExporting] = useState(false);

  const handleDownload = () => {
    setExporting(true);
    const canvas = document.createElement('canvas');
    canvas.width = enhancedImage.width;
    canvas.height = enhancedImage.height;
    const ctx = canvas.getContext('2d');
    if (!ctx) {
      setExporting(false);
      return;
    }
    ctx.putImageData(enhancedImage, 0, 0);

    const mime = format === 'jpeg' ? 'image/jpeg' : format === 'webp' ? 'image/webp' : 'image/png';
    const ext = format === 'jpeg' ? 'jpg' : format;
    const stem = imageName.replace(/\.[^.]+$/, '') || 'photo';

    canvas.toBlob(
      (blob) => {
        if (blob) {
          const url = URL.createObjectURL(blob);
          const a = document.createElement('a');
          a.href = url;
          a.download = `${stem}_enhanced.${ext}`;
          a.click();
          URL.revokeObjectURL(url);
        }
        setExporting(false);
        onClose();
      },
      mime,
      format === 'png' ? undefined : quality / 100
    );
  };

  return (
    <div className="modal-backdrop" onClick={onClose}>
      <div className="modal-card" onClick={(e) => e.stopPropagation()}>
        <div className="modal-header">
          <h3>Export Enhanced Image</h3>
          <button className="btn btn-sm btn-ghost" onClick={onClose}>
            <X size={15} />
          </button>
        </div>

        <div className="slider-row">
          <span className="slider-label-row">Output Format</span>
          <select
            className="studio-select"
            value={format}
            onChange={(e) => setFormat(e.target.value as ExportFmt)}
          >
            <option value="png">PNG (Lossless, Preserves Alpha)</option>
            <option value="jpeg">JPEG (Compact Photo)</option>
            <option value="webp">WebP (Modern Web)</option>
          </select>
        </div>

        {format !== 'png' && (
          <div className="slider-row">
            <div className="slider-label-row">
              <span>Quality</span>
              <span className="slider-val">{quality}%</span>
            </div>
            <input
              type="range"
              className="studio-slider"
              min={50}
              max={100}
              step={1}
              value={quality}
              onChange={(e) => setQuality(parseInt(e.target.value, 10))}
            />
          </div>
        )}

        <label className="toggle-row">
          <span>Preserve EXIF &amp; ICC (Native Desktop / API)</span>
          <input
            type="checkbox"
            checked={preserveMetadata}
            onChange={(e) => setPreserveMetadata(e.target.checked)}
          />
        </label>

        <div className="warning-box" style={{ background: 'rgba(52,211,153,0.08)', borderColor: 'rgba(52,211,153,0.28)', color: 'var(--accent-emerald)' }}>
          Non-destructive export: original source file is never overwritten. Saved as{' '}
          <span className="mono">{imageName.replace(/\.[^.]+$/, '') || 'photo'}_enhanced.{format === 'jpeg' ? 'jpg' : format}</span>{' '}
          ({enhancedImage.width}×{enhancedImage.height}).
        </div>

        <div className="modal-footer">
          <button className="btn" onClick={onClose}>
            Cancel
          </button>
          <button className="btn btn-primary" onClick={handleDownload} disabled={exporting}>
            <Download size={14} /> {exporting ? 'Exporting...' : 'Download Copy'}
          </button>
        </div>
      </div>
    </div>
  );
};
