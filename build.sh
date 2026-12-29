#!/bin/bash
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
/usr/lib/qt6/moc capture.h -o "$tmp/capture.moc"
g++ -std=c++20 -fPIC -O2 main.cpp -I"$tmp" -o captions.new $(pkg-config --libs --cflags Qt6Widgets Qt6DBus Qt6Concurrent tesseract gstreamer-app-1.0 gstreamer-video-1.0) -lLayerShellQtInterface
mv captions.new captions
