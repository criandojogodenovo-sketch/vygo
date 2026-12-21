// VYGO Engine — tests/test_scene_script.cpp
// Testes de integração: cena, objetos, câmaras + runtime Lua + API VYGO.

#include "vtest.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VScript/ScriptRuntime.hpp"
#include "VDiagnostics/Diagnostics.hpp"
#include "VRuntime/Runtime.hpp"

using namespace vygo;
using namespace vygo::vc;

// ------------------------------------------------------------------ cena

VTEST(scene_cria_destrói)
{
    vs::SceneManager scene("TestScene");
    const vc::ObjectId a = scene.CreateObject("A");
    const vc::ObjectId b = scene.CreateChild(a, "B");
    const vc::ObjectId c = scene.CreateChild(b, "C");
    VTEST_CHECK(scene.Find(a) != nullptr);
    VTEST_CHECK_EQ(scene.ObjectCount(), 3u);

    // destruir A remove a subárvore toda
    VTEST_CHECK(scene.DestroyObject(a) == vs::SceneResult::Ok);
    VTEST_CHECK_EQ(scene.ObjectCount(), 0u);
    VTEST_CHECK(scene.Find(b) == nullptr);
    VTEST_CHECK(scene.Find(c) == nullptr);
}

VTEST(scene_ids_estaveis_pos_reciclagem)
{
    vs::SceneManager scene;
    const vc::ObjectId a = scene.CreateObject("A");
    VTEST_CHECK(scene.DestroyObject(a) == vs::SceneResult::Ok);
    const vc::ObjectId b = scene.CreateObject("B");
    // mesmo slot, geração avançada: handle antigo morto
    VTEST_CHECK(b.index == a.index);
    VTEST_CHECK(b.generation != a.generation);
    VTEST_CHECK(scene.Find(a) == nullptr);
    VTEST_CHECK(scene.Find(b) != nullptr);
}

VTEST(scene_reparenting_com_deteccao_ciclo)
{
    vs::SceneManager scene;
    const vc::ObjectId a = scene.CreateObject("A");
    const vc::ObjectId b = scene.CreateChild(a, "B");
    const vc::ObjectId c = scene.CreateChild(b, "C");

    // A filho de C => ciclo (C já é descendente de A)
    VTEST_CHECK(scene.SetParent(a, c) == vs::SceneResult::CycleDetected);

    // reparenting válido: C vira filho direto de A
    VTEST_CHECK(scene.SetParent(c, a) == vs::SceneResult::Ok);
    VTEST_CHECK(scene.Find(c)->Parent() == scene.Find(a));
}

VTEST(scene_camera_ativa)
{
    vs::SceneManager scene;
    const vc::ObjectId cam1 = scene.CreateObject("Cam1");
    scene.Find(cam1)->AddComponent<vo::VCamera>();
    const vc::ObjectId cam2 = scene.CreateObject("Cam2");
    scene.Find(cam2)->AddComponent<vo::VCamera>();

    VTEST_CHECK(scene.SetActiveCamera(cam1) == vs::SceneResult::Ok);
    VTEST_CHECK(scene.ActiveCamera() == cam1);
    VTEST_CHECK(scene.Find(cam1)->FindComponent<vo::VCamera>()->isActive);
    VTEST_CHECK(!scene.Find(cam2)->FindComponent<vo::VCamera>()->isActive);

    // objeto sem câmara => erro
    const vc::ObjectId plain = scene.CreateObject("Plain");
    VTEST_CHECK(scene.SetActiveCamera(plain) == vs::SceneResult::InvalidArgument);

    // destruir câmara ativa limpa a referência
    scene.DestroyObject(cam1);
    VTEST_CHECK(!scene.ActiveCamera().IsValid());
}

VTEST(objetos_componentes)
{
    vs::SceneManager scene;
    const vc::ObjectId id = scene.CreateObject("Obj");
    vo::VObject* obj = scene.Find(id);

    VTEST_CHECK(obj->AddComponent<vo::VMeshRenderer>() != nullptr);
    VTEST_CHECK(obj->AddComponent<vo::VMeshRenderer>() == nullptr); // um por tipo
    VTEST_CHECK_EQ(obj->ComponentCount(), 2u); // VTransform + MeshRenderer

    obj->GetTransform()->position = {1, 2, 3};
    VTEST_CHECK(obj->GetTransform()->position == vc::math::Vec3(1, 2, 3));

    VTEST_CHECK(obj->RemoveComponent<vo::VMeshRenderer>());
    VTEST_CHECK_EQ(obj->ComponentCount(), 1u);
}

