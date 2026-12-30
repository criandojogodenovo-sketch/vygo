// VYGO Engine — VEditor/Editor.hpp
// Núcleo do editor: estado de edição (seleção, ferramenta, espaço),
// operações de cena (criar/duplicar/apagar/renomear/reparent) e
// integração com gizmos. Sem UI — a UI consome esta API.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Math.hpp"
#include "VEditor/Gizmo.hpp"

#include <optional>
#include <string>
#include <vector>

namespace vygo::vs { class SceneManager; }
namespace vygo::vo { class VObject; }

namespace vygo::ved
{

/// Estatísticas/estado exposto à UI.
struct EditorState
{
    Tool       tool = Tool::Select;
    GizmoSpace space = GizmoSpace::Global;
    vc::ObjectId selected = vc::kInvalidObjectId;
    vc::ObjectId hovered = vc::kInvalidObjectId; // hover na hierarquia
    bool       gizmoDragging = false;
    int        gizmoHoverAxis = -1;
    bool       touchMode = false; // Android — alvos maiores
    // FASE 4 (bloco 3): colisores visíveis no viewport? (roxo; trigger
    // amarelo; seleccionado roxo claro e grosso; no jogo invisível)
    bool       showColliders = true;
    // P3 (toque nos gizmos): último pick AGARRADO (down numa alça) —
    // o runtime registra no terminal o PONTO TOCADO (ponto de
    // interseção do raio com a alça, ou a origem do raio quando não
    // há interseção mensurável) e a ALÇA (código do manipulador).
    // -1 = nenhum grab desde o último reset.
    int        lastGizmoGrabAxis = -1;
    vc::math::Vec3 lastGizmoGrabPoint{};
};

/// Um registo de undo (transformação de um objeto).
/// Registo de undo de transformação (M3; mantido por compatibilidade).
struct UndoEntry
{
    vc::ObjectId id;
    vc::math::Vec3 position;
    vc::math::Quat rotation;
    vc::math::Vec3 scale;
};

/// ------------------------------------------------------------- undo 5A.6
/// Operações estruturais com história completa (criar/apagar/reparent
/// + transformações). Cada op guarda snapshots para Undo E Redo.
enum class UndoOp : u8
{
    Transform,     // mudança de TRS (usa UndoEntry)
    CreateObject,  // criar objeto(s)
    DeleteObject,  // apagar objeto(s) (com filhos por árvore)
    Reparent,      // mover na hierarquia
};

/// Snapshot de um VObject (nome, pai, TRS, componentes por tipo em JSON).
struct ObjectSnapshot
{
    vc::ObjectId id = vc::kInvalidObjectId;
    vc::ObjectId parentId = vc::kInvalidObjectId;
    std::string name;
    vc::math::Vec3 position;
    vc::math::Quat rotation;
    vc::math::Vec3 scale;
    /// componentes serializados (JSON por componente; VLight, VCamera...)
    std::vector<std::pair<std::string, std::string>> components;
    /// filhos no momento do snapshot (ids, por ordem)
    std::vector<vc::ObjectId> childIds;
};

/// Uma entrada da pilha de undo/redo estrutural.
struct StructUndoEntry
{
    UndoOp op = UndoOp::Transform;
    std::vector<ObjectSnapshot> before; // estado antes (para undo)
    std::vector<ObjectSnapshot> after;  // estado depois (para redo)
    // para CreateObject: ids criados (para undo = apagar)
    std::vector<vc::ObjectId> createdIds;
    // para DeleteObject: ids apagados (para redo = apagar de novo)
    std::vector<vc::ObjectId> deletedIds;
    // para Reparent: (id, oldParent, newParent)
    vc::ObjectId reparentId = vc::kInvalidObjectId;
    vc::ObjectId oldParentId = vc::kInvalidObjectId;
    vc::ObjectId newParentId = vc::kInvalidObjectId;
    /// transformação pura (op==Transform): TRS antes/depois
    vc::math::Vec3 posBefore, posAfter;
    vc::math::Quat  rotBefore, rotAfter;
    vc::math::Vec3 sclBefore, sclAfter;
};

/// Resultado de operações do editor.
enum class EditorResult : u8 { Ok, NotFound, InvalidName, InvalidArgument, CycleDetected, NothingSelected };

/// Núcleo do editor (sem dependência de UI).
class Editor
{
public:
    Editor() = default;

