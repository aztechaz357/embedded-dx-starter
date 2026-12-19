//! メモリの配置（memory.x）と、cortex-m-rt のリンカスクリプト（link.x）をリンカに渡す

fn main() {
    let dir = std::env::var("CARGO_MANIFEST_DIR").unwrap_or_default();
    // firmware_tune からも使うので、firmware のフォルダを名前で指定する
    println!("cargo:rustc-link-search={dir}/../firmware");
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("none") {
        println!("cargo:rustc-link-arg-bins=-Tlink.x");
    }
    println!("cargo:rerun-if-changed={dir}/../firmware/memory.x");
}
