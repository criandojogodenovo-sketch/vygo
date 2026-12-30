// VYGO Engine — VEditor/EditorCommands.hpp
// ETAPA 1: camada de COMANDOS partilhada. Todas as ações do editor
// (criar/duplicar/apagar/renomear, undo/redo, gravar/abrir cena,
// seleção, foco, snap, dirty) vivem AQUI — em C++ puro, sem ImGui e
// sem JNI. A UI ImGui (desktop Windows/Linux) e a interface Android
// (Java Views -> JNI) chamam EXATAMENTE os mesmos comandos: nenhuma
// lógica de cena duplicada por plataforma. O núcleo (Editor/Scene)
// permanece UI-agnóstico; esta camada agrega Editor + SceneSerializer
// + ProjectManager numa fachada de comandos com estado de "por
// guardar" (dirty) — a marca "por guardar" da barra de topo Android.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"
#include "VEditor/Editor.hpp"
#include "VEditor/PlayMode.hpp"
#include "VEditor/ProjectManager.hpp"
#include "VEditor/SceneSerializer.hpp"

#include <optional>
#include <string>
#include <vector>

namespace vygo::vs { class SceneManager; }
namespace vygo::vo { class VObject; class CameraController; }
namespace vygo::va { class AssetManager; }

namespace vygo::ved
{

/// Categoria/definição de objeto do menu "+". ETAPA 3: catálogo
/// partilhado pelas três plataformas (mesmos nomes, mesma malha).
struct ObjectTypeDesc
{
    const char* id;        // id estável (serialização/telemetria)
    const char* name;      // nome exibido (pt)
    const char* category;  // "Vazio" | "3D" | "Câmara" | "Luzes"
    const char* mesh;      // "" = sem mesh; senão nome builtin
    bool isCamera = false; // adiciona VCamera e define ativa
    u8   lightType = 255;  // 255 = sem luz; 0 dir / 1 point / 2 spot
};

/// O catálogo completo (ordem do menu "+"). Definido no .cpp.
[[nodiscard]] const std::vector<ObjectTypeDesc>& ObjectTypeCatalog();

/// Procura um tipo por id ("sphere", "spot", ...); nullptr se inexistente.
[[nodiscard]] const ObjectTypeDesc* FindObjectType(const std::string& id);

/// Callbacks opcionais que a app regista (não pertencem ao núcleo).
struct CommandCallbacks
{
    /// Notifica "a cena mudou" (para a marca "por guardar" e o autosave).
    /// user é o ponteiro registado em SetCallbacks.
    void (*onSceneChanged)(void* user) = nullptr;
    void* user = nullptr;
};

/// Fachada de comandos do editor. SEM UI: nenhum include de ImGui
/// ou JNI aqui. Ciclo de vida: um por sessão de edição, Bind* antes
/// de qualquer comando.
class EditorCommands
{
public:
    EditorCommands() = default;
    VYGO_NON_COPYABLE(EditorCommands);

    // ------------------------------------------------------------ bind
    void BindScene(vs::SceneManager* scene)
    {
        m_scene = scene;
        m_play.BindScene(scene); // FASE 4: o play usa a MESMA cena
    }
    /// Liga o editor (e a cena dele, se ainda não ligada — defesa
    /// contra testes/integrações que só ligam o editor).
    void BindEditor(Editor* editor)
    {
        m_editor = editor;
        if (m_scene == nullptr && editor != nullptr)
        {
            m_scene = editor->Scene();
            m_play.BindScene(m_scene);
        }
    }
    void BindCamera(vo::CameraController* camera) { m_camera = camera; }
    /// P1 (ponteiro morto): o commands é o DONO PERSISTENTE do ProjectDesc.
    /// Copia o conteúdo para armazenamento próprio — nunca guarda o
    /// ponteiro do caller (o Android passava o endereço de um desc LOCAL
    /// da stack do ProcessCommand e o m_project ficava pendurado).
    void BindProject(const ProjectDesc* project);

    [[nodiscard]] vs::SceneManager* Scene() const { return m_scene; }
    [[nodiscard]] Editor* CoreEditor() const { return m_editor; }
    /// Projeto aberto (cópia interna do commands — válida enquanto o
    /// commands viver; nullptr se nenhum projeto ligado).
    [[nodiscard]] const ProjectDesc* Project() const { return m_project; }

