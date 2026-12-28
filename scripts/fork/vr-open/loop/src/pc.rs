// The PC half without SteamVR: ALVR's own connection, gaze and encoder code, fed with a sliding test picture.
// What is here stands in for ALVR's server_openvr/src/lib.rs, which needs SteamVR around it.
//
//   pc <adapter> <h264|hevc|av1> <fixed|gaze> <mbit> <out.json>
//
// Runs until the headset leaves. <out.json> says how far the picture had slid in each frame.
//
// PYTHIA_HEADSET=<address>: a headset somewhere else than on this PC (Pythia in a simulator, or a real one).
// PYTHIA_ROOM=1: not the sliding picture but a room, drawn for where the head is, with the hands in it. What
// the hands press is printed.

#[allow(dead_code)]
#[path = "../../src/alvr-loop/alvr/server_openvr/src/foveated_encoding.rs"]
mod foveated_encoding;

use alvr_common::{
    HAND_LEFT_ID, HAND_RIGHT_ID, HEAD_ID, Pose, ViewParams,
    glam::{Quat, Vec3},
    parking_lot::Mutex,
};
use alvr_packets::ButtonValue;
use alvr_server_core::{ServerCoreContext, ServerCoreEvent};
use alvr_session::CodecType;
use foveated_encoding::EyeTrackedFoveation;
use std::{
    collections::VecDeque,
    env,
    ffi::{CStr, CString, c_char},
    fs,
    path::Path,
    sync::{
        LazyLock, OnceLock,
        atomic::{AtomicBool, Ordering},
    },
    thread,
    time::{Duration, Instant},
};

const PICTURE: &str = "D:/Pythia-VR-open/bench/picture.rgba";
const PICTURE_SIZE: (i32, i32) = (3072, 2400);
const SHADERS: &str = "D:/Pythia-VR-open/src/alvr-loop/alvr/server_openvr/cpp/platform/win32";
const HISTORY: usize = 360;

#[repr(C)]
#[derive(Default, Clone, Copy)]
struct Foveation {
    encoded_view_resolution: [u32; 2],
    view_ratio: [f32; 2],
    center_size: [f32; 2],
    center_shifts: [[f32; 2]; 2],
    edge_ratio: [f32; 2],
}
#[repr(C)]
struct PcStart {
    adapter: i32,
    codec: i32,
    eye: [u32; 2],
    fps: f32,
    foveated: bool,
    foveation: Foveation,
    shaders: *const c_char,
    picture: *const c_char,
    picture_size: [i32; 2],
}
#[repr(C)]
#[derive(Default, Clone, Copy)]
struct RoomEye {
    eye: [f32; 4],
    turn: [f32; 4],
    /// Slopes: left, right, up, down.
    fov: [f32; 4],
    mark: [f32; 4],
    hand: [[f32; 4]; 2],
    along: [[f32; 4]; 2],
}
#[repr(C)]
pub struct FfiFoveationCenters {
    valid: bool,
    centers: [[f32; 2]; 2],
}
#[repr(C)]
pub struct FfiDynamicEncoderParams {
    updated: u32,
    bitrate_bps: u64,
    framerate: f32,
}
unsafe extern "C" {
    fn pc_start(p: *const PcStart, device: *mut c_char, len: i32) -> bool;
    fn pc_frame(timestamp_ns: u64, slide: i32);
    fn pc_room(timestamp_ns: u64, eyes: *const RoomEye) -> bool;
    fn pc_stop();
    fn RequestIDR();
}

static CORE: OnceLock<ServerCoreContext> = OnceLock::new();
static GAZE: Mutex<Option<EyeTrackedFoveation>> = Mutex::new(None);
static HEAD_POSES: Mutex<VecDeque<(Duration, Pose)>> = Mutex::new(VecDeque::new());
static CENTERS: Mutex<VecDeque<(Duration, [[f32; 2]; 2])>> = Mutex::new(VecDeque::new());
/// Left and right: the grip as sent, and how far the trigger is pulled.
static HANDS: Mutex<[Option<Pose>; 2]> = Mutex::new([None; 2]);
static TRIGGERS: Mutex<[f32; 2]> = Mutex::new([0.0; 2]);
static VIEWS: Mutex<[ViewParams; 2]> = Mutex::new([ViewParams::DUMMY; 2]);
static ENCODER: Mutex<String> = Mutex::new(String::new());
static ENCODE_MS: LazyLock<Mutex<Vec<(u64, Instant, f64)>>> = LazyLock::new(Default::default);

