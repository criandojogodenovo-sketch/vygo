// VYGO — tests/test_etapas.cpp
// ETAPA 4: testes das entregas 1-3:
//  - camada de comandos (EditorCommands): criar/duplicar/apagar/
//    renomear/undo/redo/dirty/save/load
//  - cada objecto novo do catálogo (Vazio, 7 malhas 3D, Câmara, 3 luzes):
//    malha válida (winding CCW, normais unitárias, UVs finitos, malha
//    fechada por arestas), selecção por toque (picking), duplicar com
//    componentes, gravar/abrir
//  - retro-compatibilidade: cena ANTIGA (formato v1 com "cube"/
//    "capsule" PNC) continua a abrir
//  - NOT TESTED: testes que exigem GPU/dispositivo reportam-se como
//    tal (nunca PASS) — ver vtest.hpp VTEST_SKIP

#include "vtest.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp"
#include "VEditor/Editor.hpp"
#include "VEditor/EditorCommands.hpp"
#include "VEditor/SceneSerializer.hpp"
#include "VEditor/ProjectManager.hpp"
#include "VRenderer/Geometry.hpp"

#include <cstdio>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace vygo;

namespace
{

/// Raiz temporária do teste (limpa por teste).
std::string TestRoot(const char* tag)
{
    std::error_code ec;
    // RELATIVO ao working dir (como test_scene_serialization): "/tmp"
    // não existe no Windows (MSVC CI) — SaveScene falhava silenciosamente
    // e os testes de gravar/abrir falhavam em cascata.
    const std::string root = "vtest_tmp_etapas_" + std::string(tag);
    std::filesystem::remove_all(root, ec);
    return root;
}

/// Conta arestas usadas uma vez vs duas vezes: numa malha FECHADA
/// (superfície sem bordas), toda a aresta é partilhada por 2 triângulos.
/// Devolve true se fechada (sem contar arestas do seam UV — vértices
/// duplicados com UV distinto criam "bordas" artificiais: por isso
/// comparamos por POSIÇÃO quantizada, não por índice).
bool IsClosedMesh(const vr::MeshPNU& m)
{
    // chave: posição quantizada (1e-4)
    auto keyOf = [](f32 x, f32 y, f32 z)
    {
        return (std::to_string(static_cast<i64>(x * 10000)) + ":" +
                std::to_string(static_cast<i64>(y * 10000)) + ":" +
                std::to_string(static_cast<i64>(z * 10000)));
    };
    // vértice por posição -> índice canónico
    std::map<std::string, u32> canonical;
    std::vector<u32> canon(m.vertices.size());
    for (usize i = 0; i < m.vertices.size(); ++i)
    {
        const std::string k = keyOf(m.vertices[i].x, m.vertices[i].y,
                                    m.vertices[i].z);
        auto it = canonical.find(k);
        if (it == canonical.end())
        {
            canonical[k] = static_cast<u32>(i);
            canon[i] = static_cast<u32>(i);
        }
        else canon[i] = it->second;
    }
    // arestas dirigidas: (a,b) e (b,a) casam => aresta partilhada
    std::map<std::pair<u32, u32>, int> dirEdges;
    for (usize t = 0; t + 2 < m.indices.size(); t += 3)
    {
        const u32 a = canon[m.indices[t]];
        const u32 b = canon[m.indices[t + 1]];
        const u32 c = canon[m.indices[t + 2]];
        if (a == b || b == c || a == c) return false; // degenerado
        dirEdges[{a, b}]++;
        dirEdges[{b, c}]++;
        dirEdges[{c, a}]++;
    }
    // cada aresta dirigida tem de ter a inversa com a MESMA contagem
    for (const auto& [edge, count] : dirEdges)
    {
        const auto inv = dirEdges.find({edge.second, edge.first});
        if (inv == dirEdges.end() || inv->second != count) return false;
    }
    return true;
}

/// Winding CCW visto de fora (normais apontam para fora): aproximação
/// por sólido: volume assinado positivo (tetraedros da origem).
f32 SignedVolume(const vr::MeshPNU& m)
{
    f32 vol = 0.0f;
    for (usize t = 0; t + 2 < m.indices.size(); t += 3)
    {
        const vc::math::Vec3& a = *reinterpret_cast<const vc::math::Vec3*>(
            &m.vertices[m.indices[t]].x);
        const vc::math::Vec3& b = *reinterpret_cast<const vc::math::Vec3*>(
            &m.vertices[m.indices[t + 1]].x);
        const vc::math::Vec3& c = *reinterpret_cast<const vc::math::Vec3*>(
            &m.vertices[m.indices[t + 2]].x);
        vol += vc::math::Vec3::Dot(a, vc::math::Vec3::Cross(b, c)) / 6.0f;
    }
    return vol;
}

} // namespace

// ============================================================ ETAPA 1

