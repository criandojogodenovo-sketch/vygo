// VYGO Engine — runtime/android/vygo_android_jni.cpp
// Bridge JNI (5B / 5B.1 forense / 5B.5 correção definitiva do crash JNI).
//
// Histórico:
//  5B.1: AndroidFilesDir() deixou de chamar SDL_Init e ganhou fallbacks em
//        cascata (externo -> interno -> /data/data/<pkg>/files); o fallback
//        antigo "/sdcard/VYGO" não é gravável em Android 11+ (scoped storage).
//  5B.5: tombstone real (realme RMX3624, Android 13):
//          java.lang.NoSuchMethodError: no non-static method
//          "Lcom/vygo/engine/MainActivity;.getExternalFilesDir()Ljava/io/File;"
//          backtrace: AndroidFilesDir() <- SDL_main <- nativeRunMain (SIGABRT).
//        Causa: GetMethodID procurava getExternalFilesDir com assinatura
//        "()Ljava/io/File;" (sem argumento). A API real de Context é
//          getExternalFilesDir(String type) -> (Ljava/lang/String;)Ljava/io/File;
//        GetMethodID deixa exceção pendente; qualquer chamada JNI seguinte
//        dispara "JNI DETECTED ERROR IN APPLICATION" -> SIGABRT.
//        Correção: assinatura correta com argumento NULL; getFilesDir() mantém a
//        assinatura ()Ljava/io/File;; ExceptionCheck/ExceptionClear depois de
//        cada operação suscetível; refs locais removidos; classe MainActivity
//        em global ref cacheada; métodos resolvidos uma vez.

#include "VPlatform/PlatformAndroid.hpp"

#include <SDL3/SDL.h>
#include <jni.h>
#include <string>
#include <filesystem>
#include <mutex>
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

// Cache de MainActivity (global ref) e dos MethodIDs (estáveis enquanto a
// classe não é descarregada). Evita FindClass repetido no thread SDL, onde o
// classloader da app pode não resolver a classe.
jclass g_mainClass = nullptr;
jmethodID g_mSavedTree = nullptr;
jmethodID g_mPickFolder = nullptr;
jmethodID g_mSafWrite = nullptr;
jmethodID g_mSafRead = nullptr;
jmethodID g_mPickModel = nullptr; // M7 FIX H

/// Limpa uma exceção Java pendente — nunca se continua JNI com exceção ativa.
void ClearPending(JNIEnv* env, const char* where)
{
    if (env != nullptr && env->ExceptionCheck())
    {
        env->ExceptionClear();
        VYGO_ERR("JNI: excecao Java pendente limpa em %s", where);
    }
}

/// Env + Context atuais (SDL_GetAndroidActivity devolve um local ref a
/// SDLActivity.getContext(); o chamador deve DeleteLocalRef quando usar).
jobject CurrentContext(JNIEnv*& env)
{
    env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    if (env == nullptr) return nullptr;
    return (jobject)SDL_GetAndroidActivity();
}

/// jclass global de MainActivity; primeiro via objeto real (GetObjectClass),
/// depois FindClass como último recurso.
jclass MainClass(JNIEnv* env, jobject ctx)
{
    if (g_mainClass != nullptr) return g_mainClass;
    if (ctx != nullptr)
    {
        jclass local = env->GetObjectClass(ctx);
        if (local != nullptr)
        {
            g_mainClass = (jclass)env->NewGlobalRef(local);
            env->DeleteLocalRef(local);
        }
    }
    if (g_mainClass == nullptr)
    {
        jclass local = env->FindClass("com/vygo/engine/MainActivity");
        if (local != nullptr)
        {
            g_mainClass = (jclass)env->NewGlobalRef(local);
            env->DeleteLocalRef(local);
        }
    }
    if (g_mainClass == nullptr)
        VYGO_ERR("MainClass: MainActivity indisponivel via JNI");
    return g_mainClass;
}

/// Resolve um instance method; cacheia em *out se fornecido. Limpa exceção.
jmethodID ResolveMethod(JNIEnv* env, jclass cls,
                         const char* name, const char* signature,
                         jmethodID* out)
{
    if (out != nullptr && *out != nullptr) return *out;
    if (env == nullptr || cls == nullptr) return nullptr;
    jmethodID m = env->GetMethodID(cls, name, signature);
    if (m == nullptr)
    {
        ClearPending(env, name);
        return nullptr;
    }
    if (out != nullptr) *out = m;
    return m;
}

