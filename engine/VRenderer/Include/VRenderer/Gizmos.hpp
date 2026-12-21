// VYGO Engine — VRenderer/Gizmos.hpp
// Preparação arquitetural de gizmos de edição (VMoveGizmo/VRotateGizmo/
// VScaleGizmo). Marco 2: infraestrutura de desenho (linhas overlay sem
// depth-test, imersas no mundo); a interação/picking chega no marco do
// editor. Nenhum sistema paralelo: gizmos são RenderItems isLine=true.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Math.hpp"
#include "VRenderer/RenderSystem.hpp"

#include <vector>

namespace vygo::vr
{

/// Camada de gizmos: acumula linhas/overlay a desenhar por frame.
/// O editor futuro (VEditor) registra gizmos aqui; o RenderSystem desenha
/// tudo no fim dos sólidos, sem depth test (overlay).
class GizmoLayer
{
public:
    /// Linha de mundo (para gizmos, bounding boxes, etc.).
    void AddWorldLine(vc::math::Vec3 a, vc::math::Vec3 b, vc::math::Vec3 color)
    {
        Line l{a, b, color};
        m_lines.push_back(l);
    }

    /// Caixa wireframe ( AABB ) — útil para seleção/colisão futura.
    void AddWireBox(vc::math::Vec3 min, vc::math::Vec3 max, vc::math::Vec3 color);

    /// Eixos de transformação de um objeto (mini-gizmo de referência).
    void AddTransformAxes(vc::math::Vec3 origin, f32 length, f32 alphaScale = 1.0f);

    /// Gera os RenderItems (linhas) para o RenderSystem.
    /// meshId: id do mesh "gizmo_lines" (vértices reconstruídos por frame).
    [[nodiscard]] GeneratedMesh BuildFrameMesh() const;

    /// Limpa o frame (chamado após o render).
    void Clear() { m_lines.clear(); }

    [[nodiscard]] usize LineCount() const { return m_lines.size(); }

    // ---- contrato futuro (marco do editor) --------------------------------
    // VMoveGizmo / VRotateGizmo / VScaleGizmo implementarão:
    //   - geometria própria (cone/anéis/quadrados) como meshes persistentes;
    //   - picking por raycast (ScreenToRay via inversa viewProj);
    //   - drag com snaps (não implementado neste marco).

private:
    struct Line
    {
        vc::math::Vec3 a, b, color;
    };
    std::vector<Line> m_lines;
};

} // namespace vygo::vr
