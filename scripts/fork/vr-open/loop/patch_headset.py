"""Changes to ALVR's headset library so that it builds for Vision Pro (src/alvr-headset).
Its OpenGL drawing, which only Android uses, goes behind the switch `opengl`: Pythia draws with Apple's own
system. Three libraries it uses for sound are told that Vision Pro is like iPhone (patched/)."""
import pathlib
import re

ROOT = pathlib.Path(r"D:\Pythia-VR-open\src\alvr-headset")
api = ROOT / "alvr/client_core/src/c_api.rs"
s = api.read_text(encoding="utf-8")
if "mod opengl_api" not in s:
    start = s.index("thread_local! {\n    static GRAPHICS_CONTEXT")
    end = s.index("pub extern \"C\" fn alvr_create_decoder(")
    end = s.rindex("\n// ", 0, end) if "\n// " in s[start:end] else s.rindex("\n}\n", 0, end) + 3
    block = s[start:end]
    use = re.search(r"use alvr_graphics::\{.*?\};\n", s, re.S).group(0)
    s = s[:start] + '#[cfg(feature = "opengl")]\nmod opengl_api {\n' + "use super::*;\n" + use + block + "}\n" + s[end:]
    s = s.replace(use, "", 1)
    api.write_text(s, encoding="utf-8", newline="\n")
toml = ROOT / "alvr/client_core/Cargo.toml"
t = toml.read_text(encoding="utf-8")
if "opengl" not in t:
    t = t.replace("alvr_graphics.workspace = true", "alvr_graphics = { workspace = true, optional = true }")
    t = t.replace('default = ["link-stdcpp-shared"]', 'opengl = ["dep:alvr_graphics"]\ndefault = ["link-stdcpp-shared", "opengl"]')
    toml.write_text(t, encoding="utf-8", newline="\n")
for name in ("coreaudio-rs", "cpal", "mach2"):
    lib = ROOT.parent.parent / "patched" / name
    for f in [lib / "Cargo.toml", *lib.glob("src/**/*.rs")]:
        text = f.read_text(encoding="utf-8")
        if 'target_os = "ios"' in text and "visionos" not in text:
            text = text.replace('target_os = "ios"', 'any(target_os = "ios", target_os = "visionos")')
            f.write_text(text, encoding="utf-8", newline="\n")
root = ROOT / "Cargo.toml"
r = root.read_text(encoding="utf-8")
if "patch.crates-io" not in r:
    r += "\n[patch.crates-io]\n" + "".join(f'{n} = {{ path = "../../patched/{n}" }}\n' for n in ("coreaudio-rs", "cpal", "mach2"))
    root.write_text(r, encoding="utf-8", newline="\n")