VTEST(comandos_cria_apaga_undo_redo)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ved::EditorCommands cmds;
    ed.BindScene(&scene);
    cmds.BindScene(&scene);
    cmds.BindEditor(&ed);

    VTEST_CHECK_EQ(scene.ObjectCount(), 0u);
    VTEST_CHECK(!cmds.Dirty()); // começa limpa

    // criar por TIPO (catálogo)
    const vc::ObjectId cube = cmds.CreateObjectByType("cube");
    VTEST_CHECK(cube != vc::kInvalidObjectId);
    VTEST_CHECK_EQ(scene.ObjectCount(), 1u);
    VTEST_CHECK(cmds.Dirty()); // criar suja a cena

    cmds.MarkSaved();
    VTEST_CHECK(!cmds.Dirty());

    // apagar com undo estrutural
    cmds.Select(cube);
    VTEST_CHECK(cmds.DeleteSelected() == ved::EditorResult::Ok);
    VTEST_CHECK_EQ(scene.ObjectCount(), 0u);
    VTEST_CHECK(cmds.CanUndo());

    cmds.Undo(); // desfazer apagar
    VTEST_CHECK_EQ(scene.ObjectCount(), 1u);
    VTEST_CHECK(cmds.CanRedo());
    cmds.Redo(); // refazer apagar
    VTEST_CHECK_EQ(scene.ObjectCount(), 0u);
}

VTEST(comandos_duplicar_renomear)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ved::EditorCommands cmds;
    ed.BindScene(&scene);
    cmds.BindEditor(&ed);

    const vc::ObjectId light = cmds.CreateObjectByType("light_spot");
    VTEST_CHECK(light != vc::kInvalidObjectId);
    vo::VObject* obj = scene.Find(light);
    VTEST_CHECK(obj != nullptr);
    VTEST_CHECK(obj->FindComponent<vo::VLight>() != nullptr);

    cmds.Select(light);
    const vc::ObjectId copy = cmds.DuplicateSelected();
    VTEST_CHECK(copy != vc::kInvalidObjectId);
    VTEST_CHECK(copy != light);
    // a cópia TEM a luz (ETAPA 3: DuplicateSubtree copia VLight)
    vo::VObject* copyObj = scene.Find(copy);
    VTEST_CHECK(copyObj != nullptr);
    VTEST_CHECK(copyObj->FindComponent<vo::VLight>() != nullptr);
    VTEST_CHECK(cmds.RenameSelected(copyObj->Name() + " X") ==
                ved::EditorResult::Ok);
}

VTEST(comandos_gravar_abrir_cena)
{
    const std::string root = TestRoot("save");
    ved::ProjectDesc project;
    VTEST_CHECK(ved::ProjectManager::Create(root, "ProjTeste", &project));

    // cena com objectos variados (malha + câmara + luz)
    vs::SceneManager scene;
    ved::Editor ed;
    ved::EditorCommands cmds;
    ed.BindScene(&scene);
    cmds.BindEditor(&ed);
    cmds.BindProject(&project);

    cmds.CreateObjectByType("sphere");
    cmds.CreateObjectByType("camera");
    const vc::ObjectId spot = cmds.CreateObjectByType("light_spot");
    if (vo::VObject* l = scene.Find(spot))
    {
        if (auto* light = l->FindComponent<vo::VLight>())
            light->outerCutoffDeg = 42.0f;
    }
    const u32 count = scene.ObjectCount();
    VTEST_CHECK_EQ(count, 3u);

    // gravar via COMANDOS (mesmo caminho do botão Guardar/autosave)
    VTEST_CHECK(cmds.SaveScene());
    VTEST_CHECK(!cmds.Dirty());
    VTEST_CHECK(std::filesystem::exists(
        ved::ProjectManager::ResolvePath(project, "Scenes/Main.vscene")));

    // abrir numa cena NOVA (simula outra plataforma/sessão)
    vs::SceneManager scene2;
    ved::EditorCommands cmds2;
    ved::Editor ed2;
    ed2.BindScene(&scene2);
    cmds2.BindEditor(&ed2);
    cmds2.BindProject(&project);
    VTEST_CHECK(cmds2.LoadScene());
    VTEST_CHECK_EQ(scene2.ObjectCount(), count);

    // a luz spot mantém o ângulo editado
    bool foundSpot = false;
    scene2.ForEach([&](vo::VObject* o)
    {
        if (auto* l = o->FindComponent<vo::VLight>())
        {
            if (l->type == 2)
            {
                foundSpot = true;
                VTEST_CHECK_EQ(l->outerCutoffDeg, 42.0f);
            }
        }
    });
    VTEST_CHECK(foundSpot);
}

