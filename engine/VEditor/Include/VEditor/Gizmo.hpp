// VYGO Engine — VEditor/Gizmo.hpp
// Gizmos 3D interativos do editor: Move / Rotate / Scale.
// Picking por raycast (linha-raio vs eixo/círculo), arrasto com projeção
// em espaço local/global, desenho via GizmoLayer (linhas overlay).
// A interação é real: transforma o VTransform do objeto selecionado.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Math.hpp"

#include <vector>

namespace vygo::vo { class VObject; }

namespace vygo::ved
{

/// Ferramenta ativa do editor.
enum class Tool : u8 { Select, Move, Rotate, Scale };

/// Espaço de transformação dos gizmos.
enum class GizmoSpace : u8 { Local, Global };

/// Raio de picking (origem + direção no espaço mundo).
struct Ray
{
    vc::math::Vec3 origin;
    vc::math::Vec3 dir; // normalizado
};

/// Resultado do picking de um gizmo.
struct GizmoPick
{
    bool  hovered = false;   // algum manipulador sob o cursor
    int   axis = -1;         // 0=X, 1=Y, 2=Z (-1 nenhum)
    f32   distance = 0.0f;   // distância ao ponto de interseção (ordenação)
};

/// Configuração de sensibilidade (ajustável por input rato/toque).
struct GizmoStyle
{
    f32 axisLength     = 1.2f;   // comprimento dos eixos (mundo)
    f32 pickRadius     = 0.14f;  // raio de picking do eixo (mundo; ~11px a 6u)
    f32 rotateRadius   = 1.1f;   // raio dos círculos de rotação
    f32 rotatePickArc  = 0.14f;  // espessura de picking do círculo
    f32 scaleBoxSize   = 0.12f;  // caixa na ponta do eixo de escala
    f32 touchScale     = 1.8f;   // multiplicador de alvos em toque (dedo)
};

/// Estado de interação do gizmo (um por editor).
class Gizmo
{
public:
    Gizmo() = default;

    // ------------------------------------------------------------ picking

    /// Testa hover dos manipuladores da ferramenta sobre o objeto alvo.
    /// viewProj: para validação de profundidade; ray: raio do cursor.
    [[nodiscard]] GizmoPick Pick(Tool tool, const Ray& ray,
                                 const vc::math::Mat4& objectWorld,
                                 bool touchMode) const;

    /// Inicia um arrasto (após Pick com hovered). Guarda estado inicial.
    void BeginDrag(Tool tool, int axis, const Ray& ray,
                   const vc::math::Vec3& objPos, const vc::math::Quat& objRot,
                   const vc::math::Vec3& objScale, GizmoSpace space);

    /// Arrasta: devolve os novos TRS a aplicar ao VTransform.
    /// mouseRay: raio atual do cursor; retorna false se não estava em drag.
    bool Drag(const Ray& mouseRay,
              vc::math::Vec3* outPos, vc::math::Quat* outRot,
              vc::math::Vec3* outScale);

    /// Termina o arrasto (commit).
    void EndDrag();

    [[nodiscard]] bool IsDragging() const { return m_dragging; }
    [[nodiscard]] int  DragAxis() const { return m_dragAxis; }
    [[nodiscard]] Tool ActiveDragTool() const { return m_dragTool; }

    // ----------------------------------------------------------- desenho

    /// Gera as linhas do gizmo (para GizmoLayer/RenderSystem) — cores
    /// XYZ clássicas com destaque do eixo ativo/hovered.
    struct Line { vc::math::Vec3 a, b, color; };
    [[nodiscard]] std::vector<Line> BuildLines(Tool tool,
                                               const vc::math::Mat4& objectWorld,
                                               int hoveredAxis, GizmoSpace space,
                                               vc::math::Vec3 camPos) const;

    [[nodiscard]] const GizmoStyle& Style() const { return m_style; }
    void SetStyle(const GizmoStyle& s) { m_style = s; }

    // helpers de picking expostos para testes
    [[nodiscard]] static f32 RayAxisDistance(const Ray& ray,
                                             const vc::math::Vec3& axisOrigin,
                                             const vc::math::Vec3& axisDir,
                                             const vc::math::Vec3& axisEnd,
                                             f32* outAlong = nullptr);

private:
    GizmoStyle m_style{};

    // estado do drag
    bool  m_dragging = false;
    Tool  m_dragTool = Tool::Select;
    int   m_dragAxis = -1;
    GizmoSpace m_dragSpace = GizmoSpace::Global;
    vc::math::Vec3 m_startPos;
    vc::math::Quat m_startRot;
    vc::math::Vec3 m_startScale;
    vc::math::Vec3 m_dragAxisDir;    // direção do eixo no início do drag
    vc::math::Vec3 m_dragPlanePos;   // ponto de referência no plano
    vc::math::Vec3 m_dragPlaneNormal;
    f32   m_dragStartT = 0.0f;       // parâmetro no eixo no início
    vc::math::Vec3 m_startHitPoint;  // hit no início (rotate)
    f32   m_startAngle = 0.0f;       // ângulo inicial no círculo (rotate)
};

} // namespace vygo::ved
