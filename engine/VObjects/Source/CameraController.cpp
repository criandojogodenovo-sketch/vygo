// VYGO Engine — VObjects/Source/CameraController.cpp

#include "VObjects/CameraController.hpp"

#include <cmath>

namespace vygo::vo
{

void CameraController::Update(const CameraInput& in, f32 dt)
{
    // ---- órbita (botão esquerdo arrastado)
    if (in.orbitDX != 0.0f || in.orbitDY != 0.0f)
    {
        m_yaw   -= in.orbitDX * m_orbitSpeed;
        m_pitch += in.orbitDY * m_orbitSpeed;
        m_pitch = ClampPitch(m_pitch);
    }

    // ---- pan (move o alvo no plano da câmara)
    if (in.panDX != 0.0f || in.panDY != 0.0f)
    {
        const vc::math::Vec3 fwd = (m_target - EyePosition()).Normalized();
        const vc::math::Vec3 right = vc::math::Vec3::Cross(fwd, vc::math::Vec3::Up()).Normalized();
        const vc::math::Vec3 up = vc::math::Vec3::Cross(right, fwd).Normalized();
        const f32 scale = m_distance * m_panSpeed;
        m_target = m_target + right * (-in.panDX * scale) + up * (in.panDY * scale);
    }

    // ---- zoom (roda / pinch)
    if (in.zoomDelta != 0.0f)
    {
        m_distance = ClampDistance(m_distance * (1.0f - in.zoomDelta * m_zoomSpeed * 100.0f));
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
    return vc::math::Mat4::Perspective(vc::math::Radians(m_fovDeg), aspect, m_near, m_far);
}

} // namespace vygo::vo
