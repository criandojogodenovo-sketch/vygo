// VYGO Engine — VEditor/Gizmo.hpp
// Gizmos 3D interativos do editor: Move / Rotate / Scale.
// Picking por raycast (linha-raio vs eixo/círculo), arrasto com projeção
// em espaço local/global, desenho via GizmoLayer (linhas overlay).
// A interação é real: transforma o VTransform do objeto selecionado.
//
// MARCO 6:
//  - tamanho consistente com a distância da câmara (sizeScale): o gizmo
//    tem o mesmo tamanho aparente no ecrã a qualquer zoom;
//  - códigos de manipulador estendidos: 0..2 = eixos; 3..5 = planos de
//    movimento (XY, YZ, ZX) para Move; 6 = escala uniforme (centro) para
//    Scale;
//  - picking e desenho usam a MESMA convenção de espaço (Global ou Local),
//    corrigindo o desacordo prévio (pick Local vs draw Global).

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

/// MARCO 6: ponto de ecrã (px no espaço da vista) -> raio de mundo.
/// Função PURA (testável): invariante à escala (o mesmo raio em px
/// físicos ou pontos lógicos, desde que viewW/H usem o mesmo espaço).
/// viewProj = Projection(aspect da vista) * View.
[[nodiscard]] Ray ScreenPointToRay(f32 px, f32 py, f32 viewW, f32 viewH,
                                   const vc::math::Mat4& viewProj);

/// Resultado do picking de um gizmo.
/// axis: 0=X 1=Y 2=Z (eixos); 3=XY 4=YZ 5=ZX (planos, Move);
///       6 = escala uniforme no centro (Scale).
struct GizmoPick
{
    bool  hovered = false;   // algum manipulador sob o cursor
    int   axis = -1;         // código do manipulador (-1 nenhum)
    f32   distance = 0.0f;   // distância ao ponto de interseção (ordenação)
};

/// Configuração de sensibilidade (ajustável por input rato/toque).
struct GizmoStyle
{
    f32 axisLength     = 1.2f;   // comprimento dos eixos à distância de referência
    f32 pickRadius     = 0.18f;  // A3: raio de picking do eixo (era 0.14 —
                                 // dedo de ~9mm falhava a alça no primeiro toque)
    f32 rotateRadius   = 1.1f;   // raio dos círculos de rotação
    f32 rotatePickArc  = 0.18f;  // A3: espessura de picking do círculo (era 0.14)
    f32 scaleBoxSize   = 0.12f;  // caixa na ponta do eixo de escala
    f32 touchScale     = 2.6f;   // A3: multiplicador de alvos em toque (era 1.8 —
                                 // alças com área de toque maior p/ dedo)
    // P3 (alvos >= 48dp): em toque, o RAIO EFETIVO de picking dos eixos
    // (pickRadius*touchScale) e a espessura dos anéis (rotatePickArc*
    // touchScale) não descem abaixo destes mínimos em unidades do mundo
    // à distância de referência. Base: ecrã 800x360dp, FOV vertical 60°,
    // câmara a 6u => 360px/(2*tan(30°)*6) ≈ 17.32px/u; alvo de 48dp =>
    // raio 24px ≈ 1.39u nos EIXOS. Nos ANÉIS do rotate usa-se 1.0u
    // (meia-espessura ~17px, alvo ~35dp): espessura de 1.39u fundia os
    // três anéis (separação ~1.1u entre planos) e roubava alças umas
    // às outras — compromisso documentado, ainda ~2.9x o alvo de rato.
    // O sizeScale da distância (referenceDistance) multiplica estes
    // mínimos como ao resto do estilo.
    f32 touchMinPickRadius  = 1.39f; // raio mínimo do eixo (mundo)
    f32 touchMinPickArc     = 1.0f;  // meia-espessura mínima do anel
    // ---- MARCO 6 -----------------------------------------------------
    f32 referenceDistance = 6.0f; // distância onde os valores acima são 1:1
    f32 planeHandleMin    = 0.30f; // início do manipulador de plano (fração do eixo)
    f32 planeHandleMax    = 0.78f; // fim do manipulador de plano
    f32 uniformRadius     = 0.24f; // raio de picking da escala uniforme (centro)
};

/// Estado de interação do gizmo (um por editor).
class Gizmo
{
public:
    Gizmo() = default;

    // ------------------------------------------------------------ picking

    /// Testa hover dos manipuladores da ferramenta sobre o objeto alvo.
    /// ray: raio do cursor; space: espaço do gizmo (M6: igual ao desenho).
    /// O tamanho dos alvos escala com a distância da câmara ao objeto
    /// (aprox. pela origem do raio, no near plane) para manter o tamanho
    /// aparente no ecrã constante (M6).
    [[nodiscard]] GizmoPick Pick(Tool tool, const Ray& ray,
                                 const vc::math::Mat4& objectWorld,
                                 bool touchMode,
                                 GizmoSpace space = GizmoSpace::Global) const;

    /// Inicia um arrasto (após Pick com hovered). Guarda estado inicial.
    /// axis: 0..2 eixo; 3..5 plano (Move); 6 uniforme (Scale).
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
    /// XYZ clássicas com destaque do manipulador ativo/hovered.
    /// MARCO 6: setas (chevrons) nas pontas dos eixos Move, quadros de
    /// plano entre eixos, cubo central para escala uniforme; tudo com
    /// sizeScale por distância da câmara.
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

    /// Fator de tamanho do gizmo à distância d (1:1 na referenceDistance).
    /// Exposto para testes; intervalo [0.30, 4.0].
    [[nodiscard]] static f32 SizeScaleForDistance(f32 cameraDistance,
                                                  f32 referenceDistance);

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
    vc::math::Vec3 m_startHitPoint;  // hit no início (rotate/planos/uniforme)
    f32   m_startAngle = 0.0f;       // ângulo inicial no círculo (rotate)
    // FASE1/P0.1: base fixa do plano de rotação — referência (ref) e
    // ortogonal (ref2) calculadas UMA VEZ no BeginDrag e reutilizadas no
    // Drag (o ângulo é medido na MESMA base em ambos, sem desvio).
    vc::math::Vec3 m_dragRef;        // 1ª direção de referência (ângulo 0)
    vc::math::Vec3 m_dragRef2;       // 2ª direção (ângulo +90°)
    bool  m_dragDegenerate = false;  // eixo ∥ vista: ângulo indisponível
};

} // namespace vygo::ved
