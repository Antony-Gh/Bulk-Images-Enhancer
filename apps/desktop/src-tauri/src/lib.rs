use nie_engine::{AnalysisReport, EnhanceParams, HardwareCaps, Profile};
use nie_jobs::{JobManager, ModelManager, ModelManifestEntry};
use nie_storage::{decode_file, encode_file, safe_output_path, DecodedMetadata, ExportOptions, OutputFormat};
use serde::Serialize;
use std::path::PathBuf;
use tauri::State;

pub struct DesktopState {
    pub jobs: JobManager,
    pub models_dir: PathBuf,
    pub manifest_path: PathBuf,
}

#[derive(Serialize)]
pub struct AnalyzePathResponse {
    pub analysis: AnalysisReport,
    pub recommended_params: EnhanceParams,
    pub metadata: DecodedMetadata,
}

#[derive(Serialize)]
pub struct EnhancePathResponse {
    pub output_path: String,
    pub width: u32,
    pub height: u32,
}

#[tauri::command]
pub fn detect_hardware(state: State<'_, DesktopState>) -> Result<HardwareCaps, String> {
    state.jobs.hardware_caps().map_err(|e| e.to_string())
}

#[tauri::command]
pub fn list_models(state: State<'_, DesktopState>) -> Result<Vec<ModelManifestEntry>, String> {
    ModelManager::load_manifest(&state.manifest_path, &state.models_dir).map_err(|e| e.to_string())
}

#[tauri::command]
pub fn analyze_image_path(
    path: String,
    profile: Profile,
    state: State<'_, DesktopState>,
) -> Result<AnalyzePathResponse, String> {
    let bytes = std::fs::read(&path).map_err(|e| format!("Failed reading image: {e}"))?;
    let (analysis, recommended_params, metadata) = state
        .jobs
        .analyze_bytes(&bytes, profile)
        .map_err(|e| e.to_string())?;
    Ok(AnalyzePathResponse {
        analysis,
        recommended_params,
        metadata,
    })
}

#[tauri::command]
pub async fn enhance_image_path(
    input_path: String,
    output_path: Option<String>,
    params: EnhanceParams,
    format: OutputFormat,
    quality: u8,
    preserve_metadata: bool,
    overwrite_existing: bool,
) -> Result<EnhancePathResponse, String> {
    let result = tokio::task::spawn_blocking(move || -> Result<EnhancePathResponse, String> {
        let src = PathBuf::from(&input_path);
        let target_opt = output_path.as_deref().map(PathBuf::from);
        let dest = safe_output_path(&src, target_opt.as_deref(), format, overwrite_existing)
            .map_err(|e| e.to_string())?;

        let decoded = decode_file(&src).map_err(|e| e.to_string())?;
        let mut engine = nie_engine::Engine::new().map_err(|e| e.to_string())?;
        let enhanced = engine
            .enhance(&decoded.linear, &params, None, |_, _| {})
            .map_err(|e| e.to_string())?;

        let opts = ExportOptions {
            format,
            quality,
            preserve_metadata,
            overwrite_existing,
        };
        encode_file(&dest, &enhanced, Some(&decoded.metadata), &opts).map_err(|e| e.to_string())?;
        Ok(EnhancePathResponse {
            output_path: dest.to_string_lossy().into_owned(),
            width: enhanced.width,
            height: enhanced.height,
        })
    })
    .await
    .map_err(|e| e.to_string())??;

    Ok(result)
}

#[tauri::command]
pub fn cancel_job(job_id: String, state: State<'_, DesktopState>) -> Result<(), String> {
    state.jobs.cancel_job(&job_id).map_err(|e| e.to_string())
}

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    let state = DesktopState {
        jobs: JobManager::new(),
        models_dir: PathBuf::from("models"),
        manifest_path: PathBuf::from("models/manifest.json"),
    };

    tauri::Builder::default()
        .manage(state)
        .invoke_handler(tauri::generate_handler![
            detect_hardware,
            list_models,
            analyze_image_path,
            enhance_image_path,
            cancel_job
        ])
        .run(tauri::generate_context!())
        .expect("error while running Natural Image Enhancer desktop application");
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn desktop_state_initializes_hardware_and_models() {
        let jobs = JobManager::new();
        let caps = jobs.hardware_caps().expect("hardware detect");
        assert!(caps.cpu_threads >= 1);
    }
}