    void BindScene(vs::SceneManager* scene) { m_scene = scene; }
    [[nodiscard]] vs::SceneManager* Scene() const { return m_scene; }
    [[nodiscard]] const EditorState& State() const { return m_state; }
    [[nodiscard]] Gizmo& GetGizmo() { return m_gizmo; }

    // ------------------------------------------------------------ seleção

    /// Seleciona por ID (valida existência). Devolve o objeto ou nullptr.
    vo::VObject* Select(vc::ObjectId id);
    void ClearSelection();
    [[nodiscard]] vo::VObject* Selected() const;

    /// Picking de objeto no viewport (raio vs AABB dos objetos com mesh).
    /// Devolve ID do objeto mais próximo sob o raio (ou inválido).
    /// M9/A3: o AABB usa os limites REAIS do objeto — extensão da mesh
    /// (importados: bounds do modelo; builtin: ±0.5) transformada pela
    /// world matrix (inclui a escala do VTransform) — nunca um cubo
    /// fixo 0.5 para tudo.
    [[nodiscard]] vc::ObjectId PickObject(const Ray& ray) const;

    /// M9/A3: provider de meia-largura LOCAL da mesh por nome (ex.:
    /// AssetManager → bounds do ImportedModel). Sem provider ou sem
    /// dados, builtin "cube"/desconhecido = 0.5.
    using MeshHalfExtentsFn = vc::math::Vec3 (*)(void* user,
                                                 const std::string& meshName);
    /// FASE1/P1.5: meia-largura LOCAL da mesh (provider ou builtin 0.5).
    /// Usado pelo FocusSelected (raio real do objeto).
    [[nodiscard]] vc::math::Vec3 MeshHalfExtentsFor(
        const std::string& meshName) const
    {
        if (m_meshExtFn != nullptr)
        {
            const vc::math::Vec3 he = m_meshExtFn(m_meshExtUser, meshName);
            if (he.x > 0.0f && he.y > 0.0f && he.z > 0.0f) return he;
        }
        return {0.5f, 0.5f, 0.5f};
    }
    void SetMeshHalfExtentsProvider(void* user, MeshHalfExtentsFn fn)
    {
        m_meshExtUser = user;
        m_meshExtFn = fn;
    }

    // --------------------------------------------------------- ferramentas

    void SetTool(Tool t) { m_state.tool = t; }
    void SetSpace(GizmoSpace s) { m_state.space = s; }
    void SetTouchMode(bool on) { m_state.touchMode = on; m_gizmo.SetStyle(TouchStyle(on)); }
    /// FASE 4 (bloco 3): mostrar/esconder colisores no viewport.
    void SetCollidersVisible(bool on) { m_state.showColliders = on; }
    [[nodiscard]] bool CollidersVisible() const
    {
        return m_state.showColliders;
    }

    /// FASE5 (gizmos): contexto de ecrã do TOQUE — projecção usada para
    /// DESENHAR (Runtime::ComputeViewProj), dimensões da janela no
    /// espaço do input, pixel do toque e tolerância dp->px. O app
    /// chama ANTES de hover/drag; em touchMode o picking mede no ECRÃ
    /// (dp constante a qualquer distância, alça mais próxima do dedo).
    /// O estilo (touchPickDp) lê-se por GetGizmo().Style().
    void SetTouchPick(const ScreenPick& ctx)
    {
        m_touchPick = ctx;
        m_touchPickValid = true;
    }
    void ClearTouchPick() { m_touchPickValid = false; }

    // ------------------------------------------------- operações de cena

