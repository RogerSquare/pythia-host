# Builds the SteamVR driver Pythia Host runs for VR on any graphics card, and lays it out as the
# folder "open" of a VR kit: build-host.sh [kit folder]. Registers nothing with SteamVR.
set -e
W=/d/Pythia-VR-open; KIT="${1:-$W/kit}"
. $W/env.sh
cd $W/src/alvr
[ -d ../alvr-host ] || git worktree add -q ../alvr-host HEAD
git -C ../alvr-host submodule update -q --init --depth 1 openvr
[ -d ../alvr-host/deps/windows ] || { mkdir -p ../alvr-host/deps; cp -r deps/windows ../alvr-host/deps/; }
python $W/patch_host.py
cd ../alvr-host
cargo xtask build-streamer --release
to="$KIT/open"; from=build/alvr_streamer_windows
mkdir -p "$to/bin/win64"
cp $from/driver.vrdrivermanifest "$to/"
cp $from/bin/win64/{driver_alvr_server,libvpl,openvr_api}.dll "$to/bin/win64/"
cp LICENSE "$to/LICENSE-ALVR.txt"; cp deps/windows/libvpl/LICENSE "$to/LICENSE-libvpl.txt"; cp openvr/LICENSE "$to/LICENSE-openvr.txt"
ls -l "$to" "$to/bin/win64"
