use axum::{
    extract::{DefaultBodyLimit, Multipart, Path as AxumPath, State},
    http::{header, StatusCode},
    response::{IntoResponse, Response},
    routing::{get, post},
    Json, Router,
};
use nie_engine::{EnhanceParams, Profile};
use nie_jobs::{JobManager, ModelManager};
use nie_storage::ExportOptions;
use serde::Serialize;
use std::path::PathBuf;
use tower_http::cors::CorsLayer;

#[derive(Clone)]
pub struct AppState {
    pub jobs: JobManager,
    pub models_dir: PathBuf,
    pub manifest_path: PathBuf,
}

#[derive(Serialize)]
struct HealthResponse {
    status: &'static str,
    engine_version: String,
    privacy_mode: &'static str,
    max_upload_mb: usize,
}

#[derive(Serialize)]
struct ErrorBody {
    error: String,
}

fn err_resp(status: StatusCode, msg: impl Into<String>) -> Response {
    (status, Json(ErrorBody { error: msg.into() })).into_response()
}

pub fn build_router(state: AppState) -> Router {
    Router::new()
        .route("/api/health", get(health))
        .route("/api/hardware", get(hardware))
        .route("/api/models", get(list_models))
        .route("/api/analyze", post(analyze_image))
        .route("/api/enhance", post(submit_enhance))
        .route("/api/jobs/{id}", get(get_job))
        .route("/api/jobs/{id}/cancel", post(cancel_job))
        .route("/api/jobs/{id}/result", get(download_result))
        .layer(DefaultBodyLimit::max(50 * 1024 * 1024))
        .layer(CorsLayer::permissive())
        .with_state(state)
}

async fn health() -> Json<HealthResponse> {
    Json(HealthResponse {
        status: "ok",
        engine_version: nie_engine::Engine::version(),
        privacy_mode: "transient_in_memory_no_disk_retention",
        max_upload_mb: 50,
    })
}

async fn hardware(State(state): State<AppState>) -> Response {
    match state.jobs.hardware_caps() {
        Ok(caps) => Json(caps).into_response(),
        Err(e) => err_resp(StatusCode::INTERNAL_SERVER_ERROR, e.to_string()),
    }
}

async fn list_models(State(state): State<AppState>) -> Response {
    match ModelManager::load_manifest(&state.manifest_path, &state.models_dir) {
        Ok(list) => Json(list).into_response(),
        Err(e) => err_resp(StatusCode::INTERNAL_SERVER_ERROR, e.to_string()),
    }
}

async fn analyze_image(State(state): State<AppState>, mut multipart: Multipart) -> Response {
    let mut image_bytes: Option<Vec<u8>> = None;
    let mut profile = Profile::Natural;

    while let Ok(Some(field)) = multipart.next_field().await {
        let name = field.name().unwrap_or_default().to_string();
        if name == "image" {
            match field.bytes().await {
                Ok(b) => image_bytes = Some(b.to_vec()),
                Err(e) => return err_resp(StatusCode::BAD_REQUEST, format!("Upload error: {e}")),
            }
        } else if name == "profile" {
            if let Ok(txt) = field.text().await {
                profile = match txt.trim() {
                    "balanced" => Profile::Balanced,
                    "advanced" => Profile::Advanced,
                    _ => Profile::Natural,
                };
            }
        }
    }

    let Some(bytes) = image_bytes else {
        return err_resp(StatusCode::BAD_REQUEST, "Missing multipart field 'image'");
    };

    match state.jobs.analyze_bytes(&bytes, profile) {
        Ok((analysis, recommended, metadata)) => Json(serde_json::json!({
            "analysis": analysis,
            "recommended_params": recommended,
            "metadata": metadata,
        }))
        .into_response(),
        Err(e) => err_resp(StatusCode::UNPROCESSABLE_ENTITY, e.to_string()),
    }
}

async fn submit_enhance(State(state): State<AppState>, mut multipart: Multipart) -> Response {
    let mut image_bytes: Option<Vec<u8>> = None;
    let mut params = EnhanceParams::default_for(Profile::Natural);
    let mut export_opts = ExportOptions::default();

    while let Ok(Some(field)) = multipart.next_field().await {
        let name = field.name().unwrap_or_default().to_string();
        if name == "image" {
            match field.bytes().await {
                Ok(b) => image_bytes = Some(b.to_vec()),
                Err(e) => return err_resp(StatusCode::BAD_REQUEST, format!("Upload error: {e}")),
            }
        } else if name == "params" {
            if let Ok(txt) = field.text().await {
                match serde_json::from_str::<EnhanceParams>(&txt) {
                    Ok(p) => params = p,
                    Err(e) => return err_resp(StatusCode::BAD_REQUEST, format!("Invalid params JSON: {e}")),
                }
            }
        } else if name == "export" {
            if let Ok(txt) = field.text().await {
                match serde_json::from_str::<ExportOptions>(&txt) {
                    Ok(o) => export_opts = o,
                    Err(e) => return err_resp(StatusCode::BAD_REQUEST, format!("Invalid export JSON: {e}")),
                }
            }
        }
    }

    let Some(bytes) = image_bytes else {
        return err_resp(StatusCode::BAD_REQUEST, "Missing multipart field 'image'");
    };

    let job_id = state.jobs.submit_enhance(bytes, params, export_opts);
    (StatusCode::ACCEPTED, Json(serde_json::json!({ "job_id": job_id }))).into_response()
}

async fn get_job(State(state): State<AppState>, AxumPath(id): AxumPath<String>) -> Response {
    match state.jobs.get_status(&id) {
        Ok(st) => Json(st).into_response(),
        Err(e) => err_resp(StatusCode::NOT_FOUND, e.to_string()),
    }
}

async fn cancel_job(State(state): State<AppState>, AxumPath(id): AxumPath<String>) -> Response {
    match state.jobs.cancel_job(&id) {
        Ok(()) => Json(serde_json::json!({ "cancelled": true })).into_response(),
        Err(e) => err_resp(StatusCode::NOT_FOUND, e.to_string()),
    }
}

async fn download_result(State(state): State<AppState>, AxumPath(id): AxumPath<String>) -> Response {
    match state.jobs.take_result(&id) {
        Ok((bytes, mime)) => ([(header::CONTENT_TYPE, mime)], bytes).into_response(),
        Err(e) => err_resp(StatusCode::NOT_FOUND, e.to_string()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use axum::body::Body;
    use axum::http::Request;
    use tower::ServiceExt;

    #[tokio::test]
    async fn health_hardware_and_models_endpoints() {
        let state = AppState {
            jobs: JobManager::new(),
            models_dir: PathBuf::from("../../models"),
            manifest_path: PathBuf::from("../../models/manifest.json"),
        };
        let app = build_router(state);

        let resp = app
            .clone()
            .oneshot(Request::builder().uri("/api/health").body(Body::empty()).unwrap())
            .await
            .unwrap();
        assert_eq!(resp.status(), StatusCode::OK);

        let resp_models = app
            .clone()
            .oneshot(Request::builder().uri("/api/models").body(Body::empty()).unwrap())
            .await
            .unwrap();
        assert_eq!(resp_models.status(), StatusCode::OK);

        let resp_hw = app
            .oneshot(Request::builder().uri("/api/hardware").body(Body::empty()).unwrap())
            .await
            .unwrap();
        assert_eq!(resp_hw.status(), StatusCode::OK);
    }
}
