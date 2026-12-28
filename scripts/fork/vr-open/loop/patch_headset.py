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


# ---- What only Vision Pro needs ----

def swap(path, old, new):
    text = path.read_text(encoding="utf-8")
    if new in text:
        return
    assert text.count(old) == 1, f"{path.name}: {old[:50]!r} is there {text.count(old)} times"
    path.write_text(text.replace(old, new), encoding="utf-8", newline="\n")

core = ROOT / "alvr/client_core/src"
# The library tells the PC how a microphone here would sound, and opens it for that, sound from here wanted or
# not. On Vision Pro that asks the wearer for the microphone, and ends the app if it has not said what for.
swap(core / "connection.rs",
     """    let microphone_sample_rate =
        alvr_audio::input_sample_rate(&alvr_audio::new_input(None).to_con()?).to_con()?;
""",
     """    #[cfg(target_os = "visionos")]
    let microphone_sample_rate = 48000;
    #[cfg(not(target_os = "visionos"))]
    let microphone_sample_rate =
        alvr_audio::input_sample_rate(&alvr_audio::new_input(None).to_con()?).to_con()?;
""")
# The PC is told where the headset is by the headset's own request, so nothing is called out over the network
# (which Apple also only lets an app do that has asked them for it).
swap(core / "connection.rs", "        let announcer_socket = AnnouncerSocket::new(&config.hostname).to_con()?;\n",
     """        #[cfg(not(target_os = "visionos"))]
        let announcer_socket = AnnouncerSocket::new(&config.hostname).to_con()?;
        #[cfg(target_os = "visionos")]
        let _ = config;
""")
swap(core / "connection.rs", "            announcer_socket.announce().ok();\n",
     """            #[cfg(not(target_os = "visionos"))]
            announcer_socket.announce().ok();
""")
# Its name and its version, which it keeps in a file: an app here may not write where it would.
swap(core / "storage.rs", "    pub fn load() -> Self {\n",
     """    #[cfg(target_os = "visionos")]
    pub fn load() -> Self {
        Self {
            hostname: "pythia.client.local.".into(),
            protocol_id: alvr_common::protocol_id(),
        }
    }

    #[cfg(not(target_os = "visionos"))]
    pub fn load() -> Self {
""")
swap(core / "storage.rs", "    pub fn store(&self) {\n",
     """    #[cfg(target_os = "visionos")]
    pub fn store(&self) {}

    #[cfg(not(target_os = "visionos"))]
    pub fn store(&self) {
""")
# SteamVR holds a game back while it thinks nobody wears the headset; the C interface has no word for that.
swap(api, """#[unsafe(no_mangle)]
pub extern "C" fn alvr_send_battery(""", """#[unsafe(no_mangle)]
pub extern "C" fn alvr_send_proximity(headset_is_worn: bool) {
    if let Some(context) = &*CLIENT_CORE_CONTEXT.lock() {
        context.send_proximity_state(headset_is_worn);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn alvr_send_battery(""")
