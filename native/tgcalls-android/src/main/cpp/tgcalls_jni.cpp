#include <jni.h>
#include <android/log.h>

#include <array>
#include <atomic>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <api/environment/environment_factory.h>
#include <modules/utility/include/jvm_android.h>
#include <rtc_base/ssl_adapter.h>
#include <sdk/android/native_api/audio_device_module/audio_device_android.h>
#include <sdk/android/native_api/base/init.h>
#include <sdk/android/native_api/jni/jvm.h>
#include <sdk/android/native_api/video/wrapper.h>

#include <tgcalls/Instance.h>
#include <tgcalls/StaticThreads.h>
#include <tgcalls/VideoCaptureInterface.h>
#include <tgcalls/platform/android/AndroidContext.h>
#include <tgcalls/platform/android/AndroidInterface.h>
#include <tgcalls/v2/InstanceV2Impl.h>
#include <tgcalls/v2/InstanceV2ReferenceImpl.h>

#define LOG_TAG "ImtelegaTgCallsJNI"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

std::mutex g_initMutex;
bool g_initialized = false;

jclass g_instanceClass = nullptr;
jmethodID g_onStateUpdated = nullptr;
jmethodID g_onSignalBarsUpdated = nullptr;
jmethodID g_onAudioLevelUpdated = nullptr;
jmethodID g_onRemoteMediaStateUpdated = nullptr;
jmethodID g_onSignalingData = nullptr;
jmethodID g_onStopped = nullptr;

std::string fromJString(JNIEnv *env, jstring str) {
    if (!str) return "";
    const char *chars = env->GetStringUTFChars(str, nullptr);
    if (!chars) return "";
    std::string out(chars);
    env->ReleaseStringUTFChars(str, chars);
    return out;
}

std::string getStringField(JNIEnv *env, jclass cls, jobject obj, const char *name) {
    jfieldID fid = env->GetFieldID(cls, name, "Ljava/lang/String;");
    if (!fid) return "";
    auto jstr = (jstring) env->GetObjectField(obj, fid);
    std::string res = fromJString(env, jstr);
    if (jstr) env->DeleteLocalRef(jstr);
    return res;
}

bool getBooleanField(JNIEnv *env, jclass cls, jobject obj, const char *name) {
    jfieldID fid = env->GetFieldID(cls, name, "Z");
    return fid ? (env->GetBooleanField(obj, fid) == JNI_TRUE) : false;
}

int getIntField(JNIEnv *env, jclass cls, jobject obj, const char *name) {
    jfieldID fid = env->GetFieldID(cls, name, "I");
    return fid ? (int) env->GetIntField(obj, fid) : 0;
}

int64_t getLongField(JNIEnv *env, jclass cls, jobject obj, const char *name) {
    jfieldID fid = env->GetFieldID(cls, name, "J");
    return fid ? (int64_t) env->GetLongField(obj, fid) : 0;
}

tgcalls::NetworkType toNetworkType(int value) {
    switch (value) {
        case 1: return tgcalls::NetworkType::Gprs;
        case 2: return tgcalls::NetworkType::Edge;
        case 3: return tgcalls::NetworkType::ThirdGeneration;
        case 4: return tgcalls::NetworkType::Hspa;
        case 5: return tgcalls::NetworkType::Lte;
        case 6: return tgcalls::NetworkType::WiFi;
        case 7: return tgcalls::NetworkType::Ethernet;
        default: return tgcalls::NetworkType::Unknown;
    }
}

jint toJavaState(tgcalls::State state) {
    switch (state) {
        case tgcalls::State::WaitInit: return 1;
        case tgcalls::State::WaitInitAck: return 2;
        case tgcalls::State::Established: return 3;
        case tgcalls::State::Failed: return 4;
        case tgcalls::State::Reconnecting: return 5;
        default: return 1;
    }
}

jint toJavaAudioState(tgcalls::AudioState state) {
    return state == tgcalls::AudioState::Active ? 1 : 0;
}

