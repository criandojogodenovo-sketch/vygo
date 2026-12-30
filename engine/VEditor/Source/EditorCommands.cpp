// VYGO Engine — VEditor/Source/EditorCommands.cpp
// ETAPA 1: implementação da camada de comandos (ver header). Ponto
// único onde "ações do editor" acontecem; ImGui e JNI só chamam isto.

#include "VEditor/EditorCommands.hpp"

#include <cstdio>

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp"

#include <algorithm>

namespace vygo::ved
{

using vygo::vo::VObject;

// ------------------------------------------------------------- catálogo

const std::vector<ObjectTypeDesc>& ObjectTypeCatalog()
{
    // ETAPA 3 — catálogo por categorias, partilhado pelas plataformas.
    // mesh: nomes builtin registados no SceneRenderer (Geometry.cpp).
    static const std::vector<ObjectTypeDesc> catalog = {
        // Vazio
        {"empty",   "Vazio",       "Vazio",  "",          false, 255},
        // 3D
        {"cube",    "Cubo",        "3D",     "cube",      false, 255},
        {"sphere",  "Esfera",      "3D",     "sphere",    false, 255},
        {"capsule", "Cápsula",     "3D",     "capsule",   false, 255},
        {"plane",   "Plano",       "3D",     "plane",     false, 255},
        {"cylinder","Cilindro",    "3D",     "cylinder",  false, 255},
        {"cone",    "Cone",        "3D",     "cone",      false, 255},
        {"torus",   "Torus",       "3D",     "torus",     false, 255},
        // Câmara
        {"camera",  "Câmara",      "Câmara", "",          true,  255},
        // Luzes (tipo VLight: 0 dir / 1 point / 2 spot)
        {"light_dir",  "Direccional", "Luzes", "", false, 0},
        {"light_point","Pontual",     "Luzes", "", false, 1},
        {"light_spot", "Foco (spot)", "Luzes", "", false, 2},
    };
    return catalog;
}

const ObjectTypeDesc* FindObjectType(const std::string& id)
{
    for (const ObjectTypeDesc& t : ObjectTypeCatalog())
        if (id == t.id) return &t;
    return nullptr;
}

// --------------------------------------------------------------- helpers

namespace
{

/// Meia-largura local aproximada das meshes builtin (picking/foco com
/// AABB real; valores idênticos aos usados pelo provider do editor).
vc::math::Vec3 BuiltinHalfExtents(const std::string& mesh)
{
    if (mesh == "capsule")   return {0.25f, 0.5f, 0.25f};
    if (mesh == "plane")     return {0.5f, 0.02f, 0.5f};
    if (mesh == "torus")     return {0.55f, 0.15f, 0.55f};
    if (mesh == "cone")      return {0.5f, 0.5f, 0.5f};
    if (mesh == "cylinder")  return {0.5f, 0.5f, 0.5f};
    if (mesh == "sphere")    return {0.5f, 0.5f, 0.5f};
    return {0.5f, 0.5f, 0.5f}; // cube e desconhecidos
}

} // namespace

// ------------------------------------------------------------ dirty/save

void EditorCommands::BindProject(const ProjectDesc* project)
{
    // P1 (ponteiro morto): copiar para armazenamento PRÓPRIO. Antes o
    // m_project apontava para o ProjectDesc do caller — o JNI Android
    // passava &desc (local da stack de ProcessCommand) e qualquer uso
    // posterior (SaveScene/BuildSnapshot) era uso-após-retorno.
    if (project == nullptr)
    {
        m_ownedProject.reset();
        m_project = nullptr;
        return;
    }
    m_ownedProject = *project; // cópia profunda (strings + cenas)
    m_project = &m_ownedProject.value();
}

void EditorCommands::NotifyChanged()
{
    m_dirty = true;
    if (m_cb.onSceneChanged != nullptr) m_cb.onSceneChanged(m_cb.user);
}

bool EditorCommands::SaveScene()
{
    if (m_scene == nullptr || m_project == nullptr) return false;
    const std::string scenePath =
        ProjectManager::ResolvePath(*m_project, "Scenes/Main.vscene");
    const SerializeError err = SceneSerializer::Save(*m_scene, scenePath);
    if (err.ok) MarkSaved();
    return err.ok;
}

bool EditorCommands::BackgroundSave()
{
    if (m_scene == nullptr || m_project == nullptr) return false;
    // FASE5/P5: a jogar, grava o snapshot PRÉ-PLAY byte a byte (a MESMA
    // string que o StopPlay repõe) — nunca o estado simulado — e
    // PRESERVA o indicador de alterações (sem MarkSaved).
    if (m_play.IsActive() && !m_play.Snapshot().empty())
    {
        const std::string scenePath =
            ProjectManager::ResolvePath(*m_project, "Scenes/Main.vscene");
        return SceneSerializer::SaveRaw(m_play.Snapshot(), scenePath).ok;
    }
    // parado (ou play sem snapshot, que não devia acontecer): como
    // sempre — grava a cena viva e marca gravada
    return SaveScene();
}

bool EditorCommands::LoadScene()
{
    if (m_scene == nullptr || m_project == nullptr) return false;
    const std::string scenePath =
        ProjectManager::ResolvePath(*m_project, "Scenes/Main.vscene");
    SerializeStats stats;
    const SerializeError err = SceneSerializer::Load(*m_scene, scenePath,
                                                     &stats);
    if (err.ok) MarkSaved(); // recém-carregada = sincronizada com o disco
    return err.ok;
}

ProjectError EditorCommands::NewProject(const std::string& rootDir,
                                        const std::string& name,
                                        ProjectDesc* outDesc)
{
    return ProjectManager::Create(rootDir, name, outDesc);
}

ProjectError EditorCommands::OpenProject(const std::string& rootDir,
                                         ProjectDesc* outDesc)
{
    return ProjectManager::Open(rootDir, outDesc);
}

bool EditorCommands::SwitchProject(const std::string& rootDir,
                                   const std::string& name,
                                   bool createIfMissing,
                                   ProjectDesc* outDesc,
                                   void (*onAssetsRebind)(void*,
                                                          const std::string&),
                                   void* rebindUser)
{
    if (m_scene == nullptr) return false;
    // FASE 4 (bloco 4): nunca trocar de projeto A MEIO do play — o
    // snapshot pertence à cena anterior. Pára e repõe primeiro.
    if (m_play.IsActive()) m_play.StopPlay();

    // 1. gravar o projeto atual (autosave da troca — nada se perde)
    if (m_project != nullptr && m_dirty) SaveScene();

    // 2. abrir/criar o novo
    ProjectDesc desc;
    ProjectError e = ProjectManager::Open(rootDir, &desc);
    if (!e.ok)
    {
        if (!createIfMissing) return false;
        e = ProjectManager::Create(rootDir, name, &desc);
        if (!e.ok) return false;
    }

    // 3. repor a sessão: cena limpa + undo/redo inválidos (referenciam
    // objectos que deixaram de existir) e cena do NOVO projeto carregada
    if (m_editor != nullptr) m_editor->ResetForScene();
    else m_scene->Clear();
    m_scene->SetName(desc.activeScene.empty() ? "Main" : desc.activeScene);

    // 4. ligar o novo projeto e recarregar (cena inicial vazia se novo).
    // P1: o commands é o DONO do desc — copia para m_ownedProject e o
    // m_project passa a apontar para lá (SEM tempo de vida do caller).
    // outDesc (opcional) continua a receber uma CÓPIA para o caller
    // ler o resultado — o caller não precisa de o manter vivo.
    if (outDesc != nullptr) *outDesc = desc;
    BindProject(&desc);
    const bool loaded = LoadScene();

    // FIX 8 (0 objectos): projecto NOVO => cena vazia => conteúdo de
    // arranque (Cubo + Câmara + Luz) pela MESMA via do arranque do
    // editor. Cenas existentes NÃO são tocadas (loaded com objectos).
    u32 startupCreated = 0;
    if (m_scene->ObjectCount() == 0)
    {
        startupCreated = CreateStartupScene();
        NotifyChanged(); // arranque = alteração por gravar
    }
    MarkSaved();

    // 5. caller religa a AssetManager à nova raiz (fora daqui: o
    // commands não conhece o AssetManager — separação de camadas)
    if (onAssetsRebind != nullptr)
        onAssetsRebind(rebindUser, rootDir);

    std::printf("[VYGO] SwitchProject: %s (%s%u obj arranque)\n",
                rootDir.c_str(),
                loaded ? "cena carregada; " : "cena vazia/nova; ",
                startupCreated);
    return true;
}

// --------------------------------------------- C2: instanciar importado

vc::ObjectId EditorCommands::InstantiateImportedModel(
    const std::string& assetPath,
    const std::vector<vc::math::Vec3>& nodePositions,
    const std::vector<vc::math::Quat>& nodeRotations,
    const std::vector<vc::math::Vec3>& nodeScales,
    const std::vector<std::string>& nodeNames,
    const std::vector<std::vector<usize>>& nodeChildren,
    const std::vector<usize>& rootNodes,
    const std::vector<u8>& nodeHasMesh)
{
    if (m_scene == nullptr || m_editor == nullptr) return vc::kInvalidObjectId;
    const usize n = nodePositions.size();
    if (n == 0 || nodeRotations.size() != n || nodeScales.size() != n)
        return vc::kInvalidObjectId;

    // cria VObjects por node (pré-ordem: pais primeiro, como o drop do
    // desktop — EditorUI::InstantiateModelToScene; a lógica vive AGORA
    // na camada partilhada para Android e desktop instanciarem igual)
    std::vector<vc::ObjectId> created(n, vc::kInvalidObjectId);
    for (usize ni = 0; ni < n; ++ni)
    {
        const std::string name = (ni < nodeNames.size() && !nodeNames[ni].empty())
            ? nodeNames[ni] : "Node";
        const vc::ObjectId id = m_scene->CreateObject(name);
        created[ni] = id;
        if (vo::VObject* obj = m_scene->Find(id))
        {
            auto* t = obj->GetTransform();
            t->position = nodePositions[ni];
            t->rotation = nodeRotations[ni];
            t->scale = nodeScales[ni];
            if (ni < nodeHasMesh.size() && nodeHasMesh[ni] != 0)
            {
                auto* mr = obj->AddComponent<vo::VMeshRenderer>();
                if (mr != nullptr) mr->meshName = assetPath;
            }
        }
    }
    // relações pai/filho
    for (usize ni = 0; ni < n && ni < nodeChildren.size(); ++ni)
        for (usize ci : nodeChildren[ni])
            if (ci < created.size())
                m_scene->SetParent(created[ci], created[ni]);

    // seleccionar a primeira raiz
    vc::ObjectId rootId = vc::kInvalidObjectId;
    if (!rootNodes.empty() && rootNodes[0] < created.size())
        rootId = created[rootNodes[0]];
    if (rootId != vc::kInvalidObjectId) m_editor->Select(rootId);
    NotifyChanged();
    return rootId;
}

u32 EditorCommands::CreateStartupScene()
{
    if (m_scene == nullptr) return 0;
    u32 created = 0;

    // Cubo (com malha — cria via editor para undo consistente)
    const vc::ObjectId cubeId = (m_editor != nullptr)
        ? m_editor->CreateObjectWithMesh("Cubo", "cube")
        : vc::kInvalidObjectId;
    if (cubeId != vc::kInvalidObjectId)
    {
        ++created;
        if (vo::VObject* cube = m_scene->Find(cubeId))
            cube->GetTransform()->position = {0.0f, 0.5f, 0.0f};
    }
    else // sem editor ligado (testes): via SceneManager directo
    {
        const vc::ObjectId id = m_scene->CreateObject("Cubo");
        if (vo::VObject* cube = m_scene->Find(id))
        {
            auto* mr = cube->AddComponent<vo::VMeshRenderer>();
            if (mr != nullptr) mr->meshName = "cube";
            cube->GetTransform()->position = {0.0f, 0.5f, 0.0f};
            ++created;
        }
    }

    // Câmara
    const vc::ObjectId camId = m_scene->CreateObject("MainCamera");
    if (vo::VObject* cam = m_scene->Find(camId))
    {
        auto* c = cam->AddComponent<vo::VCamera>();
        if (c != nullptr) c->fovYDegrees = 60.0f;
        cam->GetTransform()->position = {0.0f, 2.0f, 5.0f};
        m_scene->SetActiveCamera(camId);
        ++created;
    }

    // Luz direccional (Sol — PBR)
    const vc::ObjectId sunId = m_scene->CreateObject("Sun");
    if (vo::VObject* sun = m_scene->Find(sunId))
    {
        auto* l = sun->AddComponent<vo::VLight>();
        if (l != nullptr)
        {
            l->type = 0; // directional
            l->intensity = 1.1f;
            l->localDirection = {0.45f, -0.8f, -0.4f};
        }
        ++created;
    }
    return created;
}

// --------------------------------------------------------------- objetos

vc::ObjectId EditorCommands::CreateObjectByType(const std::string& typeId)
{
    const ObjectTypeDesc* type = FindObjectType(typeId);
    if (type == nullptr || m_editor == nullptr || m_scene == nullptr)
        return vc::kInvalidObjectId;

    // undo estrutural do núcleo (Create/Delete/Reparent tracked)
    const vc::ObjectId id = m_editor->CreateObjectTracked(type->name);
    if (id == vc::kInvalidObjectId) return id;

    if (VObject* obj = m_scene->Find(id))
    {
        obj->GetTransform(); // garante transform
        if (type->mesh[0] != '\0')
            obj->AddComponent<vygo::vo::VMeshRenderer>()->meshName = type->mesh;
        if (type->isCamera)
        {
            obj->AddComponent<vygo::vo::VCamera>();
            m_scene->SetActiveCamera(id);
        }
        if (type->lightType != 255)
        {
            auto* light = obj->AddComponent<vygo::vo::VLight>();
            if (light != nullptr)
            {
                light->type = type->lightType;
                if (type->lightType == 2)
                {
                    // spot: aponta para baixo por omissão (cone visível)
                    light->localDirection = {0.0f, -1.0f, 0.0f};
                    light->range = 12.0f;
                }
            }
        }
    }
    NotifyChanged();
    return id;
}

vc::ObjectId EditorCommands::CreateObjectWithMesh(const std::string& name,
                                                  const std::string& meshName)
{
    if (m_editor == nullptr) return vc::kInvalidObjectId;
    const vc::ObjectId id = m_editor->CreateObjectTracked(name);
    if (id == vc::kInvalidObjectId) return id;
    if (m_scene != nullptr)
    {
        if (VObject* obj = m_scene->Find(id))
        {
            obj->GetTransform();
            if (!meshName.empty())
                obj->AddComponent<vygo::vo::VMeshRenderer>()->meshName = meshName;
        }
    }
    NotifyChanged();
    return id;
}

vc::ObjectId EditorCommands::CreateChild(const std::string& name)
{
    if (m_editor == nullptr) return vc::kInvalidObjectId;
    // CreateChild SEM mesh forçada (o pai define o contexto); undo via
    // CreateObjectTracked quando é raiz, senão snapshot manual simples.
    const vc::ObjectId id = m_editor->CreateChild(name);
    if (id != vc::kInvalidObjectId) NotifyChanged();
    return id;
}

vc::ObjectId EditorCommands::DuplicateSelected()
{
    if (m_editor == nullptr) return vc::kInvalidObjectId;
    const vc::ObjectId id = m_editor->DuplicateSelected();
    if (id != vc::kInvalidObjectId) NotifyChanged();
    return id;
}

EditorResult EditorCommands::DeleteSelected()
{
    if (m_editor == nullptr) return EditorResult::InvalidArgument;
    const EditorResult r = m_editor->DeleteSelectedTracked();
    if (r == EditorResult::Ok) NotifyChanged();
    return r;
}

EditorResult EditorCommands::RenameSelected(const std::string& newName)
{
    if (m_editor == nullptr) return EditorResult::InvalidArgument;
    const EditorResult r = m_editor->RenameSelected(newName);
    if (r == EditorResult::Ok) NotifyChanged();
    return r;
}

// --------------------------------------------------------------- seleção

VObject* EditorCommands::Select(vc::ObjectId id)
{
    return (m_editor != nullptr) ? m_editor->Select(id) : nullptr;
}

void EditorCommands::ClearSelection()
{
    if (m_editor != nullptr) m_editor->ClearSelection();
}

VObject* EditorCommands::Selected() const
{
    return (m_editor != nullptr) ? m_editor->Selected() : nullptr;
}

VObject* EditorCommands::PickAndSelect(const Ray& ray)
{
    if (m_editor == nullptr) return nullptr;
    const vc::ObjectId hit = m_editor->PickObject(ray);
    if (hit == vc::kInvalidObjectId) return nullptr;
    return m_editor->Select(hit);
}

// -------------------------------------------------------------- undo/redo

vc::ObjectId EditorCommands::Undo()
{
    if (m_editor == nullptr) return vc::kInvalidObjectId;
    // política desktop preservada: estrutural primeiro, transform como
    // fallback (mesma ordem do Ctrl+Z no hook do ImGui)
    vc::ObjectId affected = vc::kInvalidObjectId;
    if (m_editor->UndoStruct() == 0)
        affected = m_editor->Undo();
    NotifyChanged();
    return affected;
}

vc::ObjectId EditorCommands::Redo()
{
    if (m_editor == nullptr) return vc::kInvalidObjectId;
    vc::ObjectId affected = vc::kInvalidObjectId;
    if (m_editor->RedoStruct() == 0)
        affected = m_editor->Redo();
    NotifyChanged();
    return affected;
}

bool EditorCommands::CanUndo() const
{
    return m_editor != nullptr && m_editor->CanUndo();
}

bool EditorCommands::CanRedo() const
{
    return m_editor != nullptr && m_editor->CanRedo();
}

// ---------------------------------------------------------------- câmara

void EditorCommands::FocusSelected()
{
    if (m_camera == nullptr || m_editor == nullptr) return;
    VObject* sel = m_editor->Selected();
    if (sel == nullptr) return;

    // AABB real do objeto (mesma matemática do FocusSelected da UI
    // ImGui — agora num único sítio, partilhado com o Android).
    const vc::math::Mat4 m = sel->WorldMatrix();
    const vc::math::Vec4 c4 = m * vc::math::Vec4(0, 0, 0, 1);
    const vc::math::Vec3 c{c4.x, c4.y, c4.z};
    vc::math::Vec3 half{0.5f, 0.5f, 0.5f};
    if (const auto* mr = sel->FindComponent<vygo::vo::VMeshRenderer>())
    {
        const vc::math::Vec3 he =
            m_editor->MeshHalfExtentsFor(mr->meshName);
        if (he.x > 0.0f && he.y > 0.0f && he.z > 0.0f) half = he;
    }
    else
    {
        // câmara/luz: sem mesh — raio simbólico pequeno
        half = {0.35f, 0.35f, 0.35f};
    }
    vc::math::Vec3 mn{1e9f, 1e9f, 1e9f}, mx{-1e9f, -1e9f, -1e9f};
    for (int corner = 0; corner < 8; ++corner)
    {
        const vc::math::Vec4 p = m * vc::math::Vec4(
            (corner & 1) ? half.x : -half.x,
            (corner & 2) ? half.y : -half.y,
            (corner & 4) ? half.z : -half.z, 1.0f);
        mn.x = std::min(mn.x, p.x); mx.x = std::max(mx.x, p.x);
        mn.y = std::min(mn.y, p.y); mx.y = std::max(mx.y, p.y);
        mn.z = std::min(mn.z, p.z); mx.z = std::max(mx.z, p.z);
    }
    const vc::math::Vec3 ext = (mx - mn) * 0.5f;
    const f32 radius = std::max({ext.x, ext.y, ext.z, 0.1f});
    m_camera->FocusOn(c, radius * 1.4f);
}

void EditorCommands::ResetView()
{
    if (m_camera != nullptr) m_camera->ResetView();
}

// ----------------------------------------------------------------- estado

void EditorCommands::SetTool(Tool t)
{
    if (m_editor != nullptr) m_editor->SetTool(t);
}

void EditorCommands::SetSpace(GizmoSpace s)
{
    if (m_editor != nullptr) m_editor->SetSpace(s);
}

void EditorCommands::SetTouchMode(bool on)
{
    if (m_editor != nullptr) m_editor->SetTouchMode(on);
}

const EditorState& EditorCommands::State() const
{
    static const EditorState kEmpty{};
    return (m_editor != nullptr) ? m_editor->State() : kEmpty;
}

Editor::SnapSettings& EditorCommands::SnapMut()
{
    static Editor::SnapSettings kSnapDefault{};
    return (m_editor != nullptr) ? m_editor->SnapMut() : kSnapDefault;
}

void EditorCommands::SetMeshHalfExtentsProvider(
    void* user, Editor::MeshHalfExtentsFn fn)
{
    if (m_editor != nullptr) m_editor->SetMeshHalfExtentsProvider(user, fn);
}

// --------------------------------------------- FASE 4 (bloco 4): modo play
// Fachada única para ImGui (desktop) e JNI (Android). O play NUNCA marca
// a cena por guardar: as mutações da física não passam por NotifyChanged
// e o StopPlay repõe a cena EXACTA do snapshot.

bool EditorCommands::EnterPlay()
{
    m_play.BindScene(m_scene);
    return m_play.EnterPlay();
}

void EditorCommands::PausePlay()   { m_play.PausePlay(); }
void EditorCommands::ResumePlay()  { m_play.ResumePlay(); }
void EditorCommands::StopPlay()
{
    m_play.StopPlay();
    // Os objectos do restauro têm ids NOVOS (o pool recicla) — o
    // histórico de undo referenciava os antigos (aplicar undo de
    // criar/apagar recriaria objectos duplicados na cena reposta).
    // Decisão documentada: o Stop repõe a cena, não a história.
    if (m_editor != nullptr) m_editor->ResetForScene();
}

} // namespace vygo::ved