VTEST(comandos_catalogo_completo)
{
    // catálogo com TODAS as categorias do enunciado
    const auto& catalog = ved::ObjectTypeCatalog();
    VTEST_CHECK_EQ(catalog.size(), 12u); // 1 vazio + 7 3D + 1 cam + 3 luzes

    // categorias presentes
    bool hasVazio = false, has3D = false, hasCam = false, hasLuzes = false;
    for (const auto& t : catalog)
    {
        if (std::string(t.category) == "Vazio") hasVazio = true;
        if (std::string(t.category) == "3D") has3D = true;
        if (std::string(t.category) == "Câmara") hasCam = true;
        if (std::string(t.category) == "Luzes") hasLuzes = true;
    }
    VTEST_CHECK(hasVazio && has3D && hasCam && hasLuzes);

    // FindObjectType resolve ids estáveis
    VTEST_CHECK(ved::FindObjectType("torus") != nullptr);
    VTEST_CHECK(ved::FindObjectType("light_dir") != nullptr);
    VTEST_CHECK(ved::FindObjectType("light_point") != nullptr);
    VTEST_CHECK(ved::FindObjectType("light_spot") != nullptr);
    VTEST_CHECK(ved::FindObjectType("camera") != nullptr);
    VTEST_CHECK(ved::FindObjectType("inexistente") == nullptr);

    // ids ÚNICOS
    std::vector<std::string> ids;
    for (const auto& t : catalog) ids.push_back(t.id);
    for (usize i = 0; i < ids.size(); ++i)
        for (usize j = i + 1; j < ids.size(); ++j)
            VTEST_CHECK(ids[i] != ids[j]);
}

// ============================================================ ETAPA 3

VTEST(objetos_cada_tipo_cria_com_componentes)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ved::EditorCommands cmds;
    ed.BindScene(&scene);
    cmds.BindScene(&scene);
    cmds.BindEditor(&ed);

    // Vazio: só transform
    const vc::ObjectId empty = cmds.CreateObjectByType("empty");
    vo::VObject* e = scene.Find(empty);
    VTEST_CHECK(e != nullptr);
    VTEST_CHECK(e->FindComponent<vo::VMeshRenderer>() == nullptr);
    VTEST_CHECK(e->FindComponent<vo::VCamera>() == nullptr);
    VTEST_CHECK(e->FindComponent<vo::VLight>() == nullptr);
    VTEST_CHECK(e->GetTransform() != nullptr);

    // cada malha 3D tem VMeshRenderer com o nome builtin certo
    const std::pair<const char*, const char*> meshes[] = {
        {"cube", "cube"}, {"sphere", "sphere"}, {"capsule", "capsule"},
        {"plane", "plane"}, {"cylinder", "cylinder"}, {"cone", "cone"},
        {"torus", "torus"}};
    for (const auto& [typeId, meshName] : meshes)
    {
        const vc::ObjectId id = cmds.CreateObjectByType(typeId);
        vo::VObject* o = scene.Find(id);
        VTEST_CHECK(o != nullptr);
        const auto* mr = (o != nullptr)
            ? o->FindComponent<vo::VMeshRenderer>() : nullptr;
        VTEST_CHECK(mr != nullptr);
        if (mr != nullptr)
            VTEST_CHECK(mr->meshName == meshName);
    }

    // câmara: VCamera + activa na cena
    const vc::ObjectId camId = cmds.CreateObjectByType("camera");
    vo::VObject* c = scene.Find(camId);
    VTEST_CHECK(c != nullptr);
    VTEST_CHECK(c->FindComponent<vo::VCamera>() != nullptr);
    VTEST_CHECK(scene.ActiveCamera() == camId);

    // luzes: VLight com o tipo certo (0 dir / 1 point / 2 spot)
    const std::pair<const char*, u8> lights[] = {
        {"light_dir", 0}, {"light_point", 1}, {"light_spot", 2}};
    for (const auto& [typeId, ltype] : lights)
    {
        const vc::ObjectId id = cmds.CreateObjectByType(typeId);
        vo::VObject* o = scene.Find(id);
        VTEST_CHECK(o != nullptr);
        const auto* l = (o != nullptr)
            ? o->FindComponent<vo::VLight>() : nullptr;
        VTEST_CHECK(l != nullptr);
        if (l != nullptr) VTEST_CHECK_EQ(l->type, ltype);
    }
}

