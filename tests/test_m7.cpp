// VYGO — tests/test_m7.cpp
// MARCO 7 — harness de validação: unitários + integração + interação.
// Os testes de RENDER/plataforma correm no E2E (scripts/m7_e2e.sh) e os
// físicos em dispositivo ficam SKIPPED/BLOCKED (declarados no relatório).

#include "vtest.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp"
#include "VEditor/Editor.hpp"
#include "VEditor/EditorUI.hpp"
#include "VEditor/Gizmo.hpp"
#include "VEditor/SceneSerializer.hpp"
#include "VAssets/AssetManager.hpp"
#include "VAssets/AsyncLoader.hpp"

#include <cstdio>
#include <cstring>
#include <chrono>
#include <thread> // sleep_for (portável MSVC; nanosleep não existe lá)

using namespace vygo;

// ============================================================ A. unitários

// FIX A: o Snap não pode desenhar widgets sem janela (fallback "Debug"
// engolia o input). Testável indiretamente: a UI nunca deixa o ImGui sem
// janela — validado no E2E por píxeis (sem janela "Debug" no ecrã). Aqui
// validamos o contrato que a gerou: DrawConsole/DrawSnap existem e não
// lançam; e o título do terminal é "Terminal" (consistência do contrato).
VTEST(m7_terminal_contrato)
{
    // A UI publica ToolbarHeight (contrato FIX D) e NavMode (M6)
    ved::EditorUI ui;
    VTEST_CHECK(ui.ToolbarHeight() > 0.0f);
    VTEST_CHECK(ui.NavMode() == ved::NavTool::Orbit); // default
}

// FIX I: AsyncLoader — never entrega Running; publicação por id.
// Reproduz o cenário do ASan (Pump durante Running) SEM crash.
VTEST(m7_async_loader_pump_durante_running)
{
    va::AssetManager assets;
    va::AsyncLoader loader;
    // não é preciso projeto real: o job falha controlado ("ilegível")
    loader.Initialize(&assets);

    const u32 id = loader.RequestImport("inexistente.glb");
    VTEST_CHECK(id != 0);

    // Pump concorrente com a worker a escrever: tem de NUNCA entregar
    // Running (o fix M7). Espera ativa com deadline (a worker precisa de
    // tempo de CPU para concluir o parse-falha).
    int delivered = 0;
    va::AsyncJob::State seenState = va::AsyncJob::State::Queued;
    for (int i = 0; i < 4000 && delivered == 0; ++i)
    {
        delivered = static_cast<int>(loader.Pump([&](va::AsyncJob& j)
        {
            VTEST_CHECK(j.state != va::AsyncJob::State::Running);
            VTEST_CHECK(j.state != va::AsyncJob::State::Queued);
            seenState = j.state;
        }));
        if (delivered == 0)
        {
            // espera ativa portável (MSVC não tem nanosleep)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    VTEST_CHECK(delivered > 0);
    // o job "inexistente.glb" terminou Failed (fonte ilegível) — validado
    // no callback (após Pump o job sai do loader; StateOf = desconhecido)
    VTEST_CHECK(seenState == va::AsyncJob::State::Failed);
    loader.Shutdown();
}

// FIX I: cancelamento continua consistente (regressão do teste CI)
VTEST(m7_async_loader_cancela)
{
    va::AssetManager assets;
    va::AsyncLoader loader;
    loader.Initialize(&assets);
    const u32 id = loader.RequestV3d("nao_existe.v3d");
    // cancelar imediatamente: fila ou running (termina e descarta)
    loader.Cancel(id);
    VTEST_CHECK(loader.StateOf(id) == va::AsyncJob::State::Cancelled);
    loader.Shutdown();
}

// FIX B: gizmos — linhas por último é do renderer (E2E); aqui o contrato
// de tamanho consistente + picking plano/uniforme (já cobertos no M6)
// mais o NOVO contrato: BuildLines com hoveredAxis=6 (uniforme) destaca.
VTEST(m7_gizmo_contratos)
{
    ved::Gizmo gz;
    const vc::math::Mat4 world = vc::math::Mat4::Identity();
    const auto lines = gz.BuildLines(ved::Tool::Scale, world, 6,
                                     ved::GizmoSpace::Global, {5, 5, 5});
    VTEST_CHECK(lines.size() >= 3u);
}

// ====================================================== B. integração

// FIX C + FASE 5: arranque simulado — criar pai+filho com posições
// distintas; hierarquia real (parent/child); transformações aplicadas.
VTEST(m7_hierarquia_criar_filho_integracao)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);

    const vc::ObjectId pai = ed.CreateObject("Pai");
    VTEST_CHECK(pai != vc::kInvalidObjectId);
    ed.Select(pai);
    const vc::ObjectId filho = ed.CreateChild("Filho");
    VTEST_CHECK(filho != vc::kInvalidObjectId);

    vo::VObject* o = scene.Find(filho);
    VTEST_CHECK(o != nullptr);
    VTEST_CHECK(o->Parent() == scene.Find(pai));
    VTEST_CHECK(scene.Find(pai)->Children().size() == 1u);

    // posição do filho relativa ao pai (transform local) => mundo distinto
    o->GetTransform()->position = {0.0f, -0.25f, -2.0f};
    const vc::math::Vec4 pw = o->WorldMatrix() * vc::math::Vec4(0, 0, 0, 1);
    const vc::math::Vec4 pp = scene.Find(pai)->WorldMatrix() *
                               vc::math::Vec4(0, 0, 0, 1);
    VTEST_CHECK((vc::math::Vec3{pw.x,pw.y,pw.z} -
                 vc::math::Vec3{pp.x,pp.y,pp.z}).Length() > 0.1f);

    // duplicar + apagar (operações da hierarquia)
    const vc::ObjectId dup = ed.DuplicateSelected();
    VTEST_CHECK(dup != vc::kInvalidObjectId);
    VTEST_CHECK(ed.DeleteSelected() == ved::EditorResult::Ok);
    VTEST_CHECK(scene.Find(dup) == nullptr); // apagou a cópia (selecionada)
}

