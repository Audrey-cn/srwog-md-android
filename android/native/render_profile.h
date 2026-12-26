#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>

inline void read_render_profile(const char *base) {
    // M5/M6: optional external perf config (${base}/render_scale.txt) for clean same-APK A/B
    // testing (scale=720|900|1080, cas=0|0.25, anisotropy=0|2|4|8|16, rcas=0|1, fsr1=0|1,
    // vsync=0|1, vtx_throttle=0|1).
    {
        char cfg_path[4096];
        snprintf(cfg_path, sizeof cfg_path, "%s/render_scale.txt", base);
        if (FILE *fp = std::fopen(cfg_path, "r")) {
            char line[128];
            while (std::fgets(line, sizeof line, fp)) {
                char *p = line;
                while (*p == ' ' || *p == '\t') ++p;
                if (*p == '\0' || *p == '#' || *p == '\n' || *p == '\r') continue;
                char *nl = std::strpbrk(p, "\r\n");
                if (nl) *nl = '\0';
                if (std::strncmp(p, "scale=", 6) == 0) {
                    setenv("PS4RT_RENDER_SCALE", p + 6, 1);
                } else if (std::strncmp(p, "cas=", 4) == 0) {
                    setenv("PS4RT_CAS", p + 4, 1);
                } else if (std::strncmp(p, "anisotropy=", 11) == 0) {
                    setenv("PS4RT_ANISOTROPY", p + 11, 1);
                } else if (std::strncmp(p, "rcas=", 5) == 0) {
                    setenv("PS4RT_RCAS", p + 5, 1);
                } else if (std::strncmp(p, "fsr1=", 5) == 0) {
                    setenv("PS4RT_FSR1", p + 5, 1);
                } else if (std::strncmp(p, "vsync=", 6) == 0) {
                    setenv("PS4RT_VSYNC", p + 6, 1);
                } else if (std::strcmp(p, "shader_warmup=0") == 0 ||
                           std::strcmp(p, "shader_warmup=1") == 0) {
                    setenv("PS4RT_SHADER_WARMUP", p + 14, 1);
                } else if (std::strncmp(p, "async_present=", 14) == 0) {
                    setenv("PS4RT_ASYNC_PRESENT", p + 14, 1);
                } else if (std::strncmp(p, "vtx_throttle=", 13) == 0) {
                    setenv("PS4RT_VTX_THROTTLE", p + 13, 1);
                } else if (p[0] >= '0' && p[0] <= '9') {
                    setenv("PS4RT_RENDER_SCALE", p, 1);
                }
            }
            std::fclose(fp);
        }
    }
    // Apply the recovery contract last without modifying the player's normal profile.
    const char *compat = std::getenv("PS4RT_COMPAT");
    if (compat && std::strcmp(compat, "1") == 0) {
        setenv("PS4RT_SHADER_WARMUP", "0", 1);
        setenv("PS4RT_ASYNC_PRESENT", "0", 1);
        setenv("PS4RT_RCAS", "0", 1);
        setenv("PS4RT_FSR1", "0", 1);
        setenv("PS4RT_VSYNC", "1", 1);
    }
}