// ---- What ALVR's C++ asks of its Rust half (the same answers as server_openvr/src/lib.rs) ----

fn text(s: *const c_char) -> String {
    unsafe { CStr::from_ptr(s) }.to_string_lossy().trim_end().to_owned()
}
#[unsafe(no_mangle)]
extern "C" fn LogError(s: *const c_char) {
    alvr_common::error!("{}", text(s));
}
#[unsafe(no_mangle)]
extern "C" fn LogWarn(s: *const c_char) {
    alvr_common::warn!("{}", text(s));
}
#[unsafe(no_mangle)]
extern "C" fn LogInfo(s: *const c_char) {
    alvr_common::info!("{}", text(s));
}
#[unsafe(no_mangle)]
extern "C" fn LogDebug(s: *const c_char) {
    if let Some(name) = text(s).strip_prefix("Try to use ") {
        *ENCODER.lock() = name.trim_end_matches('.').to_owned();
    }
}
#[unsafe(no_mangle)]
extern "C" fn LogEncoder(_: *const c_char) {}
#[unsafe(no_mangle)]
extern "C" fn LogPeriodically(_: *const c_char, _: *const c_char) {}
#[unsafe(no_mangle)]
extern "C" fn ReportPresent(timestamp_ns: u64, offset_ns: u64) {
    if let Some(core) = CORE.get() {
        core.report_present(Duration::from_nanos(timestamp_ns), Duration::from_nanos(offset_ns));
    }
}
#[unsafe(no_mangle)]
extern "C" fn ReportComposed(timestamp_ns: u64, offset_ns: u64) {
    if let Some(core) = CORE.get() {
        core.report_composed(Duration::from_nanos(timestamp_ns), Duration::from_nanos(offset_ns));
    }
}
#[unsafe(no_mangle)]
extern "C" fn GetDynamicEncoderParams() -> FfiDynamicEncoderParams {
    match CORE.get().and_then(|c| c.get_dynamic_encoder_params()) {
        Some(p) => FfiDynamicEncoderParams { updated: 1, bitrate_bps: p.bitrate_bps as u64, framerate: p.framerate },
        None => FfiDynamicEncoderParams { updated: 0, bitrate_bps: 0, framerate: 0.0 },
    }
}
#[unsafe(no_mangle)]
extern "C" fn GetEyeTrackedFoveationCenters(timestamp_ns: u64) -> FfiFoveationCenters {
    let centers = GAZE.lock().as_ref().and_then(|f| f.centers(Duration::from_nanos(timestamp_ns)));
    FfiFoveationCenters { valid: centers.is_some(), centers: centers.unwrap_or_default() }
}
#[unsafe(no_mangle)]
extern "C" fn ReportEncoderFoveationCenters(timestamp_ns: u64, lx: f32, ly: f32, rx: f32, ry: f32) {
    let mut queue = CENTERS.lock();
    queue.push_back((Duration::from_nanos(timestamp_ns), [[lx, ly], [rx, ry]]));
    while queue.len() > HISTORY {
        queue.pop_front();
    }
}
#[unsafe(no_mangle)]
extern "C" fn SetVideoConfigNals(buf: *const u8, len: i32, codec: i32) {
    let codec = match codec {
        0 => CodecType::H264,
        1 => CodecType::Hevc,
        _ => CodecType::AV1,
    };
    let config = if len > 0 { unsafe { std::slice::from_raw_parts(buf, len as usize) }.to_vec() } else { vec![] };
    if let Some(core) = CORE.get() {
        core.set_video_config_nals(config, codec);
    }
}
#[unsafe(no_mangle)]
extern "C" fn VideoSend(timestamp_ns: u64, buf: *mut u8, len: i32, is_idr: bool) {
    if let Some(entry) = ENCODE_MS.lock().iter_mut().rev().find(|e| e.0 == timestamp_ns) {
        entry.2 = entry.1.elapsed().as_secs_f64() * 1000.0;
    }
    let timestamp = Duration::from_nanos(timestamp_ns);
    let Some(core) = CORE.get() else { return };
    let Some(head) = HEAD_POSES.lock().iter().find_map(|(ts, pose)| (*ts == timestamp).then_some(*pose)) else {
        return;
    };
    let views = *VIEWS.lock();
    let global = [0, 1].map(|i| ViewParams { pose: head * views[i].pose, fov: views[i].fov });
    let centers = CENTERS.lock().iter().rev().find_map(|(ts, c)| (*ts == timestamp).then_some(*c));
    let data = unsafe { std::slice::from_raw_parts(buf, len as usize) }.to_vec();
    core.send_video_nal(timestamp, global, centers, is_idr, data);
}