/// Lê java.io.File.getPath() (devolve "" se f==null ou erro JNI).
std::string JniFilePath(JNIEnv* env, jobject f)
{
    if (env == nullptr || f == nullptr) return {};
    jclass fc = env->GetObjectClass(f);
    if (fc == nullptr) { ClearPending(env, "File class"); return {}; }

    jmethodID getPath = env->GetMethodID(fc, "getPath", "()Ljava/lang/String;");
    if (getPath == nullptr)
    {
        ClearPending(env, "File.getPath");
        env->DeleteLocalRef(fc);
        return {};
    }

    auto* path = (jstring)env->CallObjectMethod(f, getPath);
    if (env->ExceptionCheck())
    {
        ClearPending(env, "File.getPath call");
        path = nullptr;
    }

    std::string out;
    if (path != nullptr)
    {
        const char* utf = env->GetStringUTFChars(path, nullptr);
        out = utf != nullptr ? utf : "";
        if (utf != nullptr) env->ReleaseStringUTFChars(path, utf);
        env->DeleteLocalRef(path);
    }
    env->DeleteLocalRef(fc);
    return out;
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

/// Chama um instance method que devolve File e devolve getPath() ("" se erro).
std::string CallFileMethod(JNIEnv* env, jobject ctx,
                           const char* name, const char* signature,
                           jvalue extra, bool hasExtra)
{
    if (env == nullptr || ctx == nullptr) return {};
    jclass cls = env->GetObjectClass(ctx);
    if (cls == nullptr) { ClearPending(env, "context class"); return {}; }

    jmethodID mid = env->GetMethodID(cls, name, signature);
    if (mid == nullptr)
    {
        ClearPending(env, name);
        env->DeleteLocalRef(cls);
        return {};
    }

    jobject f = hasExtra
        ? env->CallObjectMethod(ctx, mid, extra.l)
        : env->CallObjectMethod(ctx, mid);
    if (env->ExceptionCheck())
    {
        ClearPending(env, name);
        f = nullptr;
    }

    std::string path;
    if (f != nullptr)
    {
        path = JniFilePath(env, f);
        env->DeleteLocalRef(f);
    }
    env->DeleteLocalRef(cls);
    return path;
}
} // namespace

/// Logcat da bridge (usado também pelo entry do editor).
void AndroidLog(const char* msg)
{
    VYGO_LOG("%s", msg);
}

/// Resolução robusta da pasta privada gravável (5B.5):
///  1) Context.getExternalFilesDir(null)
///     assinatura real (Ljava/lang/String;)Ljava/io/File; — o argumento
///     String pode ser NULL (raiz do external-files da app, sem permissões).
///  2) Context.getFilesDir() — assinatura ()Ljava/io/File; (internal private).
///  3) /data/data/com.vygo.engine/files (último recurso; sempre existe).
std::string AndroidFilesDir()
{
    if (!g_filesDir.empty()) return g_filesDir;

    JNIEnv* env = nullptr;
    jobject ctx = CurrentContext(env);
    if (env == nullptr || ctx == nullptr)
    {
        VYGO_ERR("AndroidFilesDir: JNI env/context indisponivel");
        g_filesDir = "/data/data/com.vygo.engine/files"; // último recurso
        EnsureWritableDir(g_filesDir);
        return g_filesDir;
    }

    // 1) getExternalFilesDir(null)
    jvalue arg;
    arg.l = nullptr; // String type == null -> raiz externa privada
    std::string dir = CallFileMethod(env, ctx, "getExternalFilesDir",
                                     "(Ljava/lang/String;)Ljava/io/File;",
                                     arg, true);
    VYGO_LOG("AndroidFilesDir: externo='%s' gravavel=%d",
             dir.c_str(), (int)EnsureWritableDir(dir));
    if (!dir.empty() && EnsureWritableDir(dir))
    {
        g_filesDir = dir;
        env->DeleteLocalRef(ctx);
        return dir;
    }

    // 2) getFilesDir() ()Ljava/io/File;
    dir = CallFileMethod(env, ctx, "getFilesDir", "()Ljava/io/File;",
                         arg, false);
    VYGO_LOG("AndroidFilesDir: interno='%s' gravavel=%d",
             dir.c_str(), (int)EnsureWritableDir(dir));
    if (!dir.empty() && EnsureWritableDir(dir))
    {
        g_filesDir = dir;
        env->DeleteLocalRef(ctx);
        return dir;
    }

    // 3) caminho direto (não deve chegar aqui; diagnóstico no logcat)
    g_filesDir = "/data/data/com.vygo.engine/files";
    VYGO_ERR("AndroidFilesDir: fallback final '%s'", g_filesDir.c_str());
    EnsureWritableDir(g_filesDir);
    env->DeleteLocalRef(ctx);
    return g_filesDir;
}

