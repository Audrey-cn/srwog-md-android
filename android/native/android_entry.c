/*
 * Android entry point for the PS4Recomp runtime (M0).
 *
 * SDLActivity loads libmain.so and calls SDL_main(). The generated main.c entry point is
 * compiled with -Dmain=ps4_main; this wrapper prepares the Android paths and starts it on a
 * worker thread with the large stack the recompiled guest needs, because SDLActivity's Java
 * thread stack is small.
 *
 * Environment variables set here are the ones the host runtime reads:
 *   PS4_APP_DIR       directory mapped to /app0 (game files, guest_image.bin)
 *   PS4RECOMP_DATA_DIR writable data directory (saves, settings, logs)
 *
 * On-device layout (all in the app's private files directory):
 *   <base>/app0/guest_image.bin   output of `ps4-recomp -target android`
 *   <base>/app0/...                game content
 *   <base>/runtime.log            stderr of the runtime
 *   <base>/stdout.log             stdout of the runtime
 */
#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <unwind.h>
#include <SDL3/SDL.h>
#include <jni.h>

#define LOG_TAG "PS4RecompAndroid"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

/* M1d observability (AGENTS.md §7.4.2 tool-building): SIGUSR2 dumps the SIGNALLED
 * thread's userspace stack to logcat (tag PS4STACK). `run-as <pkg> kill -USR2 <tid>`
 * per thread gives every blocked/waiting guest thread's call chain on demand - the
 * missing probe that gated the HOME-cycle stall forensics. Guest (AOT) frames may not
 * unwind past the shim boundary; the shim/libc frames alone identify the wait. */
struct ps4_stack_ctx { int n; };

static _Unwind_Reason_Code ps4_stack_cb(struct _Unwind_Context *ctx, void *arg) {
    struct ps4_stack_ctx *c = (struct ps4_stack_ctx *)arg;
    if (c->n >= 24) return _URC_END_OF_STACK;
    uintptr_t pc = (uintptr_t)_Unwind_GetIP(ctx);
    Dl_info info;
    char name[192];
    if (dladdr((void *)pc, &info) && info.dli_sname) {
        const char *file = info.dli_fname ? strrchr(info.dli_fname, '/') : NULL;
        snprintf(name, sizeof name, "%s+0x%zx (%s)", info.dli_sname,
                 (size_t)((char *)pc - (char *)info.dli_saddr), file ? file + 1 : "?");
    } else {
        snprintf(name, sizeof name, "<guest-or-unknown>");
    }
    __android_log_print(ANDROID_LOG_ERROR, "PS4STACK", "tid=%d #%d %p %s",
                        (int)gettid(), c->n, (void *)pc, name);
    c->n++;
    return _URC_NO_REASON;
}

static void ps4_stack_usr2(int sig, siginfo_t *si, void *uctx) {
    (void)sig; (void)si;
    ucontext_t *uc = (ucontext_t *)uctx;
    const uintptr_t pc = (uintptr_t)uc->uc_mcontext.pc;
    const uintptr_t sp = (uintptr_t)uc->uc_mcontext.sp;
    const uintptr_t lr = (uintptr_t)uc->uc_mcontext.regs[30];
    uintptr_t fp = (uintptr_t)uc->uc_mcontext.regs[29];
    __android_log_print(ANDROID_LOG_ERROR, "PS4STACK",
                        "tid=%d INTERRUPT pc=%p sp=%p lr=%p fp=%p", (int)gettid(),
                        (void *)pc, (void *)sp, (void *)lr, (void *)fp);
    /* Frame-pointer walk from the interrupted context (arm64 AOT keeps x29 FP chains):
     * frame record = { saved_fp @ [fp], saved_lr @ [fp+8] }, callers at higher addresses. */
    for (int i = 0; i < 24; i++) {
        if (fp < sp || (fp - sp) > 0x40000u) break; /* off-stack */
        const uintptr_t saved_fp = *(volatile uintptr_t *)fp;
        const uintptr_t ret = *(volatile uintptr_t *)(fp + 8);
        __android_log_print(ANDROID_LOG_ERROR, "PS4STACK", "tid=%d fpwalk #%d ret=%p",
                            (int)gettid(), i, (void *)ret);
        if (ret == 0) break;
        if (saved_fp <= fp || (saved_fp - fp) > 0x10000u) break; /* chain end */
        fp = saved_fp;
    }
    struct ps4_stack_ctx c = {0};
    _Unwind_Backtrace(ps4_stack_cb, &c); /* handler-side chain (libc frames) */
    __android_log_print(ANDROID_LOG_ERROR, "PS4STACK", "tid=%d stack dump end", (int)gettid());
}

