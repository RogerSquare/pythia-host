# The headset library for Vision Pro and for its simulator, built on this PC. Needs no Mac: a static library is not linked.
. /d/Pythia-VR-open/env.sh
cd /d/Pythia-VR-open/src/alvr-headset
export CARGO_TARGET_DIR='D:\Pythia-VR-open\target-visionos'
# Without what a debugger wants: a third of the size.
export CARGO_PROFILE_RELEASE_DEBUG=0
for t in aarch64-apple-visionos aarch64-apple-visionos-sim; do
  rustup target add $t 2>/dev/null
  cargo rustc -p alvr_client_core --lib --release --no-default-features --target $t --crate-type staticlib || exit 1
done
ls -la /d/Pythia-VR-open/target-visionos/*/release/*.a
