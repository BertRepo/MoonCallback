use std::env;
use std::path::PathBuf;

fn main() {
    println!("cargo:rerun-if-env-changed=MOONCALLBACK_LIB_DIR");
    let dir = PathBuf::from(
        env::var_os("MOONCALLBACK_LIB_DIR")
            .expect("Set MOONCALLBACK_LIB_DIR to the installed ABI v2 static library directory"),
    );
    let archive = if env::var("CARGO_CFG_TARGET_ENV").unwrap() == "msvc" {
        "mooncallback.lib"
    } else {
        "libmooncallback.a"
    };
    let path = dir.join(archive);
    assert!(
        dir.is_absolute() && path.is_file(),
        "Expected absolute path to {}",
        path.display()
    );
    println!("cargo:rerun-if-changed={}", path.display());
    println!("cargo:rustc-link-search=native={}", dir.display());
    println!("cargo:rustc-link-lib=static=mooncallback");
    if env::var_os("CARGO_CFG_UNIX").is_some() {
        println!("cargo:rustc-link-lib=pthread");
    }
}
