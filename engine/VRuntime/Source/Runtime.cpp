// VYGO Engine — VRuntime/Runtime.cpp

#include "VRuntime/Runtime.hpp"

#include "VObjects/Object.hpp"
#include "VDiagnostics/CrashCapture.hpp"
#include "VDiagnostics/StdioCapture.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#if defined(VYGO_PLATFORM_SDL3)
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>

#if defined(VYGO_PLATFORM_SDL3)
#include "VPlatform/PlatformSDL3.hpp"
#endif

#if defined(__ANDROID__)
#include <android/log.h>
#define RT_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "VYGO", __VA_ARGS__)
#define RT_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "VYGO", __VA_ARGS__)
#else
#define RT_LOGI(...) ((void)0)
#define RT_LOGE(...) ((void)0)
#endif

namespace vygo::vrt
{

namespace
{
constexpr u16 kDiagCodeBase = 100; // códigos VRT-1xx

/// Adaptador: expõe o backend SDL3 como IPlatformSurface para o RenderSystem,
/// mantendo a VPlatform sem tipos Vulkan.
class SDL3SurfaceAdapter final : public vr::IPlatformSurface
{
public:
    explicit SDL3SurfaceAdapter(vp::ISDL3Surface* sdl) : m_sdl(sdl) {}

    [[nodiscard]] std::vector<const char*> VulkanInstanceExtensions() const override
    {
        return m_sdl ? m_sdl->VulkanInstanceExtensions() : std::vector<const char*>{};
    }

    bool CreateVulkanSurface(VkInstance instance, VkSurfaceKHR* outSurface) const override
    {
        return m_sdl && m_sdl->CreateVulkanSurface(instance, outSurface);
    }

private:
    vp::ISDL3Surface* m_sdl;
};

} // namespace

bool Runtime::Initialize(const RuntimeDesc& desc)
{
    m_desc = desc;

    // ---- 1. diagnóstico (primeiro: tudo o resto reporta para aqui) --------
    RT_LOGI("RT-01 diagnostico pronto (hub VYGO)");
    m_diag = vd::DiagnosticsHub::CreateDefault(desc.colorConsole);
    m_status.diagnostics = true;
    m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, kDiagCodeBase + 1),
                   "diagnostico pronto");

    // ---- 1a. bloco 10 (terminal): printf/stderr -> ring (tee ao logcat/
    // consola); logs da SDL via callback — nada se perde fora do editor.
    vd::StdioCapture::Initialize(m_diag.get());
#if defined(VYGO_PLATFORM_SDL3)
    SDL_SetLogOutputFunction(
        [](void* userdata, int category, SDL_LogPriority priority,
           const char* message)
        {
            auto* hub = static_cast<vd::DiagnosticsHub*>(userdata);
            if (hub == nullptr || message == nullptr) return;
            vd::Severity sev = vd::Severity::Info;
            if (priority >= SDL_LOG_PRIORITY_ERROR) sev = vd::Severity::Error;
            else if (priority == SDL_LOG_PRIORITY_WARN)
                sev = vd::Severity::Warning;
            hub->Report(sev, VYGO_DIAG_CODE(Diagnostics, 61),
                        std::string("[SDL] ") + message);
        },
        m_diag.get());
    SDL_SetLogPriorities(SDL_LOG_PRIORITY_INFO); // tudo relevante
