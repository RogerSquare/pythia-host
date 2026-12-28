. /d/Pythia-VR-open/env.sh
cd /d/Pythia-VR-open/loop
cargo build --release "$@"; code=$?
# The PC half needs Intel's library beside it.
cp ../src/alvr-loop/deps/windows/libvpl/alvr_build/bin/libvpl.dll target/release/ || code=1
echo "exit $code"; exit $code
