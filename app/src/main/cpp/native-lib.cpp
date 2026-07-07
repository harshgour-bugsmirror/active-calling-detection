#include <jni.h>
#include <string>
#include <thread>
#include <chrono>
#include <atomic>
#include <android/log.h>

#define LOG_TAG "ActiveCall_Native"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

static JavaVM* g_vm = nullptr;
static jobject g_applicationInstanceRef = nullptr;
static jobject g_audioManagerRef = nullptr;

static std::atomic<bool> g_isThreadRunning{false};
static std::thread g_monitoringThread;

enum AudioMode { MODE_NORMAL = 0, MODE_IN_CALL = 2, MODE_IN_COMMUNICATION = 3 };

// Helper to reliably get JNIEnv for any calling thread
JNIEnv* getJniEnv() {
    JNIEnv* env = nullptr;
    if (g_vm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_EDETACHED) {
        g_vm->AttachCurrentThread(&env, nullptr);
    }
    return env;
}

// Dispatches a callback string back to the Kotlin layer
void notifyKotlinUI(JNIEnv* env, const std::string& action, const std::string& title = "", const std::string& message = "") {
    if (g_applicationInstanceRef == nullptr) return;

    jclass shellClass = env->GetObjectClass(g_applicationInstanceRef);
    jmethodID callbackMethod = env->GetMethodID(shellClass, "onScannerEvent", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");

    if (callbackMethod != nullptr) {
        jstring jAction = env->NewStringUTF(action.c_str());
        jstring jTitle = env->NewStringUTF(title.c_str());
        jstring jMessage = env->NewStringUTF(message.c_str());

        env->CallVoidMethod(g_applicationInstanceRef, callbackMethod, jAction, jTitle, jMessage);

        env->DeleteLocalRef(jAction);
        env->DeleteLocalRef(jTitle);
        env->DeleteLocalRef(jMessage);
    }
    env->DeleteLocalRef(shellClass);
}

// Main execution block to parse system audio states
void evaluateDeviceState(JNIEnv* env) {
    if (g_audioManagerRef == nullptr) return;

    jclass audioManagerClass = env->GetObjectClass(g_audioManagerRef);
    jmethodID getMode = env->GetMethodID(audioManagerClass, "getMode", "()I");
    jmethodID isMusicActive = env->GetMethodID(audioManagerClass, "isMusicActive", "()Z");
    jmethodID isBluetoothScoOn = env->GetMethodID(audioManagerClass, "isBluetoothScoOn", "()Z");

    jint currentMode = env->CallIntMethod(g_audioManagerRef, getMode);
    jboolean isMusicStreaming = env->CallBooleanMethod(g_audioManagerRef, isMusicActive);
    jboolean isScoOn = env->CallBooleanMethod(g_audioManagerRef, isBluetoothScoOn);

    LOGI("Native Scan Sweep -> Mode: %d | Music: %s | SCO: %s", currentMode, isMusicStreaming ? "Y" : "N", isScoOn ? "Y" : "N");

    switch (currentMode) {
        case MODE_IN_COMMUNICATION:
            LOGW("VoIP/Internet Call Intercepted.");
            notifyKotlinUI(env, "SHOW_DIALOG", "VoIP Call Detected", "Active Internet Voice/Video call detected.");
            break;
        case MODE_IN_CALL:
            LOGI("Carrier/Cellular Call Intercepted.");
            notifyKotlinUI(env, "SHOW_DIALOG", "Carrier Call Detected", "Standard Network Provider Cellular call detected.");
            break;
        case MODE_NORMAL:
            if (!isMusicStreaming && isScoOn) {
                LOGW("Audio Peripheral Channel Match Found.");
                notifyKotlinUI(env, "SHOW_DIALOG", "Voice Stream Active", "Audio peripheral channel connection active.");
            } else {
                notifyKotlinUI(env, "DISMISS_DIALOG");
            }
            break;
        default:
            break;
    }
    env->DeleteLocalRef(audioManagerClass);
}

// Worker thread runner loop
void nativeBackgroundLoop() {
    JNIEnv* env = getJniEnv();
    while (g_isThreadRunning.load()) {
        evaluateDeviceState(env);
        std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    }
    g_vm->DetachCurrentThread();
}

// Native functions registered explicitly via RegisterNatives
void checkBridge(JNIEnv* env, jobject thiz, jobject context) {
    if (g_applicationInstanceRef == nullptr) {
        g_applicationInstanceRef = env->NewGlobalRef(thiz);
    }

    // Resolve and hold Global reference to AudioManager
    jclass contextClass = env->FindClass("android/content/Context");
    jfieldID audioServiceField = env->GetStaticFieldID(contextClass, "AUDIO_SERVICE", "Ljava/lang/String;");
    jstring audioServiceName = (jstring)env->GetStaticObjectField(contextClass, audioServiceField);
    jmethodID getSystemService = env->GetMethodID(contextClass, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");

    jobject audioManagerLocal = env->CallObjectMethod(context, getSystemService, audioServiceName);
    g_audioManagerRef = env->NewGlobalRef(audioManagerLocal);

    // Spin up scanning thread loop
    if (!g_isThreadRunning.load()) {
        g_isThreadRunning.store(true);
        g_monitoringThread = std::thread(nativeBackgroundLoop);
    }
}

void triggerSingleScan(JNIEnv* env, jobject thiz) {
    evaluateDeviceState(env);
}

void stopNativeScanner(JNIEnv* env, jobject thiz) {
    g_isThreadRunning.store(false);
    if (g_monitoringThread.joinable()) {
        g_monitoringThread.join();
    }
    if (g_audioManagerRef != nullptr) {
        env->DeleteGlobalRef(g_audioManagerRef);
        g_audioManagerRef = nullptr;
    }
    if (g_applicationInstanceRef != nullptr) {
        env->DeleteGlobalRef(g_applicationInstanceRef);
        g_applicationInstanceRef = nullptr;
    }
}

// Map Native Implementations to your Java/Kotlin signatures
static JNINativeMethod methods[] = {
        {"checkBridge", "(Landroid/content/Context;)V", (void*)checkBridge},
        {"triggerSingleScan", "()V", (void*)triggerSingleScan},
        {"stopNativeScanner", "()V", (void*)stopNativeScanner}
};

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    g_vm = vm;
    JNIEnv* env = nullptr;

    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        return JNI_ERR;
    }

    // Must match the package structure and lowercase class name exactly
    jclass clazz = env->FindClass("com/example/activecalldetection/application");
    if (clazz == nullptr) {
        return JNI_ERR;
    }

    if (env->RegisterNatives(clazz, methods, sizeof(methods) / sizeof(methods[0])) != JNI_OK) {
        return JNI_ERR;
    }

    return JNI_VERSION_1_6;
}