#endif

    // ---- 1b. captura de crash (bloco 8): handlers de sinais + terminate
    // + incidentes (import/gravação/shaders) + relatórios em ficheiro.
    // A pasta é PRIVADA da app (vp::AppFilesDir — única camada de
    // plataforma): sobrevive a trocas de projecto. Falha silenciosa =
    // captura desligada (nunca impede a engine de arrancar).
    if (vd::CrashCapture::Initialize(vp::AppFilesDir(), m_diag.get()))
    {
        for (const std::string& w : vd::CrashCapture::StartupWarnings())
            m_diag->Report(vd::Severity::Warning,
                           VYGO_DIAG_CODE(Runtime, kDiagCodeBase + 50),
                           "fecho inesperado na sessao anterior — " + w,
                           {}, vd::CrashCapture::ReportsDir());
    }

    // ---- 2. plataforma ----------------------------------------------------
    RT_LOGI("RT-02 plataforma: inicializando SDL3 (janela=%d, %ux%u)",
            (int)desc.platform.wantWindow,
            desc.platform.windowWidth, desc.platform.windowHeight);
    // 5B.7 (VRT-002): erros de SDL/janela reportados no hub (VPL-xxx).
    // Antes, SetSDL3Diagnostics nunca era chamado — falhas da SDL ficavam
    // apenas no logcat, fora do diagnóstico da engine.
    vp::SetSDL3Diagnostics(m_diag.get());
    // A fábrica devolve o backend JÁ INICIALIZADO (com degradação headless
    // documentada quando o backend de janela falha). Nunca chamar
    // m_platform->Initialize() de novo: era a 2.ª inicialização que gerava
    // o 2.º SDL_CreateWindow ("Android only supports one window", VRT-002).
    m_platform = vp::CreatePlatform(desc.platform);
    if (m_platform == nullptr)
    {
        RT_LOGE("RT-02 plataforma falhou a inicializacao (ver erros SDL acima)");
        m_diag->Report(vd::Severity::Critical, VYGO_DIAG_CODE(Runtime, 2),
                       "plataforma falhou a inicializacao — encerrando");
        return false;
    }
    m_status.platform = true;
    RT_LOGI("RT-03 plataforma pronta (backend=%s)", m_platform->BackendName());
    m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 3),
                   std::string("plataforma pronta (backend=") + m_platform->BackendName() + ")",
                   {}, desc.platform.appName);

    // ---- 3. renderer Vulkan ------------------------------------------------
    // ETAPA 4 (CI): wantRenderer=false salta o Vulkan por completo
    // (testes de plataforma VRT-002 — ver comentário no RuntimeDesc).
    // superfície (se o backend a disponibilizar) — necessária ANTES da
    // instância para pedir as extensões certas (usada também no passo 6)
    vp::ISDL3Surface* sdlSurface = vp::AsSDL3Surface(m_platform.get());

    if (desc.wantRenderer)
    {
    RT_LOGI("RT-04 renderer Vulkan: minimo VK_API_VERSION_1_1; 1.2/1.3 nao sao exigidos");
    vr::SetDiagnostics(m_diag.get());
    vr::SetSwapchainDiagnostics(m_diag.get());
    vr::SetRenderSystemDiagnostics(m_diag.get());

    const vr::RendererState rs = [&]()
    {
        m_renderer = std::make_unique<vr::RendererContext>();
        vr::RendererDesc rdesc = desc.renderer;
        if (sdlSurface != nullptr && m_platform->HasWindow())
        {
            // juntar as extensões de superfície pedidas pela plataforma
            const std::vector<const char*> sdlExts = sdlSurface->VulkanInstanceExtensions();
            rdesc.requiredInstanceExtensions.insert(
                rdesc.requiredInstanceExtensions.end(), sdlExts.begin(), sdlExts.end());
            RT_LOGI("RT-04a extensoes de superficie pedidas pela SDL: %u",
                    static_cast<u32>(sdlExts.size()));
        }
        return m_renderer->Initialize(rdesc);
    }();

    [[maybe_unused]] auto rendererNotes = [&]()
    {
        std::string out;
        for (const std::string& note : m_renderer->Trace().notes)
            out += "  - " + note + "\n";
        return out;
    };

    if (rs == vr::RendererState::DeviceReady || rs == vr::RendererState::SurfaceReady)
    {
        m_status.rendererDevice = true;
        m_status.rendererInstance = true;
        RT_LOGI("RT-04b Vulkan device pronto: %s (%s)",
                m_renderer->PhysicalDevice().name.c_str(),
                m_renderer->DescribeState().c_str());
        m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 4),
                       std::string("Vulkan pronto: ") + m_renderer->PhysicalDevice().name,
                       {}, m_renderer->DescribeState());
    }
    else if (rs == vr::RendererState::InstanceReady)
    {
        m_status.rendererInstance = true;
        RT_LOGE("RT-04b instancia Vulkan sem device: %s\n%s",
                m_renderer->DescribeState().c_str(), rendererNotes().c_str());
        m_diag->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Runtime, 5),
                       "instancia Vulkan criada mas sem GPU/ICD — engine corre sem renderizacao",
                       {}, m_renderer->DescribeState());
    }
    else if (rs == vr::RendererState::LoaderReady)
    {
        RT_LOGE("RT-04b loader Vulkan sem instancia\n%s", rendererNotes().c_str());
        m_diag->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Runtime, 6),
                       "loader Vulkan presente mas instancia nao criada");
    }
    else
    {
        RT_LOGE("RT-04b Vulkan indisponivel (estado=%s)\n%s",
                m_renderer->DescribeState().c_str(), rendererNotes().c_str());
        m_diag->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Runtime, 7),
                       "Vulkan indisponivel neste ambiente — engine continua sem renderizacao");
    }
    } // wantRenderer — ETAPA 4: sem Vulkan (testes de plataforma VRT-002)
    else
    {
        RT_LOGI("RT-04 wantRenderer=false: sem Vulkan (contrato de plataforma)");
        m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 6),
                       "wantRenderer=false — runtime sem renderizacao (teste de plataforma)");
    }

    // ---- 4. cena ------------------------------------------------------------
    RT_LOGI("RT-05 cena: criando SceneManager ('%s')", desc.startupSceneName.c_str());
    m_scene = std::make_unique<vs::SceneManager>(desc.startupSceneName);
    m_status.scene = true;
    SetupDefaultScene();
    m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 8),
                   "cena preparada", {}, desc.startupSceneName);

    // ---- 5. scripts ---------------------------------------------------------
    RT_LOGI("RT-06 scripts Lua 5.4: inicializando ScriptRuntime");
    vscript::SetDiagnostics(m_diag.get());
    m_scripts = std::make_unique<vscript::ScriptRuntime>();
    if (m_scripts->Initialize(desc.script))
    {
        m_status.script = true;
        m_scripts->BindScene(m_scene.get());
        // 5A.5: input da plataforma disponível nos scripts (VYGO.Input)
        m_scripts->BindPlatform(m_platform.get());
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

    // ---- 6. render system (Marco 2) ----------------------------------------
    if (m_status.rendererDevice)
    {
        RT_LOGI("RT-07 render system: surface/swapchain/pipelines");
        m_renderSystem = std::make_unique<vr::RenderSystem>();

        vr::RenderSystemDesc rsDesc;
        rsDesc.vsync = desc.platform.vsync;
        // FASE1/F2: propagar offscreen do RendererDesc (o campo existia
        // mas NUNCA chegava ao RenderSystem — callers offscreen (testes
        // de plataforma com ICD lavapipe: swapchain no driver offscreen
        // da SDL deadlocka) obtinham swapchain na mesma).
        rsDesc.offscreen = desc.renderer.offscreen;
        rsDesc.offscreenWidth = desc.renderer.offscreenWidth;
        rsDesc.offscreenHeight = desc.renderer.offscreenHeight;

        vp::NativeWindowHandle native = m_platform->NativeWindow();
        const u32 w = (native.valid && native.width > 0) ? native.width : desc.platform.windowWidth;
        const u32 h = (native.valid && native.height > 0) ? native.height : desc.platform.windowHeight;

        // Bloco 1: o adapter tem de viver tanto como o RenderSystem —
        // ele guarda o ponteiro CRU para RecreateSurface (voltar do
        // selector SAF). unique_ptr local = use-after-free no primeiro
        // restauro de janela (ASAN: heap-use-after-free em
        // RenderSystem::RecreateSurface <- EditorFrameHook).
        m_surfaceAdapter = std::make_unique<SDL3SurfaceAdapter>(sdlSurface);
        if (m_renderSystem->Initialize(m_renderer.get(), m_surfaceAdapter.get(),
                                       w, h, rsDesc))
        {
            RT_LOGI("RT-07a render system pronto (%ux%u)", w, h);
            m_sceneRenderer = std::make_unique<vr::SceneRenderer>();
            m_sceneRenderer->Initialize(m_renderSystem.get());
            // ETAPA 4 (raiz do SEGV na CI): pool de texturas com dummy —
            // sem isto o material default do PBR fica com descriptors
            // NUNCA escritos => primeiro draw PNU => SEGV no driver
            // (lavapipe; o editor já o fazia — faltava ao Runtime)
            m_sceneRenderer->textures.Initialize(m_renderSystem.get());
            m_editorCamera.PresetEditor();
            m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 13),
                           "render system pronto (viewport ativo)",
                           {}, std::to_string(w) + "x" + std::to_string(h));
        }
        else
        {
            RT_LOGE("RT-07b render system falhou (surface/swapchain/pipeline); ver diagnostico VRE");
            m_diag->Report(vd::Severity::Warning, VYGO_DIAG_CODE(Runtime, 14),
                           "render system falhou (sem superficie?) — engine corre headless");
            m_renderSystem.reset();
        }
    }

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
        // ETAPA 2 (autosave): WILL_ENTER_BACKGROUND => gravar AGORA,
        // antes de o SO suspender o processo (pode ser o último CPU
        // que a app recebe antes de ser morta pelo Android)
        if (m_platform->ConsumeEnteringBackground())
            NotifyGoingToBackground();
        if (lc == vp::AppLifecycle::Stopped || lc == vp::AppLifecycle::Terminated)
            running = false;

        // 3. tempo
        m_clock.Tick();

        // 4. hook do editor (antes da câmara: pode consumir input)
        if (m_editorHook) m_editorHook(m_editorHookUser);

        // 5. câmara do editor (input deste frame)
        if (m_renderSystem) PumpCameraInput();

        // 6. scripts: VYGO_Update(dt)
        if (m_status.script && lc == vp::AppLifecycle::Running)
            m_scripts->UpdateAll(m_clock.Frame().delta);

        // 7. render frame
        if (m_renderSystem && m_sceneRenderer &&
            lc != vp::AppLifecycle::Stopped)
        {
            RenderOneFrame();
        }

        // 8. fim de frame (limpa transições/deltas de input)
        m_platform->MutableInput().EndFrame();
        frame++;
        if (m_desc.maxFrames > 0 && frame >= m_desc.maxFrames) running = false;
    }

    m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 22),
                   "ciclo principal terminado", {}, std::to_string(frame) + " frames");    return 0;
}

