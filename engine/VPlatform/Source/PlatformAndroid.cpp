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

} // namespace vygo::vp
