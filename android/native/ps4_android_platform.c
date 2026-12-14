/*
 * Android host platform: startup settings and the main-thread event loop (M0).
 *
 * On macOS these live in ps4_metal_screen.m and ps4_settings.m, which are Objective-C/AppKit
 * and cannot be built by the NDK. This file provides the C counterparts for the Android
 * scaffold. The M0 window is a plain SDL window that is never presented into (the null GPU
 * backend does not draw); M1 replaces the presentation path with SDL_GPU/Vulkan.
 */
#include "recomp_runtime.h"
#include "ps4_language.h"

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_lang = PS4_LANG_ENGLISH_US;
static int g_pro = 1;
static int g_upscale;
static int g_hud;
static int g_metal;
static int g_vibration;

static int env_on(const char *name, int fallback) {
    const char *e = getenv(name);
    if (!e || !*e) return fallback;
    return !(e[0] == '0' && e[1] == '\0');
}

void ps4_host_settings_init(void) {
    const int env_lang = ps4_language_from_name(getenv("PS4_LANG"));
    g_lang = env_lang >= 0 ? env_lang : PS4_LANG_ENGLISH_US;
    g_pro = env_on("PS4_PRO", env_on("PS4_NEO_MODE", 1));
    g_upscale = 0; // no MetalFX on Android; Vulkan upscaling is an M1 decision
    g_hud = env_on("MTL_HUD_ENABLED", 0);
    g_metal = 0; // no Metal backend
    g_vibration = env_on("PS4_VIBRATION", 0);
    fprintf(stderr,
            "[ps4-settings] android: language %d, PS4 Pro mode %s, upscaling off, HUD %s, vibration %s\n",
            g_lang, g_pro ? "on" : "off", g_hud ? "on" : "off", g_vibration ? "on" : "off");
}

bool ps4_host_settings_available(void) { return false; }

void ps4_host_settings_show(void *ns_window, void (*closed)(void)) {
    (void)ns_window;
    if (closed) closed();
}

int ps4_host_setting_pro_mode(void) { return g_pro; }
int ps4_host_setting_upscale(void) { return g_upscale; }
int ps4_host_setting_hud(void) { return g_hud; }
int ps4_host_setting_metal(void) { return g_metal; }
int ps4_host_setting_vibration(void) { return g_vibration; }

int ps4_host_ui_language(void) {
    const int env_lang = ps4_language_from_name(getenv("PS4_LANG"));
    return env_lang >= 0 ? env_lang : g_lang;
}

/* M0 has no presentation backend: the null GPU never draws, so this loop must not touch SDL.
 * SDL_Init from the guest thread trips a destroyed-mutex FORTIFY check inside SDL's Android
 * joystick path; M1 will create the Vulkan surface from the real SDL main thread instead.
 * Keep the process alive until Android stops it. */
void ps4_host_run_main_loop(void) {
    fprintf(stderr, "[android] null host loop (no SDL video)\n");
    for (;;) {
        sleep(1);
    }
}