// ETAPA 2 (autosave): o bridge Android (onPause da Activity) ou o
// evento WILL_ENTER_BACKGROUND do SDL chamam isto — o hook do editor
// grava a cena antes de o processo poder ser morto. Idempotente por
// evento (chamar a mais só repete o save, que é atómico).
void Runtime::NotifyGoingToBackground()
{
    if (m_backgroundHook != nullptr)
        m_backgroundHook(m_backgroundHookUser);
}

void Runtime::Shutdown()
{
    if (!m_initialized) return;

    m_events.Publish({vc::EventType::EngineShutdown});

    // bloco 8: encerramento LIMPO — marca a sessão (a próxima execução só
    // avisa de crashes se ESTA sessão morreu a crashe).
    vd::CrashCapture::Shutdown();
    vd::StdioCapture::Shutdown(); // bloco 10: devolve stdout/stderr

    // ordem inversa: texturas da cena (SceneRenderer) ANTES do device;
    // depois render → scripts → cena → renderer → plataforma → diagnóstico
    m_sceneRenderer.reset();
    if (m_renderSystem) { m_renderSystem->Shutdown(); m_renderSystem.reset(); }
    if (m_scripts) { m_scripts->Shutdown(); m_scripts.reset(); }
    if (m_scene)   { m_scene->Clear(); m_scene.reset(); }
    if (m_renderer){ m_renderer->Shutdown(); m_renderer.reset(); }
    if (m_platform){ m_platform->Shutdown(); m_platform.reset(); }

    if (m_diag)
    {
        m_diag->Report(vd::Severity::Info, VYGO_DIAG_CODE(Runtime, 30),
                       "encerramento completo — " + m_diag->Summary());
    }

    // 5B.7 (use-after-free): os módulos guardam ponteiros globais para o hub
    // injetado em Initialize (g_hub/g_sdlHub/...). Sem isto, o próximo
    // Report() de qualquer módulo — por exemplo o de um ScriptRuntime de
    // teste após este Runtime — usava o hub já destruído (SEGFAULT em
    // DiagnosticsHub::FindChannel; backtrace real capturado em
    // test_scene_script com ICD Vulkan ativo).
    vscript::SetDiagnostics(nullptr);
    vr::SetDiagnostics(nullptr);
    vr::SetSwapchainDiagnostics(nullptr);
    vr::SetRenderSystemDiagnostics(nullptr);
#if defined(VYGO_PLATFORM_SDL3)
    vp::SetSDL3Diagnostics(nullptr);
#endif

    m_diag.reset();
    m_initialized = false;
}

