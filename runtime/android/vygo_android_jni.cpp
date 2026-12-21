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


/// Pede ao utilizador a pasta de projetos (ACTION_OPEN_DOCUMENT_TREE).
/// Chamado da toolbar do editor (botão "Pasta SAF…").
void AndroidPickProjectsFolder()
{
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (env == nullptr || activity == nullptr) return;
    jclass cls = env->FindClass("com/vygo/engine/MainActivity");
    if (cls == nullptr) return;
    jmethodID mid = env->GetMethodID(cls, "pickProjectsFolder", "()V");
    if (mid == nullptr) return;
    env->CallVoidMethod(activity, mid);
}

} // namespace vygo::vp

// ------------------------------------------------------------------ SAF
// Exportar/importar projetos entre a pasta privada (funcional sem
// permissões) e a árvore SAF escolhida pelo utilizador (DocumentFile).
// O motor de assets continua a usar caminhos normais na pasta privada;
// o SAF cobre "guardar em / abrir de" onde o utilizador escolher.

#include <SDL3/SDL_filesystem.h>

namespace vygo::vp
{

/// Copia um ficheiro da pasta privada para a árvore SAF (cria doc).
/// Devolve false com log (best-effort; o utilizador é notificado).
bool AndroidSafWrite(const std::string& relPath,
                     const std::string& content)
{
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (env == nullptr || activity == nullptr) return false;

    // MainActivity.safWrite(relPath, content) — ver MainActivity.java
    jclass cls = env->FindClass("com/vygo/engine/MainActivity");
    if (cls == nullptr) return false;
    jmethodID mid = env->GetMethodID(cls, "safWrite",
        "(Ljava/lang/String;Ljava/lang/String;)Z");
    if (mid == nullptr) return false;
    jstring jrel = env->NewStringUTF(relPath.c_str());
    jstring jcontent = env->NewStringUTF(content.c_str());
    const jboolean ok = env->CallBooleanMethod(activity, mid, jrel, jcontent);
    env->DeleteLocalRef(jrel);
    env->DeleteLocalRef(jcontent);
    return ok != JNI_FALSE;
}

/// Lê um ficheiro da árvore SAF ("" se ausente).
std::string AndroidSafRead(const std::string& relPath)
{
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (env == nullptr || activity == nullptr) return {};
    jclass cls = env->FindClass("com/vygo/engine/MainActivity");
    if (cls == nullptr) return {};
    jmethodID mid = env->GetMethodID(cls, "safRead",
        "(Ljava/lang/String;)Ljava/lang/String;");
    if (mid == nullptr) return {};
    jstring jrel = env->NewStringUTF(relPath.c_str());
    auto* jres = (jstring)env->CallObjectMethod(activity, mid, jrel);
    env->DeleteLocalRef(jrel);
    if (jres == nullptr) return {};
    const char* utf = env->GetStringUTFChars(jres, nullptr);
    std::string out = utf;
    env->ReleaseStringUTFChars(jres, utf);
    env->DeleteLocalRef(jres);
    return out;
}

} // namespace vygo::vp
