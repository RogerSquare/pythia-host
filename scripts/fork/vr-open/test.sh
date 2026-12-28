# Both halves together, on each card and in each format. ./test.sh [seconds for each]
# The first number is ALVR's number of the graphics device; bench/encode_bench says which card that is.
cd /d/Pythia-VR-open/loop
rm -f run/out/*; names=""
for r in "nvidia-hevc 0 hevc gaze" "nvidia-h264 0 h264 gaze" "nvidia-av1 0 av1 gaze" "radeon-hevc 1 hevc gaze" "radeon-h264 1 h264 gaze"; do
  bash run.sh $r 100 ${1:-6} | grep -v '^streaming'; names="$names ${r%% *}"
done
cd run/out && python ../../../bench/check.py measure $names