    void SetCallbacks(void* user, void (*onSceneChanged)(void*))
    {
        m_cb.user = user;
        m_cb.onSceneChanged = onSceneChanged;
    }

    // -------------------------------------------------------- dirty/save
    /// True se há alterações por gravar (marca "por guardar").
    [[nodiscard]] bool Dirty() const { return m_dirty; }
    void MarkSaved() { m_dirty = false; }

    /// Grava a cena ativa no projeto (caminho relativo "Scenes/Main.vscene"
    /// resolvido por ProjectManager — nunca hardcoded). Devolve ok.
    bool SaveScene();

    /// FASE5/P5: autosave em background (WILL_ENTER_BACKGROUND no
    /// desktop, onPause no Android — o mesmo comando para as duas UIs).
    /// Parado: grava a cena viva e marca gravada (como sempre).
    /// A JOGAR: grava a cena de ANTES do play — o snapshot exato que o
    /// StopPlay repõe — NUNCA o estado simulado, e NÃO mexe no
    /// indicador de alterações (o autosave não é um "guardar" do
    /// utilizador; o Stop repõe a cena e o gravar normal segue depois).
    /// Sair da app durante o play deixa assim de perder o autosave.
    [[nodiscard]] bool BackgroundSave();

    /// Abre a cena ativa do projeto (substitui a corrente).
    bool LoadScene();

    /// Novo projeto em rootDir (cria estrutura + cena) e abre-o. O
    /// caller atualiza o ProjectDesc que mantém (via outDesc).
    [[nodiscard]] static ProjectError NewProject(const std::string& rootDir,
                                                 const std::string& name,
                                                 ProjectDesc* outDesc);

    /// Abre um projeto existente.
    [[nodiscard]] static ProjectError OpenProject(const std::string& rootDir,
                                                  ProjectDesc* outDesc);

    /// P2 (SAF): TROCA o projeto da sessão — grava o atual (se houver
    /// e estiver sujo), limpa a cena + undo/redo e abre o novo (cria
    /// se não existir, quando createIfMissing). Devolve ok e preenche
    /// outDesc. Camada PARTILHADA: Android (SAF) e desktop usam-no.
    /// onAssetsRebind (opcional): o caller religa a AssetManager à
    /// nova raiz (o commands não conhece o AssetManager).
    bool SwitchProject(const std::string& rootDir, const std::string& name,
                       bool createIfMissing, ProjectDesc* outDesc,
                       void (*onAssetsRebind)(void* user,
                                              const std::string& rootDir),
                       void* rebindUser = nullptr);

    /// FIX 8 (0 objectos no telemóvel): conteúdo de arranque de uma
    /// cena VAZIA — Cubo + Câmara + Luz. Camada PARTILHADA: usado pelo
    /// arranque do editor E pelo SwitchProject (novo projecto SAF já
    /// não abre com "0 objectos"). NÃO apaga cenas existentes: só se
    /// chama quando a cena carregada tem 0 objectos. Devolve o nº de
    /// objectos criados. onCamera (opcional): o caller activa a câmara
    /// no runtime (SetActiveCamera é do SceneManager; mantido aqui se
    /// ligado).
    u32 CreateStartupScene();

    /// C2 (importar => instanciar): cria os VObjects de um modelo
    /// importado na cena (hierarquia do modelo preservada, um
    /// VMeshRenderer por node com malha, apontando o assetPath).
    /// Camada PARTILHADA: Android (import SAF) e desktop (drop de
    /// asset) instanciam pelo MESMO código. Devolve o id da raiz
    /// criada (ou inválido). Requer BindScene + BindEditor.
    [[nodiscard]] vc::ObjectId InstantiateImportedModel(
        const std::string& assetPath,
        const std::vector<vc::math::Vec3>& nodePositions,
        const std::vector<vc::math::Quat>& nodeRotations,
        const std::vector<vc::math::Vec3>& nodeScales,
        const std::vector<std::string>& nodeNames,
        const std::vector<std::vector<usize>>& nodeChildren,
        const std::vector<usize>& rootNodes,
        const std::vector<u8>& nodeHasMesh);

