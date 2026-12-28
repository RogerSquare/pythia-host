# Tools for the open VR work, all inside D:\Pythia-VR-open. Source this before building.
export RUSTUP_HOME='D:\Pythia-VR-open\tools\rustup' CARGO_HOME='D:\Pythia-VR-open\tools\cargo'
export LIBCLANG_PATH='D:\Pythia-VR-open\tools\libclang\clang\native'
export CARGO_BUILD_JOBS=20
# One header Visual Studio does not have here (see shim/atlbase.h); cl reads extra folders from CL.
export CL="-ID:\\Pythia-VR-open\\shim"
