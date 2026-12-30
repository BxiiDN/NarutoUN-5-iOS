#!/usr/bin/env bash
# Builds an unsigned IPA on macOS with Xcode 16 or newer. SideStore, AltStore and similar sign it on install.
#   tools/build_ios.sh          launcher, plus the game when Engine/generated/ holds recompiled code
set -euo pipefail
cd "$(dirname "$0")/.."
[[ "$(uname)" == Darwin ]] || { echo "Butuh macOS dengan Xcode." >&2; exit 1; }
for tool in cmake ninja xcodegen; do
    command -v "$tool" >/dev/null || { echo "Belum ada: $tool. Jalankan: brew install cmake ninja xcodegen" >&2; exit 1; }
done

tools/fetch_upstream.sh
cmake -S Engine -B build/ios-engine -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY
cmake --build build/ios-engine --target port_engine_bundle

xcodegen generate --quiet
xcodebuild -project NarutoUN5.xcodeproj -scheme NarutoUN5 -configuration Release -destination 'generic/platform=iOS' \
    -derivedDataPath build/DerivedData CODE_SIGNING_ALLOWED=NO \
    ${GITHUB_RUN_NUMBER:+CURRENT_PROJECT_VERSION="$GITHUB_RUN_NUMBER"} -quiet build

suffix=launcher
[[ -f Engine/generated/port_identity.cpp ]] && suffix=pribadi
staging="$(mktemp -d)"
trap 'rm -rf "$staging"' EXIT
mkdir "$staging/Payload"
cp -R build/DerivedData/Build/Products/Release-iphoneos/NarutoUN5.app "$staging/Payload/"
ipa="$PWD/build/NarutoUN5-$suffix.ipa"
rm -f "$ipa"
(cd "$staging" && zip -qry "$ipa" Payload)
python3 tools/check.py ipa "$ipa"
echo "IPA: $ipa"
