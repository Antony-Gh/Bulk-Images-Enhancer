use nie_engine::{
    AnalysisReport, CancelHandle, Engine, EngineError, EnhanceParams, FidelityReport, HardwareCaps,
    ImageRgba32f, Profile,
};
use nie_storage::{decode_bytes, encode_bytes, DecodedMetadata, ExportOptions, StorageError};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::HashMap;
use std::path::Path;
use std::sync::{Arc, RwLock};
use thiserror::Error;
use uuid::Uuid;

#[derive(Debug, Error)]
pub enum JobError {
    #[error("engine error: {0}")]
    Engine(#[from] EngineError),
    #[error("storage error: {0}")]
    Storage(#[from] StorageError),
    #[error("job not found: {0}")]
    NotFound(String),
    #[error("model verification failed: {0}")]
    ModelVerification(String),
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum JobState {
    Queued,
    Running,
    Completed,
    Cancelled,
    Failed,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct JobStatus {
    pub id: String,
    pub state: JobState,
    pub progress: f32,
    pub current_stage: String,
    pub analysis: Option<AnalysisReport>,
    pub fidelity_vs_input: Option<FidelityReport>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ModelManifestEntry {
    pub id: String,
    pub name: String,
    pub category: String,
    pub scale: u8,
    pub license: String,
    pub fidelity_class: String, // "faithful" or "generative"
    pub sha256: String,
    pub file_name: String,
    pub source_url: String,
    pub tile_multiple: u32,
    pub installed: bool,
}

pub struct ModelManager;

impl ModelManager {
    pub fn load_manifest(manifest_path: &Path, models_dir: &Path) -> Result<Vec<ModelManifestEntry>, JobError> {
        let raw = std::fs::read_to_string(manifest_path)
            .map_err(|e| JobError::ModelVerification(format!("Cannot read manifest: {e}")))?;
        let mut entries: Vec<ModelManifestEntry> = serde_json::from_str(&raw)
            .map_err(|e| JobError::ModelVerification(format!("Invalid manifest JSON: {e}")))?;

        for entry in &mut entries {
            let candidate = models_dir.join(&entry.category).join(&entry.file_name);
            entry.installed = candidate.exists();
        }
        Ok(entries)
    }

    pub fn verify_sha256(file_path: &Path, expected_hex: &str) -> Result<bool, JobError> {
        if expected_hex.is_empty() || expected_hex == "UNVERIFIED" {
            return Ok(false);
        }
        let bytes = std::fs::read(file_path)
            .map_err(|e| JobError::ModelVerification(format!("Failed reading model file: {e}")))?;
        let mut hasher = Sha256::new();
        hasher.update(&bytes);
        let actual = hex::encode(hasher.finalize());
        Ok(actual.eq_ignore_ascii_case(expected_hex.trim()))
    }
}

struct JobEntry {
    status: JobStatus,
    cancel: CancelHandle,
    result_bytes: Option<Vec<u8>>,
    result_mime: Option<String>,
}

#[derive(Clone)]
pub struct JobManager {
    jobs: Arc<RwLock<HashMap<String, JobEntry>>>,
}

impl Default for JobManager {
    fn default() -> Self {
        Self::new()
    }
}

impl JobManager {
    pub fn new() -> Self {
        Self {
            jobs: Arc::new(RwLock::new(HashMap::new())),
        }
    }

    pub fn hardware_caps(&self) -> Result<HardwareCaps, JobError> {
        let mut engine = Engine::new()?;
        Ok(engine.detect_hardware()?)
    }

    pub fn analyze_bytes(&self, image_bytes: &[u8], profile: Profile) -> Result<(AnalysisReport, EnhanceParams, DecodedMetadata), JobError> {
        let decoded = decode_bytes(image_bytes)?;
        let mut engine = Engine::new()?;
        let report = engine.analyze(&decoded.linear)?;
        let recommended = engine.recommend_params(&report, profile)?;
        Ok((report, recommended, decoded.metadata))
    }

    pub fn submit_enhance(
        &self,
        image_bytes: Vec<u8>,
        params: EnhanceParams,
        export_opts: ExportOptions,
    ) -> String {
        let id = Uuid::new_v4().to_string();
        let cancel = CancelHandle::new();
        let status = JobStatus {
            id: id.clone(),
            state: JobState::Queued,
            progress: 0.0,
            current_stage: "queued".into(),
            analysis: None,
            fidelity_vs_input: None,
            error: None,
        };
        {
            let mut guard = self.jobs.write().unwrap();
            guard.insert(
                id.clone(),
                JobEntry {
                    status,
                    cancel: cancel.clone(),
                    result_bytes: None,
                    result_mime: None,
                },
            );
        }

        let jobs_ref = self.jobs.clone();
        let job_id = id.clone();

        tokio::task::spawn_blocking(move || {
            let update_state = |state: JobState, progress: f32, stage: &str| {
                if let Ok(mut guard) = jobs_ref.write() {
                    if let Some(entry) = guard.get_mut(&job_id) {
                        entry.status.state = state;
                        entry.status.progress = progress;
                        entry.status.current_stage = stage.to_string();
                    }
                }
            };

            update_state(JobState::Running, 0.02, "decoding");

            let res: Result<(AnalysisReport, Option<FidelityReport>, Vec<u8>), JobError> = (|| {
                let decoded = decode_bytes(&image_bytes)?;
                let mut engine = Engine::new()?;
                let report = engine.analyze(&decoded.linear)?;

                let out_img: ImageRgba32f = engine.enhance(&decoded.linear, &params, Some(&cancel), |p, stage| {
                    update_state(JobState::Running, 0.05 + p * 0.85, stage);
                })?;

                let fidelity = if out_img.width == decoded.linear.width && out_img.height == decoded.linear.height {
                    Engine::compute_fidelity(&decoded.linear, &out_img).ok()
                } else {
                    None
                };

                update_state(JobState::Running, 0.94, "encoding");
                let encoded = encode_bytes(&out_img, Some(&decoded.metadata), &export_opts)?;
                Ok((report, fidelity, encoded))
            })();

            let mime = match export_opts.format {
                nie_storage::OutputFormat::Png => "image/png",
                nie_storage::OutputFormat::Jpeg => "image/jpeg",
                nie_storage::OutputFormat::Webp => "image/webp",
                nie_storage::OutputFormat::Tiff => "image/tiff",
                nie_storage::OutputFormat::Bmp => "image/bmp",
            };

            if let Ok(mut guard) = jobs_ref.write() {
                if let Some(entry) = guard.get_mut(&job_id) {
                    match res {
                        Ok((report, fidelity, encoded)) => {
                            entry.status.state = JobState::Completed;
                            entry.status.progress = 1.0;
                            entry.status.current_stage = "complete".into();
                            entry.status.analysis = Some(report);
                            entry.status.fidelity_vs_input = fidelity;
                            entry.result_bytes = Some(encoded);
                            entry.result_mime = Some(mime.into());
                        }
                        Err(JobError::Engine(EngineError::Cancelled)) => {
                            entry.status.state = JobState::Cancelled;
                            entry.status.current_stage = "cancelled".into();
                            entry.status.error = Some("Cancelled by user".into());
                        }
                        Err(e) => {
                            entry.status.state = JobState::Failed;
                            entry.status.current_stage = "failed".into();
                            entry.status.error = Some(e.to_string());
                        }
                    }
                }
            }
        });

        id
    }

    pub fn get_status(&self, id: &str) -> Result<JobStatus, JobError> {
        let guard = self.jobs.read().unwrap();
        guard
            .get(id)
            .map(|e| e.status.clone())
            .ok_or_else(|| JobError::NotFound(id.to_string()))
    }

    pub fn cancel_job(&self, id: &str) -> Result<(), JobError> {
        let guard = self.jobs.read().unwrap();
        let entry = guard.get(id).ok_or_else(|| JobError::NotFound(id.to_string()))?;
        entry.cancel.cancel();
        Ok(())
    }

    pub fn take_result(&self, id: &str) -> Result<(Vec<u8>, String), JobError> {
        let guard = self.jobs.read().unwrap();
        let entry = guard.get(id).ok_or_else(|| JobError::NotFound(id.to_string()))?;
        match (&entry.result_bytes, &entry.result_mime) {
            (Some(bytes), Some(mime)) => Ok((bytes.clone(), mime.clone())),
            _ => Err(JobError::NotFound(format!("Result not ready for job {id}"))),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[tokio::test]
    async fn async_job_executes_and_produces_png() {
        let mgr = JobManager::new();
        let mut img = ImageRgba32f::new(48, 48, 8, false).unwrap();
        for p in img.data.chunks_exact_mut(4) {
            p[0] = 0.3;
            p[1] = 0.4;
            p[2] = 0.5;
            p[3] = 1.0;
        }
        let png = encode_bytes(&img, None, &ExportOptions::default()).unwrap();
        let params = EnhanceParams::default_for(Profile::Natural);
        let id = mgr.submit_enhance(png, params, ExportOptions::default());

        for _ in 0..50 {
            let st = mgr.get_status(&id).unwrap();
            if st.state == JobState::Completed {
                let (res, mime) = mgr.take_result(&id).unwrap();
                assert_eq!(mime, "image/png");
                assert!(!res.is_empty());
                return;
            }
            tokio::time::sleep(std::time::Duration::from_millis(20)).await;
        }
        panic!("Job did not complete in time");
    }
}
