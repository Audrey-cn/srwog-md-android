package dev.wie.ps4recomp;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.system.ErrnoException;
import android.system.Os;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.animation.DecelerateInterpolator;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.TextView;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import java.util.Collections;

import org.libsdl.app.SDLActivity;

/**
 * M1c–M5 host: SDLActivity runs the SDL3 event loop on the main thread; SDL_main starts the
 * shadPS4 Liverpool/Presenter + ps4_main runtime over the ps4_gnm_metal seam.
 *
 * M5 Native Banpresto Mecha UX:
 *   * Density-aware command geometry and live labels over the decorative radar arc.
 *   * 240ms Mecha Iris Shutter unfold animation (core/arc rotate-lock + 5 staggered wings
 *     along radial rails with overshoot & metallic glint sweep); fast 160ms collapse.
 *   * Hub shifted down (~57.5% height) so Wing 0 (2x speed) clears the top-right game radar.
 *   * 3-Tier self-graduating native touch guide (first-launch radar pulse beacon, 4-gesture
 *     self-graduating feathered bottom strip, tactile crosshair ripple + CLOCK_TICK haptics +
 *     left-edge translucent back pull-tab).
 *   * Full Bluetooth/USB gamepad preservation with bidirectional Touch <-> Gamepad auto-hide.
 *   * The optional virtual pad uses the same positional layout as the physical controller.
 */
public class MainActivity extends SDLActivity {
    // M1d Stage1: SurfaceHolder lifecycle is the ONLY authoritative source for g_surface_fresh.
    private static native void nativeMarkSurfaceFresh();
    private static native void nativeMarkSurfaceStale();

    // M2a: pad bridge (android_entry.c -> ps4_pad_map.h bits).
    private static native void nativePulseButton(int mask);
    private SavePicker savePicker;
    private AndroidGamepad controller;
    private static native void nativeSetGamepad(int buttons, float lx, float ly, float rx, float ry,
                                                float l2, float r2);
    private static native void nativeSetLeftStick(int x, int y);
    private static native void nativeSetButton(int mask, boolean down);
    // M3: live display scale -> Ps4RtGraphics::DisplayScaleMode (ps4rt_display_scale.h).
    private static native void nativeSetDisplayScale(int scale);
    // Wave 3: Blueprint C Layer 2 direct-touch overlay suppression gate.
    private static native void nativeSetDirectTouchSuppressed(boolean suppressed);
    // M3: gesture sensitivity -> window_android.cpp (locked at calibrated medium = 1).
    private static native void nativeSetGestureSensitivity(int level);
    // M4/M6: 3-state speed mode (0 = 1x, 1 = Smart [map 1x / 3D battle 2x], 2 = Always 2x).
    private static native void nativeSetSpeedMultiplier(int mult);
    // M5: 3-state engine scene classifier (0=hidden/movie/title, 1=gameplay map, 2=3D battle).
    private static native int nativeGetSceneState();
    private static native long nativeShaderWarmup();

    private static final int SCENE_HIDDEN       = 0;
    private static final int SCENE_GAMEPLAY_MAP = 1;
    private static final int SCENE_BATTLE_3D    = 2;

    private static final int SPEED_MODE_1X    = 0;
    private static final int SPEED_MODE_SMART = 1;
    private static final int SPEED_MODE_2X    = 2;

    // PS4 pad bits (pkg/runtime/modules/libScePad/ps4_pad_map.h - keep in sync).
    private static final int PAD_OPTIONS  = 0x0008;
    private static final int PAD_L2       = 0x0100;
    private static final int PAD_R2       = 0x0200;
    private static final int PAD_L1       = 0x0400;
    private static final int PAD_R1       = 0x0800;
    private static final int PAD_TRIANGLE = 0x1000;
    private static final int PAD_CIRCLE   = 0x2000;
    private static final int PAD_CROSS    = 0x4000;
    private static final int PAD_SQUARE   = 0x8000;

    // Display scale modes (ps4rt_display_scale.h - keep in sync).
    private static final int SCALE_STRETCH  = 0;
    private static final int SCALE_SMART    = 1;
    private static final int SCALE_FIT_16X9 = 2;
    private static final String SCALE_ENV = "PS4RT_DISPLAY_SCALE";
    private static final String[] SCALE_KEYS = {"stretch", "smart", "fit16x9"};

    // Banpresto aged steel & violet-indigo HUD palette (all values come from HudTheme).
    private static final int STEEL_ICE   = HudTheme.ICE;
    private static final int STEEL_TEXT  = HudTheme.TEXT;
    private static final int STEEL_MUTED = HudTheme.TEXT_MUTED;
    private static final int AMBER_GOLD  = HudTheme.GOLD;

    // 3-Tier Touch Guide persistence.
    private static final String PREFS_GUIDE       = "moon_touch_guide_v1";
    private static final String KEY_BEACON_SEEN   = "beacon_seen";
    private static final String KEY_LEARNED_MASK  = "learned_mask";
    private static final String KEY_AUTO_SKIP     = "auto_skip_battle";
    private static final String KEY_DISPLAY_SCALE = "display_scale_mode";

    private static final int GESTURE_TAP     = 1 << 0; // 單指點選確認
    private static final int GESTURE_DRAG    = 1 << 1; // 按住拖曳搖桿
    private static final int GESTURE_BACK    = 1 << 2; // 左緣滑動返回
    private static final int GESTURE_RADIAL  = 1 << 3; // 右緣指令盤
    private static final int GESTURE_ALL     = 0x0F;

    private static final String[] GUIDE_ITEMS = {
            "單指點選確認",
            "按住拖曳搖桿",
            "左緣滑動返回",
            "右緣指令盤"
    };

    private FrameLayout overlayRoot;
    private FrameLayout handleZone;
    private WorkshopDock workshopBar;
    private TacticalInput tacticalInput;
    private VirtualPadView virtualPad;
    private boolean virtualPadEnabled;
    private HudGaugeBar padTransparency;
    private static final String KEY_PAD_TRANSPARENCY = "pad_transparency";
    private ImageView edgeAnchorView;
    private BeaconPulseView beaconPulseView;
    private TextView beaconBanner;
    private RadialCommandView radialView;
    private HudBadgeView speedBadgeView;
    private HudBadgeView autoSkipBadgeView;
    private FeatheredCoachView coachBar;
    private FeedbackOverlayView feedbackView;

    // Decorative images contain no text.
    private Bitmap bmpEdgeAnchor;
    private Bitmap bmpRadarArc;

    private SharedPreferences guidePrefs;
    private boolean beaconSeen = false;
    private boolean beaconActive = false;
    private int learnedMask = 0;
    private int recentLearnedBit = 0;
    private int speedMode = SPEED_MODE_1X;
    // Force the first native sync even when an Activity reuses a running runtime.
    private int appliedSpeedMult = 0;
    private boolean autoSkipBattle = false;
    private int displayScaleMode = SCALE_STRETCH;
    private boolean gamepadAttached = false;
    private int currentSceneState = SCENE_HIDDEN;
    private boolean anchorRecessed = false;

    // Gesture tracking for Tier 2 graduation & Tier 3 tactile feedback.
    private boolean trackGameplayTouch = false;
    private float touchDownX, touchDownY;
    private long touchDownMs = 0;
    private boolean touchMoved = false;
    private boolean touchMulti = false;

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private long lastBackPressedAt = -1;
    private Object backInvokedCallback; // OnBackInvokedCallback on API 33+

    private final Runnable beaconTimeoutTask = this::dismissBeacon;
    private final Runnable anchorIdleRecessTask = () -> {
        if (currentSceneState == SCENE_GAMEPLAY_MAP
                && (radialView == null || !radialView.isShowingOrOpening())
                && !beaconActive) {
            anchorRecessed = true;
            applyAnchorState(true);
        }
    };
    private boolean warmupFinished;
    private HudBadgeView warmupBadge;
    private long warmupStarted;

    private void updateWarmupBadge() {
        if (warmupFinished) return;
        long progress;
        try {
            progress = nativeShaderWarmup();
        } catch (UnsatisfiedLinkError unavailable) {
            progress = -1;
        }
        if (progress < 0) {
            warmupFinished = true;
            if (warmupBadge != null) {
                overlayRoot.removeView(warmupBadge);
                warmupBadge = null;
            }
            return;
        }
        long total = progress >>> 32;
        if (total == 0) return;
        long now = SystemClock.uptimeMillis();
        if (warmupStarted == 0) warmupStarted = now;
        if (now - warmupStarted < 200) return;
        if (warmupBadge == null) {
            warmupBadge = newStatusBadge();
            overlayRoot.addView(warmupBadge, new FrameLayout.LayoutParams(
                    dp(320), dp(64), Gravity.CENTER));
            warmupBadge.setVisibility(View.VISIBLE);
        }
        warmupBadge.setText("正在准备着色器管线  " + (progress & 0xffffffffL) + " / " + total);
    }

    private final Runnable scenePollTask = new Runnable() {
        @Override
        public void run() {
            updateWarmupBadge();
            savePicker.sync();
            int nextState = SCENE_GAMEPLAY_MAP;
            try {
                nextState = nativeGetSceneState();
            } catch (Throwable ignored) {
                nextState = SCENE_GAMEPLAY_MAP;
            }
            if (nextState != currentSceneState) {
                onSceneStateChanged(nextState);
            }
            mainHandler.postDelayed(this, 200);
        }
    };
    private final Runnable clearRecentLearnTask = () -> {
        recentLearnedBit = 0;
        updateCoachBar(radialView != null && radialView.isShowingOrOpening());
    };
    private final Runnable autoSkipBattleTask = new Runnable() {
        @Override
        public void run() {
            int liveScene = currentSceneState;
            try {
                liveScene = nativeGetSceneState();
            } catch (Throwable ignored) {
            }
            if (!savePicker.active() && autoSkipBattle && liveScene == SCENE_BATTLE_3D) {
                try {
                    android.util.Log.i("PS4RecompAndroid", "AUTO_SKIP_BATTLE pulse PAD_CROSS in SCENE_BATTLE_3D");
                    nativePulseButton(PAD_CROSS);
                } catch (Throwable ignored) {
                }
                mainHandler.postDelayed(this, 1000);
            }
        }
    };

    private final SurfaceHolder.Callback surfaceGate = new SurfaceHolder.Callback() {
        @Override
        public void surfaceCreated(SurfaceHolder holder) {
            nativeMarkSurfaceFresh();
        }

        @Override
        public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
            nativeMarkSurfaceFresh();
        }

