// VYGO — tests/test_scene_serialization.cpp
// Testes de serialização .vscene: round-trip, hierarquia, IDs,
// ficheiros corrompidos, versões, validação de projeto.

#include "vtest.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VEditor/SceneSerializer.hpp"
#include "VEditor/ProjectManager.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace vygo;

namespace fs = std::filesystem;

// ------------------------------------------------------------ round-trip

VTEST(vscene_roundtrip_completo)
{
    vs::SceneManager scene("MinhaCena");
    const vc::ObjectId a = scene.CreateObject("Cubo");
    scene.Find(a)->GetTransform()->position = {1.5f, -2.0f, 3.25f};
    scene.Find(a)->GetTransform()->scale = {2, 0.5f, 1};
    scene.Find(a)->GetTransform()->rotation =
        vc::math::Quat::FromEulerDegrees({30, 45, 60});
    scene.Find(a)->AddComponent<vo::VMeshRenderer>()->meshName = "cube";

    const vc::ObjectId b = scene.CreateChild(a, "Filho");
    scene.Find(b)->GetTransform()->position = {0, 1, 0};

    const vc::ObjectId cam = scene.CreateObject("Cam");
    auto* c = scene.Find(cam)->AddComponent<vo::VCamera>();
    (void)c;
    scene.SetActiveCamera(cam);

    // gravar para string
    std::string out;
    ved::SerializeStats stats;
    VTEST_CHECK(ved::SceneSerializer::SaveToString(scene, &out, &stats));
    VTEST_CHECK_EQ(stats.objectCount, 3u);
    VTEST_CHECK(stats.componentCount >= 4);

    // carregar para nova cena
    vs::SceneManager loaded("x");
    VTEST_CHECK(ved::SceneSerializer::LoadFromString(loaded, out));
    VTEST_CHECK_EQ(loaded.ObjectCount(), 3u);
    VTEST_CHECK(loaded.Name() == "MinhaCena");

    // nomes e hierarquia
    vo::VObject* la = loaded.FindByName("Cubo");
    vo::VObject* lb = loaded.FindByName("Filho");
    vo::VObject* lc = loaded.FindByName("Cam");
    VTEST_CHECK(la != nullptr && lb != nullptr && lc != nullptr);
    VTEST_CHECK(lb->Parent() == la);
    VTEST_CHECK(la->Parent() == nullptr);

    // transformações preservadas
    const auto pos = la->GetTransform()->position;
    VTEST_CHECK(pos.x == 1.5f && pos.y == -2.0f && pos.z == 3.25f);
    const auto scl = la->GetTransform()->scale;
    VTEST_CHECK(scl.x == 2.0f && scl.y == 0.5f);

    // rotação preservada (quaternion -> euler volta próximo)
    const auto e1 = scene.Find(a)->GetTransform()->rotation.ToEulerDegrees();
    const auto e2 = la->GetTransform()->rotation.ToEulerDegrees();
    VTEST_CHECK(std::abs(e1.x - e2.x) < 0.01f);
    VTEST_CHECK(std::abs(e1.y - e2.y) < 0.01f);
    VTEST_CHECK(std::abs(e1.z - e2.z) < 0.01f);

    // componentes
    VTEST_CHECK(la->FindComponent<vo::VMeshRenderer>() != nullptr);
    VTEST_CHECK(la->FindComponent<vo::VMeshRenderer>()->meshName == "cube");

    // câmara ativa
    VTEST_CHECK(loaded.ActiveCamera() == lc->Id());
}

VTEST(vscene_ficheiro_disco_atomico)
{
    const std::string dir = "vtest_tmp_vscene";
    fs::create_directories(dir);
    const std::string path = dir + "/t.vscene";

    vs::SceneManager scene("Disco");
    scene.CreateObject("Obj");

    // gravar
    ved::SerializeError e = ved::SceneSerializer::Save(scene, path);
    VTEST_CHECK(e.ok);

    // sem ficheiro .tmp residual (escrita atómica)
    VTEST_CHECK(!fs::exists(path + ".tmp"));

    // recarregar
    vs::SceneManager loaded;
    VTEST_CHECK(ved::SceneSerializer::Load(loaded, path));
    VTEST_CHECK_EQ(loaded.ObjectCount(), 1u);
    VTEST_CHECK(loaded.Name() == "Disco");

    fs::remove_all(dir);
}

// -------------------------------------------------------- casos inválidos

VTEST(vscene_json_corrompido)
{
    vs::SceneManager scene;
    // JSON partido
    VTEST_CHECK(!ved::SceneSerializer::LoadFromString(scene, "{ json partido,,,"));
    // não é objeto
    VTEST_CHECK(!ved::SceneSerializer::LoadFromString(scene, "[1,2,3]"));
    // sem marcador
    VTEST_CHECK(!ved::SceneSerializer::LoadFromString(scene, "{\"foo\":1}"));
    // versão futura
    VTEST_CHECK(!ved::SceneSerializer::LoadFromString(
        scene, "{\"vygo_scene\":true,\"version\":99,\"objects\":[]}"));
    // cena permanece utilizável (não corrompida pela carga falhada)
    VTEST_CHECK_EQ(scene.ObjectCount(), 0u);
}

