# Builds ALVR's PC half as it stands (no FFmpeg, no x264). Registers nothing with SteamVR.
set -e
. /d/Pythia-VR-open/env.sh
cd /d/Pythia-VR-open/src/alvr
cargo xtask build-streamer --release
ls -la build/alvr_streamer_windows/bin/win64/*.dll
