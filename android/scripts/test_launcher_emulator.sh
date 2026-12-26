#!/usr/bin/env bash
# Use an isolated Android emulator. Refuse to overwrite any installed test package.
set -eu
cd "$(dirname "$0")/../.."
serial=${1:?Pass an emulator serial}
[[ "$serial" =~ ^emulator-[0-9]+$ ]]
device() { adb -s "$serial" "$@"; }
[ "$(device shell getprop ro.kernel.qemu | tr -d '\r')" = 1 ]
app=dev.wie.ps4recomp.launchertest
installed=$(device shell pm list packages "$app")
if [ -n "$installed" ]; then echo "Test package already present" >&2; exit 1; fi
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
SRW_TEST_FIXTURES="$out" bash android/scripts/test_launcher_host.sh
shift
(cd android && bash gradlew "$@" -PsrwCiJavaOnly=true -PsrwUpdateUrl=https://test.invalid/channel \
    "-PsrwUpdatePublicKey=$(cat "$out/public.txt")" :app:assembleDebug :app:assembleDebugAndroidTest)
base=android/app/build/ci-java-only/outputs/apk
for apk in "$base/debug/app-debug.apk" "$base/androidTest/debug/app-debug-androidTest.apk"; do
    id=$("$ANDROID_HOME/build-tools/35.0.0/aapt" dump badging "$apk" | sed -n "s/^package: name='\\([^']*\\)'.*/\\1/p")
    [[ "$id" = "$app" || "$id" = "$app.test" ]]
    device install "$apk"
    if [ "$id" = "$app" ]; then
        trap 'device uninstall "$app"; rm -rf "$out"' EXIT
    else
        trap 'device uninstall "$app.test"; device uninstall "$app"; rm -rf "$out"' EXIT
    fi
done
for file in trial7.json trial8.json trial9.json test.zip title.sfo save.zip; do
    device shell -T "run-as $app sh -c 'mkdir -p files && cat > files/$file'" < "$out/$file"
done
# Verify both installer roots using the real launcher's metadata reader.
mkdir -p "$out/app0/"{archive,movie,sce_sys}
cp "$out/title.sfo" "$out/app0/sce_sys/param.sfo"
for name in archive/common.zpsarc archive/battle.zpsarc movie/mv_archive.slim.cpk; do
    printf 'fixture' > "$out/app0/$name"
done
for phase in missing mismatch busyCancel busyBack idleCancel idleBack destroy fresh relaunch upgrade trial confirm rollback cleanup files media; do
    if [[ "$phase" == files || "$phase" == media ]]; then
        printf '%s' "$phase" > "$out/guest_image.bin"
        ANDROID_SERIAL="$serial" bash android/scripts/stage_debug_data.sh "$app" "$out/guest_image.bin" "$out/app0"
    fi
    result=$(device shell am instrument -w -e phase "$phase" "$app.test/dev.wie.ps4recomp.LauncherCheck")
    echo "$result"
    grep -q "result=PASS $phase" <<<"$result"
done
