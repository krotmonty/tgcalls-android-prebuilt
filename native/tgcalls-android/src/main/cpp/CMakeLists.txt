cmake_minimum_required(VERSION 3.22.1 FATAL_ERROR)
project(imtelega_tgcalls VERSION 1.0.0 LANGUAGES C CXX ASM)

if(NOT TGX_ROOT OR NOT EXISTS "${TGX_ROOT}/app/jni/tgvoip/CMakeLists.txt")
    message(FATAL_ERROR "TGX_ROOT must point to a TGX-Android/Telegram-X checkout")
endif()
if(NOT PREBUILT_ROOT)
    message(FATAL_ERROR "PREBUILT_ROOT must point to prebuilt OpenSSL & libvpx directory")
endif()

set(TGX_JNI_DIR "${TGX_ROOT}/app/jni")
set(TGVOIP_DIR "${TGX_JNI_DIR}/tgvoip")
set(THIRDPARTY_DIR "${TGX_JNI_DIR}/third_party")
set(TGCALLS_DEPS_DIR "${TGVOIP_DIR}/third_party")
set(STUB_DIR "${TGVOIP_DIR}/stub")
set(OPUS_DIR "${THIRDPARTY_DIR}/opus")
set(ENABLE_TGVOIP ON)

add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>)

# Static OpenSSL (built per ABI in PREBUILT_ROOT/openssl/<abi>)
set(OPENSSL_ABI_DIR "${PREBUILT_ROOT}/openssl/${ANDROID_ABI}")
add_library(crypto STATIC IMPORTED GLOBAL)
set_target_properties(crypto PROPERTIES
    IMPORTED_LOCATION "${OPENSSL_ABI_DIR}/lib/libcrypto.a"
    INTERFACE_INCLUDE_DIRECTORIES "${OPENSSL_ABI_DIR}/include"
)
add_library(ssl STATIC IMPORTED GLOBAL)
set_target_properties(ssl PROPERTIES
    IMPORTED_LOCATION "${OPENSSL_ABI_DIR}/lib/libssl.a"
    INTERFACE_INCLUDE_DIRECTORIES "${OPENSSL_ABI_DIR}/include"
)
target_link_libraries(ssl INTERFACE crypto)

# Static libvpx (built per ABI in PREBUILT_ROOT/libvpx/<abi>)
set(VPX_ABI_DIR "${PREBUILT_ROOT}/libvpx/${ANDROID_ABI}")
add_library(vpx STATIC IMPORTED GLOBAL)
set_target_properties(vpx PROPERTIES
    IMPORTED_LOCATION "${VPX_ABI_DIR}/lib/libvpx.a"
    INTERFACE_INCLUDE_DIRECTORIES "${VPX_ABI_DIR}/include"
)

# Static minimal FFmpeg (avcodec + avutil for WebRTC H.264 decoder)
set(FFMPEG_ABI_DIR "${PREBUILT_ROOT}/ffmpeg/${ANDROID_ABI}")
add_library(avutil STATIC IMPORTED GLOBAL)
set_target_properties(avutil PROPERTIES
    IMPORTED_LOCATION "${FFMPEG_ABI_DIR}/lib/libavutil.a"
    INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_ABI_DIR}/include"
)
add_library(avcodec STATIC IMPORTED GLOBAL)
set_target_properties(avcodec PROPERTIES
    IMPORTED_LOCATION "${FFMPEG_ABI_DIR}/lib/libavcodec.a"
    INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_ABI_DIR}/include"
)
target_link_libraries(avcodec INTERFACE avutil)

# cpufeatures from NDK
include(AndroidNdkModules)
android_ndk_import_module_cpufeatures()

# Opus + libyuv
include("${TGX_JNI_DIR}/BuildOpus.cmake")

set(YUV_DIR "${THIRDPARTY_DIR}/libyuv")
add_subdirectory("${YUV_DIR}" "${CMAKE_BINARY_DIR}/third_party/libyuv" EXCLUDE_FROM_ALL)
if(TARGET yuv_shared)
    set_target_properties(yuv_shared PROPERTIES
        EXCLUDE_FROM_ALL TRUE
        EXCLUDE_FROM_DEFAULT_BUILD TRUE
    )
