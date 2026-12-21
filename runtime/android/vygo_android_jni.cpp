// VYGO Engine — runtime/android/vygo_android_jni.cpp
// Bridge JNI (5B): pasta de ficheiros da app, árvore SAF escolhida,
// ciclo de vida nativo. Chamado por vygo_android_main/SDL_main.

#include "VPlatform/PlatformAndroid.hpp"

#include <SDL3/SDL.h>
#include <jni.h>
#include <string>

namespace vygo::vp
{

namespace
{
std::string g_filesDir;
std::string g_savedTree;   // URI SAF persistido (Java prefs -> nativo)
}

/// getExternalFilesDir(null) da activity — gravável sem permissões.
std::string AndroidFilesDir()
{
    if (!g_filesDir.empty()) return g_filesDir;
    SDL_Init(SDL_INIT_VIDEO); // garante JNIEnv/Activity
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (env == nullptr || activity == nullptr) return "/sdcard/VYGO";
    jclass cls = env->GetObjectClass(activity);
    jmethodID mid = env->GetMethodID(
        cls, "getExternalFilesDir", "(Ljava/lang/String;)Ljava/io/File;");
    if (mid == nullptr) return "/sdcard/VYGO";
    jobject f = env->CallObjectMethod(activity, mid, nullptr);
    if (f == nullptr) return "/sdcard/VYGO";
    jmethodID getPath = env->GetMethodID(
        env->GetObjectClass(f), "getPath", "()Ljava/lang/String;");
    auto* path = (jstring)env->CallObjectMethod(f, getPath);
    const char* utf = env->GetStringUTFChars(path, nullptr);
    g_filesDir = utf;
    env->ReleaseStringUTFChars(path, utf);
    env->DeleteLocalRef(path);
    env->DeleteLocalRef(f);
    return g_filesDir;
}

/// Árvore SAF escolhida pelo utilizador (string URI), "" se nenhuma.
std::string AndroidSavedTree()
{
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (env == nullptr || activity == nullptr) return "";
    jclass cls = env->GetObjectClass(activity);
    // MainActivity.getSavedProjectsTree() (ver MainActivity.java)
    jclass main = env->FindClass("com/vygo/engine/MainActivity");
    if (main == nullptr) return "";
    jmethodID mid = env->GetMethodID(main, "getSavedProjectsTree",
                                     "()Ljava/lang/String;");
    if (mid == nullptr) return "";
    auto* s = (jstring)env->CallObjectMethod(activity, mid);
    if (s == nullptr) return "";
    const char* utf = env->GetStringUTFChars(s, nullptr);
    g_savedTree = utf;
    env->ReleaseStringUTFChars(s, utf);
    env->DeleteLocalRef(s);
    return g_savedTree;
}

} // namespace vygo::vp
