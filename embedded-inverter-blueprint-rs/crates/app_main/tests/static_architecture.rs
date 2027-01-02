//! アーキテクチャの静的な検査（SA-ARCH-01〜03。ソフトウェアを動かさないので、テストレベルとは分ける）: クレートの依存が、コンポーネント図の矢印だけになっていること
//!
//! Cargo は、`[dependencies]` に書いていないクレートの `use` をコンパイルエラーにする。
//! ここでは、その `[dependencies]` 自体が図から外れていないかを調べる（C 言語版の `check_layer_dependencies.cmake` に当たる）。
//!
//! ```mermaid
//! flowchart TB
//!     MAIN["main: app_main / firmware / firmware_tune"] --> APP["01_app"]
//!     MAIN --> MW["02_middleware"]
//!     MAIN --> HAL["03_hal*"]
//!     APP --> MW
//!     MW --> HAL
//!     HAL --> HW["04_hardware*"]
//!     APP --> LIB["library"]
//!     MW --> LIB
//!     HAL --> LIB
//! ```

use std::collections::BTreeMap;
use std::fs;
use std::path::Path;

/// 層（コンポーネント図の箱）
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum Layer {
    /// 組み立て側（`sim_inv` とファームウェア）
    Main,
    /// 組み立て側だけが使う部品（指令の解析）
    MainPart,
    /// 調整用のファームウェアだけが使う部品（設定値と変数の指令）
    TunePart,
    /// Application 層
    App,
    /// Middleware 層
    Middleware,
    /// HAL 層のインタフェース
    Hal,
    /// HAL 層の実装
    HalImpl,
    /// Hardware 層
    Hardware,
    /// 共通の部品
    Library,
}

impl Layer {
    /// `crates/` の中のフォルダ名から層を決める（どの層でもなければ `None`）
    fn of(dir: &str) -> Option<Self> {
        Some(match dir {
            "app_main" | "firmware" | "firmware_tune" => Self::Main,
            "command" => Self::MainPart,
            "tune" => Self::TunePart,
            "01_app" => Self::App,
            "02_middleware" => Self::Middleware,
            "03_hal" => Self::Hal,
            "library" => Self::Library,
            d if d.starts_with("03_hal_") => Self::HalImpl,
            d if d.starts_with("04_hardware_") => Self::Hardware,
            _ => return None,
        })
    }

    /// 使ってよい層
    const fn allowed(self) -> &'static [Self] {
        match self {
            Self::Main => &[
                Self::MainPart,
                Self::TunePart,
                Self::App,
                Self::Middleware,
                Self::Hal,
                Self::HalImpl,
            ],
            Self::TunePart => &[Self::App, Self::Middleware, Self::HalImpl],
            Self::App => &[Self::Middleware, Self::Library],
            Self::Middleware => &[Self::Hal, Self::Library],
            Self::HalImpl => &[Self::Hal, Self::HalImpl, Self::Hardware, Self::Library],
            Self::Hal | Self::MainPart | Self::Hardware | Self::Library => &[],
        }
    }
}

/// `Cargo.toml` の `[dependencies]` に書かれた (名前, 値) の列
fn dependencies(manifest: &str) -> Vec<(String, String)> {
    manifest
        .lines()
        .map(str::trim)
        .skip_while(|l| *l != "[dependencies]")
        .skip(1)
        .take_while(|l| !l.starts_with('['))
        .filter(|l| !l.starts_with('#'))
        .filter_map(|l| l.split_once('='))
        .map(|(name, value)| (name.trim().to_owned(), value.to_owned()))
        .collect()
}

/// `crates/` の全クレートの (フォルダ名, `Cargo.toml` の中身)
fn manifests() -> BTreeMap<String, String> {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("..");
    fs::read_dir(root)
        .unwrap()
        .map(|entry| entry.unwrap())
        .filter(|entry| entry.path().join("Cargo.toml").is_file())
        .map(|entry| {
            let text = fs::read_to_string(entry.path().join("Cargo.toml")).unwrap();
            (entry.file_name().into_string().unwrap(), text)
        })
        .collect()
}

