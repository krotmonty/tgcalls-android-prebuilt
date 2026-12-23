# WebRTC
-keep @org.webrtc.CalledByNative public class *
-keepclassmembers class * {
    @org.webrtc.CalledByNative *;
}
-keep @org.webrtc.CalledByNativeUnchecked public class *
-keepclassmembers class * {
    @org.webrtc.CalledByNativeUnchecked *;
}
-keep class org.webrtc.** { *; }
-keepclassmembers class org.webrtc.** { *; }

# jni_zero
-keepclasseswithmembers,includedescriptorclasses,allowaccessmodification class ** {
    @org.jni_zero.AccessedByNative <fields>;
}
-keepclasseswithmembers,includedescriptorclasses,allowaccessmodification class ** {
    @org.jni_zero.CalledByNative <methods>;
}
-keepclasseswithmembers,includedescriptorclasses,allowaccessmodification class ** {
    @org.jni_zero.CalledByNativeUnchecked <methods>;
}
-keepclasseswithmembernames,includedescriptorclasses,allowaccessmodification class org.jni_zero.GEN_JNI {
    native <methods>;
}

# tgcalls Android JNI callbacks
-keep class org.telegram.messenger.voip.VideoCapturerDevice { *; }
-keepclassmembers class org.telegram.messenger.voip.VideoCapturerDevice { *; }
-keep class com.imtelega.tgcalls.** { *; }
-keepclassmembers class com.imtelega.tgcalls.** { *; }