    // ------------------------------------------------------- objetos
    /// ETAPA 3: cria por TIPO do catálogo ("sphere", "camera",
    /// "spot"...). Devolve o id (ou inválido). Registra undo.
    [[nodiscard]] vc::ObjectId CreateObjectByType(const std::string& typeId);

    /// Compatibilidade: cria com mesh builtin ("cube"/"capsule"/"").
    [[nodiscard]] vc::ObjectId CreateObjectWithMesh(const std::string& name,
                                                    const std::string& meshName);

    /// Cria filho do selecionado (ou raiz).
    [[nodiscard]] vc::ObjectId CreateChild(const std::string& name);

    /// Duplica o selecionado (subárvore) — com undo estrutural.
    [[nodiscard]] vc::ObjectId DuplicateSelected();

    /// Apaga o selecionado — com undo estrutural.
    EditorResult DeleteSelected();

    /// Renomeia o selecionado.
    EditorResult RenameSelected(const std::string& newName);

    // ------------------------------------------------------- seleção
    [[nodiscard]] vo::VObject* Select(vc::ObjectId id);
    void ClearSelection();
    [[nodiscard]] vo::VObject* Selected() const;
    /// Seleção por TOQUE na viewport: raio -> PickObject -> Select.
    /// Devolve o objeto selecionado (ou nullptr).
    [[nodiscard]] vo::VObject* PickAndSelect(const Ray& ray);

    // ------------------------------------------------------- undo/redo
    /// Undo estrutural primeiro; transformações como fallback (mesma
    /// política do atalho Ctrl+Z desktop). Devolve o id afetado.
    [[nodiscard]] vc::ObjectId Undo();
    [[nodiscard]] vc::ObjectId Redo();
    [[nodiscard]] bool CanUndo() const;
    [[nodiscard]] bool CanRedo() const;

    // ------------------------------------------------------- câmara
    /// Enquadrar o seleccionado (botão Foco / tecla F).
    void FocusSelected();
    /// Vista inicial (botão Vista / Home).
    void ResetView();

    // ------------------------------------------------------- modo play (FASE 4)
    /// Fachada única para as DUAS UIs (ImGui e Android Views). O play
    /// nunca marca a cena como "por guardar": o Stop repõe a cena
    /// exacta do snapshot feito no EnterPlay.
    [[nodiscard]] bool EnterPlay();
    void PausePlay();
    void ResumePlay();
    void StopPlay();
    [[nodiscard]] PlayState PlayStateNow() const
    {
        return m_play.State();
    }
    [[nodiscard]] bool IsPlaying() const
    {
        return m_play.IsActive();
    }
    /// Avança a simulação (hook do editor chama por frame com o dt).
    void TickPlay(f32 dt) { m_play.Tick(dt); }
    /// Acesso aos providers do play (extensões de malha / triângulos).
    [[nodiscard]] PlayMode& CorePlayMode() { return m_play; }

    // ------------------------------------------------------- estado
    void SetTool(Tool t);
    void SetSpace(GizmoSpace s);
    void SetTouchMode(bool on);
    [[nodiscard]] const EditorState& State() const;
    [[nodiscard]] Editor::SnapSettings& SnapMut();

    /// Raio do objeto (para FocusSelected com bounds reais). Replica o
    /// provider registado no Editor.
    void SetMeshHalfExtentsProvider(void* user, Editor::MeshHalfExtentsFn fn);

private:
    void NotifyChanged();

    vs::SceneManager*       m_scene = nullptr;
    Editor*                 m_editor = nullptr;
    vo::CameraController*   m_camera = nullptr;
    PlayMode                m_play; // FASE 4 (bloco 4)
    // P1: cópia PROFUNDA detida pelo commands — o ponteiro passa a ser
    // sempre &m_ownedProject (ou nullptr). O caller nunca precisa de
    // manter o ProjectDesc vivo.
    std::optional<ProjectDesc> m_ownedProject;
    const ProjectDesc*      m_project = nullptr; // == &m_ownedProject
    CommandCallbacks        m_cb;
    bool                    m_dirty = false;
};

} // namespace vygo::ved
