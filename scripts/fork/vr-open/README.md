# VR on any graphics card: test rig

Groundwork for VR with foveated streaming on AMD, Intel and older NVIDIA cards
(`feat-playhouse-vr-provider-001` and its stages). It builds on [ALVR](https://github.com/alvr-org/ALVR)
(MIT), at commit `d20d507`: its SteamVR driver, its encoders for the three makes of card, and its headset
library. Nothing here is part of Pythia Host yet and nothing is installed. Only `steamvr-trial.ps1` touches SteamVR,
and it puts back what it changed.

**Keep it apart from the CloudXR route** (`../vr-proof`). NVIDIA's CloudXR licence (clause 2.8) does not allow
its software to be used for developing a competing product. So nothing in this folder is taken from, measured
against or worked out from CloudXR, its logs, or the SteamVR driver we use with it.

Everything lives in `D:\Pythia-VR-open`, the Rust compiler included. Needed on the PC first: Git Bash, `rustup`,
Python with NumPy and Pillow, CMake, FFmpeg from winget and Visual Studio's C++ build tools.

| Script | What it does | Takes about |
| --- | --- | --- |
| `setup.sh` | Fetches ALVR, Intel's encoder library and one Clang file, makes the two changed copies, and puts these folders beside them. Once | 2 min |
| `build-pc.sh` | Builds ALVR's SteamVR driver as it stands, without its x264 and FFmpeg parts. Registers nothing | 3 min the first time |
| `build-visionos.sh` | Builds the headset library for Vision Pro and its simulator, on this PC | 1 min |
| `loop/build.sh` | Builds the PC half and the stand-in headset | 1 min the first time |
| `bench/build.bat` | Builds `encode_bench`, the encoder alone | 10 s |
| `test.sh` | Runs both halves together on each card and in each video format, and measures what arrives | 1 min |
| `steamvr-trial.ps1` | SteamVR itself with ALVR's driver and the stand-in headset, then SteamVR's three files put back and checked. Ask the PC's owner first: SteamVR opens on the screen, and other headset drivers are off meanwhile | 1 min |

`steamvr-trial.ps1` needs the driver of the copy that stays inside the PC: `cargo xtask build-streamer --release` in
`src/alvr-loop`, after `. env.sh`. Then `bench/check.py shown <run> <a run of test.sh>` makes pictures of what arrived.

The programs listen on `127.0.0.1` only, so Windows asks no firewall question. Game sound is off, so the
speakers are left alone. Close any stream first: the test uses the graphics cards.

## What the test does

`loop/pc` is ALVR's PC half with a sliding test picture in place of SteamVR. `loop/headset` uses ALVR's headset
library, the one Pythia would use, and keeps what it is sent. Its eyes rest on a spot for 0.4 s, then jump to
another. `bench/check.py` decodes the recording, undoes the squeezing as the headset would, and compares it with
the picture that went in.

`bench/encode_bench` is the encoder alone, for trying one card.

## Measured on 2026-12-28

2560 x 2400 for each eye, 90 frames a second asked for, 100 Mbit/s, both halves on one PC. One run of 6 s each;
another run gave the same picture within a few milliseconds and 1 dB.

| Card | Format | Frames/s | Encoding | Head movement to frame received | Eye jump to sharp there | Sharp area |
| --- | --- | --- | --- | --- | --- | --- |
| Radeon built into the 9950X3D | HEVC | 73 | 13.7 ms | 16.5 ms | 37 ms | 34.0 dB |
| Radeon built into the 9950X3D | H.264 | 75 | 13.3 ms | 16.2 ms | 37 ms | 32.8 dB |
| RTX 5090 | HEVC | 90 | 3.5 ms | 5.6 ms | 25 ms | 34.8 dB |
| RTX 5090 | H.264 | 90 | 3.3 ms | 7.0 ms | 23 ms | 35.3 dB |
| RTX 5090 | AV1 | 90 | 3.1 ms | 5.2 ms | 21 ms | 35.5 dB |

- 31% of the picture is sent. For the built-in Radeon that means 13.6 ms a frame instead of 24.6 ms.
- The built-in Radeon is the smallest there is. It shows that AMD's path works, not how fast a real card is.
- No Wi-Fi, no decoding and no display are in these times. ALVR smooths the gaze over 30 ms, which is most of the
  time after a jump.
- Not tried: an Intel card, a Radeon card, a headset.

**With SteamVR** (RTX 5090, HEVC, 15 s, no game, the head turning from side to side): 90 frames a second, 96 Mbit/s,
7.7 ms from head movement to frame received. Both eyes looked right, and the sharp area went with the eyes. SteamVR
closed by itself and its files were as before.

**With a game** (`-Game 418650 -Seconds 55`, Space Pirate Trainer, same settings): 90 frames in each of the 53 seconds,
none dropped in SteamVR's own count, 95 Mbit/s, 6.9 ms (slowest 1% 8.3 ms), the eyes' spot sharp in 96% of frames.
The game's world was right in both eyes and followed the head. SteamVR's menu stood open over it, as there were no
controllers to close it with, so no game was played.

## Worth knowing

- The place of the sharp area must come from the same frame. With the place of five frames before, the whole
  picture falls to about 16 dB.
- Turn on ALVR's `avoid_video_glitching`: without it the headset is handed frames it cannot decode at the start
  and after a loss.
- ALVR wants a restart when its settings are new to it (`restart_settings_hash` in its `session.json`). With
  SteamVR that is a restart of SteamVR, so the host should write the settings before SteamVR starts.
- SteamVR draws on the PC's main graphics card, and a driver of this kind cannot choose another one. ALVR's
  `adapter_index` must name that same card. With another one SteamVR's compositor stops with
  `VRInitError_Compositor_OpenDriverDirectModeResolveTextures`: tried here with the Radeon beside the RTX 5090. So a
  PC with two cards needs the host to find out which is the main one.
- After such a failure, or when ALVR asks for a restart, SteamVR does not close by itself and has to be ended.
- ALVR's own Vision Pro client gets the gaze through a screen-broadcast extension. That goes round Apple's privacy
  rule and is not to be used: Apple gives the gaze through its foveated streaming provider extension.
