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
#endif

} // namespace vygo::vp