void Runtime::PumpCameraInput()
{
    // FASE 4 (bloco 4): no MODO PLAY não se orbita — a vista é da
    // câmara da cena e a orbital fica exactamente como estava (para o
    // regresso à edição ser sem surpresas).
    if (m_playCamera) return;

    const vp::InputState& in = m_platform->Input();

    // ---- M6: arbitragem — um input consumido pela UI do editor ou por um
    // drag de gizmo NUNCA alimenta a câmara. O hook corre ANTES deste
    // passo e decide via SetCameraInputSuppressed(). Era a raiz de
    // "tocar num painel mexe a viewport" e "o cubo salta ao arrastar".
    if (m_cameraSuppressed)
    {
        m_pinchLastDist = -1.0f; // repõe o pinch para o próximo gesto
        m_cameraSuppressed = false; // flag por frame
        return;
    }

    vo::CameraInput ci;
    ci.mode = m_cameraNavMode;

    // órbita: botão esquerdo; pan: botão direito/meio ou shift+esquerdo.
    // Os deltas vêm do backend em pontos lógicos (M6: touch→mouse
    // sintético usa window->w/h, o mesmo espaço da UI).
    const bool left   = in.mouseDown[static_cast<usize>(vp::MouseButton::Left)];
    const bool right  = in.mouseDown[static_cast<usize>(vp::MouseButton::Right)];
    const bool middle = in.mouseDown[static_cast<usize>(vp::MouseButton::Middle)];
    const bool shift  = in.keyDown[60 /*VKey::LShift*/];

    if (left && !shift)      { ci.orbitDX = in.mouseDX; ci.orbitDY = in.mouseDY; }
    else if (right || middle || (left && shift))
                             { ci.panDX = in.mouseDX;    ci.panDY = in.mouseDY; }

    // zoom: roda do rato
    ci.zoomDelta = in.wheelDelta;

    // ---- toque (M9/A5): pinch/pan sobre os DOIS primeiros dedos ATIVOS
    // (ActiveFingers percorre touchDown[] — imune a buracos: levantar o
    // 1.º dedo deixa o 2.º no slot 1 e o pinch continua correto com os
    // dedos restantes; antes o touchCount por limite de slots contava
    // buracos e o pinch media contra (0,0) → zoom disparava sozinho).
    // 1 dedo segue pelo rato emulado (M9/A2: PlatformSDL3 acumula
    // mouseDX/DY a partir dos deltas do dedo lead). Estado POR INSTÂNCIA.
    usize pair[2] = {0, 0};
    const u8 active = in.ActiveFingers(pair, 2);
    if (active >= 2)
    {
        const f32 x0 = in.touchX[pair[0]], y0 = in.touchY[pair[0]];
        const f32 x1 = in.touchX[pair[1]], y1 = in.touchY[pair[1]];
        const f32 dx = x1 - x0, dy = y1 - y0;
        const f32 dist = std::sqrt(dx * dx + dy * dy); // L2 real
        const f32 cxs = (x0 + x1) * 0.5f, cys = (y0 + y1) * 0.5f;
        if (m_pinchLastDist > 0.0f)
        {
            ci.zoomDelta += (dist - m_pinchLastDist) * 0.004f; // pinch→zoom
            ci.panDX = cxs - m_pinchLastCx;
            ci.panDY = cys - m_pinchLastCy;
        }
        m_pinchLastDist = dist;
        m_pinchLastCx = cxs;
        m_pinchLastCy = cys;
        // 2 dedos ativos: nunca orbitar (conflito com pinch/pan)
        ci.orbitDX = 0.0f;
        ci.orbitDY = 0.0f;
    }
    else if (m_pinchLastDist >= 0.0f)
    {
        // dedos levantaram: repõe o estado do gesto
        m_pinchLastDist = -1.0f;
    }

    // movimento livre WASD + QE (códigos lógicos VKey do backend SDL3:
    // A=4..Z=29 por ordem alfabética)
    ci.freeForward = in.keyDown[26 /*W*/];
    ci.freeBack    = in.keyDown[22 /*S*/];
    ci.freeLeft    = in.keyDown[4  /*A*/];
    ci.freeRight   = in.keyDown[7  /*D*/];
    ci.freeUp      = in.keyDown[8  /*E*/];
    ci.freeDown    = in.keyDown[20 /*Q*/];

    m_editorCamera.Update(ci, m_clock.Frame().delta);
}