    /// Cria objeto raiz com VTransform (+ VMeshRenderer opcional).
    [[nodiscard]] vc::ObjectId CreateObject(const std::string& name,
                                            bool withMesh = true);
    /// T5: cria objeto com MESH ESPECÍFICA ("cube"/"capsule"; vazio =>
    /// sem renderer). Usado pelo "+ Objeto" (Vazio/Cubo/Cápsula).
    [[nodiscard]] vc::ObjectId CreateObjectWithMesh(const std::string& name,
                                                    const std::string& meshName);
    /// Cria filho do objeto selecionado (ou raiz se nada selecionado).
    [[nodiscard]] vc::ObjectId CreateChild(const std::string& name);

    /// Duplica o objeto selecionado (e descendência) como irmão.
    /// IDs novos; nomes com sufixo " (copy)".
    [[nodiscard]] vc::ObjectId DuplicateSelected();

    /// Apaga o objeto selecionado (subárvore).
    EditorResult DeleteSelected();

    /// Renomeia (nome não vazio).
    EditorResult RenameSelected(const std::string& newName);

    /// B2 (Inspector): liga/desliga todos os componentes não-transform
    /// do objeto ("activo" do objeto — mesh/câmara/luz).
    void ToggleActive(vc::ObjectId id);
    /// B2 (Inspector): adiciona componente por tipo — "mesh",
    /// "camera", "light_dir"/"light_point"/"light_spot". Falha (false)
    /// se o objeto já tem o componente ou o tipo é desconhecido.
    [[nodiscard]] bool AddComponent(vc::ObjectId id, const std::string& type);

    /// Reparenting: torna o selecionado filho de newParent
    /// (kInvalidObjectId => raiz). Valida ciclos via cena.
    EditorResult ReparentSelected(vc::ObjectId newParent);

    // ------------------------------------------------------------ gizmos

    /// Atualiza hover de gizmo (chamado a cada frame com o raio do cursor).
    void UpdateGizmoHover(const Ray& cursorRay);

    /// Inicia drag do gizmo (botão baixou sobre manipulador).
    bool BeginGizmoDrag(const Ray& cursorRay);

    /// Atualiza drag (aplica transformação ao objeto em tempo real).
    void UpdateGizmoDrag(const Ray& cursorRay);

    /// Termina drag (grava undo).
    void EndGizmoDrag();

    /// MARCO 6 — FASE 4 + AUDITORIA A3: máquina de estados do viewport.
    /// Um toque no painel da UI NÃO entra aqui (o chamador só chama quando
    /// o input não é da UI). A3: o DOWN apenas ARMAZENA o candidato;
    /// ViewportMove marca o arrasto (> slop); ViewportTap (up SEM arrasto)
    /// é o único caminho de seleccionar/desselecionar — orbitar/pan/pinch
    /// (arrasto) NÃO mexem na selecção. Estados:
    ///   Idle -> ViewportDown -> (slop + alça) Dragging -> ViewportUp
    ///   Idle -> ViewportDown -> (slop, sem alça) câmara -> ViewportUp
    ///   Idle -> ViewportDown -> ViewportTap (sem slop) = select
    bool ViewportDown(const Ray& cursorRay);
    /// A3: chamar durante o arrasto (marca "não é um tap").
    void ViewportMove(const Ray& cursorRay);
    /// A3: up sem arrasto — selecciona/desselecciona.
    void ViewportTap(const Ray& cursorRay);
    void ViewportUp();
    /// true enquanto um drag está ativo (para a câmara se suprimir).
    [[nodiscard]] bool ManipulationActive() const
    {
        return m_state.gizmoDragging;
    }

    /// Cancela uma manipulação ativa (Esc): devolve o TRS do início do
    /// drag (raiz do "regressa à posição anterior" — M6).
    void CancelManipulation();

    /// Linhas do gizmo do frame (para injetar na GizmoLayer do renderer).
    [[nodiscard]] std::vector<Gizmo::Line> BuildGizmoLines(
        const vc::math::Vec3& camPos) const;

    // ------------------------------------------------------------- undo

