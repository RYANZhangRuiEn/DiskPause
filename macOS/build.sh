#!/bin/bash
set -eu
cd "$(dirname "$0")"
app=build/盘休.app
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp Source/Info.plist "$app/Contents/"
cp Source/Logo.icns "$app/Contents/Resources/"
xcrun clang -arch arm64 -arch x86_64 -mmacosx-version-min=14.0 -O2 -fobjc-arc -framework Cocoa -framework QuartzCore -framework IOKit -framework DiskArbitration Source/App.m -o "$app/Contents/MacOS/DiskPause"
codesign --force --sign - "$app"
codesign --verify --deep --strict "$app"
lipo -archs "$app/Contents/MacOS/DiskPause"
