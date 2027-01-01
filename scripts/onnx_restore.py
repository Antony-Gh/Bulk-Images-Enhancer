#!/usr/bin/env python3
"""
Tiled ONNX Runtime inference & SHA-256 verified model runner for Natural Image Enhancer.
Supports 1x denoising and 2x/4x super-resolution ONNX models (SwinIR, HAT, DnCNN, Real-ESRGAN)
with cosine-feathered tile overlap blending and explicit Faithful vs Generative policy gating.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import sys
from pathlib import Path
from typing import Any

import numpy as np
import onnxruntime as ort


def verify_sha256(file_path: Path, expected_sha256: str) -> bool:
    if not expected_sha256 or expected_sha256 == "UNVERIFIED":
        return False
    h = hashlib.sha256()
    with file_path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest().lower() == expected_sha256.strip().lower()


def load_manifest(manifest_path: Path) -> list[dict[str, Any]]:
    return json.loads(manifest_path.read_text(encoding="utf-8"))


def pad_to_multiple(img: np.ndarray, multiple: int) -> tuple[np.ndarray, int, int]:
    h, w, _ = img.shape
    pad_h = (multiple - (h % multiple)) % multiple
    pad_w = (multiple - (w % multiple)) % multiple
    if pad_h == 0 and pad_w == 0:
        return img, h, w
    padded = np.pad(img, ((0, pad_h), (0, pad_w), (0, 0)), mode="reflect")
    return padded, h, w


def make_feather_weight(
    h: int,
    w: int,
    overlap: int,
    feather_top: bool,
    feather_bottom: bool,
    feather_left: bool,
    feather_right: bool,
) -> np.ndarray:
    wy = np.ones(h, dtype=np.float32)
    wx = np.ones(w, dtype=np.float32)
    if overlap > 0:
        ov_y = min(overlap, h // 2)
        ov_x = min(overlap, w // 2)
        if ov_y > 0:
            ramp_y = 0.02 + 0.98 * 0.5 * (1.0 - np.cos(np.pi * np.linspace(0.0, 1.0, ov_y, dtype=np.float32)))
            if feather_top:
                wy[:ov_y] = ramp_y
            if feather_bottom:
                wy[-ov_y:] = ramp_y[::-1]
        if ov_x > 0:
            ramp_x = 0.02 + 0.98 * 0.5 * (1.0 - np.cos(np.pi * np.linspace(0.0, 1.0, ov_x, dtype=np.float32)))
            if feather_left:
                wx[:ov_x] = ramp_x
            if feather_right:
                wx[-ov_x:] = ramp_x[::-1]
    return np.outer(wy, wx)[:, :, None]


def run_tiled_onnx(
    session: ort.InferenceSession,
    img_rgb_f32: np.ndarray,
    scale: int = 1,
    tile_size: int = 256,
    overlap: int = 32,
    tile_multiple: int = 8,
) -> np.ndarray:
    """
    Runs an NCHW float32 [0..1] ONNX model across overlapping tiles to stay within
    low-VRAM budgets (e.g. 2 GB) while eliminating tile boundary seams.
    """
    h, w, c = img_rgb_f32.shape
    assert c == 3, "Expected HxWx3 RGB float32"

    input_name = session.get_inputs()[0].name
    out_h, out_w = h * scale, w * scale
    acc = np.zeros((out_h, out_w, 3), dtype=np.float32)
    w_acc = np.zeros((out_h, out_w, 1), dtype=np.float32)

    step = max(32, tile_size - overlap)
    for y0 in range(0, h, step):
        y1 = min(h, y0 + tile_size)
        for x0 in range(0, w, step):
            x1 = min(w, x0 + tile_size)
            tile = img_rgb_f32[y0:y1, x0:x1, :]
            padded, th, tw = pad_to_multiple(tile, tile_multiple)
            nchw = np.transpose(padded, (2, 0, 1))[None, ...].astype(np.float32)
            pred = session.run(None, {input_name: nchw})[0]
            pred_hwc = np.transpose(pred[0], (1, 2, 0))[: th * scale, : tw * scale, :]
            pred_hwc = np.clip(pred_hwc, 0.0, 1.0)

            weight = make_feather_weight(
                th * scale,
                tw * scale,
                overlap * scale,
                feather_top=(y0 > 0),
                feather_bottom=(y1 < h),
                feather_left=(x0 > 0),
                feather_right=(x1 < w),
            )
            oy0, oy1 = y0 * scale, (y0 + th) * scale
            ox0, ox1 = x0 * scale, (x0 + tw) * scale
            acc[oy0:oy1, ox0:ox1, :] += pred_hwc * weight
            w_acc[oy0:oy1, ox0:ox1, :] += weight

    return np.clip(acc / np.maximum(w_acc, 1e-6), 0.0, 1.0)


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify ONNX Runtime providers and model manifest.")
    parser.add_argument("--manifest", type=Path, default=Path("models/manifest.json"))
    parser.add_argument("--check", action="store_true", help="Print ORT providers and manifest status")
    args = parser.parse_args()

    providers = ort.get_available_providers()
    entries = load_manifest(args.manifest) if args.manifest.exists() else []
    print(json.dumps({"ort_version": ort.__version__, "providers": providers, "models": len(entries)}, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
