#!/bin/sh
# Packages the current Release build + README into a zip for testers.
# Build first:  xcodebuild -project OrbitHOA/Builds/MacOSX/OrbitHOA.xcodeproj -scheme "OrbitHOA - All" -configuration Release build
set -e
here="$(cd "$(dirname "$0")" && pwd)"
rel="$here/../Builds/MacOSX/build/Release"
ver="$(defaults read "$rel/Orbit HOA.vst3/Contents/Info" CFBundleShortVersionString)"
stage="$(mktemp -d)/Orbit HOA $ver (test build)"
mkdir -p "$stage"
ditto "$rel/Orbit HOA.vst3"      "$stage/Orbit HOA.vst3"
ditto "$rel/Orbit HOA.component" "$stage/Orbit HOA.component"
cp "$here/README.md" "$stage/README.md"
mkdir -p "$here/out"
out="$here/out/Orbit-HOA-$ver-test-mac.zip"
rm -f "$out"
ditto -c -k --keepParent "$stage" "$out"
rm -rf "$(dirname "$stage")"
echo "$out"
