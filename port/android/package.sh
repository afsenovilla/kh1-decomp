#!/bin/bash
# The Android app as one APK for 64-bit and 32-bit ARM devices (docs/port.md "Android").
#   bash port/android/package.sh OUT.apk [abis]      (default arm64-v8a,armeabi-v7a; x86_64 for the emulator)
# Needs: port/build.py --wasm done, ANDROID_HOME with platform 34, build-tools 34, cmake 3.22.1 and an NDK (NDK_VERSION),
# SDL2_SOURCE (an SDL2 2.30.x source tree), gradle 8 and Java 17.  KEYSTORE=FILE signs with that key: an update installs
# over an older version only with the same key.  Never commit it, nor the APK.
set -euo pipefail
cd "$(dirname "$0")"
OUT=$(realpath -m "$1"); ABIS=${2:-arm64-v8a,armeabi-v7a}
: "${ANDROID_HOME:?}" "${SDL2_SOURCE:?}"
ARGS=()
[ -z "${KEYSTORE:-}" ] || ARGS+=("-Pkeystore=$(realpath "$KEYSTORE")")
[ -z "${NDK_VERSION:-}" ] || ARGS+=("-PndkVer=$NDK_VERSION")
gradle -q assembleRelease "-Psdl2Source=$SDL2_SOURCE" "-Pabis=$ABIS" "-PversionCode=${VERSION_CODE:-1}" \
  "-PversionName=${VERSION_NAME:-dev}" "${ARGS[@]}"
mkdir -p "$(dirname "$OUT")"
cp app/build/outputs/apk/release/app-release.apk "$OUT"
ls -l "$OUT"