jint toJavaVideoState(tgcalls::VideoState state) {
    switch (state) {
        case tgcalls::VideoState::Paused: return 1;
        case tgcalls::VideoState::Active: return 2;
        case tgcalls::VideoState::Inactive:
        default: return 0;
    }
}

struct VideoCaptureHolder {
    std::shared_ptr<tgcalls::VideoCaptureInterface> capture;
    std::shared_ptr<webrtc::VideoSinkInterface<webrtc::VideoFrame>> localSink;
};

struct CallbackBridge {
    std::mutex mutex;
    jobject javaInstance = nullptr;
    bool alive = true;
    int inFlight = 0;

    explicit CallbackBridge(JNIEnv *env, jobject instance) {
        javaInstance = env->NewGlobalRef(instance);
    }

    ~CallbackBridge() {
        release();
    }

    void release() {
        jobject toDelete = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex);
            alive = false;
            if (inFlight == 0) {
                toDelete = javaInstance;
                javaInstance = nullptr;
            }
        }
        if (toDelete) {
            JNIEnv *env = webrtc::AttachCurrentThreadIfNeeded();
            if (env) {
                env->DeleteGlobalRef(toDelete);
            }
        }
    }

    template <typename Fn>
    void withJava(Fn &&fn) {
        jobject inst = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!alive || !javaInstance) return;
            inst = javaInstance;
            ++inFlight;
        }
        JNIEnv *env = webrtc::AttachCurrentThreadIfNeeded();
        if (env) {
            fn(env, inst);
            if (env->ExceptionCheck()) {
                env->ExceptionDescribe();
                env->ExceptionClear();
            }
        }
        jobject toDelete = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex);
            --inFlight;
            if (inFlight == 0 && !alive) {
                toDelete = javaInstance;
                javaInstance = nullptr;
            }
        }
        if (toDelete) {
            JNIEnv *delEnv = webrtc::AttachCurrentThreadIfNeeded();
            if (delEnv) {
                delEnv->DeleteGlobalRef(toDelete);
            }
        }
    }
};

struct TgCallsContext {
    std::shared_ptr<tgcalls::Instance> instance;
    std::shared_ptr<CallbackBridge> bridge;
    std::shared_ptr<webrtc::VideoSinkInterface<webrtc::VideoFrame>> incomingVideoSink;
    std::string persistentStatePath;
    std::mutex mutex;
};

std::mutex g_handlesMutex;
jlong g_nextHandleId = 1;
std::unordered_map<jlong, std::shared_ptr<VideoCaptureHolder>> g_videoCapturers;
std::unordered_map<jlong, std::shared_ptr<TgCallsContext>> g_instances;

jlong registerVideoCapturer(std::shared_ptr<VideoCaptureHolder> holder) {
    std::lock_guard<std::mutex> lock(g_handlesMutex);
    jlong id = g_nextHandleId++;
    g_videoCapturers.emplace(id, std::move(holder));
    return id;
}

std::shared_ptr<VideoCaptureHolder> lookupVideoCapturer(jlong id) {
    if (id == 0) return nullptr;
    std::lock_guard<std::mutex> lock(g_handlesMutex);
    auto it = g_videoCapturers.find(id);
    return it != g_videoCapturers.end() ? it->second : nullptr;
}

std::shared_ptr<VideoCaptureHolder> removeVideoCapturer(jlong id) {
    if (id == 0) return nullptr;
    std::lock_guard<std::mutex> lock(g_handlesMutex);
    auto it = g_videoCapturers.find(id);
    if (it == g_videoCapturers.end()) return nullptr;
    auto holder = std::move(it->second);
    g_videoCapturers.erase(it);
    return holder;
}

jlong registerInstance(std::shared_ptr<TgCallsContext> ctx) {
    std::lock_guard<std::mutex> lock(g_handlesMutex);
    jlong id = g_nextHandleId++;
    g_instances.emplace(id, std::move(ctx));
    return id;
}

