# Makes D:\Pythia-VR-open: ALVR at the commit this was tried with, the libraries it needs, and our folders beside it.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"; W=/d/Pythia-VR-open; ALVR=d20d507
mkdir -p $W/src $W/tools $W/patched && cp -r "$HERE"/. $W/
if [ ! -d $W/src/alvr ]; then
  git clone -q https://github.com/alvr-org/ALVR.git $W/src/alvr
  git -C $W/src/alvr checkout -q $ALVR
fi
cd $W/src/alvr
for copy in alvr-loop alvr-headset; do [ -d ../$copy ] || git worktree add -q ../$copy HEAD; done
for copy in alvr alvr-loop alvr-headset; do git -C ../$copy submodule update -q --init --depth 1 openvr; done
[ -d $W/tools/libclang ] || python -m pip install -q --no-deps --target "$(cygpath -w $W/tools/libclang)" libclang
. $W/env.sh
if [ ! -f deps/windows/libvpl/alvr_build/lib/vpl.lib ]; then
  mkdir -p deps/windows && cd deps/windows && rm -rf libvpl
  git clone -q --depth 1 --branch v2.15.0 https://github.com/intel/libvpl.git libvpl && cd libvpl
  cmake -B build -DUSE_MSVC_STATIC_RUNTIME=ON -DCMAKE_INSTALL_PREFIX="$(pwd -W)/alvr_build" > ../vpl.log 2>&1
  cmake --build build --config Release -- -m:8 >> ../vpl.log 2>&1
  cmake --install build --config Release >> ../vpl.log 2>&1
  cd $W/src/alvr
fi
[ -d ../alvr-loop/deps/windows ] || { mkdir -p ../alvr-loop/deps; cp -r deps/windows ../alvr-loop/deps/; }
cargo fetch -q
for lib in coreaudio-rs-0.13.0 cpal-0.16.0 mach2-0.4.3; do
  to=$W/patched/${lib%-*}
  [ -d $to ] || cp -r $W/tools/cargo/registry/src/*/$lib $to
done
python $W/loop/patch_copy.py
python $W/loop/patch_headset.py
[ -f $W/bench/picture.rgba ] || python $W/bench/check.py picture
echo "ready: build-pc.sh, build-visionos.sh, loop/build.sh, then test.sh"
