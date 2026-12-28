// settings.exe <session.json>: reads the short settings file Pythia Host's tray app writes the way
// ALVR does when it starts, and says what came of it. A name ALVR does not know is dropped there
// without a word, so this is how a wrong one is found.
use alvr_common::ConnectionState;
use alvr_session::{BitrateMode, CodecType, ControllersEmulationMode, FrameSize, SessionConfig};

fn main() {
    let file = std::env::args().nth(1).expect("a file");
    let json = serde_json::from_str(&std::fs::read_to_string(file).unwrap()).unwrap();
    let mut session = SessionConfig::default();
    session.merge_from_json(&json).expect("settings ALVR can take");
    let settings = session.to_settings();
    let hmd = &session.steamvr_hmd_init_config;
    let same = |size: &FrameSize| {
        matches!(size, FrameSize::Absolute { width, height: Some(height) }
            if *width == hmd.eye_resolution_width && *height == hmd.eye_resolution_height)
    };
    let controllers = settings.headset.controllers.as_option().expect("controllers");
    let clients: Vec<_> = session.client_connections.values().collect();
    let checks = [
        ("one headset, trusted, by address", clients.len() == 1 && clients[0].trusted && clients[0].manual_ips.len() == 1
            && matches!(clients[0].connection_state, ConnectionState::Disconnected)),
        ("nobody else is looked for", settings.connection.client_discovery.as_option().is_none()),
        ("no half pictures", settings.connection.avoid_video_glitching),
        ("the first card", settings.video.adapter_index == 0),
        ("the headset's rate", settings.video.preferred_fps == hmd.refresh_rate as f32),
        ("the headset's size", same(&settings.video.transcoding_view_resolution)
            && same(&settings.video.emulated_headset_view_resolution)
            && hmd.target_eye_resolution_width == hmd.eye_resolution_width),
        ("HEVC", matches!(settings.video.preferred_codec, CodecType::Hevc)),
        ("100 Mbit/s", matches!(settings.video.bitrate.mode, BitrateMode::ConstantMbps(100))),
        ("squeezed edges", settings.video.foveated_encoding.as_option().is_some()),
        ("the PC's sound, its speakers left alone", settings.audio.game_audio.as_option().is_some_and(|a| !a.mute_when_streaming)
            && settings.audio.microphone.as_option().is_none()),
        ("Touch controllers, with their fingers", controllers.tracked && controllers.hand_tracking_interaction.as_option().is_none()
            && matches!(controllers.emulation_mode, ControllersEmulationMode::Quest2Touch)
            && controllers.hand_skeleton.as_option().is_some_and(|s| !s.steamvr_input_2_0)),
        ("held by the middle of the grip", [controllers.left_controller_position_offset, controllers.left_hand_tracking_position_offset]
            .iter().all(|o| *o == [0.0, -0.003, -0.097])
            && controllers.left_controller_rotation_offset == [0.0; 3] && controllers.left_hand_tracking_rotation_offset == [0.0; 3]),
    ];
    for (what, ok) in &checks {
        println!("{} {what}", if *ok { "ok  " } else { "FAIL" });
    }
    println!("{}x{} at {}", hmd.eye_resolution_width, hmd.eye_resolution_height, hmd.refresh_rate);
    std::process::exit(checks.iter().filter(|c| !c.1).count() as i32);
}
