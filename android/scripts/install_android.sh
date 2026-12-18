#!/usr/bin/env bash
# Install the debug APK and push the runtime inputs into the app's private storage.
#
#   AP0_DIR=/path/to/app0 PS4RECOMP_OUT_DIR=/path/to/build-android scripts/install_android.sh
#
# On-device layout (app-private files directory):
#   files/app0/guest_image.bin   generated guest image
#   files/app0/...                game content (/app0 in the guest)
#   files/runtime.log             runtime stderr
#
# No game data is packaged in the APK or committed to the repository.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/scripts/android_env.sh"

PKG=dev.wie.ps4recomp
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

"$ANDROID_ADB" get-state >/dev/null
"$ANDROID_ADB" install -r "$APK"

"$ANDROID_ADB" shell run-as "$PKG" mkdir -p files/app0

stream_file() {   # <local file> <path inside the app's data dir>
    "$ANDROID_ADB" shell "run-as $PKG sh -c 'cat > $2'" < "$1"
}

echo "Pushing guest_image.bin..."
stream_file "$PS4RECOMP_OUT_DIR/guest_image.bin" files/app0/guest_image.bin

if [ -n "$AP0_DIR" ]; then
    if [ ! -d "$AP0_DIR" ]; then
        echo "app0 tree not found: $AP0_DIR" >&2
        exit 1
    fi
    echo "Streaming app0 from $AP0_DIR ..."
    ( cd "$AP0_DIR" && tar cf - . ) | "$ANDROID_ADB" shell "run-as $PKG sh -c 'tar xf - -C files/app0'"
fi

# M1d (2026-12-14, AGENTS.md §7.4 fail-fast guard): files adb-pushed under the EXTERNAL
# files dir (the app's real base dir - MainActivity.java:43 getExternalFilesDir) land
# shell-owned 770 and the app's PS4VFS open() hits EACCES (M1c Phase3A root cause,
# logs: b9c7eb1 "EACCES root cause (push shell-owned 770 app0) proven + chmod fixed").
# Open read+traverse for the app uid after every push so the permission cannot regress.
EXT_APP0="/sdcard/Android/data/$PKG/files/app0"
if "$ANDROID_ADB" shell "[ -d $EXT_APP0 ]" 2>/dev/null; then
    echo "chmod -R a+rX $EXT_APP0 ..."
    "$ANDROID_ADB" shell "chmod -R a+rX $EXT_APP0"
fi

"$ANDROID_ADB" shell am force-stop "$PKG" 2>/dev/null || true
"$ANDROID_ADB" shell am start -n "$PKG/$MAIN_ACTIVITY"
