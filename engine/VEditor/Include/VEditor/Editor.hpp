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
};

/// Um registo de undo (transformação de um objeto).
struct UndoEntry
{
    vc::ObjectId id;
    vc::math::Vec3 position;
    vc::math::Quat rotation;
    vc::math::Vec3 scale;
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
    [[nodiscard]] vc::ObjectId PickObject(const Ray& ray) const;

    // --------------------------------------------------------- ferramentas

    void SetTool(Tool t) { m_state.tool = t; }
    void SetSpace(GizmoSpace s) { m_state.space = s; }
    void SetTouchMode(bool on) { m_state.touchMode = on; m_gizmo.SetStyle(TouchStyle(on)); }

    // ------------------------------------------------- operações de cena

    /// Cria objeto raiz com VTransform (+ VMeshRenderer opcional).
    [[nodiscard]] vc::ObjectId CreateObject(const std::string& name,
                                            bool withMesh = true);
    /// Cria filho do objeto selecionado (ou raiz se nada selecionado).
    [[nodiscard]] vc::ObjectId CreateChild(const std::string& name);

    /// Duplica o objeto selecionado (e descendência) como irmão.
    /// IDs novos; nomes com sufixo " (copy)".
    [[nodiscard]] vc::ObjectId DuplicateSelected();

    /// Apaga o objeto selecionado (subárvore).
    EditorResult DeleteSelected();

    /// Renomeia (nome não vazio).
    EditorResult RenameSelected(const std::string& newName);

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

    /// Linhas do gizmo do frame (para injetar na GizmoLayer do renderer).
    [[nodiscard]] std::vector<Gizmo::Line> BuildGizmoLines(
        const vc::math::Vec3& camPos) const;

    // ------------------------------------------------------------- undo

    /// Empilha estado pré-operação do objeto selecionado.
    void PushUndo(const UndoEntry& e);
    /// Undo/Redo devolvem o ID afetado (ou inválido).
    [[nodiscard]] vc::ObjectId Undo();
    [[nodiscard]] vc::ObjectId Redo();
    [[nodiscard]] bool CanUndo() const { return !m_undo.empty(); }
    [[nodiscard]] bool CanRedo() const { return !m_redo.empty(); }

    // ------------------------------------------------------ utilidades

    /// Nome único baseado em prefixo ("Cube", "Cube 1", "Cube 2" ...).
    [[nodiscard]] std::string UniqueName(const std::string& base) const;

private:
    [[nodiscard]] static GizmoStyle TouchStyle(bool touch);
    void DuplicateSubtree(vo::VObject* src, vc::ObjectId newParentId,
                          vs::SceneManager* scene, std::string_view suffix);

    vs::SceneManager* m_scene = nullptr;
    EditorState  m_state{};
    Gizmo        m_gizmo{};

    // undo/redo de transformações (por objeto)
    std::vector<UndoEntry> m_undo;
    std::vector<UndoEntry> m_redo;
    UndoEntry m_dragStart{}; // para o drag corrente
};

} // namespace vygo::ved
