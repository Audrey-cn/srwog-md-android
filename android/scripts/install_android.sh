#!/usr/bin/env bash
# Install the debug APK and stage guest_image.bin beside app0 in the selected external root.
# AP0_DIR=/path/to/app0 PS4RECOMP_OUT_DIR=/path/to/build-android android/scripts/install_android.sh
# Omit AP0_DIR only when the selected directory already contains a complete app0 tree.
# No game data is packaged in the APK or committed to the repository.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/scripts/android_env.sh"

MAIN_ACTIVITY=dev.wie.ps4recomp.StartupActivity
PS4RECOMP_ROOT="${PS4RECOMP_ROOT:-$(cd "$ROOT/.." && pwd)}"
PS4RECOMP_OUT_DIR="${PS4RECOMP_OUT_DIR:-$PS4RECOMP_ROOT/build-android}"
AP0_DIR="${AP0_DIR:-}"
APK="$ROOT/app/build/outputs/apk/debug/app-debug.apk"

if [ ! -x "$ANDROID_ADB" ]; then
    echo "adb not found at $ANDROID_ADB" >&2
    exit 1
fi
if [ ! -f "$APK" ]; then
    echo "APK not built: $APK (run scripts/build_android.sh)" >&2
    exit 1
fi
if [ ! -f "$PS4RECOMP_OUT_DIR/guest_image.bin" ]; then
    echo "guest_image.bin missing in $PS4RECOMP_OUT_DIR" >&2
    exit 1
fi

PKG=$("$ANDROID_HOME/build-tools/35.0.0/aapt" dump badging "$APK" | sed -n "s/^package: name='\([^']*\)'.*/\1/p")
[[ "$PKG" == dev.wie.ps4recomp || "$PKG" == dev.wie.ps4recomp.turnip ]]
"$ANDROID_ADB" get-state >/dev/null
"$ANDROID_ADB" install -r "$APK"

"$ANDROID_ADB" shell am force-stop "$PKG"
bash "$ROOT/scripts/stage_debug_data.sh" "$PKG" "$PS4RECOMP_OUT_DIR/guest_image.bin" "$AP0_DIR"
"$ANDROID_ADB" shell am start -n "$PKG/$MAIN_ACTIVITY"
