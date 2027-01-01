use image::codecs::jpeg::JpegEncoder;
use image::codecs::png::{CompressionType, FilterType, PngEncoder};
use image::{ColorType, DynamicImage, ImageDecoder, ImageEncoder, ImageFormat, ImageReader};
use nie_engine::{EngineError, ImageRgba32f};
use serde::{Deserialize, Serialize};
use std::io::Cursor;
use std::path::{Component, Path, PathBuf};
use thiserror::Error;

#[derive(Debug, Error)]
pub enum StorageError {
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
    #[error("image codec error: {0}")]
    Codec(#[from] image::ImageError),
    #[error("unsafe path rejected: {0}")]
    UnsafePath(String),
    #[error("dimension limit exceeded: {0}x{1} > {2}")]
    DimensionLimit(u32, u32, u32),
    #[error("engine error: {0}")]
    Engine(#[from] EngineError),
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum OutputFormat {
    Png,
    Jpeg,
    Webp,
    Tiff,
    Bmp,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DecodedMetadata {
    pub source_format: String,
    pub bit_depth: u8,
    pub has_alpha: bool,
    pub orientation: u16,
    pub camera_make: Option<String>,
    pub camera_model: Option<String>,
    pub icc_profile: Option<Vec<u8>>,
}

#[derive(Debug, Clone)]
pub struct DecodedImage {
    pub linear: ImageRgba32f,
    pub metadata: DecodedMetadata,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ExportOptions {
    pub format: OutputFormat,
    pub quality: u8,
    pub preserve_metadata: bool,
    pub overwrite_existing: bool,
}

impl Default for ExportOptions {
    fn default() -> Self {
        Self {
            format: OutputFormat::Png,
            quality: 92,
            preserve_metadata: true,
            overwrite_existing: false,
        }
    }
}

pub const MAX_IMAGE_DIMENSION: u32 = 16384;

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

pub fn validate_safe_path(path: &Path) -> Result<(), StorageError> {
    for comp in path.components() {
        if matches!(comp, Component::ParentDir) {
            return Err(StorageError::UnsafePath(path.display().to_string()));
        }
    }
    Ok(())
}

pub fn safe_output_path(input_path: &Path, target_path: Option<&Path>, format: OutputFormat, allow_overwrite: bool) -> Result<PathBuf, StorageError> {
    let ext = match format {
        OutputFormat::Png => "png",
        OutputFormat::Jpeg => "jpg",
        OutputFormat::Webp => "webp",
        OutputFormat::Tiff => "tiff",
        OutputFormat::Bmp => "bmp",
    };

    let candidate = if let Some(tp) = target_path {
        validate_safe_path(tp)?;
        tp.to_path_buf()
    } else {
        let stem = input_path
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("enhanced");
        let parent = input_path.parent().unwrap_or_else(|| Path::new("."));
        parent.join(format!("{stem}_enhanced.{ext}"))
    };

    if !allow_overwrite && candidate == input_path {
        return Err(StorageError::UnsafePath(
            "Refusing to overwrite original image without explicit user confirmation".into(),
        ));
    }
    Ok(candidate)
}

fn read_exif_metadata(bytes: &[u8]) -> (u16, Option<String>, Option<String>) {
    let mut cursor = Cursor::new(bytes);
    let Ok(exif) = exif::Reader::new().read_from_container(&mut cursor) else {
        return (1, None, None);
    };
    let orientation = exif
        .get_field(exif::Tag::Orientation, exif::In::PRIMARY)
        .and_then(|f| f.value.get_uint(0))
        .unwrap_or(1) as u16;
    let make = exif
        .get_field(exif::Tag::Make, exif::In::PRIMARY)
        .map(|f| f.display_value().with_unit(&exif).to_string().trim_matches('"').to_string());
    let model = exif
        .get_field(exif::Tag::Model, exif::In::PRIMARY)
        .map(|f| f.display_value().with_unit(&exif).to_string().trim_matches('"').to_string());
    (orientation, make, model)
}

fn apply_orientation(img: DynamicImage, orientation: u16) -> DynamicImage {
    match orientation {
        2 => img.fliph(),
        3 => img.rotate180(),
        4 => img.flipv(),
        5 => img.rotate90().fliph(),
        6 => img.rotate90(),
        7 => img.rotate270().fliph(),
        8 => img.rotate270(),
        _ => img,
    }
}

pub fn decode_bytes(bytes: &[u8]) -> Result<DecodedImage, StorageError> {
    let reader = ImageReader::new(Cursor::new(bytes)).with_guessed_format()?;
    let fmt = reader.format();
    let fmt_name = fmt
        .map(|f| format!("{f:?}").to_lowercase())
        .unwrap_or_else(|| "unknown".into());

    let mut decoder = reader.into_decoder()?;
    let icc_profile = decoder.icc_profile().ok().flatten();
    let color_type = decoder.color_type();
    let has_alpha = color_type.has_alpha();
    let bit_depth = match color_type {
        ColorType::L16 | ColorType::La16 | ColorType::Rgb16 | ColorType::Rgba16 => 16,
        _ => 8,
    };

    let (w, h) = decoder.dimensions();
    if w > MAX_IMAGE_DIMENSION || h > MAX_IMAGE_DIMENSION {
        return Err(StorageError::DimensionLimit(w, h, MAX_IMAGE_DIMENSION));
    }

    let dyn_img = DynamicImage::from_decoder(decoder)?;
    let (orientation, camera_make, camera_model) = read_exif_metadata(bytes);
    let oriented = apply_orientation(dyn_img, orientation);

    let (final_w, final_h) = (oriented.width(), oriented.height());
    let mut out = ImageRgba32f::new(final_w, final_h, bit_depth, has_alpha)?;

    if bit_depth == 16 {
        let rgba16 = oriented.to_rgba16();
        let raw = rgba16.as_raw();
        for i in 0..(final_w as usize * final_h as usize) {
            out.data[i * 4] = srgb_to_linear(raw[i * 4] as f32 / 65535.0);
            out.data[i * 4 + 1] = srgb_to_linear(raw[i * 4 + 1] as f32 / 65535.0);
            out.data[i * 4 + 2] = srgb_to_linear(raw[i * 4 + 2] as f32 / 65535.0);
            out.data[i * 4 + 3] = if has_alpha { raw[i * 4 + 3] as f32 / 65535.0 } else { 1.0 };
        }
    } else {
        let rgba8 = oriented.to_rgba8();
        let raw = rgba8.as_raw();
        for i in 0..(final_w as usize * final_h as usize) {
            out.data[i * 4] = srgb_to_linear(raw[i * 4] as f32 / 255.0);
            out.data[i * 4 + 1] = srgb_to_linear(raw[i * 4 + 1] as f32 / 255.0);
            out.data[i * 4 + 2] = srgb_to_linear(raw[i * 4 + 2] as f32 / 255.0);
            out.data[i * 4 + 3] = if has_alpha { raw[i * 4 + 3] as f32 / 255.0 } else { 1.0 };
        }
    }

    Ok(DecodedImage {
        linear: out,
        metadata: DecodedMetadata {
            source_format: fmt_name,
            bit_depth,
            has_alpha,
            orientation,
            camera_make,
            camera_model,
            icc_profile,
        },
    })
}

pub fn encode_bytes(
    img: &ImageRgba32f,
    metadata: Option<&DecodedMetadata>,
    opts: &ExportOptions,
) -> Result<Vec<u8>, StorageError> {
    let n = img.width as usize * img.height as usize;
    let mut out_bytes = Vec::new();
    let preserve_alpha = img.has_alpha && !matches!(opts.format, OutputFormat::Jpeg | OutputFormat::Bmp);

    let to_u8_rgba = || -> Vec<u8> {
        let mut buf = Vec::with_capacity(n * 4);
        for i in 0..n {
            buf.push((linear_to_srgb(img.data[i * 4]) * 255.0).round().clamp(0.0, 255.0) as u8);
            buf.push((linear_to_srgb(img.data[i * 4 + 1]) * 255.0).round().clamp(0.0, 255.0) as u8);
            buf.push((linear_to_srgb(img.data[i * 4 + 2]) * 255.0).round().clamp(0.0, 255.0) as u8);
            buf.push(if preserve_alpha {
                (img.data[i * 4 + 3].clamp(0.0, 1.0) * 255.0).round() as u8
            } else {
                255
            });
        }
        buf
    };

    let to_u8_rgb = || -> Vec<u8> {
        let mut buf = Vec::with_capacity(n * 3);
        for i in 0..n {
            buf.push((linear_to_srgb(img.data[i * 4]) * 255.0).round().clamp(0.0, 255.0) as u8);
            buf.push((linear_to_srgb(img.data[i * 4 + 1]) * 255.0).round().clamp(0.0, 255.0) as u8);
            buf.push((linear_to_srgb(img.data[i * 4 + 2]) * 255.0).round().clamp(0.0, 255.0) as u8);
        }
        buf
    };

    match opts.format {
        OutputFormat::Png => {
            if img.source_bit_depth == 16 {
                let mut buf = Vec::with_capacity(n * (if preserve_alpha { 8 } else { 6 }));
                for i in 0..n {
                    let r = (linear_to_srgb(img.data[i * 4]) * 65535.0).round().clamp(0.0, 65535.0) as u16;
                    let g = (linear_to_srgb(img.data[i * 4 + 1]) * 65535.0).round().clamp(0.0, 65535.0) as u16;
                    let b = (linear_to_srgb(img.data[i * 4 + 2]) * 65535.0).round().clamp(0.0, 65535.0) as u16;
                    buf.extend_from_slice(&r.to_be_bytes());
                    buf.extend_from_slice(&g.to_be_bytes());
                    buf.extend_from_slice(&b.to_be_bytes());
                    if preserve_alpha {
                        let a = (img.data[i * 4 + 3].clamp(0.0, 1.0) * 65535.0).round() as u16;
                        buf.extend_from_slice(&a.to_be_bytes());
                    }
                }
                let mut enc = PngEncoder::new_with_quality(&mut out_bytes, CompressionType::Default, FilterType::Adaptive);
                if opts.preserve_metadata {
                    if let Some(icc) = metadata.and_then(|m| m.icc_profile.clone()) {
                        let _ = enc.set_icc_profile(icc);
                    }
                }
                let ct = if preserve_alpha { ColorType::Rgba16 } else { ColorType::Rgb16 };
                enc.write_image(&buf, img.width, img.height, ct.into())?;
            } else {
                let mut enc = PngEncoder::new_with_quality(&mut out_bytes, CompressionType::Default, FilterType::Adaptive);
                if opts.preserve_metadata {
                    if let Some(icc) = metadata.and_then(|m| m.icc_profile.clone()) {
                        let _ = enc.set_icc_profile(icc);
                    }
                }
                if preserve_alpha {
                    let buf = to_u8_rgba();
                    enc.write_image(&buf, img.width, img.height, ColorType::Rgba8.into())?;
                } else {
                    let buf = to_u8_rgb();
                    enc.write_image(&buf, img.width, img.height, ColorType::Rgb8.into())?;
                }
            }
        }
        OutputFormat::Jpeg => {
            let buf = to_u8_rgb();
            let mut enc = JpegEncoder::new_with_quality(&mut out_bytes, opts.quality.clamp(10, 100));
            if opts.preserve_metadata {
                if let Some(icc) = metadata.and_then(|m| m.icc_profile.clone()) {
                    let _ = enc.set_icc_profile(icc);
                }
            }
            enc.write_image(&buf, img.width, img.height, ColorType::Rgb8.into())?;
        }
        OutputFormat::Webp => {
            let mut cursor = Cursor::new(&mut out_bytes);
            if preserve_alpha {
                let buf = to_u8_rgba();
                image::write_buffer_with_format(&mut cursor, &buf, img.width, img.height, ColorType::Rgba8, ImageFormat::WebP)?;
            } else {
                let buf = to_u8_rgb();
                image::write_buffer_with_format(&mut cursor, &buf, img.width, img.height, ColorType::Rgb8, ImageFormat::WebP)?;
            }
        }
        OutputFormat::Tiff => {
            let mut cursor = Cursor::new(&mut out_bytes);
            if preserve_alpha {
                let buf = to_u8_rgba();
                image::write_buffer_with_format(&mut cursor, &buf, img.width, img.height, ColorType::Rgba8, ImageFormat::Tiff)?;
            } else {
                let buf = to_u8_rgb();
                image::write_buffer_with_format(&mut cursor, &buf, img.width, img.height, ColorType::Rgb8, ImageFormat::Tiff)?;
            }
        }
        OutputFormat::Bmp => {
            let buf = to_u8_rgb();
            let mut cursor = Cursor::new(&mut out_bytes);
            image::write_buffer_with_format(&mut cursor, &buf, img.width, img.height, ColorType::Rgb8, ImageFormat::Bmp)?;
        }
    }

    Ok(out_bytes)
}

pub fn decode_file(path: &Path) -> Result<DecodedImage, StorageError> {
    validate_safe_path(path)?;
    let bytes = std::fs::read(path)?;
    decode_bytes(&bytes)
}

pub fn encode_file(
    path: &Path,
    img: &ImageRgba32f,
    metadata: Option<&DecodedMetadata>,
    opts: &ExportOptions,
) -> Result<(), StorageError> {
    validate_safe_path(path)?;
    let bytes = encode_bytes(img, metadata, opts)?;
    std::fs::write(path, bytes)?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reject_parent_traversal_and_source_overwrite() {
        assert!(validate_safe_path(Path::new("../secret.png")).is_err());
        let src = Path::new("photo.png");
        assert!(safe_output_path(src, Some(src), OutputFormat::Png, false).is_err());
        assert!(safe_output_path(src, None, OutputFormat::Png, false).is_ok());
    }

    #[test]
    fn png_and_jpeg_roundtrip() {
        let mut img = ImageRgba32f::new(32, 32, 8, false).unwrap();
        for p in img.data.chunks_exact_mut(4) {
            p[0] = 0.4;
            p[1] = 0.5;
            p[2] = 0.6;
            p[3] = 1.0;
        }
        let png = encode_bytes(&img, None, &ExportOptions { format: OutputFormat::Png, ..Default::default() }).unwrap();
        let dec_png = decode_bytes(&png).unwrap();
        assert_eq!(dec_png.linear.width, 32);

        let jpg = encode_bytes(&img, None, &ExportOptions { format: OutputFormat::Jpeg, quality: 95, ..Default::default() }).unwrap();
        let dec_jpg = decode_bytes(&jpg).unwrap();
        assert_eq!(dec_jpg.linear.height, 32);
    }
}
