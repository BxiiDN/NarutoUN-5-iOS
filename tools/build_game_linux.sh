#!/usr/bin/env bash
# Builds PortEngine.framework for iPhone and iPad on Linux (or WSL), with the game code in Engine/generated/.
#   tools/build_game_linux.sh /path/to/zig-linux-x86_64-0.13.0
# Then tools/add_game.py puts it into a launcher IPA. Needs clang 18, lld 18, cmake and ninja. Zig itself is not
# run: its folder carries the C and C++ headers of Apple's platforms.
set -euo pipefail
[[ -d "${1:-}/lib/libc/include/any-macos-any" ]] || { sed -n '2,5p' "$0" >&2; exit 1; }
zig="$(cd "$1" && pwd)"
cd "$(dirname "$0")/.."
[[ -f Engine/generated/port_identity.cpp ]] || echo "Engine/generated kosong: engine dibangun tanpa game." >&2
tools/fetch_upstream.sh

build="${BUILD_DIR:-$PWD/build/ios-linux}" llvm="${LLVM:-/usr/lib/llvm-18/bin}"
sdk="$build/iPhoneOS17.0.sdk"
# Made once: new headers would mean compiling the whole game again.
if [[ ! -f "$sdk/ready" ]]; then
rm -rf "$sdk"
mkdir -p "$sdk/usr/include/c++" "$sdk/usr/lib"
cp -r "$zig/lib/libc/include/any-macos-any/." "$sdk/usr/include"
cp -r "$zig/lib/libcxx/include" "$sdk/usr/include/c++/v1"
cp "$zig"/lib/libcxxabi/include/*.h "$sdk/usr/include/c++/v1/"
echo '{"CanonicalName":"iphoneos17.0","DisplayName":"iOS 17.0","MinimalDisplayName":"17.0","MaximumDeploymentTarget":"17.0.99","Version":"17.0"}' > "$sdk/SDKSettings.json"
# Zig passes these on the command line; the values are those of the libc++ in iOS.
cat > "$sdk/usr/include/c++/v1/__config_site" <<'H'
#pragma once
#define _LIBCPP_ABI_VERSION 1
#define _LIBCPP_ABI_NAMESPACE __1
#define _LIBCPP_PSTL_CPU_BACKEND_SERIAL
#define _LIBCPP_HARDENING_MODE_DEFAULT 2
H
sed -i '0,/^#ifndef _LIBCPP___CONFIG$/s//#include <__config_site>\n&/' "$sdk/usr/include/c++/v1/__config"
sed 's/arm64-macos/arm64-ios, arm64-macos/' "$zig/lib/libc/darwin/libSystem.tbd" > "$sdk/usr/lib/libSystem.tbd"
touch "$sdk/ready"
fi

export SDKROOT="$sdk" # for the test projects CMake configures on its own
cmake -S Engine -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$sdk" \
    -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_C_COMPILER="$llvm/clang" -DCMAKE_CXX_COMPILER="$llvm/clang++" \
    -DCMAKE_C_COMPILER_TARGET=arm64-apple-ios17.0 -DCMAKE_CXX_COMPILER_TARGET=arm64-apple-ios17.0 \
    -DCMAKE_AR="$llvm/llvm-ar" -DCMAKE_RANLIB="$llvm/llvm-ranlib" -DCMAKE_INSTALL_NAME_TOOL="$llvm/llvm-install-name-tool" \
    -DCMAKE_SHARED_LINKER_FLAGS="-fuse-ld=lld -Wl,-adhoc_codesign" ${CMAKE_ARGS:-}
ninja -C "$build" port_engine ps2_runtime ps2_iop raylib

# Linking only needs to know which system library has a symbol. The C++ ones the code uses are listed here;
# tools/add_game.py checks them against what the launcher, linked with Apple's own list, uses.
mapfile -t archives < <(find "$build" -name '*.a')
python3 - "$llvm/llvm-nm" "$sdk/usr/lib/libc++.tbd" "${archives[@]}" <<'P'
import subprocess, sys
nm, out, *archives = sys.argv[1:]
names = lambda *flags: set(subprocess.run([nm, "-j", *flags, *archives], capture_output=True, text=True, check=True).stdout.split())
missing = names("--undefined-only") - names("--defined-only", "--extern-only")
cxx = sorted(n for n in missing if n.startswith(("__Z", "___cxa", "___gxx", "___dynamic_cast")) and n != "___cxa_atexit")
with open(out, "w") as file:
    file.write("--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-ios ]\ninstall-name: '/usr/lib/libc++.1.dylib'\n"
               "exports:\n  - targets: [ arm64-ios ]\n    symbols: [ " + ", ".join(f"'{n}'" for n in cxx) + " ]\n...\n")
print(len(cxx), "simbol C++ dari sistem")
P
ninja -C "$build" port_engine_framework
echo "Engine: $build/PortEngine.framework"