/// ALVR's settings file, with what this test needs changed from the defaults.
fn write_session(dir: &Path, codec: &str, gaze: bool, mbit: u64) {
    let layout = alvr_filesystem::Layout::new(dir);
    let mut session = serde_json::to_value(alvr_session::SessionConfig::default()).unwrap();
    session["client_connections"]["headset.local."] = serde_json::json!({
        "display_name": "Stand-in headset", "current_ip": null, "trusted": true,
        "manual_ips": [env::var("PYTHIA_HEADSET").unwrap_or("127.0.0.1".into())],
        "connection_state": "Disconnected"
    });
    // Already "restarted for these settings": there is no SteamVR here to restart. ALVR compares a hash, so the
    // first run of a set of settings still ends in a restart, and this program is then simply started again.
    if let Ok(old) = fs::read_to_string(layout.session())
        && let Ok(old) = serde_json::from_str::<serde_json::Value>(&old)
    {
        session["restart_settings_hash"] = old["restart_settings_hash"].clone();
        session["steamvr_hmd_init_config"] = old["steamvr_hmd_init_config"].clone();
    }
    let s = &mut session["session_settings"];
    let mut set = |path: &str, value: serde_json::Value| {
        let at = s.pointer_mut(path).unwrap_or_else(|| panic!("no setting {path}"));
        *at = value;
    };
    set("/audio/game_audio/enabled", false.into());
    set("/audio/microphone/enabled", false.into());
    set("/connection/client_discovery/enabled", false.into());
    // Hand on nothing until a whole picture has come, and again after a loss.
    set("/connection/avoid_video_glitching", true.into());
    set("/video/preferred_codec/variant", match codec { "h264" => "H264", "hevc" => "Hevc", _ => "AV1" }.into());
    set("/video/transcoding_view_resolution/variant", "Scale".into());
    set("/video/transcoding_view_resolution/Scale", 1.0.into());
    set("/video/emulated_headset_view_resolution/variant", "Scale".into());
    set("/video/emulated_headset_view_resolution/Scale", 1.0.into());
    set("/video/preferred_fps", 90.0.into());
    set("/video/bitrate/mode/variant", "ConstantMbps".into());
    set("/video/bitrate/mode/ConstantMbps", mbit.into());
    set("/headset/face_tracking/enabled", gaze.into());
    set("/headset/face_tracking/content/sink/eye_tracked_foveated_encoding", gaze.into());
    set("/headset/face_tracking/content/sink/social_presence/enabled", false.into());
    fs::create_dir_all(layout.session().parent().unwrap()).unwrap();
    fs::write(layout.session(), serde_json::to_string_pretty(&session).unwrap()).unwrap();
}

/// The room as each eye sees it from this head.
fn draw_room(ns: u64, head: Pose) {
    let (views, hands, triggers) = (*VIEWS.lock(), *HANDS.lock(), *TRIGGERS.lock());
    let eyes = [0, 1].map(|i| {
        let pose = head * views[i].pose;
        let fov = views[i].fov;
        let mut eye = RoomEye {
            eye: pose.position.extend(0.0).to_array(),
            turn: pose.orientation.to_array(),
            fov: [fov.left.tan(), fov.right.tan(), fov.up.tan(), fov.down.tan()],
            mark: [if i == 0 { -0.3 } else { 0.3 }, 0.45, i as f32, 0.0],
            ..Default::default()
        };
        for (h, hand) in hands.iter().enumerate() {
            if let Some(hand) = hand {
                eye.hand[h] = hand.position.extend(1.0).to_array();
                eye.along[h] = (hand.orientation * Vec3::NEG_Z).extend(triggers[h]).to_array();
            }
        }
        eye
    });
    unsafe { pc_room(ns, eyes.as_ptr()) };
}