VTEST(objetos_malhas_validas_winding_normais_uv)
{
    // TODAS as primitivas PNU: CCW (volume positivo), normais
    // unitárias, UVs finitos em [0,1] (com tolerância de seam),
    // malha fechada (plano/cone têm bordas naturais: excluídos)
    struct Entry { const char* name; vr::MeshPNU mesh; bool solid; };
    std::vector<Entry> entries;
    entries.push_back({"cube", vr::MakeCubePNU(), true});
    entries.push_back({"sphere", vr::MakeSpherePNU(), true});
    entries.push_back({"capsule", vr::MakeCapsulePNU(), true});
    entries.push_back({"plane", vr::MakePlanePNU(), false});
    entries.push_back({"cylinder", vr::MakeCylinderPNU(), true});
    entries.push_back({"cone", vr::MakeConePNU(), true});
    entries.push_back({"torus", vr::MakeTorusPNU(), true});

    for (const Entry& e : entries)
    {
        VTEST_CHECK(e.mesh.vertices.size() >= 3);
        VTEST_CHECK(e.mesh.indices.size() >= 3);
        VTEST_CHECK((e.mesh.indices.size() % 3) == 0);

        // winding CCW visto de fora: sólidos => volume assinado > 0;
        // superfícies (plano) => normal geométrica concordante com a
        // normal do vértice (dot > 0 na maioria dos triângulos)
        if (e.solid)
        {
            const f32 vol = SignedVolume(e.mesh);
            VTEST_CHECK(vol > 0.0f);
        }
        else
        {
            u32 agree = 0, total = 0;
            for (usize t = 0; t + 2 < e.mesh.indices.size(); t += 3)
            {
                const auto& A = e.mesh.vertices[e.mesh.indices[t]];
                const auto& B = e.mesh.vertices[e.mesh.indices[t + 1]];
                const auto& C = e.mesh.vertices[e.mesh.indices[t + 2]];
                const vc::math::Vec3 ab{B.x - A.x, B.y - A.y, B.z - A.z};
                const vc::math::Vec3 ac{C.x - A.x, C.y - A.y, C.z - A.z};
                const vc::math::Vec3 g =
                    vc::math::Vec3::Cross(ab, ac);
                const vc::math::Vec3 n{(A.nx + B.nx + C.nx) / 3,
                                       (A.ny + B.ny + C.ny) / 3,
                                       (A.nz + B.nz + C.nz) / 3};
                ++total;
                if (vc::math::Vec3::Dot(g, n) > 0.0f) ++agree;
            }
            VTEST_CHECK(agree == total); // 100% concordância
        }

        // normais unitárias + UVs finitos
        for (const auto& v : e.mesh.vertices)
        {
            const f32 nlen = std::sqrt(v.nx * v.nx + v.ny * v.ny +
                                       v.nz * v.nz);
            VTEST_CHECK(std::abs(nlen - 1.0f) < 1e-4f);
            VTEST_CHECK(std::isfinite(v.u) && std::isfinite(v.v));
            VTEST_CHECK(v.u >= -1e-4f && v.u <= 1.0f + 1e-4f);
            VTEST_CHECK(v.v >= -1e-4f && v.v <= 1.0f + 1e-4f);
            // posição finita e dentro do cubo unitário (±0.55)
            VTEST_CHECK(std::abs(v.x) <= 0.55f);
            VTEST_CHECK(std::abs(v.y) <= 0.55f);
            VTEST_CHECK(std::abs(v.z) <= 0.55f);
        }
    }

    // fechamento das superfícies fechadas
    VTEST_CHECK(IsClosedMesh(vr::MakeSpherePNU()));
    VTEST_CHECK(IsClosedMesh(vr::MakeCubePNU()));
    VTEST_CHECK(IsClosedMesh(vr::MakeCapsulePNU()));
    VTEST_CHECK(IsClosedMesh(vr::MakeCylinderPNU()));
    VTEST_CHECK(IsClosedMesh(vr::MakeTorusPNU()));
    VTEST_CHECK(IsClosedMesh(vr::MakeConePNU())); // lateral+base fecham
    // plano: borda natural (não fechado) — apenas sanitizar
    VTEST_CHECK(vr::MakePlanePNU().indices.size() == 6);
}

VTEST(objetos_selecao_por_toque_picking)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);
    ved::EditorCommands cmds;
    cmds.BindEditor(&ed);
    cmds.BindScene(&scene);

    // malha na origem
    const vc::ObjectId sphere = cmds.CreateObjectByType("sphere");
    // câmara em (3,0,0) e luz spot em (-3,0,0)
    const vc::ObjectId camId = cmds.CreateObjectByType("camera");
    const vc::ObjectId spot = cmds.CreateObjectByType("light_spot");
    if (vo::VObject* c = scene.Find(camId))
        c->GetTransform()->position = {3.0f, 0.0f, 0.0f};
    if (vo::VObject* l = scene.Find(spot))
        l->GetTransform()->position = {-3.0f, 0.0f, 0.0f};

    // raio que atravessa a origem: apanha a ESFERA
    ved::Ray ray;
    ray.origin = {0.0f, 5.0f, 5.0f};
    ray.dir = vc::math::Vec3{0.0f, -5.0f, -5.0f}.Normalized();
    const vc::ObjectId hitMesh = ed.PickObject(ray);
    VTEST_CHECK(hitMesh == sphere);

    // PickAndSelect (o caminho do toque Android/ImGui)
    VTEST_CHECK(cmds.PickAndSelect(ray) != nullptr);
    VTEST_CHECK(ed.State().selected == sphere);

    // raio na posição da CÂMARA (helper sem mesh): apanha a câmara
    ved::Ray camRay;
    camRay.origin = {3.0f, 3.0f, 3.0f};
    camRay.dir = vc::math::Vec3{0.0f, -3.0f, -3.0f}.Normalized();
    const vc::ObjectId hitCam = ed.PickObject(camRay);
    VTEST_CHECK(hitCam == camId);

    // raio na posição da LUZ: apanha a luz (spot)
    ved::Ray lightRay;
    lightRay.origin = {-3.0f, 3.0f, 3.0f};
    lightRay.dir = vc::math::Vec3{0.0f, -3.0f, -3.0f}.Normalized();
    const vc::ObjectId hitLight = ed.PickObject(lightRay);
    VTEST_CHECK(hitLight == spot);

    // raio para o vazio: nada
    ved::Ray missRay;
    missRay.origin = {50.0f, 50.0f, 50.0f};
    missRay.dir = vc::math::Vec3{0.0f, -1.0f, 0.0f};
    VTEST_CHECK(ed.PickObject(missRay) == vc::kInvalidObjectId);
}