static void install_stack_dumper(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = ps4_stack_usr2;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_SIGINFO;
    if (sigaction(SIGUSR2, &sa, NULL) != 0) {
        LOGE("SIGUSR2 stack dumper install failed: %s", strerror(errno));
    } else {
        LOGI("SIGUSR2 stack dumper installed (run-as + kill -USR2 <tid>)");
    }
}

extern int ps4_main(int argc, char **argv);

typedef struct {
    int argc;
    char **argv;
    int rc;
    volatile int done; /* set by the worker so the M1c pump loop can stop (bionic has no
                          pthread_tryjoin_np in the ISO C profile this target compiles) */
} ps4_main_args;

static void *ps4_main_thread(void *opaque) {
    ps4_main_args *a = (ps4_main_args *)opaque;
    LOGI("ps4_main thread entered tid=%d", gettid());
    /* M0 isolation test: keep the worker alive without touching the runtime, so a crash on
       SDLActivity's main thread can be attributed to SDL lifecycle rather than ps4_main. */
    a->rc = ps4_main(a->argc, a->argv);
    LOGI("ps4_main returned %d", a->rc);
    a->done = 1;
    return NULL;
}

/* mkdir -p for the few directories the wrapper creates. */
static void mkdirs(const char *path) {
    char buf[4096];
    if (!path || !*path) return;
    snprintf(buf, sizeof buf, "%s", path);
    for (char *p = buf + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        (void)mkdir(buf, 0755);
        *p = '/';
    }
    (void)mkdir(buf, 0755);
}

static const char *arg_value(int argc, char **argv, const char *name) {
    for (int i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], name) == 0) return argv[i + 1];
    }
    return NULL;
}

/* M1c Phase 3B: pumped variant (defined below); also used by m1c_host.cpp. */
int android_run_pumped(const char *base, void (*pump)(void *), void *arg);

static int android_run(const char *base) {
    return android_run_pumped(base, NULL, NULL);
}

static int g_stderr_pipe[2] = {-1, -1};

static void *stderr_logcat_thread(void *opaque) {
    (void)opaque;
    char buf[1024];
    char line[1024];
    size_t lpos = 0;
    for (;;) {
        ssize_t n = read(g_stderr_pipe[0], buf, sizeof(buf));
        if (n <= 0) break;
        for (ssize_t i = 0; i < n; i++) {
            char c = buf[i];
            if (c == '\n' || lpos + 1 >= sizeof(line)) {
                line[lpos] = '\0';
                if (lpos > 0) {
                    __android_log_print(ANDROID_LOG_INFO, "PS4STDERR", "%s", line);
                }
                lpos = 0;
            } else if (c != '\r') {
                line[lpos++] = c;
            }
        }
    }
    return NULL;
}

extern void ps4_log_drain_sync(double timeout_s);

static void start_stderr_to_logcat(void) {
    if (g_stderr_pipe[0] >= 0) return;
    /* Wait for ps4_log's constructor drain thread to finish its EOF dup2() onto
     * fd 1/2 BEFORE we re-wire them to logcat, otherwise log_drain_thread races
     * after us and points fd 1/2 back at /dev/null. */
    ps4_log_drain_sync(1.0);
    if (pipe(g_stderr_pipe) != 0) return;
    dup2(g_stderr_pipe[1], STDERR_FILENO);
    dup2(g_stderr_pipe[1], STDOUT_FILENO);
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    pthread_t t;
    if (pthread_create(&t, NULL, stderr_logcat_thread, NULL) == 0) {
        pthread_detach(t);
    }
}

/* M1c Phase 3B: same as android_run, but while the guest runs the caller's pump function
 * is driven on THIS (SDL main) thread — the Android window/presenter must be serviced by
 * the thread that created them, and ps4_main needs its own 64 MB stack. */
