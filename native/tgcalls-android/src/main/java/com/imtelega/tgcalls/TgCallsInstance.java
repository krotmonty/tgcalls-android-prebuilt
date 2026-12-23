package com.imtelega.tgcalls;

import android.content.Context;

import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

import org.telegram.messenger.voip.VideoCapturerDevice;
import org.webrtc.ContextUtils;
import org.webrtc.EglBase;
import org.webrtc.VideoSink;

@Keep
public final class TgCallsInstance {

    public static final int STATE_WAIT_INIT = 1;
    public static final int STATE_WAIT_INIT_ACK = 2;
    public static final int STATE_ESTABLISHED = 3;
    public static final int STATE_FAILED = 4;
    public static final int STATE_RECONNECTING = 5;

    public static final int AUDIO_MUTED = 0;
    public static final int AUDIO_ACTIVE = 1;

    public static final int VIDEO_INACTIVE = 0;
    public static final int VIDEO_PAUSED = 1;
    public static final int VIDEO_ACTIVE = 2;

    public interface Listener {
        void onStateUpdated(int state);
        void onSignalBarsUpdated(int bars);
        void onAudioLevelUpdated(float level);
        void onRemoteMediaStateUpdated(int audioState, int videoState);
        void onSignalingData(@NonNull byte[] data);
        void onStopped(@Nullable String debugLog);
    }

    private static volatile boolean initialized = false;
    private static final Object INIT_LOCK = new Object();

    private final Listener listener;
    private volatile long nativePtr;

    public static void init(@NonNull Context applicationContext) {
        if (initialized) {
            return;
        }
        synchronized (INIT_LOCK) {
            if (initialized) {
                return;
            }
            ContextUtils.initialize(applicationContext.getApplicationContext());
            System.loadLibrary("tgcallsjni");
            if (!nativeInit()) {
                throw new IllegalStateException("tgcallsjni nativeInit failed");
            }
            initialized = true;
        }
    }

    public static boolean isInitialized() {
        return initialized;
    }

    @NonNull
    public static EglBase getSharedEglBase() {
        return VideoCapturerDevice.getEglBase();
    }

    @NonNull
    public static String[] getSupportedVersions() {
        if (!initialized) {
            return new String[0];
        }
        String[] versions = nativeGetSupportedVersions();
        return versions != null ? versions : new String[0];
    }

    public static int getMaxLayer() {
        if (!initialized) {
            return 92;
        }
        return nativeGetMaxLayer();
    }

    public static long createVideoCapturer(@Nullable VideoSink localSink, @Nullable String deviceName) {
        if (!initialized) {
            return 0L;
        }
        return nativeCreateVideoCapturer(localSink, deviceName != null ? deviceName : "front");
    }

    public static void switchCamera(long capturePtr, @NonNull String deviceName) {
        if (initialized && capturePtr != 0) {
            nativeSwitchCamera(capturePtr, deviceName);
        }
    }

    public static void setVideoCapturerState(long capturePtr, int state) {
        if (initialized && capturePtr != 0) {
            nativeSetVideoCapturerState(capturePtr, state);
        }
    }

    public static void destroyVideoCapturer(long capturePtr) {
        if (initialized && capturePtr != 0) {
            nativeDestroyVideoCapturer(capturePtr);
        }
    }

    public TgCallsInstance(@NonNull TgCallsConfig config, long videoCapturePtr, @NonNull Listener listener) {
        if (!initialized) {
            throw new IllegalStateException("Call TgCallsInstance.init(applicationContext) first");
        }
        this.listener = listener;
        this.nativePtr = nativeCreateInstance(config, videoCapturePtr);
        if (this.nativePtr == 0) {
            throw new IllegalStateException("Failed to create native tgcalls instance for version " + config.version);
        }
    }

    public void setIncomingVideoOutput(@Nullable VideoSink remoteSink) {
        long ptr = nativePtr;
        if (ptr != 0) {
            nativeSetIncomingVideoOutput(ptr, remoteSink);
        }
    }

    public void setVideoCapture(long capturePtr) {
        long ptr = nativePtr;
        if (ptr != 0) {
            nativeSetVideoCapture(ptr, capturePtr);
        }
    }

    public void receiveSignalingData(@NonNull byte[] data) {
        long ptr = nativePtr;
        if (ptr != 0) {
            nativeReceiveSignalingData(ptr, data);
        }
    }

    public void setMuteMicrophone(boolean muted) {
        long ptr = nativePtr;
        if (ptr != 0) {
            nativeSetMuteMicrophone(ptr, muted);
        }
    }

    public void setNetworkType(int networkType) {
        long ptr = nativePtr;
        if (ptr != 0) {
            nativeSetNetworkType(ptr, networkType);
        }
    }

    public long getPreferredRelayId() {
        long ptr = nativePtr;
        return ptr != 0 ? nativeGetPreferredRelayId(ptr) : 0L;
    }

    @Nullable
    public String getLastError() {
        long ptr = nativePtr;
        return ptr != 0 ? nativeGetLastError(ptr) : null;
    }

    @Nullable
    public String getDebugLog() {
        long ptr = nativePtr;
        return ptr != 0 ? nativeGetDebugLog(ptr) : null;
    }

    public void stopAndDestroy() {
        long ptr;
        synchronized (this) {
            ptr = nativePtr;
            nativePtr = 0;
        }
        if (ptr != 0) {
            nativeStopAndDestroy(ptr);
        }
    }

    // Invoked from tgcalls_jni.cpp
    @Keep
    private void onNativeStateUpdated(int state) {
        listener.onStateUpdated(state);
    }

    @Keep
    private void onNativeSignalBarsUpdated(int bars) {
        listener.onSignalBarsUpdated(bars);
    }

    @Keep
    private void onNativeAudioLevelUpdated(float level) {
        listener.onAudioLevelUpdated(level);
    }

    @Keep
    private void onNativeRemoteMediaStateUpdated(int audioState, int videoState) {
        listener.onRemoteMediaStateUpdated(audioState, videoState);
    }

    @Keep
    private void onNativeSignalingData(byte[] data) {
        if (data != null) {
            listener.onSignalingData(data);
        }
    }

    @Keep
    private void onNativeStopped(@Nullable String debugLog) {
        listener.onStopped(debugLog);
    }

    private static native boolean nativeInit();
    private static native String[] nativeGetSupportedVersions();
    private static native int nativeGetMaxLayer();
    private static native long nativeCreateVideoCapturer(@Nullable VideoSink localSink, String deviceName);
    private static native void nativeSwitchCamera(long capturePtr, String deviceName);
    private static native void nativeSetVideoCapturerState(long capturePtr, int state);
    private static native void nativeDestroyVideoCapturer(long capturePtr);

    private native long nativeCreateInstance(TgCallsConfig config, long videoCapturePtr);
    private native void nativeSetIncomingVideoOutput(long ptr, @Nullable VideoSink remoteSink);
    private native void nativeSetVideoCapture(long ptr, long capturePtr);
    private native void nativeReceiveSignalingData(long ptr, byte[] data);
    private native void nativeSetMuteMicrophone(long ptr, boolean muted);
    private native void nativeSetNetworkType(long ptr, int networkType);
    private native long nativeGetPreferredRelayId(long ptr);
    private native String nativeGetLastError(long ptr);
    private native String nativeGetDebugLog(long ptr);
    private native void nativeStopAndDestroy(long ptr);
}