    /// Empilha estado pré-operação do objeto selecionado (transformações).
    void PushUndo(const UndoEntry& e);
    /// Undo/Redo devolvem o ID afetado (ou inválido).
    [[nodiscard]] vc::ObjectId Undo();
    [[nodiscard]] vc::ObjectId Redo();
    [[nodiscard]] bool CanUndo() const { return !m_undo.empty() || !m_structUndo.empty(); }
    [[nodiscard]] bool CanRedo() const { return !m_redo.empty() || !m_structRedo.empty(); }

    /// P2 (SAF): repor o editor para uma cena nova/outra cena — limpa
    /// seleção e histórico de undo/redo (os snapshots referenciam
    /// objectos que deixam de existir). Usado ao trocar de projecto
    /// (EditorCommands::SwitchProject) na camada PARTILHADA (Android e
    /// desktop passam pelo mesmo código).
    void ResetForScene()
    {
        Select(vc::kInvalidObjectId);
        m_undo.clear();
        m_redo.clear();
        m_structUndo.clear();
        m_structRedo.clear();
    }

    // ------------------------------------------------ undo estrutural (5A.6)
    /// Snapshot de um objeto (com filhos por ordem) para undo/redo.
    [[nodiscard]] static ObjectSnapshot SnapshotObject(vs::SceneManager& scene,
                                                       vc::ObjectId id);

    /// Regista uma operação estrutural (chamar DEPOIS de a fazer).
    /// `before` = snapshots antes; `after` = depois (Create/Delete usam
    /// createdIds/deletedIds em vez de after).
    void PushStructUndo(UndoOp op,
                         std::vector<ObjectSnapshot> before,
                         std::vector<ObjectSnapshot> after = {});

    /// Create/Delete/Reparent com registo automático no undo.
    [[nodiscard]] vc::ObjectId CreateObjectTracked(const std::string& name,
                                                   bool select = true);
    EditorResult DeleteSelectedTracked();
    EditorResult ReparentSelectedTracked(vc::ObjectId newParent);

    /// Undo estrutural: devolve nº de entradas processadas (0 = vazio).
    u32 UndoStruct();
    u32 RedoStruct();

    // -------------------------------------------------------- snap (5A.6)
    /// Configuração de snap (0 = desligado).
    struct SnapSettings
    {
        f32 positionStep = 0.5f;   // unidades
        f32 rotationStepDeg = 15.0f;
        f32 scaleStep = 0.25f;
        bool enabled = false;
    };
    [[nodiscard]] const SnapSettings& Snap() const { return m_snap; }
    SnapSettings& SnapMut() { return m_snap; }
    /// Aplica snap a um valor (por eixo) conforme configuração.
    [[nodiscard]] static f32 SnapValue(f32 v, f32 step);

    // ------------------------------------------------------ utilidades

    /// Nome único baseado em prefixo ("Cube", "Cube 1", "Cube 2" ...).
    [[nodiscard]] std::string UniqueName(const std::string& base) const;

private:
    [[nodiscard]] static GizmoStyle TouchStyle(bool touch);
    void DuplicateSubtree(vo::VObject* src, vc::ObjectId newParentId,
                          vs::SceneManager* scene, std::string_view suffix);

    vs::SceneManager* m_scene = nullptr;
    EditorState  m_state{};
    // FASE5 (gizmos): contexto de ecrã do último toque (SetTouchPick)
    ScreenPick m_touchPick{};
    bool       m_touchPickValid = false;
    Gizmo        m_gizmo{};
    void*        m_meshExtUser = nullptr;   // M9/A3
    MeshHalfExtentsFn m_meshExtFn = nullptr; // M9/A3

    // undo/redo de transformações (por objeto)
    std::vector<UndoEntry> m_undo;
    std::vector<UndoEntry> m_redo;
    UndoEntry m_dragStart{}; // para o drag corrente
    // A3: estado do tap (toque curto vs arrasto de câmara)
    vc::math::Vec3 m_tapDownPos;
    bool           m_tapMovedBeyondSlop = false;

    // undo/redo estrutural (5A.6)
    std::vector<StructUndoEntry> m_structUndo;
    std::vector<StructUndoEntry> m_structRedo;
    SnapSettings m_snap{};
};

} // namespace vygo::ved
