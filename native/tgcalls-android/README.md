# `tgcalls-android.aar` — Standalone Official `TGX-Android/tgcalls` Build

Builds a standalone, 16 KB page-size aligned Android library (`tgcalls-android.aar`) containing:
- Official `TGX-Android/tgcalls` + WebRTC M159 (`TGX-Android/webrtc`) + Opus (DRED) + RNNoise + OpenH264 + libvpx + libyuv + libSRTP + Abseil + OpenSSL (statically linked with `-Wl,--exclude-libs,ALL` so zero symbols collide with TDLib's `libtdjni.so`).
- `arm64-v8a` and `armeabi-v7a` native `libtgcallsjni.so` (`-Wl,-z,max-page-size=16384` verified via `readelf -l`).
- `org.webrtc.*` Java SDK (`SurfaceViewRenderer`, `Camera2Enumerator`, `EglBase`, etc.).
- `org.telegram.messenger.voip.VideoCapturerDevice` (Camera2/Camera1 capturer expected by `tgcalls/platform/android/AndroidContext.cpp`).
- `com.imtelega.tgcalls.TgCallsInstance` & `com.imtelega.tgcalls.TgCallsConfig` (clean TDLib-decoupled 1:1 voice & video API).

## Pinned Upstream Commits

- `TGX-Android/Telegram-X`: `ec7971cf821afc81822eb6e1bfb8d2e668f44e8a`
  - `tgcalls`: `f27ba2ebfe24b0baab8e0a5c89650412dcc175de`
  - `webrtc`: `a9720a84a423c78d1fd71f26c574172d4a793649`
- OpenSSL: `openssl-3.4.1`
- Android NDK: `28.0.13004108` (16 KB ELF alignment native support)
- CMake: `3.22.1`

## Rebuilding

Trigger the manual GitHub Actions workflow `.github/workflows/build-tgcalls-aar.yml`:

```bash
gh workflow run build-tgcalls-aar.yml --ref feat/v1.9-oracle-calls
```

## Fetching the Prebuilt AAR Locally (Windows)

```bash
node scripts/fetch-tgcalls-aar.mjs
```

This downloads `tgcalls-android.aar` from the `tgcalls-aar-v1` GitHub Release into `packages/web/android/app/libs/tgcalls-android.aar` (git-ignored) so everyday Windows `:app:assembleDebug` stays ~20s with zero local NDK overhead.