std::shared_ptr<TgCallsContext> lookupInstance(jlong id) {
    if (id == 0) return nullptr;
    std::lock_guard<std::mutex> lock(g_handlesMutex);
    auto it = g_instances.find(id);
    return it != g_instances.end() ? it->second : nullptr;
}

std::shared_ptr<TgCallsContext> removeInstance(jlong id) {
    if (id == 0) return nullptr;
    std::lock_guard<std::mutex> lock(g_handlesMutex);
    auto it = g_instances.find(id);
    if (it == g_instances.end()) return nullptr;
    auto ctx = std::move(it->second);
    g_instances.erase(it);
    return ctx;
}

void readPersistentState(const std::string &path, tgcalls::PersistentState &out) {
    if (path.empty()) return;
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) return;
    std::streamsize size = file.tellg();
    if (size <= 0 || size > 1024 * 1024) return;
    file.seekg(0, std::ios::beg);
    out.value.resize(static_cast<size_t>(size));
    file.read(reinterpret_cast<char *>(out.value.data()), size);
}

void writePersistentState(const std::string &path, const tgcalls::PersistentState &state) {
    if (path.empty() || state.value.empty()) return;
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) return;
    file.write(reinterpret_cast<const char *>(state.value.data()), static_cast<std::streamsize>(state.value.size()));
}

} // namespace

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeInit(JNIEnv *env, jclass clazz) {
    std::lock_guard<std::mutex> lock(g_initMutex);
    if (g_initialized) return JNI_TRUE;

    JavaVM *vm = nullptr;
    if (env->GetJavaVM(&vm) != JNI_OK || !vm) {
        LOGE("nativeInit: GetJavaVM failed");
        return JNI_FALSE;
    }

    webrtc::InitAndroid(vm);
    webrtc::JVM::Initialize(vm);
    webrtc::InitializeSSL();

    auto instanceClass = (jclass) env->NewGlobalRef(clazz);
    if (!instanceClass) {
        LOGE("nativeInit: NewGlobalRef failed");
        return JNI_FALSE;
    }

    jmethodID onStateUpdated = env->GetMethodID(instanceClass, "onNativeStateUpdated", "(I)V");
    jmethodID onSignalBarsUpdated = env->GetMethodID(instanceClass, "onNativeSignalBarsUpdated", "(I)V");
    jmethodID onAudioLevelUpdated = env->GetMethodID(instanceClass, "onNativeAudioLevelUpdated", "(F)V");
    jmethodID onRemoteMediaStateUpdated = env->GetMethodID(instanceClass, "onNativeRemoteMediaStateUpdated", "(II)V");
    jmethodID onSignalingData = env->GetMethodID(instanceClass, "onNativeSignalingData", "([B)V");
    jmethodID onStopped = env->GetMethodID(instanceClass, "onNativeStopped", "(Ljava/lang/String;)V");

    if (env->ExceptionCheck() ||
        !onStateUpdated ||
        !onSignalBarsUpdated ||
        !onAudioLevelUpdated ||
        !onRemoteMediaStateUpdated ||
        !onSignalingData ||
        !onStopped) {
        LOGE("nativeInit: failed to resolve TgCallsInstance callback methods");
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
        }
        env->DeleteGlobalRef(instanceClass);
        return JNI_FALSE;
    }

    g_instanceClass = instanceClass;
    g_onStateUpdated = onStateUpdated;
    g_onSignalBarsUpdated = onSignalBarsUpdated;
    g_onAudioLevelUpdated = onAudioLevelUpdated;
    g_onRemoteMediaStateUpdated = onRemoteMediaStateUpdated;
    g_onSignalingData = onSignalingData;
    g_onStopped = onStopped;

    tgcalls::Register<tgcalls::InstanceV2Impl>();
    tgcalls::Register<tgcalls::InstanceV2ReferenceImpl>();

    g_initialized = true;
    LOGI("tgcallsjni initialized (maxLayer=%d, versions=%zu)",
         tgcalls::Meta::MaxLayer(),
         tgcalls::Meta::Versions().size());
    return JNI_TRUE;
}

