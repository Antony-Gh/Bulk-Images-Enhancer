//! Self-contained WebAssembly DSP module mirroring the C++20 Natural Image Enhancer
//! pipeline so browsers can run conservative, non-destructive enhancement 100% locally.

use std::alloc::{alloc, dealloc, Layout};

#[no_mangle]
pub extern "C" fn wasm_alloc(bytes: usize) -> *mut u8 {
    let layout = Layout::from_size_align(bytes.max(1), 8).unwrap();
    unsafe { alloc(layout) }
}

#[no_mangle]
pub extern "C" fn wasm_free(ptr: *mut u8, bytes: usize) {
    if ptr.is_null() || bytes == 0 {
        return;
    }
    let layout = Layout::from_size_align(bytes, 8).unwrap();
    unsafe { dealloc(ptr, layout) };
}

#[inline]
fn srgb_to_linear(c: f32) -> f32 {
    let ac = c.max(0.0);
    if ac <= 0.04045 {
        ac / 12.92
    } else {
        ((ac + 0.055) / 1.055).powf(2.4)
    }
}

#[inline]
fn linear_to_srgb(c: f32) -> f32 {
    let ac = c.clamp(0.0, 1.0);
    if ac <= 0.0031308 {
        ac * 12.92
    } else {
        1.055 * ac.powf(1.0 / 2.4) - 0.055
    }
}

