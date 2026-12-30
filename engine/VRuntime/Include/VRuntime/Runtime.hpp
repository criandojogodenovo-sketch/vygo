// VYGO Engine — VRuntime/Runtime.hpp
// Orquestrador da engine: inicializa subsistemas por ordem, executa o ciclo
// principal e encerra na ordem inversa. Falha de um subsistema não derruba
// os outros (degradação controlada, registada em diagnóstico).

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"
#include "VCore/Time.hpp"
#include "VCore/EventBus.hpp"
#include "VDiagnostics/Diagnostics.hpp"
#include "VPlatform/Platform.hpp"
#include "VRenderer/Renderer.hpp"
#include "VRenderer/RenderSystem.hpp"
#include "VRenderer/SceneRenderer.hpp"
#include "VScene/Scene.hpp"
#include "VScript/ScriptRuntime.hpp"
#include "VObjects/CameraController.hpp"

#include <memory>
#include <string>

namespace vygo::vrt
{

/// Configuração do runtime.
struct RuntimeDesc
{
    vp::PlatformDesc   platform;
    vr::RendererDesc   renderer;
    vscript::ScriptRuntimeDesc script;
    std::string        startupSceneName = "MainScene";
    /// Script de arranque (caminho .lua) — vazio => sem script inicial.
    std::string        startupScript;
    /// Frames a executar quando <= 0 => até quit (headless de CI usa > 0).
    i32                maxFrames = -1;
    /// Sem cor ANSI na consola (CI/logs redirecionados).
    bool               colorConsole = true;
    /// CI/ETAPA 4: NÃO criar instância/dispositivo Vulkan. Para testes
    /// cujo contrato é da PLATAFORMA (janelas VRT-002): o lavapipe 26.2
    /// (ubuntu-26.04 CI) crasheia NUMA THREAD PRÓPRIA no primeiro draw
    /// PBR quando a instância tem as extensões de surface da SDL
    /// offscreen (SEGV dentro de libvulkan_lvp.so, thread T5 criada no
    /// vkCreateDevice — ver ASan do job gcc). O render continua coberto
    /// pelos suites renderer/render_offscreen/assets e pelo E2E do
    /// editor (xvfb com X11 real, onde o driver não crasha).
    bool               wantRenderer = true;
};

/// Estado dos subsistemas para relatório honesto.
struct SubsystemStatus
{
    bool platform = false;
    bool diagnostics = false;
    bool rendererDevice = false; // true apenas com device pronto
    bool rendererInstance = false;
    bool scene = false;
    bool script = false;
};

/// Runtime principal da VYGO.
class Runtime
{
public:
    Runtime() = default;
    ~Runtime() { Shutdown(); }

    VYGO_NON_COPYABLE(Runtime);

    /// Inicializa todos os subsistemas (ordem documentada em ARCHITECTURE.md).
    /// Devolve false apenas se a plataforma falhar (nada mais corre sem ela).
    bool Initialize(const RuntimeDesc& desc);

    /// Ciclo principal. Devolve código de saída (0 = sucesso).
    int  Run();

    /// Encerra subsistemas na ordem inversa. Idempotente.
    void Shutdown();

    // acesso para aplicações embutidas / testes
    [[nodiscard]] vs::SceneManager&        Scene()       { return *m_scene; }
    [[nodiscard]] vscript::ScriptRuntime&  Scripts()     { return *m_scripts; }
    [[nodiscard]] vr::RendererContext&     Renderer()    { return *m_renderer; }
    [[nodiscard]] vp::IPlatform*           Platform()    { return m_platform.get(); }
    [[nodiscard]] vd::DiagnosticsHub&      Diag()        { return *m_diag; }
    [[nodiscard]] vc::EventBus&            Events()      { return m_events; }
    [[nodiscard]] vc::Clock&               Clock()       { return m_clock; }
    [[nodiscard]] const SubsystemStatus&   SubsystemState() const { return m_status; }

    // ---- render (Marco 2) ----
    /// RenderSystem (nulo se Vulkan indisponível).
    [[nodiscard]] vr::RenderSystem*        Render()      { return m_renderSystem.get(); }
    /// SceneRenderer: coleta itens da cena para o frame.
    [[nodiscard]] vr::SceneRenderer*       SceneRenderer() { return m_sceneRenderer.get(); }
    /// Câmara orbital do editor.
    [[nodiscard]] vo::CameraController&    EditorCamera() { return m_editorCamera; }
    /// Última contagem de draw calls (diagnóstico).
    [[nodiscard]] u64 DrawCalls() const
    {
        return m_renderSystem ? m_renderSystem->Stats().drawCalls : 0;
    }

    // ---- hooks do editor (Marco 3) ----
    /// Callback por frame (após eventos, antes da câmara/scripts).
    /// O editor recebe controlo: UI, gizmos, consumo de input.
    void SetEditorHook(void* user, void (*fn)(void*))
    {
        m_editorHookUser = user;
        m_editorHook = fn;
    }