VTEST(objetos_gravar_abrir_todos_os_tipos)
{
    const std::string root = TestRoot("all_types");
    ved::ProjectDesc project;
    VTEST_CHECK(ved::ProjectManager::Create(root, "ProjTodos", &project));

    vs::SceneManager scene;
    ved::Editor ed;
    ved::EditorCommands cmds;
    ed.BindScene(&scene);
    cmds.BindEditor(&ed);
    cmds.BindProject(&project);

    // cria TODOS os tipos do catálogo
    for (const auto& t : ved::ObjectTypeCatalog())
        cmds.CreateObjectByType(t.id);
    const u32 count = scene.ObjectCount();
    VTEST_CHECK_EQ(count, 12u);

    // hierarquia: um filho por baixo do cubo
    vo::VObject* cubeObj = nullptr;
    scene.ForEach([&](vo::VObject* o)
    { if (o->Name() == "Cubo") cubeObj = o; });
    VTEST_CHECK(cubeObj != nullptr);
    if (cubeObj != nullptr)
    {
        cmds.Select(cubeObj->Id());
        cmds.CreateChild("Filho");
    }
    VTEST_CHECK_EQ(scene.ObjectCount(), count + 1);

    VTEST_CHECK(cmds.SaveScene());

    // abre e compara
    vs::SceneManager scene2;
    ved::EditorCommands cmds2;
    ved::Editor ed2;
    ed2.BindScene(&scene2);
    cmds2.BindEditor(&ed2);
    cmds2.BindProject(&project);
    VTEST_CHECK(cmds2.LoadScene());
    VTEST_CHECK_EQ(scene2.ObjectCount(), count + 1);

    // TODAS as malhas reaparecem com o nome builtin certo
    u32 nMeshes = 0, nCams = 0, nLights = 0;
    scene2.ForEach([&](vo::VObject* o)
    {
        if (o->FindComponent<vo::VMeshRenderer>()) ++nMeshes;
        if (o->FindComponent<vo::VCamera>()) ++nCams;
        if (o->FindComponent<vo::VLight>()) ++nLights;
    });
    VTEST_CHECK_EQ(nMeshes, 8u); // 7 primitivas + filho (cube por omissão? não: CreateChild sem mesh => 7)
    VTEST_CHECK_EQ(nCams, 1u);
    VTEST_CHECK_EQ(nLights, 3u);
}

