// VYGO Engine — VRuntime/Runtime.cpp

#include "VRuntime/Runtime.hpp"

#include "VObjects/Object.hpp"

#include <algorithm>
#include <cstdio>

namespace vygo::vrt
{

namespace
{
constexpr u16 kDiagCodeBase = 100; // códigos VRT-1xx
}

bool Runtime::Initialize(const RuntimeDesc& desc)
{
    m_desc = desc;

    // ---- 1. diagnóstico (primeiro: tudo o resto reporta para aqui) --------
    m_diag = vd::DiagnosticsHub::CreateDefault(desc.colorConsole);
    m_status.diagnostics = true;
    m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, kDiagCodeBase + 1),
                   "diagnostico pronto");

    // ---- 2. plataforma ----------------------------------------------------
    m_platform = vp::CreatePlatform(desc.platform);
    if (m_platform == nullptr || !m_platform->Initialize(desc.platform))
    {
        m_diag->Report(vd::Severity::Critical, VYGO_DIAG_CODE(Runtime, 2),
                       "plataforma falhou a inicializacao — encerrando");
        return false;
    }
    m_status.platform = true;
    m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 3),
                   std::string("plataforma pronta (backend=") + m_platform->BackendName() + ")",
                   {}, desc.platform.appName);

    // ---- 3. renderer Vulkan ------------------------------------------------
    vr::SetDiagnostics(m_diag.get());
    const vr::RendererState rs = [&]()
    {
        m_renderer = std::make_unique<vr::RendererContext>();
        return m_renderer->Initialize(desc.renderer);
    }();

    if (rs == vr::RendererState::DeviceReady || rs == vr::RendererState::SurfaceReady)
    {
        m_status.rendererDevice = true;
        m_status.rendererInstance = true;
        m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 4),
                       std::string("Vulkan pronto: ") + m_renderer->PhysicalDevice().name,
                       {}, m_renderer->DescribeState());
    }
    else if (rs == vr::RendererState::InstanceReady)
    {
        m_status.rendererInstance = true;
        m_diag->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Runtime, 5),
                       "instancia Vulkan criada mas sem GPU/ICD — engine corre sem renderizacao",
                       {}, m_renderer->DescribeState());
    }
    else if (rs == vr::RendererState::LoaderReady)
    {
        m_diag->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Runtime, 6),
                       "loader Vulkan presente mas instancia nao criada");
    }
    else
    {
        m_diag->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Runtime, 7),
                       "Vulkan indisponivel neste ambiente — engine continua sem renderizacao");
    }

    // ---- 4. cena ------------------------------------------------------------
    m_scene = std::make_unique<vs::SceneManager>(desc.startupSceneName);
    m_status.scene = true;
    SetupDefaultScene();
    m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 8),
                   "cena preparada", {}, desc.startupSceneName);

    // ---- 5. scripts ---------------------------------------------------------
    vscript::SetDiagnostics(m_diag.get());
    m_scripts = std::make_unique<vscript::ScriptRuntime>();
    if (m_scripts->Initialize(desc.script))
    {
        m_status.script = true;
        m_scripts->BindScene(m_scene.get());
        m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 9),
                       "runtime Lua 5.4 pronto (API VYGO instalada)");

        if (!desc.startupScript.empty())
        {
            std::string err;
            const int idx = m_scripts->LoadScript(desc.startupScript, vc::kInvalidObjectId, &err);
            if (idx >= 0)
                m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 10),
                               "script de arranque carregado", {}, desc.startupScript);
            else
                m_diag->Report(vd::Severity::Error, VYGO_DIAG_CODE(Runtime, 11),
                               "falha ao carregar script de arranque: " + err,
                               {}, desc.startupScript);
        }
    }
    else
    {
        m_diag->Report(vd::Severity::Error, VYGO_DIAG_CODE(Runtime, 12),
                       "runtime Lua falhou a inicializacao — jogo corre sem scripts");
    }

    m_events.Publish({vc::EventType::EngineStarted});
    m_initialized = true;
    return true;
}

