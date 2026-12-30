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

/// FASE5 (gizmos): contexto de ecrã do TOQUE. O picking em toque deixa
/// de medir em unidades do MUNDO (raios fixos que variavam com o zoom)
/// e passa a medir a distância NO ECRÃ entre o dedo e a alça projectada
/// — tolerância dp constante a qualquer distância da câmara.
/// viewProj tem de ser a MESMA matriz usada para DESENHAR o frame
/// (Runtime::ComputeViewProj); px/py e viewW/viewH vivem no MESMO
/// espaço do input (pontos lógicos da janela; o aspecto é igual ao
/// físico, logo a normalização coincide com o render).
struct ScreenPick
{
    vc::math::Mat4 viewProj;          // projecção do DESENHO (não da área livre)
    f32 viewW = 1.0f, viewH = 1.0f;  // janela, no espaço do toque
    f32 px = 0.0f, py = 0.0f;        // pixel do toque (mesmo espaço)
    f32 tolPx = 24.0f;               // tolerância dp->px (dedo)
};

/// FASE5 (gizmos): ponto de mundo -> ecrã (px no espaço do input).
/// Inversa de ScreenPointToRay: py==0 é o TOPO (Y-baixo, Vulkan).
/// Função PURA (testável): usa a MESMA convenção do ScreenPointToRay.
[[nodiscard]] vc::math::Vec2 ProjectWorldToScreen(
    const vc::math::Vec3& world, const vc::math::Mat4& viewProj,
    f32 viewW, f32 viewH);

/// Configuração de sensibilidade (ajustável por input rato/toque).
struct GizmoStyle
{
    f32 axisLength     = 1.2f;   // comprimento dos eixos à distância de referência
    f32 pickRadius     = 0.18f;  // A3: raio de picking do eixo (rato, mundo)
    f32 rotateRadius   = 1.1f;   // raio dos círculos de rotação
    f32 rotatePickArc  = 0.18f;  // A3: espessura de picking do círculo (rato, mundo)
    f32 scaleBoxSize   = 0.12f;  // caixa na ponta do eixo de escala
    f32 touchScale     = 2.6f;   // A3: multiplicador de alvos em toque
    // FASE5 (gizmos): tolerância de TOQUE em dp NO ECRÃ — substitui os
    // antigos touchMinPickRadius (1.39u) / touchMinPickArc (1.0u), que
    // eram unidades do MUNDO e variavam com o zoom (a 2u da câmara o
    // raio comia meio ecrã e roubava cliques; a 30u ficava miúdo).
    // 24dp = alvo de dedo (~48dp de diâmetro, regra Material); o caller
    // converte para px lógicos com a densidade do dispositivo.
    f32 touchPickDp    = 24.0f;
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
    /// FASE5 (gizmos): com touch != nullptr (contexto de ecrã do toque)
    /// o picking mede a distância dp NO ECRÃ entre o dedo e cada alça
    /// projectada — tolerância constante a qualquer distância — e
    /// escolhe a ALÇA MAIS PRÓXIMA do dedo. Sem contexto: picking do
    /// rato, em unidades do mundo (como sempre).
    [[nodiscard]] GizmoPick Pick(Tool tool, const Ray& ray,
                                 const vc::math::Mat4& objectWorld,
                                 bool touchMode,
                                 GizmoSpace space = GizmoSpace::Global,
                                 const ScreenPick* touch = nullptr) const;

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