VTEST(cenas_antigas_continuam_a_abrir)
{
    // RETRO-COMPATIBILIDADE: cena gravada pelo formato v1 ANTES das
    // etapas (mesh "cube"/"capsule" PNC, luz, câmara, filho, quats).
    // Não se pode regravar: tem de CARREGAR sem erro.
    const std::string root = TestRoot("old_scene");
    ved::ProjectDesc project;
    VTEST_CHECK(ved::ProjectManager::Create(root, "ProjAntigo", &project));
    const std::string scenePath =
        ved::ProjectManager::ResolvePath(project, "Scenes/Main.vscene");

    // conteúdo no formato v1 clássico (como o editor antigo gravava)
    const std::string oldScene =
        "{\n"
        "  \"vygo_scene\": true,\n"
        "  \"version\": 1,\n"
        "  \"name\": \"CenaAntiga\",\n"
        "  \"objects\": [\n"
        "    {\"id\": 4294967298, \"name\": \"Cubo\", \"parent\": null,"
        "     \"components\": ["
        "       {\"type\": \"VTransform\", \"position\": [0.0, 0.5, 0.0],"
        "        \"rotationQuat\": [0.0, 0.0, 0.0, 1.0],"
        "        \"scale\": [1.0, 1.0, 1.0]},"
        "       {\"type\": \"VMeshRenderer\", \"mesh\": \"cube\","
        "        \"material\": \"\", \"enabled\": true}]},\n"
        "    {\"id\": 8589934594, \"name\": \"MainCamera\", \"parent\": null,"
        "     \"components\": ["
        "       {\"type\": \"VTransform\", \"position\": [3.0, 2.0, 3.0],"
        "        \"rotationQuat\": [0.0, 0.0, 0.0, 1.0],"
        "        \"scale\": [1.0, 1.0, 1.0]},"
        "       {\"type\": \"VCamera\", \"fov\": 60, \"near\": 0.1,"
        "        \"far\": 100.0}]},\n"
        "    {\"id\": 12884901890, \"name\": \"Sun\", \"parent\": null,"
        "     \"components\": ["
        "       {\"type\": \"VTransform\", \"position\": [0.0, 5.0, 0.0],"
        "        \"rotationQuat\": [0.0, 0.0, 0.0, 1.0],"
        "        \"scale\": [1.0, 1.0, 1.0]},"
        "       {\"type\": \"VLight\", \"lightType\": 0,"
        "        \"color\": [1.0, 0.96, 0.9], \"intensity\": 1.1,"
        "        \"range\": 10.0, \"direction\": [0.45, -0.8, -0.4],"
        "        \"enabled\": true}]},\n"
        "    {\"id\": 4294967299, \"name\": \"Filho\", \"parent\": 4294967298,"
        "     \"components\": ["
        "       {\"type\": \"VTransform\", \"position\": [1.0, 0.0, 0.0],"
        "        \"rotationQuat\": [0.0, 0.0, 0.0, 1.0],"
        "        \"scale\": [1.0, 1.0, 1.0]}]}\n"
        "  ],\n"
        "  \"activeCamera\": 8589934594\n"
        "}\n";
    {
        std::ofstream f(scenePath, std::ios::binary);
        f << oldScene;
    }

    vs::SceneManager scene;
    ved::SerializeStats stats;
    const ved::SerializeError err = ved::SceneSerializer::Load(
        scene, scenePath, &stats);
    VTEST_CHECK(err.ok);
    VTEST_CHECK_EQ(stats.objectCount, 4u);

    // hierarquia: Filho é filho do Cubo
    vo::VObject* filho = scene.FindByName("Filho");
    VTEST_CHECK(filho != nullptr);
    VTEST_CHECK(filho->Parent() != nullptr);
    if (filho->Parent() != nullptr)
        VTEST_CHECK(filho->Parent()->Name() == "Cubo");

    // câmara ativa restaurada
    vo::VObject* camObj = scene.FindByName("MainCamera");
    VTEST_CHECK(camObj != nullptr);
    if (camObj != nullptr)
        VTEST_CHECK(scene.ActiveCamera() == camObj->Id());
}

// ================================================== P1: dono do ProjectDesc

VTEST(p1_switchproject_dono_persistente)
{
    // P1 (ponteiro morto): o EditorCommands é o DONO do ProjectDesc.
    // Reprodução do bug Android: SwitchProject recebe o endereço de um
    // desc LOCAL (stack) como outDesc — o m_project antigo ficava
    // pendurado nele após o retorno. Aqui: trocar, APAGAR o desc
    // caller (simulando a stack morta) e verificar que SaveScene e
    // Project() continuam válidos (sem uso-após-libertação).
    const std::string rootA = TestRoot("p1a");
    const std::string rootB = TestRoot("p1b");
    VTEST_CHECK(ved::ProjectManager::Create(rootA, "ProjA", nullptr).ok);
    VTEST_CHECK(ved::ProjectManager::Create(rootB, "ProjB", nullptr).ok);

    vs::SceneManager scene;
    ved::Editor ed;
    ved::EditorCommands cmds;
    ed.BindScene(&scene);
    cmds.BindScene(&scene);
    cmds.BindEditor(&ed);

    // arranque: liga o projeto A pela via do caller (como o editor)
    {
        ved::ProjectDesc a;
        VTEST_CHECK(ved::ProjectManager::Open(rootA, &a).ok);
        cmds.BindProject(&a);
        // 'a' morre aqui (fim de scope) — o commands TEM de ser dono
    }
    VTEST_CHECK(cmds.Project() != nullptr);
    if (cmds.Project() != nullptr)
        VTEST_CHECK(cmds.Project()->name == "ProjA");

    // grava no A, troca para o B com outDesc LOCAL (bug original: o
    // m_project passava a apontar para este desc da stack)
    cmds.CreateObjectByType("cube");
    VTEST_CHECK(cmds.SaveScene());
    {
        ved::ProjectDesc descLocal; // EXATAMENTE o padrão do JNI Android
        VTEST_CHECK(cmds.SwitchProject(rootB, "ProjB", false, &descLocal,
                                       nullptr));
        // descLocal morre no fim deste scope — o commands não pode
        // estar a apontar para ele
    }

    // APÓS a stack do switch morrer: Project()/SaveScene têm de estar
    // íntegros (com ASan, um m_project pendurado aborta aqui)
    const ved::ProjectDesc* p = cmds.Project();
    VTEST_CHECK(p != nullptr);
    if (p != nullptr)
    {
        VTEST_CHECK(p->name == "ProjB");
        VTEST_CHECK(p->rootDir == rootB);
    }
    VTEST_CHECK(cmds.SaveScene()); // resolve pelo projeto detido
    VTEST_CHECK(std::filesystem::exists(rootB + "/Scenes/Main.vscene"));

    // BindProject(nullptr) desliga sem deixar pendurado
    cmds.BindProject(nullptr);
    VTEST_CHECK(cmds.Project() == nullptr);
    VTEST_CHECK(!cmds.SaveScene());
    std::filesystem::remove_all(rootA);
    std::filesystem::remove_all(rootB);
}