JNIEXPORT jobjectArray JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeGetSupportedVersions(JNIEnv *env, jclass) {
    auto versions = tgcalls::Meta::Versions();
    jclass stringClass = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray(static_cast<jsize>(versions.size()), stringClass, nullptr);
    for (size_t i = 0; i < versions.size(); i++) {
        jstring s = env->NewStringUTF(versions[i].c_str());
        env->SetObjectArrayElement(arr, static_cast<jsize>(i), s);
        env->DeleteLocalRef(s);
    }
    env->DeleteLocalRef(stringClass);
    return arr;
}

JNIEXPORT jint JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeGetMaxLayer(JNIEnv *, jclass) {
    return static_cast<jint>(tgcalls::Meta::MaxLayer());
}

JNIEXPORT jlong JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeCreateVideoCapturer(
    JNIEnv *env,
    jclass,
    jobject localSink,
    jstring jDeviceName
) {
    std::string deviceName = fromJString(env, jDeviceName);
    auto platformContext = std::make_shared<tgcalls::AndroidContext>(env, nullptr, nullptr, false);
    auto uniqueCapture = tgcalls::VideoCaptureInterface::Create(
        tgcalls::StaticThreads::getThreads(),
        deviceName,
        false,
        platformContext
    );
    if (!uniqueCapture) {
        LOGE("VideoCaptureInterface::Create returned null");
        return 0;
    }

    auto holder = std::make_shared<VideoCaptureHolder>();
    holder->capture = std::shared_ptr<tgcalls::VideoCaptureInterface>(std::move(uniqueCapture));
    if (localSink != nullptr) {
        auto nativeSink = webrtc::JavaToNativeVideoSink(env, localSink);
        holder->localSink = std::shared_ptr<webrtc::VideoSinkInterface<webrtc::VideoFrame>>(std::move(nativeSink));
        holder->capture->setOutput(holder->localSink);
    }
    return registerVideoCapturer(std::move(holder));
}

JNIEXPORT void JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeSwitchCamera(
    JNIEnv *env,
    jclass,
    jlong capturePtr,
    jstring jDeviceName
) {
    auto holder = lookupVideoCapturer(capturePtr);
    if (!holder || !holder->capture) return;
    holder->capture->switchToDevice(fromJString(env, jDeviceName), false);
}

JNIEXPORT void JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeSetVideoCapturerState(
    JNIEnv *,
    jclass,
    jlong capturePtr,
    jint state
) {
    auto holder = lookupVideoCapturer(capturePtr);
    if (!holder || !holder->capture) return;
    tgcalls::VideoState vs = tgcalls::VideoState::Inactive;
    if (state == 1) vs = tgcalls::VideoState::Paused;
    else if (state == 2) vs = tgcalls::VideoState::Active;
    holder->capture->setState(vs);
}

JNIEXPORT void JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeDestroyVideoCapturer(
    JNIEnv *,
    jclass,
    jlong capturePtr
) {
    auto holder = removeVideoCapturer(capturePtr);
    (void) holder;
}

