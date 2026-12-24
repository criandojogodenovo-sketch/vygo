// VYGO Engine — VObjects/CameraController.hpp
// Controlador de câmara orbital (editor/visualizador):
// - arrastar botão esquerdo: orbitar (yaw/pitch)
// - arrastar botão direito/meio ou shift+esq: pan no plano da câmara
// - roda do rato / pinch (toque): zoom (dolly)
// - WASD/QE: movimento livre (aplicado ao target)
// Preparado para toque (pinch/one-finger orbit) via mesma API de input.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Math.hpp"

namespace vygo::vo
{

/// Modo de navegação ativo (MARCO 6: ferramentas Pan/Zoom da toolbar).
/// Orbit é o clássico (arrastar = orbitar). Pan/Zoom mudam o que um
/// arrasto primário (1 dedo / botão esquerdo) faz — nunca o significado
/// do botão direito/meio (pan) nem da roda/pinch (zoom), que se mantêm.
enum class CamNav : u8 { Orbit, Pan, Zoom };

/// Estado lógico de input necessário ao controller (preenchido pela
/// plataforma; desacopla o controller do SDL).
struct CameraInput
{
    CamNav mode = CamNav::Orbit;  // ferramenta de navegação ativa (M6)
    f32 orbitDX = 0.0f;   // delta de arrasto orbital (px)
    f32 orbitDY = 0.0f;
    f32 panDX = 0.0f;     // delta de arrasto pan (px)
    f32 panDY = 0.0f;
    f32 zoomDelta = 0.0f; // roda (+) ou pinch (+)
    bool freeForward = false, freeBack = false, freeLeft = false,
         freeRight = false, freeUp = false, freeDown = false;
};

/// Câmara orbital: yaw/pitch/distância em torno de um alvo.
class CameraController
{
public:
    CameraController() = default;

    void SetTarget(vc::math::Vec3 t) { m_target = t; }
    [[nodiscard]] vc::math::Vec3 Target() const { return m_target; }
    void SetDistance(f32 d) { m_distance = ClampDistance(d); }
    [[nodiscard]] f32 Distance() const { return m_distance; }
    void SetYaw(f32 radians) { m_yaw = radians; }
    void SetPitch(f32 radians) { m_pitch = ClampPitch(radians); }
    [[nodiscard]] f32 Yaw() const { return m_yaw; }
    [[nodiscard]] f32 Pitch() const { return m_pitch; }

    void SetFovDegrees(f32 fov) { m_fovDeg = fov; }
    [[nodiscard]] f32 FovDegrees() const { return m_fovDeg; }
    void SetClipping(f32 nearZ, f32 farZ) { m_near = nearZ; m_far = farZ; }

    /// Aplica input de um frame (deltas já em pixels/unidades).
    void Update(const CameraInput& in, f32 dt);

    /// Posição do olho no espaço mundo.
    [[nodiscard]] vc::math::Vec3 EyePosition() const;

    /// Matriz de vista (LookAt eye→target com up mundial).
    [[nodiscard]] vc::math::Mat4 ViewMatrix() const;

    /// Matriz de projeção perspetiva (Vulkan: Y flip + depth 0..1).
    [[nodiscard]] vc::math::Mat4 ProjectionMatrix(f32 aspect) const;

    // ------------------------------------------------- MARCO 6: navegação
    /// Enquadrar o alvo: distância proporcional ao tamanho passado
    /// (raio da esfera envolvente do objeto), com margem. Não altera
    /// yaw/pitch (mantém o ângulo de visão corrente).
    void FocusOn(const vc::math::Vec3& center, f32 radius)
    {
        m_target = center;
        // ~2.4x o raio: enquadra sem exagero (margem de 30%)
        SetDistance(radius > 1e-4f ? radius * 2.4f : 3.0f);
    }

    /// Vista inicial do editor (PresetEditor sem alterar near/far/fov).
    void ResetView()
    {
        m_target = {0.0f, 0.5f, 0.0f};
        m_distance = 6.0f;
        m_yaw = vc::math::Radians(45.0f);
        m_pitch = vc::math::Radians(30.0f);
    }

    /// Configuração inicial agradável para o viewport do editor.
    void PresetEditor()
    {
        m_target = {0.0f, 0.5f, 0.0f};
        m_distance = 6.0f;
        m_yaw = vc::math::Radians(45.0f);
        m_pitch = vc::math::Radians(30.0f);
        m_fovDeg = 60.0f;
        m_near = 0.1f;
        m_far = 200.0f;
    }

    // ------------------------------------------------ B4: sensibilidade
    /// Multiplicador global das sensibilidades de órbita/pan/zoom
    /// (0.1..4; 1 = valores base do editor). Partilhado pelas três
    /// plataformas (Inspector Android / definições ImGui / CLI).
    void SetSensitivity(f32 multiplier)
    {
        m_sensitivity = multiplier < 0.1f ? 0.1f
                       : (multiplier > 4.0f ? 4.0f : multiplier);
    }
    [[nodiscard]] f32 Sensitivity() const { return m_sensitivity; }

private:
    static f32 ClampPitch(f32 p)
    {
        const f32 lim = vc::math::Radians(89.0f);
        return p < -lim ? -lim : (p > lim ? lim : p);
    }
    static f32 ClampDistance(f32 d) { return d < 0.2f ? 0.2f : (d > 500.0f ? 500.0f : d); }

    vc::math::Vec3 m_target{0.0f, 0.5f, 0.0f};
    f32 m_distance = 6.0f;
    f32 m_yaw = vc::math::Radians(45.0f);
    f32 m_pitch = vc::math::Radians(30.0f);
    f32 m_fovDeg = 60.0f;
    f32 m_near = 0.1f;
    f32 m_far = 200.0f;

    // sensibilidades (por pixel / por unidade de zoom)
    f32 m_orbitSpeed = 0.008f;   // rad/px
    f32 m_panSpeed = 0.0022f;    // mundo/px (escala com distância)
    f32 m_zoomSpeed = 0.0016f;   // fração/px de roda
    f32 m_freeSpeed = 4.0f;      // unidades/s
    f32 m_sensitivity = 1.0f;    // B4: multiplicador global (0.1..4)
};

} // namespace vygo::vo