/// Processes interleaved RGBA8 pixels in-place -> out_ptr (width * height * 4 bytes)
/// using linear-light exposure, shadow/highlight recovery, temperature/tint adaptation,
/// skin-safe vibrance, conservative edge-aware denoising, and halo-clamped sharpening.
#[no_mangle]
pub extern "C" fn nie_wasm_enhance_rgba8(
    in_ptr: *const u8,
    out_ptr: *mut u8,
    width: u32,
    height: u32,
    luma_denoise: f32,
    chroma_denoise: f32,
    texture_preservation: f32,
    exposure_ev: f32,
    shadow_recovery: f32,
    highlight_recovery: f32,
    temperature_shift: f32,
    tint_shift: f32,
    saturation: f32,
    vibrance: f32,
    global_contrast: f32,
    sharpening: f32,
    halo_suppression: f32,
) -> i32 {
    if in_ptr.is_null() || out_ptr.is_null() || width == 0 || height == 0 {
        return 1;
    }
    let w = width as usize;
    let h = height as usize;
    let n = w * h;
    let src = unsafe { std::slice::from_raw_parts(in_ptr, n * 4) };
    let dst = unsafe { std::slice::from_raw_parts_mut(out_ptr, n * 4) };

    let mut lin = vec![0.0f32; n * 4];
    for i in 0..n {
        lin[i * 4] = srgb_to_linear(src[i * 4] as f32 / 255.0);
        lin[i * 4 + 1] = srgb_to_linear(src[i * 4 + 1] as f32 / 255.0);
        lin[i * 4 + 2] = srgb_to_linear(src[i * 4 + 2] as f32 / 255.0);
        lin[i * 4 + 3] = src[i * 4 + 3] as f32 / 255.0;
    }

    // 1. Conservative texture-protected denoising in sRGB YCbCr
    if luma_denoise > 0.005 || chroma_denoise > 0.005 {
        let mut y_p = vec![0.0f32; n];
        let mut cb_p = vec![0.0f32; n];
        let mut cr_p = vec![0.0f32; n];
        for i in 0..n {
            let sr = linear_to_srgb(lin[i * 4]);
            let sg = linear_to_srgb(lin[i * 4 + 1]);
            let sb = linear_to_srgb(lin[i * 4 + 2]);
            let y = 0.2126 * sr + 0.7152 * sg + 0.0722 * sb;
            y_p[i] = y;
            cb_p[i] = (sb - y) / 1.8556;
            cr_p[i] = (sr - y) / 1.5748;
        }
        let mut y_out = y_p.clone();
        let mut cb_out = cb_p.clone();
        let mut cr_out = cr_p.clone();
        let range_sig2 = 2.0 * (0.045f32 * 0.045f32);
        let luma_sig2 = 2.0 * (0.025f32 * 0.025f32);

        for y in 0..h {
            for x in 0..w {
                let c = y * w + x;
                let yc = y_p[c];
                // Local gradient proxy for texture preservation
                let gx = if x + 1 < w && x > 0 { (y_p[c + 1] - y_p[c - 1]).abs() * 0.5 } else { 0.0 };
                let gy = if y + 1 < h && y > 0 { (y_p[c + w] - y_p[c - w]).abs() * 0.5 } else { 0.0 };
                let protect = ((gx.hypot(gy) - 0.015).max(0.0) * 16.0).clamp(0.0, 1.0) * texture_preservation;

                let mut w_c_sum = 0.0f32;
                let mut cb_acc = 0.0f32;
                let mut cr_acc = 0.0f32;
                let mut w_y_sum = 0.0f32;
                let mut y_acc = 0.0f32;

                let y0 = y.saturating_sub(2);
                let y1 = (y + 2).min(h - 1);
                let x0 = x.saturating_sub(2);
                let x1 = (x + 2).min(w - 1);
                for ny in y0..=y1 {
                    for nx in x0..=x1 {
                        let k = ny * w + nx;
                        let dy = y_p[k] - yc;
                        let dy2 = dy * dy;
                        let wc = (-dy2 / range_sig2).exp();
                        w_c_sum += wc;
                        cb_acc += wc * cb_p[k];
                        cr_acc += wc * cr_p[k];

                        let wy = (-dy2 / luma_sig2).exp();
                        w_y_sum += wy;
                        y_acc += wy * y_p[k];
                    }
                }
                if chroma_denoise > 0.005 && w_c_sum > 1e-6 {
                    let b = chroma_denoise.clamp(0.0, 1.0) * 0.85;
                    cb_out[c] = cb_p[c] * (1.0 - b) + (cb_acc / w_c_sum) * b;
                    cr_out[c] = cr_p[c] * (1.0 - b) + (cr_acc / w_c_sum) * b;
                }
                if luma_denoise > 0.005 && w_y_sum > 1e-6 {
                    let b = luma_denoise.clamp(0.0, 1.0) * 0.72 * (1.0 - 0.82 * protect);
                    y_out[c] = y_p[c] * (1.0 - b) + (y_acc / w_y_sum) * b;
                }
            }
        }
        for i in 0..n {
            let y = y_out[i];
            let cb = cb_out[i];
            let cr = cr_out[i];
            let sr = (y + 1.5748 * cr).clamp(0.0, 1.0);
            let sb = (y + 1.8556 * cb).clamp(0.0, 1.0);
            let sg = ((y - 0.2126 * sr - 0.0722 * sb) / 0.7152).clamp(0.0, 1.0);
            lin[i * 4] = srgb_to_linear(sr);
            lin[i * 4 + 1] = srgb_to_linear(sg);
            lin[i * 4 + 2] = srgb_to_linear(sb);
        }
    }

    // 2. Exposure, shadow/highlight recovery, temperature/tint, vibrance, global contrast
    let ev_gain = 2.0f32.powf(exposure_ev.clamp(-2.0, 2.0));
    let t = temperature_shift.clamp(-1.0, 1.0) * 0.22;
    let g_sh = tint_shift.clamp(-1.0, 1.0) * 0.16;
    let r_gain = (t + 0.5 * g_sh).exp();
    let g_gain = (-0.7 * g_sh).exp();
    let b_gain = (-t + 0.5 * g_sh).exp();
    let wb_norm = 3.0 / (r_gain + g_gain + b_gain);

    for i in 0..n {
        let mut r = lin[i * 4];
        let mut g = lin[i * 4 + 1];
        let mut b = lin[i * 4 + 2];

        if highlight_recovery > 0.005 {
            let max_c = r.max(g).max(b);
            let min_c = r.min(g).min(b);
            if max_c > 0.90 && min_c < 0.95 {
                let shoulder = 0.90 + 0.10 * ((max_c - 0.90) / 0.25).tanh();
                let sc = shoulder / max_c.max(1e-5);
                let bl = highlight_recovery.clamp(0.0, 1.0) * ((max_c - 0.85) / 0.15).clamp(0.0, 1.0);
                r = r * (1.0 - bl) + r * sc * bl;
                g = g * (1.0 - bl) + g * sc * bl;
                b = b * (1.0 - bl) + b * sc * bl;
            }
        }

        r *= ev_gain * r_gain * wb_norm;
        g *= ev_gain * g_gain * wb_norm;
        b *= ev_gain * b_gain * wb_norm;

        let mut y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        if shadow_recovery > 0.005 && y > 1e-6 && y < 0.35 {
            let ws = (1.0 - y / 0.35).powi(2);
            let lift = 1.0 + shadow_recovery.clamp(0.0, 1.0) * 1.1 * ws;
            r *= lift;
            g *= lift;
            b *= lift;
            y *= lift;
        }
        if highlight_recovery > 0.005 && y > 0.65 {
            let wh = ((y - 0.65) / 0.35).clamp(0.0, 1.0);
            let comp = 1.0 - highlight_recovery.clamp(0.0, 1.0) * 0.22 * wh * wh;
            r *= comp;
            g *= comp;
            b *= comp;
        }

        r = r.clamp(0.0, 1.0);
        g = g.clamp(0.0, 1.0);
        b = b.clamp(0.0, 1.0);

        if saturation.abs() > 0.005 || vibrance.abs() > 0.005 {
            let max_c = r.max(g).max(b);
            let min_c = r.min(g).min(b);
            let chroma = max_c - min_c;
            let lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            // Gentle skin protection when R > G > B in midtones
            let is_skin = if r > g && g > b && (r - b) > 0.05 && lum > 0.04 && lum < 0.85 { 0.65 } else { 0.0 };
            let vib_scale = 1.0 + vibrance.clamp(-0.5, 0.5) * (1.0 - chroma) * (1.0 - 0.75 * is_skin);
            let sat_scale = 1.0 + saturation.clamp(-0.5, 0.5) * (1.0 - 0.35 * is_skin);
            let c_scale = (vib_scale * sat_scale).clamp(0.3, 1.6);
            r = (lum + (r - lum) * c_scale).clamp(0.0, 1.0);
            g = (lum + (g - lum) * c_scale).clamp(0.0, 1.0);
            b = (lum + (b - lum) * c_scale).clamp(0.0, 1.0);
        }

        if global_contrast.abs() > 0.005 {
            let sr = linear_to_srgb(r);
            let sg = linear_to_srgb(g);
            let sb = linear_to_srgb(b);
            let sy = 0.2126 * sr + 0.7152 * sg + 0.0722 * sb;
            let scurve = (sy + global_contrast * 0.45 * (sy * (1.0 - sy)) * (2.0 * (sy - 0.5))).clamp(0.0, 1.0);
            let sc = if sy > 1e-4 { scurve / sy } else { 1.0 };
            r = srgb_to_linear((sr * sc).clamp(0.0, 1.0));
            g = srgb_to_linear((sg * sc).clamp(0.0, 1.0));
            b = srgb_to_linear((sb * sc).clamp(0.0, 1.0));
        }

        lin[i * 4] = r;
        lin[i * 4 + 1] = g;
        lin[i * 4 + 2] = b;
    }

    // 3. Conservative halo-clamped sharpening
    if sharpening > 0.005 && w >= 5 && h >= 5 {
        let mut luma = vec![0.0f32; n];
        for i in 0..n {
            luma[i] = 0.2126 * linear_to_srgb(lin[i * 4])
                + 0.7152 * linear_to_srgb(lin[i * 4 + 1])
                + 0.0722 * linear_to_srgb(lin[i * 4 + 2]);
        }
        let gain = sharpening.clamp(0.0, 1.0) * 0.85;
        let margin = (1.0 - halo_suppression.clamp(0.0, 1.0)) * 0.08;
        for y in 1..(h - 1) {
            for x in 1..(w - 1) {
                let c = y * w + x;
                let center = luma[c];
                let blur = 0.25 * center
                    + 0.125 * (luma[c - 1] + luma[c + 1] + luma[c - w] + luma[c + w])
                    + 0.0625 * (luma[c - w - 1] + luma[c - w + 1] + luma[c + w - 1] + luma[c + w + 1]);
                let detail = center - blur;
                if detail.abs() <= 0.006 {
                    continue;
                }
                let mut lmin = center;
                let mut lmax = center;
                for dy in -1isize..=1 {
                    for dx in -1isize..=1 {
                        let v = luma[((y as isize + dy) as usize) * w + (x as isize + dx) as usize];
                        lmin = lmin.min(v);
                        lmax = lmax.max(v);
                    }
                }
                let sh = (center + detail * gain).clamp(lmin - margin, lmax + margin).clamp(0.0, 1.0);
                let sc = if center > 1e-4 { sh / center } else { 1.0 };
                let idx = c * 4;
                lin[idx] = srgb_to_linear((linear_to_srgb(lin[idx]) * sc).clamp(0.0, 1.0));
                lin[idx + 1] = srgb_to_linear((linear_to_srgb(lin[idx + 1]) * sc).clamp(0.0, 1.0));
                lin[idx + 2] = srgb_to_linear((linear_to_srgb(lin[idx + 2]) * sc).clamp(0.0, 1.0));
            }
        }
    }

    for i in 0..n {
        dst[i * 4] = (linear_to_srgb(lin[i * 4]) * 255.0).round().clamp(0.0, 255.0) as u8;
        dst[i * 4 + 1] = (linear_to_srgb(lin[i * 4 + 1]) * 255.0).round().clamp(0.0, 255.0) as u8;
        dst[i * 4 + 2] = (linear_to_srgb(lin[i * 4 + 2]) * 255.0).round().clamp(0.0, 255.0) as u8;
        dst[i * 4 + 3] = (lin[i * 4 + 3].clamp(0.0, 1.0) * 255.0).round() as u8;
    }

    0
}
