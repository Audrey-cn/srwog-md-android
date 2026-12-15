/*
 * M0 CLI entry point for adb push /data/local/tmp experiments.
 *
 * This is the same generated ps4_main() as the APK, but it runs in a shell process so the
 * recompiled AOT can be tested without rebuilding/installing the APK. Push:
 *   ps4_m0_cli, libguest_aot.so, libSDL3.so, libc++_shared.so, guest_image.bin, app0/
 * and run with M0_BASE=/data/local/tmp/m0.
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "recomp_runtime.h"

extern int ps4_main(int argc, char **argv);

static const char *arg_value(int argc, char **argv, const char *name) {
    for (int i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], name) == 0) return argv[i + 1];
    }
    return NULL;
}

int main(int argc, char **argv) {
    const char *base = arg_value(argc, argv, "--base-dir");
    if (!base || !*base) base = getenv("M0_BASE");
    if (!base || !*base) base = "/data/local/tmp/m0";

    char app0[4096];
    snprintf(app0, sizeof app0, "%s/app0", base);
    setenv("PS4_APP_DIR", app0, 1);
    setenv("PS4RECOMP_DATA_DIR", base, 1);
    if (!getenv("PS4_LANG")) setenv("PS4_LANG", "en_us", 1);
    if (!getenv("PS4_NO_DIALOGS")) setenv("PS4_NO_DIALOGS", "1", 1);
    if (!getenv("PS4_RECOMP_MEM")) setenv("PS4_RECOMP_MEM", "8G", 1);
    if (chdir(base) != 0) {
        perror("chdir");
        return 1;
    }

    static char prog[] = "/app0/eboot.bin";
    static char *main_argv[] = {prog, NULL};
    return ps4_main(1, main_argv);
}