// FASE5 (gizmos): projecção do frame — ÚNICA fonte para desenhar E para
// o toque. RenderOneFrame chama isto; CursorRay/TouchRay também. Não
// há "aspecto da área livre": o render desenha na janela inteira, logo
// o raio tem de nascer da janela inteira (aspecto da janela).
vc::math::Mat4 Runtime::ComputeViewProj() const
{
    if (m_renderSystem == nullptr || m_scene == nullptr)
        return vc::math::Mat4::Identity();
    const f32 aspect = m_renderSystem->Aspect();

    // MODO PLAY: câmara da cena (VCamera activa). Fallback: orbital.
    vo::VObject* sceneCamObj =
        m_playCamera ? m_scene->Find(m_scene->ActiveCamera()) : nullptr;
    if (sceneCamObj != nullptr)
    {
        const vc::math::Mat4 world = sceneCamObj->WorldMatrix();
        const vc::math::Mat4 view = vc::math::Mat4::Inverse(world);
        const vo::VCamera* cam = sceneCamObj->FindComponent<vo::VCamera>();
        const vc::math::Mat4 proj = (cam != nullptr)
            ? cam->Projection(aspect)
            : m_editorCamera.ProjectionMatrix(aspect);
        return proj * view;
    }
    return m_editorCamera.ProjectionMatrix(aspect) *
           m_editorCamera.ViewMatrix();
}

