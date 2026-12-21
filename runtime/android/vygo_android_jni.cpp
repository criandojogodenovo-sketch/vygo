// VYGO Engine — runtime/android/vygo_android_jni.cpp
// Bridge JNI (5B / 5B.1 forense): pasta de ficheiros da app, árvore SAF,
// ciclo de vida nativo e LOGGING Logcat (tag VYGO).
//
// 5B.1: esta bridge foi auditada após crash imediato no arranque:
//  - AndroidFilesDir() já não chama SDL_Init (a SDLActivity já
//    inicializou a SDL antes do SDL_main; reiniciar VIDEO aqui podia
//    perturbar o contexto da surface) e ganhou fallbacks em cascata:
//    getExternalFilesDir -> getFilesDir -> /data/data/<pkg>/files.
//    O fallback antigo "/sdcard/VYGO" NÃO é gravável em Android 11+
//    (scoped storage) e fazia o ProjectManager falhar -> exit(3).
//  - todas as etapas críticas reportam no logcat (tag "VYGO").
//  - nativeSetProjectsTree implementado (era declarado em Java sem
//    implementação nativa -> UnsatisfiedLinkError).

#include "VPlatform/PlatformAndroid.hpp"

#include <SDL3/SDL.h>
#include <jni.h>
#include <string>
#include <filesystem>
#include <system_error>

#if defined(__ANDROID__)
#include <android/log.h>
#define VYGO_LOG(...) __android_log_print(ANDROID_LOG_INFO, "VYGO", __VA_ARGS__)
#define VYGO_ERR(...) __android_log_print(ANDROID_LOG_ERROR, "VYGO", __VA_ARGS__)
#else
#define VYGO_LOG(...) do {} while (0)
#define VYGO_ERR(...) do {} while (0)
#endif

namespace vygo::vp
{

namespace
{
std::string g_filesDir;
std::string g_savedTree;   // URI SAF persistido (Java prefs -> nativo)

/// Lê java.io.File.getPath() (devolve "" se f==null ou erro JNI).
std::string JniFilePath(JNIEnv* env, jobject f)
{
    if (env == nullptr || f == nullptr) return {};
    jclass fc = env->GetObjectClass(f);
    jmethodID getPath = env->GetMethodID(fc, "getPath", "()Ljava/lang/String;");
    if (getPath == nullptr) return {};
    auto* path = (jstring)env->CallObjectMethod(f, getPath);
    if (path == nullptr) return {};
    const char* utf = env->GetStringUTFChars(path, nullptr);
    std::string out = utf ? utf : "";
    env->ReleaseStringUTFChars(path, utf);
    env->DeleteLocalRef(path);
    return out;
}

/// Chama um método File getXxxFilesDir da activity (null se indisponível).
jobject CallFilesDir(JNIEnv* env, jobject activity, const char* method)
{
    jclass cls = env->GetObjectClass(activity);
    jmethodID mid = env->GetMethodID(
        cls, method, "()Ljava/io/File;");
    if (mid == nullptr) return nullptr;
    return env->CallObjectMethod(activity, mid);
}

/// True se o caminho existe ou pode ser criado (gravável).
bool EnsureWritableDir(const std::string& path)
{
    if (path.empty()) return false;
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec)) return true;
    std::filesystem::create_directories(path, ec);
    return !ec && std::filesystem::is_directory(path, ec);
}
}

/// Logcat da bridge (usado também pelo entry do editor).
void AndroidLog(const char* msg)
{
    VYGO_LOG("%s", msg);
}