JNIEXPORT jlong JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeCreateInstance(
    JNIEnv *env,
    jobject thiz,
    jobject jConfig,
    jlong videoCapturePtr
) {
    if (!jConfig) return 0;

    jclass cfgCls = env->GetObjectClass(jConfig);
    std::string version = getStringField(env, cfgCls, jConfig, "version");
    bool isOutgoing = getBooleanField(env, cfgCls, jConfig, "isOutgoing");
    bool allowP2p = getBooleanField(env, cfgCls, jConfig, "allowP2p");
    bool forceTcp = getBooleanField(env, cfgCls, jConfig, "forceTcp");
    int maxApiLayer = getIntField(env, cfgCls, jConfig, "maxApiLayer");
    int networkType = getIntField(env, cfgCls, jConfig, "networkType");
    bool enableAec = getBooleanField(env, cfgCls, jConfig, "enableAec");
    bool enableNs = getBooleanField(env, cfgCls, jConfig, "enableNs");
    bool enableAgc = getBooleanField(env, cfgCls, jConfig, "enableAgc");
    bool enableHighBitrateVideo = getBooleanField(env, cfgCls, jConfig, "enableHighBitrateVideo");
    std::string customParameters = getStringField(env, cfgCls, jConfig, "customParameters");
    std::string logPath = getStringField(env, cfgCls, jConfig, "logPath");
    std::string statsLogPath = getStringField(env, cfgCls, jConfig, "statsLogPath");
    std::string persistentStatePath = getStringField(env, cfgCls, jConfig, "persistentStatePath");

    jfieldID keyFid = env->GetFieldID(cfgCls, "encryptionKey", "[B");
    auto jKey = (jbyteArray) env->GetObjectField(jConfig, keyFid);
    if (!jKey || env->GetArrayLength(jKey) != tgcalls::EncryptionKey::kSize) {
        LOGE("Invalid encryptionKey length");
        if (jKey) env->DeleteLocalRef(jKey);
        env->DeleteLocalRef(cfgCls);
        return 0;
    }
    auto keyArray = std::make_shared<std::array<uint8_t, tgcalls::EncryptionKey::kSize>>();
    env->GetByteArrayRegion(jKey, 0, tgcalls::EncryptionKey::kSize, reinterpret_cast<jbyte *>(keyArray->data()));
    env->DeleteLocalRef(jKey);

    std::vector<tgcalls::Endpoint> endpoints;
    std::vector<tgcalls::RtcServer> rtcServers;

    jfieldID serversFid = env->GetFieldID(cfgCls, "servers", "[Lcom/imtelega/tgcalls/TgCallsConfig$Server;");
    auto jServers = (jobjectArray) env->GetObjectField(jConfig, serversFid);
    if (jServers) {
        jsize count = env->GetArrayLength(jServers);
        jclass srvCls = env->FindClass("com/imtelega/tgcalls/TgCallsConfig$Server");
        jfieldID peerTagFid = env->GetFieldID(srvCls, "peerTag", "[B");
        for (jsize i = 0; i < count; i++) {
            jobject jSrv = env->GetObjectArrayElement(jServers, i);
            if (!jSrv) continue;
            int64_t id = getLongField(env, srvCls, jSrv, "id");
            std::string ip = getStringField(env, srvCls, jSrv, "ip");
            std::string ipv6 = getStringField(env, srvCls, jSrv, "ipv6");
            uint16_t port = static_cast<uint16_t>(getIntField(env, srvCls, jSrv, "port"));
            bool isWebrtc = getBooleanField(env, srvCls, jSrv, "isWebrtc");
            bool isTurn = getBooleanField(env, srvCls, jSrv, "isTurn");
            bool isTcp = getBooleanField(env, srvCls, jSrv, "isTcp");

            if (isWebrtc) {
                std::string username = getStringField(env, srvCls, jSrv, "username");
                std::string password = getStringField(env, srvCls, jSrv, "password");
                if (!ip.empty()) {
                    tgcalls::RtcServer rtc{};
                    rtc.id = static_cast<uint8_t>(id & 0xFF);
                    rtc.host = ip;
                    rtc.port = port;
                    rtc.login = username;
                    rtc.password = password;
                    rtc.isTurn = isTurn;
                    rtc.isTcp = isTcp;
                    rtcServers.push_back(rtc);
                }
                if (!ipv6.empty()) {
                    tgcalls::RtcServer rtc{};
                    rtc.id = static_cast<uint8_t>(id & 0xFF);
                    rtc.host = ipv6;
                    rtc.port = port;
                    rtc.login = username;
                    rtc.password = password;
                    rtc.isTurn = isTurn;
                    rtc.isTcp = isTcp;
                    rtcServers.push_back(rtc);
                }
            } else {
                tgcalls::Endpoint ep{};
                ep.endpointId = id;
                ep.host.ipv4 = ip;
                ep.host.ipv6 = ipv6;
                ep.port = port;
                ep.type = (forceTcp || isTcp) ? tgcalls::EndpointType::TcpRelay : tgcalls::EndpointType::UdpRelay;
                auto jTag = (jbyteArray) env->GetObjectField(jSrv, peerTagFid);
                if (jTag) {
                    jsize tagLen = env->GetArrayLength(jTag);
                    if (tagLen > 0 && tagLen <= 16) {
                        env->GetByteArrayRegion(jTag, 0, tagLen, reinterpret_cast<jbyte *>(ep.peerTag));
                    }
                    env->DeleteLocalRef(jTag);
                }
                endpoints.push_back(ep);
            }
            env->DeleteLocalRef(jSrv);
        }
        env->DeleteLocalRef(srvCls);
        env->DeleteLocalRef(jServers);
    }
    env->DeleteLocalRef(cfgCls);

    auto bridge = std::make_shared<CallbackBridge>(env, thiz);
    std::shared_ptr<tgcalls::VideoCaptureInterface> capture;
    if (videoCapturePtr != 0) {
        auto holder = lookupVideoCapturer(videoCapturePtr);
        if (holder) capture = holder->capture;
    }

    tgcalls::Descriptor descriptor = {
        .version = version,
        .config = tgcalls::Config{
            .initializationTimeout = 30.0,
            .receiveTimeout = 20.0,
            .dataSaving = tgcalls::DataSaving::Never,
            .enableP2P = allowP2p,
            .allowTCP = forceTcp,
            .enableStunMarking = true,
            .enableAEC = enableAec,
            .enableNS = enableNs,
            .enableAGC = enableAgc,
            .enableCallUpgrade = false,
            .enableVolumeControl = true,
            .logPath = {logPath},
            .statsLogPath = {statsLogPath},
            .maxApiLayer = maxApiLayer,
            .enableHighBitrateVideo = enableHighBitrateVideo,
            .preferredVideoCodecs = {},
            .customParameters = customParameters,
        },
        .endpoints = std::move(endpoints),
        .rtcServers = std::move(rtcServers),
        .initialNetworkType = toNetworkType(networkType),
        .encryptionKey = tgcalls::EncryptionKey(std::move(keyArray), isOutgoing),
        .videoCapture = capture,
        .stateUpdated = [bridge](tgcalls::State state) {
            bridge->withJava([state](JNIEnv *cbEnv, jobject inst) {
                cbEnv->CallVoidMethod(inst, g_onStateUpdated, toJavaState(state));
            });
        },
        .signalBarsUpdated = [bridge](int bars) {
            bridge->withJava([bars](JNIEnv *cbEnv, jobject inst) {
                cbEnv->CallVoidMethod(inst, g_onSignalBarsUpdated, static_cast<jint>(bars));
            });
        },
        .audioLevelUpdated = [bridge](float level) {
            bridge->withJava([level](JNIEnv *cbEnv, jobject inst) {
                cbEnv->CallVoidMethod(inst, g_onAudioLevelUpdated, static_cast<jfloat>(level));
            });
        },
        .remoteMediaStateUpdated = [bridge](tgcalls::AudioState audioState, tgcalls::VideoState videoState) {
            bridge->withJava([audioState, videoState](JNIEnv *cbEnv, jobject inst) {
                cbEnv->CallVoidMethod(
                    inst,
                    g_onRemoteMediaStateUpdated,
                    toJavaAudioState(audioState),
                    toJavaVideoState(videoState)
                );
            });
        },
        .signalingDataEmitted = [bridge](const std::vector<uint8_t> &data) {
            bridge->withJava([data](JNIEnv *cbEnv, jobject inst) {
                jbyteArray arr = cbEnv->NewByteArray(static_cast<jsize>(data.size()));
                if (arr) {
                    if (!data.empty()) {
                        cbEnv->SetByteArrayRegion(
                            arr,
                            0,
                            static_cast<jsize>(data.size()),
                            reinterpret_cast<const jbyte *>(data.data())
                        );
                    }
                    cbEnv->CallVoidMethod(inst, g_onSignalingData, arr);
                    cbEnv->DeleteLocalRef(arr);
                }
            });
        },
        .createAudioDeviceModule = [](webrtc::TaskQueueFactory *taskQueueFactory) {
            webrtc::EnvironmentFactory environmentFactory;
            environmentFactory.Set(taskQueueFactory);
            return webrtc::CreateAndroidAudioDeviceModule(
                environmentFactory.Create(),
                webrtc::AudioDeviceModule::kAndroidJavaAudio
            );
        },
    };

    readPersistentState(persistentStatePath, descriptor.persistentState);

    auto instance = tgcalls::Meta::Create(version, std::move(descriptor));
    if (!instance) {
        LOGE("tgcalls::Meta::Create failed for version=%s", version.c_str());
        bridge->release();
        return 0;
    }

    auto ctx = std::make_shared<TgCallsContext>();
    ctx->instance = std::shared_ptr<tgcalls::Instance>(std::move(instance));
    ctx->bridge = std::move(bridge);
    ctx->persistentStatePath = std::move(persistentStatePath);
    return registerInstance(std::move(ctx));
}

