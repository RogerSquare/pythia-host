// ALVR's own picture code (composition, foveation, encoders) and src/pc_side.cpp, for the `pc` program.
use std::path::Path;

fn main() {
    let cpp = Path::new("../src/alvr-loop/alvr/server_openvr/cpp");
    let vpl = Path::new("../src/alvr-loop/deps/windows/libvpl/alvr_build");
    let win = cpp.join("platform/win32");
    let mut files: Vec<_> = ["ALVR-common/exception.cpp", "alvr_server/Logger.cpp", "alvr_server/driverlog.cpp",
        "alvr_server/IDRScheduler.cpp", "alvr_server/NalParsing.cpp", "shared/threadtools.cpp"]
        .iter().map(|f| cpp.join(f)).collect();
    files.extend(["CEncoder.cpp", "FFR.cpp", "FrameRender.cpp", "NvEncoder.cpp", "NvEncoderD3D11.cpp", "VideoEncoder.cpp",
        "VideoEncoderAMF.cpp", "VideoEncoderNVENC.cpp", "VideoEncoderVPL.cpp", "shared/d3drender.cpp"]
        .iter().map(|f| win.join(f)));
    for dir in [win.join("d3d-render-utils"), cpp.join("shared/amf/public/common"), cpp.join("shared/amf/public/common/Windows")] {
        files.extend(dir.read_dir().unwrap().map(|e| e.unwrap().path()).filter(|p| p.extension().is_some_and(|e| e == "cpp")));
    }
    files.push("src/pc_side.cpp".into());
    cc::Build::new().cpp(true).std("c++17").warnings(false).debug(false).flag("/permissive-").flag("/EHsc").files(files)
        .define("NOMINMAX", None).define("_WINSOCKAPI_", None).define("_MBCS", None).define("_MT", None).define("ONEVPL_EXPERIMENTAL", None)
        .include("../src/alvr-loop/openvr/headers").include(cpp).include(cpp.join("alvr_server")).include(&win)
        .include(vpl.join("include")).include("../shim").compile("pc_side");
    println!("cargo:rustc-link-search=native={}", vpl.join("lib").canonicalize().unwrap().display().to_string().trim_start_matches(r"\\?\"));
    for lib in ["vpl", "d3d11", "dxgi", "d3dcompiler", "winmm", "advapi32", "ole32", "user32", "gdi32", "shell32", "ws2_32"] {
        println!("cargo:rustc-link-lib={lib}");
    }
    println!("cargo:rerun-if-changed=src/pc_side.cpp");
    println!("cargo:rerun-if-changed=build.rs");
}