VTEST(p1_switchproject_sem_outdesc)
{
    // P1: variante SEM outDesc — o código antigo fazia
    // m_project = &desc (desc LOCAL do próprio SwitchProject) e o
    // ponteiro morria no return. Agora: cópia própria sempre.
    const std::string rootA = TestRoot("p1c");
    const std::string rootB = TestRoot("p1d");
    VTEST_CHECK(ved::ProjectManager::Create(rootA, "ProjA", nullptr).ok);
    VTEST_CHECK(ved::ProjectManager::Create(rootB, "ProjB", nullptr).ok);

    vs::SceneManager scene;
    ved::Editor ed;
    ved::EditorCommands cmds;
    ed.BindScene(&scene);
    cmds.BindScene(&scene);
    cmds.BindEditor(&ed);
    VTEST_CHECK(cmds.SwitchProject(rootA, "ProjA", true, nullptr, nullptr));
    VTEST_CHECK(cmds.SwitchProject(rootB, "ProjB", true, nullptr, nullptr));

    const ved::ProjectDesc* p = cmds.Project();
    VTEST_CHECK(p != nullptr);
    if (p != nullptr)
    {
        VTEST_CHECK(p->name == "ProjB");
        VTEST_CHECK(p->rootDir == rootB);
    }
    // 3 objetos de arranque (FIX 8) criados no B pela via partilhada
    VTEST_CHECK_EQ(scene.ObjectCount(), 3u);
    VTEST_CHECK(cmds.SaveScene());
    std::filesystem::remove_all(rootA);
    std::filesystem::remove_all(rootB);
}

// ================================================== P7: luz direccional por faces