JNIEXPORT void JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeSetIncomingVideoOutput(
    JNIEnv *env,
    jobject,
    jlong ptr,
    jobject remoteSink
) {
    auto ctx = lookupInstance(ptr);
    if (!ctx) return;

    std::shared_ptr<tgcalls::Instance> inst;
    std::shared_ptr<webrtc::VideoSinkInterface<webrtc::VideoFrame>> sink;
    if (remoteSink != nullptr) {
        auto nativeSink = webrtc::JavaToNativeVideoSink(env, remoteSink);
        sink = std::shared_ptr<webrtc::VideoSinkInterface<webrtc::VideoFrame>>(std::move(nativeSink));
    }
    {
        std::lock_guard<std::mutex> lock(ctx->mutex);
        inst = ctx->instance;
        if (!inst) return;
        ctx->incomingVideoSink = sink;
    }
    if (sink) {
        inst->setIncomingVideoOutput(sink);
    } else {
        inst->setIncomingVideoOutput(std::weak_ptr<webrtc::VideoSinkInterface<webrtc::VideoFrame>>());
    }
}

JNIEXPORT void JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeSetVideoCapture(
    JNIEnv *,
    jobject,
    jlong ptr,
    jlong capturePtr
) {
    auto ctx = lookupInstance(ptr);
    if (!ctx) return;
    std::shared_ptr<tgcalls::Instance> inst;
    {
        std::lock_guard<std::mutex> lock(ctx->mutex);
        inst = ctx->instance;
    }
    if (!inst) return;
    if (capturePtr != 0) {
        auto holder = lookupVideoCapturer(capturePtr);
        inst->setVideoCapture(holder ? holder->capture : nullptr);
    } else {
        inst->setVideoCapture(nullptr);
    }
}