    /// ETAPA 2 (autosave): chamado UMA VEZ quando a app vai para
    /// background (WILL_ENTER_BACKGROUND / Android onPause) — antes de
    /// o SO poder matar o processo. O editor grava a cena aqui.
    void SetBackgroundHook(void* user, void (*fn)(void*))
    {
        m_backgroundHookUser = user;
        m_backgroundHook = fn;
    }

    /// ETAPA 2 (autosave): dispara o hook de background AGORA (chamado
    /// também pelo bridge Android quando o onPause chega pela Activity
    /// antes do evento SDL). Seguro chamar mais do que uma vez.
    void NotifyGoingToBackground();

    // ---- MARCO 6: arbitragem de input ----
    /// O editor chama isto (do hook) para suprimir a câmara neste frame:
    /// true quando a UI captura o input ou um drag de gizmo está ativo.
    /// Sem isto, o mesmo toque alimentava simultaneamente a manipulação
    /// e a órbita (bug "painéis mexem a viewport" / "objeto salta").
    /// Flag por frame: PumpCameraInput consome-a e repõe a false.
    void SetCameraInputSuppressed(bool suppressed)
    {
        m_cameraSuppressed = suppressed;
    }

    /// MARCO 6: ferramenta de navegação ativa (Orbit/Pan/Zoom da toolbar).
    /// Só altera o comportamento do ARRASTO PRIMÁRIO; os modificadores
    /// desktop (botão direito/meio = pan, roda = zoom) nunca mudam.
    void SetCameraNavMode(vo::CamNav mode)
    {
        m_cameraNavMode = mode;
    }

    /// B5: modo de navegação activo (Orbit/Pan/Zoom) — snapshot Android.
    [[nodiscard]] vo::CamNav CameraNavMode() const { return m_cameraNavMode; }

    /// FASE5 (gizmos): A projecção do frame — a MESMA matriz que o
    /// RenderOneFrame usa para desenhar (aspecto da JANELA INTEIRA;
    /// câmara da cena em play, orbital do editor em edição). O toque/
    /// cursor usa ESTA matriz (nunca uma projecção "da área livre"):
    /// o pixel tocado corresponde por construção ao pixel desenhado.
    [[nodiscard]] vc::math::Mat4 ComputeViewProj() const;

    /// FASE5 (gizmos): FASE 4 (bloco 4): MODO PLAY — renderizar pela CÂMARA DA CENA
    /// (VCamera activa; fallback para a orbital se a cena não tiver).
    /// Em play também NÃO se orbita (o input da câmara do editor fica
    /// congelado para a vista reaparecer igual no fim do jogo).
    void SetPlayCameraOverride(bool on) { m_playCamera = on; }
    [[nodiscard]] bool PlayCameraOverride() const { return m_playCamera; }

    /// Relatório textual de estado (para arranque e testes).
    [[nodiscard]] std::string StatusReport() const;

private:
    void SetupDefaultScene();
    void StampDiagnostics();
    void RenderOneFrame();
    void PumpCameraInput();

    RuntimeDesc m_desc{};
    SubsystemStatus m_status{};

    std::unique_ptr<vd::DiagnosticsHub> m_diag;
    std::unique_ptr<vp::IPlatform>      m_platform;
    std::unique_ptr<vr::RendererContext> m_renderer;
    /// Bloco 1: DONO da superfície de plataforma. O RenderSystem guarda
    /// o ponteiro CRU para a recriar (RecreateSurface ao voltar do
    /// selector SAF) — antes era um unique_ptr LOCAL de Initialize()
    /// => use-after-free no primeiro RecreateSurface (crash nativo "a
    /// app fecha ao importar"; apanhado pelo ASAN com --recreate).
    std::unique_ptr<vr::IPlatformSurface> m_surfaceAdapter{};
    std::unique_ptr<vr::RenderSystem>   m_renderSystem;
    std::unique_ptr<vr::SceneRenderer>  m_sceneRenderer;
    vo::CameraController                m_editorCamera;
    std::unique_ptr<vs::SceneManager>   m_scene;
    std::unique_ptr<vscript::ScriptRuntime> m_scripts;
    vc::Clock   m_clock{0.1f};
    vc::EventBus m_events;
    bool m_initialized = false;

    // hook do editor: chamado por frame no ciclo principal
    void* m_editorHookUser = nullptr;
    void (*m_editorHook)(void*) = nullptr;
    void* m_backgroundHookUser = nullptr;    // ETAPA 2: autosave
    void (*m_backgroundHook)(void*) = nullptr; // ETAPA 2: autosave

    // M6: câmara suprimida neste frame (UI/drag ativo)
    bool m_cameraSuppressed = false;
    // FASE 4 (bloco 4): render/input pela câmara da cena (modo play)
    bool m_playCamera = false;
    // M6: ferramenta de navegação (Orbit/Pan/Zoom) da toolbar
    vo::CamNav m_cameraNavMode = vo::CamNav::Orbit;
    // M6: estado do pinch/pan de 2 dedos — por instância (não static):
    // statics eram partilhados entre sessões e nunca eram limpos
    f32  m_pinchLastDist = -1.0f;
    f32  m_pinchLastCx = 0.0f, m_pinchLastCy = 0.0f;
};

} // namespace vygo::vrt
