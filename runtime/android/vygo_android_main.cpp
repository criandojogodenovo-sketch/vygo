// VYGO Engine — runtime/android/vygo_android_main.cpp
// Reservado para extensões de ciclo de vida nativo (5B). O entry
// SDL_main vive em vygo-editor.cpp (partilhado com o desktop); a
// bridge JNI em vygo_android_jni.cpp.

#include "VPlatform/PlatformAndroid.hpp"

namespace vygo::vp
{

// pinch/pan: chamado do loop do editor com o InputState corrente.
// Devolve: 0=nenhuma ação; 1=zoom aplicado; 2=pan aplicado.
int AndroidConsumeGestures(vp::InputState& in, float& orbitDX,
                            float& orbitDY, float& panDX, float& panDY,
                            float& zoomDelta)
{
    // 2 dedos: pinch → zoom; movimento médio → pan
    // 5B.7: y0 usava touchY[1] (bug de index trocado) — pinch/pan
    // calculavam distâncias erradas desde 5B.
    if (in.touchCount >= 2)
    {
        const float x0 = in.touchX[0], y0 = in.touchY[0];
        const float x1 = in.touchX[1], y1 = in.touchY[1];
        const float dx = x1 - x0;
        const float dy = y1 - y0;
        const float dist = (dx * dx + dy * dy) > 0.0f
            ? __builtin_sqrtf(dx * dx + dy * dy) : 0.0f;
        static float lastDist = 0.0f;
        static float lastCx = 0.0f, lastCy = 0.0f;
        const float cx = (x0 + x1) * 0.5f;
        const float cy = (y0 + y1) * 0.5f;
        int acted = 0;
        if (lastDist > 0.0f && dist > 0.0f)
        {
            zoomDelta = (dist - lastDist) * 0.01f; // pinch → zoom
            acted = 1;
        }
        if (lastCx != 0.0f || lastCy != 0.0f)
        {
            panDX = cx - lastCx;
            panDY = cy - lastCy;
            if (acted == 0) acted = 2;
        }
        lastDist = dist; lastCx = cx; lastCy = cy;
        return acted;
    }
    // 1 dedo arrastando (sem modifier): orbit
    else if (in.touchCount == 1)
    {
        orbitDX = in.mouseDX;
        orbitDY = in.mouseDY;
        return 0;
    }
    return 0;
}

} // namespace vygo::vp