        @Override
        public void surfaceDestroyed(SurfaceHolder holder) {
            nativeMarkSurfaceStale();
        }
    };

    private StartupSession startup;
    private FrameMeter meter;
    private final java.util.concurrent.CountDownLatch closeStartup =
            new java.util.concurrent.CountDownLatch(1);

    // Called synchronously by the compatibility renderer on the SDL thread.
    // A failed Vulkan constructor cannot be resumed in this process. Keep the UI
    // responsive for feedback, and return only when the player closes it.
    private void onVulkanStartup(String detail, boolean fatal) {
        startup.vulkan(detail, fatal);
        if (!fatal) return;
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) { closeStartup.countDown(); return; }
            String gpu;
            try { gpu = new StartupPolicy(startup.value("probe"), false).details; }
            catch (IllegalArgumentException ignored) { gpu = "未记录系统驱动"; }
            String report = startup.report(gpu, "图形初始化未完成");
            String explanation = detail.contains("VK_KHR_push_descriptor")
                    ? "当前驱动缺少游戏必需的 VK_KHR_push_descriptor 扩展，无法开始渲染。" : detail;
            android.app.AlertDialog dialog = new android.app.AlertDialog.Builder(this,
                    android.R.style.Theme_Material_Dialog_Alert)
                    .setTitle("图形初始化未完成")
                    .setMessage("已停止本次启动，游戏数据和存档保留。请发送报告以便排查。\n\n"
                            + explanation + (ReleaseFeed.enabled() ?
                                    "\n\n关闭后长按游戏图标，选择「下载运行环境」检查兼容修复。" :
                                    "\n\n关闭后长按游戏图标，选择「图形与启动」检查设备兼容性。"))
                    .setCancelable(false)
                    .setPositiveButton("反馈问题", null)
                    .setNegativeButton("关闭游戏", (d, which) -> closeStartup.countDown())
                    .show();
            dialog.getButton(android.app.AlertDialog.BUTTON_POSITIVE)
                    .setOnClickListener(v -> Feedback.open(this, report));
        });
        try { closeStartup.await(); }
        catch (InterruptedException interrupted) { Thread.currentThread().interrupt(); }
    }

    // SDL also requests an orientation when it creates or resizes its window.
    // Keep both landscape directions available even if the system is rotation locked.
    @Override public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        final int mode = android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
        if (getRequestedOrientation() != mode) setRequestedOrientation(mode);
    }

    private static String loadedRuntime;
    private static boolean runtimeChosen;

    @Override public void loadLibraries() {
        NativeUpdates updates = new NativeUpdates(this);
        if (!runtimeChosen) {
            try {
                java.io.File runtime = updates.resolve(CpuRuntime.compatible(this),
                        StartupPolicy.TURNIP.equals(startup.value("requested")));
                loadedRuntime = runtime == null ? null : runtime.getAbsolutePath();
            } catch (Exception invalid) {
                startup.vulkan("运行库或驱动校验失败，请重新启动", true);
                throw new IllegalStateException("Native update unavailable. Restart the game.", invalid);
            }
        }
        if (loadedRuntime == null) super.loadLibraries();
        else {
            try {
                System.loadLibrary("SDL3");
                System.load(loadedRuntime);
                android.util.Log.i("GraphicsBoot", "Loaded signed " + updates.status());
            } catch (LinkageError | SecurityException bad) {
                updates.restoreInvalid();
                startup.vulkan("运行库加载失败，请重新启动", true);
                throw bad;
            }
        }
        runtimeChosen = true;
    }

    @Override protected String getMainSharedObject() {
        return loadedRuntime == null ? super.getMainSharedObject() : loadedRuntime;
    }

    @Override protected String[] getLibraries() {
        return CpuRuntime.compatible(this) ? new String[]{"SDL3", "main_compat"} : super.getLibraries();
    }

    @Override
    public void onCreate(Bundle savedInstanceState) {
        startup = new StartupSession(this);
        // A task restored directly by Android after process death needs its driver environment.
        if (!StartupSession.running) {
            startup.reconcile();
            try {
                StartupPolicy gpu = new StartupPolicy(startup.value("probe"),
                        new java.io.File(getApplicationInfo().nativeLibraryDir, "libvulkan_freedreno.so").isFile());
                StartupPolicy.Plan plan = startup.auto(gpu);
                if (plan != null) startup.prepare(plan);
            } catch (Exception unavailable) {
                android.util.Log.w("GraphicsBoot", "Unable to restore previous profile");
            }
        }
        if (!StartupSession.running) {
            // Finish before SDL can load a guest library or consume a trial slot.
            startActivity(new android.content.Intent(this, StartupActivity.class));
            finish();
            super.onCreate(null);
            return;
        }
        guidePrefs = getSharedPreferences(PREFS_GUIDE, MODE_PRIVATE);
        String initialScale = System.getenv(SCALE_ENV);
        int fallback = SCALE_KEYS[SCALE_FIT_16X9].equals(initialScale) ? SCALE_FIT_16X9
                : SCALE_KEYS[SCALE_SMART].equals(initialScale) ? SCALE_SMART : SCALE_STRETCH;
        displayScaleMode = Math.max(SCALE_STRETCH, Math.min(SCALE_FIT_16X9,
                guidePrefs.getInt(KEY_DISPLAY_SCALE, fallback)));
        publishWindowScale();
        super.onCreate(savedInstanceState);
        if (mBrokenLibraries) {
            finish();
            return;
        }
        startup.stage("创建游戏窗口");
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        applyFullscreenImmersive();
        attachSurfaceGate();
        if (mSurface != null) tacticalInput = new TacticalInput(mSurface, mainHandler, MainActivity::nativeSetButton,
                MainActivity::nativeSetLeftStick, () -> nativeGetSceneState() == SCENE_BATTLE_3D);

        controller = new AndroidGamepad(getSystemService(android.hardware.input.InputManager.class),
                mainHandler, MainActivity::nativeSetGamepad,
                () -> setOverlayHidden(true), () -> setOverlayHidden(false));
        beaconSeen = guidePrefs.getBoolean(KEY_BEACON_SEEN, false);
        learnedMask = guidePrefs.getInt(KEY_LEARNED_MASK, 0) & GESTURE_ALL;
        // Speed belongs to this session. Never restore a previous fast-forward mode.
        autoSkipBattle = guidePrefs.getBoolean(KEY_AUTO_SKIP, false);

        loadAgedMechaSprites();
        buildNativeOverlay();
        // Keep the picker above both SDL and the gamepad-hidden touch overlay.
        savePicker = new SavePicker(this, () -> {
            cancelTacticalInput();
            controller.clear();
            closeAllPanelsImmediate();
            lastBackPressedAt = -1;
            nativeSetDirectTouchSuppressed(true);
        }, () -> nativeSetDirectTouchSuppressed(gamepadAttached || virtualPadEnabled));
        addContentView(savePicker, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        applyEffectiveSpeedAndBadges(false);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            OnBackInvokedCallback cb = this::handleSystemBack;
            backInvokedCallback = cb;
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    OnBackInvokedDispatcher.PRIORITY_DEFAULT, cb);
        }

        // Apply persisted 3-way display scale (Stretch / SmartStretch / Fit16x9) & calibrated gesture feel.
        try {
            nativeSetDisplayScale(displayScaleMode);
            nativeSetGestureSensitivity(1);
        } catch (Throwable ignored) {
            // Legacy native fallback.
        }
    }

    @Override
    public void onPause() {
        startup.foreground(false);
        if (meter != null) meter.stop();
        if (controller != null) controller.clear();
        cancelTacticalInput();
        // A pending back press and auto-skip input belong to this foreground session.
        lastBackPressedAt = -1;
        mainHandler.removeCallbacks(scenePollTask);
        mainHandler.removeCallbacks(autoSkipBattleTask);
        super.onPause();
    }

    @Override
    public void onResume() {
        super.onResume();
        startup.foreground(true);
        if (meter != null) meter.start();
        if (overlayRoot == null) return;
        mainHandler.removeCallbacks(scenePollTask);
        mainHandler.post(scenePollTask);
        // If the scene hasn't changed, the poll won't re-arm auto-skip.
        mainHandler.removeCallbacks(autoSkipBattleTask);
        if (autoSkipBattle && currentSceneState == SCENE_BATTLE_3D) {
            mainHandler.postDelayed(autoSkipBattleTask, 450);
        }
    }

    @Override
    public void onDestroy() {
        closeStartup.countDown();
        if (meter != null) meter.stop();
        if (controller != null) controller.close();
        cancelTacticalInput();
        mainHandler.removeCallbacksAndMessages(null);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU && backInvokedCallback != null) {
            getOnBackInvokedDispatcher().unregisterOnBackInvokedCallback(
                    (OnBackInvokedCallback) backInvokedCallback);
            backInvokedCallback = null;
        }
        super.onDestroy();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            applyFullscreenImmersive();
        } else {
            if (controller != null) controller.clear();
            cancelTacticalInput();
            trackGameplayTouch = false;
            if (radialView != null) radialView.cancelWheelGesture();
        }
    }

    /** True full-screen over display cutout + sticky immersive. */
    private void applyFullscreenImmersive() {
        WindowManager.LayoutParams lp = getWindow().getAttributes();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            lp.layoutInDisplayCutoutMode =
                    WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        }
        getWindow().setAttributes(lp);
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_FULLSCREEN);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.setSystemBarsBehavior(
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                c.hide(WindowInsets.Type.systemBars());
            }
        }
    }

    private void attachSurfaceGate() {
        SurfaceView surface = mSurface;
        if (surface == null) {
            return;
        }
        SurfaceHolder holder = surface.getHolder();
        holder.addCallback(surfaceGate);
        if (holder.getSurface() != null && holder.getSurface().isValid()) {
            nativeMarkSurfaceFresh();
        }
    }

    private Bitmap decodeNodpi(int resId) {
        try {
            BitmapFactory.Options opts = new BitmapFactory.Options();
            opts.inScaled = false;
            opts.inPreferredConfig = Bitmap.Config.ARGB_8888;
            return BitmapFactory.decodeResource(getResources(), resId, opts);
        } catch (Throwable ignored) {
            return null;
        }
    }

    private void loadAgedMechaSprites() {
        bmpEdgeAnchor       = decodeNodpi(R.drawable.mecha_edge_anchor);
        bmpRadarArc         = decodeNodpi(R.drawable.mecha_radar_arc);
    }

    // =========================================================================
    // Native Aged Banpresto Mecha Overlay + 3-Tier Touch Guide
    // =========================================================================

    private HudBadgeView newStatusBadge() {
        HudBadgeView badge = new HudBadgeView(this);
        badge.setTextSize(15);
        badge.setTextColor(HudTheme.TEXT);
        badge.setVisibility(View.GONE);
        return badge;
    }

    private void buildNativeOverlay() {
        overlayRoot = new FrameLayout(this);
        overlayRoot.setClickable(false);
        overlayRoot.setFocusable(false);

        virtualPad = new VirtualPadView(this, controller::virtualInput);
        overlayRoot.addView(virtualPad, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        // Layer 0: Tier 3 tactile feedback (tap crosshair ripple & left-edge back pull-tab).
        feedbackView = new FeedbackOverlayView(this);
        overlayRoot.addView(feedbackView, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        // Layer 1: Tier 1 first-launch cold-blue radar pulse ring aligned to 0px right bezel.
        beaconPulseView = new BeaconPulseView(this);
        beaconPulseView.setVisibility(View.GONE);
        FrameLayout.LayoutParams pulseLp = new FrameLayout.LayoutParams(dp(84), dp(84),
                Gravity.END | Gravity.CENTER_VERTICAL);
        pulseLp.rightMargin = 0;
        pulseLp.topMargin = dp(24);
        overlayRoot.addView(beaconPulseView, pulseLp);

        // Layer 2: 0px FLUSH-DOCKED Banpresto aged steel side-hatch (mecha_edge_anchor.png).
        // Exclude exactly the current touch bounds from system Back, including after a scene change.
        handleZone = new FrameLayout(this);
        handleZone.setClickable(true);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            handleZone.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
                int w = r - l, h = b - t;
                if (w > 0 && h > 0) {
                    v.setSystemGestureExclusionRects(
                            Collections.singletonList(new Rect(0, 0, w, h)));
                }
            });
        }
        edgeAnchorView = new ImageView(this);
        edgeAnchorView.setScaleType(ImageView.ScaleType.FIT_END);
        if (bmpEdgeAnchor != null) {
            edgeAnchorView.setImageBitmap(bmpEdgeAnchor);
        } else {
            edgeAnchorView.setBackgroundColor(0xaa5a96d8);
        }
        // Start retracted off-bezel during boot/logos/movies until real gameplay begins.
        edgeAnchorView.setAlpha(0f);
        edgeAnchorView.setTranslationX(dpf(26f));
        FrameLayout.LayoutParams anchorImgLp = new FrameLayout.LayoutParams(dp(24), dp(56),
                Gravity.END | Gravity.CENTER_VERTICAL);
        handleZone.addView(edgeAnchorView, anchorImgLp);
        handleZone.setOnTouchListener(new View.OnTouchListener() {
            float downX, downY;
            boolean dragging, inMargin, moved;

            @Override
            public boolean onTouch(View v, MotionEvent ev) {
                switch (ev.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        downX = ev.getRawX();
                        downY = ev.getRawY();
                        inMargin = ev.getX() < v.getWidth() - dp(24);
                        dragging = moved = false;
                        if (currentSceneState != SCENE_HIDDEN) {
                            wakeAnchorTemporarily();
                        }
                        return true;
                    case MotionEvent.ACTION_POINTER_DOWN:
                        moved = true;
                        cancelTacticalInput();
                        return true;
                    case MotionEvent.ACTION_MOVE:
                        if (Math.hypot(ev.getRawX() - downX, ev.getRawY() - downY)
                                > dp(FloatingStick.TAP_SLOP_DP)) moved = true;
                        int pull = currentSceneState == SCENE_HIDDEN ? 18
                                : (inMargin ? FloatingStick.TAP_SLOP_DP : 12);
                        if (!dragging && (downX - ev.getRawX()) > dp(pull)) {
                            // Even in SCENE_HIDDEN (movies/title), an intentional inward edge pull
                            // still opens the radial command wheel (e.g. Skip / Exit).
                            dragging = true;
                            v.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                            openRadial();
                        }
                        return true;
                    case MotionEvent.ACTION_UP:
                        if (!dragging) {
                            if (currentSceneState != SCENE_HIDDEN) {
                                // The invisible swipe margin overlaps the right end of long rows.
                                // Keep the visible handle and intentional swipes for the wheel.
                                if (!virtualPadEnabled && inMargin && !moved && tacticalInput != null
                                        && ev.isFromSource(InputDevice.SOURCE_TOUCHSCREEN)
                                        && ev.getEventTime() - ev.getDownTime() < FloatingStick.TAP_MS
                                        && Math.hypot(ev.getRawX() - downX, ev.getRawY() - downY)
                                                <= dp(FloatingStick.TAP_SLOP_DP)) {
                                    tacticalInput.tapUnderHandle(ev.getEventTime(),
                                            MainActivity.this::toggleRadial);
                                    return true;
                                }
                                v.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                                toggleRadial();
                            }
                        }
                        return true;
                    case MotionEvent.ACTION_CANCEL:
                        cancelTacticalInput();
                        if (currentSceneState != SCENE_HIDDEN) {
                            scheduleAnchorRecess(3500);
                        }
                        return true;
                    default:
                        return false;
                }
            }
        });
        overlayRoot.addView(handleZone, handleLayout(currentSceneState));

        // Layer 3: Tier 1 first-launch Banpresto callout banner (deferred until SCENE_GAMEPLAY_MAP).
        beaconBanner = new TextView(this);
        beaconBanner.setText("◄ 點此展開戰術指令盤（含 2× 加速）");
        beaconBanner.setTextSize(14f);
        beaconBanner.setLetterSpacing(0.05f);
        beaconBanner.setTextColor(STEEL_TEXT);
        beaconBanner.setTypeface(HudTheme.TYPEFACE);
        beaconBanner.setShadowLayer(dpf(2f), 0f, dpf(1f), 0xcc040814);
        beaconBanner.setPadding(dp(12), dp(6), dp(12), dp(6));
        HudPlateDrawable bannerBg = new HudPlateDrawable(dp(HudTheme.CHAMFER_DP));
        bannerBg.setPalette(HudTheme.PLATE_SOFT_TOP, HudTheme.PLATE_SOFT_MID,
                HudTheme.PLATE_SOFT_BOTTOM, HudTheme.BORDER_SOFT, HudTheme.ICE);
        beaconBanner.setBackground(bannerBg);
        beaconBanner.setClickable(false);
        beaconBanner.setFocusable(false);
        beaconBanner.setVisibility(View.GONE);
        FrameLayout.LayoutParams bannerLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.END | Gravity.CENTER_VERTICAL);
        bannerLp.rightMargin = dp(32);
        bannerLp.topMargin = dp(24);
        overlayRoot.addView(beaconBanner, bannerLp);

        // Live status labels retain the whole touch target around the visible plate.
        speedBadgeView = newStatusBadge();
        speedBadgeView.setOnClickListener(v -> {
            v.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
            setSpeedMode(SPEED_MODE_1X);
        });
        FrameLayout.LayoutParams badgeLp = new FrameLayout.LayoutParams(dp(112), dp(48),
                Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        badgeLp.topMargin = dp(2);
        overlayRoot.addView(speedBadgeView, badgeLp);

        autoSkipBadgeView = newStatusBadge();
        autoSkipBadgeView.setTextColor(AMBER_GOLD);
        autoSkipBadgeView.setText("自動跳過");
        autoSkipBadgeView.setOnClickListener(v -> {
            v.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
            setAutoSkipBattle(false);
        });
        FrameLayout.LayoutParams skipBadgeLp = new FrameLayout.LayoutParams(dp(112), dp(48),
                Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        skipBadgeLp.topMargin = dp(2);
        overlayRoot.addView(autoSkipBadgeView, skipBadgeLp);

        if (startup.prefs.getBoolean("showFps", false))
            meter = new FrameMeter(overlayRoot, mainHandler, startup.prefs);
        buildWorkshopBar();

        // The wheel stays above all other touch targets.
        radialView = new RadialCommandView(this);
        radialView.setVisibility(View.GONE);
        overlayRoot.addView(radialView, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        buildPadTransparency();

        // Layer 6: Tier 2 self-graduating translucent feathered bottom guide strip (24dp).
        // Starts GONE during boot/movies/title; reveals cleanly once SCENE_GAMEPLAY_MAP begins.
        coachBar = new FeatheredCoachView(this);
        coachBar.setVisibility(View.GONE);
        FrameLayout.LayoutParams coachLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(24),
                Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        coachLp.bottomMargin = dp(8);
        overlayRoot.addView(coachBar, coachLp);
        updateCoachBar(false);

        addContentView(overlayRoot, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }

    private void cancelTacticalInput() {
        if (tacticalInput != null) tacticalInput.cancel();
        if (virtualPadEnabled && virtualPad != null) virtualPad.releaseAll();
    }

    private void toggleVirtualPad() {
        cancelTacticalInput();
        trackGameplayTouch = false;
        virtualPadEnabled = !virtualPadEnabled;
        virtualPad.setVisibility(virtualPadEnabled ? View.VISIBLE : View.GONE);
        updateCoachBar(true);
        radialView.invalidate();
    }

    private void buildPadTransparency() {
        int initial = guidePrefs.getInt(KEY_PAD_TRANSPARENCY, 35);
        padTransparency = new HudGaugeBar(this, initial, new HudGaugeBar.Listener() {
            @Override public void onChanged(int level) {
                virtualPad.setAlpha(1f - level / 100f);
            }
            @Override public void onReleased(int level) {
                guidePrefs.edit().putInt(KEY_PAD_TRANSPARENCY, level).apply();
            }
        });
        virtualPad.setAlpha(1f - initial / 100f);
        // Top center-right safe zone: clear of the bottom-left portrait frame, the left
        // dpad/stick cluster, the top-right radar arc and the fixed radial wheel geometry.
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(dp(303), dp(48),
                Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        lp.topMargin = dp(6);
        padTransparency.setTranslationX(dpf(48f));
        padTransparency.setVisibility(View.GONE);
        overlayRoot.addView(padTransparency, lp);
    }

    private void buildWorkshopBar() {
        workshopBar = new WorkshopDock(this, (index, key) -> {
            if (key == 0) {
                workshopBar.setVisibility(View.GONE);
                updateCoachBar(false);
            } else {
                nativePulseButton(key);
            }
        });
        workshopBar.setVisibility(View.GONE);
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(48),
                Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        lp.bottomMargin = dp(4);
        overlayRoot.addView(workshopBar, lp);
    }

    private FrameLayout.LayoutParams handleLayout(int scene) {
        // Enlarge the invisible target, keeping the artwork and its center fixed.
        boolean gameplay = scene != SCENE_HIDDEN;
        FrameLayout.LayoutParams layout = new FrameLayout.LayoutParams(
                dp(gameplay ? 72 : 52), dp(gameplay ? 128 : 76),
                Gravity.END | Gravity.CENTER_VERTICAL);
        layout.topMargin = dp(24);
        return layout;
    }

    private void onSceneStateChanged(int nextState) {
        if ((nextState == SCENE_HIDDEN) != (currentSceneState == SCENE_HIDDEN)) {
            handleZone.setLayoutParams(handleLayout(nextState));
        }
        currentSceneState = nextState;
        if ((nextState == SCENE_HIDDEN || nextState == SCENE_BATTLE_3D)
                && workshopBar != null && workshopBar.getVisibility() == View.VISIBLE) {
            workshopBar.setVisibility(View.GONE);
        }
        mainHandler.removeCallbacks(anchorIdleRecessTask);
        if (nextState == SCENE_GAMEPLAY_MAP) {
            anchorRecessed = false;
            applyAnchorState(true);
            if (!beaconSeen && !beaconActive && !gamepadAttached) {
                triggerGameplayBeacon();
            } else {
                scheduleAnchorRecess(3500);
            }
        } else if (nextState == SCENE_BATTLE_3D) {
            anchorRecessed = true;
            if (beaconActive) {
                dismissBeacon();
            }
            applyAnchorState(true);
        } else {
            // SCENE_HIDDEN: logos / black / CG movies / title / mode select
            anchorRecessed = false;
            if (beaconActive) {
                // Pause beacon without marking seen if we haven't interacted yet.
                beaconActive = false;
                mainHandler.removeCallbacks(beaconTimeoutTask);
                if (beaconPulseView != null) {
                    beaconPulseView.stopPulse();
                    beaconPulseView.setVisibility(View.GONE);
                }
                if (beaconBanner != null) {
                    beaconBanner.animate().cancel();
                    beaconBanner.setVisibility(View.GONE);
                }
            }
            applyAnchorState(true);
        }
        if (nextState == SCENE_BATTLE_3D && autoSkipBattle) {
            mainHandler.removeCallbacks(autoSkipBattleTask);
            mainHandler.postDelayed(autoSkipBattleTask, 450);
        } else {
            mainHandler.removeCallbacks(autoSkipBattleTask);
        }
        applyEffectiveSpeedAndBadges(true);
        updateCoachBar(radialView != null && radialView.isShowingOrOpening());
    }

    private void triggerGameplayBeacon() {
        beaconActive = true;
        if (beaconPulseView != null) {
            beaconPulseView.startPulse();
        }
        if (beaconBanner != null) {
            beaconBanner.animate().cancel();
            beaconBanner.setAlpha(0f);
            beaconBanner.setVisibility(View.VISIBLE);
            beaconBanner.animate().alpha(1f).setDuration(280).start();
        }
        mainHandler.removeCallbacks(beaconTimeoutTask);
        mainHandler.postDelayed(beaconTimeoutTask, 6500);
    }

    private void wakeAnchorTemporarily() {
        mainHandler.removeCallbacks(anchorIdleRecessTask);
        anchorRecessed = false;
        if (edgeAnchorView != null) {
            edgeAnchorView.animate().cancel();
            edgeAnchorView.animate().translationX(0f).alpha(1.0f).setDuration(140).start();
        }
    }

    private void scheduleAnchorRecess(long delayMs) {
        mainHandler.removeCallbacks(anchorIdleRecessTask);
        if (currentSceneState == SCENE_GAMEPLAY_MAP) {
            mainHandler.postDelayed(anchorIdleRecessTask, delayMs);
        }
    }

    private void applyAnchorState(boolean animate) {
        if (edgeAnchorView == null) return;
        final boolean radialOpen = (radialView != null && radialView.isOpening());
        float targetTx;
        float targetAlpha;
        long dur;
        if (radialOpen) {
            targetTx = dpf(26f);   // cleanly stowed while iris hub ('收起') takes over
            targetAlpha = 0f;
            dur = 120;
        } else if (currentSceneState == SCENE_HIDDEN) {
            targetTx = dpf(26f);   // retracted completely into right bezel
            targetAlpha = 0f;
            dur = 260;
        } else if (currentSceneState == SCENE_BATTLE_3D) {
            targetTx = dpf(13.5f); // ultra-stealth hairline glowing seam in 3D battle
            targetAlpha = 0.38f;
            dur = 280;
        } else if (anchorRecessed) {
            targetTx = dpf(10.5f); // recessed idle bezel lip on map (glow seam visible, arrow stowed)
            targetAlpha = 0.56f;
            dur = 360;
        } else {
            targetTx = 0f;         // full 0px flush-docked Banpresto side-hatch
            targetAlpha = 0.88f;
            dur = 220;
        }
        edgeAnchorView.animate().cancel();
        if (animate) {
            edgeAnchorView.animate()
                    .translationX(targetTx)
                    .alpha(targetAlpha)
                    .setDuration(dur)
                    .setInterpolator(new DecelerateInterpolator(1.3f))
                    .start();
        } else {
            edgeAnchorView.setTranslationX(targetTx);
            edgeAnchorView.setAlpha(targetAlpha);
        }
    }

    private void dismissBeacon() {
        mainHandler.removeCallbacks(beaconTimeoutTask);
        beaconActive = false;
        if (!beaconSeen) {
            beaconSeen = true;
            if (guidePrefs != null) {
                guidePrefs.edit().putBoolean(KEY_BEACON_SEEN, true).apply();
            }
        }
        if (beaconPulseView != null && beaconPulseView.getVisibility() == View.VISIBLE) {
            beaconPulseView.stopPulse();
            beaconPulseView.setVisibility(View.GONE);
        }
        if (beaconBanner != null && beaconBanner.getVisibility() == View.VISIBLE) {
            beaconBanner.animate().alpha(0f).setDuration(340).withEndAction(() -> {
                if (beaconBanner != null) beaconBanner.setVisibility(View.GONE);
            }).start();
        }
        scheduleAnchorRecess(3500);
    }

    private void markGestureLearned(int bit) {
        if ((learnedMask & bit) != 0) {
            return;
        }
        learnedMask = (learnedMask | bit) & GESTURE_ALL;
        recentLearnedBit = bit;
        if (guidePrefs != null) {
            guidePrefs.edit().putInt(KEY_LEARNED_MASK, learnedMask).apply();
        }
        updateCoachBar(radialView != null && radialView.isShowingOrOpening());
        mainHandler.removeCallbacks(clearRecentLearnTask);
        mainHandler.postDelayed(clearRecentLearnTask, 800);
    }

    private void updateCoachBar(boolean radialOpen) {
        if (coachBar == null) return;
        virtualPad.setWheelOpen(radialOpen && virtualPadEnabled);
        boolean showGauge = radialOpen && virtualPadEnabled && !gamepadAttached
                && !radialView.confirmExit;
        int gaugeVisibility = showGauge ? View.VISIBLE : View.GONE;
        boolean gaugeChanged = padTransparency.getVisibility() != gaugeVisibility;
        padTransparency.setVisibility(gaugeVisibility);
        if (gaugeChanged) {
            // The gauge occupies the top-centre safe zone; hide the status badges
            // while it is shown and restore them as soon as it closes.
            applyEffectiveSpeedAndBadges(true);
        }
        if (virtualPadEnabled || gamepadAttached || (workshopBar != null && workshopBar.getVisibility() == View.VISIBLE)) {
            coachBar.setVisibility(View.GONE);
            return;
        }
        if (radialOpen) {
            // While radial is open, softly show the complete quick reminder at bottom.
            coachBar.setSummaryMode(true, learnedMask, recentLearnedBit);
            coachBar.animate().cancel();
            coachBar.setVisibility(View.VISIBLE);
            coachBar.setAlpha(0.97f);
            return;
        }
        // Only show Tier 2 bottom guide bar during actual map gameplay (never on logos/title/3D battles).
        if (currentSceneState != SCENE_GAMEPLAY_MAP) {
            if (coachBar.getVisibility() == View.VISIBLE) {
                coachBar.animate().alpha(0f).setDuration(260).withEndAction(() -> {
                    if (coachBar != null && currentSceneState != SCENE_GAMEPLAY_MAP
                            && (radialView == null || !radialView.isShowingOrOpening())) {
                        coachBar.setVisibility(View.GONE);
                    }
                }).start();
            }
            return;
        }
        boolean anyVisible = (learnedMask != GESTURE_ALL) || (recentLearnedBit != 0);
        if (!anyVisible) {
            if (coachBar.getVisibility() == View.VISIBLE) {
                coachBar.animate().alpha(0f).setDuration(420).withEndAction(() -> {
                    if (coachBar != null && learnedMask == GESTURE_ALL && recentLearnedBit == 0
                            && (radialView == null || !radialView.isShowingOrOpening())) {
                        coachBar.setVisibility(View.GONE);
                    }
                }).start();
            }
            return;
        }
        coachBar.setSummaryMode(false, learnedMask, recentLearnedBit);
        coachBar.animate().cancel();
        coachBar.setVisibility(View.VISIBLE);
        coachBar.setAlpha(0.97f);
    }

    private void cycleSpeedMode() {
        setSpeedMode((speedMode + 1) % 3);
    }

    private void setSpeedMode(int mode) {
        speedMode = Math.max(SPEED_MODE_1X, Math.min(SPEED_MODE_2X, mode));
        applyEffectiveSpeedAndBadges(true);
        if (radialView != null) {
            radialView.invalidate();
        }
    }

    private void setAutoSkipBattle(boolean enable) {
        autoSkipBattle = enable;
        if (guidePrefs != null) {
            guidePrefs.edit().putBoolean(KEY_AUTO_SKIP, autoSkipBattle).apply();
        }
        mainHandler.removeCallbacks(autoSkipBattleTask);
        if (autoSkipBattle && currentSceneState == SCENE_BATTLE_3D) {
            mainHandler.postDelayed(autoSkipBattleTask, 450);
        }
        applyEffectiveSpeedAndBadges(true);
        if (radialView != null) {
            radialView.invalidate();
        }
    }

    // The native window reads this after the initial JNI call and otherwise resets
    // the presenter to Stretch. Keep it in sync for subsequent window creation too.
    private void publishWindowScale() {
        try {
            Os.setenv(SCALE_ENV, SCALE_KEYS[displayScaleMode], true);
        } catch (ErrnoException e) {
            android.util.Log.w("PS4RecompAndroid", "Cannot set initial window scale", e);
        }
    }

    private void cycleDisplayScale() {
        displayScaleMode = (displayScaleMode + 1) % SCALE_KEYS.length;
        publishWindowScale();
        if (guidePrefs != null) {
            guidePrefs.edit().putInt(KEY_DISPLAY_SCALE, displayScaleMode).apply();
        }
        try {
            nativeSetDisplayScale(displayScaleMode);
        } catch (Throwable ignored) {
            // Legacy native fallback.
        }
        if (radialView != null) {
            radialView.invalidate();
        }
    }

    private void applyEffectiveSpeedAndBadges(boolean animate) {
        final int targetMult = (speedMode == SPEED_MODE_2X)
                ? 2
                : (speedMode == SPEED_MODE_SMART && currentSceneState == SCENE_BATTLE_3D) ? 2 : 1;
        if (targetMult != appliedSpeedMult) {
            appliedSpeedMult = targetMult;
            try {
                nativeSetSpeedMultiplier(appliedSpeedMult);
            } catch (Throwable ignored) {
                appliedSpeedMult = 1;
            }
        }
        final boolean gaugeVisible = padTransparency != null
                && padTransparency.getVisibility() == View.VISIBLE;
        final boolean showSpeed = speedMode != SPEED_MODE_1X && !gaugeVisible;
        final boolean showAutoSkip = autoSkipBattle && (currentSceneState != SCENE_HIDDEN)
                && !gaugeVisible;
        if (speedBadgeView != null) {
            if (showSpeed) {
                boolean smart = speedMode == SPEED_MODE_SMART;
                speedBadgeView.setText(smart
                        ? (currentSceneState == SCENE_BATTLE_3D ? "智能 2×" : "智能 1×")
                        : "2× 加速");
                speedBadgeView.setTextColor(smart ? CommandPainter.CYAN : AMBER_GOLD);
                float alpha = (currentSceneState == SCENE_HIDDEN)
                        ? 0.82f : 1f;
                float tx = showAutoSkip ? -dpf(58f) : 0f;
                speedBadgeView.setVisibility(View.VISIBLE);
                if (animate) {
                    speedBadgeView.animate().alpha(alpha).translationX(tx).setDuration(200).start();
                } else {
                    speedBadgeView.setAlpha(alpha);
                    speedBadgeView.setTranslationX(tx);
                }
            } else {
                speedBadgeView.animate().cancel();
                speedBadgeView.setVisibility(View.GONE);
            }
        }
        if (autoSkipBadgeView != null) {
            if (showAutoSkip) {
                float tx = showSpeed ? dpf(58f) : 0f;
                autoSkipBadgeView.setVisibility(View.VISIBLE);
                if (animate) {
                    autoSkipBadgeView.animate().alpha(0.92f).translationX(tx).setDuration(200).start();
                } else {
                    autoSkipBadgeView.setAlpha(0.92f);
                    autoSkipBadgeView.setTranslationX(tx);
                }
            } else {
                autoSkipBadgeView.animate().cancel();
                autoSkipBadgeView.setVisibility(View.GONE);
            }
        }
    }

    private void toggleRadial() {
        if (radialView != null && radialView.isShowingOrOpening()) {
            closeRadial();
        } else {
            openRadial();
        }
    }

    private void openRadial() {
        cancelTacticalInput();
        lastBackPressedAt = -1;
        mainHandler.removeCallbacks(anchorIdleRecessTask);
        dismissBeacon();
        markGestureLearned(GESTURE_RADIAL);
        if (radialView != null) {
            radialView.animateOpen();
        }
        applyAnchorState(true);
        updateCoachBar(true);
    }

    private void closeRadial() {
        if (radialView != null) {
            radialView.animateClose();
        }
        updateCoachBar(false);
        if (currentSceneState == SCENE_GAMEPLAY_MAP) {
            anchorRecessed = false;
            applyAnchorState(true);
            scheduleAnchorRecess(3500);
        } else {
            applyAnchorState(true);
        }
    }

    private void closeAllPanelsImmediate() {
        if (radialView != null) {
            radialView.hideImmediate();
        }
        updateCoachBar(false);
    }

    // =========================================================================
    // Tier 1: Right-Edge Cold-Blue Radar Pulse Beacon
    // =========================================================================

    private final class BeaconPulseView extends View {
        private final Paint ringPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private ValueAnimator pulseAnim;
        private float phase = 0f;

        BeaconPulseView(android.content.Context ctx) {
            super(ctx);
            ringPaint.setStyle(Paint.Style.STROKE);
            ringPaint.setStrokeWidth(dpf(1.8f));
        }

        void startPulse() {
            stopPulse();
            setVisibility(View.VISIBLE);
            pulseAnim = ValueAnimator.ofFloat(0f, 1f);
            pulseAnim.setDuration(1500);
            pulseAnim.setRepeatCount(ValueAnimator.INFINITE);
            pulseAnim.setInterpolator(new DecelerateInterpolator(1.3f));
            pulseAnim.addUpdateListener(a -> {
                phase = (float) a.getAnimatedValue();
                invalidate();
            });
            pulseAnim.start();
        }

        void stopPulse() {
            if (pulseAnim != null) {
                pulseAnim.cancel();
                pulseAnim = null;
            }
        }

        @Override
        protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            float cx = getWidth() - dp(10);
            float cy = getHeight() * 0.5f;
            float maxR = dp(36);
            for (int k = 0; k < 2; k++) {
                float p = (phase + k * 0.5f) % 1f;
                float r = dp(10) + p * maxR;
                int alpha = Math.round((1f - p) * 165f);
                ringPaint.setColor((alpha << 24) | (HudTheme.ICE & 0xffffff));
                canvas.drawCircle(cx, cy, r, ringPaint);
            }
        }
    }

    // =========================================================================
    // Tier 2: Feathered Banpresto Violet-Indigo Self-Graduating Coach Bar
    // =========================================================================

    private final class FeatheredCoachView extends View {
        private final Paint bgPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint linePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint checkPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint sepPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private int lastW = 0;
        private boolean summaryMode = false;
        private int mask = 0;
        private int recentBit = 0;

        FeatheredCoachView(android.content.Context ctx) {
            super(ctx);
            setClickable(false);
            setFocusable(false);
            textPaint.setColor(STEEL_MUTED);
            textPaint.setTypeface(HudTheme.TYPEFACE);
            textPaint.setTextSize(sp(13f));
            textPaint.setLetterSpacing(0.05f);
            textPaint.setShadowLayer(dpf(1.5f), 0f, dpf(1f), HudTheme.TEXT_SHADOW);

            checkPaint.setColor(AMBER_GOLD);
            checkPaint.setTypeface(HudTheme.TYPEFACE);
            checkPaint.setTextSize(sp(13f));
            checkPaint.setLetterSpacing(0.05f);
            checkPaint.setFakeBoldText(true);
            checkPaint.setShadowLayer(dpf(1.5f), 0f, dpf(1f), HudTheme.TEXT_SHADOW);

            sepPaint.setColor(0x669fb9cd);
            sepPaint.setTypeface(HudTheme.TYPEFACE);
            sepPaint.setTextSize(sp(13f));
        }

        void setSummaryMode(boolean summary, int learned, int recent) {
            this.summaryMode = summary;
            this.mask = learned;
            this.recentBit = recent;
            invalidate();
        }

        @Override
        protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            int w = getWidth(), h = getHeight();
            if (w <= 0 || h <= 0) return;

            if (w != lastW) {
                lastW = w;
                bgPaint.setShader(new LinearGradient(
                        0, 0, w, 0,
                        new int[]{0x000b1428, 0x8a16244a, 0x9e1c2d55, 0x8a16244a, 0x000b1428},
                        new float[]{0.08f, 0.24f, 0.50f, 0.76f, 0.92f},
                        Shader.TileMode.CLAMP));
                linePaint.setShader(new LinearGradient(
                        0, 0, w, 0,
                        new int[]{0x006b8aa4, 0x557f9db5, 0x779fb9cd, 0x557f9db5, 0x006b8aa4},
                        new float[]{0.14f, 0.30f, 0.50f, 0.70f, 0.86f},
                        Shader.TileMode.CLAMP));
                linePaint.setStrokeWidth(dpf(0.8f));
            }

            // Build visible segments.
            String[] segText = new String[GUIDE_ITEMS.length];
            boolean[] segJustLearned = new boolean[GUIDE_ITEMS.length];
            int count = 0;
            for (int i = 0; i < GUIDE_ITEMS.length; i++) {
                int bit = 1 << i;
                boolean isLearned = (mask & bit) != 0;
                boolean isRecent = (recentBit == bit);
                if (summaryMode) {
                    segText[count] = GUIDE_ITEMS[i];
                    segJustLearned[count] = false;
                    count++;
                } else if (!isLearned) {
                    segText[count] = GUIDE_ITEMS[i];
                    segJustLearned[count] = false;
                    count++;
                } else if (isRecent) {
                    segText[count] = "✓ " + GUIDE_ITEMS[i];
                    segJustLearned[count] = true;
                    count++;
                }
            }
            if (count == 0) return;

            canvas.drawRect(0, 0, w, h, bgPaint);
            canvas.drawLine(0, dpf(0.6f), w, dpf(0.6f), linePaint);

            String sep = "  ·  ";
            float sepW = sepPaint.measureText(sep);
            float totalW = 0f;
            float[] widths = new float[count];
            for (int i = 0; i < count; i++) {
                Paint p = segJustLearned[i] ? checkPaint : textPaint;
                widths[i] = p.measureText(segText[i]);
                totalW += widths[i];
                if (i > 0) totalW += sepW;
            }
            float fit = Math.min(1f, (w - dp(16)) / Math.max(1f, totalW));
            canvas.save();
            canvas.scale(fit, fit, w * .5f, h * .5f);
            float x = (w - totalW) * 0.5f;
            float y = h * 0.5f - (textPaint.descent() + textPaint.ascent()) * 0.5f;
            for (int i = 0; i < count; i++) {
                if (i > 0) {
                    canvas.drawText(sep, x, y, sepPaint);
                    x += sepW;
                }
                Paint p = segJustLearned[i] ? checkPaint : textPaint;
                canvas.drawText(segText[i], x, y, p);
                x += widths[i];
            }
            canvas.restore();
        }
    }

    // =========================================================================
    // Tier 3: Tactile Micro-Feedback (160ms Blue-Steel Crosshair + Left-Edge Back Tab)
    // =========================================================================

    private final class FeedbackOverlayView extends View {
        private final Paint crossPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint ringPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint tabBgPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint tabBorderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint tabTextPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path tabPath = new Path();

        private float rippleX, rippleY;
        private float rippleProgress = 1f;
        private ValueAnimator rippleAnim;

        private float backProgress = 0f; // 0 = hidden, 1 = visible
        private String backLabel = "◄ 返回";
        private ValueAnimator backAnim;

        FeedbackOverlayView(android.content.Context ctx) {
            super(ctx);
            setClickable(false);
            setFocusable(false);
            crossPaint.setStyle(Paint.Style.STROKE);
            crossPaint.setStrokeWidth(dpf(1.3f));
            ringPaint.setStyle(Paint.Style.STROKE);
            ringPaint.setStrokeWidth(dpf(1.4f));

            tabBgPaint.setStyle(Paint.Style.FILL);
            tabBorderPaint.setStyle(Paint.Style.STROKE);
            tabBorderPaint.setStrokeWidth(dpf(1.1f));
            tabTextPaint.setTypeface(HudTheme.TYPEFACE);
            tabTextPaint.setFakeBoldText(true);
            tabTextPaint.setTextSize(sp(14f));
            tabTextPaint.setLetterSpacing(0.06f);
            tabTextPaint.setTextAlign(Paint.Align.LEFT);
        }

        void triggerTapCrosshair(float x, float y) {
            rippleX = x;
            rippleY = y;
            if (rippleAnim != null) rippleAnim.cancel();
            rippleProgress = 0f;
            rippleAnim = ValueAnimator.ofFloat(0f, 1f);
            rippleAnim.setDuration(165);
            rippleAnim.setInterpolator(new DecelerateInterpolator(1.4f));
            rippleAnim.addUpdateListener(a -> {
                rippleProgress = (float) a.getAnimatedValue();
                invalidate();
            });
            rippleAnim.start();
        }

        void triggerBackTab(String text) {
            backLabel = text;
            if (backAnim != null) backAnim.cancel();
            backAnim = ValueAnimator.ofFloat(0f, 1f, 1f, 0f);
            backAnim.setDuration(460);
            backAnim.addUpdateListener(a -> {
                backProgress = (float) a.getAnimatedValue();
                invalidate();
            });
            backAnim.start();
        }

        @Override
        protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            // 1) 160ms aged blue-steel tactical crosshair ripple on gameplay tap.
            if (rippleProgress < 0.999f) {
                float p = rippleProgress;
                int a = Math.round((1f - p) * 190f);
                float r = dp(8) + p * dp(18);
                ringPaint.setColor((a << 24) | (HudTheme.ICE & 0xffffff));
                canvas.drawCircle(rippleX, rippleY, r, ringPaint);

                int ca = Math.round((1f - p) * 210f);
                crossPaint.setColor((ca << 24) | (HudTheme.CYAN & 0xffffff));
                float armIn = r * 0.48f;
                float armOut = r + dp(4);
                canvas.drawLine(rippleX - armOut, rippleY, rippleX - armIn, rippleY, crossPaint);
                canvas.drawLine(rippleX + armIn, rippleY, rippleX + armOut, rippleY, crossPaint);
                canvas.drawLine(rippleX, rippleY - armOut, rippleX, rippleY - armIn, crossPaint);
                canvas.drawLine(rippleX, rippleY + armIn, rippleX, rippleY + armOut, crossPaint);
            }

            // 2) Translucent aged blue-steel left-edge "◄ 返回" pull-tab.
            if (backProgress > 0.01f) {
                float p = backProgress;
                float tabW = Math.max(dp(72), tabTextPaint.measureText(backLabel) + dp(26));
                float tabH = dp(34);
                float cy = getHeight() * 0.5f;
                float tx = -tabW * (1f - p);
                float top = cy - tabH * 0.5f;
                float bot = cy + tabH * 0.5f;
                float notch = dp(9);

                tabPath.reset();
                tabPath.moveTo(tx, top);
                tabPath.lineTo(tx + tabW - notch, top);
                tabPath.lineTo(tx + tabW, top + notch);
                tabPath.lineTo(tx + tabW, bot - notch);
                tabPath.lineTo(tx + tabW - notch, bot);
                tabPath.lineTo(tx, bot);
                tabPath.close();

                int bgA = Math.round(p * 204f);
                int bdA = Math.round(p * 185f);
                int txA = Math.round(p * 238f);
                tabBgPaint.setColor((bgA << 24) | (HudTheme.PLATE_SOFT_BOTTOM & 0xffffff));
                tabBorderPaint.setColor((bdA << 24) | (HudTheme.BORDER & 0xffffff));
                tabTextPaint.setColor((txA << 24) | (HudTheme.TEXT & 0xffffff));
                canvas.drawPath(tabPath, tabBgPaint);
                canvas.drawPath(tabPath, tabBorderPaint);
                float ty = cy - (tabTextPaint.descent() + tabTextPaint.ascent()) * 0.5f;
                tabTextPaint.setColor(0xff040814);
                tabTextPaint.setAlpha(Math.round(p * 204f));
                canvas.drawText(backLabel, tx + dp(12), ty + dpf(1f), tabTextPaint);
                tabTextPaint.setColor((txA << 24) | (HudTheme.TEXT & 0xffffff));
                canvas.drawText(backLabel, tx + dp(12), ty, tabTextPaint);
            }
        }
    }

    // =========================================================================
    // Aged Banpresto 5-Wing Mecha Iris Radial Command View (240ms Unfold / 160ms Collapse)
    // =========================================================================

    private final class RadialCommandView extends View {
        // 0: 2x/Smart Speed | 1: Skip Scene | 2: Global Command | 3: Unit Status | 4: Cycle Unit (L1/R1)
        // 5: Auto-Skip Battle (ON/OFF) | 6: Display Scale (Stretch -> Smart -> 16:9)
        // 7: Workshop | 8: Virtual controller
        private static final int WING_COUNT = 9;
        private static final int VISIBLE_SLOTS = 5;
        private static final float MAX_SCROLL = (float) (WING_COUNT - VISIBLE_SLOTS);
        private final CommandPainter commands = new CommandPainter(dpf(1), sp(1));
        private final String[] exitLabels = {"退出遊戲", "取消"};

        // Pre-allocated paints & geometry (zero per-frame allocations).
        private final Paint spritePaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        private final Paint glintPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint railPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint holdArcPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint confirmTextPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint scrollCuePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF dstRectF = new RectF();
        private final Rect dstRect = new Rect();
        private final RectF holdRectF = new RectF();
        private final Path glintPath = new Path();
        private final Path chevronPath = new Path();
        private final HudPlateDrawable confirmYesBg;
        private final HudPlateDrawable confirmNoBg;

        private ValueAnimator anim;
        private ValueAnimator snapAnim;
        private float openProgress = 0f; // 0 = closed, 1 = open
        private boolean opening = false;

        // Rotary mechanical wheel scroll (0.0 = wings 0..4 visible, 3.0 = wings 3..7 visible).
        private float wheelScroll = 0f;
        private float downX = 0f, downY = 0f, downScroll = 0f;
        private boolean wheelDragging = false;
        private int wheelPointerId = -1;
        private boolean confirmingAtDown = false;
        private int lastDetent = 0;

        private int hot = -1;
        private float lastTouchX = 0f;

        // Hub long-press (1.2s) -> clean aged exit confirm chips (strictly on-screen to the left).
        private boolean confirmExit = false;
        private boolean holdingHub = false;
        private float holdProgress = 0f;
        private ValueAnimator holdAnim;

        RadialCommandView(android.content.Context ctx) {
            super(ctx);
            setClickable(true);

            railPaint.setStyle(Paint.Style.STROKE);
            railPaint.setStrokeWidth(dpf(1.0f));

            glintPaint.setStyle(Paint.Style.FILL);

            scrollCuePaint.setStyle(Paint.Style.STROKE);
            scrollCuePaint.setStrokeWidth(dpf(1.8f));
            scrollCuePaint.setStrokeCap(Paint.Cap.ROUND);
            scrollCuePaint.setStrokeJoin(Paint.Join.ROUND);

            holdArcPaint.setStyle(Paint.Style.STROKE);
            holdArcPaint.setStrokeWidth(dpf(2.6f));
            holdArcPaint.setStrokeCap(Paint.Cap.ROUND);
            holdArcPaint.setColor((0xe6 << 24) | (HudTheme.DANGER & 0xffffff));

            confirmTextPaint.setTypeface(HudTheme.TYPEFACE);
            confirmTextPaint.setFakeBoldText(true);
            confirmTextPaint.setTextSize(Math.min(dp(16), sp(14f)));
            confirmTextPaint.setTextAlign(Paint.Align.CENTER);
            confirmTextPaint.setLetterSpacing(0.05f);

            confirmYesBg = new HudPlateDrawable(dp(HudTheme.CHAMFER_DP));
            confirmYesBg.setPalette(HudTheme.DANGER_TOP, HudTheme.DANGER_MID,
                    HudTheme.DANGER_BOTTOM, HudTheme.DANGER, HudTheme.GOLD);
            confirmNoBg = new HudPlateDrawable(dp(HudTheme.CHAMFER_DP));
            confirmNoBg.setPalette(HudTheme.PLATE_SOFT_TOP, HudTheme.PLATE_SOFT_MID,
                    HudTheme.PLATE_SOFT_BOTTOM, HudTheme.BORDER_SOFT, HudTheme.ICE);
        }

        boolean isShowingOrOpening() {
            return getVisibility() == View.VISIBLE && (opening || openProgress > 0.05f);
        }

        boolean isOpening() {
            return getVisibility() == View.VISIBLE && opening;
        }

        void animateOpen() {
            cancelWheelGesture();
            confirmExit = false;
            hot = -1;
            opening = true;
            setVisibility(View.VISIBLE);
            if (anim != null) anim.cancel();
            anim = ValueAnimator.ofFloat(openProgress, 1f);
            anim.setDuration(Math.max(60, Math.round(240 * (1f - openProgress))));
            anim.setInterpolator(null); // linear t; per-element curves computed in onDraw
            anim.addUpdateListener(a -> {
                openProgress = (float) a.getAnimatedValue();
                invalidate();
            });
            anim.start();
        }

        void animateClose() {
            cancelWheelGesture();
            confirmExit = false;
            hot = -1;
            opening = false;
            if (getVisibility() != View.VISIBLE) return;
            if (anim != null) anim.cancel();
            anim = ValueAnimator.ofFloat(openProgress, 0f);
            anim.setDuration(Math.max(40, Math.round(160 * openProgress)));
            anim.setInterpolator(new DecelerateInterpolator(1.2f));
            anim.addUpdateListener(a -> {
                openProgress = (float) a.getAnimatedValue();
                invalidate();
            });
            anim.addListener(new AnimatorListenerAdapter() {
                @Override
                public void onAnimationEnd(Animator animation) {
                    if (!opening && openProgress <= 0.01f) {
                        setVisibility(View.GONE);
                    }
                }
            });
            anim.start();
        }

        void hideImmediate() {
            cancelWheelGesture();
            if (anim != null) anim.cancel();
            confirmExit = false;
            hot = -1;
            opening = false;
            openProgress = 0f;
            setVisibility(View.GONE);
        }

        private void startHold() {
            cancelHold();
            holdingHub = true;
            holdProgress = 0f;
            holdAnim = ValueAnimator.ofFloat(0f, 1f);
            holdAnim.setDuration(1200);
            holdAnim.addUpdateListener(a -> {
                holdProgress = (float) a.getAnimatedValue();
                invalidate();
            });
            holdAnim.addListener(new AnimatorListenerAdapter() {
                @Override
                public void onAnimationEnd(Animator animation) {
                    if (holdingHub && holdProgress >= 0.99f) {
                        holdingHub = false;
                        confirmExit = true;
                        updateCoachBar(true);
                        performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
                        invalidate();
                    }
                }
            });
            holdAnim.start();
        }

        private void cancelHold() {
            holdingHub = false;
            holdProgress = 0f;
            if (holdAnim != null) {
                holdAnim.cancel();
                holdAnim = null;
            }
        }

        // Fixed geometry for every state: toggling the virtual pad must never move the wheel
        // (the right pad cluster already hides while the wheel is open). The transparency
        // card sits bottom-left, so Hub stays at 59% height with 92dp top clearance.
        private float hubX() {
            return getWidth() - dp(44);
        }

        private float hubY() {
            return getHeight() * 0.590f;
        }

        private float radiusX() {
            return Math.min(getHeight() * 0.44f, dp(188));
        }

        private float radiusY() {
            float cy = hubY();
            float maxUp = Math.max(dp(92), cy - dp(92));      // clean air gap below top-right radar
            float maxDown = Math.max(dp(92), getHeight() - cy - dp(40)); // clears bottom guide bar
            return Math.min(Math.min(maxUp, maxDown), dp(166));
        }

        private float slotAngle(float slot) {
            // 248 deg (slot 0 upper-left) -> 180 deg (slot 2 mid-left) -> 112 deg (slot 4 lower-left).
            return (float) Math.toRadians(248.0 - 34.0 * slot);
        }

        private float slotX(float slot) {
            float ang = slotAngle(slot);
            // Smoothly matches original +46dp inward inset near top (slot 0) and bottom (slot 4) slots.
            float edgeT = Math.min(1f, Math.max(0f, (Math.abs(slot - 2.0f) - 1.0f)));
            float extraIn = dp(46) * edgeT * edgeT * (3f - 2f * edgeT);
            return (float) (hubX() + radiusX() * Math.cos(ang)) - extraIn;
        }

        private float slotY(float slot) {
            return (float) (hubY() + radiusY() * Math.sin(slotAngle(slot)));
        }

        private float nodeX(int i) {
            return slotX(i - wheelScroll);
        }

        private float nodeY(int i) {
            return slotY(i - wheelScroll);
        }

        private float slotVisibility(float slot) {
            if (slot >= 0f && slot <= 4f) return 1f;
            float over = slot < 0f ? -slot : (slot - 4f);
            return Math.max(0f, 1f - over / 0.82f);
        }

        private void cancelSnap() {
            if (snapAnim != null) {
                snapAnim.cancel();
                snapAnim = null;
            }
        }

        private void snapWheelToNearest() {
            cancelSnap();
            float target = Math.max(0f, Math.min(MAX_SCROLL, Math.round(wheelScroll)));
            if (Math.abs(target - wheelScroll) < 0.005f) {
                wheelScroll = target;
                invalidate();
                return;
            }
            snapAnim = ValueAnimator.ofFloat(wheelScroll, target);
            snapAnim.setDuration(180);
            snapAnim.setInterpolator(new DecelerateInterpolator(1.6f));
            snapAnim.addUpdateListener(a -> {
                wheelScroll = (float) a.getAnimatedValue();
                invalidate();
            });
            snapAnim.start();
        }

        private String wingLabel(int i) {
            switch (i) {
                case 0:
                    if (speedMode == SPEED_MODE_2X) return "2× 加速中";
                    return speedMode == SPEED_MODE_SMART ? "智能變速" : "1× 常速";
                case 1: return "跳過演出";
                case 2: return "全局指令";
                case 3: return "機體詳情";
                case 4:
                    if (hot != 4) return "切換機體";
                    return lastTouchX < nodeX(4) ? "上一機體" : "下一機體";
                case 5: return autoSkipBattle ? "自動跳過 開" : "自動跳過 關";
                case 6:
                    if (displayScaleMode == SCALE_FIT_16X9) return "原生 16:9";
                    return displayScaleMode == SCALE_SMART ? "畫面智能" : "畫面全屏";
                case 7: return workshopBar.getVisibility() == View.VISIBLE ? "收起整備" : "整備操作";
                case 8: return virtualPadEnabled ? "虛擬按鍵 開" : "虛擬按鍵 關";
                default: throw new IllegalArgumentException("Unknown command");
            }
        }

        private int wingAccent(int i) {
            if (i == 8 && virtualPadEnabled) return CommandPainter.CYAN;
            if (i == 7 && workshopBar.getVisibility() == View.VISIBLE) return CommandPainter.CYAN;
            if ((i == 0 && speedMode == SPEED_MODE_2X) || (i == 5 && autoSkipBattle)
                    || (i == 6 && displayScaleMode == SCALE_FIT_16X9)) return CommandPainter.GOLD;
            if ((i == 0 && speedMode == SPEED_MODE_SMART)
                    || (i == 6 && displayScaleMode == SCALE_SMART)) return CommandPainter.CYAN;
            return CommandPainter.ICE;
        }

        private float wingDrawHeight() {
            // The two outer slot centers are separated by about 0.37 times the radius.
            return Math.min(dp(48), radiusY() * .325f);
        }

        private float wingDrawWidth() {
            return Math.min(dp(164), Math.min(getHeight() * .44f, getWidth() * .36f));
        }

        private float easeOutCubic(float t) {
            float u = 1f - Math.max(0f, Math.min(1f, t));
            return 1f - u * u * u;
        }

        private float overshootCurve(float t, float tension) {
            float x = Math.max(0f, Math.min(1f, t)) - 1f;
            return x * x * ((tension + 1f) * x + tension) + 1f;
        }

        @Override
        protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            if (getVisibility() != View.VISIBLE || openProgress <= 0.001f) return;

            final float t = openProgress;
            final float cx = hubX(), cy = hubY();

            // 1) Soft translucent dark-indigo tactical scrim (lets lunar terrain bleed through).
            float bgAlpha = easeOutCubic(Math.min(1f, t / 0.65f));
            canvas.drawColor((Math.round(bgAlpha * 0x5c) << 24) | 0x00060916);

            // Confirmation replaces the wheel so neither labels nor hit targets overlap.
            if (confirmExit) {
                drawExitConfirmation(canvas);
                return;
            }

            // 2) Aged Banpresto radar arc (scales 0.55->1.0 & rotates smoothly with wheelScroll).
            float pCore = easeOutCubic(Math.min(1f, t / 0.72f));
            if (bmpRadarArc != null) {
                float arcH = radiusY() * 2.18f;
                float arcW = arcH * (bmpRadarArc.getWidth() / (float) bmpRadarArc.getHeight());
                float arcScale = 0.56f + 0.44f * pCore;
                float arcRot = -46f * (1f - pCore) - wheelScroll * 14f;
                canvas.save();
                canvas.translate(cx, cy);
                canvas.rotate(arcRot);
                canvas.scale(arcScale, arcScale);
                dstRectF.set(-arcW * 0.94f, -arcH * 0.5f, arcW * 0.08f, arcH * 0.5f);
                spritePaint.setAlpha(Math.round(230f * pCore));
                canvas.drawBitmap(bmpRadarArc, null, dstRectF, spritePaint);
                canvas.restore();
            }

            // 3) Rotary Mecha Wheel sliding along 5-slot curved arc (+ metallic glint sweep).
            final float baseH = wingDrawHeight();
            for (int i = 0; i < WING_COUNT; i++) {
                float slot = i - wheelScroll;
                float edgeVis = slotVisibility(slot);
                if (edgeVis <= 0.01f) continue;

                float visIdx = Math.max(0f, Math.min(4f, slot));
                float t0 = 0.06f + visIdx * 0.075f; // ~18-24ms stagger across visible arc
                float local = opening
                        ? Math.max(0f, Math.min(1f, (t - t0) / 0.54f))
                        : Math.max(0f, Math.min(1f, t));
                if (local <= 0.001f) continue;

                float railK = opening ? overshootCurve(local, 1.1f) : easeOutCubic(local);
                float alphaK = Math.min(1f, local * 1.45f) * edgeVis;
                float targetX = slotX(slot);
                float targetY = slotY(slot);
                float curX = cx + (targetX - cx) * railK;
                float curY = cy + (targetY - cy) * railK;

                // Subtle tactical guide hairline from iris core to deployed wing.
                int railAlpha = Math.round(alphaK * (i == hot ? 145f : 44f));
                int accent = wingAccent(i);
                railPaint.setColor(accent);
                railPaint.setAlpha(railAlpha);
                canvas.drawLine(cx, cy, curX + dp(24), curY, railPaint);

                float w = wingDrawWidth();
                float h = baseH;
                float scale = (0.64f + 0.36f * Math.min(1.06f, railK))
                        * (0.80f + 0.20f * edgeVis)
                        * (i == hot ? 1.045f : 1f);
                float hw = w * 0.5f * scale;
                float hh = h * 0.5f * scale;
                commands.wing(canvas, i, wingLabel(i), curX, curY, 2 * hw, 2 * hh,
                        accent, i == hot, alphaK);

                // Metallic steel glint sweep during final lock-on (local in 0.62..0.98).
                if (opening && local > 0.62f && local < 0.98f) {
                    float g = (local - 0.62f) / 0.36f;
                    float insetX = hw * 0.86f;
                    float insetY = hh * 0.58f;
                    float gx = (curX - insetX) + (insetX * 2f) * g;
                    float bandW = dp(16);
                    int ga = Math.round((float) Math.sin(g * Math.PI) * 84f * edgeVis);
                    glintPaint.setColor((ga << 24) | (HudTheme.GLINT & 0xffffff));
                    canvas.save();
                    canvas.clipRect(curX - insetX, curY - insetY, curX + insetX, curY + insetY);
                    glintPath.reset();
                    glintPath.moveTo(gx - bandW, curY + insetY);
                    glintPath.lineTo(gx - bandW * 0.2f, curY - insetY);
                    glintPath.lineTo(gx + bandW * 0.8f, curY - insetY);
                    glintPath.lineTo(gx, curY + insetY);
                    glintPath.close();
                    canvas.drawPath(glintPath, glintPaint);
                    canvas.restore();
                }
            }

            // 3b) Subtle rotary scroll chevrons at top/bottom of arc when more wings can scroll in.
            if (pCore > 0.85f) {
                int cueA = Math.round(168f * pCore);
                float cw = dpf(6f), ch = dpf(3.5f);
                if (wheelScroll > 0.08f) {
                    float ux = slotX(-0.15f), uy = slotY(-0.15f) - dp(24);
                    scrollCuePaint.setColor((cueA << 24) | (HudTheme.ICE & 0xffffff));
                    chevronPath.reset();
                    chevronPath.moveTo(ux - cw, uy + ch);
                    chevronPath.lineTo(ux, uy - ch);
                    chevronPath.lineTo(ux + cw, uy + ch);
                    canvas.drawPath(chevronPath, scrollCuePaint);
                }
                if (wheelScroll < MAX_SCROLL - 0.08f) {
                    float dx = slotX(4.15f), dy = slotY(4.15f) + dp(24);
                    scrollCuePaint.setColor((cueA << 24) | (HudTheme.GOLD & 0xffffff));
                    chevronPath.reset();
                    chevronPath.moveTo(dx - cw, dy - ch);
                    chevronPath.lineTo(dx, dy + ch);
                    chevronPath.lineTo(dx + cw, dy - ch);
                    canvas.drawPath(chevronPath, scrollCuePaint);
                }
            }

            float coreScale = 0.50f + 0.50f * (opening
                    ? overshootCurve(Math.min(1f, t / 0.72f), 0.7f) : pCore);
            commands.hub(canvas, cx, cy, coreScale, -28f * (1f - pCore), pCore);

            // Long-press red-steel confirmation ring around iris core while holding.
            if (holdingHub && holdProgress > 0.02f) {
                float r = dp(33);
                holdRectF.set(cx - r, cy - r, cx + r, cy + r);
                canvas.drawArc(holdRectF, -90f, 360f * holdProgress, false, holdArcPaint);
            }
        }

        private void drawExitConfirmation(Canvas canvas) {
            for (int i = 0; i < 2; i++) {
                float ex = confirmChipX(i), ey = confirmChipY();
                dstRect.set((int) (ex - dp(50)), (int) (ey - dp(22)),
                        (int) (ex + dp(50)), (int) (ey + dp(22)));
                HudPlateDrawable bg = (i == 0) ? confirmYesBg : confirmNoBg;
                bg.setBounds(dstRect);
                bg.draw(canvas);
                float ty = ey - (confirmTextPaint.descent() + confirmTextPaint.ascent()) * 0.5f;
                confirmTextPaint.setColor(0xff040814);
                confirmTextPaint.setAlpha(204);
                canvas.drawText(exitLabels[i], ex, ty + dpf(1.1f), confirmTextPaint);
                confirmTextPaint.setColor(i == 0 ? HudTheme.DANGER_TEXT : STEEL_TEXT);
                confirmTextPaint.setAlpha(255);
                canvas.drawText(exitLabels[i], ex, ty, confirmTextPaint);
            }
        }

        private float confirmChipX(int i) {
            return hubX() - (i == 0 ? dp(136) : dp(28));
        }

        private float confirmChipY() {
            return hubY();
        }

        private int hitConfirmChip(float x, float y) {
            if (!confirmExit) return -1;
            float ey = confirmChipY();
            for (int i = 0; i < 2; i++) {
                if (Math.abs(x - confirmChipX(i)) <= dp(50) && Math.abs(y - ey) <= dp(24)) {
                    return i;
                }
            }
            return -1;
        }

        private int hitNode(float x, float y) {
            float halfW = wingDrawWidth() * .5f;
            float halfH = dp(24);
            int best = -1;
            float bestDist = Float.MAX_VALUE;
            for (int i = 0; i < WING_COUNT; i++) {
                float slot = i - wheelScroll;
                if (slotVisibility(slot) < 0.55f) continue;
                float nx = slotX(slot), ny = slotY(slot);
                if (Math.abs(x - nx) <= halfW && Math.abs(y - ny) <= halfH) {
                    float d = Math.abs(y - ny);
                    if (d < bestDist) {
                        bestDist = d;
                        best = i;
                    }
                }
            }
            return best;
        }

        @Override
        public boolean onTouchEvent(MotionEvent ev) {
            int action = ev.getActionMasked();
            if (action == MotionEvent.ACTION_CANCEL) {
                cancelWheelGesture();
                return true;
            }
            if (action == MotionEvent.ACTION_DOWN) {
                if (wheelPointerId >= 0) cancelWheelGesture();
                wheelPointerId = ev.getPointerId(ev.getActionIndex());
            }
            if (wheelPointerId < 0) return true;
            if (action == MotionEvent.ACTION_POINTER_DOWN) return true;
            if (action == MotionEvent.ACTION_POINTER_UP) {
                // A second finger must not steal ownership or turn an interrupted drag into a tap.
                if (ev.getPointerId(ev.getActionIndex()) == wheelPointerId) cancelWheelGesture();
                return true;
            }
            int index = ev.findPointerIndex(wheelPointerId);
            if (index < 0) {
                cancelWheelGesture();
                return true;
            }
            float x = ev.getX(index), y = ev.getY(index);
            lastTouchX = x;
            switch (action) {
                case MotionEvent.ACTION_DOWN:
                    cancelSnap();
                    downX = x;
                    downY = y;
                    downScroll = wheelScroll;
                    wheelDragging = false;
                    lastDetent = Math.max(0, Math.min((int) MAX_SCROLL, Math.round(wheelScroll)));
                    confirmingAtDown = confirmExit;
                    if (confirmExit) {
                        hot = -1;
                        invalidate();
                        return true;
                    }
                    hot = hitNode(x, y);
                    if (hot >= 0) {
                        performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                    } else if (Math.hypot(x - hubX(), y - hubY()) <= dp(36)) {
                        startHold();
                    }
                    invalidate();
                    return true;

                case MotionEvent.ACTION_MOVE:
                    if (holdingHub && Math.hypot(x - hubX(), y - hubY()) > dp(42)) {
                        cancelHold();
                    }
                    if (!confirmExit && !holdingHub) {
                        float dy = y - downY;
                        boolean inFanZone = downX >= hubX() - radiusX() - dp(100);
                        if (!wheelDragging && inFanZone && Math.abs(dy) > dp(12)) {
                            wheelDragging = true;
                            hot = -1;
                        }
                        if (wheelDragging) {
                            float raw = downScroll - dy / dp(62);
                            // Soft rubber-band resistance beyond [0, MAX_SCROLL].
                            if (raw < 0f) {
                                wheelScroll = raw * 0.30f;
                                if (wheelScroll < -0.35f) wheelScroll = -0.35f;
                            } else if (raw > MAX_SCROLL) {
                                wheelScroll = MAX_SCROLL + (raw - MAX_SCROLL) * 0.30f;
                                if (wheelScroll > MAX_SCROLL + 0.35f) wheelScroll = MAX_SCROLL + 0.35f;
                            } else {
                                wheelScroll = raw;
                            }
                            int det = Math.max(0, Math.min((int) MAX_SCROLL, Math.round(wheelScroll)));
                            if (det != lastDetent) {
                                lastDetent = det;
                                performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                            }
                            invalidate();
                            return true;
                        }
                        int h = hitNode(x, y);
                        if (h != hot) {
                            hot = h;
                            if (hot >= 0) {
                                performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                            }
                            invalidate();
                        } else if (hot == 4) {
                            invalidate(); // update left/right split hint smoothly
                        }
                    }
                    return true;

                case MotionEvent.ACTION_UP:
                    wheelPointerId = -1;
                    cancelHold();
                    if (confirmExit) {
                        // The hold that opened the chips is not a confirmation tap.
                        if (!confirmingAtDown) return true;
                        int c = hitConfirmChip(x, y);
                        if (c == 0) {
                            confirmExit = false;
                            hideImmediate();
                            finish();
                            return true;
                        }
                        confirmExit = false;
                        updateCoachBar(true);
                        invalidate();
                        return true;
                    }
                    if (wheelDragging) {
                        wheelDragging = false;
                        hot = -1;
                        snapWheelToNearest();
                        return true;
                    }
                    if (Math.hypot(x - hubX(), y - hubY()) <= dp(36)) {
                        performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                        closeRadial();
                        return true;
                    }
                    int sel = hot >= 0 ? hot : hitNode(x, y);
                    if (sel >= 0) {
                        fireNode(sel, x);
                    } else {
                        closeRadial();
                    }
                    hot = -1;
                    return true;

                default:
                    return super.onTouchEvent(ev);
            }
        }

        private void cancelWheelGesture() {
            wheelPointerId = -1;
            confirmingAtDown = false;
            if (wheelDragging) wheelScroll = downScroll;
            wheelDragging = false;
            hot = -1;
            if (confirmExit) {
                confirmExit = false;
                updateCoachBar(isShowingOrOpening());
            }
            cancelHold();
            invalidate();
        }

        private void fireNode(int i, float touchX) {
            switch (i) {
                case 0: // 三态变速循环: 1x 常规 -> 智能(地图1x/战斗2x) -> 全程 2x
                    performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    cycleSpeedMode();
                    return;
                case 1: // Dialogue can share the 3D scene flag with battle playback.
                    performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    nativePulseButton(PAD_R1 | PAD_OPTIONS);
                    break;
                case 2: // 全局指令（修正：SRW OG PS4 實機 SQUARE = 全局檢索/指令，TRIANGLE = 機體詳情）
                    performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    nativePulseButton(PAD_SQUARE);
                    break;
                case 3: // 機體詳情（修正：SRW OG PS4 實機 TRIANGLE = 狀態/能力）
                    performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    nativePulseButton(PAD_TRIANGLE);
                    break;
                case 4: // ◄► 切換機體（修正：按左右半區分派 L1 / R1，不再 L1+R1 互相抵消）
                    performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    nativePulseButton(touchX < nodeX(4) ? PAD_L1 : PAD_R1);
                    break;
                case 5: // 自動跳過戰鬥（單點開/關，保持選單展開即時確認狀態）
                    performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    setAutoSkipBattle(!autoSkipBattle);
                    return;
                case 6: // 畫面比例三態循環（全屏 -> 智能 -> 原生 16:9，保持選單展開即時看效果）
                    performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    cycleDisplayScale();
                    return;
                case 8:
                    performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    toggleVirtualPad();
                    return;
                case 7:
                    workshopBar.setVisibility(workshopBar.getVisibility() == View.VISIBLE
                            ? View.GONE : View.VISIBLE);
                    break;
                default:
                    break;
            }
            closeRadial();
        }
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private float dpf(float v) {
        return v * getResources().getDisplayMetrics().density;
    }

    private float sp(float v) {
        return v * getResources().getDisplayMetrics().scaledDensity;
    }

    // =========================================================================
    // 3-Mode Input Isolation (Touch <-> Gamepad bidirectional) + Edge-Back Cancel
    // =========================================================================

    @Override
    public void onBackPressed() {
        handleSystemBack();
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_BACK) {
            handleSystemBack();
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }

    /**
     * Android edge-back / Back key -> in-game Cancel (CROSS).
     * Double-back backgrounds the task. Only explicit exit confirmation closes SDL.
     */
    private void handleSystemBack() {
        if (savePicker != null && savePicker.active()) {
            savePicker.back();
            return;
        }
        cancelTacticalInput();
        if (radialView != null && radialView.isShowingOrOpening()) {
            lastBackPressedAt = -1;
            if (radialView.confirmExit) {
                radialView.confirmExit = false;
                updateCoachBar(true);
                radialView.invalidate();
            } else {
                closeRadial();
            }
            return;
        }
        markGestureLearned(GESTURE_BACK);
        long now = SystemClock.uptimeMillis();
        if (lastBackPressedAt >= 0 && now - lastBackPressedAt < 2000) {
            lastBackPressedAt = -1;
            // Preserve SDLActivity and its native session, just like pressing Home.
            moveTaskToBack(true);
            return;
        }
        lastBackPressedAt = now;
        if (feedbackView != null && !gamepadAttached) {
            feedbackView.triggerBackTab("◄ 返回");
        }
        nativePulseButton(PAD_CROSS);
    }

    private boolean isTouchInsideView(View v, float rawX, float rawY) {
        if (v == null || v.getVisibility() != View.VISIBLE) return false;
        int[] loc = new int[2];
        v.getLocationOnScreen(loc);
        return rawX >= loc[0] && rawX <= loc[0] + v.getWidth()
                && rawY >= loc[1] && rawY <= loc[1] + v.getHeight();
    }

    /**
     * Bidirectional Touch <-> Gamepad recovery + Tier 2 graduation + Tier 3 tactile feedback.
     * Route recognized single-finger actions once. Leave overlay controls and gamepads alone.
     */
    @Override
    public boolean dispatchTouchEvent(MotionEvent ev) {
        if (savePicker != null && savePicker.active()) return super.dispatchTouchEvent(ev);
        int src = ev.getSource();
        int action = ev.getActionMasked();

        // Bidirectional 3-mode fix: real touchscreen input wakes touch overlay after gamepad hide.
        if (gamepadAttached && action == MotionEvent.ACTION_DOWN
                && (src & InputDevice.SOURCE_TOUCHSCREEN) == InputDevice.SOURCE_TOUCHSCREEN) {
            setOverlayHidden(false);
        }

        // The full-screen pad absorbs even empty space below the wheel, badges
        // and workshop. Never start tactical gestures or forward touches to SDL.
        if (virtualPadEnabled) {
            if (!gamepadAttached) super.dispatchTouchEvent(ev);
            return true;
        }

        boolean overHandle = isTouchInsideView(handleZone, ev.getRawX(), ev.getRawY());
        boolean overlayInteractive = (radialView != null && radialView.isShowingOrOpening())
                || isTouchInsideView(workshopBar, ev.getRawX(), ev.getRawY())
                || isTouchInsideView(speedBadgeView, ev.getRawX(), ev.getRawY())
                || isTouchInsideView(autoSkipBadgeView, ev.getRawX(), ev.getRawY());
        try {
            nativeSetDirectTouchSuppressed(overlayInteractive || overHandle || gamepadAttached);
        } catch (Throwable ignored) {
        }

        if (!gamepadAttached) {
            switch (action) {
                case MotionEvent.ACTION_DOWN:
                    trackGameplayTouch = !overlayInteractive && !overHandle;
                    if (trackGameplayTouch) {
                        touchDownX = ev.getX();
                        touchDownY = ev.getY();
                        touchDownMs = ev.getEventTime();
                        touchMoved = false;
                        touchMulti = false;
                    }
                    break;
                case MotionEvent.ACTION_POINTER_DOWN:
                    if (trackGameplayTouch) {
                        touchMulti = true;
                    }
                    break;
                case MotionEvent.ACTION_MOVE:
                    if (trackGameplayTouch) {
                        float dx = ev.getX() - touchDownX;
                        float dy = ev.getY() - touchDownY;
                        if (!touchMoved && Math.hypot(dx, dy) > dp(FloatingStick.TAP_SLOP_DP)) {
                            touchMoved = true;
                            markGestureLearned(GESTURE_DRAG);
                        }
                    }
                    break;
                case MotionEvent.ACTION_UP:
                    if (trackGameplayTouch) {
                        long dt = ev.getEventTime() - touchDownMs;
                        if (!touchMoved && dt < FloatingStick.TAP_MS) {
                            if (touchMulti) {
                                markGestureLearned(GESTURE_BACK);
                            } else {
                                markGestureLearned(GESTURE_TAP);
                                if (feedbackView != null) {
                                    feedbackView.triggerTapCrosshair(touchDownX, touchDownY);
                                }
                            }
                        }
                        trackGameplayTouch = false;
                    }
                    break;
                case MotionEvent.ACTION_CANCEL:
                    trackGameplayTouch = false;
                    break;
                default:
                    break;
            }
        }
        boolean game = !overlayInteractive && !gamepadAttached;
        if (tacticalInput != null && tacticalInput.dispatch(ev, game && !overHandle,
                game && overHandle && currentSceneState != SCENE_HIDDEN, displayScaleMode)) {
            return true;
        }
        return super.dispatchTouchEvent(ev);
    }

    // Physical gamepad/joystick input -> auto-hide touch overlay completely.
    // Intercept KEYCODE_BACK before SDLActivity consumes it so edge-back always maps to Cancel.
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (savePicker != null && savePicker.active())
            return savePicker.key(event) || super.dispatchKeyEvent(event);
        if (controller != null && controller.key(event)) return true;
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
                handleSystemBack();
            }
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (savePicker != null && savePicker.active()) {
            savePicker.motion(event);
            return true;
        }
        if (controller != null && controller.motion(event)) return true;
        return super.dispatchGenericMotionEvent(event);
    }

    private void setOverlayHidden(boolean hide) {
        runOnUiThread(() -> {
            if (overlayRoot == null) return;
            if (gamepadAttached == hide && (hide ? overlayRoot.getVisibility() == View.GONE
                    : overlayRoot.getVisibility() == View.VISIBLE)) {
                return;
            }
            gamepadAttached = hide;
            if (hide) {
                cancelTacticalInput();
                trackGameplayTouch = false;
            }
            overlayRoot.setVisibility(hide ? View.GONE : View.VISIBLE);
            if (hide) {
                closeAllPanelsImmediate();
            } else {
                updateCoachBar(false);
            }
        });
    }

    @Override
    public String[] getArguments() {
        java.io.File ext = GameLocation.current(this);
        String base = (ext != null) ? ext.getAbsolutePath() : getFilesDir().getAbsolutePath();
        return new String[]{
                "--base-dir", base
        };
    }
}
