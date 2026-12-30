// VYGO Engine — VEditor/EditorUI.hpp
// Interface do editor (Dear ImGui, ADR-0008): tema grafite/vermelho VYGO,
// hierarquia, inspector, toolbar, janela de componentes, layout desktop
// e compacto (mobile horizontal). A UI consome Editor (core) — zero
// lógica de cena aqui.

#pragma once

#include "VEditor/Editor.hpp"

#include <memory>
#include <string>
#include <vector>

namespace vygo::vs { class SceneManager; }
namespace vygo::vo { class VObject; class CameraController; }
namespace vygo::va { class AssetManager; struct ImportedModel; struct AssetInfo; enum class AssetKind : u8; }
namespace vygo::vr { class SceneRenderer; }
namespace vygo::vd { class DiagnosticsHub; }

namespace vygo::ved
{

class EditorCommands; // ETAPA 1: a UI ImGui consome a camada de comandos

/// Inicializa o contexto ImGui + tema VYGO (uma vez por processo).
void EditorUI_InitTheme();

/// Layout disponível (M6: por dimensões LÓGICAS da janela e não por px
/// físicos da swapchain — um telemóvel 1080p tem 2400px físicos e só
/// ~400pt lógicos; decidir por físicos escolhia "Desktop" no telemóvel).
enum class EditorLayout : u8
{
    Desktop,          // >= 1100pt de largura: painéis dockados laterais
    MobileLandscape,  // telemóvel horizontal (experiência principal M6)
    MobilePortrait,   // telemóvel vertical (painéis em separador)
};

/// Ferramenta de navegação da câmara (toolbar M6). Não é Tool: coexiste
/// (Select/Move/... são ferramentas de EDIÇÃO; isto decide o que um
/// arrasto primário faz na viewport vazia).
enum class NavTool : u8 { Orbit, Pan, Zoom };

/// Bloco 3: linha da lista de assets do projecto (cache do painel).
struct AssetListEntry
{
    std::string path;
    va::AssetKind kind{};
    std::string meta;
    bool cached = false;
};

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
    // M6: separador ativo em MobilePortrait (0=Hierarquia 1=Inspector)
    int  portraitTab = 0;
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

    /// ETAPA 1: liga a camada de comandos partilhada. Os botões
    /// Desfazer/Refazer (e o estado "por guardar") passam por AQUI —
    /// mesma política do Android (JNI). nullptr = comportamento antigo.
    void BindCommands(EditorCommands* commands) { m_commands = commands; }

    /// Liga o gestor de assets (M4): painel de assets + import + materiais.
    void BindAssets(va::AssetManager* assets, vr::SceneRenderer* renderer)
    {
        m_assets = assets;
        m_sceneRenderer = renderer;
    }

    /// Liga diagnósticos para a consola (5A.6).
    void BindDiagnostics(vd::DiagnosticsHub* diag) { m_diag = diag; }

    /// FASE1/P1.7: true se um campo NUMÉRICO (DragFloat/Vec3) está ativo
    /// neste frame — o runtime pede o teclado numérico ao SDL/Android.
    [[nodiscard]] static bool NumericFieldActive();
    /// P1.7: true se os tamanhos mudaram e é preciso gravar.
    [[nodiscard]] bool LayoutDirty() const { return m_layoutDirty; }
    /// P1.7: grava/carrega tamanhos de painel (Settings/layout.json).
    void SavePanelLayout(const std::string& projectRoot);
    void LoadPanelLayout(const std::string& projectRoot);
    /// P1.7: repõe a flag por frame (o Draw chama no início).
    static void ResetNumericField();

    /// Callback: o utilizador pediu importação (path relativo ao projeto).
    /// Implementado pela app (mostra file dialog ou importa de pasta).
    using ImportFn = bool (*)(void* user, const std::string& path);
    void SetImportCallback(void* user, ImportFn fn)
    {
        m_importUser = user;
        m_importFn = fn;
    }

    /// MARCO 6: layout por dimensões LÓGICAS da janela (pontos, não px
    /// da swapchain). Landscape é a experiência principal no telemóvel;
    /// portrait recorre a separadores para não tapar a viewport.
    void UpdateLayout(u32 logicalW, u32 logicalH)
    {
        if (logicalW >= 1100)
            m_ui.layout = EditorLayout::Desktop;
        else if (logicalW >= logicalH)
            m_ui.layout = EditorLayout::MobileLandscape;
        else
            m_ui.layout = EditorLayout::MobilePortrait;
    }

    /// Desenha tudo: toolbar, painéis (conforme layout), overlays.
    void Draw();

    [[nodiscard]] EditorUIState& UIState() { return m_ui; }

    // ---- MARCO 6: navegação da câmara exposta à toolbar/hook ---------
    /// Câmara orbital do runtime (para Foco/Reset; ligada pelo app).
    void BindCamera(vo::CameraController* cam) { m_camera = cam; }

    /// Ferramenta de navegação ativa (Orbit/Pan/Zoom). O hook lê-a a cada
    /// frame e empurra-a para o Runtime (SetCameraNavMode).
    [[nodiscard]] NavTool NavMode() const { return m_nav; }
    void SetNavMode(NavTool t) { m_nav = t; }

