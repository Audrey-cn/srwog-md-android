#!/usr/bin/env bash
# Build the Android APK (M6). Run the Go generator first:
#
#   ps4-recomp -target android -compile=false -o "$PS4RECOMP_OUT_DIR" <eboot.bin>
#
# Inputs (environment overrides):
#   PS4RECOMP_ROOT     default: repository root
#   PS4RECOMP_OUT_DIR  default: $PS4RECOMP_ROOT/build-android
#   SDL3_ROOT          default: $PS4RECOMP_ROOT/third_party/sdl3-android
#   SDL3_SRC           default: $PS4RECOMP_ROOT/third_party/sdl3-src (Java glue)
#
set -euo pipefail

variant=debug
debug_release=false
byog_icon=auto
for option in "$@"; do
    case "$option" in
        --release) variant=release ;;
        --debug-key) debug_release=true ;;
        --byog-icon) byog_icon=true ;;
        --no-byog-icon) byog_icon=false ;;
        *) echo "Usage: $0 [--release [--debug-key]] [--byog-icon | --no-byog-icon]" >&2; exit 2 ;;
    esac
done
if [ "$debug_release" = true ] && [ "$variant" != release ]; then
    echo '--debug-key requires --release.' >&2
    exit 2
fi

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/scripts/android_env.sh"

# Auto-enable local BYOG launcher icon when a local icon file is present (never committed to Git).
if [ "$byog_icon" = auto ]; then
    if [ -n "${SRW_BYOG_ICON:-}" ] && [ -f "${SRW_BYOG_ICON}" ]; then
        byog_icon=true
        echo "Using local BYOG icon from SRW_BYOG_ICON=${SRW_BYOG_ICON}"
    elif [ -f "$ROOT/local-byog-icon.png" ]; then
        byog_icon=true
        echo "Using local BYOG icon from $ROOT/local-byog-icon.png"
    else
        byog_icon=false
    fi
fi

PS4RECOMP_ROOT="${PS4RECOMP_ROOT:-$(cd "$ROOT/.." && pwd)}"
PS4RECOMP_OUT_DIR="${PS4RECOMP_OUT_DIR:-$PS4RECOMP_ROOT/build-android}"
SDL3_ROOT="${SDL3_ROOT:-$PS4RECOMP_ROOT/third_party/sdl3-android}"
SDL3_SRC="${SDL3_SRC:-$PS4RECOMP_ROOT/third_party/sdl3-src}"
TURNIP_ROOT="${TURNIP_ROOT:-$PS4RECOMP_ROOT/third_party/turnip}"
export PS4RECOMP_ROOT PS4RECOMP_OUT_DIR SDL3_ROOT SDL3_SRC TURNIP_ROOT

if [ ! -d "$ANDROID_NDK/build/cmake" ]; then
    echo "Android NDK not found at $ANDROID_NDK (set ANDROID_NDK_HOME)" >&2
    exit 1
fi
if [ ! -f "$SDL3_ROOT/lib/libSDL3.so" ]; then
    echo "libSDL3.so not found at $SDL3_ROOT/lib (build SDL3 arm64-v8a or set SDL3_ROOT)" >&2
    exit 1
fi
if [ ! -f "$TURNIP_ROOT/libvulkan_freedreno.so" ]; then
    echo "libvulkan_freedreno.so not found at $TURNIP_ROOT (set TURNIP_ROOT)" >&2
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
if [ "$variant" = release ]; then
    bash gradlew -PsrwCiJavaOnly=false "-PsrwLocalByogIcon=$byog_icon" \
        "-PsrwAllowDebugRelease=$debug_release" :app:assembleRelease

    if [ "$debug_release" = true ] || [ -n "${SRW_RELEASE_KEYSTORE:-}" ]; then
        APK="$ROOT/app/build/outputs/apk/release/app-release.apk"
    else
        APK="$ROOT/app/build/outputs/apk/release/app-release-unsigned.apk"
        echo "This Release APK is unsigned. Use a local keystore or --debug-key for device testing."
    fi
    python3 "$ROOT/scripts/check_release_apk.py" "$APK" \
        "$ROOT/app/build/outputs/mapping/release/mapping.txt"
    echo "Local BYOG Release only; this APK includes translated game code. Do not redistribute."
else
    bash gradlew -PsrwCiJavaOnly=false "-PsrwLocalByogIcon=$byog_icon" :app:assembleDebug
    APK="$ROOT/app/build/outputs/apk/debug/app-debug.apk"
    if [ ! -f "$APK" ]; then
        echo "Gradle finished without $APK" >&2
        exit 1
    fi
    echo "Push local data and launch with: scripts/install_android.sh"
fi
echo "APK: $APK"
