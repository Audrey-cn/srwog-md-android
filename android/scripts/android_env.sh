#!/usr/bin/env bash
# Shared Android environment for the scripts in this folder. Source it; do not execute it.
# shellcheck shell=bash

case "$(uname -s)" in
    Darwin) default_android_sdk="$HOME/Library/Android/sdk" ;;
    *) default_android_sdk="$HOME/Android/Sdk" ;;
esac
ANDROID_SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$default_android_sdk}}"
ANDROID_NDK="${ANDROID_NDK_HOME:-$ANDROID_SDK/ndk/28.2.13676358}"
ANDROID_ADB="$ANDROID_SDK/platform-tools/adb"

if [ -z "${JAVA_HOME:-}" ] && [ -d /opt/homebrew/opt/openjdk@17 ]; then
    JAVA_HOME=/opt/homebrew/opt/openjdk@17
fi

export ANDROID_HOME="$ANDROID_SDK"
export ANDROID_SDK_ROOT="$ANDROID_SDK"
export ANDROID_NDK_HOME="$ANDROID_NDK"
export JAVA_HOME