    /// Enquadrar o objeto selecionado (botão + atalho F).
    void FocusSelected();
    /// Voltar à vista inicial (botão + atalho Home).
    void ResetView();

    /// Instância de um asset na cena (chamado pelo drop na hierarquia/
    /// viewport): cria VObjects por node do modelo com VMeshRenderer.
    /// Devolve o ID do objeto raiz criado (ou inválido).
    [[nodiscard]] static vc::ObjectId InstantiateModelToScene(
        vs::SceneManager* scene, Editor* editor,
        const std::shared_ptr<va::ImportedModel>& model,
        const std::string& assetPath);

    // M7 FIX D: altura REAL da toolbar do layout corrente (medida no
    // último Draw; PlacePanel/Snap ancoram nela — antes era fixa 96 e os
    // painéis nasciam POR DENTRO da toolbar). PÚBLICO: o harness valida.
    [[nodiscard]] f32 ToolbarHeight() const { return m_toolbarHeight; }

private:
    void DrawToolbar();
    /// FASE 4 (bloco 4): overlay do MODO JOGO (substitui todos os
    /// painéis; a cena preenche o ecrã pela câmara da cena).
    void DrawPlayOverlay();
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
    // M6: posiciona uma janela de painel conforme o layout/safe-area
    void PlacePanel(const char* name, bool left, f32 w, f32 h);
    /// M6: separador Hierarquia/Inspector em portrait
    void DrawPortraitTabs();
    /// M9/FASE B: landscape mobile reorganizado — painéis laterais
    /// recolhíveis (rails nas bordas) + faixa inferior com tabs
    /// (Assets|Terminal) recolhível. Viewport central livre.
    void DrawLandscapeMobile();
    /// M7: SameLine com wrap automático (largura da janela corrente);
    /// items ficam sempre dentro do ecrã em qualquer DPI/orientação.
    /// nextW: largura estimada do PRÓXIMO item (para decidir a quebra).
    void SameLineWrap(f32 nextW);

    Editor* m_editor = nullptr;
    vs::SceneManager* m_scene = nullptr;
    EditorCommands* m_commands = nullptr; // ETAPA 1: undo/redo/save via comandos
    va::AssetManager* m_assets = nullptr;
    vr::SceneRenderer* m_sceneRenderer = nullptr;
    vd::DiagnosticsHub* m_diag = nullptr; // consola (5A.6)
    void* m_importUser = nullptr;
    ImportFn m_importFn = nullptr;
    EditorUIState m_ui{};
    char m_importPath[512] = "Assets/Imported/duas_caixas.glb";

    // FASE1/P0.3: scroll da hierarquia até à seleção (toque no viewport
    // com painel fora do ecrã). A flag compara a seleção com a última
    // conhecida no draw da hierarquia (cobrem-se clique E toque).
    bool m_scrollHierarchyToSelection = false;
    // começa em kInvalidObjectId "desconhecido": o 1º frame não faz
    // scroll (a cena abre com o arranque, não com uma seleção nova)
    vc::ObjectId m_lastSeenSelection{0xFFFF'FFFFu, 0u};
    bool m_lastSeenValid = false; // false => primeiro frame observado
    char m_consoleFilter[128] = "";
    int m_consoleMinSeverity = 0; // 0=tudo 1=aviso 2=erro
    bool m_consoleAutoScroll = true; // M7 FIX G: autoscroll do Terminal
    NavTool m_nav = NavTool::Orbit; // M6: ferramenta de navegação
    vo::CameraController* m_camera = nullptr; // M6: Foco/Reset
    f32 m_toolbarHeight = 96.0f; // M7 FIX D: altura medida da toolbar
    int m_bottomTab = -1; // M9/FASE B: -1 fechado; 0 Assets; 1 Terminal

    // FASE1/P1.7: painéis redimensionáveis POR ARRASTO com tamanho
    // GRAVADO (Settings/layout.json do projeto). Frações do ecrã =>
    // DPI/orientação-proof; clamp para o texto nunca cortar.
    float m_sidePanelFrac = 0.30f;   // largura painéis laterais (0.18..0.45)
    float m_bottomPanelFrac = 0.34f; // altura painel inferior (0.18..0.55)
    float m_desktopHierW = 290.0f;   // desktop: larguras em px (200..520)
    float m_desktopInspW = 320.0f;
    bool  m_layoutDirty = false;     // dirty => gravar no fim do frame

    // bloco 3: cache da lista de assets (varrimento de disco a cada
    // ~1.5 s, não por frame) + pré-visualização ativa (chave do asset)
    std::vector<AssetListEntry> m_assetList;
    f64 m_assetListTime = -100.0;
    std::string m_previewKey; // asset com a prévia aberta (imagem)


    /// P1.7: painel resizable (desktop) + sincronização da largura.
    void PlacePanelResizable(const char* name, bool left, f32 storedW,
                             f32 h, f32* outW);
};

} // namespace vygo::ved