int android_run_pumped(const char *base, void (*pump)(void *), void *arg) {
    if (!base || !*base) {
        LOGE("no base directory");
        return 1;
    }

    char app0[4096], logpath[4096], outpath[4096];
    snprintf(app0, sizeof app0, "%s/app0", base);
    snprintf(logpath, sizeof logpath, "%s/runtime.log", base);
    snprintf(outpath, sizeof outpath, "%s/stdout.log", base);
    mkdirs(base);
    mkdirs(app0);

    /* Forward stderr/stdout directly to Android logcat (PS4STDERR) so all runtime
     * diagnostics ([libSceVideodec], [ps4-recomp], [AudioOut], etc.) are live-visible. */
    start_stderr_to_logcat();
    install_stack_dumper(); /* M1d: SIGUSR2 per-thread stack probe */
    if (!getenv("PS4_VIDEODEC_LOG")) setenv("PS4_VIDEODEC_LOG", "1", 0);

    setenv("PS4_APP_DIR", app0, 1);
    setenv("PS4RECOMP_DATA_DIR", base, 1);
    /* Android 4 KB-page arm64 kernels use a 39-bit user VA, so the desktop runtime's 2 TB sparse
     * arena cannot be reserved. Probe with a smaller arena to see which guest addresses the
     * game touches; the real fix is a segmented mapping, not an arbitrary smaller arena. */
#if defined(PS4_M0_PROBE_ARENA)
    if (!getenv("PS4_RECOMP_MEM")) setenv("PS4_RECOMP_MEM", PS4_M0_PROBE_ARENA, 1);
#endif
    if (!getenv("PS4_LANG")) setenv("PS4_LANG", "en_us", 1);
    if (!getenv("PS4_NO_DIALOGS")) setenv("PS4_NO_DIALOGS", "1", 1);

    if (chdir(base) != 0) LOGI("chdir(%s) failed: %s", base, strerror(errno));

    LOGI("base=%s app0=%s", base, app0);
    fprintf(stderr, "[android] base=%s app0=%s\n", base, app0);

    /* The guest entry expects the program name the PS4 would have seen. */
    static char prog[] = "/app0/eboot.bin";
    static char *main_argv[] = {prog, NULL};
    ps4_main_args args = {1, main_argv, 1};

    LOGI("host thread tid=%d, creating ps4_main thread (64 MB stack)", gettid());
    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0) {
        LOGE("pthread_attr_init failed");
        return 1;
    }
    /* Recompiled functions keep guest state in host registers and the guest uses large stacks;
       match the 64 MB the desktop main() gives its guest thread. */
    pthread_attr_setstacksize(&attr, 64u << 20);
    pthread_t thread;
    if (pthread_create(&thread, &attr, ps4_main_thread, &args) != 0) {
        LOGE("cannot start ps4_main thread");
        pthread_attr_destroy(&attr);
        return 1;
    }
    LOGI("ps4_main thread started");
    pthread_attr_destroy(&attr);
    if (pump) {
        /* Drive window events / blank frames until the guest returns (~60 Hz). */
        while (!args.done) {
            pump(arg);
            struct timespec ts = {0, 16 * 1000 * 1000};
            nanosleep(&ts, NULL);
        }
        pthread_join(thread, NULL);
        LOGI("runtime finished with %d (pumped)", args.rc);
        return args.rc;
    }
    pthread_join(thread, NULL);
    LOGI("runtime finished with %d", args.rc);
    return args.rc;
}

/* M0 has no presentation surface, so it runs the runtime from a plain Activity instead of
 * SDLActivity: SurfaceView buffer queues hit MIUI/Android render-thread teardown races while
 * the guest exits, hiding the actual guest fault. M1 will reintroduce a surface for Vulkan. */
JNIEXPORT jint JNICALL Java_dev_wie_ps4recomp_MainActivity_ps4Main(
    JNIEnv *env, jobject thiz, jstring jbase) {
    (void)thiz;
    const char *base = (*env)->GetStringUTFChars(env, jbase, NULL);
    int rc = android_run(base);
    (*env)->ReleaseStringUTFChars(env, jbase, base);
    return rc;
}