JNIEXPORT void JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeReceiveSignalingData(
    JNIEnv *env,
    jobject,
    jlong ptr,
    jbyteArray jData
) {
    auto ctx = lookupInstance(ptr);
    if (!ctx || !jData) return;
    jsize len = env->GetArrayLength(jData);
    std::vector<uint8_t> data(static_cast<size_t>(len));
    if (len > 0) {
        env->GetByteArrayRegion(jData, 0, len, reinterpret_cast<jbyte *>(data.data()));
    }
    std::shared_ptr<tgcalls::Instance> inst;
    {
        std::lock_guard<std::mutex> lock(ctx->mutex);
        inst = ctx->instance;
    }
    if (inst) {
        inst->receiveSignalingData(data);
    }
}

JNIEXPORT void JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeSetMuteMicrophone(
    JNIEnv *,
    jobject,
    jlong ptr,
    jboolean muted
) {
    auto ctx = lookupInstance(ptr);
    if (!ctx) return;
    std::shared_ptr<tgcalls::Instance> inst;
    {
        std::lock_guard<std::mutex> lock(ctx->mutex);
        inst = ctx->instance;
    }
    if (inst) {
        inst->setMuteMicrophone(muted == JNI_TRUE);
    }
}

JNIEXPORT void JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeSetNetworkType(
    JNIEnv *,
    jobject,
    jlong ptr,
    jint networkType
) {
    auto ctx = lookupInstance(ptr);
    if (!ctx) return;
    std::shared_ptr<tgcalls::Instance> inst;
    {
        std::lock_guard<std::mutex> lock(ctx->mutex);
        inst = ctx->instance;
    }
    if (inst) {
        inst->setNetworkType(toNetworkType(networkType));
    }
}

