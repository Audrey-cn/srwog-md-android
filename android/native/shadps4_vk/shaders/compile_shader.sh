#!/usr/bin/env bash
set -euo pipefail
GLSLC="$1"
SRC="$2"
DST="$3"
SYM="$4"
shift 4

mkdir -p "$(dirname "$DST")"
TMP_BODY="${DST}.body.tmp"
TMP_OUT="${DST}.out.tmp"

"$GLSLC" --target-env=vulkan1.3 -mfmt=c "$@" -o "$TMP_BODY" "$SRC"
printf '#pragma once\n#include <cstdint>\nstatic constexpr uint32_t %s[] = ' "$SYM" > "$TMP_OUT"
cat "$TMP_BODY" >> "$TMP_OUT"
printf ';\n' >> "$TMP_OUT"
mv -f "$TMP_OUT" "$DST"
rm -f "$TMP_BODY"
