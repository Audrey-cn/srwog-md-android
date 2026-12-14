#!/usr/bin/env bash
# Build the Android APK (M0). Run the Go generator first:
#
#   ps4-recomp -target android -compile=false -o "$PS4RECOMP_OUT_DIR" <eboot.bin>
#
# Inputs (environment overrides):
#   PS4RECOMP_ROOT     default: repo root (two levels above android/)
#   PS4RECOMP_OUT_DIR  default: $PS4RECOMP_ROOT/build-android
#   SDL3_ROOT          default: $PS4RECOMP_ROOT/third_party/sdl3-android
#   SDL3_SRC           default: $PS4RECOMP_ROOT/third_party/sdl3-src (Java glue)
#
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/scripts/android_env.sh"

PS4RECOMP_ROOT="${PS4RECOMP_ROOT:-$(cd "$ROOT/.." && pwd)}"
PS4RECOMP_OUT_DIR="${PS4RECOMP_OUT_DIR:-$PS4RECOMP_ROOT/build-android}"
SDL3_ROOT="${SDL3_ROOT:-$PS4RECOMP_ROOT/third_party/sdl3-android}"
SDL3_SRC="${SDL3_SRC:-$PS4RECOMP_ROOT/third_party/sdl3-src}"
export PS4RECOMP_ROOT PS4RECOMP_OUT_DIR SDL3_ROOT SDL3_SRC

if [ ! -d "$ANDROID_NDK/build/cmake" ]; then
    echo "Android NDK not found at $ANDROID_NDK (set ANDROID_NDK_HOME)" >&2
    exit 1
fi
if [ ! -f "$SDL3_ROOT/lib/libSDL3.so" ]; then
    echo "libSDL3.so not found at $SDL3_ROOT/lib (build SDL3 arm64-v8a or set SDL3_ROOT)" >&2
    exit 1
fi
if [ ! -f "$PS4RECOMP_OUT_DIR/main.c" ] || [ ! -f "$PS4RECOMP_OUT_DIR/recomp_guest.ld" ]; then
    echo "Generated Android sources missing at $PS4RECOMP_OUT_DIR" >&2
    echo "Run: ps4-recomp -target android -compile=false -o $PS4RECOMP_OUT_DIR <eboot.bin>" >&2
    exit 1
fi
if [ ! -d "$SDL3_SRC/android-project/app/src/main/java" ]; then
    echo "SDL3 Java glue not found at $SDL3_SRC/android-project/... (set SDL3_SRC)" >&2
    exit 1
fi

if [ ! -f "$ROOT/local.properties" ]; then
    printf 'sdk.dir=%s\n' "$ANDROID_SDK" > "$ROOT/local.properties"
fi

cd "$ROOT"
./gradlew :app:assembleDebug

APK="$ROOT/app/build/outputs/apk/debug/app-debug.apk"
if [ -f "$APK" ]; then
    echo
    echo "APK: $APK"
    echo "Push data and launch with: scripts/install_android.sh"
else
    echo "Gradle finished without $APK" >&2
    exit 1
fi