/* M1d Stage1 (20261214): SurfaceHolder.Callback bridge (MainActivity.java). The Android
 * framework guarantees the surface is valid at surfaceCreated and dead after
 * surfaceDestroyed; these are the authoritative g_surface_fresh writers (window_android.cpp).
 * SDL3 Android delivers NO window event on the same-size surface recycle
 * (onNativeSurfaceCreated pushes nothing; SDL_windowevents.c:126-137 suppresses
 * RESIZED/PIXEL_SIZE_CHANGED when unchanged) - build15 black-resume proof.
 * Logcat via LOGI (not printf): the PS4STDERR pipe drops lines under the SDL_M0DBG spam
 * (build16 cycle window lost the printf marks while M1C_TRACE lines survived). */
extern void ps4_android_mark_surface_fresh(void);
extern void ps4_android_mark_surface_stale(void);

JNIEXPORT void JNICALL Java_dev_wie_ps4recomp_MainActivity_nativeMarkSurfaceFresh(
    JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    LOGI("SURFACE_GATE fresh (SurfaceHolder.surfaceCreated)");
    ps4_android_mark_surface_fresh();
}

JNIEXPORT void JNICALL Java_dev_wie_ps4recomp_MainActivity_nativeMarkSurfaceStale(
    JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    LOGI("SURFACE_GATE stale (SurfaceHolder.surfaceDestroyed)");
    ps4_android_mark_surface_stale();
}

/* M2a (2026-12-14): capsule-button bridge (MainActivity.java on-screen capsules +
 * full-gamepad fold panel). Mask = PS4_PADMAP_* bits (ps4_pad_map.h):
 * 0x2000 CIRCLE, 0x4000 CROSS, 0x1000 TRIANGLE, 0x8000 SQUARE, 0x0008 OPTIONS,
 * 0x0400 L1, 0x0800 R1, 0x0100 L2, 0x0200 R2, 0x0010/0x0020/0x0040/0x0080 dpad. */
extern void ps4_android_input_pulse_buttons(uint32_t mask, uint32_t duration_ms);
extern void ps4_android_input_set_touch_buttons(uint32_t mask, int down);

extern void ps4_android_input_set_gamepad(uint32_t buttons, float lx, float ly, float rx,
                                          float ry, float l2, float r2);

JNIEXPORT void JNICALL Java_dev_wie_ps4recomp_MainActivity_nativeSetGamepad(
    JNIEnv *env, jclass clazz, jint buttons, jfloat lx, jfloat ly, jfloat rx, jfloat ry,
    jfloat l2, jfloat r2) {
    (void)env; (void)clazz;
    ps4_android_input_set_gamepad((uint32_t)buttons, lx, ly, rx, ry, l2, r2);
}

extern void ps4_android_input_set_left_stick(uint8_t x, uint8_t y);

JNIEXPORT void JNICALL Java_dev_wie_ps4recomp_MainActivity_nativeSetLeftStick(
    JNIEnv *env, jclass clazz, jint x, jint y) {
    (void)env; (void)clazz;
    ps4_android_input_set_left_stick((uint8_t)x, (uint8_t)y);
}

JNIEXPORT void JNICALL Java_dev_wie_ps4recomp_MainActivity_nativePulseButton(
    JNIEnv *env, jclass clazz, jint mask) {
    (void)env; (void)clazz;
    ps4_android_input_pulse_buttons((uint32_t)mask, 120);
}

JNIEXPORT void JNICALL Java_dev_wie_ps4recomp_MainActivity_nativeSetButton(
    JNIEnv *env, jclass clazz, jint mask, jboolean down) {
    (void)env; (void)clazz;
    ps4_android_input_set_touch_buttons((uint32_t)mask, down ? 1 : 0);
}

/* M3 (2026-12-14) 画面比例实时热切换 -> Ps4RtGraphics::DisplayScaleMode
 * (shadps4_vk/include/ps4rt_display_scale.h: Stretch=0 / SmartStretch=1 / Fit16x9=2)，
 * "live on the next frame"。设置卡三档：滿屏 / 微拉 / 16:9。 */
extern void ps4_android_set_display_scale(int scale);
extern void ps4_android_set_gesture_sensitivity(int level);
extern void ps4_android_set_direct_touch_suppressed(bool suppressed);

