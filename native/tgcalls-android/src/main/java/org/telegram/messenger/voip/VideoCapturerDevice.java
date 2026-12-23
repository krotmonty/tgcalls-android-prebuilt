package org.telegram.messenger.voip;

import android.Manifest;
import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Log;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

import androidx.annotation.Keep;
import androidx.annotation.Nullable;

import org.webrtc.Camera1Enumerator;
import org.webrtc.Camera2Enumerator;
import org.webrtc.CameraEnumerator;
import org.webrtc.CameraVideoCapturer;
import org.webrtc.CapturerObserver;
import org.webrtc.ContextUtils;
import org.webrtc.EglBase;
import org.webrtc.SurfaceTextureHelper;

/**
 * Minimal Camera2/Camera1 capturer implementing the exact JNI contract expected by
 * TGX-Android/tgcalls (AndroidContext.cpp & VideoCameraCapturer.cpp).
 */
@Keep
public class VideoCapturerDevice {

    private static final String TAG = "VideoCapturerDevice";
    private static final int DEFAULT_WIDTH = 1280;
    private static final int DEFAULT_HEIGHT = 720;
    private static final int DEFAULT_FPS = 30;

    private static volatile EglBase sharedEglBase;
    private static final Object EGL_LOCK = new Object();

    private final boolean screencast;
    private HandlerThread thread;
    private Handler handler;
    private CameraVideoCapturer videoCapturer;
    private SurfaceTextureHelper surfaceTextureHelper;
    private CapturerObserver nativeCapturerObserver;
    private long nativePtr;
    private String currentCameraName;
    private boolean started;
    private boolean destroyed;
    private volatile boolean closing;

    public static EglBase getEglBase() {
        EglBase existing = sharedEglBase;
        if (existing != null) {
            return existing;
        }
        synchronized (EGL_LOCK) {
            if (sharedEglBase == null) {
                sharedEglBase = EglBase.create(null, EglBase.CONFIG_PLAIN);
            }
            return sharedEglBase;
        }
    }

    @Keep
    public VideoCapturerDevice(boolean screencast) {
        this.screencast = screencast;
        if (!screencast) {
            thread = new HandlerThread("tgcalls-camera");
            thread.start();
            handler = new Handler(thread.getLooper());
        }
    }

    @Keep
    public void init(final long ptr, @Nullable final String deviceName) {
        if (screencast || handler == null || closing) {
            return;
        }
        handler.post(() -> {
            try {
                if (closing || destroyed) {
                    return;
                }
                Context appContext = ContextUtils.getApplicationContext();
                if (appContext == null) {
                    Log.e(TAG, "init: ContextUtils.getApplicationContext() is null");
                    return;
                }
                if (appContext.checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
                    Log.w(TAG, "init: CAMERA permission not granted; skipping capture startup");
                    return;
                }
                // Guard against re-entrant init() leaking a previous capturer/SurfaceTextureHelper
                disposeCapturerResources();

                nativePtr = ptr;
                nativeCapturerObserver = nativeGetJavaVideoCapturerObserver(ptr);
                if (nativeCapturerObserver == null) {
                    Log.e(TAG, "init: nativeGetJavaVideoCapturerObserver returned null");
                    return;
                }

                CameraEnumerator enumerator = Camera2Enumerator.isSupported(appContext)
                    ? new Camera2Enumerator(appContext)
                    : new Camera1Enumerator(true);

                String[] deviceNames = enumerator.getDeviceNames();
                if (deviceNames == null || deviceNames.length == 0) {
                    Log.w(TAG, "init: no cameras available");
                    return;
                }

                String targetName = resolveCameraName(enumerator, deviceNames, deviceName);
                if (targetName == null) {
                    targetName = deviceNames[0];
                }

                CameraVideoCapturer capturer = enumerator.createCapturer(targetName, new CameraVideoCapturer.CameraEventsHandler() {
                    @Override
                    public void onCameraError(String errorDescription) {
                        Log.e(TAG, "Camera error: " + errorDescription);
                    }

                    @Override
                    public void onCameraDisconnected() {
                        Log.w(TAG, "Camera disconnected");
                    }

                    @Override
                    public void onCameraFreezed(String errorDescription) {
                        Log.w(TAG, "Camera frozen: " + errorDescription);
                    }

                    @Override
                    public void onCameraOpening(String cameraName) {
                        currentCameraName = cameraName;
                    }

                    @Override
                    public void onFirstFrameAvailable() {
                    }

                    @Override
                    public void onCameraClosed() {
                    }
                });

                if (capturer == null) {
                    Log.e(TAG, "init: createCapturer returned null for " + targetName);
                    return;
                }

                videoCapturer = capturer;
                currentCameraName = targetName;
                surfaceTextureHelper = SurfaceTextureHelper.create("tgcalls-capture", getEglBase().getEglBaseContext());
                if (surfaceTextureHelper == null) {
                    Log.e(TAG, "init: SurfaceTextureHelper.create returned null");
                    disposeCapturerResources();
                    return;
                }
                videoCapturer.initialize(surfaceTextureHelper, appContext, nativeCapturerObserver);
                videoCapturer.startCapture(DEFAULT_WIDTH, DEFAULT_HEIGHT, DEFAULT_FPS);
                started = true;
            } catch (Throwable t) {
                Log.e(TAG, "init failed", t);
                disposeCapturerResources();
            }
        });
    }

