// A stand-in headset that keeps what it is sent. It uses ALVR's own headset library, the one Pythia would use.
// Its eyes rest on a spot for a while and then jump to another, as eyes do.
//
//   headset <seconds> <out>
//
// Writes <out>.bin (the video) and <out>.json (for each frame: the sharp area's place that came with it, where
// the eyes were when it arrived, and how old the head position in it was).
//
// PYTHIA_HEADSET_WAIT: seconds to wait for the PC half (15). PYTHIA_HEADSET_TURN=1: the head turns from side to side.

use alvr_client_core::{ClientCapabilities, ClientCoreContext, ClientCoreEvent};
use alvr_common::{
    DeviceMotion, Fov, HEAD_ID, Pose, ViewParams,
    glam::{Quat, UVec2, Vec3},
    parking_lot::Mutex,
};
use alvr_packets::{FaceData, TrackingData};
use std::{
    env, fs,
    io::Write,
    sync::{
        Arc,
        atomic::{AtomicBool, Ordering},
    },
    thread,
    time::{Duration, Instant},
};

const EYE: UVec2 = UVec2::new(2560, 2400);
const REST: Duration = Duration::from_millis(400);

fn views() -> [ViewParams; 2] {
    // About a headset's: each eye sees further out than in.
    let eye = |x: f32, left: f32, right: f32| ViewParams {
        pose: Pose { orientation: Quat::IDENTITY, position: Vec3::new(x, 0.0, 0.0) },
        fov: Fov { left, right, up: 0.75, down: -0.8 },
    };
    [eye(-0.032, -0.9, 0.7), eye(0.032, -0.7, 0.9)]
}

/// Where the eyes look at a moment: right and up, as tangents.
fn look(at: Duration) -> [f32; 2] {
    const SPOTS: [[f32; 2]; 6] = [[0.0, 0.0], [0.42, 0.25], [-0.4, 0.3], [-0.35, -0.4], [0.38, -0.35], [0.1, 0.45]];
    SPOTS[(at.as_millis() / REST.as_millis()) as usize % SPOTS.len()]
}

/// That direction in the left eye's picture, from 0 to 1, right and down.
fn in_left_eye(look: [f32; 2]) -> [f32; 2] {
    let fov = views()[0].fov;
    let (l, r, u, d) = (fov.left.tan(), fov.right.tan(), fov.up.tan(), fov.down.tan());
    [(look[0] - l) / (r - l), (u - look[1]) / (u - d)]
}

struct Kept {
    video: fs::File,
    frames: Vec<serde_json::Value>,
}

