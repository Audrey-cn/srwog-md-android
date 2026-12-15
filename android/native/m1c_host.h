/*
 * M1c Phase 3B host: SDL window + shadPS4 Liverpool/Presenter wired into the portable
 * runtime's ps4_gnm_metal_* / ps4_metal_screen_* seam (docs/13 §3 contracts).
 *
 * Replaces ps4_null_gpu.c in the libmain.so target (ps4_m0_cli keeps the null backend).
 * Logic preservation: this file only drives the port's own Presenter/Liverpool API —
 * no game logic is touched.
 */
#ifndef M1C_HOST_H
#define M1C_HOST_H

#ifdef __cplusplus
extern "C" {
#endif

/* Full guest bring-up on the SDL main thread: window -> ElfInfo -> Liverpool+Presenter
 * -> pumped ps4_main worker thread (events + blank frames until the first game flip). */
int m1c_guest_main(int argc, char **argv, const char *base);

#ifdef __cplusplus
}
#endif

#endif /* M1C_HOST_H */