VTEST(vscene_ids_duplicados_rejeitados)
{
    vs::SceneManager scene;
    const std::string dup = R"({
        "vygo_scene": true, "version": 1, "name": "D",
        "objects": [
            {"id": 100, "name": "A", "parent": null, "components": []},
            {"id": 100, "name": "B", "parent": null, "components": []}
        ], "activeCamera": null
    })";
    const ved::SerializeError e = ved::SceneSerializer::LoadFromString(scene, dup);
    VTEST_CHECK(!e.ok);
    VTEST_CHECK(e.message.find("duplicados") != std::string::npos);
}

VTEST(vscene_pai_inexistente_rejeitado)
{
    vs::SceneManager scene;
    const std::string orphan = R"({
        "vygo_scene": true, "version": 1, "name": "O",
        "objects": [
            {"id": 100, "name": "A", "parent": 999, "components": []}
        ], "activeCamera": null
    })";
    const ved::SerializeError e =
        ved::SceneSerializer::LoadFromString(scene, orphan);
    VTEST_CHECK(!e.ok);
    VTEST_CHECK(e.message.find("pai") != std::string::npos);
}

VTEST(vscene_ciclo_rejeitado)
{
    // A pai de B e B pai de A
    vs::SceneManager scene;
    const std::string cyc = R"({
        "vygo_scene": true, "version": 1, "name": "C",
        "objects": [
            {"id": 100, "name": "A", "parent": 200, "components": []},
            {"id": 200, "name": "B", "parent": 100, "components": []}
        ], "activeCamera": null
    })";
    const ved::SerializeError e = ved::SceneSerializer::LoadFromString(scene, cyc);
    VTEST_CHECK(!e.ok);
    VTEST_CHECK(e.message.find("ciclo") != std::string::npos);
}

VTEST(vscene_componente_desconhecido_ignorado)
{
    // compatibilidade futura: tipos desconhecidos são ignorados sem falhar
    vs::SceneManager scene;
    const std::string fut = R"({
        "vygo_scene": true, "version": 1, "name": "F",
        "objects": [
            {"id": 100, "name": "A", "parent": null,
             "components": [
                {"type": "VTransform", "position": [1,2,3],
                 "rotationQuat": [0,0,0,1], "scale": [1,1,1]},
                {"type": "VLightSuperFuturo", "intensity": 5.0}
             ]}
        ], "activeCamera": null
    })";
    VTEST_CHECK(ved::SceneSerializer::LoadFromString(scene, fut));
    VTEST_CHECK_EQ(scene.ObjectCount(), 1u);
    VTEST_CHECK(scene.FindByName("A")->GetTransform()->position.x == 1.0f);
}

VTEST(vscene_validar_sem_carregar)
{
    const std::string dir = "vtest_tmp_val";
    fs::create_directories(dir);
    const std::string good = dir + "/good.vscene";
    const std::string bad = dir + "/bad.vscene";

    vs::SceneManager scene;
    scene.CreateObject("X");
    VTEST_CHECK(ved::SceneSerializer::Save(scene, good));
    { std::ofstream f(bad); f << "lixo total"; }

    VTEST_CHECK(ved::SceneSerializer::Validate(good).ok);
    VTEST_CHECK(!ved::SceneSerializer::Validate(bad).ok);
    fs::remove_all(dir);
}

// ------------------------------------------------------------- projeto

VTEST(projeto_cria_abre_estrutura)
{
    const std::string dir = "vtest_tmp_proj";
    fs::remove_all(dir);

    ved::ProjectDesc desc;
    ved::ProjectError e = ved::ProjectManager::Create(dir, "Teste", &desc);
    VTEST_CHECK(e.ok);
    VTEST_CHECK(desc.name == "Teste");
    VTEST_CHECK_EQ(desc.scenes.size(), 1u);
    VTEST_CHECK(desc.activeScene == "Main");

    // estrutura de diretórios
    for (const auto& d : ved::ProjectManager::StandardDirs())
        VTEST_CHECK(fs::is_directory(dir + "/" + d));
    VTEST_CHECK(fs::exists(dir + "/project.vygo"));
    VTEST_CHECK(fs::exists(dir + "/Scenes/Main.vscene"));

    // abrir de novo
    ved::ProjectDesc opened;
    VTEST_CHECK(ved::ProjectManager::Open(dir, &opened).ok);
    VTEST_CHECK(opened.name == "Teste");
    VTEST_CHECK_EQ(opened.scenes.size(), 1u);

    // validar
    VTEST_CHECK(ved::ProjectManager::Validate(dir).ok);

    // registo duplicado recusado
    VTEST_CHECK(!ved::ProjectManager::RegisterScene(opened, "Main", "x.vscene").ok);

    fs::remove_all(dir);
}

VTEST(projeto_abrir_inexistente_falha_limpa)
{
    ved::ProjectDesc desc;
    const ved::ProjectError e =
        ved::ProjectManager::Open("caminho/que/nao/existe", &desc);
    VTEST_CHECK(!e.ok);
    VTEST_CHECK(!e.message.empty());
}

int main()
{
    return vtest::RunAll("SceneSerialization");
}