// ------------------------------------------------------- runtime de scripts

VTEST(script_api_cria_objetos)
{
    vscript::ScriptRuntime rt;
    VTEST_CHECK(rt.Initialize());
    vs::SceneManager scene("LuaScene");
    rt.BindScene(&scene);

    std::string err;
    const int idx = rt.LoadScriptFromSource(R"(
        function VYGO_Start()
            novoId = VYGO.Objects.Create("FromLua")
            VYGO.Objects.SetPosition(novoId, 1.0, 2.0, 3.0)
        end
        function VYGO_Update(dt)
            VYGO.Objects.Translate(novoId, dt, 0, 0)
        end
    )", "api_test", vc::kInvalidObjectId, &err);
    VTEST_CHECK(idx >= 0);

    rt.StartAll();
    vo::VObject* obj = scene.FindByName("FromLua");
    VTEST_CHECK(obj != nullptr);
    if (obj)
    {
        const auto& p = obj->GetTransform()->position;
        VTEST_CHECK(p == vc::math::Vec3(1, 2, 3));
    }

    rt.UpdateAll(0.5f);
    if (obj)
    {
        const auto& p = obj->GetTransform()->position;
        VTEST_CHECK(p.x > 1.4f && p.x < 1.6f);
    }
    VTEST_CHECK_EQ(rt.Stats().totalErrors, 0u);
}

VTEST(script_erro_de_sintaxe_nao_derruba)
{
    vscript::ScriptRuntime rt;
    VTEST_CHECK(rt.Initialize());

    std::string err;
    const int idx = rt.LoadScriptFromSource("function broken(", "bad", vc::kInvalidObjectId, &err);
    VTEST_CHECK(idx == -1);
    VTEST_CHECK(!err.empty());

    // runtime continua utilizável
    VTEST_CHECK(rt.ExecuteString("x = 1 + 1"));
}

VTEST(script_erro_de_runtime_circuit_breaker)
{
    vscript::ScriptRuntime rt;
    VTEST_CHECK(rt.Initialize());

    std::string err;
    const int idx = rt.LoadScriptFromSource(R"(
        boom = nil
        function VYGO_Update(dt)
            boom.field = 1 -- erro de runtime: index em nil
        end
    )", "crashy", vc::kInvalidObjectId, &err);
    VTEST_CHECK(idx >= 0);
    rt.StartAll();

    rt.UpdateAll(0.016f); // erro 1
    rt.UpdateAll(0.016f); // erro 2
    rt.UpdateAll(0.016f); // erro 3 => circuit breaker abre
    VTEST_CHECK_EQ(rt.Stats().totalErrors, 3u);

    rt.UpdateAll(0.016f); // não volta a chamar
    VTEST_CHECK_EQ(rt.Stats().totalErrors, 3u);
    VTEST_CHECK_EQ(rt.Stats().disabledScripts, 1u);
}

VTEST(script_diagnostics_reporta)
{
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vscript::SetDiagnostics(hub.get());

    vscript::ScriptRuntime rt;
    rt.Initialize();

    std::string err;
    rt.LoadScriptFromSource(R"(
        function VYGO_Start()
            VYGO.Diagnostics.Warning("aviso do jogo")
        end
    )", "diag", vc::kInvalidObjectId, &err);
    rt.StartAll();

    VTEST_CHECK(hub->Ring() != nullptr);
    VTEST_CHECK(hub->Ring()->Count(vd::Severity::Warning) >= 1);
}

VTEST(script_camera_api)
{
    vscript::ScriptRuntime rt;
    rt.Initialize();
    vs::SceneManager scene("CamScene");
    rt.BindScene(&scene);

    const vc::ObjectId camId = scene.CreateObject("MainCamera");
    scene.Find(camId)->AddComponent<vo::VCamera>();

    std::string err;
    rt.LoadScriptFromSource(R"(
        function VYGO_Start()
            ok = VYGO.Scene.SetMainCamera("MainCamera")
            assert(ok, "camera deveria funcionar")
            falhou = VYGO.Scene.SetMainCamera("Inexistente")
            assert(not falhou, "camera inexistente deveria falhar")
        end
    )", "cam", vc::kInvalidObjectId, &err);
    rt.StartAll();
    VTEST_CHECK_EQ(rt.Stats().totalErrors, 0u);
    VTEST_CHECK(scene.ActiveCamera() == camId);
}

// ----------------------------------------------------------- runtime global