fn main() {
    env_logger::Builder::from_env(env_logger::Env::default().default_filter_or("warn")).init();
    let args: Vec<String> = env::args().collect();
    let [_, adapter, codec, mode, mbit, out] = &args[..] else {
        eprintln!("see the top of pc.rs");
        std::process::exit(2);
    };
    let (adapter, mbit): (i32, u64) = (adapter.parse().unwrap(), mbit.parse().unwrap());
    let dir = Path::new("D:/Pythia-VR-open/loop/run").join(format!("pc-{codec}-{mode}"));
    write_session(&dir, codec, mode == "gaze", mbit);
    alvr_server_core::initialize_environment(alvr_filesystem::Layout::new(&dir));

    let (core, events) = ServerCoreContext::new();
    core.start_connection();
    CORE.set(core).ok();
    let core = CORE.get().unwrap();

    static STREAMING: AtomicBool = AtomicBool::new(false);
    static NEWEST: Mutex<Option<Duration>> = Mutex::new(None);
    let slides: &'static Mutex<Vec<(u64, i32)>> = Box::leak(Box::default());
    let mut device = [0i8; 128];
    let mut frames = None;
    let give_up = Instant::now() + Duration::from_secs(15);
    let mut summary = serde_json::Value::Null;
    let room_wanted = env::var("PYTHIA_ROOM").is_ok();
    let began = Instant::now();

    restart_wanted(&dir);
    loop {
        // ALVR asks for a restart when the settings are new to it (see write_session).
        if frames.is_none() && restart_wanted(&dir) {
            std::process::exit(10);
        }
        let event = match events.recv_timeout(Duration::from_millis(200)) {
            Ok(event) => event,
            Err(_) if frames.is_none() && Instant::now() > give_up => {
                eprintln!("no headset came");
                std::process::exit(5);
            }
            Err(_) => continue,
        };
        match event {
            ServerCoreEvent::ClientConnected(config) => {
                let f = config.foveated_encoding.unwrap_or_default();
                let foveation = Foveation {
                    encoded_view_resolution: f.encoded_view_resolution,
                    view_ratio: f.view_ratio,
                    center_size: f.center_size,
                    center_shifts: f.center_shifts,
                    edge_ratio: f.edge_ratio,
                };
                let foveated = config.foveated_encoding.is_some();
                let eye = config.transcoding_view_resolution;
                if mode == "gaze"
                    && let Some(params) = config.foveated_encoding
                {
                    *GAZE.lock() = Some(EyeTrackedFoveation::new(params, eye));
                }
                let (shaders, picture) = (CString::new(SHADERS).unwrap(), CString::new(PICTURE).unwrap());
                let start = PcStart {
                    adapter,
                    codec: config.codec as i32,
                    eye: [eye.x, eye.y],
                    fps: config.refresh_rate,
                    foveated,
                    foveation,
                    shaders: shaders.as_ptr(),
                    picture: picture.as_ptr(),
                    picture_size: [PICTURE_SIZE.0, PICTURE_SIZE.1],
                };
                if !unsafe { pc_start(&start, device.as_mut_ptr(), device.len() as i32) } {
                    eprintln!("the encoder did not start");
                    std::process::exit(4);
                }
                let encoded = if foveated { f.encoded_view_resolution } else { [eye.x, eye.y] };
                summary = serde_json::json!({
                    "device": text(device.as_ptr()), "encoder": ENCODER.lock().clone(), "codec": codec, "foveated": foveated,
                    "failure": "", "eye": [eye.x, eye.y], "in": [PICTURE_SIZE.0, PICTURE_SIZE.1], "mbit": mbit,
                    "encoded_eye": encoded, "view_ratio": f.view_ratio, "center_size": f.center_size, "edge_ratio": f.edge_ratio,
                });
                STREAMING.store(true, Ordering::SeqCst);
                // The game: a frame every 1/90 s, for the newest head position the headset has sent.
                let room = PICTURE_SIZE.0 - eye.x as i32;
                let pace = Duration::from_secs_f64(1.0 / config.refresh_rate as f64);
                frames = Some(thread::spawn(move || {
                    let (mut next, mut last, mut i) = (Instant::now(), Duration::ZERO, 0);
                    while STREAMING.load(Ordering::SeqCst) {
                        next += pace;
                        thread::sleep(next.saturating_duration_since(Instant::now()));
                        let Some(ts) = *NEWEST.lock() else { continue };
                        if ts == last {
                            continue;
                        }
                        last = ts;
                        let slide = if room > 0 { (i * 4) % room } else { 0 };
                        i += 1;
                        let ns = ts.as_nanos() as u64;
                        slides.lock().push((ns, slide));
                        ENCODE_MS.lock().push((ns, Instant::now(), 0.0));
                        ReportPresent(ns, 0);
                        ReportComposed(ns, 0);
                        if room_wanted {
                            let head = HEAD_POSES.lock().iter().rev().find_map(|(t, pose)| (*t == ts).then_some(*pose));
                            draw_room(ns, head.unwrap_or(Pose { orientation: Quat::IDENTITY, position: Vec3::ZERO }));
                        } else {
                            unsafe { pc_frame(ns, slide) };
                        }
                    }
                    unsafe { pc_stop() };
                }));
            }
            ServerCoreEvent::ClientDisconnected if frames.is_some() => break,
            ServerCoreEvent::LocalViewParams(views) => {
                *VIEWS.lock() = views;
                if room_wanted {
                    for v in &views {
                        println!("eye {:?} fov {:?}", v.pose, v.fov);
                    }
                }
                if let Some(gaze) = &mut *GAZE.lock() {
                    gaze.view_params = Some(views);
                }
            }
            ServerCoreEvent::Tracking { poll_timestamp } => {
                if let Some(gaze) = &mut *GAZE.lock() {
                    gaze.update(poll_timestamp, core.get_combined_eye_gaze(poll_timestamp), Instant::now());
                }
                // As the driver does: from where things are to where they will be when the picture is seen.
                let target = poll_timestamp + core.get_motion_to_photon_latency();
                *HANDS.lock() = [*HAND_LEFT_ID, *HAND_RIGHT_ID]
                    .map(|id| core.get_device_motion(id, poll_timestamp).map(|m| m.predict(poll_timestamp, target).pose));
                if let Some(motion) = core.get_device_motion(*HEAD_ID, poll_timestamp).map(|m| m.predict(poll_timestamp, target)) {
                    let mut poses = HEAD_POSES.lock();
                    poses.push_back((poll_timestamp, motion.pose));
                    while poses.len() > HISTORY {
                        poses.pop_front();
                    }
                    *NEWEST.lock() = Some(poll_timestamp);
                }
            }
            ServerCoreEvent::Buttons(entries) => {
                for entry in entries {
                    let name = alvr_common::BUTTON_INFO.get(&entry.path_id).map(|b| b.path).unwrap_or("unknown");
                    if let ButtonValue::Scalar(v) = entry.value {
                        for (h, side) in ["/left/", "/right/"].iter().enumerate() {
                            if name.contains(side) && name.ends_with("trigger/value") {
                                TRIGGERS.lock()[h] = v;
                            }
                        }
                    }
                    if room_wanted {
                        println!("{:7.2} {name} {:?}", began.elapsed().as_secs_f32(), entry.value);
                    }
                }
            }
            ServerCoreEvent::RequestIDR => unsafe { RequestIDR() },
            ServerCoreEvent::RestartPending | ServerCoreEvent::ShutdownPending => std::process::exit(10),
            _ => (),
        }
    }
    STREAMING.store(false, Ordering::SeqCst);
    frames.unwrap().join().ok();
    summary["slides"] = serde_json::json!(slides.lock().iter().map(|(ts, s)| (ts.to_string(), *s)).collect::<std::collections::BTreeMap<_, _>>());
    summary["encode_ms"] = serde_json::json!(ENCODE_MS.lock().iter().map(|(ts, _, ms)| (ts.to_string(), *ms)).collect::<std::collections::BTreeMap<_, _>>());
    fs::write(out, summary.to_string()).unwrap();
    // The connection threads are still winding down; nothing is left to save.
    std::process::exit(0);
}

fn restart_wanted(dir: &Path) -> bool {
    static AT_START: OnceLock<Option<u64>> = OnceLock::new();
    let now = fs::read_to_string(alvr_filesystem::Layout::new(dir).session())
        .ok()
        .and_then(|s| serde_json::from_str::<serde_json::Value>(&s).ok())
        .and_then(|v| v["restart_settings_hash"].as_u64());
    *AT_START.get_or_init(|| now) != now
}