/// Última árvore SAF escolhida pelo utilizador (URI String; "" se nenhuma).
std::string AndroidSavedTree()
{
    JNIEnv* env = nullptr;
    jobject ctx = CurrentContext(env);
    if (env == nullptr || ctx == nullptr) return "";

    jclass cls = MainClass(env, ctx);
    jmethodID mid = ResolveMethod(env, cls, "getSavedProjectsTree",
                                  "()Ljava/lang/String;", &g_mSavedTree);
    std::string out;
    if (mid != nullptr)
    {
        auto* s = (jstring)env->CallObjectMethod(ctx, mid);
        if (env->ExceptionCheck())
        {
            ClearPending(env, "getSavedProjectsTree");
            s = nullptr;
        }
        if (s != nullptr)
        {
            const char* utf = env->GetStringUTFChars(s, nullptr);
            out = utf != nullptr ? utf : "";
            if (utf != nullptr) env->ReleaseStringUTFChars(s, utf);
            env->DeleteLocalRef(s);
        }
    }
    env->DeleteLocalRef(ctx);
    g_savedTree = out;
    return out;
}

/// Pede ao utilizador a pasta de projetos (ACTION_OPEN_DOCUMENT_TREE).
/// A própria MainActivity.pickProjectsFolder() corre na UI thread; este lado
/// nativo apenas invoca o método e limpa qualquer exceção pendente.
void AndroidPickProjectsFolder()
{
    JNIEnv* env = nullptr;
    jobject ctx = CurrentContext(env);
    if (env == nullptr || ctx == nullptr) return;

    jclass cls = MainClass(env, ctx);
    jmethodID mid = ResolveMethod(env, cls, "pickProjectsFolder",
                                  "()V", &g_mPickFolder);
    if (mid != nullptr)
    {
        env->CallVoidMethod(ctx, mid);
        ClearPending(env, "pickProjectsFolder");
    }
    env->DeleteLocalRef(ctx);
}

// ------------------------------------------------------------------ SAF
// Exportar/importar projetos entre a pasta privada (funcional sem
// permissões) e a árvore SAF escolhida pelo utilizador (DocumentFile).

/// Copia um ficheiro relativo da pasta privada para a árvore SAF.
bool AndroidSafWrite(const std::string& relPath, const std::string& content)
{
    JNIEnv* env = nullptr;
    jobject ctx = CurrentContext(env);
    if (env == nullptr || ctx == nullptr) return false;

    bool ok = false;
    jclass cls = MainClass(env, ctx);
    jmethodID mid = ResolveMethod(env, cls, "safWrite",
                                  "(Ljava/lang/String;Ljava/lang/String;)Z",
                                  &g_mSafWrite);
    if (mid != nullptr)
    {
        jstring jrel = env->NewStringUTF(relPath.c_str());
        jstring jcontent = env->NewStringUTF(content.c_str());
        if (jrel != nullptr && jcontent != nullptr)
        {
            const jboolean jb = env->CallBooleanMethod(ctx, mid, jrel, jcontent);
            ClearPending(env, "safWrite");
            ok = (jb == JNI_TRUE);
        }
        else
        {
            ClearPending(env, "NewStringUTF safWrite");
        }
        if (jrel != nullptr) env->DeleteLocalRef(jrel);
        if (jcontent != nullptr) env->DeleteLocalRef(jcontent);
    }
    env->DeleteLocalRef(ctx);
    return ok;
}

/// Lê um ficheiro relativo da árvore SAF ("" se ausente/erro).
std::string AndroidSafRead(const std::string& relPath)
{
    JNIEnv* env = nullptr;
    jobject ctx = CurrentContext(env);
    if (env == nullptr || ctx == nullptr) return {};

    std::string out;
    jclass cls = MainClass(env, ctx);
    jmethodID mid = ResolveMethod(env, cls, "safRead",
                                  "(Ljava/lang/String;)Ljava/lang/String;",
                                  &g_mSafRead);
    if (mid != nullptr)
    {
        jstring jrel = env->NewStringUTF(relPath.c_str());
        if (jrel != nullptr)
        {
            auto* jres = (jstring)env->CallObjectMethod(ctx, mid, jrel);
            bool pending = env->ExceptionCheck();
            if (pending) ClearPending(env, "safRead");
            env->DeleteLocalRef(jrel);
            if (!pending && jres != nullptr)
            {
                const char* utf = env->GetStringUTFChars(jres, nullptr);
                out = utf != nullptr ? utf : "";
                if (utf != nullptr) env->ReleaseStringUTFChars(jres, utf);
                env->DeleteLocalRef(jres);
            }
            else if (jres != nullptr)
            {
                env->DeleteLocalRef(jres);
            }
        }
        else
        {
            ClearPending(env, "NewStringUTF safRead");
        }
    }
    env->DeleteLocalRef(ctx);
    return out;
}