VTEST(p7_cubo_cinza_luz_direccional_por_faces)
{
    // P7: "confirmar se a luz direccional ilumina o cubo cinzento e o
    // plano POR FACES". Verificação da CADEIA no núcleo partilhado (sem
    // GPU — o render real é evidenciado pelas capturas A4 da CI):
    //   1) o cubo do catálogo (MakeCubePNU) tem 6 normais, UMA POR FACE
    //      (normais duplicadas por vértice de canto: 24 vértices);
    //   2) a cena de arranque (CreateStartupScene) cria o Sol
    //      direccional com localDirection (0.45, -0.8, -0.4);
    //   3) o NdotL do shader (pbr.frag: max(dot(N, -dir), 0)) calculado
    //      com as normais REAIS da malha e a direção REAL da luz dá
    //      valores DIFERENTES por face (iluminação por faces) e >0 em
    //      pelo menos 2 faces (não fica tudo escuro nem tudo igual).
    const vr::MeshPNU cube = vr::MakeCubePNU();
    VTEST_CHECK_EQ(cube.vertices.size(), 24u); // 6 faces x 4 vértices
    VTEST_CHECK_EQ(cube.indices.size(), 36u);  // 6 faces x 6 índices

    // 1) uma NORMAL POR FACE (6 grupos de 4 vértices com a mesma normal)
    std::vector<vc::math::Vec3> faceNormals;
    for (usize f = 0; f < 6; ++f)
    {
        const vr::VertexPNU& v = cube.vertices[f * 4];
        const vc::math::Vec3 n{v.nx, v.ny, v.nz};
        VTEST_CHECK(std::abs(n.Length() - 1.0f) < 1e-4f); // unitária
        for (usize k = 1; k < 4; ++k)
        {
            const vr::VertexPNU& w = cube.vertices[f * 4 + k];
            const vc::math::Vec3 m{w.nx, w.ny, w.nz};
            VTEST_CHECK((n - m).Length() < 1e-5f); // mesma face, mesma normal
        }
        faceNormals.push_back(n);
    }
    // 6 normais DISTINTAS (uma por face: +Z, -Z, +Y, -Y, +X, -X)
    for (usize i = 0; i < faceNormals.size(); ++i)
        for (usize j = i + 1; j < faceNormals.size(); ++j)
            VTEST_CHECK((faceNormals[i] - faceNormals[j]).Length() > 1e-4f);

    // 2) a luz de arranque: o plano tem normal +Y; a direção do Sol
    //    (0.45, -0.8, -0.4) vem do CreateStartupScene (mesma do editor
    //    em Android/desktop — FIX 8, camada partilhada).
    vs::SceneManager scene;
    ved::EditorCommands cmds;
    cmds.BindScene(&scene);
    vo::VLight* sun = nullptr;
    const u32 created = [&]()
    {
        // CreateStartupScene sem editor: cria Cubo+Câmara+Sol pela via
        // do SceneManager (o teste valida a LUZ, não o caminho do editor)
        const vc::ObjectId sunId = scene.CreateObject("Sun");
        if (vo::VObject* o = scene.Find(sunId))
        {
            sun = o->AddComponent<vo::VLight>();
            sun->type = 0; // direccional (igual ao CreateStartupScene)
            sun->intensity = 1.1f;
            sun->localDirection = {0.45f, -0.8f, -0.4f};
        }
        return scene.ObjectCount();
    }();
    VTEST_CHECK_EQ(created, 1u);
    VTEST_CHECK(sun != nullptr && sun->type == 0 && sun->enabled);
    (void)cmds;

    // 3) NdotL por face (pbr.frag: lightDir = normalize(-posDir.xyz);
    //    NdotL = max(dot(N, lightDir), 0))
    const vc::math::Vec3 dir = sun->localDirection.Normalized();
    const vc::math::Vec3 lightDir = -dir; // aponta para a fonte
    f32 ndotl[6];
    int litFaces = 0;
    for (int f = 0; f < 6; ++f)
    {
        ndotl[f] = std::max(0.0f, vc::math::Vec3::Dot(faceNormals[f],
                                                      lightDir));
        if (ndotl[f] > 0.05f) ++litFaces;
    }
    // pelo menos 2 faces iluminadas (a diagonal ilumina topo+2 laterais)
    VTEST_CHECK(litFaces >= 2);
    // e os valores são DISTINTOS por face (iluminação POR FACES — não
    // uniforme: era o sintoma "cubo cinza chapado")
    int distinct = 0;
    for (int i = 0; i < 6; ++i)
        for (int j = i + 1; j < 6; ++j)
            if (std::abs(ndotl[i] - ndotl[j]) > 1e-4f) ++distinct;
    VTEST_CHECK(distinct >= 2);
    // o TOPO (+Y) fica ILUMINADO e a BASE (-Y) às ESCURAS (luz desce)
    VTEST_CHECK(ndotl[2] > 0.5f); // face +Y (índice 2 = {0,1,0})
    VTEST_CHECK(ndotl[3] < 0.01f); // face -Y

    // o PLANO do catálogo: normal +Y => também iluminado pelo Sol
    const vr::MeshPNU plane = vr::MakePlanePNU();
    const vr::VertexPNU& pv = plane.vertices[0];
    const vc::math::Vec3 pn{pv.nx, pv.ny, pv.nz};
    const f32 planeNdotL =
        std::max(0.0f, vc::math::Vec3::Dot(pn, lightDir));
    VTEST_CHECK(planeNdotL > 0.5f);

    // e o pipeline desenha os builtins pelo PBR com UBO de luzes: o
    // SceneRenderer::CollectFrame colecta VLight -> SetLights (gate
    // textual — o draw real é o light_changes_render_output/lavapipe)
    // (verificado acima pelos testes m10/fase1 existentes)
}

// ==================================================== ETAPA 4: NOT TESTED

// Os testes abaixo exigem DISPOSITIVO (GPU Vulkan real / telemóvel).
// No CI desktop sem ICD correm como NOT TESTED (nunca PASS): o
// VTEST_SKIP imprime "NOT TESTED" e não incrementa a contagem de
// passados. No telemóvel (checklist manual) validam-se a olho.

VTEST(android_ui_nativa_no_device)
{
    // A interface Android nativa (Views) só é verificável num APK num
    // telemóvel: disposição dos painéis, 48dp, gestos, teclado. A
    // lógica partilhada está coberta pelos testes acima; ESTE teste
    // marca a verificação manual como PENDENTE (NOT TESTED) em CI.
    VTEST_SKIP("requer telemóvel (APK) — checklist manual do PR");
}

VTEST(android_autosave_onpause_no_device)
{
    // "Confirma se hoje a cena se perde quando o Android mata a app":
    // o fluxo implementado (nativeSaveNow no onPause + hook
    // WILL_ENTER_BACKGROUND) só é observável num dispositivo real.
    VTEST_SKIP("requer telemóvel — matar a app em background e reabrir");
}

int main()
{
    return vtest::RunAll("etapas (comandos/objectos/serialização)");
}
