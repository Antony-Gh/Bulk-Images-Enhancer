use std::env;
use std::path::PathBuf;
use std::process::Command;

fn main() {
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let repo_root = manifest_dir
        .parent()
        .and_then(|p| p.parent())
        .and_then(|p| p.parent())
        .expect("Failed to locate repo root")
        .to_path_buf();

    println!("cargo:rerun-if-changed={}", repo_root.join("CMakeLists.txt").display());
    println!("cargo:rerun-if-changed={}", repo_root.join("engine").display());

    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    let build_dir = out_dir.join("nie_cmake_build");

    let mut cfg = Command::new("cmake");
    cfg.arg("-S")
        .arg(&repo_root)
        .arg("-B")
        .arg(&build_dir)
        .arg("-DNIE_BUILD_TESTS=OFF")
        .arg("-DNIE_BUILD_BENCHMARKS=OFF")
        .arg("-DNIE_BUILD_SHARED=OFF")
        .arg("-DCMAKE_BUILD_TYPE=Release");

    let target = env::var("TARGET").unwrap_or_default();
    if target.contains("windows-gnu") {
        cfg.arg("-G").arg("Ninja")
            .arg("-DCMAKE_C_COMPILER=gcc")
            .arg("-DCMAKE_CXX_COMPILER=g++");
    }

    let status = cfg.status().expect("Failed to run cmake configure");
    assert!(status.success(), "CMake configure failed for nie_engine");

    let build_status = Command::new("cmake")
        .arg("--build")
        .arg(&build_dir)
        .arg("--config")
        .arg("Release")
        .status()
        .expect("Failed to run cmake build");
    assert!(build_status.success(), "CMake build failed for nie_engine");

    println!("cargo:rustc-link-search=native={}", build_dir.display());
    let release_dir = build_dir.join("Release");
    if release_dir.exists() {
        println!("cargo:rustc-link-search=native={}", release_dir.display());
    }
    println!("cargo:rustc-link-lib=static=nie_engine");

    if target.contains("windows-gnu") {
        println!("cargo:rustc-link-lib=dylib=stdc++");
        println!("cargo:rustc-link-lib=dylib=gomp");
        println!("cargo:rustc-link-lib=dylib=pthread");
    } else if target.contains("apple") {
        println!("cargo:rustc-link-lib=dylib=c++");
    } else if target.contains("linux") || target.contains("android") {
        println!("cargo:rustc-link-lib=dylib=stdc++");
        if !target.contains("android") {
            println!("cargo:rustc-link-lib=dylib=gomp");
        }
        println!("cargo:rustc-link-lib=dylib=dl");
        println!("cargo:rustc-link-lib=dylib=pthread");
    }
}
