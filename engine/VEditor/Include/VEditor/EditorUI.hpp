// VYGO Engine — VEditor/EditorUI.hpp
// Interface do editor (Dear ImGui, ADR-0008): tema grafite/vermelho VYGO,
// hierarquia, inspector, toolbar, janela de componentes, layout desktop
// e compacto (mobile horizontal). A UI consome Editor (core) — zero
// lógica de cena aqui.

#pragma once

#include "VEditor/Editor.hpp"

#include <string>

namespace vygo::vs { class SceneManager; }
namespace vygo::vo { class VObject; }

namespace vygo::ved
{

/// Inicializa o contexto ImGui + tema VYGO (uma vez por processo).
void EditorUI_InitTheme();

/// Layout disponível (auto por dimensões da janela).
enum class EditorLayout : u8 { Desktop, Compact };

/// Estado da UI (popups, inputs de texto, arrasto hierarquia).
struct EditorUIState
{
    bool  showHierarchy = true;
    bool  showInspector = true;
    bool  showAddComponent = false;
    bool  showConsole = false;
    char  addComponentFilter[128] = {};
    bool  renameActive = false;
    char  renameBuffer[128] = {};
    vc::ObjectId renameTarget{vc::kInvalidObjectId};
    vc::ObjectId dragCandidate{vc::kInvalidObjectId}; // drag&drop hierarquia
    EditorLayout layout = EditorLayout::Desktop;
};

/// Desenha o frame completo do editor (chamar entre ImGui::NewFrame/Render).
class EditorUI
{
public:
    EditorUI() = default;

    void Bind(Editor* editor, vs::SceneManager* scene)
    {
        m_editor = editor;
        m_scene = scene;
    }

    /// Atualiza layout por tamanho de janela (compacto < 1100px de largura).
    void UpdateLayout(u32 viewportWidth)
    {
        m_ui.layout = (viewportWidth < 1100) ? EditorLayout::Compact
                                             : EditorLayout::Desktop;
    }

    /// Desenha tudo: toolbar, hierarquia, inspector, overlays.
    void Draw();

    [[nodiscard]] EditorUIState& UIState() { return m_ui; }

private:
    void DrawToolbar();
    void DrawHierarchy();
    void DrawInspector();
    void DrawAddComponentPopup();
    void DrawObjectNode(vo::VObject* obj, int depth);
    void DrawTransformEditor(vo::VObject* obj);
    void DrawComponentList(vo::VObject* obj);

    Editor* m_editor = nullptr;
    vs::SceneManager* m_scene = nullptr;
    EditorUIState m_ui{};
};

} // namespace vygo::ved
