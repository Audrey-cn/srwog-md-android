# Android launcher 1.5.0

## Updating an existing local build

Install a higher version code with the same package and signing certificate. Do not uninstall or clear storage. The installer keeps the existing app directories. The launcher checks for the existing game files before requesting an archive. A 1.2.0 user needs one manual upgrade to get the updater.

Use 下载运行环境 on the first upgrade screen, the game data import screen, the graphics recovery screen or the update panel. Launchers that support shortcuts also show it when the icon is long-pressed. A matching cached update opens directly. Otherwise the launcher checks the signed feed. Choose 离线导入清单 for offline use, then select the matching ZIP. The upgrade screen appears once per version for existing installations with game data. A notification about a newer APK can be deferred. The automatic check runs before normal import, GPU probing and SDL initialization, at most once per six hours. It has a 1.6 second foreground budget. A slow response can be staged for the next launch. Automatic checking can be disabled. No report is sent by this check.

## Player settings

Long-press the app icon and select 画质与存档. Graphics presets set scene resolution, anisotropic filtering and CAS. The FPS badge reads the current process's renderer presentation windows (120 frames). Missing or stale samples show no rate. Compatibility mode overrides the warmup and asynchronous presentation switches.

Save management supports one slot or a complete ZIP exported from this Android build. Review conflicts before import. Merging preserves unmatched slots and keeps a local recovery copy. Export the ZIP off-device before uninstalling. The optional Android/media location uses a separate game data directory, selected explicitly. It does not move or erase the previous install. Saves stay under the original app directory.

## Configuration and installer trust

The Turnip build checks the latest GitHub Release of this fork for a signed update.json asset. No release is required for offline use. Local files can be selected through the Android document picker. ReleaseFeed verifies an RSA/SHA-256 signature over the exact decoded JSON bytes, package, schema, monotonically increasing revision and version range. The public key is in ReleaseFeed.java. Independent maintainers must replace the key and endpoint for their own channel. Keep both private signing keys and all local build artifacts outside Git.

Supported settings are tap radius (16–60 dp), tap gap (160–450 ms), and comma-separated exact Android model names for compatibility mode and supported system Vulkan selection. Driver capability checks still apply. The next normal start uses the new settings. Until stable presentation is recorded, a detected startup crash restores the previous settings and blocks that revision. A new revision is required to retry. Configuration and native trial states are tracked separately. An APK is never automatically downgraded.

The optional APK URL must use HTTPS. Omitting it creates a local-only manifest. The updater checks byte length, SHA-256, package name, higher version code, version name and signing certificate before granting the Android installer read access to one private file. Only the system installer can install the update after user confirmation. Do not publish translated game code, game archives, keys or local APKs here.

Generate a local manifest with the private key corresponding to the pinned public key. Increase the revision for every distinct payload, including changed release notes.

```sh
python3 android/scripts/sign_launcher_update.py "$APK" "$OUT/update.json" \
  --tools "$ANDROID_HOME/build-tools/35.0.0" --key "$UPDATE_KEY" \
  --revision 1 --min-code 10 --notes 'Launcher update' --radius 28 --gap 260
```

## Signed native snapshots

1.5.0 (code 15) bundles runtime revision 6, including the ARM64 alignment fix. 1.4.0 (code 13) originally bundled revision 1. A signed manifest can include a native snapshot for exactly that launcher version and arm64-v8a. Set NativeUpdates.BASELINE to the revision packaged with that launcher. An identical baseline is never downloaded automatically. Older launchers ignore the extra manifest field and can still offer the newer APK.

For a compatible fix, keep the base APK and its version code, package a complete set of the three ARM64 libraries, and increment both revision counters. For a settings-only change, increment only the manifest revision and retain the same snapshot metadata so users who missed it can still update. Use immutable HTTPS asset URLs. Example for a future release, using a fresh output directory and a verified matching launcher:

