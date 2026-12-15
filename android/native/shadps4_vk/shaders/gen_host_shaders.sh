#!/usr/bin/env bash
# Build the Vulkan shader variants used by the Android presenter with the NDK compiler.
set -euo pipefail
compiler=$1
out=$2
src=$3
mkdir -p "$out"
shader() {
    local file=$1 name=$2 symbol
    shift 2
    symbol=$(printf '%s' "$name" | tr '[:lower:]' '[:upper:]')
    bash "$(dirname "$0")/compile_shader.sh" "$compiler" "$src/$file" "$out/$name.h" "$symbol" "$@"
}
for file in color_to_ms_depth.frag ms_image_blit.frag fault_buffer_process.comp fs_tri.vert \
            taa_sharpen.comp post_process.frag fsr4_rcas.comp spatial_aa.comp camera_motion.comp \
            transition_alpha.comp upscale_merge.comp upscale_reactive.comp taa.comp \
            buffer_multi_copy.comp depth_resample.frag; do
    shader "$file" "${file/./_}"
done
shader depth_resample.frag depth_stencil_resample_frag -DHAS_STENCIL=1
shader depth_resample.frag depth_stencil_bits_frag -DSTENCIL_BITS=1
shader color_to_ms_depth.frag color_to_ms_depth_fallback_frag -DSAMPLE_FALLBACK=1
shader taa_sharpen.comp taa_sharpen_ldr_comp -DLDR_OUTPUT=1
shader ms_image_blit.frag ms_image_blit_msaa_frag -DSRC_MSAA=1
shader fsr.comp fsr_easu_comp -DSAMPLE_EASU=1
shader fsr.comp fsr_rcas_comp -DSAMPLE_RCAS=1
for bits in 8 16 32 64 96 128; do
    shader tiling.comp "tiling_micro_${bits}_comp" -DBITS_PER_PIXEL="$bits" -DIS_MACRO_TILED=0
    shader tiling.comp "tiling_macro_${bits}_comp" -DBITS_PER_PIXEL="$bits" -DIS_MACRO_TILED=1
done
