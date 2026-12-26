#!/usr/bin/env bash
# Push only BYOG inputs, never saves or the launcher's private storage.
set -euo pipefail
source "$(dirname "$0")/android_env.sh"
pkg=${1:?Pass the installed debug package}
image=${2:?Pass guest_image.bin}
app0=${3:-}
case "$pkg" in
    dev.wie.ps4recomp|dev.wie.ps4recomp.turnip|dev.wie.ps4recomp.launchertest) ;;
    *) echo "Unexpected debug package" >&2; exit 1 ;;
esac
test -s "$image"
if [[ -n "$app0" && ! -s "$app0/sce_sys/param.sfo" ]]; then
    echo "Expected the original app0/sce_sys/param.sfo" >&2
    exit 1
fi

# Match GameLocation.current, including upgrades that retained the media selection.
# run-as reads the debuggable app's preference only. It cannot always access /sdcard.
prefs=shared_prefs/graphics_boot.xml
location=$("$ANDROID_ADB" shell -T "run-as $pkg sh -c 'if [ -f $prefs ]; then grep mediaRoot $prefs || [ \$? -eq 1 ]; fi'")
root="/sdcard/Android/data/$pkg/files"
if [[ "$location" == *'value="true"'* ]]; then
    root="/sdcard/Android/media/$pkg/MoonDwellers"
fi
echo "Staging debug data in $root"
"$ANDROID_ADB" shell mkdir -p "$root/app0"
if [[ -n "$app0" ]]; then
    (cd "$app0" && COPYFILE_DISABLE=1 tar cf - .) | "$ANDROID_ADB" shell -T "tar xmof - -C $root/app0"
    # Existing directories can belong to the app. Only shell-owned entries need chmod.
    "$ANDROID_ADB" shell -T "find $root/app0 -user \$(id -u) -exec chmod a+rX {} +"
fi
# Replace an app-owned image without truncating the last working copy on a short transfer.
bytes=$(wc -c < "$image" | tr -d '[:space:]')
"$ANDROID_ADB" shell -T "set -e
    temp=\$(mktemp $root/.guest.XXXXXX)
    trap 'rm -f \"\$temp\"' EXIT
    cat > \"\$temp\"
    test \"\$(stat -c %s \"\$temp\")\" = $bytes
    chmod a+r \"\$temp\"
    mv -f \"\$temp\" $root/guest_image.bin" < "$image"