    @Keep
    public void onStateChanged(final long ptr, final int state) {
        if (handler == null || closing) {
            return;
        }
        handler.post(() -> {
            if (closing || destroyed || videoCapturer == null || (nativePtr != 0 && ptr != nativePtr)) {
                return;
            }
            // tgcalls::VideoState: 0 = Inactive, 1 = Paused, 2 = Active
            if (state == 2) {
                if (!started) {
                    try {
                        videoCapturer.startCapture(DEFAULT_WIDTH, DEFAULT_HEIGHT, DEFAULT_FPS);
                        started = true;
                    } catch (Throwable t) {
                        Log.e(TAG, "resume startCapture failed", t);
                    }
                }
            } else {
                if (started) {
                    try {
                        videoCapturer.stopCapture();
                    } catch (Throwable t) {
                        Log.w(TAG, "stopCapture failed", t);
                    }
                    started = false;
                }
            }
        });
    }

    @Keep
    public void onAspectRatioRequested(float aspectRatio) {
        // Handled by WebRTC sink/adaptor; keep no-op hook for tgcalls JNI contract.
    }

    @Keep
    public void onDestroy() {
        closing = true;
        if (handler == null) {
            destroyed = true;
            return;
        }
        final CountDownLatch latch = new CountDownLatch(1);
        Runnable cleanup = () -> {
            try {
                destroyed = true;
                disposeCapturerResources();
                nativePtr = 0;
                nativeCapturerObserver = null;
                if (thread != null) {
                    thread.quitSafely();
                    thread = null;
                }
            } finally {
                latch.countDown();
            }
        };
        if (handler.post(cleanup)) {
            try {
                if (!latch.await(2000L, TimeUnit.MILLISECONDS)) {
                    Log.w(TAG, "onDestroy: timed out waiting for camera thread cleanup");
                }
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        } else {
            cleanup.run();
        }
    }

    private void disposeCapturerResources() {
        if (videoCapturer != null) {
            if (started) {
                try {
                    videoCapturer.stopCapture();
                } catch (Throwable ignored) {
                }
                started = false;
            }
            try {
                videoCapturer.dispose();
            } catch (Throwable ignored) {
            }
            videoCapturer = null;
        }
        if (surfaceTextureHelper != null) {
            try {
                surfaceTextureHelper.dispose();
            } catch (Throwable ignored) {
            }
            surfaceTextureHelper = null;
        }
    }

    @Nullable
    private static String resolveCameraName(CameraEnumerator enumerator, String[] names, @Nullable String requested) {
        if (requested != null && !requested.isEmpty()) {
            if ("front".equalsIgnoreCase(requested)) {
                for (String n : names) {
                    if (enumerator.isFrontFacing(n)) return n;
                }
            } else if ("back".equalsIgnoreCase(requested)) {
                for (String n : names) {
                    if (enumerator.isBackFacing(n)) return n;
                }
            } else {
                for (String n : names) {
                    if (requested.equals(n)) return n;
                }
            }
        }
        for (String n : names) {
            if (enumerator.isFrontFacing(n)) return n;
        }
        return names.length > 0 ? names[0] : null;
    }

    private static native CapturerObserver nativeGetJavaVideoCapturerObserver(long ptr);
}
