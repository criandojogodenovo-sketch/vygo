// VYGO Engine — VObjects/Source/CameraController.cpp

#include "VObjects/CameraController.hpp"

#include <cmath>

namespace vygo::vo
{

void CameraController::Update(const CameraInput& in, f32 dt)
{
    // ---- M6: um arrasto PRIMÁRIO (1 dedo / botão esquerdo) chega sempre
    // pelo canal orbitDX/DY; o seu significado depende da ferramenta de
    // navegação ativa (CamNav). Os modificadores clássicos do desktop
    // NUNCA mudam de significado: panDX/DY (botão direito/meio, shift,
    // 2 dedos) = pan; zoomDelta (roda/pinch) = zoom.
    const bool primary = (in.orbitDX != 0.0f || in.orbitDY != 0.0f);

    // B4: sensibilidade global (definições do editor, 0.1..4)
    const f32 sens = m_sensitivity;

    if (primary && in.mode == CamNav::Orbit)
    {
        m_yaw   -= in.orbitDX * m_orbitSpeed * sens;
        m_pitch += in.orbitDY * m_orbitSpeed * sens;
        m_pitch = ClampPitch(m_pitch);
    }

    // ---- pan: explícito (panDX/DY) ou primário em modo Pan
    const bool pan = (in.panDX != 0.0f || in.panDY != 0.0f) ||
                     (primary && in.mode == CamNav::Pan);
    if (pan)
    {
        // canal explícito tem prioridade; senão o primário faz de pan
        const f32 dx = (in.panDX != 0.0f || in.panDY != 0.0f)
                            ? in.panDX : in.orbitDX;
        const f32 dy = (in.panDX != 0.0f || in.panDY != 0.0f)
                            ? in.panDY : in.orbitDY;
        const vc::math::Vec3 fwd = (m_target - EyePosition()).Normalized();
        const vc::math::Vec3 right = vc::math::Vec3::Cross(fwd, vc::math::Vec3::Up()).Normalized();
        const vc::math::Vec3 up = vc::math::Vec3::Cross(right, fwd).Normalized();
        const f32 scale = m_distance * m_panSpeed * sens;
        m_target = m_target + right * (-dx * scale) + up * (dy * scale);
    }

    // ---- zoom: roda/pinch (zoomDelta) + arrasto vertical na ferramenta Zoom
    // (subir o dedo = aproximar; 0.025/px ≈ 40% de dolly por 100 px)
    f32 zoom = in.zoomDelta;
    if (primary && in.mode == CamNav::Zoom)
        zoom += -in.orbitDY * 0.025f;
    if (zoom != 0.0f)
    {
        m_distance = ClampDistance(m_distance *
            (1.0f - zoom * m_zoomSpeed * sens * 100.0f));
    }

    // ---- movimento livre (WASD + QE) — move alvo no plano da câmara
    vc::math::Vec3 move;
    if (in.freeForward || in.freeBack || in.freeLeft || in.freeRight || in.freeUp || in.freeDown)
    {
        const vc::math::Vec3 fwd = (m_target - EyePosition()).Normalized();
        const vc::math::Vec3 right = vc::math::Vec3::Cross(fwd, vc::math::Vec3::Up()).Normalized();
        if (in.freeForward) move += fwd;
        if (in.freeBack)    move -= fwd;
        if (in.freeRight)   move += right;
        if (in.freeLeft)    move -= right;
        if (in.freeUp)      move += vc::math::Vec3::Up();
        if (in.freeDown)    move -= vc::math::Vec3::Up();
        if (move.LengthSq() > 0.0f) move = move.Normalized();
        m_target = m_target + move * (m_freeSpeed * dt);
    }
}

vc::math::Vec3 CameraController::EyePosition() const
{
    // esféricas em torno do alvo: yaw (em torno de Y), pitch (elevação)
    const f32 cp = std::cos(m_pitch);
    const vc::math::Vec3 dir{
        std::sin(m_yaw) * cp,
        std::sin(m_pitch),
        std::cos(m_yaw) * cp
    };
    return m_target + dir * m_distance;
}

vc::math::Mat4 CameraController::ViewMatrix() const
{
    return vc::math::Mat4::LookAt(EyePosition(), m_target, vc::math::Vec3::Up());
}

vc::math::Mat4 CameraController::ProjectionMatrix(f32 aspect) const
{
    // B9: near dinâmico — com far=10000, um near fixo de 0.1 gasta ~30
    // bits de depth nos primeiros metros => z-fighting ao longe. ~1% da
    // distância (clamp 0.05..2) mantém precisão perto E longe.
    f32 nearZ = m_near;
    if (m_nearAuto)
        nearZ = std::min(2.0f, std::max(0.05f, m_distance * 0.01f));
    return vc::math::Mat4::Perspective(vc::math::Radians(m_fovDeg), aspect,
                                       nearZ, m_far);
}

} // namespace vygo::vo
