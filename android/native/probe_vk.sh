#!/usr/bin/env bash
# Reproducible K90 Vulkan 1.4 / BCn probe.
# The 30-line NDK binary is built first; adb shell may not expose the vendor ICD namespace,
# so the system gpu service (`cmd gpu vkjson`) is the authoritative fallback.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NDK="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/android-ndk-r28c}"
ADB="${ADB:-$HOME/Library/Android/sdk/platform-tools/adb}"
OUT="$ROOT/artifacts/logs"
mkdir -p "$OUT"
"$NDK/toolchains/llvm/prebuilt/darwin-x86_64/bin/aarch64-linux-android26-clang" \
  -O2 "$ROOT/upstream/PS4Recomp-android/android/native/vk_probe.c" -lvulkan -o /tmp/vk_probe
"$ADB" push /tmp/vk_probe /data/local/tmp/vk_probe >/dev/null
"$ADB" shell chmod 755 /data/local/tmp/vk_probe
"$ADB" shell /data/local/tmp/vk_probe || true
"$ADB" shell cmd gpu vkjson > "$OUT/k90-vkjson.json"
python3 - "$OUT/k90-vkjson.json" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
print("apiVersion", d.get("apiVersion"))
for dev in d.get("devices", []):
    f = dev.get("features", {})
    print("textureCompressionBC", f.get("textureCompressionBC"))
    print("textureCompressionASTC_LDR", f.get("textureCompressionASTC_LDR"))
    print("textureCompressionETC2", f.get("textureCompressionETC2"))
    for e in dev.get("extensions", []):
        n = e.get("extensionName", "")
        if any(k in n for k in ("texture_compression", "robustness", "push_descriptor")):
            print("ext", n)
PY