endif()
target_include_directories(yuv PUBLIC "${YUV_DIR}/include")

# tgcalls dependency stack (reusing Telegram-X CMake recipes)
include("${TGVOIP_DIR}/BuildLibSRTP.cmake")
include("${TGVOIP_DIR}/BuildOpenH264.cmake")
include("${TGVOIP_DIR}/BuildAbsl.cmake")
include("${TGVOIP_DIR}/BuildJson11.cmake")
include("${TGVOIP_DIR}/BuildRNNoise.cmake")
include("${TGVOIP_DIR}/BuildWebRTC.cmake")
include("${TGVOIP_DIR}/BuildTgCalls.cmake")

# Match Telegram-X root include paths for webrtc & tgcalls without shadowing openh264's utils.h
target_include_directories(webrtc PRIVATE "${TGX_JNI_DIR}" "${TGVOIP_DIR}")
target_include_directories(tgcalls PRIVATE "${TGX_JNI_DIR}" "${TGVOIP_DIR}")
# Clang 19 warns on field reorder in upstream InstanceV2CompatImpl.cpp under -Wall -Werror
target_compile_options(tgcalls PUBLIC -Wno-error)

set(TGCALLS_LIB "tgcallsjni")

add_library(${TGCALLS_LIB} SHARED
    tgcalls_jni.cpp

    "${WEBRTC_DIR}/sdk/android/native_api/audio_device_module/audio_device_android.cc"
    "${WEBRTC_DIR}/sdk/android/native_api/base/init.cc"
    "${WEBRTC_DIR}/sdk/android/native_api/codecs/wrapper.cc"

    "${WEBRTC_DIR}/sdk/android/native_api/jni/application_context_provider.cc"
    "${WEBRTC_DIR}/sdk/android/native_api/jni/class_loader.cc"
    "${WEBRTC_DIR}/sdk/android/native_api/jni/java_types.cc"
    "${WEBRTC_DIR}/sdk/android/native_api/jni/jvm.cc"

    "${WEBRTC_DIR}/sdk/android/native_api/network_monitor/network_monitor.cc"
    "${WEBRTC_DIR}/sdk/android/native_api/peerconnection/peer_connection_factory.cc"
    "${WEBRTC_DIR}/sdk/android/native_api/stacktrace/stacktrace.cc"
    "${WEBRTC_DIR}/sdk/android/native_api/video/video_source.cc"
    "${WEBRTC_DIR}/sdk/android/native_api/video/wrapper.cc"

    "${WEBRTC_DIR}/sdk/android/src/jni/audio_device/audio_device_module.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/audio_device/audio_record_jni.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/audio_device/audio_track_jni.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/audio_device/java_audio_device_module.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/audio_device/opensles_common.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/audio_device/opensles_player.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/audio_device/opensles_recorder.cc"

    "${WEBRTC_DIR}/sdk/android/src/jni/logging/log_sink.cc"

    "${WEBRTC_DIR}/sdk/android/src/jni/pc/add_ice_candidate_observer.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/audio_track.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/call_session_file_rotating_log_sink.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/crypto_options.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/data_channel.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/dtmf_sender.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/ice_candidate.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/logging.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/media_constraints.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/media_source.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/media_stream.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/media_stream_track.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/owned_factory_and_threads.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/peer_connection.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/peer_connection_factory.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/rtc_certificate.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/rtc_stats_collector_callback_wrapper.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/rtp_capabilities.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/rtp_parameters.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/rtp_receiver.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/rtp_sender.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/rtp_transceiver.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/sdp_observer.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/session_description.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/ssl_certificate_verifier_wrapper.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/stats_observer.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/turn_customizer.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/pc/video.cc"

    "${WEBRTC_DIR}/sdk/android/src/jni/android_histogram.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/android_metrics.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/android_network_monitor.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/android_video_track_source.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/builtin_audio_decoder_factory_factory.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/builtin_audio_encoder_factory_factory.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/egl_base_10_impl.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/encoded_image.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/environment.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/h264_utils.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/java_i420_buffer.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/jni_common.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/jni_helpers.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/jvm.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/native_capturer_observer.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/nv12_buffer.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/nv21_buffer.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/scoped_java_ref_counted.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/software_video_decoder_factory.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/software_video_encoder_factory.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/timestamp_aligner.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_codec_info.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_codec_status.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_decoder_factory_wrapper.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_decoder_fallback.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_decoder_wrapper.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_encoder_factory_wrapper.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_encoder_fallback.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_encoder_wrapper.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_frame.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_sink.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/video_track.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/vp8_codec.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/vp9_codec.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/wrapped_native_i420_buffer.cc"
    "${WEBRTC_DIR}/sdk/android/src/jni/yuv_helper.cc"

    "${TGCALLS_DEPS_DIR}/webrtc_deps/third_party/jni_zero/common_apis.cc"
    "${TGCALLS_DEPS_DIR}/webrtc_deps/third_party/jni_zero/default_conversions.cc"
    "${TGCALLS_DEPS_DIR}/webrtc_deps/third_party/jni_zero/java_refs.cc"
    "${TGCALLS_DEPS_DIR}/webrtc_deps/third_party/jni_zero/jni_zero.cc"
    "${TGCALLS_DEPS_DIR}/webrtc_deps/third_party/jni_zero/logging.cc"
)