// --------------------- M7 FIX H: import de modelos via SAF --------------
// Java copia o ficheiro SAF para <filesDir>/MeuProjeto/Assets/Imported e
// chama nativePendingModelImport(relPath) [JNI exports abaixo]; o editor
// consome no próximo frame (AndroidTakePendingModelImport) — nunca se
// faz parse do content:// direto.

namespace
{
std::mutex g_pendingImportMu;
std::string g_pendingImport;
}

std::string AndroidPendModelImport(const std::string& relPath)
{
    std::lock_guard<std::mutex> lk(g_pendingImportMu);
    g_pendingImport = relPath;
    VYGO_LOG("import pendente: %s", relPath.c_str());
    return g_pendingImport;
}

std::string AndroidTakePendingModelImport()
{
    std::lock_guard<std::mutex> lk(g_pendingImportMu);
    std::string out;
    out.swap(g_pendingImport);
    return out;
}

void AndroidPickModelFile()
{
    JNIEnv* env = nullptr;
    jobject ctx = CurrentContext(env);
    if (env == nullptr || ctx == nullptr) return;

    jclass cls = MainClass(env, ctx);
    jmethodID mid = ResolveMethod(env, cls, "pickModelFile",
                                  "()V", &g_mPickModel);
    if (mid != nullptr)
    {
        env->CallVoidMethod(ctx, mid);
        ClearPending(env, "pickModelFile");
    }
    env->DeleteLocalRef(ctx);
}

} // namespace vygo::vp

// ------------------------------------------------------------- JNI exports

/// MainActivity.nativeSetProjectsTree(String) — guarda o URI SAF escolhido
/// (5B.1: antes era declarado em Java sem implementação nativa ->
/// UnsatisfiedLinkError). A persistência em SharedPreferences é feita em Java
/// antes da chamada; o nativo só regista o valor para o próximo acesso.
extern "C" JNIEXPORT void JNICALL
Java_com_vygo_engine_MainActivity_nativeSetProjectsTree(
    JNIEnv* env, jobject /*thiz*/, jstring treeUri)
{
    if (env == nullptr || treeUri == nullptr) return;
    const char* utf = env->GetStringUTFChars(treeUri, nullptr);
    if (utf != nullptr)
    {
        VYGO_LOG("nativeSetProjectsTree: %s", utf);
        env->ReleaseStringUTFChars(treeUri, utf);
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_vygo_engine_MainActivity_nativePendingModelImport(
    JNIEnv* env, jobject /*thiz*/, jstring relPath)
{
    if (env == nullptr || relPath == nullptr) return;
    const char* utf = env->GetStringUTFChars(relPath, nullptr);
    if (utf != nullptr)
    {
        vygo::vp::AndroidPendModelImport(std::string(utf));
        env->ReleaseStringUTFChars(relPath, utf);
    }
}

/// M9/A6: devolve ao Java a raiz que o NATIVO usa (AndroidFilesDir():
/// getExternalFilesDir com fallback getFilesDir) + "/MeuProjeto". A
/// Activity copia o modelo SAF para esta raiz — ANTES copiava sempre
/// para getFilesDir() (raiz interna), mas o nativo prefere a EXTERNA:
/// o import procurava noutro diretório e falhava ("ficheiro nao
/// existe"). Java e nativo passam a usar a MESMA raiz por construção.
extern "C" JNIEXPORT jstring JNICALL
Java_com_vygo_engine_MainActivity_nativeGetFilesRoot(
    JNIEnv* env, jobject /*thiz*/)
{
    const std::string root = vygo::vp::AndroidFilesDir() + "/MeuProjeto";
    return env->NewStringUTF(root.c_str());
}

/// Bloco 8 (captura de crash): pasta PRIVADA da app usada pelo núcleo
/// (CrashCapture) para os relatórios — <AndroidFilesDir()>/Crashes.
/// O Java usa-a para listar/mostrar/copiar/partilhar/apagar e para
/// escrever os crashes de excepções Java no MESMO sítio.
extern "C" JNIEXPORT jstring JNICALL
Java_com_vygo_engine_MainActivity_nativeGetAppFilesRoot(
    JNIEnv* env, jobject /*thiz*/)
{
    return env->NewStringUTF(vygo::vp::AndroidFilesDir().c_str());
}
