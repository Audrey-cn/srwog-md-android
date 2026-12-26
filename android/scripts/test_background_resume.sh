#!/usr/bin/env bash
# Run on an unlocked device with a live game in the foreground and the wheel closed.
# The first Back sends in-game Cancel. Choose a scene where this is safe.
# Usage: ANDROID_SERIAL=... android/scripts/test_background_resume.sh [applicationId]
set -euo pipefail

app=${1:-dev.wie.ps4recomp}
[[ $app =~ ^[a-zA-Z0-9_.]+$ ]] || exit 2
component="$app/dev.wie.ps4recomp.StartupActivity"

fail() {
    echo "$*" >&2
    exit 1
}

foreground() {
    adb shell dumpsys activity activities | awk '
        /topResumedActivity=|mResumedActivity:|ResumedActivity:/ && !found {print; found=1}'
}

pid=$(adb shell pidof -s "$app") || fail "Start the game first"
record=$(foreground)
[[ "$record" == *"$app/"* ]] || fail "Game must be in the foreground"

check_resume() {
    local mode=$1 since trace paused resumed
    since=$(adb shell "date '+%m-%d %H:%M:%S.%3N'")
    if [[ $mode == home ]]; then
        adb shell input keyevent HOME
    else
        adb shell 'input keyevent BACK; sleep 0.35; input keyevent BACK'
    fi
    sleep 3
    [[ $(foreground) != *"$app/"* ]] || fail "$mode did not background the task"
    [[ $(adb shell pidof -s "$app") == "$pid" ]] || fail "$mode lost the process"

    adb shell am start -W -a android.intent.action.MAIN -c android.intent.category.LAUNCHER \
        -f 0x10200000 -n "$component" >/dev/null
    for ((attempt=0; attempt<20; attempt++)); do
        sleep 1
        [[ $(adb shell pidof -s "$app") == "$pid" ]] || fail "$mode restarted the process"
        trace=$(adb logcat -d --pid="$pid" -T "$since" -s M1C_TRACE:I)
        paused=$(sed -nE 's/.*flip #([0-9]+) PAUSED .*/\1/p' <<< "$trace" | tail -1)
        resumed=$(sed -nE 's/.*flip #([0-9]+) resumed after background.*/\1/p' <<< "$trace" | tail -1)
        if [[ -n $paused && $paused == "$resumed" ]] &&
            awk -F 'flips=' -v frame="$resumed" 'NF > 1 && $2+0 > frame {ok=1} END {exit !ok}' <<< "$trace"; then
            [[ $(foreground) == "$record" ]] || fail "$mode changed the Activity record"
            echo "PASS $mode: PID $pid, resumed frame $resumed and presented more frames"
            return
        fi
    done
    fail "$mode missing matching pause, resume and subsequent frame counter in M1C_TRACE"
}

check_resume home
check_resume double-back