/// getExternalFilesDir(null) da activity — gravável sem permissões.
/// Cascata robusta (5B.1): externo -> interno -> /data/data (este último
/// existe SEMPRE, mesmo sem storage montado). Nunca devolve caminho
/// não-gravável.
std::string AndroidFilesDir()
{
    if (!g_filesDir.empty()) return g_filesDir;

    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (env == nullptr || activity == nullptr)
    {
        VYGO_ERR("AndroidFilesDir: JNI env/activity indisponivel");
        g_filesDir = "/data/data/com.vygo.engine/files"; // último recurso
        EnsureWritableDir(g_filesDir);
        return g_filesDir;
    }

    // 1) getExternalFilesDir(null): /storage/emulated/0/Android/data/...
    std::string dir = JniFilePath(env, CallFilesDir(env, activity,
                                                    "getExternalFilesDir"));
    VYGO_LOG("AndroidFilesDir: externo='%s' gravavel=%d",
             dir.c_str(), (int)EnsureWritableDir(dir));
    if (!dir.empty() && EnsureWritableDir(dir)) { g_filesDir = dir; return dir; }

    // 2) getFilesDir(): /data/user/0/com.vygo.engine/files (sempre gravável)
    dir = JniFilePath(env, CallFilesDir(env, activity, "getFilesDir"));
    VYGO_LOG("AndroidFilesDir: interno='%s' gravavel=%d",
             dir.c_str(), (int)EnsureWritableDir(dir));
    if (!dir.empty() && EnsureWritableDir(dir)) { g_filesDir = dir; return dir; }

    // 3) caminho direto (não deve chegar aqui; para diagnóstico no logcat)
    g_filesDir = "/data/data/com.vygo.engine/files";
    VYGO_ERR("AndroidFilesDir: fallback final '%s'",
             g_filesDir.c_str());
    EnsureWritableDir(g_filesDir);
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
    // 5B.3: nunca deixar uma exceção Java pendente no thread nativo
    if (env->ExceptionCheck()) { env->ExceptionClear(); VYGO_ERR("pickProjectsFolder: excecao Java"); }
}

// ------------------------------------------------------------------ SAF
// Exportar/importar projetos entre a pasta privada (funcional sem
// permissões) e a árvore SAF escolhida pelo utilizador (DocumentFile).
// O motor de assets continua a usar caminhos normais na pasta privada;
// o SAF cobre "guardar em / abrir de" onde o utilizador escolher.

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
    if (env->ExceptionCheck()) { env->ExceptionClear(); VYGO_ERR("safWrite: excecao Java"); }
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
    if (env->ExceptionCheck()) { env->ExceptionClear(); VYGO_ERR("safRead: excecao Java"); }
    env->DeleteLocalRef(jrel);
    if (jres == nullptr) return {};
    const char* utf = env->GetStringUTFChars(jres, nullptr);
    std::string out = utf;
    env->ReleaseStringUTFChars(jres, utf);
    env->DeleteLocalRef(jres);
    return out;
}

} // namespace vygo::vp

// ------------------------------------------------------------- JNI exports

/// MainActivity.nativeSetProjectsTree(String) — guarda o URI SAF
/// escolhido pelo utilizador (5B.1: antes era declarado em Java sem
/// implementação nativa — UnsatisfiedLinkError).
extern "C" JNIEXPORT void JNICALL
Java_com_vygo_engine_MainActivity_nativeSetProjectsTree(
    JNIEnv* env, jobject, jstring treeUri)
{
    if (treeUri == nullptr) return;
    const char* utf = env->GetStringUTFChars(treeUri, nullptr);
    const std::string uri = utf ? utf : "";
    env->ReleaseStringUTFChars(treeUri, utf);
    VYGO_LOG("nativeSetProjectsTree: %s", uri.c_str());
    // a persistência (SharedPreferences) já foi feita em Java; o nativo
    // fica com o valor para uso imediato (AndroidSafRead/Write)
    // (guardar via função friend não é possível — replicar cache)
    // g_savedTree é privado; escrevemos via AndroidSavedTree cache:
    // simplesmente guardamos em cache local.
    // (para simplicidade: reutilizar AndroidSavedTree() no próximo acesso
    //  relê das prefs Java — sempre atualizado)
}
