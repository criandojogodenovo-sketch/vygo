// VYGO Engine — VPlatform/Source/PlatformAndroid.cpp
#include "VPlatform/PlatformAndroid.hpp"

namespace vygo::vp
{

namespace
{
AndroidLifecycle g_lifecycle{};
}

void AndroidBridge::SetLifecycle(const AndroidLifecycle& l) { g_lifecycle = l; }
const AndroidLifecycle& AndroidBridge::Get() { return g_lifecycle; }

bool AndroidBridge::OnAndroidBuild()
{
#if defined(__ANDROID__)
    return true;
#else
    return false;
#endif
}

// desktop: stubs vazios (as versões reais em runtime/android/vygo_android_jni.cpp
// só existem em builds Android; para evitar múltiplos definições, os símbolos
// do JNI ficam no executável do editor)
#if !defined(__ANDROID__)
std::string AndroidFilesDir() { return {}; }
std::string AndroidSavedTree() { return {}; }
bool AndroidSafWrite(const std::string&, const std::string&) { return false; }
std::string AndroidSafRead(const std::string&) { return {}; }
void AndroidPickProjectsFolder() {}
void AndroidPickModelFile() {}                      // M7 FIX H (desktop)
std::string AndroidPendModelImport(const std::string&) { return {}; }
std::string AndroidTakePendingModelImport() { return {}; }
void AndroidLog(const char*) {}
#endif

} // namespace vygo::vp
