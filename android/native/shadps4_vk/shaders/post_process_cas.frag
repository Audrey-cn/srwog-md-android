// SPDX-FileCopyrightText: Copyright 2024-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// M6 Wave 1 (Android): Single-pass post-process + lightweight FidelityFX CAS (0.20..0.30).
// Fused directly into pp_pass so 720p -> 2400x1080 gets crisp detail with zero extra render passes.

#version 450

layout (location = 0) in vec2 uv;
layout (location = 0) out vec4 color;

layout (binding = 0) uniform sampler2D texSampler;

layout (push_constant) uniform settings {
    float gamma;
    bool hdr;
    bool srgb_input;
    float cas_strength;
    float texel_x;
    float texel_y;
} pp;

const float cutoff = 0.0031308, a = 1.055, b = 0.055, d = 12.92;
vec3 gamma(vec3 rgb) {
    return mix(
        a * pow(max(rgb, vec3(0.0)), vec3(1.0 / (2.4 + 1.0 - pp.gamma))) - b,
        d * rgb / pp.gamma,
        lessThan(rgb, vec3(cutoff))
    );
}

// Exact inverse of gamma() at unit gamma, for buffers that are sRGB encoded but must be sampled
// through a UNORM view because Vulkan has no sRGB variant of the 10-bit format.
vec3 degamma(vec3 rgb) {
    return mix(
        pow(max(rgb + b, 0.0) / a, vec3(2.4)),
        rgb / d,
        lessThan(rgb, vec3(d * cutoff))
    );
}

vec3 fetch_linear(vec2 coord) {
    vec3 rgb = texture(texSampler, clamp(coord, vec2(0.0), vec2(1.0))).rgb;
    if (pp.srgb_input) {
        rgb = degamma(rgb);
    }
    return max(rgb, vec3(0.0));
}

vec3 cas_sharpen(vec3 center_lin) {
    vec2 dx = vec2(pp.texel_x, 0.0);
    vec2 dy = vec2(0.0, pp.texel_y);

    // Perceptual gamma-2.0 domain (sqrt) avoids 5 expensive pow() evaluations per pixel
    // while matching FidelityFX CAS perceptual contrast weighting.
    vec3 c = sqrt(center_lin);
    vec3 n = sqrt(fetch_linear(uv - dy));
    vec3 s = sqrt(fetch_linear(uv + dy));
    vec3 w = sqrt(fetch_linear(uv - dx));
    vec3 e = sqrt(fetch_linear(uv + dx));

    vec3 mn = min(c, min(min(n, s), min(w, e)));
    vec3 mx = max(c, max(max(n, s), max(w, e)));

    // Contrast-adaptive limiter: attenuates sharpening near 0 (dark mecha outlines) and
    // near 1 (bright HUD/text highlights) to eliminate white halos and ringing.
    vec3 amp = clamp(min(mn, max(vec3(1.0) - mx, vec3(0.0))) / max(mx, vec3(1e-4)), 0.0, 1.0);
    amp = sqrt(amp);

    float peak = -1.0 / mix(8.0, 5.0, clamp(pp.cas_strength, 0.0, 1.0));
    vec3 weight = amp * peak;
    vec3 rcp_w = 1.0 / (vec3(1.0) + 4.0 * weight);
    vec3 sharpened = clamp((c + (n + s + w + e) * weight) * rcp_w, mn, mx);
    return sharpened * sharpened;
}

void main() {
    vec4 center = texture(texSampler, uv);
    vec3 color_linear = center.rgb;
    if (pp.hdr) {
        color = vec4(color_linear, center.a);
        return;
    }
    if (pp.srgb_input) {
        color_linear = degamma(color_linear);
    }
    color_linear = max(color_linear, vec3(0.0));
    if (pp.cas_strength > 0.001 && pp.texel_x > 0.0 && pp.texel_y > 0.0) {
        color_linear = cas_sharpen(color_linear);
    }
    color = vec4(gamma(color_linear), center.a);
}