```sh
python3 android/scripts/sign_launcher_update.py "$APK" "$OUT/update.json" \
  --tools "$ANDROID_HOME/build-tools/35.0.0" --key "$UPDATE_KEY" \
  --revision "$FEED_REV" --min-code 15 --max-code 15 --notes "$NOTES" \
  --url "$BASE_APK_URL" --native-dir "$ABI" --bundle "$OUT/native.zip" \
  --bundle-revision "$NATIVE_REV" --bundle-url "$NATIVE_URL"
```

Optional --mirror and --bundle-mirror values are HTTPS fallback URLs for byte-identical files. The updater reuses partial transfers by SHA-256 and checks the full result. The manifest itself still comes from the configured channel or local import.

The --frame-limit-v1 flag is reserved for snapshots implementing PS4RT_PRESENT_LIMIT (30, 45 or 60, unset for default). This contract limits presentation only and must preserve guest time and audio. Do not set it on revision 6. The controls are hidden until an active signed snapshot declares support.

Omit --native-dir to extract the snapshot directly from the signed APK. The ZIP contains only libmain.so, libmain_compat.so and libvulkan_freedreno.so. Keep the SDL/JNI ABI, the app-private driver discovery paths and all packaged dependencies compatible. A launcher UI, permission, SDL, Java or ABI change requires a new APK and a new version code. Only distribute artifacts for which you have redistribution rights.

Upload verified assets before making the signed update.json the latest release. The app uses the same verification path for a selected local manifest and ZIP. Download requires player confirmation. The launcher limits compressed bundles to 256 MiB and each library to 128 MiB. It checks the signed length and SHA-256 of the ZIP and each file, the closed filename list and ELF header, then promotes a read-only directory in private storage. Before launch it verifies the signed metadata again and checks the selected files. A manual Turnip source is preserved. Never modify executable files in a running session.

The first launch is provisional until the existing presentation watchdog reports stability. A detected startup crash or explicit Vulkan failure restores the previous proven slot, or the bundled libraries. A failed or manually removed revision will not be offered again. Issue a higher revision to retry. A driver staged on a device does not establish that its GPU can run Turnip. System Vulkan capability checks remain in force.

Run NativeBundleTest with the signed manifest and ZIP on the host alongside UpdateTest. Check the actual R8 APK on Android, including local import, rejection of an incorrect payload, activation and rollback. Check both renderer paths on suitable devices before claiming model support.

## CPU compatibility

The CPU probe reads Android's ARM64 hardware capabilities. The legacy runtime needs LSE, RCpc, RCpc2, FlagM and FlagM2. The separate compatibility library uses LDAR instead of LDAPR, unscaled memory operations with barriers, and equivalent NZCV operations. LSE is still required. Fast-path devices retain the original runtime. These changes do not emulate BC textures or remove Vulkan requirements.

The optional local conversion is pinned to one audited prebuilt runtime by SHA-256. It does not operate on arbitrary builds. The ELF layout, instruction counts and register assumptions must be reviewed again for any other binary. Compile cpu_caps.c for arm64 alongside the other prebuilt libraries. With Python 3.10+, numpy, pyelftools and Unicorn installed, use the NDK LLVM bin directory for NDK_BIN.

```sh
python3 android/scripts/build_compat_runtime.py "$ABI/libmain.so" "$ABI/libmain_compat.so" "$NDK_BIN"
python3 android/scripts/test_compat_runtime.py "$ABI/libmain.so" "$NDK_BIN"
```

## Feedback and privacy

The feedback preview is editable. The GitHub button sends the form text in a browser URL and opens a prefilled issue. It can appear in browser history. Review the text and remove private information before opening it. GitHub sign-in and a final submission are required for a public post. Copy and Android sharing work without GitHub. No access token is embedded.

Reports include device model, Android version, CPU flags, available GPU results, startup stages and recorded exit information. On Android 12 or later, if a matching native tombstone is available, the launcher extracts a limited list of module basenames and relative instruction offsets from the crashing thread. The raw trace, full paths, save files and game files are excluded. OS retention and vendor behavior may limit availability.