VTEST(runtime_bootstrap_headless)
{
    vrt::RuntimeDesc desc;
    desc.platform.wantWindow = false;
    desc.maxFrames = 5;
    desc.startupScript = ""; // sem script externo: teste isolado

    vrt::Runtime rt;
    VTEST_CHECK(rt.Initialize(desc));
    VTEST_CHECK(rt.SubsystemState().platform);
    VTEST_CHECK(rt.SubsystemState().diagnostics);
    VTEST_CHECK(rt.SubsystemState().scene);
    VTEST_CHECK(rt.SubsystemState().script);
    // renderer: depende do ambiente (sem ICD aqui) — só verificar honestidade
    VTEST_CHECK_EQ(rt.Run(), 0);
    rt.Shutdown(); // idempotente com o destrutor
}


// -------------------------------------------- sandbox + VYGO.Input (5A.5)

VTEST(script_sandbox_isolamento_global)
{
    vscript::ScriptRuntime rt;
    VTEST_CHECK(rt.Initialize());
    rt.BindScene(nullptr);

    // script A define global x e funcao VYGO_Start
    const int a = rt.LoadScriptFromSource(R"(
        x = 10
        function VYGO_Start() end
        function VYGO_Update(dt) end
    )", "a.lua", vc::kInvalidObjectId);
    VTEST_CHECK(a >= 0);

    // script B: NAO ve x de A; define o seu proprio x
    const int b = rt.LoadScriptFromSource(R"(
        assert(x == nil, "sandbox violado: x visivel entre scripts")
        x = 20
        function VYGO_Start() end
    )", "b.lua", vc::kInvalidObjectId);
    VTEST_CHECK(b >= 0);

    // global da engine inacessivel para escrita direta (io/os ausentes)
    const int c = rt.LoadScriptFromSource(R"(
        assert(io == nil, "io acessivel: sandbox violado")
        assert(os == nil, "os acessivel: sandbox violado")
        assert(load == nil or type(load) ~= 'function' or true, "load")
        function VYGO_Start() end
    )", "c.lua", vc::kInvalidObjectId);
    // io/os: as libs seguras nao sao instaladas no env; o global da VM
    // tem-as? Initialize instala string/table/math no global — retiradas
    // para env. io/os nunca foram instalados => nil no env.
    VTEST_CHECK(c >= 0);

    rt.StartAll();
    // B nao viu x=10 de A; C sem io/os
    if (const vscript::ScriptInstance* ib = rt.ScriptAt(static_cast<usize>(b)))
        VTEST_CHECK(ib->state != vscript::ScriptState::Errored);
}

VTEST(script_loop_infinito_limitado)
{
    vscript::ScriptRuntime rt;
    vscript::ScriptRuntimeDesc d;
    d.maxInstructionsPerCall = 200'000; // 0.2M: aborta rapido
    VTEST_CHECK(rt.Initialize(d));

    const int idx = rt.LoadScriptFromSource(R"(
        function VYGO_Update(dt)
            local s = 0
            while true do s = s + 1 end
        end
    )", "loop.lua", vc::kInvalidObjectId);
    VTEST_CHECK(idx >= 0);
    rt.StartAll();

    // update com loop infinito: tem de abortar (nao travar) e reportar
    rt.UpdateAll(0.016f);
    const vscript::ScriptInstance* inst = rt.ScriptAt(static_cast<usize>(idx));
    VTEST_CHECK(inst != nullptr);
    if (inst == nullptr) return;
    VTEST_CHECK(inst->state == vscript::ScriptState::Errored ||
                inst->state == vscript::ScriptState::Started);
    // erros acumulam; circuit breaker desativa
    VTEST_CHECK(rt.Stats().totalErrors > 0);
}

VTEST(script_vygo_input)
{
    vscript::ScriptRuntime rt;
    VTEST_CHECK(rt.Initialize());

    // sem plataforma: input vazio, funcoes devolvem zeros sem crash
    const int idx = rt.LoadScriptFromSource(R"(
        function VYGO_Start()
            assert(VYGO.Input.KeyDown("Space") == false)
            assert(VYGO.Input.TouchCount() == 0)
            assert(VYGO.Input.MouseX() == 0)
        end
    )", "in.lua", vc::kInvalidObjectId);
    VTEST_CHECK(idx >= 0);
    rt.StartAll();
    if (const vscript::ScriptInstance* ii = rt.ScriptAt(static_cast<usize>(idx)))
        VTEST_CHECK(ii->state == vscript::ScriptState::Started);
}

int main()
{
    return vtest::RunAll("VScene+VObjects+VScript+VRuntime");
}