/// SA-ARCH-01 クレートどうしの依存は、コンポーネント図の矢印だけにする
///
/// - **目的**: 下の層を飛ばす依存（Application 層 → HAL 層、main → Hardware 層など）と、上の層への依存が入らないことを確認する。
/// - **技法**: 全クレートの網羅
/// - **手順**:
///   1. `crates/` の全クレートの `Cargo.toml` から、`path` で指定した依存を読む
/// - **期待値**:
///   - どのクレートも、フォルダ名から層が決まる
///   - 依存先の層が、依存元の層から使ってよい層に入っている
///   - 6 つの層（main・Application・Middleware・HAL の実装・Hardware・Library）のクレートがすべてある
/// - **Verifies**: SPEC-ARCH-002
#[test]
fn crate_dependencies_follow_the_component_diagram() {
    let mut violations = Vec::new();
    let mut found = Vec::new();
    for (dir, manifest) in manifests() {
        let Some(layer) = Layer::of(&dir) else {
            violations.push(format!("{dir}: どの層のクレートか決まっていない"));
            continue;
        };
        found.push(layer);
        for (name, value) in dependencies(&manifest) {
            let Some((_, path)) = value.split_once("path = \"../") else {
                continue;
            };
            let target = path.split('"').next().unwrap();
            if !Layer::of(target).is_some_and(|t| layer.allowed().contains(&t)) {
                violations.push(format!("{dir} -> {name}（{target}）: 図にない依存"));
            }
        }
    }
    for layer in [
        Layer::Main,
        Layer::App,
        Layer::Middleware,
        Layer::HalImpl,
        Layer::Hardware,
        Layer::Library,
    ] {
        if !found.contains(&layer) {
            violations.push(format!("{layer:?} のクレートがない"));
        }
    }
    assert!(violations.is_empty(), "\n{}", violations.join("\n"));
}

/// SA-ARCH-03 設定値を変える指令の部品は、調整用のファームウェアだけが使う
///
/// - **目的**: 実機に書き込むファームウェアに、設定値を変える指令の処理が入らないことを確認する。
/// - **技法**: 全クレートの網羅
/// - **手順**:
///   1. `crates/` の全クレートの `Cargo.toml` から、`inv_tune` への依存を探す
/// - **期待値**:
///   - 依存しているのは `firmware_tune` だけ
/// - **Verifies**: SPEC-FW-015
#[test]
fn only_tuning_firmware_uses_tuning_commands() {
    let users: Vec<_> = manifests()
        .into_iter()
        .filter(|(_, manifest)| dependencies(manifest).iter().any(|(n, _)| n == "inv_tune"))
        .map(|(dir, _)| dir)
        .collect();
    assert_eq!(users, ["firmware_tune"]);
}

/// SA-ARCH-02 マイコンのレジスタと CPU の周辺回路のクレートは、Hardware 層だけが使う
///
/// - **目的**: main やほかの層が、HAL 層を通さずにレジスタを操作しないことを確認する。
/// - **技法**: 全クレートの網羅
/// - **手順**:
///   1. `crates/` の全クレートの `Cargo.toml` から、`stm32g4xx-hal` と `cortex-m` への依存を探す
/// - **期待値**:
///   - 依存しているのは Hardware 層のクレートだけ（起動処理の `cortex-m-rt` は main が使ってよい）
/// - **Verifies**: SPEC-ARCH-002
#[test]
fn only_hardware_layer_uses_register_crates() {
    let mut users = Vec::new();
    for (dir, manifest) in manifests() {
        for (name, _) in dependencies(&manifest) {
            if name == "stm32g4xx-hal" || name == "cortex-m" {
                users.push((dir.clone(), name));
            }
        }
    }
    assert!(!users.is_empty(), "レジスタのクレートを使う層がない");
    let outside: Vec<_> = users
        .iter()
        .filter(|(dir, _)| Layer::of(dir) != Some(Layer::Hardware))
        .collect();
    assert!(
        outside.is_empty(),
        "Hardware 層の外で使っている: {outside:?}"
    );
}
