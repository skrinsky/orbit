#!/bin/sh
# Packages the current Release build + README into a zip for testers.
# Build first:  xcodebuild -project OrbitHOA/Builds/MacOSX/OrbitHOA.xcodeproj -scheme "OrbitHOA - All" -configuration Release build
set -e
here="$(cd "$(dirname "$0")" && pwd)"
rel="$here/../Builds/MacOSX/build/Release"
ver="$(defaults read "$rel/Orbit.vst3/Contents/Info" CFBundleShortVersionString)"
stage="$(mktemp -d)/Orbit $ver (test build)"
mkdir -p "$stage"
ditto "$rel/Orbit.vst3"      "$stage/Orbit.vst3"
ditto "$rel/Orbit.component" "$stage/Orbit.component"
cp "$here/README.md" "$stage/README.md"
mkdir -p "$here/out"
out="$here/out/Orbit-$ver-test-mac.zip"
rm -f "$out"
ditto -c -k --keepParent "$stage" "$out"
rm -rf "$(dirname "$stage")"
echo "$out"
