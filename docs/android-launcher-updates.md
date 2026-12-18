# Android launcher 1.3.0

## Updating an existing local build

Install a higher version code with the same package and signing certificate. Do not uninstall or clear storage. The installer keeps the existing app directories. The launcher checks for the existing game files before requesting an archive. A 1.2.0 user needs one manual upgrade to get the updater.

Long-press the app icon and choose 更新与反馈 on launchers with shortcut support. The data import and graphics recovery screens also have update and feedback controls. A notification about a newer APK can be deferred. The automatic check runs before normal import, GPU probing and SDL initialization, at most once per six hours. It has a 1.6 second foreground budget. A slow response can be staged for the next launch. Automatic checking can be disabled. No report is sent by this check.

## Configuration and installer trust

The Turnip build checks the latest GitHub Release of this fork for a signed update.json asset. No release is required for offline use. Local files can be selected through the Android document picker. ReleaseFeed verifies an RSA/SHA-256 signature over the exact decoded JSON bytes, package, schema, monotonically increasing revision and version range. The public key is in ReleaseFeed.java. Independent maintainers must replace the key and endpoint for their own channel. Keep both private signing keys and all local build artifacts outside Git.

Supported settings are tap radius (16–60 dp), tap gap (160–450 ms), and comma-separated exact Android model names for compatibility mode and supported system Vulkan selection. Driver capability checks still apply. The next normal start uses the new settings. Until stable presentation is recorded, a detected startup crash restores the previous settings and blocks that revision. A new revision is required to retry. This rollback covers configuration only. There is no automatic APK downgrade.

The optional APK URL must use HTTPS. Omitting it creates a local-only manifest. The updater checks byte length, SHA-256, package name, higher version code, version name and signing certificate before granting the Android installer read access to one private file. Only the system installer can install the update after user confirmation. Do not publish translated game code, game archives, keys or local APKs here.

Generate a local manifest with the private key corresponding to the pinned public key. Increase the revision for every distinct payload, including changed release notes.

```sh
python3 android/scripts/sign_launcher_update.py "$APK" "$OUT/update.json" \
  --tools "$ANDROID_HOME/build-tools/35.0.0" --key "$UPDATE_KEY" \
  --revision 1 --min-code 10 --notes 'Launcher update' --radius 28 --gap 260
```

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
