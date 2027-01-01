#!/usr/bin/env bash
# Usage: bash tests/run.sh /path/to/installed/app
set -euo pipefail
runtime=$(realpath "${1:?Pass an app directory with offline models and Chinese OCR data}")
cd "$(dirname "$0")/.."
test -x "$runtime/offline/python/bin/python3"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export QT_QPA_PLATFORM=offscreen QT_FORCE_STDERR_LOGGING=1
for test in frame alpha index; do
  g++ -O2 -std=c++20 -fPIC -I. "tests/$test.cpp" -o "$tmp/$test" $(pkg-config --cflags --libs Qt6Gui)
  "$tmp/$test"
done
ln -s "$runtime"/{chi_sim.traineddata,offline} "$tmp/"
cp example.txt "$tmp/index.tsv"
/usr/lib/qt6/moc capture.h -o "$tmp/capture.moc"
g++ -O2 -std=c++20 -fPIC tests/pipeline.cpp -I"$tmp" -o "$tmp/pipeline" \
  $(pkg-config --libs --cflags Qt6Widgets Qt6DBus Qt6Concurrent tesseract gstreamer-app-1.0 gstreamer-video-1.0) -lLayerShellQtInterface
timeout 90 "$tmp/pipeline"
