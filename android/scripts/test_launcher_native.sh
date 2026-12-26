#!/usr/bin/env bash
# Exercise host-side policies, then build the standalone ARM64 Vulkan tests.
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
ndk="${ANDROID_NDK_ROOT_OVERRIDE:-$ANDROID_HOME/ndk/28.2.13676358}"
case "$(uname -s)" in
    Darwin) host=darwin-x86_64 ;;
    Linux) host=linux-x86_64 ;;
    *) echo "Use a Linux or macOS host" >&2; exit 1 ;;
esac
toolchain="$ndk/toolchains/llvm/prebuilt/$host"
for headers in vulkan vk_video; do
    ln -s "$toolchain/sysroot/usr/include/$headers" "$out/$headers"
done
for test in render_profile shader_cache; do
    c++ -std=c++17 "android/native/tests/$test.cpp" -o "$out/$test"
    "$out/$test"
done
cc -std=c11 -I"$out" android/scripts/test_dense_growth.c -o "$out/growth"
"$out/growth"
for test in startup dense; do
    "$toolchain/bin/aarch64-linux-android26-clang" -O2 -Wall "android/scripts/test_vulkan_$test.c" -ldl -o "$out/$test"
done
if [ "$#" -eq 0 ]; then
    echo "ARM64 Vulkan binaries built. Pass an explicit adb serial to run device checks."
    exit 0
fi
serial=$1
[ "$(adb -s "$serial" shell getprop ro.product.cpu.abi | tr -d '\r')" = arm64-v8a ]
remote=$(adb -s "$serial" shell 'mktemp -d /data/local/tmp/srw-vulkan.XXXXXX' | tr -d '\r')
[[ "$remote" =~ ^/data/local/tmp/srw-vulkan\.[A-Za-z0-9]{6}$ ]]
trap 'adb -s "$serial" shell "rm -f $remote/startup $remote/dense; rmdir $remote"; rm -rf "$out"' EXIT
adb -s "$serial" push "$out/startup" "$out/dense" "$remote/"
adb -s "$serial" shell chmod 700 "$remote/startup" "$remote/dense"
status=0
for test in startup dense; do
    if adb -s "$serial" shell "$remote/$test"; then continue; else rc=$?; fi
    if [ "$rc" -ne 77 ]; then exit "$rc"; fi
    status=77
done
exit "$status"