fn main() {
    env_logger::Builder::from_env(env_logger::Env::default().default_filter_or("error")).init();
    let args: Vec<String> = env::args().collect();
    let [_, seconds, out] = &args[..] else {
        eprintln!("see the top of headset.rs");
        std::process::exit(2);
    };
    let seconds: f32 = seconds.parse().unwrap();
    let dir = env::var("PYTHIA_HEADSET_DIR").expect("PYTHIA_HEADSET_DIR");
    fs::create_dir_all(&dir).unwrap();
    // The name the PC half trusts (write_session in pc.rs).
    fs::write(
        format!("{dir}/session.json"),
        serde_json::json!({ "hostname": "headset.local.", "protocol_id": alvr_common::protocol_id() }).to_string(),
    )
    .unwrap();

    let capabilities = ClientCapabilities {
        platform: alvr_system_info::platform(None, None),
        default_view_resolution: EYE,
        max_view_resolution: EYE,
        refresh_rates: vec![90.0],
        foveated_encoding: true,
        encoder_high_profile: true,
        encoder_10_bits: false,
        encoder_av1: true,
        prefer_10bit: false,
        preferred_encoding_gamma: 1.0,
        prefer_hdr: false,
    };
    let context = Arc::new(ClientCoreContext::new(capabilities, vec![]));
    context.resume();

    let origin = Instant::now();
    let kept = Arc::new(Mutex::new(Kept { video: fs::File::create(format!("{out}.bin")).unwrap(), frames: vec![] }));
    let streaming = Arc::new(AtomicBool::new(false));
    let mut tracking = None;
    let wait = env::var("PYTHIA_HEADSET_WAIT").ok().and_then(|s| s.parse().ok()).unwrap_or(15);
    let turns = env::var("PYTHIA_HEADSET_TURN").is_ok_and(|s| s == "1");
    let mut end = origin + Duration::from_secs(wait);
    let mut told = String::new();
    let mut configured = false;

    while Instant::now() < end {
        while let Some(event) = context.poll_event() {
            match event {
                ClientCoreEvent::UpdateHudMessage(m) => told = m,
                ClientCoreEvent::StreamingStarted(config) => {
                    println!("streaming, {} at {}", config.negotiated_config.view_resolution, config.negotiated_config.refresh_rate_hint);
                    end = Instant::now() + Duration::from_secs_f32(seconds);
                    streaming.store(true, Ordering::SeqCst);
                    let (context, streaming) = (Arc::clone(&context), Arc::clone(&streaming));
                    tracking = Some(thread::spawn(move || {
                        context.send_view_params(views());
                        context.send_proximity_state(true);
                        let mut next = Instant::now();
                        while streaming.load(Ordering::SeqCst) {
                            let now = origin.elapsed();
                            let [x, y] = look(now);
                            // 25 degrees to each side, there and back in 6 s.
                            let yaw = if turns { 0.436 * (now.as_secs_f32() * std::f32::consts::TAU / 6.0).sin() } else { 0.0 };
                            context.send_tracking(TrackingData {
                                poll_timestamp: now,
                                device_motions: vec![(
                                    *HEAD_ID,
                                    DeviceMotion {
                                        pose: Pose { orientation: Quat::from_rotation_y(yaw), position: Vec3::new(0.0, 1.6, 0.0) },
                                        linear_velocity: Vec3::ZERO,
                                        angular_velocity: Vec3::ZERO,
                                    },
                                )],
                                hand_skeletons: [None, None],
                                face: FaceData {
                                    eyes_combined: Some(Quat::from_rotation_arc(Vec3::NEG_Z, Vec3::new(x, y, -1.0).normalize())),
                                    ..Default::default()
                                },
                                body: None,
                            });
                            next += Duration::from_secs_f32(1.0 / 270.0);
                            thread::sleep(next.saturating_duration_since(Instant::now()));
                        }
                    }));
                }
                ClientCoreEvent::DecoderConfig { config_nal, .. } if !configured => {
                    configured = true;
                    kept.lock().video.write_all(&config_nal).unwrap();
                    let (kept, for_frames) = (Arc::clone(&kept), Arc::clone(&context));
                    context.set_decoder_input_callback(Box::new(move |timestamp, nal| {
                        let now = origin.elapsed();
                        for_frames.report_frame_decoded(timestamp);
                        let place = for_frames.report_compositor_start(timestamp).and_then(|m| m.foveation_center_shifts);
                        for_frames.report_submit(timestamp, Duration::ZERO);
                        let mut kept = kept.lock();
                        kept.video.write_all(nal).unwrap();
                        kept.frames.push(serde_json::json!({
                            "ts": timestamp.as_nanos().to_string(), "centres": place, "bytes": nal.len(),
                            "ms": (now.saturating_sub(timestamp)).as_secs_f64() * 1000.0, "at": now.as_secs_f64() * 1000.0,
                            "look": in_left_eye(look(now)),
                        }));
                        true
                    }));
                }
                ClientCoreEvent::StreamingStopped => streaming.store(false, Ordering::SeqCst),
                _ => (),
            }
        }
        thread::sleep(Duration::from_millis(2));
    }
    streaming.store(false, Ordering::SeqCst);
    if let Some(t) = tracking {
        t.join().ok();
    }
    context.pause();
    let kept = kept.lock();
    fs::write(format!("{out}.json"), serde_json::json!({ "rest_ms": REST.as_millis() as u64, "frames": kept.frames }).to_string()).unwrap();
    println!("{} frames kept", kept.frames.len());
    if kept.frames.is_empty() {
        println!("last message: {told}");
    }
    std::process::exit(if kept.frames.is_empty() { 1 } else { 0 });
}
