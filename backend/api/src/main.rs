use nie_api::{build_router, AppState};
use nie_jobs::JobManager;
use std::path::PathBuf;
use tracing_subscriber::EnvFilter;

#[tokio::main]
async fn main() {
    tracing_subscriber::fmt()
        .with_env_filter(EnvFilter::from_default_env().add_directive("info".parse().unwrap()))
        .init();

    let state = AppState {
        jobs: JobManager::new(),
        models_dir: PathBuf::from("models"),
        manifest_path: PathBuf::from("models/manifest.json"),
    };

    let addr = std::env::var("NIE_BIND_ADDR").unwrap_or_else(|_| "127.0.0.1:8787".to_string());
    let listener = tokio::net::TcpListener::bind(&addr).await.expect("bind failed");
    tracing::info!("Natural Image Enhancer API listening on http://{addr}");
    axum::serve(listener, build_router(state)).await.expect("server error");
}
