use std::{env, path::PathBuf};

fn main() {
    println!("cargo:rerun-if-env-changed=ASCIICHAT_LIB_DIR");
    let directory = env::var_os("ASCIICHAT_LIB_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../build/lib"));
    let name = match env::var("CARGO_CFG_TARGET_OS").as_deref() {
        Ok("windows") => "asciichat.lib",
        Ok("macos") => "libasciichat.dylib",
        _ => "libasciichat.so",
    };
    let library = directory.join(name);
    assert!(
        library.is_file(),
        "Shared ascii-chat SDK library expected at {}. Build the ascii-chat-shared          CMake target or set ASCIICHAT_LIB_DIR to the matching SDK's library directory.",
        library.display()
    );
    println!("cargo:rerun-if-changed={}", library.display());
    println!("cargo:rustc-link-search=native={}", directory.display());
    println!("cargo:rustc-link-lib=dylib=asciichat");
}