void Runtime::SetupDefaultScene()
{
    // câmara principal
    const vc::ObjectId camId = m_scene->CreateObject("MainCamera");
    if (vo::VObject* cam = m_scene->Find(camId))
    {
        auto* camComp = cam->AddComponent<vo::VCamera>();
        camComp->fovYDegrees = 60.0f;
        cam->GetTransform()->position = {0.0f, 2.0f, 5.0f};
        m_scene->SetActiveCamera(camId);
    }

    // objeto 3D de exemplo (cubo placeholder — geometria real chega com meshes)
    const vc::ObjectId cubeId = m_scene->CreateObject("Cube");
    if (vo::VObject* cube = m_scene->Find(cubeId))
    {
        auto* mr = cube->AddComponent<vo::VMeshRenderer>();
        mr->meshName = "cube"; // referência lógica; renderização chega no marco 2
        cube->GetTransform()->position = {0.0f, 0.0f, 0.0f};
    }

    // luz (placeholder para o futuro sistema de iluminação)
    m_scene->CreateObject("DirectionalLight");
}

int Runtime::Run()
{
    if (!m_initialized)
    {
        m_diag->Report(vd::Severity::Critical, VYGO_DIAG_CODE(Runtime, 20),
                       "Run() chamado sem Initialize() com sucesso");
        return 1;
    }

    m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 21),
                   "ciclo principal iniciado");

    // scripts: VYGO_Start
    if (m_status.script) m_scripts->StartAll();

    i32 frame = 0;
    bool running = true;
    while (running)
    {
        StampDiagnostics();

        // 1. eventos do SO (janela/input/quit)
        if (!m_platform->PumpEvents()) running = false;

        // 2. ciclo de vida (Android: pausa quando invisível)
        const vp::AppLifecycle lc = m_platform->Lifecycle();
        if (lc == vp::AppLifecycle::Stopped || lc == vp::AppLifecycle::Terminated)
            running = false;

        // 3. tempo
        m_clock.Tick();

        // 4. scripts: VYGO_Update(dt)
        if (m_status.script && lc == vp::AppLifecycle::Running)
            m_scripts->UpdateAll(m_clock.Frame().delta);

        // 5. (marco 2) render frame
        // if (m_status.rendererDevice) RenderFrame();

        // 6. fim de frame (limpa transições de input)
        frame++;
        if (m_desc.maxFrames > 0 && frame >= m_desc.maxFrames) running = false;
    }

    m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 22),
                   "ciclo principal terminado", {}, std::to_string(frame) + " frames");
    return 0;
}

void Runtime::Shutdown()
{
    if (!m_initialized) return;

    m_events.Publish({vc::EventType::EngineShutdown});

    // ordem inversa: scripts → cena → renderer → plataforma → diagnóstico
    if (m_scripts) { m_scripts->Shutdown(); m_scripts.reset(); }
    if (m_scene)   { m_scene->Clear(); m_scene.reset(); }
    if (m_renderer){ m_renderer->Shutdown(); m_renderer.reset(); }
    if (m_platform){ m_platform->Shutdown(); m_platform.reset(); }

    if (m_diag)
    {
        m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 30),
                       "encerramento completo — " + m_diag->Summary());
    }
    m_diag.reset();
    m_initialized = false;
}

void Runtime::StampDiagnostics()
{
    m_diag->Stamp(m_clock.Elapsed(), m_clock.Frame().frame);
}

std::string Runtime::StatusReport() const
{
    std::string r;
    r += "VYGO Engine — estado dos subsistemas\n";
    r += "  diagnostico : " + std::string(m_status.diagnostics ? "OK" : "FALHOU") + "\n";
    r += "  plataforma  : " + std::string(m_status.platform ? "OK" : "FALHOU")
       + " (" + (m_platform ? m_platform->BackendName() : "-") + ")\n";
    r += "  vulkan inst: " + std::string(m_status.rendererInstance ? "OK" : "indisponivel") + "\n";
    r += "  vulkan disp: " + std::string(m_status.rendererDevice ? "OK" : "indisponivel") + "\n";
    if (m_renderer && m_renderer->IsDeviceReady())
        r += "  gpu        : " + m_renderer->PhysicalDevice().name + "\n";
    r += "  cena       : " + std::string(m_status.scene ? "OK" : "FALHOU")
       + " (" + std::to_string(m_scene ? m_scene->ObjectCount() : 0) + " objetos)\n";
    r += "  scripts    : " + std::string(m_status.script ? "OK" : "indisponivel") + "\n";
    return r;
}

} // namespace vygo::vrt
