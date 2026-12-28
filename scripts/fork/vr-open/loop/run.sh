# Both halves once: run.sh <name> <adapter> <codec> <fixed|gaze> <mbit> <seconds>
cd /d/Pythia-VR-open/loop; mkdir -p run/out
export PYTHIA_HEADSET_DIR='D:\Pythia-VR-open\loop\run\headset'
out=run/out/$1; rm -f $out.bin $out.json $out-pc.json
for try in 1 2; do
  ./target/release/pc.exe $2 $3 $4 $5 $out-pc.json > $out-pc.log 2>&1 & pc=$!
  ./target/release/headset.exe $6 $out > $out-headset.log 2>&1 & hs=$!
  wait $pc; code=$?
  # 10: ALVR saw new settings and wants to start again with them.
  if [ $code = 10 ]; then kill $hs; wait $hs 2>/dev/null; continue; fi
  wait $hs; echo "$1: pc $code, headset $?"; break
done
tail -2 $out-headset.log; grep -vi 'dashboard' $out-pc.log | sort | uniq -c | sort -rn | head -6 | cut -c1-200