target_include_directories(${TGCALLS_LIB} PRIVATE
    "${WEBRTC_DIR}"
    "${WEBRTC_DIR}/generated"
    "${TGCALLS_DEPS_DIR}"
    "${TGCALLS_DEPS_DIR}/tgcalls"
    "${TGCALLS_DEPS_DIR}/abseil-cpp"
    "${TGCALLS_DEPS_DIR}/webrtc_deps"
    "${YUV_DIR}/include"
    "${STUB_DIR}"
    "${TGVOIP_DIR}"
    "${TGX_JNI_DIR}"
)

if(${ANDROID_ABI} STREQUAL "armeabi-v7a" OR ${ANDROID_ABI} STREQUAL "arm64-v8a")
    set_target_properties(${TGCALLS_LIB} PROPERTIES ANDROID_ARM_MODE arm)
endif()

target_compile_definitions(${TGCALLS_LIB} PUBLIC ${WEBRTC_OPTIONS})
target_compile_options(${TGCALLS_LIB} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-std=c++20>")

if(${ANDROID_ABI} STREQUAL "armeabi-v7a")
    target_compile_definitions(${TGCALLS_LIB} PUBLIC WEBRTC_ARCH_ARM WEBRTC_ARCH_ARM_V7 WEBRTC_HAS_NEON)
elseif(${ANDROID_ABI} STREQUAL "arm64-v8a")
    target_compile_definitions(${TGCALLS_LIB} PUBLIC WEBRTC_ARCH_ARM64 WEBRTC_HAS_NEON)
endif()

target_link_libraries(${TGCALLS_LIB}
    tgcalls
    webrtc
    srtp
    openh264
    avcodec
    avutil
    opus
    vpx
    yuv
    ssl
    crypto
    log
    jnigraphics
    GLESv2
    EGL
    android
    OpenSLES
    cpufeatures
)

target_link_options(${TGCALLS_LIB} PRIVATE
    "-Wl,--gc-sections,--icf=safe"
    "-Wl,--exclude-libs,libwebrtc.a:libsrtp.a:libopenh264.a:libavcodec.a:libavutil.a:libopus.a:libvpx.a:libyuv.a:libssl.a:libcrypto.a:libcpufeatures.a:libabsl.a:libjson11.a:librnnoise.a"
    "-Wl,--undefined=Java_org_telegram_messenger_voip_VideoCapturerDevice_nativeGetJavaVideoCapturerObserver"
    "-Wl,--export-dynamic-symbol=Java_org_telegram_messenger_voip_VideoCapturerDevice_nativeGetJavaVideoCapturerObserver"
)

if(${ANDROID_ABI} STREQUAL "arm64-v8a" OR ${ANDROID_ABI} STREQUAL "x86_64")
    # Android 15+ 16 KB ELF alignment
    target_link_options(${TGCALLS_LIB} PRIVATE "-Wl,-z,max-page-size=16384")
endif()