JNIEXPORT jlong JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeGetPreferredRelayId(
    JNIEnv *,
    jobject,
    jlong ptr
) {
    auto ctx = lookupInstance(ptr);
    if (!ctx) return 0;
    std::shared_ptr<tgcalls::Instance> inst;
    {
        std::lock_guard<std::mutex> lock(ctx->mutex);
        inst = ctx->instance;
    }
    return inst ? static_cast<jlong>(inst->getPreferredRelayId()) : 0;
}

JNIEXPORT jstring JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeGetLastError(
    JNIEnv *env,
    jobject,
    jlong ptr
) {
    auto ctx = lookupInstance(ptr);
    if (!ctx) return nullptr;
    std::shared_ptr<tgcalls::Instance> inst;
    {
        std::lock_guard<std::mutex> lock(ctx->mutex);
        inst = ctx->instance;
    }
    if (!inst) return nullptr;
    std::string err = inst->getLastError();
    return err.empty() ? nullptr : env->NewStringUTF(err.c_str());
}

JNIEXPORT jstring JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeGetDebugLog(
    JNIEnv *env,
    jobject,
    jlong ptr
) {
    auto ctx = lookupInstance(ptr);
    if (!ctx) return nullptr;
    std::shared_ptr<tgcalls::Instance> inst;
    {
        std::lock_guard<std::mutex> lock(ctx->mutex);
        inst = ctx->instance;
    }
    if (!inst) return nullptr;
    std::string log = inst->getDebugInfo();
    return log.empty() ? nullptr : env->NewStringUTF(log.c_str());
}

JNIEXPORT void JNICALL
Java_com_imtelega_tgcalls_TgCallsInstance_nativeStopAndDestroy(
    JNIEnv *,
    jobject,
    jlong ptr
) {
    auto ctx = removeInstance(ptr);
    if (!ctx) return;

    std::shared_ptr<tgcalls::Instance> inst;
    std::shared_ptr<CallbackBridge> bridge;
    std::string statePath;
    {
        std::lock_guard<std::mutex> lock(ctx->mutex);
        inst = std::move(ctx->instance);
        bridge = ctx->bridge;
        statePath = ctx->persistentStatePath;
        ctx->incomingVideoSink.reset();
    }

    if (inst) {
        inst->stop([inst, bridge, statePath](tgcalls::FinalState finalState) {
            writePersistentState(statePath, finalState.persistentState);
            if (bridge) {
                bridge->withJava([&finalState](JNIEnv *cbEnv, jobject javaInst) {
                    jstring jLog = finalState.debugLog.empty()
                        ? nullptr
                        : cbEnv->NewStringUTF(finalState.debugLog.c_str());
                    cbEnv->CallVoidMethod(javaInst, g_onStopped, jLog);
                    if (jLog) cbEnv->DeleteLocalRef(jLog);
                });
                bridge->release();
            }
        });
    } else if (bridge) {
        bridge->release();
    }
}

} // extern "C"