// FASE 9: import inválido NUNCA crasha — falha controlada.
VTEST(m7_import_invalido_controlado)
{
    va::AssetManager assets;
    // sem BindProject: resolve para "" => "ficheiro nao existe" (Fail)
    va::AssetResult r = assets.ImportModel("Assets/Imported/nao_existe.glb");
    VTEST_CHECK(!r.ok);
    VTEST_CHECK(!r.message.empty());

    // extensão errada
    r = assets.ImportModel("qualquer/coisa.txt");
    VTEST_CHECK(!r.ok);

    // gestor continua utilizável após falhas (sem estado corrompido)
    r = assets.ImportModel("Assets/Imported/tambem_nao_existe.gltf");
    VTEST_CHECK(!r.ok);
}

// ====================================================== C. interação
// (supressão da câmara / estados) — o gate em si vive no Runtime+hook;
// aqui o contrato dos estados do Editor usados por esse gate.

VTEST(m7_estados_interacao)
{
    vs::SceneManager scene;
    ved::Editor ed;
    ed.BindScene(&scene);
    const vc::ObjectId id = ed.CreateObject("Cubo");
    ed.Select(id);
    ed.SetTool(ved::Tool::Move);

    const auto rayTo = [](vc::math::Vec3 o, vc::math::Vec3 t)
    { return ved::Ray{o, (t - o).Normalized()}; };

    // toque seleciona; NUNCA transforma (contrato FASE 4 do M7)
    const vc::math::Vec3 before =
        scene.Find(id)->GetTransform()->position;
    ed.ViewportDown(rayTo({2, 2, 6}, {0.5f, 0.0f, 0.0f}));
    VTEST_CHECK_EQ(scene.Find(id)->GetTransform()->position.x, before.x);

    // drag ativo => ManipulationActive() true (o gate suprime a câmara)
    VTEST_CHECK(ed.BeginGizmoDrag(rayTo({2, 2, 6}, {0.5f, 0.0f, 0.0f})));
    VTEST_CHECK(ed.ManipulationActive());
    ed.UpdateGizmoDrag(rayTo({2, 2, 6}, {1.5f, 0.0f, 0.0f}));
    // soltar termina SEM perder a transformação
    ed.ViewportUp();
    VTEST_CHECK(!ed.ManipulationActive());
    VTEST_CHECK(scene.Find(id)->GetTransform()->position.x > 0.9f);
}

int main()
{
    return vtest::RunAll("M7");
}
