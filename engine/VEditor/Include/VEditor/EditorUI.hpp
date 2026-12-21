// VYGO Engine — VEditor/EditorUI.hpp
// Interface do editor (Dear ImGui, ADR-0008): tema grafite/vermelho VYGO,
// hierarquia, inspector, toolbar, janela de componentes, layout desktop
// e compacto (mobile horizontal). A UI consome Editor (core) — zero
// lógica de cena aqui.

#pragma once

#include "VEditor/Editor.hpp"

#include <memory>
#include <string>

namespace vygo::vs { class SceneManager; }
namespace vygo::vo { class VObject; }
namespace vygo::va { class AssetManager; struct ImportedModel; }
namespace vygo::vr { class SceneRenderer; }
namespace vygo::vd { class DiagnosticsHub; }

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
    bool  showAssets = true;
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

    /// Liga o gestor de assets (M4): painel de assets + import + materiais.
    void BindAssets(va::AssetManager* assets, vr::SceneRenderer* renderer)
    {
        m_assets = assets;
        m_sceneRenderer = renderer;
    }

    /// Liga diagnósticos para a consola (5A.6).
    void BindDiagnostics(vd::DiagnosticsHub* diag) { m_diag = diag; }

    /// Callback: o utilizador pediu importação (path relativo ao projeto).
    /// Implementado pela app (mostra file dialog ou importa de pasta).
    using ImportFn = bool (*)(void* user, const std::string& path);
    void SetImportCallback(void* user, ImportFn fn)
    {
        m_importUser = user;
        m_importFn = fn;
    }

    /// Atualiza layout por tamanho de janela (compacto < 1100px de largura).
    void UpdateLayout(u32 viewportWidth)
    {
        m_ui.layout = (viewportWidth < 1100) ? EditorLayout::Compact
                                             : EditorLayout::Desktop;
    }

    /// Desenha tudo: toolbar, hierarquia, inspector, assets, overlays.
    void Draw();

    [[nodiscard]] EditorUIState& UIState() { return m_ui; }

    /// Instância de um asset na cena (chamado pelo drop na hierarquia/
    /// viewport): cria VObjects por node do modelo com VMeshRenderer.
    /// Devolve o ID do objeto raiz criado (ou inválido).
    [[nodiscard]] static vc::ObjectId InstantiateModelToScene(
        vs::SceneManager* scene, Editor* editor,
        const std::shared_ptr<va::ImportedModel>& model,
        const std::string& assetPath);

private:
    void DrawToolbar();
    void DrawHierarchy();
    void DrawInspector();
    void DrawAddComponentPopup();
    void DrawAssetBrowser();
    void DrawConsole();
    void DrawSnapSettings();
    void DrawAssetNodeInHierarchy(vo::VObject* obj, int depth);
    void DrawObjectNode(vo::VObject* obj, int depth);
    void DrawTransformEditor(vo::VObject* obj);
    void DrawComponentList(vo::VObject* obj);
    void DrawMaterialSection(vo::VObject* obj);

    Editor* m_editor = nullptr;
    vs::SceneManager* m_scene = nullptr;
    va::AssetManager* m_assets = nullptr;
    vr::SceneRenderer* m_sceneRenderer = nullptr;
    vd::DiagnosticsHub* m_diag = nullptr; // consola (5A.6)
    void* m_importUser = nullptr;
    ImportFn m_importFn = nullptr;
    EditorUIState m_ui{};
    char m_importPath[512] = "Assets/Imported/duas_caixas.glb";
    char m_consoleFilter[128] = "";
    int m_consoleMinSeverity = 0; // 0=tudo 1=aviso 2=erro
};

} // namespace vygo::ved
