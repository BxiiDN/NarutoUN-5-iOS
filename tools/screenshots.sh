#!/usr/bin/env bash
# Starts the simulator build on a small iPhone, a large iPhone and an iPad, and saves screenshots.
# Fails when the app is no longer running a few seconds after launch.
set -euo pipefail
cd "$(dirname "$0")/.."
app="build/DerivedData/Build/Products/Release-iphonesimulator/NarutoUN5.app"
bundle="$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$app/Info.plist")"
out=build/screenshots
mkdir -p "$out"

for wanted in "iPhone SE (3rd generation)" "iPhone 16" "iPhone 16 Pro Max" "iPad Pro 11-inch (M4)"; do
    id="$(xcrun simctl list devices available -j | python3 -c '
import json, sys
for runtime, devices in reversed(json.load(sys.stdin)["devices"].items()):
    for device in devices:
        if device["name"] == sys.argv[1] and "iOS" in runtime:
            print(device["udid"]); sys.exit()' "$wanted")"
    if [[ -z "$id" ]]; then echo "::warning::Simulator tidak ada: $wanted"; continue; fi
    xcrun simctl boot "$id" || true
    xcrun simctl bootstatus "$id" >/dev/null
    xcrun simctl install "$id" "$app"
    pid="$(xcrun simctl launch "$id" "$bundle" | awk '{print $NF}')"
    sleep 12
    kill -0 "$pid" 2>/dev/null || { echo "::error::Aplikasi berhenti setelah dibuka di $wanted"; exit 1; }
    name="$(tr -cs 'A-Za-z0-9' '-' <<< "$wanted" | sed 's/-*$//')"
    xcrun simctl io "$id" screenshot "$out/$name.png"
    xcrun simctl launch --terminate-running-process "$id" "$bundle" -screenshotBottom YES >/dev/null
    sleep 6
    xcrun simctl io "$id" screenshot "$out/$name-bawah.png"
    xcrun simctl shutdown "$id"
done
ls "$out"/*.png