void Runtime::RenderOneFrame()
{
    // P3+FIX 9 (ecrã escuro): janela restaurada. NO ANDROID o
    // ANativeWindow foi RECONSTRUÍDO em background — a VkSurfaceKHR
    // antiga aponta para uma janela morta (só recriar a swapchain
    // deixava o ecrã preto): recria a SUPERFÍCIE pela plataforma (SDL,
    // janela actual) e DEPOIS a swapchain. No DESKTOP o EXPOSED é
    // benigno (a superfície X11/Wayland continua válida — destruí-la a
    // meio da sessão crasheia o llvmpipe; reproduzido com
    // xvfb+lavapipe): só recria a swapchain sobre a MESMA superfície.
    // AUDITORIA A1: VYGO_ANDROID só existe no ALVO vygo-editor
    // (runtime/CMakeLists.txt); o Runtime.cpp compila no vygo_engine e
    // nunca via aquele ramo. VYGO_PLATFORM_ANDROID é definido pelo
    // CMake raiz para TODOS os alvos Android — é ele que decide aqui.
    // Log de PROVA (A1): o ramo entra vê-se no logcat por
    //   adb logcat -s VYGO | grep FIX9
    if (m_platform->ConsumeWindowRestored() && m_renderSystem != nullptr)
    {
        const vp::NativeWindowHandle rn = m_platform->NativeWindow();
        const u32 rw = (rn.valid && rn.width > 0)
            ? rn.width : m_renderSystem->Width();
        const u32 rh = (rn.valid && rn.height > 0)
            ? rn.height : m_renderSystem->Height();
#if defined(VYGO_PLATFORM_ANDROID)
        std::printf("[VYGO] FIX9: janela restaurada — RAMO ANDROID activo "
                    "(VYGO_PLATFORM_ANDROID=%d)\n",
                    VYGO_PLATFORM_ANDROID);
        if (m_renderSystem->RecreateSurface(rw, rh))
        {
            m_diag->Report(vd::Severity::Info,
                           VYGO_DIAG_CODE(Runtime, 23),
                           "janela restaurada — superfície+swapchain recriadas",
                           {}, std::to_string(rw) + "x" + std::to_string(rh));
            std::printf("[VYGO] FIX9: superfície+swapchain recriadas "
                        "(%ux%u) após restauro da janela\n", rw, rh);
        }
        else
        {
            // Bloco 1: a recriação falhou (janela ainda sem superfície
            // ANative). SALTAR o frame — o RenderFrame nunca toca numa
            // swapchain morta; o próximo EXPOSED/RESTORED volta a tentar.
            m_diag->Report(vd::Severity::Warning,
                           VYGO_DIAG_CODE(Runtime, 24),
                           "janela restaurada — falha ao recriar superfície; "
                           "frame saltado, nova tentativa no próximo restauro");
            std::printf("[VYGO] FIX9: falha ao recriar superfície "
                        "(frame saltado; tenta de novo no próximo restauro)\n");
            m_platform->MutableInput().EndFrame();
            return; // sem render nesta iteração
        }
#else
        m_renderSystem->NotifyResize(rw, rh);
        std::printf("[VYGO] P3: janela restaurada — swapchain a recriar "
                    "(%ux%u)\n", rw, rh);
#endif
    }

    // resize pendente?
    const vp::NativeWindowHandle native = m_platform->NativeWindow();
    if (native.valid && (native.width != m_renderSystem->Width() ||
                         native.height != m_renderSystem->Height()))
    {
        m_renderSystem->NotifyResize(native.width, native.height);
    }

    // coleta itens da cena
    std::vector<vr::RenderItem> items;

    // FASE5 (gizmos): projecção ÚNICA (helper partilhado com o toque —
    // ComputeViewProj). MODO PLAY pela CÂMARA DA CENA; sem câmara na
    // cena: fallback para a orbital do editor.
    const vc::math::Mat4 viewProj = ComputeViewProj();
    vo::VObject* sceneCamObj =
        m_playCamera ? m_scene->Find(m_scene->ActiveCamera()) : nullptr;
    if (sceneCamObj != nullptr)
    {
        const vc::math::Mat4 world = sceneCamObj->WorldMatrix();
        const vc::math::Vec3 eye{world.m[3][0], world.m[3][1],
                                world.m[3][2]};
        m_sceneRenderer->CollectFramePlay(
            *m_scene, {viewProj, eye}, items);
    }
    else
    {
        m_sceneRenderer->CollectFrame(*m_scene, m_editorCamera, items);
    }

    m_renderSystem->RenderFrame(items, viewProj, &m_sceneRenderer->textures);
    m_sceneRenderer->gizmos.Clear();
    // FASE 4 (bloco 3): wireframes dos colisores (mesma vida por frame)
    m_sceneRenderer->colliders.Clear();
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