JNIEXPORT void JNICALL Java_dev_wie_ps4recomp_MainActivity_nativeSetDisplayScale(
    JNIEnv *env, jclass clazz, jint scale) {
    (void)env; (void)clazz;
    ps4_android_set_display_scale((int)scale);
}

JNIEXPORT void JNICALL Java_dev_wie_ps4recomp_MainActivity_nativeSetDirectTouchSuppressed(
    JNIEnv *env, jclass clazz, jboolean suppressed) {
    (void)env; (void)clazz;
    ps4_android_set_direct_touch_suppressed(suppressed != JNI_FALSE);
}

JNIEXPORT void JNICALL Java_dev_wie_ps4recomp_MainActivity_nativeSetGestureSensitivity(
    JNIEnv *env, jclass clazz, jint level) {
    (void)env; (void)clazz;
    ps4_android_set_gesture_sensitivity((int)level);
}

/* M4 Stage2 (20261214) 2x 加速：guest 时间轴倍率热切换（1 = 实时，2 = 倍速）。
 * 执行层时间 warp（ps4_vblank_clock.h）：vblank 节流加倍 + guest 睡眠按 1/mult 缩减 +
 * 音频防阻塞丢帧，战斗/地图/过场推进 ~2x。线程安全原子量，运行期随时无感切换。 */
extern void ps4_vblank_set_speed(uint32_t mult);
extern int ps4_android_get_scene_state(void);

JNIEXPORT void JNICALL Java_dev_wie_ps4recomp_MainActivity_nativeSetSpeedMultiplier(
    JNIEnv *env, jclass clazz, jint mult) {
    (void)env; (void)clazz;
    ps4_vblank_set_speed((uint32_t)(mult >= 2 ? 2 : 1));
    LOGI("SPEED mult=%d", mult >= 2 ? 2 : 1);
}

/* M5 (2026-12-14) 场景状态查询（0=过场/Logo/标题/选单, 1=战棋地图/游玩, 2=3D战斗演出）。 */
JNIEXPORT jint JNICALL Java_dev_wie_ps4recomp_MainActivity_nativeGetSceneState(
    JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)ps4_android_get_scene_state();
}

/* M1a: SDL3 + Vulkan clear-screen bring-up (no guest). */
#include "m1_vk_clear.h"
#include "m1b_smoke.h"
/* M1c Phase 3B: shadPS4 Liverpool/Presenter + pumped guest (docs/13 §3 contracts). */
#include "m1c_host.h"

extern void ps4_android_enable_save_picker(void);

__attribute__((visibility("default")))
int SDL_main(int argc, char **argv) {
    /* M1c Phase3A: Android 8 GB memory waterline (总工程师). The desktop default
     * keeps a 512 MB staging upload ring populated at startup (vk_staging_buffer_pool.cpp:27)
     * which alone was ~416 MB of marble's 729 MB GL mtrack. 96 MiB keeps a
     * 6x headroom over a typical PS4 frame upload and is overridable. */
    if (!getenv("PS4RT_STAGING_KEEP_MB")) {
        setenv("PS4RT_STAGING_KEEP_MB", "96", 0);
    }
    if (arg_value(argc, argv, "--m1b-smoke")) {
        return m1b_smoke_main(argc, argv);
    }
    if (arg_value(argc, argv, "--vk-clear")) {
        return m1_vk_clear_main(argc, argv);
    }
    const char *base = arg_value(argc, argv, "--base-dir");
    if (!base || !*base) base = getenv("PS4RECOMP_BASE_DIR");
    if (!base || !*base) base = getenv("HOME");
    /* 让解析出的 base-dir 对所有 native 子系统可见（配置/诊断文件读取，如 ps4rt_vtx_dump）。
       overwrite=0：调用方显式设置的 PS4RECOMP_BASE_DIR 优先。 */
    if (base && *base) setenv("PS4RECOMP_BASE_DIR", base, 0);
    /* M1c Phase 3B: the default path is now the real guest on the shadPS4 GPU seam.
       --m0-null-guest keeps the old null-GPU behaviour for A/B runs. */
    if (arg_value(argc, argv, "--m0-null-guest")) {
        return android_run(base);
    }
    ps4_android_enable_save_picker();
    return m1c_guest_main(argc, argv, base);
}
